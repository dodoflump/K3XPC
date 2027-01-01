// Loops over whole columns or rows, two rounds at once (docs/SPU.md, "Two rounds at once"): the Fourier transforms of Killzone 3's water (Gfx.Water, wws46). A frame with much water to see makes up to 120 tiles of waves,
// 32 x 32 places each; the three transforms of a tile were half of the job that the whole frame waits for.
// spu_pairs.cpp finds such loops by itself, but only where what is read and what is written are apart. These work in place. A round reads and writes the same numbers, and no other round touches them: that is known here
// by the list below, not proven, and the jobs recorded from the game have to come out the same to the byte. The rest is simple: every instruction of the loop is done once for two rounds; addresses are kept for each of the two.
// Overflow: a number of the transform is at most 2^20 times the largest that comes in (five steps, factors below 5.1), so when all of those are below 2^63 the host computes as the SPU does, and one look at them is enough.
// The registers the loop leaves behind are those no caller may rely on ($2 to $79); they stay as they were.
#include "spu.h"

namespace spu {
struct No { explicit No(int line = __builtin_LINE()) : at(line) {} int at; }; using Str = std::string;
namespace {
struct Area { int reg, bytes; };
struct Mask { int at; const char* bytes; };                           // control words the program makes when it starts; compared when the loop begins
struct Wave { int at, rounds, count; std::vector<Area> out; int from, to, bytes; bool look; }; // rounds: $5 at the start is `count`; 0: the loop has a number of its own. out: what is written (and read); from .. to: registers with addresses that are only read, `bytes` at each. look: the numbers that come in are floats
const char* const WATER = "2fd113fb4637ac99a6c4e295b14a1d55a1aad73e";
const Mask MASKS[] = { { 0x3b7a0, "0001020308090a0b1011121318191a1b" }, { 0x3b7b0, "040506070c0d0e0f141516171c1d1e1f" }, { 0x3b7c0, "00010203101112130405060714151617" }, { 0x3b7d0, "08090a0b18191a1b0c0d0e0f1c1d1e1f" }, { 0x3ba60, "00018080020380800405808006078080" }, { 0x3ba70, "080980800a0b80800c0d80800e0f8080" } };
const Wave WAVES[] = {
    { 0x1115c, 32, 0, { { 3, 4096 }, { 4, 4096 } }, 5, 16, 32 * 31 + 288, false }, // 16-bit numbers of twelve tiles -> a tile of complex ones, by rows
    { 0x131b0, 8, 32, { { 3, 8192 } }, 0, -1, 0, true },                 // 64 numbers of a column, four columns at a time
    { 0x0f8d0, 8, 32, { { 3, 4096 }, { 4, 4096 } }, 0, -1, 0, true },     // 32, real and imaginary parts apart
    { 0x10118, 32, 32, { { 3, 4096 }, { 4, 4096 } }, 0, -1, 0, true },    // a row of 32
};
std::array<int, 16> bytes_of(const char* h) { std::array<int, 16> b; for (int k = 0; k < 16; k++) { int v = 0; sscanf(h + 2 * k, "%2x", &v); b[k] = v; } return b; }
Str words_of(const std::array<int, 16>& b) { Str s = "K("; for (int q = 0; q < 4; q++) { char t[16]; snprintf(t, sizeof t, "%s0x%02x%02x%02x%02x", q ? ", " : "", b[4 * q], b[4 * q + 1], b[4 * q + 2], b[4 * q + 3]); s += t; } return s + ")"; }

struct Maker {
    Gen& g; const Wave& w; std::vector<Str> lines; int ops = 0, next = 0; std::map<int, int> data; std::set<int> fixed, moved, near_, floats; std::map<int, std::array<int, 16>> mask; std::set<int> as_two;
    void P(Str s) { lines.push_back(std::move(s)); }
    static bool pad(const Insn& i) { return i.n == I_nop || i.n == I_lnop || i.n == I_hbr || i.n == I_hbra || i.n == I_hbrr; }
    // one operation on addresses, or before the loop: registers named with the letter L
    Str plain(const Insn& i, char L) {
        auto r = [&](int k) { return S(L, k); }; const Str t = r(i.rt), a = r(i.ra), b = r(i.rb), c = r(i.rc); if (auto* k = g.constant((int)i.pc)) return S(t, " = K(", h((*k)[0]), ", ", h((*k)[1]), ", ", h((*k)[2]), ", ", h((*k)[3]), ");");
        switch (i.n) {
        case I_lqa: return S(t, " = ld(ls, ", h(absaddr(i)), ");"); case I_il: return S(t, " = il(", sx(i.imm, 16), ");"); case I_fsmbi: return S(t, " = fsmbi(", h(i.imm), ");"); case I_andi: return S(t, " = andi(", a, ", ", i.imm, ");");
        case I_ori: return S(t, " = ori(", a, ", ", i.imm, ");"); case I_ai: return S(t, " = ai(", a, ", ", i.imm, ");"); case I_a: return S(t, " = a(", a, ", ", b, ");"); case I_rotqbyi: return S(t, " = rotqbyi(", a, ", ", i.imm, ");");
        case I_shufb: return S(t, " = shufb(", a, ", ", b, ", ", c, ");"); case I_selb: return S(t, " = selb(", a, ", ", b, ", ", c, ");"); default: fprintf(stderr, "waves: %05x %s\n", (u32)i.pc, text(i).c_str()); throw No();
        }
    }
    Str value(int r) { if (auto i = data.find(r); i != data.end()) return S("t", i->second); if (!fixed.count(r) || moved.count(r)) { fprintf(stderr, "waves: $%d is neither a number of the loop nor one from before it\n", r); throw No(); } as_two.insert(r); return S("k", r); } // a number of the loop, or one from before it
    bool is_float(int r) const { auto i = data.find(r); return i != data.end() && floats.count(i->second); }
    Str shuffle(const Insn& i) {
        std::array<int, 16> m; if (auto x = mask.find(i.rc); x != mask.end() && !data.count(i.rc) && !moved.count(i.rc)) m = x->second; else throw No();
        const Str a = value(i.ra), b = value(i.rb); int q[4]; bool whole = true; for (int k = 0; k < 4; k++) { const int v = m[4 * k]; q[k] = v >> 2; for (int j = 0; j < 4; j++) whole &= m[4 * k + j] == v + j && !(v & 3) && v < 32; }
        auto is = [&](int x, int y, int z, int u) { return whole && q[0] == x && q[1] == y && q[2] == z && q[3] == u; }; const Str ab = "(wf(" + b + "), wf(" + a + ")";
        if (is(0, 2, 4, 6)) return "wi(_mm256_shuffle_ps" + ab + ", 0xDD))"; if (is(1, 3, 5, 7)) return "wi(_mm256_shuffle_ps" + ab + ", 0x88))"; if (is(0, 4, 1, 5)) return "wi(_mm256_unpackhi_ps" + ab + "))"; if (is(2, 6, 3, 7)) return "wi(_mm256_unpacklo_ps" + ab + "))";
        if (i.ra != i.rb) throw No(); Str s = "pick(" + a + ", _mm_setr_epi8("; for (int k = 15; k >= 0; k--) { const int v = m[k]; if (v >= 32 && v != 0x80) throw No(); s += S(v == 0x80 ? -128 : 15 - (v & 15), k ? ", " : "))"); } return s; // (host order: the first byte of a register is the last)
    }
    Str where(const Insn& i, char L) { return S("cw(", L, (int)i.ra, ") + ", h((u32)i.imm * 16)); }
    explicit Maker(Gen& g_, int f, const Wave& w_) : g(g_), w(w_) {
        // what comes before the loop, the loop (one piece of code, or several that follow each other: something else in the program may look like a jump into it), the return
        const auto& blocks = g.funcs[f]; int a = -1, z = -1; for (size_t k = 0; k < blocks.size(); k++) for (int x : g.B[blocks[k]].sx) for (size_t j = 0; j <= k; j++) if (blocks[j] == x) { if (a >= 0) throw No(); a = (int)j; z = (int)k; }
        if (a != 1 || z + 2 != (int)blocks.size() || blocks[0] != f || g.B[blocks.back()].kind != BI || g.B[f].kind != FALL) throw No(); std::vector<Insn> body; for (int k = a; k <= z; k++) { if (k < z && g.B[blocks[k]].kind != FALL) throw No(); const auto& l = g.B[blocks[k]].ins; body.insert(body.end(), l.begin(), l.end()); }
        const auto& head = g.B[f].ins; if (body.back().n != I_brnz) throw No(); char nm[16]; snprintf(nm, sizeof nm, "%05x", (u32)g.B[f].a); M all = 0; for (const std::vector<Insn>* l : { &head, (const std::vector<Insn>*)&body }) for (const Insn& i : *l) all |= defs(i) | uses(i).mask();
        P(S("// ", nm, "'s loop, two rounds at once, in place (waves)")); P(S("static KZ_SPU_CC bool waves_", nm, "(SpuContext& c, uint8_t* ls) {")); Str t = "  bool ok = true;"; if (w.count) t += S(" ok &= cw(c.r[5]) == ", w.count, ";");
        for (auto& o : w.out) t += S(" const Span o", o.reg, " = span(ok, cw(c.r[", o.reg, "]), 0, 1, ", o.bytes, ");"); if (w.out.size() > 1) t += S(" ok &= apart(o", w.out[0].reg, ", o", w.out[1].reg, ");"); P(t);
        if (w.from) { t = S("  for (int r = ", w.from, "; r <= ", w.to, "; r++) { const Span in = span(ok, cw(c.r[r]), 0, 1, ", w.bytes, ");"); for (auto& o : w.out) t += S(" ok &= apart(in, o", o.reg, ");"); P(t + " }"); }
        std::vector<Insn> start; for (const Insn& i : head) { if (pad(i)) continue; if (STORES[i.n]) { if (i.n == I_stqd && i.ra == 1) continue; throw No(); } start.push_back(i); } // (stores: what the function keeps for its caller and has back at the end)
        for (const Insn& i : start) if (i.n == I_lqa && !g.constant((int)i.pc)) for (auto& m : MASKS) if (m.at == absaddr(i)) { const auto b = bytes_of(m.bytes); mask[i.rt] = b; P(S("  ok &= _mm_movemask_epi8(_mm_cmpeq_epi8(ld(ls, ", h(m.at), "), ", words_of(b), ")) == 0xffff;")); }
        P("  if (!ok) return false;"); if (w.look) for (auto& o : w.out) P(S("  if (!modest(ls, cw(c.r[", o.reg, "]), ", o.bytes, ")) return false;"));
        M in = 0, set = 0; for (const Insn& i : start) { in |= uses(i).mask() & ~set; set |= defs(i); } { M s2 = set; for (const Insn& i : body) { if (pad(i)) continue; in |= uses(i).mask() & ~s2; s2 |= defs(i); } }
        t = "  V "; for (int r = 0, n = 0; r < 128; r++) if (has(all, r)) t += S(n++ ? ", " : "", "r", r, "{}"); P(t + ";"); t = " "; each_bit(in, [&](int r) { t += S(" r", r, " = c.r[", r, "];"); fixed.insert(r); }); P(t); for (const Insn& i : start) { P("  " + plain(i, 'r')); fixed.insert(i.rt); }
        // what in the loop is an address: everything that no load goes into
        std::set<int> loaded; std::vector<char> is_data; for (const Insn& i : body) { bool d = LOADS[i.n]; if (!d && !pad(i) && !STORES[i.n]) for (int r : uses(i)) d |= loaded.count(r) > 0; is_data.push_back(d); if (def(i) >= 0) { if (d) loaded.insert(def(i)); else { loaded.erase(def(i)); moved.insert(def(i)); } } }
        for (int r : moved) { int n = 0; bool by16 = true; for (const Insn& i : body) if (def(i) == r) { n++; by16 &= i.n == I_ai && i.ra == r && i.imm == 16; } if (n == 1 && by16) near_.insert(r); if (loaded.count(r)) throw No(); }
        const size_t top = lines.size(); Str decl = "  V "; { int n = 0; for (int r = 0; r < 128; r++) if (has(all, r)) decl += S(n++ ? ", " : "", "q", r, " = r", r); } P(decl + ";"); // q: the second round's
        auto both = [&](const Insn& i) { P("    " + plain(i, 'r') + " " + plain(i, 'q')); }; const size_t loop_at = lines.size(); if (w.rounds & 1) throw No();
        Str ahead = "    "; for (size_t k = 0; k < body.size(); k++) { const Insn& i = body[k]; if (!is_data[k] && !pad(i) && !STORES[i.n] && i.n != I_brnz) ahead += plain(i, 'q') + " "; } P(S("  for (int n = 0; n < ", w.rounds / 2, "; n++) {")); P(ahead);
        for (size_t k = 0; k < body.size(); k++) {
            const Insn& i = body[k]; if (pad(i) || i.n == I_brnz) continue; if (STORES[i.n]) {
                if (i.n != I_stqd || !data.count(i.rt)) throw No(); const Str x = is_float(i.rt) ? "nz(" + value(i.rt) + ")" : value(i.rt); P(near_.count(i.ra) ? S("    st_near(ls, ", where(i, 'r'), ", ", x, ");") : S("    st2(ls, ", where(i, 'r'), ", ", where(i, 'q'), ", ", x, ");")); continue; }
            if (!is_data[k]) { both(i); continue; } Str x; bool fl = false;
            if (LOADS[i.n]) { if (i.n != I_lqd || data.count(i.ra)) throw No(); x = near_.count(i.ra) ? S("wrev(near(ls, ", where(i, 'r'), "))") : S("wrev(raw(ls, ", where(i, 'r'), ", ", where(i, 'q'), "))"); }
            else switch (i.n) {
            case I_shufb: x = shuffle(i); fl = is_float(i.ra); if (fl != is_float(i.rb)) throw No(); break; case I_csflt: { const int s = 155 - i.imm; if (s < 0 || s > 64) throw No(); x = S("csflt<", s, ">(", value(i.ra), ")"); fl = true; break; }
            case I_fa: case I_fs: case I_fm: x = S(NAME[i.n], "(", value(i.ra), ", ", value(i.rb), ")"); fl = true; break; case I_fma: case I_fms: case I_fnms: x = S(NAME[i.n], "(", value(i.ra), ", ", value(i.rb), ", ", value(i.rc), ")"); fl = true; break;
            default: fprintf(stderr, "waves: %05x %s\n", (u32)i.pc, text(i).c_str()); throw No(); }
            P(S("    const W t", next, " = ", x, ";")); if (fl) floats.insert(next); data[i.rt] = next++; ops++;
        }
        t = "   "; for (int r : moved) t += S(" r", r, " = q", r, ";"); P(t); P("  }"); P("  return true;"); P("}\n"); t = " "; for (int r : as_two) t += S(" const W k", r, " = two(r", r, ");"); lines.insert(lines.begin() + (std::ptrdiff_t)top, t); (void)loop_at;
    }
};
}
std::vector<std::string> waves_of(Gen& g, int f) {
    if (g.p.sha1 != WATER) return {}; for (auto& w : WAVES) if (w.at == g.B[f].a) { try { return Maker(g, f, w).lines; } catch (No n) { die(S("waves: the loop at ", h(w.at), " is not as it was (spu_waves.cpp, ", n.at, ")")); } } return {};
}
}
