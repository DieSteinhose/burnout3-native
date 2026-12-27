// title_lines.h -- a card's title in at most two lines (onlscreens: the online screens' WAITING FOR and its players'
// names, which ran past the card with long names). Pure: the caller measures.
#ifndef B3SETTINGS_TITLE_LINES_H
#define B3SETTINGS_TITLE_LINES_H

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace b3settings {

// The list's marks in a title: \x01 before its first item, \x02 after its last -- the words around it kept in any
// language (WAITING FOR {} / {}を待っています); a title without them is one list
constexpr char kListOpen = '\x01', kListClose = '\x02';
// between two of its items: \x03 (shown ", ") -- a name may hold a comma itself, so in a marked list (\x01 ... \x02)
// ", " never separates them, even with one name; only a title without the marks is split at ", "
constexpr char kListSep = '\x03';

// the title as shown on one line: its marks taken out, its items' mark shown ", "
inline std::string title_plain(const std::string& t) {
    std::string o;
    for (char c : t) {
        if (c == kListSep) o += ", ";
        else if (c != kListOpen && c != kListClose) o += c;
    }
    return o;
}

// At most two lines: broken only between the list's items (", ") or before / after the words around it --
// never inside a name; where two lines are not enough, the list ends after the last whole item that fits with " +N", the
// items left over (a plain number: no new text); the words around the list always kept. A name alone wider than a line,
// or words that cannot fit: the plain title as it is (the box cuts it). `measure(text)`: its width
template <class Measure>
inline std::vector<std::string> title_lines(const std::string& t, float w, Measure measure) {
    std::string lead, list = t, tail;
    const std::size_t a = t.find(kListOpen), b = t.find(kListClose);
    const bool marked = a != std::string::npos && b != std::string::npos && a < b;
    if (marked) {
        lead = t.substr(0, a);
        list = t.substr(a + 1, b - a - 1);
        tail = t.substr(b + 1);
    }
    const std::string whole = title_plain(lead + list + tail);
    if (measure(whole) <= w) return {whole};
    const std::string sep = marked ? std::string(1, kListSep) : std::string(", ");
    std::vector<std::string> items;
    for (std::size_t i = 0; i <= list.size();) {
        const std::size_t j = list.find(sep, i);
        items.push_back(list.substr(i, j == std::string::npos ? std::string::npos : j - i));
        if (j == std::string::npos) break;
        i = j + sep.size();
    }
    const auto rtrim = [](std::string s) { while (!s.empty() && s.back() == ' ') s.pop_back(); return s; };
    const auto ltrim = [](std::string s) { while (!s.empty() && s.front() == ' ') s.erase(0, 1); return s; };
    const auto lay = [&](std::size_t upto) {   // (the words before, items [0, upto), +N, the words after)
        std::vector<std::pair<std::string, std::string>> units;   // (the joint before it on the same line, the unit)
        if (!lead.empty()) units.push_back({"", lead});
        for (std::size_t k = 0; k < upto; ++k) units.push_back({k ? ", " : "", items[k]});
        if (upto < items.size()) units.push_back({" ", "+" + std::to_string(items.size() - upto)});
        if (!tail.empty()) units.push_back({"", tail});
        std::vector<std::string> lines;
        std::string line;
        for (const auto& [joint, text] : units) {
            const std::string next = line.empty() ? ltrim(text) : line + joint + text;
            if (line.empty() || measure(rtrim(next)) <= w) { line = next; continue; }
            lines.push_back(rtrim(line));
            line = ltrim(text);
        }
        if (!line.empty()) lines.push_back(rtrim(line));
        return lines;
    };
    for (std::size_t upto = items.size(); upto >= 1; --upto) {   // (as many whole items as two lines hold)
        const std::vector<std::string> lines = lay(upto);
        bool fits = lines.size() <= 2;
        for (const std::string& l : lines) fits = fits && measure(l) <= w;
        if (fits) return lines;
    }
    return {whole};
}

}  // namespace b3settings

#endif
