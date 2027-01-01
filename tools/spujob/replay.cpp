// Runs captured SPU jobs (KZ_JOB_CAP, runtime/src/spurs.cpp) again without the game: how long the translated code takes, and whether it still writes the same bytes.
//   replay [--n N] [--cold] [--mix] [--check] [--sample FILE] [--core K] FILE.job ..
// Each job runs N times (default 200) from the same local store, registers and memory. Printed: the median and the fastest run in microseconds, and a hash of the local store, the registers the
// caller may read and every line of memory after the run; two builds that print the same hash computed the same. --check: one run in which every transfer is hashed in order and compared
// with what the job wrote in the game. --cold: the memory the job reads is flushed from the caches before each run. --sample FILE: where the code was, every 100 us or so (prof.py's format).
// --coldls: so is the local store. --check --log DIR: the reads of each job in order, four words per event (G read, P write, W wait for tags, C command), to DIR/NAME.job.gets.
// --trace FILE: one run of the first job a step at a time: the address (from the start of the module) of every instruction it executes, 32 bits each (tools/bench/trace.py).
// --watch ADDR: one run of the first job a step at a time: who changes the word at this local store address.
// --garbage: other values than in the game in $13..$79, which no caller sets: what then comes out different never had a meaning.
// --mix: the jobs run in turns, N rounds, so that each finds the caches and the branch predictor as the others left them, as in the game.
// One thread, no other SPU: atomic commands always succeed.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <psapi.h>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>
#include <kz/spu_context.h>
#pragma comment(lib, "psapi.lib")
using namespace kz; typedef uint8_t u8; typedef uint32_t u32; typedef uint64_t u64;

static u8* g_mem; alignas(64) static u32 zero_sleep[16]; static std::string cur; static bool checking; static const char* logdir; static FILE* glog; static FILE* gdata; static u64 put_hash; static u32 puts_, gets_, wid; static bool atomic_ready; static u32 atomic_status, res_ea; static u8 res_data[128];
static const SpuProgram* policy; static u32 policy_at; struct Plug { const SpuProgram* p; u32 base; }; static std::vector<Plug> plugs; static const SpuProgram* job; static u32 job_base; static const SpuProgram* job_now() { return job; }
[[noreturn]] static void die(const char* f, u32 a = 0, u32 b = 0) { printf("%s: ", cur.c_str()); printf(f, a, b); printf("\n"); fflush(stdout); TerminateProcess(GetCurrentProcess(), 2); }
static u32 be32(const u8* p) { u32 v; memcpy(&v, p, 4); return __builtin_bswap32(v); }
static const SpuProgram* job_now(); // Killzone 3's particle manager (wws06) writes 48-byte records whose last word it builds in a register it never sets ($33 at 095A4): whatever another function left there. It is left out.
static void put_note(u32 ea, u32 n, const u8* d) { const bool pm = !strcmp(job_now()->name, "wws06"); const u32 skip = pm && n == 0x30 ? 0x2C : pm && n == 0xE0 ? 0x8C : ~0u; // (0xE0: a record that holds a copy of one)
    auto mix = [&](u8 b) { put_hash = (put_hash ^ b) * 1099511628211ull; }; for (int k = 0; k < 4; k++) mix((u8)(ea >> 8 * k)); for (int k = 0; k < 4; k++) mix((u8)(n >> 8 * k)); for (u32 i = 0; i < n; i++) if (skip == ~0u || i - skip > 3) mix(d[i]); puts_++; }
