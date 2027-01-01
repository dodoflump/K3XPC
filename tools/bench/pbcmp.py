# pbcmp.py A B: two files of replay --pb: is the graphics chip in the same state at every draw?
import sys, numpy as np
W = 0x800 + 2048 + 2048 + 1
a, b = (np.fromfile(p, '<u4').reshape(-1, W) for p in sys.argv[1:3]); print(len(a) - 1, 'and', len(b) - 1, 'draws')
# what says nothing about the picture of a draw: labels and numbers for the processor, waits, the caches' commands
skip = [0x50, 0x60, 0x64, 0x68, 0x6C, 0x100, 0x110, 0x1710, 0x1714, 0x1718, 0x1D6C, 0x1D70, 0x1D74, 0x1FD8, 0x1800, 0x1E10 // 1, 0x17C8]
keep = np.ones(W, bool); keep[[m // 4 for m in skip]] = False
n = min(len(a), len(b)); d = (a[:n] != b[:n]) & keep; draws = np.flatnonzero(d[:-1].any(1)); print('draws that differ:', len(draws), draws[:12].tolist())
cols = np.flatnonzero(d[:-1].any(0)); name = lambda c: '%04X' % (c * 4) if c < 0x800 else 'const %d.%d' % ((c - 0x800) // 4, c % 4) if c < 0x1000 else 'vp %d' % (c - 0x1000) if c < 0x1800 else 'the draw'
for c in cols[:40]: k = np.flatnonzero(d[:-1, c]); print('  %-12s %4d draws, first %d: %08X %08X' % (name(c), len(k), k[0], a[k[0], c], b[k[0], c]))
end = np.flatnonzero(d[-1]); print('at the end:', [name(c) for c in end[:30]])
