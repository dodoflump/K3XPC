// The SPU recompiler: every SPU program inside the EBOOT -> C++ (docs/SPU.md). Part of ppurecomp: ppurecomp --spu <EBOOT.elf> <output dir> [program ...] [--jobs N]
#pragma once
#include <algorithm>
#include <array>
#include <climits>
#include <cstdint>
#include <cstring>
#include <deque>
#include <functional>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace spu {
using u8 = uint8_t; using u16 = uint16_t; using u32 = uint32_t; using u64 = uint64_t; using s32 = int32_t; using s64 = int64_t;
[[noreturn]] inline void die(const std::string& w) { throw std::runtime_error(w); }

// ---- text
struct Hex { u32 v; int pad = 0; };                                    // {:x}
inline Hex x5(s64 v) { return { (u32)v, 5 }; }
inline void add(std::string& s, const std::string& x) { s += x; }
inline void add(std::string& s, const char* x) { s += x; }
inline void add(std::string& s, char x) { s += x; }
inline void add(std::string& s, Hex x) { char b[12]; int n = 12; do b[--n] = "0123456789abcdef"[x.v & 15]; while (x.v >>= 4); while (12 - n < x.pad) b[--n] = '0'; s.append(b + n, 12 - n); }
inline void add(std::string& s, s64 v) { s += std::to_string(v); }
inline void add(std::string& s, int v) { add(s, (s64)v); }
inline void add(std::string& s, u32 v) { add(s, (s64)v); }
inline void add(std::string& s, size_t v) { add(s, (s64)v); }
template <class... A> std::string S(const A&... a) { std::string s; (add(s, a), ...); return s; }
inline std::string h(s64 v) { return S("0x", Hex{ (u32)v }); }
inline std::string join(const std::vector<std::string>& l, const char* by) { std::string s; for (size_t k = 0; k < l.size(); k++) { if (k) s += by; s += l[k]; } return s; }
bool token(const std::string& s, size_t at, char& kind, int& reg, size_t& end); // \b([rs])(\d+)\b at this place

// ---- registers as a mask of 128 bits
struct M {                                                             // (not __int128: Microsoft's containers put one where 8 divides the address, and the compiler reads it as if 16 did)
    u64 a = 0, b = 0; constexpr M() = default; constexpr M(u64 low) : a(low) {} constexpr M(u64 low, u64 high) : a(low), b(high) {} constexpr explicit operator bool() const { return a || b; } constexpr bool operator==(const M&) const = default;
    friend constexpr M operator&(M x, M y) { return { x.a & y.a, x.b & y.b }; } friend constexpr M operator|(M x, M y) { return { x.a | y.a, x.b | y.b }; } friend constexpr M operator~(M x) { return { ~x.a, ~x.b }; }
    constexpr M& operator&=(M y) { return *this = *this & y; } constexpr M& operator|=(M y) { return *this = *this | y; }
};
constexpr M bit(int r) { return r < 64 ? M(1ull << r) : M(0, 1ull << (r - 64)); }
constexpr bool has(M m, int r) { return (r < 64 ? m.a >> r : m.b >> (r - 64)) & 1; }
constexpr M below(int r) { return r < 64 ? M((1ull << r) - 1) : M(~0ull, (1ull << (r - 64)) - 1); }      // $0 to the one before r
constexpr M ALL = ~M(), SAVED = ~below(80) | 2;                        // $1, $80..$127
constexpr M ARGS = below(32);                                          // what an unknown callee may read
constexpr M RESULT = (ARGS & ~M(4)) | SAVED;                           // what an unknown caller may read
constexpr M CLOBBERED = ~SAVED, NOTARGS = CLOBBERED & ~below(13);      // $13..$79
template <class Fn> void each_bit(M m, Fn fn) { for (int w = 0; w < 2; w++) for (u64 x = w ? m.b : m.a; x; x &= x - 1) fn(w * 64 + __builtin_ctzll(x)); }

