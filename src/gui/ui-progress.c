/*
 * Universal Linux Installer — progress page & install worker
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "app.h"
#include "../core/network.h"
#include "../core/uni-log.h"
#include "../core/uni-utils.h"

#include <string.h>

typedef struct {
    UniApp    *app;
    GtkWidget *progress_bar;
    GtkWidget *phase_label;
    GtkWidget *log_view;
    GtkTextBuffer *log_buffer;
    GtkWidget *spinner;
    GtkWidget *done_box;
    GtkWidget *error_label;
    GtkWidget *reboot_button;
    GtkWidget *cancel_button;
} ProgressWidgets;

static ProgressWidgets *w = NULL;

/* ------------------------------------------------------------------ */
/* Log streaming into the on-screen console                            */
/* ------------------------------------------------------------------ */

typedef struct {
    ProgressWidgets *w;
    char            *line;
} LogLineMsg;

static gboolean append_log_idle(gpointer user_data)
{
    LogLineMsg *msg = user_data;
    GtkTextIter end;
    gtk_text_buffer_get_end_iter(msg->w->log_buffer, &end);
    gtk_text_buffer_insert(msg->w->log_buffer, &end, msg->line, -1);
    gtk_text_buffer_insert(msg->w->log_buffer, &end, "\n", 1);
    gtk_text_view_scroll_to_mark(GTK_TEXT_VIEW(msg->w->log_view),
        gtk_text_buffer_get_insert(msg->w->log_buffer),
        0.0, FALSE, 0.0, 0.0);
    g_free(msg->line);
    g_free(msg);
    return G_SOURCE_REMOVE;
}

static void on_log_line(const char *line, gpointer user_data)
{
    ProgressWidgets *widgets = user_data;
    LogLineMsg *msg = g_new(LogLineMsg, 1);
    msg->w = widgets;
    msg->line = g_strdup_printf("%s", line);
    g_idle_add(append_log_idle, msg);
}

/* ------------------------------------------------------------------ */
/* Progress reporting                                                  */
/* ------------------------------------------------------------------ */

typedef struct {
    ProgressWidgets *w;
    int    percent;
    char  *message;
} ProgressMsg;

static gboolean progress_idle(gpointer user_data)
{
    ProgressMsg *msg = user_data;
    gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(msg->w->progress_bar),
                                  msg->percent / 100.0);
    char *pct = g_strdup_printf("%d%%", msg->percent);
    gtk_progress_bar_set_text(GTK_PROGRESS_BAR(msg->w->progress_bar), pct);
    g_free(pct);
    gtk_label_set_text(GTK_LABEL(msg->w->phase_label), msg->message);
    g_free(msg->message);
    g_free(msg);
    return G_SOURCE_REMOVE;
}

static void on_progress(int percent, const char *message, gpointer user)
{
    ProgressWidgets *widgets = user;
    ProgressMsg *msg = g_new(ProgressMsg, 1);
    msg->w = widgets;
    msg->percent = percent;
    msg->message = g_strdup(message);
    g_idle_add(progress_idle, msg);
}

/* ------------------------------------------------------------------ */
/* Worker                                                              */
/* ------------------------------------------------------------------ */

typedef struct {
    ProgressWidgets *w;
    bool  ok;
    char *error;
} InstallFinishedMsg;

