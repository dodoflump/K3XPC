// Tests of online play that need no game: the console's calls (sockets, sign-in, web requests) are made the way the engine makes them, through guest memory.
// usage: online_tests <empty folder> [off | on | shared | live <server's address>]. "off" and "on" are two programs' worth: the runtime decides once whether it is online.
#include "../../runtime/src/gcm.h"
#include "../../runtime/src/net.h"
#include "../../runtime/src/kz3_http.h"
#include "../../runtime/src/invite.h"
#include "../../runtime/src/kbm.h"
#include "../../runtime/src/kbm_state.h"
#include "../../runtime/src/server_browse.h"
#include "../../runtime/src/player_key.h"
#include "../../runtime/src/services.h"
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <atomic>
#include <fstream>
#include <functional>
#include <thread>
namespace fs = std::filesystem;
static std::atomic<int> checks{ 0 }, failures{ 0 };
#define CHECK(c, ...) do { checks++; if (!(c)) { failures++; printf("FAIL line %d: %s  ", __LINE__, #c); printf("" __VA_ARGS__); printf("\n"); } } while (0)
static PPUContext& self() { return thread_self()->ctx; }
static u32 galloc(u32 n) { return svc_alloc(n, 128); }
static u32 gstr(const std::string& s) { u32 a = galloc((u32)s.size() + 1); memcpy(P(a), s.c_str(), s.size() + 1); return a; }
template <class... T> static u32 lib(const char* name, T... a) {
    ImportFn f = import_lookup(name); if (!f) kz_fatal(nullptr, "%s is not implemented", name); PPUContext& c = self(); u64 keep = c.r[1], v[] = { (u64)a..., 0 }; c.r[1] -= 0x200;
    for (u32 i = 0; i < sizeof...(a); i++) c.r[3 + i] = v[i]; f(c, g_mem); c.r[1] = keep; return (u32)c.r[3]; }
static u32 err() { return ld32(P(lib("_sys_net_errno_loc"))); }
static u32 to(u32 ip, u16 port) { u32 a = galloc(16); st8(P(a), 16); st8(P(a + 1), 2); st16(P(a + 2), port); st32(P(a + 4), ip); return a; }

static const char* kOnlineOnly[] = { "cellHttpInit", "cellHttpSendRequest", "cellVoiceInit", "sceNpManagerGetStatus", "socketpoll", "getsockopt", "shutdown" };
static void test_off() { // without KZ_NET K3XPC is what it was
    for (const char* n : kOnlineOnly) CHECK(!import_lookup(n), "%s", n); CHECK(!net_lookup("socket") && !net_online()); { const char* n = import_name(0xFFE0160E); CHECK(n && !strcmp(n, "cellGcmSetVBlankFrequency"), "SET UP 3D TV asks for it"); } const u32 v = galloc(16);
    CHECK(!lib("cellNetCtlInit") && !lib("cellNetCtlGetState", v) && ld32(P(v)) == 0, "no network"); CHECK(lib("sceNpManagerGetNpId", v) == 0x8002AA0C); const u32 s = lib("socket", 2, 1, 0); CHECK(lib("connect", s, to(0x7F000001, 80), 16) == ~0u && err() == 51); CHECK(!lib("gethostbyname", gstr("killzone3ps3.online.scee.com"))); }

