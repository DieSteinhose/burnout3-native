# pins.sh -- sourced (from the repository root) by tools/golden/baseline.sh and by checks that compare a run with its
# recordings (tools/modding/tuning_check.sh): the settings the golden reference was recorded with, whatever the user's
# or the defaults say now. A run without them is not comparable with the reference (tuning_check's "reg" was not: the
# race's RAM parted at VBlank 19101). PINS lists their names (baseline.sh's playerdefaults unsets them).
# photorow1: the pause menu without the PHOTO MODE row (the golden frames are the game's own menu; the setting is on by default)
export B3_PHOTO_ROW=0
export B3NATIVE_TRAFFIC_CHECK=${B3NATIVE_TRAFFIC_CHECK:-0}   # trafficcheck: TRAFFIC CHECKING off whatever the settings say
# settingsback: Back on the game's SETTINGS pages cancels, as the game's (the tours leave pages with Back; Keep changes is
# the setting's default)
export B3NATIVE_SETTINGS_BACK=${B3NATIVE_SETTINGS_BACK:-0}
# raceopts (tools/native/race_options.h): SELECT OPTIONS as the game's own (the rows are on by default); replay_check sets 1
export B3NATIVE_RACE_OPTS=${B3NATIVE_RACE_OPTS:-0}
export B3NATIVE_GAME_OPTIONS=${B3NATIVE_GAME_OPTIONS:-0}   # gameopts: GAMEPLAY's MIRROR MODE / CRASHBREAKER off whatever the settings say (replay_check sets them)
# titlefast (tools/native/title_fast.h): the title's two-second wait before PRESS START, as the record has it (the prompt
# drawn earlier costs EE time and moves every later VBlank); removed at the next re-record
export B3NATIVE_TITLE_FAST=${B3NATIVE_TITLE_FAST:-0}
export B3_CAR_REFLECTIONS=${B3_CAR_REFLECTIONS:-original}   # the reference look (see the header)
export B3_CAR_ENV=${B3_CAR_ENV:-sky}                          # reflect-tunnel: the car env map without the track (the record predates it)
export B3_PARTICLES=${B3_PARTICLES:-off}                      # effects3: the particle layer (smoke, dust, glass, fire) not drawn: the record predates it
export B3_BLOOM_LEVEL=${B3_BLOOM_LEVEL:-standard}            # bloom2: the game's own bloom (the PC default is Soft)
export B3_BLOOM_SPLIT=${B3_BLOOM_SPLIT:-1}                   # bloom3: the original bloom pass form (the lean MSAA form differs by rounding)
export B3NATIVE_SAVE_SCREENS=${B3NATIVE_SAVE_SCREENS:-show}   # the reference flow: the autosave page is drawn (SAVE SCREENS defaults to Hide; only crashresults live_17200 differs)
export B3_SUB_CLAMP=${B3_SUB_CLAMP:-0}                       # subtractive blends not clamped at 0 (the record predates the clamp: the race shots' wire edges differ)
export B3_TUNNEL_LIGHTS=${B3_TUNNEL_LIGHTS:-game}             # nightfix: TUNNEL LIGHTS Game (the record predates the Glow default)
export B3_RACE_TIME_LABEL=${B3_RACE_TIME_LABEL:-0}           # todrace: the track pages without the "Time of day" prompt (the record predates it)
export B3NATIVE_CAR_STATS=${B3NATIVE_CAR_STATS:-0}           # carstats1: SELECT CAR's two stats only (the record predates GRIP / ACCELERATION)
export B3_RIVAL_EXTRA_PAINTS=${B3_RIVAL_EXTRA_PAINTS:-off}  # rivalpaints: the rivals in the game's first 3 paints (the record predates RIVAL EXTRA PAINTS)
PINS="B3_PHOTO_ROW B3NATIVE_TRAFFIC_CHECK B3NATIVE_SETTINGS_BACK B3NATIVE_RACE_OPTS B3NATIVE_GAME_OPTIONS B3NATIVE_TITLE_FAST
  B3_CAR_REFLECTIONS B3_CAR_ENV B3_PARTICLES B3_BLOOM_LEVEL B3_BLOOM_SPLIT B3NATIVE_SAVE_SCREENS B3_SUB_CLAMP B3_TUNNEL_LIGHTS
  B3_RACE_TIME_LABEL B3NATIVE_CAR_STATS B3_RIVAL_EXTRA_PAINTS"