// ---- instructions (spu_program.cpp)
enum Form : u8 { RR, RI7, RI8, RI10, RI16, RI18, RRR };
enum Op : u8 {
#define X(n, f, c) I_##n,
#include "spu_ops.inc"
#undef X
    OPS
};
inline constexpr const char* NAME[OPS] = {
#define X(n, f, c) #n,
#include "spu_ops.inc"
#undef X
};
struct OpSet {                                                         // made by the compiler from the names: a name that does not exist does not compile
    u64 b[4] = {}; constexpr OpSet() = default; constexpr bool operator[](Op o) const { return b[o >> 6] >> (o & 63) & 1; } friend constexpr OpSet operator|(OpSet a, const OpSet& c) { for (int k = 0; k < 4; k++) a.b[k] |= c.b[k]; return a; }
    consteval OpSet(const char* s) {
        while (*s) { while (*s == ' ') s++; int k = 0, n = 0; for (; k < OPS; k++) { for (n = 0; NAME[k][n] && NAME[k][n] == s[n]; n++) {} if (!NAME[k][n] && (!s[n] || s[n] == ' ')) break; } if (k == OPS) throw "no such instruction"; b[k >> 6] |= 1ull << (k & 63); s += n; }
    }
};
inline constexpr OpSet COND_BR("brz brnz brhz brhnz"), IND_COND("biz binz bihz bihnz"), STORES("stqd stqx stqa stqr"), LOADS("lqd lqx lqa lqr"), PAD("nop lnop hbr hbra hbrr"), END("br bra bi iret"), HALTS("heq heqi hgt hgti hlgt hlgti"), CALLS("brsl brasl bisl bisled"),
    FAST("fa fs fm fma fms fnms"), COMPARE("fcgt fcmgt fceq fcmeq"), KIND("cbd chd cwd cdd cbx chx cwx cdx");
struct Insn { u32 pc, word; Op n; Form f; u8 rt, ra, rb, rc; s32 imm; };
bool decode(u32 word, u32 pc, Insn& i);                                // false: not an instruction. Branch, lqr/stqr and hint immediates stay raw
inline int sx(u32 v, int bits) { return (int)(v << (32 - bits)) >> (32 - bits); }
inline int pcrel(const Insn& i) { return (i.pc + (sx(i.imm, 16) << 2)) & 0x3ffff; }
inline int absaddr(const Insn& i) { return (i.imm << 2) & 0x3ffff; }
int target(const Insn& i);                                             // -1: none known
struct Regs { int n = 0; u8 r[4]; const u8* begin() const { return r; } const u8* end() const { return r + n; } M mask() const { M m = 0; for (u8 x : *this) m |= bit(x); return m; } };
Regs uses(const Insn& i);                                              // in ascending order
int def(const Insn& i);                                                // the register it writes, or -1
inline M defs(const Insn& i) { const int d = def(i); return d < 0 ? 0 : bit(d); }
std::string text(const Insn& i);
inline int imm16(const Insn& i) { return i.imm & 0x8000 ? i.imm - 65536 : i.imm; }

// ---- programs (spu_program.cpp)
enum Kind { ELF, WWS, SPURSJOB, POLICY };
struct Program {
    std::string name, label, sha1; Kind kind = ELF; u32 file_off = 0, file_end = 0, base = 0, entry = 0, mem_size = 0, img_off = 0; bool pic = false;
    std::vector<u8> image, guid; std::vector<std::pair<s64, s64>> text, ro; std::vector<s64> roots;
    s64 word(s64 a) const { const s64 o = a - base; return o >= 0 && o <= (s64)image.size() - 4 ? (s64)((u32)image[o] << 24 | image[o + 1] << 16 | image[o + 2] << 8 | image[o + 3]) : -1; } // -1: outside
    bool in_text(s64 a) const { for (auto& t : text) if (t.first <= a && a < t.second) return true; return false; }
};
std::vector<Program> scan(const std::vector<u8>& d);

