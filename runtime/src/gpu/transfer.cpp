// Memory copies and image transfers: NV0039 (memory to memory), NV3062 and NV309E (destination surfaces), NV308A (image data in the
// command stream) and NV3089 (scaled image). Inputs of earlier draws were copied when those draws were decoded, so a transfer can act
// on guest memory at once; results that still live on the GPU are fetched first, or copied on the GPU where both ends are surfaces.
#include "state.h"
#include "post.h"
#include "watch.h"
#include "../runtime.h"
#include "../gcm.h"
#include <algorithm>

namespace rsx {
const char* where_now(); // state.cpp
static u32 regs[8][0x800]; static u64 stat_gpu_copies, stat_cpu_copies;
u64 stat_moves, stat_moved_bytes, stat_moved_ns; // copies in guest memory: the frame lines of state.cpp
struct Moving { u64 t = gcm_time_ns(), n; Moving(u64 bytes) : n(bytes) {} ~Moving() { stat_moves++; stat_moved_bytes += n; stat_moved_ns += gcm_time_ns() - t; } };

// Copies into video memory go through its second view (runtime.cpp), and read through it too where they can: memmove has to see that both ends overlap.
static u8* view(u32 ea, u32 n) { u8* v = video_view(ea, n); return v ? v : guest(ea); }
static void write_ahead(u32 ea, u32 n) { if (!video_view(ea, n)) return guest_write(ea, n); copies_done++; if (watch_is_gpu_owned(ea, n)) surfaces_flush_pages(ea, n, "write"); watch_write_aside(ea, n); }
static void copy_memory() { // NV0039
    const u32* r = regs[1]; auto R = [&](u32 m) { return r[m >> 2]; };
    u32 src = dma_ea(R(0x184), R(0x30C), "transfer source"), dst = dma_ea(R(0x188), R(0x310), "transfer destination"), len = R(0x31C), lines = R(0x320), fmt = R(0x324); s32 sp = (s32)R(0x314), dp = (s32)R(0x318);
    if ((fmt & 0xFF) != 1 || (fmt >> 8 & 0xFF) != 1) kz_fatal(nullptr, "gpu: memory transfer with element steps %08X", fmt);
    if (!len || !lines) return;
    if (lines > 1 && (sp < 0 || dp < 0)) kz_fatal(nullptr, "gpu: memory transfer with negative pitch %d, %d", sp, dp);
    u32 sn = sp * (lines - 1) + len, dn = dp * (lines - 1) + len;
    if (static const bool xl = getenv("KZ_XFER_LOG") != nullptr; xl) { static u32 n; if (n++ < 40) kz_log("gpu: memory transfer %08X -> %08X, %u bytes x %u lines, pitches %d %d (%s)", src, dst, len, lines, sp, dp, where_now()); } // tests
    aside_write(dst, dn, "memory transfer");
    if (kz3_scene_copy(src, dst, len, lines, sp, dp)) return; // Killzone 3: the scene for the post effects stays on the GPU at its resolution (post_kz3.cpp); nothing reads the copy then
    Surface* a = surface_find(src, sn), * b = surface_find(dst, dn); // a whole surface to another of the same shape
    if (a && b && a->owned && a->pitch == (u32)sp && b->pitch == (u32)dp && a->samples() == 1 && !a->zfmt && len == a->w * a->bpp && len == b->w * b->bpp && lines == a->h && lines == b->h && surface_copy(a, 0, 0, a->w, a->h, b, 0, 0, b->w, b->h, false)) { stat_gpu_copies++; return; }
    Moving moving((u64)len * lines); guest_read(src, sn); write_ahead(dst, dn); stat_cpu_copies++; u8* const to = view(dst, dn); const u8* const in = view(src, sn);
    if (len == (u32)sp && len == (u32)dp) memmove(to, in, (size_t)len * lines); else for (u32 y = 0; y < lines; y++) memmove(to + (size_t)y * dp, in + (size_t)y * sp, len);
}

struct Target { u32 ea, pitch, bpp; bool swizzled; u32 lw, lh; }; // destination of NV308A and NV3089
static Target target(u32 context) {
    if (context == 0x313371C3) { // linear surface
        const u32* r = regs[3]; u32 f = r[0x300 >> 2], bpp = f == 1 ? 1 : f == 4 ? 2 : f == 10 || f == 11 ? 4 : 0; if (!bpp) kz_fatal(nullptr, "gpu: transfer surface format %u", f);
        return { dma_ea(r[0x188 >> 2], r[0x30C >> 2], "transfer surface"), r[0x304 >> 2] >> 16, bpp, false, 0, 0 };
    }
    if (context == 0x31337A73) { // swizzled surface
        const u32* r = regs[4]; u32 f = r[0x300 >> 2], c = f & 0xFFFF, bpp = c == 1 ? 1 : c == 4 ? 2 : c == 10 || c == 11 ? 4 : 0; if (!bpp) kz_fatal(nullptr, "gpu: swizzled transfer surface format %08X", f);
        return { dma_ea(r[0x184 >> 2], r[0x304 >> 2], "swizzled transfer surface"), 0, bpp, true, f >> 16 & 255, f >> 24 };
    }
    kz_fatal(nullptr, "gpu: transfer to unknown surface context %08X", context);
}
static u32 swizzle_index(u32 x, u32 y, u32 lw, u32 lh) { u32 r = 0, at = 0; for (u32 b = 0; b < std::max(lw, lh); b++) { if (b < lw) r |= (x >> b & 1) << at++; if (b < lh) r |= (y >> b & 1) << at++; } return r; }
static u32 target_at(const Target& t, u32 x, u32 y) { return t.ea + (t.swizzled ? swizzle_index(x, y, t.lw, t.lh) * t.bpp : y * t.pitch + x * t.bpp); }

static u32 color_at; static void image_data(u32 v) { // NV308A: one word of pixels
    const u32* r = regs[5]; u32 fmt = r[0x300 >> 2], op = r[0x2FC >> 2]; if (op != 3) kz_fatal(nullptr, "gpu: inline transfer operation %u", op); Target t = target(r[0x19C >> 2]);
    u32 x0 = r[0x304 >> 2] & 0xFFFF, y0 = r[0x304 >> 2] >> 16, w = r[0x308 >> 2] & 0xFFFF, h = r[0x308 >> 2] >> 16, in_w = r[0x30C >> 2] & 0xFFFF; if (!in_w) kz_fatal(nullptr, "gpu: inline transfer without a size");
    if (t.bpp == 4 && (fmt == 4 || fmt == 5 || fmt == 3)) { // 32-bit pixels
        u32 x = color_at % in_w, y = color_at / in_w; color_at++; if (x >= w || y >= h) return;
        u32 ea = target_at(t, x0 + x, y0 + y); aside_write(ea, 4, "inline transfer"); guest_write(ea, 4); st32(guest(ea), v); return;
    }
    if (t.bpp == 2 && fmt == 1) { // two 16-bit pixels, the first in the upper half; rows start on a new word
        u32 per = (in_w + 1) / 2, y = color_at / per; for (u32 k = 0; k < 2; k++) { u32 x = color_at % per * 2 + k; if (x < w && y < h) { u32 ea = target_at(t, x0 + x, y0 + y); aside_write(ea, 2, "inline transfer"); guest_write(ea, 2); st16(guest(ea), (u16)(k ? v : v >> 16)); } } color_at++; return;
    }
    kz_fatal(nullptr, "gpu: inline transfer of format %u to %u-byte pixels", fmt, t.bpp);
}

static void scaled_image() { // NV3089
    const u32* r = regs[6]; auto R = [&](u32 m) { return r[m >> 2]; }; Target t = target(R(0x198)); u32 fmt = R(0x300), op = R(0x304); if (op != 3) kz_fatal(nullptr, "gpu: scaled transfer operation %u", op);
    u32 bpp = fmt == 3 || fmt == 4 ? 4 : fmt == 7 ? 2 : fmt == 8 ? 1 : 0; if (bpp != t.bpp || !bpp) kz_fatal(nullptr, "gpu: scaled transfer from format %u to %u-byte pixels", fmt, t.bpp);
    u32 cx = R(0x308) & 0xFFFF, cy = R(0x308) >> 16, cw = R(0x30C) & 0xFFFF, ch = R(0x30C) >> 16, ox = R(0x310) & 0xFFFF, oy = R(0x310) >> 16, ow = R(0x314) & 0xFFFF, oh = R(0x314) >> 16, iw = R(0x400) & 0xFFFF, ih = R(0x400) >> 16, f = R(0x404), pitch = f & 0xFFFF, origin = f >> 16 & 255, interp = f >> 24;
    s64 dx = (s32)R(0x318), dy = (s32)R(0x31C), u0 = (s64)(R(0x40C) & 0xFFFF) << 16, v0 = (s64)(R(0x40C) >> 16) << 16; // steps are 12.20; the start point is 12.4 and is widened to the same scale
    if (dx <= 0 || dy <= 0) kz_fatal(nullptr, "gpu: scaled transfer steps %08X %08X", R(0x318), R(0x31C)); if (origin != 1 && origin != 2) kz_fatal(nullptr, "gpu: scaled transfer format %08X", f); if (interp > 1) kz_fatal(nullptr, "gpu: scaled transfer filter %u", interp);
    u32 x0 = std::max(cx, ox), y0 = std::max(cy, oy), x1 = std::min(cx + cw, ox + ow), y1 = std::min(cy + ch, oy + oh); if (x0 >= x1 || y0 >= y1 || !iw || !ih) return;
    u32 src = dma_ea(R(0x184), R(0x408), "scaled transfer source"), sn = pitch * (ih - 1) + iw * bpp; s64 half = origin == 1 ? 1 << 19 : 0; // origin 1: samples at pixel centres
    if (t.swizzled) aside_write(t.ea, bpp << (t.lw + t.lh), "scaled transfer"); else aside_write(target_at(t, x0, y0), (y1 - y0 - 1) * t.pitch + (x1 - x0) * bpp, "scaled transfer");
    if (!t.swizzled) { // between surfaces, when the rectangle starts and ends on whole source pixels
        Surface* a = surface_find(src, sn), * b = surface_find(t.ea, 1); s64 us = u0 + (x0 - ox) * dx, vs = v0 + (y0 - oy) * dy, uw = (x1 - x0) * dx, vh = (y1 - y0) * dy; const s64 one = 1 << 20;
        if (a && b && a->owned && a->pitch == pitch && b->pitch == t.pitch && !(us % one) && !(vs % one) && !(uw % one) && !(vh % one) && surface_copy(a, (u32)(us / one), (u32)(vs / one), (u32)(uw / one), (u32)(vh / one), b, x0, y0, x1 - x0, y1 - y0, interp == 1 && (dx != one || dy != one))) { stat_gpu_copies++; return; }
    }
    if (static const bool xl = getenv("KZ_XFER_LOG") != nullptr; xl) { // tests: what the game transfers, the first ones in full and then sums per 600 flips
        static u32 n; static u64 from = gcm_flips(), calls, pixels; if (n++ < 60) kz_log("gpu: scaled transfer %08X %ux%u pitch %u -> %08X %s%u,%u..%u,%u, %u bytes a pixel, steps %.3f %.3f, start %.2f %.2f, filter %u, origin %u (%s)", src, iw, ih, pitch, t.ea, t.swizzled ? "swizzled " : "", x0, y0, x1, y1, bpp, dx / 1048576.0, dy / 1048576.0, u0 / 1048576.0, v0 / 1048576.0, interp, origin, where_now());
        calls++; pixels += (u64)(x1 - x0) * (y1 - y0); if (gcm_flips() >= from + 600) { kz_log("gpu: %llu scaled transfers on the CPU in 600 flips, %llu pixels", (unsigned long long)calls, (unsigned long long)pixels); calls = pixels = 0; from = gcm_flips(); } }
    const bool scale = dx != 1 << 20 || dy != 1 << 20 || (u0 | v0) & 0xFFFFF;
    // Pixel for pixel into a linear surface, all of it inside the source: rows of bytes. Killzone 3's texture streaming moves megabytes of its pool this way in every frame (1024 pixels a row,
    // so that source and destination are one block each, and they overlap). The result is that of the loop below, which reads everything before it writes anything.
    if (static const bool rows = [] { const char* e = getenv("KZ_XFER_ROWS"); return !e || *e != '0'; }(); rows && !t.swizzled && !scale && (u0 >> 20) + (x1 - ox) <= iw && (v0 >> 20) + (y1 - oy) <= ih) {
        const u32 w = (x1 - x0) * bpp, h = y1 - y0, dst = target_at(t, x0, y0), dn = (h - 1) * t.pitch + w, from = src + (u32)((v0 >> 20) + (y0 - oy)) * pitch + (u32)((u0 >> 20) + (x0 - ox)) * bpp, fn = (h - 1) * pitch + w;
        Moving measured((u64)w * h); guest_read(src, sn); const bool block = pitch == t.pitch && (w == pitch || h == 1); std::vector<TexDesc> moving; if (block) moving = textures_moving(from, fn);
        write_ahead(dst, dn); u8* const to = view(dst, dn); const u8* const at = view(from, fn); stat_cpu_copies++; const bool overlap = from < dst + dn && dst < from + fn;
        if (block) { // one block, read before it is written
            static const bool log = getenv("KZ_MOVE_LOG") != nullptr; const u64 t0 = log ? gcm_time_ns() : 0;
            memmove(to, at, fn); const u64 t1 = log ? gcm_time_ns() : 0;
            textures_moved(moving, from, dst, fn); if (log) kz_log("move %08X -> %08X (%d), %u bytes: %.1f us, before %.1f, after %.1f, %zu textures", from, dst, (int)(dst - from), fn, (t1 - t0) / 1e3, (t0 - measured.t) / 1e3, (gcm_time_ns() - t1) / 1e3, moving.size()); }
        else if (!overlap) for (u32 y = 0; y < h; y++) memcpy(to + (size_t)y * t.pitch, at + (size_t)y * pitch, w);
        else { std::vector<u8> in(at, at + fn); for (u32 y = 0; y < h; y++) memcpy(to + (size_t)y * t.pitch, &in[(size_t)y * pitch], w); }
        return;
    }
    guest_read(src, sn); std::vector<u8> in(guest(src), guest(src) + sn); stat_cpu_copies++; // a copy, because source and destination may overlap
    if (t.swizzled) guest_write(t.ea, bpp << (t.lw + t.lh)); else guest_write(target_at(t, x0, y0), (y1 - y0 - 1) * t.pitch + (x1 - x0) * bpp);
    auto texel = [&](s64 x, s64 y) { x = std::clamp<s64>(x, 0, iw - 1); y = std::clamp<s64>(y, 0, ih - 1); return &in[(size_t)(y * pitch + x * bpp)]; };
    for (u32 y = y0; y < y1; y++) for (u32 x = x0; x < x1; x++) {
        s64 u = u0 + (x - ox) * dx + (scale && origin == 1 ? dx / 2 : 0), v = v0 + (y - oy) * dy + (scale && origin == 1 ? dy / 2 : 0); u8* d = guest(target_at(t, x, y));
        if (!scale || !interp || bpp == 2) { memcpy(d, texel(u >> 20, v >> 20), bpp); continue; }
        u -= half; v -= half; const u8* a = texel(u >> 20, v >> 20), * b = texel((u >> 20) + 1, v >> 20), * c = texel(u >> 20, (v >> 20) + 1), * e = texel((u >> 20) + 1, (v >> 20) + 1); u32 fu = u >> 12 & 255, fv = v >> 12 & 255;
        for (u32 k = 0; k < bpp; k++) d[k] = (u8)((a[k] * (256 - fu) * (256 - fv) + b[k] * fu * (256 - fv) + c[k] * (256 - fu) * fv + e[k] * fu * fv + 32768) >> 16);
    }
}

bool transfer_method(u32 m, u32 v, bool run) {
    u32 ch = m >> 13 & 7, o = m & 0x1FFC; if (!ch || ch == 7) return false;
    static const struct { u8 ch; u16 from, to; } known[] = { { 1, 0x000, 0x000 }, { 1, 0x100, 0x110 }, { 1, 0x180, 0x188 }, { 1, 0x30C, 0x328 }, { 3, 0x000, 0x000 }, { 3, 0x180, 0x188 }, { 3, 0x300, 0x30C }, { 4, 0x000, 0x000 }, { 4, 0x180, 0x184 }, { 4, 0x300, 0x304 },
        { 5, 0x000, 0x000 }, { 5, 0x180, 0x19C }, { 5, 0x2FC, 0x30C }, { 5, 0x400, 0x1FFC }, { 6, 0x000, 0x000 }, { 6, 0x180, 0x198 }, { 6, 0x2FC, 0x31C }, { 6, 0x400, 0x40C } };
    bool ok = false; for (auto& k : known) ok |= k.ch == ch && o >= k.from && o <= k.to;
    if (!ok) return false;
    regs[ch][o >> 2] = v; if (!run) return true;
    if (ch == 1 && o == 0x328) copy_memory(); else if (ch == 5 && o == 0x30C) color_at = 0; else if (ch == 5 && o >= 0x400) image_data(v); else if (ch == 6 && o == 0x40C) scaled_image();
    return true;
}
}
