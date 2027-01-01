// Online play, off unless KZ_NET names a settings file; the launcher's ONLINE page writes one and sets it (net_settings.h). The game brings its own online client (Medius: lobbies and matches), so what it needs
// from the console is only what this file has: BSD sockets on Winsock, "the network is up", and a signed-in identity. Without KZ_NET nothing
// here is used and offline.cpp answers, which never opens a socket. import_lookup asks net_lookup first.
//
// The settings file, one "name = value" a line, those with # in front are comments:
//   server = 127.0.0.1     address or name; where the names of the closed servers lead (every host under scee.com, scea.com, sce.com and playstation.net)
//   name = Player1         the online name, 3 to 16 characters: letters, digits, - and _
//   region = gb            country code of the account
//   ca = C:\test\root.der   the root certificate the server's menus (https) are checked against, in place of the one in the game, which only the
//                          closed servers had: .pem or .der, RSA up to 2048 bits
//   key = C:\test\ticket.key   signs the test tickets, for a test server that checks them with the public half: P-256, 96 bytes (x, y, d)
//   player_key, server_name   from an invitation (invite.h): signs the tickets, encrypted for this Windows user; what the host calls the server
//   servers = servers.json    the servers the player has added (server_list.h); with any in it they take the place of server, ca and server_name
//   tunnel = 0123...:10443 the encrypted way to the server (tunnel.h). Then everything for the server goes through it and nothing past it
//   told = 203.0.113.5     another address the server gives for itself; it leads to the server as well
//   rpcn, rpcn_user, rpcn_secret, rpcn_token, rpcn_cert   the sign-in, written by the launcher (rpcn.h); then the name is that of the account
//   log = 1                most network calls in the log, one line each
// Only the server, the sign-in server and addresses of the local network are reached: everything else is refused, so a wrong setting cannot send anything to strangers.
// Datagrams are taken only from the server and from whom the game has written to.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define FD_SETSIZE 1024
#include <winsock2.h>
#include <ws2tcpip.h>
#ifndef SIO_UDP_CONNRESET
#define SIO_UDP_CONNRESET _WSAIOW(IOC_VENDOR, 12)
#endif
#include <windows.h>
#pragma comment(lib, "ws2_32.lib")
#include "services.h"
#include "sysutil.h"
#include "net.h"
#include "by_system.h"
#include "net_settings.h"
#include "invite.h"
#include "tunnel.h"
#include "friends.h"
#include "port_text.h"
#include "cheats.h"
#include <atomic>
#include <chrono>
#include <map>
#include <mutex>
#include <memory>
#include <set>
#include <thread>
#include <unordered_map>

// ---- settings
static bool on; static NetSettings cfg; // addresses in host order
// The servers the game may go to: one of the settings, or those the player has added (server_list.h). The game is at one of them at a time, or at none yet.
struct Place { NetSettings s; std::string id; std::mutex one; std::atomic<u32> ip{ 0 }; ULONGLONG again = 0; Tunnel* tunnel = nullptr; u32 root = 0; }; // root: its certificate in the game's memory, once. // with a tunnel the game knows the server by an address nobody has, 192.0.2.64 and up
static struct Places { // only ever more of them: the game's threads go through them while the menu adds one
    std::unique_ptr<Place> p[128]; std::atomic<size_t> n{ 0 }; std::unique_ptr<Place>* begin() { return p; } std::unique_ptr<Place>* end() { return p + n; } size_t size() { return n; } bool empty() { return !n; } std::unique_ptr<Place>& operator[](size_t i) { return p[i]; }
} places; static std::atomic<Place*> here;
static const NetSettings& mine() { Place* p = here; return p ? p->s : cfg; } // who the player is there: a server may know this player by another name
static bool sealed_only(const Place& p) { return !p.id.empty() || !p.s.player_key.empty(); } // servers of an invitation or of the list: outside the local network only through a tunnel
static u32 address(Place& p) { // of a server. A name is looked up at the start; when that failed, again when the game asks, but not all the time. 0: not known
    if (const u32 r = p.ip) return r; std::lock_guard g(p.one); if (p.ip || GetTickCount64() < p.again) return p.ip;
    const bool named = !p.s.host.empty(); if (const std::string wrong = net_resolve(p.s); !wrong.empty()) { kz_log("net: %s", wrong.c_str()); p.again = GetTickCount64() + 5000; return 0; }
    if (sealed_only(p) && !net_local(p.s.server)) { kz_log("net: %s is outside the local network and has no encrypted connection: the game does not go there", p.s.server_name.empty() ? net_server_text(p.s).c_str() : p.s.server_name.c_str()); p.again = GetTickCount64() + 60000; if (named) p.s.server = 0; return 0; }
    if (named) kz_log("net: the server %s is %s", p.s.host.c_str(), net_ip_text(p.s.server).c_str()); return p.ip = p.s.server; }
static u32 server() { Place* p = here; return p ? p->ip.load() : 0; } // never waits: only the name service does (resolve)
static Place* server_of(u32 ip) { Place* p = here; return p && ip && ip == p->ip ? p : nullptr; } // whose address it is; null: nobody's of ours
bool net_interrupted() { Place* p = here; return p && p->tunnel && tunnel_interrupted(p->tunnel); }
static bool on_this_pc() { auto is = [](Place& p) { return p.tunnel || p.ip >> 24 == 127 || (p.s.host.empty() && p.s.server >> 24 == 127); }; /* the address may still be on its way to ip (add) */ if (Place* p = here) return is(*p); for (auto& p : places) if (!is(*p)) return false; return true; } // nothing outside is needed
static bool allowed(u32 ip) { Place* p = here; return ip && !(p && p->tunnel) && (ip == server() || net_local(ip)); }
static Place* add(const NetSettings& n, const std::string& id) {
    const size_t at = places.size(); if (at == std::size(places.p)) return nullptr; auto q = std::make_unique<Place>(); q->s = n; q->id = id; if (n.host.empty() && n.told.empty() && (!sealed_only(*q) || net_local(n.server))) q->ip = n.server;
    if (!n.tunnel.empty()) { std::string wrong; q->tunnel = tunnel_to(net_server_text(n), n.tunnel, wrong); if (!q->tunnel) kz_fatal(nullptr, "KZ_NET: %s", wrong.c_str()); q->ip = 0xC0000240 + (u32)at + 1; if (!n.player_key.empty() && !n.ca.empty()) tunnel_as(q->tunnel, n.player_key, server_id(n.ca)); }
    Place* p = q.get(); places[at] = std::move(q); places.n = at + 1; std::thread([p] { address(*p); }).detach(); return p; }
static void load() {
    const wchar_t* path = _wgetenv(L"KZ_NET"); if (!path || !*path) return;
    const std::string wrong = net_settings_read(path, cfg); WSADATA w; if (WSAStartup(MAKEWORD(2, 2), &w)) kz_fatal(nullptr, "KZ_NET: %s", BY_SYSTEM("Windows sockets do not start", "the network cannot be used")); on = true;
    if (!wrong.empty()) kz_fatal(nullptr, "KZ_NET: %s", wrong.c_str());
    kz_log("net: online play is on, server %s, name %s", cfg.servers.servers.empty() ? net_server_text(cfg).c_str() : (std::to_string(cfg.servers.servers.size()) + " in the list").c_str(), cfg.name.c_str());
    for (auto& e : cfg.servers.servers) if (cfg.servers.use.empty() || cfg.servers.use == e.id) add(net_settings_for(cfg, e), e.id);
    if (cfg.servers.servers.empty()) add(cfg, ""); if (places.size() == 1) here = places[0].get();
}
static std::unordered_map<std::string, ImportFn>& table() { static std::unordered_map<std::string, ImportFn> t; return t; }
struct NetReg { NetReg(const char* n, ImportFn f) { table()[n] = f; } };
#define NET(name) static void n_##name(PPUContext& ctx, u8* base); static NetReg nreg_##name(#name, n_##name); static void n_##name(PPUContext& ctx, [[maybe_unused]] u8* base)
#define SAY(...) do { if (cfg.log) kz_log("net: " __VA_ARGS__); } while (0)
void net_import(const char* name, ImportFn f) { table()[name] = f; }
ImportFn net_lookup(const char* name) { static std::once_flag once; std::call_once(once, load); if (!on) return nullptr; auto i = table().find(name); return i == table().end() ? nullptr : i->second; }

