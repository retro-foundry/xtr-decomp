# Ultimate XTreme Racing

**[Play XTR in your browser](https://retro-foundry.github.io/xtr/)**

A standalone C port of the Amiga game for SDL3 desktop and WebAssembly.
Both builds bundle the tracks, artwork, music and sound effects. There is
no ADF or LHA to upload and no Kickstart ROM or emulator to install.

The port keeps the original 50 Hz game clock. Widescreen racing shows
more of the track, and the renderer interpolates camera and car motion
at the display's refresh rate without changing gameplay speed.

## Play and configure controls

Choose **Play XTR** to start the browser game. The top-right toolbar has
volume, fullscreen options, on-screen touch controls and multiplayer.

On keyboard, use the arrow keys to drive and Space to use a power-up.
Space or Enter confirms menu choices. Esc or a mapped gamepad's
Select/Back button opens the in-race pause menu. The browser
supports standard gamepads and basic USB pads with two axes and four
buttons. With the game tab active, press a button to activate the pad.

The default **1 BUTTON** profile maps all four face buttons to Fire.
To bind them separately along with the two shoulder buttons, select
**GAMEPAD 4+2** under **Type** in **Change Controls**, then choose
**Redefine Controls**. Pressing an extra face button or a shoulder during
redefinition can also enable this profile. Joysticks 3 and 4 keep one
shared face binding, but their shoulders can be bound separately.
Esc cancels redefinition and restores the previous bindings.

For online play, open **Multiplayer** in the toolbar and share an invite.
Select **2 Players** in XTR and start a race. The host runs both
split-screen views and the guest controls Player 2 over WebRTC. The
guest does not download the game bundle. Keep the host tab visible.

The browser automatically saves setup changes, completed control remaps,
and new lap records when you confirm your initials. Saves stay in IndexedDB
on the current site and survive reloading the page. Desktop saves are separate, under
`%APPDATA%\Retro Foundry\XTR` on Windows.

## Browser build

Menus use [ZXSC-style supersampling](https://binaryfoundry.github.io/Retro-Supersampling/)
at fractional sizes and retain exact pixel copies at integer zoom.
The race view keeps its existing scaling.

Activate the Emscripten SDK (tested with 5.0.0) and build the static site
with CMake and Ninja.

```console
emcmake cmake -S . -B build/web -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/web --target xtr_web
python -m http.server 8000 --bind 127.0.0.1 --directory build/web/site
```

Open [localhost:8000](http://localhost:8000) to try the solo build.
For deployment, publish the contents of `build/web/site/`. The game data
bundle `xtr-game.data` is about 47 MiB before HTTP compression. Use a
build directory outside the checkout if the local build cache is close
to its size limit.

The default Tiny Signal relay accepts the Retro Foundry site origin, not
localhost. For a different host, set
`-DXTR_WEB_SIGNALING=https://your-signal-host.example` at configure time
and allow your site's origin on that service. Direct WebRTC needs HTTPS
or localhost and can fail on networks that require a TURN relay.

## Desktop build

For classic AmigaOS, see [the Amiga RTG build](README-AMIGA.md) for native
high-resolution races, setup and cross-build instructions.

Use Python 3.11 or newer, CMake 3.20 or newer, Ninja, a C11 compiler,
and an installed SDL3 development package (3.2 or newer) for the build script.
On Windows, the script can use MinGW with the matching SDL3 SDK. For example:

```powershell
git config --local core.hooksPath .githooks
python scripts/build_native.py --cc gcc --sdl3-dir C:/SDL3/lib/cmake/SDL3
build/native/xtr_frontend.exe
```

To use Visual Studio 2022, install its Desktop development with C++
workload for the MSVC C compiler and use the VC version of the SDL3 SDK.
Generate the solution from the native checkout:

```powershell
cmake -S . -B build/VisualStudio -G "Visual Studio 17 2022" -A x64 -DSDL3_DIR=C:/SDL3/cmake
```

Open `build/VisualStudio/xtr_native.sln`, choose Release x64, and press F5.
The startup project runs the C game with the bundled data in this checkout.

On Linux with SDL3 installed in the standard location, run
`python3 scripts/build_native.py` followed by `build/native/xtr_frontend`.
On Windows with the shared SDK, the build stages `SDL3.dll` beside the
executable and bundled data.

### Display options

Races follow the window's shape by default. Maximize the window or press
**F11** to toggle borderless fullscreen. Wider views show more of the track. Larger
viewports also draw it at the actual output resolution using the same
renderer and original artwork. The HUD, countdown and pause panel use
power-of-two sizes. Menus and results fit to the window edges without
stretching. They use exact pixel copies at integer zoom and ZXSC-style
supersampling at fractional zoom.
Use `--aspect original` for the 320×256 raster, or pin a ratio
with `--aspect 32:9` or `--aspect 6016:1080`.
The canvas limits are 16,384 columns, 4,320 rows and 7,680×4,320 pixels
total, subject to the SDL renderer's texture limit.

The enhanced race view draws the full depth of the course ahead of each
camera. The `--draw-distance extended` setting restores the previous doubled
range, and `--draw-distance original` restores the Amiga range. The original
5:4 mode always keeps its original draw distance.

The enhanced race view follows the active monitor's refresh rate, including
when moved to another display. If SDL does not report a refresh rate, it
uses 60 Hz. Use `--render-hz 0` for uncapped presentation, or for example
`--render-hz 144` to set an explicit rate. The original 50 Hz game clock
still drives controls, opponents, collisions, timers and sound. The renderer
blends camera and car poses between completed game ticks, so the view trails
the simulation by one 20 ms tick. Rendering reuses its textures and
64-byte-aligned frame buffers between frames. Use `--refresh original` to
compare with the original cap without giving up widescreen or higher resolution.
`--aspect original` already preserves the original presentation cadence.
The inherited FPS line in Pause counts original frame publications, even
when the enhanced view draws more often.

### Course and camera controls

Help or Insert displays the course layout in the track picker or preview.
Escape, Back/Select, or the right face button (B on Xbox pads) backs out of
either course screen. From the title screen, press Fire to return to the main
menu. In the pause menu, Up and Down select an option, Left and Right change its
value or turn pages at the top, and
Space or Enter confirms. F3 switches among the off, fixed and tracking
camera modes. F1 and F2 select the car to follow. The pause menu also
lets you rotate or zoom the fixed camera. A second camera needs a free
viewport, and tracking needs authored trackside points. The SDL window
uses nearest-neighbour sampling for menu art and held frames.
Drive over a question-mark square
and let the icon at the upper left settle before using the pickup. Season
coins are cash, not power-ups.

## Development and testing

This is the playable source submodule for the
[Amiga decompilation framework](https://github.com/retro-foundry/amiga-decomp).
The standalone builds do not generate or link translated 68000 code or
use a CPU interpreter or Amiga chipset. Gameplay and its host runtime
are C and retain the original data layouts. C++ is only used for the
optional replay tools and original-code comparison tests.

Pass `--test` to run the C unit tests and the original-code comparison
tests. Only the comparison tests require the recompiler. Pass `--with-replay`
to include the replay and controller probes without building the tests.
Both options need a C++20 compiler and leave live play on the same C runtime.

Game sources live in `src/`, browser code in `web/`, and bundled data
in `data/`. Optional replay code is in `tools/replay/`, with shared test
helpers in `tools/support/`. The normal builds do not use either tools
directory.

If the game catches a fatal error, it saves the latest diagnostic as
`last-crash.txt` in its save directory. On Windows this is
`%APPDATA%\Retro Foundry\XTR`. The report includes the course, engine,
game code location and car states, and is never sent automatically.

A normal build uses this checkout and the SDL3 SDK. It does not fetch a
toolchain branch or use the parent framework. For `--test`, a submodule
checkout uses the live framework to compare against original routines.
A standalone checkout fetches the pinned `baseline-toolchain` branch
for those tests only. Pass `--framework-dir` to use a local framework
checkout for the comparison tests instead.

The [XTR research notes](https://github.com/retro-foundry/amiga-decomp/tree/main/projects/xtr/analysis)
record the decompilation and original-game comparisons.
`recomp/frontend.toml` and `recomp/lifts.toml` retain the baseline
instruction boundaries and the sites owned by native routines. The
comparison tests check the code-bank receipts before translating the
selected original routines into ignored `build/` storage for the oracles.
`recomp/assets.json` records the supplied archive and bundled data hashes.
The bundle excludes emulator captures, saves, the source LHA and ROMs.
`python scripts/stage_course_layouts.py --check` verifies the layout
indices against the bundled originals and their receipts.

For deterministic CLI replays, set `XTR_TEST_FRAME_DIGESTS=1` to write
`frame-digests.txt` instead of the PPM and indexed road images. Each line
contains the field number and the hexadecimal FNV-1a 64 digest of the
composed RGB bytes, followed by the indexed road digest when a race frame
is available. Timing, telemetry and other requested captures are unchanged.
For presentation tests, set `XTR_TEST_SMOOTH_MOTION=1` with a physical race
canvas. It draws at exact simulated 60 Hz (or `XTR_TEST_MOTION_HZ`) and records
selected frame digests in `motion-digests.txt`. The replay reports indexed
draw and RGB composition times separately. `XTR_TEST_STORAGE_DIGESTS=1` records
game memory at the selected fields and verifies that composition leaves it unchanged.

The browser smoke test uses Chromium, Python Playwright and websockets 15+.
It serves compressed assets and runs a local signaling endpoint to check
loading progress, gamepad remapping, save persistence and WebRTC play.

```console
python scripts/verify_web.py build/web/site
```

## Current playable scope

Single Race has 139 courses, including custom and bonus tracks such as
Step On. Death Match arenas remain in the Death Match picker.

**Skyline 1** appears in Single Race.
The lap leads from Departure Deck across the exposed Crosswind Bridge,
through the Switchyard hairpin and out onto Freight Run. Its jump rejoins
the main line before Beacon Return. Help or Insert shows the full route.
Run `python scripts/author_skyline_1.py --check` to verify the
course, scenery, textures, and layout against the authored source.

The 22 from the supplemental collection include
Christmas Demo 2, Hell Below 3, Mega Finish, Road Circuit S, three Pauwal/Pawall
tracks and 15 Skull Army tracks. The original Cup and Season schedules are
unchanged.

The baseline covers the one-player Three Wheeler Tortoise Cup through its
trophy and menu return, plus lap-record saves. Its 104 Single Race courses
passed launch, early driving, and return to the picker on each engine.
The Single Race picker wraps in both directions, and the original launch
boost, race sound effects, and the original title, menu and race music are present.
Choose a race soundtrack under Set-up Options → Module. All six Cup
schedules reached the award screen with Fuel Injection or Turbo Nutter.
Silltunna and Maniac Grandprix each ran all 12 regular races, the garage
screens and final standings. A separate Maniac replay also bought
championship points in the garage. The full Cup and bonus Season runs
used the game's built-in qualification override to reach the bonus
tracks. Normal Tortoise Cup victory and Kiwi Cup elimination were tested
separately without it.
The bundled desktop profile saves settings on a normal quit or window
close. Confirming the initials for a new lap record writes it immediately.
The two autosave options independently control which files are also
written on exit.
Change Controls can rebind the five driving actions. Use Enter to
confirm Redefine Controls when changing to keyboard input.
Local split-screen Single Race starts with two, three, and four players
are covered by replay tests, including independent acceleration.
Connect four gamepads before choosing Start Game to go straight to Game Type
with four local players. Each player picks a driver on their own pad. Exit
from Game Type to choose a different player count. Pads 3 and 4 take over
the default keyboard bindings when connected, with no 4 Player Adaptor setup
needed. Custom bindings are kept. If a browser doesn't see a pad yet, press
a button on it while the game tab is focused.
Two-player Death Match is replay-tested through arena selection,
driving, the three kill displays, quitting to scores, and starting
another match.
The Amiga RTG build supports the original serial Link-Up menu. The menu is
hidden on desktop and web builds, which support local split-screen. See
[README-AMIGA.md](README-AMIGA.md) for the Amiga connection procedure.
