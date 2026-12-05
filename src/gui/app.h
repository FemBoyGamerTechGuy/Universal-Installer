/*
 * Universal Linux Installer — GTK4 application shell
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <gtk/gtk.h>

#include "../core/installer.h"

/* Wizard pages, in order. */
typedef enum {
    UNI_PAGE_WELCOME = 0,
    UNI_PAGE_ACCOUNT,
    UNI_PAGE_WIFI,
    UNI_PAGE_DISK,
    UNI_PAGE_DRIVERS,
    UNI_PAGE_PROGRESS,
    UNI_PAGE_COUNT,
} UniPageId;

/*
 * The application object: window, stack of pages, shared state.
 * Created once in main.c; every ui-*.c module receives it.
 */
typedef struct UniApp UniApp;

struct UniApp {
    GtkApplication *gtk_app;
    GtkWidget      *window;
    GtkWidget      *header;
    GtkWidget      *title_label;
    GtkWidget      *subtitle_label;
    GtkWidget      *stack;
    GtkWidget      *back_button;
    GtkWidget      *next_button;

    /* Current page */
    UniPageId       page;

    /* Collected choices (mirrors UniInstallConfig at the end). */
    UniDistroId     distro;
    char           *release;         /* NULL = latest stable (auto) */
    char           *username;
    char           *fullname;
    char           *hostname;
    char           *password;
    char           *timezone;
    char           *locale;
    char           *keyboard;
    bool            install_desktop;
    UniKernelChoice kernel;

    /* Disks */
    UniDisk        *disks;           /* detected list */
    gsize           n_disks;
    int             disk_index;      /* -1 = none */
    char           *root_fs;         /* "ext4" | "btrfs" */
    bool            use_swap;
    bool            swap_hibernate;

    /* Wi-Fi */
    char           *wifi_ssid;

    /* Drivers */
    UniDriverEntry *drivers;         /* catalog copy */
    gsize           n_drivers;

    /* Welcome page distro tiles (fixed max, one per distro) */
    struct {
        UniDistroId distro;
        GtkWidget  *root;
        GtkWidget  *check;
    } tiles[UNI_DISTRO_COUNT];
    int             n_tiles;

    /* Install run */
    UniInstallConfig config;
    GThread        *worker;
    volatile bool   cancel_flag;
    bool            install_done;
    bool            install_ok;
    char           *install_error;
};

/* app.c */
UniApp *uni_app_new(GtkApplication *gtk_app);
void    uni_app_free(UniApp *app);
GtkWidget *uni_app_build_window(UniApp *app);
void    uni_app_set_page(UniApp *app, UniPageId page);
void    uni_app_refresh_nav(UniApp *app);          /* update back/next sensitivity */
void    uni_app_set_busy(UniApp *app, bool busy);  /* disable nav while working */
void    uni_app_error_dialog(UniApp *app, const char *title, const char *msg);
void    uni_app_info_dialog(UniApp *app, const char *title, const char *msg);
const UniDistro *uni_app_distro(UniApp *app);
void    uni_app_apply_accent(UniApp *app);

/* Page builders (each builds its widget and adds it to the stack). */
void uni_page_welcome_build(UniApp *app);
void uni_page_account_build(UniApp *app);
void uni_page_wifi_build(UniApp *app);
void uni_page_disk_build(UniApp *app);
void uni_page_drivers_build(UniApp *app);
void uni_page_progress_build(UniApp *app);

/* Called when the user presses Next on a page; returns true when the
 * page's data is valid and we may advance. */
bool uni_page_welcome_next(UniApp *app);
bool uni_page_account_next(UniApp *app);
bool uni_page_wifi_next(UniApp *app);
bool uni_page_disk_next(UniApp *app);
bool uni_page_drivers_next(UniApp *app);

/* Called when arriving at a page. */
void uni_page_account_enter(UniApp *app);
void uni_page_wifi_enter(UniApp *app);
void uni_page_disk_enter(UniApp *app);
void uni_page_drivers_enter(UniApp *app);

/* Progress page: kicks off the install worker thread. */
void uni_page_progress_start(UniApp *app);
