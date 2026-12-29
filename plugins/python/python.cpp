// SPDX-License-Identifier: MIT
// Python scripts: CPython inside nexchat, and the module `hexchat` they import.
// One interpreter for all of them (numpy and the like can't live in a second
// one), each script with globals of its own.

#define PY_SSIZE_T_CLEAN
#include <Python.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#define EXPORT extern "C" __declspec(dllexport)
#else
#include <dlfcn.h>
#include <fcntl.h>
#include <unistd.h>
#define EXPORT extern "C" __attribute__((visibility("default")))
#endif

#include "hexchat-plugin.h"

namespace {

namespace fs = std::filesystem;

hexchat_plugin* ph = nullptr;   // the header's macros want this name; null when we're unloaded

constexpr const char* console_tab = ">>python<<";
constexpr const char* usage = "Usage: /PY LOAD   <filename>\n"
                              "           UNLOAD <filename|name>\n"
                              "           RELOAD <filename|name>\n"
                              "           LIST\n"
                              "           EXEC <command>\n"
                              "           CONSOLE\n"
                              "           ABOUT";

/// Owns one reference.
class Ref {
public:
    Ref() = default;
    explicit Ref(PyObject* o) : o_(o) {}
    Ref(const Ref& r) : o_(r.o_) { Py_XINCREF(o_); }
    Ref(Ref&& r) noexcept : o_(r.o_) { r.o_ = nullptr; }
    Ref& operator=(Ref r) noexcept { return std::swap(o_, r.o_), *this; }
    ~Ref() { Py_XDECREF(o_); }
    static Ref share(PyObject* o) { return Py_XINCREF(o), Ref{o}; }
    PyObject* get() const { return o_; }
    PyObject* release() { return std::exchange(o_, nullptr); }
    explicit operator bool() const { return o_; }

private:
    PyObject* o_ = nullptr;
};

// ── threads ─────────────────────────────────────────────────────────────
// nexchat may only be called while its own thread stands still. It does so
// while it's in Python (it needs the GIL to go on), so a script's thread waits
// until it is, and it doesn't leave before that thread is done.

std::thread::id         main_thread;
std::mutex              turn_mutex;
std::condition_variable turn_changed;
int                     inside = 0;    // how deep the main thread is in Python
int                     foreign = 0;   // threads that call nexchat, or wait to

#ifndef _WIN32
int wake_pipe[2] = {-1, -1};
#endif

template <class Until> void wait_without_gil(Until until) {
    PyThreadState* state = PyEval_SaveThread();
    {
        std::unique_lock lock{turn_mutex};
        turn_changed.wait(lock, until);
    }
    PyEval_RestoreThread(state);
}

/// In Python, from nexchat.
class Enter {
public:
    Enter() : state_(PyGILState_Ensure()), main_(std::this_thread::get_id() == main_thread) {
        if (main_) change(inside, 1);
    }
    ~Enter() {
        if (main_) {
            while (inside == 1 && foreign_now()) wait_without_gil([] { return foreign == 0; });
            change(inside, -1);
        }
        PyGILState_Release(state_);
    }
    Enter(const Enter&) = delete;
    Enter& operator=(const Enter&) = delete;

    static void change(int& count, int by) {
        {
            std::lock_guard lock{turn_mutex};
            count += by;
        }
        turn_changed.notify_all();
    }

private:
    static bool foreign_now() {
        std::lock_guard lock{turn_mutex};
        return foreign > 0;
    }
    PyGILState_STATE state_;
    bool             main_;
};

/// In nexchat, from Python.
class Turn {
public:
    Turn() : foreign_(std::this_thread::get_id() != main_thread) {
        if (!foreign_) return;
        Enter::change(foreign, 1);
#ifndef _WIN32
        if (inside == 0 && ::write(wake_pipe[1], "", 1) < 0) {}   // full: it's awake already
#endif
        wait_without_gil([] { return inside > 0 || !ph; });
    }
    ~Turn() {
        if (foreign_) Enter::change(foreign, -1);
    }
    Turn(const Turn&) = delete;
    Turn& operator=(const Turn&) = delete;

private:
    bool foreign_;
};

#ifdef _WIN32
int wake_cb(void*) {   // no pipes in select() there: a timer looks
    Enter in;
    return 1;
}
#else
int wake_cb(int fd, int, void*) {
    char some[64];
    while (::read(fd, some, sizeof some) == sizeof some) {}
    Enter in;
    return 1;
}
#endif

// ── text ────────────────────────────────────────────────────────────────

Ref str(std::string_view s) { return Ref{PyUnicode_DecodeUTF8(s.data(), static_cast<Py_ssize_t>(s.size()), "replace")}; }

std::string utf8(PyObject* o) {
    const Ref bytes{PyUnicode_AsEncodedString(o, "utf-8", "replace")};
    if (!bytes) return PyErr_Clear(), std::string{};
    return {PyBytes_AsString(bytes.get()), static_cast<std::size_t>(PyBytes_Size(bytes.get()))};
}

/// str(o)
std::string said(PyObject* o) {
    const Ref s{PyObject_Str(o)};
    if (!s) return PyErr_Clear(), std::string{"?"};
    return utf8(s.get());
}

// "O&" converters
int to_text(PyObject* o, void* out) {
    if (!PyUnicode_Check(o)) {
        const Ref type{PyObject_GetAttrString(reinterpret_cast<PyObject*>(Py_TYPE(o)), "__name__")};
        return type ? PyErr_Format(PyExc_TypeError, "a str is needed, not %U", type.get()) : nullptr, 0;
    }
    *static_cast<std::string*>(out) = utf8(o);
    return 1;
}
int to_text_or_none(PyObject* o, void* out) {
    auto& text = *static_cast<std::optional<std::string>*>(out);
    return o == Py_None ? (text.reset(), 1) : to_text(o, &text.emplace());
}
const char* c_str(const std::optional<std::string>& s) { return s ? s->c_str() : nullptr; }

PyObject* text_or_none(const char* s) {
    if (!s) Py_RETURN_NONE;
    return str(s).release();
}

/// The exception there is, with its traceback, to the tab. Not PyErr_Print:
/// that one ends the program on sys.exit().
void show_error(bool loading = false) {
#if PY_VERSION_HEX >= 0x030c0000 && !defined Py_LIMITED_API
    const Ref value{PyErr_GetRaisedException()};
#else
    PyObject *type = nullptr, *v = nullptr, *tb = nullptr;
    PyErr_Fetch(&type, &v, &tb);
    PyErr_NormalizeException(&type, &v, &tb);
    if (v && tb) PyException_SetTraceback(v, tb);
    Py_XDECREF(type);
    Py_XDECREF(tb);
    const Ref value{v};
#endif
    if (!value || !ph) return;
    if (loading) hexchat_print(ph, ("Failed to load module: " + said(value.get())).c_str());
    const Ref module{PyImport_ImportModule("traceback")};
    const Ref trace{PyException_GetTraceback(value.get())};
    const Ref lines{module ? PyObject_CallMethod(module.get(), "format_exception", "OOO", Py_TYPE(value.get()), value.get(),
                                                 trace ? trace.get() : Py_None) : nullptr};
    const Ref none = str("");
    const Ref all{lines ? PyUnicode_Join(none.get(), lines.get()) : nullptr};
    PyErr_Clear();
    auto text = all ? utf8(all.get()) : said(value.get());
    while (text.ends_with('\n')) text.pop_back();
    hexchat_print(ph, text.c_str());
}

// ── scripts and their hooks ─────────────────────────────────────────────

struct Script {
    std::string name, version, description, path;
    Ref         globals;
    void*       in_window = nullptr;

