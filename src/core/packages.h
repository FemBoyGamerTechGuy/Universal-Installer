/*
 * Universal Linux Installer — package & driver catalog
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include "distro.h"
#include <glib.h>
#include <stdbool.h>

/* ------------------------------------------------------------------ */
/* Driver kinds                                                         */
/* ------------------------------------------------------------------ */

typedef enum {
    UNI_DRV_NONE = 0,
    /* GPU */
    UNI_DRV_GPU_OPEN,       /* Mesa + Vulkan open stack */
    UNI_DRV_NVIDIA,         /* proprietary NVIDIA */
    UNI_DRV_NVIDIA_LEGACY,  /* 390xx legacy */
    UNI_DRV_NVIDIA_340,     /* 340xx very-legacy */
    UNI_DRV_AMD_VULKAN,     /* RADV + AMDGPU PRO extras (optional) */
    /* WiFi — the "works out of the box" section */
    UNI_DRV_WIFI_INTEL,
    UNI_DRV_WIFI_REALTEK,
    UNI_DRV_WIFI_BROADCOM,
    UNI_DRV_WIFI_MEDIATEK,
    UNI_DRV_WIFI_ATHEROS,
    UNI_DRV_WIFI_ALL_FIRMWARE,
    /* Bluetooth */
    UNI_DRV_BT_STACK,
    /* Extra tools */
    UNI_DRV_NM_TOOLS,
    UNI_DRV_COUNT
} UniDriverKind;

/* One selectable driver entry for the GUI list. */
typedef struct {
    UniDriverKind kind;
    const char   *id;            /* stable key, e.g. "nvidia-340" */
    const char   *display_name;  /* "NVIDIA 340xx (legacy)" */
    const char   *description;   /* shown under the name */
    const char   *vendor;        /* "NVIDIA", "Intel", ... */
    bool          recommended;   /* pre-selected for new users */
    bool          selected;      /* runtime selection state */
} UniDriverEntry;

/* ------------------------------------------------------------------ */
/* Base package sets (per distro)                                      */
/* ------------------------------------------------------------------ */

/* A NULL-terminated list of package names for the minimal base install. */
const char *const *uni_packages_base(UniDistroId distro);

/* NetworkManager + the plugins that make WiFi/Bluetooth actually work. */
const char *const *uni_packages_network(UniDistroId distro);

/* X11 desktop stack: Xorg, a light DE, GTK4 runtime, display manager. */
const char *const *uni_packages_desktop(UniDistroId distro);

/* Boot / filesystem / firmware basics. */
const char *const *uni_packages_boot(UniDistroId distro);

/* ------------------------------------------------------------------ */
/* Driver catalog                                                      */
/* ------------------------------------------------------------------ */

/* The full selectable driver list (Fedora flavour first). */
UniDriverEntry *uni_drivers_catalog(gsize *n);
void            uni_drivers_free(UniDriverEntry *entries);

/* Resolve the package list for a driver on a distro.
 * Returns a NULL-terminated array of package names, caller frees. */
char **uni_driver_packages(UniDriverKind kind, UniDistroId distro);

/* Human note about what installing this driver implies. */
const char *uni_driver_note(UniDriverKind kind);

/* ------------------------------------------------------------------ */
/* Kernel selection                                                    */
/* ------------------------------------------------------------------ */

typedef enum {
    UNI_KERNEL_LATEST = 0,   /* latest stable mainline binary release */
    UNI_KERNEL_LTS,          /* current longterm series */
    UNI_KERNEL_DISTRO,       /* distro default kernel package */
} UniKernelChoice;

/* Query the latest mainline stable + LTS versions from kernel.org. */
bool uni_kernel_query_latest(char **latest, char **lts, GError **error);