// ---- cellNetCtl: connected, with an address. Codes 16 to 20: own address, mask, router, first and second DNS server
static constexpr u32 DNS_IP = 0xC0000235; // 192.0.2.53, an address nobody has: questions sent there are answered below, never sent
static u32 own_ip() { // the address this PC uses towards the server
    static std::atomic<u32> ip, of; if (!ip || of != server()) { const u32 to = server(); u32 r = 0x7F000001; if (!to) return r;
        SOCKET s = ::socket(AF_INET, SOCK_DGRAM, 0);
        sockaddr_in a{}; a.sin_family = AF_INET; a.sin_port = htons(9); a.sin_addr.s_addr = htonl(to); int n = sizeof a;
        if (!::connect(s, (sockaddr*)&a, sizeof a) && !::getsockname(s, (sockaddr*)&a, &n)) r = ntohl(a.sin_addr.s_addr); closesocket(s); of = to; ip = r; }
    return ip;
}
static std::atomic<bool> ctl_on; static std::atomic<int> handlers;
NET(cellNetCtlInit) { if (ctl_on.exchange(true)) RET(0x80130102); RET(OK); }
NET(cellNetCtlTerm) { if (!ctl_on.exchange(false)) RET(0x80130101); RET(OK); }
NET(cellNetCtlGetState) { if (!ctl_on) RET(0x80130101); if (!A32(0)) RET(0x80130107); st32(P(A(0)), 3); RET(OK); } // 3: has an address
NET(cellNetCtlGetInfo) {
    if (!ctl_on) RET(0x80130101); const u32 code = A32(0), o = A32(1); if (!o) RET(0x80130107);
    auto text = [&](u32 ip) { strcpy((char*)P(o), net_ip_text(ip).c_str()); };
    switch (code) {
    case 1: case 5: st32(P(o), 0); break;               // wired
    case 2: memset(P(o), 0, 8); break;                  // the hardware address is nobody's business
    case 3: st32(P(o), 1500); break;
    case 4: st32(P(o), 1); break;
    case 13: st32(P(o), 0); break;                      // DHCP
    case 16: text(own_ip()); break; case 17: text(0xFFFFFF00); break; case 18: text((own_ip() & 0xFFFFFF00) | 1); break;
    case 19: case 20: text(DNS_IP); break;
    default: kz_log("net: cellNetCtlGetInfo(%u) is not known", code); RET(0x80130108);
    }
    SAY("cellNetCtlGetInfo(%u)", code); RET(OK);
}
NET(cellNetCtlAddHandler) { if (A32(2)) st32(P(A(2)), (u32)handlers++); RET(OK); } // the state never changes, so it is never called
NET(cellNetCtlDelHandler) { RET(OK); }
// The network and sign-in dialogs: nothing to ask, both report success at once
static std::atomic<int> dialog;
NET(cellNetCtlNetStartDialogLoadAsync) { if (dialog.exchange(1)) RET(0x80130193);
    kz_log("net: the game asks to go online (dialog %u)", A32(0) ? ld32(P(A(0) + 4)) : 0);
    sysutil_event(0x0801, 0); sysutil_event(0x0802, 0); RET(OK); }
NET(cellNetCtlNetStartDialogUnloadAsync) { if (!dialog.exchange(0)) RET(0x80130192); if (A32(0)) st32(P(A(0) + 4), 0); sysutil_event(0x0803, 0); RET(OK); }

// ---- names. The closed servers' names lead to the configured one; nothing else is looked up.
static bool ends(const std::string& s, const char* e) { const size_t n = strlen(e); return s.size() >= n && !_stricmp(s.c_str() + s.size() - n, e) && (s.size() == n || s[s.size() - n - 1] == '.'); }
static bool resolve(const std::string& host, u32& ip) {
    if (net_ip(host, ip)) return true;
    for (const char* e : { "scee.com", "scea.com", "sce.com", "playstation.net" }) if (ends(host, e)) { Place* p = here; ip = p ? address(*p) : 0; if (!ip) return false; kz_log("net: %s -> %s", host.c_str(), net_ip_text(ip).c_str()); return true; }
    kz_log("net: %s is not one of the game's servers: not looked up", host.c_str()); return false;
}
// The Medius library asks a DNS server itself, over UDP. This answers it: one question of type A, one address.
static u16 dns_port() {
    static u16 port = [] {
        SOCKET s = ::socket(AF_INET, SOCK_DGRAM, 0); sockaddr_in a{}; a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(INADDR_LOOPBACK); int n = sizeof a;
        if (::bind(s, (sockaddr*)&a, sizeof a) || ::getsockname(s, (sockaddr*)&a, &n)) { closesocket(s); kz_log("net: the name service does not start (%d)", WSAGetLastError()); return (u16)0; }
        DWORD off = 0, got; WSAIoctl(s, SIO_UDP_CONNRESET, &off, sizeof off, nullptr, 0, &got, nullptr, nullptr);
        std::thread([s] {
            for (;;) {
                u8 q[512]; sockaddr_in from; int fn = sizeof from;
                const int len = ::recvfrom(s, (char*)q, sizeof q - 16, 0, (sockaddr*)&from, &fn);
                if (len < 17) { if (len < 0) Sleep(10); continue; }
                std::string host; int i = 12; while (i < len && q[i] && q[i] < 64 && i + 1 + q[i] < len) { if (!host.empty()) host += '.'; host.append((char*)q + i + 1, q[i]); i += q[i] + 1; }
                if (i + 5 > len || q[i] || (q[2] & 0x80)) continue;
                const int end = i + 5;
                const bool a_type = q[i + 1] == 0 && q[i + 2] == 1;
                u32 ip = 0; const bool ok = a_type && resolve(host, ip);
                q[2] = 0x85; q[3] = ok ? 0x80 : 0x83; q[4] = 0; q[5] = 1; q[6] = 0; q[7] = ok; memset(q + 8, 0, 4); int n = end;
                if (ok) {
                    static const u8 rr[] = { 0xC0, 12, 0, 1, 0, 1, 0, 0, 0, 60, 0, 4 }; memcpy(q + n, rr, 12); n += 12;
                    for (int k = 24; k >= 0; k -= 8) q[n++] = (u8)(ip >> k); }
                ::sendto(s, (char*)q, n, 0, (sockaddr*)&from, fn);
            }
        }).detach();
        return ntohs(a.sin_port);
    }();
    return port;
}
NET(gethostbyname) { // struct hostent with 32-bit pointers: {name, aliases, s32 family, s32 length, addresses}
    u32 ip; const std::string host((const char*)P(A(0)), strnlen((const char*)P(A(0)), 255)); if (!resolve(host, ip)) { ctx.r[3] = 0; return; }
    static thread_local u32 h; if (!h) h = svc_alloc(320, 16);
    st32(P(h), h + 48); st32(P(h + 4), h + 32); st32(P(h + 8), 2); st32(P(h + 12), 4);
    st32(P(h + 16), h + 24); st32(P(h + 24), h + 40); st32(P(h + 28), 0);
    st32(P(h + 32), 0); st32(P(h + 40), ip);
    memcpy(P(h + 48), host.c_str(), host.size() + 1); ctx.r[3] = h;
}

