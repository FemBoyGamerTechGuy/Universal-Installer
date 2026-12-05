/*
 * Universal Linux Installer — welcome page: distro picker with logos
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "app.h"
#include "../core/uni-log.h"
#include "../core/uni-utils.h"

#include <string.h>

/* A distro tile: logo + name + description, clickable card. */
typedef struct {
    UniApp     *app;
    UniDistroId distro;
    GtkWidget  *root;
    GtkWidget  *check;   /* the visual "selected" mark */
} DistroTile;

static void tile_set_selected(UniApp *app, gsize index, bool selected)
{
    GtkWidget *root = app->tiles[index].root;
    GtkWidget *check = app->tiles[index].check;
    if (selected) {
        gtk_widget_add_css_class(root, "uni-tile-selected");
        gtk_widget_set_visible(check, TRUE);
    } else {
        gtk_widget_remove_css_class(root, "uni-tile-selected");
        gtk_widget_set_visible(check, FALSE);
    }
}

static void on_tile_clicked(GtkGestureClick *gesture, int n_press,
                            double x, double y, gpointer user_data)
{
    (void)gesture; (void)n_press; (void)x; (void)y;
    UniApp *app = user_data;
    UniDistroId clicked = UNI_DISTRO_NONE;

    /* Identify which tile fired by comparing the controller's widget. */
    GtkWidget *event_widget = gtk_event_controller_get_widget(
        GTK_EVENT_CONTROLLER(gesture));
    for (gsize i = 0; i < (gsize)app->n_tiles; i++) {
        if (app->tiles[i].root == event_widget) {
            clicked = app->tiles[i].distro;
            break;
        }
    }
    if (clicked == UNI_DISTRO_NONE)
        return;

    app->distro = clicked;
    uni_app_apply_accent(app);

    for (gsize i = 0; i < (gsize)app->n_tiles; i++)
        tile_set_selected(app, i, app->tiles[i].distro == app->distro);
}

static GtkWidget *build_tile(UniApp *app, UniDistroId distro_id)
{
    const UniDistro *d = uni_distro_get(distro_id);

    gsize index = (gsize)app->n_tiles;
    app->tiles[index].distro = distro_id;
    app->n_tiles++;

    GtkWidget *root = gtk_button_new();
    gtk_widget_add_css_class(root, "uni-tile");
    gtk_widget_set_hexpand(root, TRUE);
    app->tiles[index].root = root;

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_widget_set_margin_top(box, 18);
    gtk_widget_set_margin_bottom(box, 18);
    gtk_widget_set_margin_start(box, 14);
    gtk_widget_set_margin_end(box, 14);

    /* Logo (GdkTexture renders at the right size; raw pixbuf images
       get stretched by GTK4's size negotiation). */
    GdkPixbuf *pixbuf = gdk_pixbuf_new_from_resource_at_scale(
        d->logo_resource, 128, 128, TRUE, NULL);
    GtkWidget *image;
    if (pixbuf) {
        GdkTexture *texture = gdk_texture_new_for_pixbuf(pixbuf);
        image = gtk_image_new_from_paintable(GDK_PAINTABLE(texture));
        gtk_image_set_pixel_size(GTK_IMAGE(image), 96);
        g_object_unref(texture);
        g_object_unref(pixbuf);
    } else {
        image = gtk_image_new_from_icon_name("computer-symbolic");
    }
    gtk_widget_set_valign(image, GTK_ALIGN_CENTER);
    gtk_widget_set_halign(image, GTK_ALIGN_CENTER);

    /* Name */
    GtkWidget *name = gtk_label_new(d->name);
    gtk_widget_add_css_class(name, "uni-tile-title");
    gtk_widget_set_halign(name, GTK_ALIGN_CENTER);

    /* Tagline */
    const char *tagline = "";
    switch (distro_id) {
    case UNI_DISTRO_FEDORA: tagline = "Modern & polished — the first target of this installer"; break;
    case UNI_DISTRO_DEBIAN: tagline = "Rock solid stability, 60 000+ packages"; break;
    case UNI_DISTRO_ARCH:   tagline = "Rolling release, total control"; break;
    default: break;
    }
    GtkWidget *tag = gtk_label_new(tagline);
    gtk_widget_add_css_class(tag, "uni-tile-tag");
    gtk_widget_set_halign(tag, GTK_ALIGN_CENTER);
    gtk_label_set_wrap(GTK_LABEL(tag), TRUE);
    gtk_label_set_wrap_mode(GTK_LABEL(tag), PANGO_WRAP_WORD_CHAR);
    gtk_label_set_max_width_chars(GTK_LABEL(tag), 22);
    gtk_label_set_justify(GTK_LABEL(tag), GTK_JUSTIFY_CENTER);

    /* Selected mark */
    GtkWidget *check = gtk_image_new_from_icon_name("object-select-symbolic");
    gtk_widget_add_css_class(check, "uni-tile-check");
    gtk_widget_set_halign(check, GTK_ALIGN_END);
    gtk_widget_set_valign(check, GTK_ALIGN_START);
    gtk_widget_set_visible(check, FALSE);
    app->tiles[index].check = check;

    GtkWidget *overlay = gtk_overlay_new();
    gtk_overlay_set_child(GTK_OVERLAY(overlay), box);
    gtk_overlay_add_overlay(GTK_OVERLAY(overlay), check);

    gtk_box_append(GTK_BOX(box), image);
    gtk_box_append(GTK_BOX(box), name);
    gtk_box_append(GTK_BOX(box), tag);

    gtk_button_set_child(GTK_BUTTON(root), overlay);

    GtkGesture *click = gtk_gesture_click_new();
    g_signal_connect(click, "released", G_CALLBACK(on_tile_clicked), app);
    gtk_widget_add_controller(root, GTK_EVENT_CONTROLLER(click));

    tile_set_selected(app, index, distro_id == app->distro);
    return root;
}

