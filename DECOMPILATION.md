# XTR decompilation status

The standalone game now builds and runs without translated game code.
The default SDL entry point in `src/main.c` and runtime in
`src/game_runtime.c` build without C++. The opt-in replay executable
uses the same runtime to drive fields and read frame, audio and state
witnesses. The older translated block counts below are historical.
The C implementations are authoritative at the addresses in
`recomp/lifts.toml`. The standalone builder checks those addresses are not
emitted as runnable blocks. The original banks remain unchanged as evidence
and because the game still uses data in those banks. Addresses below are
from the canonical Road Circuit layout.
The builder also checks direct branches into lifted ranges against their
declared entries. Indirect entries remain covered by playback.

## Change Controls

`src/control_editor.c` owns the four original 14-byte binding records,
controller changes, device swapping and the five-action remap. The
wizard rejects keys already assigned to another player. SDL input is
sampled at the host field boundary, so the wizard no longer waits on
the Amiga video beam or keyboard interrupt. Controller diagrams use
the original art staged as flat indices.

Eleven original remap checkpoints matched, including the duplicate-key
rejection. All nine visible controller diagrams and the entire
56-byte `.controls` save matched. In a fresh Road Circuit race, the
previous pad binding did not accelerate the car, while the new key did.
The new steering key also changed the car's position. The Setup and
Race soundtrack verifiers and the unchanged Tortoise Cup regression
passed. All 63 tests passed, including virtual SDL gamepad hotplug,
direction and button tests. The main fragment fell from 2,210 to
2,041 translated blocks.

## Set-up Options and persistence

`src/setup_options.c` owns the ordinary Setup adjustments and their
readouts. It keeps the original bounds and flags for laps, sound and
module selection, weapons, car equality, the adaptor flag and the two
autosave switches. Reset uses the cold preference defaults. Change
Controls uses the separate native editor above.

The FrontEnd Save button writes the same five binary records as the
original. On Quit, Setup and lap-time autosaves are independent. The
SDL window close uses the same rules. A fresh process reads the saved
records before applying the original runtime-only resets.

The original-code oracle matched 216 action and 54 caption cases,
including the registers and affected bytes. A live Amiga Setup
recording matched 13 checkpoints through editing, Save and Reset.
The committed save comparison matched 11,016 bytes. The remaining
four bytes are generated race seeds. Reload, repeated Save, and the
four native Quit autosave combinations passed. The main fragment
fell from 2,306 to 2,210 translated blocks.

## FrontEnd tracker music

`src/tracker.c` replaces the FrontEnd MOD transport and player at
`$87452e..$87544e`. It reads the bundled four-voice module, runs the
original order, row and tick sequence, and mixes the original samples
into 48 kHz stereo. The finetune table, tick divisor and left/right
pairing come from the original player. The remaining FrontEnd still
loads and owns the module in its existing buffer. There is no CIA or
Paula requirement for playback.

The original main-menu restart matched 45 rows, 270 ticks and 1,056
pitch/volume values. A headless SDL replay captured both sides of the
title/menu restart. Road Circuit had no residual theme in 641 fields,
and the full Cup comparison matched all 1,161 requested gameplay,
frame and effects-PCM artifacts. All 60 tests passed. The comparison
does not claim identical analog filter or sub-field playback. The
main fragment fell from 3,576 to 3,092 translated blocks.

## Race tracker music

`src/race_sound_transport.c` and `src/tracker.c` replace the configuration,
module loading adapter, voice-sharing rules and playback behind the Race
sound path. Setup can select None, a fixed tune or Random. A loaded
module reserves physical voices 0 and 1, then starts at the green
signal. Effects stay on 2 and 3. The effect scheduler lists its four
voices in reverse physical order. The bridge applies the ownership
change in that order so the engine loop is not cut off. Race notices
can seek to the cue's configured order without recreating the tracker.

The Death-Lock Road Circuit replay matched the original period and volume
state for both sounding voices across 71 consecutive rows. The SDL replay
kept both PCM stems through all 288 sampled fields after the first notes
and across 197 paused fields, then stopped Race audio on exit. The
existing menu theme oracle and full no-music Tortoise Cup comparison
passed unchanged. All 61 tests passed. The original trace did not
qualify every module effect, race mode or mixing waveform. The main
fragment fell from 3,092 to 2,306 translated blocks.

## Cold FrontEnd and title

`src/frontend_startup.c` owns the startup defaults and preference
overlay, the FrontEnd random word, the Cup and Season menu lists, input
reset and the title-to-menu handoff. The standalone constructor starts
the menu dispatcher directly. It no longer runs the WHDLoad bootstrap
or copies the original logo, backdrop, font, panels or icons into guest
RAM. SDL uses the already-staged chunky assets. A display allocation
still exists for the remaining translated FrontEnd callers, but cold
startup and race return no longer fill the old Copper lists.

All 59 tests passed. The original-code oracle matched bundled, edited and
missing settings, 80 random draws and three competition menu sizes. Both
the title and menu replays matched 650 consecutive fields each. In the Tortoise Cup
replay, 935 artifacts were byte-identical and 228 differed only in
validated addresses and the corresponding heap checksum. PCM, indexed
frames, and SDL output matched. The full Cup also matched ten checkpoints
with the eight unused original startup art files omitted from a test copy.
The standalone fragment fell from 4,565 to 3,576 translated blocks.

## FrontEnd startup catalogues

`src/startup_catalog.c` replaces the original loader at `$884428`. It reads
the bundled Cup and Season schedules, all 80 vehicle presets, and the module
names and start patterns. It retains the big-endian table layout expected
by the remaining callers. File reads use the host filesystem without the
original stream handles, scanner or temporary guest RAM. The race module
catalogue remains separate from its playback transport.

Both the bundled files and edited catalogue inputs matched all 31,156
bytes of live table memory against the original code. The bundled result
also matched the separate cold Amiga snapshot at `$86c468`. Six malformed
inputs were rejected in C. All 58 native tests passed, as did the original
Road and Kiwi menu comparisons, both Season openings, the 104-track picker
and the three recorded race recovery cases.

Paired checks matched 650 fields each in the cold menu and the complete
Tortoise Cup through its trophy. A diagnostic with the existing bonus
course moved to the front of the Cup matched another 650 fields and 1,775
artifacts through the intro, preview and Turbo Nutter launch. The ordinary
menu tape executed 22,661 translated blocks instead of 1,146,385. The
linked table fell from 6,439 to 4,565 entries.

## FrontEnd menu state and input

`src/menu_frontend.c` owns the shared menu dispatcher, input priority,
repeat delay, cursor movement, and the title, result and trophy confirm
polls. It uses the original menu descriptors and callback table. The
adapter preserves the original return points, including callbacks that
yield to SDL while waiting for input. Up and Down skip disabled items
and keep the original wrap rules. Left, Right and Fire call the
selected option with its original adjustment.

All 52 tests passed. Original-code checks matched 56 dispatcher passes,
576 confirm polls, 768 menu input polls, and 864 cursor updates. The
paired navigation replay matched 650 menu fields. The four-round
Tortoise Cup replay matched all starts, exits, sampled frames and
PCM through the trophy. Original menu, driver and preview comparisons
passed within their existing qualification. Single Race browsed all 104
tracks in both directions and launched three courses. Both Season routes,
Single Race exit/retry and Road pause and return also passed.
The main fragment fell from 9,245 to 9,054 translated entries.
Menu-specific actions and value callbacks still include translated code.

## FrontEnd text and credits

`src/menu_text.c` now reads the authored strings, font selectors,
menu layout and title credit pages. Centering and cursor movement
retain the original widths. Menu redraw calls the original dynamic
value callbacks with the same text coordinates, then uses the
existing chunky SDL glyph layer. Credits retain the original page
and row offsets, delays and restart without invoking display hardware.

The original-code oracle matched 160 text cases and 4,960 glyph
placements across all five fonts, plus two credit pages and a restart.
All 53 tests passed. Paired SDL replays matched 2,200 consecutive title
fields across the credits cycle and 650 menu navigation fields.
Setup, driver and preview screens passed against the original captures,
and the full Cup, Season openings and Single Race save and reload
passed. The main fragment fell from 9,054 to 8,922 entries.

## Driver selection

`src/menu_driver.c` initializes the driver grid, polls the four packed
pad bytes, cycles through unused drivers, locks selections, and fills
the computer roster in the original order. Fire takes priority over
Left, which takes priority over Right. The ten-field cooldown applies
to the next poll, not to later pads in the same poll. SDL still draws
from the authored portraits, vehicles, names, and markers. The original
blitter paths and copper marker setup are no longer linked.

The original-code oracle matched 60 initializations, 4,680 polls and 24
modal routes, including the calls and return points of the original
link branches with synthetic send/receive outcomes. This does not
qualify live linked play. Driver asset loading and release services
still contain translated code.

All 54 tests passed. The SDL replay matched 650 consecutive driver
and course preview fields and 1,069 artifacts. The full Tortoise Cup
matched 1,161 artifacts, including PCM and all four race handoffs.
The retained original Road and Kiwi comparisons passed, as did both
Season routes and browsing all 104 Single Race tracks in both directions.
The main fragment fell from 8,922 to 8,429 translated entries.

## Course preview and best laps