static gboolean install_finished_idle(gpointer user_data)
{
    InstallFinishedMsg *msg = user_data;
    ProgressWidgets *widgets = msg->w;
    UniApp *app = widgets->app;

    gtk_spinner_stop(GTK_SPINNER(widgets->spinner));
    gtk_widget_set_visible(widgets->spinner, FALSE);
    gtk_widget_set_sensitive(widgets->cancel_button, FALSE);

    if (msg->ok) {
        gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(widgets->progress_bar), 1.0);
        gtk_progress_bar_set_text(GTK_PROGRESS_BAR(widgets->progress_bar), "100%");
        gtk_label_set_text(GTK_LABEL(widgets->phase_label),
                           "Installation complete!");
        gtk_widget_set_visible(widgets->done_box, TRUE);
        GtkWidget *done_text = gtk_label_new(NULL);
        gtk_label_set_markup(GTK_LABEL(done_text),
            "<span size='20000' weight='bold'>✓ All done!</span>\n"
            "Reboot into your new system. Wi-Fi, Bluetooth and your "
            "drivers are ready from the first boot.");
        gtk_label_set_justify(GTK_LABEL(done_text), GTK_JUSTIFY_CENTER);
        gtk_box_append(GTK_BOX(widgets->done_box), done_text);
    } else {
        gtk_label_set_text(GTK_LABEL(widgets->phase_label),
                           "Installation failed");
        gtk_widget_add_css_class(widgets->phase_label, "error");
        char *err = g_strdup_printf("Error: %s", msg->error);
        gtk_label_set_text(GTK_LABEL(widgets->error_label), err);
        g_free(err);
        gtk_widget_set_visible(widgets->error_label, TRUE);
    }

    g_free(msg->error);
    g_free(msg);
    app->worker = NULL;
    return G_SOURCE_REMOVE;
}

static gpointer install_thread(gpointer user_data)
{
    ProgressWidgets *widgets = user_data;
    UniApp *app = widgets->app;

    GError *error = NULL;
    bool ok = uni_install_run(&app->config, &error);

    InstallFinishedMsg *msg = g_new(InstallFinishedMsg, 1);
    msg->w = widgets;
    msg->ok = ok;
    msg->error = error ? g_strdup(error->message) : NULL;
    g_clear_error(&error);
    g_idle_add(install_finished_idle, msg);
    return NULL;
}

void uni_page_progress_start(UniApp *app)
{
    /* Assemble the install config from everything the user chose. */
    uni_install_config_clear(&app->config);
    app->config.distro = app->distro;
    app->config.release = g_strdup(app->release); /* NULL = auto-latest */
    app->config.username = g_strdup(app->username);
    app->config.fullname = g_strdup(app->fullname);
    app->config.hostname = g_strdup(app->hostname);
    app->config.password = g_strdup(app->password);
    app->config.timezone = g_strdup(app->timezone);
    app->config.locale = g_strdup(app->locale);
    app->config.keyboard = g_strdup(app->keyboard);
    app->config.install_desktop = app->install_desktop;
    app->config.kernel = app->kernel;
    app->config.drivers = uni_drivers_catalog(&app->config.n_drivers);
    /* Copy selection state. */
    for (gsize i = 0; i < app->n_drivers && i < app->config.n_drivers; i++)
        app->config.drivers[i].selected = app->drivers[i].selected;

    /* Disk plan: mirror the disk page's selection before building it. */
    extern int uni_disk_selected_index(UniApp *app);
    app->disk_index = uni_disk_selected_index(app);
    app->config.disk_plan.disk = (app->disk_index >= 0 &&
                                  (gsize)app->disk_index < app->n_disks)
                                     ? &app->disks[app->disk_index] : NULL;
    app->config.disk_plan.erase_disk = true;
    app->config.disk_plan.mount_root_fs = g_strdup(app->root_fs);
    app->config.disk_plan.swap = app->use_swap;
    app->config.disk_plan.hibernation = app->swap_hibernate;
    app->config.progress_cb = on_progress;
    app->config.progress_user = w;
    app->config.cancel = &app->cancel_flag;

    uni_log_set_line_callback(on_log_line, w);

    gtk_widget_set_visible(w->spinner, TRUE);
    gtk_spinner_start(GTK_SPINNER(w->spinner));

    app->cancel_flag = false;
    app->worker = g_thread_new("uni-install", install_thread, app);
}

static void on_reboot_clicked(GtkButton *btn, gpointer user_data)
{
    (void)btn; (void)user_data;
    const char *argv[] = {"systemctl", "reboot", NULL};
    g_spawn_async(NULL, (char **)argv, NULL, G_SPAWN_SEARCH_PATH,
                  NULL, NULL, NULL, NULL);
}

