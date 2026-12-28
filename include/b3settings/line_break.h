// Line breaking for Japanese text (jpui): the port's own text wraps at spaces; Japanese has none between its words, so
// a text with Japanese characters may also break between two characters where one of them is Japanese -- not before a
// closing mark or a small kana (、。」ー ッ ...) and not after an opening one (「（ ...), the usual kinsoku rules.
// Text without Japanese characters is wrapped by the callers' own code as before (has_cjk false).
#ifndef B3SETTINGS_LINE_BREAK_H
#define B3SETTINGS_LINE_BREAK_H

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace b3settings::line_break {

// the next code point of UTF-8 `s` from `k` (moved past it); a broken byte as itself
inline std::uint32_t next(std::string_view s, std::size_t& k) {
    const unsigned char c = static_cast<unsigned char>(s[k++]);
    int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
    std::uint32_t v = more == 3 ? c & 0x07u : more == 2 ? c & 0x0Fu : more == 1 ? c & 0x1Fu : c;
    for (; more > 0 && k < s.size() && (static_cast<unsigned char>(s[k]) & 0xC0) == 0x80; --more) v = v << 6 | (s[k++] & 0x3Fu);
    return v;
}
inline bool cjk(std::uint32_t c) {
    return (c >= 0x3000 && c <= 0x30FF) || (c >= 0x3400 && c <= 0x9FFF) || (c >= 0xF900 && c <= 0xFAFF) || (c >= 0xFF00 && c <= 0xFFEF);
}
inline bool has_cjk(std::string_view s) {
    for (std::size_t k = 0; k < s.size();)
        if (cjk(next(s, k))) return true;
    return false;
}
inline bool no_start(std::uint32_t c) {   // a line does not start with it
    static constexpr std::u32string_view kMarks =
        U"、。，．・：；？！ー～）」』】〕〉》｝］ぁぃぅぇぉっゃゅょゎァィゥェォッャュョヮヵヶ々ゝゞヽヾ),.:;!?%]}";
    return kMarks.find(char32_t(c)) != std::u32string_view::npos;
}
inline bool no_end(std::uint32_t c) {   // a line does not end with it
    static constexpr std::u32string_view kMarks = U"（「『【〔〈《｛［([{";
    return kMarks.find(char32_t(c)) != std::u32string_view::npos;
}

struct Piece {
    std::string_view text;
    bool space = false;   // a space before it (joined with " "; else joined as it is)
};
// `s` in the pieces a line may break between
inline std::vector<Piece> pieces(std::string_view s) {
    std::vector<Piece> o;
    std::size_t k = 0, start = 0;
    bool space = false, open = false;
    std::uint32_t prev = 0;
    while (k < s.size()) {
        const std::size_t at = k;
        const std::uint32_t c = next(s, k);
        if (c == ' ') {
            if (open) o.push_back({s.substr(start, at - start), space}), open = false;
            space = !o.empty();
            prev = 0;
            continue;
        }
        if (open && (cjk(c) || cjk(prev)) && !no_start(c) && !no_end(prev)) {
            o.push_back({s.substr(start, at - start), space});
            space = false;
            start = at;
        }
        if (!open) start = at, open = true;
        prev = c;
    }
    if (open) o.push_back({s.substr(start), space});
    return o;
}
// `s` over at most `lines` lines that `fits` (the last line takes the rest; a piece wider than a line stays whole)
inline std::vector<std::string> wrap(std::string_view s, const std::function<bool(const std::string&)>& fits,
                                     std::size_t lines = std::size_t(-1)) {
    std::vector<std::string> o;
    std::string line;
    for (const Piece& p : pieces(s)) {
        if (line.empty()) { line = std::string(p.text); continue; }
        std::string candidate = line + (p.space ? " " : "") + std::string(p.text);
        if (o.size() + 1 < lines && !fits(candidate)) {
            o.push_back(std::move(line));
            line = std::string(p.text);
        } else {
            line = std::move(candidate);
        }
    }
    if (!line.empty()) o.push_back(std::move(line));
    return o;
}

}  // namespace b3settings::line_break

#endif
