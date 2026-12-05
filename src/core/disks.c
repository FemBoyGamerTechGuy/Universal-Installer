/*
 * Universal Linux Installer — disk detection & partitioning implementation
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "disks.h"
#include "uni-log.h"
#include "uni-utils.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TARGET_MOUNT "/mnt/universal"

/* ------------------------------------------------------------------ */
/* Detection                                                           */
/* ------------------------------------------------------------------ */

static guint64 sysfs_disk_size(const char *dev_name)
{
    char *path = g_strdup_printf("/sys/class/block/%s/size", dev_name);
    char *line = uni_read_first_line(path);
    g_free(path);
    if (!line)
        return 0;
    guint64 sectors = g_ascii_strtoull(line, NULL, 10);
    g_free(line);
    return sectors * 512;
}

static bool sysfs_bool(const char *path_fmt, const char *dev)
{
    char *path = g_strdup_printf(path_fmt, dev);
    char *line = uni_read_first_line(path);
    g_free(path);
    bool v = line && line[0] == '1';
    g_free(line);
    return v;
}

static char *sysfs_str(const char *path_fmt, const char *dev)
{
    char *path = g_strdup_printf(path_fmt, dev);
    char *line = uni_read_first_line(path);
    g_free(path);
    if (line) {
        g_strchomp(line);
        /* Kernel quirks sometimes prefix with spaces. */
        return line;
    }
    return NULL;
}

UniDisk *uni_disks_detect(gsize *n, GError **error)
{
    if (!uni_program_exists("lsblk")) {
        g_set_error(error, G_SHELL_ERROR, G_SHELL_ERROR_FAILED,
                    "lsblk is required to list disks but was not found");
        if (n) *n = 0;
        return NULL;
    }

    const char *argv[] = {"lsblk", "-dnb", "-o",
                          "NAME,TYPE,SIZE,MODEL,SERIAL,RM,TRAN,FSTYPE",
                          "-e", "7,11", NULL};
    char *res = uni_run_capture(argv, NULL, error);
    if (!res) {
        if (n) *n = 0;
        return NULL;
    }

    GPtrArray *out = g_ptr_array_new();   /* of UniDisk* (heap copies) */

    gchar **lines = g_strsplit(res, "\n", -1);
    for (gsize i = 0; lines[i]; i++) {
        if (!*lines[i])
            continue;

        /* lsblk pads columns with spaces; split and drop empties. */
        gchar **raw = g_strsplit_set(lines[i], " \t", -1);
        GPtrArray *fields = g_ptr_array_new();
        for (gsize j = 0; raw[j]; j++)
            if (*raw[j])
                g_ptr_array_add(fields, raw[j]);
        g_ptr_array_add(fields, NULL);
        gchar **f = (gchar **)g_ptr_array_free(fields, FALSE);

        gsize nf = 0;
        while (f[nf]) nf++;
        /* NAME TYPE SIZE [MODEL [SERIAL]] RM TRAN FSTYPE — trailing
           columns are fixed (RM TRAN FSTYPE, some possibly empty),
           the middle ones are optional. Skip virtual devices by name. */
        if (nf < 4 || strcmp(f[1], "disk") != 0 ||
            g_str_has_prefix(f[0], "zram") ||
            g_str_has_prefix(f[0], "pmem") ||
            g_str_has_prefix(f[0], "loop")) {
            g_strfreev(raw);
            g_free(f);
            continue;
        }

        UniDisk disk = {0};
        disk.path = g_strdup_printf("/dev/%s", f[0]);
        disk.size_bytes = g_ascii_strtoull(f[2], NULL, 10);
        disk.is_nvme = g_str_has_prefix(f[0], "nvme");

        const char *rm     = nf >= 6 ? f[nf - 3] : NULL; /* RM     */
        const char *tran   = nf >= 7 ? f[nf - 2] : NULL; /* TRAN   */
        const char *fstype = nf >= 8 ? f[nf - 1] : NULL; /* FSTYPE */

        /* Optional middle fields: model (then serial). */
        gsize middle_count = 0;
        for (gsize j = 3; j + 3 < nf + 1 && j + 3 <= nf; j++) {
            /* middle fields are indices 3 .. nf-4 when all trailing
               columns are present; safest bound: nf-4 */
            if (j <= (nf >= 4 ? nf - 4 : 2))
                middle_count++;
        }
        if (middle_count >= 1)
            disk.model = g_strdup(f[3]);
        if (middle_count >= 2)
            disk.serial = g_strdup(f[4]);

        disk.removable = rm && strcmp(rm, "1") == 0;
        disk.fstype_hint = (fstype && *fstype) ? g_strdup(fstype) : NULL;

        if (!disk.model)
            disk.model = g_strdup(disk.is_nvme ? "NVMe Drive" : "Disk");
        disk.name = g_strdup_printf("%s (%s)", disk.model, disk.path);

        /* TRAN (virtio/usb/sata) is informational only. */
        (void)tran;

        disk.has_efi_partition = false;

        /* /sys size is authoritative when lsblk rounds. */
        guint64 ssz = sysfs_disk_size(f[0]);
        if (ssz > 0)
            disk.size_bytes = ssz;

        g_ptr_array_add(out, g_memdup2(&disk, sizeof(disk)));

        g_strfreev(raw);
        g_free(f);
    }
    g_strfreev(lines);
    g_free(res);

    /* Copy the pointer-array elements into a plain struct array so the
       return type UniDisk* really is UniDisk[] (indexable by caller). */
    gsize count = out->len;
    UniDisk *result = g_new0(UniDisk, count ? count : 1);
    for (gsize i = 0; i < count; i++) {
        UniDisk *src = g_ptr_array_index(out, i);
        result[i] = *src;
        g_free(src);
    }
    g_ptr_array_free(out, TRUE);

    /* Filter out tiny devices (zram leftovers etc.) in place. */
    gsize kept = 0;
    for (gsize i = 0; i < count; i++) {
        if (result[i].size_bytes < 128ull * 1024 * 1024) {
            uni_disk_free_one(&result[i]);
            continue;
        }
        result[kept++] = result[i];
    }

    if (n)
        *n = kept;
    return result;
}

