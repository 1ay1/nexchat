// SPDX-License-Identifier: MIT
// src/spell/native.cpp — the platform's spell checker behind spell::Checker
//
// macOS: NSSpellChecker, called through the Objective-C runtime's C API (as
// mayag's Cocoa window is), so this stays a plain C++ file. NSString counts
// in UTF-16 units; the ranges are mapped to and from UTF-8 bytes here.
//
// Windows: the Spell Checking API (Windows 8+, MsSpellCheckingFacility):
// one checker per language you use (display languages and keyboard
// layouts); a word is wrong only if every one of them says so. Its COM
// interfaces are declared here, as spellcheck.h isn't in every SDK.
//
// Elsewhere: Enchant 2, opened with dlopen() so nexchat neither needs it to
// build nor to run; when it isn't installed spelling is simply off.

#include <kit/spell/spell.hpp>

#include <algorithm>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#if defined(__APPLE__)
#include <objc/message.h>
#include <objc/runtime.h>
extern "C" void* objc_autoreleasePoolPush(void);
extern "C" void objc_autoreleasePoolPop(void*);
#endif
#if !defined(_WIN32)
#include <dlfcn.h>
#include <sys/types.h>
#else
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>
#include <objidl.h>
#endif

namespace nx::kit::spell {

namespace {

/// Where each UTF-16 unit of `text` starts, in bytes (and the end, last).
[[maybe_unused]] std::vector<int> utf16_bytes(std::string_view text) {
    std::vector<int> at;
    at.reserve(text.size() + 1);
    for (std::size_t i = 0; i < text.size();) {
        const auto [cp, n] = detail::decode(text, i);
        at.push_back(static_cast<int>(i));
        if (cp >= 0x10000) at.push_back(static_cast<int>(i));   // a surrogate pair: two units
        i += static_cast<std::size_t>(n);
    }
    at.push_back(static_cast<int>(text.size()));
    return at;
}
/// The UTF-16 unit at byte `b` (the first unit at or after it).
[[maybe_unused]] long unit_of(const std::vector<int>& at, int b) {
    return static_cast<long>(std::ranges::lower_bound(at, b) - at.begin());
}

#if defined(__APPLE__)

struct NSRange_ { unsigned long location, length; };

template <class Ret, class... Args>
Ret msg(id self, const char* op, Args... args) {
    using Fn = Ret (*)(id, SEL, Args...);
    return reinterpret_cast<Fn>(&objc_msgSend)(self, sel_registerName(op), args...);
}
id cls(const char* name) { return reinterpret_cast<id>(objc_getClass(name)); }
id ns(std::string_view s) {
    const std::string owned{s};
    return msg<id>(cls("NSString"), "stringWithUTF8String:", owned.c_str());
}
std::string str(id s) {
    if (s == nullptr) return {};
    const char* c = msg<const char*>(s, "UTF8String");
    return c ? std::string{c} : std::string{};
}
std::vector<std::string> strings(id array) {
    std::vector<std::string> v;
    if (array == nullptr) return v;
    const unsigned long n = msg<unsigned long>(array, "count");
    for (unsigned long i = 0; i < n; ++i) v.push_back(str(msg<id>(array, "objectAtIndex:", i)));
    return v;
}

/// An autorelease pool for the length of a scope.
struct Pool {
    void* p = objc_autoreleasePoolPush();
    ~Pool() { objc_autoreleasePoolPop(p); }
    Pool() = default;
    Pool(const Pool&) = delete;
    Pool& operator=(const Pool&) = delete;
};

class MacChecker final : public Checker {
public:
    MacChecker() {
        Pool pool;
        if (cls("NSSpellChecker") == nullptr) return;
        checker_ = msg<id>(cls("NSSpellChecker"), "sharedSpellChecker");
        if (checker_ == nullptr) return;
        checker_ = msg<id>(checker_, "retain");
        tag_ = msg<long>(cls("NSSpellChecker"), "uniqueSpellDocumentTag");
        // we choose the language per line: the checker's own "any language
        // will do" lets "teh" through (it's Indonesian for tea)
        msg<void>(checker_, "setAutomaticallyIdentifiesLanguages:", static_cast<BOOL>(false));
        available_ = strings(msg<id>(checker_, "availableLanguages"));
        // the languages you read, in your order (System Settings → Language & Region)
        for (std::string p : strings(msg<id>(cls("NSLocale"), "preferredLanguages"))) {
            std::ranges::replace(p, '-', '_');
            if (std::string d = dictionary_for(p); !d.empty() && !std::ranges::contains(preferred_, d)) preferred_.push_back(std::move(d));
        }
        if (preferred_.empty()) preferred_.push_back(dictionary_for("en").empty() ? std::string{"en"} : dictionary_for("en"));
    }
    ~MacChecker() override {
        if (checker_ == nullptr) return;
        Pool pool;
        msg<void>(checker_, "closeSpellDocumentWithTag:", tag_);
        msg<void>(checker_, "release");
    }
    MacChecker(const MacChecker&) = delete;
    MacChecker& operator=(const MacChecker&) = delete;