// --dma: when in the run each transfer came: median of all runs, us from the start.
static const char* lsdir; // --ls DIR: the local store after each job, to DIR/NAME.ls (with --check)
static bool dma_on; static u64 dma_t0; struct Dma { bool put; u32 ea, n; std::vector<double> t; }; static std::vector<Dma> dma; static size_t dma_i;
static void dma_note(bool put, u32 ea, u32 n) { const u64 t = __rdtsc() - dma_t0; if (dma_i == dma.size()) dma.push_back({ put, ea, n, {} }); dma[dma_i++].t.push_back((double)t); }
static void transfer(SpuContext& c, bool put, u32 lsa, u32 ea, u32 n) {
    if (!n) return; if (dma_on) dma_note(put, ea, n); lsa &= kSpuLsMask; if (lsa + n > kSpuLsSize) { const u32 r = kSpuLsSize - lsa; transfer(c, put, lsa, ea, r); transfer(c, put, 0, ea + r, n - r); return; }
    if (put) { if (glog) { const u32 e[4] = { 'P' | c.mfc.tag << 8, ea, n, lsa }; fwrite(e, 4, 4, glog); if (gdata) fwrite(c.ls + lsa, 1, n, gdata); } if (checking) put_note(ea, n, c.ls + lsa); memcpy(g_mem + ea, c.ls + lsa, n); } else { gets_++; if (glog) { const u32 e[4] = { 'G' | c.mfc.tag << 8, ea, n, lsa }; fwrite(e, 4, 4, glog); } memcpy(c.ls + lsa, g_mem + ea, n); }
}
struct Cmd { u32 op, lsa, eal, size, tag; }; static std::vector<Cmd> held; static u32 stalled, stall_notify; // lists that wait at a stall, as spu.cpp has them
static bool run_list(SpuContext& c, Cmd& m) {
    while (m.size) { const u32 a = m.eal & kSpuLsMask, x = be32(c.ls + a), ea = be32(c.ls + a + 4), n = x & 0x7FFF; transfer(c, !(m.op & 0x40), n < 16 ? (m.lsa & ~15u) | (ea & 15) : m.lsa, ea, n); m.lsa = (m.lsa + n + 15) & ~15u; m.eal += 8; m.size -= 8;
        if (x >> 31) { stalled |= 1u << m.tag; stall_notify |= 1u << m.tag; return false; } }
    return true;
}
static bool execute(SpuContext& c, Cmd& m) { if (m.op & 4) return run_list(c, m); transfer(c, !(m.op & 0x40), m.lsa, m.eal, m.size); return true; }
static void resume(SpuContext& c, u32 tag) { stalled &= ~(1u << tag); for (size_t i = 0; i < held.size();) { if (held[i].tag != tag) { i++; continue; } Cmd m = held[i]; if (!execute(c, m)) { held[i] = m; return; } held.erase(held.begin() + i); } c.busy = stalled || !held.empty(); }
namespace kz {
uint32_t spu_rdch(SpuContext& c, uint32_t ch) {
    switch (ch) { case 0: return 0; case 8: return 0x10000000; case 11: return 0; case 13: return c.int_enabled; case 24: { if (glog) { const u32 e[4] = { 'W', c.tag_mask, c.tag_update, 0 }; fwrite(e, 4, 4, glog); } c.tag_requested = 0; const u32 done = c.tag_mask & ~stalled; if (c.tag_update == 2 && done != c.tag_mask) die("waits for a stalled list"); return done; } case 25: { const u32 v = stall_notify; stall_notify = 0; return v; } case 27: atomic_ready = false; return atomic_status; }
    die("read of channel %u", ch);
}
void spu_wrch(SpuContext& c, uint32_t ch, uint32_t v) { switch (ch) { case 1: case 2: case 7: case 69: return; case 22: c.tag_mask = v; return; case 23: c.tag_update = v; c.tag_requested = 1; return; case 26: resume(c, v & 31); return; } die("write of channel %u", ch); }
uint32_t spu_rchcnt(SpuContext& c, uint32_t ch) { switch (ch) { case 0: return 0; case 21: return 16; case 22: case 23: return 1; case 24: return c.tag_requested && (c.tag_update == 0 || !c.tag_mask || (c.tag_update == 2 ? !(c.tag_mask & stalled) : (c.tag_mask & ~stalled) != 0)); case 25: return stall_notify != 0; case 27: return atomic_ready; } die("count of channel %u", ch); }
void spu_mfc_command(SpuContext& c, uint32_t w) {
    const u32 op = w & 0xFF; SpuMfcParams p = c.mfc; if (glog) { const u32 e[4] = { 'C' | p.tag << 8, op, p.size, 0 }; fwrite(e, 4, 4, glog); }
    switch (op) {
    case 0xD0: res_ea = p.eal & ~127u; memcpy(res_data, g_mem + res_ea, 128); memcpy(c.ls + (p.lsa & 0x3FF80), res_data, 128); atomic_status = 4; atomic_ready = true; return;
    case 0xB4: { const bool ok = res_ea == (p.eal & ~127u); if (ok) memcpy(g_mem + res_ea, c.ls + (p.lsa & 0x3FF80), 128); res_ea = 0; atomic_status = ok ? 0 : 1; atomic_ready = true; return; }
    case 0xB0: memcpy(g_mem + (p.eal & ~127u), c.ls + (p.lsa & 0x3FF80), 128); atomic_status = 2; atomic_ready = true; return;
    case 0xC0: return; }
    Cmd m{ op, p.lsa, p.eal, p.size, p.tag };
    if (bool any = false; !held.empty()) { bool wait = op & 7, first = true; for (auto& h : held) if (h.tag == m.tag) { any = true; if (!first) wait = true; first = false; } if (any && wait) { held.push_back(m); return; } }
    if (!execute(c, m)) held.push_back(m); c.busy = stalled || !held.empty();
}
void spu_lines_written(uint32_t, uint32_t) {}
uint32_t spu_stop(SpuContext&, uint32_t sig, uint32_t pc, uint32_t) { die("stop %X at %05X", sig, pc); }
uint32_t spu_halt(SpuContext&, uint32_t pc) { die("halt at %05X", pc); }
uint32_t spu_extern_branch(SpuContext& c, uint32_t target) {
    const u32 ret = spu_word0(c.r[0]) & kSpuLsMask; if (target == 0x808) return kSpuExit; if (target == 0x290) { c.r[3] = spu_pref(wid); return ret; }
    if (policy && target - policy_at < policy->mem_size) return spu_run(c, *policy, policy_at, target, ret);
    if (target - job_base < job->mem_size) return spu_run(c, *job, job_base, target, ret);
    for (auto& g : plugs) if (target - g.base < g.p->mem_size && !memcmp(c.ls + g.base, g.p->guid, 16)) return spu_run(c, *g.p, g.base, target, ret);
    for (u32 a = target & ~15u; a >= 0x3000; a -= 16) if (be32(c.ls + a + 0x20) == 0xC0DEC0DE) { auto* p = spu_find_program(c.ls + a); if (!p || target - a >= p->mem_size) break; plugs.push_back({ p, a }); return spu_run(c, *p, a, target, ret); }
    die("branch to %05X, outside the program", target);
}
uint32_t spu_interrupts_enabled(SpuContext&, uint32_t next) { return next; }
void spu_fatal(const SpuContext&, uint32_t pc, const char* what) { printf("%s: %s at %05X\n", cur.c_str(), what, pc); fflush(stdout); TerminateProcess(GetCurrentProcess(), 2); }
void spu_verify_failed(SpuVec, SpuVec, uint32_t pc) { die("verify failed at %05X", pc); }
void spu_run_again(const char*, uint32_t) {}
}
#ifdef KZ_SPU_STLOG
static FILE* stlog; extern "C" void spu_stored(const u8* ls, u32 a) { if (stlog) { const u32 q = a & 0x3fff0; const u64 ra = (u64)__builtin_return_address(0) - (u64)GetModuleHandleW(nullptr); fwrite(&q, 4, 1, stlog); fwrite(&ra, 4, 1, stlog); fwrite(ls + q, 16, 1, stlog); } }
#endif
static u64 hash(const void* d, size_t n, u64 h) { const u64* p = (const u64*)d; for (size_t i = 0; i < n / 8; i++) h = (h ^ p[i]) * 0x9E3779B97F4A7C15ull, h ^= h >> 29; return h; }
struct Head { char magic[8]; char name[16]; u32 base, target, ret, wid, lines, puts, gets, dec, tag_mask, tag_update, tag_requested, int_enabled, srr0, policy; u64 hash; };
struct Job { Head h; std::vector<SpuVec> regs; SpuMfcParams mfc; std::vector<u8> ls; std::vector<u32> ea; std::vector<u8> data; };
static bool load(const char* n, Job& j) {
    FILE* f = fopen(n, "rb"); if (!f) return false; j.regs.resize(128); j.ls.resize(kSpuLsSize); bool ok = fread(&j.h, sizeof j.h, 1, f) == 1 && !strcmp(j.h.magic, "KZJOB01"); if (ok) { j.ea.resize(j.h.lines); j.data.resize((size_t)j.h.lines * 128);
        ok = fread(j.regs.data(), 16, 128, f) == 128 && fread(&j.mfc, sizeof j.mfc, 1, f) == 1 && fread(j.ls.data(), 1, kSpuLsSize, f) == kSpuLsSize && fread(j.ea.data(), 4, j.h.lines, f) == j.h.lines && fread(j.data.data(), 128, j.h.lines, f) == j.h.lines; } fclose(f); return ok;
}
static u32* trace_buf; static size_t trace_n, trace_max; static u64 trace_base; static bool tracing; static u32 watch_at, watch_n; static const u8* watch_ls;
static LONG CALLBACK fault(EXCEPTION_POINTERS* e) { auto& r = *e->ExceptionRecord; if (r.ExceptionCode == EXCEPTION_SINGLE_STEP) { if (tracing && watch_at) { static u32 last = ~0u; static u64 prev; const u32 v = be32(watch_ls + watch_at); if (v != last) { if (last != ~0u && watch_n++ < 60) printf("  %05X: %08X by replay+%llX\n", watch_at, v, prev - trace_base); last = v; } prev = e->ContextRecord->Rip; e->ContextRecord->EFlags |= 0x100; return EXCEPTION_CONTINUE_EXECUTION; } if (tracing) { if (trace_n < trace_max) trace_buf[trace_n++] = (u32)(e->ContextRecord->Rip - trace_base); e->ContextRecord->EFlags |= 0x100; } return EXCEPTION_CONTINUE_EXECUTION; } if (r.ExceptionCode != EXCEPTION_ACCESS_VIOLATION) return EXCEPTION_CONTINUE_SEARCH; const u64 a = r.ExceptionInformation[1] - (u64)g_mem;
    if (a < 1ull << 32) { if (VirtualAlloc(g_mem + (a & ~4095ull), 4096, MEM_COMMIT, PAGE_READWRITE)) { printf("%s: touches %08llX, which was not captured\n", cur.c_str(), a); return EXCEPTION_CONTINUE_EXECUTION; } }
    printf("%s: access violation at %llX, replay+%llX\n", cur.c_str(), (u64)r.ExceptionInformation[1], (u64)r.ExceptionAddress - (u64)GetModuleHandleW(nullptr)); fflush(stdout); TerminateProcess(GetCurrentProcess(), 3); return 0; }