    static std::string file_name(const std::string& path) { return path.substr(path.find_last_of("/\\") + 1); }
};
using ScriptPtr = std::shared_ptr<Script>;

enum class Kind { command, server, print, timer, unload };

struct Hook {
    Kind          kind;
    ScriptPtr     script;
    std::string   name;
    Ref           callback, userdata;
    hexchat_hook* hook = nullptr;
};

/// Never destroyed: at exit there's no GIL to let go of what's in it.
struct State {
    std::list<ScriptPtr>                          scripts;
    std::map<std::intptr_t, std::shared_ptr<Hook>> hooks;   // nexchat and the scripts have the number, so an old one is harmless
    std::intptr_t                                 last_hook = 0;
    ScriptPtr                                     console;   // of /py exec too
    ScriptPtr                                     running;
    std::string                                   line;      // what's printed without its end yet
    Ref                                           module, context_type, item_type, attribute_type;
};
State& state() {
    static State& s = *new State;
    return s;
}

/// Whose code is calling: the nearest frame that's in a script. A module the
/// script imported has other globals.
ScriptPtr caller() {
    auto& s = state();
    for (Ref frame = Ref::share(reinterpret_cast<PyObject*>(PyEval_GetFrame())); frame && frame.get() != Py_None;) {
        const Ref globals{PyObject_GetAttrString(frame.get(), "f_globals")};
        for (const auto& script : s.scripts)
            if (script->globals.get() == globals.get()) return script;
        if (globals.get() == s.console->globals.get()) return s.console;
        frame = Ref{PyObject_GetAttrString(frame.get(), "f_back")};
    }
    PyErr_Clear();
    return s.running ? s.running : s.console;
}

void* number(std::intptr_t id) { return reinterpret_cast<void*>(id); }

std::shared_ptr<Hook> hook_of(void* data) {
    const auto it = state().hooks.find(reinterpret_cast<std::intptr_t>(data));
    return it == state().hooks.end() ? nullptr : it->second;
}

Ref call(const Hook& hook, PyObject* args) {
    if (!args) return Ref{};
    const auto before = std::exchange(state().running, hook.script);
    Ref result{PyObject_CallObject(hook.callback.get(), args)};
    state().running = before;
    return result;
}

/// The EAT_* it returned.
int answer(const Ref& result) {
    if (result && result.get() == Py_None) return HEXCHAT_EAT_NONE;
    const Ref n{result ? PyNumber_Long(result.get()) : nullptr};
    const long value = n ? PyLong_AsLong(n.get()) : 0;
    if (PyErr_Occurred()) return show_error(), HEXCHAT_EAT_NONE;
    return static_cast<int>(value);
}

/// words[1..31] without the empty ones at the end.
std::vector<std::string> list_of(char** words) {
    std::vector<std::string> out;
    for (int i = 1; i < 32 && words[i]; ++i) out.emplace_back(words[i]);
    while (!out.empty() && out.back().empty()) out.pop_back();
    return out;
}
Ref py_list(const std::vector<std::string>& words) {
    Ref list{PyList_New(0)};
    for (const auto& w : words)
        if (const Ref s = str(w); !list || !s || PyList_Append(list.get(), s.get()) < 0) return Ref{};
    return list;
}

int heard(void* data, const std::vector<std::string>& word, const std::vector<std::string>& eol, const hexchat_event_attrs* attrs) {
    const auto hook = hook_of(data);
    if (!hook) return HEXCHAT_EAT_NONE;
    const Ref w = py_list(word), e = py_list(eol);
    if (!w || !e) return show_error(), HEXCHAT_EAT_NONE;
    Ref args;
    if (attrs) {
        const Ref a{PyObject_CallObject(state().attribute_type.get(), nullptr)};
        const Ref time{PyLong_FromLongLong(attrs->server_time_utc)};
        if (a && time && PyObject_SetAttrString(a.get(), "time", time.get()) == 0)
            args = Ref{PyTuple_Pack(4, w.get(), e.get(), hook->userdata.get(), a.get())};
    } else {
        args = Ref{PyTuple_Pack(3, w.get(), e.get(), hook->userdata.get())};
    }
    return answer(call(*hook, args.get()));
}

int word_cb(char* word[], char* eol[], void* data) {
    Enter in;
    return heard(data, list_of(word), list_of(eol), nullptr);
}
int word_attrs_cb(char* word[], char* eol[], hexchat_event_attrs* attrs, void* data) {
    Enter in;
    return heard(data, list_of(word), list_of(eol), attrs);
}

/// Events have no word_eol: it's made of the arguments that aren't empty.
std::vector<std::string> joined(const std::vector<std::string>& word) {
    std::vector<std::string> eol(word.size());
    std::string rest;
    for (std::size_t i = word.size(); i-- > 0;) {
        if (!word[i].empty()) rest = rest.empty() ? word[i] : word[i] + " " + rest;
        eol[i] = rest;
    }
    return eol;
}
int print_cb(char* word[], void* data) {
    Enter in;
    const auto w = list_of(word);
    return heard(data, w, joined(w), nullptr);
}
int print_attrs_cb(char* word[], hexchat_event_attrs* attrs, void* data) {
    Enter in;
    const auto w = list_of(word);
    return heard(data, w, joined(w), attrs);
}

int timer_cb(void* data) {
    Enter in;
    const auto hook = hook_of(data);
    if (!hook) return 0;
    const Ref args{PyTuple_Pack(1, hook->userdata.get())};
    const Ref result = call(*hook, args.get());
    const int more = result ? PyObject_IsTrue(result.get()) : -1;
    if (more < 0) show_error();
    if (more > 0 && hook_of(data)) return 1;
    state().hooks.erase(reinterpret_cast<std::intptr_t>(data));   // nexchat drops its own when it hears 0
    return 0;
}

std::shared_ptr<Hook> drop(std::intptr_t id) {
    const auto it = state().hooks.find(id);
    if (it == state().hooks.end()) return nullptr;
    const auto hook = it->second;
    state().hooks.erase(it);
    if (hook->hook) hexchat_unhook(ph, hook->hook);
    return hook;
}

// ── the module ──────────────────────────────────────────────────────────

using Function = PyObject*(PyObject*, PyObject*, PyObject*);

template <class... Out> bool parse(PyObject* args, PyObject* kw, const char* format, std::initializer_list<const char*> names, Out... out) {
    std::vector<const char*> list{names};
    list.push_back(nullptr);
    return PyArg_ParseTupleAndKeywords(args, kw, format, const_cast<char**>(list.data()), out...);
}

PyObject* prnt(PyObject*, PyObject* args, PyObject* kw) {
    std::string text;
    if (!parse(args, kw, "O&:prnt", {"string"}, to_text, &text)) return nullptr;
    hexchat_print(ph, text.c_str());
    Py_RETURN_NONE;
}

PyObject* command(PyObject*, PyObject* args, PyObject* kw) {
    std::string text;
    if (!parse(args, kw, "O&:command", {"command"}, to_text, &text)) return nullptr;
    hexchat_command(ph, text.c_str());
    Py_RETURN_NONE;
}

PyObject* emit_print(PyObject*, PyObject* args, PyObject* kw) {
    std::vector<std::string> all(static_cast<std::size_t>(PyTuple_Size(args)));
    if (all.empty()) return PyErr_SetString(PyExc_TypeError, "emit_print() needs the name of an event"), nullptr;
    for (std::size_t i = 0; i < all.size(); ++i)
        if (!to_text(PyTuple_GetItem(args, static_cast<Py_ssize_t>(i)), &all[i])) return nullptr;
    long long time = 0;
    if (PyObject* t = kw ? PyDict_GetItemString(kw, "time") : nullptr) {
        const Ref n{PyNumber_Long(t)};
        time = n ? PyLong_AsLongLong(n.get()) : 0;
        if (PyErr_Occurred()) return nullptr;
    }
    const auto a = [&](std::size_t i) { return i < all.size() ? all[i].c_str() : nullptr; };
    auto* attrs = hexchat_event_attrs_create(ph);
    attrs->server_time_utc = static_cast<time_t>(time);
    const int did = hexchat_emit_print_attrs(ph, attrs, a(0), a(1), a(2), a(3), a(4), a(5), a(6), nullptr);
    hexchat_event_attrs_free(ph, attrs);
    return PyLong_FromLong(did);
}

PyObject* get_info(PyObject*, PyObject* args, PyObject* kw) {
    std::string name;
    if (!parse(args, kw, "O&:get_info", {"name"}, to_text, &name)) return nullptr;
    return text_or_none(hexchat_get_info(ph, name.c_str()));
}

PyObject* get_prefs(PyObject*, PyObject* args, PyObject* kw) {
    std::string name;
    if (!parse(args, kw, "O&:get_prefs", {"name"}, to_text, &name)) return nullptr;
    const char* text = nullptr;
    int n = 0;
    switch (hexchat_get_prefs(ph, name.c_str(), &text, &n)) {
    case 0: Py_RETURN_NONE;
    case 1: return str(text ? text : "").release();
    default: return PyLong_FromLong(n);
    }
}

PyObject* nickcmp(PyObject*, PyObject* args, PyObject* kw) {
    std::string a, b;
    if (!parse(args, kw, "O&O&:nickcmp", {"s1", "s2"}, to_text, &a, to_text, &b)) return nullptr;
    return PyLong_FromLong(hexchat_nickcmp(ph, a.c_str(), b.c_str()));
}

PyObject* strip(PyObject*, PyObject* args, PyObject* kw) {
    PyObject* text = nullptr;
    Py_ssize_t length = -1;
    int flags = 3;
    if (!parse(args, kw, "U|ni:strip", {"text", "length", "flags"}, &text, &length, &flags)) return nullptr;
    // cut here: scripts count characters, nexchat counts bytes
    const Ref part{PyUnicode_Substring(text, 0, length < 0 ? PyUnicode_GetLength(text) : length)};
    if (!part) return nullptr;
    char* out = hexchat_strip(ph, utf8(part.get()).c_str(), -1, flags);
    PyObject* result = str(out ? out : "").release();
    hexchat_free(ph, out);
    return result;
}

// ── contexts ──

struct Context {
    PyObject_HEAD
    hexchat_context* context;
};

PyObject* context_object(hexchat_context* c) {
    if (!c) Py_RETURN_NONE;
    auto* o = PyObject_New(Context, reinterpret_cast<PyTypeObject*>(state().context_type.get()));
    if (o) o->context = c;
    return reinterpret_cast<PyObject*>(o);
}

PyObject* get_context(PyObject*, PyObject* args, PyObject* kw) {
    if (!parse(args, kw, ":get_context", {})) return nullptr;
    return context_object(hexchat_get_context(ph));
}

PyObject* find_context(PyObject*, PyObject* args, PyObject* kw) {
    std::optional<std::string> server, channel;
    if (!parse(args, kw, "|O&O&:find_context", {"server", "channel"}, to_text_or_none, &server, to_text_or_none, &channel)) return nullptr;
    return context_object(hexchat_find_context(ph, c_str(server), c_str(channel)));
}

PyObject* context_set(PyObject* self, PyObject* args, PyObject* kw) {
    if (!parse(args, kw, ":set", {})) return nullptr;
    return PyBool_FromLong(hexchat_set_context(ph, reinterpret_cast<Context*>(self)->context));
}

/// F, there and not here.
template <Function* F> PyObject* there(PyObject* self, PyObject* args, PyObject* kw) {
    auto* before = hexchat_get_context(ph);
    if (!hexchat_set_context(ph, reinterpret_cast<Context*>(self)->context))
        return PyErr_SetString(PyExc_RuntimeError, "the tab of this context is closed"), nullptr;
    PyObject* result = F(nullptr, args, kw);
    if (ph && before) hexchat_set_context(ph, before);
    return result;
}

void context_dealloc(PyObject* self) {
    PyTypeObject* type = Py_TYPE(self);
    PyObject_Free(self);
    Py_DECREF(type);
}
PyObject* context_compare(PyObject* a, PyObject* b, int op) {
    if (Py_TYPE(a) != Py_TYPE(b) || (op != Py_EQ && op != Py_NE)) Py_RETURN_NOTIMPLEMENTED;
    const bool same = reinterpret_cast<Context*>(a)->context == reinterpret_cast<Context*>(b)->context;
    return PyBool_FromLong(same == (op == Py_EQ));
}
Py_hash_t context_hash(PyObject* self) {
    const auto h = static_cast<Py_hash_t>(std::hash<void*>{}(reinterpret_cast<Context*>(self)->context));
    return h == -1 ? -2 : h;
}

// ── lists ──

PyObject* get_lists(PyObject*, PyObject* args, PyObject* kw) {
    if (!parse(args, kw, ":get_lists", {})) return nullptr;
    std::vector<std::string> names;
    if (const auto* all = hexchat_list_fields(ph, "lists"))
        for (; *all; ++all) names.emplace_back(*all);
    return py_list(names).release();
}

/// `field` is its type, then its name.
Ref field_value(hexchat_list* list, const char* field) {
    const char* name = field + 1;
    switch (*field) {
    case 's': {
        const char* s = hexchat_list_str(ph, list, name);
        return str(s ? s : "");
    }
    case 'i': return Ref{PyLong_FromLong(hexchat_list_int(ph, list, name))};
    case 't': return Ref{PyLong_FromLongLong(hexchat_list_time(ph, list, name))};
    case 'p':   // "context", the only one: it comes as if it were a string
        return Ref{context_object(reinterpret_cast<hexchat_context*>(const_cast<char*>(hexchat_list_str(ph, list, name))))};
    default: return Ref::share(Py_None);
    }
}

PyObject* get_list(PyObject*, PyObject* args, PyObject* kw) {
    std::string name;
    if (!parse(args, kw, "O&:get_list", {"name"}, to_text, &name)) return nullptr;
    const auto* fields = hexchat_list_fields(ph, name.c_str());
    auto* list = fields ? hexchat_list_get(ph, name.c_str()) : nullptr;
    if (!list) return PyErr_SetString(PyExc_KeyError, "list not available"), nullptr;
    Ref out{PyList_New(0)};
    while (out && hexchat_list_next(ph, list)) {
        const Ref item{PyObject_CallObject(state().item_type.get(), nullptr)};
        bool good = static_cast<bool>(item);
        for (const auto* f = fields; good && *f; ++f) {
            const Ref value = field_value(list, *f);
            good = value && PyObject_SetAttrString(item.get(), *f + 1, value.get()) == 0;
        }
        if (!good || PyList_Append(out.get(), item.get()) < 0) out = Ref{};
    }
    hexchat_list_free(ph, list);
    return out.release();
}

// ── hooks ──

/// Puts it down under a number, and has `place` hook it in nexchat with that.
template <class Place> PyObject* add_hook(Kind kind, std::string name, PyObject* callback, PyObject* userdata, Place place) {
    auto& s = state();
    const auto id = ++s.last_hook;
    auto hook = std::make_shared<Hook>(Hook{kind, caller(), std::move(name), Ref::share(callback), Ref::share(userdata)});
    s.hooks[id] = hook;
    hook->hook = place(number(id));
    return PyLong_FromSsize_t(id);
}

PyObject* hook_command(PyObject*, PyObject* args, PyObject* kw) {
    std::string name;
    std::optional<std::string> help;
    PyObject *callback = nullptr, *userdata = Py_None;
    int pri = HEXCHAT_PRI_NORM;
    if (!parse(args, kw, "O&O|OiO&:hook_command", {"command", "callback", "userdata", "priority", "help"}, to_text, &name, &callback, &userdata,
               &pri, to_text_or_none, &help))
        return nullptr;
    return add_hook(Kind::command, name, callback, userdata, [&](void* id) { return hexchat_hook_command(ph, name.c_str(), pri, word_cb, c_str(help), id); });
}

template <class Place> PyObject* hook_event(PyObject* args, PyObject* kw, Kind kind, Place place) {
    std::string name;
    PyObject *callback = nullptr, *userdata = Py_None;
    int pri = HEXCHAT_PRI_NORM;
    if (!parse(args, kw, "O&O|Oi", {"name", "callback", "userdata", "priority"}, to_text, &name, &callback, &userdata, &pri)) return nullptr;
    return add_hook(kind, name, callback, userdata, [&](void* id) { return place(name.c_str(), pri, id); });
}
PyObject* hook_server(PyObject*, PyObject* args, PyObject* kw) {
    return hook_event(args, kw, Kind::server, [](const char* name, int pri, void* id) { return hexchat_hook_server(ph, name, pri, word_cb, id); });
}
PyObject* hook_server_attrs(PyObject*, PyObject* args, PyObject* kw) {
    return hook_event(args, kw, Kind::server, [](const char* name, int pri, void* id) { return hexchat_hook_server_attrs(ph, name, pri, word_attrs_cb, id); });
}
PyObject* hook_print(PyObject*, PyObject* args, PyObject* kw) {
    return hook_event(args, kw, Kind::print, [](const char* name, int pri, void* id) { return hexchat_hook_print(ph, name, pri, print_cb, id); });
}
PyObject* hook_print_attrs(PyObject*, PyObject* args, PyObject* kw) {
    return hook_event(args, kw, Kind::print, [](const char* name, int pri, void* id) { return hexchat_hook_print_attrs(ph, name, pri, print_attrs_cb, id); });
}

PyObject* hook_timer(PyObject*, PyObject* args, PyObject* kw) {
    int timeout = 0;
    PyObject *callback = nullptr, *userdata = Py_None;
    if (!parse(args, kw, "iO|O:hook_timer", {"timeout", "callback", "userdata"}, &timeout, &callback, &userdata)) return nullptr;
    return add_hook(Kind::timer, "", callback, userdata, [&](void* id) { return hexchat_hook_timer(ph, timeout, timer_cb, id); });
}

PyObject* hook_unload(PyObject*, PyObject* args, PyObject* kw) {
    PyObject *callback = nullptr, *userdata = Py_None;
    if (!parse(args, kw, "O|O:hook_unload", {"callback", "userdata"}, &callback, &userdata)) return nullptr;
    return add_hook(Kind::unload, "", callback, userdata, [](void*) { return static_cast<hexchat_hook*>(nullptr); });
}

/// By the number a hook_*() returned, or by the name of the command or event.
PyObject* unhook(PyObject*, PyObject* args, PyObject* kw) {
    PyObject* handle = nullptr;
    if (!parse(args, kw, "O:unhook", {"handle"}, &handle)) return nullptr;
    std::shared_ptr<Hook> dropped;
    if (PyLong_Check(handle)) {
        const auto id = PyLong_AsSsize_t(handle);
        if (PyErr_Occurred()) PyErr_Clear();
        else dropped = drop(id);
    } else if (PyUnicode_Check(handle)) {
        const auto name = utf8(handle);
        const auto whose = caller();
        std::vector<std::intptr_t> ids;
        for (const auto& [id, h] : state().hooks)
            if (h->script == whose && h->hook && !h->name.empty() && hexchat_nickcmp(ph, h->name.c_str(), name.c_str()) == 0) ids.push_back(id);
        for (const auto id : ids) dropped = drop(id);
    }
    if (!dropped) Py_RETURN_NONE;
    return Ref{dropped->userdata}.release();
}

// ── settings ──

PyObject* set_pluginpref(PyObject*, PyObject* args, PyObject* kw) {
    std::string name;
    PyObject* value = nullptr;
    if (!parse(args, kw, "O&O:set_pluginpref", {"name", "value"}, to_text, &name, &value)) return nullptr;
    int did = 0;
    if (PyUnicode_Check(value)) did = hexchat_pluginpref_set_str(ph, name.c_str(), utf8(value).c_str());
    else if (PyBool_Check(value)) did = hexchat_pluginpref_set_int(ph, name.c_str(), value == Py_True);
    else if (PyLong_Check(value)) did = hexchat_pluginpref_set_str(ph, name.c_str(), said(value).c_str());
    return PyBool_FromLong(did);
}

/// What begins with a number comes back as that number, as HexChat had it.
PyObject* get_pluginpref(PyObject*, PyObject* args, PyObject* kw) {
    std::string name;
    if (!parse(args, kw, "O&:get_pluginpref", {"name"}, to_text, &name)) return nullptr;
    char text[512] = "";
    if (!hexchat_pluginpref_get_str(ph, name.c_str(), text)) Py_RETURN_NONE;
    std::string_view s = text;
    while (s.starts_with(' ')) s.remove_prefix(1);
    std::string_view digits = s;
    if (digits.starts_with('-') || digits.starts_with('+')) digits.remove_prefix(1);
    digits = digits.substr(0, digits.find_first_not_of("0123456789"));
    if (!digits.empty()) return PyLong_FromString(std::string{s.data(), digits.data() + digits.size()}.c_str(), nullptr, 10);
    return str(text).release();
}

PyObject* del_pluginpref(PyObject*, PyObject* args, PyObject* kw) {
    std::string name;
    if (!parse(args, kw, "O&:del_pluginpref", {"name"}, to_text, &name)) return nullptr;
    return PyBool_FromLong(hexchat_pluginpref_delete(ph, name.c_str()));
}

PyObject* list_pluginpref(PyObject*, PyObject* args, PyObject* kw) {
    if (!parse(args, kw, ":list_pluginpref", {})) return nullptr;
    std::vector<char> all(4097);
    std::vector<std::string> names;
    if (hexchat_pluginpref_list(ph, all.data()))
        for (std::string_view rest = all.data(); !rest.empty();) {
            const auto name = rest.substr(0, rest.find(','));
            if (!name.empty()) names.emplace_back(name);
            rest.remove_prefix(std::min(name.size() + 1, rest.size()));
        }
    return py_list(names).release();
}

// ── sys.stdout and sys.stderr ──

/// Whole lines, to the tab. Bytes too: it's its own sys.stdout.buffer.
PyObject* out_write(PyObject*, PyObject* arg) {
    std::string text;
    if (PyBytes_Check(arg)) text.assign(PyBytes_AsString(arg), static_cast<std::size_t>(PyBytes_Size(arg)));
    else if (!to_text(arg, &text)) return nullptr;
    const auto length = PyObject_Size(arg);
    Turn turn;
    auto& line = state().line;
    line += text;
    if (const auto end = line.rfind('\n'); end != line.npos) {
        const auto whole = line.substr(0, end);
        line.erase(0, end + 1);
        if (ph) hexchat_print(ph, whole.c_str());
    }
    return PyLong_FromSsize_t(length);
}
PyObject* out_flush(PyObject*, PyObject*) { Py_RETURN_NONE; }

template <Function* F> PyObject* in_turn(PyObject* self, PyObject* args, PyObject* kw) {
    Turn turn;
    if (!ph) return PyErr_SetString(PyExc_RuntimeError, "the Python plugin is unloaded"), nullptr;
    return F(self, args, kw);
}

template <Function* F> PyMethodDef method(const char* name) {
    return {name, reinterpret_cast<PyCFunction>(reinterpret_cast<void (*)()>(&in_turn<F>)), METH_VARARGS | METH_KEYWORDS, nullptr};
}

PyMethodDef functions[] = {
    method<prnt>("prnt"), method<command>("command"), method<emit_print>("emit_print"),
    method<get_info>("get_info"), method<get_prefs>("get_prefs"), method<get_list>("get_list"), method<get_lists>("get_lists"),
    method<nickcmp>("nickcmp"), method<strip>("strip"),
    method<get_context>("get_context"), method<find_context>("find_context"),
    method<hook_command>("hook_command"), method<hook_server>("hook_server"), method<hook_server_attrs>("hook_server_attrs"),
    method<hook_print>("hook_print"), method<hook_print_attrs>("hook_print_attrs"), method<hook_timer>("hook_timer"),
    method<hook_unload>("hook_unload"), method<unhook>("unhook"),
    method<set_pluginpref>("set_pluginpref"), method<get_pluginpref>("get_pluginpref"),
    method<del_pluginpref>("del_pluginpref"), method<list_pluginpref>("list_pluginpref"),
    {},
};

PyMethodDef context_methods[] = {
    method<context_set>("set"), method<there<prnt>>("prnt"), method<there<command>>("command"),
    method<there<emit_print>>("emit_print"), method<there<get_info>>("get_info"), method<there<get_list>>("get_list"),
    {},
};

PyType_Slot context_slots[] = {
    {Py_tp_methods, context_methods},
    {Py_tp_dealloc, reinterpret_cast<void*>(context_dealloc)},
    {Py_tp_richcompare, reinterpret_cast<void*>(context_compare)},
    {Py_tp_hash, reinterpret_cast<void*>(context_hash)},
    {},
};
PyType_Spec context_spec = {"hexchat.Context", sizeof(Context), 0, Py_TPFLAGS_DEFAULT, context_slots};

PyModuleDef module_def = {PyModuleDef_HEAD_INIT, "hexchat", "HexChat Scripting Interface", -1, functions, nullptr, nullptr, nullptr, nullptr};

PyMethodDef write_def = {"write", out_write, METH_O, nullptr};
PyMethodDef flush_def = {"flush", out_flush, METH_NOARGS, nullptr};

/// class <name>(<base>)
Ref new_class(const char* name, PyObject* base, PyObject* members) {
    return Ref{PyObject_CallFunction(reinterpret_cast<PyObject*>(&PyType_Type), "s(O)O", name, base, members)};
}

bool make_module() {
    auto& s = state();
    s.module = Ref{PyModule_Create(&module_def)};
    s.context_type = Ref{PyType_FromSpec(&context_spec)};
    const Ref members{Py_BuildValue("{s:s}", "__module__", "hexchat")};
    if (!s.module || !s.context_type || !members) return false;
    auto* object = reinterpret_cast<PyObject*>(&PyBaseObject_Type);
    s.item_type = new_class("ListItem", object, members.get());
    s.attribute_type = new_class("Attribute", object, members.get());
    PyObject* m = s.module.get();
    const std::pair<const char*, int> numbers[] = {
        {"EAT_NONE", HEXCHAT_EAT_NONE}, {"EAT_HEXCHAT", HEXCHAT_EAT_HEXCHAT}, {"EAT_XCHAT", HEXCHAT_EAT_HEXCHAT},
        {"EAT_PLUGIN", HEXCHAT_EAT_PLUGIN}, {"EAT_ALL", HEXCHAT_EAT_ALL},
        {"PRI_HIGHEST", HEXCHAT_PRI_HIGHEST}, {"PRI_HIGH", HEXCHAT_PRI_HIGH}, {"PRI_NORM", HEXCHAT_PRI_NORM},
        {"PRI_LOW", HEXCHAT_PRI_LOW}, {"PRI_LOWEST", HEXCHAT_PRI_LOWEST},
    };
    for (const auto& [name, n] : numbers) PyModule_AddIntConstant(m, name, n);
    const Ref version{Py_BuildValue("(ii)", 2, 0)};
    PyObject_SetAttrString(m, "__version__", version.get());
    PyObject* modules = PyImport_GetModuleDict();
    for (const char* name : {"hexchat", "nexchat", "xchat"}) PyDict_SetItemString(modules, name, m);

    // print() and errors go to the tab. input() gets nothing: the terminal is nexchat's
    const Ref io{PyImport_ImportModule("io")}, os{PyImport_ImportModule("os")};
    const Ref base{io ? PyObject_GetAttrString(io.get(), "TextIOBase") : nullptr};
    const Ref write{PyCFunction_New(&write_def, nullptr)}, flush{PyCFunction_New(&flush_def, nullptr)};
    if (!base || !os || !write || !flush) return false;
    const Ref out_members{Py_BuildValue("{s:s,s:s,s:s,s:O,s:O}", "__module__", "hexchat", "encoding", "utf-8", "errors", "replace",
                                        "write", write.get(), "flush", flush.get())};
    const Ref type = out_members ? new_class("Output", base.get(), out_members.get()) : Ref{};
    const Ref out{type ? PyObject_CallObject(type.get(), nullptr) : nullptr};
    const Ref null_name{PyObject_GetAttrString(os.get(), "devnull")};
    const Ref in{null_name ? PyObject_CallMethod(io.get(), "open", "O", null_name.get()) : nullptr};
    if (!out || !in || PyObject_SetAttrString(out.get(), "buffer", out.get()) < 0) return false;
    PySys_SetObject("stdout", out.get());
    PySys_SetObject("stderr", out.get());
    PySys_SetObject("stdin", in.get());
    return !PyErr_Occurred() && s.item_type && s.attribute_type;
}

// ── loading ─────────────────────────────────────────────────────────────

/// Globals as a program run by itself has them.
Ref new_globals() {
    Ref globals{PyDict_New()};
    const Ref name = str("__main__");
    if (!globals || PyDict_SetItemString(globals.get(), "__name__", name.get()) < 0 ||
        PyDict_SetItemString(globals.get(), "__builtins__", PyEval_GetBuiltins()) < 0)
        return Ref{};
    return globals;
}

fs::path path_of(const std::string& s) { return fs::path{std::u8string{s.begin(), s.end()}}; }

std::string addons_dir() {
    const char* dir = hexchat_get_info(ph, "configdir");
    return std::string{dir ? dir : "."} + "/addons";
}

std::string full_path(std::string name) {
    if (name.starts_with("~/"))
        if (const char* home = std::getenv("HOME")) return home + name.substr(1);
    return path_of(name).is_absolute() ? name : addons_dir() + "/" + name;
}

bool ends_with_py(std::string_view s) { return s.size() > 3 && (s.ends_with(".py") || s.ends_with(".PY")); }

/// By file name, path or __module_name__.
ScriptPtr find_script(const std::string& name) {
    for (const auto& s : state().scripts)
        if (s->name == name || s->path == name || Script::file_name(s->path) == name) return s;
    return nullptr;
}

void drop_hooks(const ScriptPtr& script) {
    std::vector<std::intptr_t> ids;
    for (const auto& [id, h] : state().hooks)
        if (h->script == script) ids.push_back(id);
    for (const auto id : ids) drop(id);
}

void forget(const ScriptPtr& script) {
    drop_hooks(script);
    state().scripts.remove(script);
}

void unload(const ScriptPtr& script) {
    std::vector<std::shared_ptr<Hook>> last;
    for (const auto& [id, h] : state().hooks)
        if (h->script == script && h->kind == Kind::unload) last.push_back(h);
    for (const auto& h : last) {
        const Ref args{PyTuple_Pack(1, h->userdata.get())};
        if (!call(*h, args.get())) show_error();
    }
    if (script->in_window) hexchat_plugingui_remove(ph, std::exchange(script->in_window, nullptr));
    forget(script);
}

/// Runs the file, and leaves an exception if that fails.
bool run_file(Script& script) {
    const Ref io{PyImport_ImportModule("io")};
    const Ref path = str(script.path);
    const Ref file{io && path ? PyObject_CallMethod(io.get(), "open", "Os", path.get(), "rb") : nullptr};
    const Ref source{file ? PyObject_CallMethod(file.get(), "read", nullptr) : nullptr};
    if (file) Ref{PyObject_CallMethod(file.get(), "close", nullptr)};
    if (!source) return false;
    // the built-in compile() minds a coding: line, a BOM and Windows line ends
    const Ref builtins{PyImport_ImportModule("builtins")};
    const Ref code{PyObject_CallMethod(builtins.get(), "compile", "OOsii", source.get(), path.get(), "exec", 0, 1)};
    script.globals = new_globals();
    if (!code || !script.globals) return false;
    return static_cast<bool>(Ref{PyEval_EvalCode(code.get(), script.globals.get(), script.globals.get())});
}

void load(const std::string& path) {
    auto& s = state();
    if (find_script(path)) return hexchat_printf(ph, "%s is loaded already", Script::file_name(path).c_str());
    const auto script = std::make_shared<Script>();
    script->path = path;
    s.scripts.push_back(script);
    const auto before = std::exchange(s.running, script);
    const bool ran = run_file(*script);
    s.running = before;
    if (!ran) {
        show_error(true);
        return forget(script);
    }
    const auto about = [&](const char* name) {
        PyObject* value = PyDict_GetItemString(script->globals.get(), name);
        return value ? said(value) : std::string{};
    };
    script->name = about("__module_name__");
    script->version = about("__module_version__");
    script->description = about("__module_description__");
    if (script->name.empty()) {
        hexchat_print(ph, "Failed to load module: __module_name__ must be set");
        return forget(script);
    }
    script->in_window = hexchat_plugingui_add(ph, path.c_str(), script->name.c_str(), script->description.c_str(), script->version.c_str(), nullptr);
}

void autoload() {
    std::vector<std::string> files;
    std::error_code ec;
    for (const auto& f : fs::directory_iterator{path_of(addons_dir()), ec}) {
        const auto name = f.path().filename().u8string();
        if (const std::string plain{name.begin(), name.end()}; ends_with_py(plain)) files.push_back(plain);
    }
    std::sort(files.begin(), files.end());
    for (const auto& f : files) load(full_path(f));
}

// ── commands ────────────────────────────────────────────────────────────

/// One line, as at Python's own prompt: what it's worth is printed.
void run_line(const char* line) {
    const auto& globals = state().console->globals;
    const Ref code{Py_CompileString(line, "<string>", Py_single_input)};
    const auto before = std::exchange(state().running, state().console);
    const Ref result{code ? PyEval_EvalCode(code.get(), globals.get(), globals.get()) : nullptr};
    state().running = before;
    if (!result) show_error();
}

void show_list() {
    std::vector<std::vector<std::string>> rows{{"Name", "Version", "Filename", "Description"}, {"----", "-------", "--------", "-----------"}};
    const auto or_none = [](const std::string& s) { return s.empty() ? std::string{"<none>"} : s; };
    for (const auto& s : state().scripts) rows.push_back({s->name, or_none(s->version), Script::file_name(s->path), or_none(s->description)});
    if (rows.size() == 2) return hexchat_print(ph, "No Python scripts are loaded");
    std::size_t width[3] = {};
    for (const auto& r : rows)
        for (int i = 0; i < 3; ++i) width[i] = std::max(width[i], r[i].size());
    for (const auto& r : rows) {
        std::string line;
        for (int i = 0; i < 3; ++i) line += r[i] + std::string(width[i] - r[i].size() + 1, ' ');
        hexchat_print(ph, (line + r[3]).c_str());
    }
}

bool is(const char* word, const char* what) { return hexchat_nickcmp(ph, word, what) == 0; }

void reload(const ScriptPtr& script) {
    const auto path = script->path;
    unload(script);
    load(path);
}

int py_cb(char* word[], char* eol[], void*) {
    Enter in;
    const char* what = word[2];
    const std::string name = word[3];
    if (is(what, "LIST")) show_list();
    else if (is(what, "ABOUT")) hexchat_printf(ph, "nexchat Python interface version 2.0, with Python %.*s", static_cast<int>(std::string_view{Py_GetVersion()}.find(' ')), Py_GetVersion());
    else if (is(what, "EXEC") && !name.empty()) run_line(eol[3]);
    else if (is(what, "LOAD") && !name.empty()) load(full_path(name));
    else if (is(what, "CONSOLE")) {
        hexchat_command(ph, (std::string{"QUERY "} + console_tab).c_str());
    } else if ((is(what, "UNLOAD") || is(what, "RELOAD")) && !name.empty()) {
        const auto script = find_script(name);
        if (!script) hexchat_print(ph, "No Python script of that name is loaded");
        else if (is(what, "RELOAD")) reload(script);
        else unload(script);
    } else hexchat_print(ph, usage);
    return HEXCHAT_EAT_ALL;
}

int load_cb(char* word[], char*[], void*) {
    if (!ends_with_py(word[2])) return HEXCHAT_EAT_NONE;
    Enter in;
    load(full_path(word[2]));
    return HEXCHAT_EAT_ALL;
}
/// /unload and /reload (then `again` isn't null) of ours; others have theirs.
int unload_cb(char* word[], char*[], void* again) {
    if (!ends_with_py(word[2])) return HEXCHAT_EAT_NONE;
    Enter in;
    auto script = find_script(word[2]);
    if (!script) script = find_script(full_path(word[2]));
    if (!script) return HEXCHAT_EAT_NONE;
    again ? reload(script) : unload(script);
    return HEXCHAT_EAT_ALL;
}

/// What's typed in the console's tab.
int say_cb(char*[], char* eol[], void*) {
    const char* tab = hexchat_get_info(ph, "channel");
    if (!tab || std::string_view{tab} != console_tab) return HEXCHAT_EAT_NONE;
    Enter in;
    hexchat_printf(ph, ">>> %s", eol[1]);
    run_line(eol[1]);
    return HEXCHAT_EAT_ALL;
}

// ── the plugin ──────────────────────────────────────────────────────────

/// Python can't be ended and begun again in one process (C modules don't
/// survive it), so it stays, and so must we: nexchat closes what it unloads.
void stay_in_memory() {
#ifdef _WIN32
    HMODULE self = nullptr;
    ::GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN, reinterpret_cast<LPCWSTR>(&stay_in_memory), &self);
#else
    Dl_info self{};
    // global: on some systems Python's C modules look for libpython's functions there
    if (::dladdr(reinterpret_cast<void*>(&stay_in_memory), &self) && self.dli_fname)
        (void)::dlopen(self.dli_fname, RTLD_NOW | RTLD_GLOBAL | RTLD_NODELETE);
#endif
}

