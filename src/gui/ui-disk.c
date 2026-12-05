/*
 * Universal Linux Installer — disk page: target selection & partitioning
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "app.h"
#include "../core/disks.h"
#include "../core/uni-log.h"
#include "../core/uni-utils.h"

#include <string.h>

typedef struct {
    UniApp    *app;
    GtkWidget *disk_list;
    GtkWidget *fs_combo;
    GtkWidget *swap_check;
    GtkWidget *hibernate_check;
    GtkWidget *size_warning;
    GtkWidget *erase_banner;
    int        selected;      /* index into app->disks, -1 = none */
} DiskWidgets;

static DiskWidgets *w = NULL;

static void add_disk_row(UniApp *app, int index)
{
    UniDisk *d = &app->disks[index];

    GtkWidget *row = gtk_list_box_row_new();
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_widget_set_margin_top(box, 10);
    gtk_widget_set_margin_bottom(box, 10);
    gtk_widget_set_margin_start(box, 12);
    gtk_widget_set_margin_end(box, 12);

    GtkWidget *icon = gtk_image_new_from_icon_name(
        d->is_nvme ? "drive-harddisk-solidstate-symbolic"
                   : "drive-harddisk-symbolic");
    gtk_box_append(GTK_BOX(box), icon);

    GtkWidget *name_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    GtkWidget *name = gtk_label_new(d->name);
    gtk_widget_set_hexpand(name, TRUE);
    gtk_widget_set_halign(name, GTK_ALIGN_START);
    GtkWidget *meta_line = gtk_label_new(NULL);
    char *meta = g_strdup_printf("%s · %s%s%s",
                                 uni_format_size(d->size_bytes),
                                 d->path,
                                 d->removable ? " · removable" : "",
                                 d->fstype_hint ? " · contains data" : "");
    gtk_label_set_text(GTK_LABEL(meta_line), meta);
    g_free(meta);
    gtk_widget_add_css_class(meta_line, "dim-label");
    gtk_widget_set_halign(meta_line, GTK_ALIGN_START);
    gtk_box_append(GTK_BOX(name_box), name);
    gtk_box_append(GTK_BOX(name_box), meta_line);
    gtk_box_append(GTK_BOX(box), name_box);

    char *key = g_strdup_printf("%d", index);
    g_object_set_data_full(G_OBJECT(row), "disk-index", key, g_free);

    gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), box);
    gtk_list_box_append(GTK_LIST_BOX(w->disk_list), row);
}

static void refresh_disk_list(UniApp *app)
{
    /* Remove existing rows. */
    GtkWidget *child;
    while ((child = gtk_widget_get_first_child(w->disk_list)) != NULL)
        gtk_list_box_remove(GTK_LIST_BOX(w->disk_list), child);

    if (app->n_disks == 0) {
        GtkWidget *empty = gtk_label_new("No disks detected");
        gtk_widget_add_css_class(empty, "dim-label");
        gtk_list_box_append(GTK_LIST_BOX(w->disk_list), empty);
        return;
    }

    for (gsize i = 0; i < app->n_disks; i++)
        add_disk_row(app, (int)i);
}

static void on_disk_selected(GtkListBox *box, GtkListBoxRow *row,
                             gpointer user_data)
{
    (void)box;
    UniApp *app = user_data;
    if (!row)
        { w->selected = -1; return; }
    const char *idx = g_object_get_data(G_OBJECT(row), "disk-index");
    w->selected = idx ? atoi(idx) : -1;

    /* Size sanity warning. */
    if (w->selected >= 0 && (gsize)w->selected < app->n_disks) {
        UniDisk *d = &app->disks[w->selected];
        guint64 gib = d->size_bytes / (1024ull * 1024 * 1024);
        if (gib < 20) {
            char *msg = g_strdup_printf(
                "⚠ %s is only %llu GiB — a desktop install needs ~20 GiB.",
                d->path, (unsigned long long)gib);
            gtk_label_set_text(GTK_LABEL(w->size_warning), msg);
            gtk_widget_set_visible(w->size_warning, TRUE);
            g_free(msg);
        } else {
            gtk_widget_set_visible(w->size_warning, FALSE);
        }
    }
}

static void on_fs_changed(GtkDropDown *combo, gpointer user_data)
{
    (void)combo;
    UniApp *app = user_data;
    guint idx = gtk_drop_down_get_selected(combo);
    g_free(app->root_fs);
    app->root_fs = g_strdup(idx == 1 ? "btrfs" : "ext4");
}

static void on_swap_toggled(GtkToggleButton *btn, gpointer user_data)
{
    (void)btn;
    UniApp *app = user_data;
    app->use_swap = gtk_toggle_button_get_active(btn);
    gtk_widget_set_sensitive(w->hibernate_check, app->use_swap);
}

static void on_hibernate_toggled(GtkToggleButton *btn, gpointer user_data)
{
    (void)btn;
    UniApp *app = user_data;
    app->swap_hibernate = gtk_toggle_button_get_active(btn);
}