// ---- sockets. The console's are BSD's: sockaddr_in is {u8 length, u8 family, u16 port, u32 address, 8 zero bytes}, the error numbers are BSD's, and
// 0x1100 of the socket options makes one non-blocking. Windows' errors are BSD's plus 10000.
enum : u32 { E_BADF = 9, E_ACCES = 13, E_INVAL = 22, E_AGAIN = 35, E_INPROGRESS = 36, E_NOPROTOOPT = 42, E_NETUNREACH = 51, E_CONNRESET = 54, E_TIMEDOUT = 60 };
namespace { // offline.cpp has a Sock too, and the linker would take the two for one
struct Sock { SOCKET s = INVALID_SOCKET; int type = 0; bool nb = false, connecting = false, asked = false, heard = false; u64 to = 0; }; // asked, heard: a connection that has sent, received something; to: what a TCP connection was asked for (silent_key)
}
static std::mutex lock; static std::map<u32, Sock> socks;
static bool find(u32 id, Sock& out) { std::lock_guard g(lock); auto i = socks.find(id); if (i == socks.end()) return false; out = i->second; return true; }
static void set_connecting(u32 id, bool v) { std::lock_guard g(lock); if (auto i = socks.find(id); i != socks.end()) i->second.connecting = v; }
static void mark(u32 id, bool Sock::* what) { std::lock_guard g(lock); if (auto i = socks.find(id); i != socks.end()) i->second.*what = true; }
static u32 errno_cell() { static thread_local u32 a; if (!a) a = svc_alloc(4, 4); return a; }
static void fail(PPUContext& ctx, const char* f, u32 id, u32 e) { st32(P(errno_cell()), e); if (e != E_AGAIN) SAY("%s(%u) -> error %u", f, id, e); ctx.r[3] = (u64)-1; }
static u32 bsd_error() { const int e = WSAGetLastError(); return e >= 10000 && e < 10100 ? (u32)(e - 10000) : E_INVAL; }
static u32 add_sock(SOCKET s, int type, bool nb) { std::lock_guard g(lock); u32 id = 1; while (socks.count(id)) id++; socks[id] = { s, type, nb, false }; return id; }
static sockaddr_in host_addr(u32 a) { sockaddr_in h{}; h.sin_family = AF_INET; h.sin_port = htons(ld16(P(a + 2))); h.sin_addr.s_addr = htonl(ld32(P(a + 4))); return h; }
// A host that plays on its own PC reaches the server by another address than the one the server tells everybody: such an address leads to the server, and what comes back
// from that port shows it again. With the server at 127.0.0.1 these are all addresses of this PC, and "told" of the settings.
static std::mutex who_lock; static std::map<u16, u32> led; static std::set<u32> spoken; // port: the address the game knows; addresses the game has written to
static u32 told_ip() { Place* p = here; return p && p->ip ? p->s.told_ip : 0; }
static bool of_this_pc(u32 ip) { // under who_lock
    static std::map<u32, bool> known; if (auto i = known.find(ip); i != known.end()) return i->second; if (known.size() > 256) known.clear();
    SOCKET s = ::socket(AF_INET, SOCK_DGRAM, 0); sockaddr_in a{}; a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(ip); const bool r = !::bind(s, (sockaddr*)&a, sizeof a); closesocket(s); return known[ip] = r; }
static bool heard_from(const sockaddr_in& h) { const u32 ip = ntohl(h.sin_addr.s_addr); if (ip == 0x7F000001 || (ip && ip == server())) return true; std::lock_guard g(who_lock); return spoken.count(ip) != 0; }
static void guest_addr(u32 a, u32 len, const sockaddr_in& h, bool tcp) {
    if (!a) return;
    u32 ip = ntohl(h.sin_addr.s_addr); u16 port = ntohs(h.sin_port);
    if (Place* p = here; p && p->tunnel && ip == 0x7F000001 && tunnel_from(port, tcp, port) == p->tunnel) ip = p->ip;
    if (ip == 0x7F000001 && port == dns_port()) { ip = DNS_IP; port = 53; }
    else if (ip == server()) { std::lock_guard g(who_lock); if (auto i = led.find(port); i != led.end()) ip = i->second; }
    memset(P(a), 0, 16); st8(P(a), 16); st8(P(a + 1), 2); st16(P(a + 2), port); st32(P(a + 4), ip); if (len) st32(P(len), 16); }
static bool route(const Sock& k, sockaddr_in& h) {
    const u32 ip = ntohl(h.sin_addr.s_addr);
    if (ip == DNS_IP) { h.sin_addr.s_addr = htonl(INADDR_LOOPBACK); h.sin_port = htons(dns_port()); return true; }
    const u32 to = server(); const u16 port = ntohs(h.sin_port);
    bool before = false; if (to && ip != to) for (auto& p : places) before |= p.get() != here && p->ip == ip; // the game remembers names, also those of the server it was at before
    if (Place* p = here; p && p->tunnel && (server_of(ip) || before || ip >> 24 == 127)) { // 127: what a server behind a tunnel tells as its address
        if (k.connecting) { h.sin_addr.s_addr = htonl(INADDR_LOOPBACK); return true; } { std::lock_guard g(who_lock); if (ip == to || before) led.erase(port); else led[port] = ip; }
        return k.type == 1 ? tunnel_tcp(p->tunnel, k.s, port, &h) : tunnel_udp(p->tunnel, k.s, port, &h); }
    if (before) { h.sin_addr.s_addr = htonl(to); return true; }
    if (to) { std::lock_guard g(who_lock); if (ip == to) { led.erase(port); return true; }
        if (ip && (ip == told_ip() || (to >> 24 == 127 && ip >> 24 != 127 && net_local(ip) && of_this_pc(ip)))) { led[port] = ip; h.sin_addr.s_addr = htonl(to); return true; } }
    if (allowed(ip)) { std::lock_guard g(who_lock); if (spoken.size() < 64) spoken.insert(ip); return true; }
    kz_log("net: %s:%u is neither the server nor local: refused", net_ip_text(ip).c_str(), ntohs(h.sin_port));
    return false; }
static int flags_of(u32 f) { return (f & 1 ? MSG_OOB : 0) | (f & 2 ? MSG_PEEK : 0) | (f & 0x40 ? MSG_WAITALL : 0); }
// Windows hands a datagram to a program whoever sent it. One of a stranger is taken away here, before the game sees it or is told that there is something. The game's threads
// share its sockets, so looking and taking are one step, under a lock, and never wait; waiting is done outside. At most 1000 at once, so that a flood cannot hold a call that must not wait.
static std::mutex datagrams; constexpr int FLOOD = 1000;
static bool ready(SOCKET s, const timeval* t) { fd_set r; FD_ZERO(&r); FD_SET(s, &r); return ::select(0, &r, nullptr, nullptr, t) != 0; } // also when the socket is gone: the next call says so
static void stranger(const sockaddr_in& h) { static std::set<u32> told; const u32 ip = ntohl(h.sin_addr.s_addr); if (told.size() < 8 && told.insert(ip).second) kz_log("net: datagrams from %s, which is not the server: dropped", net_ip_text(ip).c_str()); }
static bool datagram_here(SOCKET s) {
    std::lock_guard g(datagrams); const timeval now{};
    for (int i = 0; i < FLOOD; i++) {
        char c; sockaddr_in h{}; int n = sizeof h; if (!ready(s, &now)) return false; if (::recvfrom(s, &c, 1, MSG_PEEK, (sockaddr*)&h, &n) < 0 && WSAGetLastError() != WSAEMSGSIZE) return true;
        if (heard_from(h)) return true; ::recvfrom(s, &c, 1, 0, nullptr, nullptr); stranger(h); }
    return false; }
