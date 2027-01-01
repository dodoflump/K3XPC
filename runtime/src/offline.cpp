// Everything that needed Sony's or the game's servers, and devices this port does not offer: network, PSN, browser, microphone, voice chat,
// keyboard and mouse. The services were shut down, so the console state reproduced here is "network cable unplugged, not signed in, nothing
// connected". Local set-up calls succeed as they do on an offline console; anything that would need the outside world returns the
// documented error for that state. No function in this file opens a socket or contacts anything.
#include "services.h"
#include "sysutil.h"
#include <atomic>
#include <map>
#include <mutex>
#include <set>

static void once(const char* f, u32 e) { static std::mutex m; static std::set<std::string> seen; std::lock_guard g(m); if (seen.insert(f).second) kz_log("offline: %s -> %08X", f, e); }
#define ANSWER(name, code) HLE(name) { once(#name, code); RET(code); }

// ---- cellNetCtl: the state is 0, disconnected
static std::mutex lock; static std::map<u32, std::pair<u32, u32>> handlers; static bool ctl_on;
HLE(cellNetCtlInit) { std::lock_guard g(lock); if (ctl_on) RET(0x80130102); ctl_on = true; RET(OK); }
HLE(cellNetCtlTerm) { std::lock_guard g(lock); if (!ctl_on) RET(0x80130101); ctl_on = false; handlers.clear(); RET(OK); }
HLE(cellNetCtlGetState) { { std::lock_guard g(lock); if (!ctl_on) RET(0x80130101); } if (!A32(0)) RET(0x80130107); st32(P(A(0)), 0); RET(OK); }
HLE(cellNetCtlGetInfo) { // (code, info*): the link state is known, everything else needs a connection
    { std::lock_guard g(lock); if (!ctl_on) RET(0x80130101); } if (A32(0) == 4) { st32(P(A(1)), 0); RET(OK); } once("cellNetCtlGetInfo", 0x80130108); RET(0x80130108);
}
HLE(cellNetCtlAddHandler) { std::lock_guard g(lock); if (!ctl_on) RET(0x80130101); for (u32 i = 0; i < 4; i++) if (!handlers.count(i)) { handlers[i] = { A32(0), A32(1) }; if (A32(2)) st32(P(A(2)), i); RET(OK); } RET(0x80130103); } // called on changes of state, of which there are none
HLE(cellNetCtlDelHandler) { std::lock_guard g(lock); RET(handlers.erase(A32(0)) ? OK : 0x80130104); }
// The sign-in dialog. With no network the console tells the player so and closes: loaded, finished, and after the unload the result "cancelled".
static std::atomic<int> dialog{ 0 };
HLE(cellNetCtlNetStartDialogLoadAsync) { if (dialog.exchange(1)) RET(0x80130193); kz_log("offline: the game asked to go online"); sysutil_event(0x0801, 0); sysutil_event(0x0802, 0); RET(OK); }
HLE(cellNetCtlNetStartDialogUnloadAsync) { if (!dialog.exchange(0)) RET(0x80130192); u32 o = A32(0); if (o) st32(P(o + 4), 0x80130190); sysutil_event(0x0803, 0); RET(OK); } // {u32 size, s32 result}

// ---- Killzone 3's own network manager: {vtable F22CB8, +4 state (0 nothing, 1 busy, 2 connected, 4 failed), +8 error, +12 how often started, +20 the
// sign-in dialog}. MULTIPLAYER and DOWNLOADABLE CONTENT stood at "Connecting.." for ever (22 December 2026). At start-up the game starts the manager without the
// dialog (4D3690); with no network the state stays 0, and the game stops the manager again only if the state is 4. The menu's login (14EFEC) then
// sees state 0 and starts it with the dialog, but start only counts when the manager was started before: no dialog, no error, and the login
// waits for one of the two. Here a manager that was started quietly and found no network is stopped first, as the game does for state 4, so
// that the login's start is a real one: the dialog comes, reports that there is no connection, and the menu gets the game's own error.
#define HOOK(a) PPU_FUNC(orig_##a); PPU_FUNC(sub_##a)
HOOK(0008628C) { orig_0008628C(ctx, base); } // stop (manager)
HOOK(00085ECC) { // start (manager, 1 = without the dialog)
    const u32 m = (u32)ctx.r[3];
    if (!(u8)ctx.r[4] && ld32(P(m + 12)) && !ld32(P(m + 4)) && !ld32(P(m + 20))) {
        const u64 quiet = ctx.r[4]; kz_log("offline: the network manager was started %u time(s) and found no network; stopped, so that the login can start it", ld32(P(m + 12)));
        st32(P(m + 12), 1); orig_0008628C(ctx, base); ctx.r[3] = m; ctx.r[4] = quiet;
    }
    orig_00085ECC(ctx, base);
}

