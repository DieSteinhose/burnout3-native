// popup_keep.h -- popupelim (2026-12-21): POP-UPS Hidden (src/b3replay/hudmods.h) keeps the Eliminator's
// caption ("6th PLACE ELIMINATED!"). The HUD's primary message draws every centre message through one function,
// func_003D56D0(handler, pos, frame, text, type, ...) [C gen/native/units/func_003D56D0.cpp, its one caller
// CB3HUDPrimaryMessage::UpdateMessage 0x3D8280]: it destroys the handler's last message's objects and builds the new
// one's -- its text (handler +0xC), icon (+0x10) and score (+0x14), CGt2dObjects. The type picks only the style and icon
// (the elimination caption shares type 0 with the other events), so the caption is told by its text. After the game's
// call, the handler's three objects are published to the renderer (gameview_native set_popup_keep, 'HPK1') while its
// message is an elimination caption, and cleared when the next message is anything else; the renderer leaves those
// objects' draws alone. Drawn only: the guest is only read. B3_POPUP_KEEP_LOG=1: every message's text, type and string id.
#ifndef B3NATIVE_POPUP_KEEP_H
#define B3NATIVE_POPUP_KEEP_H

#include "b3host/call.h"
#include "b3host/host.h"
#include "hook_table.h"

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string>
#include <vector>

namespace b3native {

class PopupKeep {
public:
    static constexpr b3host::gaddr kMessageDraw = 0x003D56D0u;   // [C] func_003D56D0: the primary message
    static constexpr b3host::gaddr kStrings = 0x0051BA44u;   // [C] D_0051BA44: the game's strings (func_00271A00(&D_0051BA44, id))
    static constexpr std::uint32_t kText = 0xCu, kIcon = 0x10u, kScore = 0x14u;      // the handler's objects
    // The Eliminator's captions [M B3_POPUP_KEEP_LOG's dump of the US strings and _kaEventMap 0x4CA950]: strings 3263..3266
    // "6th / 5th / 4th / 3rd PLACE ELIMINATED!", events 137..140 (kind 4); the ids are the same in every language's table
    static constexpr int kElimFirst = 3263, kElimLast = 3266;
    static constexpr int kHandlers = 2;   // (one per player)
    using Publish = std::function<void(const std::uint32_t objects[6])>;

    bool install(HookTable& hooks, Publish publish) {
        publish_ = std::move(publish);
        const std::vector<Hook> set = {{kMessageDraw, HookLayer::kPort, &message, &next_}};
        if (!hooks.has_row(kMessageDraw)) return false;
        std::string error;
        if (!hooks.install("port:popup_keep", set, &error)) {
            std::fprintf(stderr, "popup_keep: %s\n", error.c_str());
            return false;
        }
        instance() = this;
        return true;
    }

private:
    static PopupKeep*& instance() { static PopupKeep* p = nullptr; return p; }
    static bool log_on() { static const bool on = std::getenv("B3_POPUP_KEEP_LOG") != nullptr; return on; }
    static std::string ascii(std::uint32_t text) {
        std::string s;
        for (std::uint32_t k = 0; text && k < 64; ++k) {
            const std::uint16_t c = b3host::load<std::uint16_t>(text + 2u * k);
            if (!c) break;
            s += c < 0x80 ? char(c) : '?';
        }
        return s;
    }
    // the game's string `id` as func_00271A00(&D_0051BA44, id) finds it [C B3Strings func_00271A60: (*D_0051BA44)->+0xC[id]],
    // by memory reads only (no guest call: the game's own calls stay as they were)
    static std::uint32_t string_at(int id) {
        const std::uint32_t table = b3host::load<std::uint32_t>(kStrings) & 0x01FFFFFFu;
        const std::uint32_t list = table ? b3host::load<std::uint32_t>(table + 0xCu) & 0x01FFFFFFu : 0u;
        return list ? b3host::load<std::uint32_t>(list + 4u * std::uint32_t(id)) & 0x01FFFFFFu : 0u;
    }
    static bool elimination(std::uint32_t text) {
        if (!text) return false;
        for (int k = kElimFirst; k <= kElimLast; ++k)
            if (string_at(k) == text) return true;
        return false;
    }
    static void message(const b3host::CallArgs& a, b3host::CallResult& r) {
        PopupKeep& m = *instance();
        m.next_(a, r);
        const std::uint32_t self = a.gpr[0].w[0] & 0x01FFFFFFu, text = a.gpr[3].w[0] & 0x01FFFFFFu;
        int h = -1;   // this handler's slot (the first two handlers seen: players 1 and 2)
        for (int i = 0; i < kHandlers && h < 0; ++i)
            if (m.handler_[i] == self || m.handler_[i] == 0) { m.handler_[i] = self; h = i; }
        const bool keep = elimination(text);
        if (h >= 0) {
            std::uint32_t objects[6];
            for (int i = 0; i < 6; ++i) objects[i] = m.objects_[i];
            for (int i = 0; i < 3; ++i)
                objects[3 * h + i] = keep ? b3host::load<std::uint32_t>(self + (i == 0 ? kText : i == 1 ? kIcon : kScore)) & 0x01FFFFFFu : 0u;
            bool changed = false;
            for (int i = 0; i < 6; ++i) changed = changed || objects[i] != m.objects_[i], m.objects_[i] = objects[i];
            if (changed && m.publish_) m.publish_(m.objects_);
        }
        if (log_on()) {
            int id = -1;
            for (int k = 0; k < 6000 && id < 0; ++k)
                if (string_at(k) == text) id = k;
            std::printf("popup_keep: handler %08X type %d text %08X (string %d) \"%s\"%s\n", self, int(a.gpr[4].w[0]), text, id,
                        ascii(text).c_str(), keep ? ": kept with POP-UPS Hidden" : "");
            std::fflush(stdout);
        }
    }
    HookEntry next_ = nullptr;
    Publish publish_;
    std::uint32_t handler_[kHandlers] = {};
    std::uint32_t objects_[6] = {};
};

}  // namespace b3native

#endif  // B3NATIVE_POPUP_KEEP_H