static int datagram(const Sock& k, char* b, u32 len, u32 flags, sockaddr_in& h) { // as recvfrom
    const bool wait = !k.nb && !(flags & 0x80); DWORD limit = 0; int l = sizeof limit; if (wait) ::getsockopt(k.s, SOL_SOCKET, SO_RCVTIMEO, (char*)&limit, &l); const ULONGLONG until = GetTickCount64() + limit; const timeval now{};
    for (int i = 0;;) {
        { std::lock_guard g(datagrams); if (ready(k.s, &now)) {
            int n = sizeof h, r = ::recvfrom(k.s, b, (int)len, flags_of(flags & ~0x40u), (sockaddr*)&h, &n); if (r < 0 && WSAGetLastError() == WSAEMSGSIZE) r = (int)len; // BSD hands over what fits
            if (r < 0 || heard_from(h)) return r; char c; if (flags & 2) ::recvfrom(k.s, &c, 1, 0, nullptr, nullptr); stranger(h); if (++i < FLOOD || wait) continue; } }
        const ULONGLONG t = GetTickCount64(); if (!wait || (limit && t >= until)) { WSASetLastError(WSAEWOULDBLOCK); return -1; }
        const long ms = limit ? (long)(until - t) : 0; const timeval left{ ms / 1000, ms % 1000 * 1000 }; ready(k.s, limit ? &left : nullptr); }
}
static bool would_wait(const Sock& k, u32 flags) { if (!(flags & 0x80) || k.nb) return false; fd_set r; FD_ZERO(&r); FD_SET(k.s, &r); timeval t{}; return ::select(0, &r, nullptr, nullptr, &t) == 0; } // MSG_DONTWAIT

NET(_sys_net_errno_loc) { ctx.r[3] = errno_cell(); }
NET(sys_net_initialize_network_ex) { RET(OK); }
NET(sys_net_finalize_network) { std::lock_guard g(lock); for (auto& [id, k] : socks) closesocket(k.s); socks.clear(); RET(OK); }
NET(sys_net_free_thread_context) { RET(OK); }
NET(sys_net_show_ifconfig) { RET(OK); }
NET(socket) { // (family, type, protocol)
    const u32 type = A32(1); if (A32(0) != 2 || (type != 1 && type != 2)) return fail(ctx, "socket", type, E_ACCES); // raw sockets (its ping) need administrator rights on Windows
    SOCKET s = ::socket(AF_INET, (int)type, 0); if (s == INVALID_SOCKET) return fail(ctx, "socket", type, bsd_error());
    if (type == 2) { DWORD off = 0, got; WSAIoctl(s, SIO_UDP_CONNRESET, &off, sizeof off, nullptr, 0, &got, nullptr, nullptr); } // BSD does not report a closed port of a peer on an unconnected socket
    const u32 id = add_sock(s, (int)type, false); SAY("socket(%s) = %u", type == 1 ? "TCP" : "UDP", id); RET(id);
}
NET(socketclose) {
    Sock k;
    { std::lock_guard g(lock); auto i = socks.find(A32(0)); if (i != socks.end()) { k = i->second; socks.erase(i); } }
    if (k.s == INVALID_SOCKET) return fail(ctx, "socketclose", A32(0), E_BADF);
    closesocket(k.s); SAY("socketclose(%u)", A32(0)); RET(OK); }
