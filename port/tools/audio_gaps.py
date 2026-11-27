"""Counts dropouts in a float WAV (audio_dump_output_s): 5 ms windows that are near silent between loud ones.
  python tools/audio_gaps.py <wav> [from_s] [to_s]"""
import os, struct, sys
import numpy as np


def main():
    path = sys.argv[1]
    a, b = (float(sys.argv[2]), float(sys.argv[3])) if len(sys.argv) > 3 else (0.0, 1e9)
    d = open(path, 'rb').read()
    i, fmt, data = 12, None, None
    while i + 8 <= len(d):
        cid, size = d[i:i + 4], struct.unpack('<I', d[i + 4:i + 8])[0]
        if cid == b'fmt ':
            fmt = struct.unpack('<HHIIHH', d[i + 8:i + 24])
        elif cid == b'data':
            data = d[i + 8:i + 8 + size]
        i += 8 + size + (size & 1)
    tag, ch, sr, _, _, bits = fmt
    x = np.frombuffer(data, dtype=np.float32 if tag == 3 else np.int16).astype(np.float32)
    if tag != 3:
        x /= 32768
    x = x.reshape(-1, ch).mean(axis=1)
    x = x[int(a * sr):int(b * sr)]
    win = sr // 200
    n = len(x) // win
    rms = np.sqrt((x[:n * win].reshape(n, win) ** 2).mean(axis=1))
    holes = [k for k in range(2, n - 2) if rms[k] < 0.002 and rms[k - 2] > 0.02 and rms[k + 2] > 0.02]
    print('%s: %.1f s, mean rms %.4f, dropouts %d' % (os.path.basename(path), n / 200, rms.mean(), len(holes)))
    print('  at', ' '.join('%.2f' % (a + k / 200) for k in holes[:40]))


if __name__ == '__main__':
    main()
