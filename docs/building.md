# Building Bourne-NX

Everything below runs on Windows 11 from PowerShell 7 (`pwsh`). It needs your own copy of the game: the code
generator reads `default.xex`, and the shader steps read the game's packages. Nothing built from them may be shared.

## 1. Tools

- Visual Studio 2022 Build Tools (C++ workload, Windows SDK), LLVM (clang 20 or newer), CMake, Ninja, Python 3, Git.
- devkitPro with devkitA64 and libnx at `C:\devkitPro`.
- An NVK build of mesa-switch assembled into an SDK folder (`lib/libvulkan.a` + `include/`), for the NRO's Vulkan
  path: put it in `tools/nvk-sdk` or point `BOURNE_NVK_SDK` at it.
- For the deko3d shader steps: `uam` (built from `port/thirdparty/uam`) and SPIRV-Cross, both for the PC, in
  `tools/deko3d-tools` (or point `BOURNE_DEKO3D_TOOLS` at their folder).
- A UE3 package unpacker that handles LZO-compressed `.xxx` packages, for the shader dump (`BOURNE_UE3_UNPACK`).

`tools/vsenv.ps1` loads the VS 2022 environment into the current PowerShell. Dot-source it before every build.

## 2. Set up the tree

```powershell
git clone --recursive https://github.com/zhtipu/Bourne-NX
cd Bourne-NX
git -C tools/sa2-nx apply ../../patches/sa2-nx.patch
```

The patch adds this port's changes to the SDK (XMA multi-stream decoding, file system and memory fixes, Switch
sockets). `port/thirdparty` already holds the renderer's dependencies with this port's changes.

Put the game's files (`default.xex`, `BourneGame/`, `Engine/`, from the retail disc) in `extracted/` next to `port/`.

## 3. Code generation

Build the SDK's code generator (`tools/sa2-nx/sdk`, preset `win-amd64`, target `rexglue`) and install the SDK for the
PC build. Then from `port/`:

```powershell
. ../tools/vsenv.ps1
$env:REXGLUE_DUMP_IMAGE = 'out\default_image.bin'
& ../tools/sa2-nx/sdk/out/win-amd64/Release/rexglue.exe codegen bourne_manifest.toml --ignore-stamp
pwsh -File tools/bourne_post_codegen.ps1
```

The generated C++ goes to `port/generated/default`. `overrides.toml`, `codegen_flavor.toml` and
`indirect_promotions.txt` hold the analysis corrections and code generation choices the port needs;
`bourne_post_codegen.ps1` runs the optimisation passes over the generated code (run it after every code generation).

## 4. PC build

```powershell
cmake -S . -B out/build/pc-renut -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ `
  -DCMAKE_PREFIX_PATH=<installed SDK> -DBOURNE_RENUT_RENDERER=ON
cmake --build out/build/pc-renut
```

Run it with `--game_data_root="<extracted>" --license_mask=1 --sa2_renderer=renut --renut_gpu_backend=d3d12`. The PC
build is needed for the shader table and the shader translator.

## 5. Shaders for the Switch

```powershell
python tools/bourne_dump_shaders.py --assets ../extracted --out out/renut_shader_dump
pwsh -File tools/build_switch_shaders.ps1
```

`build_switch_shaders.ps1` translates every dumped shader to GLSL, checks it with `uam` and writes the package the
Switch build embeds (`out/renut_switch`).

Optional: `tools/deko3d_variant_cache.py` compiles the console's shader variant cache (`deko3d_shaders.bin`) on the
PC from the pipeline lists the renderer writes (`pipeline_list.bin` on the PC and on the SD card), so the Switch does
not compile them during play.

## 6. Switch build

```powershell
pwsh -File tools/build_switch.ps1
```

Output: `out/nx/bourne.nro`, staged with a `bourne.toml` in `out/sdcard/switch/bourne-nx/`. Copy that folder to the SD
card and put the game's files in its `game_root/`.

## 7. Release build (what NX Porting Kit uses)

The release NRO carries no translated game shader: the player's own NSP brings them. From `port/`, after step 5:

```powershell
python tools/bourne_dump_shaders.py --assets ../extracted --out out/static_dump --captures out/no_captures
python tools/renut_release_shaders.py --glsl out/deko3d_shaders/glsl_opt --cache out/renut_switch/shader_cache_switch.cpp `
  --out out/renut_switch_release --static-dump out/static_dump
cmake -S . -B out/nx-release -G Ninja -DCMAKE_BUILD_TYPE=Release <the toolchain options of tools/build_switch.ps1> `
  -DBOURNE_RENUT_RELEASE_SHADERS=ON
cmake --build out/nx-release
```

The few shaders the game makes while it runs (not found in its packages) are built into the NRO; the others are made
on the player's PC by [bourne-nx-installer](https://github.com/zhtipu/bourne-nx-installer). The NSP's loader is
`nsp/loader` (based on nx-hbloader) built with `make DEFINES=-DLOADER_FROM_ROMFS=1`; in an NSP the NRO reads the game data,
the shaders, the precompiled shader cache and the chosen settings from the NSP itself (`port/src/bourne_nsp.cpp`).
