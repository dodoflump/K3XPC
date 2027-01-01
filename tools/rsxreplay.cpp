// Replays a command-stream capture (KZ_CAPTURE, see runtime/src/rsx_main.cpp) without the engine.
//   rsxreplay FILE [--window] [--validate] [--loop N] [--shot PREFIX] [--height LINES] [--width PIXELS] [--surface HEXEA,PITCH,W,H] [--until DRAWCALL] [--seed HEXEA,FILE]
// --fast, for timing with --loop (docs/RENDERER.md, "Killzone 3 performance"): from the second round on, memory that already holds what the capture writes, or that a surface holds, is left
// alone. The rounds then cost what the commands cost, and at 2160 lines the graphics card is kept busy. The picture is not the game's: what the game wrote over a surface is left out.
// --still: memory that already holds what the capture writes is left alone from the first round on; the picture stays the game's. --runs: plain commands go to backend_run as they stand in the command buffer, many packets at a time, as in the game (gcm.cpp).
// --memory FILE brings every surface back to guest memory at the end and writes a sum of each page of video and main memory: at 720 lines two ways of drawing must leave the same bytes (build/samebytes.py).
// --shot writes PREFIX<flip>.bmp for each flip. --surface writes that surface's texels at the end as PREFIXsurface.bmp.
#define NOMINMAX
#include <windows.h>
#include "../tests/rsx/host.h"
#include "../runtime/src/gcm.h"
#include "../runtime/src/gpu/watch.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
using namespace rsx;
namespace rsx { extern std::string kz_shot_now; extern bool kz_shot_more; u32 backend_run(const u32* w, u32 words); }
static void shot(u32 ea, u32 pitch, u32 w, u32 h, const std::string& name) { TexDesc d; d.ea = ea; d.pitch = pitch; d.w = (u16)w; d.h = (u16)h; d.fmt = 0x85; d.linear = 1; image_to_bmp(texture_get(d), name.c_str()); }
int main(int argc, char** argv) {
    if (argc < 2) { fprintf(stderr, "usage: rsxreplay FILE [--window] [--validate] [--loop N] [--shot PREFIX] [--height LINES] [--width PIXELS] [--surface EA,PITCH,W,H] [--until DRAW]\n"); return 2; }
    VulkanOptions o; o.window = false; int loops = 1; bool fast = false, still = false, runs = false; std::vector<u32> line; auto line_out = [&] { for (size_t at = 0; at < line.size();) { const u32 n = backend_run(&line[at], (u32)std::min<size_t>(line.size() - at, 1024)); if (!n) { fprintf(stderr, "replay: a run stopped at %08X\n", __builtin_bswap32(line[at])); exit(1); } at += n; } line.clear(); }; std::string prefix, memory; u32 sf[4]{}; u32 until = ~0u; std::vector<std::pair<u32, std::string>> seeds; // --seed HEXEA,FILE: raw bytes put in guest memory before the replay, e.g. a surface as the live game had it
    for (int i = 2; i < argc; i++) { std::string a = argv[i]; auto next = [&] { if (++i >= argc) { fprintf(stderr, "%s needs a value\n", a.c_str()); exit(2); } return argv[i]; };
        if (a == "--window") o.window = true; else if (a == "--fast") fast = true; else if (a == "--still") still = true; else if (a == "--runs") runs = true; else if (a == "--validate") o.validate = true; else if (a == "--surfaces") kz_shot_more = true; /* with --shot: as F9 writes them */ else if (a == "--loop") loops = atoi(next()); else if (a == "--memory") memory = next(); else if (a == "--shot") prefix = next(); else if (a == "--height") o.height = atoi(next()); else if (a == "--width") o.width = atoi(next()); else if (a == "--until") until = atoi(next()); else if (a == "--seed") { std::string v = next(); size_t c = v.find(','); if (c == std::string::npos) return 2; seeds.emplace_back((u32)strtoul(v.c_str(), nullptr, 16), v.substr(c + 1)); } else if (a == "--surface") { if (sscanf(next(), "%x,%u,%u,%u", &sf[0], &sf[1], &sf[2], &sf[3]) != 4) return 2; } else { fprintf(stderr, "unknown option %s\n", a.c_str()); return 2; } }
    FILE* f = fopen(argv[1], "rb"); if (!f) { fprintf(stderr, "cannot open %s\n", argv[1]); return 1; } std::vector<u8> d; _fseeki64(f, 0, SEEK_END); d.resize((size_t)_ftelli64(f)); rewind(f); if (fread(d.data(), 1, d.size(), f) != d.size() || d.size() < 4 || memcmp(d.data(), "KZC1", 4)) { fprintf(stderr, "not a capture\n"); return 1; } fclose(f);
    host_init(); if (still) for (size_t p = 4; p + 16 <= d.size();) { u32 h[4]; memcpy(h, &d[p], 16); p += 16; if (p + h[3] > d.size()) break; if (h[0] == 2) mem_commit(h[1], h[3]); p += h[3]; } memset(host_io, 0xFF, sizeof host_io); backend_start(o); u32 flips = 0, draws = 0; bool stop = false; u64 t0 = gcm_time_ns(), words = 0, busy = 0;
    for (auto& [ea, file] : seeds) { FILE* g = fopen(file.c_str(), "rb"); if (!g) { fprintf(stderr, "cannot open %s\n", file.c_str()); return 1; } std::vector<u8> b; _fseeki64(g, 0, SEEK_END); b.resize((size_t)_ftelli64(g)); rewind(g); fread(b.data(), 1, b.size(), g); fclose(g); guest_write(ea, (u32)b.size()); mem_commit(ea, (u32)b.size()); memcpy(g_mem + ea, b.data(), b.size()); }
    for (int l = 0; l < loops && !stop; l++) for (size_t p = 4; p + 16 <= d.size() && !stop;) {
        u32 h[4]; memcpy(h, &d[p], 16); p += 16; if (p + h[3] > d.size()) break; const u8* q = &d[p]; p += h[3];
        if (runs && h[0] == 1 && h[1] >= 0x100 && h[1] < 0x2000 && (h[1] < 0x1D6C || h[1] > 0x1D74)) { // the words of its packet, as the engine wrote them
            if (h[1] == BEGIN_END && !h[2] && ++draws >= until) stop = true; words++; const u32 m = h[1], lim = m < 0x1D6C ? 0x1D6C : m >= 0x1EFC && m < 0x1F80 ? 0x1F80 : 0x2000; u32 n = 1; const size_t head = line.size(); line.push_back(0); line.push_back(__builtin_bswap32(h[2]));
            while (n < 33 && m != BEGIN_END && p + 16 <= d.size()) { u32 k[4]; memcpy(k, &d[p], 16); if (k[0] != 1 || k[1] != m + n * 4 || k[1] >= lim || k[1] == BEGIN_END) break; line.push_back(__builtin_bswap32(k[2])); n++; words++; p += 16; } line[head] = __builtin_bswap32(n << 18 | m); if (stop) line_out(); continue; }
        const bool there = h[0] == 2 && ((fast && l && watch_is_gpu_owned(h[1], h[3])) || (((fast && l) || still) && !watch_is_gpu_owned(h[1], h[3]) && !memcmp(g_mem + h[1], q, h[3])));
        if (runs && !line.empty() && !there) line_out();
        switch (h[0]) {
        case 1: if (h[1] == BEGIN_END && !h[2] && ++draws >= until) stop = true; words++; backend_method(h[1], h[2]); break;
        case 2: if (there) break; guest_write(h[1], h[3]); mem_commit(h[1], h[3]); memcpy(g_mem + h[1], q, h[3]); break;
        case 3: { u32 s[2]; memcpy(s, q, 8); if (!prefix.empty()) kz_shot_now = prefix + std::to_string(flips) + ".bmp"; flips++; { extern u64 host_flips; host_flips++; } backend_flip(h[1], h[2], s[0], s[1]); break; }
        case 4: backend_sync(); break; case 5: host_io[h[1]] = (unsigned short)h[2]; break; case 6: backend_tick((int)h[1]); break; case 7: backend_set_register(h[1], h[2]); break;
        }
    }
    line_out(); busy = gcm_time_ns() - t0; printf("replay: %u flips, %u draws, %llu methods in %.1f ms, of which %.1f ms waiting for the GPU: %.2f us per draw\n", flips, draws, words, busy / 1e6, stat_wait_us / 1e3, (busy / 1e3 - stat_wait_us) / (draws ? draws : 1));
    if (sf[1]) shot(sf[0], sf[1], sf[2], sf[3], prefix + "surface.bmp");
    if (!memory.empty()) { FILE* o = fopen(memory.c_str(), "wb"); if (!o) return 1;
        for (auto [from, to] : { std::pair{ 0xC0000000u, 0xCF900000u }, { 0x20000000u, 0x30000000u } }) for (u32 a = from; a < to;) { MEMORY_BASIC_INFORMATION m; VirtualQuery(g_mem + a, &m, sizeof m); const u32 e = (u32)std::min<u64>(to, (u64)((u8*)m.BaseAddress + m.RegionSize - g_mem));
            if (m.State == MEM_COMMIT) { guest_read(a, e - a); for (u32 q = a; q < e; q += 4096) { u64 v[2] = { q, hash_bytes(g_mem + q, 4096) }; fwrite(v, 8, 2, o); } } a = e; } fclose(o); }
    backend_wait(); backend_report(); vk_shutdown(); fprintf(stderr, "%u flips, %u draws, %u validation errors\n", flips, draws, vk_errors.load()); fflush(nullptr); _exit(vk_errors ? 1 : 0); // as the game: some of its threads still run, and one run in twenty fell over the objects that `return` takes down under them
}
