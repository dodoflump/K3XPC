// The search for the four nearest light probes, by hand. The job wws15 (Gfx.LightProbes) looks them up in a tree for every object it lights, tens of thousands of steps a frame, and the translated code does each step twice: the
// fourth number of a position is no float but a mark, beyond the host's range when taken as one, so the whole step is worked out again in the exact form (ext_fma), though nothing ever uses that number. In the first section
// of Icy Incursion that was 22 ms of processor time a frame on a Steam Deck. Called at the start of wws15's function at 42d0 (written there by tools/spurecomp; on Linux by linux/game/spu_after.h), in place of the program's own function at 42d0; docs/STEAMDECK.md.
// The same steps in the same order with the same rounding (the thread truncates, denormals are zero), so the same four come out. Whatever is unusual (few probes, numbers beyond 2^62) is left to the translated code: false,
// and nothing written. KZ_PROBES=0: always the translated code; KZ_PROBES=2: the stack is left as that code leaves it, for comparisons of the whole local store (linux/tools/jobrun.cpp).
//
// The tree itself, up to 190 KB, is no longer copied into the local store either (it was, for each of the 90 to 155 jobs a frame, and pushed everything else out of the second cache). Once a search has shown where a tree lies in
// memory, how long it is and what its first and last probe look like, the next load of it is left out, the search reads it where it lies, and only the four probes found, all the job looks at, go into the local store. Whenever another
// job begins, or the search leaves its work to the translated code, what was left out is copied after all. (Linux only: with the large third-level cache of a desktop processor it gained nothing, 1 January 2027.) KZ_PROBES=copy: always copied; =poison: rubbish in its place, so that anything else that read it would show.
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <immintrin.h>
#include <mutex>
typedef uint8_t u8; typedef uint32_t u32;
static inline u32 be32(const u8* p) { u32 v; memcpy(&v, p, 4); return __builtin_bswap32(v); }
static inline void put32(u8* p, u32 v) { v = __builtin_bswap32(v); memcpy(p, &v, 4); }
static const char* const HOW = [] { const char* e = getenv("KZ_PROBES"); return e ? e : "1"; }(); static const int WAY = *HOW == 'c' || *HOW == 'p' ? 1 : atoi(HOW); static const bool SPARE = WAY == 1 && *HOW != 'c' && !getenv("KZ_JOB_CAP"), POISON = *HOW == 'p';

