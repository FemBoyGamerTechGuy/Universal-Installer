/*
 * Universal Linux Installer — Wi-Fi page
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Design decision from the project brief: the installer does NOT
 * auto-probe the Wi-Fi card. It lists networks, lets the user pick one
 * (Intel-first firmware ordering is applied on the Drivers page), and
 * connects via NetworkManager. The required plugins
 * (NetworkManager-wifi, NetworkManager-bluetooth, NetworkManager-tui)
 * are installed into the TARGET system regardless, so even a minimal
 * install has working Wi-Fi out of the box.
 */

#include "app.h"
#include "../core/network.h"
#include "../core/uni-log.h"

#include <string.h>

typedef struct {
    UniApp    *app;
    GtkWidget *list_box;
    GtkWidget *spinner;
    GtkWidget *status;
    GtkWidget *password_entry;
    GtkWidget *password_row;
    GtkWidget *refresh_button;
    char      *selected_ssid;
    char      *password;       /* taken from the entry when connecting */
    bool       connecting;
} WifiWidgets;

static WifiWidgets *w = NULL;

/* Row widget in the network list. */
typedef struct {
    WifiWidgets    *w;
    char           *ssid;
    int             strength;
    bool            secured;
    GtkWidget      *row;
    GtkCheckButton *check;
} WifiRow;

static void wifi_row_free(WifiRow *r)
{
    g_free(r->ssid);
    g_free(r);
}

static void on_row_activated(GtkListBox *box, GtkListBoxRow *row,
                             gpointer user_data)
{
    (void)box; (void)user_data;
    WifiRow *data = g_object_get_data(G_OBJECT(row), "wifi-row");
    if (!data)
        return;

    w->selected_ssid = g_strdup(data->ssid);
    gtk_widget_set_visible(w->password_row, data->secured);
    if (data->secured)
        gtk_widget_grab_focus(w->password_entry);
}

static GtkWidget *signal_icon(int strength)
{
    const char *icon = "network-wireless-signal-none-symbolic";
    if (strength >= 80)      icon = "network-wireless-signal-excellent-symbolic";
    else if (strength >= 60) icon = "network-wireless-signal-good-symbolic";
    else if (strength >= 40) icon = "network-wireless-signal-ok-symbolic";
    else if (strength > 0)   icon = "network-wireless-signal-weak-symbolic";
    return gtk_image_new_from_icon_name(icon);
}

static void wifi_append_network(const UniWifiNetwork *net)
{
    WifiRow *r = g_new0(WifiRow, 1);
    r->w = w;
    r->ssid = g_strdup(net->ssid);
    r->strength = net->strength;
    r->secured = net->secured;

    GtkWidget *row = gtk_list_box_row_new();
    r->row = row;

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_widget_set_margin_top(box, 8);
    gtk_widget_set_margin_bottom(box, 8);
    gtk_widget_set_margin_start(box, 10);
    gtk_widget_set_margin_end(box, 10);

    gtk_box_append(GTK_BOX(box), signal_icon(net->strength));

    GtkWidget *name = gtk_label_new(net->ssid);
    gtk_widget_set_hexpand(name, TRUE);
    gtk_widget_set_halign(name, GTK_ALIGN_START);
    gtk_box_append(GTK_BOX(box), name);

    if (net->connected) {
        GtkWidget *badge = gtk_label_new("connected");
        gtk_widget_add_css_class(badge, "uni-badge-green");
        gtk_box_append(GTK_BOX(box), badge);
    }
    if (net->secured) {
        gtk_box_append(GTK_BOX(box),
            gtk_image_new_from_icon_name("network-wireless-encrypted-symbolic"));
    }

    GtkWidget *pct = gtk_label_new(NULL);
    char *pct_txt = g_strdup_printf("%d%%", net->strength);
    gtk_label_set_text(GTK_LABEL(pct), pct_txt);
    gtk_widget_add_css_class(pct, "dim-label");
    g_free(pct_txt);
    gtk_box_append(GTK_BOX(box), pct);

    gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), box);
    g_object_set_data_full(G_OBJECT(row), "wifi-row", r,
                           (GDestroyNotify)wifi_row_free);

    gtk_list_box_append(GTK_LIST_BOX(w->list_box), row);
}

/* Scan in a worker thread, then populate on the main thread. */
typedef struct {
    WifiWidgets *w;
    UniWifiScan *scan;
    GError      *error;
} ScanResult;

