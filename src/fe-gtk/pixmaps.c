/* X-Chat
 * Copyright (C) 1998 Peter Zelezny.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#include "fe-gtk.h"
#include "../common/cfgfiles.h"
#include "../common/hexchat.h"
#include "../common/fe.h"
#include "resources.h"

#include <gio/gio.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
#ifdef __APPLE__
#include "platform-macos.h"
#endif

GdkPixbuf *pix_ulist_voice;
GdkPixbuf *pix_ulist_halfop;
GdkPixbuf *pix_ulist_op;
GdkPixbuf *pix_ulist_owner;
GdkPixbuf *pix_ulist_founder;
GdkPixbuf *pix_ulist_netop;

GdkPixbuf *pix_tray_normal;
GdkPixbuf *pix_tray_fileoffer;
GdkPixbuf *pix_tray_highlight;
GdkPixbuf *pix_tray_message;

GdkPixbuf *pix_tree_channel;
GdkPixbuf *pix_tree_dialog;
GdkPixbuf *pix_tree_server;
GdkPixbuf *pix_tree_util;

GdkPixbuf *pix_book;
GdkPixbuf *pix_hexchat;

static GdkPixbuf *
pixmap_load_from_file_real (char *file)
{
	/* GTK2 turned this into a server-side pixmap, dropping alpha below 128.
	   The chat view tiles it as-is now; flatten alpha the same way so a
	   semi-transparent image still looks like it did. */
	GdkPixbuf *img = gdk_pixbuf_new_from_file (file, 0);
	if (img && gdk_pixbuf_get_has_alpha (img))
	{
		GdkPixbuf *flat = gdk_pixbuf_composite_color_simple (img,
							gdk_pixbuf_get_width (img), gdk_pixbuf_get_height (img),
							GDK_INTERP_NEAREST, 255, 8, 0, 0);
		g_object_unref (img);
		img = flat;
	}
	return img;
}

GdkPixbuf *
pixmap_load_from_file (char *filename)
{
	char buf[256];
	GdkPixbuf *pix;

	if (filename[0] == '\0')
		return NULL;

	pix = pixmap_load_from_file_real (filename);
	if (pix == NULL)
	{
		strcpy (buf, "Cannot open:\n\n");
		strncpy (buf + 14, filename, sizeof (buf) - 14);
		buf[sizeof (buf) - 1] = 0;
		fe_message (buf, FE_MSG_ERROR);
	}

	return pix;
}

/* <config>/icons/NAME.png, the user's own replacement for one of ours */
static GdkPixbuf *
load_user_pixmap (const char *filename)
{
	gchar *path = g_strdup_printf ("%s" G_DIR_SEPARATOR_S "icons" G_DIR_SEPARATOR_S "%s.png", get_xdir (), filename);
	GdkPixbuf *pixbuf = gdk_pixbuf_new_from_file (path, 0);
	g_free (path);
	return pixbuf;
}

/* the largest scale of any monitor (2 on a Retina Mac), at least 2: what
   icons drawn here are drawn at, so they're sharp wherever the window goes
   (a 2x icon scaled down on a 1x screen still looks right) */
static int
pixmap_scale (void)
{
	GdkDisplay *d = gdk_display_get_default ();
	GListModel *mons = d ? gdk_display_get_monitors (d) : NULL;
	guint i, n = mons ? g_list_model_get_n_items (mons) : 0;
	int scale = 2;

	for (i = 0; i < n; i++)
	{
		GdkMonitor *m = g_list_model_get_item (mons, i);
		scale = MAX (scale, (int) ceil (gdk_monitor_get_scale (m)));
		g_object_unref (m);
	}
	return MIN (scale, 4);
}

/* a user-list mode dot (op, voice, ...) like the old 14px PNGs: a filled
   circle in the mode's colour, a little lighter at the bottom, with a dark
   1px rim; drawn at the screen's scale instead of a bitmap scaled up */
static GdkPixbuf *
draw_mode_dot (guint32 rgb, guint32 rim)
{
	const int size = 14;
	int scale = pixmap_scale (), px = size * scale;
	cairo_surface_t *s = cairo_image_surface_create (CAIRO_FORMAT_ARGB32, px, px);
	cairo_t *cr = cairo_create (s);
	cairo_pattern_t *grad;
	double r = (rgb >> 16) / 255.0, g = ((rgb >> 8) & 255) / 255.0, b = (rgb & 255) / 255.0;
	GdkPixbuf *pix;

	cairo_scale (cr, scale, scale);
	/* body */
	cairo_arc (cr, size / 2.0, size / 2.0, size / 2.0 - 1, 0, 2 * G_PI);
	grad = cairo_pattern_create_linear (0, 1, 0, size - 1);
	cairo_pattern_add_color_stop_rgb (grad, 0, r * 0.96, g * 0.96, b * 0.96);
	cairo_pattern_add_color_stop_rgb (grad, 1, MIN (1, r * 1.1 + 0.04), MIN (1, g * 1.1 + 0.04),
												 MIN (1, b * 1.1 + 0.04));
	cairo_set_source (cr, grad);
	cairo_fill_preserve (cr);
	cairo_pattern_destroy (grad);
	/* rim */
	cairo_set_source_rgba (cr, (rim >> 16) / 255.0, ((rim >> 8) & 255) / 255.0, (rim & 255) / 255.0, 0.65);
	cairo_set_line_width (cr, 1);
	cairo_stroke (cr);
	cairo_destroy (cr);

	cairo_surface_flush (s);
	pix = gdk_pixbuf_new (GDK_COLORSPACE_RGB, TRUE, 8, px, px);
	{
		/* cairo's premultiplied native-endian ARGB -> the pixbuf's RGBA */
		const guchar *src = cairo_image_surface_get_data (s);
		int sstride = cairo_image_surface_get_stride (s), dstride = gdk_pixbuf_get_rowstride (pix);
		guchar *dst = gdk_pixbuf_get_pixels (pix);
		int x, y;

		for (y = 0; y < px; y++)
			for (x = 0; x < px; x++)
			{
				guint32 v = *(const guint32 *) (src + y * sstride + x * 4);
				guint a = v >> 24;
				guchar *d = dst + y * dstride + x * 4;

				d[0] = a ? (((v >> 16) & 255) * 255 + a / 2) / a : 0;
				d[1] = a ? (((v >> 8) & 255) * 255 + a / 2) / a : 0;
				d[2] = a ? ((v & 255) * 255 + a / 2) / a : 0;
				d[3] = a;
			}
	}
	cairo_surface_destroy (s);
	nx_pixbuf_set_logical_size (pix, size);
	return pix;
}

