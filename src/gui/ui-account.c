/*
 * Universal Linux Installer — account page
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The headline feature here: usernames with UPPERCASE letters are
 * accepted. Debian's interactive adduser refuses them, but they are
 * valid POSIX user names and useradd(8) creates them fine, and every
 * login path (getty, X11 display managers, sshd, sudo, su) works.
 * We validate exactly the same character set useradd allows.
 */

#include "app.h"
#include "../core/uni-log.h"
#include "../core/uni-utils.h"

#include <string.h>

typedef struct {
    UniApp   *app;
    GtkWidget *username_entry;
    GtkWidget *fullname_entry;
    GtkWidget *hostname_entry;
    GtkWidget *password_entry;
    GtkWidget *confirm_entry;
    GtkWidget *strength_bar;
    GtkWidget *strength_label;
    GtkWidget *username_hint;
    GtkWidget *show_password;
} AccountWidgets;

static AccountWidgets *w = NULL;

static void on_username_changed(GtkEditable *editable, gpointer user_data)
{
    (void)user_data;
    const char *text = gtk_editable_get_text(editable);

    char *reason = NULL;
    bool valid = uni_username_valid(text, &reason);

    if (!*text) {
        gtk_widget_remove_css_class(GTK_WIDGET(editable), "error");
        gtk_label_set_markup(GTK_LABEL(w->username_hint), "");
        return;
    }

    if (valid) {
        gtk_widget_remove_css_class(GTK_WIDGET(editable), "error");
        bool has_upper = false;
        for (const char *p = text; *p; p++)
            if (*p >= 'A' && *p <= 'Z') { has_upper = true; break; }
        if (has_upper) {
            gtk_label_set_markup(GTK_LABEL(w->username_hint),
                "<span foreground='#26a269'>✓ Mixed-case username — allowed here "
                "(created with useradd, unlike Debian's adduser)</span>");
        } else {
            gtk_label_set_markup(GTK_LABEL(w->username_hint),
                "<span foreground='#26a269'>✓ Good username</span>");
        }
    } else {
        gtk_widget_add_css_class(GTK_WIDGET(editable), "error");
        char *esc = g_markup_escape_text(reason ? reason : "Invalid", -1);
        char *msg = g_strdup_printf(
            "<span foreground='#e01b24'>✗ %s</span>", esc);
        gtk_label_set_markup(GTK_LABEL(w->username_hint), msg);
        g_free(esc);
        g_free(msg);
    }
    g_free(reason);
}

static void on_password_changed(GtkEditable *editable, gpointer user_data)
{
    (void)user_data;
    const char *pw = gtk_editable_get_text(editable);
    const char *cf = gtk_editable_get_text(GTK_EDITABLE(w->confirm_entry));

    int strength = uni_password_strength(pw);
    gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(w->strength_bar),
                                  strength / 4.0);

    const char *labels[] = {
        "Empty", "Weak", "Fair", "Good", "Strong"
    };
    const char *classes[] = { "", "uni-strength-1", "uni-strength-2",
                              "uni-strength-3", "uni-strength-4" };
    char *msg = g_strdup_printf("Password strength: %s", labels[strength]);
    gtk_label_set_text(GTK_LABEL(w->strength_label), msg);
    g_free(msg);

    for (int i = 1; i <= 4; i++)
        gtk_widget_remove_css_class(w->strength_bar, classes[i]);
    gtk_widget_add_css_class(w->strength_bar, classes[strength]);

    if (*cf) {
        if (strcmp(pw, cf) == 0) {
            gtk_widget_remove_css_class(w->confirm_entry, "error");
        } else {
            gtk_widget_add_css_class(w->confirm_entry, "error");
        }
    } else {
        gtk_widget_remove_css_class(w->confirm_entry, "error");
    }
}

