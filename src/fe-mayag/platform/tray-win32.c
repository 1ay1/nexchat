/* tray-win32.c: the tray icon on Windows, Shell_NotifyIcon on a hidden message
 * window. Left click shows or hides the window, right click opens the menu. */

#include "config.h"

#include <windows.h>
#include <shellapi.h>
#include <string.h>

#include <glib.h>

#include "tray.h"

#define WM_NX_TRAY (WM_APP + 1)

static HWND hwnd, main_window;
static NOTIFYICONDATAW nid;
static UINT taskbar_created;	/* explorer restarted: add the icon again */
static gboolean added;
static int shown_state = -1;

static HICON
icon_for (int state)
{
	int n, i;
	const guchar *p = nx_tray_pixels (state, &n);
	BITMAPV5HEADER bi = { 0 };
	HBITMAP color, mask;
	ICONINFO ii = { 0 };
	guchar *bits;
	HDC dc;
	HICON icon;

	bi.bV5Size = sizeof bi;
	bi.bV5Width = n;
	bi.bV5Height = -n;	/* top-down */
	bi.bV5Planes = 1;
	bi.bV5BitCount = 32;
	bi.bV5Compression = BI_BITFIELDS;
	bi.bV5RedMask = 0x00ff0000;
	bi.bV5GreenMask = 0x0000ff00;
	bi.bV5BlueMask = 0x000000ff;
	bi.bV5AlphaMask = 0xff000000;
	dc = GetDC (NULL);
	color = CreateDIBSection (dc, (BITMAPINFO *) &bi, DIB_RGB_COLORS, (void **) &bits, NULL, 0);
	ReleaseDC (NULL, dc);
	if (!color)
		return NULL;
	for (i = 0; i < n * n; i++, p += 4, bits += 4)
	{
		bits[0] = p[2];
		bits[1] = p[1];
		bits[2] = p[0];
		bits[3] = p[3];
	}
	mask = CreateBitmap (n, n, 1, 1, NULL);
	ii.fIcon = TRUE;
	ii.hbmMask = mask;
	ii.hbmColor = color;
	icon = CreateIconIndirect (&ii);
	DeleteObject (color);
	DeleteObject (mask);
	return icon;
}

static void
add_icon (void)
{
	nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
	added = Shell_NotifyIconW (NIM_ADD, &nid);
	if (added)
	{
		nid.uVersion = NOTIFYICON_VERSION_4;
		Shell_NotifyIconW (NIM_SETVERSION, &nid);
	}
}

/* the items from *i on that are this deep */
static HMENU
build (const nx_tray_item *items, int n, int *i, int depth)
{
	HMENU m = CreatePopupMenu ();

	while (*i < n && items[*i].depth >= depth)
	{
		const nx_tray_item *it = &items[(*i)++];
		wchar_t *w;
		char **amp, *label;
		UINT flags = (it->on > 0 ? MF_CHECKED : 0) | (it->off ? MF_GRAYED : 0);

		if (!it->label)
		{
			AppendMenuW (m, MF_SEPARATOR, 0, NULL);
			continue;
		}
		amp = g_strsplit (it->label, "&", -1);
		label = g_strjoinv ("&&", amp);
		w = g_utf8_to_utf16 (label, -1, NULL, NULL, NULL);
		if (*i < n && items[*i].depth > it->depth)
			AppendMenuW (m, flags | MF_POPUP, (UINT_PTR) build (items, n, i, depth + 1), w ? w : L"");
		else
			AppendMenuW (m, flags, it->id, w ? w : L"");
		g_free (w);
		g_free (label);
		g_strfreev (amp);
	}
	return m;
}

static void
show_menu (void)
{
	int n, i = 0, id;
	const nx_tray_item *items = nx_tray_items (&n);
	HMENU m = build (items, n, &i, 0);
	POINT at;

	GetCursorPos (&at);
	/* it closes when focus goes elsewhere only if our window is in front
	   (documented TrackPopupMenu quirk) */
	SetForegroundWindow (hwnd);
	id = TrackPopupMenu (m, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, at.x, at.y, 0, hwnd, NULL);
	PostMessageW (hwnd, WM_NULL, 0, 0);
	DestroyMenu (m);
	if (id)
		nx_tray_picked (id);
}

