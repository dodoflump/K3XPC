#!/usr/bin/env python3
"""make_source.py [OUT]: the source as it is published (default build/package/source), and K3XPC-source-1.3.0.zip beside it. Refuses game files, generated code, captures and folders of a user."""
import hashlib, os, re, shutil, sys, zipfile
out = sys.argv[1] if len(sys.argv) > 1 else 'build/package/source'; name = 'K3XPC-source-1.3.0'
top = ['runtime', 'linux', 'online', 'third_party', 'tools', 'tests', 'docs', 'CMakeLists.txt', 'env.sh', '.gitignore', 'README-SOURCE.txt']
skip = re.compile(r'__pycache__|\.pyc$|\.obj$|^docs/github/|pipelines\.k2x$|game_k3\.order$'); files = []
for t in top:
    files += [t] if os.path.isfile(t) else [os.path.join(d, f).replace(os.sep, '/') for d, _, fs in os.walk(t) for f in fs]
files = sorted(f for f in files if not skip.search(f)); known = {'k3x', 'profdata', 'ico', 'png', 'webp'}
vendor_dll = 'third_party/SDL3/lib/x64/SDL3.dll'
assert vendor_dll in files and 'third_party/SDL3/LICENSE.txt' in files
for f in files:
    d = open(f, 'rb').read(); ext = f.rsplit('.', 1)[-1]
    # Only the exact official SDL3 3.5.2 x64 DLL is allowed; all other binary checks remain.
    if f == vendor_dll:
        assert d.startswith(b'MZ') and hashlib.sha256(d).hexdigest() == '8696294431be61b2e91ccfc3dda9378f50415f10a961c21dfa25b1a580566dbf', f
        continue
    assert not re.search(r'\.(psarc|elf|self|sprx|edat|pkg|rap|iso|kzc|foz|spv|pkl|bin|exe|dll|lib|pdb|job|log|dds|wav|bik|zip)$|EBOOT\.(BIN|elf)|pipelines_known|programs_ahead|sub_[0-9A-F]{8}', f, re.I), f
    assert not d.startswith((b'PSAR', b'\x7fELF', b'SCE\0', b'NPD\0', b'KZF', b'\x03\x02\x23\x07', b'MZ', b'PK\x03\x04')), f
    assert b'\0' not in d or ext in known, f + ': not a text'
    assert f.endswith('make_source.py') or not re.search(rb'[A-Z]:.{0,2}Users.[a-z]|@gmail|192\.168\.(?!0\.10\b)|BEGIN [A-Z ]*PRIVATE', d, re.I), f + ': something private'
assert not os.path.exists(out), out + ' is already there: move it away first'
for f in files: os.makedirs(os.path.dirname(os.path.join(out, f)) or out, exist_ok=True); shutil.copyfile(f, os.path.join(out, f))
zp = os.path.join(os.path.dirname(out), name + '.zip')
with zipfile.ZipFile(zp + '.tmp', 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as z:
    for f in files: z.write(f, name + '/' + f)
with zipfile.ZipFile(zp + '.tmp') as z: assert z.testzip() is None and len(z.namelist()) == len(files)
os.replace(zp + '.tmp', zp); print(len(files), 'files,', round(sum(os.path.getsize(f) for f in files) / 1e6, 1), 'MB; zip', round(os.path.getsize(zp) / 1e6, 1), 'MB,', hashlib.sha256(open(zp, 'rb').read()).hexdigest())