NET(shutdown) { Sock k; if (!find(A32(0), k)) return fail(ctx, "shutdown", A32(0), E_BADF); if (::shutdown(k.s, (int)A32(1))) return fail(ctx, "shutdown", A32(0), bsd_error()); RET(OK); }
NET(setsockopt) { // (socket, level, option, value*, length)
    Sock k; if (!find(A32(0), k)) return fail(ctx, "setsockopt", A32(0), E_BADF);
    const u32 level = A32(1), opt = A32(2), v = A32(3) && A32(4) >= 4 ? ld32(P(A(3))) : 0;
    int r = 0; int hv = (int)v;
    if (level == 0xFFFF) switch (opt) {
        case 0x1100: { u_long on = v != 0;
            r = ioctlsocket(k.s, FIONBIO, &on);
            if (!r) { std::lock_guard g(lock); if (auto i = socks.find(A32(0)); i != socks.end()) i->second.nb = on; } break; }
        case 0x04: case 0x200: break;                                        // re-use of a port: Windows' option of that name would let two programs share it
        case 0x08: case 0x20: case 0x1001: case 0x1002: r = ::setsockopt(k.s, SOL_SOCKET, opt == 8 ? SO_KEEPALIVE : opt == 0x20 ? SO_BROADCAST : opt == 0x1001 ? SO_SNDBUF : SO_RCVBUF, (char*)&hv, 4); break;
        case 0x80: { linger l{ (u16)(v != 0), (u16)(A32(4) >= 8 ? ld32(P(A(3) + 4)) : 0) }; r = ::setsockopt(k.s, SOL_SOCKET, SO_LINGER, (char*)&l, sizeof l); break; }
        case 0x1005: case 0x1006: {
            DWORD ms = A32(4) >= 16 ? (DWORD)(ld64(P(A(3))) * 1000 + ld64(P(A(3) + 8)) / 1000) : 0;
            r = ::setsockopt(k.s, SOL_SOCKET, opt == 0x1005 ? SO_SNDTIMEO : SO_RCVTIMEO, (char*)&ms, 4); break; } // {s64 seconds, s64 microseconds}
        default: kz_log("net: socket option %X = %u is not known: ignored", opt, v);
    } else if (level == 6 && opt == 1) r = ::setsockopt(k.s, IPPROTO_TCP, TCP_NODELAY, (char*)&hv, 4);
    else kz_log("net: option %u of level %u = %u is not known: ignored", opt, level, v);
    if (r) return fail(ctx, "setsockopt", A32(0), bsd_error()); SAY("setsockopt(%u, %X, %X, %u)", A32(0), level, opt, v); RET(OK);
}
// With the server on this PC only to 127.0.0.1, where nobody else can reach it. Otherwise to every address of the PC: one that is bound to the network card cannot reach a server on this PC. The game takes its ports for a match from the same row
// of numbers at every start and gives up when one is in use, as with a second game on this PC. Then it gets a free one; servers answer to where a packet came from.
NET(bind) {
    Sock k; if (!find(A32(0), k)) return fail(ctx, "bind", A32(0), E_BADF); sockaddr_in h = host_addr(A32(1)); h.sin_addr.s_addr = on_this_pc() ? htonl(INADDR_LOOPBACK) : 0; const u16 port = ntohs(h.sin_port);
    int kind = 0, n = sizeof kind; getsockopt(k.s, SOL_SOCKET, SO_TYPE, (char*)&kind, &n); static const bool busy = getenv("KZ_NET_BUSY") != nullptr; // tests: as if all were in use
    const bool match = kind == SOCK_DGRAM && port >= 6000 && port < 7000; int r = match && busy ? -1 : ::bind(k.s, (sockaddr*)&h, sizeof h);
    if (r && match) { h.sin_port = 0; r = ::bind(k.s, (sockaddr*)&h, sizeof h); n = sizeof h; if (!r && !::getsockname(k.s, (sockaddr*)&h, &n)) kz_log("net: port %u is in use, %u instead", port, ntohs(h.sin_port)); }
    if (r) { const u32 e = bsd_error(); SAY("bind(%u, port %u) is taken", A32(0), port); return fail(ctx, "bind", A32(0), e); }
    SAY("bind(%u, port %u)", A32(0), port); RET(OK);
}
NET(getsockname) {
    Sock k; if (!find(A32(0), k)) return fail(ctx, "getsockname", A32(0), E_BADF);
    sockaddr_in h{}; int n = sizeof h;
    if (::getsockname(k.s, (sockaddr*)&h, &n)) return fail(ctx, "getsockname", A32(0), bsd_error());
    guest_addr(A32(1), A32(2), h, k.type == 1); SAY("getsockname(%u) = %s:%u", A32(0), net_ip_text(ntohl(h.sin_addr.s_addr)).c_str(), ntohs(h.sin_port)); RET(OK);
}
NET(listen) { Sock k; if (!find(A32(0), k)) return fail(ctx, "listen", A32(0), E_BADF); if (::listen(k.s, (int)A32(1))) return fail(ctx, "listen", A32(0), bsd_error()); SAY("listen(%u)", A32(0)); RET(OK); }
NET(accept) {
    Sock k; if (!find(A32(0), k)) return fail(ctx, "accept", A32(0), E_BADF);
    sockaddr_in h{}; SOCKET s;
    for (;;) { int n = sizeof h; s = ::accept(k.s, (sockaddr*)&h, &n); if (s == INVALID_SOCKET) return fail(ctx, "accept", A32(0), bsd_error()); if (heard_from(h)) break; closesocket(s); } // a stranger
    u_long nb = k.nb; ioctlsocket(s, FIONBIO, &nb); guest_addr(A32(1), A32(2), h, true); const u32 id = add_sock(s, 1, k.nb); SAY("accept(%u) = %u", A32(0), id); RET(id);
}
// A server that says nothing would hold the menus for 21 s with each of the game's connections, of which it makes several one after the other. Here one takes 7 s, and those that follow at once fail at once
static std::mutex silent_lock; static std::map<u64, ULONGLONG> silent; // address and port -> until when
static u64 silent_key(const sockaddr_in& h) { return (u64)h.sin_addr.s_addr << 16 | h.sin_port; }
static void now_silent(u64 to) { std::lock_guard g(silent_lock); if (silent.size() > 64) silent.clear(); silent[to] = GetTickCount64() + 5000; }
static bool is_silent(const sockaddr_in& h) { std::lock_guard g(silent_lock); auto i = silent.find(silent_key(h)); return i != silent.end() && GetTickCount64() < i->second; }
static void hurry(SOCKET s) { struct { u16 ms; u8 again; } v{ 1000, 2 }; DWORD got; static_assert(sizeof v == 4); WSAIoctl(s, _WSAIOW(IOC_VENDOR, 17), &v, sizeof v, nullptr, 0, &got, nullptr, nullptr); } // SIO_TCP_INITIAL_RTO: tries at 0, 1 and 3 s
NET(connect) {
    Sock k; const u32 id = A32(0);
    if (!find(id, k)) return fail(ctx, "connect", id, E_BADF);
    sockaddr_in h = host_addr(A32(1)); if (!route(k, h)) return fail(ctx, "connect", id, E_NETUNREACH);
    if (k.type == 1 && !k.connecting) { if (is_silent(h)) return fail(ctx, "connect", id, E_TIMEDOUT); hurry(k.s); }
    if (!::connect(k.s, (sockaddr*)&h, sizeof h)) { set_connecting(id, false); SAY("connect(%u, %s:%u)", id, net_ip_text(ntohl(h.sin_addr.s_addr)).c_str(), ntohs(h.sin_port)); RET(OK); }
    u32 e = bsd_error(); if (e == E_TIMEDOUT && k.type == 1) now_silent(silent_key(h));
    if (e == E_AGAIN) { e = E_INPROGRESS; set_connecting(id, true); { std::lock_guard g(lock); if (auto i = socks.find(id); i != socks.end()) i->second.to = silent_key(h); } SAY("connect(%u, %s:%u) started", id, net_ip_text(ntohl(h.sin_addr.s_addr)).c_str(), ntohs(h.sin_port)); }
    fail(ctx, "connect", id, e);
}
static void sent(PPUContext& ctx, const char* f, int r) { if (r < 0) return fail(ctx, f, A32(0), bsd_error()); if (r) mark(A32(0), &Sock::asked); SAY("%s(%u, %u bytes)", f, A32(0), r); ctx.r[3] = (u64)r; }
// Everything goes through memory of our own. The renderer protects memory it has cached (gpu/watch.cpp) and Windows' sockets do not raise the fault that lifts it, a copy
// does; a TCP connection would even be lost.
static char* own(u32& n) { static thread_local std::vector<char> b(1 << 20); n = std::min<u32>(n, 1 << 20); return b.data(); }
static const char* outgoing(u32 a, u32& n) { char* b = own(n); if (n) memcpy(b, P(a), n); return b; }
NET(send) { Sock k; if (!find(A32(0), k)) return fail(ctx, "send", A32(0), E_BADF); u32 n = A32(2); const char* b = outgoing(A32(1), n); sent(ctx, "send", ::send(k.s, b, (int)n, flags_of(A32(3)))); }
NET(sendto) {
    Sock k; if (!find(A32(0), k)) return fail(ctx, "sendto", A32(0), E_BADF); u32 len = A32(2); const char* b = outgoing(A32(1), len); if (!A32(4)) return sent(ctx, "sendto", ::send(k.s, b, (int)len, flags_of(A32(3))));
    sockaddr_in h = host_addr(A32(4));
    if (!route(k, h)) return fail(ctx, "sendto", A32(0), E_NETUNREACH);
    sent(ctx, "sendto", ::sendto(k.s, b, (int)len, flags_of(A32(3)), (sockaddr*)&h, sizeof h));
}
static void receive(PPUContext& ctx, const char* f, u32 from, u32 from_len) {
    Sock k; if (!find(A32(0), k)) return fail(ctx, f, A32(0), E_BADF); if (k.type == 1 && would_wait(k, A32(3))) return fail(ctx, f, A32(0), E_AGAIN);
    u32 len = A32(2); char* b = own(len); sockaddr_in h{}; int n = sizeof h, r = k.type == 1 ? ::recv(k.s, b, (int)len, flags_of(A32(3))) : datagram(k, b, len, A32(3), h);
    // Closed without a single byte in answer, as by a proxy whose server is down: the game's menus would wait for ever, but know what to do with an error
    if (!r && len && k.type == 1 && k.asked && !k.heard) return fail(ctx, f, A32(0), E_CONNRESET); if (r > 0 && !k.heard) mark(A32(0), &Sock::heard);
    if (r < 0) return fail(ctx, f, A32(0), bsd_error()); if (r) memcpy(P(A(1)), b, (size_t)r);
    if (from) { if (k.type == 1) n = sizeof h, ::getpeername(k.s, (sockaddr*)&h, &n); guest_addr(from, from_len, h, k.type == 1); }
    SAY("%s(%u) = %d bytes", f, A32(0), r); ctx.r[3] = (u64)r;
}
NET(recv) { receive(ctx, "recv", 0, 0); }
NET(recvfrom) { receive(ctx, "recvfrom", A32(4), A32(5)); }
NET(socketselect) { // (count, read*, write*, except*, {s64 seconds, s64 microseconds}*). Sets are 1024 bits in big-endian words
    static thread_local fd_set h[3]; static thread_local std::vector<std::pair<u32, Sock>> in; in.clear(); for (auto& s : h) FD_ZERO(&s);
    const u32 n = std::min(A32(0), 1024u), set[3] = { A32(1), A32(2), A32(3) }; auto bit = [&](u32 s, u32 id) { return s && ld32(P(s + (id >> 5) * 4)) >> (id & 31) & 1; };
    { std::lock_guard g(lock); for (auto& [id, k] : socks) if (id < n && (bit(set[0], id) || bit(set[1], id) || bit(set[2], id))) in.push_back({ id, k }); }
    timeval t{}, *tp = nullptr; if (u32 a = A32(4)) { t.tv_sec = (long)ld64(P(a)); t.tv_usec = (long)ld64(P(a + 8)); tp = &t; }
    if (in.empty()) sleep_us(tp ? (u64)t.tv_sec * 1000000 + t.tv_usec : 10000);
    else for (const s64 until = tp ? (s64)GetTickCount64() + (s64)t.tv_sec * 1000 + t.tv_usec / 1000 : 0;;) { // again for the time that is left when only strangers' datagrams had come
        for (auto& s : h) FD_ZERO(&s); for (auto& [id, k] : in) for (int i = 0; i < 3; i++) if (bit(set[i], id) || (i == 2 && k.connecting)) FD_SET(k.s, &h[i]);
        if (::select(0, &h[0], &h[1], &h[2], tp) < 0) return fail(ctx, "socketselect", n, bsd_error()); bool dropped = false;
        for (auto& [id, k] : in) if (k.type == 2 && FD_ISSET(k.s, &h[0]) && !datagram_here(k.s)) { FD_CLR(k.s, &h[0]); dropped = true; }
        if (!dropped || h[0].fd_count || h[1].fd_count || h[2].fd_count) break; if (!tp) continue;
        const s64 left = until - (s64)GetTickCount64(); if (left <= 0) break; t.tv_sec = (long)(left / 1000); t.tv_usec = (long)(left % 1000 * 1000); }
    int found = 0; bool out[3]; std::vector<std::pair<u32, int>> on;
    for (auto& [id, k] : in) {
        for (int i = 0; i < 3; i++) out[i] = FD_ISSET(k.s, &h[i]);
        if (k.connecting && (out[1] || out[2])) {
            set_connecting(id, false);
            if (out[2]) { int e = 0, l = 4; ::getsockopt(k.s, SOL_SOCKET, SO_ERROR, (char*)&e, &l);
            kz_log("net: connecting socket %u failed (%d)", id, e); if (e == WSAETIMEDOUT && k.type == 1) now_silent(k.to);
            out[0] = out[1] = true; out[2] = false; } } // BSD marks a failed one readable and writable, Windows only as an exception
        for (int i = 0; i < 3; i++) if (out[i] && bit(set[i], id)) on.push_back({ id, i });
    }
    for (u32 s : set) if (s) memset(P(s), 0, ((n + 31) >> 5) * 4);
    for (auto& [id, i] : on) { u8* w = P(set[i] + (id >> 5) * 4); st32(w, ld32(w) | 1u << (id & 31)); found++; } RET(found);
}

