# Bourne: every post-codegen step of the optimised tree, in sa2-nx's proven order (its tools/post_codegen.py, the
# game tree only; Bourne has no stage DLL and no localized natives). Run after EVERY codegen of port_opt:
#   pwsh -File tools\bourne_post_codegen.ps1
# Needs out\default_image.bin (codegen with REXGLUE_DUMP_IMAGE) and indirect_promotions.txt. Each step is idempotent;
# the script stops at the first that fails. History: round 2 of 2026-11-03 (the codegen-post kit), store cards and
# indirect-call promotion (2026-11-04, 2026-11-13), the diet flavour, direct calls and inline leaves, and the
# banjo-nx round (vperm_one_source .. flush_hoist, lr_preserve, vsel_neon) on 2026-11-13.
$ErrorActionPreference = 'Stop'
$port = Split-Path $PSScriptRoot -Parent
$kit = Join-Path $port '..\tools\codegen-post'
$sdk = Join-Path $port '..\tools\sa2-nx\sdk'
$gen = Join-Path $port 'generated\default'
$pch = Join-Path $gen 'bourne_pch.h'
$image = Join-Path $port 'out\default_image.bin'
$xex = Join-Path $port '..\extracted\default.xex'
$tools = Join-Path $port 'tools'
Set-Location $port
# The port's own sources for the steps that must know every hooked or host-referenced function
# (leaf_dead_stores.py, dead_ctx_defs.py): Bourne's src, the SDK, the tomls and the promotion list.
$env:REX_PORT_SOURCES = (@((Join-Path $port 'src'), (Join-Path $sdk 'src'), (Join-Path $sdk 'include'),
                           (Join-Path $port '*.toml'), (Join-Path $port '*.txt')) -join ';')

function Step([string]$name, [string[]]$arguments) {
  Write-Output "== $name"
  & python -E -s @arguments 2>&1 | Select-Object -Last 2 | ForEach-Object { "   $_" }
  if ($LASTEXITCODE -ne 0) { throw "post-codegen step $name failed ($LASTEXITCODE)" }
}

# Every game address Bourne's sources, the SDK and the tomls mention: treated as hooked by direct_calls.py.
& python -I -c "import re,os;roots=['src',r'$sdk\src',r'$sdk\include'];files=['bourne_manifest.toml','overrides.toml','codegen_flavor.toml','CMakeLists.txt','indirect_promotions.txt'];n=set();p=re.compile(r'\bsub_([0-9A-Fa-f]{8})\b|\b0x(8[2-3][0-9A-Fa-f]{6})\b')
def s(f):
  try: t=open(f,encoding='utf-8',errors='replace').read()
  except Exception: return
  t=re.sub(r'__imp__sub_[0-9A-Fa-f]{8}','',t);[n.add('sub_'+(m.group(1) or m.group(2)).upper()) for m in p.finditer(t)]
[s(os.path.join(d,f)) for r in roots for d,_,fs in os.walk(r) for f in fs if f.endswith(('.cpp','.h','.hpp','.inc','.toml','.txt','.cmake'))];[s(f) for f in files];open(r'out\hooked_list.txt','w').write('\n'.join(sorted(n))+'\n')"

Step 'pch_no_volatile' @("$kit\pch_no_volatile.py", $pch)
Step 'indirect_calls' @("$tools\indirect_calls.py", '--gen', $gen, '--promote', (Join-Path $port 'indirect_promotions.txt'))
Step 'loop_barriers' @("$kit\loop_barriers.py", $gen)
Step 'pch_cold_traps' @("$kit\pch_cold_traps.py", $pch)
Step 'direct_calls' @("$tools\direct_calls.py", '--redo', '--gen', $gen, '--hooked-list', (Join-Path $port 'out\hooked_list.txt'))
Step 'guest_cas' @("$kit\guest_cas.py", '--gen', $gen)
Step 'flush_mode_flow' @("$kit\flush_mode_flow.py", '--redo', '--gen', $gen, '--sources', (Join-Path $port 'src'),
                        (Join-Path $sdk 'src'), '--tomls', $port)
Step 'vec_byteswap' @("$kit\vec_byteswap.py", '--gen', $gen)
Step 'pch_neon_shuffles' @("$kit\pch_neon_shuffles.py", $pch)
Step 'ro_constants' @("$kit\ro_constants.py", '--gen', $gen, '--image', $image, '--xex', $xex)
Step 'float_loads' @("$kit\float_loads.py", '--gen', $gen)
Step 'frame_traffic' @("$tools\frame_traffic.py", '--gen', $gen)
Step 'loop_locals' @("$kit\loop_locals.py", '--gen', $gen)
Step 'leaf_locals' @("$kit\leaf_locals.py", '--gen', $gen)
Step 'vperm_one_source' @("$tools\vperm_one_source.py", '--gen', $gen)
Step 'fp_sign_ops' @("$tools\fp_sign_ops.py", '--gen', $gen)
Step 'leaf_dead_stores' @("$tools\leaf_dead_stores.py", '--gen', $gen, '--image', $image)
Step 'single_floats' @("$tools\single_floats.py", '--gen', $gen)
Step 'inline_memcalls' @("$tools\inline_memcalls.py", '--gen', $gen)
Step 'vec_unaligned_stores' @("$tools\vec_unaligned_stores.py", '--gen', $gen)
Step 'ro_constants_cfg' @("$tools\ro_constants_cfg.py", '--gen', $gen, '--image', $image, '--xex', $xex)
Step 'dead_ctx_defs' @("$tools\dead_ctx_defs.py", '--gen', $gen, '--image', $image, '--abi-indirect')
Step 'flush_hoist' @("$tools\flush_hoist.py", '--gen', $gen)
Step 'lr_preserve' @("$tools\lr_preserve.py", '--gen', $gen, '--out', (Join-Path $port 'out\lr_proofs.txt'), '--rewrite')
Step 'vsel_neon' @("$tools\vsel_neon.py", '--gen', $gen)
Step 'inline_leaves' @("$tools\inline_leaves.py", '--gen', $gen)
Step 'store_cards' @("$tools\store_cards.py", '--gen', $gen, '--hot', '-')
Remove-Item Env:REX_PORT_SOURCES
Write-Output 'post-codegen: all steps done'
