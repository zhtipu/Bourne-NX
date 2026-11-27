"""Unpack and repack an Xbox 360 UE3 cooked Coalesced.ini (seen in The Bourne Conspiracy, 2008).

Layout (big-endian): u32 string count (two per file: its name, its text), then per string a u32 length (the
terminating NUL included) and that many bytes. The characters are XORed with ONE key stream that runs on through the
whole file: each string continues where the previous one stopped, and its NUL is stored plain and takes no key byte.
So a string whose length changes moves the key under every later one: pack re-encrypts everything from the start.

  python -I coalesced.py unpack <Coalesced.ini> <out dir>      text files plus manifest.json
  python -I coalesced.py pack <out dir> <new Coalesced.ini>
  python -I coalesced.py findkey <Coalesced.ini>               the key period and bytes (index of coincidence)

The key the Bourne file uses is in KEY below (the stream starts at its first byte); another game may differ (findkey,
then rotate the result so the first file name decodes).
"""
import json
import os
import struct
import sys

KEY = b'as;dwepo2345098]qw]{}p2039458pseasdfzcvvp;aseiurwefsdcfszdcvn'


def read_strings(raw):
    count, = struct.unpack('>I', raw[:4])
    off, out = 4, []
    for _ in range(count):
        n, = struct.unpack('>I', raw[off:off + 4])
        out.append(raw[off + 4:off + 4 + n])
        off += 4 + n
    if off != len(raw):
        raise SystemExit(f'{len(raw) - off} bytes after the last string: not this layout')
    return out


class Stream:
    def __init__(self):
        self.pos = 0

    def xor(self, data):
        n = len(KEY)
        out = bytes(b ^ KEY[(self.pos + i) % n] for i, b in enumerate(data))
        self.pos += len(data)
        return out


def decode(stream, data):
    if not data.endswith(b'\0'):
        raise SystemExit('a string without its plain NUL: not this layout')
    return stream.xor(data[:-1])


def encode(stream, text):
    return stream.xor(text) + b'\0'


def safe_name(name):
    return name.replace('\\', '/').lstrip('./').replace('/', '__')


def unpack(src, dst):
    strings = read_strings(open(src, 'rb').read())
    os.makedirs(dst, exist_ok=True)
    s, files = Stream(), []
    for i in range(0, len(strings), 2):
        name = decode(s, strings[i]).decode('latin-1')
        text = decode(s, strings[i + 1])
        out = safe_name(name)
        open(os.path.join(dst, out), 'wb').write(text)
        files.append({'name': name, 'file': out})
        print(f'{out}  ({len(text)} bytes)')
    json.dump({'files': files}, open(os.path.join(dst, 'manifest.json'), 'w'), indent=1)


def pack(src, dst):
    man = json.load(open(os.path.join(src, 'manifest.json')))
    s = Stream()
    parts = [struct.pack('>I', 2 * len(man['files']))]
    for f in man['files']:
        for data in (f['name'].encode('latin-1'), open(os.path.join(src, f['file']), 'rb').read()):
            enc = encode(s, data)
            parts += [struct.pack('>I', len(enc)), enc]
    open(dst, 'wb').write(b''.join(parts))
    print(f'{dst}: {sum(map(len, parts))} bytes')


def findkey(src):
    c = max(read_strings(open(src, 'rb').read()), key=len)[:-1]
    w = [0] * 256
    for ch in range(97, 123):
        w[ch] = 3
    for ch in b' =.\\_[]\r\n0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ':
        w[ch] = 1
    for ch in list(range(1, 9)) + list(range(14, 32)) + list(range(127, 256)):
        w[ch] = -6
    n = min(len(c), 40000)
    ic = sorted(((sum(1 for i in range(n - s) if c[i] == c[i + s]) / (n - s), s) for s in range(1, 400)),
                reverse=True)[:6]
    period = min(s for _, s in ic)
    key = []
    for col in range(period):
        h = [0] * 256
        for x in c[col::period]:
            h[x] += 1
        nz = [(x, k) for x, k in enumerate(h) if k]
        key.append(max(range(256), key=lambda k: sum(cnt * w[x ^ k] for x, cnt in nz)))
    print(f'period {period}: {bytes(key)!r} (a rotation of the key)')


if __name__ == '__main__':
    if len(sys.argv) < 3 or sys.argv[1] not in ('unpack', 'pack', 'findkey'):
        raise SystemExit(__doc__)
    {'unpack': lambda: unpack(sys.argv[2], sys.argv[3]), 'pack': lambda: pack(sys.argv[2], sys.argv[3]),
     'findkey': lambda: findkey(sys.argv[2])}[sys.argv[1]]()
