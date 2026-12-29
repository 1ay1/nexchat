// SPDX-License-Identifier: MIT
#include "wire.hpp"

#include <algorithm>
#include <bit>
#include <utility>

namespace nx::dbus {
namespace {

constexpr std::string_view basic = "ybnqiuxtdsogh";
constexpr int max_depth = 32;

/// How much of `s` its first complete type is; 0 when there's none.
std::size_t one_type(std::string_view s, int depth = 0) {
    if (s.empty() || depth > max_depth) return 0;
    if (basic.contains(s[0]) || s[0] == 'v') return 1;
    if (s[0] == 'a' && s.size() > 1 && s[1] == '{') {
        if (s.size() < 5 || !basic.contains(s[2])) return 0;
        const auto n = one_type(s.substr(3), depth + 1);
        return n && 3 + n < s.size() && s[3 + n] == '}' ? n + 4 : 0;
    }
    if (s[0] == 'a') {
        const auto n = one_type(s.substr(1), depth + 1);
        return n ? n + 1 : 0;
    }
    if (s[0] != '(') return 0;
    std::size_t at = 1;
    while (at < s.size() && s[at] != ')') {
        const auto n = one_type(s.substr(at), depth + 1);
        if (!n) return 0;
        at += n;
    }
    return at > 1 && at < s.size() ? at + 1 : 0;
}

std::size_t alignment(char type) {
    switch (type) {
        case 'y': case 'g': case 'v': return 1;
        case 'n': case 'q': return 2;
        case 'x': case 't': case 'd': case '(': case '{': return 8;
        default: return 4;
    }
}

/// Of a number on the wire; 0 for what isn't one.
std::size_t width(char type) {
    switch (type) {
        case 'y': return 1;
        case 'n': case 'q': return 2;
        case 'b': case 'i': case 'u': case 'h': return 4;
        case 'x': case 't': case 'd': return 8;
        default: return 0;
    }
}

/// The length of the character `s` starts with, 0 if it isn't one.
std::size_t utf8_length(std::string_view s) {
    const auto at = [&](std::size_t i) { return static_cast<unsigned char>(s[i]); };
    const unsigned c = at(0);
    if (c < 0x80) return 1;
    const std::size_t n = c >= 0xc2 && c <= 0xdf ? 2 : (c & 0xf0) == 0xe0 ? 3 : c >= 0xf0 && c <= 0xf4 ? 4 : 0;
    if (!n || s.size() < n) return 0;
    for (std::size_t i = 1; i < n; ++i) if ((at(i) & 0xc0) != 0x80) return 0;
    // too long for what it says, a surrogate, or past the last one
    if ((c == 0xe0 && at(1) < 0xa0) || (c == 0xed && at(1) > 0x9f) || (c == 0xf0 && at(1) < 0x90) || (c == 0xf4 && at(1) > 0x8f)) return 0;
    return n;
}

// ── out ─────────────────────────────────────────────────────────────────

struct Writer {
    std::string out;

