# Ultimate XTreme Racing native port

XTR builds and runs as a standalone SDL3 game with bundled race data,
art and sounds. No LHA, ADF, Kickstart ROM, emulator or file picker is
needed to play. This is the native submodule for the Amiga decompilation
framework, starting from its verified Windows build at `c91177a0`.

This recompilation-first port now builds the SDL game without generating
or linking translated 68000 code. It does not run a CPU interpreter or
Amiga chipset, and the game no longer needs the Amiga framework to build.
The SDL executable, host runtime and gameplay use C. They retain the
original data layouts. C++ is used only for the optional replay tools
and original-code comparison tests.

The SDL window, direct chunky menu and race presentation, and keyboard mapping live in C,
as do the starting lights,
launch boost, race field clock, input cooldown, Single Race picker,
lap-record decisions, race sound scheduling and mixing, steering, throttle,
traction, position integration, surface effects, wall rebounds and
car impacts and the race random streams. See
[decompilation status](DECOMPILATION.md) for the C boundaries and checks.

## Build and play

Use Python 3.11 or newer, CMake 3.20 or newer, Ninja, a C11 compiler,
and an installed SDL3 development package (3.2 or newer). Windows builds
use MinGW with the matching SDL3 SDK. For example:

```powershell
git config --local core.hooksPath .githooks
python scripts/build_native.py --cc gcc --sdl3-dir C:/SDL3/lib/cmake/SDL3
build/native/xtr_frontend.exe
```

On Linux with SDL3 installed in the standard location, run
`python3 scripts/build_native.py` followed by `build/native/xtr_frontend`.
The output keeps the game data and, on Windows with the shared SDK,
`SDL3.dll` beside the executable. Arrow keys steer
and accelerate. Space or Enter confirms in menus and uses an equipped
power-up during a race. Help or Insert displays the course layout in
the track picker or preview. Escape pauses during play or backs out
of either course screen. In the pause menu, Up and Down select an
option, Left and Right change its value or turn pages at the top, and
Space or Enter confirms. F3 switches among the off, fixed and tracking
camera modes. F1 and F2 select the car to follow. The pause menu also
lets you rotate or zoom the fixed camera. A second camera needs a free
viewport, and tracking needs authored trackside points. Original Amiga
screen and pixel modes are replaced by the SDL window's integer scaling.
Drive over a question-mark square
and let the icon at the upper left settle before using the pickup. Season
coins are cash, not power-ups.
Pass `--test` to run the C unit tests and the original-code comparison
tests. Only the comparison tests require the recompiler. Pass `--with-replay`
to include the replay and controller probes without building the tests.
Both options need a C++20 compiler and leave live play on the same C runtime.

Game sources live in `src/`, with bundled data in `data/`. Optional
replay tools are in `tools/replay/`, original-execution proof programs
are in `tools/reference/`, and the headers they share with the tests
are in `tools/support/`. None of those tool sources are needed for a
normal build.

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

## Current playable scope

The baseline covers the one-player Three Wheeler Tortoise Cup through its
trophy and menu return, plus lap-record saves. All 104 Single Race courses
have passed launch, early driving, and return to the picker on each engine.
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
The Save button persists Setup and lap
records, and the two autosave options apply independently on exit.
Change Controls can rebind the five driving actions. Use Enter to
confirm Redefine Controls when changing to keyboard input.
Local split-screen Single Race starts with two, three, and four players
are covered by replay tests, including independent acceleration.
The default local assignments use the first two gamepads and then the
keyboard bindings listed in Change Controls.
Two-player Death Match is replay-tested through arena selection,
driving, the three kill displays, quitting to scores, and starting
another match.
The original Amiga serial link-up is outside the port's scope. Local
split-screen does not use it.
