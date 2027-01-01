// What Killzone 3 asks of the console online and Killzone 2 did not; only with online play on (net.cpp), otherwise none of this is there. Its web requests are in kz3_http.cpp.
#include "services.h"
#include "net.h"
#include <chrono>
#include <map>
#include <mutex>
#include <vector>
struct OnlineReg { OnlineReg(const char* n, ImportFn f) { net_import(n, f); } };
#define ONLINE(name) static void o_##name(PPUContext& ctx, u8* base); static OnlineReg oreg_##name(#name, o_##name); static void o_##name(PPUContext& ctx, [[maybe_unused]] u8* base)
static void once(const char* f, u32 e) { static std::mutex m; static std::map<std::string, u32> seen; std::lock_guard g(m); if (seen.emplace(f, e).second) kz_log("online: %s -> %08X", f, e); }
#define ANSWER(name, code) ONLINE(name) { once(#name, code); RET(code); }

// What the game is told later, on its own thread (net_callbacks): as the console does
struct Later { u32 fn; u64 a, b, c, d; }; static std::mutex later_lock; static std::vector<Later> later;
static void tell(u32 fn, u64 a, u64 b = 0, u64 c = 0, u64 d = 0) { std::lock_guard g(later_lock); if (fn) later.push_back({ fn, a, b, c, d }); }
void kz3_callbacks(PPUContext& ctx) { std::vector<Later> l; { std::lock_guard g(later_lock); l.swap(later); } for (auto& x : l) { GuestFrame f(ctx, 16); guest_fn(ctx, x.fn, x.a, x.b, x.c, x.d); } }

// ---- system: modules with arguments, boxes with a message, the licence of the online service
ONLINE(cellSysmoduleLoadModuleEx) { import_lookup("cellSysmoduleLoadModule")(ctx, base); } // (module, count, arguments*): the voice library, with the memory it may use
ONLINE(cellSysmoduleUnloadModuleEx) { import_lookup("cellSysmoduleUnloadModule")(ctx, base); }
ONLINE(cellMsgDialogOpen2) { // (kind, text*, callback, argument, ..): said in the log and answered with OK or YES. Kind & 0x70: 0 no button, 0x10 yes and no, 0x20 OK
    kz_log("online: the console's message box: %.300s", A32(1) ? (const char*)P(A(1)) : ""); if (A32(0) & 0x70) tell(A32(2), 1, A32(3)); RET(OK); }
ANSWER(cellOskDialogExtRegisterConfirmWordFilterCallback, OK)
ONLINE(sceNpEulaCheckEulaStatus) { kz_log("online: the licence of the closed service counts as accepted"); tell(A32(3), 2, 0, 1, A32(4)); RET(OK); } // (communication ID*, .., .., callback, argument): already accepted, version 1
ONLINE(sceNpEulaShowCurrentEula) { tell(A32(3), 2, 0, 1, A32(4)); RET(OK); }
ANSWER(sceNpEulaAbort, OK)
ANSWER(cellSslInit, OK) ANSWER(cellSslEnd, OK) // the game hands the console's certificates on to its web library, which needs none here (kz3_http.cpp)
ONLINE(cellSslCertificateLoader) { if (A32(3)) st32(P(A(3)), 1); else if (A32(1) && A32(2)) st8(P(A(1)), 0); RET(OK); } // (which, buffer*, size, u32* needed): an empty text
ANSWER(cellSslCertGetNameEntryInfo, 0x80740021) ANSWER(cellSslCertGetNameEntryCount, 0x80740021) ANSWER(cellSslCertGetIssuerName, 0x80740021)

// ---- dates (cellRtc). A tick is microseconds since the year 1; {u16 year, month, day, hour, minute, second, u32 microsecond}
ONLINE(cellRtcSetTick) { // (date*, tick*)
    const u32 o = A32(0); if (!o || !A32(1)) RET(0x80010624); const u64 t = ld64(P(A(1))), day = 86400000000ull, in = t % day; const std::chrono::year_month_day d{ std::chrono::sys_days{ std::chrono::days{ (int)(t / day) - 719162 } } };
    st16(P(o), (u16)(int)d.year()); st16(P(o + 2), (u16)(unsigned)d.month()); st16(P(o + 4), (u16)(unsigned)d.day()); st16(P(o + 6), (u16)(in / 3600000000ull)); st16(P(o + 8), (u16)(in / 60000000 % 60)); st16(P(o + 10), (u16)(in / 1000000 % 60)); st32(P(o + 12), (u32)(in % 1000000)); RET(OK); }
ONLINE(cellRtcGetTime_t) { // (date*, s64 seconds since 1970*)
    const u32 i = A32(0); if (!i || !A32(1)) RET(0x80010624); const auto d = std::chrono::sys_days{ std::chrono::year{ ld16(P(i)) } / (unsigned)ld16(P(i + 2)) / (unsigned)ld16(P(i + 4)) };
    st64(P(A(1)), (u64)((s64)d.time_since_epoch().count() * 86400 + ld16(P(i + 6)) * 3600 + ld16(P(i + 8)) * 60 + ld16(P(i + 10)))); RET(OK); }

// ---- the shop: closed
#define SHUT(name) ANSWER(sceNpCommerce2##name, 0x8002AA0C)
ANSWER(sceNpCommerce2Init, OK) ANSWER(sceNpCommerce2Term, OK)
SHUT(CreateCtx) SHUT(DestroyCtx) SHUT(DestroyReq) SHUT(CreateSessionStart) SHUT(CreateSessionFinish) SHUT(DoCheckoutStartAsync) SHUT(DoCheckoutFinishAsync) SHUT(DoDlListStartAsync) SHUT(DoDlListFinishAsync) SHUT(GetCategoryContentsCreateReq) SHUT(GetCategoryContentsStart)
SHUT(GetCategoryContentsGetResult) SHUT(InitGetCategoryContentsResult) SHUT(GetProductInfoCreateReq) SHUT(GetProductInfoStart) SHUT(GetProductInfoGetResult) SHUT(InitGetProductInfoResult) SHUT(GetContentInfo) SHUT(GetGameProductInfo) SHUT(GetGameProductInfoFromContentInfo)
SHUT(GetGameSkuInfoFromGameProductInfo) SHUT(GetBGDLAvailability) SHUT(SetBGDLAvailability)