// ---- the trees seen so far, and what was loaded into this thread's local store
static constexpr u32 NODE = 96;
struct Tree { const u8* from; u32 bytes; u8 first[NODE], last[NODE]; bool same() const { return !memcmp(from, first, NODE) && !memcmp(from + bytes - NODE, last, NODE); } };
static std::atomic<const Tree*> trees[16]; static std::mutex learning;
struct Load { const u8* from; u8* to; u32 n; bool meets(const u8* a, size_t k) const { return n && a < to + n && a + k > to; } };
enum State : u8 { NONE, LEFT, USED }; struct Slot { Load l; const Tree* tree; State state; }; // LEFT: not copied, no search has used it yet. USED: it belongs to a job of the light probes, and stays good until something else is loaded there
static thread_local struct { u8* ls; Load runs[4]; u32 next; Slot slots[3]; u32 active; } my; // runs: the last loads, pieces that follow on each other as one
void probe_store(u8* ls) { my = {}; my.ls = ls; }
static void copy_after_all(Slot& s) { memcpy(s.l.to, s.l.from, s.l.n); s.state = NONE; my.active--; }
void probe_job(const char* program) { if (my.active && strcmp(program, "wws15")) for (auto& s : my.slots) if (s.state == LEFT) copy_after_all(s); }
size_t probe_copy(u8* to, const u8* from, size_t n) { // a load into the local store: how many of its bytes need not be copied
    if (!SPARE || !my.ls || (size_t)(to - my.ls) > 0x3FFFF) return 0;
    Load* run = nullptr; for (auto& r : my.runs) if (r.n && to == r.to + r.n && from == r.from + r.n) run = &r; else if (r.meets(to, n)) r.n = 0;
    if (run) run->n += (u32)n; else my.runs[my.next++ % 4] = { from, to, (u32)n };
    Slot* at = nullptr; if (my.active) for (auto& s : my.slots) if (s.state == LEFT && s.l.n < s.tree->bytes && to == s.l.to + s.l.n && from == s.l.from + s.l.n) at = &s; else if (s.state != NONE && s.l.meets(to, n)) s.state = NONE, my.active--;
    if (!at) {
        const Tree* tree = nullptr; for (auto& e : trees) if (const Tree* t = e.load(std::memory_order_acquire); t && t->from == from) tree = t; if (!tree || !tree->same()) return 0;
        for (auto& s : my.slots) if (s.state == NONE) at = &s; if (!at) return 0; *at = { { from, to, 0 }, tree, LEFT }; my.active++;
    }
    const u32 room = at->tree->bytes - at->l.n, k = (u32)(n < room ? n : room); at->l.n += k; if (POISON) memset(to, 0xA5, k); return k;
}
const u8* probe_tree; u32 probe_bytes; // for linux/tools/jobrun.cpp: the last tree that was searched in the local store
static void learn(const u8* first, u32 bytes) {
    probe_tree = first; probe_bytes = bytes;
    const Load* run = nullptr; for (auto& r : my.runs) if (r.to == first && r.n >= bytes) run = &r; if (!run) return;
    std::lock_guard g(learning); Tree* t = new Tree; t->from = run->from; t->bytes = bytes; memcpy(t->first, t->from, NODE); memcpy(t->last, t->from + bytes - NODE, NODE); static u32 next = 0; std::atomic<const Tree*>* at = nullptr;
    for (auto& e : trees) if (const Tree* o = e.load(); o && o->from == t->from) { if (o->bytes == bytes && o->same()) { delete t; return; } at = &e; } // (an old one is never freed: another thread may be looking at it)
    if (!at) at = &trees[next++ % 16]; at->store(t, std::memory_order_release);
}

