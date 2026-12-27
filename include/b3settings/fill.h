// fill.h -- langfix: a text of the port's own with values in it, written as ONE pattern: `{}` for each value, filled in
// order. The pattern is a key of the translation tables (include/b3settings/i18n.h). Never put such a text together
// with `+` around its values: no table can find it then, and tools/native/glued_text_check.py refuses it. Header
// only, for code that has no language of its own (a reason made in the launcher's core, the installer, the HD pack's
// download).
//
// The text fill() returns is English; each one is remembered with its pattern and values (filled() below), so that
// where it is shown in a language (b3settings::translate_text / translate_reason) its pattern is translated and the
// values put in as they are: a value is never read as words (a mod named "Return of the King", a folder "Program
// Files (x86)"), and only a value that is itself a text fill() made (a reason inside a reason) is translated too.
#ifndef B3SETTINGS_FILL_H
#define B3SETTINGS_FILL_H

#include <cstddef>
#include <initializer_list>
#include <iterator>
#include <list>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace b3settings {

struct Filled {
    std::string pattern;
    std::vector<std::string> values;
};

namespace fill_detail {
inline constexpr std::size_t kRemembered = 4096;   // the texts remembered; past it the oldest go first
struct Memory {
    std::mutex m;
    std::list<std::string> order;   // oldest first
    struct Entry {
        Filled filled;
        std::list<std::string>::iterator at;
    };
    std::unordered_map<std::string, Entry> texts;
};
inline Memory& memory() {
    static Memory mem;
    return mem;
}
}  // namespace fill_detail

inline std::string fill(const char* pattern, std::initializer_list<std::string> values) {
    std::string out = pattern;
    std::size_t at = 0;
    for (const std::string& v : values) {
        const std::size_t ph = out.find("{}", at);
        if (ph == std::string::npos) break;
        out.replace(ph, 2, v);
        at = ph + v.size();
    }
    if (values.size() != 0) {   // (remembered for its translation; kRemembered at most: the oldest go first)
        fill_detail::Memory& mem = fill_detail::memory();
        const std::lock_guard<std::mutex> lock(mem.m);
        Filled f{pattern, std::vector<std::string>(values)};
        if (const auto it = mem.texts.find(out); it != mem.texts.end()) {   // made again: the newest now
            it->second.filled = std::move(f);
            mem.order.splice(mem.order.end(), mem.order, it->second.at);
        } else {
            mem.order.push_back(out);
            mem.texts.emplace(out, fill_detail::Memory::Entry{std::move(f), std::prev(mem.order.end())});
            while (mem.texts.size() > fill_detail::kRemembered) {
                mem.texts.erase(mem.order.front());
                mem.order.pop_front();
            }
        }
    }
    return out;
}

// Whether `text` is one fill() made: its pattern and values
inline bool filled(const std::string& text, Filled* out) {
    fill_detail::Memory& mem = fill_detail::memory();
    const std::lock_guard<std::mutex> lock(mem.m);
    const auto it = mem.texts.find(text);
    if (it == mem.texts.end()) return false;
    if (out) *out = it->second.filled;
    return true;
}

}  // namespace b3settings

#endif
