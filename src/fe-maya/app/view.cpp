// SPDX-License-Identifier: MIT
// view.cpp: the frame, and the link preview over it

#include "ui.hpp"

namespace nx::tui {

void Ui::open_preview(const std::string& url) {
    preview = Preview{true, true, url, {}, 0, 0, {}, preview.gen + 1};
    struct Ask { unsigned gen; };
    const int cols = std::clamp(W - 8, 10, 120), rows = std::clamp(H - 8, 4, 40);
    nx_core_image_fetch(url.c_str(), cols, rows * 2,
        [](void* ud, int w, int h, const unsigned char* rgb, const char* err) {
            auto* a = static_cast<Ask*>(ud);
            Ui& u = ui();
            if (u.preview.open && u.preview.gen == a->gen) {
                u.preview.loading = false;
                if (rgb && w > 0 && h > 0) {
                    u.preview.w = w; u.preview.h = h;
                    u.preview.rgb.assign(rgb, rgb + static_cast<std::size_t>(w) * h * 3);
                } else {
                    u.preview.error = err ? err : "not an image";
                }
                u.dirty = true;
            }
            delete a;
        }, new Ask{preview.gen});
    dirty = true;
}

maya::Element Ui::preview_element(int sw, int sh) const {
    using namespace maya::dsl;
    const Preview& p = preview;
    std::vector<Rich> body;
    int inner = 0;
    if (p.loading || !p.error.empty() || p.rgb.empty()) {
        const std::string t = p.loading ? "loading…" : "can't show it: " + p.error;
        inner = std::min(std::max(30, display_width(t) + 2), std::max(10, sw - 4));
        body.push_back(Rich{t, role::muted()}.fit(inner));
    } else {
        inner = std::min(p.w, std::max(1, sw - 4));
        const int rows = std::min((p.h + 1) / 2, std::max(1, sh - 4));
        auto px = [&](int x, int y) {
            if (y >= p.h) y = p.h - 1;
            const unsigned char* c = &p.rgb[(static_cast<std::size_t>(y) * p.w + x) * 3];
            return maya::Color::rgb(c[0], c[1], c[2]);
        };
        for (int r = 0; r < rows; ++r) {
            Rich row;
            for (int x = 0; x < inner; ++x)
                row.append("▀", Style{}.with_fg(px(x, r * 2)).with_bg(px(x, r * 2 + 1)));
            body.push_back(std::move(row));
        }
    }
    const int w = inner + 4;
    std::vector<Rich> card;
    Rich top{"╭─ ", role::border()};
    std::string title = p.url;
    if (display_width(title) > w - 8) title = Rich{title}.take(std::max(1, w - 9)).text + "…";
    top.append(title, role::text());
    top.append(" ", role::border());
    std::string fill;
    for (int i = top.width(); i < w - 1; ++i) fill += "─";
    top.append(fill, role::border());
    top.append("╮", role::border());
    card.push_back(std::move(top));
    for (auto& r : body) {
        Rich row{"│ ", role::border()};
        row.append(r);
        row.append(" │", role::border());
        card.push_back(std::move(row));
    }
    Rich foot{"╰", role::border()};
    const Rich hint{" Esc close · Enter open ", role::muted()};
    std::string f2;
    for (int i = 1 + hint.width(); i < w - 2; ++i) f2 += "─";
    foot.append(f2 + "─", role::border());
    foot.append(hint);
    foot.append("╯", role::border());
    card.push_back(foot.fit(w));
    const int x = std::max(0, (sw - w) / 2), y = std::max(0, (sh - static_cast<int>(card.size())) / 2);
    return (v(stack_rows(card)) | padding(y, 0, 0, x)).build();
}

bool Ui::animating() {
    const Network* n = cur_net();
    const Buffer* b = current();
    int queued = 0;
    const bool sending = nx_core_sending(core_key(cur), &queued) > 0 || queued > 0;
    if (!sending) sending_since = {};
    else if (sending_since.time_since_epoch().count() == 0) sending_since = std::chrono::steady_clock::now();
    return sending || (n && n->connecting) || (b && !b->typing.empty());
}

std::string Ui::input_prompt_text() {
    Network* n = cur_net();
    return " " + (n && !n->nick.empty() ? n->nick : std::string("nexchat")) + " ❯ ";
}

maya::Element Ui::view() {
    using namespace maya::dsl;
    Buffer* b = current();
    Network* n = cur_net();
    const int w = W, h = H;

    // the input's prompt is the nick, like the GUI's nick button, then ❯
    {
        const std::string p = input_prompt_text();
        const std::size_t arrow = p.rfind("❯");
        Rich pr;
        pr.append(p.substr(0, arrow), n && n->away ? role::away() : role::title());
        pr.append(p.substr(arrow), role::muted());
        input.set_prompt(std::move(pr));
    }
    if (b) {
        const char* what = b->kind == ChanKind::Channel ? "Message "
                         : b->kind == ChanKind::Query ? "Message " : "";
        input.set_placeholder(*what ? std::string(what) + b->name : "Type a /command");
    }

    StatusBar status;
    if (n) {
        status.nick = n->nick;
        status.network = n->name;
        status.lag = n->connected ? n->lag : -1;
        status.away = n->away;
        status.connecting = n->connecting;
    }
    if (b) {
        // "alice is typing…": the dots are drawn, animated
        std::string ty = b->typing;
        for (const char* tail : {"…", "..."})
            if (ty.size() >= std::strlen(tail) && ty.compare(ty.size() - std::strlen(tail), std::string::npos, tail) == 0)
                ty.erase(ty.size() - std::strlen(tail));
        status.typing_live = ty;
        // what you said and the server doesn't have yet, once it takes a while
        int queued = 0;
        const int waiting = nx_core_sending(core_key(cur), &queued);
        if ((waiting > 0 || queued > 0) && sending_since.time_since_epoch().count() != 0
            && std::chrono::steady_clock::now() - sending_since > std::chrono::milliseconds{500}) {
            const std::string what = waiting > 0 && nx_core_sending_text(core_key(cur), 0) ? nx_core_sending_text(core_key(cur), 0) : "";
            status.typing_live = queued > 1 ? "sending, " + std::to_string(queued) + " lines to go (/flushq stops)"
                               : what.empty() ? "sending" : "sending \u201c" + (what.size() > 40 ? std::string{} : what) + "\u201d";
            if (what.size() > 40 && queued <= 1) status.typing_live = "sending";
        }
        status.lines_below = static_cast<int>(b->view.lines_below(b->chat));
    }
    if (!toast.empty() && std::chrono::steady_clock::now() < toast_until) status.typing = toast;
    else if (const auto extra = std::ranges::count(input.text(), '\n'); extra > 0) {
        // a paste, or Shift+Enter: it waits to be looked over
        status.typing_live.clear();
        status.typing = std::to_string(extra + 1) + " lines: Enter sends them";
    }
    status.frame = anim_frame;
    status.hints = {"F10 menu", "^P commands", "F1 keys"};
    status.hot = hover_area == Area::Status ? status_hot : StatusBar::Hot::None;

    TopicBar topic;
    if (b) {
        topic.channel = b->name; topic.modes = b->modes; topic.topic = b->topic;
        // the count shows here when the user list (which has it) doesn't
        const bool users_shown = layout.panes(W, b->kind == ChanKind::Channel).users;
        if (!users_shown) topic.users = b->total ? b->total : static_cast<int>(b->users.size());
    }
    // a short screen keeps its rows for the chat: no topic bar under 16
    const bool has_topic = show_topic && b && b->kind == ChanKind::Channel && h >= 16;

    MainParts parts;
    parts.topic = has_topic ? &topic : nullptr;
    parts.tree = &tree;
    parts.buffer = b ? &b->chat : nullptr;
    parts.view = b ? &b->view : nullptr;
    chat_style.nick = n ? n->nick : std::string{};
    parts.chat_style = &chat_style;
    parts.users = b && b->kind == ChanKind::Channel ? &users : nullptr;
    parts.status = &status;
    // an almost-empty tab's card
    MainParts::Welcome welcome;
    if (b) {
        if (b->kind == ChanKind::Channel) {
            welcome.name = b->name;
            welcome.what = b->topic.empty() ? "A channel" : "";
            welcome.hints = {"Say hello — or type / for commands", "Ctrl-P finds anything"};
        } else if (b->kind == ChanKind::Query) {
            welcome.name = b->name;
            welcome.what = "A private conversation";
            welcome.hints = {"Only the two of you see this"};
        } else if (b->kind == ChanKind::Server) {
            welcome.name = b->name;
            welcome.what = n && n->connected ? "Connected" : "The network’s own messages";
            welcome.hints = {"/join #channel to go in one · Ctrl-S the networks", "F1 every key · Ctrl-P every command"};
        }
        parts.welcome = &welcome;
    }
    (void)status.row(w);                 // lays out the clickable spans
    status_spans = status.spans_;
    Rich find_r;
    if (find_open) {
        find_r = find_bar(w);
        parts.find = &find_r;
    }
    parts.input = &input;
    reply_text = reply_bar();
    parts.reply = &reply_text;
    parts.switcher = &switcher;
    parts.hover_div = hover_area == Area::TreeDivider || drag == Drag::TreeDiv ? MainParts::Div::Tree
                    : hover_area == Area::UsersDivider || drag == Drag::UsersDiv ? MainParts::Div::Users
                    : MainParts::Div::None;
    // nothing in the window is focused while a popup has the keys
    parts.focus = (dialog.is_open() || ctx.is_open() || menubar.is_open() || switcher.is_open())
                      ? Pane::Input : focus;

    // geometry (mirrors MainLayout's arithmetic, for the mouse)
    const int top = show_menu ? 1 : 0;
    const bool strip_on = layout.tabs() && layout.show_tree;
    const bool strip_top = strip_on && layout.switcher == MainLayout::Switcher::TabsTop;
    const int topic_rows = has_topic ? 2 : 0;
    const int body_y = top + topic_rows + (strip_top ? 2 : 0);
    const int body_h = std::max(0, h - top - topic_rows - (strip_on ? 2 : 0) - MainLayout::kBottomRows);
    const auto pn = layout.panes(w, parts.users != nullptr);
    const bool tree_on = pn.tree;
    const bool tree_right = layout.switcher == MainLayout::Switcher::TreeRight;
    const bool users_on = pn.users;
    const int tw = pn.tw, uw = pn.uw;
    const int chat_x = tree_on && !tree_right ? tw + 1 : 0;
    const int chat_w = pn.chat_w;
    r_menu = {0, 0, show_menu ? w : 0, show_menu ? 1 : 0};
    r_topic = {0, top + (strip_top ? 2 : 0), has_topic ? w : 0, has_topic ? 1 : 0};
    if (tree_right) {
        r_tree = {w - tw, body_y, tw, tree_on ? body_h : 0};
        r_tree_div = {w - tw - 1, body_y, tree_on ? 1 : 0, body_h};
    } else {
        r_tree = {0, body_y, tw, tree_on ? body_h : 0};
        r_tree_div = {tw, body_y, tree_on ? 1 : 0, body_h};
    }
    r_strip = {0, strip_top ? top : body_y + body_h + 1, strip_on ? w : 0, strip_on ? 1 : 0};
    r_chat = {chat_x, body_y, chat_w, body_h};
    r_users_div = {chat_x + chat_w, body_y, users_on ? 1 : 0, body_h};
    r_users = {chat_x + chat_w + 1, body_y, uw, users_on ? body_h : 0};
    r_status = {0, h - 4, w, 1};
    r_input = {1, h - 2, std::max(1, w - 2), 1};   // inside its frame (rows h-3..h-1)

    std::vector<maya::Element> rows;
    if (show_menu) {
        char clock[16];
        const std::time_t t = std::time(nullptr);
        std::strftime(clock, sizeof clock, "%H:%M", std::localtime(&t));
        rows.push_back(menubar.row(w, clock).element());
    }
    rows.push_back(layout.element(parts, w, h - top));
    maya::Element window = (v(std::move(rows)) | height(h)).build();

    std::vector<maya::Element> layers{std::move(window)};
    if (cmdpop.is_open() && focus == Pane::Input && !find_open) {
        // over the chat, its bottom on the input's frame, as wide as the
        // chat area (at least 64 columns), as tall as it needs
        const int pw = std::clamp(std::max(r_chat.w, 64), 20, w);
        const int px = std::clamp(r_chat.x, 0, std::max(0, w - pw));
        const int bottom = h - MainLayout::kBottomRows;   // the rule over the status row
        auto pr = cmdpop.rows(pw, std::max(3, std::min(bottom - top - 1, 20)));
        cmdpop_y = bottom - static_cast<int>(pr.size());
        cmdpop_x = px;
        cmdpop_h = static_cast<int>(pr.size());
        cmdpop_w = pw;
        layers.push_back((v(stack_rows(pr)) | padding(std::max(cmdpop_y, 0), 0, 0, px)).build());
    } else {
        cmdpop_h = 0;
    }
    if (menubar.is_open()) layers.push_back(menubar.overlay(w, h));
    if (ctx.is_open()) layers.push_back(ctx.element(w, h));
    if (netlist.is_open()) layers.push_back(netlist.element(w, h));
    if (prefs.is_open()) layers.push_back(prefs.element(w, h));
    if (chanlist.is_open()) layers.push_back(chanlist.element(w, h));
    if (people.is_open()) layers.push_back(people.element(w, h));
    if (transfers.is_open()) layers.push_back(transfers.element(w, h));
    if (tools.is_open()) layers.push_back(tools.element(w, h));
    if (bouncer.is_open()) layers.push_back(bouncer.element(w, h));
    if (preview.open) layers.push_back(preview_element(w, h));
    if (dialog.is_open()) layers.push_back(dialog.element(w, h));
    if (layers.size() == 1) return std::move(layers[0]);
    return maya::detail::zstack(std::move(layers));
}

}  // namespace nx::tui
