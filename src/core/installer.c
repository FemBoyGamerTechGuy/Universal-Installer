/*
 * Universal Linux Installer — install engine implementation
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Fedora : dnf5 --installroot --releasever=<latest stable>
 * Debian : debootstrap <codename of latest stable>, then apt in chroot
 * Arch   : pacstrap
 *
 * All chroot work is delegated to scripts/chroot-post.sh, a portable
 * POSIX script that receives its arguments via environment variables.
 */

#include "installer.h"
#include "network.h"
#include "uni-log.h"
#include "uni-utils.h"

#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#ifndef UNI_SCRIPTS_DIR
#define UNI_SCRIPTS_DIR "."
#endif

/* ------------------------------------------------------------------ */
/* Helpers                                                             */
/* ------------------------------------------------------------------ */

/* Space-separated driver ids for the chroot script. Caller frees. */
static char *drivers_string(const UniInstallConfig *cfg)
{
    GString *s = g_string_new("");
    bool first = true;
    for (gsize i = 0; cfg && cfg->drivers && i < cfg->n_drivers; i++) {
        if (cfg->drivers[i].selected) {
            if (!first) g_string_append_c(s, ' ');
            g_string_append(s, cfg->drivers[i].id);
            first = false;
        }
    }
    return g_string_free(s, FALSE);
}

/* Wi-Fi packages chosen via the driver selections, flattened. */
static char *wifi_string(const UniInstallConfig *cfg)
{
    GString *s = g_string_new("");
    bool first = true;
    for (gsize i = 0; cfg && cfg->drivers && i < cfg->n_drivers; i++) {
        if (!cfg->drivers[i].selected)
            continue;
        char **pkgs = uni_driver_packages(cfg->drivers[i].kind, cfg->distro);
        for (gsize j = 0; pkgs && pkgs[j]; j++) {
            if (!first) g_string_append_c(s, ' ');
            g_string_append(s, pkgs[j]);
            first = false;
        }
        g_strfreev(pkgs);
    }
    return g_string_free(s, FALSE);
}

static void report(const UniInstallConfig *cfg, int phase, int percent,
                   const char *msg)
{
    (void)phase;
    LOGI("[%d%%] %s", percent, msg);
    if (cfg && cfg->progress_cb)
        cfg->progress_cb(percent, msg, cfg->progress_user);
}

static bool cancelled(const UniInstallConfig *cfg)
{
    return cfg && cfg->cancel && *cfg->cancel;
}

/* Run the portable chroot script with a bundle of env vars. */
static bool run_chroot_script(const UniInstallConfig *cfg,
                              const char *target,
                              const char *mode,
                              GError **error)
{
    /* The script lives next to the binary or in the installed data dir. */
    const char *candidates[] = {
        UNI_SCRIPTS_DIR "/chroot-post.sh",
        "/usr/share/universal-installer/scripts/chroot-post.sh",
        "./scripts/chroot-post.sh",
        NULL,
    };
    const char *script = NULL;
    for (gsize i = 0; candidates[i]; i++) {
        if (uni_file_exists(candidates[i])) {
            script = candidates[i];
            break;
        }
    }
    if (!script) {
        g_set_error(error, G_SHELL_ERROR, G_SHELL_ERROR_FAILED,
                    "chroot-post.sh not found (looked in %s)",
                    UNI_SCRIPTS_DIR);
        return false;
    }

    const UniDistro *d = uni_distro_get(cfg->distro);

    char *cmd = g_strdup_printf(
        "UNI_MODE='%s' "
        "UNI_DISTRO='%s' "
        "UNI_RELEASE='%s' "
        "UNI_USERNAME='%s' "
        "UNI_FULLNAME='%s' "
        "UNI_HOSTNAME='%s' "
        "UNI_PASSWORD='%s' "
        "UNI_TIMEZONE='%s' "
        "UNI_LOCALE='%s' "
        "UNI_KEYBOARD='%s' "
        "UNI_KERNEL='%s' "
        "UNI_DRIVERS='%s' "
        "UNI_DESKTOP='%d' "
        "UNI_WIFI_PACKAGES='%s' "
        "sh '%s' '%s'",
        mode,
        d->name,
        cfg->release ? cfg->release : "",
        cfg->username ? cfg->username : "",
        cfg->fullname ? cfg->fullname : "",
        cfg->hostname ? cfg->hostname : "",
        cfg->password ? cfg->password : "",
        cfg->timezone ? cfg->timezone : "UTC",
        cfg->locale ? cfg->locale : "en_US.UTF-8",
        cfg->keyboard ? cfg->keyboard : "us",
        cfg->kernel == UNI_KERNEL_DISTRO ? "distro" : "latest",
        drivers_string(cfg),
        cfg->install_desktop ? 1 : 0,
        wifi_string(cfg),
        script,
        target);

    char *argv[] = {(char *)"/bin/sh", (char *)"-c", cmd, NULL};
    GError *local = NULL;
    bool ok = uni_run_stream((const char **)argv, NULL, &local);
    g_free(cmd);
    if (!ok && error && !*error)
        g_propagate_error(error, local);
    else if (!ok)
        g_error_free(local);
    return ok;
}

