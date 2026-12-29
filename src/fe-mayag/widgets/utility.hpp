// SPDX-License-Identifier: MIT
#pragma once
// utility.hpp — the Character Chart: a grid of characters to click into the
// input box.

#include "controls.hpp"

#include <cstdio>
#include <string>
#include <vector>

namespace nx::kit::ui {

/// The chart's rows, as ascii.c lays them out (spaces are blank buttons).
[[nodiscard]] inline const std::vector<std::string>& char_chart_rows() {
    static const std::vector<std::string> r{
        "\u00a1\u00bf\u00a2\u00a3\u20ac\u00a5\u00a6\u00a7\u00a8\u00a9\u00ae\u00aa\u00ab\u00bb\u00ac\u00ad\u00af\u266a",
        "\u00ba\u00b9\u00b2\u00b3\u00b4\u00b5\u00de\u00fe\u00b6\u00b7\u00b8\u00b0\u00bc\u00bd\u00be\u00d7\u00b1\u00f7",
        "\u00c0\u00c1\u00c2\u00c3\u00c4\u00c5\u00c6\u0102\u0104 \u00c7\u0106\u010c\u0152 \u010e\u0110 ",
        "\u00e0\u00e1\u00e2\u00e3\u00e4\u00e5\u00e6\u0103\u0105 \u00e7\u0107\u010d\u0153 \u010f\u0111 ",
        "\u00c8\u00c9\u00ca\u00cb\u0118\u011a \u011e \u00cc\u00cd\u00ce\u00cf\u0130 \u0139\u013d\u0141",
        "\u00e8\u00e9\u00ea\u00eb\u0119\u011b \u011f \u00ec\u00ed\u00ee\u00ef\u0131 \u013a\u013e\u0142",
        "\u00d1\u0143\u0147 \u00d2\u00d3\u00d4\u00d5\u00d6\u00d8\u0150 \u0154\u0158 \u015a\u015e\u0160",
        "\u00f1\u0144\u0148 \u00f2\u00f3\u00f4\u00f5\u00f6\u00f8\u0151 \u0155\u0159 \u015b\u015f\u0161",
        " \u0162\u0164 \u00d9\u00da\u00db\u0172\u00dc\u016e\u0170 \u00dd\u00df\u0179\u017b\u017d",
        " \u0163\u0165 \u00f9\u00fa\u00fb\u0173\u00fc\u016f\u0171 \u00fd\u00ff \u017a\u017c\u017e",
        "\u0410\u0411\u0412\u0413\u0414\u0415\u0401\u0416\u0417\u0418\u0419\u041a\u041b\u041c\u041d\u041e\u041f\u0420",
        "\u0430\u0431\u0432\u0433\u0434\u0435\u0451\u0436\u0437\u0438\u0439\u043a\u043b\u043c\u043d\u043e\u043f\u0440",
        "\u0421\u0422\u0423\u0424\u0425\u0426\u0427\u0428\u0429\u042a\u042b\u042c\u042d\u042e\u042f",
        "\u0441\u0442\u0443\u0444\u0445\u0446\u0447\u0448\u0449\u044a\u044b\u044c\u044d\u044e\u044f",
    };
    return r;
}

namespace detail {
/// split UTF-8 into code points: (text, value)
[[nodiscard]] inline std::vector<std::pair<std::string, char32_t>> code_points(std::string_view s) {
    std::vector<std::pair<std::string, char32_t>> out;
    for (std::size_t i = 0; i < s.size();) {
        const auto c = static_cast<unsigned char>(s[i]);
        const std::size_t n = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
        char32_t v = n == 1 ? c : n == 2 ? (c & 0x1F) : n == 3 ? (c & 0x0F) : (c & 0x07);
        for (std::size_t k = 1; k < n && i + k < s.size(); ++k) v = (v << 6) | (static_cast<unsigned char>(s[i + k]) & 0x3F);
        out.push_back({std::string{s.substr(i, n)}, v});
        i += n;
    }
    return out;
}
}  // namespace detail

/// The window the chart fills.
inline constexpr Vec2 char_chart_size{556, 422};

/// A button per character; the hovered one is named under the grid
/// ("é U+00E9"). Buttons: id_of("chart", row * 32 + column).
[[nodiscard]] inline Node char_chart(const Ui& u) {
    const Chrome& k = u.L.ui;
    std::vector<Node> rows;
    std::string status = "Click one to put it in your message.";
    const auto& chart = char_chart_rows();
    for (std::size_t r = 0; r < chart.size(); ++r) {
        std::vector<Node> cells;
        std::size_t c = 0;
        for (const auto& [ch, cp] : detail::code_points(chart[r])) {
            const std::size_t idx = r * 32 + c++;
            const bool hov = u.hov("chart", idx), down = u.prs("chart", idx);
            // a soft hyphen can't be seen
            const bool hidden = cp == 0xAD;
            Node b = (h(text_owned(hidden ? "SHY" : ch) | font(hidden ? std::round(u.L.ui_size * 0.7f) : u.L.ui_size) | fg(k.fg)) | center | size(28, 25)).build();
            if (ch != " ") {
                b = paint::button(u.L, std::move(b), paint::state_of(true, hov, down));
                b.style().id = node_id("chart", idx);
                b.style().cursor = CursorShape::arrow;
                if (hov) {
                    char buf[16];
                    std::snprintf(buf, sizeof buf, " U+%04X", static_cast<unsigned>(cp));
                    status = (hidden ? "Soft hyphen" : ch) + buf;
                }
            }
            cells.push_back(std::move(b));
        }
        rows.push_back((h_list(std::move(cells)) | gap(2)).build());
    }
    rows.push_back((h(node(Node(dim_label(u, status)))) | pad(6, 2, 0, 2)).build());
    return (v_list(std::move(rows)) | gap(2) | pad(9) | fill_both() | bg(k.bg)).build();
}

}  // namespace nx::kit::ui
