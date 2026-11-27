#!/usr/bin/env python3
"""Dumps every Xbox 360 shader container in The Bourne Conspiracy's cooked packages, for Renut's translator.

UE3 keeps the compiled shaders in each package's shader cache (SeekFreeShaderCache), inside the LZO-compressed body
of the package, so no scan of the files as they are finds them. Each package is unpacked with ue3_unpack.exe
(porting-kit/tools/ue3-unpack) and scanned for shader containers.

Output: <out>/{vs,ps}_<xxh3_64 of the container>.bin, the names Renut's runtime capture uses, so a dumped shader and
a captured one are the same file. Existing files are kept. Prints how many of the runtime captures the dump covers.

  python tools/bourne_dump_shaders.py [--assets ../extracted] [--out out/renut_shader_dump] [--jobs 8]
"""
import argparse
import glob
import os
import re
import struct
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

try:
    import xxhash
except ImportError:
    sys.exit("error: the 'xxhash' module is required (pip install xxhash)")

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
UNPACK = os.environ.get('BOURNE_UE3_UNPACK', 'ue3_unpack.exe')  # a UE3 package unpacker (LZO), on PATH or set here



SHADER_MAGIC = re.compile(rb"\x10\x2a\x11[\x00\x01]")


def find_shader_headers(data):
    """sa2_dump_shaders.py's check without its 4-byte alignment: UE3 serializes each shader's code as a byte array at
    any offset (three in four of Bourne's containers are unaligned)."""
    found = []
    for m in SHADER_MAGIC.finditer(data):
        o = m.start()
        if o + 0x24 > len(data):
            continue
        virt, phys = struct.unpack_from(">II", data, o + 4)
        so = struct.unpack_from(">I", data, o + 0x18)[0]
        if not (0x24 <= virt < 0x10000 and 0 < phys < 0x100000 and o + virt + phys <= len(data) and so + 8 <= virt):
            continue
        poff, psize = struct.unpack_from(">II", data, o + so)
        if poff + psize == phys:
            found.append(o)
    return found


def containers(data):
    for o in find_shader_headers(data):
        virt, phys = struct.unpack_from(">II", data, o + 4)
        yield data[o:o + virt + phys]


def shader_kind(blob):
    # The magic's last byte: 0x00 pixel, 0x01 vertex (as every runtime capture is named).
    return "vs" if blob[3] & 1 else "ps"


def unpack_and_scan(package, tmpdir):
    out = os.path.join(tmpdir, os.path.basename(package) + ".raw")
    r = subprocess.run([UNPACK, package, out], capture_output=True, text=True)
    if r.returncode != 0:
        return package, [], r.stderr.strip()
    try:
        with open(out, "rb") as f:
            data = f.read()
    finally:
        os.remove(out)
    return package, list(containers(data)), ""


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--assets", default=os.path.join(ROOT, "..", "extracted"))
    ap.add_argument("--out", default=os.path.join(ROOT, "out", "renut_shader_dump"))
    ap.add_argument("--captures", default=os.path.join(ROOT, "out", "build", "pc-renut", "shader_capture"))
    ap.add_argument("--jobs", type=int, default=8)
    ap.add_argument("--allow-problems", action="store_true", help="accepted for gpu.cmake's dump command line")
    args = ap.parse_args()
    if not os.path.isfile(UNPACK):
        sys.exit("error: no %s (build porting-kit/tools/ue3-unpack)" % UNPACK)
    packages = sorted(glob.glob(os.path.join(args.assets, "BourneGame", "CookedXenon", "*.xxx")))
    os.makedirs(args.out, exist_ok=True)
    seen, new, failed, with_shaders, manifest = set(), 0, [], 0, []
    with tempfile.TemporaryDirectory() as tmpdir, ThreadPoolExecutor(args.jobs) as pool:
        for package, blobs, err in pool.map(lambda p: unpack_and_scan(p, tmpdir), packages):
            if err:
                failed.append((os.path.basename(package), err))
                continue
            with_shaders += bool(blobs)
            for blob in blobs:
                name = "%s_%016x.bin" % (shader_kind(blob), xxhash.xxh3_64_intdigest(blob))
                if name in seen:
                    continue
                seen.add(name)
                manifest.append((name, len(blob), os.path.basename(package)))
                path = os.path.join(args.out, name)
                if not os.path.exists(path):
                    with open(path, "wb") as f:
                        f.write(blob)
                    new += 1
    with open(os.path.join(args.out, "manifest.csv"), "w") as f:
        f.write("name,size,package\n")
        f.writelines("%s,%d,%s\n" % row for row in sorted(manifest))
    print("%d packages, %d with shaders, %d failed; %d distinct shaders (%d new in %s)" %
          (len(packages), with_shaders, len(failed), len(seen), new, args.out))
    for name, err in failed[:10]:
        print("  failed: %s: %s" % (name, err))
    captured = {os.path.basename(p) for p in glob.glob(os.path.join(args.captures, "*.bin"))}
    if captured:
        covered = len(captured & seen)
        print("runtime captures covered by the dump: %d of %d" % (covered, len(captured)))
        missing = sorted(captured - seen)
        for name in missing[:10]:
            print("  not in any package: %s" % name)


if __name__ == "__main__":
    main()
