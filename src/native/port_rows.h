// port_rows.h -- the port's own body for a game function, as a row ahead of the generated one at its address (aicrash3).
//
// A hook (src/native/hook_table.h) sits above a row: its callers then take the guest ABI instead of the direct call
// (call.h DirectCall), so a by-value struct argument gets a frame on the guest stack and the dead stack the game leaves
// differs from the generated function's (the golden's RAM hashes). A port row is the row itself: the same address,
// cost and signature (plan), with a direct entry, so every caller calls it exactly as it called the generated function.
// The generated function stays linked; a port row calls it when its fix is switched off.
//   X(name, address, bytes, abi entry, direct entry, plan): the same fields as the generated row (B3_NATIVE_ROW_D)
// Each one's body: tools/native (its header names it), compiled in src/native/port_rows.cpp, or a copy of the generated
// unit in src/native/port_rows/ (tools/native/port_row_copy.py; make test checks the copy's source hash).
//
// A port row or a hook? A hook (src/native/hook_table.h, HookLayer::kPort) when it can leave the game exactly as it was:
// a function rarely called, or whose callers pass no struct by value (the ABI copies those onto the guest stack, so the
// golden's RAM differs), and whose fix is before or after the game's call. A port row when the fix is a line inside the
// function, or when the hook would change the golden's RAM or cost a hot function its direct calls. A port row's address
// must have a generated row (native_table.cpp aborts at start otherwise). A feature's hook may wrap a port row as it
// wrapped the generated function (race_options on 0x267800): the port row is then the layer below it. A second fix of
// the same function goes into its port row, not into a hook. The copies go once the generator can make these fixes
// itself.
#ifndef B3NATIVE_PORT_ROWS_H
#define B3NATIVE_PORT_ROWS_H

#include "b3host/call.h"

#include <cstdio>

// A port row's fix, the first time it takes its path in the run: one line naming the function (a bug report shows it)
#define B3_PORT_ROW_FIRED(what) \
    do { \
        static bool b3_port_row_said = false; \
        if (!b3_port_row_said) { \
            b3_port_row_said = true; \
            std::printf("port_rows: %s\n", what); \
            std::fflush(stdout); \
        } \
    } while (0)

#define B3NATIVE_PORT_ROWS(X) \
    X("WalkLanesToFindPosition__9CB3AILaneFPUsQ29GtMathPs26CGtV3d", 0x00146540u, 548u, b3port_00146540, b3portdirect_00146540, "GPP:P") \
    X("Update__15CB3StopJunctionFbf", 0x002B61E0u, 2524u, b3port_002B61E0, b3portdirect_002B61E0, "GIF:V") \
    X("UpdateGeneration__15CB3TrafficValveFiiUsf", 0x00267800u, 1724u, b3port_00267800, b3portdirect_00267800, "GIIIF:V") \
    X("func_003AD3E0", 0x003AD3E0u, 1584u, b3port_003AD3E0, b3portdirect_003AD3E0, "G:V") \
    X("Prepare__20CB3OfflineStageLogicFv", 0x003956A0u, 292u, b3port_003956A0, b3portdirect_003956A0, "G:I") \
    X("UpdateCrashMode__22CB3CrashCameraDirectorFf", 0x00356700u, 2212u, b3port_00356700, b3portdirect_00356700, "GF:V") \
    X("GetMostInterestingChild__16CB3CrashAnalyserFP19CGtSphereTreeSphere", 0x003542B0u, 156u, b3port_003542B0, b3portdirect_003542B0, "GG:P") \
    X("FillLaneSection__15CB3TrafficValveFiiiiP18CB3StartFinishLineib", 0x00266AE0u, 2624u, b3port_00266AE0, b3portdirect_00266AE0, "PIIIIPII:V") \
    X("CalculateNextTargetPosition__11CB3AITargetFv", 0x0014BB80u, 2652u, b3port_0014BB80, b3portdirect_0014BB80, "G:V") \
    X("func_003FD1F0", 0x003FD1F0u, 1632u, b3port_003FD1F0, b3portdirect_003FD1F0, "PII:V") \
    X("GetRaceVehicleSeries__23CB3HardCodedVehicleListFi", 0x003EB000u, 24u, b3port_003EB000, b3portdirect_003EB000, "I:I") \
    X("UpdateActiveBodyList__17CB3PhysicsManagerFv", 0x001B7F30u, 948u, b3port_001B7F30, b3portdirect_001B7F30, "G:V") \
    X("RemoveTrafficVehicle__17CB3PhysicsManagerFP17CB3TrafficVehicle", 0x001B84A0u, 324u, b3port_001B84A0, b3portdirect_001B84A0, "GG:V") \
    X("ExtractActiveBody__17CB3PhysicsManagerFi", 0x001B7C00u, 520u, b3port_001B7C00, b3portdirect_001B7C00, "PI:V") \
    X("CrashTrafficBody__17CB3PhysicsManagerFP13CB3ActiveBodyiibbb", 0x001B41D0u, 864u, b3port_001B41D0, b3portdirect_001B41D0, "GPIIIII:V") \
    X("PrepareForGameStart__17CB3NetworkManagerFv", 0x0026DF70u, 440u, b3port_0026DF70, b3portdirect_0026DF70, "P:V") \
    X("func_00235770", 0x00235770u, 492u, b3port_00235770, b3portdirect_00235770, "GP:I") \
    X("func_0026FAA0", 0x0026FAA0u, 3548u, b3port_0026FAA0, b3portdirect_0026FAA0, "GI:V") \
    X("ClearAllPlayers__23CGtNetworkPlayerManagerFv", 0x00236940u, 188u, b3port_00236940, b3portdirect_00236940, "G:V") \
    X("func_002351F0", 0x002351F0u, 180u, b3port_002351F0, b3portdirect_002351F0, "G:V")