    void align(std::size_t to) { out.resize((out.size() + to - 1) / to * to); }
    void raw(std::uint64_t n, std::size_t bytes) {
        align(bytes);
        for (std::size_t i = 0; i < bytes; ++i) out += static_cast<char>(n >> 8 * i & 0xff);
    }
    void set32(std::size_t at, std::size_t n) {
        for (std::size_t i = 0; i < 4; ++i) out[at + i] = static_cast<char>(n >> 8 * i & 0xff);
    }
    void put(const Value& v) {
        const char t = v.type.empty() ? 'y' : v.type[0];
        if (t == 'd') return raw(std::bit_cast<std::uint64_t>(v.real), 8);
        if (const auto n = width(t)) return raw(static_cast<std::uint64_t>(t == 'b' ? v.number != 0 : v.number), n);
        if (t == 'g') {
            out += static_cast<char>(v.text.size());
            out += v.text + '\0';
        } else if (t == 's' || t == 'o') {
            const auto text = mended(v.text);
            raw(text.size(), 4);
            out += text + '\0';
        } else if (t == 'v') {
            const Value none{.type = "y"};
            const auto& in = v.items.empty() ? none : v.items[0];
            out += static_cast<char>(in.type.size());
            out += in.type + '\0';
            put(in);
        } else if (t == 'a') {
            raw(0, 4);
            const auto length_at = out.size() - 4;
            align(alignment(v.type[1]));
            const auto start = out.size();
            if (v.type == "ay") out += v.text;
            for (const auto& i : v.items) put(i);
            set32(length_at, out.size() - start);
        } else {
            align(8);
            for (const auto& i : v.items) put(i);
        }
    }
};

/// What's in it is what its type says: the reader at the other end goes by that.
bool consistent(const Value& v, int depth = 0) {
    // a dictionary's entry is no type by itself, only an array's
    const bool entry = depth > 0 && v.type.starts_with('{');
    if (depth > 2 * max_depth || v.type.empty() || (!entry && one_type(v.type) != v.type.size())) return false;
    const char t = v.type[0];
    if (t == 'o') return valid_path(v.text);
    if (t == 'g') return valid_signature(v.text);
    if (t == 'v') return v.items.size() == 1 && v.items[0].type.size() < 256 && consistent(v.items[0], depth + 1);
    if (t == 'a') return std::ranges::all_of(v.items, [&](const Value& i) {
        return i.type == std::string_view{v.type}.substr(1) && consistent(i, depth + 1);
    });
    if (t != '(' && t != '{') return true;
    std::string all(1, t);
    for (const auto& i : v.items) {
        if (!consistent(i, depth + 1)) return false;
        all += i.type;
    }
    return all + (t == '(' ? ')' : '}') == v.type;
}

// ── in ──────────────────────────────────────────────────────────────────

struct Reader {
    std::string_view in;
    bool             big = false;
    std::size_t      at = 0, values = 0;
    bool             bad = false;