static void test_answers() {
    { HttpAnswer h; const std::string first = "HTTP/1.1 200 OK\r\n\r\n", b(1 << 20, (char)120); CHECK(h.put(first.data(), first.size())); int n = 0; while (n < 100 && h.put(b.data(), b.size())) n++; CHECK(n >= 8 && n <= 16, "%d MB: an answer without an end is given up", n); }
    const std::string body = "<xml>\n\t<result>OK</result>\n</xml>\n";
    auto one = [&](const std::string& s, size_t step, bool closes) { HttpAnswer a; bool ok = true; for (size_t i = 0; ok && i < s.size(); i += step) ok = a.put(s.data() + i, std::min(step, s.size() - i)); if (ok && closes) ok = a.end(); if (!ok) a.state = HttpAnswer::bad; return a; };
    char size[16]; sprintf(size, "%zx", body.size() - 10);
    for (size_t step : { 1, 2, 3, 7, 1000 }) {
        HttpAnswer a = one("HTTP/1.1 200 OK\r\nContent-Type: text/html;charset=UTF-8\r\ncontent-LENGTH:  " + std::to_string(body.size()) + "\r\n\r\n" + body, step, false); CHECK(a.state == HttpAnswer::done && a.status == 200 && a.body == body && a.length == (s64)body.size() && *a.header("content-type") == "text/html;charset=UTF-8", "%zu", step);
        a = one("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\nA;x=1\r\n" + body.substr(0, 10) + "\r\n" + size + "\r\n" + body.substr(10) + "\r\n0\r\nX: y\r\n\r\n", step, false); CHECK(a.state == HttpAnswer::done && a.body == body && a.length == -1, "%zu", step);
        a = one("HTTP/1.0 200 OK\r\n\r\n" + body, step, true); CHECK(a.state == HttpAnswer::done && a.body == body, "%zu", step); a = one("HTTP/1.1 100 Continue\r\n\r\nHTTP/1.1 404 Not Found\r\nContent-Length: 0\r\n\r\n", step, false); CHECK(a.state == HttpAnswer::done && a.status == 404 && a.body.empty(), "%zu", step);
        CHECK(one("HTTP/1.1 200 OK\r\nContent-Length: 50\r\n\r\nshort", step, true).state == HttpAnswer::bad); CHECK(one("HTTP/1.1 200 OK\r\nContent-Length: x\r\n\r\n", step, false).state == HttpAnswer::bad); CHECK(one("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\nzz\r\n", step, false).state == HttpAnswer::bad); CHECK(one("SSH-2.0-x\r\n\r\n", step, false).state == HttpAnswer::bad); } }

// One request, as the game makes them. The answer's code, 0 when there is none
struct Asked { u32 wrong = 0; int status = 0; std::string body; s64 length = -1; };
static Asked ask(const std::string& method, const std::string& host, u16 port, const std::string& path, const std::string& body = "", u32 piece = 100) {
    static u32 client = 0; const u32 v = galloc(16), n = galloc(4), buf = galloc(4096), uri = galloc(28); Asked r; if (!client) { CHECK(!lib("cellHttpInit", galloc(64), 64)); CHECK(!lib("cellHttpCreateClient", v)); client = ld32(P(v)); CHECK(!lib("cellHttpClientSetUserAgent", client, gstr("PS3Application libhttp/3.41"))); }
    st32(P(uri), gstr("http")); st32(P(uri + 4), gstr(host)); st32(P(uri + 16), gstr(path)); st32(P(uri + 20), port); CHECK(!lib("cellHttpCreateTransaction", v, client, gstr(method), uri)); const u32 t = ld32(P(v)), h = galloc(8); st32(P(h), gstr("Content-Type")); st32(P(h + 4), gstr("application/octet-stream"));
    if (!body.empty()) { CHECK(!lib("cellHttpRequestSetContentLength", t, body.size())); CHECK(!lib("cellHttpRequestSetHeader", t, h)); const u32 b = galloc((u32)body.size()); memcpy(P(b), body.data(), body.size());
        for (u32 i = 0; !r.wrong && i < body.size();) { r.wrong = lib("cellHttpSendRequest", t, b + i, std::min<u32>(piece, (u32)body.size() - i), n); i += ld32(P(n)); if (!r.wrong && !ld32(P(n))) r.wrong = 1; } } else r.wrong = lib("cellHttpSendRequest", t, 0, 0, 0);
    if (!r.wrong && !(r.wrong = lib("cellHttpResponseGetStatusCode", t, v))) { r.status = (int)ld32(P(v)); if (!lib("cellHttpResponseGetContentLength", t, v)) r.length = (s64)ld64(P(v)); const u32 at = galloc(4); CHECK(!lib("cellHttpResponseGetAllHeaders", t, 0, 0, 0, 0, n)); const u32 pool = galloc(ld32(P(n)));
        CHECK(!lib("cellHttpResponseGetAllHeaders", t, at, v, pool, ld32(P(n)), n) && ld32(P(at)) == pool && ld32(P(v)) > 0); do { r.wrong = lib("cellHttpRecvResponse", t, buf, 7, n); r.body.append((char*)P(buf), ld32(P(n))); } while (!r.wrong && ld32(P(n))); }
    CHECK(!lib("cellHttpDestroyTransaction", t)); CHECK(lib("cellHttpDestroyTransaction", t) == 0x80710011); return r; }

