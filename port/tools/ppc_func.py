"""Print a generated function's PowerPC instructions (the '// ' comments the code generator writes above each one),
or a summary of it, to recognise engine routines without symbols.

  python -I tools/ppc_func.py sub_82E639B0 [--summary] [--gen generated/default]

--summary: instruction count, calls (bl targets), float/vector/compare counts, loads and stores by offset.
"""
import argparse
import collections
import glob
import os
import re

DEF = re.compile(r'^DEFINE_REX_FUNC\((sub_[0-9A-F]{8})\)')
INSN = re.compile(r'^\s*// ([0-9A-F]{8}): ([a-z0-9.+-]+)\s*(.*)$', re.I)
INSN2 = re.compile(r'^\s*// ([a-z][a-z0-9.+-]*)\s+(.*)$', re.I)


def find(gen, name):
    for path in sorted(glob.glob(os.path.join(gen, '*.cpp'))):
        lines = open(path, encoding='utf-8', errors='replace').read().split('\n')
        for i, l in enumerate(lines):
            m = DEF.match(l)
            if m and m.group(1) == name:
                body = []
                for l2 in lines[i + 1:]:
                    if DEF.match(l2):
                        break
                    body.append(l2)
                return path, body
    return None, None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('name')
    ap.add_argument('--summary', action='store_true')
    ap.add_argument('--gen', default='generated/default')
    a = ap.parse_args()
    path, body = find(a.gen, a.name)
    if body is None:
        raise SystemExit(f'{a.name} not found')
    insns = []
    for l in body:
        m = INSN.match(l) or INSN2.match(l)
        if m:
            g = m.groups()
            insns.append((g[1], g[2]) if len(g) == 3 else (g[0], g[1]))
    if not a.summary:
        print(f'{a.name} ({os.path.basename(path)}), {len(insns)} instructions')
        for op, args in insns:
            print(f'  {op:10s} {args}')
        return
    ops = collections.Counter(op for op, _ in insns)
    calls = collections.Counter(args.strip() for op, args in insns if op == 'bl')
    print(f'{a.name} ({os.path.basename(path)}): {len(insns)} instructions, {len(body)} lines of C++')
    print('  calls:', ', '.join(f'{t} x{n}' for t, n in calls.most_common(20)))
    fl = sum(n for op, n in ops.items() if op.startswith(('f', 'lf', 'stf')))
    vec = sum(n for op, n in ops.items() if op.startswith(('v', 'lvx', 'stvx', 'lvl', 'lvr')))
    print(f'  float ops {fl}, vector ops {vec}, compares {sum(n for op, n in ops.items() if op.startswith(("cmp", "fcmp")))}, '
          f'branches {sum(n for op, n in ops.items() if op.startswith("b"))}')
    print('  top ops:', ', '.join(f'{op} {n}' for op, n in ops.most_common(16)))


if __name__ == '__main__':
    main()