static void on_confirm_changed(GtkEditable *editable, gpointer user_data)
{
    (void)user_data;
    const char *pw = gtk_editable_get_text(GTK_EDITABLE(w->password_entry));
    const char *cf = gtk_editable_get_text(editable);
    if (*cf && strcmp(pw, cf) != 0)
        gtk_widget_add_css_class(GTK_WIDGET(editable), "error");
    else
        gtk_widget_remove_css_class(GTK_WIDGET(editable), "error");
}

static void on_show_password_toggled(GtkToggleButton *btn, gpointer user_data)
{
    (void)user_data;
    bool show = gtk_toggle_button_get_active(btn);
    gtk_entry_set_visibility(GTK_ENTRY(w->password_entry), show);
    gtk_entry_set_visibility(GTK_ENTRY(w->confirm_entry), show);
}

static void on_hostname_suggested(GtkButton *btn, gpointer user_data)
{
    (void)btn; (void)user_data;
    /* Suggest distro-flavoured hostname. */
    const UniDistro *d = uni_app_distro(w->app);
    char suggestion[64];
    const char *base = w->app->username ? w->app->username : "";
    if (*base) {
        char first[32] = {0};
        strncpy(first, base, 31);
        for (char *p = first; *p; p++)
            *p = (*p >= 'A' && *p <= 'Z') ? *p - 'A' + 'a' : *p;
        g_snprintf(suggestion, sizeof(suggestion), "%s-%s",
                   first, d->name);
    } else {
        g_snprintf(suggestion, sizeof(suggestion), "%s-pc", d->name);
    }
    /* Hostnames must be lowercase per RFC. */
    for (char *p = suggestion; *p; p++)
        *p = (*p >= 'A' && *p <= 'Z') ? *p - 'A' + 'a' : *p;
    gtk_editable_set_text(GTK_EDITABLE(w->hostname_entry), suggestion);
}

