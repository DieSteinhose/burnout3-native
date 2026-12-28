// test_online_texts.cpp -- the ONLINE pages' own words (tools/native/online_texts.h): every text in every language, its
// "{}" where the English has it, only characters the game's font and the UTF-16 writer take (at most 2-byte UTF-8)
#include "online_texts.h"
#include <cstdio>
#include <cstring>
#include "online_ui_words.h"
#include "../include/b3settings/i18n.h"   // jpgame: every language the port has (game_side_words)
#include "test.h"

using namespace b3native::online_texts;

TEST(every_text_in_every_language) {
    const char* langs[7] = {"", "FR", "GE", "IT", "SP", "DU", "SW"};
    for (int t = 0; t < kCount; ++t) {
        const std::string en = online_text(static_cast<T>(t), "");
        CHECK(!en.empty());
        for (const char* l : langs) {
            const std::string s = online_text(static_cast<T>(t), l);
            CHECK(!s.empty());
            CHECK((s.find("{}") != std::string::npos) == (en.find("{}") != std::string::npos));
            for (std::size_t i = 0; i < s.size(); ++i) {
                const unsigned char c = static_cast<unsigned char>(s[i]);
                if (c < 0x80) continue;
                CHECK(c >= 0xC2 && c <= 0xC3 && i + 1 < s.size() && (static_cast<unsigned char>(s[i + 1]) & 0xC0) == 0x80);   // (Latin-1)
                ++i;
            }
        }
    }
    CHECK(online_text_f(kInviteSent, "FR", "Ann") == "Invitation envoy\xC3\xA9" "e \xC3\xA0 Ann.");
    CHECK(online_text(kAnyone, "XX") == std::string("Anyone"));   // (another language: English)
}


TEST(game_side_words_hub) {   // jpgame: the hub's own rows and the no-name message in every language of the port's tables
    for (const b3settings::i18n::Table& t : b3settings::i18n::kTables) {
        const b3native::HubWords& w = b3native::hub_words(t.code);
        CHECK(std::string(w.code) == t.code);
        for (const char* s : w.word) CHECK(s && *s);
    }
}

TEST(game_side_words_online_texts) {   // jpgame: every ONLINE page text in Japanese too (game_words_ja.h, by its English)
    using namespace b3native::online_texts;
    std::size_t missing = 0;
    for (int t = 0; t < kCount; ++t) {
        const char* en = online_text(static_cast<T>(t), "");
        const char* ja = b3native::game_word_ja(en);
        if (!ja) {
            if (missing++ < 10) std::printf("  no Japanese for %d: %s\n", t, en);
            continue;
        }
        CHECK(std::string(online_text(static_cast<T>(t), "JA")) == ja);
        const auto count = [](const std::string& s, const std::string& w) {
            std::size_t n = 0;
            for (std::size_t at = s.find(w); at != std::string::npos; at = s.find(w, at + w.size())) ++n;
            return n;
        };
        CHECK(count(ja, "{}") == count(en, "{}"));   // (the filled-in parts and the line breaks as the English has them)
        CHECK(count(ja, "\n") == count(en, "\n"));
    }
    CHECK(missing == 0);
    for (std::size_t k = 1; k < b3native::kGameWordsJaCount; ++k)   // (sorted: game_word_ja's binary search)
        CHECK(std::strcmp(b3native::kGameWordsJa[k - 1].en, b3native::kGameWordsJa[k].en) < 0);
}

// (2026-12-23) the router texts' ports: found in every language, replaced by the ports in use when the link moved
TEST(router_texts_name_the_ports_in_use) {
    namespace ot = b3native::online_texts;
    for (const char* lang : {"", "FR", "GE", "IT", "SP", "DU", "SW", "JA"}) {
        for (const ot::T k : {ot::kConnNoRouter, ot::kConnRouterFailed}) {
            const std::string s = ot::online_text(k, lang);
            CHECK(s.find("47100") != std::string::npos && s.find("47101") != std::string::npos);
            const std::string m = ot::with_ports(s, 27300);
            CHECK(m.find("27300") != std::string::npos && m.find("27301") != std::string::npos);
            CHECK(m.find("47100") == std::string::npos && m.find("47101") == std::string::npos);
            CHECK(ot::with_ports(s, 47100) == s);
        }
    }
}

TEST_MAIN("the ONLINE pages' words (online_texts.h)")
