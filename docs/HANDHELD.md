# Recharged on RK3326 handhelds (PortMaster)

Made for the GKD Pixel 2 (RK3326, 1 GB of memory, 640x480, no analog sticks)
with [ZyperOS](https://github.com/tarikbc/ZyperOS). It draws with OpenGL ES 3.1
through Mesa's Panfrost driver. The version before this one played a match on
the device, slowly (by eye 10 to 15 frames a second); the changes since then
have not run there yet: see [What is tested](#what-is-tested).

## Install

1. Copy `strikerscharged.zip` as it is to `Roms/Ports` on the SD card and open
   PortMaster once: it installs the port. (Or unpack it there: it holds
   `Mario Strikers Charged.sh` and the folder `strikerscharged`.)
2. Copy your own disc image of Mario Strikers Charged to
   `Roms/Ports/strikerscharged/game/` (ISO, WBFS or RVZ; the releases are those
   of [INSTALL.md](INSTALL.md)). ISO and WBFS cost the processor less than RVZ.
   A FAT32 card takes no file above 4 GB: use WBFS or RVZ there.
3. Refresh the game list and start Mario Strikers Charged from Ports.

The first start compiles the graphics programs and takes longer; they are kept
for later starts. No game data is included.

## Controls

| Button | In a match | In menus |
| --- | --- | --- |
| D-pad | Move, and aim | Go to the next button that way |
| A | Shoot, clear; without the ball: switch player | Confirm |
| B | Pass, switch player | Back |
| Y | Tackle (big hit) | |
| X | Lob pass | |
| L1 | Use item, super ability | Page left (-) |
| R1 | The Wii Remote's D-pad: deke or slide tackle, the way the D-pad is held | Page right (+) |
| L2 | Switch items | |
| R2 | Chip: held while shooting, a lob shot | |
| START | Pause | |
| SELECT | Settings (pauses the match) | Settings |
| SELECT + START | Close the game | Close the game |

There is no motion: Y and L2 stand for shaking the Remote and the Nunchuk. The
menus have no pointer: a golden frame shows the button A presses, and the D-pad
moves it to the nearest one that way (hold it to go on). ZyperOS keeps the
FUNCTION button for itself. A controller with sticks plays as on PC. Other
buttons are set in `recharged.ini`.

While a pass is on its way to your team, or the ball lies loose at your player's
feet, A stays a first-time shot.

## Super Strikes

Captains shoot the Super Strike of Super Mario Strikers instead of the Mega
Strike (`super_strikes` in `recharged.ini`, on by default here). Hold A
with a captain until the meter appears, then:

1. Press A while the needle is in the green zone near the top, on its way up.
2. Press A again in the green zone near the bottom, on its way back.

| Hit | Result |
| --- | --- |
| Both | A shot nothing stops: two goals |
| Only the second | The goalie misses it: one goal |
| The second just missed (yellow) | The goalie may save it |
| Neither, or no second press | The goalie saves it |

The closer the first press, the wider the second zone; Donkey Kong and Wario
have wider zones, Daisy and Peach narrower ones. The CPU's captains play by the
same rules. Nobody has to catch a volley of balls as the goalie. Strikers 101
and online matches keep the Mega Strike.

## The look, and settings

SELECT opens a page of settings (D-pad to choose and change, B to go back); they
are also in `recharged.ini`:

| Setting | On |
| --- | --- |
| `cel_shading` | Light falls in four flat steps |
| `outlines` | A dark line around each character |
| `outline_thickness` | How wide that line is, 25 to 300 percent (100: two pixels of a 480-line picture); it changes at once |
| `resolution` | How large a match is drawn: `window` (the screen's), `0.75x` or `0.5x`; menus stay sharp |
| `simple_textures` | World textures at 64 pixels, characters' at 128; menus, text and films stay sharp |

The three switches are on. If it runs slowly, try a lower match resolution and
`outlines = false` first (every character is drawn twice for it).

A match keeps its speed down to 10 pictures a second; below that it slows down.

The first start prepares the game's shaders, which takes some minutes; they are
kept in the port's folder for later starts.

`log.txt` and `logs/recharged.log` in the port's folder say what went wrong.
`log.txt` has a line every 10 seconds with the frame rate, the time each frame
takes and the memory used, swapped and available. `logs/recharged.log` has one
that starts with `Frames` and says where the time of a frame goes.

## Build

On Ubuntu 24.04 with clang, LLVM's tools, ninja, Rust's `aarch64-unknown-linux-gnu`
target, an AArch64 GCC and CMake 3.30 or newer (3.28 links libraries twice):

```sh
tools/handheld_sysroot.sh build/arm64-sysroot
export MSCHARGED_ARM64_SYSROOT=$PWD/build/arm64-sysroot
cmake --preset handheld-arm64
cmake --build --preset handheld-arm64
python3 tools/package_build.py --portmaster --build-dir build/handheld-arm64 --output-dir dist
```

The preset `handheld` builds the same program for the PC, to test on.
`src/platform/gles` implements the WebGPU calls Aurora makes, in place of Dawn;
the patches are `patches/aurora-gles` and `patches/sdl3on2-gles`. The program
uses the system's SDL2, which turns the panel and knows the buttons.

## What is tested

On a PC only:

- `mscharged-gx-check` draws its scenes with Mesa's software OpenGL ES, also
  with `--cel-simple`, and `--pipelines` compiles the 656 recorded graphics
  states of the game.
- The same states compile with Mesa's Panfrost driver for a simulated Mali-G31
  (its drm-shim, `PAN_GPU_ID=7003`), which runs no shaders and draws nothing.
- The AArch64 program starts, and `mscharged-gx-check` draws, under QEMU.
- `mscharged-gx-check --stream` draws a new picture of a movie's size each
  frame: textures stay at 17 MB over 6000 frames. Before, they reached 663 MB.
- With empty caches, `--pipelines` peaks at 180 MB of memory on that driver.
  Before, it reached 1.1 GB, more than the device has.
- `stickless_pad_tests` plays a virtual pad without sticks through SDL and the
  Wii Remote layer, and checks each button of the match controls above.
- Mesa's compiler for the Mali-G31 counts, mean per shader: 189 instructions
  before and 124 now for fragments; 968 before for each vertex, and now 103 for
  its position plus 291 for what a visible one draws. Shader pairs compared on
  random inputs give the same values, but for rounding at a few cut-offs.
- The Super Strike's meter and the CPU's presses, compiled apart from the game,
  give the results in the table above for each timing.

On a GKD Pixel 2, the version before this one played a match, slowly: by eye 10
to 15 frames a second, menus slow, the intro at about 80% of its speed. Not
tested: this version on the device, so what it gains there is not known, and a
Super Strike in a running match.