void uni_page_account_build(UniApp *app)
{
    w = g_new0(AccountWidgets, 1);
    w->app = app;

    GtkWidget *page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 20);
    gtk_widget_set_margin_top(page, 28);
    gtk_widget_set_margin_bottom(page, 28);
    gtk_widget_set_margin_start(page, 36);
    gtk_widget_set_margin_end(page, 36);

    GtkWidget *grid = gtk_grid_new();
    gtk_grid_set_row_spacing(GTK_GRID(grid), 14);
    gtk_grid_set_column_spacing(GTK_GRID(grid), 18);
    gtk_widget_set_valign(grid, GTK_ALIGN_START);
    gtk_widget_set_halign(grid, GTK_ALIGN_CENTER);

    int row = 0;

    GtkWidget *mklabel(const char *text, const char *css) {
        GtkWidget *l = gtk_label_new(text);
        gtk_widget_set_halign(l, GTK_ALIGN_END);
        if (css) gtk_widget_add_css_class(l, css);
        return l;
    }

    /* Full name */
    gtk_grid_attach(GTK_GRID(grid), mklabel("Full name", NULL), 0, row, 1, 1);
    w->fullname_entry = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(w->fullname_entry),
        "e.g. Alex Doe");
    gtk_widget_set_hexpand(w->fullname_entry, TRUE);
    gtk_grid_attach(GTK_GRID(grid), w->fullname_entry, 1, row, 1, 1);
    row++;

    /* Username — the star of the show */
    gtk_grid_attach(GTK_GRID(grid), mklabel("Username", "uni-field-key"), 0, row, 1, 1);
    w->username_entry = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(w->username_entry),
        "e.g. JohnDoe — capital letters welcome!");
    gtk_widget_set_hexpand(w->username_entry, TRUE);
    g_signal_connect(w->username_entry, "changed",
                     G_CALLBACK(on_username_changed), NULL);
    gtk_grid_attach(GTK_GRID(grid), w->username_entry, 1, row, 1, 1);

    w->username_hint = gtk_label_new("");
    gtk_widget_set_halign(w->username_hint, GTK_ALIGN_START);
    gtk_grid_attach(GTK_GRID(grid), w->username_hint, 1, row + 1, 1, 1);
    row += 2;

    /* Hostname */
    gtk_grid_attach(GTK_GRID(grid), mklabel("Computer name", NULL), 0, row, 1, 1);
    GtkWidget *host_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    w->hostname_entry = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(w->hostname_entry),
        "e.g. fedora-desktop");
    gtk_widget_set_hexpand(w->hostname_entry, TRUE);
    GtkWidget *suggest_btn = gtk_button_new_with_label("Suggest");
    gtk_widget_add_css_class(suggest_btn, "flat");
    g_signal_connect(suggest_btn, "clicked",
                     G_CALLBACK(on_hostname_suggested), NULL);
    gtk_box_append(GTK_BOX(host_box), w->hostname_entry);
    gtk_box_append(GTK_BOX(host_box), suggest_btn);
    gtk_grid_attach(GTK_GRID(grid), host_box, 1, row, 1, 1);
    row++;

    /* Password */
    gtk_grid_attach(GTK_GRID(grid), mklabel("Password", NULL), 0, row, 1, 1);
    w->password_entry = gtk_entry_new();
    gtk_entry_set_visibility(GTK_ENTRY(w->password_entry), FALSE);
    gtk_entry_set_input_purpose(GTK_ENTRY(w->password_entry),
                                GTK_INPUT_PURPOSE_PASSWORD);
    g_signal_connect(w->password_entry, "changed",
                     G_CALLBACK(on_password_changed), NULL);
    gtk_widget_set_hexpand(w->password_entry, TRUE);
    gtk_grid_attach(GTK_GRID(grid), w->password_entry, 1, row, 1, 1);
    row++;

    /* Confirm */
    gtk_grid_attach(GTK_GRID(grid), mklabel("Confirm password", NULL), 0, row, 1, 1);
    w->confirm_entry = gtk_entry_new();
    gtk_entry_set_visibility(GTK_ENTRY(w->confirm_entry), FALSE);
    gtk_entry_set_input_purpose(GTK_ENTRY(w->confirm_entry),
                                GTK_INPUT_PURPOSE_PASSWORD);
    g_signal_connect(w->confirm_entry, "changed",
                     G_CALLBACK(on_confirm_changed), NULL);
    gtk_widget_set_hexpand(w->confirm_entry, TRUE);
    gtk_grid_attach(GTK_GRID(grid), w->confirm_entry, 1, row, 1, 1);
    row++;

    /* Strength meter + show password */
    w->strength_bar = gtk_progress_bar_new();
    gtk_widget_set_hexpand(w->strength_bar, TRUE);
    gtk_widget_set_valign(w->strength_bar, GTK_ALIGN_CENTER);
    gtk_grid_attach(GTK_GRID(grid), w->strength_bar, 1, row, 1, 1);

    w->show_password = gtk_check_button_new_with_label("Show password");
    g_signal_connect(w->show_password, "toggled",
                     G_CALLBACK(on_show_password_toggled), NULL);
    gtk_grid_attach(GTK_GRID(grid), w->show_password, 1, row + 1, 1, 1);

    w->strength_label = gtk_label_new("");
    gtk_widget_set_halign(w->strength_label, GTK_ALIGN_START);
    gtk_grid_attach(GTK_GRID(grid), w->strength_label, 1, row + 2, 1, 1);

    gtk_box_append(GTK_BOX(page), grid);

    /* Mixed-case explainer card */
    GtkWidget *card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_widget_add_css_class(card, "card");
    gtk_widget_add_css_class(card, "uni-info-card");
    GtkWidget *card_title = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(card_title),
        "<b>A note on capital letters in usernames</b>");
    gtk_widget_set_halign(card_title, GTK_ALIGN_START);
    GtkWidget *card_body = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(card_body),
        "Debian's classic <i>adduser</i> tool refuses names like "
        "<tt>JohnDoe</tt> and forces everything lowercase. Linux itself "
        "has no such rule — <tt>useradd</tt> accepts mixed case and "
        "login works everywhere (getty, SSH, sudo, display managers).\n"
        "This installer uses <tt>useradd</tt> and keeps your name "
        "exactly as you type it, on every distribution.");
    gtk_widget_set_halign(card_body, GTK_ALIGN_START);
    gtk_label_set_wrap(GTK_LABEL(card_body), TRUE);
    gtk_label_set_xalign(GTK_LABEL(card_body), 0);
    gtk_box_append(GTK_BOX(card), card_title);
    gtk_box_append(GTK_BOX(card), card_body);
    gtk_box_append(GTK_BOX(page), card);

    /* Locale / timezone row */
    GtkWidget *locale_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    GtkWidget *tz_label = gtk_label_new("Timezone");
    gtk_widget_add_css_class(tz_label, "dim-label");
    /* Read from the live environment. */
    char *tz = NULL;
    if (g_file_test("/etc/localtime", G_FILE_TEST_EXISTS)) {
        char *link = g_file_read_link("/etc/localtime", NULL);
        if (link && g_str_has_prefix(link, "/usr/share/zoneinfo/"))
            tz = g_strdup(link + strlen("/usr/share/zoneinfo/"));
        g_free(link);
    }
    GtkWidget *tz_value = gtk_label_new(tz ? tz : "UTC");
    gtk_widget_add_css_class(tz_value, "uni-mono");
    g_free(tz);
    gtk_box_append(GTK_BOX(locale_row), tz_label);
    gtk_box_append(GTK_BOX(locale_row), tz_value);
    gtk_box_append(GTK_BOX(page), locale_row);

    gtk_stack_add_named(GTK_STACK(app->stack), page, "account");
}

