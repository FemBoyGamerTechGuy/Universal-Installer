/*
 * Universal Linux Installer — drivers page
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Sections: GPU (open / NVIDIA latest → 390xx → 340xx / AMD extras),
 * Wi-Fi (vendor firmware; Intel first), Bluetooth, Tools. The
 * NetworkManager plugins (NetworkManager-wifi, -bluetooth, -tui) are
 * part of the base install and shown here as always-on chips.
 */

#include "app.h"
#include "../core/packages.h"
#include "../core/uni-log.h"

#include <string.h>

typedef enum {
    SECTION_GPU = 0,
    SECTION_WIFI,
    SECTION_BLUETOOTH,
    SECTION_TOOLS,
    SECTION_COUNT,
} DriverSection;

typedef struct {
    UniApp         *app;
    GtkWidget      *sections[SECTION_COUNT];
    GList          *rows;           /* DriverRow* list */
} DriversWidgets;

typedef struct {
    DriversWidgets *dw;
    gsize           catalog_index;
    GtkWidget      *check;
    GtkWidget      *note_label;
} DriverRow;

static DriversWidgets *w = NULL;

static const char *section_titles[] = {
    [SECTION_GPU]        = "Graphics",
    [SECTION_WIFI]       = "Wi-Fi  (firmware for your card — Intel cards listed first)",
    [SECTION_BLUETOOTH]  = "Bluetooth",
    [SECTION_TOOLS]      = "Handy tools",
};

static DriverSection section_for_kind(UniDriverKind kind)
{
    switch (kind) {
    case UNI_DRV_GPU_OPEN:
    case UNI_DRV_NVIDIA:
    case UNI_DRV_NVIDIA_LEGACY:
    case UNI_DRV_NVIDIA_340:
    case UNI_DRV_AMD_VULKAN:
        return SECTION_GPU;
    case UNI_DRV_WIFI_INTEL:
    case UNI_DRV_WIFI_REALTEK:
    case UNI_DRV_WIFI_BROADCOM:
    case UNI_DRV_WIFI_MEDIATEK:
    case UNI_DRV_WIFI_ATHEROS:
    case UNI_DRV_WIFI_ALL_FIRMWARE:
        return SECTION_WIFI;
    case UNI_DRV_BT_STACK:
        return SECTION_BLUETOOTH;
    case UNI_DRV_NM_TOOLS:
    default:
        return SECTION_TOOLS;
    }
}

static void on_driver_toggled(GtkToggleButton *btn, gpointer user_data)
{
    DriverRow *row = user_data;
    row->dw->app->drivers[row->catalog_index].selected =
        gtk_toggle_button_get_active(btn);

    /* GPU section: Mesa and NVIDIA proprietary are mutually exclusive. */
    UniDriverKind kind = row->dw->app->drivers[row->catalog_index].kind;
    if (gtk_toggle_button_get_active(btn) &&
        (kind == UNI_DRV_GPU_OPEN || kind == UNI_DRV_NVIDIA ||
         kind == UNI_DRV_NVIDIA_LEGACY || kind == UNI_DRV_NVIDIA_340)) {
        for (GList *l = w->rows; l; l = l->next) {
            DriverRow *other = l->data;
            UniDriverEntry *e = &row->dw->app->drivers[other->catalog_index];
            if (other != row &&
                (e->kind == UNI_DRV_GPU_OPEN || e->kind == UNI_DRV_NVIDIA ||
                 e->kind == UNI_DRV_NVIDIA_LEGACY ||
                 e->kind == UNI_DRV_NVIDIA_340)) {
                gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(other->check),
                                             FALSE);
            }
        }
    }
}

static GtkWidget *build_driver_row(DriversWidgets *dw, gsize index)
{
    UniDriverEntry *entry = &dw->app->drivers[index];

    GtkWidget *row_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_widget_set_margin_top(row_box, 6);
    gtk_widget_set_margin_bottom(row_box, 6);

    DriverRow *row = g_new0(DriverRow, 1);
    row->dw = dw;
    row->catalog_index = index;

    row->check = gtk_check_button_new();
    gtk_check_button_set_active(GTK_CHECK_BUTTON(row->check),
                                entry->recommended);
    entry->selected = entry->recommended;
    g_signal_connect(row->check, "toggled",
                     G_CALLBACK(on_driver_toggled), row);

    GtkWidget *text_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    GtkWidget *title = gtk_label_new(NULL);
    char *markup;
    if (entry->recommended)
        markup = g_markup_printf_escaped(
            "%s <span size='small' alpha='60%%'>(recommended)</span>",
            entry->display_name);
    else
        markup = g_markup_escape_text(entry->display_name, -1);
    gtk_label_set_markup(GTK_LABEL(title), markup);
    g_free(markup);
    gtk_widget_set_halign(title, GTK_ALIGN_START);

    GtkWidget *desc = gtk_label_new(entry->description);
    gtk_widget_set_halign(desc, GTK_ALIGN_START);
    gtk_widget_add_css_class(desc, "dim-label");
    gtk_label_set_wrap(GTK_LABEL(desc), TRUE);
    gtk_label_set_xalign(GTK_LABEL(desc), 0);

    row->note_label = gtk_label_new(uni_driver_note(entry->kind));
    gtk_widget_set_halign(row->note_label, GTK_ALIGN_START);
    gtk_widget_add_css_class(row->note_label, "uni-driver-note");
    gtk_label_set_wrap(GTK_LABEL(row->note_label), TRUE);
    gtk_label_set_xalign(GTK_LABEL(row->note_label), 0);

    gtk_box_append(GTK_BOX(text_box), title);
    gtk_box_append(GTK_BOX(text_box), desc);
    gtk_box_append(GTK_BOX(text_box), row->note_label);

    gtk_widget_set_hexpand(text_box, TRUE);

    gtk_box_append(GTK_BOX(row_box), row->check);
    gtk_box_append(GTK_BOX(row_box), text_box);

    dw->rows = g_list_append(dw->rows, row);
    return row_box;
}

