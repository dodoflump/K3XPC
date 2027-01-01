// Programs and the pipelines made from them. Compilation runs on background threads; every pipeline ever used is remembered on disk
// and prepared at the next start, so a compile can only interrupt play the first time a combination appears.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "pipeline.h"
#include "foresee.h"
#include "watch.h"
#include "../runtime.h"
#include "../gcm.h"
#include "../cpus.h"
#include "../rsx_backend.h"
#include <array>
#include <share.h>
#include <algorithm>
#include <condition_variable>
#include <functional>
#include <cstdio>
#include <deque>
#include <filesystem>
#include <fstream>
#include <io.h>
#include <mutex>
#include <optional>
#include <set>
#include <shared_mutex>
#include <unordered_set>
#include <thread>
#include <unordered_map>

namespace rsx {
extern u32 guest_tick; // memory.h
static std::atomic<u32> libs_failed{ 0 }, listed_failed{ 0 }; // prepare_pipelines tells
u64 stat_pipelines, stat_pipeline_stall_us; std::atomic<u64> stat_pipeline_stalls;

// ---- programs
static std::deque<VProg> vprogs; static std::deque<FProg> fprogs;      // only ever grow, so addresses stay valid
static std::unordered_map<u64, VProg*> vmap; static std::unordered_multimap<u64, FProg*> fmap; // fmap: by structure hash
static std::mutex prog_mutex;
static VProg* vprog_by_id(u32 id) { std::lock_guard g(prog_mutex); return &vprogs[id]; }
static FProg* fprog_by_id(u32 id) { std::lock_guard g(prog_mutex); return &fprogs[id]; }

VProg* vprog_get(const u8* code, u32 max, u32 start) {
    u32 n = 0; while (n < max && !(code[n * 16 + 15] & 1)) n++;          // the last instruction carries the end bit
    u64 h = hash_bytes(code, std::min(n + 1, max) * 16); auto it = vmap.find(h); if (it != vmap.end()) return it->second;
    VpInfo info = vp_scan(code, max);
    if (info.branches && start) { std::vector<u8> c(code, code + info.count * 16); vp_rebase(c.data(), info.count, start); return vprog_get(c.data(), info.count); } // the same program as in the archive, and as when it is loaded at 0
    std::lock_guard g(prog_mutex); vprogs.push_back({ (u32)vprogs.size(), h, { code, code + info.count * 16 }, std::move(info) }); return vmap[h] = &vprogs.back();
}
// Structure hash: the microcode with every inline constant zeroed. Programs that differ only in literals share it and are told
// apart by comparing the constants that are not patched.
static u64 structure_hash(const u8* code, const FpInfo& i, bool wide, std::vector<u8>& zeroed) {
    zeroed.assign(code, code + i.size); for (u16 q : i.consts) memset(&zeroed[q * 16], 0, 16);
    return hash_bytes(zeroed.data(), zeroed.size()) ^ (u64)wide << 63;
}
static void cmp_make(FProg& p) { // for same_program: the last 32 bytes may overlap the ones before
    const u32 n = p.info.size; if (n < 32) return; std::vector<u8> mask(n, 0xFF); for (u16 q : p.buffered) memset(&mask[q * 16], 0, 16);
    for (u32 at = 0; at < n; at += 32) { const u32 a = std::min(at, n - 32); p.cmp.insert(p.cmp.end(), &p.code[a], &p.code[a] + 32); p.cmp.insert(p.cmp.end(), &mask[a], &mask[a] + 32); }
}
u64 fprog_hash(const u8* code, const FpInfo& i, bool wide) { std::vector<u8> c(code, code + i.size); for (u16 q : i.consts) memset(&c[q * 16], 0, 16); return hash_bytes(c.data(), c.size()) ^ (u64)wide << 63; }
// SHADOW QUALITY SOFT (shader_fp.cpp, soft_shadow). The programs that draw the sun or a lamp with a shadow, all of the game's (found in the archive by build/soft5.py: 38 programs that read the unit g_ShadowMap; four pairs have the same places): how long each is, at which quads
// stand its matrix from the eye to the map (the last one is what is added: depth and w of a lamp) and the offsets of its samples, each from those before it. A lamp's map has a perspective and holds the way from the lamp evenly: the last number is where the scale and the start of that stand.
struct SunProgram { u16 size, m[4], taps[12], depth = 0; };
static const SunProgram sun_programs[] = {
    { 1584, { 25, 23, 21, 27 }, { 29, 32, 35, 51, 63, 76 } },
    { 1744, { 23, 21, 19, 25 }, { 27, 29, 31, 40, 51, 56, 61, 70 } },
    { 1888, { 25, 23, 21, 35 }, { 37, 44, 46, 51, 61, 98 } },
    { 1888, { 26, 24, 22, 29 }, { 31, 33, 39, 49, 86, 94 } },
    { 2016, { 23, 21, 19, 25 }, { 27, 30, 36, 50, 55, 60, 69, 78 } },
    { 2064, { 23, 21, 19, 25 }, { 27, 30, 39, 44, 49, 54, 59, 64, 69, 74, 79, 82 } },
    { 2096, { 26, 20, 18, 28 }, { 34, 41, 43, 59, 62, 103 } },
    { 2160, { 22, 20, 18, 24 }, { 26, 29, 33, 44, 54, 59, 71, 80 } },
    { 2288, { 22, 20, 18, 24 }, { 26, 29, 31, 47, 55, 82, 100, 123 } },
    { 2608, { 21, 19, 17, 23 }, { 25, 29, 31, 45, 50, 55, 60, 65, 70, 79, 84, 89 } },
    // lamps
    { 1392, { 23, 21, 16, 27 }, { 41, 65, 69, 73 }, 39 },
    { 1504, { 20, 18, 16, 26 }, { 36, 65, 69, 73, 77, 81 }, 33 },
    { 1504, { 23, 21, 19, 30 }, { 44, 49, 57, 67 }, 42 },
    { 1632, { 25, 23, 19, 29 }, { 47, 66, 70, 74, 78, 82, 86, 90 }, 45 },
    { 1648, { 44, 42, 40, 48 }, { 70, 88 }, 56 },
    { 1664, { 29, 20, 18, 33 }, { 60, 64, 68, 71 }, 52 },
    { 1664, { 42, 40, 38, 46 }, { 62, 82 }, 60 },
    { 1776, { 23, 21, 19, 36 }, { 41, 59, 63, 67, 78, 81 }, 39 },
    { 1824, { 24, 22, 19, 28 }, { 35, 59, 69, 74 }, 30 },
    { 1824, { 45, 43, 41, 49 }, { 54, 62, 75, 80 }, 52 },
    { 1904, { 23, 21, 19, 36 }, { 41, 59, 63, 67, 71, 75, 86, 89 }, 39 },
    { 1968, { 23, 21, 19, 27 }, { 32, 35, 45, 50, 55, 60 }, 30 },
    { 2016, { 23, 21, 19, 29 }, { 34, 42, 49, 54, 59, 64, 69, 80 }, 32 },
    { 2032, { 23, 21, 19, 36 }, { 41, 59, 63, 67, 71, 75, 79, 83, 94, 97 }, 39 },
    { 2032, { 23, 21, 19, 28 }, { 33, 36, 39, 44, 53, 77 }, 31 },
    { 2128, { 24, 22, 19, 28 }, { 33, 37, 45, 50, 55, 60, 65, 77 }, 31 },
    { 2128, { 59, 57, 55, 63 }, { 68, 93, 98, 103, 108, 117 }, 66 },
    { 2160, { 25, 23, 19, 29 }, { 34, 37, 40, 47, 57, 62, 67, 82 }, 32 },
    { 2272, { 29, 27, 25, 33 }, { 38, 51, 56, 61, 66, 76, 91, 124 }, 36 },
    { 2272, { 67, 65, 63, 71 }, { 76, 81, 93, 102, 107, 114 }, 74 },
    { 2304, { 25, 23, 21, 29 }, { 37, 45, 57, 62, 67, 72, 77, 82, 87, 129 }, 35 },
    { 2320, { 25, 23, 19, 29 }, { 34, 38, 48, 53, 56, 62, 67, 72, 77, 92 }, 32 },
    { 2432, { 23, 21, 19, 45 }, { 50, 57, 64, 69, 74, 79, 84, 89, 103, 108, 119, 129 }, 48 },
    { 2464, { 25, 23, 21, 29 }, { 35, 40, 45, 50, 55, 60, 65, 70, 75, 80, 85, 90 }, 31 },
    { 2480, { 63, 61, 59, 68 }, { 75, 81, 85, 99, 104, 109, 121, 127 }, 73 },
};
static const SunProgram* sun_program(const FpInfo& i, const std::vector<u16>& buffered) {
    for (auto& s : sun_programs) if (i.size == s.size) { auto has = [&](u16 q) { return !q || std::binary_search(buffered.begin(), buffered.end(), q); }; if (std::all_of(s.m, s.m + 4, has) && std::all_of(s.taps, s.taps + 12, has) && has(s.depth)) return &s; } return nullptr;
}
static constexpr u8 KEY_SOFT = 2;                                        // in PipeKey::stipple, only ever in memory: the lists on the disk have the plain form
static void soft_options(FpOptions& fo, const PipeKey& k, const FpInfo& i, const std::vector<u16>& buffered) {
    fo.stipple = k.stipple & 1; if (k.stipple & KEY_SOFT) if (const SunProgram* s = sun_program(i, buffered)) { fo.soft = 1; memcpy(fo.sun_m, s->m, sizeof fo.sun_m); memcpy(fo.sun_taps, s->taps, sizeof fo.sun_taps); fo.lamp = s->depth; } }
static FProg* fprog_add(const u8* code, FpInfo info, std::vector<u16> buffered, bool wide, bool known, u64 structure) {
    std::vector<u8> c(code, code + info.size); for (u16 q : buffered) memset(&c[q * 16], 0, 16);
    u64 h = hash_bytes(c.data(), c.size()) ^ (u64)wide << 63;
    for (auto [a, b] = fmap.equal_range(structure); a != b; ++a) if (a->second->hash == h && a->second->buffered == buffered) return a->second;
    std::lock_guard g(prog_mutex); fprogs.push_back({ (u32)fprogs.size(), h, std::move(c), std::move(info), std::move(buffered), wide, known }); fprogs.back().shadow = sun_program(fprogs.back().info, fprogs.back().buffered); cmp_make(fprogs.back());
    return fmap.emplace(structure, &fprogs.back())->second;
}
static bool same_program(const FProg& p, const u8* code) { // equal outside the buffered quads
    if (!p.cmp.empty()) {
        const u32 n = p.info.size; const __m256i* c = (const __m256i*)p.cmp.data();
        for (u32 at = 0; at < n; at += 32, c += 2) if (!_mm256_testz_si256(_mm256_xor_si256(_mm256_loadu_si256((const __m256i*)(code + std::min(at, n - 32))), _mm256_loadu_si256(c)), _mm256_loadu_si256(c + 1))) return false;
        return true;
    }
    u32 at = 0; for (u16 q : p.buffered) { u32 e = q * 16; if (e > at && memcmp(code + at, &p.code[at], e - at)) return false; at = e + 16; }
    return at >= p.info.size || !memcmp(code + at, &p.code[at], p.info.size - at);
}
void programs_load(const char* path) {
    FILE* f = fopen(path, "rb"); if (!f) { kz_log("gpu: %s is missing: all inline shader constants go through buffers (tools/shaders/pack.py writes it)", path); return; }
    std::vector<u8> d; fseek(f, 0, SEEK_END); d.resize(ftell(f)); rewind(f); size_t got = fread(d.data(), 1, d.size(), f); fclose(f);
    if (got != d.size() || d.size() < 8 || memcmp(d.data(), "KZP1", 4)) kz_fatal(nullptr, "gpu: %s is damaged", path);
    u32 n; memcpy(&n, &d[4], 4); size_t at = 8; u32 kept = 0; std::vector<u8> z;
    for (u32 i = 0; i < n; i++) {
        u32 h[4]; if (at + 24 > d.size()) kz_fatal(nullptr, "gpu: %s is cut short", path);
        memcpy(h, &d[at], 16); at += 24; if (at + h[3] * 2ull + 2 + h[2] > d.size() + 2) kz_fatal(nullptr, "gpu: %s is cut short", path);
        std::vector<u16> q(h[3]); memcpy(q.data(), &d[at], h[3] * 2); at += (h[3] * 2 + 3) & ~3u; const u8* code = &d[at]; at += h[2]; if (!h[0]) continue;
        FpInfo info = fp_scan(code, h[2], h[1]); bool wide = h[1] & 0x40; u64 s = structure_hash(code, info, wide, z);
        FProg* fp = fprog_add(code, std::move(info), std::move(q), wide, true, s); kept++; static const bool list = getenv("KZ_DRAW_LOG") != nullptr; if (list) kz_log("gpu: known program %u of the pack is %016llX", i, (unsigned long long)fp->hash);
    }
    kz_log("gpu: %u known fragment programs, %zu after removing patched constants", kept, fprogs.size());
}
const char* where_now();
FProg* fprog_get(u32 ea, u32 control) {
    // Between two looks at the same address the microcode is the same as long as the engine has sent no new commands (guest_tick) and the queue itself has written nothing there.
    // What was seen at an address is only a shortcut: without it the program is found again by comparison, below. Killzone 3 writes its programs to new addresses all the time, so a map of every
    // address only grew (KZ_FP_SEEN=map: that map, as before 20 December 2026); a table of fixed size forgets the older of two addresses that fall on one place.
    struct Last { FProg* p = nullptr; u32 tick = 0, gen = 0; u64 key = ~0ull; }; bool wide = control & 0x40; const u64 key = (u64)wide << 32 | ea;
    static const bool by_map = [] { const char* e = getenv("KZ_FP_SEEN"); return e && !strcmp(e, "map"); }(); static std::unordered_map<u64, Last> seen; static std::vector<Last> table(by_map ? 0 : 1u << 16);
    Last& l = by_map ? seen[key] : table[(size_t)((key * 0x9E3779B97F4A7C15ull) >> 48)]; if (l.key != key) { l = Last{}; l.key = key; } const u8* code = g_mem + ea; const bool now = l.p && l.tick == guest_tick && !rsx_capturing();
    const u32 gen = watch_gen(ea) + (l.p ? watch_gen(ea + l.p->info.size - 1) : 0); if (now && l.gen == gen) return l.p; l.tick = guest_tick; struct Keep { Last& l; u32 ea; ~Keep() { l.gen = watch_gen(ea) + (l.p ? watch_gen(ea + l.p->info.size - 1) : 0); } } keep{ l, ea };
    FProg*& s = l.p; if (s) { if (rsx_capturing()) rsx_capture_memory(ea, s->info.size); if (same_program(*s, code)) return s; }
    // The engine writes patched copies of its programs to new addresses all the time. Candidates are found by the first instruction, which holds no constant.
    static std::unordered_map<u64, std::vector<FProg*>> starts; u64 first; memcpy(&first, code, 8); u64 second; memcpy(&second, code + 8, 8); const u64 start = (first ^ second * 0x9E3779B97F4A7C15ull) + wide;
    static struct { u64 start = 0; std::vector<FProg*>* v = nullptr; } quick[4096]; auto& qk = quick[(start * 0x9E3779B97F4A7C15ull) >> 52]; if (!qk.v || qk.start != start) { qk.v = &starts[start]; qk.start = start; } auto& cand = *qk.v; // (an unordered_map's entries stay where they are)
    for (size_t i = 0; i < cand.size(); i++) if (same_program(*cand[i], code)) { s = cand[i]; if (i) std::swap(cand[i], cand[i - 1]); if (rsx_capturing()) rsx_capture_memory(ea, s->info.size); return s; }
    // Memory that holds no program: the engine may still be writing it (then it is looked at again), or it has given it to something else.
    // The engine may write there at this very moment: everything below works on one copy, or what is kept is not what was checked.
    static std::vector<u8> z, own; FpInfo info; u64 h = 0; FProg* spare = nullptr;
    try {
        info = fp_scan(code, 1024 * 16, control); own.assign(code, code + info.size); code = own.data(); info = fp_scan(code, (u32)own.size(), control); h = structure_hash(code, info, wide, z);
        for (auto [a, b] = fmap.equal_range(h); a != b; ++a) { FProg* p = a->second; if (!p->known) spare = p; else if (same_program(*p, code)) { if (rsx_capturing()) rsx_capture_memory(ea, info.size); cand.push_back(p); return s = p; } }
        if (!spare) fp_check(code, info, control, true);
    } catch (NoProgram& e) { code = g_mem + ea;
// It is looked at again for 2 ms at most. 32 ms were allowed until 29 December 2026, and a player's log showed that in none of 11 cases a program came: other data did, and each case was a frame of 25 to 59 ms.
        static u64 until; static int again; const u64 now_ns = gcm_time_ns(); if (!again) until = now_ns + 2000000; u8 was[64]; memcpy(was, code, 64); bool changed = false; while (!(changed = memcmp(was, code, 64) != 0) && gcm_time_ns() < until) _mm_pause();
        static u32 late, never; u32& n = changed ? late : never; if (++n <= 20 || n % 1000 == 0) kz_log("gpu: no program at %08X (%s): %s, %u so far", ea, e.what(), changed ? "something else is being written there" : "no other came within 2 ms", n);
        l.key = ~0ull; l.p = nullptr; if (!changed || again >= 4) throw; for (const u64 t = gcm_time_ns() + 100000; gcm_time_ns() < t;) _mm_pause(); struct Again { Again() { again++; } ~Again() { again--; } } g; return fprog_get(ea, control); }
    if (rsx_capturing()) rsx_capture_memory(ea, info.size);
    // Unknown programs (all of Killzone 3's: it has no list) are remembered as candidates too: found again by comparison, without scanning the microcode at every new address.
    if (spare) { cand.push_back(spare); return s = spare; }             // an unknown program keeps all constants in the buffer, so equal structure is enough
    kz_log("gpu: fragment program at %08X (%u bytes, %zu constants) is not among the known ones (%s)%s", ea, info.size, info.consts.size(), where_now(), foresee_has(fprog_hash(code, info, wide)) ? ", the archive has it" : "");
    std::vector<u16> all = info.consts; s = fprog_add(code, std::move(info), std::move(all), wide, false, h); cand.push_back(s); return s;
}
// Killzone 3 grades a frame's colours in one draw over the whole picture: scene -> less colour by brightness -> a curve for red, green and blue each (three reads of one 64x64 table) -> a table of 8x8x8 colours,
// read by the program's last instruction. Known by that end, because the rest may differ. Without those four reads the program writes the scene as it was lit, and does everything else it did (alpha).
bool fprog_ungraded_code(const std::vector<u8>& in, const FpInfo& info, std::vector<u8>& out) {
    struct I { u32 at, op, unit, dst, mask; bool half, end; }; std::vector<I> l; size_t c = 0;
    for (u32 at = 0; at < info.size; at += 16) { while (c < info.consts.size() && info.consts[c] * 16u < at) c++; if (c < info.consts.size() && info.consts[c] * 16u == at) continue;
        const u8* b = &in[at]; const u32 w = (u32)b[2] << 24 | (u32)b[3] << 16 | (u32)b[0] << 8 | b[1]; l.push_back({ at, w >> 24 & 63, w >> 17 & 15, w >> 1 & 63, w >> 9 & 15, (w >> 7 & 1) != 0, (w & 1) != 0 }); }
    const size_t n = l.size(); constexpr u32 TEX = 0x17, MAD = 4; if (n < 8) return false; const I& z = l[n - 1], & m = l[n - 2]; const I* t = &l[n - 5];
    if (!z.end || z.op != TEX || z.dst || !z.half || z.mask != 7 || m.op != MAD || t[0].op != TEX || t[1].op != TEX || t[2].op != TEX || t[0].unit != t[1].unit || t[1].unit != t[2].unit || t[0].unit == z.unit) return false;
    u32 seen = 0; for (int k = 0; k < 3; k++) { if (t[k].dst || !t[k].half) return false; seen |= t[k].mask; } if (seen != 7) return false;
    out.assign(in.begin(), in.begin() + info.size); for (const I* i : { &t[0], &t[1], &t[2], &z }) { u8* b = &out[i->at]; b[2] &= ~0x3F; } return true; // opcode 0: nothing; the end stays the end
}
FProg* fprog_ungraded(FProg* p) {
    if (p->asked) return p->plain; p->asked = true; std::vector<u8> code; if (!fprog_ungraded_code(p->code, p->info, code)) return nullptr;
    FpInfo info = fp_scan(code.data(), (u32)code.size(), p->wide ? 0x40 : 0); static std::vector<u8> zeroed; const u64 s = structure_hash(code.data(), info, p->wide, zeroed); if (info.consts != p->info.consts || info.size != p->info.size) { kz_log("gpu: colour grading %016llX cannot be taken apart", (unsigned long long)p->hash); return nullptr; }
    p->plain = fprog_add(code.data(), std::move(info), p->buffered, p->wide, p->known, s); p->plain->asked = true; kz_log("gpu: colour grading is program %016llX; without its tables %016llX", (unsigned long long)p->hash, (unsigned long long)p->plain->hash); return p->plain;
}
void fprog_constants(const FProg& p, const u8* code, u8* out) {
    const __m128i order = _mm_setr_epi8(1, 0, 3, 2, 5, 4, 7, 6, 9, 8, 11, 10, 13, 12, 15, 14); // big-endian halves, low half first
    for (u16 q : p.buffered) { _mm_storeu_si128((__m128i*)out, _mm_shuffle_epi8(_mm_loadu_si128((const __m128i*)(code + q * 16)), order)); out += 16; }
}

// ---- pipelines
struct Job { PipeKey key; Pipeline* pipe; std::atomic<int> state{ 0 }; bool listed = false, better = false; std::string why; }; // 0 waiting, 1 running, 2 finished. listed: from the list of earlier runs, no draw has asked for it; better: the pipeline is there, joined from halves, and this one takes its place; why: it cannot be made
struct KeyHash { size_t operator()(const PipeKey& k) const { return hash_bytes(&k, sizeof k); } };
struct KeyEq { bool operator()(const PipeKey& a, const PipeKey& b) const { return !memcmp(&a, &b, sizeof a); } };
static std::unordered_map<PipeKey, Pipeline*, KeyHash, KeyEq> pipes;
static std::unordered_map<Pipeline*, Job*> jobs; static std::mutex job_mutex; static std::condition_variable job_cv, job_done; static std::deque<Job*> urgent, background;
static VkPipelineCache cache; static std::string dir; static std::atomic<u32> pending{ 0 }, unsaved{ 0 }; static FILE* key_file;

// Tests: KZ_SPV_SALT=TEXT puts a string into each module, so that the driver does not know it from an earlier run; KZ_PIPE_FAST=1: pipelines without the driver's optimisation; KZ_PIPE_LOG=1: what each pipeline cost
static const bool pipe_fast = getenv("KZ_PIPE_FAST") != nullptr, pipe_log = getenv("KZ_PIPE_LOG") != nullptr; static std::atomic<u64> spent_translate{ 0 }, spent_driver{ 0 }; static thread_local u64 driver_ns;
static VkShaderModule module_of(const u32* w, size_t n) {
    static const char* const salt = getenv("KZ_SPV_SALT"); std::vector<u32> salted; if (salt) { size_t at = 5; while (at < n) { const u32 op = w[at] & 0xFFFF; if (op == 17 || op == 10 || op == 11 || op == 14 || op == 15 || op == 16) at += w[at] >> 16; else break; }
        const size_t l = strlen(salt) / 4 + 1; salted.assign(w, w + n); std::vector<u32> t(2 + l); t[0] = (u32)(2 + l) << 16 | 7; t[1] = salted[3]++; memcpy(&t[2], salt, strlen(salt)); salted.insert(salted.begin() + at, t.begin(), t.end()); w = salted.data(); n = salted.size(); }
    VkShaderModuleCreateInfo ci{ VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO }; ci.codeSize = n * 4; ci.pCode = w;
    VkShaderModule m; VKC(vkCreateShaderModule(vk.dev, &ci, nullptr, &m)); return m;
}
static void dump_module(const std::vector<u32>& c, bool vertex) { // tests: KZ_SPV_DUMP=DIR writes each different module once, named after its content (tools/shaders/check_spirv.py)
    static const char* const dump = getenv("KZ_SPV_DUMP"); if (!dump) return; static std::mutex m; static std::set<u64> had; const u64 h = hash_bytes(c.data(), c.size() * 4); { std::lock_guard g(m); if (!had.insert(h).second) return; }
    char n[600]; snprintf(n, sizeof n, "%s/%016llX.%s.spv", dump, (unsigned long long)h, vertex ? "vert" : "frag"); if (FILE* f = fopen(n, "wb")) { fwrite(c.data(), 4, c.size(), f); fclose(f); }
}
// ---- a driver that stops, or refuses, at one of the shaders. --prepare-shaders notes in "compiling.bin" what each thread has given to the driver; when the process ends in the middle of it, game_build.cpp starts it
// again. One was being compiled: that is the culprit, and it goes into "refused.txt". Several were: the next run gives each of these to the driver alone, and then it is one. What is in refused.txt is not given
// to this driver again, here or in the game, where a draw that needs it is left out and logged: one bad shader must not keep a player from the game. Another driver version starts with an empty list.
constexpr u32 FLIGHT = 0x46334B31, FLIGHTS = 256; struct FlightFile { u32 magic, n; std::atomic<u64> id[FLIGHTS]; };
static FlightFile* flight; static std::unordered_set<u64> refused, suspects; static std::shared_mutex alone; static u64 crash_at; // set before there are threads
static std::string driver_name() { char b[120]; int n = snprintf(b, sizeof b, "%X %X %X ", vk.props.vendorID, vk.props.deviceID, vk.props.driverVersion); for (int i = 0; i < 8; i++) n += snprintf(b + n, sizeof b - n, "%02X", vk.props.pipelineCacheUUID[i]); return b; }
static u64 whole_id(PipeKey k) { u64 h[3] = { vprog_by_id(k.vprog)->hash, fprog_by_id(k.fprog)->hash, 0 }; k.vprog = k.fprog = 0; h[2] = hash_bytes(&k, sizeof k); return hash_bytes(h, sizeof h) | 1; }
struct Flight { // around a compilation
    u32 at = FLIGHTS; std::shared_lock<std::shared_mutex> with; std::unique_lock<std::shared_mutex> only;
    explicit Flight(u64 id) { if (!flight) return; if (suspects.count(id)) only = std::unique_lock(alone); else with = std::shared_lock(alone);
        for (at = 0; at < FLIGHTS; at++) { u64 z = 0; if (flight->id[at].compare_exchange_strong(z, id)) break; } if (crash_at == id) *(volatile int*)8 = 0; } // KZ_TEST_CRASH=ID: a driver that stops at this one
    ~Flight() { if (at < FLIGHTS) flight->id[at] = 0; }
};
static void refused_load(const std::string& d) {
    refused.clear(); std::ifstream f(d + "/refused.txt"); std::string l; if (!std::getline(f, l) || l != driver_name()) return; while (std::getline(f, l)) if (const u64 h = strtoull(l.c_str(), nullptr, 16)) refused.insert(h);
    if (!refused.empty()) kz_log("gpu: %zu shaders that stopped this graphics driver are left out (refused.txt)", refused.size());
}
static void flight_begin(const std::string& d) { // --prepare-shaders
    if (const char* e = getenv("KZ_TEST_CRASH")) crash_at = strtoull(e, nullptr, 16); std::vector<u64> was;
    if (std::ifstream f(d + "/compiling.bin", std::ios::binary); f) { static FlightFile o; if (f.read((char*)&o, sizeof o) && o.magic == FLIGHT) for (auto& x : o.id) if (x) was.push_back(x); }
    if (std::ifstream f(d + "/suspects.txt"); f) for (std::string l; std::getline(f, l);) if (const u64 h = strtoull(l.c_str(), nullptr, 16)) suspects.insert(h);
    if (was.size() == 1) { const bool fresh = refused.empty(); refused.insert(was[0]); suspects.erase(was[0]); std::ofstream f(d + "/refused.txt", fresh ? std::ios::trunc : std::ios::app); if (fresh) f << driver_name() << "\n"; char b[20]; snprintf(b, sizeof b, "%016llX", (unsigned long long)was[0]); f << b << "\n"; kz_log("shaders: the graphics driver stopped at %s: it is left out from now on", b); }
    else if (!was.empty()) { suspects.insert(was.begin(), was.end()); kz_log("shaders: the graphics driver stopped while it compiled %zu shaders: each of them alone now", was.size()); }
    { std::ofstream f(d + "/suspects.txt"); for (u64 h : suspects) { char b[20]; snprintf(b, sizeof b, "%016llX\n", (unsigned long long)h); f << b; } }
    HANDLE h = CreateFileW(std::filesystem::path(d + "/compiling.bin").c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr); if (h == INVALID_HANDLE_VALUE) return;
    if (HANDLE m = CreateFileMappingW(h, nullptr, PAGE_READWRITE, 0, sizeof(FlightFile), nullptr)) { flight = (FlightFile*)MapViewOfFile(m, FILE_MAP_WRITE, 0, 0, sizeof(FlightFile)); if (flight) flight->magic = FLIGHT; CloseHandle(m); } CloseHandle(h);
}
static void flight_end(const std::string& d) { if (flight) { UnmapViewOfFile(flight); flight = nullptr; } std::error_code ec; for (const char* n : { "/compiling.bin", "/suspects.txt" }) std::filesystem::remove(d + n, ec); }
static VkPipelineColorBlendAttachmentState blend_of(u32 b) {
    return { b & 1, (VkBlendFactor)(b >> 1 & 31), (VkBlendFactor)(b >> 6 & 31), (VkBlendOp)(b >> 11 & 7), (VkBlendFactor)(b >> 14 & 31), (VkBlendFactor)(b >> 19 & 31), (VkBlendOp)(b >> 24 & 7), b >> 27 & 15 };
}
struct Stages { // the parts that engine and helper pipelines share
    VkPipelineShaderStageCreateInfo st[2]{};
    VkPipelineVertexInputStateCreateInfo vi{ VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
    VkPipelineInputAssemblyStateCreateInfo ia{ VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO };
    VkPipelineViewportStateCreateInfo vp{ VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO };
    VkPipelineRasterizationStateCreateInfo rs{ VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO };
    VkPipelineMultisampleStateCreateInfo ms{ VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO };
    VkPipelineDepthStencilStateCreateInfo ds{ VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO };
    VkPipelineColorBlendStateCreateInfo cb{ VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO }; VkPipelineColorBlendAttachmentState at[4]{};
    VkPipelineDynamicStateCreateInfo dy{ VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO };
    VkPipeline create(VkShaderModule v, VkShaderModule f, const TargetKey& t, const std::vector<VkDynamicState>& dyn, VkPipelineCache c) {
        for (int i = 0; i < 2; i++) { st[i].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO; st[i].stage = i ? VK_SHADER_STAGE_FRAGMENT_BIT : VK_SHADER_STAGE_VERTEX_BIT; st[i].module = i ? f : v; st[i].pName = "main"; }
        vp.viewportCount = vp.scissorCount = 1; rs.lineWidth = 1; ms.rasterizationSamples = (VkSampleCountFlagBits)t.samples;
        cb.attachmentCount = 0; for (u32 i = 0; i < 4; i++) if (t.color[i]) cb.attachmentCount = i + 1;
        cb.pAttachments = at; dy.dynamicStateCount = (u32)dyn.size(); dy.pDynamicStates = dyn.data();
        VkGraphicsPipelineCreateInfo ci{ VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO }; ci.stageCount = 2; ci.pStages = st; ci.pVertexInputState = &vi; ci.pInputAssemblyState = &ia; ci.pViewportState = &vp; ci.pRasterizationState = &rs;
        ci.pMultisampleState = &ms; ci.pDepthStencilState = &ds; ci.pColorBlendState = &cb; ci.pDynamicState = &dy; ci.layout = pipe_layout; ci.renderPass = render_pass(t);
        if (pipe_fast) ci.flags |= VK_PIPELINE_CREATE_DISABLE_OPTIMIZATION_BIT; const u64 t0 = pipe_log ? gcm_time_ns() : 0; VkPipeline p; VKC(vkCreateGraphicsPipelines(vk.dev, c, 1, &ci, nullptr, &p)); if (pipe_log) driver_ns = gcm_time_ns() - t0; return p;
    }
};
static std::array<std::vector<u32>, 2> translate(const PipeKey& k) { // throws Unhandled
    VProg* v = vprog_by_id(k.vprog); FProg* p = fprog_by_id(k.fprog);
    VpOptions vo; memcpy(vo.attr, k.attr, sizeof k.attr); vo.reads = k.reads; vo.points = k.points;
    FpOptions fo; fo.real_half = vk.real_half; fo.depth32 = vk.depth24 == VK_FORMAT_D32_SFLOAT_S8_UINT; fo.control = k.control; memcpy(fo.tex, k.tex, 16); fo.alpha_func = k.alpha_func; fo.srgb = k.srgb; soft_options(fo, k, p->info, p->buffered); fo.point_sprite = k.sprite; fo.centroid = k.centroid; fo.samples = k.samples; fo.expand = k.expand; fo.outputs = 0; for (int i = 0; i < 4; i++) if (k.color[i]) fo.outputs |= 1 << i;
    return { vp_translate(v->code.data(), v->info, vo), fp_translate(p->code.data(), p->info, p->buffered, fo) };
}
static void key_forget(const PipeKey& k);
static thread_local bool wanted_now; // the draw waits for it
// The threads that prepare pipelines come after all others. When a draw waits for what one of them has begun, they come first until it is there: where processors are short a wait of 1 ms became 60.
static std::mutex makers_mutex; static std::vector<HANDLE> makers;
struct Hurry { Hurry() { set(THREAD_PRIORITY_HIGHEST); } ~Hurry() { set(THREAD_PRIORITY_BELOW_NORMAL); } static void set(int p) { std::lock_guard g(makers_mutex); for (HANDLE h : makers) SetThreadPriority(h, p); } };
#ifndef _WIN32
static void maker() {}                                            // a thread that has made itself slower cannot be made faster again there, not by another one either
#else
static void maker() { HANDLE h; if (DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &h, THREAD_SET_LIMITED_INFORMATION | THREAD_SET_INFORMATION, FALSE, 0)) { std::lock_guard g(makers_mutex); makers.push_back(h); } }
#endif
// A program of the game that cannot be made into a pipeline stops the game with what is missing. One that is not in the game's archive (foresee_has) is most likely no program at all, memory the engine uses for
// something else by now, which fp_check could not tell: its draws are left out and logged.
static void cannot(const std::string& why, u64 fhash) { if (foresee_has(fhash)) kz_fatal(nullptr, "%s", why.c_str()); static std::atomic<u32> n; const u32 k = ++n; if (k <= 12 || k % 1000 == 0) kz_log("%s (not a program of the game's archive: its draws are left out, %u so far)", why.c_str(), k); }
// A pipeline that cannot be made stops the game with what is missing, but only when a draw needs it. Its key is in the list of pipelines by then (pipeline_get writes it at once), and the
// next start prepared it again and stopped before the menu, every time: one such stop and the game never started again. So the key is taken out of the list first, and a key of the
// list that cannot be made is left out and logged.
static VkPipeline build(const PipeKey& k, Job* job = nullptr) {
    VProg* v = vprog_by_id(k.vprog); FProg* p = fprog_by_id(k.fprog); VkShaderModule m[2];
    try { auto c = translate(k); for (int i = 0; i < 2; i++) m[i] = module_of(c[i].data(), c[i].size());
        dump_module(c[0], true); dump_module(c[1], false);
    } catch (Unhandled& e) {
        key_forget(k); char b[400]; snprintf(b, sizeof b, "gpu: vertex program %016llX, fragment program %016llX: %s", (unsigned long long)v->hash, (unsigned long long)p->hash, e.what());
        if (job && job->listed && !wanted_now) { listed_failed++; job->why = b; kz_log("%s (a pipeline from an earlier run: left out)", b); return VK_NULL_HANDLE; }
        if (job) job->why = b; cannot(b, p->hash); return VK_NULL_HANDLE; }
    Stages s; DrawState fx{}; memcpy(&fx.cull, k.fixed, sizeof k.fixed); static const VkPrimitiveTopology cls[] = { VK_PRIMITIVE_TOPOLOGY_POINT_LIST, VK_PRIMITIVE_TOPOLOGY_LINE_LIST, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST };
    s.ia.topology = vk.eds ? cls[k.topology_class] : (VkPrimitiveTopology)fx.topology;
    s.rs.depthClampEnable = k.depth_clamp; s.rs.polygonMode = (VkPolygonMode)k.polygon; s.rs.cullMode = fx.cull; s.rs.frontFace = (VkFrontFace)fx.front; s.rs.depthBiasEnable = VK_TRUE;
    VkSampleMask mask = k.sample_mask; s.ms.pSampleMask = &mask; s.ms.alphaToCoverageEnable = k.alpha_to_coverage; s.ms.alphaToOneEnable = k.alpha_to_one;
    s.ds.depthTestEnable = fx.depth_test; s.ds.depthWriteEnable = fx.depth_write; s.ds.depthCompareOp = (VkCompareOp)fx.depth_func; s.ds.depthBoundsTestEnable = fx.bounds_test; s.ds.stencilTestEnable = fx.stencil_test;
    for (int i = 0; i < 2; i++) { auto& o = i ? s.ds.back : s.ds.front; o.failOp = (VkStencilOp)fx.st_fail[i]; o.depthFailOp = (VkStencilOp)fx.st_zfail[i]; o.passOp = (VkStencilOp)fx.st_pass[i]; o.compareOp = (VkCompareOp)fx.st_func[i]; }
    TargetKey t; t.depth = k.depth; t.samples = k.samples & SAMPLES_COUNT; if (t.samples > 2 && k.samples & SAMPLES_MORE) { s.ms.sampleShadingEnable = VK_TRUE; s.ms.minSampleShading = .5f; } /* one run for two samples: Fp::pair */ for (int i = 0; i < 4; i++) if ((t.color[i] = k.color[i])) s.at[i] = blend_of(k.blend[i]);
    s.cb.logicOpEnable = k.logic != 0; s.cb.logicOp = (VkLogicOp)(k.logic ? k.logic - 1 : 0);
    std::vector<VkDynamicState> dy = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_DEPTH_BIAS, VK_DYNAMIC_STATE_BLEND_CONSTANTS, VK_DYNAMIC_STATE_STENCIL_COMPARE_MASK, VK_DYNAMIC_STATE_STENCIL_WRITE_MASK, VK_DYNAMIC_STATE_STENCIL_REFERENCE, VK_DYNAMIC_STATE_LINE_WIDTH };
    if (vk.feat.depthBounds) dy.push_back(VK_DYNAMIC_STATE_DEPTH_BOUNDS);
    if (vk.eds) dy.insert(dy.end(), { VK_DYNAMIC_STATE_CULL_MODE_EXT, VK_DYNAMIC_STATE_FRONT_FACE_EXT, VK_DYNAMIC_STATE_PRIMITIVE_TOPOLOGY_EXT, VK_DYNAMIC_STATE_DEPTH_TEST_ENABLE_EXT, VK_DYNAMIC_STATE_DEPTH_WRITE_ENABLE_EXT, VK_DYNAMIC_STATE_DEPTH_COMPARE_OP_EXT, VK_DYNAMIC_STATE_DEPTH_BOUNDS_TEST_ENABLE_EXT, VK_DYNAMIC_STATE_STENCIL_TEST_ENABLE_EXT, VK_DYNAMIC_STATE_STENCIL_OP_EXT });
    VkPipeline r = s.create(m[0], m[1], t, dy, cache); for (auto x : m) vkDestroyShaderModule(vk.dev, x, nullptr);
    return r;
}
// "ahead_ready.bin" beside the cache: which halves made ahead are in the cache file, so that the next start need not go through them (4 s of all worker threads). It begins with what they depend on: the driver
// and this very program (its shader translation).
static std::mutex mark_mutex; static std::vector<u64> mark_done; static bool mark_due; static bool cache_read; // cache_read: the cache file was there and is of this driver
static std::string mark_head() {
    wchar_t me[1024]; GetModuleFileNameW(nullptr, me, 1024); std::error_code ec; const std::filesystem::path p(me); char b[240]; int n = snprintf(b, sizeof b, "%llX %llX %u %X %X %X ", (unsigned long long)std::filesystem::file_size(p, ec), (unsigned long long)std::filesystem::last_write_time(p, ec).time_since_epoch().count(), vk.props.vendorID, vk.props.deviceID, vk.props.driverVersion, vk.props.apiVersion);
    for (u8 x : vk.props.pipelineCacheUUID) n += snprintf(b + n, sizeof b - n, "%02X", x); return std::string(b) + "\n"; }
