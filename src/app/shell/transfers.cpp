// SPDX-License-Identifier: MIT
// File transfers and direct chats for the UI: bridge.h's nx_core_dcc_*, and
// the questions and windows that come with them.
#include "shell.hpp"

namespace nx::app {
namespace {

using Do = Core::Transfer::Do;

void ask_core(nx_key id, Do what) { shell().ask(Core::Transfer{static_cast<int>(id), what}); }

}  // namespace

void transfer_offer(const dcc::Ask& a) {
    nx_ui_confirm(a.question.c_str(), [](void* ud, int yes) {
        // no: it stays on the list, as an offer that wasn't asked about does
        if (yes) ask_core(reinterpret_cast<nx_key>(ud), Do::accept);
    }, reinterpret_cast<void*>(static_cast<nx_key>(a.id)));
}

void transfer_choose(const dcc::Choose& c) {
    command({c.tab, "getfile", "-multi \"" + c.command + "\" \"Send file to " + c.nick + "\""});
}

void transfer_listed(const dcc::Listed& l) {
    using Kind = dcc::Item::Kind;
    const auto& prefs = shell().core->prefs;
    // a chat has a tab of its own: that's its window
    if (l.kind == Kind::send && prefs.on("gui_autoopen_send")) nx_ui_open_transfers(0);
    if (l.kind == Kind::receive && prefs.on("gui_autoopen_recv")) nx_ui_open_transfers(1);
}

}  // namespace nx::app

using namespace nx::app;

extern "C" {

int nx_core_dcc_count(void) { return shell().core ? static_cast<int>(shell().core->transfers.items().size()) : 0; }

void nx_core_dcc_get(int i, nx_dcc* out) {
    *out = {};
    out->nick = out->file = "";
    out->eta = -1;
    if (i < 0 || i >= nx_core_dcc_count()) return;
    const auto& t = shell().core->transfers.items()[static_cast<std::size_t>(i)];
    out->id = static_cast<nx_key>(t.id);
    out->kind = static_cast<int>(t.kind);
    out->state = static_cast<int>(t.state);
    out->nick = t.nick.c_str();
    out->file = t.file.c_str();
    out->size = t.size;
    out->pos = t.pos;
    out->cps = static_cast<double>(t.cps);
    if (t.state == nx::dcc::Item::State::active && t.cps > 0 && t.size >= t.pos) out->eta = static_cast<long>((t.size - t.pos) / t.cps);
}

void nx_core_dcc_accept(nx_key id) { ask_core(id, Do::accept); }
void nx_core_dcc_abort(nx_key id) { ask_core(id, Do::abort); }
void nx_core_dcc_resume(nx_key id) { ask_core(id, Do::resume); }
void nx_core_dcc_clear(void) { ask_core(0, Do::clear); }

}  // extern "C"
