# Multivania

> **Built with AI.** Most of the code, tools and documentation here were written by an AI assistant (Claude),
> directed and play-tested by a person.

Multivania is a study in static recompilation: it turns the NES game *Castlevania* into a native program for
macOS, Windows and Linux, and extends it to co-op for up to eight players. It is not an emulator. A tool reads the
game's 6502 machine code from **your own ROM** and translates it into C on your computer; that C is compiled
together with this project's own runtime, which stands in for the console's graphics chip, sound chip and
controllers.

## Disclaimer

**This repository contains no copyrighted game material.** No ROM, no graphics, music, sound effects, level data or
text from the game, and none of the game's program code, in its original form or translated. Every one of those
comes from the ROM you supply, at build time or while the program runs, and stays on your computer.

- You need your own copy of the game, and you are responsible for obtaining it legally, for example by dumping a
  cartridge you own. This project does not provide, link to or help find ROMs, and issues asking for them will be
  closed. The patches it builds on are their authors' work, available from their own pages (linked below).
- A build of Multivania contains code translated from your ROM, and the macOS app also carries a copy of the ROM.
  **Builds are for your own use: don't share them.** Share the source.
- *Castlevania* is a trademark of Konami. Nintendo and NES are trademarks of Nintendo. Multivania is an unofficial,
  non-commercial fan project. It is not affiliated with, endorsed by or sponsored by Konami, Nintendo, or the
  authors of the translation and hack it builds on. Their names are used only to say which game this works with.
- The software is provided as-is, without warranty of any kind (see the license).

## What you get

- Native builds for macOS (Apple Silicon), Windows and Linux.
- Co-op for up to 4 players, or 6 or 8 (experimental), each with their own controller, colours and HUD.
- No slowdown and no sprite flicker (both can be turned back on), and an optional No Time Limit mode.
- Save states with pictures, remappable keyboard and controllers, picture presets, scanlines, full screen.
- Your own app icon: drop a PNG into [`icon/`](icon/README.md).

The [guide](docs/GUIDE.md) describes every option and control.

## Getting the ROM

Multivania is written for one exact version of the game, because it hooks into specific addresses in its code:

