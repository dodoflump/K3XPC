// The SPU operations of spu_ops.h for two registers at once, one in each half of a 256-bit host register: what tools/spurecomp/pairs.py writes its loops with.
// The same conventions: each half is a register, byte-reversed. The float forms are the ones without checks (fa_x and the like).
#pragma once
#include "spu_ops.h"

namespace kz::spu {
using W = __m256i;
SPUOP __m256 wf(W a) { return _mm256_castsi256_ps(a); }
SPUOP W wi(__m256 a) { return _mm256_castps_si256(a); }
SPUOP W ws32(int32_t v) { return _mm256_set1_epi32(v); }
SPUOP W two(V a) { return _mm256_broadcastsi128_si256(a); }
SPUOP W pair(V a, V b) { return _mm256_inserti128_si256(_mm256_castsi128_si256(a), b, 1); }
SPUOP V first(W a) { return _mm256_castsi256_si128(a); }
SPUOP V second(W a) { return _mm256_extracti128_si256(a, 1); }

// ---- memory: the 16 bytes at two addresses, in the order of memory; wrev puts them into a register's order. Addresses for whole registers lose their last four bits, as on the SPU.
SPUOP W raw(const uint8_t* ls, uint32_t a, uint32_t b) { return pair(_mm_load_si128((const V*)(ls + (a & 0x3fff0))), _mm_load_si128((const V*)(ls + (b & 0x3fff0)))); }
SPUOP W rawu(const uint8_t* ls, uint32_t a, uint32_t b) { return pair(_mm_loadu_si128((const V*)(ls + a)), _mm_loadu_si128((const V*)(ls + b))); }
SPUOP W wrev(W a) { return _mm256_shuffle_epi8(a, two(_mm_set_epi8(0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15))); }
SPUOP void st2(uint8_t* ls, uint32_t a, uint32_t b, W v) { // (b == a: the second half is not a round)
    v = wrev(v); _mm_store_si128((V*)(ls + (a & 0x3fff0)), first(v)); spu_stored(ls, a);
    if (b != a) { _mm_store_si128((V*)(ls + (b & 0x3fff0)), second(v)); spu_stored(ls, b); }
}
// Two rounds side by side in memory, and whether all floats of an area are below 2^63 (the first byte of a number: its sign and the upper seven bits of its exponent): spu_waves.cpp. The area does not go round the end of local store.
SPUOP W near(const uint8_t* ls, uint32_t a) { return _mm256_loadu_si256((const W*)(ls + (a & 0x3fff0))); }
SPUOP void st_near(uint8_t* ls, uint32_t a, W v) { _mm256_storeu_si256((W*)(ls + (a & 0x3fff0)), wrev(v)); spu_stored(ls, a); spu_stored(ls, a + 16); }
SPUOP bool modest(const uint8_t* ls, uint32_t a, uint32_t bytes) {
    W m = _mm256_setzero_si256(); for (uint32_t i = 0; i < bytes; i += 32) m = _mm256_max_epu8(m, _mm256_and_si256(near(ls, a + i), ws32(0x7f)));
    return _mm256_movemask_epi8(_mm256_cmpgt_epi32(m, ws32(0x5e))) == 0;
}
// The bytes of a register or of memory by a constant mask in host order (high bit: zero).
SPUOP W pick(W a, V m) { return _mm256_shuffle_epi8(a, two(m)); }

// ---- numbers
SPUOP W ai(W a, int32_t n) { return _mm256_add_epi32(a, ws32(n)); }
SPUOP W a(W x, W y) { return _mm256_add_epi32(x, y); }
SPUOP W sf(W x, W y) { return _mm256_sub_epi32(y, x); }
SPUOP W sfi(W x, int32_t n) { return _mm256_sub_epi32(ws32(n), x); }
SPUOP W and_(W x, W y) { return _mm256_and_si256(x, y); }
SPUOP W or_(W x, W y) { return _mm256_or_si256(x, y); }
SPUOP W xor_(W x, W y) { return _mm256_xor_si256(x, y); }
SPUOP W andc(W x, W y) { return _mm256_andnot_si256(y, x); }
SPUOP W andi(W x, int32_t n) { return _mm256_and_si256(x, ws32(n)); }
SPUOP W selb(W x, W y, W c) { return _mm256_or_si256(_mm256_and_si256(c, y), _mm256_andnot_si256(c, x)); }
SPUOP W mpy(W x, W y) { return _mm256_madd_epi16(_mm256_and_si256(x, ws32(0xffff)), y); }
SPUOP W mpya(W x, W y, W z) { return _mm256_add_epi32(mpy(x, y), z); }
SPUOP W xsbh(W x) { return _mm256_srai_epi16(_mm256_slli_epi16(x, 8), 8); }
SPUOP W xshw(W x) { return _mm256_srai_epi32(_mm256_slli_epi32(x, 16), 16); }
SPUOP W ceq(W x, W y) { return _mm256_cmpeq_epi32(x, y); }
SPUOP W cgt(W x, W y) { return _mm256_cmpgt_epi32(x, y); }
SPUOP W clgt(W x, W y) { const W s = ws32(INT32_MIN); return _mm256_cmpgt_epi32(_mm256_xor_si256(x, s), _mm256_xor_si256(y, s)); }
SPUOP W clgth(W x, W y) { const W s = _mm256_set1_epi16((short)0x8000); return _mm256_cmpgt_epi16(_mm256_xor_si256(x, s), _mm256_xor_si256(y, s)); }
SPUOP W ceqi(W x, int32_t n) { return ceq(x, ws32(n)); }
SPUOP W cgti(W x, int32_t n) { return cgt(x, ws32(n)); }
SPUOP W clgti(W x, int32_t n) { return clgt(x, ws32(n)); }
SPUOP W shl(W x, W n) { return _mm256_sllv_epi32(x, _mm256_and_si256(n, ws32(63))); }
SPUOP W rotm(W x, W n) { return _mm256_srlv_epi32(x, _mm256_and_si256(_mm256_sub_epi32(_mm256_setzero_si256(), n), ws32(63))); }
SPUOP W rotma(W x, W n) { return _mm256_srav_epi32(x, _mm256_and_si256(_mm256_sub_epi32(_mm256_setzero_si256(), n), ws32(63))); }
SPUOP W shli(W x, int32_t n) { n &= 63; return n > 31 ? _mm256_setzero_si256() : _mm256_slli_epi32(x, n); }
SPUOP W rotmi(W x, int32_t n) { n = -n & 63; return n > 31 ? _mm256_setzero_si256() : _mm256_srli_epi32(x, n); }
SPUOP W rotmai(W x, int32_t n) { n = -n & 63; return _mm256_srai_epi32(x, n > 31 ? 31 : n); }
SPUOP W rotqbii(W x, int32_t n) { n &= 7; return _mm256_or_si256(_mm256_slli_epi64(x, n), _mm256_srli_epi64(_mm256_shuffle_epi32(x, _MM_SHUFFLE(1, 0, 3, 2)), 64 - n)); } // n != 0

// ---- float
SPUOP W fa(W x, W y) { return wi(_mm256_add_ps(wf(x), wf(y))); }
SPUOP W fs(W x, W y) { return wi(_mm256_sub_ps(wf(x), wf(y))); }
SPUOP W fm(W x, W y) { return wi(_mm256_mul_ps(wf(x), wf(y))); }
SPUOP W fma(W x, W y, W z) { return wi(_mm256_fmadd_ps(wf(x), wf(y), wf(z))); }
SPUOP W fms(W x, W y, W z) { return wi(_mm256_fmsub_ps(wf(x), wf(y), wf(z))); }
SPUOP W fnms(W x, W y, W z) { return wi(_mm256_fnmadd_ps(wf(x), wf(y), wf(z))); }
SPUOP W nz(W x) { return wi(_mm256_add_ps(wf(x), _mm256_setzero_ps())); }
SPUOP __m256 sq(W x) { return _mm256_mul_ps(wf(x), wf(x)); }                      // look() and both(), begun with a number instead of a sum
SPUOP __m256 sq(W x, __m256 s) { return _mm256_fmadd_ps(wf(x), wf(x), s); }
SPUOP __m256 plus(__m256 x, __m256 y) { return _mm256_add_ps(x, y); }
template <int K> SPUOP bool beyond2(__m256 over) { static_assert(K > 0 && K < 63); return _mm256_movemask_ps(_mm256_cmp_ps(over, wf(ws32((2 * K + 127) << 23)), _CMP_NLT_UQ)) != 0; }
template <int S> SPUOP W cflts(W x) {
    const __m256 y = S ? _mm256_mul_ps(wf(x), wf(ws32((S + 127) << 23))) : wf(x);
    return _mm256_xor_si256(_mm256_cvttps_epi32(y), _mm256_cmpgt_epi32(wi(y), ws32(0x4effffff)));
}
template <int S> SPUOP W csflt(W x) { static_assert(S <= 64); const __m256 y = _mm256_cvtepi32_ps(x); return wi(S ? _mm256_mul_ps(y, wf(ws32((127 - S) << 23))) : y); }
template <int S> SPUOP W cuflt(W x) { static_assert(S <= 64);
    const __m256 h = _mm256_cvtepi32_ps(_mm256_srli_epi32(x, 16)), l = _mm256_cvtepi32_ps(_mm256_and_si256(x, ws32(0xffff))), y = _mm256_fmadd_ps(h, _mm256_set1_ps(65536.0f), l);
    return wi(S ? _mm256_mul_ps(y, wf(ws32((127 - S) << 23))) : y);
}
SPUOP W rsqrt(W x) { // (the caller has made sure that x is a number the host has)
    const W m = _mm256_and_si256(x, ws32(0x7fffffff)), zero = _mm256_cmpgt_epi32(ws32(0x00800000), m);
    const __m256 r = _mm256_div_ps(_mm256_set1_ps(1.0f), _mm256_sqrt_ps(_mm256_blendv_ps(wf(m), _mm256_set1_ps(1.0f), wf(zero))));
    return wi(_mm256_blendv_ps(r, wf(ws32(0x7ffffc00)), wf(zero)));
}
SPUOP W rsqrt1(W x) { // of a register with the same word four times
    const V v = _mm_unpacklo_epi64(first(x), second(x)), r = rsqrt(v); return _mm256_permute4x64_epi64(_mm256_castsi128_si256(r), _MM_SHUFFLE(1, 1, 0, 0));
}

// ---- where a loop reads and writes: the addresses from a on, n rounds with a step, over bytes `more` past the last one. In local store and not turned around its end, or ok is false.
struct Span { int64_t lo, hi; };
SPUOP Span span(bool& ok, uint32_t a, int32_t step, uint32_t n, uint32_t more) {
    const int64_t e = (int64_t)a + (int64_t)step * (int64_t)(n - 1); const Span s{ (a < e ? (int64_t)a : e) & ~15ll, (a < e ? e : (int64_t)a) + more }; ok &= s.lo >= 0 && s.hi <= 0x40000; return s;
}
SPUOP bool apart(Span a, Span b) { return a.hi <= b.lo || b.hi <= a.lo; }
// Words of x (addresses) for which 16 bytes from x + from .. x + to on touch s: all ones. Addresses go round at the end of local store, so the distance does too.
SPUOP W touches(W x, Span s, uint32_t from, uint32_t to) {
    const uint32_t lo = (uint32_t)s.lo - to - 15, len = (uint32_t)(s.hi - s.lo) + (to - from) + 30; const W d = _mm256_and_si256(_mm256_sub_epi32(x, ws32((int)lo)), ws32(0x3ffff)); return _mm256_cmpeq_epi32(_mm256_min_epu32(d, ws32((int)len)), d);
}
SPUOP bool any(W x) { return !_mm256_testz_si256(x, x); }
#ifdef KZ_PAIRS_COUNT                                                   // tests: how often each loop was done here, and why not
extern "C" void spu_pairs_count(const char* name, int what, uint32_t rounds);
#define KZ_PAIRS(name, what, n) spu_pairs_count(name, what, n)
#else
#define KZ_PAIRS(name, what, n) ((void)0)
#endif
}  // namespace kz::spu
