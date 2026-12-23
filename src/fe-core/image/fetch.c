/* link previews: fetch an image link and decode it to pixels (decode.cpp).
   Fetched when asked, never on its own. */

#include "config.h"
#include <string.h>
#include <glib.h>

#include "../../common/hexchat.h"
#include "../../common/httpget.h"
#include "bridge.h"
#include "decode.h"

#define MAX_IMAGE (8 * 1024 * 1024)

typedef struct
{
	int max_w, max_h;
	nx_image_done done;
	void *ud;
} fetch;

int
nx_core_url_is_image (const char *url)
{
	static const char *ext[] = { ".png", ".jpg", ".jpeg", ".gif", ".webp", ".bmp", NULL };
	char *lower, *q;
	int i, yes = 0;

	if (!url || (g_ascii_strncasecmp (url, "http://", 7) && g_ascii_strncasecmp (url, "https://", 8)))
		return 0;
	lower = g_ascii_strdown (url, -1);
	if ((q = strpbrk (lower, "?#")))
		*q = 0;
	for (i = 0; ext[i] && !yes; i++)
		yes = g_str_has_suffix (lower, ext[i]);
	g_free (lower);
	return yes;
}

static void
fetched (httpget_result *res, gpointer data)
{
	fetch *f = data;

	if (!res->body || res->truncated || res->status != 200 || !res->content_type ||
		 !g_str_has_prefix (res->content_type, "image/"))
	{
		f->done (f->ud, 0, 0, NULL, res->error ? res->error
					: res->truncated ? "too big" : res->status != 200 ? "the site said no" : "not an image");
		g_free (f);
		return;
	}
	{
		int w = 0, h = 0;
		unsigned char *rgb = nx_image_decode (g_bytes_get_data (res->body, NULL), g_bytes_get_size (res->body),
														  f->max_w, f->max_h, &w, &h);

		f->done (f->ud, w, h, rgb, rgb ? NULL : "can't show this kind of image");
		g_free (rgb);
	}
	g_free (f);
}

void
nx_core_image_fetch (const char *url, int max_w, int max_h, nx_image_done done, void *ud)
{
	fetch *f = g_new0 (fetch, 1);

	f->max_w = MAX (1, max_w);
	f->max_h = MAX (1, max_h);
	f->done = done;
	f->ud = ud;
	httpget (url, MAX_IMAGE, NULL, fetched, f);
}
