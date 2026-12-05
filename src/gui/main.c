/*
 * Universal Linux Installer — GUI entry point
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "app.h"
#include "../core/uni-log.h"
#include "../core/uni-utils.h"

#include <glib/gstdio.h>
#include <locale.h>
#include <stdlib.h>
#include <string.h>

static UniApp *app = NULL;

static void load_global_css(void)
{
    /* The bundled stylesheet. */
    GtkCssProvider *provider = gtk_css_provider_new();
    gtk_css_provider_load_from_resource(provider,
        "/org/universalinstaller/css/style.css");
    gtk_style_context_add_provider_for_display(
        gdk_display_get_default(),
        GTK_STYLE_PROVIDER(provider),
        GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(provider);
}

static void on_activate(GtkApplication *gtk_app, gpointer user_data)
{
    (void)user_data;

    /* Root check — the GUI must run as root to install, but allow a
       read-only preview without root for development and theming. */
    bool is_root = uni_am_root();
    if (!is_root) {
        uni_log(UNI_LOG_WARN,
                "Not running as root — the installer will refuse to "
                "actually install (preview mode only).");
    }

    app = uni_app_new(gtk_app);
    load_global_css();
    uni_app_apply_accent(app);

    uni_app_build_window(app);

    if (!is_root) {
        /* Show a banner warning about preview mode. */
        GtkWidget *banner = gtk_label_new(NULL);
        gtk_label_set_markup(GTK_LABEL(banner),
            "<b>Preview mode</b> — running without root. "
            "You can explore the installer, but installing needs root.");
        gtk_widget_add_css_class(banner, "uni-banner");
        GtkWidget *box = gtk_window_get_child(GTK_WINDOW(app->window));
        if (GTK_IS_BOX(box)) {
            GtkWidget *outer = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
            gtk_box_prepend(GTK_BOX(outer), banner);
            gtk_box_append(GTK_BOX(outer), box);
            gtk_window_set_child(GTK_WINDOW(app->window), outer);
        }
    }

    gtk_window_present(GTK_WINDOW(app->window));
}

int main(int argc, char **argv)
{
    setlocale(LC_ALL, "");

    /* Log to /tmp during development, or /var/log when root. */
    const char *log_path = uni_am_root()
        ? "/var/log/universal-installer.log"
        : "/tmp/universal-installer.log";
    uni_log_init(log_path);

    GtkApplication *gtk_app = gtk_application_new(
        "org.universalinstaller.desktop", G_APPLICATION_NON_UNIQUE);
    g_signal_connect(gtk_app, "activate", G_CALLBACK(on_activate), NULL);

    int status = g_application_run(G_APPLICATION(gtk_app), argc, argv);

    uni_app_free(app);
    g_object_unref(gtk_app);
    uni_log_close();
    return status;
}