`src/menu_preview.c` owns the course title, world filename, best-lap
lookup and formatting, preview prompts and input priority. The SDL
preview reads the already-indexed world image without allocating or
decoding a guest graphics buffer. The race still uses the real course
descriptor, opened after the preview header, and Escape releases it
before leaving. The separate Help/Blue-button map is described under
the Single Race track picker below.

All 55 tests passed. The original-code oracle matched 32 filename and
title cases, 84 lap-record cases and 126 input cases. Both Road and Kiwi
previews matched the retained original captures, and 650 consecutive
paired replay fields matched the prior build. Missing world art matched
the prior no-preview display. Escape from a Cup preview followed by a
fresh race worked, as did the two Season routes, the 104-track Single Race
picker, and the CU Land 2 Turbo Nutter pause regression.

The four-race Tortoise Cup had 945 byte-identical artifacts including all
650 sampled frames and PCM. The remaining 218 witnesses differed only at
verified course or audio pointers after removing the preview allocations.
`scripts/verify_preview_relocation.py` checks those pointers and requires
all other bytes to match. The main fragment fell from 8,429 to 8,055
translated entries.

## Race startup and field timing

| Subsystem | Source | Original behaviour retained |
| --- | --- | --- |
| Race field clock | `src/race_clock.c` | At `$91ddb6`, advances the field counter, moves the publication count into the previous-second bucket every 50 fields, and expires the raw-key cooldown at minus one. |
| Starting lights | `src/race_clock.c`, `src/race_start_signal.c` | The original phase dispatcher at `$91c726` runs the initial delay, head-up display movement, 3/2/1 and green durations, then two fades. C saves and restores the countdown colors, paints or clears the two strips per viewport and queues cue IDs 24 through 27. Green still calls the existing track music path. |
| Boost | `src/launch_input.c`, `src/race_start_signal.c` | The grid sampler at `$91c926` visits human cars in roster order, consumes the controls in descending slot order and stops at the first computer. A fresh accelerator edge with at most six ticks remaining on red 1 engages mode 10 for 220 ticks. The boost remains active at tick zero and expires at minus one. |

Validation compared 700 consecutive Road Circuit fields with build
`1ca4c4b` using the same tape and assets. All 2,051 artifacts matched,
including composed frames, indexed race output, telemetry and the sampled
PCM window. The existing integration checks exercise 25 accelerator
scenarios across Single Race and Cup. The original comparison and
countdown witnesses are retained in the framework's XTR analysis.

The full starting-light and grid lift matched the original code for 8,448
grid fields, all 256 cue bytes, 60 signal paints, 12 clears and 12 palette
round trips. The oracle compares registers, flags, car and cue state,
palette words and strip buffers. All 48 tests and 25 accelerator scenarios
passed, along with the CU Land 2 pause sweep and known crash replays.
Paired Turbo Nutter Cup and Single Race runs matched 650 fields each,
including PCM. Season matched another 451 fields with PCM. The main
translated fragment fell from 10,202 to 10,081 entries.

Use `scripts/verify_lift_replay.py --help` to rerun the field comparison
with a pre-lift executable and the same project tape. Keep verification
output under the ignored native build directory.

## Extra camera controls

The original handlers at `$917296..$917588` now drive the existing C
extra-view renderer. The Camera Options page reads the original titles.
Fixed mode follows the car with adjustable pan and zoom. Tracking uses
the course's camera points. Selecting a different car uses race position,
with wrap at either end of the standings. A four-player layout does not
allocate an extra view.

The original-routine oracle matched 1,792 control states up to the
camera update, relayout or return boundary. The SDL adapter sizes and
refreshes the native drawing banks, including every active dirty-row
record when the layout changes. Live replays checked enabling and
disabling the camera before and after green, target changes, continued
driving, and two-, three- and four-player layouts. The normal Tortoise
Cup still published 13,222 frames with the same 14 retained artifacts.

## In-race HUD

`src/race_hud.c` replaces the complete HUD update rooted at `$91ddf2`.
Ranked views update lap times, laps, positions and item blink. Arena
views update the individual and aggregate scores using the original
roster-size layout table. The extra view, shared rank strip and cached
values are updated in the same order. SDL continues to compose the
visible HUD from chunky art. The C update also preserves the original
RAM strips while surrounding display paths still use those buffers.

The original-code oracle matched 576 fields, including 288 extra-view
fields and 168 offset-roster fields. It compared the redraw state,
roster caches, strip bytes and the live caller handoff. The arena and
multi-view fixtures do not qualify live multiplayer.

All 49 tests passed. Paired Road Circuit, Floating City, Season and Cup
replays matched 5,057, 1,793, 3,609 and 1,141 artifacts, including PCM.
Both Season openings, the CU Land 2 Turbo Nutter pause sweep, the three
known crash replays and the five-lap Single Race save, reload and next
race passed. Over the Cup replay through the trophy and menu return,
translated block executions fell from 22.17 million to 5.90 million.
The main fragment fell from 10,081 to 9,736 entries.

## Pause and race exit

`src/race_pause.c` replaces the race key dispatcher at `$911dcc`, the
pause joystick decoder, the pause/resume and race-exit transitions, and
the supported SDL menu actions. It reads the original key and page
tables, preserves the input-edge and repeat rules, and keeps the race
paused while sound advances. The SDL overlay still draws directly from
the active page. Resume restores the color words before the native
viewport rebuild. Old display-only controls remain unavailable in SDL.

All 50 tests passed. The original-code oracle matched 1,024 joystick
words, 2,688 key polls, 27 toggle cases, 32 page changes and three exit
cases. It also checked the pause palette save/restore boundary. Across
all eight CU Land 2 Turbo Nutter pause pages through resume, 2,686
consecutive fields matched the prior build, including projection state
and PCM. Single Race DNF, held or tapped Fire, track change and retry
also passed. The original Road Circuit return fixture confirmed both
Escape and Fire resume, engine audio during pause, and a second race
after elimination. The main fragment fell from 9,736 to 9,571 entries.

## Race power-ups

`src/race_match_control.c` routes Fire to the same original joystick as the SDL
direction inputs. `src/race_present.c` draws the staged 16×15 indexed icon
directly in the chunky HUD. The atlas contains both original icon banks.
The held slot selects the icon while rolling and when ready. After use,
the original field phase controls the activated icon's blink.

The pickup roll, Fire dispatch and several activation arms use C in
`src/race_items.c`. These include timed effects, jump and held marker,
straight and ballistic launches, waypoint initialization, placed
objects, volleys, homing launch and planted-item detonation. A volley
retains shots already fired if the next primary sprite reservation
fails. Homing selects the car ahead by rank or the nearest other
car in the arena. Continuing to hold Fire does not detonate a planted
item. The primary-item contact scan and all six response paths are
C in `src/race_item_contact.c`. The arena finish callback and final
standings publication are C in `src/race_arena.c`.
Verification matched the held icon's visible
pixels against the original and exercised pickups on Road Circuit,
Tropical Islands and Floating City, and a Season Race boost.

The original-code item test matched 2,640 selections and 1,296
activations, including repeated draws, partial volleys, capacity
refusals, waypoint launches and placements. Road pickup, Season
boost and Cup protection windows matched 5,057, 3,609 and 1,849
artifacts with PCM. The Tropical Islands waypoint and Floating City
planted-object replays matched another 2,929 and 1,689 artifacts
with live projectiles required. An additional 192 homing launch and
45 planted-item cases matched the original routines, including
partial detonations at sprite capacity.

The contact scan matches the original list order, including empty
slots and continuation after a response declined a contact. It keeps
the axis, radial, and vertical overlap tests at their original widths.
The original-code check matched all registers and flags for 928
scan cases, including 304 contacts and 32 contacts after resuming.

The response tests compare the whole sprite/controller pools and car
state for arming, protection, debris, wrecks, capped arena hit credit,
match-point cues and denied wins. They also compare the register
handoff and guest return to an accepted arena finish. The arena fixture
does not validate a full live arena match.

The finish oracle now also exercises the entire accepted and locked
finish sequence, from score publication through standings, notices,
edge markers, and entry to the existing results delay. It compares
96 finish cases and 162 helper cases with the original routines.
The notice draw uses the same chunky notice boundary as the playable
baseline. Both the ranked order and the winner notice are checked.

The short race tune notice latch also uses C in `src/race_sfx.c`.
It leaves the pending notice unchanged when disabled or when its
sample has not loaded. The main and per-car sound effects continue
to use the native mixer.

Projectile scheduling, sprite and slot allocation, movement, expiry
and moving ballistic landings also use C. The guided and ballistic
paths in `src/race_effects.c` use the authored
vectors and bearing table. Homing kind 3 uses the target car's fixed
coordinates for steering and warning cadence. Kinds 2 and 12 track
closest approach to a course waypoint, with a separate gameplay random
draw for kind 12's cue. Kinds 4, 13 and 15 share ballistic height and
gravity. On landing the latter two can replace the moving object with a
parked kind 25 entry through `src/race_projectile_pool.c`. The same pool
code handles the primary sprite sentinel and the three shared transient
spawners, including the original reset when the sprite bank fills.

