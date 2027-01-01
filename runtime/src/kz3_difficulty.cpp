// The engine's own difficulty that follows the player (issue 71). Its DifficultyManager adds to the chosen difficulty by how fast the finished sections were played: under 1.24 of their ideal times in sum is the hardest the
// chosen difficulty can be (for the second of the four 0.85 in place of 0.50), 1.4 changes nothing. A section's time (the game object +564, 7C9E20) only runs while a player was active in the last ten seconds (7BDC90: player +524), and active
// means that a button or a stick of his controller moved (4DC190: joystick +488). Mouse and keyboard were not a controller there, so until 1 January 2027 the time stood still for who played with them: a section of eight minutes was written
// down as 28 seconds, and the game grew harder from section to section. kz3_input.cpp now says "active" for them too. What is written in the save stays as it is; a time that nobody can have played (under half the ideal one) counts here as
// not known, for which the engine takes the time that changes nothing.
#include "hle.h"
#include "films3d.h"
#include "services.h"
#include <algorithm>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#if KZ_GAME == 3
#define HOOK(a) PPU_FUNC(orig_##a); PPU_FUNC(sub_##a)
constexpr u32 OWNER = 0x15FCF80, GAME = 0x141C030;
static float f32(u32 at) { const u32 v = ld32(P(at)); float f; memcpy(&f, &v, 4); return f; }

// An engine string: its text begins 16 bytes in
static std::string text(u32 at) { if (at < 0x10000) return {}; const char* t = (const char*)P(at + 16); return std::string(t, strnlen(t, 200)); }

// The ideal time of a section in seconds, 0: not known. The manager: +4 its resource {+18 how many levels, +1C levels: {+8 name, +C how many sections, +10 sections of 24 bytes {+4 seconds, +8 number}}}, +8 the campaign's levels
// {+C how many, +10 levels of 84 bytes {+C name, +1C number, +24 which table of times}}. The engine too puts the two together by their names (7BE0E0).
static float ideal(u32 manager, u32 table, u32 section) {
    const u32 res = ld32(P(manager + 4)), list = ld32(P(manager + 8)), owner = ld32(P(OWNER + 1916)), game = ld32(P(GAME)); if (!res || !list || !owner || !game) return 0;
    const u32 now = ld32(P(game + 4684)), levels = (std::min)(ld32(P(list + 12)), 64u), known = (std::min)(ld32(P(res + 24)), 64u); std::string name;
    for (u32 i = 0; i < levels && name.empty(); i++) { const u32 l = ld32(P(list + 16)) + i * 84, slot = ld32(P(l + 36)); if (slot >= 20) continue; if (table == game + 4688 ? now && ld32(P(now + 28)) == ld32(P(l + 28)) : table == owner + 2308 * slot + 3908) name = text(ld32(P(l + 12))); }
    for (u32 i = 0; i < known && !name.empty(); i++) { const u32 l = ld32(P(ld32(P(res + 28)) + i * 4)); const std::string k = text(ld32(P(l + 8))); if (k.empty() || name.find("/" + k + "/") == name.npos) continue; /* "Levels/Single_Player/mission_0/LevelDescription" and "mission_0" */
        const u32 n = (std::min)(ld32(P(l + 12)), 64u), at = ld32(P(l + 16)); for (u32 a = 0; a < n; a++) if (ld32(P(at + a * 24 + 8)) == section) return f32(at + a * 24 + 4); return 0; }
    return 0;
}
static thread_local u32 adding = 0; // the manager whose sum is being made
HOOK(007BE0E0) { adding = (u32)ctx.r[3]; const u32 times = (u32)ctx.r[7], best = (u32)ctx.r[8]; orig_007BE0E0(ctx, base); adding = 0; if (static const bool on = getenv("KZ_DIFFICULTY_LOG") != nullptr; on) kz_log("difficulty: played %.0f s of the ideal %.0f", f32(times), f32(best)); } // (manager, ..): the times of the finished sections and the ideal ones of the same sections, each in sum
HOOK(004FD114) { // (table of times, section, which difficulty, which mode) -> seconds, 0 none
    const u32 table = (u32)ctx.r[3], section = (u32)ctx.r[4]; orig_004FD114(ctx, base); if (!adding) return; const s32 took = (s32)ctx.r[3]; if (took <= 0) return; const float best = ideal(adding, table, section); if (static const bool on = getenv("KZ_DIFFICULTY_LOG") != nullptr; on) kz_log("difficulty: section %u of table %X: %d s, ideal %.0f", section, table, took, best); if (took >= best / 2) return;
    ctx.r[3] = 0; static std::mutex m; std::lock_guard g(m); static std::map<u64, int> said; if (int& s = said[(u64)table << 32 | section]; s != took) { s = took; kz_log("difficulty: section %u was written down with %d s of %.0f, not a time anybody played: taken as not known", section, took, best); }
}
#endif