void uni_disk_free_one(UniDisk *d)
{
    g_free(d->path);
    g_free(d->name);
    g_free(d->model);
    g_free(d->serial);
    g_free(d->fstype_hint);
    g_free(d->label);
}

void uni_disks_free(UniDisk *disks, gsize n)
{
    if (!disks)
        return;
    for (gsize i = 0; i < n; i++)
        uni_disk_free_one(&disks[i]);
    g_free(disks);
}

bool uni_disk_uefi_boot(void)
{
    return g_file_test("/sys/firmware/efi", G_FILE_TEST_IS_DIR);
}

bool uni_disk_has_partitions(const char *path)
{
    if (!path)
        return false;
    const char *argv[] = {"lsblk", "-dn", "-o", "NAME", path, NULL};
    char *out = uni_run_capture(argv, NULL, NULL);
    if (!out)
        return false;
    /* lsblk on the whole disk lists the disk + children; >1 line means
       partitions exist. */
    bool has = strchr(out, '\n') != NULL;
    g_free(out);
    return has;
}

/* ------------------------------------------------------------------ */
/* Partitioning                                                        */
/* ------------------------------------------------------------------ */

guint64 uni_mib_to_bytes(guint64 mib) { return mib * 1024ull * 1024ull; }
guint64 uni_bytes_to_mib(guint64 bytes) { return bytes / (1024ull * 1024ull); }

guint64 uni_recommended_swap_mib(guint64 ram_kib, bool hibernate)
{
    guint64 ram_mib = ram_kib / 1024;
    if (hibernate) {
        if (ram_mib <= 8192)   return ram_mib * 2;
        if (ram_mib <= 16384)  return ram_mib + 4096;
        return ram_mib;  /* very large RAM: hibernation is impractical */
    }
    if (ram_mib <= 2048) return ram_mib;
    if (ram_mib <= 8192) return ram_mib / 2;
    return 4096;
}