`scripts/build_native.py --test` compiles a separate original-code test
fragment from the checked Race bank. The projectile test compared 3,938
preconditioned steps, including both race speeds, target warning, course
edge, waypoint advance and wrap, rare cue, and both landing paths.
Road three-shot, Season boost and Floating City impact replays matched
4,729, 2,729 and 3,769 artifacts with their PCM windows. Those replays
did not observe a live guided projectile. The original-code comparison
covers these rarer steps separately. The pool test also matched all RAM
and continuation registers in 165 original operations, including 36
bursts, 12 capacity refusals, 20 full-bank resets and nine parked
landings. Road three-shot expiry and Floating City impact again matched
including audio, the Cup trophy return matched 1,140 artifacts, and all
three known race recovery routes passed. The test fragment is not
linked into the game.

## Wrecks and wheel trails

`src/race_projectile_pool.c` now owns the mode-19 wreck entry, its
independent recovery entry and the collision-motion reset. A damaging
impact posts both original cues, then starts the wreck state and its
animation unless the active item suppresses the wreck. The wreck
positions and starts its sprite using the same original transient lists.
`src/race_effects.c` owns trail emission as well as the existing
particle clocks. It stores the original side-only and positioned birth
markers and preserves their two emission phases.

The two trackside destruction handlers in `src/race_projectile_pool.c`
apply the prototype's signed offsets. A rising prop uses the broken
art or its original fallback, while a fading prop uses the decay bank.
The old Floating City impact route now calls the C fading handler.

Original-code comparisons added 72 car entry/reset cases and 64 trail
cases, including each art path, protection, sparse records and a full
bank. The Floating City impact and Road mode-19 recovery windows matched
1,793 and 1,953 artifacts with PCM. Road transient-effect and pickup
windows also matched, and all three known crash replays still pass.

## Rare race branches

The static recipe includes the original car mode-19 transition from
`$916ebc`, the negative collision-object route at `$914378` and `$9144cc`,
and the negative-motion effect update at `$918350`. None replaces or
changes the surrounding C physics. The framework has a regression tape
for each former crash on Road Circuit or Floating City.

## Single Race track picker

`src/track_picker.c` now owns the picker catalogue request, displayed
course selection, input and exit. It preserves the control priority,
ten-field cooldown, remembered selection and wrap based on the loaded
catalogue count. The SDL bridge draws the picker text, arrows and
record from the original strings using the existing chunky renderer.

The SDL bridge consumes the Fire press used to dismiss Single Race
Results at `$873f7c` until release, using the same input handoff as the
track preview. Escape supplies the picker's original Cancel bit at
`$8710be`, clears the chosen course and returns to the title.

Help or Insert draws the same 160×160 layout in the picker and preview.
The panel uses the preview palette even in the picker. Changing the
selection leaves the existing map until Help is pressed again, and a
new scene clears it. All 124 normal maps are indexed offline. The SDL
process does not allocate or decode planar layout buffers.

The integration test walked all 104 ordinary courses in both directions
and started and drove Ace Duplo 1, Ace Duplo 2, and testtrack_3. Two
691-field comparisons against the pre-lift build matched all artifacts
from both directions through the track preview and race start.
The new layout fixtures match all 25,600 panel pixels on all 15 sampled
fields and enter live driving with Help used. The original-code oracle
matched six layout names, 24 catalogue queries, three catalogue-load
outcomes and ten picker exits. All 55 tests passed, as did both Season
routes and the CU Land 2 Turbo Nutter pause regression. The four-race
Tortoise Cup matched 1,161 artifacts including PCM. The main fragment
fell from 8,055 to 7,891 translated entries.

## Lap records

`src/lap_record.c` handles unstarted and tied laps, personal bests and
the player-only race best at `$917816`. The original two-tick adjustment
applies after the comparison with the personal best but before the
comparison with the race best. The FrontEnd uses the same signed-word
comparison at `$873172` before opening initials entry. Lap advancement,
record messages, initials entry and persistence still use the existing
continuations.

The five-lap Floating City 1 test finished, entered initials, saved the
record, reloaded it from disk in a new process and started Floating City 2.
Its checkpoint states, composed images, indexed buffers and saved lap table
matched the pre-lift build byte for byte.

## Race effects scheduler

`src/race_sfx.c` replaces the complete effects tick at `$91fdb6` through
`$92010a`. It keeps the original ordering of free-channel sampling,
one-shot expiry, engine pitch and restart, per-car effects and the global
cue. The C++ bridge retains the loaded bank and original RAM records while
the native mixer uses the resulting voices directly. Sample loading,
tracker music and the background track-audio toggle are separate.

Two comparisons against `a2394f0` matched all 1,231 sampled fields
and both PCM windows. The retained Amiga audio witness independently
verified the 29 loaded descriptors, four countdown waves and the engine
loop. The pause regression verified that the engine stays audible while
the car and clock are paused, then exercised resume and a second race.

## Steering and heading

`src/race_steering.c` handles left and right input at `$915362` and
`$9153fa`, including the original speed bands, opposite turn flag and
separate AI turn step. The heading update at `$9162d8` wraps the fixed
point angle and applies steering drag or recenters the wheel. The
`$91633e` rotation handoff now also runs in C. The forced-motion
path can enter it directly.

All 580 fields of the coast, throttle and both-direction Road Circuit
steering window matched the pre-lift frames, state and PCM. Floating City
finished five laps, saved and reloaded the same record, and drove the
next race with matching control tape, state and captured visuals.

## Car motion dispatch, flight and collision recovery

`src/race_car_motion.c` replaces the motion handoff at `$91633e`, with
the original 19 populated mode entries. It also advances jumps and
first-landing bounces at `$916360`/`$916398`, slows spins at `$91666e`,
clears expired modes at `$916700`, and chooses the wall sweep or quiet
recovery at `$916eb6`. The wall path still returns into the ordinary
position commit.

The original-code oracle matched 114 dispatches, 144 flight steps,
48 spins and 64 collision handoffs. All 46 tests passed. Road Circuit,
Season, Floating City and Cup replays matched 5,057, 3,609, 1,793 and
791 artifacts with PCM. All three known race-crash replays passed.
The main translated fragment fell from 10,763 to 10,705 entries.

The C per-field driver loop starts at `$915224`. It advances the race
clock once, reads the controls buffer in the original descending order,
and handles steering, throttle, Fire and forced motion. A finished car
does not receive driving controls, but the original Fire edge can request
the result exit. The tail at `$91703a` ticks the lap clock twice per field
for an active lap and retains the original signed rollover rule. The
wrong-way indicator now also runs in C, before this clock and roster
tail.

Original-code comparisons matched 48 frame starts, 3,072 input cases and
189 lap-clock cases. All 46 tests passed. Road Circuit, Season, Floating
City and Cup replays matched their frames and PCM. CU Land 2 passed the
pause options and resumed on Turbo Nutter. A complete Floating City Single
Race saved and reloaded its lap record and started Floating City 2. A
separate DNF replay could exit, change course and retry without getting
stuck on the previous track.
The driver-loop batch took the main translated fragment to 10,667 entries.

The race controller sampler at `$911a8a` now runs in C. SDL supplies the
same keyboard and primary joystick state as before. The C decoder packs
the shared controls word and maintains the pause latch without sampling
Amiga hardware during play. The original-code oracle matched 576 samples,
including serial gamepad and parallel adapter inputs. Those extra input
formats have oracle coverage, but SDL does not expose new local devices.

All 47 tests passed. Paired Road Circuit pickup, Floating City recovery
and Cup finish replays matched 632, 224 and 650 fields respectively,
including PCM. The three known recovery faults, Road and Season powerups,
and CU Land 2 Turbo Nutter pause and resume checks also passed. The main
translated fragment fell from 10,283 to 10,202 entries.

`src/race_car_recovery.c` replaces the hazard and post-crash waits,
return target lookup, 75-field transfer, landing queue and recovery
shield. Ranked races return to the authored checkpoint targets. Arenas
use the original seven-way RNG draw. A car waits when a peer is already
descending to the same checkpoint. On landing it staggers the next
eligible car and resumes the ordinary bounce and wall-collision rules.
The item cleanup at `$917ddc` also runs in C before the transfer.

The oracle matched 24 complete transfers (12 arena starts), 112 wait
or hazard steps and 132 descent steps. The Floating City replay crossed
the old fault at field 11,793 and matched the whole return through the
arrival in grounded mode at field 11,982. Road recovery, Season and Cup
also matched their frames and PCM. All 46 tests, all three earlier race
crash regressions and CU Land 2 Turbo Nutter pause/resume passed. The main
translated fragment fell to 10,496 entries.

The recovery item sweep clears held items, restores temporary handling
changes, releases the reverse-steering marker or detonates an active
planted item. Manual Fire and forced detonation share the burst layout,
but only manual Fire sets the driver's cue and updates the sprite list
boundary. The oracle matched 240 cleanup cases, including 20 partial
and 10 full bursts through the authored allocation limits. The live
Floating City return and manual detonation both matched frame and PCM
output. All 46 tests and the known crash replays passed. The main fragment
fell from 10,496 to 10,398 translated entries.

`src/race_driver_notice.c` replaces the wrong-way rule at `$916ef6`.
It uses the previous checkpoint heading, the original 200–520 heading
gap, and only watches active local views on eligible courses. It keeps
the 50-field warning delay, retries when the notice row is busy, and
retains the 25-field clearing interval. The warning writes the same
notice record as the existing SDL HUD and leaves other notices intact.