static LRESULT CALLBACK
wndproc (HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
	if (msg == WM_NX_TRAY)
	{
		switch (LOWORD (lp))
		{
		case NIN_SELECT:
		case NIN_KEYSELECT:
			nx_tray_clicked ();
			break;
		case WM_CONTEXTMENU:
			show_menu ();
			break;
		}
		return 0;
	}
	if (taskbar_created && msg == taskbar_created)
	{
		add_icon ();
		return 0;
	}
	return DefWindowProcW (h, msg, wp, lp);
}

/* the biggest of the thread's windows that nobody owns: the rest are its own */
static BOOL CALLBACK
find_main (HWND h, LPARAM best)
{
	RECT r, was = { 0 };
	HWND *b = (HWND *) best;

	if (h == hwnd || GetWindow (h, GW_OWNER) || !IsWindowVisible (h))
		return TRUE;
	GetWindowRect (h, &r);
	if (*b)
		GetWindowRect (*b, &was);
	if (!*b || (r.right - r.left) * (r.bottom - r.top) > (was.right - was.left) * (was.bottom - was.top))
		*b = h;
	return TRUE;
}

static HWND
window (void)
{
	if (!main_window || !IsWindow (main_window))
	{
		main_window = NULL;
		EnumThreadWindows (GetCurrentThreadId (), find_main, (LPARAM) &main_window);
	}
	return main_window;
}

int nx_window_can_hide (void) { return added && window () != NULL; }
int nx_window_hidden (void) { return main_window && !IsWindowVisible (main_window); }

void
nx_window_show (int show)
{
	HWND w = window ();

	if (!w)
		return;
	if (!show)
	{
		ShowWindow (w, SW_HIDE);
		return;
	}
	ShowWindow (w, IsIconic (w) ? SW_RESTORE : SW_SHOW);
	SetForegroundWindow (w);
}

int
nx_tray_new (void)
{
	if (!hwnd)
	{
		WNDCLASSW wc = { 0 };
		wc.lpfnWndProc = wndproc;
		wc.hInstance = GetModuleHandleW (NULL);
		wc.lpszClassName = L"nexchat-tray";
		RegisterClassW (&wc);
		hwnd = CreateWindowW (L"nexchat-tray", L"nexchat", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, wc.hInstance, NULL);
		if (!hwnd)
			return 0;
		taskbar_created = RegisterWindowMessageW (L"TaskbarCreated");
	}
	if (!added)
	{
		nid.cbSize = sizeof nid;
		nid.hWnd = hwnd;
		nid.uID = 1;
		nid.uCallbackMessage = WM_NX_TRAY;
		wcscpy (nid.szTip, L"nexchat");
		nid.hIcon = icon_for (shown_state = NX_TRAY_QUIET);
		add_icon ();
	}
	return added;
}

void
nx_tray_free (void)
{
	if (added)
		Shell_NotifyIconW (NIM_DELETE, &nid);
	added = FALSE;
	if (nid.hIcon)
		DestroyIcon (nid.hIcon);
	nid.hIcon = NULL;
}

void
nx_tray_set (int state, int count, const char *tooltip)
{
	wchar_t *w;

	if (!added)
		return;
	if (state != shown_state)
	{
		HICON old = nid.hIcon;
		nid.hIcon = icon_for (shown_state = state);
		nid.uFlags = NIF_ICON;
		Shell_NotifyIconW (NIM_MODIFY, &nid);
		if (old)
			DestroyIcon (old);
	}
	w = g_utf8_to_utf16 (tooltip ? tooltip : "", -1, NULL, NULL, NULL);
	wcsncpy (nid.szTip, w ? w : L"", G_N_ELEMENTS (nid.szTip) - 1);
	nid.szTip[G_N_ELEMENTS (nid.szTip) - 1] = 0;
	g_free (w);
	nid.uFlags = NIF_TIP | NIF_SHOWTIP;
	Shell_NotifyIconW (NIM_MODIFY, &nid);
}