static std::vector<u64> mark_read() { std::vector<u64> r; if (!cache_read) return r; std::ifstream f(dir + "/ahead_ready.bin", std::ios::binary); std::vector<char> d((std::istreambuf_iterator<char>(f)), {}); const std::string h = mark_head(); if (d.size() < h.size() || memcmp(d.data(), h.data(), h.size())) return r; r.resize((d.size() - h.size()) / 8); memcpy(r.data(), d.data() + h.size(), r.size() * 8); return r; }
static void mark_write() { std::lock_guard g(mark_mutex); if (!mark_due) return; mark_due = false; std::ofstream f(dir + "/ahead_ready.bin", std::ios::binary); const std::string h = mark_head(); f.write(h.data(), h.size()); f.write((const char*)mark_done.data(), mark_done.size() * 8); }

// ---- pipelines from halves (VK_EXT_graphics_pipeline_library). A driver needs some 20 ms for a pipeline it does not know, in the middle of play. Its halves (the vertex program with its state, the fragment
// program with its state) are made ahead of time (foresee.cpp); joining them takes a fraction of a millisecond. The pipeline made as a whole takes the joined one's place as soon as it is there.
// KZ_HALVES=0: off. KZ_HALVES=always: every pipeline is joined and stays so (tests: the same picture?).
static const bool halves_only = [] { const char* e = getenv("KZ_HALVES"); return e && !strcmp(e, "always"); }();
#pragma pack(push, 1)
struct LibKey { u64 hash = 0; u32 stage = 0; PipeKey k; };
#pragma pack(pop)
struct LibHash { size_t operator()(const LibKey& k) const { return hash_bytes(&k, sizeof k); } }; struct LibEq { bool operator()(const LibKey& a, const LibKey& b) const { return !memcmp(&a, &b, sizeof a); } };
struct Lib { LibKey key; LibSource src; std::atomic<int> state{ 0 }; std::atomic<bool> cached{ false }; VkPipeline p = VK_NULL_HANDLE; }; // cached: the driver's cache has it, so that it is there in no time
static std::unordered_map<LibKey, Lib*, LibHash, LibEq> libs; static std::mutex lib_mutex; static std::condition_variable lib_done; static std::deque<Lib*> ahead; // ahead: under job_mutex
static std::atomic<u32> libs_left{ 0 }, joined{ 0 }, joined_late{ 0 }; static std::atomic<u64> joined_ns{ 0 }, joined_longest{ 0 }; static u64 libs_since;
static LibKey lib_key(LibStage s, const PipeKey& f, u64 hash) { // what a part depends on; the rest stays zero
    LibKey l; l.stage = s; PipeKey& k = l.k; k.sample_mask = 0; k.samples = 0; if (s != LIB_INPUT) { memcpy(k.color, f.color, sizeof k.color); k.depth = f.depth; k.samples = f.samples; }
    switch (s) {
    case LIB_VERTEX: l.hash = hash; memcpy(k.attr, f.attr, sizeof k.attr); k.reads = f.reads; k.points = f.points; k.depth_clamp = f.depth_clamp; k.polygon = f.polygon; break;
    case LIB_FRAGMENT: l.hash = hash; k.control = f.control; memcpy(k.tex, f.tex, sizeof k.tex); k.alpha_func = f.alpha_func; k.srgb = f.srgb; k.stipple = f.stipple; k.sprite = f.sprite; k.centroid = f.centroid; k.expand = f.expand; k.sample_mask = f.sample_mask; k.alpha_to_coverage = f.alpha_to_coverage; k.alpha_to_one = f.alpha_to_one; break;
    case LIB_INPUT: k.topology_class = f.topology_class; break;
    case LIB_OUTPUT: memcpy(k.blend, f.blend, sizeof k.blend); k.logic = f.logic; k.sample_mask = f.sample_mask; k.alpha_to_coverage = f.alpha_to_coverage; k.alpha_to_one = f.alpha_to_one; break;
    } return l;
}
static VkPipeline lib_build(const Lib& l) { // throws Unhandled
    const PipeKey& k = l.key.k; Stages s; TargetKey t; t.depth = k.depth; t.samples = k.samples & SAMPLES_COUNT; memcpy(t.color, k.color, sizeof t.color); VkShaderModule m = VK_NULL_HANDLE; std::vector<VkDynamicState> dy;
    static const VkGraphicsPipelineLibraryFlagBitsEXT part[] = { VK_GRAPHICS_PIPELINE_LIBRARY_PRE_RASTERIZATION_SHADERS_BIT_EXT, VK_GRAPHICS_PIPELINE_LIBRARY_FRAGMENT_SHADER_BIT_EXT, VK_GRAPHICS_PIPELINE_LIBRARY_VERTEX_INPUT_INTERFACE_BIT_EXT, VK_GRAPHICS_PIPELINE_LIBRARY_FRAGMENT_OUTPUT_INTERFACE_BIT_EXT };
    VkGraphicsPipelineLibraryCreateInfoEXT li{ VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_LIBRARY_CREATE_INFO_EXT }; li.flags = part[l.key.stage]; VkGraphicsPipelineCreateInfo ci{ VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO }; ci.pNext = &li; ci.flags = VK_PIPELINE_CREATE_LIBRARY_BIT_KHR; ci.layout = pipe_layout; if (l.key.stage != LIB_INPUT) ci.renderPass = render_pass(t);
    const VkSampleMask mask = k.sample_mask; s.ms.pSampleMask = &mask; s.ms.rasterizationSamples = (VkSampleCountFlagBits)std::max<u32>(1, t.samples); s.ms.alphaToCoverageEnable = k.alpha_to_coverage; s.ms.alphaToOneEnable = k.alpha_to_one;
    auto stage = [&](const std::vector<u32>& c, VkShaderStageFlagBits b) { dump_module(c, b == VK_SHADER_STAGE_VERTEX_BIT); m = module_of(c.data(), c.size()); s.st[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO; s.st[0].stage = b; s.st[0].module = m; s.st[0].pName = "main"; ci.stageCount = 1; ci.pStages = s.st; };
    switch (l.key.stage) {
    case LIB_VERTEX: { VpOptions vo; memcpy(vo.attr, k.attr, sizeof k.attr); vo.reads = k.reads; vo.points = k.points; stage(vp_translate(l.src.code, *l.src.vi, vo), VK_SHADER_STAGE_VERTEX_BIT);
        s.vp.viewportCount = s.vp.scissorCount = 1; s.rs.lineWidth = 1; s.rs.depthClampEnable = k.depth_clamp; s.rs.polygonMode = (VkPolygonMode)k.polygon; s.rs.depthBiasEnable = VK_TRUE; ci.pViewportState = &s.vp; ci.pRasterizationState = &s.rs;
        dy = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_DEPTH_BIAS, VK_DYNAMIC_STATE_LINE_WIDTH, VK_DYNAMIC_STATE_CULL_MODE_EXT, VK_DYNAMIC_STATE_FRONT_FACE_EXT }; break; }
    case LIB_FRAGMENT: { FpOptions fo; fo.real_half = vk.real_half; fo.depth32 = vk.depth24 == VK_FORMAT_D32_SFLOAT_S8_UINT; fo.control = k.control; memcpy(fo.tex, k.tex, 16); fo.alpha_func = k.alpha_func; fo.srgb = k.srgb; soft_options(fo, k, *l.src.fi, *l.src.buffered); fo.point_sprite = k.sprite; fo.centroid = k.centroid; fo.samples = k.samples; fo.expand = k.expand; fo.outputs = 0; for (int i = 0; i < 4; i++) if (k.color[i]) fo.outputs |= 1 << i;
        stage(fp_translate(l.src.code, *l.src.fi, *l.src.buffered, fo), VK_SHADER_STAGE_FRAGMENT_BIT); if (t.samples > 2 && k.samples & SAMPLES_MORE) { s.ms.sampleShadingEnable = VK_TRUE; s.ms.minSampleShading = .5f; } ci.pMultisampleState = &s.ms; ci.pDepthStencilState = &s.ds;
        dy = { VK_DYNAMIC_STATE_STENCIL_COMPARE_MASK, VK_DYNAMIC_STATE_STENCIL_WRITE_MASK, VK_DYNAMIC_STATE_STENCIL_REFERENCE, VK_DYNAMIC_STATE_DEPTH_TEST_ENABLE_EXT, VK_DYNAMIC_STATE_DEPTH_WRITE_ENABLE_EXT, VK_DYNAMIC_STATE_DEPTH_COMPARE_OP_EXT, VK_DYNAMIC_STATE_DEPTH_BOUNDS_TEST_ENABLE_EXT, VK_DYNAMIC_STATE_STENCIL_TEST_ENABLE_EXT, VK_DYNAMIC_STATE_STENCIL_OP_EXT }; if (vk.feat.depthBounds) dy.push_back(VK_DYNAMIC_STATE_DEPTH_BOUNDS); break; }
    case LIB_INPUT: { static const VkPrimitiveTopology cls[] = { VK_PRIMITIVE_TOPOLOGY_POINT_LIST, VK_PRIMITIVE_TOPOLOGY_LINE_LIST, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST }; s.ia.topology = cls[k.topology_class]; ci.pVertexInputState = &s.vi; ci.pInputAssemblyState = &s.ia; dy = { VK_DYNAMIC_STATE_PRIMITIVE_TOPOLOGY_EXT }; break; }
    case LIB_OUTPUT: for (u32 i = 0; i < 4; i++) if (k.color[i]) { s.at[i] = blend_of(k.blend[i]); s.cb.attachmentCount = i + 1; } s.cb.pAttachments = s.at; s.cb.logicOpEnable = k.logic != 0; s.cb.logicOp = (VkLogicOp)(k.logic ? k.logic - 1 : 0); ci.pColorBlendState = &s.cb; ci.pMultisampleState = &s.ms; dy = { VK_DYNAMIC_STATE_BLEND_CONSTANTS }; break;
    }
    s.dy.dynamicStateCount = (u32)dy.size(); s.dy.pDynamicStates = dy.data(); ci.pDynamicState = &s.dy; VkPipeline p = VK_NULL_HANDLE; const u64 t0 = pipe_log ? gcm_time_ns() : 0; VKC(vkCreateGraphicsPipelines(vk.dev, cache, 1, &ci, nullptr, &p)); if (pipe_log) driver_ns = gcm_time_ns() - t0; if (m) vkDestroyShaderModule(vk.dev, m, nullptr); return p;
}
static void lib_run(Lib* l, bool keep) { // its state is 1 and ours. Kept in the driver's cache alone until a draw wants it: all 30,000 loaded were 1.2 GB
    VkPipeline p = VK_NULL_HANDLE; bool ok = true; const u64 t0 = pipe_log ? gcm_time_ns() : 0; try { const Flight f(LibHash{}(l->key)); p = lib_build(*l); } catch (Unhandled& e) { ok = false; if (libs_failed++ < 20) kz_log("shaders ahead: the %s half of program %016llX cannot be made: %s", l->key.stage == LIB_VERTEX ? "vertex" : "fragment", (unsigned long long)l->key.hash, e.what()); } // nothing to join: a draw that needs it makes the pipeline as a whole and says what is missing
    if (pipe_log && keep) if (const u64 all = gcm_time_ns() - t0; all > 1000000) kz_log("half: %s of %zu bytes, %.2f ms, %.2f of them the driver, %s, thread %lu", l->key.stage == LIB_VERTEX ? "vertex" : l->key.stage == LIB_FRAGMENT ? "fragment" : "other", l->src.fi ? (size_t)l->src.fi->size : 0, all / 1e6, driver_ns / 1e6, l->cached ? "cached" : "new", GetCurrentThreadId());
    if (!keep && p) { vkDestroyPipeline(vk.dev, p, nullptr); p = VK_NULL_HANDLE; } { std::lock_guard g(lib_mutex); l->p = p; if (!l->cached.exchange(ok)) unsaved++; l->state = keep || !ok ? 2 : 0; } lib_done.notify_all();
}
static Lib* lib_at(const LibKey& k, const LibSource& src, bool* fresh = nullptr) { std::lock_guard g(lib_mutex); Lib*& l = libs[k]; if (fresh) *fresh = !l; if (!l) { l = new Lib; l->key = k; l->src = src; } return l; }
static VkPipeline lib_get(LibStage s, const PipeKey& f, u64 hash, const LibSource& src, bool& late) {
    Lib* l = lib_at(lib_key(s, f, hash), src); int z = 0; if (l->state == 2) return l->p; late |= s <= LIB_FRAGMENT && !l->cached;
    for (;; z = 0) { if (l->state.compare_exchange_strong(z, 1)) { lib_run(l, true); return l->p; } if (z == 2) return l->p; std::optional<Hurry> hurry; if (wanted_now) hurry.emplace(); std::unique_lock g(lib_mutex); lib_done.wait(g, [&] { return l->state != 1; }); }
}
static std::vector<Lib*> wanted;                                       // foresee.cpp's thread
bool lib_want(LibStage s, const PipeKey& k, u64 hash, const LibSource& src) { if (!vk.halves || (!refused.empty() && refused.count(LibHash{}(lib_key(s, k, hash))))) return false; bool fresh; Lib* l = lib_at(lib_key(s, k, hash), src, &fresh); if (fresh) wanted.push_back(l); return fresh; }
u32 lib_begin() { // all wanted ones are named
    std::unordered_map<u64, bool> had; for (u64 h : mark_read()) had.emplace(h, true); std::vector<Lib*> todo; { std::lock_guard g(mark_mutex); mark_done.clear(); for (auto& [h, x] : had) mark_done.push_back(h); for (Lib* l : wanted) if (const u64 h = LibHash{}(l->key); had.count(h)) l->cached = true; else { todo.push_back(l); mark_done.push_back(h); } } wanted = {};
    if (todo.empty()) return 0; libs_left += (u32)todo.size(); libs_since = GetTickCount64(); { std::lock_guard g(job_mutex); ahead.insert(ahead.end(), todo.begin(), todo.end()); } job_cv.notify_all(); return (u32)todo.size();
}
static VkPipeline join(const PipeKey& k) { // VK_NULL_HANDLE: not possible, make it as a whole
    VProg* v = vprog_by_id(k.vprog); FProg* p = fprog_by_id(k.fprog); if (!vk.halves || p->known) return VK_NULL_HANDLE; const u64 t0 = gcm_time_ns(); bool late = false; VkPipeline part[4];
    if (!refused.empty() && (refused.count(LibHash{}(lib_key(LIB_VERTEX, k, v->hash))) || refused.count(LibHash{}(lib_key(LIB_FRAGMENT, k, p->hash))))) return VK_NULL_HANDLE;
    part[0] = lib_get(LIB_VERTEX, k, v->hash, { v->code.data(), &v->info }, late); if (!part[0]) return VK_NULL_HANDLE; part[1] = lib_get(LIB_FRAGMENT, k, p->hash, { p->code.data(), nullptr, &p->info, &p->buffered, p->wide }, late); if (!part[1]) return VK_NULL_HANDLE;
    part[2] = lib_get(LIB_INPUT, k, 0, {}, late); part[3] = lib_get(LIB_OUTPUT, k, 0, {}, late); VkPipelineLibraryCreateInfoKHR li{ VK_STRUCTURE_TYPE_PIPELINE_LIBRARY_CREATE_INFO_KHR }; li.libraryCount = 4; li.pLibraries = part;
    VkGraphicsPipelineCreateInfo ci{ VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO }; ci.pNext = &li; ci.layout = pipe_layout; VkPipeline r; const u64 t1 = gcm_time_ns(); VKC(vkCreateGraphicsPipelines(vk.dev, VK_NULL_HANDLE, 1, &ci, nullptr, &r)); const u64 t2 = gcm_time_ns(), all = t2 - t0;
    joined++; joined_late += late; joined_ns += all; for (u64 m = joined_longest; all > m && !joined_longest.compare_exchange_weak(m, all);) {} if (pipe_log) kz_log("pipeline: joined in %.2f ms, %.2f of them the joining%s", all / 1e6, (t2 - t1) / 1e6, late ? ", a half was missing" : ""); return r;
}
Joined pipelines_joined() { const u32 n = joined.exchange(0); return { n, joined_late.exchange(0), n ? joined_ns.exchange(0) / 1e6f / n : 0, joined_longest.exchange(0) / 1e6f, libs_left }; }
static void run(Job* j) {
    static const int slow = [] { const char* e = getenv("KZ_SLOW_PIPELINES"); return e ? atoi(e) : 0; }(); if (slow && wanted_now) Sleep(slow); // tests: a driver that takes so many ms for a pipeline (AMD RX 6700 XT: 20 to 40, at times 600)
    const u64 t0 = pipe_log ? gcm_time_ns() : 0; VkPipeline p = (wanted_now && !j->listed && !j->better) || halves_only ? join(j->key) : VK_NULL_HANDLE; const bool quick = p != VK_NULL_HANDLE; if (!quick) { const Flight f(flight ? whole_id(j->key) : 0); p = build(j->key, j); } if (p) j->pipe->p = p; /* what it replaces may still be drawn with: it stays */
    if (pipe_log && !quick) { const u64 all = gcm_time_ns() - t0; spent_driver += driver_ns; spent_translate += all - driver_ns; if (wanted_now) kz_log("pipeline: %.1f ms, %.1f of them the driver, cpu %u", all / 1e6, driver_ns / 1e6, (u32)GetCurrentProcessorNumber()); }
    { std::lock_guard g(job_mutex); j->state = 2; if (j->why.empty()) j->pipe->ready.store(true, std::memory_order_release); } job_done.notify_all(); unsaved++; pending--;
    if (quick && !halves_only) { auto* b = new Job; b->key = j->key; b->pipe = j->pipe; b->better = true; pending++; { std::lock_guard g(job_mutex); background.push_front(b); } job_cv.notify_one(); }
}
static void save_cache() {
    if (dir.empty()) return; if (!unsaved.exchange(0)) return;
    // Written straight into the file, seen as memory: it is as large as the cache, which Windows may not have to give (issue 30)
    size_t n = 0; vkGetPipelineCacheData(vk.dev, cache, &n, nullptr); if (!n) return; const std::string t = dir + "/driver_cache.tmp"; bool ok = false;
    HANDLE f = CreateFileA(t.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr); if (f == INVALID_HANDLE_VALUE) return;
    if (HANDLE m = CreateFileMappingW(f, nullptr, PAGE_READWRITE, (DWORD)((u64)n >> 32), (DWORD)n, nullptr)) { // makes the file that long: a full disk is refused here
        if (void* v = MapViewOfFile(m, FILE_MAP_WRITE, 0, 0, n)) { ok = vkGetPipelineCacheData(vk.dev, cache, &n, v) == VK_SUCCESS; UnmapViewOfFile(v); } CloseHandle(m); }
    if (LARGE_INTEGER end; ok) { end.QuadPart = (LONGLONG)n; ok = SetFilePointerEx(f, end, nullptr, FILE_BEGIN) && SetEndOfFile(f); } CloseHandle(f);
    if (ok) ok = MoveFileExA(t.c_str(), (dir + "/driver_cache.bin").c_str(), MOVEFILE_REPLACE_EXISTING); else DeleteFileA(t.c_str());
    if (ok) mark_write(); // whatever it names is in the file now: it is set after the last half was made
}
static std::mutex save_mutex; static bool stopping;
static std::atomic<bool> save_due{ false };
void pipeline_idle() { if (!unsaved || pending) return; save_due = true; job_cv.notify_one(); } // nothing is drawn now: time to write the driver's cache
static void worker() {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL); SetThreadDescription(GetCurrentThread(), L"gpu pipelines"); maker();
    for (;;) {
        Job* j; bool now; { std::unique_lock g(job_mutex); job_cv.wait(g, [] { return !urgent.empty() || !background.empty() || !ahead.empty() || (save_due && !pending); }); if (urgent.empty() && background.empty() && !ahead.empty()) { Lib* l = ahead.front(); ahead.pop_front(); g.unlock(); int z = 0; if (!l->cached && l->state.compare_exchange_strong(z, 1)) lib_run(l, false); if (!--libs_left) { unsaved++; { std::lock_guard k(mark_mutex); mark_due = true; } save_due = true; kz_log("shaders ahead: all halves are ready (%.1f s)", (GetTickCount64() - libs_since) / 1e3); } continue; } if (urgent.empty() && background.empty()) { save_due = false; g.unlock(); std::lock_guard s(save_mutex); if (!pending && !stopping) save_cache(); continue; } now = !urgent.empty(); auto& q = urgent.empty() ? background : urgent; j = q.front(); q.pop_front(); }
        int z = 0; if (j->state.compare_exchange_strong(z, 1)) { wanted_now = now; if (now) SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST); run(j); if (now) SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL); } // a frame waits for it
        // The driver's cache (some 90 MB) is written once the list is prepared, on loading screens and in menus, and at the end; not after each pipeline met in play, which held up the next one.
        if (!pending && (!j->listed || libs_left)) continue; if (!pending) { std::lock_guard g(save_mutex); if (!pending && !stopping) save_cache(); }
    }
}
static Pipeline* enqueue(const PipeKey& k, bool now) {
    auto* p = new Pipeline; auto* j = new Job; j->key = k; j->pipe = p; j->listed = !now; pipes[k] = p; pending++; stat_pipelines++;
    { std::lock_guard g(job_mutex); jobs[p] = j; (now ? urgent : background).push_back(j); } job_cv.notify_one(); return p;
}
static constexpr u32 RECORD_OLD = 0x314B505A, RECORD = 0x324B505A;         // the old one has no checksum
static u32 checksum(const u8* p, size_t n) { u32 h = 0x811C9DC5; for (size_t i = 0; i < n; i++) h = (h ^ p[i]) * 0x01000193; return h; }
// The list on disk knows the engine's two samples only, whatever MSAA the player uses: the rest follows from that (sampled).
void key_soft(PipeKey& k) { k.stipple |= KEY_SOFT; }
static PipeKey plain(PipeKey k) {
    k.stipple &= ~KEY_SOFT;
    if (k.samples & SAMPLES_RAISED) { k.sample_mask = (u16)((k.sample_mask & raised_mask(1, k.samples & SAMPLES_COUNT) ? 1 : 0) | (k.sample_mask & raised_mask(2, k.samples & SAMPLES_COUNT) ? 2 : 0)); k.samples = 2; } k.samples &= SAMPLES_COUNT;
    for (u8& t : k.tex) if ((t & 7) == TK_QUINCUNX) t &= ~(TK_BOX | TK_SAMPLES); return k; }
