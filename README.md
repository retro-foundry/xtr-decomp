# Ultimate XTreme Racing native port

XTR builds and runs as a standalone SDL3 game with bundled race data,
art and sounds. No LHA, ADF, Kickstart ROM, emulator or file picker is
needed to play. This is the native submodule for the Amiga decompilation
framework, starting from its verified Windows build at `c91177a0`.

This is a recompilation-first port. The app does not run a CPU interpreter
or Amiga chipset. Recorded four-race Cup, Single Race, Season, local
split-screen and Death Match routes now run without executing generated
code. The build still links a residual translated fragment, and whole-game
coverage is outstanding.

The SDL window, direct chunky presentation and keyboard mapping live in C,
as do the starting lights,
launch boost, race field clock, input cooldown, Single Race picker,
lap-record decisions, sound effects scheduling, steering, throttle,
traction, position integration, surface effects, wall rebounds and
car impacts and the race random streams. See
[decompilation status](DECOMPILATION.md) for the C boundaries and checks.

## Build and play

Use Python 3.11 or newer, CMake 3.20 or newer, Ninja, a C/C++20 toolchain,
and an installed SDL3 development package (3.2 or newer). Windows builds
use MinGW with the matching SDL3 SDK. For example:

```powershell
git config --local core.hooksPath .githooks
python scripts/build_native.py --cc gcc --cxx g++ --sdl3-dir C:/SDL3/lib/cmake/SDL3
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
Space or Enter confirms. Original Amiga screen modes and the
second camera are not selectable in the SDL renderer.
Drive over a question-mark square
and let the icon at the upper left settle before using the pickup. Season
coins are cash, not power-ups.
Pass `--test` to build and run the C unit tests as well.

If the game catches a fatal error, it saves the latest diagnostic as
`last-crash.txt` in its save directory. On Windows this is
`%APPDATA%\Retro Foundry\XTR`. The report includes the course, engine,
game code location and car states, and is never sent automatically.

The build uses the parent framework when checked out as its submodule.
A standalone clone fetches only the pinned `baseline-toolchain` branch
from this repository, using the same Git credentials as the clone.
This branch contains the build-time compiler and shared runtime source
from the framework, not a fork to develop independently. To use a local
framework instead, pass `--framework-dir`. The final binary omits the
interpreter and chipset even though the build-time recompiler supports them.

`recomp/frontend.toml` specifies the baseline's instruction boundaries.
The builder reconstructs and checks its code banks from the bundled
program data and track loader, excludes the C boundaries listed in
`recomp/lifts.toml`, then emits the remaining code into ignored `build/`.
`recomp/assets.json` records the supplied archive and bundled data hashes.
The bundle excludes emulator captures, saves, the source LHA and ROMs.
`python scripts/stage_course_layouts.py --check` verifies the layout
indices against the bundled originals and their receipts.

## Current playable scope

The baseline covers the one-player Three Wheeler Tortoise Cup through its
trophy and menu return, several Single Race courses and lap-record saves.
The Single Race picker wraps in both directions, and the original launch
boost, race sound effects, and the original title, menu and race music are present.
Choose a race soundtrack under Set-up Options → Module. Higher engine classes have
startup checks. Both Season Race choices start and drive. Silltunna
Grandprix also finishes its first race and starts the second through the
results and upgrade screens. The Save button persists Setup and lap
records, and the two autosave options apply independently on exit.
Change Controls can rebind the five driving actions. Use Enter to
confirm Redefine Controls when changing to keyboard input.
Local split-screen Single Race starts with two, three, and four players
are covered by replay tests, including independent acceleration.
The default local assignments use the first two gamepads and then the
keyboard bindings listed in Change Controls.
Two-player Death Match is replay-tested through arena selection,
driving, quitting to scores, and starting another match.
Complete seasons, other cups and modes,
and serial link-up are not yet fully qualified.