    [[nodiscard]] std::string name() const override { return "macOS"; }
    [[nodiscard]] bool available() const override { return checker_ != nullptr; }
    [[nodiscard]] std::vector<std::string> languages() override { return available_; }
    void set_language(std::string_view code) override {
        lang_ = std::string{code};
        if (!lang_.empty() && !std::ranges::contains(available_, lang_)) lang_.clear();
        last_text_.clear();
    }
    [[nodiscard]] std::vector<Range> check(std::string_view text, std::span<const Range> words) override {
        std::vector<Range> bad;
        if (checker_ == nullptr || words.empty()) return bad;
        Pool pool;
        id s = ns(text);
        if (s == nullptr) return bad;   // not UTF-8
        const std::vector<int> at = utf16_bytes(text);
        const long units = static_cast<long>(at.size()) - 1;
        id lang = ns(language_for(text, words));
        long start = 0;
        for (int guard = 0; guard < 256 && start < units; ++guard) {
            long count = 0;
            const NSRange_ r = msg<NSRange_>(checker_, "checkSpellingOfString:startingAt:language:wrap:inSpellDocumentWithTag:wordCount:",
                                             s, start, lang, static_cast<BOOL>(false), tag_, &count);
            if (r.length == 0 || r.location >= static_cast<unsigned long>(LONG_MAX) || static_cast<long>(r.location) < start) break;
            const long end = static_cast<long>(r.location + r.length);
            if (end > units) break;
            const int b0 = at[r.location], b1 = at[static_cast<std::size_t>(end)];
            // only the words picked for checking, with their own bounds
            for (const Range& w : words)
                if (w.first < b1 && b0 < w.second && !std::ranges::contains(bad, w)) bad.push_back(w);
            start = end;
        }
        return bad;
    }
    [[nodiscard]] std::vector<std::string> suggest(std::string_view text, Range w) override {
        if (checker_ == nullptr) return {};
        Pool pool;
        id s = ns(text);
        if (s == nullptr) return {};
        const std::vector<int> at = utf16_bytes(text);
        const long a = unit_of(at, w.first), b = unit_of(at, w.second);
        const NSRange_ r{static_cast<unsigned long>(a), static_cast<unsigned long>(b - a)};
        const Range one[] = {w};
        id lang = ns(last_text_ == text ? last_lang_ : language_for(text, one));
        return strings(msg<id>(checker_, "guessesForWordRange:inString:language:inSpellDocumentWithTag:", r, s, lang, tag_));
    }
    void learn(std::string_view word) override {
        if (checker_ == nullptr) return;
        Pool pool;
        msg<void>(checker_, "learnWord:", ns(word));
    }
    void ignore(std::string_view word) override {
        if (checker_ == nullptr) return;
        Pool pool;
        msg<void>(checker_, "ignoreWord:inSpellDocumentWithTag:", ns(word), tag_);
    }

private:
    /// The installed dictionary for a language ("en_IN" -> en_IN, else en,
    /// else the first en_*; "" none).
    [[nodiscard]] std::string dictionary_for(std::string_view code) const {
        if (std::ranges::contains(available_, code)) return std::string{code};
        const std::string base{code.substr(0, code.find('_'))};
        if (std::ranges::contains(available_, base)) return base;
        for (const std::string& a : available_) if (a.starts_with(base + "_")) return a;
        return {};
    }
    /// The language to check a line in: the one chosen in Settings; else
    /// what NLLanguageRecognizer reads in its words (sure enough, and surer
    /// still for a language you don't use); else your first language.
    [[nodiscard]] std::string language_for(std::string_view text, std::span<const Range> words) {
        if (!lang_.empty()) return lang_;
        if (text == last_text_) return last_lang_;
        std::string pick = preferred_.front();
        if (words.size() >= 3 && cls("NLLanguageRecognizer") != nullptr) {
            std::string just;   // the words alone: no nicks, links or commands to confuse it
            for (const Range& w : words) just.append(text.substr(static_cast<std::size_t>(w.first), static_cast<std::size_t>(w.second - w.first))).push_back(' ');
            id rec = msg<id>(msg<id>(cls("NLLanguageRecognizer"), "alloc"), "init");
            msg<void>(rec, "processString:", ns(just));
            id best = msg<id>(rec, "dominantLanguage");
            double sure = 0;
            if (best != nullptr)
                if (id p = msg<id>(msg<id>(rec, "languageHypothesesWithMaximum:", 1ul), "objectForKey:", best)) sure = msg<double>(p, "doubleValue");
            const std::string code = str(best);
            const std::string base = code.substr(0, code.find_first_of("-_"));
            std::string d;
            for (const std::string& p : preferred_) if (p.substr(0, p.find('_')) == base) { d = p; break; }   // your en_IN over en
            // one of yours needs less certainty than a language you don't use
            if (sure >= (d.empty() ? 0.8 : 0.5)) {
                if (d.empty()) d = dictionary_for(base);
                if (!d.empty()) pick = d;
            }
            msg<void>(rec, "release");
            if (std::getenv("NEXCHAT_SPELL_TRACE") != nullptr)
                std::fprintf(stderr, "spell: %s (%.2f) -> %s; yours: %s\n", str(best).c_str(), sure, pick.c_str(), preferred_.front().c_str());
        }
        last_text_ = std::string{text};
        last_lang_ = pick;
        return pick;
    }

