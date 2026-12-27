# src/libs/ea: EA DirtySock's EE library as C (online 0a, 2026-11-14)

EA's DirtySock (the online lobby client the game links: TagField, the socket helpers, the stubs of the DirtySock IRX's
RPC services, LobbyApi, BuddyApi, ...), written from the retail asm (the decomp's assembly/asm/ea/dirtysock.s) in the
decomp's source style: decomp2host PORT_TRACKS["ea"], a line `// 0xADDR` before each function, units `ea_<file>`.
Shared declarations are in include/ea/dirtysock.h. Names are the decomp's; nothing of it is matched there.

The track is part of native_play's selection since online phase 0b (decomp2host PORT_TRACKS_TEST_ONLY is empty; it was test-only before): `make test` generates it into build/gen_ea and
runs tests/test_ea.cpp, which compares every ported function with retail's instructions in tests/r5900_mini.h; Below the stubs the RPC layer to the IRX is not
ported: native_play answers its entry points (src/native/platform_dirtysock.cpp): as a PS2 with no network by default, as
one on a local network with `--online` (online-native.md 4.1). Status,
findings and the plan: docs/online-ea.md.
