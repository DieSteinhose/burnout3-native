// guest_utf16.h -- readfix (R17): the port's UTF-8 text written as the game's UTF-16 in guest memory. Its 1-, 2- and
// 3-byte sequences (every character of the Basic Multilingual Plane: kana and kanji are 3 bytes) become one UTF-16 unit
// each; a 4-byte sequence (outside it: the game's fonts have none) one '?'; a byte that starts no whole sequence is kept
// as its own unit (as the writers before this did). For two_player_menu.h, online_message.h and online_ui.h, whose own
// loops had decoded only 1- and 2-byte sequences, so Japanese came out as three wrong characters per character.
#ifndef B3NATIVE_GUEST_UTF16_H
#define B3NATIVE_GUEST_UTF16_H

#include "b3host/host.h"

#include <cstddef>
#include <cstdint>
#include <string>

namespace b3native {

// The units of `text` (no terminator)
inline std::u16string utf16_of(const std::string& text) {
    std::u16string out;
    auto cont = [&](std::size_t k) { return k < text.size() && (static_cast<unsigned char>(text[k]) & 0xC0) == 0x80; };
    auto low = [&](std::size_t k) { return static_cast<unsigned>(static_cast<unsigned char>(text[k]) & 0x3F); };
    for (std::size_t i = 0; i < text.size();) {
        const unsigned c = static_cast<unsigned char>(text[i]);
        if (c >= 0xC0 && c < 0xE0 && i + 1 < text.size()) {   // (as before: the next byte taken whatever it is)
            out += char16_t((c & 0x1F) << 6 | low(i + 1));
            i += 2;
        } else if (c >= 0xE0 && c < 0xF0 && cont(i + 1) && cont(i + 2)) {
            out += char16_t((c & 0x0F) << 12 | low(i + 1) << 6 | low(i + 2));
            i += 3;
        } else if (c >= 0xF0 && c < 0xF8 && cont(i + 1) && cont(i + 2) && cont(i + 3)) {
            out += u'?';
            i += 4;
        } else {
            out += char16_t(c);
            ++i;
        }
    }
    return out;
}

// `text` as UTF-16 at `at`, within `max` bytes with its 0 (the text cut to fit); returns `at`
inline b3host::gaddr write_utf16(b3host::gaddr at, std::size_t max, const std::string& text) {
    const std::u16string u = utf16_of(text);
    b3host::gaddr o = at;
    for (std::size_t i = 0; i < u.size() && o + 2 < at + max; ++i, o += 2) b3host::store<std::uint16_t>(o, std::uint16_t(u[i]));
    b3host::store<std::uint16_t>(o, 0);
    return at;
}

}  // namespace b3native

#endif
