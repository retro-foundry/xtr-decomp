# XTR for Amiga RTG

Copy the `XTR-RTG` folder to your Amiga's hard drive. Keep the executable
and its `data` directory together. From an Amiga Shell, run:

```text
XTR-RTG
XTR-RTG WIDTH 800 HEIGHT 600
XTR-RTG WIDTH 1024 HEIGHT 768 FPS 20 STATS
```

When started without a specified width or height, XTR opens the AmigaOS
screen-mode requester with **640x480** initially selected if available.
Choose a supported RTG mode and select Play. The `WIDTH` and `HEIGHT`
arguments bypass the requester for a fixed-resolution launch. The default
presentation cap is 25 frames per second. The race renderer draws the road,
scenery and cars at the selected pixel resolution.
Menus scale to fit with the original aspect ratio. The game's clock targets
50 ticks per second independently of the presentation cap. The Amiga build
uses the original draw distance.

Use AmigaOS 3.0+, Fast RAM and a Picasso96 or CyberGraphX driver that provides
the requested mode in 15-bit colour or higher. The game data, indexed
canvas, and software framebuffers allocate in Fast RAM. Paula's samples
and the custom mouse pointer use Chip RAM for DMA. High-resolution play
is intended for a modern accelerator or accelerated emulation.
Use the compatible 68020 build on accelerators that expose a different CPU
model.

A full-height single-player view on a double-buffered linear 32-bit RTG
screen can draw directly into the hidden bitmap using a 2 MiB Fast RAM
texture cache. The completed frame is installed with `ChangeScreenBuffer`.
If a further 2 MiB of Fast RAM is available, the renderer caches a second tile
layout for steep texture scans. The 68060 build can use another 8 MiB of
Fast RAM to join neighboring tiles and draw longer spans. The indexed
renderer handles other screen modes and systems that lack room for the
first cache. If screen buffering is unavailable, the renderer composes a
complete frame in Fast RAM before uploading it to the visible screen.

The resolution can be set up to 1920x1200, subject to the modes and performance
of your RTG setup. Use `FPS` to cap how often the CPU draws a frame.
`STATS` prints the draw and upload times, missed game ticks, memory type
flags and audio backend counters when you quit.

Arrow keys navigate and drive, Space or Return confirms, Escape pauses, Help
shows the course layout, and Ctrl+Q saves and quits. Amiga joystick and CD32
pad input use `lowlevel.library` when available. Sound uses the four Paula
channels through AmigaOS `audio.device`. If the channels are unavailable,
XTR tries 32 kHz stereo through AHI unit 0. Pass `NOSOUND` to launch with
sound disabled. Settings and lap times go in `save` beside the executable.

## Serial Link-Up

Connect two Amigas using a null-modem serial cable. The game opens unit 0 of
`serial.device` with 8 data bits, no parity, one stop bit and no hardware or
software flow control. Select **Link-Up** on both machines and set the same
baud rate. 19200 is a good starting rate. Select **Null Modem Slave** on one
machine, then **Null Modem Master** on the other. The Hang Up option becomes
available once the connection is established.

Exit to the main menu on both machines and select Start Game. Each machine
chooses its local player count. The master selects the game type and course,
and the slave receives those settings. Each machine selects its own drivers
and confirms the course preview. Each has its own RTG mode and local controls.
After finishing a race, both can confirm the results and continue playing.
Choose Hang Up in Link-Up to release the serial port.

The Dial and Answer options use Hayes-compatible modems attached to the
same serial port. For Dial, enter the telephone number and press Return.
The bundled RTG builds are the tested peers. Dial and Answer have been tested
against a simulated Hayes modem. Compatibility with the original Amiga
executable and physical modems has not been verified.

For two WinUAE instances on the same PC, select the inter-process serial
port in I/O Ports on both. Enable Direct and serial status, and disable
hardware CTS/RTS. In a saved WinUAE configuration these settings are
`win32.serial_port=INTERNAL_SERIAL`, `serial_direct=true`,
`serial_status=true` and `serial_hardware_ctsrts=false`. Use independent
Amiga disk images and save directories for the two instances.

## Build

Use CMake, Ninja and `m68k-amigaos-gcc` with clib2, AmigaOS NDK and
CyberGraphX/AHI headers on the compiler's normal search path. Tested with
the AmigaPorts GCC 16.2 toolchain.

```sh
cmake -S . -B build/amiga-rtg -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE=cmake/amiga-m68k.cmake
cmake --build build/amiga-rtg --target xtr_amiga_package
```

Copy `build/amiga-rtg/package/XTR-RTG` to the Amiga. Set
`-DXTR_AMIGA_CPU=68060` in a separate build directory for a 68060-specific
binary. GitHub Actions builds and archives both CPU targets.