static gboolean scan_populate(gpointer user_data)
{
    ScanResult *res = user_data;
    WifiWidgets *widgets = res->w;

    gtk_spinner_stop(GTK_SPINNER(widgets->spinner));
    gtk_widget_set_visible(widgets->spinner, FALSE);
    gtk_widget_set_sensitive(widgets->refresh_button, TRUE);

    /* Clear old rows. */
    GtkListBoxRow *child;
    while ((child = gtk_list_box_get_row_at_index(
                        GTK_LIST_BOX(widgets->list_box), 0)) != NULL)
        gtk_list_box_remove(GTK_LIST_BOX(widgets->list_box),
                            GTK_WIDGET(child));

    if (res->error) {
        gtk_label_set_text(GTK_LABEL(widgets->status), res->error->message);
        gtk_widget_add_css_class(widgets->status, "error");
    } else if (res->scan && res->scan->n == 0) {
        gtk_label_set_text(GTK_LABEL(widgets->status),
            "No networks found. Check the Wi-Fi switch / Fn key.");
    } else if (res->scan) {
        char *msg = g_strdup_printf("%zu network%s found — pick yours",
                                    res->scan->n,
                                    res->scan->n == 1 ? "" : "s");
        gtk_label_set_text(GTK_LABEL(widgets->status), msg);
        g_free(msg);
        gtk_widget_remove_css_class(widgets->status, "error");
        for (gsize i = 0; i < res->scan->n; i++)
            wifi_append_network(&res->scan->networks[i]);
    }

    g_clear_pointer(&res->scan, uni_wifi_scan_free);
    g_clear_error(&res->error);
    g_free(res);
    return G_SOURCE_REMOVE;
}

static gpointer scan_thread(gpointer user_data)
{
    ScanResult *res = g_new0(ScanResult, 1);
    res->w = user_data;
    res->scan = uni_wifi_scan(NULL, &res->error);
    g_idle_add(scan_populate, res);
    return NULL;
}

static void start_scan(WifiWidgets *widgets)
{
    gtk_widget_set_visible(widgets->spinner, TRUE);
    gtk_spinner_start(GTK_SPINNER(widgets->spinner));
    gtk_widget_set_sensitive(widgets->refresh_button, FALSE);
    gtk_label_set_text(GTK_LABEL(widgets->status), "Scanning…");

    g_thread_unref(g_thread_new("wifi-scan", scan_thread, widgets));
}

static void on_refresh_clicked(GtkButton *btn, gpointer user_data)
{
    (void)btn; (void)user_data;
    start_scan(w);
}

static void on_password_activate(GtkEntry *entry, gpointer user_data)
{
    (void)entry; (void)user_data;
    /* Pressing Enter in the password field: nothing to do yet; the
       header "Continue" button performs the connection. */
}

static void on_eye_toggled(GtkToggleButton *btn, gpointer user_data)
{
    (void)user_data;
    gtk_entry_set_visibility(GTK_ENTRY(w->password_entry),
                             gtk_toggle_button_get_active(btn));
}

void uni_page_wifi_build(UniApp *app)
{
    w = g_new0(WifiWidgets, 1);
    w->app = app;

    GtkWidget *page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 16);
    gtk_widget_set_margin_top(page, 28);
    gtk_widget_set_margin_bottom(page, 28);
    gtk_widget_set_margin_start(page, 36);
    gtk_widget_set_margin_end(page, 36);

    /* Explanation card */
    GtkWidget *card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_widget_add_css_class(card, "card");
    gtk_widget_add_css_class(card, "uni-info-card");
    GtkWidget *card_title = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(card_title),
        "<b>Connect to Wi-Fi</b>");
    gtk_widget_set_halign(card_title, GTK_ALIGN_START);
    GtkWidget *card_body = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(card_body),
        "Pick your network below. We don't guess your hardware — you choose.\n"
        "The Wi-Fi, Bluetooth and <i>nmtui</i> support are installed into the "
        "new system automatically, so Wi-Fi works on first boot even on a "
        "minimal install.");
    gtk_label_set_wrap(GTK_LABEL(card_body), TRUE);
    gtk_label_set_xalign(GTK_LABEL(card_body), 0);
    gtk_widget_set_halign(card_body, GTK_ALIGN_START);
    gtk_box_append(GTK_BOX(card), card_title);
    gtk_box_append(GTK_BOX(card), card_body);
    gtk_box_append(GTK_BOX(page), card);

    /* Toolbar */
    GtkWidget *toolbar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    w->status = gtk_label_new("Scanning…");
    gtk_widget_set_hexpand(w->status, TRUE);
    gtk_widget_set_halign(w->status, GTK_ALIGN_START);
    w->spinner = gtk_spinner_new();
    w->refresh_button = gtk_button_new_from_icon_name(
        "view-refresh-symbolic");
    gtk_widget_set_tooltip_text(w->refresh_button, "Rescan networks");
    g_signal_connect(w->refresh_button, "clicked",
                     G_CALLBACK(on_refresh_clicked), NULL);
    gtk_box_append(GTK_BOX(toolbar), w->spinner);
    gtk_box_append(GTK_BOX(toolbar), w->status);
    gtk_box_append(GTK_BOX(toolbar), w->refresh_button);
    gtk_box_append(GTK_BOX(page), toolbar);

    /* Network list */
    GtkWidget *scrolled = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scrolled),
                                   GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_min_content_height(
        GTK_SCROLLED_WINDOW(scrolled), 240);
    gtk_widget_set_hexpand(scrolled, TRUE);
    gtk_widget_set_vexpand(scrolled, TRUE);

    w->list_box = gtk_list_box_new();
    gtk_widget_add_css_class(w->list_box, "boxed-list");
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(w->list_box),
                                    GTK_SELECTION_SINGLE);
    g_signal_connect(w->list_box, "row-activated",
                     G_CALLBACK(on_row_activated), NULL);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scrolled), w->list_box);
    gtk_box_append(GTK_BOX(page), scrolled);

    /* Password row (hidden until a secured network is picked) */
    w->password_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    GtkWidget *pw_label = gtk_label_new("Password");
    w->password_entry = gtk_entry_new();
    gtk_entry_set_visibility(GTK_ENTRY(w->password_entry), FALSE);
    gtk_entry_set_input_purpose(GTK_ENTRY(w->password_entry),
                                GTK_INPUT_PURPOSE_PASSWORD);
    gtk_widget_set_hexpand(w->password_entry, TRUE);
    g_signal_connect(w->password_entry, "activate",
                     G_CALLBACK(on_password_activate), NULL);
    GtkWidget *eye = gtk_toggle_button_new();
    gtk_button_set_icon_name(GTK_BUTTON(eye), "eye-open-symbolic");
    g_signal_connect(eye, "toggled", G_CALLBACK(on_eye_toggled), NULL);
    gtk_box_append(GTK_BOX(w->password_row), pw_label);
    gtk_box_append(GTK_BOX(w->password_row), w->password_entry);
    gtk_box_append(GTK_BOX(w->password_row), eye);
    gtk_widget_set_visible(w->password_row, FALSE);
    gtk_box_append(GTK_BOX(page), w->password_row);

    gtk_stack_add_named(GTK_STACK(app->stack), page, "wifi");
}

