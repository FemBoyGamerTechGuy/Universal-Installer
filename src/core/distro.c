/*
 * Universal Linux Installer — distribution definitions implementation
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "distro.h"
#include "uni-log.h"
#include "uni-utils.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include <glib/gstdio.h>

/* ------------------------------------------------------------------ */
/* Static distro table                                                 */
/* ------------------------------------------------------------------ */

static const UniDistro distros[] = {
    [UNI_DISTRO_FEDORA] = {
        .id             = UNI_DISTRO_FEDORA,
        .name           = "Fedora",
        .pretty_name    = "Fedora Linux",
        .logo_resource  = "/org/universalinstaller/logos/fedora.png",
        .accent_hex     = "#51A2DA",
        .package_tool   = "dnf5",
        .release_cmd    = "cat /etc/fedora-release",
        .kernel_pkg     = "kernel",
        .needs_root     = true,
    },
    [UNI_DISTRO_DEBIAN] = {
        .id             = UNI_DISTRO_DEBIAN,
        .name           = "Debian",
        .pretty_name    = "Debian GNU/Linux",
        .logo_resource  = "/org/universalinstaller/logos/debian.png",
        .accent_hex     = "#D70A53",
        .package_tool   = "apt",
        .release_cmd    = "cat /etc/debian_version",
        .kernel_pkg     = "linux-image-amd64",
        .needs_root     = true,
    },
    [UNI_DISTRO_ARCH] = {
        .id             = UNI_DISTRO_ARCH,
        .name           = "Arch Linux",
        .pretty_name    = "Arch Linux",
        .logo_resource  = "/org/universalinstaller/logos/arch.png",
        .accent_hex     = "#1793D1",
        .package_tool   = "pacman",
        .release_cmd    = "uname -r",
        .kernel_pkg     = "linux",
        .needs_root     = true,
    },
};

const UniDistro *uni_distro_all(gsize *n)
{
    if (n) *n = G_N_ELEMENTS(distros);
    return distros;
}

const UniDistro *uni_distro_get(UniDistroId id)
{
    if (id < 0 || id >= UNI_DISTRO_COUNT)
        return &distros[UNI_DISTRO_FEDORA];
    return &distros[id];
}

UniDistroId uni_distro_detect_live(void)
{
    /* /etc/os-release ID field is present on every modern distro. */
    if (g_file_test("/etc/os-release", G_FILE_TEST_EXISTS)) {
        gchar *contents = NULL;
        if (g_file_get_contents("/etc/os-release", &contents, NULL, NULL)) {
            if (strstr(contents, "ID=fedora"))
                { g_free(contents); return UNI_DISTRO_FEDORA; }
            if (strstr(contents, "ID=debian"))
                { g_free(contents); return UNI_DISTRO_DEBIAN; }
            if (strstr(contents, "ID=arch"))
                { g_free(contents); return UNI_DISTRO_ARCH; }
            g_free(contents);
        }
    }
    /* Legacy fallback files. */
    if (g_file_test("/etc/fedora-release", G_FILE_TEST_EXISTS))
        return UNI_DISTRO_FEDORA;
    if (g_file_test("/etc/debian_version", G_FILE_TEST_EXISTS))
        return UNI_DISTRO_DEBIAN;
    return UNI_DISTRO_FEDORA;
}

/* ------------------------------------------------------------------ */
/* Latest stable release detection (network)                           */
/* ------------------------------------------------------------------ */

/*
 * Fedora: probe the official mirrorlist service (see
 * uni_distro_latest_release). Debian: the Release file of the "stable"
 * suite contains "Version: 13.x".
 */