// What a network error leads to: 0 the page "network error" (CONNECT/NETWORKERROR.GUM), 1 nothing, 2 back to the main menu without a word. The sign-in dialog's
// "cancelled" is a 2, because the console's own window has told the player what is wrong. This port has no such window, so the game's page
// says it; the game has a text for this very code (menu_neterror_-2146238064), in all its languages.
HOOK(001527D0) { const u32 code = (u32)ctx.r[4]; orig_001527D0(ctx, base); kz_log("the game's network error %d (%08X), leads to %d", (s32)code, code, (s32)ctx.r[3]); if (code == 0x80130190 && (u32)ctx.r[3] == 2) { ctx.r[3] = 0; once("network error 80130190 is shown by the game's page", 0); } }

// Close (network session: +20 what for, 5 nothing; +56 closing; +64 step, 0 closed; +68 state, 4 failed). After a failed login the game closes the session
// (4D5AA8) and, as its state can stay 4 for one more frame, sometimes once more. By then it is closed, step 0, in which nobody
// takes "closing" back (150928): the next login waited for that for ever. Closing what is closed does nothing.
HOOK(0014F1C4) { const u32 s = (u32)ctx.r[3]; if (!ld32(P(s + 64)) && ld32(P(s + 20)) == 5) { once("the closed network session is not closed again", 0); return; } orig_0014F1C4(ctx, base); }