void uni_page_disk_build(UniApp *app)
{
    w = g_new0(DiskWidgets, 1);
    w->app = app;
    w->selected = -1;

    GtkWidget *page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 16);
    gtk_widget_set_margin_top(page, 28);
    gtk_widget_set_margin_bottom(page, 28);
    gtk_widget_set_margin_start(page, 36);
    gtk_widget_set_margin_end(page, 36);

    /* Danger banner */
    w->erase_banner = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(w->erase_banner),
        "<b>The selected disk will be erased.</b> Back up anything you need first.");
    gtk_widget_add_css_class(w->erase_banner, "uni-banner-danger");
    gtk_label_set_wrap(GTK_LABEL(w->erase_banner), TRUE);
    gtk_widget_set_halign(w->erase_banner, GTK_ALIGN_START);
    gtk_box_append(GTK_BOX(page), w->erase_banner);

    /* Disk list */
    GtkWidget *scrolled = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scrolled),
                                   GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_min_content_height(
        GTK_SCROLLED_WINDOW(scrolled), 200);
    gtk_widget_set_vexpand(scrolled, TRUE);

    w->disk_list = gtk_list_box_new();
    gtk_widget_add_css_class(w->disk_list, "boxed-list");
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(w->disk_list),
                                    GTK_SELECTION_SINGLE);
    g_signal_connect(w->disk_list, "row-selected",
                     G_CALLBACK(on_disk_selected), app);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scrolled), w->disk_list);
    gtk_box_append(GTK_BOX(page), scrolled);

    w->size_warning = gtk_label_new("");
    gtk_widget_add_css_class(w->size_warning, "error");
    gtk_widget_set_halign(w->size_warning, GTK_ALIGN_START);
    gtk_widget_set_visible(w->size_warning, FALSE);
    gtk_box_append(GTK_BOX(page), w->size_warning);

    /* Options */
    GtkWidget *options = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 24);
    gtk_widget_set_halign(options, GTK_ALIGN_START);

    /* Filesystem */
    GtkWidget *fs_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *fs_label = gtk_label_new("Filesystem");
    const char *fs_choices[] = {"ext4 (safe default)", "btrfs (snapshots)", NULL};
    GtkStringList *fs_model = gtk_string_list_new(NULL);
    for (gsize i = 0; fs_choices[i]; i++)
        gtk_string_list_append(fs_model, fs_choices[i]);
    w->fs_combo = gtk_drop_down_new(G_LIST_MODEL(fs_model), NULL);
    gtk_drop_down_set_selected(GTK_DROP_DOWN(w->fs_combo), 0);
    g_signal_connect(w->fs_combo, "notify::selected",
                     G_CALLBACK(on_fs_changed), app);
    gtk_box_append(GTK_BOX(fs_box), fs_label);
    gtk_box_append(GTK_BOX(fs_box), w->fs_combo);

    /* Swap */
    w->swap_check = gtk_check_button_new_with_label("Swap partition");
    gtk_check_button_set_active(GTK_CHECK_BUTTON(w->swap_check), TRUE);
    g_signal_connect(w->swap_check, "toggled",
                     G_CALLBACK(on_swap_toggled), app);

    w->hibernate_check = gtk_check_button_new_with_label("Size swap for hibernation");
    g_signal_connect(w->hibernate_check, "toggled",
                     G_CALLBACK(on_hibernate_toggled), app);

    gtk_box_append(GTK_BOX(options), fs_box);
    gtk_box_append(GTK_BOX(options), w->swap_check);
    gtk_box_append(GTK_BOX(options), w->hibernate_check);
    gtk_box_append(GTK_BOX(page), options);

    gtk_stack_add_named(GTK_STACK(app->stack), page, "disk");
}

void uni_page_disk_enter(UniApp *app)
{
    /* (Re-)detect disks every time the page is shown. */
    GError *error = NULL;
    gsize n = 0;
    UniDisk *disks = uni_disks_detect(&n, &error);
    if (error) {
        uni_app_error_dialog(app, "Could not list disks", error->message);
        g_error_free(error);
    }
    uni_disks_free(app->disks, app->n_disks);
    app->disks = disks;
    app->n_disks = n;
    w->selected = -1;
    refresh_disk_list(app);
}

/* Accessor for ui-progress.c: which disk row is selected (-1 = none). */
int uni_disk_selected_index(UniApp *app)
{
    (void)app;
    return w ? w->selected : -1;
}

static void on_erase_confirm(GtkDialog *dlg, int response, gpointer user_data)
{
    UniApp *app = user_data;
    gtk_window_destroy(GTK_WINDOW(dlg));
    if (response == GTK_RESPONSE_OK)
        uni_app_set_page(app, UNI_PAGE_DRIVERS);
}

bool uni_page_disk_next(UniApp *app)
{
    if (w->selected < 0 || (gsize)w->selected >= app->n_disks) {
        uni_app_error_dialog(app, "No disk selected",
                             "Pick the disk to install onto.");
        return false;
    }

    UniDisk *d = &app->disks[w->selected];
    LOGI("Disk selected: %s (%s)", d->name, d->path);

    /* Confirm the erase — typed confirmation would be overkill; a
       strong modal question is enough for v1. */
    GtkWidget *dlg = gtk_message_dialog_new(
        GTK_WINDOW(app->window),
        GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
        GTK_MESSAGE_WARNING,
        GTK_BUTTONS_CANCEL,
        "Erase %s and install?", d->name);
    gtk_message_dialog_format_secondary_text(
        GTK_MESSAGE_DIALOG(dlg),
        "Everything on %s will be permanently deleted.",
        d->path);
    gtk_dialog_add_button(GTK_DIALOG(dlg), "Erase and Install", GTK_RESPONSE_OK);
    gtk_widget_add_css_class(gtk_dialog_get_widget_for_response(
        GTK_DIALOG(dlg), GTK_RESPONSE_OK), "destructive-action");

    g_signal_connect(dlg, "response", G_CALLBACK(on_erase_confirm), app);
    gtk_window_present(GTK_WINDOW(dlg));
    return false; /* navigation continues via the callback */
}