NET(getsockopt) { // (socket, level, option, value*, length*)
    Sock k; if (!find(A32(0), k)) return fail(ctx, "getsockopt", A32(0), E_BADF); const u32 level = A32(1), opt = A32(2), room = A32(4) ? ld32(P(A(4))) : 0; if (!A32(3) || room < 4) return fail(ctx, "getsockopt", A32(0), E_INVAL);
    int v = 0, n = 4, r = 0; if (level == 0xFFFF && opt == 0x1007) { r = ::getsockopt(k.s, SOL_SOCKET, SO_ERROR, (char*)&v, &n); if (v >= 10000 && v < 10100) v -= 10000; } // the errors as the console numbers them
    else if (level == 0xFFFF && opt == 0x1008) v = k.type; else if (level == 0xFFFF && opt == 0x1100) v = k.nb; else if (level == 0xFFFF && (opt == 0x1001 || opt == 0x1002)) r = ::getsockopt(k.s, SOL_SOCKET, opt == 0x1001 ? SO_SNDBUF : SO_RCVBUF, (char*)&v, &n);
    else if (level == 6 && opt == 1) { r = ::getsockopt(k.s, IPPROTO_TCP, TCP_NODELAY, (char*)&v, &n); v = v != 0; } else { kz_log("net: getsockopt %X of level %X is not known", opt, level); return fail(ctx, "getsockopt", A32(0), E_NOPROTOOPT); }
    if (r) return fail(ctx, "getsockopt", A32(0), bsd_error()); st32(P(A(3)), (u32)v); st32(P(A(4)), 4); RET(OK);
}
NET(socketpoll) { // ({s32 socket, s16 wanted, s16 found}*, count, milliseconds): 1 to read, 4 to write; found also 8 an error, 0x20 no such socket
    const u32 at = A32(0), n = std::min(A32(1), 256u); const s32 ms = (s32)A32(2); fd_set h[3]; for (auto& s : h) FD_ZERO(&s); std::vector<std::pair<u32, Sock>> in; u32 found = 0;
    for (u32 i = 0; i < n; i++) { const u32 e = at + i * 8, want = ld16(P(e + 4)); Sock k; st16(P(e + 6), 0); if ((s32)ld32(P(e)) < 0) continue; if (!find(ld32(P(e)), k)) { st16(P(e + 6), 0x20); found++; continue; }
        in.push_back({ e, k }); if (want & 1) FD_SET(k.s, &h[0]); if (want & 4) FD_SET(k.s, &h[1]); FD_SET(k.s, &h[2]); }
    if (in.empty()) { if (!found) sleep_us(ms < 0 ? 10000 : (u64)ms * 1000); RET((s32)found); }
    const timeval t{ found ? 0 : ms / 1000, found ? 0 : ms % 1000 * 1000 }; if (::select(0, &h[0], &h[1], &h[2], ms < 0 && !found ? nullptr : &t) < 0) return fail(ctx, "socketpoll", n, bsd_error());
    for (auto& [e, k] : in) { u16 r = 0; const u16 want = ld16(P(e + 4)); if (FD_ISSET(k.s, &h[0]) && (k.type != 2 || datagram_here(k.s))) r |= 1; if (FD_ISSET(k.s, &h[1])) r |= 4; if (FD_ISSET(k.s, &h[2])) r |= 8 | (want & 5);
        if (k.connecting && r) set_connecting(ld32(P(e)), false); st16(P(e + 6), r); found += r != 0; } RET((s32)found);
}
NET(gethostbyaddr) { ctx.r[3] = 0; } // nobody's name is asked for
NET(sys_net_get_sockinfo) { return fail(ctx, "sys_net_get_sockinfo", A32(0), E_INVAL); }
u32 net_errno(u32 e) { st32(P(errno_cell()), e); return ~0u; }
bool net_says() { return cfg.log; }
uintptr_t net_dial(const std::string& host, u16 port, std::string& wrong) {
    u32 ip; if (!resolve(host, ip)) { wrong = host + " is not known"; return ~(uintptr_t)0; } Sock k; k.type = 1; k.s = ::socket(AF_INET, SOCK_STREAM, 0); if (k.s == INVALID_SOCKET) { wrong = "no socket"; return ~(uintptr_t)0; }
    sockaddr_in h{}; h.sin_family = AF_INET; h.sin_port = htons(port); h.sin_addr.s_addr = htonl(ip); if (!route(k, h)) { closesocket(k.s); wrong = host + " is not the server"; return ~(uintptr_t)0; }
    hurry(k.s); if (::connect(k.s, (sockaddr*)&h, sizeof h)) { wrong = host + ":" + std::to_string(port) + " does not answer (" + std::to_string(WSAGetLastError()) + ")"; closesocket(k.s); return ~(uintptr_t)0; } return k.s;
}