// ---- sockets. They can be created and configured, but no packet leaves or arrives.
enum : u32 { N_BADF = 9, N_INVAL = 22, N_AGAIN = 35, N_NETDOWN = 50, N_NETUNREACH = 51, N_NOTCONN = 57 };
struct Sock { int type; u16 port = 0; u32 ip = 0; }; static std::map<u32, Sock> socks; static u32 next_sock = 1;
static u32 errno_cell() { static thread_local u32 a; if (!a) a = svc_alloc(4, 4); return a; }
static void fail(PPUContext& ctx, const char* f, u32 e) { st32(P(errno_cell()), e); once(f, e); ctx.r[3] = (u64)-1; }
HLE(_sys_net_errno_loc) { ctx.r[3] = errno_cell(); }
HLE(sys_net_initialize_network_ex) { once("sys_net_initialize_network_ex", 0); RET(OK); }
HLE(sys_net_finalize_network) { std::lock_guard g(lock); socks.clear(); RET(OK); }
HLE(sys_net_free_thread_context) { RET(OK); }
HLE(sys_net_show_ifconfig) { kz_log("offline: no network interface"); RET(OK); }
HLE(sys_net_if_ctl) { fail(ctx, "sys_net_if_ctl", N_NETDOWN); } // (interface, what, value*, size): Killzone 3 reads 0x280 to 0x283 for its report of a failed connection (4D5084), each preset to -1, "not known". There is no interface, so they stay that
HLE(socket) { std::lock_guard g(lock); u32 s = next_sock++; socks[s] = { (int)A32(1) }; RET(s); } // (family, type, protocol)
HLE(socketclose) { std::lock_guard g(lock); if (!socks.erase(A32(0))) return fail(ctx, "socketclose", N_BADF); RET(OK); }
HLE(setsockopt) { std::lock_guard g(lock); if (!socks.count(A32(0))) return fail(ctx, "setsockopt", N_BADF); RET(OK); } // options only shape traffic, and there is none
HLE(bind) { std::lock_guard g(lock); auto i = socks.find(A32(0)); if (i == socks.end()) return fail(ctx, "bind", N_BADF); static u16 eph = 49152; u16 p = ld16(P(A(1) + 2)); i->second.port = p ? p : eph++; i->second.ip = ld32(P(A(1) + 4)); RET(OK); } // {u8 length, u8 family, u16 port, u32 address, ..}
HLE(getsockname) { std::lock_guard g(lock); auto i = socks.find(A32(0)); if (i == socks.end()) return fail(ctx, "getsockname", N_BADF); u32 o = A32(1); memset(P(o), 0, 16); st8(P(o), 16); st8(P(o + 1), 2); st16(P(o + 2), i->second.port); st32(P(o + 4), i->second.ip); if (A32(2)) st32(P(A(2)), 16); RET(OK); }
HLE(listen) { std::lock_guard g(lock); if (!socks.count(A32(0))) return fail(ctx, "listen", N_BADF); RET(OK); }
HLE(accept) { fail(ctx, "accept", N_AGAIN); }
HLE(connect) { fail(ctx, "connect", N_NETUNREACH); }
HLE(send) { fail(ctx, "send", N_NOTCONN); }
HLE(sendto) { fail(ctx, "sendto", N_NETUNREACH); }
HLE(recv) { fail(ctx, "recv", N_NOTCONN); }
HLE(recvfrom) { fail(ctx, "recvfrom", N_AGAIN); }
HLE(socketselect) { // (count, read*, write*, except*, {s64 seconds, s64 microseconds}*): nothing ever becomes ready, so it waits its time and reports none
    u64 us = 10000; if (u32 t = A32(4)) us = std::min<u64>(ld64(P(t)) * 1000000 + ld64(P(t + 8)), 1000000); ctx.r[11] = 141; ctx.r[3] = us; syscall_dispatch(ctx, base, 141);
    for (int i = 1; i < 4; i++) if (A32(i)) memset(P(A(i)), 0, 128); RET(0);
}
HLE(gethostbyname) { once("gethostbyname", 0); ctx.r[3] = 0; }
static bool parse_ip(u32 s, u32& ip) { unsigned v[4]; char end; if (sscanf((char*)P(s), "%u.%u.%u.%u%c", &v[0], &v[1], &v[2], &v[3], &end) != 4) return false; ip = 0; for (unsigned x : v) { if (x > 255) return false; ip = ip << 8 | x; } return true; }
HLE(inet_aton) { u32 ip; if (!parse_ip(A32(0), ip)) RET(0); st32(P(A(1)), ip); RET(1); }
HLE(inet_addr) { u32 ip; ctx.r[3] = parse_ip(A32(0), ip) ? ip : 0xFFFFFFFF; }