/* ------------------------------------------------------------------ */
/* Preflight                                                           */
/* ------------------------------------------------------------------ */

GSList *uni_install_preflight(UniDistroId distro)
{
    GSList *problems = NULL;

    if (!uni_am_root())
        problems = g_slist_append(problems,
            g_strdup("The installer must run as root (try: sudo universal-installer)."));

    if (!uni_net_online())
        problems = g_slist_append(problems,
            g_strdup("No internet connection. Connect to Wi-Fi or plug in a cable before installing."));

    switch (distro) {
    case UNI_DISTRO_FEDORA:
        if (!uni_program_exists("dnf5") && !uni_program_exists("dnf"))
            problems = g_slist_append(problems,
                g_strdup("dnf/dnf5 not found. Boot the matching Universal-Installer Fedora ISO."));
        break;
    case UNI_DISTRO_DEBIAN:
        if (!uni_program_exists("debootstrap"))
            problems = g_slist_append(problems,
                g_strdup("debootstrap not found. Boot the matching Universal-Installer Debian ISO."));
        break;
    case UNI_DISTRO_ARCH:
        if (!uni_program_exists("pacstrap"))
            problems = g_slist_append(problems,
                g_strdup("pacstrap not found. Boot the matching Universal-Installer Arch ISO."));
        break;
    default:
        break;
    }

    static const char *const tools[] = {
        "sfdisk", "mkfs.ext4", "partprobe", "wipefs", NULL
    };
    for (gsize i = 0; tools[i]; i++) {
        if (!uni_program_exists(tools[i])) {
            problems = g_slist_append(problems,
                g_strdup_printf("Required tool '%s' is missing from the live system.",
                                tools[i]));
        }
    }

    return problems;
}

/* ------------------------------------------------------------------ */
/* Fedora: dnf --installroot                                           */
/* ------------------------------------------------------------------ */

