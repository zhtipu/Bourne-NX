# Bourne: the Switch NRO (deko3d renderer, every translated shader built in: a personal build, game data, not for
# sharing). Needs out\renut_switch from tools\build_switch_shaders.ps1. Output: out\nx\bourne.nro, staged with a test
# bourne.toml in out\sdcard\switch\bourne-nx\ (copy that folder to the SD card; the game files go in its game_root\).
#
#   pwsh -File tools\build_switch.ps1 [-Jobs 10] [-Reconfigure]
param([int]$Jobs = 10, [switch]$Reconfigure)
$ErrorActionPreference = 'Stop'
$port = Split-Path $PSScriptRoot -Parent
Set-Location $port
. (Join-Path $port '..\tools\vsenv.ps1') *> $null
$env:DEVKITPRO = 'C:/devkitPro'
$sa2 = (Resolve-Path (Join-Path $port '../tools/sa2-nx')).Path -replace '\\', '/'
$nvk = if ($env:BOURNE_NVK_SDK) { $env:BOURNE_NVK_SDK } else { (Join-Path $port '../tools/nvk-sdk') -replace '\\', '/' }
if (-not (Test-Path 'out\renut_switch\shader_cache_switch.cpp')) { throw 'No out\renut_switch: run tools\build_switch_shaders.ps1 first' }

if ($Reconfigure -or -not (Test-Path 'out\nx\build.ninja')) {
  cmake -S . -B out/nx -G Ninja -DCMAKE_BUILD_TYPE=Release `
    "-DCMAKE_TOOLCHAIN_FILE=$sa2/tools/switch/cmake/switch-devkitA64.cmake" "-DREXSDK_DIR=$sa2/sdk" `
    "-DREXGLUE_SWITCH_NVK_SDK=$nvk" -DDEVKITPRO=C:/devkitPro `
    -DBOURNE_RENUT_RENDERER=ON *> out\nx_config.log
  if ($LASTEXITCODE -ne 0) { throw 'configure failed: out\nx_config.log' }
}
$sw = [Diagnostics.Stopwatch]::StartNew()
cmake --build out/nx -j $Jobs *> out\nx_build.log
if ($LASTEXITCODE -ne 0) { throw "build failed after $([int]$sw.Elapsed.TotalMinutes) min: out\nx_build.log" }

$sd = 'out\sdcard\switch\bourne-nx'
New-Item -ItemType Directory $sd -Force | Out-Null
Copy-Item out\nx\bourne.nro $sd -Force
if (-not (Test-Path "$sd\bourne.toml")) {
  Set-Content "$sd\bourne.toml" @'
# The Bourne Conspiracy for the Switch: settings read from the SD card next to the NRO (bourne.toml).
# Test build: logging is on so a crash leaves a readable log at /switch/bourne-nx/bourne.log.
# The game files (default.xex, BourneGame\...) go in /switch/bourne-nx/game_root/.

# Graphics preset (src/bourne_graphics.h): High, Medium or Low; any single setting can be set here too.
bourne_graphics = "High"

log_level = "info"
log_file = "/switch/bourne-nx/bourne.log"
log_flush_interval = "1"
'@
}
"NRO: $port\out\nx\bourne.nro ($([math]::Round((Get-Item out\nx\bourne.nro).Length / 1MB)) MB), $([int]$sw.Elapsed.TotalMinutes) min"
"SD folder: $port\$sd"
