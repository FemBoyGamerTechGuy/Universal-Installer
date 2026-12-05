/*
 * Universal Linux Installer — GTK4 application shell implementation
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "app.h"
#include "../core/uni-log.h"
#include "../core/uni-utils.h"

#include <string.h>

/* ------------------------------------------------------------------ */
/* Construction                                                        */
/* ------------------------------------------------------------------ */

UniApp *uni_app_new(GtkApplication *gtk_app)
{
    UniApp *app = g_new0(UniApp, 1);
    app->gtk_app = gtk_app;
    app->distro = UNI_DISTRO_FEDORA;   /* Fedora first, per project goal */
    app->disk_index = -1;
    app->root_fs = g_strdup("ext4");
    app->use_swap = true;
    app->install_desktop = true;
    app->kernel = UNI_KERNEL_DISTRO;
    app->drivers = uni_drivers_catalog(&app->n_drivers);

    app->timezone = g_strdup("UTC");
    app->locale = g_strdup("en_US.UTF-8");
    app->keyboard = g_strdup("us");

    return app;
}

void uni_app_free(UniApp *app)
{
    if (!app)
        return;
    g_free(app->release);
    g_free(app->username);
    g_free(app->fullname);
    g_free(app->hostname);
    g_free(app->password);
    g_free(app->timezone);
    g_free(app->locale);
    g_free(app->keyboard);
    g_free(app->root_fs);
    g_free(app->wifi_ssid);
    uni_disks_free(app->disks, app->n_disks);
    uni_drivers_free(app->drivers);
    uni_install_config_clear(&app->config);
    g_free(app->install_error);
    g_free(app);
}

const UniDistro *uni_app_distro(UniApp *app)
{
    return uni_distro_get(app->distro);
}

/* ------------------------------------------------------------------ */
/* Accent colour per distro                                            */
/* ------------------------------------------------------------------ */

void uni_app_apply_accent(UniApp *app)
{
    const UniDistro *d = uni_app_distro(app);
    GdkRGBA accent;
    if (!gdk_rgba_parse(&accent, d->accent_hex))
        gdk_rgba_parse(&accent, "#51A2DA");

    GtkCssProvider *provider = gtk_css_provider_new();
    char *css = g_strdup_printf(
        "@define-color uni_accent %s;\n"
        "@define-color uni_accent_dark shade(%s, 0.8);\n"
        "accent { color: %s; }\n"
        "button.suggested-action {\n"
        "  background: %s;\n"
        "  border-color: shade(%s, 0.85);\n"
        "}\n"
        "button.suggested-action:hover { background: shade(%s, 1.1); }\n"
        "button.suggested-action:disabled { opacity: 0.5; }\n",
        d->accent_hex, d->accent_hex,
        d->accent_hex,
        d->accent_hex, d->accent_hex,
        d->accent_hex);

    gtk_css_provider_load_from_string(provider, css);
    gtk_style_context_add_provider_for_display(
        gdk_display_get_default(),
        GTK_STYLE_PROVIDER(provider),
        GTK_STYLE_PROVIDER_PRIORITY_APPLICATION + 1);
    g_object_unref(provider);
    g_free(css);
}

/* ------------------------------------------------------------------ */
/* Dialogs                                                             */
/* ------------------------------------------------------------------ */

void uni_app_error_dialog(UniApp *app, const char *title, const char *msg)
{
    GtkWidget *dlg = gtk_message_dialog_new(
        GTK_WINDOW(app->window),
        GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
        GTK_MESSAGE_ERROR, GTK_BUTTONS_CLOSE,
        "%s", title);
    gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(dlg), "%s", msg);
    gtk_window_present(GTK_WINDOW(dlg));
    g_signal_connect(dlg, "response", G_CALLBACK(gtk_window_destroy), NULL);
}

void uni_app_info_dialog(UniApp *app, const char *title, const char *msg)
{
    GtkWidget *dlg = gtk_message_dialog_new(
        GTK_WINDOW(app->window),
        GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
        GTK_MESSAGE_INFO, GTK_BUTTONS_OK,
        "%s", title);
    gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(dlg), "%s", msg);
    gtk_window_present(GTK_WINDOW(dlg));
    g_signal_connect(dlg, "response", G_CALLBACK(gtk_window_destroy), NULL);
}

