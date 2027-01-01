// What PSN did between the players of Killzone 3: the list of friends and where they are ("presence"), invitations into a squad or a custom game. Only with online play on (net.cpp).
// The server's menu part keeps it (SVO/Killzone3People.cs): a thread here asks it every three seconds, tells it the player's own presence and hands over invitations. On a server of friends, everybody who may play there is a friend.
// On the console an invitation is chosen in a window of the system; here INVITES in the game takes the newest one, and a notice in the picture tells about it.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <windows.h>
#include "services.h"
#include "kz3_http.h"
#include "net.h"
#include "trophy.h"
#include <algorithm>
#include <map>
#include <mutex>
#include <sstream>
#include <thread>
#include <utility>
#if KZ_GAME == 3
struct PeopleReg { PeopleReg(const char* n, ImportFn f) { net_import(n, f); } };
#define PEOPLE(name) static void f_##name(PPUContext& ctx, u8* base); static PeopleReg freg_##name(#name, f_##name); static void f_##name(PPUContext& ctx, [[maybe_unused]] u8* base)
constexpr u32 PRESENCE = 524, NO_MESSAGE = 0x8002A66A, NP_BAD = 0x8002A665; // SceNpBasicPresenceDetails2: {u32 size, u32 state, char title[128], char status[256], u8 data[128], u32 bytes of it}
enum : u32 { EV_PRESENCE = 1, EV_SENT = 13, EV_CHOSEN = 14 };

namespace { // names of this file only: launcher_online.cpp has an Invitation too, and the linker would take the two for one
struct Invitation { std::string from, title, text, data; u64 since = 0; };
struct Person { std::string name; bool on = false; std::string presence; bool operator==(const Person&) const = default; };
struct Event { u32 kind; std::string from; };
}
static std::mutex lock; static std::vector<Person> people; static std::vector<Invitation> inbox; static std::vector<std::string> to_send; static std::vector<Event> events; static Invitation chosen; static std::string mine; static bool news = false; // mine: the player's presence as the game has set it.
static struct { std::string host, path; u16 port = 0; u32 turn = 0; ULONGLONG seen = 0; } server; // turn: which sign-in it is; seen: when there was a connection to the server the last time

static std::string hex(const std::string& s) { static const char* d = "0123456789abcdef"; if (s.empty()) return "-"; std::string o; for (u8 c : s) { o += d[c >> 4]; o += d[c & 15]; } return o; }
static std::string unhex(const std::string& s) { std::string o; if (s == "-") return o; auto v = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : 0; }; for (size_t i = 0; i + 1 < s.size(); i += 2) o += (char)(v(s[i]) << 4 | v(s[i + 1])); return o; }
static std::string words(u32 a, size_t most) { return a ? std::string((const char*)P(a), strnlen((const char*)P(a), most)) : std::string(); }