    id checker_ = nullptr;
    long tag_ = 0;
    std::string lang_;                       ///< chosen in Settings ("": per line)
    std::vector<std::string> available_, preferred_;
    std::string last_text_, last_lang_;      ///< the last line's language
};

#endif  // __APPLE__

#if !defined(_WIN32)

/// Enchant 2, if its library can be opened.
class EnchantChecker final : public Checker {
public:
    EnchantChecker() {
        for (const char* path : {"libenchant-2.so.2", "libenchant-2.so", "libenchant-2.dylib", "/opt/homebrew/lib/libenchant-2.dylib",
                                 "/usr/local/lib/libenchant-2.dylib"})
            if ((lib_ = dlopen(path, RTLD_NOW | RTLD_LOCAL)) != nullptr) break;
        if (lib_ == nullptr) return;
        const auto sym = [&](auto& fn, const char* name) {
            fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(dlsym(lib_, name));
            return fn != nullptr;
        };
        const bool ok = sym(broker_init_, "enchant_broker_init") && sym(broker_free_, "enchant_broker_free")
                     && sym(request_, "enchant_broker_request_dict") && sym(free_dict_, "enchant_broker_free_dict")
                     && sym(exists_, "enchant_broker_dict_exists") && sym(list_, "enchant_broker_list_dicts")
                     && sym(check_, "enchant_dict_check") && sym(suggest_, "enchant_dict_suggest")
                     && sym(free_list_, "enchant_dict_free_string_list") && sym(add_, "enchant_dict_add")
                     && sym(session_, "enchant_dict_add_to_session");
        if (!ok || (broker_ = broker_init_()) == nullptr) return;
        set_language("");
    }
    ~EnchantChecker() override {
        if (broker_ != nullptr) {
            if (dict_ != nullptr) free_dict_(broker_, dict_);
            broker_free_(broker_);
        }
        if (lib_ != nullptr) dlclose(lib_);
    }
    EnchantChecker(const EnchantChecker&) = delete;
    EnchantChecker& operator=(const EnchantChecker&) = delete;