The oracle matched 3,228 steps, with nine shows and 25 hides, including
a timed sequence where the warning had to wait for the row to clear.
Road Circuit, Floating City and the Cup trophy replay matched frames,
state and PCM. All 46 tests and the three race-crash regressions passed.
The main translated fragment fell from 10,398 to 10,320 entries.

`src/race_extra_view.c` handles the optional extra camera and the
frame-end handoff to race progress. The follow view copies rank and lap
from the selected car and projects its rear point with the authored
pan, distance and yaw offsets. Trackside mode scans all camera points
on periodic refreshes and otherwise compares the current point and its
neighbors. It keeps the original distance ties and bearing lookup, and
preserves the low words of the fixed-camera coordinates. This replaces
the formerly untranslated trackside camera arm at `$9171a8`.

The original-code oracle matched 384 camera updates and 96 frame ends,
including both camera modes and the no-checkpoint return. All 46 tests,
the earlier crash replays and CU Land 2 Turbo Nutter pause and resume
passed. Road Circuit, Floating City and Cup replays matched video,
state and PCM. The five-lap Single Race saved and reloaded its lap record
and started Floating City 2. These ordinary race replays are not a live extra-camera
or multiplayer qualification. The main fragment fell to 10,283 entries.

## Throttle, braking and reverse

`src/race_throttle.c` replaces the six power paths in
`$9152a4–$915606`, including throttle and brake with either turn.
The original curves still come from the loaded car tables. The C rule
preserves the AI power reduction, boost increment, and the signed
brake-to-reverse deadline at field + 9. Surface resistance, collisions,
vehicle-mode motion and position updates remain separate.

The Road Circuit throttle, brake, reverse and reacceleration replay
matched 631 consecutive fields with the same visual, state and PCM
data. All 25 launch tests matched their earlier checkpoints. The
full five-lap Single Race, lap-record reload and second course also
passed.

## Surface grip and slip

`src/race_surface.c` owns the fixed-point material lookup, signed
forward/reverse drag and the change in travel direction at `$916704`.
It resolves the shortest angular path around the seam, applies the
loaded tyre and surface grip, and writes the original body-to-travel
slip measure consumed by sound and effects. The next phase at `$9168ea`
now uses `src/race_effects.c` to emit surface spray, tyre smoke and boost
wakes. It shares the existing wheel-trail allocator and both renderer
birth markers while preserving the material-specific speed, slip and
phase gates.

The Road Circuit steering and brake/reverse tapes matched all 1,211
compared raster fields, telemetry, indexed frames and both PCM windows
against `2963621`.

The surface spray lift matched original code in 480 controlled cases.
It admitted 132 particles and refused another 66 on full banks. Road
Circuit, Season and Floating City matched frames, effects and PCM with
live particles required. The Cup return, all three prior race-crash
replays and all 45 tests passed. The main translated fragment fell from
10,914 to 10,763 entries.

## Fixed-point movement

`src/race_motion.c` proposes the next position at `$916e5e` from the
original direction table, speed and damped residual motion. The
collision dispatch still decides which position is accepted. At
`$916ecc` C stores the accepted point and computes the rear reference
point from the current body direction.

Both Road Circuit input windows matched 1,211 consecutive fields and
their PCM windows against `90a78e3`. The full Floating City Single Race
finished and saved a record, then reloaded it and started the next course.

## Track material effects

`src/race_ground.c` implements material dispatch at `$916b24`, including
one-shot boost pads, the three ramp rules, surface motion hints and
scripted hazard stops. It preserves the original surface IDs and launch
parameters. Material 3 still enters the original pickup and slot logic
at `$916b36`.

The unit test covers every material dispatch code. The Road Circuit
comparison matched the pre-lift frames and PCM through 580 consecutive
fields, and the Floating City Single Race still finished, saved and
reloaded. The full Tortoise Cup matched its pre-lift controls, event
timeline, lap save and final trophy screen.

## Swept wall contact

`src/race_wall.c` replaces `$913b3a–$913c16`. It does the original
coarse bounding checks and integer segment intersection, with inclusive
endpoints and no hit for parallel or collinear lines. The C sweep at
`$913a62` selects the old cell first, adds the destination and both
edge-sharing cells on a diagonal, and respects the original cell and
wall-list terminators. The replay can count detected
blocking wall contacts with `XTR_TEST_WALL_TRACE=1`.

The steering sweep observed two blocking contacts in its 651-field
comparison window. Both builds produced the same composed frames,
indexed buffers, recorded state and PCM through that window.

The C response at `$913c26` advances signed checkpoint tags and handles
physical impacts. It halves the forward speed, calculates the impulse
along the wall's stored direction, and retries from the last position
without damping that impulse a second time. A repeated hit retains the
original stop/reset choices. The wall sweep exercised two rebounds
with 651 exactly matching fields and PCM. The five-lap Single Race
also matched its previous finish, saved record and second start.

## Car contact selection

`src/race_car_contact.c` replaces `$913cf6–$913d98`. It tests the
two half-grid radii, excludes exact tangent contact, and selects the
reaction from the original height, mode and vertical-motion fields.
The existing loop still enumerates the cars and runs the selected
response. A Road Circuit Cup-opening replay matched all 650 fields
and their recorded PCM. It dispatched 17 contacts in that window,
after a zero-contact prefix.

At `$914038`, `src/race_car_impulse.c` also handles the same-level
transfer: the residual push uses both cars' old speeds, while the
forward-speed transfer uses the original relative-heading cosine
table. Zero-speed handling and both contact counters and sound requests
are preserved. The 17 transfers in the Cup opening matched the
pre-lift frames, indexed output, recorded state and PCM exactly.

The mirrored airborne contacts at `$913d98`, `$913db4` and
`$913e94` now use C for the height interval, vertical bounce, shield
reflection and crash transition. The unit test exercises both directions
and the shield and crash cases. The Cup-opening frame/audio
comparison and five-lap Floating City finish also passed. The full Cup
input tape exercised three airborne crashes. It did not exercise the
bounce and shield reflection arms, which have unit tests.

The two airborne arena-credit tails at `$913e20` and `$913f36` share
the C scoring rule in `src/race_arena.c` with primary item impacts. Both
enforce protection, self-hit and repeat-hit rules and preserve match-point
audio and rollback if the finish is rejected. The first returns to its
caller, while the mirrored path continues at `$9141a4`. The arena oracle
matched 88 cases against the original tails, including eight wins, eight
match-point cues and eight rollbacks. The build retains 11,236 translated
entries in its main fragment, down from 11,242 before this lift.

The Road Circuit pickup and Floating City impact windows matched 632 and
224 consecutive fields, including PCM. The last 650 fields of the Tortoise
Cup trophy return also matched. These replays do not exercise live arena
scoring. All 44 tests and the three known race-crash replays passed.

The same-level entry at `$913fac` now uses C for the previous-position
overlap, the retry stop and the special-tag spin selection. The tight
overlap crash still enters the original object-allocation routine.

## Course object contact scan

`src/race_track_contact.c` scans the course props at `$9141ae`, or resumes
after the current prop at `$914228`. It tests the original planar radius
and height interval, skips decorative type 3 and steps past removed props
without using up the live count. The sprite-frame index selects an
eight-byte art record. Shallow top hits retain the two RNG draws and
heading kicks. The solid underside collision sets the original crash
state and sound before returning. Other hits still dispatch at `$914366`.

The original-code check matched 552 cases, including 240 dispatched hits,
120 top glances and 24 underside crashes. It checks the resume position,
registers, flags, car state and RNG. The Road Circuit pickup and Floating
City impact windows matched 632 and 224 fields, including PCM. The last
650 fields of the Tortoise Cup trophy return and all three crash regression
tapes also matched or passed. The main translated fragment fell from
11,236 to 11,106 entries.

The C response at `$914366` also replaces the original prop dispatch.
It credits cash pickups, transfers pushed and broken objects into the
transient pool, starts spins or wrecks, and retries solid collisions
with the rebound at `$91452c`. A second collision holds the last safe
position. The pushed-prop search treats zero and negative X as free,
unlike ordinary debris. All nine response paths matched original code
in 216 fixtures, including a full transient pool and shielded spin hits.

All 45 tests passed. A trace in the matched Floating City impact window
records one fade response absent from the prefix through field 11,792.
The paired Road pickup, Floating City impact and Tortoise Cup return
matched 5,057, 1,793 and 791 artifacts, with PCM. The three known race
crash regressions passed. The main fragment now has 10,958 entries.

## Race random streams

`src/race_random.c` replaces the gameplay draw at `$91cd50` and the
independent field-effect draw at `$91d1ce`. The number of feedback
steps depends on the range. A zero range returns the unscaled low word.
The streams retain separate seeds, and the effect draw still indexes
the loaded effect table. Nine fixed vectors, the 650-field Cup opening
and all 25 countdown and boost fixtures matched.

## Surface pickup and tile respawn

Surface effect 3 now uses `src/race_items.c` at `$916c24`. Cars with no
eligible driver, a held or active item, or a race-wide pickup block do not
take a tile. An available tile enters the original eight-byte restoration
journal, and the initial roll consumes one draw from the 39-byte deck.
When the journal reaches the course threshold, C restores its tiles before
recording the new pickup. The former full-journal call at `$916c74` no
longer needs a generated block.

