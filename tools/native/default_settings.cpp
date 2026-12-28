// default_settings -- playerpath (race_check SCENARIO=playerpath): writes the PC settings a new player starts with
// (b3settings::to_ini of the defaults, as the game writes its first pc_settings.ini) to the file given, so a check can
// hand the renderer that file (--settings) the way a window run reads the player's own.
//   build/default_settings <file>
#include "b3settings/settings.h"

#include <cstdio>
#include <fstream>

int main(int argc, char** argv) {
    if (argc != 2) {
        std::fprintf(stderr, "usage: default_settings <file>\n");
        return 2;
    }
    std::ofstream f(argv[1], std::ios::binary);
    f << b3settings::to_ini(b3settings::Settings{});
    return f.good() ? 0 : 1;
}
