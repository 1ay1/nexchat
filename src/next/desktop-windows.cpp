// SPDX-License-Identifier: MIT
// What the window asks of Windows, and what's done about what Windows tells it.
// That comes to a hidden window on the program's own thread, in the middle of
// mayag's reading of its messages: it goes through the inbox, so it's done as a
// message of the program (window.hpp).
#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <iterator>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <winsock2.h>
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <wtsapi32.h>

#include <openssl/crypto.h>

#include "bridge.h"
#include "desktop.hpp"
#include "lists.h"
#include "options.hpp"
#include "shell.hpp"
#include "tray.h"

namespace {

using nx::app::Core;
using nx::app::shell;
using nx::next::inbox;
namespace fs = std::filesystem;

constexpr const wchar_t* class_name = L"nexchat-desktop";
constexpr const wchar_t* ready_name = L"nexchat";       // its title once it takes commands
constexpr UINT           from_icon = WM_APP + 1;
constexpr ULONG_PTR      a_command = 0x6e786331;        // "nxc1", in WM_COPYDATA

bool testing() { return std::getenv("NEXCHAT_SELFTEST") || std::getenv("NEXCHAT_SHOT"); }

std::string text(const char* s) { return s ? s : ""; }

std::wstring wide(std::string_view s) {
    const int n = ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring out(static_cast<std::size_t>(n), L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
    return out;
}
std::string utf8(const fs::path& path) {
    const auto s = path.u8string();
    return {s.begin(), s.end()};
}

/// As much of it as fits, and never half a character.
template <std::size_t size> void put(wchar_t (&into)[size], std::string_view s) {
    auto w = wide(s);
    if (w.size() >= size) w.resize(size - (IS_HIGH_SURROGATE(w[size - 2]) ? 2 : 1));
    *std::ranges::copy(w, into).out = L'\0';
}

struct Desktop {
    HWND            hidden = nullptr, main = nullptr;
    NOTIFYICONDATAW icon{};
    UINT            taskbar_made = 0;       ///< Explorer started again: it has forgotten the icon
    bool            tray = false;           ///< there's to be an icon, not only for a notification
    bool            added = false;
    int             state = NX_TRAY_QUIET;
    std::string     noted;                  ///< the tab of the notification that's shown
} desk;

// ── the icon ────────────────────────────────────────────────────────────

HICON icon_for(int state) {
    int n = 0;
    const unsigned char* p = nx_tray_pixels(state, &n);
    BITMAPV5HEADER h{};
    h.bV5Size = sizeof h;
    h.bV5Width = n, h.bV5Height = -n;       // the top row first
    h.bV5Planes = 1, h.bV5BitCount = 32, h.bV5Compression = BI_BITFIELDS;
    h.bV5RedMask = 0x00ff0000, h.bV5GreenMask = 0x0000ff00, h.bV5BlueMask = 0x000000ff, h.bV5AlphaMask = 0xff000000;
    void* bits = nullptr;
    const HDC dc = ::GetDC(nullptr);
    const HBITMAP color = ::CreateDIBSection(dc, reinterpret_cast<BITMAPINFO*>(&h), DIB_RGB_COLORS, &bits, nullptr, 0);
    ::ReleaseDC(nullptr, dc);
    if (!color) return nullptr;
    auto* to = static_cast<unsigned char*>(bits);
    for (int i = 0; i < n * n; ++i, p += 4, to += 4) to[0] = p[2], to[1] = p[1], to[2] = p[0], to[3] = p[3];
    const HBITMAP mask = ::CreateBitmap(n, n, 1, 1, nullptr);
    ICONINFO info{TRUE, 0, 0, mask, color};
    const HICON icon = ::CreateIconIndirect(&info);
    ::DeleteObject(color);
    ::DeleteObject(mask);
    return icon;
}

bool add_icon() {
    if (!desk.hidden) return false;
    auto& i = desk.icon;
    i.cbSize = sizeof i;
    i.hWnd = desk.hidden;
    i.uID = 1;
    i.uCallbackMessage = from_icon;
    if (!i.hIcon) i.hIcon = icon_for(desk.state);
    if (!i.szTip[0]) put(i.szTip, "nexchat");
    i.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
    desk.added = ::Shell_NotifyIconW(NIM_ADD, &i);
    if (desk.added) {
        i.uVersion = NOTIFYICON_VERSION_4;
        ::Shell_NotifyIconW(NIM_SETVERSION, &i);
    }
    return desk.added;
}
void remove_icon() {
    if (std::exchange(desk.added, false)) ::Shell_NotifyIconW(NIM_DELETE, &desk.icon);
    if (desk.icon.hIcon) ::DestroyIcon(std::exchange(desk.icon.hIcon, nullptr));
    desk.noted.clear();
}

/// The items from `i` on that are this deep.
HMENU menu_of(const nx_tray_item* items, int n, int& i, int depth) {
    const HMENU menu = ::CreatePopupMenu();
    while (i < n && items[i].depth >= depth) {
        const auto& item = items[i++];
        if (!item.label) {
            ::AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
            continue;
        }
        std::wstring label;
        for (const wchar_t c : wide(item.label)) label.append(c == L'&' ? 2 : 1, c);    // one alone underlines
        const UINT flags = (item.on > 0 ? MF_CHECKED : 0u) | (item.off ? MF_GRAYED : 0u);
        if (i < n && items[i].depth > item.depth)
            ::AppendMenuW(menu, flags | MF_POPUP, reinterpret_cast<UINT_PTR>(menu_of(items, n, i, depth + 1)), label.c_str());
        else ::AppendMenuW(menu, flags, static_cast<UINT_PTR>(item.id), label.c_str());
    }
    return menu;
}
void show_menu() {
    int n = 0, i = 0;
    const auto* items = nx_tray_items(&n);
    const HMENU menu = menu_of(items, n, i, 0);
    POINT at{};
    ::GetCursorPos(&at);
    // it closes with a click elsewhere only if a window of ours is in front
    ::SetForegroundWindow(desk.hidden);
    const int id = ::TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, at.x, at.y, 0, desk.hidden, nullptr);
    ::PostMessageW(desk.hidden, WM_NULL, 0, 0);
    ::DestroyMenu(menu);
    if (id) nx_tray_picked(id);
}

void icon_said(UINT what) {
    switch (what) {
        case NIN_SELECT:
        case NIN_KEYSELECT: nx_tray_clicked(); break;
        case WM_CONTEXTMENU: show_menu(); break;
        case NIN_BALLOONUSERCLICK:
            inbox().put([tab = desk.noted] { nx_core_notification_picked(tab.c_str(), nullptr); });
            [[fallthrough]];
        case NIN_BALLOONTIMEOUT:
        case NIN_BALLOONHIDE:
            desk.noted.clear();
            if (!desk.tray) remove_icon();
    }
}

// ── the hidden window ───────────────────────────────────────────────────

LRESULT CALLBACK heard_message(HWND h, UINT message, WPARAM w, LPARAM l) {
    if (desk.taskbar_made && message == desk.taskbar_made) {
        if (std::exchange(desk.added, false) && desk.tray) add_icon();
        return 0;
    }
    switch (message) {
        case from_icon: icon_said(LOWORD(l)); return 0;
        case WM_SETTINGCHANGE:              // light or dark: the message that comes looks
            if (l && std::wstring_view{reinterpret_cast<const wchar_t*>(l)} == L"ImmersiveColorSet") nx_loop_wake();
            return 0;
        case WM_POWERBROADCAST:
            if (w == PBT_APMRESUMEAUTOMATIC) inbox().put([] { shell().ask(Core::NetworkBack{}); });
            return TRUE;
        case WM_WTSSESSION_CHANGE:
            if (w == WTS_SESSION_LOCK || w == WTS_SESSION_UNLOCK) inbox().put([on = w == WTS_SESSION_LOCK] { shell().ask(Core::Locked{on}); });
            return 0;
        case WM_COPYDATA: {
            const auto* data = reinterpret_cast<const COPYDATASTRUCT*>(l);
            if (!data || data->dwData != a_command || !data->lpData) return FALSE;
            inbox().put([command = std::string{static_cast<const char*>(data->lpData), data->cbData}] { nx::next::run_command(*shell().core, command); });
            return TRUE;
        }
    }
    return ::DefWindowProcW(h, message, w, l);
}

// ── the window ──────────────────────────────────────────────────────────

/// The biggest of the thread's windows that nobody owns: the rest are its own.
BOOL CALLBACK look_at(HWND h, LPARAM best) {
    auto& found = *reinterpret_cast<HWND*>(best);
    if (h == desk.hidden || ::GetWindow(h, GW_OWNER) || !::IsWindowVisible(h)) return TRUE;
    const auto area = [](HWND of) {
        RECT r{};
        ::GetWindowRect(of, &r);
        return static_cast<long long>(r.right - r.left) * (r.bottom - r.top);
    };
    if (!found || area(h) > area(found)) found = h;
    return TRUE;
}
HWND main_window() {
    if (!desk.main || !::IsWindow(desk.main)) {
        desk.main = nullptr;
        ::EnumThreadWindows(::GetCurrentThreadId(), look_at, reinterpret_cast<LPARAM>(&desk.main));
    }
    return desk.main;
}

// ── files ───────────────────────────────────────────────────────────────

/// A COM object, released when it goes.
template <class T> struct Com {
    T* p = nullptr;
    Com() = default;
    Com(const Com&) = delete;
    Com& operator=(const Com&) = delete;
    ~Com() { if (p) p->Release(); }
    T* operator->() const { return p; }
    explicit operator bool() const { return p; }
};

/// `initial`: the folder to begin in, or a file in it to begin with.
void begin_at(IFileDialog& dialog, const std::string& initial) {
    if (initial.empty()) return;
    std::error_code none;
    fs::path dir{wide(initial)};
    if (!fs::is_directory(dir, none)) {
        dialog.SetFileName(dir.filename().c_str());
        dir = dir.parent_path();
    }
    Com<IShellItem> folder;     // the shell doesn't take a '/'
    if (dir.is_absolute() && SUCCEEDED(::SHCreateItemFromParsingName(dir.make_preferred().c_str(), nullptr, IID_PPV_ARGS(&folder.p)))) dialog.SetFolder(folder.p);
}

std::vector<std::string> choose(const std::string& title, const std::string& initial, int flags) {
    std::vector<std::string> paths;
    const auto add = [&](IShellItem* item) {
        PWSTR path = nullptr;
        if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) paths.push_back(utf8(path));
        ::CoTaskMemFree(path);
    };
    const bool save = flags & NX_FILE_SAVE;
    Com<IFileDialog> dialog;
    if (FAILED(::CoCreateInstance(save ? CLSID_FileSaveDialog : CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog.p)))) return paths;
    FILEOPENDIALOGOPTIONS how = 0;
    dialog->GetOptions(&how);
    how |= FOS_FORCEFILESYSTEM | FOS_NOCHANGEDIR;
    if (flags & NX_FILE_FOLDER) how |= FOS_PICKFOLDERS;
    if (!save && (flags & NX_FILE_MULTI)) how |= FOS_ALLOWMULTISELECT;
    dialog->SetOptions(how);
    if (!title.empty()) dialog->SetTitle(wide(title).c_str());
    begin_at(*dialog.p, initial);
    if (FAILED(dialog->Show(nullptr))) return paths;

    Com<IFileOpenDialog> open;
    Com<IShellItemArray> items;
    if (!save && SUCCEEDED(dialog->QueryInterface(IID_PPV_ARGS(&open.p))) && SUCCEEDED(open->GetResults(&items.p))) {
        DWORD n = 0;
        items->GetCount(&n);
        for (DWORD i = 0; i < n; ++i)
            if (Com<IShellItem> item; SUCCEEDED(items->GetItemAt(i, &item.p))) add(item.p);
    } else if (Com<IShellItem> item; SUCCEEDED(dialog->GetResult(&item.p))) add(item.p);
    return paths;
}

}  // namespace