// ---- PSN: the library starts, the account is not signed in. 0x8002AA0C is "offline". Friend list, messages, tickets and lookups all need a sign-in.
static bool np_on; static constexpr u32 NP_OFFLINE = 0x8002AA0C;
HLE(sceNpInit) { if (np_on) RET(0x8002AA02); np_on = true; RET(OK); }
HLE(sceNpTerm) { if (!np_on) RET(0x8002AA01); np_on = false; RET(OK); }
// sceNpDrmIsAvailable(licensee key[16], path): may this content file be used. 1.29 asks it for its added data and DLC archives before
// mounting them. Nothing is decrypted and no licence is made up: a file that is not there is not available, an encrypted one
// (NPD: an EDAT or SDAT, which needs the console's licence) is not available either, and a plain file of the player's own copy is.
HLE(sceNpDrmIsAvailable) {
    std::filesystem::path h; std::vector<u8> head;
    if (!A32(1) || !fs_guest_file(A32(1), h)) RET(0x80010006);       // not a path the game can have
    FILE* f = _wfopen(h.c_str(), L"rb"); if (!f) { kz_log("np drm: %s is not there", (const char*)P(A(1))); RET(0x80010006); }
    char m[4] = {}; const size_t n = fread(m, 1, 4, f); fclose(f);
    if (n == 4 && !memcmp(m, "NPD\0", 4)) { kz_log("np drm: %s is encrypted content: not available", (const char*)P(A(1))); RET(0x80010006); }
    kz_log("np drm: %s is a plain file of the player's copy: available", (const char*)P(A(1))); RET(OK);
}
ANSWER(sceNpManagerRegisterCallback, OK)                    // would be told about sign-in and sign-out
ANSWER(sceNpManagerUnregisterCallback, OK)
ANSWER(sceNpBasicRegisterContextSensitiveHandler, OK)
ANSWER(sceNpBasicUnregisterHandler, OK)
ANSWER(sceNpLookupInit, OK)
ANSWER(sceNpLookupTerm, OK)
#define NP(name) ANSWER(name, NP_OFFLINE)
NP(sceNpManagerGetNpId) NP(sceNpManagerGetOnlineName) NP(sceNpManagerGetAvatarUrl) NP(sceNpManagerGetAccountRegion) NP(sceNpManagerGetContentRatingFlag) NP(sceNpManagerGetChatRestrictionFlag)
NP(sceNpManagerRequestTicket2) NP(sceNpManagerGetTicket)
NP(sceNpBasicSetPresence) NP(sceNpBasicGetFriendListEntryCount) NP(sceNpBasicGetFriendListEntry) NP(sceNpBasicGetFriendPresenceByIndex) NP(sceNpBasicGetBlockListEntryCount) NP(sceNpBasicGetBlockListEntry)
NP(sceNpBasicAddFriend) NP(sceNpBasicAddBlockListEntry) NP(sceNpBasicAddPlayersHistory) NP(sceNpBasicAddPlayersHistoryAsync) NP(sceNpBasicSendMessageGui) NP(sceNpBasicRecvMessageAttachmentLoad) NP(sceNpFriendlist)
NP(sceNpLookupCreateTitleCtx) NP(sceNpLookupDestroyTitleCtx) NP(sceNpLookupCreateTransactionCtx) NP(sceNpLookupDestroyTransactionCtx) NP(sceNpLookupSetTimeout) NP(sceNpLookupAbortTransaction) NP(sceNpLookupNpIdAsync) NP(sceNpLookupPollAsync)
ANSWER(sceNpBasicGetEvent, 0x8002A66E)                      // no event waiting. The number is from memory, not from the game; the caller (0x4C3E20) only runs while signed in

// ---- web browser (used for the manual and the online services): creating one fails, after which the caller (0xADBA40) cleans up
HLE(cellWebBrowserConfig2) { memset(P(A(0)), 0, 64); RET(OK); } // the configuration is only ever read by cellWebBrowserCreate2; 64 bytes: the caller keeps its own data from +0x44 on
ANSWER(cellWebBrowserConfigSetFullScreen2, OK) ANSWER(cellWebBrowserConfigSetFunction2, OK) ANSWER(cellWebBrowserConfigSetTabCount2, OK) ANSWER(cellWebBrowserConfigSetHeapSize2, OK) ANSWER(cellWebBrowserConfigSetUnknownMIMETypeHook2, OK)
HLE(cellWebBrowserEstimate2) { st32(P(A(1)), 0x100000); RET(OK); } // the caller sets this much memory aside and gives it back when the creation fails
ANSWER(cellWebBrowserInitialize, 0x8002B901) ANSWER(cellWebBrowserCreate2, 0x8002B901) ANSWER(cellWebBrowserDestroy2, 0x8002B901) ANSWER(cellWebBrowserShutdown, 0x8002B901) // "not available"; the caller only tests for zero

// ---- microphone: none connected
static bool mic_on;
HLE(cellMicInit) { if (mic_on) RET(0x80140101); mic_on = true; RET(OK); }
HLE(cellMicEnd) { if (!mic_on) RET(0x80140103); mic_on = false; RET(OK); }
ANSWER(cellMicSetNotifyEventQueue, OK) ANSWER(cellMicRemoveNotifyEventQueue, OK) // would announce plugging and data
ANSWER(cellMicIsAttached, 0)
ANSWER(cellMicOpen, 0x8014010E) ANSWER(cellMicStart, 0x80140107) ANSWER(cellMicClose, 0x80140107) ANSWER(cellMicRead, 0x80140107) // no such device; not open