static bool install_fedora(const UniInstallConfig *cfg, const char *target,
                           GError **error)
{
    /* Resolve release: auto-detect latest stable when not pinned. */
    char *release = NULL;
    if (cfg->release && *cfg->release) {
        release = g_strdup(cfg->release);
    } else {
        report(cfg, UNI_PHASE_PREP, 2, "Checking the latest stable Fedora release…");
        GError *rel_err = NULL;
        release = uni_distro_latest_release(UNI_DISTRO_FEDORA, &rel_err);
        if (!release) {
            if (rel_err) {
                LOGW("%s", rel_err->message);
                g_error_free(rel_err);
            }
            release = g_strdup("45"); // conservative fallback
            report(cfg, UNI_PHASE_PREP, 3,
                   "Could not reach the Fedora mirrors; defaulting to Fedora 45.");
        } else {
            report(cfg, UNI_PHASE_PREP, 3,
                   g_strdup_printf("Latest stable Fedora release: %s", release));
        }
    }

    /* Base system. dnf5 syntax; fall back to dnf4 when only that exists. */
    report(cfg, UNI_PHASE_INSTALL_BASE, 20,
           "Installing Fedora base system (this takes a few minutes)…");

    GPtrArray *argv = g_ptr_array_new_with_free_func(g_free);
    const char *dnf = uni_program_exists("dnf5") ? "dnf5" : "dnf";
    g_ptr_array_add(argv, g_strdup(dnf));
    g_ptr_array_add(argv, g_strdup("--installroot"));
    g_ptr_array_add(argv, g_strdup(target));
    g_ptr_array_add(argv, g_strdup("--releasever"));
    g_ptr_array_add(argv, g_strdup(release));
    g_ptr_array_add(argv, g_strdup("--assumeyes"));
    g_ptr_array_add(argv, g_strdup("--setopt=install_weak_deps=False"));
    g_ptr_array_add(argv, g_strdup("install"));

    for (const char *const *p = uni_packages_base(UNI_DISTRO_FEDORA); *p; p++)
        g_ptr_array_add(argv, g_strdup(*p));
    for (const char *const *p = uni_packages_boot(UNI_DISTRO_FEDORA); *p; p++)
        g_ptr_array_add(argv, g_strdup(*p));

    /* Wi-Fi packages: the NetworkManager plugins the user picked. */
    for (const char *const *p = uni_packages_network(UNI_DISTRO_FEDORA); *p; p++)
        g_ptr_array_add(argv, g_strdup(*p));

    if (cfg->install_desktop) {
        report(cfg, UNI_PHASE_INSTALL_DESKTOP, 45,
               "Adding the X11 desktop (Xfce + LightDM)…");
        for (const char *const *p = uni_packages_desktop(UNI_DISTRO_FEDORA); *p; p++)
            g_ptr_array_add(argv, g_strdup(*p));
    }

    g_ptr_array_add(argv, NULL);

    GError *local = NULL;
    bool ok = uni_run_stream((const char **)argv->pdata, NULL, &local);
    g_ptr_array_free(argv, TRUE);
    if (!ok) {
        if (error && !*error)
            g_propagate_error(error, local);
        else
            g_error_free(local);
        g_free(release);
        return false;
    }

    /* Persist the releasever for chroot dnf runs. */
    char *vars_dir = g_strdup_printf("%s/etc/dnf/vars", target);
    g_mkdir_with_parents(vars_dir, 0755);
    char *vars_file = g_strdup_printf("%s/etc/dnf/vars/releasever", target);
    g_file_set_contents(vars_file, release, -1, NULL);
    g_free(vars_dir);
    g_free(vars_file);
    g_free(release);

    /* RPM Fusion for NVIDIA drivers — added by chroot script when a
       NVIDIA driver was selected. */
    report(cfg, UNI_PHASE_CONFIGURE, 75, "Configuring the new system…");
    return true;
}

/* ------------------------------------------------------------------ */
/* Debian: debootstrap                                                 */
/* ------------------------------------------------------------------ */

static bool install_debian(const UniInstallConfig *cfg, const char *target,
                           GError **error)
{
    char *release = NULL;
    if (cfg->release && *cfg->release) {
        release = g_strdup(cfg->release);
    } else {
        report(cfg, UNI_PHASE_PREP, 2, "Checking the latest Debian stable…");
        GError *rel_err = NULL;
        release = uni_distro_latest_release(UNI_DISTRO_DEBIAN, &rel_err);
        if (!release) {
            if (rel_err) {
                LOGW("%s", rel_err->message);
                g_error_free(rel_err);
            }
            release = g_strdup("13");
            report(cfg, UNI_PHASE_PREP, 3,
                   "Could not reach deb.debian.org; defaulting to Debian 13.");
        } else {
            report(cfg, UNI_PHASE_PREP, 3,
                   g_strdup_printf("Latest Debian stable: %s (%s)", release,
                                   uni_debian_codename(release)));
        }
    }

    const char *codename = uni_debian_codename(release);
    char *msg = g_strdup_printf("Bootstrapping Debian %s (%s)…", release, codename);
    report(cfg, UNI_PHASE_INSTALL_BASE, 20, msg);
    g_free(msg);

    const char *argv[] = {"debootstrap",
                          "--include=locales,sudo,nano,apt-transport-https,ca-certificates",
                          codename, target,
                          "https://deb.debian.org/debian", NULL};
    GError *local = NULL;
    if (!uni_run_stream(argv, NULL, &local)) {
        if (error && !*error)
            g_propagate_error(error, local);
        else
            g_error_free(local);
        g_free(release);
        return false;
    }

    /* Package layer happens inside the chroot script (apt-get). */
    g_free(release);
    report(cfg, UNI_PHASE_CONFIGURE, 60, "Configuring Debian…");
    return true;
}

/* ------------------------------------------------------------------ */
/* Arch: pacstrap                                                      */
/* ------------------------------------------------------------------ */