static void test_on() {
    for (const char* n : kOnlineOnly) CHECK(import_lookup(n), "%s", n); const u32 v = galloc(4), a = galloc(16), al = galloc(4), buf = galloc(4096), tv = galloc(16), rd = galloc(128);
    CHECK(!lib("cellNetCtlInit") && !lib("cellNetCtlGetState", v) && ld32(P(v)) == 3); CHECK(!lib("sceNpManagerGetStatus", v) && ld32(P(v)) == 3); CHECK(!lib("sceNpManagerGetOnlineName", buf) && !strcmp((char*)P(buf), "Tester_1"));
    { FILETIME f; GetSystemTimeAsFileTime(&f); const u64 now = ((u64)f.dwHighDateTime << 32 | f.dwLowDateTime) / 10 + 50491123200000000ull; CHECK(!lib("sceNpManagerGetNetworkTime", buf) && ld64(P(buf)) - now + 5000000 < 10000000, "the console counts from the year 1, Windows from 1601"); }
    { const u32 d = galloc(16), t = galloc(8); st64(P(t), 62135596800000000ull + 1798567323ull * 1000000 + 456); CHECK(!lib("cellRtcSetTick", d, t) && ld16(P(d)) == 2026 && ld16(P(d + 2)) == 12 && ld16(P(d + 4)) == 29 && ld16(P(d + 6)) == 18 && ld16(P(d + 8)) == 2 && ld16(P(d + 10)) == 3 && ld32(P(d + 12)) == 456, "%u-%u-%u", ld16(P(d)), ld16(P(d + 2)), ld16(P(d + 4))); CHECK(!lib("cellRtcGetTime_t", d, t) && ld64(P(t)) == 1798567323ull); }
    // sockets, once each way
    const u32 l = lib("socket", 2, 1, 0), c = lib("socket", 2, 1, 0); CHECK(!lib("bind", l, to(0, 0), 16) && !lib("listen", l, 4) && !lib("getsockname", l, a, al)); const u16 port = ld16(P(a + 2)); st32(P(v), 1); CHECK(!lib("setsockopt", c, 0xFFFF, 0x1100, v, 4)); CHECK(lib("connect", c, to(0x7F000001, port), 16) == ~0u && err() == 36);
    auto poll = [&](u32 s, u16 want, u32 ms) { st32(P(buf), s); st16(P(buf + 4), want); st16(P(buf + 6), 0xFFFF); const u32 r = lib("socketpoll", buf, 1, ms); return r == 1 ? ld16(P(buf + 6)) : (u16)0; };
    CHECK(poll(c, 4, 2000) == 4, "connected"); st32(P(al), 4); CHECK(!lib("getsockopt", c, 0xFFFF, 0x1007, v, al) && !ld32(P(v))); const u32 d = lib("accept", l, a, al); CHECK((s32)d > 0 && net_online()); CHECK(poll(c, 1, 30) == 0); strcpy((char*)P(buf + 64), "kaznan"); CHECK(lib("send", d, buf + 64, 7, 0) == 7); CHECK(poll(c, 1, 2000) == 1);
    memset(P(rd), 0, 128); st32(P(rd + (c >> 5) * 4), 1u << (c & 31)); st64(P(tv), 1); CHECK(lib("socketselect", c + 1, rd, 0, 0, tv) == 1); CHECK(lib("recv", c, buf + 128, 100, 0) == 7 && !strcmp((char*)P(buf + 128), "kaznan")); CHECK(poll(999, 1, 10) == 0x20); CHECK(!lib("shutdown", d, 2));
    // AIM ASSIST is off online, whatever is set, and a match is one until its level ends, also when the server is gone
    { const u32 GAME = 0x141C030; const bool set = aim_assist; aim_assist = true; CHECK(net_online() && !aim_assist_now() && kbm_row_value(ROW_ASSIST) == "OFF"); kbm_row_press(ROW_ASSIST); CHECK(aim_assist, "its row does not change online"); kbm_row_press(ROW_RESET); CHECK(aim_assist, "SET TO DEFAULT neither");
      st32(P(GAME), 1); CHECK(net_online()); lib("socketclose", d); lib("socketclose", c); lib("socketclose", l); CHECK(net_online() && !aim_assist_now(), "the server is gone, the match goes on"); st32(P(GAME), 0); CHECK(!net_online() && aim_assist_now() && kbm_row_value(ROW_ASSIST) == "ON", "in the menu it is the player's setting again");
      st32(P(GAME), 1); CHECK(!net_online() && aim_assist_now(), "the campaign"); st32(P(GAME), 0); kbm_row_press(ROW_RESET); CHECK(!aim_assist); aim_assist = set; }
    { const u32 x = lib("socket", 2, 1, 0); CHECK(lib("connect", x, to(0x01010101, 80), 16) == ~0u && err() == 51, "nobody but the server"); lib("socketclose", x); } const u32 h = lib("gethostbyname", gstr("killzone3ps3.online.scee.com")); CHECK(h && ld32(P(ld32(P(ld32(P(h + 16)))))) == 0x7F000001); CHECK(!lib("gethostbyname", gstr("example.com")));
    // the ticket for the game's own service
    st16(P(v), 2); st16(P(v + 2), 1); CHECK(!lib("sceNpManagerRequestTicket2", 0, v, gstr("EP9000-BCES01007_00"), 0, 0, 0, 0)); st32(P(al), 0); CHECK(!lib("sceNpManagerGetTicket", 0, al) && ld32(P(al)) > 100);
    // web requests, against a server of this test: what it was asked, and what it says
    SOCKET s = ::socket(AF_INET, SOCK_STREAM, 0); sockaddr_in at{}; at.sin_family = AF_INET; at.sin_addr.s_addr = htonl(INADDR_LOOPBACK); int n = sizeof at; ::bind(s, (sockaddr*)&at, sizeof at); ::listen(s, 4); ::getsockname(s, (sockaddr*)&at, &n); const u16 web = ntohs(at.sin_port);
    std::string got; auto serve = [&](std::string say, size_t body) { return std::thread([&got, s, say, body] { SOCKET k = ::accept(s, nullptr, nullptr); got.clear(); char b[4096]; while (got.find("\r\n\r\n") == got.npos || got.size() - got.find("\r\n\r\n") - 4 < body) { const int r = ::recv(k, b, sizeof b, 0); if (r <= 0) break; got.append(b, r); } for (size_t i = 0; i < say.size(); i += 40) { ::send(k, say.data() + i, (int)std::min<size_t>(40, say.size() - i), 0); Sleep(2); } closesocket(k); }); };
    const char* host = "killzone3ps3.online.scee.com"; { std::thread t = serve("HTTP/1.1 200 OK\r\nContent-Type: text/xml\r\nContent-Length: 23\r\n\r\n<svo><data></data></svo>", 0); const Asked r = ask("GET", host, web, "/KILLZONE3PS3_SVML/kin/stats/region_list.jsp?a=1&b=2"); t.join();
        CHECK(!r.wrong && r.status == 200 && r.length == 23 && r.body == "<svo><data></data></svo", "%X %d %s", r.wrong, r.status, r.body.c_str()); CHECK(got.starts_with("GET /KILLZONE3PS3_SVML/kin/stats/region_list.jsp?a=1&b=2 HTTP/1.1\r\nHost: killzone3ps3.online.scee.com:"), "%s", got.c_str()); CHECK(got.find("\r\nUser-Agent: PS3Application libhttp/3.41\r\n") != got.npos && got.find("Content-Length") == got.npos); }
    { std::string body(1000, 'x'); body[500] = 0; std::thread t = serve("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nhello\r\n0\r\n\r\n", 1000); const Asked r = ask("POST", host, web, "/KILLZONE3PS3_SVML/kin/account/nplogin.do", body, 300); t.join(); CHECK(!r.wrong && r.status == 200 && r.body == "hello" && r.length == -1); CHECK(got.ends_with("\r\n\r\n" + body) && got.find("Content-Length: 1000\r\n") != got.npos); }
    { std::thread t = serve("", 0); const Asked r = ask("GET", host, web, "/x"); t.join(); CHECK((s32)r.wrong < 0, "closed without an answer"); } closesocket(s); CHECK((s32)ask("GET", host, web, "/x").wrong < 0, "nobody listens"); CHECK((s32)ask("GET", "example.com", 80, "/").wrong < 0, "a stranger is not asked");
    // the console's voice chat is there and silent
    const u32 q = galloc(32), id = galloc(4); CHECK(lib("cellVoiceStart") == 0x80310801 && !lib("cellVoiceInit", q)); st32(P(q), 4); CHECK(!lib("cellVoiceCreatePort", id, q) && !lib("cellVoiceStart")); st32(P(al), 100); CHECK(!lib("cellVoiceReadFromOPort", ld32(P(id)), buf, al) && !ld32(P(al))); CHECK(!lib("cellVoiceDeletePort", ld32(P(id))) && !lib("cellVoiceEnd")); }