static bool ask(const std::string& host, u16 port, const std::string& path, const std::string& body, std::string& answer) {
    std::string wrong; const SOCKET s = (SOCKET)net_dial(host, port, wrong); if (s == INVALID_SOCKET) return false; DWORD ms = 10000; ::setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (char*)&ms, 4); ::setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (char*)&ms, 4);
    const std::string r = "POST " + path + " HTTP/1.1\r\nHost: " + host + "\r\nContent-Length: " + std::to_string(body.size()) + "\r\nConnection: close\r\n\r\n" + body; bool ok = true;
    for (size_t at = 0; at < r.size() && ok;) { const int n = ::send(s, r.data() + at, (int)(r.size() - at), 0); if (n <= 0) ok = false; else at += n; }
    HttpAnswer a; char b[8192]; while (ok && a.state != HttpAnswer::done) { const int n = ::recv(s, b, sizeof b, 0); if (n < 0) ok = false; else if (!n) ok = a.end(); else ok = a.put(b, (size_t)n); if (!n) break; if (a.body.size() > 1 << 20) ok = false; }
    ::closesocket(s); answer = a.body; return ok && a.status == 200;
}
static void heard(const std::string& answer, u32 turn) { // lock is not held
    std::vector<Person> now; std::vector<Invitation> came; std::istringstream lines(answer); std::string line;
    while (std::getline(lines, line)) {
        std::istringstream w(line); std::string kind, a, b, c, d, e; w >> kind >> a >> b >> c >> d >> e;
        if (kind == "player" && a.size() <= 16) now.push_back({ a, true, unhex(b) }); else if (kind == "away" && a.size() <= 16) now.push_back({ a }); else if (kind == "invited" && b.size() <= 16) came.push_back({ b, unhex(c), unhex(d), unhex(e), GetTickCount64() });
    }
    std::stable_partition(now.begin(), now.end(), [](const Person& p) { return p.on; }); if (now.size() > 100) now.resize(100); // the console's own limit for friends; those who are on come first
    std::lock_guard g(lock); if (turn != server.turn) return; if (now != people) { const size_t on = std::count_if(now.begin(), now.end(), [](auto& x) { return x.on; }); kz_log("people: %zu players on this server, %zu of them on now", now.size(), on); people = std::move(now); if (std::none_of(events.begin(), events.end(), [](auto& e) { return e.kind == EV_PRESENCE; })) events.push_back({ EV_PRESENCE, "" }); }
    for (auto& i : came) { kz_log("people: %s sends an invitation (%zu bytes)", i.from.c_str(), i.data.size()); std::erase_if(inbox, [&](auto& x) { return x.from == i.from; }); trophy_say({ -1, 'I', i.from, i.title, {} }); inbox.push_back(std::move(i)); }
}
static void asker() {
    SetThreadDescription(GetCurrentThread(), L"players of this server"); u32 failed = 0;
    for (;;) {
        for (int i = failed ? 100 : 30; i; i--) { Sleep(100); std::lock_guard g(lock); if (std::exchange(news, false) && !failed) break; }
        const bool there = net_online(); std::string host, path, body; u16 port; u32 turn; { std::lock_guard g(lock); if (server.path.empty()) continue; const ULONGLONG t = GetTickCount64(); if (there) server.seen = t;
            else if (t - server.seen > 60000) { kz_log("people: signed out"); server.path.clear(); server.turn++; people.clear(); inbox.clear(); to_send.clear(); events.clear(); continue; } // nobody is asked or told anything any more until the next sign-in
            turn = server.turn; host = server.host; port = server.port; path = server.path; body = "here " + hex(mine) + "\n"; for (auto& m : to_send) body += m + "\n"; }
        std::string answer; if (!ask(host, port, path, body, answer)) { if (!failed++) kz_log("people: the server does not answer"); continue; } failed = 0;
        { std::lock_guard g(lock); if (turn == server.turn && !to_send.empty()) { for (size_t n = std::min<size_t>(to_send.size(), std::count(body.begin(), body.end(), '\n') - 1); n; n--) { to_send.erase(to_send.begin()); events.push_back({ EV_SENT, "" }); } } }
        heard(answer, turn);
    }
}
// The answer to the sign-in names the player's own addresses; this page has one beside them.
void kz3_people_at(const std::string& host, u16 port, const std::string& signed_in) {
    const std::string mark = "/stats/"; const size_t u = signed_in.find("<uri>http://"), s = u == signed_in.npos ? u : signed_in.find(mark, u), e = s == signed_in.npos ? s : signed_in.find('/', s + mark.size()); if (e == signed_in.npos || e - s != mark.size() + 32) return; // a player's word: 32 letters
    const size_t p = signed_in.find('/', u + 12); std::lock_guard g(lock); server.host = host; server.port = port; server.path = signed_in.substr(p, e - p) + "/people.do"; server.turn++; server.seen = GetTickCount64(); inbox.clear(); to_send.clear();
    static const bool started = [] { std::thread(asker).detach(); return true; }(); (void)started;
}
std::vector<std::string> kz3_people() { std::lock_guard g(lock); std::vector<std::string> l; for (auto& p : people) l.push_back(p.name); return l; }
bool kz3_people_event(u32& kind, std::string* from, bool take) { std::lock_guard g(lock); if (events.empty()) return false; kind = events.front().kind; if (from) *from = events.front().from; if (take) events.erase(events.begin()); return true; }

