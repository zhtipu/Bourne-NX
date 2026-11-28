<img width="1024" height="1024" alt="bournecon-1673308829167" src="https://github.com/user-attachments/assets/1a108b29-6e29-4c2b-bc94-65aaf5ae72af" />

# Bourne-NX

A native Nintendo Switch port of Robert Ludlum's The Bourne Conspiracy (Xbox 360, 2008), made by static
recompilation: the game's PowerPC code is translated to C++ and compiled for the Switch's ARM CPU, and its Direct3D 9
calls are drawn by a native renderer on deko3d.

## How to play it

Make the game's NSP with **[NX Porting Kit](https://github.com/zhtipu/nx-porting-kit)** (Windows), from your own copy
of the game: a disc image (.iso) or the game's folder. It is the only way to get a playable build. The app reads your
game, makes its shaders for the Switch and the precompiled shader cache, applies the graphics settings you choose
(the tested ones are recommended) and packs one NSP to install on your Switch.

You need your own copy of the game and your own Switch keys. No game file, no code or data recompiled from it, and no
translated shader is part of this repository or its releases, and none may be shared.

The NSP is over 4 GB: install it over USB, or use a memory card formatted as exFAT.

# Gameplay
[![The Bourne Conspiracy Nintendo Switch Port Gameplay](https://img.youtube.com/vi/PvONer62zzY/maxresdefault.jpg)](https://www.youtube.com/watch?v=PvONer62zzY)

## Status (beta)

- The game boots and plays on the Switch, and every mission's map loads. Tested mostly in handheld mode.
- About 30 fps in most of the game with the recommended settings and the CPU at 1428 MHz (requested automatically).
- Sound, music, movies and cutscenes work. Saving has not been tested much.

## Current limitations

- **Frame rate in heavy areas.** The open views (the Tangier bazaar and other wide streets with many buildings) are
  limited by the CPU: Unreal Engine 3's rendering thread does about 2,500 draws a frame there. At the console's stock
  CPU clock (1020 MHz) these views run at about 20 fps; at 1428 MHz they hold 28 to 30 fps.
- **CPU overclock.** The port asks the system for 1428 MHz and keeps it (it re-applies it after sleep or a dock
  change). This uses more battery and runs warmer than stock. `bourne_cpu_mhz = 0` in `/switch/bourne-nx/bourne.toml`
  keeps the stock clock.
- **Shaders.** The NSP carries a precompiled shader cache made on your PC from every mission's opening. A place it does
  not cover can make an object appear a fraction of a second late the first time (its shader is built in the
  background), then never again.
- **Lowered graphics by default.** The recommended settings render the 3D scene at 640x360 in handheld mode, upscaled
  with FSR 1, and turn off or lower some of the game's effects (motion blur, lens flares, heat haze, some detail).
  NX Porting Kit lets you choose higher settings for your build; they run slower. Docked mode is less tested.
- **Occlusion culling off.** The game's own occlusion queries are answered "visible": real answers arrive two to four
  frames late on this renderer and made buildings flicker, so the game draws everything in view.
- **A rare crash in fights** has been seen once, right after long frames while new enemies' shaders were being made.
- **Button prompts** are the Xbox 360's: by default the bottom button acts as A, as on an Xbox pad.
  `input_xbox_layout = false` in `/switch/bourne-nx/bourne.toml` makes each Switch button act as its own letter.

## Reporting a bug

[![Open a Bug Report](https://img.shields.io/badge/Open%20a%20Bug%20Report-DC2626?style=for-the-badge&logo=github&logoColor=white)](https://github.com/zhtipu/Bourne-NX/issues/new?template=bug_report.yml)

It asks for what you saw,
a screenshot, the graphics settings you chose in NX Porting Kit, handheld or docked, and the game's log.

The logs are on your SD card, in `/switch/bourne-nx/logs/`:

- `bourne_1.log`, `bourne_2.log`, ...: one for each time you started the game. Attach the highest number (the latest
  run), right after the problem happened.
- `rex/rex_crash.log`: only there if the game crashed. Attach it too.

## Building from source

See [docs/building.md](docs/building.md). In short: the SDK is a submodule with this port's changes in `patches/`, the
code generator translates your own `default.xex`, and the Switch build needs devkitPro.

## License

GPL-3.0 (`LICENSE`), except the third-party code listed in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md), which
keeps its own license.

The Bourne Conspiracy is a trademark of its owners. Nintendo Switch is a trademark of Nintendo; Xbox 360 is a trademark
of Microsoft. This project is not affiliated with or endorsed by any of them.