// ---- code, control flow and function boundaries of one program (spu_analyze.cpp)
struct Analysis {
    const Program& p; std::deque<Insn> insn; std::vector<int> at;      // insn: in the order they were reached; at: word -> number in it + 1
    std::set<s64> leaders, call_targets, roots, taken, seen_const; std::map<int, int> const_br, loops; std::map<int, std::vector<int>> jumps; std::vector<char> table; std::vector<int> unresolved;
    std::vector<std::pair<s64, const char*>> bad; std::vector<std::pair<int, int>> mfc; std::map<std::pair<std::string, int>, int> channels; // mfc: -1 is a command that is not known
    struct Ea { u8 kind = 0; int ea = 0; }; std::vector<Ea> facts_;    // constant address of a load or store. 1: absolute, 2: plus the load bias
    explicit Analysis(const Program& p);
    const Insn* get(s64 a) const { return a >= 0 && !(a & 3) && (size_t)(a >> 2) < at.size() && at[a >> 2] ? &insn[at[a >> 2] - 1] : nullptr; }
    const Ea* fact(s64 a) const { return a >= 0 && (size_t)(a >> 2) < facts_.size() && facts_[a >> 2].kind ? &facts_[a >> 2] : nullptr; }
private:
    bool in_table(s64 a) const { return a >= 0 && !(a & 3) && (size_t)(a >> 2) < table.size() && table[a >> 2]; }
    bool code_at(s64 a, Insn& i) const { const s64 w = p.word(a); if (w < 0) die(p.name + ": text outside of the image"); return decode((u32)w, (u32)a, i); }
    const Insn* fetch(s64 a); bool plausible(s64 a) const; std::vector<int> find_table(int pc); void trace(std::vector<s64> work); void run(); void chosen();
    std::vector<int> next(int a, const Insn& i) const; bool only_chosen(int q) const; bool starts_function(s64 a) const; s64 sweep() const; bool looks_like_entry(s64 a) const; int run_len(s64 a) const;
};

// ---- what is known about numbers (spu_scalar.cpp, floatrun)
struct Fact { char k = 0; int e = 0; std::array<u32, 4> w{}; bool operator==(const Fact& o) const { return k == o.k && (k == 'b' ? e == o.e : k != 'c' || w == o.w); } }; // 'c': these words; 'b': finite and below 2^e; 'm': every word 0 or all ones; 0: nothing
using Facts = std::array<Fact, 128>; using Packed = std::vector<std::pair<u8, Fact>>;
using Const = std::function<const std::array<u32, 4>*(int pc)>;        // the 16 bytes a load gives, when they are constant
constexpr int NONE = INT_MIN;
int bound(const Fact& f);                                              // magnitude below 2^this, or NONE
bool is_mask(const Fact& f);
struct Selected { char how = 0; std::array<u32, 4> w{}; int n = 0; int src[2]; }; // 'c': the words; 'm': every word is a whole word of these sources, or zero; 0: bytes are mixed
Selected selected(const Fact& a, const Fact& b, const std::array<u32, 4>& mask);
void advance(Facts& f, const Insn& i, const Const& c);
struct Limits {                                                        // which values of a run of float instructions have to be looked at
    enum How : u8 { MUL, ADD, MAD, CMP, MAX, ANY }; struct Step { How how; int v; std::vector<int> x; int pos = 0, cost = 0; };
    std::vector<int> base; std::vector<Step> ops; int K = 0; std::vector<char> checks; std::vector<int> last; void solve(); private: int eval(const std::vector<char>& c, int K);
};
struct Run { int K = 0, checks = 0; M regs = 0; std::vector<char> at, fast; Run(const std::vector<Insn>& run, const Facts& facts, const Const& c); }; // looks at registers that come in, at results; comparisons that can be the host's

// ---- first words (spu_scalar.cpp)
std::string scalar_expr(const Insn& i);                                // "": it has to be taken from the 16 bytes
std::string vector_expr(const Insn& i);
struct Plan {                                                          // one block. before: statements ahead of the instruction; value: its first word; store: what is stored instead of 16 bytes
    std::vector<std::pair<bool, std::string>> temps; std::unordered_map<int, std::vector<std::string>> before; std::unordered_map<int, std::string> value, store; int inserts = 0, narrow = 0;
    Plan() = default; Plan(const std::vector<Insn>& ins, size_t count, Facts facts, const Const& c, const std::function<std::string(const Insn&)>& ea, bool loads, bool stores);
};

