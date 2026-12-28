// lights_resolve (lightsbake, dev): the night lights a route resolves to, from its layers alone -- no game, no GPU -- as
// View::lights_file_load and the tagging do it: the layers read (the built-in ones or a folder's, the region's shared
// texture lines), the fixture names (each texture's kind), every texture's window look, the window table (the cells and
// rectangles by hand), the far glow and the lights the files add or remove. One block per route, for comparing two ways
// of reading the same lights (built in, or the editor's folder in the editor's order): the same text, the same result.
//   lights_resolve TRACKS/US/C2_V1 ...      (B3_NIGHT_BAKED=0 and B3_NIGHT_LIGHT_FILES_DIR=<folder>: the folder's)
#include <cstdio>
#include <string>
#include <vector>

#include "night_lights.h"
#include "lights_file.h"

namespace {
std::uint64_t fnv(const void* p, std::size_t n, std::uint64_t h = 1469598103934665603ull) {
    for (std::size_t i = 0; i < n; ++i) h = (h ^ static_cast<const unsigned char*>(p)[i]) * 1099511628211ull;
    return h;
}
template <class V> std::string rows(const std::vector<V>& v) {
    std::string s;
    char b[96];
    for (const auto& r : v) {
        std::snprintf(b, sizeof b, "%s%.4f,%.4f,%.4f,%.4f", s.empty() ? "" : ";", double(r[0]), double(r[1]), double(r[2]), double(r[3]));
        s += b;
    }
    return s;
}
}  // namespace

int main(int argc, char** argv) {
    for (int a = 1; a < argc; ++a) {
        const std::string route = argv[a], version = b3night::route_version(route);
        std::vector<std::string> log;
        const std::vector<b3night::LightsLayer> layers = b3night::read_lights_layers(route, &log);
        std::printf("route %s (%s)\n", route.c_str(), version.c_str());
        for (const b3night::LightsLayer& l : layers) {
            const std::string p = l.path.rfind(b3night::kBakedPrefix, 0) == 0 ? l.path : l.path.substr(l.path.find_last_of("/\\", l.path.find_last_of("/\\") - 1) + 1);
            std::printf("  layer %s: %zu lines\n", p.c_str(), l.file.lines.size());
        }
        std::vector<std::string> fixtures = b3night::night_fixture_names(b3night::route_region(route));
        b3night::WindowLooks looks;
        b3night::FarGlow far;
        std::vector<const b3night::LightsFile*> ptrs;
        std::vector<b3night::NightStreet> lamps;
        std::vector<b3night::NightBoard> boards;
        std::vector<b3night::NightGlow> glows;
        std::vector<b3night::NightStrip> strips;
        std::vector<b3night::NightRect> rects;
        for (const b3night::LightsLayer& l : layers) {
            b3night::apply_fixture_lines(l.file, version, fixtures);
            b3night::apply_window_looks(l.file, version, looks);
            b3night::apply_far_glow(l.file, version, far);
            b3night::apply_lights(l.file, version, lamps, boards, glows, strips, rects, nullptr);
            ptrs.push_back(&l.file);
        }
        b3night::WindowTable table;
        b3night::build_window_table(ptrs, version, table);
        b3night::add_window_rects(looks, table);
        std::uint64_t th = 1469598103934665603ull;
        for (const std::vector<std::uint8_t>* v : {&table.keys, &table.vals, &table.rects}) th = fnv(v->data(), v->size(), th);
        std::printf("  window table %016llx (%d slots, %d rect texels, %zu ids)\n", static_cast<unsigned long long>(th), table.slots, table.rect_count,
                    table.ids.size());
        std::printf("  fixtures (%zu):", fixtures.size());
        for (const std::string& f : fixtures) std::printf(" %s", f.c_str());
        std::printf("\n  lights from the files: %zu lamps, %zu boards, %zu glows, %zu strips, %zu rects\n", lamps.size(), boards.size(), glows.size(),
                    strips.size(), rects.size());
        for (const auto& [name, w] : looks)
            std::printf("  look %s: has %d lit %.3f level %.3f rgb %.3f,%.3f,%.3f seed %d tint %d grid %dx%d alpha %.3f sign_level %.3f lamps %d/%d/%d "
                        "rects [%s] signs [%s] heads [%s]\n",
                        name.c_str(), w.has, double(w.lit), double(w.level), double(w.rgb[0]), double(w.rgb[1]), double(w.rgb[2]), w.seed, w.tint,
                        w.grid[0], w.grid[1], double(w.night_alpha), double(w.sign_level), int(w.lamp_light), int(w.lamp_aim), int(w.lamp_painted),
                        rows(w.rects).c_str(), rows(w.signs).c_str(), rows(w.lamp_heads).c_str());
    }
    return 0;
}