// --num N: the processor's number, which the job manager hands to every job, is another than in the game (with --check: does the job keep memory by it?)
static int spu_num = -1;
extern "C" bool kz_probe_search(uint8_t* ls, const __m128i* r); // runtime/src/probe_search.cpp
static bool probes = false; // --probes: the light probes' search by hand
// --halves N: Killzone 3's geometry in N parts (spu_halves.h), one after the other on this thread, as the order does not matter to them; how long each took. --part A,B: how much the others get, of 1024 parts.
// --pb FILE: the graphics chip's state at every draw of the geometry job's commands, followed from its first block through all jumps: what the two ways must agree on (tools/bench/pbcmp.py).
struct Piece : SpuBeside { double us = 0; }; static Piece pieces[2]; static int halves = 1; static double own_from, own_us; static u32 halves_done;
static double now_us() { LARGE_INTEGER t, f; QueryPerformanceCounter(&t); QueryPerformanceFrequency(&f); return t.QuadPart * 1e6 / f.QuadPart; }
static void pieces_ready(SpuContext& c) {
    c.beside = nullptr; if (halves < 2) return; for (int k = 0; k < 2; k++) { Piece& p = pieces[k]; if (!p.ls) { p.ls = (u8*)VirtualAlloc(nullptr, kSpuLsSize, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE); p.c = (SpuContext*)_aligned_malloc(sizeof(SpuContext), 64); memset((void*)p.c, 0, sizeof *p.c); p.share = halves == 3 ? 341 : 512; }
        p.start = [](SpuBeside& b, SpuFn work) { const double t = now_us(); work(*b.c, b.ls, 0); static_cast<Piece&>(b).us = now_us() - t; own_from = now_us(); }; p.wait = [](SpuBeside&) { own_us = now_us() - own_from; halves_done++; }; p.next = nullptr; }
    if (halves == 3) pieces[0].next = &pieces[1]; c.beside = &pieces[0];
}
static void follow(const char* to, const std::vector<u32>& lines, const std::vector<u8>& before) {
    auto was = [&](size_t i, u32 k) { return be32(&before[i * 128 + k]); }; u32 at = 0, next = 0, base = 0, off = 0, gate = 0; // the writer's record as the job found it: gate, what comes after, ..., the first block
    for (size_t i = 0; i < lines.size(); i++) for (u32 k = 0; k < 128 && !at; k += 4) { const u32 g = was(i, k); auto word = [&](u32 a) { for (size_t j = 0; j < lines.size(); j++) if (lines[j] == (a & ~127u)) return was(j, a & 127); return 0u; }; const u32 x = lines[i] + k;
        if (g >> 28 == 2 && !(g & 3) && word(x + 4) == g + 12 && word(x + 16) >> 28 == 2) { gate = g; next = g + 12; at = word(x + 16); base = word(x - 0x60 + 0x0C); off = word(x - 0x60 + 0x10); } }
    if (!at) { printf("no writer's record\n"); return; } const u32 first = at; FILE* f = fopen(to, "wb"); std::vector<u32> st(0x800 + 2048 + 2048 + 1), out; u32 n = 0, words = 0, jumps = 0, slot = 0, vslot = 0, gates = 0; u64 drawn = 0; bool open = false;
    auto committed = [](u32 a) { static u32 last = 1; static bool good; if (a >> 12 != last) { MEMORY_BASIC_INFORMATION m; VirtualQuery(g_mem + a, &m, sizeof m); last = a >> 12; good = m.State == MEM_COMMIT; } return good; };
    const auto ea_of = [&](u32 o) -> u32 { const u32 a = o - off + base; return a >= 0x20600000 && a < 0x21800000 && committed(a) ? a : 0; }; const auto mix = [](u32& h, u32 w) { h = (h ^ w) * 16777619u; };
    auto content = [&](u32 o) { const u32 a = ea_of(o); if (!a) return o; u32 h = 2166136261u; for (u32 k = 0; k < 64; k += 4) mix(h, be32(g_mem + a + k)); return h; }; // (data in the pools has another place each time: what counts is what it says)
    // only what the draw reads: the pixel program up to its end, and the textures it takes from; the vertex program from its first instruction, and the attributes it takes
    auto seen = [&] { out = st; out[0x1800] = (u32)(drawn ^ drawn >> 32); u32 units = 0xFFFF; if (u32 a = ea_of(st[0x08E4 / 4] & ~3u)) { units = 0; u32 h = 2166136261u; for (u32 k = 0; k < 512 && committed(a + 15); k++) { u32 q[4]; for (u32 t = 0; t < 4; t++) { const u32 w = be32(g_mem + a + 4 * t); mix(h, w); q[t] = w << 16 | w >> 16; }
                const u32 op = q[0] >> 24 & 63; if ((op >= 0x17 && op <= 0x19) || op == 0x2F || (op >= 0x31 && op <= 0x34)) units |= 1u << (q[0] >> 17 & 15); a += 16; if ((q[1] & 3) == 2 || (q[2] & 3) == 2 || (q[3] & 3) == 2) { for (u32 t = 0; t < 4; t++) mix(h, be32(g_mem + a + 4 * t)); a += 16; } if (q[0] & 1) break; } out[0x08E4 / 4] = h; }
        for (u32 k = 0; k < 16; k++) { if (units >> k & 1) out[(0x1A00 + 32 * k) / 4] = content(st[(0x1A00 + 32 * k) / 4]); else { for (u32 t = 0; t < 8; t++) out[(0x1A00 + 32 * k) / 4 + t] = 0; out[(0x1840 + 4 * k) / 4] = 0; out[(0x0B40 + 4 * k) / 4] = 0; } }
        const u32 in = st[0x1FF0 / 4]; for (u32 k = 0; k < 16; k++) { u32& o = out[(0x1680 + 4 * k) / 4], & t = out[(0x1740 + 4 * k) / 4]; if (!(in >> k & 1)) o = t = 0; else if (!(t >> 4 & 15)) o = 0; else o = content(o & 0x7FFFFFFF); }
        u32 v = 2166136261u; for (u32 k = st[0x1EA0 / 4] * 4; k < 2048; k += 4) { for (u32 t = 0; t < 4; t++) mix(v, st[0x1000 + k + t]); if (st[0x1000 + k + 3] & 1) break; } memset(&out[0x1000], 0, 2048 * 4); out[0x1EA0 / 4] = v; out[0x181C / 4] = content(out[0x181C / 4]); };
    for (;;) { const u32 w = be32(g_mem + at); if (words++ > 8000000) { printf("lost\n"); break; }
        if (w >> 29 == 1) { const u32 t = (w & 0x1FFFFFFC) - off + base; jumps++; if (getenv("GATES")) printf("  jump %08X to %08X before draw %u [%08X %08X]\n", at, t, n, be32(g_mem + at + 4), be32(g_mem + at + 8)); if (t == next) break; if (t == at) { gates += be32(g_mem + at + 4); if (getenv("GATES")) printf("  gate %08X before draw %u: %u jobs\n", at, n, be32(g_mem + at + 4)); at += 8; continue; } /* a gate: other jobs still have to open it */ if (t == at + 12 && getenv("GATES")) printf("  open gate %08X before draw %u: %d\n", at, n, be32(g_mem + at + 4)); at = t; continue; } if (!w) { at += 4; continue; } if (w & 0xA0030003) { printf("odd word %08X at %08X, draw %u\n", w, at, n); break; }
        const u32 c = w >> 18 & 0x7FF, m = w & 0x1FFC; const bool same = w & 0x40000000; if (w & 0xE000) { at += 4 + 4 * c; continue; }
        for (u32 i = 0; i < c; i++) { const u32 r = same ? m : m + 4 * i, v = be32(g_mem + at + 4 + 4 * i); if (r >= 0x1F00 && r < 0x1F80) { st[0x800 + ((slot * 4 + (r - 0x1F00) / 4) & 2047)] = v; continue; } if (r >= 0x0B80 && r < 0x0C00) { st[0x1000 + (vslot & 2047)] = v; vslot++; continue; }
            if (r == 0x1EFC) { slot = v; continue; } if (r == 0x1E9C) { vslot = v * 4; continue; } if (r == 0x1808) { if (v) { drawn = v; open = true; } else if (open) { open = false; seen(); if (static const char* const r = getenv("RAW"); r && (int)n >= atoi(r) && (int)n < atoi(r) + 4) { printf("  draw %u:", n); for (u32 k = 0; k < 8; k++) printf(" %08X", st[0x1A40 / 4 + k]); printf("\n"); for (u32 k : { 0u, 1u, 4u }) { const u32 o = st[0x1680 / 4 + k] & 0x7FFFFFFF, a = o - off + base; bool ours = false; for (u32 l : lines) ours |= l == (a & ~127u); printf("    vertices %u: %08X at %08X, the job in the game touched it: %d; from there:", k, o, a, ours); if (committed(a)) for (u32 q = 0; q < 160; q += 4) printf(" %08X", be32(g_mem + a + q)); printf("\n"); } } fwrite(out.data(), 4, out.size(), f); n++; } continue; }
            if (r >= 0x1810 && r < 0x1830 && r != 0x181C && r != 0x1820) { drawn = (drawn ^ (r << 20 ^ v)) * 0x9E3779B97F4A7C15ull; continue; } st[r / 4] = v; }
        at += 4 + 4 * c; }
    fwrite(st.data(), 4, st.size(), f); fclose(f); printf("commands from %08X: %u draws, %u words, %u jumps, %s; gates wait for %u jobs, its own for %u\n", first, n, words, jumps, at == next || (be32(g_mem + at) >> 29 == 1 && (be32(g_mem + at) & 0x1FFFFFFC) - off + base == next) ? "up to the end" : "THE END IS MISSING", gates, be32(g_mem + gate + 4));
}
int main(int argc, char** argv) {
    AddVectoredExceptionHandler(1, fault); bool mix = false; bool coldls = false, garbage = false; const char* tracefile = nullptr; int protects = 0, flushes = 0, copiers = 0;
    const char* pbfile = nullptr; bool parted = false; int n = 200, core = 4; bool cold = false, check = false; const char* sample = nullptr; std::vector<const char*> files;
    for (int i = 1; i < argc; i++) { std::string a = argv[i]; if (a == "--n") n = atoi(argv[++i]); else if (a == "--core") core = atoi(argv[++i]); else if (a == "--num") spu_num = atoi(argv[++i]); else if (a == "--probes") probes = true; else if (a == "--halves") halves = atoi(argv[++i]); else if (a == "--pb") pbfile = argv[++i]; else if (a == "--part") { pieces[0].share = atoi(argv[++i]); pieces[1].share = strchr(argv[i], ',') ? atoi(strchr(argv[i], ',') + 1) : 341; parted = true; } else if (a == "--cold") cold = true; else if (a == "--mix") mix = true; else if (a == "--dma") dma_on = true; else if (a == "--ls") lsdir = argv[++i]; else if (a == "--trace") tracefile = argv[++i]; else if (a == "--watch") { watch_at = (u32)strtoul(argv[++i], nullptr, 16); tracefile = "nul"; } else if (a == "--garbage") garbage = true; else if (a == "--coldls") coldls = true; else if (a == "--log") logdir = argv[++i]; else if (a == "--protect") protects = atoi(argv[++i]); else if (a == "--flush") flushes = atoi(argv[++i]); else if (a == "--copy") copiers = atoi(argv[++i]); else if (a == "--check") check = true; else if (a == "--sample") sample = argv[++i]; else files.push_back(argv[i]); }
    g_mem = (u8*)VirtualAlloc(nullptr, 1ull << 32, MEM_RESERVE, PAGE_READWRITE); u8* ls = (u8*)VirtualAlloc(nullptr, kSpuLsSize, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE); auto* c = (SpuContext*)_aligned_malloc(sizeof(SpuContext), 64); memset((void*)c, 0, sizeof *c);
    SetThreadAffinityMask(GetCurrentThread(), 1ull << core); SetPriorityClass(GetCurrentProcess(), HIGH_PRIORITY_CLASS); SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    LARGE_INTEGER hz; QueryPerformanceFrequency(&hz); std::atomic<bool> quit{ false }, inside{ false }; std::vector<u64> rips; std::thread sampler;
    if (sample) { HANDLE me; DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &me, 0, FALSE, DUPLICATE_SAME_ACCESS); rips.reserve(1 << 22);
        sampler = std::thread([&, me] { SetThreadAffinityMask(GetCurrentThread(), 1ull << (core ^ 2)); SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST); LARGE_INTEGER a, b; QueryPerformanceCounter(&a); u32 jitter = 0; while (!quit) { do { QueryPerformanceCounter(&b); _mm_pause(); } while (b.QuadPart - a.QuadPart < hz.QuadPart / 20000 + (jitter = (jitter * 1103515245u + 12345u) & 1023) * hz.QuadPart / 30000000); a = b;
            if (!inside) continue; if (SuspendThread(me) == (DWORD)-1) continue; alignas(16) CONTEXT x{}; x.ContextFlags = CONTEXT_CONTROL; const BOOL got = GetThreadContext(me, &x); const bool in = inside; ResumeThread(me); if (got && in && rips.size() < rips.capacity()) rips.push_back(x.Rip); } }); }
    // what other threads of the game do to this one: protection changes and store flushes (each interrupts every processor), and copying between large blocks
    std::vector<std::thread> noise; auto paced = [&](int per_s, auto f) { noise.emplace_back([&, per_s, f]() mutable { SetThreadAffinityMask(GetCurrentThread(), 1ull << (core ^ 1)); LARGE_INTEGER a, b; QueryPerformanceCounter(&a); while (!quit) { do { QueryPerformanceCounter(&b); _mm_pause(); } while (b.QuadPart - a.QuadPart < hz.QuadPart / per_s && !quit); a = b; f(); } }); };
    if (protects) paced(protects, [p = (u8*)VirtualAlloc(nullptr, 1 << 20, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE), k = 0]() mutable { DWORD o; for (int i = 0; i < 16; i++) p[i << 12]++; VirtualProtect(p, 65536, k++ & 1 ? PAGE_READWRITE : PAGE_READWRITE, &o); VirtualProtect(p, 65536, PAGE_READONLY, &o); VirtualProtect(p, 65536, PAGE_READWRITE, &o); });
    if (flushes) paced(flushes, [] { FlushProcessWriteBuffers(); });
    for (int k = 0; k < copiers; k++) noise.emplace_back([&, k] { SetThreadAffinityMask(GetCurrentThread(), 1ull << (k < 5 ? (int[]){ 0, 1, 2, 3, 6 }[k] : 8 + k)); std::vector<u8> a(32 << 20), b(32 << 20); while (!quit) memcpy(b.data(), a.data(), a.size()), a[quit ? 1 : 0]++; });
    double all = 0; int bad = 0; u64 total_hash = 0; std::vector<Job> jobs(files.size()); std::vector<std::vector<double>> times(files.size()); std::vector<double> firsts(files.size());
    for (size_t k = 0; k < files.size(); k++) { if (!load(files[k], jobs[k])) { printf("%s: cannot read\n", files[k]); return 1; } for (u32 a : jobs[k].ea) if (!VirtualAlloc(g_mem + (a & ~4095u), 4096, MEM_COMMIT, PAGE_READWRITE)) die("no memory at %08X", a); }
    auto once = [&](size_t k, bool chk) { Job& j = jobs[k]; const char* b = strrchr(files[k], '/'); cur = b ? b + 1 : files[k]; job_base = j.h.base; job = spu_find_program(j.ls.data() + j.h.base); if (!job) { printf("%s: its program is not in this build\n", cur.c_str()); return -1.0; }
        policy_at = j.h.policy; policy = spu_find_program(j.ls.data() + policy_at); wid = j.h.wid; memcpy(ls, j.ls.data(), kSpuLsSize); for (size_t i = 0; i < j.ea.size(); i++) memcpy(g_mem + j.ea[i], &j.data[i * 128], 128); if (cold) { for (u32 a : j.ea) { _mm_clflush(g_mem + a); _mm_clflush(g_mem + a + 64); } _mm_mfence(); }
        spu_context_init(*c, ls, nullptr); memcpy(c->r, j.regs.data(), 2048); if (garbage) for (int r = 13; r < 80; r++) c->r[r] = _mm_set1_epi32(0x5EAD0001 + r); c->mfc = j.mfc; c->mem = chk ? nullptr : g_mem; c->sleep_on = zero_sleep; c->probes = probes ? kz_probe_search : nullptr; if (spu_num >= 0) for (u32 a : { 0x1330u, 0x1C8u, 0x13B0u, 0x1430u }) { const u32 v = __builtin_bswap32((u32)spu_num); memcpy(ls + a, &v, 4); } { const u32 a0 = pieces[0].share, a1 = pieces[1].share; pieces_ready(*c); if (parted) pieces[0].share = a0, pieces[1].share = a1; } c->tag_mask = j.h.tag_mask; c->tag_update = j.h.tag_update; c->tag_requested = j.h.tag_requested; c->int_enabled = j.h.int_enabled; c->srr0 = j.h.srr0;
        if (coldls) { auto out = [](const void* p, size_t n) { for (size_t i = 0; i < n; i += 64) _mm_clflush((const char*)p + i); }; out(ls, kSpuLsSize); _mm_mfence(); }
        atomic_ready = false; res_ea = 0; plugs.clear(); held.clear(); stalled = stall_notify = 0; checking = chk; put_hash = 1469598103934665603ull; puts_ = gets_ = 0; LARGE_INTEGER s, e; dma_i = 0; dma_t0 = __rdtsc(); inside = true; QueryPerformanceCounter(&s); if (tracing) __asm__ volatile("pushfq; orq $0x100, (%%rsp); popfq" ::: "cc", "memory"); spu_run(*c, *job, j.h.base, j.h.target, j.h.ret); if (tracing) { tracing = false; } QueryPerformanceCounter(&e); inside = false; return (double)(e.QuadPart - s.QuadPart) * 1e6 / hz.QuadPart; };
    auto state = [&](Job& j) { u64 h = hash(ls, kSpuLsSize, 1); for (u32 a : j.ea) h = hash(g_mem + a, 128, h); return h; };
    auto line = [&](size_t k, u64 h) { auto& t = times[k]; firsts[k] = t[0]; std::sort(t.begin(), t.end()); all += t[t.size() / 2]; total_hash = total_hash * 31 + h; const char* b = strrchr(files[k], '/'); printf("%-14s %8.1f us (fastest %8.1f, first %8.1f)  %u lines  %016llX\n", b ? b + 1 : files[k], t[t.size() / 2], t[0], firsts[k], jobs[k].h.lines, (unsigned long long)h); fflush(stdout); };