PEOPLE(sceNpBasicSetPresenceDetails2) { const u32 o = A32(0); if (!o) RET(NP_BAD); std::lock_guard g(lock); mine.assign((const char*)P(o), std::min(PRESENCE, ld32(P(o)))); RET(OK); } // (presence*, what is set)
PEOPLE(sceNpBasicGetFriendPresenceByIndex2) { // (index, {NP ID, online name[52], picture's address[128]}*, presence*, options)
    const u32 i = A32(0), u = A32(1), o = A32(2); std::lock_guard g(lock); if (i >= people.size() || !u) RET(NP_BAD); const Person& p = people[i]; memset(P(u), 0, 216); memcpy(P(u), p.name.data(), p.name.size()); memcpy(P(u + 36), p.name.data(), p.name.size());
    if (o) { const u32 size = std::min(PRESENCE, ld32(P(o)) ? ld32(P(o)) : PRESENCE); memset(P(o), 0, size); if (p.on) { memcpy(P(o), p.presence.data(), std::min<size_t>(size, p.presence.size())); st32(P(o + 4), 2); if (!ld8(P(o + 8))) memcpy(P(o + 8), "Killzone 3", 11); } st32(P(o), size); } RET(OK); // state 2: plays this game
}
PEOPLE(sceNpBasicSendMessageGui) { // ({u64, u16 kind, u16, u32 how, NP ID*, u32 count, title*, text*, data*, u32 size}*, container): kind 3 is an invitation
    const u32 o = A32(0); if (!o) RET(NP_BAD); const u32 who = ld32(P(o + 16)), count = std::min(ld32(P(o + 20)), 8u), size = ld32(P(o + 36)); if (!who || size > 2048) RET(NP_BAD);
    const std::string title = words(ld32(P(o + 24)), 512), text = words(ld32(P(o + 28)), 512), data = ld32(P(o + 32)) ? std::string((const char*)P(ld32(P(o + 32))), size) : std::string();
    std::lock_guard g(lock); for (u32 i = 0; i < count; i++) { const std::string name = words(who + i * 36, 16); if (name.empty() || name.find_first_of(" \n") != name.npos) continue; kz_log("people: invitation to %s (kind %u, %u bytes)", name.c_str(), ld16(P(o + 8)), size); to_send.push_back("invite " + name + " " + hex(title) + " " + hex(text) + " " + hex(data)); } RET(OK);
}
PEOPLE(sceNpBasicRecvMessageCustom) { // (kind, options, container): INVITES was pressed
    std::lock_guard g(lock); std::erase_if(inbox, [](auto& i) { return GetTickCount64() - i.since > 300000; }); if (inbox.empty()) { kz_log("people: no invitation waits"); trophy_say({ -1, 'N', "", "", {} }); events.push_back({ EV_CHOSEN, "" }); RET(OK); } // as if the console's window was closed without choosing one. An error here signs the player off
    chosen = std::move(inbox.back()); inbox.pop_back(); kz_log("people: the invitation from %s is taken", chosen.from.c_str()); events.push_back({ EV_CHOSEN, chosen.from }); RET(OK);
}
PEOPLE(sceNpBasicRecvMessageAttachmentLoad) { // (which, buffer*, u32* size): 1 the invitation that was chosen
    if (A32(0) != 1 || !A32(1) || !A32(2)) RET(NP_BAD); std::lock_guard g(lock); if (chosen.data.empty()) RET(NO_MESSAGE); const u32 n = std::min<u32>(ld32(P(A(2))), (u32)chosen.data.size()); memcpy(P(A(1)), chosen.data.data(), n); st32(P(A(2)), n); RET(OK);
}
#endif