1. **Castlevania (USA), revision PRG1**, dumped from your own cartridge,
2. with the **Portuguese translation** applied,
3. and the **two-player co-op hack** applied on top:
   [Castlevania Co-Op by MateriaShrine](https://www.romhacking.net/hacks/10140/) on romhacking.net.

The patches aren't distributed here; get them from their authors' pages. When you're done, check your file. The hash
covers everything after the 16-byte iNES header (dumping tools write that header differently):

| Check | Value |
|---|---|
| SHA-1 (without the header) | `b50b970f0806094d1c9f3a7dfe08bbce2bd302b6` |
| CRC32 (without the header) | `BBBF38A6` |
| File size (with the header) | 262,160 bytes |

To check the SHA-1 yourself:

```sh
tail -c +17 cv.nes | shasum -a 1        # macOS / Linux (on Linux, sha1sum works too)
```

The build stops with a message if the ROM doesn't match, and a finished build won't start with any other ROM.

## Building

### 1. Get the source and add your ROM

```sh
git clone https://github.com/jbar7037/Multivania.git
cd Multivania
mkdir -p rom
cp /path/to/your/patched/rom.nes rom/cv.nes
```

### 2. Build for your system

**macOS** (Apple Silicon, macOS 11 or later). You need Apple's Command Line Tools (`xcode-select --install`) and
Python 3, which comes with them.

```sh
./build.sh
open Multivania.app
```

**Linux.** You need gcc, Python 3 and SDL2's development files (Debian/Ubuntu: `sudo apt install build-essential
python3 libsdl2-dev`).

```sh
./build_sdl.sh linux
dist/linux/multivania
```

**Windows.** The Windows build is cross-compiled from Linux or macOS (for example in WSL). You need MinGW-w64
(`sudo apt install mingw-w64`) and SDL2's MinGW development package, `SDL2-devel-2.30.9-mingw.tar.gz` from
[SDL's releases](https://github.com/libsdl-org/SDL/releases), unpacked into the project folder.

```sh
tar xzf SDL2-devel-2.30.9-mingw.tar.gz
./build_sdl.sh windows SDL2-2.30.9
```

Then copy the `dist/windows` folder (`Multivania.exe`, `SDL2.dll`, `cv.nes`) to your Windows PC and run
`Multivania.exe`. It isn't signed, so Windows may warn about an unknown publisher: More info ▸ Run anyway.

### What the build does

1. `tools/recomp.py` checks your ROM's hash, then translates its code into C in `gen/` (about ten seconds).
2. The compiler builds `gen/` together with the runtime in `src/`.
3. The program loads the game's graphics, sound and data from the ROM as it runs, like the console reads the
   cartridge.

`gen/`, `build/`, `dist/` and the app are all made from your ROM. Git ignores them, and they stay on your computer.

## How it works

- `tools/recomp.py`: the static recompiler (6502 → C). It reads the ROM you give it. Its hook table refers to the
  game only by address, and `tools/profile_t2.txt` is a list of code addresses (no code or data) that tells it
  where code starts.
- `src/runtime.c`: the console: graphics, sound, input, bank switching and interrupts, written from public hardware
  documentation. Its tables (sound timer periods, duty patterns, the 64-colour palette) describe the console, not
  the game.
- `src/extra_players.c`: players 3–8, run through the co-op hack's own player-2 code, with their HUD, colours and
  rules.
- `src/main_mac.m` and friends: the macOS app (AppKit, Core Audio, GameController).
- `src/main_sdl.c`: the Windows and Linux app (SDL2).

There are no console SDKs involved: NES games drive the hardware directly, and the runtime provides that hardware.
The [guide](docs/GUIDE.md) goes into the details.

## Keeping the repository clean

`.gitignore` keeps ROMs, patches, `gen/`, builds, save states, test captures and personal icons (`mac/local/`) out
of git. Before every push, run:

```sh
python3 tools/check_clean.py rom/cv.nes
```

It goes through every file git would commit and fails on ROM-type or build files, on any 16-byte stretch of ROM
data, on any byte table that also appears in the ROM, and on any run of the game's text. It should end with
`0 problem(s)`.

## License

Multivania is free software: you can redistribute it and/or modify it under the terms of the **GNU General Public
License, version 3 or (at your option) any later version**, as published by the Free Software Foundation. It is
distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. The full text is in [`LICENSE`](LICENSE).

The license covers Multivania's own code, tools and documentation only. It does not cover, and grants no rights to,
the game, its ROM, or the translation and co-op hack it builds on. Those belong to their respective owners.

Third-party components, all compatible with GPL-3.0:

| Component | Used for | License | In this repository? |
|---|---|---|---|
| [SDL2](https://www.libsdl.org/) | Windows/Linux window, sound, input | zlib | No, downloaded or installed for building |
| [GNU FreeFont](https://savannah.gnu.org/projects/freefont/) (FreeMono Bold) | Menu font in the Windows/Linux app, as a generated bitmap (`src/font_sdl.h`) | GPL-3.0-or-later with the font exception | Yes, generated; notice in `third_party/` |
| MinGW-w64 runtime, libgcc | Linked into the Windows build | Permissive (designated GPL-compatible by the FSF); GCC Runtime Library Exception | No |
| Apple frameworks | macOS app | System libraries (covered by the GPL's system library exception) | No |
| Pillow | `tools/mkicon.py`, `tools/mkfont.py` (development only) | MIT-CMU (HPND) | No |
| NumPy, nes-py | `tools/ref_run.py` reference tests (development only) | BSD-3-Clause, MIT | No |

The default app icon is a placeholder drawn by `tools/mkicon.py`. To use your own, put a square `icon.png` in [`icon/`](icon/README.md) and rebuild.

## Credits
- Credit MateriaShrine for the co-op hack
- The Portuguese translation, credited on its title screen to Pedro Monteiro / Nintendo Web Source.
- The two-player co-op hack that Multivania builds its extra players on: [Castlevania Co-Op](https://www.romhacking.net/hacks/10140/) by MateriaShrine.
- The NES hardware documentation of the [NESdev community](https://www.nesdev.org/wiki/).
- [SDL](https://www.libsdl.org/) and [GNU FreeFont](https://savannah.gnu.org/projects/freefont/).