/* ------------------------------------------------------------------ */
/* Navigation                                                          */
/* ------------------------------------------------------------------ */

void uni_app_set_busy(UniApp *app, bool busy)
{
    gtk_widget_set_sensitive(app->back_button, !busy);
    gtk_widget_set_sensitive(app->next_button, !busy);
}

static void on_back_clicked(GtkButton *btn, gpointer user_data)
{
    (void)btn;
    UniApp *app = user_data;
    if (app->page > UNI_PAGE_WELCOME && app->page < UNI_PAGE_PROGRESS)
        uni_app_set_page(app, app->page - 1);
}

static void on_next_clicked(GtkButton *btn, gpointer user_data)
{
    (void)btn;
    UniApp *app = user_data;

    bool ok = true;
    switch (app->page) {
    case UNI_PAGE_WELCOME:  ok = uni_page_welcome_next(app);  break;
    case UNI_PAGE_ACCOUNT:  ok = uni_page_account_next(app);  break;
    case UNI_PAGE_WIFI:     ok = uni_page_wifi_next(app);     break;
    case UNI_PAGE_DISK:     ok = uni_page_disk_next(app);     break;
    case UNI_PAGE_DRIVERS:  ok = uni_page_drivers_next(app);  break;
    default: break;
    }
    if (!ok)
        return;

    if (app->page < UNI_PAGE_PROGRESS)
        uni_app_set_page(app, app->page + 1);
}

void uni_app_set_page(UniApp *app, UniPageId page)
{
    g_return_if_fail(page >= UNI_PAGE_WELCOME && page < UNI_PAGE_COUNT);
    app->page = page;

    const char *names[] = {
        [UNI_PAGE_WELCOME]  = "welcome",
        [UNI_PAGE_ACCOUNT]  = "account",
        [UNI_PAGE_WIFI]     = "wifi",
        [UNI_PAGE_DISK]     = "disk",
        [UNI_PAGE_DRIVERS]  = "drivers",
        [UNI_PAGE_PROGRESS] = "progress",
    };
    gtk_stack_set_visible_child_name(GTK_STACK(app->stack), names[page]);

    /* Entering a page may refresh its data. */
    switch (page) {
    case UNI_PAGE_ACCOUNT: uni_page_account_enter(app); break;
    case UNI_PAGE_WIFI:    uni_page_wifi_enter(app);    break;
    case UNI_PAGE_DISK:    uni_page_disk_enter(app);    break;
    case UNI_PAGE_DRIVERS: uni_page_drivers_enter(app); break;
    default: break;
    }

    static const char *titles[] = {
        [UNI_PAGE_WELCOME]  = "Welcome",
        [UNI_PAGE_ACCOUNT]  = "Your Account",
        [UNI_PAGE_WIFI]     = "Wi-Fi",
        [UNI_PAGE_DISK]     = "Storage",
        [UNI_PAGE_DRIVERS]  = "Drivers & Firmware",
        [UNI_PAGE_PROGRESS] = "Installing",
    };
    static const char *subtitles[] = {
        [UNI_PAGE_WELCOME]  = "Choose the Linux distribution to install",
        [UNI_PAGE_ACCOUNT]  = "Who will use this computer?",
        [UNI_PAGE_WIFI]     = "Connect now so packages can download",
        [UNI_PAGE_DISK]     = "Where should we install?",
        [UNI_PAGE_DRIVERS]  = "Pick the drivers to preinstall — Wi-Fi works out of the box",
        [UNI_PAGE_PROGRESS] = "Grab a coffee, this takes a few minutes",
    };
    gtk_label_set_text(GTK_LABEL(app->title_label), titles[page]);
    gtk_label_set_text(GTK_LABEL(app->subtitle_label), subtitles[page]);

    uni_app_refresh_nav(app);
}

void uni_app_refresh_nav(UniApp *app)
{
    gtk_widget_set_visible(app->back_button, app->page > UNI_PAGE_WELCOME &&
                                              app->page < UNI_PAGE_PROGRESS);
    const char *next_label = "Continue";
    if (app->page == UNI_PAGE_DRIVERS)
        next_label = "Install!";
    else if (app->page == UNI_PAGE_WIFI)
        next_label = "Skip, use wired";
    gtk_button_set_label(GTK_BUTTON(app->next_button), next_label);
    gtk_widget_set_visible(app->next_button, app->page < UNI_PAGE_PROGRESS);
}

