// ASPECT RATIO: pictures wider or taller than 16:9 (docs/PC_SETTINGS.md). As in K2XPC the engine always draws a picture of 1280x720 and the renderer makes it as wide and as high as the player wants.
#include "hle.h"
#include "port_settings.h"
#include "services.h"
#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>
#include <set>
#include <string>
#define HOOK(a) PPU_FUNC(orig_##a); PPU_FUNC(sub_##a); PPU_FUNC(sub_##a)
static float ldf(u32 a) { const u32 v = ld32(g_mem + a); float f; memcpy(&f, &v, 4); return f; }
static void stf(u32 a, float f) { u32 v; memcpy(&v, &f, 4); st32(g_mem + a, v); }
static bool logs() { static const bool b = getenv("KZ_ASPECT_LOG") != nullptr; return b; }
static std::string trace(PPUContext& ctx) { std::string s; char t[16]; snprintf(t, 16, "%X", (u32)ctx.lr); s = t; u32 sp = (u32)ctx.r[1]; for (int i = 0; i < 6 && sp; i++) { sp = ld32(g_mem + sp + 4); if (!sp || sp & 3 || !guest_mapped(sp)) break; snprintf(t, 16, " %X", ld32(g_mem + sp + 20)); s += t; } return s; }
static void once(const std::string& what) { static std::mutex m; static std::set<std::string> told; std::lock_guard g(m); if (told.size() < 400 && told.insert(what).second) kz_log("shape: %s", what.c_str()); }
// sub_00805EC8 says what shape the picture has. The camera (sub_00397C38) asks twice: first to make the angle from top to bottom of the one from side to side, by dividing by the shape, then to keep the
// shape itself. The view of the weapon and the arms (sub_00811240, called twice by sub_00812310) only wants the first; its shape it takes from the player's view. So a wide picture goes on dividing by
// 16:9, which leaves top to bottom as it is and shows more at the sides, and a picture taller than 16:9 divides by its own shape: more above and below. At 16:9 nothing is changed.
static constexpr float NORMAL = 16 / 9.f; static bool normal(float s) { return std::fabs(s - NORMAL) < .001f; }
HOOK(00805EC8) {
    const u32 lr = (u32)ctx.lr; orig_00805EC8(ctx, base); const float s = picture_shape();
    if (!normal(s) && !(s > NORMAL && (lr == 0x397CB0 || lr == 0x8129EC || lr == 0x812BDC))) ctx.f[1].d = (float)ctx.f[1].d * s / NORMAL; // a part of the engine's own answer: two players' halves have another shape than the whole
    if (logs()) once("asked by " + trace(ctx) + ", said " + std::to_string(ctx.f[1].d));
}
// How far away scenery changes to a simpler version, or ends: the camera's scale (+178, made by sub_00806398), by which distances are multiplied before they are compared. It is the camera's angle from
// top to bottom against that of a normal picture, for which it divides by the shape. A wide picture keeps its angle (above), so the scale came out larger by as much as the picture is wider: at 32:9 low
// walls and stairs went at half the distance. In a taller picture both angles grow.
// LEVEL OF DETAIL makes the same scale larger or smaller, but only where a view of the scene is made of the camera (812D68, which puts it at the view's +7F0; what the lights draw into their shadow maps
// goes by it too). The two others who ask (4E37D8, 4E3B30) tell the level's streaming where the cameras are; they keep the console's number.
// LEVEL OF DETAIL. A view has two numbers: +7F0 times the distance chooses the model, and an object is no longer drawn when that passes its last distance times +7F4. Below 100 % both grow, so that models
// get coarser but nothing goes away (with +7F0 alone, walls that give cover vanished); above 100 % only +7F0 shrinks, so that objects are also seen from farther
HOOK(00812D68) { const u32 view = (u32)ctx.r[7]; orig_00812D68(ctx, base); if (const int percent = lod_percent(); percent < 100) stf32(base + view + 2036, ldf32(base + view + 2036) * (100.f / percent)); }
HOOK(00805EE8) { const u32 lr = (u32)ctx.lr; orig_00805EE8(ctx, base); const float s = picture_shape(); if (s > NORMAL && !normal(s)) ctx.f[1].d = (float)ctx.f[1].d * NORMAL / s; if (lr == 0x812FE4) if (const int percent = lod_percent(); percent != 100) ctx.f[1].d = (float)ctx.f[1].d * (100.f / percent); if (logs()) once("detail scale " + std::to_string(ctx.f[1].d) + " for " + trace(ctx)); }
HOOK(00037A44) {
    if (logs()) { const u32 f = (u32)ctx.r[4]; char t[200]; const float w = ldf(f + 16) - ldf(f + 12), h = ldf(f + 20) - ldf(f + 24); snprintf(t, 200, ": type %X, near %.3g far %.4g, l r t b %.3f %.3f %.3f %.3f, shape %.3f", ld32(g_mem + f), ldf(f + 4), ldf(f + 8), ldf(f + 12), ldf(f + 16), ldf(f + 20), ldf(f + 24), h ? w / h : 0); 
        static std::mutex m; static std::set<u64> seen; std::lock_guard g(m); if (seen.insert((u64)(u32)ctx.lr << 32 | (u32)(int)((h ? w / h : 0) * 100)).second && seen.size() < 200) kz_log("view: from %s%s", trace(ctx).c_str(), t); }
    orig_00037A44(ctx, base);
}
// What the HUD pins to a place in the world (the marks of objectives, comrades and rockets) and the spread of the crosshair it works out with the player's view, and puts them on its page of 1280x720.
// That page is 16:9 in the middle of the picture (flat_draw in gpu/state.cpp), so the HUD needs a view of that shape: the same without what a wide or tall picture shows more of. All of it asks
// sub_0080BD78 for the player's frustum {type, +4 near, far, left, right, top, bottom, ..} and makes its view of that; nothing else asks it.
HOOK(0080BD78) { // (player, where to) -> 1: there is one
    const u32 f = (u32)ctx.r[4]; orig_0080BD78(ctx, base); const float shape = picture_shape(); if (!(u32)ctx.r[3] || normal(shape)) return;
    const float part = shape > NORMAL ? NORMAL / shape : shape / NORMAL; for (u32 at : { shape > NORMAL ? 12u : 20u, shape > NORMAL ? 16u : 24u }) stf(f + at, ldf(f + at) * part);
}
HOOK(00329F88) {
    if (logs()) { const u32 f = (u32)ctx.r[4]; const float h = ldf(f + 20) - ldf(f + 24); char t[120]; snprintf(t, 120, "matrices for %X: type %X, shape %.3f", (u32)ctx.lr, ld32(g_mem + f), h ? (ldf(f + 16) - ldf(f + 12)) / h : 0); once(t); }
    orig_00329F88(ctx, base);
}
// CO-OP fills the picture (issue 67). The engine's screen layouts are data: records of 72 bytes {name, two sizes for the HUD, +C the players' rectangles {how many, where, room}, +18 the black bars between them}, each rectangle left, top, right,
// bottom on a page of 1280x720. "VerticalSplit" gives both players 640x560, the first at the top left and the second at the bottom right, and black fills the rest. Here each has his half from top to bottom. The camera's angle from side
// to side stays and more is seen above and below (in a wide picture as in kz3_aspect.cpp); everything else the engine makes of the rectangles itself.
namespace rsx { extern std::atomic<bool> halves_now; } // gpu/state.cpp puts each player's HUD into the middle of their half
HOOK(00811938) { // (renderer, which layout): it is put to use. +216C {.., +C how many layouts, +10 layouts}
    const u32 r = (u32)ctx.r[3], all = ld32(P(r + 8556)); const s32 which = (s32)ctx.r[4]; bool mine = false;
    if (all && which >= 0 && which < (s32)ld32(P(all + 12))) {
        const u32 l = ld32(P(all + 16)) + (u32)which * 72, name = ld32(P(l)); mine = name && !strcmp((const char*)P(name + 16), "VerticalSplit") && ld32(P(l + 12)) == 2;
        static const bool old = getenv("KZ_SPLIT_OLD") != nullptr; if (mine && !old) {
            const auto set = [](u32 at, u32 x0, u32 y0, u32 x1, u32 y1) { st32(P(at), x0); st32(P(at + 4), y0); st32(P(at + 8), x1); st32(P(at + 12), y1); };
            const u32 v = ld32(P(l + 16)), bars = ld32(P(l + 24)), b = ld32(P(l + 28)); set(v, 0, 0, 640, 720); set(v + 16, 640, 0, 1280, 720); for (u32 i = 0; i < bars && i < 8; i++) set(b + i * 16, 639, 0, 641, 720); // one thin line
        }
    }
    if (rsx::halves_now.exchange(mine) != mine) kz_log("picture: %s", mine ? "two players side by side" : "one for all"); orig_00811938(ctx, base);
}