namespace nx::next {

/// In %APPDATA%, or with a file "portable-mode" where nexchat was unpacked, there.
std::string config_dir() {
    wchar_t exe[32768];
    ::GetModuleFileNameW(nullptr, exe, static_cast<DWORD>(std::size(exe)));
    auto root = fs::path{exe}.parent_path();
    if (root.filename() == L"bin") root = root.parent_path();
    std::error_code none;
    if (fs::exists(root / "portable-mode", none)) return utf8(root / "config");
    PWSTR data = nullptr;
    const bool known = SUCCEEDED(::SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &data));
    const auto dir = utf8((known ? fs::path{data} : root) / "nexchat");
    ::CoTaskMemFree(data);
    return dir;
}

}  // namespace nx::next

namespace nx::next::desktop {

void look() {
    // "~" is read from it
    if (const char* home = std::getenv("USERPROFILE"); home && !std::getenv("HOME")) ::_putenv_s("HOME", home);
    WNDCLASSW c{};
    c.lpfnWndProc = heard_message;
    c.hInstance = ::GetModuleHandleW(nullptr);
    c.lpszClassName = class_name;
    ::RegisterClassW(&c);
    // never shown, but not message-only: those aren't told about the taskbar or the colours
    desk.hidden = ::CreateWindowExW(WS_EX_TOOLWINDOW, class_name, L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, c.hInstance, nullptr);
    if (!desk.hidden) return;
    desk.taskbar_made = ::RegisterWindowMessageW(L"TaskbarCreated");
    ::WTSRegisterSessionNotification(desk.hidden, NOTIFY_FOR_THIS_SESSION);
}
void start() {
    if (desk.hidden) ::SetWindowTextW(desk.hidden, ready_name);
}
void heard(const Event&) {
    for (const auto& work : inbox().take()) work();
}

std::optional<int> hand_over(const Options& o) {
    HWND there = ::FindWindowW(class_name, ready_name);
    // one that's just starting takes them in a moment: two links opened at once
    for (int i = 0; !there && i < 200 && ::FindWindowW(class_name, nullptr); ++i) {
        ::Sleep(50);
        there = ::FindWindowW(class_name, ready_name);
    }
    if (!there) return {};
    // it may come to the front: we were started by a click, it wasn't
    DWORD process = 0;
    ::GetWindowThreadProcessId(there, &process);
    ::AllowSetForegroundWindow(process);

    std::vector<std::string> commands;
    for (const auto& url : o.urls)
        if (std::ranges::none_of(url, [](char c) { return static_cast<unsigned char>(c) < ' '; })) commands.push_back("url " + url);
    if (!o.command.empty()) commands.push_back(o.command);
    if (commands.empty()) commands.emplace_back("gui FOCUS");
    for (auto& c : commands) {
        COPYDATASTRUCT data{a_command, static_cast<DWORD>(c.size()), c.data()};
        DWORD_PTR took = 0;
        if (!::SendMessageTimeoutW(there, WM_COPYDATA, 0, reinterpret_cast<LPARAM>(&data), SMTO_ABORTIFHUNG, 10'000, &took) || !took) return 1;
    }
    return 0;
}

}  // namespace nx::next::desktop

extern "C" {

/// Something was picked in a menu: the message that comes looks what.
void nx_loop_wake(void) { inbox().put([] {}); }

int nx_system_dark(void) {
    DWORD light = 1, size = sizeof light;
    ::RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size);
    return !light;
}
const char* nx_system_font(int) { return nullptr; }     // mayag starts with the system's

const char* nx_about(void) {
    static const std::string about = [] {
        // GetVersionEx says what the manifest wants to hear
        RTL_OSVERSIONINFOW v{};
        v.dwOSVersionInfoSize = sizeof v;
        std::string system = "Windows";
        const auto ask = reinterpret_cast<LONG(WINAPI*)(RTL_OSVERSIONINFOW*)>(reinterpret_cast<void*>(::GetProcAddress(::GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion")));
        if (ask && ask(&v) == 0) system += (v.dwBuildNumber >= 22000 ? " 11" : " " + std::to_string(v.dwMajorVersion)) + " (build " + std::to_string(v.dwBuildNumber) + ")";
        return "System\t" + system + "\nTLS\t" + OpenSSL_version(OPENSSL_VERSION);
    }();
    return about.c_str();
}

void nx_ui_bell(void) { if (!testing()) ::MessageBeep(MB_OK); }
void nx_ui_flash(void) {
    if (testing() || !main_window()) return;
    FLASHWINFO how{sizeof how, desk.main, FLASHW_ALL | FLASHW_TIMERNOFG, 3, 0};
    ::FlashWindowEx(&how);
}

// The icon's: without one in the tray there's one for as long as it's shown.
void nx_ui_notify(const char* title, const char* body, const char* tab) {
    if (nx_tray_quiet() || testing() || (!desk.added && !add_icon())) return;
    auto& i = desk.icon;
    const bool alone = !body || !*body;     // no text would take away the last one
    put(i.szInfoTitle, alone ? "" : text(title));
    put(i.szInfo, text(alone ? title : body));
    i.uFlags = NIF_INFO;
    i.dwInfoFlags = NIIF_NOSOUND | NIIF_RESPECT_QUIET_TIME;
    if (::Shell_NotifyIconW(NIM_MODIFY, &i)) desk.noted = text(tab);
}
void nx_ui_notify_withdraw(const char* tab) {
    if (!tab || !*tab || desk.noted != tab) return;
    desk.icon.szInfo[0] = desk.icon.szInfoTitle[0] = L'\0';
    desk.icon.uFlags = NIF_INFO;
    ::Shell_NotifyIconW(NIM_MODIFY, &desk.icon);
    desk.noted.clear();
    if (!desk.tray) remove_icon();
}

/// The dialog has a message loop of its own, for as long as someone looks
/// around: on our thread nothing would be drawn or answered meanwhile.
int nx_ui_choose_file(const char* title, const char* initial, int flags, nx_files_done done, void* ud) {
    if (testing()) return 0;
    std::thread{[=, title = text(title), initial = text(initial)] {
        const HRESULT com = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        auto paths = choose(title, initial, flags);
        if (SUCCEEDED(com)) ::CoUninitialize();
        inbox().put([=, paths = std::move(paths)] {
            for (const auto& path : paths) done(ud, path.c_str());
            done(ud, nullptr);
        });
    }}.detach();
    return 1;
}

// ── tray.h ──────────────────────────────────────────────────────────────

int nx_tray_new(void) { return desk.tray = desk.added || add_icon(); }
void nx_tray_free(void) {
    desk.tray = false;
    remove_icon();
}
void nx_tray_set(int state, int, const char* tooltip) {
    if (!desk.added) return;
    const HICON old = desk.icon.hIcon;
    const bool other = std::exchange(desk.state, state) != state;
    if (other) desk.icon.hIcon = icon_for(state);
    put(desk.icon.szTip, text(tooltip));
    desk.icon.uFlags = NIF_ICON | NIF_TIP | NIF_SHOWTIP;
    ::Shell_NotifyIconW(NIM_MODIFY, &desk.icon);
    if (other && old) ::DestroyIcon(old);
}

int nx_window_can_hide(void) { return desk.tray && desk.added && main_window(); }
int nx_window_hidden(void) { return desk.main && !::IsWindowVisible(desk.main); }
void nx_window_show(int show) {
    const HWND w = main_window();
    if (!w) return;
    if (!show) return (void)::ShowWindow(w, SW_HIDE);
    ::ShowWindow(w, ::IsIconic(w) ? SW_RESTORE : SW_SHOW);
    ::SetForegroundWindow(w);
}
void nx_window_token(const char*) {}
const char* nx_window_token_take(void) { return ""; }

}  // extern "C"
