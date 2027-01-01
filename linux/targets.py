# The programs, read by ninja.py: K3XPC, the game module as made here for development, and the test programs (which hold the game code themselves)
GEN = 'build/linux/gen'; os.makedirs(GEN, exist_ok=True); subprocess.check_call([sys.executable, 'linux/game/exports.py', 'runtime/game/k2xpc_game.def', GEN, 'runtime/game/kz2_calls.def'])
GV = E.get('KZ_GAME_VARIANT', ''); GD = 'build/linux/game' + GV  # KZ_GAME_VARIANT=name with KZ_GAME_EXTRA=flags: another game module beside it, for comparisons
GF = f'--target=x86_64-unknown-linux-gnu -nostdinc -isystem {E["CI"]} -isystem linux/game -include linux/game/prefix.h -fPIC -fvisibility=hidden -std=c++20 -O2 -march=x86-64-v3 -ffp-contract=off -fno-strict-aliasing -fno-math-errno -fno-exceptions -fno-rtti -fno-stack-protector -DKZ_GAME_DLL -DKZ_GAME=3 -D__MM_MALLOC_H -Iruntime/include -Wno-unused-label -Wno-unused-variable -fprofile-use=tools/pgo/game_linux_k3.profdata -fsplit-machine-functions -mtune=znver2 -fno-unroll-loops -fno-vectorize -fno-slp-vectorize -mllvm -enable-ext-tsp-block-placement=1 -falign-loops=1 -DKZ_RARE_KEEPS_ALL -Wno-profile-instr-unprofiled -Wno-profile-instr-out-of-date -Wno-backend-plugin -Wno-duplicate-decl-specifier' + ' ' + E.get('KZ_GAME_EXTRA', '') # the player's: game_build.cpp
p('gf =', GF); p('rule gc\n  command = clang++ $gf $x -c $in -o $out\n  description = $in')
p(f'build {GD}/exports.o: gc {GEN}/exports.cpp'); p(f'build {GD}/game_module.o: gc runtime/game/game_module.cpp'); p(f'build {B}/trampolines.o: gc {GEN}/trampolines.S\n  gf = --target=x86_64-unknown-linux-gnu'); p(f'build {B}/missing.o: gc {GEN}/missing.S\n  gf = --target=x86_64-unknown-linux-gnu'); MISS = [B + '/missing.o']
# The game's code as made here for development (generated/, docs/BUILD.md), with its two headers read once
p('rule pch\n  command = clang++ $gf $x -x c++-header $in -o $out\n  description = $out'); os.makedirs(GD, exist_ok=True); PX = '-fno-slp-vectorize -Igenerated/ppu'; SX = '-frounding-math -fdenormal-fp-math=preserve-sign -Igenerated/spu'
def once(p, s):
    if not os.path.exists(p) or open(p).read() != s: open(p, 'w', newline='\n').write(s)
once(GD + '/ppu_pch.h', '#include "ppu_funcs.h"\n'); once(GD + '/spu_pch.h', '#include "kz/spu_ops.h"\n#include "spu_after.h"\n'); HD = ' '.join(f.replace('\\', '/') for f in glob.glob('runtime/include/kz/*.h')) + ' linux/game/prefix.h linux/game/spu_after.h'
p(f'build {GD}/ppu.pch: pch {GD}/ppu_pch.h | generated/ppu/ppu_funcs.h {HD}\n  x = {PX}'); p(f'build {GD}/spu.pch: pch {GD}/spu_pch.h | {HD}\n  x = {SX}')
game = [GD + '/game_module.o', GD + '/exports.o']
for d, x in (('ppu', PX), ('spu', SX)):
    kept = [f'generated/spu/{f}' for f in re.findall(r'\w+\.cpp', open('generated/spu/CMakeLists.txt').read())] if d == 'spu' else glob.glob('generated/ppu/ppu_*.cpp') # what the generator lists: files of an earlier one may lie beside them
    for f in sorted(kept, key=lambda f: -os.path.getsize(f)): f = f.replace('\\', '/'); b = f'{GD}/{d}/{os.path.basename(f)[:-4]}.o'; game.append(b); p(f'build {b}: gc {f} | {GD}/{d}.pch\n  x = -include-pch {GD}/{d}.pch {x}')