void uni_page_wifi_enter(UniApp *app)
{
    (void)app;
    if (w)
        start_scan(w);
}

/* Data for the async "connect failed, continue?" dialog. */
typedef struct {
    UniApp *app;
    char   *ssid;
    char   *message;
} WifiConnectFail;

static void on_connect_fail_response(GtkDialog *dlg, int response,
                                     gpointer user_data)
{
    WifiConnectFail *data = user_data;
    UniApp *app = data->app;
    gtk_window_destroy(GTK_WINDOW(dlg));

    if (response == GTK_RESPONSE_YES) {
        /* User said "continue anyway" (likely on wired): move on. */
        g_free(data->ssid);
        g_free(data->message);
        g_free(data);
        uni_app_set_page(app, UNI_PAGE_DISK);
        return;
    }

    /* Stay on the Wi-Fi page to retry. */
    g_free(data->ssid);
    g_free(data->message);
    g_free(data);
}

bool uni_page_wifi_next(UniApp *app)
{
    if (!w->selected_ssid) {
        /* No network picked: skip (maybe wired). */
        return true;
    }

    const char *pw = gtk_editable_get_text(GTK_EDITABLE(w->password_entry));
    GError *error = NULL;

    uni_app_set_busy(app, true);
    gtk_label_set_text(GTK_LABEL(w->status), "Connecting…");

    bool ok = uni_wifi_connect(NULL, w->selected_ssid, pw, &error);
    uni_app_set_busy(app, false);

    if (ok) {
        g_free(app->wifi_ssid);
        app->wifi_ssid = g_strdup(w->selected_ssid);
        gtk_label_set_text(GTK_LABEL(w->status),
                           "Connected — packages will download fast now.");
        return true;
    }

    /* Failure: warn, let the user retry or continue (wired users). */
    WifiConnectFail *fail = g_new(WifiConnectFail, 1);
    fail->app = app;
    fail->ssid = g_strdup(w->selected_ssid);
    fail->message = g_strdup(error ? error->message : "unknown error");
    g_clear_error(&error);

    GtkWidget *dlg = gtk_message_dialog_new(
        GTK_WINDOW(app->window),
        GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
        GTK_MESSAGE_WARNING,
        GTK_BUTTONS_YES_NO,
        "Could not connect to '%s'. Continue anyway?", fail->ssid);
    gtk_message_dialog_format_secondary_text(
        GTK_MESSAGE_DIALOG(dlg),
        "%s\n\nIf you are on wired internet, continuing is fine.",
        fail->message);
    g_signal_connect(dlg, "response",
                     G_CALLBACK(on_connect_fail_response), fail);
    gtk_window_present(GTK_WINDOW(dlg));
    return false; /* navigation continues via the dialog callback */
}
