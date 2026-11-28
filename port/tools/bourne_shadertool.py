#!/usr/bin/env python3
"""The port's shader tools in one program, for NX Porting Kit's Bourne installer (frozen with PyInstaller as
bourne_shadertool.exe, next to spirv-cross.exe and uam.exe). The same code as the port's own Switch shader build, so a
player's shaders come out exactly as the tested build's.

  bourne_shadertool glsl --spirv <dir> --out <dir>                       deko3d_shaders.py --no-uam
  bourne_shadertool opt --in <dir> --out <dir> [--passes LIST]          deko3d_glsl_opt.py (the build's pass list)
  bourne_shadertool variants --list <pipeline list>... --glsl <dir> --out <file> [--jobs N]
                                                                          deko3d_variant_cache.py (the DKSH cache)

The helper programs are found beside this one (or beside this script), or in BOURNE_DEKO3D_TOOLS.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(sys.executable if getattr(sys, 'frozen', False) else __file__))
TOOLS = os.environ.get('BOURNE_DEKO3D_TOOLS', HERE)
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

# tools/build_switch_shaders.ps1's pass list (no scale1 or fragscale, so the 360, 540 and 1080 render heights apply).
PASSES = ('alpha,tess,bonerow,vszero,vsout,pszero,pred,predmul,sext,bool01,sel,alphamask,earlyhoist,ifmerge,dowhile,'
          'selsame,deadcomp,guardsel,lightbranch,nullps,txq,earlyz,gpr32,bonesel,aw4')


def main():
    if len(sys.argv) < 2 or sys.argv[1] not in ('glsl', 'opt', 'variants'):
        sys.exit(__doc__)
    command, args = sys.argv[1], sys.argv[2:]
    if command == 'glsl':
        import deko3d_shaders
        deko3d_shaders.SPIRV_CROSS = os.path.join(TOOLS, 'spirv-cross.exe')
        deko3d_shaders.UAM = os.path.join(TOOLS, 'uam.exe')
        sys.argv = ['deko3d_shaders'] + args + ['--no-uam']
        return deko3d_shaders.main()
    if command == 'opt':
        import re
        import deko3d_glsl_opt
        deko3d_glsl_opt.UAM = os.path.join(TOOLS, 'uam.exe')
        # The tested build's GLSL (2026-11-03) was made before the pass list learnt Renut's "centroid in" inputs: pszero
        # rewrote only the plain ones (the point coordinate). Kept so, so a player's shaders are the tested ones byte
        # for byte (9987 of 9987 against the console build's out/deko3d_shaders/glsl_opt).
        deko3d_glsl_opt.PSIN_RE = re.compile(r'^layout\(location = (\d+)\) in (\w+) (\w+);$', re.M)
        if '--passes' not in args:
            args = args + ['--passes', PASSES]
        sys.argv = ['deko3d_glsl_opt'] + args
        return deko3d_glsl_opt.main()
    import deko3d_variant_cache
    deko3d_variant_cache.UAM = os.path.join(TOOLS, 'uam.exe')
    sys.argv = ['deko3d_variant_cache'] + args
    return deko3d_variant_cache.main()


if __name__ == '__main__':
    sys.exit(main() or 0)