static void test_live(u16 port) { // against a server on this PC: the pages Killzone 3 asks for on its way into a match
    const char* host = "killzone3ps3.online.scee.com"; const std::string at = "/KILLZONE3PS3_SVML/kin/"; auto show = [](const char* what, const Asked& a) { printf("%s: %X %d, %zu bytes\n%s\n", what, a.wrong, a.status, a.body.size(), a.body.c_str()); }; const u32 v = galloc(4), al = galloc(4);
    st16(P(v), 2); st16(P(v + 2), 1); lib("sceNpManagerRequestTicket2", 0, v, gstr("EP9000-BCES01007_00"), 0, 0, 0, 0); st32(P(al), 0); lib("sceNpManagerGetTicket", 0, al); const u32 n = ld32(P(al)), b = galloc(n); lib("sceNpManagerGetTicket", b, al);
    Asked r = ask("GET", host, port, at + "stats/region_list.jsp"); show("regions", r); CHECK(r.status == 200 && r.body.find("<region>") != r.body.npos); r = ask("POST", host, port, at + "account/nplogin.do", std::string((char*)P(b), n)); show("sign-in", r); CHECK(r.status == 200 && r.body.find("<loginresult>30000</loginresult>") != r.body.npos);
    r = ask("GET", host, port, at + "stats/joingame.do?SVOGameID=1&side=2"); show("a match begins", r); CHECK(r.status == 200 && r.body.find("<svogameid>1</svogameid>") != r.body.npos && r.body.find("<winmod>1.0</winmod>") != r.body.npos); }