#ifdef KZ_SPU_STLOG
    stlog = fopen(tracefile ? tracefile : "build/runs/jobs/stlog.bin", "wb"); once(0, false); fclose(stlog); return 0; // --trace FILE: the stores
#endif
    if (tracefile) { trace_max = 60u << 20; trace_buf = (u32*)VirtualAlloc(nullptr, trace_max * 4, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE); trace_base = (u64)GetModuleHandleW(nullptr); watch_ls = ls; tracing = true; AddVectoredExceptionHandler(1, [](EXCEPTION_POINTERS* e) -> LONG { if (e->ExceptionRecord->ExceptionCode == EXCEPTION_BREAKPOINT || e->ExceptionRecord->ExceptionCode == EXCEPTION_ILLEGAL_INSTRUCTION) { if (FILE* f = fopen("build/runs/jobs/t_crash.bin", "wb")) { fwrite(trace_buf, 4, trace_n, f); fclose(f); } printf("stopped at a trap after %zu instructions\n", trace_n); fflush(stdout); TerminateProcess(GetCurrentProcess(), 4); } return EXCEPTION_CONTINUE_SEARCH; }); once(0, false); FILE* f = fopen(tracefile, "wb"); fwrite(trace_buf, 4, trace_n, f); fclose(f); printf("%zu instructions\n", trace_n); return 0; }
    if (check) for (size_t k = 0; k < files.size(); k++) { if (logdir) { const char* b = strrchr(files[k], '/'); glog = fopen((std::string(logdir) + "/" + (b ? b + 1 : files[k]) + ".gets").c_str(), "wb"); gdata = fopen((std::string(logdir) + "/" + (b ? b + 1 : files[k]) + ".data").c_str(), "wb"); } struct Close { ~Close() { if (glog) { fclose(glog); fclose(gdata); } glog = nullptr; } } close; if (once(k, true) < 0) { bad++; continue; } const Head& h = jobs[k].h; const bool same = put_hash == h.hash && puts_ == h.puts; std::string regs; for (int r = 1; r < 128; r = r == 1 ? 80 : r + 1) if (memcmp(&c->r[r], &jobs[k].regs[r], 16)) regs += " $" + std::to_string(r); if (!regs.empty()) printf("%s: registers that did not come back:%s\n", cur.c_str(), regs.c_str());
        if (lsdir) if (FILE* o = fopen((std::string(lsdir) + "/" + cur + ".ls").c_str(), "wb")) { fwrite(ls, 1, kSpuLsSize, o); fclose(o); }
        printf("%-14s %5u gets %5u puts, hash %016llX: %s\n", cur.c_str(), gets_, puts_, (unsigned long long)put_hash, same ? "the same bytes as in the game" : "DIFFERENT from the game"); bad += !same; }
    else if (mix) { std::vector<u64> hs(files.size()); for (int i = 0; i < n; i++) for (size_t k = 0; k < files.size(); k++) { const double t = once(k, false); if (t < 0) return 1; times[k].push_back(t); if (i == n - 1) hs[k] = state(jobs[k]); } for (size_t k = 0; k < files.size(); k++) line(k, hs[k]); }
    else for (size_t k = 0; k < files.size(); k++) { for (int i = 0; i < n; i++) { const double t = once(k, false); if (t < 0) return 1; times[k].push_back(t); } line(k, state(jobs[k])); if (dma_on) { const double per_us = 3417.6; for (auto& d : dma) { std::sort(d.t.begin(), d.t.end()); printf("  %8.2f %s %08X %X\n", d.t[d.t.size() / 2] / per_us, d.put ? "P" : "G", d.ea, d.n); } dma.clear(); } }