p('rule so\n  command = ld.lld.exe @$out.rsp -o $out\n  rspfile = $out.rsp\n  rspfile_content = -shared ' + E.get('KZ_GAME_LINK', '') + ' -O1 --gc-sections --icf=safe -z now -z relro -z noexecstack --hash-style=gnu -soname k3xpc_game.so $in\n  description = $out'); p(f'build build/linux/k3xpc_game{GV}.so: so', ' '.join(game))
LIBS = 'build/linux/ffmpeg/libffh264.so ' + LIBS; EXP = '--export-dynamic-symbol=exit --export-dynamic-symbol=kz_* --export-dynamic-symbol=_Z*kz_* --export-dynamic-symbol=_Z12sub_* --export-dynamic-symbol=_ZN2kz*'
main = cc('runtime/src/main.cpp', '-DK3XPC_GUI', 'main_k3xpc'); rest = [o for s, o in OB.items() if not s.endswith('/main.cpp')] + MISS; gpu = [o for s, o in OB.items() if '/gpu/' in s] + [OB['linux/src/' + n] for n in ('winlite.cpp', 'window_thread.cpp', 'canvas.cpp', 'pads.cpp')] + [OB['runtime/src/port_text.cpp']]
link(OUT + '/K3XPC', [main, B + '/trampolines.o'] + rest, EXP + ' ' + LIBS)
T = '-Wno-unused-function -Iruntime/src'
link('build/linux/services_tests', [cc(f.replace('\\', '/'), T) for f in sorted(glob.glob('tests/services/*.cpp')) if 'test_net' not in f] + rest + game, LIBS); link('build/linux/spurs_tests', [cc('tests/spurs/test.cpp', T)] + rest + game, LIBS)
link('build/linux/online_tests', [cc(f.replace('\\', '/'), T) for f in sorted(glob.glob('tests/online/test*.cpp'))] + [B + '/trampolines.o'] + rest, EXP + ' ' + LIBS)
host = cc('tests/rsx/host.cpp', T)
link('build/linux/rsx_tests', [cc(f'tests/rsx/{n}.cpp', T) for n in ('test', 'programs', 'eval')] + [host] + gpu, LIBS); link('build/linux/post_tests', [cc('tests/post/test.cpp', T), host] + gpu, LIBS); link('build/linux/rsxreplay', [cc('tools/rsxreplay.cpp', T), host] + gpu, LIBS)
p('build all: phony build/linux/K3XPC build/linux/k3xpc_game.so build/linux/services_tests build/linux/spurs_tests build/linux/rsx_tests build/linux/post_tests build/linux/rsxreplay')
# ppurecomp, the PowerPC recompiler the player's Deck runs
link('build/linux/ppurecomp', [cc(f'tools/ppurecomp/{n}.cpp', '-O2') for n in ('main', 'emit', 'regs')] + [cc(f'tools/spurecomp/spu_{n}.cpp', '-O2') for n in ('program', 'analyze', 'flow', 'scalar', 'pairs', 'waves', 'emit')] + [cc('linux/src/tool_threads.cpp', '-O2')])
# jobrun: captured SPU jobs again with the code of a game module, for comparisons; what else the module wants from the runtime ends the program
UN = subprocess.run(['llvm-nm', '-D', '-u', 'build/linux/k3xpc_game.so'], capture_output=True, text=True).stdout.split() if os.path.exists('build/linux/k3xpc_game.so') else []
once(GEN + '/jobrun_missing.S', '.text\n' + ''.join(f'.weak {n}\n{n}:\n' for n in UN if n.startswith('_Z') and 'spu_' not in n) + ' ud2\n.section .note.GNU-stack,"",@progbits\n')
p(f'build {B}/jobrun_missing.o: gc {GEN}/jobrun_missing.S\n  gf = --target=x86_64-unknown-linux-gnu')
link('build/linux/jobrun', [cc('linux/tools/jobrun.cpp', '-O2'), OB['linux/src/huge_text.cpp'], OB['runtime/src/probe_search.cpp'], B + '/jobrun_missing.o'], '--export-dynamic')
