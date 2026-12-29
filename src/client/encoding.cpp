// SPDX-License-Identifier: MIT
#include "encoding.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>

#include "text.hpp"

#ifdef _WIN32
#include <windows.h>
#else
#include <iconv.h>
#endif

namespace nx::client {
namespace {

bool same(std::string_view a, std::string_view b) { return irc::same_name(a, b, irc::CaseMapping::ascii); }

}  // namespace

#ifdef _WIN32

struct Encoding::Tables {
    unsigned page;

    static std::optional<unsigned> find(std::string_view name) {
        struct Known { std::string_view name; unsigned page; };
        static constexpr Known known[] = {{"KOI8-R", 20866}, {"KOI8-U", 21866}, {"GB2312", 936}, {"GBK", 936}, {"GB18030", 54936}, {"BIG5", 950}, {"EUC-JP", 51932},
                                          {"SHIFT_JIS", 932}, {"SJIS", 932}, {"ISO-2022-JP", 50220}, {"EUC-KR", 51949}, {"TIS-620", 874}};
        for (const auto& k : known)
            if (same(k.name, name)) return k.page;
        unsigned n = 0;
        for (const std::string_view start : {"ISO-8859-", "WINDOWS-", "CP"}) {
            if (name.size() <= start.size() || !same(name.substr(0, start.size()), start)) continue;
            std::from_chars(name.data() + start.size(), name.data() + name.size(), n);
            return start.size() == 9 ? 28590 + n : n;
        }
        return {};
    }
    static std::shared_ptr<const Tables> open(const std::string& name) {
        const auto page = find(name);
        return page && ::IsValidCodePage(*page) ? std::make_shared<Tables>(*page) : nullptr;
    }
    static std::string turn(std::string_view s, unsigned from, unsigned to) {
        std::wstring wide(s.size() + 1, L'\0');
        wide.resize(static_cast<std::size_t>(std::max(0, ::MultiByteToWideChar(from, 0, s.data(), static_cast<int>(s.size()), wide.data(), static_cast<int>(wide.size())))));
        std::string out(wide.size() * 4 + 1, '\0');
        // not Windows' "best fit", which makes a control code of a smiley. UTF-8 and some others take no flags
        const auto narrow = [&](DWORD flags) { return ::WideCharToMultiByte(to, flags, wide.data(), static_cast<int>(wide.size()), out.data(), static_cast<int>(out.size()), nullptr, nullptr); };
        int n = narrow(WC_NO_BEST_FIT_CHARS);
        if (n <= 0) n = narrow(0);
        out.resize(static_cast<std::size_t>(std::max(0, n)));
        return out;
    }
    [[nodiscard]] std::string in(std::string_view s) const { return turn(s, page, CP_UTF8); }
    [[nodiscard]] std::string out(std::string_view s) const { return turn(s, CP_UTF8, page); }
};

#else

struct Encoding::Tables {
    iconv_t from, to;

    Tables(iconv_t f, iconv_t t) : from(f), to(t) {}
    Tables(const Tables&) = delete;
    ~Tables() {
        for (const auto c : {from, to})
            if (c != reinterpret_cast<iconv_t>(-1)) ::iconv_close(c);
    }
    static std::shared_ptr<const Tables> open(const std::string& name) {
        auto t = std::make_shared<Tables>(::iconv_open("UTF-8", name.c_str()), ::iconv_open(name.c_str(), "UTF-8"));
        return t->from == reinterpret_cast<iconv_t>(-1) || t->to == reinterpret_cast<iconv_t>(-1) ? nullptr : t;
    }
    static std::string turn(iconv_t with, std::string_view s, std::string_view instead, bool whole) {
        ::iconv(with, nullptr, nullptr, nullptr, nullptr);
        std::string out;
        auto* in = const_cast<char*>(s.data());
        std::size_t left = s.size();
        while (left > 0) {
            std::array<char, 1024> some;
            char* at = some.data();
            std::size_t room = some.size();
            const auto n = ::iconv(with, &in, &left, &at, &room);
            const int error = errno;
            out.append(some.data(), at);
            if (n != static_cast<std::size_t>(-1) || error == E2BIG) continue;
            out += instead;                          // a letter it doesn't have, or half of one
            do ++in, --left;
            while (whole && left > 0 && (static_cast<unsigned char>(*in) & 0xc0) == 0x80);
        }
        std::array<char, 64> end;                    // back to the state it began in
        char* at = end.data();
        std::size_t room = end.size();
        ::iconv(with, nullptr, nullptr, &at, &room);
        return out.append(end.data(), at);
    }
    [[nodiscard]] std::string in(std::string_view s) const { return turn(from, s, "\xef\xbf\xbd", false); }
    [[nodiscard]] std::string out(std::string_view s) const { return turn(to, s, "?", true); }
};

#endif

std::optional<Encoding> Encoding::named(std::string_view name) {
    name = name.substr(0, name.find(' '));           // "ISO-8859-2 (Central Europe)"
    Encoding e;
    if (name.empty() || same(name, "UTF-8") || same(name, "UTF8") || same(name, "IRC") || same(name, "System")) return e;
    e.name_ = name;
    // no letters below 128 of its own: names and commands are the same bytes in all of these
    e.tables_ = Tables::open(e.name_);
    if (!e.tables_ || e.tables_->out("PRIVMSG #a :b") != "PRIVMSG #a :b") return {};
    return e;
}

std::string Encoding::decode(std::string_view bytes) const {
    auto utf8 = to_utf8(bytes);
    return !tables_ || utf8 == bytes ? utf8 : to_utf8(tables_->in(bytes));
}

std::string Encoding::encode(std::string_view utf8) const {
    if (!tables_ || std::ranges::none_of(utf8, [](char c) { return (c & 0x80) != 0; })) return std::string{utf8};
    auto out = tables_->out(utf8);
    std::erase_if(out, [](char c) { return c == '\r' || c == '\n' || c == '\0'; });   // never another line
    return out;
}

}  // namespace nx::client