static PipeKey raised(PipeKey k, u32 n, u32 resolve, bool soft) { // the same draw with other MSAA, and SHADOW QUALITY SOFT
    if (soft && fprogs[k.fprog].shadow) k.stipple |= KEY_SOFT;
    if (n > 2 && k.samples == 2) { k.samples = (u8)(n | SAMPLES_RAISED); k.sample_mask = raised_mask(k.sample_mask, n); }
    for (u8& t : k.tex) { if (n > 2 && t & (TK_MS | TK_MSD)) k.samples |= SAMPLES_MORE; if ((t & 7) == TK_QUINCUNX && resolve) t |= resolve == 1 ? TK_BOX : TK_BOX | TK_SAMPLES; } return k; }
// The list is the same for every card: the engine's depth is written as D24S8. Cards without that format (AMD) draw with D32S8, and a pipeline made for the other one is of no use to them:
// the shipped list, made on an NVIDIA card, had them compile nearly all pipelines again while the game was played (RX 6700 XT: 747 in seven minutes, 20 to 40 ms each).
static PipeKey for_list(PipeKey k) { k = plain(k); if (k.depth == VK_FORMAT_D32_SFLOAT_S8_UINT) k.depth = VK_FORMAT_D24_UNORM_S8_UINT; return k; }
static PipeKey for_card(PipeKey k) {
    if (k.depth != VK_FORMAT_D24_UNORM_S8_UINT && k.depth != VK_FORMAT_D32_SFLOAT_S8_UINT) return k; k.depth = (u16)vk.depth24;
    if (!vk.depth_direct) for (u8& t : k.tex) { if (t & TK_MSD) t &= ~TK_MSD; if ((t & 7) == TK_DEPTH) t = (u8)((t & ~7) | TK_2D); } // the depth is not read from the depth image itself (surface_textures)
    return k; }