// ---- flags for tests and comparisons
struct Flags { bool scalar = true, loads1 = true, stores1 = true, demand = true, drop = true, lazy = true, manual = true, steps = false, guards = true, flow = true, poison = false, count = false, pairs = true, verify = false, resume = true, chosen = true; };
extern Flags flag;

// ---- one program, translated (spu_emit.cpp)
enum End : u8 { BAD, CALL, HALT, STOP, BR, CBI, TABLE, ICOND, BI, COND, FALL };
struct Block { int a = 0; std::vector<Insn> ins; End kind = BAD; std::vector<int> s; int cont = -1; std::vector<int> sx; int cx = -1; }; // s, cont: addresses; sx, cx: the blocks there, or -1
struct RegFlow; struct Demand;
struct Gen {
    const Program& p; Analysis an; std::vector<Block> B; std::vector<int> block_at; std::vector<std::pair<std::string, int>> unhandled; int unhandled_sum = 0, narrow[2] = {}, const_loads = 0;
    std::set<int> extra; std::map<int, int> manual, redirect; std::map<int, int> special; // special: calls to code that is written when the program runs
    std::map<int, std::vector<int>> funcs; std::vector<int> owner; std::vector<char> enterable; std::map<int, int> fn_ids; std::vector<std::vector<Insn>> with_generated;
    std::set<int> stored; std::vector<std::pair<s64, s64>> ro; std::set<int> guarded; std::vector<std::pair<int, std::string>> twice; std::vector<int> general; bool halved = false;
    RegFlow* flow = nullptr; Demand* demand = nullptr; std::vector<Packed> know; std::vector<Plan> plans; const Const constant;
    std::vector<M> dirty, lv, lvV, pre, keep, reload, wide, mod, skip; std::vector<char> in_skip, lazy; std::vector<std::vector<int>> follow; std::vector<M> left, word;
    explicit Gen(const Program& p); ~Gen();
    int block(s64 a) const { return a >= 0 && !(a & 3) && (size_t)(a >> 2) < block_at.size() ? block_at[a >> 2] : -1; }
    const std::vector<Insn>& insns(int b) const { return with_generated.empty() || with_generated[b].empty() ? B[b].ins : with_generated[b]; }
    std::string companion(const Insn& i); const Plan* sc = nullptr; bool force_words = false;
    std::vector<std::string> write(const std::function<void(const std::string&, const std::string&)>& file); // the files' names
private:
    std::array<u32, 4> held{}; const std::array<u32, 4>* constant_(int a);
    struct { char k = 0; u8 ra = 0; } est[128]; Facts facts{}; M opaque = 0; using Lines = std::vector<std::string>;
    void find_manual(); void build_blocks(); Block succ(int a, const std::vector<char>& leader); void partition(); void find_ro(); void plan(); void needs(); std::map<int, Packed> constants(int f);
    std::string addr(s64 a) const { return p.pic ? S("(B + ", h(a), ")") : h(a); } std::string W(int r) const { return sc || force_words ? S("s", r) : S("w0(r", r, ")"); }
    std::string ea(const Insn& i); std::string expr(const Insn& i, M plain); std::string expr1(const Insn& i, M plain); std::string unsupported(const Insn& i); M denormal_consts(const std::vector<int>& blocks);
    std::string by_hand(int pc, int cont); void emit_function(int f, Lines& out); void emit_plain(int f, Lines& out); void emit_flow(int f, Lines& out, const std::string& check, char letter); std::set<int> guards(int f);
    void emit_body(const std::vector<Insn>& ins, size_t count, M& plain, Lines& w); void emit_run(const std::vector<Insn>& run, M& plain, Lines& w); void emit_insn(const Insn& i, M& plain, Lines& w);
    std::vector<std::pair<int, std::string>> table_switch(const Insn& i, const std::vector<int>& targets); bool polls(const Block& b); void read_facts(const Packed& k) { facts.fill({}); for (auto& x : k) facts[x.first] = x.second; } bool own(int f, s64 a) const { const int b = block(a); return b >= 0 && owner[b] == f; }
public: bool normal_return(int b) const;
};
std::pair<std::vector<std::string>, std::string> loop_of(Gen& g, int f, bool& twice); // spu_pairs.cpp: loops of two rounds at once
std::vector<std::string> waves_of(Gen& g, int f); // spu_waves.cpp: the same for the listed loops that work in place; empty: none