char *uni_disk_sfdisk_script(const UniDiskPlan *plan, guint64 esp_mib,
                             bool uefi)
{
    if (!plan || !plan->disk)
        return NULL;

    guint64 ram_kib = uni_total_memory_kib();
    guint64 swap_mib = plan->swap ?
        uni_recommended_swap_mib(ram_kib, plan->hibernation) : 0;
    const char *root_fs = plan->mount_root_fs ? plan->mount_root_fs : "ext4";

    GString *s = g_string_new("");

    if (uefi) {
        /* GPT: ESP + swap + root */
        g_string_append(s, "label: gpt\n");
        g_string_append(s, "label-id: UNIVERSAL-ESP\n");
        if (swap_mib > 0) {
            g_string_append_printf(s,
                "start=2048, size=%" G_GUINT64_FORMAT ", type=uefi\n",
                esp_mib * 2048 /* MiB -> sectors */);
            g_string_append_printf(s,
                "size=%" G_GUINT64_FORMAT ", type=linux-swap\n",
                swap_mib * 2048);
            g_string_append(s, "type=linux\n");
        } else {
            g_string_append_printf(s,
                "start=2048, size=%" G_GUINT64_FORMAT ", type=uefi\n",
                esp_mib * 2048);
            g_string_append(s, "type=linux\n");
        }
    } else {
        /* MBR: swap + root, no ESP */
        g_string_append(s, "label: dos\n");
        if (swap_mib > 0) {
            g_string_append_printf(s,
                "start=2048, size=%" G_GUINT64_FORMAT ", type=82\n",
                swap_mib * 2048);
            g_string_append(s, "type=83, bootable\n");
        } else {
            g_string_append(s, "start=2048, type=83, bootable\n");
        }
    }
    (void)root_fs;
    return g_string_free(s, FALSE);
}