    [[nodiscard]] std::string name() const override { return "Enchant"; }
    [[nodiscard]] bool available() const override { return dict_ != nullptr; }
    [[nodiscard]] std::vector<std::string> languages() override {
        std::vector<std::string> v;
        if (broker_ == nullptr) return v;
        list_(broker_, [](const char* tag, const char*, const char*, const char*, void* data) {
            auto& out = *static_cast<std::vector<std::string>*>(data);
            if (tag != nullptr && !std::ranges::contains(out, std::string{tag})) out.emplace_back(tag);
        }, &v);
        std::ranges::sort(v);
        return v;
    }
    void set_language(std::string_view code) override {
        if (broker_ == nullptr) return;
        std::vector<std::string> tries;
        if (!code.empty()) tries.emplace_back(code);
        // automatic: the locale's language ("en_GB.UTF-8" -> en_GB, en), then English
        for (const char* var : {"LC_ALL", "LC_MESSAGES", "LANG"})
            if (const char* v = std::getenv(var); v != nullptr && *v != '\0' && std::string_view{v} != "C" && std::string_view{v} != "POSIX") {
                std::string l{v};
                l = l.substr(0, l.find_first_of(".@"));
                tries.push_back(l);
                tries.push_back(l.substr(0, l.find('_')));
                break;
            }
        tries.emplace_back("en_US");
        tries.emplace_back("en");
        for (const std::string& t : tries)
            if (!t.empty() && exists_(broker_, t.c_str()) != 0) {
                if (void* d = request_(broker_, t.c_str())) {
                    if (dict_ != nullptr) free_dict_(broker_, dict_);
                    dict_ = d;
                    return;
                }
            }
    }
    [[nodiscard]] std::vector<Range> check(std::string_view text, std::span<const Range> words) override {
        std::vector<Range> bad;
        if (dict_ == nullptr) return bad;
        for (const Range& w : words)
            if (check_(dict_, text.data() + w.first, static_cast<ssize_t>(w.second - w.first)) > 0) bad.push_back(w);
        return bad;
    }
    [[nodiscard]] std::vector<std::string> suggest(std::string_view text, Range w) override {
        std::vector<std::string> v;
        if (dict_ == nullptr) return v;
        std::size_t n = 0;
        char** list = suggest_(dict_, text.data() + w.first, static_cast<ssize_t>(w.second - w.first), &n);
        for (std::size_t i = 0; list != nullptr && i < n; ++i) v.emplace_back(list[i]);
        if (list != nullptr) free_list_(dict_, list);
        return v;
    }
    void learn(std::string_view w) override { if (dict_ != nullptr) add_(dict_, w.data(), static_cast<ssize_t>(w.size())); }
    void ignore(std::string_view w) override { if (dict_ != nullptr) session_(dict_, w.data(), static_cast<ssize_t>(w.size())); }

private:
    using ListFn = void (*)(const char*, const char*, const char*, const char*, void*);
    void* lib_ = nullptr;
    void* broker_ = nullptr;
    void* dict_ = nullptr;
    void* (*broker_init_)() = nullptr;
    void (*broker_free_)(void*) = nullptr;
    void* (*request_)(void*, const char*) = nullptr;
    void (*free_dict_)(void*, void*) = nullptr;
    int (*exists_)(void*, const char*) = nullptr;
    void (*list_)(void*, ListFn, void*) = nullptr;
    int (*check_)(void*, const char*, ssize_t) = nullptr;
    char** (*suggest_)(void*, const char*, ssize_t, std::size_t*) = nullptr;
    void (*free_list_)(void*, char**) = nullptr;
    void (*add_)(void*, const char*, ssize_t) = nullptr;
    void (*session_)(void*, const char*, ssize_t) = nullptr;
};

#endif  // !_WIN32

#if defined(_WIN32)

}  // namespace

// spellcheck.h, the parts used (the layouts are the SDK's). Not in the
// anonymous namespace: what implements them is in Windows, and GCC, told that
// no other file can, finds nothing to call and calls address 0.
namespace win {
enum CORRECTIVE_ACTION_ { CA_NONE = 0, CA_GET_SUGGESTIONS = 1, CA_REPLACE = 2, CA_DELETE = 3 };

struct ISpellingError_ : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE get_StartIndex(ULONG* value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Length(ULONG* value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_CorrectiveAction(CORRECTIVE_ACTION_* value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Replacement(LPWSTR* value) = 0;
};
struct IEnumSpellingError_ : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE Next(ISpellingError_** value) = 0;
};
struct ISpellChecker_ : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE get_LanguageTag(LPWSTR* value) = 0;
    virtual HRESULT STDMETHODCALLTYPE Check(LPCWSTR text, IEnumSpellingError_** value) = 0;
    virtual HRESULT STDMETHODCALLTYPE Suggest(LPCWSTR word, IEnumString** value) = 0;
    virtual HRESULT STDMETHODCALLTYPE Add(LPCWSTR word) = 0;
    virtual HRESULT STDMETHODCALLTYPE Ignore(LPCWSTR word) = 0;
    // AutoCorrect, GetOptionValue, get_OptionIds, get_Id, get_LocalizedName,
    // add_/remove_SpellCheckerChanged, GetOptionDescription, ComprehensiveCheck follow
};
struct ISpellCheckerFactory_ : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE get_SupportedLanguages(IEnumString** value) = 0;
    virtual HRESULT STDMETHODCALLTYPE IsSupported(LPCWSTR languageTag, BOOL* value) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateSpellChecker(LPCWSTR languageTag, ISpellChecker_** value) = 0;
};

}  // namespace win