void uni_page_account_enter(UniApp *app)
{
    (void)app;
    /* Focus username when arriving. */
    if (w)
        gtk_widget_grab_focus(w->username_entry);
}

bool uni_page_account_next(UniApp *app)
{
    const char *username = gtk_editable_get_text(GTK_EDITABLE(w->username_entry));
    const char *password = gtk_editable_get_text(GTK_EDITABLE(w->password_entry));
    const char *confirm  = gtk_editable_get_text(GTK_EDITABLE(w->confirm_entry));
    const char *fullname = gtk_editable_get_text(GTK_EDITABLE(w->fullname_entry));
    const char *hostname = gtk_editable_get_text(GTK_EDITABLE(w->hostname_entry));

    /* Username validation — mixed case allowed. */
    char *reason = NULL;
    if (!uni_username_valid(username, &reason)) {
        uni_app_error_dialog(app, "Invalid username",
                             reason ? reason : "Please choose another username.");
        g_free(reason);
        return false;
    }
    g_free(reason);

    if (strlen(password) < 1) {
        uni_app_error_dialog(app, "Password needed",
                             "Please enter a password for the account.");
        return false;
    }
    if (strcmp(password, confirm) != 0) {
        uni_app_error_dialog(app, "Passwords do not match",
                             "Type the same password in both fields.");
        return false;
    }

    char *hreason = NULL;
    if (*hostname && !uni_hostname_valid(hostname, &hreason)) {
        uni_app_error_dialog(app, "Invalid computer name",
                             hreason ? hreason : "Please choose another name.");
        g_free(hreason);
        return false;
    }

    /* Store into the app state. */
    g_free(app->username);  app->username  = g_strdup(username);
    g_free(app->fullname);  app->fullname  = g_strdup(fullname);
    g_free(app->password);  app->password  = g_strdup(password);
    g_free(app->hostname);
    if (*hostname)
        app->hostname = g_strdup(hostname);
    else {
        /* Default: distro-username, lowercased (hostnames are
           case-insensitive by RFC 1123). */
        char *def = g_strdup_printf("%s-pc", username);
        for (char *p = def; *p; p++)
            *p = (*p >= 'A' && *p <= 'Z') ? *p - 'A' + 'a' : *p;
        app->hostname = def;
    }

    LOGI("Account: user='%s' (mixed-case preserved)", app->username);
    return true;
}