static constexpr u32 KEY_VERSION = 2u << 16 | (u32)sizeof(PipeKey);       // raise the high half when the meaning of a key changes
static std::unordered_map<PipeKey, bool, KeyHash, KeyEq> on_disk; static std::recursive_mutex key_mutex; // the list and its file: the queue thread writes, a thread that fails to make a pipeline takes its key out
static void key_write(const PipeKey& k) { // {RECORD, vertex bytes, fragment bytes, buffered count and flags, checksum of the rest}, key, vertex code, fragment code, buffered quads
    if (!key_file) return; on_disk[k] = true;
    VProg& v = vprogs[k.vprog]; FProg& f = fprogs[k.fprog]; u32 h[5] = { RECORD, (u32)v.code.size(), (u32)f.code.size(), (u32)f.buffered.size() | (u32)f.wide << 30 | (u32)f.known << 31 };
    std::vector<u8> b; auto put = [&](const void* p, size_t n) { b.insert(b.end(), (const u8*)p, (const u8*)p + n); }; put(h, 20); put(&k, sizeof k); put(v.code.data(), v.code.size()); put(f.code.data(), f.code.size()); put(f.buffered.data(), f.buffered.size() * 2);
    h[4] = checksum(b.data() + 20, b.size() - 20) ^ h[1] ^ h[2] << 8 ^ h[3]; memcpy(&b[16], &h[4], 4); fwrite(b.data(), 1, b.size(), key_file); fflush(key_file);
}
static void key_forget(const PipeKey& k) { // any thread
    std::lock_guard g(key_mutex); const PipeKey l = for_list(k); if (!key_file || !on_disk.erase(l)) return;
    std::vector<PipeKey> keys; for (auto& [q, on] : on_disk) keys.push_back(q); on_disk.clear();
    std::lock_guard pg(prog_mutex); _chsize_s(_fileno(key_file), 0); rewind(key_file); const u32 v = KEY_VERSION; fwrite(&v, 4, 1, key_file); for (auto& q : keys) key_write(q); fflush(key_file);
}
Pipeline* pipeline_get(const PipeKey& k) {
    static PipeKey last; static Pipeline* lp; if (lp && !memcmp(&last, &k, sizeof k)) return lp;
    struct Front { u64 h = 0; Pipeline* p = nullptr; }; static Front front[4096]; const u64 h = hash_bytes(&k, sizeof k); Front& f = front[h >> 52]; last = k; if (f.p && f.h == h) return lp = f.p; // pipelines are never taken out of the map
    auto it = pipes.find(k); if (it != pipes.end()) { f.h = h; return lp = f.p = it->second; }
    if (!refused.empty() && refused.count(whole_id(k))) { static u32 n; if (++n <= 12 || n % 10000 == 0) kz_log("gpu: a draw is left out (%u so far): its shaders stopped this graphics driver when they were prepared, vertex program %016llX, fragment program %016llX", n, (unsigned long long)vprog_by_id(k.vprog)->hash, (unsigned long long)fprog_by_id(k.fprog)->hash); return lp = nullptr; }
    lp = enqueue(k, true); { std::lock_guard g(key_mutex); if (const PipeKey p = for_list(k); !on_disk.count(p)) key_write(p); } return lp;
}
VkPipeline pipeline_wait(Pipeline* p) { // called by the recorder. VK_NULL_HANDLE: it cannot be made, no program of the game (cannot): the draw is left out
    Slow slow("pipeline", 0);
    Job* j; { std::lock_guard g(job_mutex); j = jobs[p]; } LARGE_INTEGER f, s, e; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&s); int z = 0;
    auto fails = [&] { cannot(j->why, fprog_by_id(j->key.fprog)->hash); return VK_NULL_HANDLE; }; if (j->state == 2 && !j->why.empty()) return fails(); // prepared from the list, could not be made, and now a draw needs it
    if (j->state.compare_exchange_strong(z, 1)) { wanted_now = true; run(j); wanted_now = false; if (!j->why.empty()) return VK_NULL_HANDLE; } else { Hurry hurry; std::unique_lock g(job_mutex); job_done.wait(g, [&] { return j->state == 2; }); if (!j->why.empty()) { g.unlock(); return fails(); } }
    QueryPerformanceCounter(&e); stat_pipeline_stalls++; stat_pipeline_stall_us += (e.QuadPart - s.QuadPart) * 1000000 / f.QuadPart; return p->p;
}
void pipelines_for(u32 n, u32 resolve, bool soft) {
    if (n == 2 && !resolve && !soft) return; std::vector<PipeKey> l; u32 c = 0; for (auto& [k, p] : pipes) if (const PipeKey q = plain(k); !memcmp(&q, &k, sizeof k)) if (const PipeKey r = raised(k, n, resolve, soft); memcmp(&r, &k, sizeof k) && !pipes.count(r)) l.push_back(r);
    for (auto& k : l) { enqueue(k, false); c++; } if (c) kz_log("gpu: preparing %u pipelines for the antialiasing and shadows chosen", c);
}
u32 pipeline_pending() { return pending; }
VkPipelineCache pipeline_cache() { return cache; }
u32 pipeline_key_version() { return KEY_VERSION; }
int pipeline_records(const std::vector<u8>& d, const std::function<void(const PipeKey&, const u8*, u32, const u8*, u32, const std::vector<u16>&, u32)>& take) {
    u32 v = 0; if (d.size() >= 4) memcpy(&v, d.data(), 4); if (v != KEY_VERSION) return 1; size_t at = 4;
    while (at + 20 + sizeof(PipeKey) <= d.size()) { u32 h[5]; memcpy(h, &d[at], 20); const u32 nb = h[3] & 0xFFFF; const u64 size = 20 + sizeof(PipeKey) + h[1] + (u64)h[2] + nb * 2ull; if (h[0] != RECORD || at + size > d.size() || (checksum(&d[at + 20], (size_t)size - 20) ^ h[1] ^ h[2] << 8 ^ h[3]) != h[4]) return 2;
        PipeKey k; memcpy(&k, &d[at + 20], sizeof k); const u8* vc = &d[at + 20 + sizeof k], * fc = vc + h[1]; std::vector<u16> q(nb); if (nb) memcpy(q.data(), fc + h[2], nb * 2); take(k, vc, h[1], fc, h[2], q, h[3]); at += (size_t)size; } return at == d.size() ? 0 : 2;
}
void pipeline_record(std::vector<u8>& out, const PipeKey& k, const std::vector<u8>& vc, const std::vector<u8>& fc, const std::vector<u16>& q, u32 flags) { // as key_write
    const size_t from = out.size(); auto put = [&](const void* p, size_t n) { out.insert(out.end(), (const u8*)p, (const u8*)p + n); }; u32 h[5] = { RECORD, (u32)vc.size(), (u32)fc.size(), flags, 0 }; put(h, 20); put(&k, sizeof k); put(vc.data(), vc.size()); put(fc.data(), fc.size()); put(q.data(), q.size() * 2);
    h[4] = checksum(&out[from + 20], out.size() - from - 20) ^ h[1] ^ h[2] << 8 ^ h[3]; memcpy(&out[from + 16], &h[4], 4);
}
void pipeline_save() { std::lock_guard g(save_mutex); if (cache) save_cache(); }
static constexpr u32 KEY_BEFORE_DEPTH = 1u << 16 | (u32)sizeof(PipeKey);  // lists from before TK_DEPTH: the same keys; the programs that read the depth are drawn with another kind on that unit now
static constexpr u32 KEY_BEFORE_EXPAND = 1u << 16 | (u32)(sizeof(PipeKey) - 8); // lists from before PipeKey::expand: the same keys, 8 bytes shorter
static const bool learn_only = getenv("KZ_LEARN_ONLY") != nullptr; static std::vector<Drawn> taught; // tests: the lists teach (foresee.cpp) and nothing in them is prepared, as if each of their pipelines were met for the first time
void pipeline_init(const std::string& d, u32 threads) {
    dir = d; std::vector<u8> data;
    auto read = [&](const char* n) { data.clear(); if (dir.empty()) return; if (FILE* f = fopen((dir + n).c_str(), "rb")) { fseek(f, 0, SEEK_END); data.resize(ftell(f)); rewind(f); data.resize(fread(data.data(), 1, data.size(), f)); fclose(f); } };
    { // the driver's cache is 280 to 410 MB. The driver keeps a copy of its own; this one is only the file, seen as memory, so it takes nothing from what Windows has to give (issue 30)
        VkPipelineCacheCreateInfo ci{ VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO }; const void* v = nullptr; LARGE_INTEGER n{}; HANDLE f = dir.empty() ? INVALID_HANDLE_VALUE : CreateFileA((dir + "/driver_cache.bin").c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
        if (f != INVALID_HANDLE_VALUE) { if (GetFileSizeEx(f, &n) && n.QuadPart) if (HANDLE m = CreateFileMappingW(f, nullptr, PAGE_READONLY, 0, 0, nullptr)) { v = MapViewOfFile(m, FILE_MAP_READ, 0, 0, 0); CloseHandle(m); } CloseHandle(f); }
        if (v) { WIN32_MEMORY_RANGE_ENTRY r{ (void*)v, (size_t)n.QuadPart }; PrefetchVirtualMemory(GetCurrentProcess(), 1, &r, 0); ci.initialDataSize = (size_t)n.QuadPart; ci.pInitialData = v; cache_read = n.QuadPart > 32 && !memcmp((const u8*)v + 16, vk.props.pipelineCacheUUID, 16); }
        VKC(vkCreatePipelineCache(vk.dev, &ci, nullptr, &cache)); if (v) UnmapViewOfFile(v); } // the driver ignores data of another driver
    u32 n = threads ? threads : std::max(1u, cpu_count() / 2 - 1); for (u32 i = 0; i < n; i++) std::thread(worker).detach();
    depth_order_choose();
    if (dir.empty()) return; if (!flight) refused_load(dir); u32 left_out = 0;
    // One running game writes the list; further ones only read it.
    std::lock_guard keys_held(key_mutex); // until the list is read and its file stands where new keys go: a pipeline of the list that cannot be made (key_forget, on a worker) waits for that, or it would write a list of the part read so far
    const std::string path = dir + "/pipelines.bin"; read("/pipelines.bin"); if (FILE* f = fopen(path.c_str(), "ab")) fclose(f); key_file = _fsopen(path.c_str(), "r+b", _SH_DENYWR);
    u32 v = 0, count = 0, bad = 0, old = 0, shipped = 0; if (data.size() >= 4) memcpy(&v, data.data(), 4); std::vector<PipeKey> keys; std::vector<u8> z; bool known = v == KEY_VERSION; const size_t own_end = data.size();
    // What was ever drawn in tests of all levels (pipelines_known.bin beside the program, or KZ_KNOWN_PIPELINES): prepared like the own ones, so that a level played for the first time does not stop to compile (30 ms each). In the player's own list comes only what is drawn.
    if (known || data.empty()) { const char* e = getenv("KZ_KNOWN_PIPELINES"); wchar_t me[1024]; GetModuleFileNameW(nullptr, me, 1024); const std::filesystem::path p = e ? std::filesystem::path(e) : std::filesystem::path(me).parent_path() / "pipelines_known.bin"; std::ifstream f(p, std::ios::binary); std::vector<char> more((std::istreambuf_iterator<char>(f)), {}); u32 kv = 0; if (more.size() > 4) memcpy(&kv, more.data(), 4);
        if (kv == KEY_VERSION) data.insert(data.end(), more.begin() + (data.empty() ? 0 : 4), more.end()); else if (!more.empty()) kz_log("gpu: pipelines_known.bin is of another version and is not used"); } const size_t ks = v == KEY_BEFORE_EXPAND ? sizeof(PipeKey) - 8 : sizeof(PipeKey);
    for (size_t at = known || v == KEY_BEFORE_EXPAND || v == KEY_BEFORE_DEPTH || own_end < data.size() ? 4 : data.size(); at + 20 + ks <= data.size();) { // whatever is damaged is left out: the search goes on byte by byte until the next record
        u32 h[5]; memcpy(h, &data[at], 20); const bool o = h[0] == RECORD_OLD; const size_t head = o ? 16 : 20; u32 nb = h[3] & 0xFFFF; const u64 size = head + ks + h[1] + (u64)h[2] + nb * 2ull;
        if ((h[0] != RECORD && !o) || h[1] > 65536 || h[2] > 1 << 20 || at + size > data.size() || (!o && (checksum(&data[at + 20], (size_t)size - 20) ^ h[1] ^ h[2] << 8 ^ h[3]) != h[4])) { bad += h[0] == RECORD || o; at++; continue; }
        PipeKey k; memcpy(&k, &data[at + head], ks); if (ks < sizeof k) k.expand = 0; const u8* vc = &data[at + head + ks], * fc = vc + h[1]; std::vector<u16> q(nb); memcpy(q.data(), fc + h[2], nb * 2); bool wide = h[3] >> 30 & 1;
        try { k.vprog = vprog_get(vc, h[1] / 16)->id; FpInfo info = fp_scan(fc, h[2], wide ? 0x40 : 0); u64 s = structure_hash(fc, info, wide, z); k.fprog = fprog_add(fc, std::move(info), std::move(q), wide, h[3] >> 31, s)->id; if (o) { old++; translate(k); } } catch (Unhandled&) { bad++; at++; continue; }
        { // lists from before every enabled target got the program's output (the sky writes targets 1 to 3 and leaves 0 at zero): the target in the gap
            const u32 om = fprogs[k.fprog].info.out_mask; int top = -1; for (int i = 0; i < 4; i++) if (k.color[i]) top = i;
            for (int i = 0; i < top; i++) if (!k.color[i] && !(om >> i & 1)) { k.color[i] = k.color[top]; k.blend[i] = blend_bits(false, 0, 0, 0, 0, 0, 0, k.blend[top] >> 27); } }
        const PipeKey l = for_list(k); if (at < own_end && !on_disk.count(l)) { on_disk[l] = true; keys.push_back(l); } // a list from before has both formats
        if (const PipeKey c = for_card(k); learn_only) taught.push_back({ c, vprogs[c.vprog].hash, fprogs[c.fprog].hash }); else if (!refused.empty() && refused.count(whole_id(c))) left_out++; else if (!pipes.count(c)) { enqueue(c, false); count++; shipped += at >= own_end; } at += (size_t)size;
    }
    // Lists made before the lights read the multisampled surfaces themselves (TK_MS): the same programs in that form. The engine keeps the depth on unit 9 and the rest of the
    // G-buffer on 10 to 12; passes over the whole picture have the depth on 0 or 1.
    std::vector<PipeKey> more; for (const PipeKey& k : keys) { PipeKey m = k; for (int n = 0; n < 16; n++) if (m.tex[n] & TK_SAMPLES && !(m.tex[n] & (TK_MS | TK_MSD))) m.tex[n] |= n == 9 || n < 2 ? TK_MSD : n >= 10 && n <= 12 ? TK_MS : 0; if (memcmp(&m, &k, sizeof m)) { if (const PipeKey c = for_card(m); !pipes.count(c)) { enqueue(c, false); count++; } if (!on_disk.count(m)) { on_disk[m] = true; more.push_back(m); } } }
    // Lists made before a depth surface with one sample was read where it is (TK_DEPTH, Killzone 3): which unit of a program reads the depth is not in the list, so each unit that reads texels
    // by their place gets its turn, once (some 180 pipelines for 2,100). They are prepared and not written: the list gets what is really drawn.
    if (v == KEY_BEFORE_DEPTH || v == KEY_BEFORE_EXPAND) { u32 guesses = 0; for (const PipeKey& k : keys) for (int n = 0; n < 16; n++) if (k.tex[n] == (TK_2D | TK_UNNORM)) { PipeKey m = k; m.tex[n] = TK_DEPTH | TK_UNNORM; if (const PipeKey c = for_card(m); !pipes.count(c)) { enqueue(c, false); count++; guesses++; } }
        if (guesses) kz_log("gpu: %u of them for programs that may read the depth where it is", guesses); }
    if (left_out) kz_log("gpu: %u pipelines are left out for this driver", left_out);
    if (count) kz_log("gpu: preparing %u pipelines from earlier runs (%u of them only from pipelines_known.bin)%s", count, shipped, vk.depth24 == VK_FORMAT_D24_UNORM_S8_UINT ? "" : ", with 32-bit depth"); if (bad) kz_log("gpu: %u damaged entries in %s are left out", bad, path.c_str());
    if (!key_file) { kz_log("gpu: %s is in use by another game, this one only reads it", path.c_str()); return; }
    if (!known || bad || old) { _chsize_s(_fileno(key_file), 0); rewind(key_file); v = KEY_VERSION; fwrite(&v, 4, 1, key_file); for (auto& k : keys) key_write(k); fflush(key_file); } else fseek(key_file, 0, SEEK_END);
    for (auto& k : more) key_write(k); fflush(key_file);
}

std::vector<Drawn> pipelines_drawn() { std::vector<Drawn> r = taught; std::lock_guard g(prog_mutex); for (auto& [k, p] : pipes) r.push_back({ k, vprogs[k.vprog].hash, fprogs[k.fprog].hash }); return r; } // queue thread

// ---- render passes and framebuffers. Contents are always loaded and stored: what the engine no longer needs is not known here.
VkRenderPass render_pass(const TargetKey& k) {
    static std::mutex m; static std::map<TargetKey, VkRenderPass> all; std::lock_guard g(m); VkRenderPass& r = all[k]; if (r) return r;
    VkAttachmentDescription a[5]{}; VkAttachmentReference c[4], z; u32 n = 0, nc = 0;
    auto att = [&](u16 f, VkImageLayout l) { a[n].format = (VkFormat)f; a[n].samples = (VkSampleCountFlagBits)k.samples; a[n].loadOp = a[n].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_LOAD; a[n].storeOp = a[n].stencilStoreOp = VK_ATTACHMENT_STORE_OP_STORE; a[n].initialLayout = a[n].finalLayout = l; return VkAttachmentReference{ n++, l }; };
    for (u32 i = 0; i < 4; i++) if (k.color[i]) { c[i] = att(k.color[i], VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL); nc = i + 1; } else c[i] = { VK_ATTACHMENT_UNUSED, VK_IMAGE_LAYOUT_UNDEFINED };
    if (k.depth) z = att(k.depth & ~DEPTH_READ_ONLY, k.depth & DEPTH_READ_ONLY ? VK_IMAGE_LAYOUT_DEPTH_READ_ONLY_STENCIL_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
    if (k.depth & DEPTH_READ_ONLY && vk.store_none) a[n - 1].storeOp = VK_ATTACHMENT_STORE_OP_NONE_KHR; // storing counts as writing, at the end of a pass whose shaders read it (K3XPC's issue 46); the stencil is still stored
    VkSubpassDescription s{}; s.colorAttachmentCount = nc; s.pColorAttachments = c; s.pDepthStencilAttachment = k.depth ? &z : nullptr;
    const VkPipelineStageFlags st = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
    const VkAccessFlags wr = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, rd = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT;
    VkSubpassDependency d[2] = { { VK_SUBPASS_EXTERNAL, 0, st, st, wr, wr | rd, 0 }, { 0, VK_SUBPASS_EXTERNAL, st, st, wr, wr | rd, 0 } };
    VkRenderPassCreateInfo ci{ VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO }; ci.attachmentCount = n; ci.pAttachments = a; ci.subpassCount = 1; ci.pSubpasses = &s; ci.dependencyCount = 2; ci.pDependencies = d;
    VKC(vkCreateRenderPass(vk.dev, &ci, nullptr, &r)); return r;
}
struct FbKey { VkRenderPass rp; VkImageView v[5]; u32 w, h; bool operator<(const FbKey& o) const { return memcmp(this, &o, sizeof *this) < 0; } };
static std::map<FbKey, VkFramebuffer> fbs;
VkFramebuffer framebuffer(VkRenderPass rp, const VkImageView* v, u32 n, u32 w, u32 h) {
    FbKey k; memset(&k, 0, sizeof k); k.rp = rp; memcpy(k.v, v, n * sizeof *v); k.w = w; k.h = h; VkFramebuffer& f = fbs[k]; if (f) return f;
    VkFramebufferCreateInfo ci{ VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO }; ci.renderPass = rp; ci.attachmentCount = n; ci.pAttachments = v; ci.width = w; ci.height = h; ci.layers = 1; VKC(vkCreateFramebuffer(vk.dev, &ci, nullptr, &f)); return f;
}
void framebuffers_drop(Image* i) {
    for (auto it = fbs.begin(); it != fbs.end();) {
        bool hit = false; for (auto& [k, v] : i->views) hit |= std::find(it->first.v, it->first.v + 5, v) != it->first.v + 5;
        if (!hit) { ++it; continue; }
        VkFramebuffer f = it->second; release_later([f] { vkDestroyFramebuffer(vk.dev, f, nullptr); }); it = fbs.erase(it);
    }
}

// ---- samplers and texture sets
VkSampler sampler_get(const SamplerKey& k) {
    static struct { SamplerKey k; VkSampler s = VK_NULL_HANDLE; } quick[64]; u64 k0; u32 k1; static_assert(sizeof(SamplerKey) >= 12); memcpy(&k0, &k, 8); memcpy(&k1, (const char*)&k + 8, 4); auto& q = quick[(k0 * 0x9E3779B97F4A7C15ull ^ k1 * 0xC2B2AE3D27D4EB4Full) >> 58]; if (q.s && !memcmp(&q.k, &k, sizeof k)) return q.s;
    static std::map<SamplerKey, VkSampler> all; VkSampler& s = all[k]; if (s) { q.k = k; return q.s = s; }
    static const VkSamplerAddressMode w[] = { VK_SAMPLER_ADDRESS_MODE_REPEAT, VK_SAMPLER_ADDRESS_MODE_REPEAT, VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER }; // RSX numbers 1..4
    static const VkBorderColor b[] = { VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK, VK_BORDER_COLOR_FLOAT_OPAQUE_BLACK, VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE };
    VkSamplerCreateInfo ci{ VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO }; ci.magFilter = k.mag ? VK_FILTER_LINEAR : VK_FILTER_NEAREST; ci.minFilter = k.min ? VK_FILTER_LINEAR : VK_FILTER_NEAREST; ci.mipmapMode = k.mip == 2 ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
    ci.addressModeU = w[k.wrap[0]]; ci.addressModeV = w[k.wrap[1]]; ci.addressModeW = w[k.wrap[2]]; ci.borderColor = b[k.border]; ci.mipLodBias = k.bias / 256.f;
    ci.minLod = k.mip ? k.lod_min / 256.f : 0; ci.maxLod = k.mip ? std::max(k.lod_max, k.lod_min) / 256.f : 0.25f; // 0.25 keeps the choice between the min and mag filters while staying on level 0
    if (k.aniso > 1 && vk.feat.samplerAnisotropy) { ci.anisotropyEnable = VK_TRUE; ci.maxAnisotropy = std::min<float>(k.aniso, vk.props.limits.maxSamplerAnisotropy); }
    if (k.compare) { ci.compareEnable = VK_TRUE; ci.compareOp = (VkCompareOp)(k.compare - 1); }
    VKC(vkCreateSampler(vk.dev, &ci, nullptr, &s)); return s;
}
// The driver takes 1 to 2 us to fill a set, and with a light probe of its own nearly every draw of an object needs a new one: the recorder does it, not the queue thread. A set is in no earlier batch that is not done.
void texture_sets_write(const Batch& b) {
    if (b.set_writes.empty()) return;
    // A template: the driver gets one packed list instead of sixteen separate writes. The engine's light probes need several hundred new sets per frame.
    static const VkDescriptorUpdateTemplate all16 = [] { VkDescriptorUpdateTemplateEntry e{ 0, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 0, sizeof(VkDescriptorImageInfo) }; VkDescriptorUpdateTemplateEntry es[16]; for (u32 i = 0; i < 16; i++) { es[i] = e; es[i].dstBinding = i; es[i].offset = i * sizeof(VkDescriptorImageInfo); }
        VkDescriptorUpdateTemplateCreateInfo ci{ VK_STRUCTURE_TYPE_DESCRIPTOR_UPDATE_TEMPLATE_CREATE_INFO }; ci.descriptorUpdateEntryCount = 16; ci.pDescriptorUpdateEntries = es; ci.templateType = VK_DESCRIPTOR_UPDATE_TEMPLATE_TYPE_DESCRIPTOR_SET; ci.descriptorSetLayout = set_tex;
        VkDescriptorUpdateTemplate t; VKC(vkCreateDescriptorUpdateTemplate(vk.dev, &ci, nullptr, &t)); return t; }();
    for (auto& w : b.set_writes) vkUpdateDescriptorSetWithTemplate(vk.dev, w.set, all16, w.images);
}
VkDescriptorSet texture_set(const TexBind* t, u32 mask) {
    if (!mask) return VK_NULL_HANDLE;
    // Sets that no draw has used for a while are given out again. To look through all of them for those took 1 ms, about once a second while the view turns. So each new set looks at the oldest few, in the
    // order they were made; one still in use goes to the end.
    static const u32 KEPT = [] { const char* e = getenv("KZ_SETS_KEPT"); const int n = e ? atoi(e) : 0; return n > 0 ? (u32)n : 4096u; }(); static constexpr u32 PER_POOL = 512; struct Entry { VkDescriptorSet set; u64 used; }; // (tests: 64)
    static std::unordered_map<u64, Entry> sets; static std::vector<VkDescriptorSet> spare; static std::deque<u64> made; // made: the sets' keys, oldest first
    u64 raw[49]; u32 n = 0; raw[n++] = mask; for (u32 m = mask; m; m &= m - 1) { u32 i = __builtin_ctz(m); raw[n++] = t[i].uid | (u64)t[i].layout << 32; raw[n++] = (u64)t[i].view; raw[n++] = (u64)t[i].sampler; }
    u64 k = hash_bytes(raw, n * 8); struct Front { u64 k = 0; Entry* e = nullptr; }; static Front front[4096]; Front& fr = front[k >> 52]; if (fr.e && fr.k == k) { fr.e->used = cur->id; return fr.e->set; }
    auto it = sets.find(k); fr.k = k; if (it != sets.end()) { fr.e = &it->second; it->second.used = cur->id; return it->second.set; } fr.e = nullptr;
    if (spare.empty()) { // recycle sets that have not been used for a while before growing
        if (sets.size() >= KEPT) for (u32 n = 0; n < 32 && spare.empty(); n++) { const u64 q = made.front(); made.pop_front(); auto i = sets.find(q); if (i->second.used + 200 < cur->id && i->second.used <= batch_finished()) { if (Front& f = front[q >> 52]; f.k == q) f = {}; spare.push_back(i->second.set); sets.erase(i); } else made.push_back(q); }
        if (spare.empty()) {
            VkDescriptorPoolSize ps{ VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, PER_POOL * 16 }; VkDescriptorPoolCreateInfo ci{ VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO }; ci.maxSets = PER_POOL; ci.poolSizeCount = 1; ci.pPoolSizes = &ps; VkDescriptorPool p; VKC(vkCreateDescriptorPool(vk.dev, &ci, nullptr, &p));
            std::vector<VkDescriptorSetLayout> l(PER_POOL, set_tex); spare.resize(PER_POOL); VkDescriptorSetAllocateInfo ai{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO }; ai.descriptorPool = p; ai.descriptorSetCount = PER_POOL; ai.pSetLayouts = l.data(); VKC(vkAllocateDescriptorSets(vk.dev, &ai, spare.data()));
        }
    }
    VkDescriptorSet s = spare.back(); spare.pop_back(); auto& write = cur->set_writes.emplace_back(); write.set = s; VkDescriptorImageInfo* const ii = write.images; u32 c = 0;
    // Every binding is written, the unused ones with a view this set needs anyway: a recycled set must not keep views that were destroyed since.
    for (u32 any = __builtin_ctz(mask); c < 16; c++) { const TexBind& b = t[mask >> c & 1 ? c : any]; ii[c] = { b.sampler, b.view, b.layout }; }
    Entry& e = sets[k]; e = { s, cur->id }; fr.k = k; fr.e = &e; made.push_back(k); return s;
}

// ---- helper pipelines
#include "util_shaders.inc"
VkPipeline util_pipeline(Util u, const TargetKey& t, u32 masks, bool depth_write, u32 stencil_write) {
    struct K { TargetKey t; u32 u, masks, z, s; bool operator<(const K& o) const { return memcmp(this, &o, sizeof *this) < 0; } }; static std::map<K, VkPipeline> all;
    K k; memset(&k, 0, sizeof k); k.t = t; k.u = u; k.masks = masks; k.z = depth_write; k.s = stencil_write; VkPipeline& p = all[k]; if (p) return p;
    static const std::pair<const u32*, size_t> src[U_COUNT] = { { ms_to_texel_frag, std::size(ms_to_texel_frag) }, { depth_to_texel_frag, std::size(depth_to_texel_frag) }, { ms_depth_to_texel_frag, std::size(ms_depth_to_texel_frag) }, { depth16_to_texel_frag, std::size(depth16_to_texel_frag) }, { ms_depth16_to_texel_frag, std::size(ms_depth16_to_texel_frag) }, { texel_to_ms_frag, std::size(texel_to_ms_frag) }, { texel_to_depth_frag, std::size(texel_to_depth_frag) }, { texel_to_stencil_frag, std::size(texel_to_stencil_frag) }, { texel_resize_frag, std::size(texel_resize_frag) }, { texel_width_frag, std::size(texel_width_frag) }, { solid_frag, std::size(solid_frag) }, { solid4_frag, std::size(solid4_frag) }, { overlay_frag, std::size(overlay_frag) }, { texel_order_frag, std::size(texel_order_frag) }, { solid_frag, std::size(solid_frag) }, { hdr_frag, std::size(hdr_frag) }, { saturation_frag, std::size(saturation_frag) } };
    static VkShaderModule vs = module_of(full_vert, std::size(full_vert)), slope = module_of(plane_vert, std::size(plane_vert)), fs[U_COUNT]; if (!fs[u]) fs[u] = module_of(src[u].first, src[u].second);
    Stages s; s.ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST; bool per_sample = t.samples > 1 && u >= U_TEXEL_TO_MS && u <= U_TEXEL_TO_STENCIL;
    if (per_sample && !vk.feat.sampleRateShading) kz_fatal(nullptr, "gpu: %s lacks sample rate shading, needed to load a multisampled surface", vk.props.deviceName);
    s.ms.sampleShadingEnable = per_sample; s.ms.minSampleShading = 1; s.ds.depthTestEnable = s.ds.depthWriteEnable = depth_write; s.ds.depthCompareOp = VK_COMPARE_OP_ALWAYS;
    s.ds.stencilTestEnable = stencil_write != 0; s.ds.front = s.ds.back = { VK_STENCIL_OP_KEEP, VK_STENCIL_OP_REPLACE, VK_STENCIL_OP_KEEP, VK_COMPARE_OP_ALWAYS, 0xFF, stencil_write, 0xFF };
    for (int i = 0; i < 4; i++) s.at[i].colorWriteMask = masks >> (4 * i) & 15;
    if (u == U_OVERLAY) { auto& a = s.at[0]; a.blendEnable = VK_TRUE; a.srcColorBlendFactor = a.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE; a.dstColorBlendFactor = a.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA; a.colorBlendOp = a.alphaBlendOp = VK_BLEND_OP_ADD; }
    return p = s.create(u == U_PLANE ? slope : vs, fs[u], t, { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR }, VK_NULL_HANDLE);
}
}

// ---- K3XPC's first launch (K3XPC.exe --prepare-shaders): with no window, everything this PC's graphics driver has to compile, before the game first runs: every pipeline of the shipped list, with the
// programs of the player's own copy, and the halves of all programs the archive holds (foresee.cpp), so that nothing is left to compile while the game is played.
namespace rsx {
void post_prepare(); // post_kz3.cpp
bool read_programs(const PrepareShaders& w) { Sources from{ { 0, w.archive } }; from.insert(from.end(), w.packs.begin(), w.packs.end()); std::error_code ec; std::filesystem::create_directories(w.gpu, ec); return foresee_read(w.gpu, from, w.threads); }
int prepare_pipelines(const PrepareShaders& w, void (*progress)(u32 done, u32 total)) {
    Sources from{ { 0, w.archive } }; from.insert(from.end(), w.packs.begin(), w.packs.end()); std::vector<std::filesystem::path> lists{ w.list }; // what the maps of the packs draw is in a list of its own, used only with a pack
    if (const std::filesystem::path l = w.list.parent_path() / "pipelines_dlc.k3x"; !w.packs.empty() && std::filesystem::exists(l)) lists.push_back(l);
    foresee_read(w.gpu, from, std::clamp((w.threads ? w.threads : std::thread::hardware_concurrency()) / 2, 1u, 8u)); // nothing else runs. Mostly the launcher had it done already (--read-shaders)
    const Filled f = list_fill(lists, w.gpu, from, w.eboot, w.known); if (!f.why.empty()) { kz_log("shaders: %s", f.why.c_str()); return -1; }
    kz_log("shaders: %u vertex and %u fragment programs in this copy; %u of %u listed pipelines filled in, %u of other programs", f.vertex, f.fragment, f.filled, f.listed, f.missing); if (f.fragment < 1000 || f.filled < f.listed / 2) { kz_log("shaders: that is far too little for Killzone 3: the game's archive is incomplete or damaged"); return -1; }
    _wputenv_s(L"KZ_KNOWN_PIPELINES", w.known.wstring().c_str()); InitOptions o; o.window = false; o.cache_dir = w.gpu; std::error_code made; std::filesystem::create_directories(w.gpu, made); vk_init(o); refused_load(w.gpu); flight_begin(w.gpu); const u32 threads = w.threads ? w.threads : std::max(1u, std::thread::hardware_concurrency()); // nothing else runs: all of them
    const u64 before = stat_pipelines; pipeline_init(w.gpu, threads); const u32 whole = (u32)(stat_pipelines - before); std::thread post(post_prepare); // queued; some are already being compiled
    const u32 halves = vk.halves ? foresee_now(w.gpu, from, pipelines_drawn()) : 0, total = whole + halves; if (!vk.halves) kz_log("shaders: this driver makes no pipelines from halves: only the listed ones are prepared");
    for (u32 left; (left = pending + libs_left) > 0; Sleep(100)) if (progress) progress(total - std::min(left, total), total); post.join();
    if (progress) progress(total, total); if (pipe_log) kz_log("pipelines: %u, %.2f ms each to translate, %.2f ms in the driver", whole, spent_translate / 1e6 / std::max(1u, whole), spent_driver / 1e6 / std::max(1u, whole));
    for (int i = 0; i < 200 && save_due; i++) Sleep(10); unsaved++; if (halves) { std::lock_guard g(mark_mutex); mark_due = true; } pipeline_save(); std::error_code ec; const auto size = std::filesystem::file_size(std::filesystem::path(w.gpu) / "driver_cache.bin", ec);
    kz_log("shaders: %u pipelines and %u halves compiled, %u + %u of them could not be made; the driver's cache is %.0f MB", whole, halves, listed_failed.load(), libs_failed.load(), ec ? 0. : size / 1e6); flight_end(w.gpu); vk_shutdown(); if (ec) { kz_log("shaders: driver_cache.bin could not be written (is the drive full?)"); return -1; } return (int)total;
}
}