namespace {

using namespace win;

constexpr GUID clsid_factory{0x7ab36653, 0x1796, 0x484b, {0xbd, 0xfa, 0xe7, 0x4f, 0x1d, 0xb7, 0xc1, 0xdc}};
constexpr GUID iid_factory{0x8e018a9d, 0x2415, 0x4677, {0xbf, 0x08, 0x79, 0x4e, 0xa6, 0x1f, 0x94, 0xbb}};

/// A COM pointer that releases.
template <class T>
struct Com {
    T* p = nullptr;
    Com() = default;
    Com(const Com&) = delete;
    Com& operator=(const Com&) = delete;
    Com(Com&& o) noexcept : p(std::exchange(o.p, nullptr)) {}
    Com& operator=(Com&& o) noexcept { if (this != &o) { reset(); p = std::exchange(o.p, nullptr); } return *this; }
    ~Com() { reset(); }
    void reset() { if (p) p->Release(); p = nullptr; }
    T** out() { reset(); return &p; }
    T* operator->() const { return p; }
    explicit operator bool() const { return p != nullptr; }
};

std::wstring wide(std::string_view s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}
std::string narrow(const wchar_t* w) {
    if (w == nullptr || *w == 0) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<std::size_t>(n > 0 ? n - 1 : 0), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w, -1, s.data(), n, nullptr, nullptr);
    return s;
}
/// An IEnumString's strings (freeing them).
std::vector<std::string> strings(IEnumString* e) {
    std::vector<std::string> v;
    if (e == nullptr) return v;
    LPOLESTR s = nullptr;
    ULONG got = 0;
    while (e->Next(1, &s, &got) == S_OK && got == 1) {
        v.push_back(narrow(s));
        CoTaskMemFree(s);
    }
    return v;
}