The original-code oracle matched 334 cases, including 190 collections,
118 restoration calls and a full 256-tile journal. Road Circuit pickup,
Season boost, Floating City impact and Cup return matched 5,057, 3,609,
1,793 and 791 replay artifacts, including PCM. The Road HUD/activation
and Season boost gates, all three crash replays and all 45 tests passed.
The main translated fragment fell from 10,958 to 10,914 entries.

## Computer driver steering

`src/race_ai.c` replaces the route bearing at `$9137d6` and the forward,
reverse and timed recovery controls. It uses the original angular lookup
table and retains the half-turn tie, dead zones, steering caps and braking
thresholds. The 650-field Road Circuit comparison matched the pre-lift
frames, state logs and PCM exactly.

`src/race_ai_route.c` advances waypoints at `$9135f6`, tests the original
gate crossings, picks the lane target and handles off-route recovery and
item decisions. Its inline range-zero RNG uses the high seed word, as
distinct from the callable gameplay RNG. The Road Circuit comparison
exercised 24 advances over its 650-field window and matched the original
compiled path's frames and audio. Recovery and item arms have C tests.

`src/race_driver_input.c` replaces the rest of the per-field input routine
at `$913548`. It assigns local and linked input bytes, updates AI inputs
on alternate fields, and applies the temporary reversed-steering effect.
The controller table remains in the original order. Linked byte ordering
and the steering effect have unit coverage, not an end-to-end multiplayer
qualification.

## Race picture preparation

`src/race_view_pose.c` replaces the per-frame vehicle and camera snapshot
at `$91cfae`. It preserves half-grid coordinates, short-view height and
signed steering lean, and copies activity and field state into the draw
records. The 650-field Road Circuit replay matched the pre-lift index
buffers, composed frames, recorded state and PCM.

`src/race_backdrop.c` replaces the sky and panorama pass at `$90fe80`.
It clears the dirty sky band to index 32 and scrolls the loaded horizon
art directly into the chunky buffer in its original byte-lane order.
The Road Circuit replay exercised 345 tall, dense panorama draws and
matched all 1,951 frame, state and audio artifacts. The short-view and
alternate column layout have C tests.

`src/race_projection.c` replaces the ground-camera and perspective
setup at `$910042`. Each row uses the original depth and scale table,
word-sized tile coordinates and signed division. `src/race_raster.c`
then walks the tiles in C, splitting a row at the same fixed-point
tile boundaries. The layout table controls where each pair of
indexed pixels lands. There is no bitplane conversion.

Projection table generation at `$918ba0` also runs in C, both when the
Race starts and when the player adjusts the camera or horizon. It
preserves the integer depth/reciprocal pairs, cutoff, sentinel and dirty
rows in the three rotating buffers. Road Circuit driving and the CU
Land 2 pause and resume windows matched 5,195 artifacts, including
the projection tables, frames and PCM. Unit tests cover both height
branches, while those live replays use the standalone tall view.

The ground pass matched every artifact in 650-field replays on Road
Circuit and Space Port. The Road replay exercised 61,755 projected
rows and executed 23.6 million translated blocks, down from 220.4
million in the pre-renderer build. These are block counts for the same
playback, not wall-clock measurements. The four-race Tortoise Cup also
matched its previous race timeline, lap save and 43 visual artifacts.

`src/race_scene.c` prepares the sprite queue at `$911008`. It keeps
the separate car and object depth limits, placement and timed activation
of track objects, and the original stable back-to-front order. The
650-field Road Circuit comparison matched every artifact. The replay
queued 2,416 cars, 3,988 effects and 3,425 trackside objects.

`src/race_sprite.c` replaces the two transparent sprite loops at
`$9115f0` and `$9119d0` with one C routine. It draws column-major
car and object art straight into the chunky view. The fixed-point
sample phase keeps both the original vertical carry delay and the
mirrored right edge at width minus one fractional step. Road Circuit
matched all 1,951 replay artifacts through 6,241 draws, including
540 mirrored draws.

`src/race_sprite_view.c` handles perspective, clipping and scale at
`$91140a` and `$91180e`. Its car path preserves the steering activity's
scale bias and the original crop for partly submerged cars. Both
650-field replays and the complete four-race Tortoise Cup matched
the earlier renderer.

`src/race_sprite_art.c` selects the car and object graphics, including
orientation, car-camera overrides, finish animations and blink flags.
The scene pass at `$911008` now draws the sorted C queue without returning
to the old sprite dispatcher or writing a second queue for it.

The primary race viewport loop at `$90fd08` now calls the C backdrop,
ground and sprite passes in order without returning to generated rendering
code between them. Its camera and framebuffer dirty-band metadata still
feed the existing display callback. The one-player Road Circuit and
Space Port replays matched across 650 fields each. The full Tortoise Cup
matched its controls, race timeline, lap save and 43 graphics artifacts.
Floating City Single Race finished, reloaded its lap record, and started
the next course. Split and extra camera ordering are tested independently,
not qualified for display.

## Race progress and classification

`src/race_standings.c` replaces the classification routine at `$9179e4`.
It keeps the original eight-entry table, signed progress and distance
comparisons, stable ties, and the leading human position used to select
the computer-controlled cars' power shift. A 650-field replay across
the Road Circuit finish matched the prior build's frame, state and PCM
artifacts.

`src/race_checkpoints.c` replaces the full race-progress tick at
`$91758a`. It tests directed gates, advances or reverses checkpoints,
records laps, and sets the original finish states and progress keys.
First-place notices, last-lap audio, and lap-record cues still call
their existing presentation routines. The Road Circuit finish replay
matched through 766 forward crossings, seven backward crossings,
45 car laps and one human finish from boot. The complete Tortoise Cup
also matched the previous results, saves and 43 visual artifacts.
The alternate arena score update is reconstructed from the original
bytes, with unit coverage for the score key and no arena-play parity claim.

`src/race_results.c` owns the post-finish delay and the alternating
result notices at `$91d260`. It preserves the original 64-field page
cadence and the handoff to the in-race message services. The replay from
finishing to the results menu matched the previous video, state and PCM
through both notice pages. The complete Tortoise Cup and Floating City
Single Race, including record reload, also passed.

`src/cup_grid.c` replaces the FrontEnd routines that choose opponents
by cup and round, reverse the grid between Cup races, and order the
podium by signed points with stable ties. A 650-field replay through
the start of round two matched the previous build. The full Tortoise
Cup also matched through its next-round starts and final trophy.

`src/race_export.c` replaces the result handoff at `$91923e`. It writes
the saved race configuration, lap record, cumulative driver statistics
and finishing order back to FrontEnd. If computer drivers participated,
unfinished human drivers move to the back in their existing order.
The four-race Tortoise Cup matched the prior build's timeline, save and
43 visual artifacts. A 650-field replay through the trophy also matched
all 791 compared artifacts. The Road Circuit pause and quit routes passed
against the original observations, including one unfinished human driver
moved to the back and the start of a second race.

`src/cup_flow.c` and its FrontEnd adapter replace the standalone Cup
round loop at `$873a2a`, cursor setup, results scoring and medal
selection. The original scoring tables still supply the values and an
unfinished human driver still earns no points. A human in the first
three advances on a normal course. The preview, race, results, elimination
and award screens yield normally while C owns the transitions.
The four-race Tortoise Cup matched its previous timeline, lap save and all
43 visual checks. Road pause, resume and elimination and the five-lap Single
Race save/reload also passed. Later work below covers the separate
bonus introduction.

## Single Race and the shared launch flow

`src/course_menu.c` now handles the live picker and preview, including
wrapping, Help layouts, lap-record text, course-open retry and Cancel.
The SDL host provides art drawing and the existing course and catalogue
services. The original preview oracle tests the C callbacks directly,
including both input lanes and the failure/retry paths. The settled
layout panel matched all 25,600 pixels at each of 15 original samples.

`src/menu_flow.c` runs the live FrontEnd dispatcher, menu and driver
input handoffs, the mode-selection script, and the starting grid
dispatch. It replaces the C++ callback adapters for those paths. The
original-code checks exercise the C stack, registers and flags in
56 dispatcher passes and 280 competition continuations, plus
4,680 driver polls and 2,000 grid initializations. Two-, three- and
four-player local starts checked each viewport and car independently.

`src/single_opponents.c` replaces the course-name scan at `$885f62`.
Single Race uses the first matching Cup round's computer driver presets.
Unlisted courses and linked sessions use the original default table.
The C Single Race controller at `$873f54` advances from launch through
results back to course selection.

`src/menu_race.c` owns the shared launch and return sequence at
`$8740d6` and `$874194`. Registration failure leaves the menu intact.
Successful starts release the menu buffer before Race. Return releases
the course, resets the input and restores the menu buffer. The existing
course loader, weather routine, sound-bank loader and allocation adapters
still supply these services. The link-specific launch error route is not
qualified.

Paired 650-field windows matched through the Floating City finish and
the second Cup launch, including the race frame indices and audio. The
full Tortoise Cup matched all 43 graphics checks, its race timeline and
lap save. Floating City finished, reloaded its record and started the
next course. Road pause, resume and elimination passed. Countdown tests
covered Three Wheeler and Turbo Nutter starts in both modes and 2.0 Fuel
Injection in Cup.