#ifdef KZ_SPU_CLOCK
    for (int k = 0; k < 3; k++) if (c->clks[k]) printf("%s: %.1f us a run of all, %.0f of them, %.0f ns each\n", (const char*[]){ "reads", "writes", "atomic" }[k], c->clk[k] / 3417.6 / n, (double)c->clks[k] / n, c->clk[k] / 3.4176 / c->clks[k]);
#endif
    if (pbfile) follow(pbfile, jobs.back().ea, jobs.back().data); if (halves > 1) printf("parts: %.0f us, %.0f us, the last %.0f us; cut %u times\n", pieces[0].us, pieces[1].us, own_us, halves_done);
    if (!check) printf("all: %.1f us, %016llX\n", all, (unsigned long long)total_hash);
    quit = true; for (auto& t : noise) t.join();
    if (sample) { sampler.join(); if (FILE* f = fopen(sample, "w")) { HMODULE m = GetModuleHandleW(nullptr); MODULEINFO mi{}; GetModuleInformation(GetCurrentProcess(), m, &mi, sizeof mi); char path[MAX_PATH]; GetModuleFileNameA(m, path, MAX_PATH); fprintf(f, "module %llX %lX %s\nthread 1 replay\n", (unsigned long long)(uintptr_t)m, (unsigned long)mi.SizeOfImage, path); for (u64 r : rips) fprintf(f, "1 %llX\n", (unsigned long long)r); fclose(f); } }
    return bad != 0;
}