class WinChecker final : public Checker {
public:
    WinChecker() {
        const HRESULT co = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        uninit_ = co == S_OK || co == S_FALSE;   // RPC_E_CHANGED_MODE: COM is up already, in another mode
        if (FAILED(CoCreateInstance(clsid_factory, nullptr, CLSCTX_INPROC_SERVER, iid_factory, reinterpret_cast<void**>(factory_.out()))))
            return;
        Com<IEnumString> langs;
        if (SUCCEEDED(factory_->get_SupportedLanguages(langs.out()))) available_ = strings(langs.p);
        // the languages you use: Windows' display languages, then your keyboards'
        ULONG count = 0, size = 0;
        if (GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, nullptr, &size) && size > 0) {
            std::wstring buf(size, L'\0');
            if (GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, buf.data(), &size))
                for (const wchar_t* p = buf.c_str(); *p != 0; p += wcslen(p) + 1) yours_.push_back(narrow(p));
        }
        HKL layouts[16];
        const int nl = GetKeyboardLayoutList(16, layouts);
        for (int k = 0; k < nl; ++k) {
            wchar_t name[LOCALE_NAME_MAX_LENGTH];
            const LANGID lang = LOWORD(reinterpret_cast<ULONG_PTR>(layouts[k]));
            if (LCIDToLocaleName(MAKELCID(lang, SORT_DEFAULT), name, LOCALE_NAME_MAX_LENGTH, 0) > 0) yours_.push_back(narrow(name));
        }
        set_language("");
    }
    ~WinChecker() override {
        checkers_.clear();
        factory_.reset();
        if (uninit_) CoUninitialize();
    }
    WinChecker(const WinChecker&) = delete;
    WinChecker& operator=(const WinChecker&) = delete;

    [[nodiscard]] std::string name() const override { return "Windows"; }
    [[nodiscard]] bool available() const override { return !checkers_.empty(); }
    [[nodiscard]] std::vector<std::string> languages() override { return available_; }
    void set_language(std::string_view code) override {
        if (!factory_) return;
        checkers_.clear();
        tags_of_checkers_.clear();
        std::vector<std::string> want;
        if (!code.empty()) want.emplace_back(code);
        else want = yours_;
        want.emplace_back("en-US");   // the last resort
        for (const std::string& tag : want) {
            if (checkers_.size() >= (code.empty() ? 4u : 1u)) break;
            const std::string t = supported(tag);
            if (t.empty() || std::ranges::contains(tags_of_checkers_, t)) continue;
            Com<ISpellChecker_> c;
            if (FAILED(factory_->CreateSpellChecker(wide(t).c_str(), c.out())) || !c) continue;
            checkers_.push_back(std::move(c));
            tags_of_checkers_.push_back(t);
        }
        if (checkers_.empty()) tags_of_checkers_.clear();
        line_ = 0;
        last_text_.clear();
    }
    /// A word is wrong when every language you use says so; the line's
    /// language is the one with the fewest complaints (for suggestions).
    [[nodiscard]] std::vector<Range> check(std::string_view text, std::span<const Range> words) override {
        std::vector<Range> bad;
        if (checkers_.empty() || words.empty()) return bad;
        const std::wstring w = wide(text);
        const std::vector<int> at = utf16_bytes(text);
        std::vector<std::vector<Range>> per(checkers_.size());
        replacement_.clear();
        for (std::size_t c = 0; c < checkers_.size(); ++c) {
            Com<IEnumSpellingError_> errs;
            if (FAILED(checkers_[c]->Check(w.c_str(), errs.out())) || !errs) continue;
            for (int guard = 0; guard < 256; ++guard) {
                Com<ISpellingError_> e;
                if (errs->Next(e.out()) != S_OK || !e) break;
                ULONG start = 0, len = 0;
                CORRECTIVE_ACTION_ act = CA_NONE;
                e->get_StartIndex(&start);
                e->get_Length(&len);
                e->get_CorrectiveAction(&act);
                if (act == CA_DELETE || act == CA_NONE || start + len >= at.size()) continue;   // a repeated word: not spelling
                const int b0 = at[start], b1 = at[start + len];
                for (const Range& r : words)
                    if (r.first < b1 && b0 < r.second && !std::ranges::contains(per[c], r)) {
                        per[c].push_back(r);
                        if (act == CA_REPLACE) {   // a known slip ("teh"): what it should be comes first
                            LPWSTR rep = nullptr;
                            if (SUCCEEDED(e->get_Replacement(&rep)) && rep != nullptr) { replacement_.emplace_back(r, narrow(rep)); CoTaskMemFree(rep); }
                        }
                    }
            }
        }
        line_ = 0;
        for (std::size_t c = 1; c < per.size(); ++c) if (per[c].size() < per[line_].size()) line_ = c;
        for (const Range& r : per[0])
            if (std::ranges::all_of(per, [&](const std::vector<Range>& p) { return std::ranges::contains(p, r); })) bad.push_back(r);
        last_text_ = std::string{text};
        return bad;
    }
    [[nodiscard]] std::vector<std::string> suggest(std::string_view text, Range r) override {
        std::vector<std::string> v;
        if (checkers_.empty()) return v;
        if (text != last_text_) line_ = 0;
        for (const auto& [rr, rep] : replacement_) if (rr == r && text == last_text_) v.push_back(rep);
        Com<IEnumString> e;
        const std::wstring word = wide(text.substr(static_cast<std::size_t>(r.first), static_cast<std::size_t>(r.second - r.first)));
        if (SUCCEEDED(checkers_[line_]->Suggest(word.c_str(), e.out())))
            for (std::string& s : strings(e.p)) if (!std::ranges::contains(v, s)) v.push_back(std::move(s));
        return v;
    }
    void learn(std::string_view w) override {
        const std::wstring word = wide(w);
        for (auto& c : checkers_) c->Add(word.c_str());   // the user dictionary, shared with other apps
    }
    void ignore(std::string_view w) override {
        const std::wstring word = wide(w);
        for (auto& c : checkers_) c->Ignore(word.c_str());
    }