## Season progression and garage

`src/season_flow.c` owns schedule setup, the round and leg counters, the
bonus eligibility checks and the per-course opponent presets. The standings
and garage draw directly into the chunky front end. Purchases preserve the
original prices, caps, signed balances and once-per-visit turbo limit.
Leaving the garage transfers the active driver's tuning to the next race.
The SDL driver yields while the original modal screens wait for input.

The original code oracle matched 48 progression transitions, 72 opponent
presets, 400 garage purchase cases, 14 garage exits, 90 input polls and the
standings and garage text. All 56 native tests passed. Both Season openings
passed, including Silltunna's Road Circuit 1 finish, garage and Tropical
Islands 1 launch. Paired checks matched 447 Season fields and 650 Tortoise
Cup fields, including frame indices and PCM. The main fragment went from
7,396 to 6,658 translated blocks. A complete Season and live bonus ending
have not been driven end to end.

The production transitions are now in `src/competition_flow.c`.
It starts Single Race and Death Match, returns to the picker after the
results, and runs the Cup and Season schedules, scoring and standings
handoffs without the C++ adapters copying those records. The C suite
walks all six Cup schedules and both Season schedules with fixture
results, reaching all 60 race slots, including bonus slots. This does
not substitute for driving every course. The live Tortoise Cup still
matches all four starts, its trace, and the trophy and menu return.

`src/menu_panels.c` now runs the results, lap-record initials, standings,
garage, award, Game Over and bonus panel transitions in C. The SDL host
provides art and glyph drawing and writes the lap-record file. Panel
continuations, input waits, the scoring handoff and the garage's selected
driver remain owned by the game code. The ending oracle now exercises this
live panel entry, including held Fire and return to the caller. The
full Single Race initials/save/reload route, both Season openings,
Tortoise Cup trophy and local Death Match scores and restart passed.

## Cup and Season ending screens

`src/finish_screen.c` owns the podium, qualification failure and bonus
screens and their distinct Fire latches. The SDL adapter draws the original
captions and indexed artwork without allocating old display buffers or
waiting on the Amiga beam. The bonus and qualification screens use their own
original palettes. In Cup, a bonus course with zero at `$8785f4` skips
straight to the next course or award. A nonzero setting checks eligibility
before opening the bonus intro.

All 57 tests passed. The original-code oracle matched 48 screen setups,
192 input polls and 54 Cup bonus decisions. The unmodified four-race
Tortoise Cup matched the previous native build over 650 fields and 1,161
artifacts, including graphics and PCM through the award and menu return.
Both Season openings still pass. With eligibility isolated in debugger
fixtures, the bonus and qualification failure screens each matched all
81,920 original pixels. Fire returned from the qualification screen to the
menu and advanced the bonus screen through its preview into a driveable
Road Circuit 1B. This does not qualify a naturally earned bonus or a
full Season.

## Course chunk decoder

`src/track_chunks.c` replaces the original XTRK dispatch at `$9fbe10`
and its chunk readers. It expands the track tiles, loads surface and
course tables, retains the original map padding and names, and reads
the named object and background files. The background reader transposes
the original 720×30 pixel buffer into the column order used by Race.
The C decoder writes the existing big-endian course descriptor through
the native arena so translated callers can still consume it.

The decoder test covers all 143 bundled track files. Road Circuit and
Floating City matched the previous build over 837 fields including
track descriptors, published frames and PCM. The four-race Tortoise Cup,
three Single Race picker launch cases and both Season openings passed.
The companion C routines release the descriptor buffers, resolve the
placed-object prototype and shape references, and build the collision wall
grid. The wall index preserves the original ordered 16 slots per cell
and exclusive endpoint. The tile loader now uses the bundled chunky
`.Chk` banks directly and relocates the map, its margins and default tile
through the original two ranges of tile IDs.

All 143 bundled tracks decode, index, load tiles and release in the C
tests. Road Circuit and Floating City matched the translated reference
for the wall grid, object/prototype buffers, relocated tiles, video and
PCM. Both Season openings and the CU Land 2 pause sweep still pass.

C now owns the course-file lifecycle and the 30-slot effects bank as
well. The first slot supplies the original silence word. The C loader
uses the recorded per-slot flags, original sample bytes and word-length
rounding. Two paired replays matched the relocated sound bank, course
data, frame pixels and PCM. The original Road Circuit audio witness
independently verifies all 29 samples, the engine loop and the four
countdown waves. Translated callers still use the original placement
of the shared course descriptor and the allocation footprint.

## Race startup

`src/asset_files.c` now provides the file reads used by the game
services and settings writes. It resolves ASCII case-insensitive
asset members, selects the staged packed bytes when requested, and
uses a size-matched saved record before falling back to the bundled
defaults. The Windows and POSIX paths share the same C rules. Single
Race still saves and reloads the lap record through a fresh launch.

`src/front_assets.c` now handles the original track and sound list
requests and the FrontEnd's file size and read calls. It preserves the
slave's course filters, case-sensitive presentation order, name slots,
and fixed settings destinations. The host supplies checked writes to
native storage. The live picker traversed all 104 ordinary tracks in
both directions, and all four Setup autosave combinations passed.

`src/course_service.c` now drives the authored course library's open,
sound, tile relocation and close entry points. C builds the asset names,
owns descriptor lifetime and errors, and keeps the original forward,
reverse, and sample pool requests. File reads and the allocator adapter
remain host services. The resource test exercises open, tile relocation
and close on all 143 bundled tracks, including a sound bank for each,
and checks cleanup on absent files and allocation failure.

`src/front_heap.c` now owns the FrontEnd and Race allocation service,
including the Low and Fast pools, the reverse file allocation, the
original complete-long clearing and the allocator's return flags.
It keeps the Race Fast image reserved between runs while releasing
the Low image at exit. The pool oracle checks 35,000 allocation
operations plus live-service flags and return values. The complete
Tortoise Cup and original Road DNF and restart still pass.

`src/race_setup.c` calculates opening field and power thresholds,
grid spacing, each car's initial camera pose and its first AI route
target. `src/race_startup.c` applies those rules to the loaded course,
sets the initial race flags and clock, splits the palette banks, and
seeds the car records in the original grid order. A regular grid
alternates cars across the track. Arena starts keep their individual
authored coordinates and yaw.

The first Road Circuit and Space Port publications match the original
Amiga frame indices. Paired native replay checks also match the setup
buffers, frames, telemetry and PCM across all three engine classes,
including Turbo Nutter in both Cup and Single Race. Arena and
short-field arithmetic have C coverage where exercised by the unit
tests, not a full original arena replay.

The FrontEnd settings import at `$918c9a` also uses C. It brings in
the original driver tuning, selects the race rules, initializes the
two RNG streams and copies the previous lap records. The control map
uses the original four byte lanes, raw key masks and joystick diagonals.
The packed maps and lap records are part of the bytewise startup
comparison, along with the car and course state.

The final roster setup now applies car roles and tuning, marks the
local view slots, initializes the course pickups and assigns dust
buffers in C. Road Circuit and Season pickup activation and expiry
still pass, along with original first frames, both Season starts and
the CU Land 2 pause sweep.

The live C entry points now perform settings import, course binding,
grid placement and roster initialization without C++ copying the
records. Five paired 270-field startup windows matched setup records,
indexed frames, telemetry and PCM in Cup, Single Race (Turbo Nutter),
Season, two-player Death Match and four-player split-screen.
The Road and Space Port first frames still match the Amiga captures.

`src/race_session.c` owns the ordered startup and exit of the live
race. It initializes the artwork and HUD, starts sound through the
host, exports the results, and releases the draw banks before returning
to the menu. The production scene no longer chains those steps through
the C++ entry dispatcher. The host still supplies allocation, the
Fast-pool query, audio transport and optional result tracing.

`src/race_export.c` copies the return snapshot and updates driver records
and grid order, including the original unfinished-human ordering and
solo rank-zero write. The original Road DNF and restart comparison
passed. The retained complete Tortoise Cup matched all 23 artifacts,
including all four starts and heap exits, the trophy, and menu return.

The framebuffer workset now uses a C allocation and clear plan. It
preserves the original bank order, both pool choices and the
per-buffer metadata prefix. The host clears the byte buffers directly.
The shared Race heap registry now runs in C for this adapter and the
remaining translated callers. It keeps the two original address pools,
the first-free slot order, each allocation's trailing marker and the
address checksum. In the four-race Cup replay, every start matched the
previous build and all four exits cleared the registry and checksum.

Race start and pause resume now select and size their viewports in C.
The original profiles still determine camera height, horizon, scale,
status placement and frame cap. The short allocation profile retains
its original fallback for oversized doubled views. The old geometry
words are kept only for the raster setup that still reads them.

Raster setup now binds profile resources, computes the per-view buffer
strides, resets the car draw state and swaps draw banks in C. The SDL
palette still comes directly from the course. The workspace builder at
`$91a91a` and gradient fill at `$91aa58` now produce the retained
records from C. They do not drive Amiga display hardware.

The viewport refresh at `$91ae64` now runs the native setup, clears
draw banks, restores notices, and redraws any live countdown signal.
This fixes the missing `$91aed4` branch when unpausing on red 2.
The new regression matches all 1,658 original red-2 atlas pixels
after resume and verifies that the car drives after green.