bool uni_disk_apply(const UniDiskPlan *plan, GError **error)
{
    if (!plan || !plan->disk || !plan->disk->path) {
        g_set_error(error, G_SHELL_ERROR, G_SHELL_ERROR_FAILED,
                    "No disk selected");
        return false;
    }

    const char *disk = plan->disk->path;
    bool uefi = uni_disk_uefi_boot();
    guint64 esp_mib = uefi ? 600 : 0;

    LOGI("Partitioning %s (%s layout, %s filesystem%s)",
         disk, uefi ? "GPT/UEFI" : "MBR/BIOS",
         plan->mount_root_fs ? plan->mount_root_fs : "ext4",
         plan->swap ? ", with swap" : "");

    /* 1. Wipe existing signatures to avoid sfdisk complaints. */
    const char *wipe[] = {"wipefs", "-a", disk, NULL};
    if (!uni_run_stream(wipe, NULL, error))
        return false;

    /* 2. Partition. */
    char *script = uni_disk_sfdisk_script(plan, esp_mib, uefi);
    if (!script) {
        g_set_error(error, G_SHELL_ERROR, G_SHELL_ERROR_FAILED,
                    "Could not build the partition layout");
        return false;
    }
    char *script_file = g_build_filename(g_get_tmp_dir(), "uni-sfdisk.cmd", NULL);
    g_file_set_contents(script_file, script, -1, NULL);

    GError *local = NULL;

    /* sfdisk reads the script from stdin: sh -c 'sfdisk -W always DISK < file' */
    char *cmd = g_strdup_printf("sfdisk -W always %s < '%s'",
                                disk, script_file);
    char *argv_bash[] = {(char *)"/bin/sh", (char *)"-c", cmd, NULL};
    gboolean part_ok = g_spawn_sync(NULL, argv_bash, NULL,
                                    G_SPAWN_SEARCH_PATH,
                                    NULL, NULL, NULL, NULL, NULL, &local);
    if (!part_ok || local) {
        if (local) {
            g_propagate_prefixed_error(error, local, "sfdisk failed: ");
        } else {
            g_set_error(error, G_SHELL_ERROR, G_SHELL_ERROR_FAILED,
                        "sfdisk failed");
        }
        g_free(script);
        g_free(script_file);
        g_free(cmd);
        return false;
    }
    g_free(script);
    g_free(script_file);
    g_free(cmd);

    /* 3. Trigger partition re-read. */
    const char *partprobe[] = {"partprobe", disk, NULL};
    if (uni_program_exists("partprobe"))
        uni_run_stream(partprobe, NULL, NULL);

    /* 4. Figure out partition device names. */
    const char *p1 = NULL, *p2 = NULL, *p3 = NULL;
    bool nvme = g_str_has_prefix(disk, "/dev/nvme");
    char *p1s = nvme ? g_strdup_printf("%sp1", disk) : g_strdup_printf("%s1", disk);
    char *p2s = nvme ? g_strdup_printf("%sp2", disk) : g_strdup_printf("%s2", disk);
    char *p3s = nvme ? g_strdup_printf("%sp3", disk) : g_strdup_printf("%s3", disk);
    (void)p1; (void)p2; (void)p3;

    /* 5. Make filesystems & mount. */
    const char *root_fs = plan->mount_root_fs ? plan->mount_root_fs : "ext4";
    char *root_part = p2s; /* UEFI+swap: p3; UEFI noswap: p2; BIOS+swap: p2; BIOS noswap: p1 */
    if (uefi && plan->swap) {
        root_part = p3s;
    } else if (!uefi && !plan->swap) {
        root_part = p1s;
        g_free(p2s); p2s = NULL;
    }

    g_mkdir_with_parents(TARGET_MOUNT, 0755);

    /* ESP first (UEFI). */
    if (uefi) {
        const char *mkfat[] = {"mkfs.fat", "-F", "32", "-n", "UNIESP", p1s, NULL};
        if (!uni_run_stream(mkfat, NULL, error)) {
            g_free(p1s); g_free(p2s); g_free(p3s);
            return false;
        }
    }

    /* Swap. */
    if (plan->swap) {
        char *swap_part = uefi ? p2s : p1s;
        const char *mkswap[] = {"mkswap", swap_part, NULL};
        uni_run_stream(mkswap, NULL, NULL);
        const char *swapon[] = {"swapon", swap_part, NULL};
        uni_run_stream(swapon, NULL, NULL);
    }

    /* Root filesystem. */
    if (strcmp(root_fs, "btrfs") == 0) {
        const char *mkbtrfs[] = {"mkfs.btrfs", "-f", "-L", "UNIROOT", root_part, NULL};
        if (!uni_run_stream(mkbtrfs, NULL, error)) {
            g_free(p1s); g_free(p2s); g_free(p3s);
            return false;
        }
    } else {
        const char *mkext4[] = {"mkfs.ext4", "-F", "-L", "UNIROOT", root_part, NULL};
        if (!uni_run_stream(mkext4, NULL, error)) {
            g_free(p1s); g_free(p2s); g_free(p3s);
            return false;
        }
    }

    char *mount_cmd = g_strdup_printf("mount -o %s %s " TARGET_MOUNT,
                                      strcmp(root_fs, "btrfs") == 0
                                          ? "noatime,compress=zstd:1" : "noatime",
                                      root_part);
    char *argv_mount[] = {(char *)"/bin/sh", (char *)"-c", mount_cmd, NULL};
    int mount_status = -1;
    g_spawn_sync(NULL, argv_mount, NULL, G_SPAWN_SEARCH_PATH,
                 NULL, NULL, NULL, NULL, &mount_status, NULL);
    g_free(mount_cmd);
    if (mount_status != 0) {
        g_set_error(error, G_SHELL_ERROR, G_SHELL_ERROR_FAILED,
                    "Could not mount the new root filesystem");
        g_free(p1s); g_free(p2s); g_free(p3s);
        return false;
    }

    /* ESP mount under /boot/efi. */
    if (uefi) {
        char *esp_dir = TARGET_MOUNT "/boot/efi";
        g_mkdir_with_parents(esp_dir, 0755);
        char *cmd2 = g_strdup_printf("mount %s " TARGET_MOUNT "/boot/efi", p1s);
        char *argv2[] = {(char *)"/bin/sh", (char *)"-c", cmd2, NULL};
        int st = -1;
        g_spawn_sync(NULL, argv2, NULL, G_SPAWN_SEARCH_PATH,
                     NULL, NULL, NULL, NULL, &st, NULL);
        g_free(cmd2);
        if (st != 0) {
            g_set_error(error, G_SHELL_ERROR, G_SHELL_ERROR_FAILED,
                        "Could not mount the EFI partition");
            g_free(p1s); g_free(p2s); g_free(p3s);
            return false;
        }
    }

    g_free(p1s); g_free(p2s); g_free(p3s);
    LOGI("Disk ready: root mounted at %s", TARGET_MOUNT);
    return true;
}

const char *uni_disk_target_mount(void)
{
    return TARGET_MOUNT;
}

bool uni_disk_unmount_target(void)
{
    char *cmd = g_strdup_printf("umount -R " TARGET_MOUNT);
    char *argv[] = {(char *)"/bin/sh", (char *)"-c", cmd, NULL};
    int st = -1;
    g_spawn_sync(NULL, argv, NULL, G_SPAWN_SEARCH_PATH,
                 NULL, NULL, NULL, NULL, &st, NULL);
    g_free(cmd);
    /* Swap may still be on; try to switch it off too. */
    const char *swapoff[] = {"swapoff", "-a", NULL};
    if (uni_program_exists("swapoff"))
        uni_run_stream(swapoff, NULL, NULL);
    return st == 0;
}
