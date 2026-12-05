/*
 * Universal Linux Installer — CLI frontend
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * A scriptable, non-interactive frontend to the same engine the GUI
 * uses. Handy for testing, CI and rescue shells.
 *
 *   uni-install list-disks
 *   uni-install list-distros
 *   uni-install latest-release fedora
 *   uni-install install \
 *       --distro fedora --disk /dev/sda --username JohnDoe \
 *       --hostname mypc --desktop --drivers wifi-intel,nvidia-latest
 */

#include "../core/distro.h"
#include "../core/installer.h"
#include "../core/network.h"
#include "../core/uni-log.h"
#include "../core/uni-utils.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void usage(void)
{
    puts(
"Universal Linux Installer — CLI\n"
"\n"
"Usage:\n"
"  uni-install list-distros            Show supported distributions\n"
"  uni-install list-disks              Show target disks\n"
"  uni-install latest-release DISTRO   Query the latest stable release\n"
"  uni-install wifi-scan               List visible Wi-Fi networks\n"
"  uni-install install [options]       Perform an installation\n"
"\n"
"Install options:\n"
"  --distro NAME       fedora | debian | arch          (default: fedora)\n"
"  --release VER       pin a release instead of latest-stable\n"
"  --disk PATH         target disk, e.g. /dev/sda      (required)\n"
"  --username NAME     account name — MIXED CASE ALLOWED\n"
"  --fullname NAME     GECOS full name\n"
"  --hostname NAME     machine name\n"
"  --password PW       account password\n"
"  --timezone TZ       e.g. Europe/Berlin              (default: UTC)\n"
"  --locale L          e.g. en_US.UTF-8\n"
"  --no-desktop        skip the X11 desktop (minimal install)\n"
"  --drivers LIST      comma-separated driver ids (see below)\n"
"  --fs ext4|btrfs     root filesystem                 (default: ext4)\n"
"  --no-swap           do not create swap\n"
"\n"
"Driver ids:\n"
"  gpu-open nvidia-latest nvidia-390xx nvidia-340 amd-vulkan\n"
"  wifi-intel wifi-realtek wifi-broadcom wifi-mediatek wifi-atheros wifi-all\n"
"  bluetooth nm-tools\n"
"\n"
"Wi-Fi, Bluetooth and nmtui (NetworkManager-wifi, NetworkManager-bluetooth,\n"
"NetworkManager-tui) are ALWAYS installed — that is the point of this\n"
"installer: Wi-Fi works out of the box even on minimal installs.");
}

static UniDistroId parse_distro(const char *s)
{
    if (strcasecmp(s, "fedora") == 0) return UNI_DISTRO_FEDORA;
    if (strcasecmp(s, "debian") == 0) return UNI_DISTRO_DEBIAN;
    if (strcasecmp(s, "arch") == 0)   return UNI_DISTRO_ARCH;
    return UNI_DISTRO_NONE;
}

static UniDriverKind driver_kind_by_id(const char *id)
{
    gsize n = 0;
    UniDriverEntry *cat = uni_drivers_catalog(&n);
    UniDriverKind kind = UNI_DRV_NONE;
    for (gsize i = 0; i < n; i++) {
        if (strcmp(cat[i].id, id) == 0) {
            kind = cat[i].kind;
            break;
        }
    }
    uni_drivers_free(cat);
    return kind;
}

static int cmd_list_distros(void)
{
    gsize n = 0;
    const UniDistro *all = uni_distro_all(&n);
    printf("%-10s %-22s %-8s %s\n", "ID", "NAME", "TOOL", "KERNEL PKG");
    for (gsize i = 0; i < n; i++)
        printf("%-10d %-22s %-8s %s\n", all[i].id, all[i].name,
               all[i].package_tool, all[i].kernel_pkg);
    return 0;
}

static int cmd_list_disks(void)
{
    GError *error = NULL;
    gsize n = 0;
    UniDisk *disks = uni_disks_detect(&n, &error);
    if (error) {
        fprintf(stderr, "error: %s\n", error->message);
        g_error_free(error);
        return 1;
    }
    printf("%-12s %-10s %-10s %s\n", "PATH", "SIZE", "TYPE", "MODEL");
    for (gsize i = 0; i < n; i++) {
        char *size = uni_format_size(disks[i].size_bytes);
        printf("%-12s %-10s %-10s %s%s\n", disks[i].path, size,
               disks[i].is_nvme ? "nvme" : "ata",
               disks[i].model ? disks[i].model : "",
               disks[i].removable ? " [removable]" : "");
        g_free(size);
    }
    uni_disks_free(disks, n);
    return 0;
}

