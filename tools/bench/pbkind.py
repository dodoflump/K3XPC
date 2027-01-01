# pbkind.py A B: which registers differ in how many draws: addresses (both below 0x02000000) apart from contents
import sys, numpy as np, collections
W = 0x800 + 2048 + 2048 + 1; SKIP = [0x50, 0x60, 0x64, 0x68, 0x6C, 0x100, 0x110, 0x1710, 0x1714, 0x1718, 0x1D6C, 0x1D70, 0x1D74, 0x1FD8, 0x1800, 0x1E10, 0x17C8] # as in pbcmp.py
a, b = (np.fromfile(p, '<u4').reshape(-1, W)[:-1] for p in sys.argv[1:3])
if len(a) != len(b): print('DRAWS', len(a), len(b)); sys.exit()
a[:, [s // 4 for s in SKIP]] = b[:, [s // 4 for s in SKIP]] if len(a) == len(b) else 0; A = collections.Counter(); C = collections.Counter()
for i, k in zip(*np.nonzero(a != b)): (A if max(a[i, k], b[i, k]) < 0x02000000 else C)['%X' % (k * 4)] += 1
print(len(a), 'draws; addresses', dict(A.most_common(4)), 'contents', dict(C.most_common(6)))