// clockfix: CB3NetworkManager::PrepareForGameStart 0x26DF70: the host's last announce time (+0x329A4) the 16-bit frame
// clock's value, not 0 (its reader 0x26FAA0 took a 0 with the clock past 0xAAAA for a time to come: no announce)
void b3port_0026DF70(b3host::gp<void> self);
void b3portdirect_0026DF70(const void* self_d);
// the reliable messages' duplicate filter func_00235770: a ring entry written over 0x4000 frames ago (by the full clock
// or the VBlank count) is not compared with (its 16-bit stamp no longer orders against the sender's new one)
int b3port_00235770(b3host::gp<void> a0, b3host::gp<void> a1);
std::uint64_t b3portdirect_00235770(const void* a0_d, const void* a1_d);
// the host step func_0026FAA0: the host's last announce time unchanged for 0x4000 frames (a copy not the host) moved to
// the clock, so a copy becoming host late announces
void b3port_0026FAA0(b3host::gp<void> a0, bool a1);
void b3portdirect_0026FAA0(const void* a0_d, std::uint64_t a1_d);
// CGtNetworkPlayerManager::ClearAllPlayers 0x236940 / the players removed func_002351F0: the duplicate filter's ring
// cleared with the player list, a leaving player's entries with him (ids and the hosts' clocks change from game to game)
void b3port_00236940(b3host::gp<void> a0);
void b3portdirect_00236940(const void* a0_d);
void b3port_002351F0(b3host::gp<void> a0);
void b3portdirect_002351F0(const void* a0_d);
// trafficfix (online traffic, a wreck and the vehicle born again in its slot; retail's own): src/native/port_rows/
// CB3PhysicsManager::UpdateActiveBodyList 0x1B7F30: a wreck's death or move writes its vehicle's +0x16C only while the
// vehicle still names it; a wreck's physics not in the active list: the list left alone
void b3port_001B7F30(b3host::gp<void> self);
void b3portdirect_001B7F30(const void* self_d);
// CB3PhysicsManager::RemoveTrafficVehicle 0x1B84A0: a vehicle naming no live body: nothing removed; a wreck's move as above
void b3port_001B84A0(b3host::gp<void> self, b3host::gp<void> a0);
void b3portdirect_001B84A0(const void* self_d, const void* a0_d);
// CB3PhysicsManager::ExtractActiveBody 0x1B7C00: a body in no endpoint list (retail's search has no end): the lists left alone
void b3port_001B7C00(b3host::gp<void> self, int a0);
void b3portdirect_001B7C00(const void* self_d, std::uint64_t a0_d);
// CB3PhysicsManager::CrashTrafficBody 0x1B41D0: a cab's or trailer's body not found: nothing crashed in its place
void b3port_001B41D0(b3host::gp<void> self, b3host::gp<void> a0, int a1, int a2, bool a3, bool a4, bool a5);
void b3portdirect_001B41D0(const void* self_d, const void* a0_d, std::uint64_t a1_d, std::uint64_t a2_d, std::uint64_t a3_d, std::uint64_t a4_d, std::uint64_t a5_d);

