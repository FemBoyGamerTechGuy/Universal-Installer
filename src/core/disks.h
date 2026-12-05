/*
 * Universal Linux Installer — disk detection & partitioning
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <glib.h>
#include <stdbool.h>

typedef enum {
    UNI_PART_SCHEME_AUTO = 0,   /* GPT when UEFI, MBR when BIOS */
    UNI_PART_SCHEME_GPT,
    UNI_PART_SCHEME_MBR,
} UniPartScheme;

typedef struct {
    char    *path;          /* "/dev/sda" */
    char    *name;          /* "Samsung SSD 870 EVO" */
    char    *model;
    char    *serial;
    guint64  size_bytes;
    bool     removable;
    bool     is_nvme;
    bool     has_efi_partition;  /* detected existing ESP */
    char    *fstype_hint;        /* "ext4", "btrfs", NULL */
    char    *label;              /* partition label if any */
} UniDisk;

typedef struct {
    bool        erase_disk;      /* wipe whole disk (auto layout) */
    UniDisk    *disk;            /* borrowed from the detected list */
    UniPartScheme scheme;
    char       *mount_root_fs;  /* "btrfs" or "ext4" */
    bool        swap;            /* create a swap partition */
    bool        hibernation;     /* bigger swap + resume= */
    bool        dual_boot;       /* keep other OSes, share ESP */
} UniDiskPlan;

/* Enumerate candidate target disks (caller frees with uni_disks_free). */
UniDisk *uni_disks_detect(gsize *n, GError **error);
void     uni_disk_free_one(UniDisk *d);
void     uni_disks_free(UniDisk *disks, gsize n);

/* Whether the machine booted in UEFI mode. */
bool     uni_disk_uefi_boot(void);

/* Whether the disk already contains partitions (never blank-check by size). */
bool     uni_disk_has_partitions(const char *path);

/* Generate the exact sfdisk script for the plan. Caller frees. */
char    *uni_disk_sfdisk_script(const UniDiskPlan *plan, guint64 esp_mib,
                                bool uefi);

/* Apply the plan: wipe, partition, mkfs, mount under /mnt/universal. */
bool     uni_disk_apply(const UniDiskPlan *plan, GError **error);

/* Mount helper: returns the mount point to install into. */
const char *uni_disk_target_mount(void);

/* Unmount everything under the target after install. */
bool     uni_disk_unmount_target(void);

/* Millilitre-to-MiB helpers used by the GUI. */
guint64  uni_mib_to_bytes(guint64 mib);
guint64  uni_bytes_to_mib(guint64 bytes);

/* Recommended swap size for hibernation (MiB) given RAM in KiB. */
guint64  uni_recommended_swap_mib(guint64 ram_kib, bool hibernate);
