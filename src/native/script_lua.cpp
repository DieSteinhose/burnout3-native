// script_lua.cpp -- Lua 5.4 (src/third_party/lua-5.4.9, unmodified) compiled as C++ in this one unit, for the script
// mods (script_mods.h; docs/modding/DESIGN.md §10, docs/modding/lua-reference.md).
//
// Why C++: a Lua error then unwinds with a C++ exception instead of longjmp, so the destructors of the port's C++ frames
// between a Lua call and its error (the bindings in script_mods.cpp) run. Every Lua symbol therefore has C++ linkage;
// the port includes "lua.h" / "lauxlib.h" directly (never lua.hpp, whose extern "C" would not match).
//
// Only the core, the auxiliary library and the libraries a script may have are compiled: base, coroutine, math,
// string, table, utf8. io, os, package (loadlib), debug and linit are not in the program at all.
//
// Determinism (DESIGN.md §10): Lua seeds its string hash from the clock and from addresses (lstate.c luai_makeseed),
// which would change the order `pairs` gives for string keys from run to run. The macro below replaces that seed with a
// constant, so the same script builds the same tables in every run. (math.random is seeded per mod by script_mods.cpp.)

#define luai_makeseed(L) (static_cast<unsigned int>(0x62336D6Fu))   // "b3mo": any constant will do
// numbers in script text read with '.' whatever the process's locale (luaconf.h would ask localeconv())
#define lua_getlocaledecpoint() '.'

#include "../third_party/lua-5.4.9/src/lprefix.h"

// every standard header the Lua sources include, first: Lua's short macros (llex.c `next`, ...) must not reach the C++
// library's headers, which a later #include of <math.h> would otherwise open after them
#include <assert.h>
#include <ctype.h>
#include <errno.h>
#include <float.h>
#include <limits.h>
#include <locale.h>
#include <math.h>
#include <setjmp.h>
#include <signal.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define LUA_CORE
#define LUA_LIB
#define ltable_c
#define lvm_c
#include "../third_party/lua-5.4.9/src/luaconf.h"

// the internal functions stay inside this unit
#undef LUAI_FUNC
#undef LUAI_DDEC
#undef LUAI_DDEF
#define LUAI_FUNC static
#define LUAI_DDEC(def) /* empty */
#define LUAI_DDEF static

// the core
#include "../third_party/lua-5.4.9/src/lzio.c"
#include "../third_party/lua-5.4.9/src/lctype.c"
#include "../third_party/lua-5.4.9/src/lopcodes.c"
#include "../third_party/lua-5.4.9/src/lmem.c"
#include "../third_party/lua-5.4.9/src/lundump.c"
#include "../third_party/lua-5.4.9/src/ldump.c"
#include "../third_party/lua-5.4.9/src/lstate.c"
#include "../third_party/lua-5.4.9/src/lgc.c"
#include "../third_party/lua-5.4.9/src/llex.c"
#include "../third_party/lua-5.4.9/src/lcode.c"
#include "../third_party/lua-5.4.9/src/lparser.c"
#include "../third_party/lua-5.4.9/src/ldebug.c"
#include "../third_party/lua-5.4.9/src/lfunc.c"
#include "../third_party/lua-5.4.9/src/lobject.c"
#include "../third_party/lua-5.4.9/src/ltm.c"
#include "../third_party/lua-5.4.9/src/lstring.c"
#include "../third_party/lua-5.4.9/src/ltable.c"
// modsec: Lua's own try/catch (ldo.c, for C++) is catch(...): an exception that is not a Lua error (the host's: a guest
// thread being unwound, the end of the play, a fatal error in the game's code) would become an error a pcall in the
// script catches, and stop there. The same macros, with the foreign exception first handed to script_mods.cpp
// (b3_script_foreign): it keeps it, makes every later instruction of the script raise, and the outermost entry throws it
// on once the state has unwound. The vendored file is not changed.
void b3_script_foreign(lua_State* L);
#define LUAI_THROW(L, c) throw(c)
#define LUAI_TRY(L, c, a)                                \
    try {                                                \
        a                                                \
    } catch (lua_longjmp*) {                             \
        if ((c)->status == 0) (c)->status = -1;          \
    } catch (...) {                                      \
        b3_script_foreign(L);                            \
        if ((c)->status == 0) (c)->status = LUA_ERRRUN;  \
    }
#define luai_jmpbuf int
#include "../third_party/lua-5.4.9/src/ldo.c"
#include "../third_party/lua-5.4.9/src/lvm.c"
#include "../third_party/lua-5.4.9/src/lapi.c"

// the auxiliary library and the libraries a script may have
#include "../third_party/lua-5.4.9/src/lauxlib.c"
#include "../third_party/lua-5.4.9/src/lbaselib.c"
#include "../third_party/lua-5.4.9/src/lcorolib.c"
#include "../third_party/lua-5.4.9/src/lmathlib.c"
// modsec: the pattern matcher's error checks also ask whether the running script is past its time limit (script_mods.cpp
// b3_script_c_tick): its steps run no Lua instruction, so the count hook never sees a pattern that backtracks for
// minutes. Every l_unlikely in lstrlib.c guards an error raised in the state at hand (match()'s "pattern too complex"
// at each step), so a true there stops the call with an error in the right state. The vendored file is not changed.
bool b3_script_c_tick();
#undef l_unlikely
#define l_unlikely(x) luai_unlikely((x) || b3_script_c_tick())
// modsec: a plain string.find (lmemfind) compares the pattern at every place its first byte is found: with megabytes of
// "a" and a long pattern of "a"s ending in "b", hours with no step of the matcher. Every memcmp of the library weighs
// its bytes (b3_script_c_weigh); past the time limit it answers "differs", the search ends as not found within one
// pass of the string, and the script is stopped before anything else it does reaches the game (script_mods.cpp
// guarded, the count hook)
bool b3_script_c_weigh(size_t n);
static int b3_memcmp(const void* a, const void* b, size_t n) { return b3_script_c_weigh(n) ? 1 : memcmp(a, b, n); }
#define memcmp(a, b, n) b3_memcmp(a, b, n)
#include "../third_party/lua-5.4.9/src/lstrlib.c"
#undef memcmp
#undef l_unlikely
#define l_unlikely(x) luai_unlikely(x)
// modsec: the table library's loops (move, insert, remove, sort, concat) run no Lua instruction for each element, and
// their ranges are the script's (table.move(t, 1, math.maxinteger, 2), a __len that answers 2^62): each element read or
// written also asks whether the running script is past its time limit, as the pattern matcher does above.
static void b3_tab_tick(lua_State* L) {
    if (b3_script_c_tick()) luaL_error(L, "the script ran past its time limit");
}
static int b3_tab_geti(lua_State* L, int idx, lua_Integer n) {
    b3_tab_tick(L);
    return lua_geti(L, idx, n);
}
static void b3_tab_seti(lua_State* L, int idx, lua_Integer n) {
    b3_tab_tick(L);
    lua_seti(L, idx, n);
}
#define lua_geti(L, i, n) b3_tab_geti(L, i, n)
#define lua_seti(L, i, n) b3_tab_seti(L, i, n)
#include "../third_party/lua-5.4.9/src/ltablib.c"
#undef lua_geti
#undef lua_seti
#include "../third_party/lua-5.4.9/src/lutf8lib.c"