// ---- PSN: signed in under the configured name. SceNpId is {char name[16], u8 end, 3 bytes, u8 opt[8], u8 reserved[8]}
static std::mutex np_lock; static u32 np_callback, np_arg; static std::vector<u8> ticket; static bool ticket_new, ticket_busy;
static void put_npid(u32 a, const char* name) { memset(P(a), 0, 36); memcpy(P(a), name, strnlen(name, 16)); st8(P(a + 28), 1); }
NET(sceNpManagerRegisterCallback) { std::lock_guard g(np_lock); np_callback = A32(0); np_arg = A32(1); RET(OK); }
NET(sceNpManagerUnregisterCallback) { std::lock_guard g(np_lock); np_callback = 0; RET(OK); }
NET(sceNpManagerGetNpId) { put_npid(A32(0), mine().name.c_str()); RET(OK); }
NET(sceNpManagerGetOnlineName) { memset(P(A(0)), 0, 52); const std::string& name = mine().name; memcpy(P(A(0)), name.c_str(), name.size()); RET(OK); }
NET(sceNpManagerGetAvatarUrl) { memset(P(A(0)), 0, 128); RET(OK); }
NET(sceNpManagerGetAccountRegion) { memset(P(A(0)), 0, 4); memcpy(P(A(0)), cfg.region.c_str(), 2); if (A32(1)) st32(P(A(1)), 1); RET(OK); } // the language: English
NET(sceNpManagerGetContentRatingFlag) { st32(P(A(0)), 0); st32(P(A(1)), 21); RET(OK); } // {restricted, age}
NET(sceNpManagerGetChatRestrictionFlag) { st32(P(A(0)), 0); RET(OK); }
// The ticket says who the player is; a sign-in service signs it, which servers can check. With an invitation the player's own key does it ("K2MP"), and the host's server
// knows that key. Without that and without a sign-in (settings: rpcn) this one names "TEST" as its signer: signed
// with the tester's own key (settings: key), or not at all. A server that checks signatures refuses it without that key's public half;
// MultiServer3 is built without the check. net_place_problem keeps it on the local network.
const char* net_refused(s32 status) { // why a server that knows players by their keys did not take this one; null: something else
    return mine().player_key.empty() ? nullptr : status == -995 /* MediusLoginFailed */ ? "NOT LET IN: THE HOST REMOVED OR BANNED YOU, OR YOUR INVITATION HAS ENDED. ASK THE HOST"
        : status == -997 /* MediusAccountLoggedIn */ ? "YOUR ACCOUNT IS PLAYING ALREADY, MAYBE ON ANOTHER PC. CLOSE THE GAME THERE, OR TRY AGAIN IN A MINUTE" : nullptr; }
static std::vector<u8> own_ticket(u32 major, u32 minor, const std::string& service) {
    const s64 now = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count(); const NetSettings& me = mine(); const bool invited = !me.player_key.empty();
    std::vector<u8> t = ticket_make({ me.name, me.region, service, invited ? "K2MP" : "TEST", invited ? "" : "K2XPC-TEST", invited ? server_id(here || places.empty() ? me.ca : places[0]->s.ca) : "", now - 60000, now + 900000, major, minor }, invited ? me.player_key : me.key);
    if (t.empty()) kz_log("net: the ticket could not be signed"); return t;
}
// The game asks for its ticket before it shows the servers, and a ticket is for one of them only: at the choice another takes its place in the game's memory, as long as the first
static struct { u32 major, minor; std::string service; Place* at; } asked; // at: the server it is for
NET(sceNpManagerRequestTicket2) { // (NP ID*, {u16 major, minor}*, service ID, cookie*, cookie size, entitlement, count)
    const std::string service((const char*)P(A(2)), strnlen((const char*)P(A(2)), 24)); const u32 v = A32(1); std::lock_guard g(np_lock);
    if (!mine().rpcn.host.empty()) { // the sign-in server is asked meanwhile; the callback tells when it has answered
        if (ticket_busy) RET(OK); ticket_busy = true; ticket.clear(); const std::string cookie = A32(3) && A32(4) <= 1024 ? std::string((const char*)P(A(3)), A32(4)) : "";
        std::thread([service, cookie] {
            std::string t; RpcnAccount a = mine().rpcn; const std::string wrong = rpcn_ticket(a, service, cookie, t);
            if (wrong.empty()) kz_log("net: signed in at %s, ticket for %s, %u bytes", a.host.c_str(), service.c_str(), (u32)t.size()); else kz_log("net: no sign-in: %s", wrong.c_str());
            std::lock_guard g(np_lock); ticket.assign(t.begin(), t.end()); ticket_new = true; ticket_busy = false; }).detach();
        RET(OK); }
    asked = { v ? ld16(P(v)) : 2u, v ? ld16(P(v + 2)) : 1u, service, here }; ticket = own_ticket((u16)asked.major, (u16)asked.minor, service);
    ticket_new = true;
    kz_log("net: ticket for %s, %u bytes, %s", service.c_str(), (u32)ticket.size(), !mine().player_key.empty() ? "signed with the key of the invitation" : mine().key.empty() ? "not signed" : "signed with the key of the settings"); RET(OK);
}
NET(sceNpManagerGetTicket) { // (buffer or 0, size*)
    std::lock_guard g(np_lock); if (ticket.empty()) RET(0x8002AA0A);
    const u32 room = ld32(P(A(1))), n = (u32)ticket.size();
    if (A32(0)) { if (room < n) RET(0x8002AA17); memcpy(P(A(0)), ticket.data(), n); }
    st32(P(A(1)), n); RET(OK);
}
static void ticket_callback(PPUContext& ctx) { // 255 is "the ticket is here", with its size
    u32 fn, arg, n;
    { std::lock_guard g(np_lock); if (!ticket_new || !np_callback) return; ticket_new = false; fn = np_callback; arg = np_arg; n = (u32)ticket.size(); }
    GuestFrame f(ctx, 16); guest_fn(ctx, fn, 255u, n ? n : 0x8002AA0Au, arg); // without a ticket: an error
}
// ---- Friends and blocked players, as on the console: the lists are the player's own (friends.h), the server hears both after the sign-in and says who of the friends is
// online, and in which match. The game copies the lists only when an event tells it to: 1 for the friends, 11 for the blocked players. It has its own way of asking
// (0x4D0B20) to add a friend, to block somebody and to note whom it has played with. Presence and messages: it never reads the one and throws the other away.
static struct { std::mutex lock; Friends f; std::filesystem::file_time_type at{}; bool read = false; u32 handler = 0, arg = 0; std::vector<u32> events; ULONGLONG look = 0; } pals;
static std::filesystem::path pals_file() { return fs_user_root() / "friends.json"; }
static void pals_look(bool always = false) { // pals.lock is held; always: this game wrote the file itself (two writes can bear the same time). Has the launcher, or the other game of this player, changed the file?
    std::error_code ec; auto at = std::filesystem::last_write_time(pals_file(), ec); if (ec) at = {}; if (!always && pals.read && at == pals.at) return;
    std::string wrong; Friends f = friends_read(fs_user_root(), &wrong); if (!wrong.empty()) kz_log("net: %s", wrong.c_str());
    auto differ = [](const std::vector<Friend>& a, const std::vector<Friend>& b) { return !std::equal(a.begin(), a.end(), b.begin(), b.end(), [](auto& x, auto& y) { return x.name == y.name; }); };
    if (pals.read && differ(f.friends, pals.f.friends)) pals.events.push_back(1); if (pals.read && differ(f.blocked, pals.f.blocked)) pals.events.push_back(11);
    if (!pals.read || !pals.events.empty()) kz_log("net: %u friends, %u blocked players", (u32)f.friends.size(), (u32)f.blocked.size());
    pals.f = std::move(f); pals.at = at; pals.read = true;
}
std::vector<std::string> kz3_people(); bool kz3_people_event(u32& kind, std::string* from, bool take); // kz3_people.cpp: everybody who may play on this server is a friend
static const std::vector<Friend>& everybody() { static std::vector<Friend> l; l.clear(); for (auto& n : kz3_people()) l.push_back({ n, "" }); return l; } // pals.lock is held
static const std::vector<Friend>& pals_list(bool blocked) { if (!pals.read) pals_look();
    if (!blocked) return everybody();
    return blocked ? pals.f.blocked : pals.f.friends; }
