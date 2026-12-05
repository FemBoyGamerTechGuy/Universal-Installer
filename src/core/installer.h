/*
 * Universal Linux Installer — install engine
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include "disks.h"
#include "distro.h"
#include "packages.h"
#include <glib.h>
#include <stdbool.h>

/* Everything the user chose, gathered from the GUI pages. */
typedef struct {
    /* Distro */
    UniDistroId     distro;
    char           *release;       /* "43" / "13" / "rolling"; NULL = auto */

    /* Account — note: mixed-case usernames are explicitly allowed. */
    char           *username;
    char           *fullname;
    char           *hostname;
    char           *password;      /* plain, used once then wiped */

    /* Locale */
    char           *timezone;      /* "Europe/Berlin" */
    char           *locale;        /* "en_US.UTF-8" */
    char           *keyboard;      /* "us" */

    /* Disk */
    UniDiskPlan   disk_plan;

    /* Software */
    bool            install_desktop;
    UniKernelChoice kernel;
    UniDriverEntry *drivers;       /* catalog copy with .selected set */
    gsize           n_drivers;

    /* Progress reporting */
    void (*progress_cb)(int percent, const char *message, gpointer user);
    gpointer progress_user;

    /* Cancellation */
    volatile bool  *cancel;
} UniInstallConfig;

/* Phases, reported through progress_cb. */
enum {
    UNI_PHASE_BEGIN = 0,
    UNI_PHASE_PREP,
    UNI_PHASE_PARTITION,
    UNI_PHASE_FETCH,
    UNI_PHASE_INSTALL_BASE,
    UNI_PHASE_INSTALL_DESKTOP,
    UNI_PHASE_DRIVERS,
    UNI_PHASE_CONFIGURE,
    UNI_PHASE_BOOTLOADER,
    UNI_PHASE_USER,
    UNI_PHASE_DONE,
};

/* Run the full install. Blocking; the GUI calls it on a worker thread. */
bool uni_install_run(const UniInstallConfig *cfg, GError **error);

/* Helper used by both GUI and CLI: verify the environment is sane
 * (root, tools present, network up). Returns a list of problems
 * (GSList of strdup'd strings, caller frees). */
GSList *uni_install_preflight(UniDistroId distro);

/* Release the config fields (not the struct itself if embedded). */
void uni_install_config_clear(UniInstallConfig *cfg);