#ifdef _WIN32
/// The package brings Python's library, in lib/python3.x: we're in
/// lib/nexchat/plugins. Without one there, Python looks for its own.
void initialize() {
    PyConfig config;
    PyConfig_InitPythonConfig(&config);
    config.parse_argv = 0;
    config.install_signal_handlers = 0;   // the signals are nexchat's
    HMODULE self = nullptr;
    wchar_t file[32768];
    ::GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&initialize), &self);
    ::GetModuleFileNameW(self, file, static_cast<DWORD>(std::size(file)));
    const auto home = fs::path{file}.parent_path().parent_path().parent_path().parent_path();
    std::error_code none;
    if (fs::exists(home / "lib" / ("python" + std::to_string(PY_MAJOR_VERSION) + "." + std::to_string(PY_MINOR_VERSION)) / "os.py", none))
        PyConfig_SetString(&config, &config.home, home.c_str());
    Py_InitializeFromConfig(&config);
    PyConfig_Clear(&config);
}
#else
void initialize() { Py_InitializeEx(0); }   // the signals are nexchat's
#endif

bool start_python() {
    if (Py_IsInitialized()) return state().console != nullptr;
    stay_in_memory();
    main_thread = std::this_thread::get_id();
#ifndef _WIN32
    if (::pipe(wake_pipe) != 0) return false;
    for (const int fd : wake_pipe) {
        ::fcntl(fd, F_SETFD, FD_CLOEXEC);
        ::fcntl(fd, F_SETFL, O_NONBLOCK);
    }
#endif
    initialize();
    if (!Py_IsInitialized()) return false;
    auto console = std::make_shared<Script>();
    console->globals = new_globals();
    const bool made = console->globals && make_module();
    if (made) {
        for (const char* name : {"hexchat", "nexchat"}) PyDict_SetItemString(console->globals.get(), name, state().module.get());
        state().console = console;
    } else show_error();
    PyEval_SaveThread();
    return made;
}

}  // namespace