/* ------------------------------------------------------------------ */
/* Window                                                              */
/* ------------------------------------------------------------------ */

static void on_window_close(GtkWidget *widget, gpointer user_data)
{
    (void)widget;
    UniApp *app = user_data;
    if (app->worker) {
        /* Install in flight: ask before quitting. */
        GtkWidget *dlg = gtk_message_dialog_new(
            GTK_WINDOW(app->window),
            GTK_DIALOG_MODAL,
            GTK_MESSAGE_QUESTION,
            GTK_BUTTONS_YES_NO,
            "Installation is running. Quit anyway?");
        gtk_message_dialog_format_secondary_text(
            GTK_MESSAGE_DIALOG(dlg),
            "Quitting now will leave the target disk in an unusable state.");
        gtk_window_present(GTK_WINDOW(dlg));
        g_signal_connect(dlg, "response", G_CALLBACK(gtk_window_destroy), NULL);
        /* Prevent the close. */
        g_signal_stop_emission_by_name(app->window, "close-request");
    }
}

GtkWidget *uni_app_build_window(UniApp *app)
{
    app->window = gtk_application_window_new(app->gtk_app);
    gtk_window_set_title(GTK_WINDOW(app->window), "Universal Linux Installer");
    gtk_window_set_default_size(GTK_WINDOW(app->window), 980, 680);

    /* Header bar with distro title. */
    app->header = gtk_header_bar_new();
    gtk_widget_add_css_class(app->header, "flat");

    GtkWidget *title_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    app->title_label = gtk_label_new("");
    gtk_widget_add_css_class(app->title_label, "title");
    gtk_widget_add_css_class(app->title_label, "uni-title");
    app->subtitle_label = gtk_label_new("");
    gtk_widget_add_css_class(app->subtitle_label, "subtitle");
    gtk_widget_add_css_class(app->subtitle_label, "uni-subtitle");
    gtk_widget_set_halign(app->title_label, GTK_ALIGN_START);
    gtk_widget_set_halign(app->subtitle_label, GTK_ALIGN_START);
    gtk_box_append(GTK_BOX(title_box), app->title_label);
    gtk_box_append(GTK_BOX(title_box), app->subtitle_label);
    gtk_header_bar_set_title_widget(GTK_HEADER_BAR(app->header), title_box);
    gtk_header_bar_set_show_title_buttons(GTK_HEADER_BAR(app->header), TRUE);

    /* Back button on the left. */
    app->back_button = gtk_button_new_from_icon_name("go-previous-symbolic");
    gtk_widget_set_tooltip_text(app->back_button, "Back");
    gtk_header_bar_pack_start(GTK_HEADER_BAR(app->header), app->back_button);
    g_signal_connect(app->back_button, "clicked", G_CALLBACK(on_back_clicked), app);

    /* Next button on the right. */
    app->next_button = gtk_button_new_with_label("Continue");
    gtk_widget_add_css_class(app->next_button, "suggested-action");
    gtk_widget_add_css_class(app->next_button, "uni-next");
    gtk_header_bar_pack_end(GTK_HEADER_BAR(app->header), app->next_button);
    g_signal_connect(app->next_button, "clicked", G_CALLBACK(on_next_clicked), app);

    gtk_window_set_titlebar(GTK_WINDOW(app->window), app->header);

    /* Page stack. */
    app->stack = gtk_stack_new();
    gtk_stack_set_transition_type(GTK_STACK(app->stack),
                                  GTK_STACK_TRANSITION_TYPE_SLIDE_LEFT_RIGHT);
    gtk_window_set_child(GTK_WINDOW(app->window), app->stack);

    g_signal_connect(app->window, "close-request",
                     G_CALLBACK(on_window_close), app);

    /* Build all pages. */
    uni_page_welcome_build(app);
    uni_page_account_build(app);
    uni_page_wifi_build(app);
    uni_page_disk_build(app);
    uni_page_drivers_build(app);
    uni_page_progress_build(app);

    uni_app_set_page(app, UNI_PAGE_WELCOME);
    return app->window;
}
