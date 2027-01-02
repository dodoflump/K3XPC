// Killzone 3's geometry job (Gfx.PB.Geometry, wws18) on two or three threads (docs/SPEED.md; after Ash01Live's work on Killzone 2). Included by generated code only (tools/spurecomp/spu_emit.cpp, halves_of).
//
// The job goes through the frame's list of things to draw, some 640 in a fight, once and in order, and writes the graphics chip's commands for them: 19 parts of 20 of its time, for which every frame waits. Here the
// list is cut. What makes that safe is the program's own: the commands go into blocks of memory that are joined by jumps; at the start of each stands a gate at which whoever reads the commands waits until the
// block is complete; and the first thing the job does is to write down every state of the chip that it keeps track of. So each part after the first begins in a block of its own with all of that once more, as if it
// were the beginning, and the part before it ends with a jump there, as the job otherwise does to what comes after it. All of it is done by the program's own functions.
//   The blocks come from the engine's pools, as those of other jobs beside it do. The numbers by which the chip gives blocks back are divided: the earlier a part, the lower.
//   The writer also keeps up to two started blocks for data, of which it cuts pieces. Only one thread may go on with those: the part that is given away takes them, and the writer here forgets them.
#pragma once
#include "spu_context.h"

namespace kz {
template <SpuFn Loop, SpuFn NewBlock, SpuFn Begin, SpuFn Finish> struct Halves {
    enum : uint32_t { LOOP = 0x8f90, NEW_BLOCK = 0x15848, BEGIN = 0x148d0, FINISH = 0x155b0, RETURN = 0xb4fc,
                      GATE = 0x70, NEXT = 0x74, BLOCK = 0x80, NUMBER = 0x88, LAST = 0x90, STARTED = 0x8110 + 0x30, PLACE = 0x80e4, /* of the writer */ FROM = 0, TO = 8 /* of the list, 8 bytes each */ };
    static uint32_t get(const uint8_t* ls, uint32_t a) { uint32_t v; __builtin_memcpy(&v, ls + (a & 0x3fffc), 4); return __builtin_bswap32(v); }
    static void set(uint8_t* ls, uint32_t a, uint32_t v) { v = __builtin_bswap32(v); __builtin_memcpy(ls + (a & 0x3fffc), &v, 4); }
    struct Regs { alignas(16) uint8_t b[128 * 16]; explicit Regs(const SpuContext& c) { __builtin_memcpy(b, (const void*)c.r, sizeof b); } void back(SpuContext& c) const { __builtin_memcpy((void*)c.r, b, sizeof b); } };
    template <SpuFn F> static void call(SpuContext& c, uint8_t* ls, uint32_t fn) { c.r[0] = spu_pref(RETURN); if (spu_call_flow(c, ls, F, fn, RETURN) != RETURN) [[unlikely]] spu_fatal(c, fn, "a function came back elsewhere (spu_halves.h)"); }
    template <SpuFn F> static void call(SpuContext& c, uint8_t* ls, uint32_t fn, const Regs& r, uint32_t a = 0, uint32_t b = 0) { c.r[4] = spu_pref(a); c.r[5] = spu_pref(b); call<F>(c, ls, fn); r.back(c); } // $3: the writer, $1: the stack, as they came

    // Every state once more. The program's function for it starts at the beginning of the block, for in the job's first one nothing stands there. Here the gate does, and the release of the blocks before, so it is told that the
    // block begins where the writer is: PLACE is where the writer's piece of commands goes in memory, and a new one has just begun.
    static void begin(SpuContext& c, uint8_t* ls, const Regs& r) {
        const uint32_t w = spu_word0(c.r[3]), block = get(ls, w + BLOCK), at = get(ls, w + PLACE) + get(ls, w + 8) - get(ls, w); if (at & 15) [[unlikely]] spu_fatal(c, BEGIN, "a block that does not begin at 16 bytes (spu_halves.h)");
        set(ls, w + BLOCK, at); call<Begin>(c, ls, BEGIN, r); set(ls, w + BLOCK, block);
    }
    KZ_SPU_CC static uint32_t first(SpuContext& c, uint8_t* ls, uint32_t) { const Regs r(c); call<Loop>(c, ls, LOOP); r.back(c); call<Finish>(c, ls, FINISH); return 0; } // on another thread
    KZ_SPU_CC static uint32_t between(SpuContext& c, uint8_t* ls, uint32_t) { begin(c, ls, Regs(c)); return first(c, ls, 0); } // on a third one: it begins like the last part and ends like the first

    static bool run(SpuContext& c, uint8_t* ls) {
        SpuBeside* const b = c.beside; if (c.busy || (spu_word0(c.r[0]) & 0x3fffc) != RETURN) return false;
        const uint32_t writer = spu_word0(c.r[3]), list = spu_word0(c.r[4]), from = get(ls, list + FROM), to = get(ls, list + TO), number = get(ls, writer + NUMBER), last = get(ls, writer + LAST), n = (to - from) >> 3;
        if (to < from || n < 96 || last < number + 256 || !get(ls, writer + GATE) || !get(ls, writer + NEXT)) return false;
        SpuBeside* const d = n >= 192 && last - number >= 384 ? b->next : nullptr; b->items = n; c.beside = nullptr;
        const auto place = [&](uint32_t share) { return from + 8 * (16 + (uint32_t)((uint64_t)(n - 32) * (share > 1024 ? 1024 : share) >> 10)); };
        const uint32_t one = place(d || !b->next ? b->share : 512), two = d ? place(b->share + d->share) : one; const Regs r(c);
        const auto give = [&](SpuBeside& x, uint32_t end, uint32_t numbers, SpuFn work) { // the part that begins at this place of the list and of the commands, up to `end`, to another thread
            SpuContext& o = *x.c; void* const user = o.user; __builtin_memcpy((void*)&o, (const void*)&c, sizeof o); o.user = user; o.ls = x.ls; __builtin_memcpy(x.ls, ls, kSpuLsSize); set(x.ls, list + TO, end); set(x.ls, writer + LAST, numbers);
            for (uint32_t k = 0; k < 2; k++) if (const uint32_t s = writer + STARTED + 12 * k; get(ls, s)) { set(ls, s, 0); set(ls, s + 4, 0); set(ls, s + 8, 0); } // (the program's own "none, but there may be one". ~0 is its "none, and never one": with both so, it writes down the next block it begins at address 0, where the interrupt's branch stands)
            set(ls, writer + GATE, 0); set(ls, writer + NUMBER, numbers); call<NewBlock>(c, ls, NEW_BLOCK, r, 0x40000000); // the first block of the next part. It leaves a jump in the one before, which that part writes over; and as it knows of no gate, that one stays closed
            set(x.ls, writer + NEXT, get(ls, writer + BLOCK)); set(ls, list + FROM, end); x.start(x, work); };
        const uint32_t piece = (last - number) / (d ? 3 : 2); give(*b, one, number + piece, &first); if (d) give(*d, two, number + 2 * piece, &between);
        begin(c, ls, r); call<Loop>(c, ls, LOOP); b->wait(*b); r.back(c); c.beside = b; return true;
    }
};
}