private:
    /// The supported tag for a language ("en-IN" -> en-IN, else en-*; "" none).
    [[nodiscard]] std::string supported(std::string_view tag) const {
        std::string t{tag};
        std::ranges::replace(t, '_', '-');
        BOOL ok = FALSE;
        if (SUCCEEDED(factory_->IsSupported(wide(t).c_str(), &ok)) && ok) return t;
        const std::string base = t.substr(0, t.find('-'));
        for (const std::string& a : available_) if (a == base || a.starts_with(base + "-")) return a;
        return {};
    }

    Com<ISpellCheckerFactory_> factory_;
    std::vector<Com<ISpellChecker_>> checkers_;
    std::vector<std::string> tags_of_checkers_, available_, yours_;
    std::vector<std::pair<Range, std::string>> replacement_;
    std::size_t line_ = 0;      ///< the checker that fits the last line best
    std::string last_text_;
    bool uninit_ = false;
};

#endif  // _WIN32

}  // namespace

std::unique_ptr<Checker> make_native() {
#if defined(__APPLE__)
    if (auto mac = std::make_unique<MacChecker>(); mac->available()) return mac;
#endif
#if defined(_WIN32)
    if (auto win = std::make_unique<WinChecker>(); win->available()) return win;
#endif
#if !defined(_WIN32)
    if (auto en = std::make_unique<EnchantChecker>(); en->available()) return en;
#endif
    return std::make_unique<Off>();
}

}  // namespace nx::kit::spell