    bool fail() { bad = true; return false; }
    bool align(std::size_t to) {
        const auto next = (at + to - 1) / to * to;
        if (next > in.size()) return fail();
        for (; at < next; ++at) if (in[at] != 0) return fail();
        return true;
    }
    std::uint64_t raw(std::size_t bytes) {
        if (!align(bytes) || in.size() - at < bytes) return fail();
        std::uint64_t n = 0;
        for (std::size_t i = 0; i < bytes; ++i)
            n |= std::uint64_t{static_cast<unsigned char>(in[at + i])} << 8 * (big ? bytes - 1 - i : i);
        at += bytes;
        return n;
    }
    std::string text(std::size_t length) {
        if (bad || in.size() - at <= length || in[at + length] != 0) return fail(), "";
        const auto s = in.substr(at, length);
        at += length + 1;
        for (std::size_t i = 0; i < s.size();) {
            const auto n = s[i] ? utf8_length(s.substr(i)) : 0;
            if (!n) return fail(), "";
            i += n;
        }
        return std::string{s};
    }
    Value value(std::string_view type, int depth) {
        Value v{.type = std::string{type}};
        if (bad || depth > 2 * max_depth || ++values > max_values) return fail(), v;
        const char t = type[0];
        if (const auto n = width(t)) {
            const auto bits = raw(n);
            switch (t) {
                case 'd': v.real = std::bit_cast<double>(bits); break;
                case 'n': v.number = static_cast<std::int16_t>(bits); break;
                case 'i': v.number = static_cast<std::int32_t>(bits); break;
                case 'b': if (bits > 1) fail(); [[fallthrough]];
                default: v.number = static_cast<std::int64_t>(bits);
            }
        } else if (t == 's' || t == 'o') {
            v.text = text(raw(4));
            if (t == 'o' && !valid_path(v.text)) fail();
        } else if (t == 'g') {
            v.text = text(raw(1));
            if (!valid_signature(v.text)) fail();
        } else if (t == 'v') {
            const auto inner = text(raw(1));
            if (bad || inner.empty() || one_type(inner) != inner.size()) return fail(), v;
            v.items.push_back(value(inner, depth + 1));
        } else if (t == 'a') {
            const auto of = type.substr(1);
            const auto length = raw(4);
            if (!align(alignment(of[0])) || length > in.size() - at) return fail(), v;
            const auto end = at + length;
            if (of == "y") {
                v.text = in.substr(at, length);
                at = end;
            }
            while (!bad && at < end) v.items.push_back(value(of, depth + 1));
            if (at != end) fail();
        } else {
            align(8);
            for (auto rest = type.substr(1, type.size() - 2); !bad && !rest.empty();) {
                const auto n = one_type(rest);
                v.items.push_back(value(rest.substr(0, n), depth + 1));
                rest.remove_prefix(n);
            }
        }
        return v;
    }
};

}  // namespace

std::string mended(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    while (!s.empty()) {
        const auto n = s[0] ? utf8_length(s) : 0;
        out += n ? s.substr(0, n) : "\uFFFD";
        s.remove_prefix(std::max<std::size_t>(n, 1));
    }
    return out;
}

// ── values ──────────────────────────────────────────────────────────────

const Value& Value::bare() const {
    const Value* v = this;
    while (v->type == "v" && !v->items.empty()) v = &v->items[0];
    return *v;
}
const Value* Value::find(std::string_view key) const {
    for (const auto& i : items)
        if (i.type.starts_with('{') && i.items.size() == 2 && i.items[0].text == key) return &i.items[1].bare();
    return nullptr;
}

Value str(std::string_view s) { return {.type = "s", .text = std::string{s}}; }
Value path(std::string_view s) { return {.type = "o", .text = std::string{s}}; }
Value bytes(std::string s) { return {.type = "ay", .text = std::move(s)}; }
Value boolean(bool b) { return number('b', b); }
Value i32(std::int32_t n) { return number('i', n); }
Value u32(std::uint32_t n) { return number('u', n); }
Value number(char type, std::int64_t n) { return {.type = std::string(1, type), .number = n}; }
Value real(double d) { return {.type = "d", .real = d}; }
Value variant(Value v) {
    Value out{.type = "v"};
    out.items.push_back(std::move(v));
    return out;
}
Value array(std::string_view of, std::vector<Value> items) { return {.type = "a" + std::string{of}, .items = std::move(items)}; }
Value structure(std::vector<Value> fields) {
    Value out{.type = "("};
    for (const auto& f : fields) out.type += f.type;
    out.type += ')';
    out.items = std::move(fields);
    return out;
}
Value strings(const std::vector<std::string>& all) {
    auto out = array("s");
    for (const auto& s : all) out.items.push_back(str(s));
    return out;
}
Value dict(std::vector<Pair> pairs) {
    auto out = array("{sv}");
    for (auto& [key, value] : pairs) {
        Value entry{.type = "{sv}"};
        entry.items.push_back(str(key));
        entry.items.push_back(variant(std::move(value)));
        out.items.push_back(std::move(entry));
    }
    return out;
}

// ── messages ────────────────────────────────────────────────────────────

std::string Message::signature() const {
    std::string out;
    for (const auto& v : body) out += v.type;
    return out;
}
const Value* Message::arg(std::size_t i, std::string_view type) const {
    return i < body.size() && body[i].type == type ? &body[i] : nullptr;
}
std::string_view Message::text(std::size_t i) const {
    return i < body.size() && (body[i].type == "s" || body[i].type == "o") ? std::string_view{body[i].text} : "";
}

Message call(std::string destination, std::string path, std::string interface, std::string member, std::vector<Value> body) {
    return {.destination = std::move(destination), .path = std::move(path), .interface = std::move(interface),
            .member = std::move(member), .body = std::move(body)};
}
Message signal(std::string path, std::string interface, std::string member, std::vector<Value> body) {
    return {.type = Message::Type::signal, .flags = Message::no_reply, .path = std::move(path), .interface = std::move(interface),
            .member = std::move(member), .body = std::move(body)};
}
Message reply(const Message& to, std::vector<Value> body) {
    return {.type = Message::Type::reply, .flags = Message::no_reply, .reply_to = to.serial, .destination = to.sender, .body = std::move(body)};
}
Message failure(const Message& to, std::string name, std::string_view why) {
    return {.type = Message::Type::error, .flags = Message::no_reply, .reply_to = to.serial, .destination = to.sender,
            .error = std::move(name), .body = {str(why)}};
}

bool valid_signature(std::string_view s) {
    if (s.size() > 255) return false;
    while (!s.empty()) {
        const auto n = one_type(s);
        if (!n) return false;
        s.remove_prefix(n);
    }
    return true;
}
bool valid_path(std::string_view s) {
    if (s == "/") return true;
    if (!s.starts_with('/') || s.ends_with('/') || s.contains("//")) return false;
    return std::ranges::all_of(s, [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '/';
    });
}

Result<std::string> write_message(const Message& m) {
    if (m.serial == 0) return std::unexpected("a message needs a number");
    if (!std::ranges::all_of(m.body, [](const Value& v) { return consistent(v); }) || !valid_signature(m.signature()))
        return std::unexpected("the arguments of " + m.member + " aren't what their types say");
    if (!m.path.empty() && !valid_path(m.path)) return std::unexpected("not an object's path: " + m.path);

    Writer body;
    for (const auto& v : m.body) body.put(v);

    auto fields = array("(yv)");
    const auto field = [&](int code, char type, const std::string& text) {
        if (!text.empty()) fields.items.push_back(structure({number('y', code), variant({.type = std::string(1, type), .text = text})}));
    };
    field(1, 'o', m.path);
    field(2, 's', m.interface);
    field(3, 's', m.member);
    field(4, 's', m.error);
    if (m.reply_to) fields.items.push_back(structure({number('y', 5), variant(u32(m.reply_to))}));
    field(6, 's', m.destination);
    field(7, 's', m.sender);
    field(8, 'g', m.signature());

    Writer w;
    w.out = {'l', static_cast<char>(m.type), static_cast<char>(m.flags), 1};
    w.raw(body.out.size(), 4);
    w.raw(m.serial, 4);
    w.put(fields);
    w.align(8);
    w.out += body.out;
    if (w.out.size() > max_message) return std::unexpected("too much for one message");
    return std::move(w.out);
}

Result<std::size_t> message_size(std::string_view first16) {
    if (first16.size() < 16 || (first16[0] != 'l' && first16[0] != 'B') || first16[3] != 1) return std::unexpected("that isn't D-Bus");
    Reader r{.in = first16.substr(0, 16), .big = first16[0] == 'B', .at = 4};
    const auto body = r.raw(4);
    r.raw(4);
    const auto fields = r.raw(4);
    if (body > longest_allowed || fields > longest_allowed) return std::unexpected("a message that's too long");
    const auto all = 16 + (fields + 7) / 8 * 8 + body;
    if (all > longest_allowed) return std::unexpected("a message that's too long");
    return static_cast<std::size_t>(all);
}

Result<Message> read_message(std::string_view whole) {
    const auto size = message_size(whole);
    if (!size) return std::unexpected(size.error());
    if (*size != whole.size()) return std::unexpected("a message cut short");
    if (*size > max_message) return std::unexpected("a message that's too long");
    Reader r{.in = whole, .big = whole[0] == 'B', .at = 4};
    Message m;
    m.type = static_cast<Message::Type>(whole[1]);
    m.flags = static_cast<std::uint8_t>(whole[2]);
    const auto body = r.raw(4);
    m.serial = static_cast<std::uint32_t>(r.raw(4));
    const auto fields = r.value("a(yv)", 0);
    r.align(8);
    if (r.bad || m.serial == 0 || r.at + body != whole.size()) return std::unexpected("a garbled message");

    std::string signature;
    for (const auto& f : fields.items) {
        const auto& v = f.items[1].items[0];
        const auto take = [&](std::string_view type, std::string& to) {
            if (v.type != type) return r.fail();
            to = v.text;
            return true;
        };
        switch (f.items[0].number) {
            case 1: take("o", m.path); break;
            case 2: take("s", m.interface); break;
            case 3: take("s", m.member); break;
            case 4: take("s", m.error); break;
            case 5: if (v.type == "u") m.reply_to = static_cast<std::uint32_t>(v.number); else r.fail(); break;
            case 6: take("s", m.destination); break;
            case 7: take("s", m.sender); break;
            case 8: take("g", signature); break;
            default: break;   // one from the future
        }
    }
    // alignment counts from the start of the message, and the body is at a multiple of 8
    for (std::string_view rest = signature; !r.bad && !rest.empty();) {
        const auto n = one_type(rest);
        m.body.push_back(r.value(rest.substr(0, n), 0));
        rest.remove_prefix(n);
    }
    if (r.bad || r.at != whole.size()) return std::unexpected("a garbled message");
    return m;
}

}  // namespace nx::dbus
