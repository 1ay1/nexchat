// SPDX-License-Identifier: MIT
#include "prefs.hpp"

#include <algorithm>
#include <charconv>
#include <optional>
#include <utility>
#include <vector>

namespace nx::app {
namespace {

using Kind = Setting::Kind;

constexpr Setting yes(std::string_view name) { return {name, Kind::yes_no, 1, {}}; }
constexpr Setting no(std::string_view name) { return {name, Kind::yes_no, 0, {}}; }
constexpr Setting num(std::string_view name, int n) { return {name, Kind::number, n, {}}; }
constexpr Setting str(std::string_view name, std::string_view s = {}) { return {name, Kind::text, 0, s}; }

// The names are HexChat's: they're in people's files and in their scripts.
constexpr Setting table[] = {
    no("away_auto_unmark"), no("away_omit_alerts"), yes("away_on_lock"), str("away_reason", "I'm busy"),
    yes("away_show_once"), num("away_size_max", 300), num("away_timeout", 60), yes("away_track"),

    num("completion_amount", 5), no("completion_auto"), num("completion_sort", 1), str("completion_suffix", ","),

    no("dcc_auto_chat"), num("dcc_auto_recv", 1), yes("dcc_auto_resume"), num("dcc_blocksize", 1024),
    str("dcc_completed_dir"), str("dcc_dir"), yes("dcc_fast_send"), num("dcc_global_max_get_cps", 0),
    num("dcc_global_max_send_cps", 0), str("dcc_ip"), no("dcc_ip_from_server"), num("dcc_max_get_cps", 0),
    num("dcc_max_send_cps", 0), num("dcc_permissions", 0600), num("dcc_port_first", 0), num("dcc_port_last", 0),
    no("dcc_remove"), no("dcc_save_nick"), no("dcc_send_fillspaces"), num("dcc_stall_timeout", 60),
    num("dcc_timeout", 180),

    num("flood_ctcp_num", 5), num("flood_ctcp_time", 30), num("flood_msg_num", 5), num("flood_msg_time", 30),

    yes("gui_autoopen_chat"), yes("gui_autoopen_dialog"), yes("gui_autoopen_recv"), yes("gui_autoopen_send"),
    num("gui_chanlist_maxusers", 9999), num("gui_chanlist_minusers", 5), no("gui_compact"), no("gui_filesize_iec"),
    str("gui_font"), no("gui_focus_omitalerts"), no("gui_hide_menu"), yes("gui_input_attr"), yes("gui_input_blink"),
    yes("gui_input_cmdhelp"), num("gui_input_cursor", 0), yes("gui_input_icon"), yes("gui_input_nick"),
    num("gui_input_paste_max", 5), yes("gui_input_spell"), yes("gui_input_style"), yes("gui_join_dialog"),
    yes("gui_jump_button"), num("gui_lagometer", 1), num("gui_lang", 0), no("gui_mode_buttons"), no("gui_multiline"),
    num("gui_pane_left_size", 128), num("gui_pane_right_size", 100), num("gui_pane_right_size_min", 80),
    yes("gui_quit_dialog"), yes("gui_reactions"), no("gui_replies"), num("gui_search_pos", 0), no("gui_single"),
    no("gui_slist_fav"), num("gui_slist_select", 0), yes("gui_slist_skip"), yes("gui_tab_chans"),
    yes("gui_tab_dialogs"), no("gui_tab_dots"), yes("gui_tab_icons"), num("gui_tab_layout", 2),
    yes("gui_tab_middleclose"), num("gui_tab_newtofront", 2), num("gui_tab_pos", 1), no("gui_tab_scrollchans"),
    yes("gui_tab_server"), num("gui_tab_small", 0), yes("gui_tab_sort"), num("gui_tab_trunc", 20),
    yes("gui_tab_unread"), no("gui_tab_utils"), num("gui_throttlemeter", 1), yes("gui_topicbar"),
    num("gui_transparency", 255), yes("gui_tray"), no("gui_tray_away"), yes("gui_tray_blink"), yes("gui_tray_close"),
    no("gui_tray_minimize"), no("gui_tray_quiet"), no("gui_typing_chat"), no("gui_typing_send"),
    no("gui_typing_show"), no("gui_ulist_buttons"), no("gui_ulist_chatfont"), yes("gui_ulist_color"),
    yes("gui_ulist_count"), str("gui_ulist_doubleclick", "QUERY %s"), no("gui_ulist_hide"), yes("gui_ulist_icons"),
    num("gui_ulist_pos", 3), no("gui_ulist_show_hosts"), num("gui_ulist_sort", 0), yes("gui_ulist_style"),
    num("gui_url_mod", 0), yes("gui_url_preview"), no("gui_usermenu"), num("gui_win_fullscreen", 0),
    num("gui_win_height", 400), num("gui_win_left", 0), no("gui_win_modes"), yes("gui_win_nick"),
    yes("gui_win_save"), num("gui_win_state", 0), no("gui_win_swap"), num("gui_win_top", 0), no("gui_win_ucount"),
    num("gui_win_width", 640), yes("gui_zoom_keys"),

    num("identd_port", 113), no("identd_server"),

    no("input_balloon_chans"), no("input_balloon_hilight"), no("input_balloon_priv"), no("input_beep_chans"),
    no("input_beep_hilight"), no("input_beep_priv"), str("input_command_char", "/"), yes("input_filter_beep"),
    no("input_flash_chans"), yes("input_flash_hilight"), yes("input_flash_priv"), no("input_perc_ascii"),
    no("input_perc_color"), no("input_tray_chans"), yes("input_tray_hilight"), yes("input_tray_priv"),

    yes("irc_answers_here"), no("irc_auto_rejoin"), str("irc_avatar"), num("irc_ban_type", 1),
    yes("irc_bouncer_sync"), yes("irc_cap_server_time"), yes("irc_chathistory"), no("irc_conf_mode"),
    str("irc_display_name"), str("irc_extra_hilight"), yes("irc_group_joinpart"), no("irc_hide_nickchange"),
    no("irc_hide_version"), no("irc_hidehost"), yes("irc_history_events"), str("irc_id_ntext"), str("irc_id_ytext"),
    no("irc_invisible"), num("irc_join_delay", 5), yes("irc_logging"), str("irc_logmask", "%n/%c.log"),
    yes("irc_metadata"), str("irc_nick1"), str("irc_nick2"), str("irc_nick3"), str("irc_nick_hilight"),
    str("irc_no_hilight", "NickServ,ChanServ,InfoServ,N,Q"), num("irc_notice_pos", 0),
    str("irc_part_reason", "Leaving"), str("irc_quit_reason", "Leaving"), no("irc_raw_modes"),
    str("irc_real_name"), yes("irc_reconnect_rejoin"), no("irc_servernotice"), no("irc_skip_motd"),
    num("irc_smart_filter", 0), str("irc_user_name"), no("irc_wallops"), yes("irc_who_join"),
    yes("irc_whois_front"),

    yes("net_auto_reconnect"), no("net_auto_reconnectonfail"), str("net_bind_host"), no("net_keyring"), num("net_ping_timeout", 60),
    no("net_proxy_auth"), str("net_proxy_host"), str("net_proxy_pass"), num("net_proxy_port", 0),
    num("net_proxy_type", 0), num("net_proxy_use", 0), str("net_proxy_user"), num("net_reconnect_delay", 10),
    yes("net_throttle"),

    num("notify_timeout", 15), no("notify_whois_online"), no("perl_warnings"),

    yes("stamp_log"), str("stamp_log_format", "%b %d %H:%M:%S "), yes("stamp_text"),
    str("stamp_text_format", "%H:%M "),

    no("text_autocopy_color"), no("text_autocopy_stamp"), yes("text_autocopy_text"), str("text_background"),
    yes("text_color_nicks"), yes("text_day_sep"), str("text_font", "Monospace 9"),
    str("text_font_alternative", "Noto Sans Mono,Noto Sans Mono CJK SC,monospace"),
    str("text_font_main", "Monospace 9"), yes("text_group"), yes("text_indent"), num("text_max_indent", 256),
    num("text_max_lines", 5000), yes("text_replay"), no("text_search_case_match"), yes("text_search_follow"),
    no("text_search_highlight_all"), no("text_search_regexp"), yes("text_show_marker"), yes("text_show_sep"),
    str("text_spell_langs", "en"), no("text_stripcolor_msg"), yes("text_stripcolor_replay"),
    yes("text_stripcolor_topic"), yes("text_thin_sep"), no("text_transparent"), yes("text_wordwrap"),
    num("text_zoom", 100),

    yes("url_grabber"), num("url_grabber_limit", 100), no("url_logging"),
};

std::optional<int> to_int(std::string_view s) {
    int n = 0;
    const auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), n);
    if (ec != std::errc{} || end != s.data() + s.size()) return std::nullopt;
    return n;
}