// ---- Speex job chain of the voice chat (0x75E6F0). It only runs on recorded or received speech. Attributes are kept by nobody; creating the chain is refused.
ANSWER(_cellSpursJobChainAttributeInitialize, OK) ANSWER(cellSpursJobChainAttributeSetName, OK) ANSWER(cellSpursJobChainAttributeSetHaltOnError, OK)
ANSWER(cellSpursCreateJobChainWithAttribute, 0x80410A09) ANSWER(cellSpursRunJobChain, 0x80410A0F) ANSWER(cellSpursJoinJobChain, 0x80410A0F) ANSWER(cellSpursJobChainGetError, 0x80410A0F) // not permitted; wrong state

// ---- keyboard and mouse: cellKbGetInfo and cellMouseGetInfo (input.cpp) report none, so these answer "no such device"
ANSWER(cellKbRead, 0x80121007) ANSWER(cellKbClearBuf, 0x80121007) ANSWER(cellKbSetCodeType, 0x80121007) ANSWER(cellKbSetReadMode, 0x80121007)
HLE(cellKbGetConfiguration) { memset(P(A(1)), 0, 12); once("cellKbGetConfiguration", 0x80121007); RET(0x80121007); }
HLE(cellKbCnvRawCode) { ctx.r[3] = (A32(3) & 0xFFFF) | 0x8000; } // (layout, modifiers, LEDs, raw code): "no character", the raw code with its marker bit
ANSWER(cellMouseGetData, 0x80121207) ANSWER(cellMouseClearBuf, 0x80121207)
ANSWER(cellKey2CharOpen, 0x80121306) ANSWER(cellKey2CharClose, 0x80121305) ANSWER(cellKey2CharSetMode, 0x80121305) ANSWER(cellKey2CharGetChar, 0x80121305) // not available; not open

// ---- process end: the console unloads its system libraries here; ours have nothing to unload
HLE(sys_prx_exitspawn_with_level) { kz_log("the game shuts down (level %u)", A32(0)); RET(OK); }

// The same with a newer argument check; Killzone 3 1.14 asks it for its update's added_data_ps3.psarc.edat.
HLE(sceNpDrmIsAvailable2) { sceNpDrmIsAvailable(ctx, base); }

// ---- PlayStation Eye (Killzone 3 uses it with PlayStation Move). A PC has no PS Eye: the library starts, and no camera is ever attached.
// Calls that would need one (open, start, read) are not answered and stop the program by name.
static bool camera_on;
HLE(cellCameraInit) { if (camera_on) RET(0x80140801); camera_on = true; kz_log("camera: no PlayStation Eye on a PC"); RET(OK); } // ALREADY_INIT
HLE(cellCameraEnd) { if (!camera_on) RET(0x80140803); camera_on = false; RET(OK); }                                              // NOT_INIT
HLE(cellCameraIsAttached) { ctx.r[3] = 0; }                                                                                  // (device): never
HLE(cellCameraSetNotifyEventQueue2) { RET(camera_on ? OK : 0x80140803); }   // (queue key, source, flags): would hear of a camera plugged in, which never happens
HLE(cellCameraRemoveNotifyEventQueue2) { RET(camera_on ? OK : 0x80140803); }
HLE(cellCameraGetType) { if (A32(1)) st32(P(A(1)), 0); RET(camera_on ? OK : 0x80140803); }                                  // (device, type*): none

// ---- PlayStation Move (libgem): the library starts, and no Move controller is ever connected (it needs the PS Eye). What would need
// one is not answered and stops the program by name.
static bool gem_on;
HLE(cellGemInit) { if (gem_on) RET(0x80121801); gem_on = true; kz_log("move: no PlayStation Move on a PC"); RET(OK); }      // (attribute*); ALREADY_INITIALIZED
HLE(cellGemEnd) { if (!gem_on) RET(0x80121802); gem_on = false; RET(OK); }                                                // UNINITIALIZED
HLE(cellGemGetInfo) { // ({u32 max connect, now connect, status[4], port[4]}*): four possible, none there
    if (!gem_on) RET(0x80121802); const u32 o = A32(0); st32(P(o), 4); st32(P(o + 4), 0); for (u32 i = 0; i < 4; i++) { st32(P(o + 8 + i * 4), 0); st32(P(o + 24 + i * 4), 0); } RET(OK);
}