The original-code oracle matched 84 workspace layouts and 144
gradient layouts, including both formats, multiple view records and
absent ground gradients. All 51 tests passed. Both original opening
frames still match all 81,920 indices. The Turbo Nutter pause/resume,
full Cup and Season paired checks matched their viewport witnesses,
sampled frames and PCM. The main fragment fell from 9,571 to 9,245
translated entries.

The native Race entry now prepares the course, claims display state,
and reserves the initial workspace in C. On return, C retires the
sound state, releases the workspace and drains the Race heap. It keeps
the original continuation for the still-translated field loop.
If the course tiles cannot be loaded, the SDL port returns to the
original menu error without waiting for a race frame.

The scene wrapper now hands control to the field loop from C and
handles normal finish and quit. Results are exported before the draw
banks are released in their original order and the course is detached.

The foreground frame dispatcher now consumes the ready flag, applies
pause actions, draws the indexed field and hands it to SDL from C.
The original three-buffer rotation and the post-publication finish
check are retained.

SDL now drives the simulation field schedule in C. Frame-cap and
control polling counters, notice timing and the original order of
countdown, car updates, results, sound and clock work are retained.
Pause still advances sound and redraws without advancing the race
clock. Individual game rules and the legacy link exchange still
include translated routines.

Course palettes now animate in C directly in the SDL RGB palette.
Both authored range formats retain their original countdown,
rotation order and repeated-entry overwrite behavior. The initial
nibble tables are still built for the legacy display-list consumers,
but the live palette updates do not use them.

Trackside prototypes now update their horizontal oscillation and
vertical cycles in C. The original sprite frame delays and indices
advance in the same order. C now advances the transient sprite
controllers for debris and animated scenery. Wheel and surface
particles and the two shared pickup sprite clocks also advance in C.
Projectile scheduling, expiry, straight, guided and ballistic movement
and timed car effect cleanup now use C. The original-code tests exercise
the guided and ballistic paths separately from the supported live pickups.

## Cold race defaults and display strips

`src/race_setup.c` replaces the cold defaults at `$91af10` and the
authored driver art and effect-bank setup at `$91ad0a`. It seeds each
driver from the original tuning table, copies the viewport presets,
and keeps the original available-memory threshold for the wide profile.
The adapter retains the existing workspace service calls in order.

`src/race_hud.c` now formats and copies the best-lap strip at `$917fde`,
including the arena placeholders. The retained strip is written from
authored glyph bytes. The pause overlay fills its text cells in
`src/race_pause.c` and draws straight to the SDL framebuffer. The old
pause sprite compositor and the superseded message sprite code are
excluded from the game fragment.

The original-code oracle matched the whole strip, registers and flags in
36 best-lap cases. Six cold-start fixtures matched defaults, art pointers,
service ordering and both memory profiles. All 55 tests passed. Road
Circuit and Kiwi first publications matched all 81,920 original indices
each. The Turbo Nutter pause traversal matched 2,686 consecutive fields,
with projection, live state and PCM, and the Tortoise Cup matched 1,161
artifacts. The countdown resume, both Season routes and three known
race recovery regressions also passed. The main fragment fell from
7,891 to 7,396 translated entries.

## Race results and lap-record entry

`src/post_race.c` draws the original race ranks, Season points and
payouts, and Arena hit matrix. The SDL frontend draws the sponsor and
lap-record panels directly from staged indexed art. C keeps the original
release-then-press confirmation and routes Season from race ranks to
standings, or straight to standings on the final round. It also selects
the new record holder in human-driver order and edits the three initials.
The existing host save service writes the original lap-time table.

The original-code tests matched 24 results layouts, 24 record decisions
and 324 initials fields. The Single Race, Season and Tortoise Cup return
windows matched the pre-lift build for 1,572 frames, including matching
PCM and sampled race state. The Road DNF and restart also passed the
retained original gameplay and image comparisons. The main fragment
fell from 2,041 to 1,613 translated entries.

## Opening roster and race grid

`xtr_seed_starting_grid` in `src/menu_driver.c` builds all eight driver
records after driver selection. It copies tuning by character, applies
the Season and engine-override defaults, and places the selected computer
drivers ahead of the local and linked player groups. The adapter retains
the original mode dispatch call and return.

The original-code oracle matched all roster, tuning and grid bytes and
the mode-entry registers and flags in 2,000 fixtures. Road Circuit and
Kiwi Space Port first publications each matched 81,920 original indices.
Single Race, Silltunna Season and Tortoise Cup opening replays matched
1,903 fields and 14,024 artifacts, including race setup, indices, state
and PCM. All 63 tests passed. The main fragment fell from 1,613 to 1,271
translated entries. Linked-player layout is fixture coverage, not
end-to-end multiplayer verification.

## Local controller and split-screen handoff

The player-count menu actions now run in C. The frontend samples all four
player lanes with the original action priority, and the Single Race
menu limits computer opponents to the remaining grid slots. The SDL
menu shortcuts remain available in solo play after changing driving
bindings. In split-screen, each player receives their own controls
and indexed viewport. The C raster reader applies the original byte-lane
order and copies only the valid rows of each view. SDL draws per-driver
status over the published views without invoking Amiga display code.

The original-code oracle matched 4,096 input samples and 72 player-count
actions. Solo Single Race, Season and Tortoise Cup matched 1,558 replay
fields with no image, PCM or sampled-state differences. The saved
controller remap still matches the original file and drives independently
of the menu shortcuts. The two-, three-, and four-player SDL replays
confirmed every driver, published distinct views and accelerated each
car independently. Original split-screen pixel comparison and full
Arena and serial link-up verification are still outstanding. The main
fragment is down to 1,228 blocks.

## Local Death Match

C opens the original Death Match options, adjusts and formats the kill
limit, initializes the arena picker, and advances from the score screen
into another match. The Race status artwork setup now handles any grid
size from one to eight in C. It rearranges the retained authored bytes
without converting them for the SDL renderer. The SDL arena score uses
the authored glyph layout and actual per-driver hit counters.

The original-code tests matched 40 kill-limit adjustments, seven
captions, both Single Race and Arena picker continuations, and 64
status-art layouts. A two-player standalone run drove both cars, quit
to scores, released the first Race heap, and launched a second
five-kill match. The original capture witnesses the same options,
driver selection, arena picker and live race. The white score glyph
masks match both original viewports at the sampled field. The original
capture does not establish the exact timing of the SDL quit/restart,
nor does this route qualify a match won by scoring five kills.

All 63 tests passed. Solo Cup, Season and Single Race matched 1,558
consecutive replay fields with matching PCM and sampled race state.
The main fragment is down to 1,170 translated entries.

## Menu artwork and Race display handoff

The C menu overlay draws the authored font styles and five button
slots directly into the SDL image. It retains the original glyph
mapping, transparent pixels, and mutually exclusive button highlight.
The original menu glyph writer and blitter setup are no longer linked.

The Race art initializer now releases and reacquires its display
marker through a native handoff. It preserves the signed ownership
test and clears pending keys only when taking ownership from zero.
The Amiga beam waits, DMA changes, and exception-vector save,
replacement and restore are not needed by SDL and are no longer
included as translated blocks.

The startup oracle matched the art aliases, final ABI, keyboard state,
and ownership transitions against the original instruction paths
with only the existing hardware bypasses. Road Circuit 1 and Kiwi
Space Port 1 again matched all 81,920 original indices on the first
published race frame. The title, menu, Single Race, Season and Tortoise
windows matched 2,808 SDL replay fields, including PCM, with no
differences. Two-, three-, and four-player Single Race starts and the
two-player Death Match restart passed. The fragment fell from 1,170
to 722 translated entries.

## Driver art and screen lifetime

The driver picker and Season garage now compose the portraits, names,
cars, confirmation patterns and player markers in C from the bundled
indexed art. Entering and leaving driver selection no longer allocates
or frees copies of the seven original graphics files. The native
roster setup does not build the unused sprite and blitter pointer
tables.

All 65 tests passed. Driver selection and preview, the Tortoise Cup
start, and Silltunna results through the garage and next preview
matched 1,733 SDL replay fields, including PCM. The original driver
capture passed the marker and driver-region checks, and all three
sampled Road Circuit previews matched every original pixel. Road
Circuit 1 and Kiwi Space Port 1 still match the first published race
frame. A standalone replay with all 14 copies of the raw and packed
driver graphics omitted matched the ordinary build's six sampled
selection and preview frames. There are 552 translated entries left.

## Competition menus and phase dispatch

C now selects the Cup, Season and Single Race options, applies the
original three engine choices, and runs the menu sequence that opens
driver selection, course browsing and the preview. It keeps the
original negative-step roster handoff and the flag that reopens a
picker after results. The old beam waits and copper selection writes
are no longer linked on these paths. Existing serial-link calls are
still separate and have not been verified end to end.

The Single Race computer-opponent control and Exit no longer crash on
missing blocks at $86efb0 and $86eff0. The cold regression starts a
six-car race with five computer opponents after two Left presses. Its
separate Exit route returns to the mode menu without starting a race.