// tools/native/lane_null_road.h: CB3AILane::WalkLanesToFindPosition with the lane rule
b3host::gp<void> b3port_00146540(b3host::gp<void> self, b3host::gp<void> a0, b3host::gp<void> a1);
const void* b3portdirect_00146540(const void* self_d, const void* a0_d, const void* a1_d);

// src/native/port_rows/ (copies of generated units, tools/native/port_row_copy.py; the fix marked `// port row:`)
// CB3StopJunction::Update 0x2B61E0: state 2 with no param (field_16 0xFF) skips the param's block
void b3port_002B61E0(b3host::gp<void> self, bool a0, float a1);
void b3portdirect_002B61E0(const void* self_d, std::uint64_t a0_d, float a1);
// CB3TrafficValve::UpdateGeneration 0x267800: no vehicle in a category's list: no spawn this time
void b3port_00267800(b3host::gp<void> self, int a0, int a1, unsigned short a2, float a3);
void b3portdirect_00267800(const void* self_d, std::uint64_t a0_d, std::uint64_t a1_d, std::uint64_t a2_d, float a3);
// the World Tour map's markers func_003AD3E0: no first marker: nothing of it to clear
void b3port_003AD3E0(b3host::gp<void> a0);
void b3portdirect_003AD3E0(const void* a0_d);
// CB3AITarget::CalculateNextTargetPosition 0x14BB80: no link (255): its slot's road word not read (perf, aicrash-hot;
// group 6 item 31: LaneIsDriveable(255, ...) is false whatever it holds)
void b3port_0014BB80(b3host::gp<void> self);
void b3portdirect_0014BB80(const void* self_d);
// CB3HardCodedVehicleList::GetRaceVehicleSeries 0x3EB000: an index below 0 (a car the game's 67 race cars have not: a
// custom car, another player's any id) series 0, without the read before the table (lobbyfix)
int b3port_003EB000(int a0);
std::uint64_t b3portdirect_003EB000(std::uint64_t a0_d);
// CB3OnlineCrashResultsPage's row builder func_003FD1F0: the multiplier column's "x%d" given its value (fmtfix)
void b3port_003FD1F0(b3host::gp<void> a0, int a1, int a2);
void b3portdirect_003FD1F0(const void* a0_d, std::uint64_t a1_d, std::uint64_t a2_d);
// CB3OfflineStageLogic::Prepare 0x3956A0: a takedown camera record whose row has no physics: its +0x1524 step skipped
int b3port_003956A0(b3host::gp<void> self);
std::uint64_t b3portdirect_003956A0(const void* self_d);
// CB3CrashCameraDirector::UpdateCrashMode 0x356700 / CB3CrashAnalyser::GetMostInterestingChild 0x3542B0: a cluster or
// group none of whose members scores is no candidate
void b3port_00356700(b3host::gp<void> a0, float a1);
void b3portdirect_00356700(const void* a0_d, float a1);
b3host::gp<void> b3port_003542B0(b3host::gp<void> self, b3host::gp<void> a0);
const void* b3portdirect_003542B0(const void* self_d, const void* a0_d);
// CB3TrafficValve::FillLaneSection 0x266AE0: no vehicle in a category's list: no vehicle in that slot (as 0x267800)
void b3port_00266AE0(b3host::gp<void> self, int a0, int a1, int a2, int a3, b3host::gp<void> a4, int a5, bool a6);
void b3portdirect_00266AE0(const void* self_d, std::uint64_t a0_d, std::uint64_t a1_d, std::uint64_t a2_d, std::uint64_t a3_d,
                           const void* a4_d, std::uint64_t a5_d, std::uint64_t a6_d);

#endif