static int cmd_latest_release(const char *distro_name)
{
    UniDistroId id = parse_distro(distro_name);
    if (id == UNI_DISTRO_NONE) {
        fprintf(stderr, "unknown distro '%s'\n", distro_name);
        return 1;
    }
    GError *error = NULL;
    char *rel = uni_distro_latest_release(id, &error);
    if (!rel) {
        fprintf(stderr, "error: %s\n", error->message);
        g_error_free(error);
        return 1;
    }
    if (id == UNI_DISTRO_DEBIAN)
        printf("%s (%s)\n", rel, uni_debian_codename(rel));
    else
        printf("%s\n", rel);
    g_free(rel);
    return 0;
}

static int cmd_wifi_scan(void)
{
    GError *error = NULL;
    UniWifiScan *scan = uni_wifi_scan(NULL, &error);
    if (!scan) {
        fprintf(stderr, "error: %s\n",
                error ? error->message : "scan failed");
        g_clear_error(&error);
        return 1;
    }
    printf("%-32s %-6s %s\n", "SSID", "SIGNAL", "SECURITY");
    for (gsize i = 0; i < scan->n; i++)
        printf("%-32s %-6d %s\n", scan->networks[i].ssid,
               scan->networks[i].strength,
               scan->networks[i].secured ? "yes" : "open");
    uni_wifi_scan_free(scan);
    return 0;
}

static void cli_progress(int percent, const char *msg, gpointer user)
{
    (void)user;
    printf("[%3d%%] %s\n", percent, msg);
    fflush(stdout);
}