void test_sockets(std::atomic<int>& c, std::atomic<int>& f); void test_invite(std::atomic<int>& c, std::atomic<int>& f, const fs::path& folder); void test_servers(std::atomic<int>& c, std::atomic<int>& f, const fs::path& folder, const std::string& root); void test_tunnel(std::atomic<int>& c, std::atomic<int>& f);
static std::string mode; static u16 live_port = 10060; static fs::path folder;
static void test_public() { // the list of public servers: a new one takes the place of the last, also when it is empty, but not when it cannot be read
    const fs::path file = folder / "no-public.txt", kept = folder / "servers_public.txt"; std::error_code ec; auto put = [](const fs::path& f, const std::string& t) { std::ofstream(f, std::ios::binary) << t; }; bool known = false, fresh = false; const std::string key(64, 'a');
    fs::remove(file, ec); fs::remove(kept, ec); CHECK(public_links(folder, &known, &fresh).empty() && !known && !fresh, "no answer is none");
    put(file, "# a word\nhttps://github.com/dodoflump/K3XPC#join=127.0.0.1/" + key + " main\nno link\n"); auto l = public_links(folder, &known, &fresh); CHECK(l.size() == 1 && known && fresh && l[0].main && l[0].address == "127.0.0.1" && l[0].tunnel == key, "%zu", l.size());
    fs::remove(file, ec); CHECK(public_links(folder, &known, &fresh).size() == 1 && known && !fresh, "that of the last time"); put(file, "# nobody\n"); CHECK(public_links(folder, &known, &fresh).empty() && known && fresh, "an empty list is an answer"); fs::remove(file, ec);
}
static PPU_FUNC(everything) {
    if (mode == "off") test_off(); else if (mode == "on") { test_answers(); test_on(); } else if (mode == "live") test_live(live_port);
    printf("%s: %d checks, %d failures\n", mode.c_str(), checks.load(), failures.load()); fflush(stdout); ExitProcess(failures ? 1 : 0); }
