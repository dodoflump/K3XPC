// The console's web library (cellHttp), only with online play on (net.cpp). Killzone 2 brought its own, Killzone 3 asks the console: the list of regions, the sign-in at the pages of the
// server (SVO) and what comes at the start and the end of a match are small XML files asked for with it. Written from the names and the parameters of the calls.
// One connection for each request, plain HTTP: the server tells the game an address that begins with http, and outside the home network everything goes through the tunnel (tunnel.h) anyway.
// net_dial makes the connection, so a request reaches the player's server or nothing.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <windows.h>
#include "services.h"
#include "net.h"
#include "kz3_http.h"
#include <algorithm>
#include <map>
#include <memory>
#include <mutex>

// ---- the answer of a server, piece by piece. It is kept whole until the game is done with it
constexpr size_t MOST = 16u << 20; constexpr ULONGLONG LONGEST = 120000; // no page of the game has a tenth of that; milliseconds for a whole answer
static std::string low(std::string s) { for (char& c : s) if (c >= 'A' && c <= 'Z') c += 32; return s; }
const std::string* HttpAnswer::header(const char* name) const { for (auto& [n, v] : headers) if (low(n) == name) return &v; return nullptr; }
bool HttpAnswer::put(const char* d, size_t n) {
    if (state == bad) return false; if (body.size() + raw.size() + n > MOST) { state = bad; return false; } raw.append(d, n);
    while (state == head) { // "HTTP/1.1 200 OK", then the headers up to an empty line. 100 is only "go on"
        const size_t end = raw.find("\r\n\r\n"); if (end == raw.npos) { if (raw.size() > 65536) state = bad; return state != bad; }
        const std::string h = raw.substr(0, end + 2); raw.erase(0, end + 4); headers.clear(); size_t at = h.find("\r\n");
        if (h.compare(0, 5, "HTTP/") || at < 12 || sscanf(h.c_str() + 5, "%*u.%*u %d", &status) != 1 || status < 100 || status > 999) { state = bad; return false; }
        for (at += 2; at < h.size();) { const size_t e = h.find("\r\n", at), c = h.find(':', at); if (c == h.npos || c > e) { state = bad; return false; } size_t v = c + 1; while (v < e && (h[v] == ' ' || h[v] == '\t')) v++; headers.push_back({ h.substr(at, c - at), h.substr(v, e - v) }); at = e + 2; }
        if (status < 200) continue; length = -1;
        if (const std::string* t = header("transfer-encoding"); t && low(*t).find("chunked") != t->npos) state = size_line;
        else if (const std::string* l = header("content-length")) { char* e; length = strtoll(l->c_str(), &e, 10); if (e == l->c_str() || length < 0) { state = bad; return false; } left = (u64)length; state = left ? counted : done; } else state = to_the_end;
        if (none || status == 204 || status == 304) state = done; }
    while (!raw.empty()) switch (state) {
        case to_the_end: body += raw; raw.clear(); break;
        case counted: case chunk: { const size_t k = (size_t)std::min<u64>(left, raw.size()); body.append(raw, 0, k); raw.erase(0, k); left -= k; if (!left) state = state == counted ? done : chunk_end; break; }
        case chunk_end: if (raw.size() < 2) return true; if (raw.compare(0, 2, "\r\n")) { state = bad; return false; } raw.erase(0, 2); state = size_line; break;
        case size_line: { const size_t e = raw.find("\r\n"); if (e == raw.npos) { if (raw.size() > 1024) state = bad; return state != bad; } char* x; left = strtoull(raw.c_str(), &x, 16); if (x == raw.c_str() || left > 1u << 30) { state = bad; return false; } raw.erase(0, e + 2); state = left ? chunk : trailer; break; }
        case trailer: { const size_t e = raw.find("\r\n"); if (e == raw.npos) return true; raw.erase(0, e + 2); if (!e) state = done; break; }
        default: raw.clear(); }
    return true;
}
bool HttpAnswer::end() { if (state == to_the_end) state = done; return state == done; }

// ---- the calls
enum : u32 { ALREADY = 0x80710001, NOT_INIT = 0x80710002, NO_BUFFER = 0x80710004, NO_STRING = 0x80710005, INSUFFICIENT = 0x80710006, INVALID_URI = 0x80710007, BAD_CLIENT = 0x80710010, BAD_TRANS = 0x80710011, NO_REQUEST = 0x80710013, NO_LENGTH = 0x80710017,
    NO_SUCH_HOST = 0x80710201, NET_CONNECT = 0x80710401, NET_SEND = 0x80710501, NET_RECV = 0x80710601, BAD_RESPONSE = 0x80710602 }; // the net errors have the console's group and a number that only the log needs