static GtkWidget *build_section(DriversWidgets *dw, DriverSection section)
{
    GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_widget_set_hexpand(vbox, TRUE);

    GtkWidget *title = gtk_label_new(NULL);
    char *t = g_strdup_printf("<b>%s</b>", section_titles[section]);
    gtk_label_set_markup(GTK_LABEL(title), t);
    g_free(t);
    gtk_widget_set_halign(title, GTK_ALIGN_START);
    gtk_widget_add_css_class(title, "uni-section-title");
    gtk_box_append(GTK_BOX(vbox), title);

    return vbox;
}

void uni_page_drivers_build(UniApp *app)
{
    w = g_new0(DriversWidgets, 1);
    w->app = app;

    GtkWidget *page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_set_margin_top(page, 24);
    gtk_widget_set_margin_bottom(page, 24);
    gtk_widget_set_margin_start(page, 36);
    gtk_widget_set_margin_end(page, 36);

    /* Always-on chips row */
    GtkWidget *chips = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_halign(chips, GTK_ALIGN_START);
    static const char *chip_labels[] = {
        "NetworkManager-wifi", "NetworkManager-bluetooth", "NetworkManager-tui",
        "linux-firmware",
    };
    GtkWidget *chips_intro = gtk_label_new("Always installed:");
    gtk_widget_add_css_class(chips_intro, "dim-label");
    gtk_box_append(GTK_BOX(chips), chips_intro);
    for (gsize i = 0; i < G_N_ELEMENTS(chip_labels); i++) {
        GtkWidget *chip = gtk_label_new(chip_labels[i]);
        gtk_widget_add_css_class(chip, "uni-chip");
        gtk_box_append(GTK_BOX(chips), chip);
    }
    gtk_box_append(GTK_BOX(page), chips);

    GtkWidget *scrolled = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scrolled),
                                   GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(scrolled, TRUE);

    GtkWidget *viewport_content = gtk_box_new(GTK_ORIENTATION_VERTICAL, 18);

    for (int s = 0; s < SECTION_COUNT; s++) {
        w->sections[s] = build_section(w, s);
        gtk_box_append(GTK_BOX(viewport_content), w->sections[s]);
    }

    /* Rows in catalog order; WiFi section gets Intel first because the
       catalog already lists it first. */
    for (gsize i = 0; i < app->n_drivers; i++) {
        DriverSection s = section_for_kind(app->drivers[i].kind);
        gtk_box_append(GTK_BOX(w->sections[s]),
                       build_driver_row(w, i));
    }

    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scrolled),
                                  viewport_content);
    gtk_box_append(GTK_BOX(page), scrolled);

    gtk_stack_add_named(GTK_STACK(app->stack), page, "drivers");
}

void uni_page_drivers_enter(UniApp *app)
{
    (void)app;
}

bool uni_page_drivers_next(UniApp *app)
{
    /* Validate: exactly one GPU stack (Mesa counts as the default). */
    bool any_gpu = false;
    for (gsize i = 0; i < app->n_drivers; i++) {
        UniDriverEntry *e = &app->drivers[i];
        if (!e->selected)
            continue;
        if (e->kind == UNI_DRV_GPU_OPEN || e->kind == UNI_DRV_NVIDIA ||
            e->kind == UNI_DRV_NVIDIA_LEGACY || e->kind == UNI_DRV_NVIDIA_340)
            any_gpu = true;
    }
    if (!any_gpu) {
        uni_app_error_dialog(app, "Pick a graphics driver",
            "Choose the open Mesa driver (works everywhere) or one of the "
            "NVIDIA options. You can change this later.");
        return false;
    }

    /* Moving on = switch to the progress page and start the install. */
    uni_app_set_page(app, UNI_PAGE_PROGRESS);
    uni_page_progress_start(app);
    return false; /* navigation already handled above */
}
