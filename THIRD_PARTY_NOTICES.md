# Third-party notices

This port is built on the work of other projects. Their licenses apply to their code and to the parts of this
repository derived from it. The rest of this repository (`port/` except `port/thirdparty`, `tools/` except
`tools/sa2-nx`, `docs/`, `patches/`, `nsp/` except the loader) is GPL-3.0 (`LICENSE`).

## Projects this port is derived from

| Project | Used for | License |
|---|---|---|
| [sa2-nx](https://github.com/ChanseyIsTheBest/sa2-nx) by ChanseyIsTheBest | The base of this port: the SDK fork (`tools/sa2-nx/sdk`), Renut's renderer with its deko3d back end (`port/src/renut_engine`), the analysis, code generation and shader scripts in `port/tools` and `tools/codegen-post`, the Switch toolchain file. Used as a submodule at commit `adf3a4eee524`, with this port's changes in `patches/sa2-nx.patch` | GPL-3.0; BSD-3-Clause for the SDK |
| [nfsmw-nx](https://github.com/StevensND/nfsmw-nx) by StevensND | The Horizon (Switch) layer of the SDK, the NVK driver build and the method sa2-nx follows | GPL-3.0; BSD-3-Clause for the SDK parts |
| [NFSMW Recompiled](https://github.com/madelrandel-blip/NFSMW-Recompiled) and [masseffect-nx](https://github.com/nebadasSwifty/masseffect-nx) | Where sa2-nx's structure and many of its scripts come from; masseffect-nx is the reference for running Unreal Engine 3 on this SDK | GPL-3.0 |
| [ReXGlue SDK](https://github.com/rexglue/rexglue-sdk) v0.10.0 by Tom Clay, with portions from [Xenia](https://xenia.jp) | The code generator, Xbox 360 kernel and runtime, XMA audio, virtual file system (inside sa2-nx's `sdk/`) | BSD-3-Clause |
| [reNut](https://github.com/masterspike52/reNut) by masterspike52, as banjo-nx and sa2-nx carry it | `port/src/renut_engine`: the Direct3D-level renderer, retargeted to this game's Direct3D (XDK 2.0.6534) | reNut has no license file; sa2-nx states its author permits reuse in ports. The banjo-nx, sa2-nx and Bourne-NX parts: GPL-3.0 |
| [plume](https://github.com/renderbag/plume), with banjo-nx's deko3d back end | `port/thirdparty/plume`: the graphics API layer the renderer draws through (this port adds occlusion queries) | MIT |
| [XenosRecomp](https://github.com/hedge-dev/XenosRecomp) (reblue fork, with reNut's and banjo-nx's changes) | `port/thirdparty/reblue-XenosRecomp`: the shader translator the shader package is built with (a build tool), with DXC | MIT and the licenses of its `thirdparty/` |
| [uam](https://github.com/devkitPro/uam) by fincs, with SwitchWakerHD's and banjo-nx's patches | `port/thirdparty/uam`: the deko3d shader compiler, in the NRO and as a PC tool | zlib, MIT (Mesa's files), MPL-2.0 (the patches) |
| [Dear ImGui](https://github.com/ocornut/imgui) by Omar Cornut | `port/thirdparty/imgui`: a dependency of the renderer's build | MIT |
| [nx-hbloader](https://github.com/switchbrew/nx-hbloader) and [Carafe](https://github.com/carafe-nx/carafe)'s loader based on it | `nsp/loader`: starts the NRO from the NSP's RomFS (`nsp/loader/LICENSE`) | ISC |
| [mesa-switch](https://github.com/danfromtico/mesa-switch) on top of [Mesa](https://mesa3d.org), as nfsmw-nx builds it | The Vulkan driver (NVK) linked into the NRO | MIT (Mesa's licenses per file) |

The libraries the SDK and the NRO use (FFmpeg and libmspack under the LGPL, fmt, spdlog, toml++, libnx, Zstandard and
others) are listed with their licenses in sa2-nx's
[THIRD_PARTY_NOTICES.md](https://github.com/ChanseyIsTheBest/sa2-nx/blob/adf3a4eee524dcca5cd7c1b42454ddb8a09124a1/THIRD_PARTY_NOTICES.md).
This port changes none of them. Everything needed to rebuild and relink the NRO with a modified version of an LGPL
library is in this repository, sa2-nx and [docs/building.md](docs/building.md).

## Trademarks

The Bourne Conspiracy is a trademark of its owners; the icon (`port/assets/icon.jpg`) is based on the game's artwork.
Unreal Engine is a trademark of Epic Games. Nintendo Switch is a trademark of Nintendo. Xbox 360 is a trademark of
Microsoft. This project is not affiliated with or endorsed by any of them.
