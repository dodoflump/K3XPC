#!/usr/bin/env python3
"""make_zip.py [FOLDER] [ZIP]: the package as one zip with everything under K3XPC/, and a check that nothing of a game is in it. The updater expects this layout (runtime/src/updater.cpp)."""
import glob, hashlib, os, re, sys, time, zipfile
src, out = (sys.argv[1:] + ['build/package/K3XPC', 'build/package/K3XPC-1.3.0.zip'][len(sys.argv) - 1:])[:2]
files = sorted(os.path.relpath(os.path.join(d, f), src).replace(os.sep, '/') for d, _, fs in os.walk(src) for f in fs)
assert {'SDL3.dll', 'SDL3-LICENSE.txt'} <= set(files), 'Windows package is missing the SDL3 runtime or license'
bad = [f for f in files if re.search(r'pipelines_known|pipelines\.bin|programs_ahead|driver_cache|\.psarc|\.elf$|EBOOT|\.edat|\.sprx|PIC1|ICON0|\.kzc|\.foz|\.spv|userdata|^game/|\.log$|k2x', f, re.I) and not f.startswith('toolchain/')]
assert not bad, bad
bad = [f for f in files if re.search(r'\.(py[cdw]?|bat|cmd|ps1|psm1|vbs|vbe|jse?|wsf|hta|sh|jar|zip)$', f, re.I)]; assert not bad, ('scripts', bad) # none is needed since 1.0.9, and virus scanners guess about them
for f in files: # content: a PS3 archive, program or shader, a Killzone 2 name where players could read it
    d = open(os.path.join(src, f), 'rb').read()
    assert not d.startswith((b'PSAR', b'\x7fELF', b'SCE\0', b'KZF', b'\x03\x02\x23\x07')), f
    if f.endswith('.txt') and not f.startswith('toolchain/'): assert b'K2XPC' not in (d.replace(b'K2XPC-MP', b'') if f == 'THIRD_PARTY.txt' else d) and b'Killzone 2' not in d, f
with zipfile.ZipFile(out + '.tmp', 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as z:
    for f in files: z.write(os.path.join(src, f), 'K3XPC/' + f)
with zipfile.ZipFile(out + '.tmp') as z: assert z.testzip() is None and len(z.namelist()) == len(files)
os.replace(out + '.tmp', out); print(len(files), 'files,', round(os.path.getsize(out) / 1e6, 1), 'MB,', hashlib.sha256(open(out, 'rb').read()).hexdigest())
# Does the update from the version before make every player's PC build the game again (issue 36)? It does when a file the launcher's stamp covers is another one (stamp_of, game_build.cpp)
ver = lambda p: tuple(map(int, re.search(r'K3XPC-(\d+(?:\.\d+)*)\.zip$', p).groups()[0].split('.'))) if re.search(r'K3XPC-(\d+(?:\.\d+)*)\.zip$', p) else ()
old = [p for p in glob.glob('build/package/K3XPC-*.zip') if ver(p) and os.path.abspath(p) != os.path.abspath(out) and (not ver(out) or ver(p) < ver(out))]
if old:
    old = max(old, key=ver); used = lambda p: {i.filename: (i.CRC, i.file_size) for i in zipfile.ZipFile(p).infolist() if re.match(r'K3XPC/(sdk/|tools/|toolchain/llvm/bin/(clang-cl|lld-link)\.exe$)', i.filename)}
    a, b = used(old), used(out); new = sorted(f[6:] for f in a.keys() | b.keys() if a.get(f) != b.get(f)); print('after', os.path.basename(old), 'the game', 'is BUILT AGAIN, because of ' + ', '.join(new) if new else 'is not built again (unless kGameLinkVersion changed)')