/// A login name may have what a nick can't: that becomes '_'.
std::string as_nick(std::string name) {
    const auto digit = [](char c) { return c >= '0' && c <= '9'; };
    for (char& c : name)
        if (!((c >= 'a' && c <= '}') || (c >= 'A' && c <= '`') || digit(c) || c == '-')) c = '_';
    if (name.empty()) return "user";
    if (name.front() == '-' || digit(name.front())) name.insert(0, 1, '_');
    return name;
}

}  // namespace

std::span<const Setting> settings() {
    static const auto sorted = [] {
        std::vector<Setting> v{std::begin(table), std::end(table)};
        std::ranges::sort(v, {}, &Setting::name);
        return v;
    }();
    return sorted;
}

const Setting* find_setting(std::string_view name) {
    const auto all = settings();
    const auto it = std::ranges::lower_bound(all, name, {}, &Setting::name);
    return it != all.end() && it->name == name ? &*it : nullptr;
}

Prefs::Prefs(store::Conf conf, std::string_view user, std::string_view home) : conf_(std::move(conf)) {
    const auto nick = as_nick(std::string{user});
    for (const auto& [name, value] : std::initializer_list<std::pair<std::string_view, std::string>>{
             {"irc_nick1", nick}, {"irc_nick2", nick + "_"}, {"irc_nick3", nick + "__"},
             {"irc_user_name", nick}, {"irc_real_name", nick}, {"dcc_dir", std::string{home} + "/Downloads"}})
        if (!conf_.has(name)) conf_.set(name, value);
}

int Prefs::number(std::string_view name) const {
    const auto* s = find_setting(name);
    return conf_.number(name, s ? s->number : 0);
}

std::string Prefs::text(std::string_view name) const {
    const auto* s = find_setting(name);
    if (s && s->kind != Kind::text) return std::to_string(number(name));
    return std::string{conf_.get(name, s ? s->text : std::string_view{})};
}

bool Prefs::set(std::string_view name, std::string_view value) {
    const auto* s = find_setting(name);
    if (!s) return false;
    if (s->kind == Kind::text) {
        if (value.find_first_of("\r\n") != value.npos) return false;   // it'd be another setting in the file
        conf_.set(name, value);
        return true;
    }
    auto n = to_int(value);
    if (s->kind == Kind::yes_no) {
        if (irc::same_name(value, "on", irc::CaseMapping::ascii)) n = 1;
        if (irc::same_name(value, "off", irc::CaseMapping::ascii)) n = 0;
        if (n) n = *n != 0;
    }
    if (n) conf_.set(name, *n);
    return n.has_value();
}

}  // namespace nx::app
