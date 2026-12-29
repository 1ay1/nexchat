// SPDX-License-Identifier: MIT
#pragma once
// nx::dbus — D-Bus messages, as the specification has them on the wire
// (https://dbus.freedesktop.org/doc/dbus-specification.html). Bytes in, values
// out: nothing here reads or writes a socket. Whatever comes in is bounded.

#include <cstdint>
#include <expected>
#include <string>
#include <string_view>
#include <vector>

namespace nx::dbus {

template <class T = void> using Result = std::expected<T, std::string>;

/// The specification allows 128 MB; nothing we talk to needs a hundredth of it.
/// A longer one is let past unread.
inline constexpr std::size_t max_message = 4u << 20;
inline constexpr std::size_t longest_allowed = 128u << 20;
/// A few bytes on the wire are one of these, so they're counted too.
inline constexpr std::size_t max_values = 100'000;

/// One value and its type. Numbers of every size, booleans and file
/// descriptors are `number`; s, o, g and ay are `text`; the rest has `items`:
/// an array's, a struct's, a dictionary entry's two, a variant's one.
struct Value {
    std::string        type;            ///< a single complete type: "s", "a{sv}"
    std::int64_t       number = 0;
    double             real = 0;
    std::string        text;
    std::vector<Value> items;

    /// Of a dictionary with text for keys: what `key` has, out of its variant. Or null.
    [[nodiscard]] const Value* find(std::string_view key) const;
    /// Out of the variants it's in.
    [[nodiscard]] const Value& bare() const;
};

[[nodiscard]] Value str(std::string_view s);
[[nodiscard]] Value path(std::string_view s);
[[nodiscard]] Value bytes(std::string s);
[[nodiscard]] Value boolean(bool b);
[[nodiscard]] Value i32(std::int32_t n);
[[nodiscard]] Value u32(std::uint32_t n);
[[nodiscard]] Value number(char type, std::int64_t n);
[[nodiscard]] Value real(double d);
[[nodiscard]] Value variant(Value v);
[[nodiscard]] Value array(std::string_view of, std::vector<Value> items = {});
[[nodiscard]] Value structure(std::vector<Value> fields);
[[nodiscard]] Value strings(const std::vector<std::string>& all);

struct Pair { std::string key; Value value; };
/// a{sv}
[[nodiscard]] Value dict(std::vector<Pair> pairs);

struct Message {
    enum class Type : std::uint8_t { call = 1, reply = 2, error = 3, signal = 4 };
    static constexpr std::uint8_t no_reply = 1, no_autostart = 2;

    Type               type = Type::call;
    std::uint8_t       flags = 0;
    std::uint32_t      serial = 0, reply_to = 0;
    std::string        destination, path, interface, member, error, sender;
    std::vector<Value> body;

    [[nodiscard]] std::string signature() const;
    /// The i-th argument if it's of that type, or null.
    [[nodiscard]] const Value* arg(std::size_t i, std::string_view type) const;
    /// It as text, "" when it isn't there.
    [[nodiscard]] std::string_view text(std::size_t i) const;
};

[[nodiscard]] Message call(std::string destination, std::string path, std::string interface, std::string member,
                           std::vector<Value> body = {});
[[nodiscard]] Message signal(std::string path, std::string interface, std::string member, std::vector<Value> body = {});
[[nodiscard]] Message reply(const Message& to, std::vector<Value> body = {});
[[nodiscard]] Message failure(const Message& to, std::string name, std::string_view why);

/// Every type in it is whole and known, and it isn't nested too deep.
[[nodiscard]] bool valid_signature(std::string_view s);
[[nodiscard]] bool valid_path(std::string_view s);

/// Text that isn't UTF-8 is mended first: the bus hangs up on who sends it.
[[nodiscard]] Result<std::string> write_message(const Message& m);

/// How long the message is that starts with these 16 bytes.
[[nodiscard]] Result<std::size_t> message_size(std::string_view first16);
/// All of one message.
[[nodiscard]] Result<Message> read_message(std::string_view whole);

/// With U+FFFD for what isn't UTF-8, and without NULs.
[[nodiscard]] std::string mended(std::string_view s);

}  // namespace nx::dbus
