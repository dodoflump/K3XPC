"""difficulty.py [SECONDS]: the running game's DifficultyManager (read only): mode, play time delta, encounters, the difficulty now. Object: [0x15FCF80 + 16]; docs/STATUS.md, issue 71"""
import sys, os, struct, time
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'debug'))
import peek
p = peek.Proc(); u = lambda a: struct.unpack('>I', p.rd(a, 4))[0]; f = lambda a: struct.unpack('>f', p.rd(a, 4))[0]
g = 0x1600000 - 12416; d = u(g + 16); r = u(d + 4)
print('manager %X resource %X mode %d (0 static, 1 dynamic, 2 override) dynamic by default %s' % (d, r, struct.unpack('>i', p.rd(d + 24, 4))[0], p.rd(r + 72, 4).hex()))
n, l = u(r + 12), u(r + 16)
for i in range(min(n, 9)):
    q = u(l + 4 * i); print('  difficulty %d: most %.2f base %.2f least %.2f, +28 %.2f, +32.. %s' % (u(q + 12), f(q + 16), f(q + 20), f(q + 24), f(q + 28), [round(f(q + o), 3) for o in range(32, 64, 4)]))
n, l = u(r + 52), u(r + 56); print('  sum of all par times %.0f, weight %.2f' % (f(r + 64), f(r + 68))); [print('   par', u(l + 20 * i + 4), [round(f(l + 20 * i + o), 1) for o in (8, 12, 16)]) for i in range(min(n, 9))]
for k in range(int(sys.argv[1]) if len(sys.argv) > 1 else 1):
    c = u(d + 12); e = struct.unpack('>i', p.rd(d + 32, 4))[0]; now = ''
    if e >= 0: a = u(d + 44) + 20 * e; now = 'encounter %d: deaths %d revivals %d time %.1f' % (e, u(a + 8), u(a + 12), f(a + 16))
    print('now %.3f: difficulty %d base %.2f, play time delta %.3f; %s' % (f(d + 64), u(c + 12) if c else -1, f(c + 20) if c else 0, f(d + 16), now), flush=True); time.sleep(1)