/* load custom icons from <config>/icons, don't mess in system folders */
static GdkPixbuf *
load_pixmap (const char *filename)
{
	GdkPixbuf *pixbuf, *scaledpixbuf;
	const char *scale;
	int iscale;

	gchar *path;
	pixbuf = load_user_pixmap (filename);

	if (!pixbuf)
	{
		path = g_strdup_printf ("/icons/%s.png", filename);
		pixbuf = gdk_pixbuf_new_from_resource (path, NULL);
		g_free (path);
	}

	// Hack to avoid unbearably tiny icons on HiDPI screens.
	scale = g_getenv ("GDK_SCALE");
	if (scale)
	{
		iscale = atoi (scale);
		if (iscale > 0)
		{
			scaledpixbuf = gdk_pixbuf_scale_simple (pixbuf, gdk_pixbuf_get_width (pixbuf) * iscale,
				gdk_pixbuf_get_height (pixbuf) * iscale, GDK_INTERP_BILINEAR);

			if (scaledpixbuf)
			{
				g_object_unref (pixbuf);
				pixbuf = scaledpixbuf;
			}
		}
	}

	g_warn_if_fail (pixbuf != NULL);

	return pixbuf;
}

/* one of ours drawn sharp, unless the user put their own in <config>/icons */
static GdkPixbuf *
load_pixmap_or (const char *filename, GdkPixbuf *drawn)
{
	GdkPixbuf *user = load_user_pixmap (filename);

	if (user)
	{
		g_clear_object (&drawn);
		return user;
	}
	return drawn ? drawn : load_pixmap (filename);
}

void
pixmaps_init (void)
{
	hexchat_register_resource();
	/* GTK3's stock-only icons (gtk-ok, gtk-cancel, ...), gone in GTK4, and
	   our app icon; every window (dialogs too) shows it */
	if (gdk_display_get_default ())
	{
		gtk_icon_theme_add_resource_path (gtk_icon_theme_get_for_display (gdk_display_get_default ()),
												"/io/github/nexchat/icons");
		gtk_window_set_default_icon_name ("io.github.nexchat");
	}

	/* the colours of the old PNGs: blue, teal, green, yellow, orange, red */
	pix_ulist_voice = load_pixmap_or ("ulist_voice", draw_mode_dot (0x468ddd, 0x153e90));
	pix_ulist_halfop = load_pixmap_or ("ulist_halfop", draw_mode_dot (0x28bdab, 0x0a6826));
	pix_ulist_op = load_pixmap_or ("ulist_op", draw_mode_dot (0x5db937, 0x254d16));
	pix_ulist_owner = load_pixmap_or ("ulist_owner", draw_mode_dot (0xc2cb45, 0x616818));
	pix_ulist_founder = load_pixmap_or ("ulist_founder", draw_mode_dot (0xdd8e22, 0x6e3f00));
	pix_ulist_netop = load_pixmap_or ("ulist_netop", draw_mode_dot (0xde4f3f, 0x8e0000));

	pix_tray_normal = load_pixmap ("tray_normal");
	pix_tray_fileoffer = load_pixmap ("tray_fileoffer");
	pix_tray_highlight = load_pixmap ("tray_highlight");
	pix_tray_message = load_pixmap ("tray_message");

#ifdef __APPLE__
	/* the system's own symbols, as a Mac sidebar has them (Mail, Finder) */
	pix_tree_channel = load_pixmap_or ("tree_channel", macos_symbol_pixbuf ("bubble.left.and.bubble.right", 16, pixmap_scale ()));
	pix_tree_dialog = load_pixmap_or ("tree_dialog", macos_symbol_pixbuf ("person", 16, pixmap_scale ()));
	pix_tree_server = load_pixmap_or ("tree_server", macos_symbol_pixbuf ("server.rack", 16, pixmap_scale ()));
	pix_tree_util = load_pixmap_or ("tree_util", macos_symbol_pixbuf ("wrench.and.screwdriver", 16, pixmap_scale ()));
#else
	pix_tree_channel = load_pixmap ("tree_channel");
	pix_tree_dialog = load_pixmap ("tree_dialog");
	pix_tree_server = load_pixmap ("tree_server");
	pix_tree_util = load_pixmap ("tree_util");
#endif

	/* non-replaceable book pixmap */
	pix_book = gdk_pixbuf_new_from_resource ("/icons/book.png", NULL);

	/* used in About window, tray icon and WindowManager icon. */
	pix_hexchat = load_pixmap ("hexchat");
}
