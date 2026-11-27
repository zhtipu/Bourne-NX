# Bourne: the game shaders for the Switch (deko3d), from the PC Renut build's shader dump (docs: porting-kit
# building-full.md, step 5). Needs the PC tree built first (out\build\pc-renut: XenosRecomp and the early alpha HLSL).
# Output: out\renut_switch (deko3d_glsl_switch.cpp, deko3d_glsl.bin, shader_cache_switch.cpp, spirv_cache.zst), which
# the Switch build embeds (cmake/bourne_renut_gpu.cmake). Logs in out\switch_shaders_*.log.
#
#   pwsh -File tools\build_switch_shaders.ps1
$ErrorActionPreference = 'Stop'
$port = Split-Path $PSScriptRoot -Parent
Set-Location $port
$pc = 'out\build\pc-renut'
$recomp = "$pc\xenos_recomp\build\XenosRecomp\XenosRecomp.exe"
foreach ($f in $recomp, 'out\renut_shader_dump', "$pc\renut_gpu\early_alpha_hlsl") {
  if (-not (Test-Path $f)) { throw "Missing ${f}: build the PC Renut tree first" }
}

function Step($name, [scriptblock]$body) {
  $sw = [Diagnostics.Stopwatch]::StartNew()
  & $body *> "out\switch_shaders_$name.log"
  if ($LASTEXITCODE -ne 0) { throw "${name} failed (exit $LASTEXITCODE): out\switch_shaders_$name.log" }
  Write-Host ("{0,-10} {1,5:n0} s  {2}" -f $name, $sw.Elapsed.TotalSeconds,
    ((Get-Content "out\switch_shaders_$name.log" | Select-Object -Last 1) -replace '\s+', ' '))
}

Remove-Item out\deko3d_shaders -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory out\deko3d_shaders\spirv -Force | Out-Null

# 1. SPIR-V of every dumped shader (XenosRecomp, with the PC build's early alpha rewrites). The few that do not
# translate (3 of 9996, never seen in play) are left out, as in the PC build.
Step spirv {
  $env:BANJO_DEKO3D_SPIRV_DIR = 'out/deko3d_shaders/spirv'
  $env:BANJO_HLSL_OVERRIDE = "$pc/renut_gpu/early_alpha_hlsl"
  $env:XENOS_RECOMP_ALLOW_FAILURES = '8'
  & $recomp out/renut_shader_dump out/deko3d_shaders/spirv_pass.cpp thirdparty/reblue-XenosRecomp/XenosRecomp/shader_common.h
}
Remove-Item Env:BANJO_DEKO3D_SPIRV_DIR, Env:BANJO_HLSL_OVERRIDE, Env:XENOS_RECOMP_ALLOW_FAILURES -ErrorAction SilentlyContinue

# 2. GLSL (SPIRV-Cross), 3. the deko3d passes (each shader checked with uam), 4. the package, 5. the shader table.
Step glsl { python -I tools/deko3d_shaders.py --spirv out/deko3d_shaders/spirv --out out/deko3d_shaders/glsl --no-uam }
# Without scale1 and fragscale: those fold every texture's render scale to 1x, and a package made with them keeps the
# renderer at 720 lines (deko3d::PackageScales), so the graphics presets' 540 handheld, 1080 docked and half-size shadows
# would not apply.
$passes = 'alpha,tess,bonerow,vszero,vsout,pszero,pred,predmul,sext,bool01,sel,alphamask,earlyhoist,ifmerge,dowhile,' +
  'selsame,deadcomp,guardsel,lightbranch,nullps,txq,earlyz,gpr32,bonesel,aw4'
Step opt { python -I tools/deko3d_glsl_opt.py --in out/deko3d_shaders/glsl/glsl --out out/deko3d_shaders/glsl_opt --check --passes $passes }
Step package { python -I tools/deko3d_shader_package.py --glsl out/deko3d_shaders/glsl_opt --out out/renut_switch }
Step table { python -I tools/renut_switch_shader_cache.py --pc $pc }
Get-ChildItem out\renut_switch | Select-Object Name, @{ n = 'MB'; e = { [math]::Round($_.Length / 1MB, 1) } }