void uni_page_welcome_build(UniApp *app)
{
    GtkWidget *page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 24);
    gtk_widget_set_margin_top(page, 28);
    gtk_widget_set_margin_bottom(page, 28);
    gtk_widget_set_margin_start(page, 32);
    gtk_widget_set_margin_end(page, 32);

    /* Hero */
    GtkWidget *hero = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(hero),
        "<span size='26000' weight='bold'>Universal Linux Installer</span>");
    gtk_widget_set_halign(hero, GTK_ALIGN_START);

    GtkWidget *intro = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(intro),
        "One modern installer for every major distribution.\n"
        "<span alpha='65%'>Wi-Fi, Bluetooth and GPU drivers included — pick your distro below.</span>");
    gtk_widget_set_halign(intro, GTK_ALIGN_START);
    gtk_label_set_wrap(GTK_LABEL(intro), TRUE);

    gtk_box_append(GTK_BOX(page), hero);
    gtk_box_append(GTK_BOX(page), intro);

    /* Distro tiles */
    GtkWidget *tiles_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 16);
    gtk_widget_set_hexpand(tiles_box, TRUE);
    gtk_widget_set_valign(tiles_box, GTK_ALIGN_CENTER);

    for (gsize i = 0; i < UNI_DISTRO_COUNT; i++)
        gtk_box_append(GTK_BOX(tiles_box), build_tile(app, i));

    gtk_box_append(GTK_BOX(page), tiles_box);

    /* Release note line */
    GtkWidget *note = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(note),
        "<span size='small' alpha='60%'>"
        "The latest stable release of your chosen distro is detected automatically at install time."
        "</span>");
    gtk_widget_set_halign(note, GTK_ALIGN_START);
    gtk_box_append(GTK_BOX(page), note);

    gtk_stack_add_named(GTK_STACK(app->stack), page, "welcome");
}

bool uni_page_welcome_next(UniApp *app)
{
    /* A distro is always preselected (Fedora); nothing to validate. */
    LOGI("Distro selected: %s", uni_distro_get(app->distro)->name);
    return true;
}
