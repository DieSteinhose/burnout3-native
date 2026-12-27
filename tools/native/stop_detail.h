// stop_detail.h -- the error a stop box shows under its sentence when the run writes no log (with a log the box stays
// short: the error is in the log, and the box says where). In English, as the program gives it: one line, at most
// kStopDetailMax characters, the player's home folder and user name taken out (a path names them), so the player can
// pass it on as it is. Header only (tests/test_discfs.cpp).
#ifndef B3NATIVE_STOP_DETAIL_H
#define B3NATIVE_STOP_DETAIL_H

#include <cctype>
#include <cstddef>
#include <string>

namespace b3native {

inline constexpr std::size_t kStopDetailMax = 160;

namespace stop_detail_impl {
// Every `from` in `s` (ASCII case not minded: a Windows path's) replaced with `to`
inline void replace_all(std::string& s, const std::string& from, const std::string& to) {
    if (from.empty()) return;
    auto lower = [](std::string v) {
        for (char& c : v) c = char(std::tolower(static_cast<unsigned char>(c)));
        return v;
    };
    const std::string lf = lower(from);
    std::string ls = lower(s);
    for (std::size_t at = ls.find(lf); at != std::string::npos; at = ls.find(lf, at + to.size())) {
        s.replace(at, from.size(), to);
        ls.replace(at, from.size(), to);
    }
}
}  // namespace stop_detail_impl

// `what`: the error; `home`: the player's home folder ($HOME / %USERPROFILE%), `user`: the user name ($USER / %USERNAME%)
inline std::string stop_detail(std::string what, const std::string& home, const std::string& user) {
    for (char& c : what)
        if (c == '\n' || c == '\r' || c == '\t') c = ' ';
    if (home.size() > 1) {   // (the home folder as written, and with the other slashes)
        std::string other = home;
        for (char& c : other) c = c == '/' ? '\\' : c == '\\' ? '/' : c;
        stop_detail_impl::replace_all(what, home, "~");
        stop_detail_impl::replace_all(what, other, "~");
    }
    if (user.size() > 1) stop_detail_impl::replace_all(what, user, "<user>");   // (in any other path that names it)
    std::size_t a = what.find_first_not_of(' '), b = what.find_last_not_of(' ');
    what = a == std::string::npos ? std::string() : what.substr(a, b - a + 1);
    for (std::size_t at = what.find("  "); at != std::string::npos; at = what.find("  ", at)) what.erase(at, 1);
    if (what.size() > kStopDetailMax) {   // (cut on a character's first byte, "..." after it)
        std::size_t cut = kStopDetailMax - 3;
        while (cut > 0 && (static_cast<unsigned char>(what[cut]) & 0xC0) == 0x80) --cut;
        what = what.substr(0, cut) + "...";
    }
    return what;
}

}  // namespace b3native

#endif