// ---- network and PSN
ONLINE(cellNetCtlGetNatInfo) { const u32 o = A32(0); if (!o) RET(0x80130107); st32(P(o + 4), 1); st32(P(o + 8), 2); st32(P(o + 12), 2); st32(P(o + 16), 0); once("cellNetCtlGetNatInfo", 0); RET(OK); } // {size, no UPnP, STUN went well, type 2, the address outside}: a match goes over its server
ANSWER(cellNetCtlNetStartDialogAbortAsync, OK)
ONLINE(sceNpManagerGetStatus) { if (!A32(0)) RET(0x8002AA03); st32(P(A(0)), 3); RET(OK); } // signed in
ONLINE(sceNpManagerGetNetworkTime) { // microseconds since the year 1, UTC
    if (!A32(0)) RET(0x8002AA03); st64(P(A(0)), 62135596800000000ull + (u64)std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::system_clock::now().time_since_epoch()).count()); RET(OK); }
ANSWER(sceNpManagerGetEntitlementById, 0x8002AA06)    // (ticket*, size, name*, {}*): nothing was bought
ANSWER(sceNpDrmVerifyUpgradeLicense, 0x80029521) ANSWER(sceNpDrmExecuteGamePurchase, 0x80029513) // no licence, nothing for sale

// ---- the console's voice chat (cellVoice). It is there and silent: nobody speaks, nobody is heard. {eventMask, version, kind}; a port: {u32 kind, u16 threshold, u16 mute, f32 volume, ..}
static std::mutex voice_lock; static bool voice_on, voice_runs; static std::map<u32, u32> ports; static u32 made;
enum : u32 { V_NOT_INIT = 0x80310801, V_INIT = 0x80310802, V_ARGUMENT = 0x80310805, V_TOPOLOGY = 0x80310807, V_STOPPED = 0x8031080B };
ONLINE(cellVoiceInit) { std::lock_guard g(voice_lock); if (voice_on) RET(V_INIT); if (!A32(0)) RET(V_ARGUMENT); voice_on = true; kz_log("online: the game's voice chat starts, silent"); RET(OK); }
ONLINE(cellVoiceEnd) { std::lock_guard g(voice_lock); if (!voice_on) RET(V_NOT_INIT); voice_on = voice_runs = false; ports.clear(); RET(OK); }
ONLINE(cellVoiceStart) { std::lock_guard g(voice_lock); if (!voice_on) RET(V_NOT_INIT); voice_runs = true; RET(OK); }
ONLINE(cellVoiceStop) { std::lock_guard g(voice_lock); if (!voice_on) RET(V_NOT_INIT); voice_runs = false; RET(OK); }
ONLINE(cellVoiceCreatePort) { std::lock_guard g(voice_lock); if (!voice_on) RET(V_NOT_INIT); if (!A32(0) || !A32(1) || ld32(P(A(1))) > 5) RET(V_ARGUMENT); const u32 id = 0x100 | (made++ % 0xA0 + 1); ports[id] = ld32(P(A(1))); st32(P(A(0)), id); RET(OK); }
ONLINE(cellVoiceDeletePort) { std::lock_guard g(voice_lock); if (!voice_on) RET(V_NOT_INIT); RET(ports.erase(A32(0) & 0xFFFF) ? OK : V_TOPOLOGY); }
ONLINE(cellVoiceGetPortInfo) { // {u32 kind, u32 state, u16 ends, u32* ends, u32 bytes waiting, u32 size of a frame}
    std::lock_guard g(voice_lock); if (!voice_on) RET(V_NOT_INIT); auto i = ports.find(A32(0) & 0xFFFF); if (i == ports.end()) RET(V_TOPOLOGY); if (!voice_runs) RET(V_STOPPED); const u32 o = A32(1); if (!o) RET(V_ARGUMENT);
    st32(P(o), i->second); st32(P(o + 4), 3); st16(P(o + 8), 0); st32(P(o + 12), 0); st32(P(o + 16), 0); st32(P(o + 20), 0); RET(OK); } // runs, and has nothing
ONLINE(cellVoiceReadFromOPort) { std::lock_guard g(voice_lock); if (!voice_on) RET(V_NOT_INIT); auto i = ports.find(A32(0) & 0xFFFF); if (i == ports.end() || i->second < 3) RET(V_TOPOLOGY); if (A32(2)) st32(P(A(2)), 0); RET(OK); }
ONLINE(cellVoiceSetVolume) { std::lock_guard g(voice_lock); if (!voice_on) RET(V_NOT_INIT); RET(ports.count(A32(0) & 0xFFFF) ? OK : V_TOPOLOGY); }
ONLINE(cellVoiceConnectIPortToOPort) { std::lock_guard g(voice_lock); if (!voice_on) RET(V_NOT_INIT); RET(ports.count(A32(0) & 0xFFFF) && ports.count(A32(1) & 0xFFFF) ? OK : V_TOPOLOGY); }
ONLINE(cellVoiceWriteToIPortEx) { std::lock_guard g(voice_lock); if (!voice_on) RET(V_NOT_INIT); RET(ports.count(A32(0) & 0xFFFF) ? OK : V_TOPOLOGY); } // (port, data*, u32* size, frames lost): taken and not heard