static std::string npid_name(u32 a) { return a ? std::string((const char*)P(a), strnlen((const char*)P(a), 16)) : std::string(); }
static constexpr u32 NP_NO_EVENT = KZ_GAME == 2 ? 0x8002A66E : 0x8002A66A, NP_INVALID = 0x8002A665;
static void entry(PPUContext& ctx, bool blocked) { std::lock_guard g(pals.lock); const auto& l = pals_list(blocked); if (A32(0) >= l.size() || !A32(1)) RET(NP_INVALID); put_npid(A32(1), l[A32(0)].name.c_str()); RET(OK); }
static void changed(PPUContext& ctx, const char* what, const std::string& name, const std::string& wrong) { if (!wrong.empty()) kz_log("net: %s: %s", what, wrong.c_str()); else kz_log("net: %s: %s", what, name.c_str()); std::lock_guard g(pals.lock); pals_look(true); RET(wrong.empty() ? OK : NP_INVALID); }
NET(sceNpBasicSetPresence) { RET(OK); }
NET(sceNpBasicRegisterContextSensitiveHandler) { std::lock_guard g(pals.lock); pals.handler = A32(1); pals.arg = A32(2); RET(OK); } // (communication ID*, handler, its argument)
NET(sceNpBasicUnregisterHandler) { std::lock_guard g(pals.lock); pals.handler = 0; pals.events.clear(); RET(OK); }
NET(sceNpBasicGetFriendListEntryCount) { std::lock_guard g(pals.lock); st32(P(A(0)), (u32)pals_list(false).size()); RET(OK); }
NET(sceNpBasicGetBlockListEntryCount) { std::lock_guard g(pals.lock); st32(P(A(0)), (u32)pals_list(true).size()); RET(OK); }
NET(sceNpBasicGetFriendListEntry) { entry(ctx, false); }
NET(sceNpBasicGetBlockListEntry) { entry(ctx, true); }
NET(sceNpBasicGetFriendPresenceByIndex) { // (index, {NP ID, online name[52], picture's address[128]}*, presence*, options): the presence says offline, the server knows better
    std::lock_guard g(pals.lock); const auto& l = pals_list(false); if (A32(0) >= l.size() || !A32(1)) RET(NP_INVALID); const std::string& name = l[A32(0)].name;
    memset(P(A(1)), 0, 216); put_npid(A32(1), name.c_str()); memcpy(P(A(1) + 36), name.data(), name.size()); if (A32(2)) st32(P(A(2)), 0); RET(OK);
}
NET(sceNpBasicGetEvent) { // (event*, from*, data*, size*)
    { u32 kind; std::string from; if (kz3_people_event(kind, &from, true)) { st32(P(A(0)), kind); if (A32(1)) { memset(P(A(1)), 0, 216); memcpy(P(A(1)), from.data(), std::min<size_t>(from.size(), 16)); memcpy(P(A(1) + 36), from.data(), std::min<size_t>(from.size(), 16)); } if (A32(3)) st32(P(A(3)), 0); RET(OK); } }
    std::lock_guard g(pals.lock); if (pals.events.empty()) RET(NP_NO_EVENT); st32(P(A(0)), pals.events.front()); pals.events.erase(pals.events.begin()); if (A32(1)) memset(P(A(1)), 0, 216); if (A32(3)) st32(P(A(3)), 0); RET(OK); }
NET(sceNpBasicAddFriend) { const std::string name = npid_name(A32(0)); changed(ctx, "the game adds a friend", name, friends_add(fs_user_root(), name)); } // (NP ID*, text*, container)
NET(sceNpBasicAddBlockListEntry) { const std::string name = npid_name(A32(0)); changed(ctx, "the game blocks", name, friends_block(fs_user_root(), name)); }
static void met(u32 a, u32 count) { std::vector<std::pair<std::string, std::string>> all; for (u32 i = 0; i < std::min(count, 64u); i++) { const std::string name = npid_name(a + i * 36); if (name.empty() || name == mine().name) continue; all.push_back({ name, "" }); SAY("met %s", name.c_str()); } if (const std::string wrong = friends_met(fs_user_root(), all); !wrong.empty()) SAY("met: %s", wrong.c_str()); }
NET(sceNpBasicAddPlayersHistory) { met(A32(0), 1); RET(OK); }
NET(sceNpBasicAddPlayersHistoryAsync) { met(A32(0), A32(1)); if (A32(3)) st32(P(A(3)), 0); RET(OK); } // request number: 0, nothing pending. The game (0x4D0550) stays online until an event ends any other
static void pals_callback(PPUContext& ctx) { // every two seconds; the handler only notes that there is an event, which the game then fetches
    u32 fn, arg, event; { std::lock_guard g(pals.lock); if (!pals.handler) return; if (GetTickCount64() >= pals.look) { pals.look = GetTickCount64() + 2000; pals_look(); }
    if (kz3_people_event(event, nullptr, false)) { fn = pals.handler; arg = pals.arg; goto tell; }
    if (pals.events.empty()) return; fn = pals.handler; arg = pals.arg; event = pals.events.front(); }
tell:
    GuestFrame f(ctx, 16); guest_fn(ctx, fn, event, 0u, 0u, arg);
}
// Two signs, and either is enough: the game's own state,
// and a connection to the server: the game has one from the sign-in on and closes all of them on the way back to the main menu.
bool net_online() {
    if (!on) return false; bool there = false; { std::lock_guard g(lock); for (auto& [id, k] : socks) { sockaddr_in h{}; int l = sizeof h; if (k.type == 1 && !getpeername(k.s, (sockaddr*)&h, &l)) { there = true; break; } } }
    static std::atomic<bool> level{ false }; if (!there && !level) return false; const bool plays = cheats_playing(); if (there) level = plays; else if (!plays) level = false; return there || level; // a match stays one until it ends, also when the server is gone
}
void net_callbacks(PPUContext& ctx) { // from cellSysutilCheckCallback, as on the console
    if (!on) return;
    net_online(); ticket_callback(ctx); pals_callback(ctx); kz3_callbacks(ctx);
}
// Lookup of another player's NP ID by name: it is made from the name alone
static std::atomic<u32> np_id{ 1 };
NET(sceNpLookupCreateTitleCtx) { RET(np_id++); }
NET(sceNpLookupDestroyTitleCtx) { RET(OK); }
NET(sceNpLookupSetTimeout) { RET(OK); }
NET(sceNpLookupCreateTransactionCtx) { RET(np_id++); }
NET(sceNpLookupDestroyTransactionCtx) { RET(OK); }
NET(sceNpLookupAbortTransaction) { RET(OK); }
NET(sceNpLookupNpIdAsync) { char n[17] = {}; memcpy(n, P(A(1)), 16); put_npid(A32(2), n); RET(OK); } // (transaction, name*, NP ID*, priority, option)
NET(sceNpLookupPollAsync) { if (A32(1)) st32(P(A(1)), 0); RET(OK); }

static void arrive(Place* p) { here = p; { std::lock_guard g(who_lock); led.clear(); spoken.clear(); } kz_log("net: the player goes to %s (%s)", p->s.server_name.c_str(), net_server_text(p->s).c_str()); }
void net_go(const NetSettings& s, const std::string& id) {
    for (auto& p : places) if (p->id == id && p->s.name == s.name && p->s.tunnel == s.tunnel && net_server_text(p->s) == net_server_text(s)) { arrive(p.get()); return; }
    if (Place* p = add(s, id)) arrive(p); else kz_log("net: too many servers in one evening"); }
std::string net_at() { Place* p = here; return p ? p->id : ""; }