char *uni_distro_latest_release(UniDistroId id, GError **error)
{
    switch (id) {
    case UNI_DISTRO_FEDORA: {
        /*
         * Fedora's mirrorlist service answers with
         *   "# repo = fedora-45 arch = ... country = ..."   for a real,
         *   published release, and falls back to
         *   "# repo = rawhide ..." (or "error: invalid repo") otherwise.
         * So: probe downward from a ceiling until the header names the
         * release we asked for. Two releases are maintained at a time,
         * so a small window (current year) always contains the answer.
         */
        static const int FEDORA_PROBE_CEILING = 55;
        for (int v = FEDORA_PROBE_CEILING; v >= 20; v--) {
            char *url = g_strdup_printf(
                "https://mirrors.fedoraproject.org/mirrorlist?repo=fedora-%d&arch=x86_64",
                v);
            char *tmp = g_build_filename(g_get_tmp_dir(), "uni-fedora-ml", NULL);
            /* 404 / 00 responses mean "release not published": not fatal,
               just continue probing downward. */
            char *stderr_text = NULL;
            gint status = -1;
            char *argv_probe[] = {(char *)"curl", (char *)"-sS",
                                  (char *)"-o", tmp, (char *)url, NULL};
            g_spawn_sync(NULL, argv_probe, NULL, G_SPAWN_SEARCH_PATH,
                         NULL, NULL, NULL, &stderr_text, &status, NULL);
            g_free(stderr_text);
            g_free(url);

            gchar *body = NULL;
            gsize len = 0;
            if (status != 0 || !g_file_get_contents(tmp, &body, &len, NULL)) {
                g_unlink(tmp);
                g_free(tmp);
                continue;
            }
            g_unlink(tmp);
            g_free(tmp);
            if (!body)
                continue;

            char *expected = g_strdup_printf("# repo = fedora-%d ", v);
            bool hit = (strncmp(body, expected, strlen(expected)) == 0) &&
                       (strstr(body, "error:") == NULL);
            g_free(expected);
            g_free(body);
            if (hit)
                return g_strdup_printf("%d", v);
            /* "error: invalid repo" or rawhide fallback: try next. */
        }
        g_set_error(error, G_SHELL_ERROR, G_SHELL_ERROR_FAILED,
                    "No published Fedora release found in the probe window");
        return NULL;
    }
    case UNI_DISTRO_DEBIAN: {
        char *tmp = g_build_filename(g_get_tmp_dir(), "uni-debian-release", NULL);
        const char *url = "https://deb.debian.org/debian/dists/stable/Release";
        GError *local = NULL;
        if (!uni_fetch_url(url, tmp, &local)) {
            g_free(tmp);
            g_propagate_prefixed_error(error, local,
                "Could not query Debian stable release: ");
            return NULL;
        }
        gchar *body = NULL;
        if (!g_file_get_contents(tmp, &body, NULL, NULL)) {
            g_free(tmp);
            g_set_error(error, G_SHELL_ERROR, G_SHELL_ERROR_FAILED,
                        "Could not read downloaded Debian release data");
            return NULL;
        }
        g_unlink(tmp);
        g_free(tmp);

        char *version = NULL;
        char *line = body;
        while (line && *line) {
            char *nl = strchr(line, '\n');
            if (nl) *nl = '\0';
            if (g_str_has_prefix(line, "Version:")) {
                const char *v = line + strlen("Version:");
                while (*v == ' ') v++;
                version = g_strdup(v);
                break;
            }
            line = nl ? nl + 1 : NULL;
        }
        g_free(body);

        if (!version) {
            g_set_error(error, G_SHELL_ERROR, G_SHELL_ERROR_FAILED,
                        "Debian Release file had no Version field");
            return NULL;
        }
        /* Keep only the major number: "13.8" -> "13". */
        char *dot = strchr(version, '.');
        if (dot) *dot = '\0';
        return version;
    }
    case UNI_DISTRO_ARCH:
        /* Arch is rolling; there is no release number. */
        return g_strdup("rolling");
    default:
        g_set_error(error, G_SHELL_ERROR, G_SHELL_ERROR_FAILED,
                    "Unknown distro id %d", id);
        return NULL;
    }
}

const char *uni_debian_codename(const char *release)
{
    if (!release) return "stable";
    if (strcmp(release, "13") == 0 || g_str_has_prefix(release, "trixie"))
        return "trixie";
    if (strcmp(release, "12") == 0 || g_str_has_prefix(release, "bookworm"))
        return "bookworm";
    if (strcmp(release, "11") == 0 || g_str_has_prefix(release, "bullseye"))
        return "bullseye";
    return "stable";
}

UniBootloaderSystem uni_distro_bootloader(UniDistroId id)
{
    /* We install GRUB2 everywhere for maximal compatibility with the
       NVIDIA/driver workflow and dual-boot scenarios. */
    (void)id;
    return UNI_BOOTLOADERSYSTEM_GRUB2;
}