int main(int argc, char** argv) {
    if (argc < 3) return 2; setvbuf(stdout, nullptr, _IONBF, 0); folder = fs::absolute(argv[1]); mode = argv[2]; fs::create_directories(folder); _wputenv_s(L"KZ_ONLINE_PUBLIC", (folder / "no-public.txt").c_str()); if (argc > 3) live_port = (u16)atoi(argv[3]);
    if (mode == "shared") { _putenv_s("KZ_NET", ""); mem_init(); fs_init((folder / "PS3_GAME/USRDIR/EBOOT.BIN").string().c_str(), folder.string().c_str()); test_public(); test_sockets(checks, failures); test_invite(checks, failures, folder); test_tunnel(checks, failures); printf("shared: %d checks, %d failures\n", checks.load(), failures.load()); fflush(stdout); ExitProcess(failures ? 1 : 0); }
    if (mode != "off" && !getenv("KZ_NET")) { const fs::path c = folder / "net.cfg"; std::ofstream(c) << "# test\nserver = 127.0.0.1\nname = Tester_1\n"; _wputenv_s(L"KZ_NET", c.c_str()); } else if (mode == "off") _putenv_s("KZ_NET", "");
    mem_init(); fs_init((folder / "PS3_GAME/USRDIR/EBOOT.BIN").string().c_str(), folder.string().c_str()); mem_commit(0xE0000000, 0x40000); mem_commit(0x1410000, 0x10000); // no game: the table of its functions is empty, but there, for the one native function a thread begins with
    kz_game.text_begin = 0x10000; kz_game.text_end = 0x1010000; kz_func_table = (PPUFunc**)VirtualAlloc(nullptr, 0x400000 * sizeof(void*), MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    static PPUImportEntry stubs[8]; for (u32 i = 0; i < 8; i++) stubs[i].stub = 0x20000 + i * 32; kz_game.imports = stubs; kz_game.import_count = 8;
    thread_start(thread_new(native_descriptor(everything), 0, 1000, 0x40000, "tests", false)); Sleep(INFINITE); }