using Headers = std::vector<std::pair<std::string, std::string>>;
struct Client { std::string agent = "libhttp/3.41"; DWORD wait = 30000; };
struct Trans { std::mutex one; Client c; std::string method, scheme, host, path; u16 port = 80; Headers headers; s64 length = -1; SOCKET s = INVALID_SOCKET; bool sent = false; ULONGLONG since = 0; HttpAnswer a; size_t given = 0; ~Trans() { if (s != INVALID_SOCKET) closesocket(s); } };
static std::mutex lock; static bool on, https_on, cookies_on; static u32 next_id = 1; static std::map<u32, Client> clients; static std::map<u32, std::shared_ptr<Trans>> all;
static std::string text(u32 a, size_t most = 8192) { return a ? std::string((const char*)P(a), strnlen((const char*)P(a), most)) : std::string(); }
static bool plain(const std::string& s) { return std::all_of(s.begin(), s.end(), [](char c) { return (u8)c >= 32 && c != 127; }); } // no line of its own can be slipped into the request
static std::shared_ptr<Trans> of(u32 id) { std::lock_guard g(lock); auto i = all.find(id); return i == all.end() ? nullptr : i->second; }
struct HttpReg { HttpReg(const char* n, ImportFn f) { net_import(n, f); } };
#define HTTP(name) static void h_##name(PPUContext& ctx, u8* base); static HttpReg hreg_##name(#name, h_##name); static void h_##name(PPUContext& ctx, [[maybe_unused]] u8* base)
#define CLIENT std::lock_guard g(lock); auto i = clients.find(A32(0)); if (!on) RET(NOT_INIT); if (i == clients.end()) RET(BAD_CLIENT); Client& c = i->second
#define TRANS auto t = of(A32(0)); if (!t) RET(on ? BAD_TRANS : NOT_INIT); std::lock_guard g(t->one)
HTTP(cellHttpInit) { std::lock_guard g(lock); if (on) RET(ALREADY); on = true; RET(OK); }
HTTP(cellHttpEnd) { std::lock_guard g(lock); if (!on) RET(NOT_INIT); on = false; clients.clear(); all.clear(); RET(OK); }
HTTP(cellHttpsInit) { std::lock_guard g(lock); if (https_on) RET(ALREADY); https_on = true; RET(OK); } // (count, certificates*): none is used
HTTP(cellHttpsEnd) { std::lock_guard g(lock); if (!https_on) RET(NOT_INIT); https_on = false; RET(OK); }
HTTP(cellHttpInitCookie) { std::lock_guard g(lock); if (cookies_on) RET(ALREADY); cookies_on = true; RET(OK); } // the server gives none
HTTP(cellHttpEndCookie) { std::lock_guard g(lock); if (!cookies_on) RET(NOT_INIT); cookies_on = false; RET(OK); }
HTTP(cellHttpCreateClient) { std::lock_guard g(lock); if (!on) RET(NOT_INIT); if (!A32(0)) RET(NO_BUFFER); clients[next_id] = {}; st32(P(A(0)), next_id++); RET(OK); }
HTTP(cellHttpDestroyClient) { std::lock_guard g(lock); if (!on) RET(NOT_INIT); RET(clients.erase(A32(0)) ? OK : BAD_CLIENT); }
HTTP(cellHttpClientSetUserAgent) { CLIENT; if (!A32(1)) RET(NO_STRING); const std::string s = text(A32(1), 512); if (plain(s)) c.agent = s; RET(OK); }
HTTP(cellHttpClientSetCookieStatus) { CLIENT; (void)c; RET(OK); }
HTTP(cellHttpClientSetAutoRedirect) { CLIENT; (void)c; RET(OK); } // an address that leads elsewhere is never followed: there is one server
HTTP(cellHttpClientSetSslCallback) { CLIENT; (void)c; RET(OK); }
HTTP(cellHttpClientSetPipeline) { CLIENT; (void)c; RET(OK); }
HTTP(cellHttpClientSetAutoAuthentication) { CLIENT; (void)c; RET(OK); }
HTTP(cellHttpClientSetResponseBufferMax) { CLIENT; (void)c; RET(OK); }
HTTP(cellHttpCookieImportWithClientId) { RET(OK); }                                                              // (buffer*, size, client)
HTTP(cellHttpCookieExportWithClientId) { if (A32(2)) st32(P(A(2)), 0); RET(OK); }                                // (buffer*, size, u32* used, client): none
HTTP(cellHttpClientSetRecvTimeout) { CLIENT; const s64 us = (s64)A(1); c.wait = us > 0 ? (DWORD)std::clamp<s64>(us / 1000, 1000, 120000) : 30000; RET(OK); }
HTTP(cellHttpCreateTransaction) { // (number*, client, method, {scheme, host, user, password, path, u32 port, u32}*)
    std::lock_guard g(lock); if (!on) RET(NOT_INIT); auto i = clients.find(A32(1)); if (i == clients.end()) RET(BAD_CLIENT); const u32 u = A32(3); if (!A32(0)) RET(NO_BUFFER); if (!A32(2)) RET(NO_STRING); if (!u || !ld32(P(u + 4))) RET(INVALID_URI);
    auto t = std::make_shared<Trans>(); t->c = i->second; t->method = text(A32(2), 16); t->scheme = low(text(ld32(P(u)), 16)); t->host = text(ld32(P(u + 4)), 256); t->path = text(ld32(P(u + 16))); const u32 port = ld32(P(u + 20)); t->port = port && port < 65536 ? (u16)port : t->scheme == "https" ? 443 : 80;
    if (t->path.empty() || t->path[0] != '/') t->path = "/" + t->path; if (t->host.empty() || !plain(t->host) || !plain(t->path) || !plain(t->method) || (t->path + t->method + t->host).find(' ') != std::string::npos) RET(INVALID_URI);
    kz_log("http: %s %s://%s:%u%s", t->method.c_str(), t->scheme.c_str(), t->host.c_str(), t->port, t->path.substr(0, t->path.find('?')).c_str()); all[next_id] = t; st32(P(A(0)), next_id++); RET(OK); // what stands behind the ? is the player's
}
HTTP(cellHttpDestroyTransaction) { std::lock_guard g(lock); if (!on) RET(NOT_INIT); RET(all.erase(A32(0)) ? OK : BAD_TRANS); }
HTTP(cellHttpRequestSetContentLength) { TRANS; t->length = (s64)A(1); RET(OK); }
HTTP(cellHttpRequestSetHeader) { TRANS; if (!A32(1)) RET(NO_BUFFER); const std::string n = text(ld32(P(A(1))), 256), v = text(ld32(P(A(1) + 4))); if (n.empty() || !plain(n) || !plain(v)) RET(0x80710008);
    for (auto& h : t->headers) if (low(h.first) == low(n)) { h.second = v; RET(OK); } t->headers.push_back({ n, v }); RET(OK); }