// ---- registers around calls (spu_flow.cpp)
struct Val { char k = 0; s32 a = 0, b = 0; bool operator==(const Val& o) const { return k == o.k && a == o.a && b == o.b; } bool operator<(const Val& o) const { return k != o.k ? k < o.k : a != o.a ? a < o.a : b < o.b; } };
using Slot = std::pair<int, int>;                                      // (-1, k): the stack pointer at entry + k; (pc, k): k more than what the instruction at pc gave
struct State { std::array<Val, 128> r{}; std::vector<std::pair<Slot, Val>> m; const Val* mem(Slot s) const; void put(Slot s, const Val& v); void pop(Slot s); };
struct RegFlow {
    Gen& g; bool compiled; std::vector<M> use, df, saved, keeps, MOD, USE, USEV, KILL, live, liveV, at_return, at_returnV, after; std::vector<int> callee, link, preds; // callee: -2 no call, -1 not known
    std::vector<char> outside, noreturn, refused, is_proc, normal; bool started = false; std::vector<int> procs; std::vector<std::vector<int>> body, inside; std::map<std::pair<int, int>, M> restored; std::unordered_map<int, bool> saves; M pointer[2] = {};
    std::vector<std::vector<Val>> sets; std::map<std::vector<Val>, int> set_ids; std::vector<int> sp_at_exit; // INT_MIN: not known
    explicit RegFlow(Gen& g); using Note = std::function<void(const Insn&, int, const State&)>;
    std::pair<bool, M> walk(int p, const Note& note = {}); void follow(const Insn& i, State& s, bool fresh = false);
    int known(int b) const { const int t = callee[b]; return t >= 0 && normal[t] ? t : -1; } bool returns(int b) const { const Block& x = g.B[b]; return x.kind == BI || (x.kind == ICOND && x.s.size() < 2); }
    M returned(int b) const; M touched(int p) const; bool saves_at(int pc) const { auto i = saves.find(pc); return i != saves.end() && i->second; }
private:
    std::vector<int> reach(int p) const; M expects(int p) const; void prove(); void summaries(); void liveness();
    std::vector<M> backwards(const std::vector<int>& blocks, const std::function<M(int)>& at_return, const std::vector<M>* passed);
};
struct Pair { M l = 0, v = 0; bool operator==(const Pair&) const = default; Pair& operator|=(const Pair& o) { l |= o.l; v |= o.v; return *this; } };
Pair tokens(const std::string& s, size_t from = 0);
struct Demand {
    struct Effect { int r; Pair always, full, word; int pc; };         // r: register defined, or -1
    Gen& g; RegFlow& F; std::vector<std::vector<Effect>> eff; std::unordered_set<int> dropped; explicit Demand(Gen& g); Pair back(int b, Pair x) const; bool drop(const std::unordered_set<int>& dead);
private:
    M pointer[2] = {}; bool paired = false; std::map<int, std::set<std::pair<int, int>>> pair; Effect effect(const Insn& i, const Plan& plan); void solve(); void save(bool off); void find_pairs();
    void flow(const std::vector<int>& blocks, const std::function<Pair(int)>& at_return, const std::vector<Pair>& USE, const std::vector<M>* passed, std::vector<Pair>& live);
};
int main(int argc, char** argv);
}