static void on_cancel_clicked(GtkButton *btn, gpointer user_data)
{
    (void)btn;
    UniApp *app = user_data;
    app->cancel_flag = true;
    gtk_label_set_text(GTK_LABEL(w->phase_label), "Cancelling…");
    gtk_widget_set_sensitive(GTK_WIDGET(btn), FALSE);
}

void uni_page_progress_build(UniApp *app)
{
    w = g_new0(ProgressWidgets, 1);
    w->app = app;

    GtkWidget *page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 16);
    gtk_widget_set_margin_top(page, 28);
    gtk_widget_set_margin_bottom(page, 28);
    gtk_widget_set_margin_start(page, 36);
    gtk_widget_set_margin_end(page, 36);

    /* Phase + spinner */
    GtkWidget *top = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    w->spinner = gtk_spinner_new();
    gtk_widget_set_valign(w->spinner, GTK_ALIGN_CENTER);
    w->phase_label = gtk_label_new("Preparing…");
    gtk_widget_set_hexpand(w->phase_label, TRUE);
    gtk_widget_set_halign(w->phase_label, GTK_ALIGN_START);
    gtk_widget_add_css_class(w->phase_label, "uni-phase");
    gtk_box_append(GTK_BOX(top), w->spinner);
    gtk_box_append(GTK_BOX(top), w->phase_label);
    gtk_box_append(GTK_BOX(page), top);

    /* Progress bar */
    w->progress_bar = gtk_progress_bar_new();
    gtk_widget_set_hexpand(w->progress_bar, TRUE);
    gtk_progress_bar_set_show_text(GTK_PROGRESS_BAR(w->progress_bar), TRUE);
    gtk_box_append(GTK_BOX(page), w->progress_bar);

    /* Log console */
    w->log_view = gtk_text_view_new();
    gtk_text_view_set_editable(GTK_TEXT_VIEW(w->log_view), FALSE);
    gtk_text_view_set_cursor_visible(GTK_TEXT_VIEW(w->log_view), FALSE);
    gtk_text_view_set_monospace(GTK_TEXT_VIEW(w->log_view), TRUE);
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(w->log_view), GTK_WRAP_NONE);
    w->log_buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(w->log_view));

    GtkWidget *scrolled = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scrolled),
                                   GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(scrolled, TRUE);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scrolled), w->log_view);
    gtk_box_append(GTK_BOX(page), scrolled);

    /* Error label */
    w->error_label = gtk_label_new("");
    gtk_widget_add_css_class(w->error_label, "error");
    gtk_label_set_wrap(GTK_LABEL(w->error_label), TRUE);
    gtk_widget_set_visible(w->error_label, FALSE);
    gtk_box_append(GTK_BOX(page), w->error_label);

    /* Done box */
    w->done_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_widget_set_visible(w->done_box, FALSE);
    w->reboot_button = gtk_button_new_with_label("Reboot now");
    gtk_widget_add_css_class(w->reboot_button, "suggested-action");
    g_signal_connect(w->reboot_button, "clicked",
                     G_CALLBACK(on_reboot_clicked), NULL);
    gtk_box_append(GTK_BOX(w->done_box), w->reboot_button);
    gtk_box_append(GTK_BOX(page), w->done_box);

    /* Cancel */
    w->cancel_button = gtk_button_new_with_label("Cancel install");
    gtk_widget_add_css_class(w->cancel_button, "destructive-action");
    g_signal_connect(w->cancel_button, "clicked",
                     G_CALLBACK(on_cancel_clicked), app);
    gtk_widget_set_halign(w->cancel_button, GTK_ALIGN_END);
    gtk_box_append(GTK_BOX(page), w->cancel_button);

    gtk_stack_add_named(GTK_STACK(app->stack), page, "progress");
}