static bool push(Trans& t, const char* d, size_t n) { while (n) { const int r = ::send(t.s, d, (int)std::min<size_t>(n, 1 << 20), 0); if (r <= 0) return false; d += r; n -= r; } return true; }
static Headers request_headers(const Trans& t) { // the ones the console adds, unless the game has set them itself
    Headers h = t.headers; auto has = [&](const char* n) { return std::any_of(h.begin(), h.end(), [&](auto& x) { return low(x.first) == n; }); };
    if (!has("host")) h.insert(h.begin(), { "Host", t.host + (t.port == 80 ? "" : ":" + std::to_string(t.port)) }); if (!has("user-agent")) h.push_back({ "User-Agent", t.c.agent }); std::erase_if(h, [](auto& x) { return low(x.first) == "connection"; }); h.push_back({ "Connection", "close" });
    if (t.length >= 0 && !has("content-length")) h.push_back({ "Content-Length", std::to_string(t.length) }); return h; }
static u32 open(Trans& t, u32 size) { // the connection and all that stands before the body
    if (t.scheme != "http") { kz_log("http: %s is not for this server: it has to give its address with http", t.scheme.c_str()); return NET_CONNECT; }
    std::string wrong; t.s = (SOCKET)net_dial(t.host, t.port, wrong); if (t.s == INVALID_SOCKET) { kz_log("http: %s", wrong.c_str()); return NET_CONNECT; }
    ::setsockopt(t.s, SOL_SOCKET, SO_RCVTIMEO, (char*)&t.c.wait, 4); ::setsockopt(t.s, SOL_SOCKET, SO_SNDTIMEO, (char*)&t.c.wait, 4); if (t.length < 0 && (size || t.method == "POST")) t.length = size; t.a.none = t.method == "HEAD";
    std::string h = t.method + " " + t.path + " HTTP/1.1\r\n"; for (auto& [n, v] : request_headers(t)) h += n + ": " + v + "\r\n"; h += "\r\n"; if (!push(t, h.data(), h.size())) return NET_SEND; t.sent = true; t.since = GetTickCount64(); return 0;
}
HTTP(cellHttpSendRequest) { // (number, data*, size, u32* how much went): a body can come in several pieces
    TRANS; const u32 n = A32(1) ? A32(2) : 0; if (A32(3)) st32(P(A(3)), 0); if (!t->sent) if (const u32 e = open(*t, n)) RET(e);
    if (n) { const std::string b((const char*)P(A(1)), n); if (!push(*t, b.data(), n)) RET(NET_SEND); if (A32(3)) st32(P(A(3)), n); } RET(OK);
}
static u32 more(Trans& t) { // one piece of the answer
    if (GetTickCount64() - t.since > LONGEST) { kz_log("http: %s: the answer does not end", t.host.c_str()); return NET_RECV; } char b[16384]; const int r = ::recv(t.s, b, sizeof b, 0); if (r < 0) { kz_log("http: %s: no answer (%d)", t.host.c_str(), WSAGetLastError()); return NET_RECV; }
    if (!r ? !t.a.end() : !t.a.put(b, (size_t)r)) { kz_log("http: %s: %s", t.host.c_str(), r ? "this is no answer of a web server" : "the answer ended too early"); return BAD_RESPONSE; } return 0; }
