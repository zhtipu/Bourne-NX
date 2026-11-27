<img width="1024" height="1024" alt="bournecon-1673308829167" src="https://github.com/user-attachments/assets/1a108b29-6e29-4c2b-bc94-65aaf5ae72af" />

# Bourne-NX

A native Nintendo Switch port of Robert Ludlum's The Bourne Conspiracy (Xbox 360, 2008), made by static
recompilation: the game's PowerPC code is translated to C++ and compiled for the Switch's ARM CPU, and its Direct3D 9
calls are drawn by a native renderer on deko3d. It runs as a homebrew NRO.

**Work in progress.** The game boots and plays, but this is a development snapshot, not a release. There is no
download yet: no NRO, no NSP. This repository holds the source only.

You need your own copy of the game. No game file, no code or data recompiled from it, and no translated shader is part
of this repository, and none may be shared.

## Status

- The game boots and plays on the Switch, and every mission's map loads. Tested mostly in handheld mode.
- About 30 fps in most of the game, with the CPU clocked at 1428 MHz (requested automatically at start) and the
  settings below.
- Sound, music, movies and cutscenes work. Saving has not been tested much.

## Current limitations

- **Frame rate in heavy areas.** The open views (the Tangier bazaar and other wide streets with many buildings) are
  limited by the CPU: Unreal Engine 3's rendering thread does about 2,500 draws a frame there. At the console's stock
  CPU clock (1020 MHz) these views run at about 20 fps; at 1428 MHz they hold 28 to 30 fps. `bourne_cpu_mhz = 0` in
  `bourne.toml` keeps the stock clock.
- **CPU overclock.** The port asks the system for 1428 MHz and keeps it (it re-applies it after sleep or a dock
  change). This uses more battery and runs warmer than stock.
- **Shaders compiled on first sight.** The Switch compiles each shader variant the first time it is needed, and the
  compiled code is kept in `deko3d_shaders.bin` next to the NRO. A cache made on the PC from every mission's opening
  area covers most of the game; areas and enemies it does not cover can make objects appear a fraction of a second late
  the first time (the variant is built in the background), then never again.
- **Lowered graphics.** The tested setup renders the 3D scene at 640x360 in handheld mode
  (`bourne_render_height_handheld = 360` and `bourne_graphics = "Medium"` in `bourne.toml`) and upscales it with
  FSR 1. Several of the game's own effects are reduced or off through its settings file (`port/tools/bourne_ini_patch.py`
  patches `Coalesced.ini`): motion blur, lens flares, heat-haze distortion, lower character and particle detail, 2x
  anisotropic filtering, normal and specular maps one mip lower. Docked mode is less tested.
- **Occlusion culling off.** The game's own occlusion queries are answered "visible": real answers arrive two to four
  frames late on this renderer and made buildings flicker, so the game draws everything in view.
- **A rare crash in fights.** A crash has been seen once during a fight, right after long frames while new enemies'
  shaders were being compiled. It is under investigation.
- **No standalone NSP yet**, only the NRO (and a forwarder for the home menu).
- **Windows-only build**, and the build needs the game's files (see below).

## Building

See [docs/building.md](docs/building.md). In short: the SDK is a submodule with this port's changes in `patches/`, the
code generator translates your own `default.xex`, and the Switch build needs devkitPro.

## License

GPL-3.0 (`LICENSE`), except the third-party code listed in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md), which
keeps its own license.

The Bourne Conspiracy is a trademark of its owners. Nintendo Switch is a trademark of Nintendo; Xbox 360 is a trademark
of Microsoft. This project is not affiliated with or endorsed by any of them.