static bool install_arch(const UniInstallConfig *cfg, const char *target,
                         GError **error)
{
    report(cfg, UNI_PHASE_INSTALL_BASE, 20, "Bootstrapping Arch Linux…");

    GPtrArray *argv = g_ptr_array_new_with_free_func(g_free);
    g_ptr_array_add(argv, g_strdup("pacstrap"));
    g_ptr_array_add(argv, g_strdup(target));

    for (const char *const *p = uni_packages_base(UNI_DISTRO_ARCH); *p; p++)
        g_ptr_array_add(argv, g_strdup(*p));
    for (const char *const *p = uni_packages_boot(UNI_DISTRO_ARCH); *p; p++)
        g_ptr_array_add(argv, g_strdup(*p));
    for (const char *const *p = uni_packages_network(UNI_DISTRO_ARCH); *p; p++)
        g_ptr_array_add(argv, g_strdup(*p));
    if (cfg->install_desktop)
        for (const char *const *p = uni_packages_desktop(UNI_DISTRO_ARCH); *p; p++)
            g_ptr_array_add(argv, g_strdup(*p));

    g_ptr_array_add(argv, NULL);

    GError *local = NULL;
    bool ok = uni_run_stream((const char **)argv->pdata, NULL, &local);
    g_ptr_array_free(argv, TRUE);
    if (!ok) {
        if (error && !*error)
            g_propagate_error(error, local);
        else
            g_error_free(local);
        return false;
    }
    report(cfg, UNI_PHASE_CONFIGURE, 60, "Configuring Arch…");
    return true;
}

/* ------------------------------------------------------------------ */
/* Main entry                                                          */
/* ------------------------------------------------------------------ */

bool uni_install_run(const UniInstallConfig *cfg, GError **error)
{
    g_return_val_if_fail(cfg != NULL, false);

    if (!uni_am_root()) {
        g_set_error(error, G_SHELL_ERROR, G_SHELL_ERROR_FAILED,
                    "The installer must run as root");
        return false;
    }

    report(cfg, UNI_PHASE_BEGIN, 1, "Starting installation…");

    /* 1. Wait for network (packages need it). */
    if (!uni_net_wait_online(30)) {
        g_set_error(error, G_SHELL_ERROR, G_SHELL_ERROR_FAILED,
                    "No internet connection available");
        return false;
    }

    /* 2. Partition & mount. */
    report(cfg, UNI_PHASE_PARTITION, 8, "Preparing the disk…");
    if (!uni_disk_apply(&cfg->disk_plan, error))
        return false;
    const char *target = uni_disk_target_mount();

    /* 3. Distro bootstrap. */
    bool ok = false;
    switch (cfg->distro) {
    case UNI_DISTRO_FEDORA: ok = install_fedora(cfg, target, error); break;
    case UNI_DISTRO_DEBIAN: ok = install_debian(cfg, target, error); break;
    case UNI_DISTRO_ARCH:   ok = install_arch(cfg, target, error);   break;
    default:
        g_set_error(error, G_SHELL_ERROR, G_SHELL_ERROR_FAILED,
                    "Unsupported distro");
        return false;
    }
    if (!ok)
        return false;
    if (cancelled(cfg)) {
        g_set_error(error, G_SHELL_ERROR, G_SHELL_ERROR_FAILED,
                    "Cancelled by user");
        return false;
    }

    /* 4. Chroot: packages, drivers, user, bootloader. */
    report(cfg, UNI_PHASE_DRIVERS, 78, "Installing drivers…");
    if (!run_chroot_script(cfg, target, "packages", error))
        return false;

    report(cfg, UNI_PHASE_USER, 88, "Creating your user account…");
    if (!run_chroot_script(cfg, target, "user", error))
        return false;

    report(cfg, UNI_PHASE_BOOTLOADER, 92, "Installing the bootloader…");
    if (!run_chroot_script(cfg, target, "bootloader", error))
        return false;

    /* 5. Done. */
    report(cfg, UNI_PHASE_DONE, 100, "Installation complete! Reboot to start your new system.");
    uni_disk_unmount_target();
    return true;
}

void uni_install_config_clear(UniInstallConfig *cfg)
{
    if (!cfg) return;
    g_clear_pointer(&cfg->release, g_free);
    g_clear_pointer(&cfg->username, g_free);
    g_clear_pointer(&cfg->fullname, g_free);
    g_clear_pointer(&cfg->hostname, g_free);
    g_clear_pointer(&cfg->password, g_free);
    g_clear_pointer(&cfg->timezone, g_free);
    g_clear_pointer(&cfg->locale, g_free);
    g_clear_pointer(&cfg->keyboard, g_free);
    g_clear_pointer(&cfg->drivers, g_free);
    g_clear_pointer(&cfg->disk_plan.mount_root_fs, g_free);
}