All 65 tests passed. The original-code oracle matched 120 choices,
225 opponent adjustments and 280 phase continuations. The driver,
Cup, Single Race, Season and Turbo Nutter windows matched 2,628 SDL
replay fields including PCM. Both original opening race fields match,
and the Single Race retry, both Season launch routes, and the local
Death Match restart passed. The main fragment is down to 400
translated entries.

## Menu theme lifetime

The title and menus now request, restart and release Mod.Theme in C
without the original FrontEnd file, allocation or decrunch wrappers.
SDL keeps one host copy of the bundled module. A repeated request
does not rewind a playing theme. Entering the main menu and saving
Setup still restart it. Entering a competition stops it and drops
logical residency, so returning to the title can start it again.

All 65 tests passed. Seven paired windows matched 4,158 fields,
including music PCM and tracker state, SFX PCM, rendering and
sampled race state. The retained Amiga witnesses matched 270 theme
ticks with 1,056 exact pitch/volume values and 71 Death-Lock rows
with 284 exact values. The Setup save/reload verifier matched 11,016
save bytes and passed all four autosave combinations. The main
fragment fell from 400 to 314 translated entries.

## Opening camera and SDL race input

C prepares the dormant follow camera before the roster setup. At
one to three local players it seeds the original car-zero source,
copies the initial drawing state and runs the native follow update.
At four it clears the enable word and leaves the other slots alone.
The roster still gets the same camera register state for its initial
computer-driver lookup. This change does not add a camera toggle.

C now publishes the Escape code and six held-key slots from the SDL
field sample. The original keyboard IRQ and raster interrupt wrappers
are no longer linked. The HUD's existing five-digit writer also
replaces its remaining redundant translated helper.

All 65 tests passed, including comparisons against 128 original
camera initializations and 258 five-digit strings. The Cup, four-way
split-screen, Turbo Nutter pause and Season windows matched 2,373
fields with no pixel, PCM or sampled-state differences. Road Circuit 1
and Kiwi Space Port 1 again matched all 81,920 original indices on
the first published race frame. There are now 191 translated entries.

## No translated calls in the exercised race routes

The car collision peer cursor, item-contact return, course session
registration, competition catalogue entry points and raw-key menu
sequences now use native code. The original raw-key sequences retain
their data and effect flags, without the Amiga color-register flash.

With XTR_TEST_TRANSLATED_BLOCKS=1, replay writes a sorted address
and visit count file named translated-blocks.txt. The previous build
visited 45 distinct translated addresses across nine cold routes.
The new build executed none in those same routes, including all
13,222 published frames of the four-race Tortoise Cup. The Death
Match drive, quit and restart also executed none.

All 65 tests passed, including 108 raw-key edges compared against the
original decoder. The Cup, Single Race, Season and pause windows
matched 2,208 consecutive replay fields including PCM and live state.
Road Circuit 1 and Kiwi Space Port 1 still match the original opening
indices. The production executable links 143 residual blocks. Zero
calls in these routes does not prove that the remaining branches can
all be removed or that the build is independent of the recompiler.

## SDL build without a translated fragment

A damaged Road Circuit track reached seven remaining blocks when the preview
retried the failed open. The C preview retains both opens and the original
cancel flag. The three open outcomes match the original code, and the
corrupt course still shows the error and returns to the menu after Fire.
Missing Race tiles also return cleanly through their separate error path.

The SDL field is settled before the game resumes after publication. It
no longer enters the Amiga display busy-wait before returning a finished
race. The remaining original media, graphics and serial fragments are
not linked. There is no fallback to compiled or interpreted instructions
in the SDL dispatcher. Normal builds do not run the recompiler. The
test build translates selected routines only for standalone comparison
executables.

All 65 tests passed. The four-race Tortoise Cup published 13,222
race frames and returned to the same title screen. The Cup, Single Race,
Season and Turbo Nutter pause replays matched 2,208 consecutive fields,
including audio and sampled state. The two-player Death Match starts,
driving and scores also passed.

## Standalone build without the framework runtime

The live data now resides in three explicitly bounded C storage regions.
The original offsets still address big-endian records and the SDL sound
mailbox, but no CPU, MMIO, interrupt state or bus dispatcher is needed.
The callback frame carries arguments, return addresses and only the
condition bits used by the lifted code. A shared C header computes
fixed-width results and flags for those callbacks. The original-code
tests bind the same callback implementations to the reference runtime
without linking it into the game.

The storage oracle checks aligned and packed fields, the three region
seams, callback returns, and invalid spans. The arithmetic oracle
matches more than 112,000 cases against the reference helpers.
Normal CMake builds do not add the framework subdirectory or fetch a
compiler, even with no framework checkout in the workspace.

All 66 tests passed. Five paired replays matched 2,608 consecutive
fields, including graphics, PCM, tracker and sampled state. The
four-race Tortoise Cup, four independent local inputs, Death Match,
both course failure paths, and Setup save/reload passed. Road Circuit
1 and Kiwi Space Port 1 still match all original opening indices.

The C++ bridge and the original packed data layouts are still present.
Removing the framework runtime does not verify all courses, competition
endings or the unsupported Amiga serial link-up.

## C program-data loader and asset arenas

C parses the two bundled program-data images, checks the section links
and Race pool placement, and preflights every destination before staging
bytes. The tests stage all 17 FrontEnd and eight Race sections byte for
byte, reject malformed images, and verify that a bad destination leaves
earlier sections untouched.

The low and fast asset pools now use ordered C ranges. First-fit and
reverse allocation keep the same offsets, rounded lengths and clear
behavior. Release coalesces adjoining spans and reports the nearest free
span for the legacy callback outputs. A separate occupancy model checks
35,000 operations, including invalid claims and releases.

All 68 tests passed. Four paired replays matched 2,208 fields including
PCM, tracker state and Race allocation records. The full Tortoise Cup
returned to title and both course-error paths returned to the menu.
Road Circuit 1 and Kiwi Space Port 1 matched their original opening
fields.

## C race audio

The race sound scheduler, sample commit and stereo mixer now run in C.
The port retains the four voice slots, the original left/right mapping,
one-word silence loops, signed sample conversion and fixed-point sample
steps. The C++ side handles lifetime and reported errors.

The PCM test exercises loop and one-shot playback, buffer reuse,
pan, paused phase and samples spanning a storage boundary. The
retained Road Circuit witness matches the original 29 loaded samples,
four countdown waves and idle engine loop. The Death-Lock witness
also matches 71 tracker rows and 284 state values and verifies fields
with music and effects playing together.

All 69 tests passed. The countdown, Turbo Nutter pause, Death-Lock and
Death Match replays matched 2,571 fields including both PCM streams.
The Road return verifier also exercised pauses and resumed driving,
elimination and starting a second race.

## Race field presentation in C

The standalone presenter now copies published byte lanes and draws the
solo and split-screen RGB frames in C. The live palette and horizon
ramps still supply the background. Countdown lights, timers, ranks,
lap graphics, held items, arena scores and pause text keep their
layer order. The C++ display class loads art and passes its buffers to C.

The presenter test checks dirty rows, extra-camera overlay suppression,
clipped lights, active-item flashing, arena scores, pause highlighting,
and rejection of an invalid viewport. All 70 tests passed, and four
paired replays matched 2,590 fields including a four-player race and
Death Match. Both original opening Race publications and the live
power-up checks still pass.

## Menu presentation in C

The C scene compositor selects the backdrop and palette, paints the
driver and preview panels, results, Game Over, lap record, cup award,
garage and bonus art, and finishes with buttons and text. A course map
keeps its preview palette even when placed over the picker, and the
original foreground text stays above it. The C++ art class still owns
file lookup, lazy loading and state transitions.

All 71 tests passed. Setup, driver selection, track layouts, Season
garage and Cup-award replays matched 2,297 fields. The retained
original title and menu navigation and driver checks passed their
qualified regions. The Cup and picker layouts matched all 25,600
panel pixels per checked field.

## Native C race field loop

`src/race_loop.c` now owns the live simulation and foreground field
schedule. Input edges, the frame cap, buffer publication, countdown,
playing and paused stages, and the race-to-menu return are decided in
C. The remaining C++ callbacks supply checked data access and individual
game stages. They share the existing call and continuation layout, now
declared as a C-compatible frame.

All 72 tests passed. Five paired replays matched 3,037 fields, including
pre-green pause/resume, Turbo Nutter pause, four-player split-screen,
Season and Death Match. The original Road Circuit and Kiwi Space Port
opening indices still match. A full Tortoise Cup produced 13,222 race
frames and the same trophy and title images.

## Checkpoints and results in C

`src/race_progress.c` owns checkpoint traversal in both directions,
lap timing, the final-lap cue, personal and race records, finish
notifications, standings updates and the timed results pages. The
C++ bridge still invokes the existing sound and notice callbacks with
their original arguments. The solo standings shortcut and arena
scoreboard lock-out remain separate from ordinary road progression.

All 73 tests passed. Four replay windows matched 2,222 fields and
the same standings, lap and results counters. The complete Tortoise
Cup matched 4,187 forward gates, 23 backward gates, 184 laps and
four human finishes, with the same trophy image and an empty race
heap after each round. The five-lap Single Race saved and reloaded
its record before starting Floating City 2. Silltunna advanced to
its second race, Maniac drove past the countdown, and the two-driver
Death Match returned to scores and restarted.