// ---- the search
alignas(16) static const u32 ORDER[5][4] = { { 0, 1, 2, 3 }, { 0, 1, 2, 2 }, { 0, 1, 1, 2 }, { 0, 0, 1, 2 }, { 0, 0, 1, 2 } }; // by how many of the four are farther than the new one: where each place takes its number from,
alignas(16) static const u32 NEW[5][4] = { { 0, 0, 0, 0 }, { 0, 0, 0, ~0u }, { 0, 0, ~0u, 0 }, { 0, ~0u, 0, 0 }, { ~0u, 0, 0, 0 } };        // and which place the new one gets
// r: the program's registers, each with its first word in the highest lane. $3: the tree (+0: how many probes, +20: the first), $4: where the four addresses go, $5: the position
extern "C" __attribute__((visibility("default"))) bool kz_probe_search(u8* ls, const __m128i* r) {
    constexpr u32 LS = 0x3FFFF; const u32 tree = (u32)_mm_extract_epi32(r[3], 3) & LS & ~3u, n = be32(ls + tree), first = be32(ls + ((tree + 20) & LS)) & LS, base = first - NODE, half = n >> 1;
    const u8* nodes = ls + first; Slot* spared = nullptr; if (my.active && ls == my.ls) for (auto& s : my.slots) if (s.state != NONE && s.l.meets(nodes, 1)) spared = &s; auto leave = [&] { if (spared) copy_after_all(*spared); return false; };
    if (n <= 4 || n > LS / NODE || first & 15 || first + n * NODE > LS + 1 || !WAY) return leave(); if (spared && (spared->l.to != nodes || spared->l.n != n * NODE)) return leave();
    if (spared) nodes = spared->l.from, spared->state = USED; else if (SPARE && ls == my.ls && my.runs[0].n | my.runs[1].n | my.runs[2].n | my.runs[3].n) { learn(nodes, n * NODE); for (auto& x : my.runs) x.n = 0; }
    nodes -= NODE; const __m128i swap = _mm_setr_epi8(3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12);
    const __m128 xyz = _mm_castsi128_ps(_mm_setr_epi32(-1, -1, -1, 0)), limit = _mm_set_ss(0x1p124f), p = _mm_and_ps(_mm_castsi128_ps(_mm_shuffle_epi32(r[5], 0x1B)), xyz);
    __m128 best = _mm_castsi128_ps(_mm_set1_epi32(0x7F7FFFFE)); __m128i who = _mm_setzero_si128(); struct { u32 near; float far2; } way[64]; float worst; _mm_store_ss(&worst, best); u32 i = 1, k = 0, deepest = 0;
    auto at = [&](u32 j) __attribute__((always_inline)) { return nodes + j * NODE; };
    auto look = [&](u32 j) __attribute__((always_inline)) { // the probe j: is it one of the four?
        const __m128 d = _mm_sub_ps(p, _mm_and_ps(_mm_castsi128_ps(_mm_shuffle_epi8(_mm_load_si128((const __m128i*)at(j)), swap)), xyz)), q = _mm_mul_ps(d, d);
        const __m128 s = _mm_add_ss(_mm_add_ss(q, _mm_movehdup_ps(q)), _mm_movehl_ps(q, q)); if (!_mm_comilt_ss(s, limit)) return false;
        const __m128 all = _mm_broadcastss_ps(s); const int m = __builtin_popcount(_mm_movemask_ps(_mm_cmpgt_ps(best, all))); if (!m) return true;
        const __m128i o = _mm_load_si128((const __m128i*)ORDER[m]); const __m128 z = _mm_load_ps((const float*)NEW[m]);
        best = _mm_blendv_ps(_mm_permutevar_ps(best, o), all, z); who = _mm_castps_si128(_mm_blendv_ps(_mm_permutevar_ps(_mm_castsi128_ps(who), o), _mm_castsi128_ps(_mm_set1_epi32((int)(base + j * 96))), z));
        _mm_store_ss(&worst, _mm_permute_ps(best, 0xFF)); return true;
    };
    for (;;) {
        while (i <= half) { // down, on the side of the position
            const u8* e = at(i); const u32 axis = e[15] & 3; if (axis == 3) return leave(); const __m128 v = _mm_castsi128_ps(_mm_cvtsi32_si128((int)be32(e + axis * 4))), c = _mm_castsi128_ps(_mm_cvtsi32_si128(((const int*)&p)[axis])), d = _mm_sub_ss(c, v), q = _mm_mul_ss(d, d);
            if (!_mm_comilt_ss(q, limit)) return leave(); const u32 near = i * 2 + (_mm_comigt_ss(d, _mm_setzero_ps()) ? 1 : 0); way[k].near = near; _mm_store_ss(&way[k].far2, q); k++; i = near;
        }
        deepest = k > deepest ? k : deepest; if (i <= n && !look(i)) return leave();
        u32 from = i, up = i >> 1; k--;
        for (;; k--) { // up again, until a place is reached whose other side may hold something nearer
            if (way[k].near == from && _mm_comigt_ss(_mm_load_ss(&worst), _mm_load_ss(&way[k].far2))) break;
            from = up; up >>= 1; if (!up) goto done;
        }
        if (!look(up)) return leave(); i = from == up * 2 ? from + 1 : up * 2; k++;
    }
done:
    if (spared) for (int j = 0; j < 4; j++) if (const u32 a = ((const u32*)&who)[j]) memcpy(ls + a, nodes + (a - base), NODE);
    if (WAY == 2) { const u32 sp = (u32)_mm_extract_epi32(r[1], 3), f = sp - 544; const __m128i all = _mm_setr_epi8(15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 0); _mm_store_si128((__m128i*)(ls + (f & 0x3FFF0)), _mm_shuffle_epi8(r[1], all)); for (k = 0; k < deepest; k++) { u32 b; memcpy(&b, &way[k].far2, 4); put32(ls + ((f + 32 + k * 8) & LS), way[k].near); put32(ls + ((f + 36 + k * 8) & LS), b); } }
    _mm_store_si128((__m128i*)(ls + ((u32)_mm_extract_epi32(r[4], 3) & 0x3FFF0)), _mm_shuffle_epi8(who, swap)); return true;
}