static int cmd_install(int argc, char **argv)
{
    UniInstallConfig cfg = {0};
    cfg.distro = UNI_DISTRO_FEDORA;
    cfg.install_desktop = true;
    cfg.timezone = g_strdup("UTC");
    cfg.locale = g_strdup("en_US.UTF-8");
    cfg.keyboard = g_strdup("us");
    cfg.disk_plan.mount_root_fs = g_strdup("ext4");
    cfg.disk_plan.swap = true;
    cfg.progress_cb = cli_progress;

    const char *disk_path = NULL;
    char *drivers_arg = NULL;

    for (int i = 0; i < argc; i++) {
        if (strcmp(argv[i], "--distro") == 0 && i + 1 < argc) {
            cfg.distro = parse_distro(argv[++i]);
            if (cfg.distro == UNI_DISTRO_NONE) {
                fprintf(stderr, "unknown --distro '%s'\n", argv[i]);
                return 1;
            }
        } else if (strcmp(argv[i], "--release") == 0 && i + 1 < argc) {
            g_free(cfg.release);
            cfg.release = g_strdup(argv[++i]);
        } else if (strcmp(argv[i], "--disk") == 0 && i + 1 < argc) {
            disk_path = argv[++i];
        } else if (strcmp(argv[i], "--username") == 0 && i + 1 < argc) {
            g_free(cfg.username);
            cfg.username = g_strdup(argv[++i]);
        } else if (strcmp(argv[i], "--fullname") == 0 && i + 1 < argc) {
            g_free(cfg.fullname);
            cfg.fullname = g_strdup(argv[++i]);
        } else if (strcmp(argv[i], "--hostname") == 0 && i + 1 < argc) {
            g_free(cfg.hostname);
            cfg.hostname = g_strdup(argv[++i]);
        } else if (strcmp(argv[i], "--password") == 0 && i + 1 < argc) {
            g_free(cfg.password);
            cfg.password = g_strdup(argv[++i]);
        } else if (strcmp(argv[i], "--timezone") == 0 && i + 1 < argc) {
            g_free(cfg.timezone);
            cfg.timezone = g_strdup(argv[++i]);
        } else if (strcmp(argv[i], "--locale") == 0 && i + 1 < argc) {
            g_free(cfg.locale);
            cfg.locale = g_strdup(argv[++i]);
        } else if (strcmp(argv[i], "--no-desktop") == 0) {
            cfg.install_desktop = false;
        } else if (strcmp(argv[i], "--fs") == 0 && i + 1 < argc) {
            g_free(cfg.disk_plan.mount_root_fs);
            cfg.disk_plan.mount_root_fs = g_strdup(argv[++i]);
        } else if (strcmp(argv[i], "--no-swap") == 0) {
            cfg.disk_plan.swap = false;
        } else if (strcmp(argv[i], "--drivers") == 0 && i + 1 < argc) {
            g_free(drivers_arg);
            drivers_arg = g_strdup(argv[++i]);
        } else {
            fprintf(stderr, "unknown option '%s'\n", argv[i]);
            return 1;
        }
    }

    /* Validate required options. */
    if (!cfg.username || !*cfg.username) {
        fprintf(stderr, "error: --username is required\n");
        return 1;
    }
    if (!cfg.password || !*cfg.password) {
        fprintf(stderr, "error: --password is required\n");
        return 1;
    }
    if (!disk_path) {
        fprintf(stderr, "error: --disk is required (see: uni-install list-disks)\n");
        return 1;
    }

    char *reason = NULL;
    if (!uni_username_valid(cfg.username, &reason)) {
        fprintf(stderr, "error: invalid username: %s\n", reason);
        g_free(reason);
        return 1;
    }

    /* Resolve the disk. */
    GError *error = NULL;
    gsize n_disks = 0;
    UniDisk *disks = uni_disks_detect(&n_disks, &error);
    if (error) {
        fprintf(stderr, "error: %s\n", error->message);
        g_error_free(error);
        return 1;
    }
    UniDisk *chosen = NULL;
    for (gsize i = 0; i < n_disks; i++) {
        if (strcmp(disks[i].path, disk_path) == 0) {
            chosen = &disks[i];
            break;
        }
    }
    if (!chosen) {
        fprintf(stderr, "error: disk '%s' not found\n", disk_path);
        uni_disks_free(disks, n_disks);
        return 1;
    }
    cfg.disk_plan.disk = chosen;
    cfg.disk_plan.erase_disk = true;

    /* Drivers. */
    cfg.drivers = uni_drivers_catalog(&cfg.n_drivers);
    if (drivers_arg) {
        for (gsize i = 0; i < cfg.n_drivers; i++)
            cfg.drivers[i].selected = false;
        gchar **ids = g_strsplit(drivers_arg, ",", -1);
        for (gsize i = 0; ids[i]; i++) {
            if (!*ids[i]) continue;
            bool found = false;
            for (gsize j = 0; j < cfg.n_drivers; j++) {
                if (strcmp(cfg.drivers[j].id, ids[i]) == 0) {
                    cfg.drivers[j].selected = true;
                    found = true;
                    break;
                }
            }
            if (!found)
                fprintf(stderr, "warning: unknown driver id '%s'\n", ids[i]);
        }
        g_strfreev(ids);
    }

    /* Preflight. */
    GSList *problems = uni_install_preflight(cfg.distro);
    for (GSList *l = problems; l; l = l->next) {
        fprintf(stderr, "warning: %s\n", (char *)l->data);
        g_free(l->data);
    }
    g_slist_free(problems);

    printf("Installing %s %s onto %s as user '%s'\n",
           uni_distro_get(cfg.distro)->name,
           cfg.release ? cfg.release : "(latest stable)",
           disk_path, cfg.username);

    bool ok = uni_install_run(&cfg, &error);
    if (!ok) {
        fprintf(stderr, "INSTALL FAILED: %s\n", error->message);
        g_error_free(error);
        uni_disks_free(disks, n_disks);
        uni_install_config_clear(&cfg);
        return 1;
    }

    printf("Done! Reboot into your new system.\n");
    uni_disks_free(disks, n_disks);
    uni_install_config_clear(&cfg);
    return 0;
}

int main(int argc, char **argv)
{
    uni_log_init("/tmp/uni-install-cli.log");

    if (argc < 2) {
        usage();
        return 0;
    }

    const char *cmd = argv[1];
    if (strcmp(cmd, "help") == 0 || strcmp(cmd, "--help") == 0 ||
        strcmp(cmd, "-h") == 0)
        { usage(); return 0; }
    if (strcmp(cmd, "list-distros") == 0) return cmd_list_distros();
    if (strcmp(cmd, "list-disks") == 0)   return cmd_list_disks();
    if (strcmp(cmd, "wifi-scan") == 0)    return cmd_wifi_scan();
    if (strcmp(cmd, "latest-release") == 0) {
        if (argc < 3) { fprintf(stderr, "usage: latest-release DISTRO\n"); return 1; }
        return cmd_latest_release(argv[2]);
    }
    if (strcmp(cmd, "install") == 0)
        return cmd_install(argc - 2, argv + 2);

    fprintf(stderr, "unknown command '%s'\n", cmd);
    usage();
    return 1;
}
