/*
 * Universal Linux Installer — distribution definitions
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <glib.h>
#include <stdbool.h>

typedef enum {
    UNI_DISTRO_FEDORA = 0,
    UNI_DISTRO_DEBIAN,
    UNI_DISTRO_ARCH,
    UNI_DISTRO_COUNT,
    UNI_DISTRO_NONE = -1,
} UniDistroId;

typedef enum {
    UNI_BOOTLOADERSYSTEM_GRUB2,
    UNI_BOOTLOADERSYSTEM_SYSTEMD_BOOT,
} UniBootloaderSystem;

/*
 * One supported distribution. The fields drive both the GUI (name, logo,
 * colors) and the install engine (package tool, mirrors, boot tricks).
 */
typedef struct {
    UniDistroId id;
    const char *name;          /* "Fedora" */
    const char *pretty_name;   /* "Fedora Linux 43" */
    const char *logo_resource; /* resource path of the PNG logo */
    const char *accent_hex;    /* GUI accent colour */
    const char *package_tool;  /* "dnf5", "apt", "pacman" */
    const char *release_cmd;   /* command whose stdout names the release */
    const char *kernel_pkg;    /* distro kernel package name */
    bool        needs_root;    /* installer must run as root */
} UniDistro;

/* All distros this build knows about, UNI_DISTRO_COUNT entries. */
const UniDistro *uni_distro_all(gsize *n);

/* Lookup by id; never NULL for a valid id. */
const UniDistro *uni_distro_get(UniDistroId id);

/* Best-effort detection of the distro we are running from (for the live
 * environment); falls back to FEDORA. */
UniDistroId uni_distro_detect_live(void);

/*
 * Query the latest stable release number for a distro over the network.
 * Fedora: reads the 'stable' release from the Fedora release schedule /
 *         mirrors metadata (fallback: bodhi API).
 * Debian: reads https://sources.debian.org ... actually: we use the
 *         official "debian.org/releases" metadata via deb.debian.org
 *         suite symlinks (stable -> trixie).
 * Returns a newly allocated string like "43" or "13", or NULL offline.
 */
char *uni_distro_latest_release(UniDistroId id, GError **error);

/* Codename for a Debian release number, e.g. "12" -> "bookworm".
 * Returns "?" for unknown. */
const char *uni_debian_codename(const char *release);

/* Map a distro to its bootloader system. */
UniBootloaderSystem uni_distro_bootloader(UniDistroId id);
