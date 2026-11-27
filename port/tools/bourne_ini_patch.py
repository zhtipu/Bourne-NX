"""Bourne: the game's own engine settings ([SystemSettings] of Xe-BourneEngine.ini inside the cooked Coalesced.ini),
changed for the port. Edit SETTINGS, run, copy the output over the game's file (keep the original as .orig).

  python -I tools/bourne_ini_patch.py <original Coalesced.ini> <patched Coalesced.ini> [KEY ...]

With KEYs only those of SETTINGS are applied (to test one at a time).

Uses tools/ue3-coalesced/coalesced.py (the file is XOR-obfuscated). Values the game shipped with are in the
comments. A key missing from the section is an error, so a typo cannot pass silently.
"""
import importlib.util
import os
import sys
import tempfile

KIT = os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))), 'tools',
                   'ue3-coalesced', 'coalesced.py')

SECTION = 'Xe-BourneEngine.ini'
SETTINGS = {
    'MotionBlur': 'False',           # True: camera and object motion blur (the blur on Bourne when the camera turns)
    'LensFlares': 'False',           # True
    # 2: the highest; 1 drops high-detail-only meshes and emitters. 0 was tried (2026-11-04): the open bazaar view kept
    # its 2,470 draws a frame (its props carry no detail mode), so 1 stays.
    'DetailMode': '1',
    'SkeletalMeshLODBias': '1',      # 0: characters one LOD lower (fewer vertices to skin)
    'ParticleLODBias': '1',          # 0: particle systems one LOD lower
    'QualityBloom': 'False',         # True: the cheaper bloom blur (bloom itself stays)
    'Distortion': 'False',           # True: heat haze and refraction (needs a copy of the scene per pass)
    'DropParticleDistortion': 'True',  # False
    'CompositeDynamicLights': 'True',  # False: small dynamic lights folded into the light environments (fewer passes)
    'MaxAnisotropy': '2',            # 4
    # 32: a character's own (per-object) shadow smaller than this many texels is not drawn at all. Every one costs a
    # shadow map clear, a depth resolve and a break of the scene's render pass; a third of the bazaar's were under 192
    # (distant passers-by, hardly visible at 540p).
    'MinShadowResolution': '160',
    # Normal and specular maps one mip lower: less texture memory and bandwidth, hardly visible at 540p (the colour
    # maps stay full size).
    **{f'TEXTUREGROUP_{g}{m}': '(MinLODSize=1,MaxLODSize=4096,LODBias=1)'  # LODBias=0
       for g in ('World', 'Character', 'Weapon', 'Vehicle') for m in ('NormalMap', 'Specular')},
    # Left as shipped, candidates if more is needed: DepthOfField (cutscene look), Bloom, DynamicDecals,
    # LightEnvironmentShadows (the characters' own shadows), the colour map groups' LODBias.
}


def main(src, dst, only=()):
    spec = importlib.util.spec_from_file_location('coalesced', KIT)
    co = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(co)
    with tempfile.TemporaryDirectory() as tmp:
        co.unpack(src, tmp)
        name = next(f for f in os.listdir(tmp) if SECTION in f)
        path = os.path.join(tmp, name)
        lines = open(path, 'rb').read().decode('latin-1').split('\r\n')
        start = lines.index('[SystemSettings]')
        end = next(i for i in range(start + 1, len(lines)) if lines[i].startswith('['))
        left = {k: v for k, v in SETTINGS.items() if not only or k in only}
        for i in range(start + 1, end):
            key = lines[i].split('=', 1)[0]
            if key in left:
                print(f'{lines[i]} -> {key}={left[key]}')
                lines[i] = f'{key}={left.pop(key)}'
        if left:
            raise SystemExit(f'not in [SystemSettings]: {", ".join(left)}')
        open(path, 'wb').write('\r\n'.join(lines).encode('latin-1'))
        co.pack(tmp, dst)


if __name__ == '__main__':
    if len(sys.argv) < 3:
        raise SystemExit(__doc__)
    main(sys.argv[1], sys.argv[2], sys.argv[3:])
