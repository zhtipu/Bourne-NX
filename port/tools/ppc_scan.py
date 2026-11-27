"""Scan every generated function's PowerPC instructions (the code generator's '// op args' comments) and list those
matching a shape, to find engine routines without symbols.

  python -I tools/ppc_scan.py [--gen generated/default] --shape frustum

Shapes:
  frustum: a box-in-convex-volume test (UE3 FConvexVolume::IntersectBox on Xbox 360, VMX): small, few calls, vector
           splats and multiply-adds and a recording vector compare that ends the loop early.
"""
import argparse
import collections
import glob
import os
import re

DEF = re.compile(r'^DEFINE_REX_FUNC\((sub_[0-9A-F]{8})\)')
OP = re.compile(r'^\s*// ([a-z][a-z0-9.+-]*)(?:\s+(.*))?$')


def functions(gen):
    for path in sorted(glob.glob(os.path.join(gen, '*.cpp'))):
        name, ops, calls = None, collections.Counter(), []
        for l in open(path, encoding='utf-8', errors='replace'):
            m = DEF.match(l)
            if m:
                if name:
                    yield name, ops, calls
                name, ops, calls = m.group(1), collections.Counter(), []
                continue
            if name:
                m = OP.match(l)
                if m:
                    ops[m.group(1)] += 1
                    if m.group(1) == 'bl':
                        calls.append((m.group(2) or '').strip())
        if name:
            yield name, ops, calls


def frustum(ops, calls):
    n = sum(ops.values())
    splat = sum(v for k, v in ops.items() if k.startswith('vspltw'))
    madd = sum(v for k, v in ops.items() if k.startswith('vmaddfp'))
    cmp_rec = sum(v for k, v in ops.items() if k.startswith(('vcmpgtfp.', 'vcmpgefp.', 'vcmpbfp.')))
    if n > 400 or len(calls) > 3 or splat < 3 or madd < 3 or cmp_rec < 1:
        return None
    return madd + splat + 4 * cmp_rec - n / 50


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--gen', default='generated/default')
    ap.add_argument('--shape', default='frustum', choices=['frustum'])
    a = ap.parse_args()
    hits = []
    for name, ops, calls in functions(a.gen):
        s = frustum(ops, calls)
        if s is not None:
            hits.append((s, name, sum(ops.values()), ops, calls))
    hits.sort(reverse=True)
    for s, name, n, ops, calls in hits[:40]:
        top = ', '.join(f'{k} {v}' for k, v in ops.most_common(8))
        print(f'{name}  score {s:5.1f}  {n} insns  calls {len(calls)}  | {top}')
    print(f'{len(hits)} matches')


if __name__ == '__main__':
    main()