EXPORT void hexchat_plugin_get_info(char** name, char** desc, char** version, void**) {
    *name = const_cast<char*>("Python");
    *desc = const_cast<char*>("Python scripting interface");
    *version = const_cast<char*>("2.0");
}

EXPORT int hexchat_plugin_init(hexchat_plugin* handle, char** name, char** desc, char** version, char*) {
    ph = handle;
    hexchat_plugin_get_info(name, desc, version, nullptr);
    if (!start_python()) return ph = nullptr, 0;
    hexchat_hook_command(ph, "", HEXCHAT_PRI_NORM, say_cb, nullptr, nullptr);
    hexchat_hook_command(ph, "LOAD", HEXCHAT_PRI_NORM, load_cb, nullptr, nullptr);
    hexchat_hook_command(ph, "UNLOAD", HEXCHAT_PRI_NORM, unload_cb, nullptr, nullptr);
    hexchat_hook_command(ph, "RELOAD", HEXCHAT_PRI_NORM, unload_cb, nullptr, ph);
    hexchat_hook_command(ph, "PY", HEXCHAT_PRI_NORM, py_cb, usage, nullptr);
#ifdef _WIN32
    hexchat_hook_timer(ph, 100, wake_cb, nullptr);
#else
    hexchat_hook_fd(ph, wake_pipe[0], HEXCHAT_FD_READ, wake_cb, nullptr);
#endif
    hexchat_print(ph, "Python interface loaded");
    Enter in;
    autoload();
    return 1;
}

EXPORT int hexchat_plugin_deinit(hexchat_plugin*) {
    if (!ph) return 1;
    Enter in;
    while (!state().scripts.empty()) unload(ScriptPtr{state().scripts.front()});
    drop_hooks(state().console);
    // Python goes on, but for the scripts this was the end
    if (const Ref atexit{PyImport_ImportModule("atexit")}) Ref{PyObject_CallMethod(atexit.get(), "_run_exitfuncs", nullptr)};
    if (PyErr_Occurred()) show_error();
    PyGC_Collect();
    ph = nullptr;
    return 1;
}