static u32 head(Trans& t) { if (!t.sent) return NO_REQUEST; const bool first = t.a.state == HttpAnswer::head; while (t.a.state == HttpAnswer::head) if (const u32 e = more(t)) return e; if (first) kz_log("http: %s%s: %d", t.host.c_str(), t.path.substr(0, t.path.find('?')).c_str(), t.a.status); return t.a.state == HttpAnswer::bad ? BAD_RESPONSE : 0; }
void kz3_people_at(const std::string& host, u16 port, const std::string& signed_in); // kz3_people.cpp
HTTP(cellHttpRecvResponse) { // (number, buffer*, size, u32* how much came): 0 is the end
    TRANS; if (!A32(1) || !A32(3)) RET(NO_BUFFER); st32(P(A(3)), 0); if (const u32 e = head(*t)) RET(e); while (t->given == t->a.body.size() && t->a.state != HttpAnswer::done) if (const u32 e = more(*t)) RET(e);
    if (!t->given && t->path.find("/nplogin.do") != std::string::npos) { while (t->a.state != HttpAnswer::done) if (const u32 e = more(*t)) RET(e); kz3_people_at(t->host, t->port, t->a.body); }
    const u32 n = (u32)std::min<size_t>(A32(2), t->a.body.size() - t->given); if (n) memcpy(P(A(1)), t->a.body.data() + t->given, n); t->given += n; if (net_says()) kz_log("http: %u of %zu bytes read", (u32)t->given, t->a.body.size()); st32(P(A(3)), n); RET(OK);
}
HTTP(cellHttpResponseGetStatusCode) { TRANS; if (!A32(1)) RET(NO_BUFFER); if (const u32 e = head(*t)) RET(e); st32(P(A(1)), (u32)t->a.status); RET(OK); }
HTTP(cellHttpResponseGetContentLength) { TRANS; if (!A32(1)) RET(NO_BUFFER); if (const u32 e = head(*t)) RET(e); if (t->a.length < 0) RET(NO_LENGTH); st64(P(A(1)), (u64)t->a.length); RET(OK); }
// (number, {name*, value*}** , u32* count, pool*, size, u32* needed): the table stands at the start of the pool, its texts behind it
static u32 table(PPUContext& ctx, const Headers& h) {
    u32 need = (u32)h.size() * 8; for (auto& [n, v] : h) need += (u32)(n.size() + v.size() + 2); if (A32(5)) st32(P(A(5)), need); const u32 pool = A32(3); if (!pool || !A32(1)) return A32(5) ? (u32)OK : (u32)NO_BUFFER; if (A32(4) < need) return INSUFFICIENT;
    u32 at = pool + (u32)h.size() * 8, e = pool; auto put = [&](const std::string& s) { memcpy(P(at), s.c_str(), s.size() + 1); const u32 r = at; at += (u32)s.size() + 1; return r; }; for (auto& [n, v] : h) { st32(P(e), put(n)); st32(P(e + 4), put(v)); e += 8; }
    st32(P(A(1)), pool); if (A32(2)) st32(P(A(2)), (u32)h.size()); return OK; }
HTTP(cellHttpRequestGetAllHeaders) { TRANS; RET(table(ctx, request_headers(*t))); }
HTTP(cellHttpResponseGetAllHeaders) { TRANS; if (const u32 e = head(*t)) RET(e); RET(table(ctx, t->a.headers)); }
