// See launcher_online.h.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "launcher_online.h"
#include "account.h"
#include "by_system.h"
#include "game_build.h"
#include "invite.h"
#include "join.h"
#include "net_settings.h"
#include "runtime.h"
#include "save_store.h"
#include "server_browse.h"
#include "tunnel.h"
#include "updater.h"
#include <winsock2.h>
#include <windows.h>
#include <shlobj_core.h>
#ifdef _WIN32
#include <shellapi.h>
#include <shobjidl.h>
#else
#include "clip.h"
#endif
#include <algorithm>
#include <atomic>
#include <ctime>
#include <fstream>
#include <future>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <thread>
#include <utility>
namespace fs = std::filesystem;

static fs::path given; // K3XPC.exe <an invitation or an account>, also by dropping it there
static bool is_invite(const fs::path& f) { return !_wcsicmp(f.extension().wstring().c_str(), L".k2invite"); }
#ifndef _WIN32
void launcher_args(int& argc, char** argv) { if (argc != 2 || (!is_invite(argv[1]) && !account_is(argv[1]))) return; std::error_code ec; given = fs::absolute(argv[1], ec); argc = 1; argv[1] = nullptr; }
#else
void launcher_args(int& argc, char** argv) {
    if (argc != 2) return; int n = 0; LPWSTR* w = CommandLineToArgvW(GetCommandLineW(), &n); // Windows' own words: argv loses letters outside the code page
    if (w && n == 2 && (is_invite(w[1]) || account_is(w[1]))) { std::error_code ec; given = fs::absolute(w[1], ec); argc = 1; argv[1] = nullptr; } if (w) LocalFree(w);
}
#endif

namespace {
constexpr uint32_t WHITE = 0xF4F0EB, WARN = 0xFFC24A, GOOD = 0x8FE6A4, BAD = 0xFF9484, SOFT = 0xE8C9BB;
fs::path root;
std::wstring as_is(const std::string& s) { std::wstring w((size_t)MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0), 0); MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), (int)w.size()); return w; }
std::wstring wide(std::string s) { for (size_t at = 0; (at = s.find("K2XPC", at)) != s.npos; at += 5) s[at + 1] = '3'; return as_is(s); } // the files shared with K2XPC speak of it by name
bool there(const fs::path& p) { std::error_code ec; return fs::exists(p, ec); }

// ---- what is chosen. ONLINE is off until a player joins a server, and can be switched off again; then the game opens no connection at all (net.cpp). The servers are in userdata/servers.json, the name
// and its key in userdata/player.cfg, sealed for this Windows user. Before the game starts, both go into userdata/online.cfg, which it reads (KZ_NET)
bool online_on = false; Player me; std::string me_wrong; ServerList added; std::string added_wrong;
std::map<std::string, std::string> names; // the player's name at a server, when it is not the usual one: by the server's id
fs::path user() { return root / "userdata"; }
fs::path servers_file() { return user() / "servers.json"; }
fs::path game_file() { return user() / "online.cfg"; }
const ServerEntry* chosen() { const ServerEntry* e = server_list_find(added, added.use); return e ? e : added.servers.size() == 1 ? &added.servers[0] : nullptr; }
std::string name_at(const std::string& id) { const auto i = names.find(id); return i == names.end() ? me.name : i->second; }
bool unreadable() { return !me_wrong.empty() && there(user() / "player.cfg"); }
void forget_servers();
void online_load() { const ServerList was = added; me = {}; me_wrong.clear(); if (there(user() / "player.cfg")) me_wrong = player_load(user(), me, false); added_wrong = server_list_read(servers_file(), added);
    auto same = [](const ServerEntry& a, const ServerEntry& b) { return a.id == b.id && a.address == b.address && a.tunnel == b.tunnel; }; if (was.use != added.use || !std::equal(was.servers.begin(), was.servers.end(), added.servers.begin(), added.servers.end(), same)) forget_servers(); }
std::string player_named(const std::string& name) { // first use: the key is made
    const std::string old = me.name; std::string w; if (me.key.empty()) if (w = player_load(user(), me); !w.empty()) return w; w = player_rename(user(), me.key, name); me.name = name; /* a second launcher may have chosen another account meanwhile, which stays */ if (!w.empty()) { me.name = old; return w; } me_wrong = player_load(user(), me, false); return me_wrong;
}
// What keeps the game from being played online, in a sentence; empty: nothing
std::string problem() { return !added_wrong.empty() ? added_wrong : added.servers.empty() ? "You have no server yet." : !chosen() ? "No server is chosen yet." : !me_wrong.empty() ? me_wrong : me.name.empty() ? "Choose your name first." : ""; }
// The save has one place for the totals of online matches (rank, kills, ..), and at the sign-in the server puts its own there. BOTZONE and the campaign do not use it, but a save from a PS3 brings what was once earned on
// Sony's servers. So a save is copied before it goes online for the first time: userdata/before_online/<its folder>/PROFILE.DAT. Without the copy nobody goes online. To have it back, it takes the place of the PROFILE.DAT in the save
std::string keep_save() {
    const fs::path from = user() / "dev_hdd0/home/00000001/savedata", to = user() / "before_online"; std::set<std::string> all; std::error_code ec; SaveStore store(from);
    for (fs::directory_iterator i(from, ec), end; !ec && i != end; i.increment(ec)) { std::wstring n = i->path().filename().wstring(); if (n.ends_with(L".new") || n.ends_with(L".old")) n.resize(n.size() - 4); if (n.find(L"-KILLZONE3") != n.npos && std::all_of(n.begin(), n.end(), [](wchar_t c) { return c > 32 && c < 127; })) all.insert(std::string(n.begin(), n.end())); } // .new, .old: a saving that was cut off (recover)
    for (const std::string& n : all) {
        const fs::path kept = to / n / "PROFILE.DAT", half = to / n / "PROFILE.tmp"; if (there(kept)) continue; store.recover(n); const fs::path p = from / n / "PROFILE.DAT"; if (!there(p)) continue;
        std::error_code e; fs::create_directories(to / n, e); if (!e) fs::copy_file(p, half, fs::copy_options::overwrite_existing, e); if (!e && fs::file_size(half, e) != fs::file_size(p, e) && !e) e = std::make_error_code(std::errc::io_error); if (!e) fs::rename(half, kept, e);
        if (e) { kz_log("launcher: %s cannot be copied: %s", n.c_str(), e.message().c_str()); return "Your save could not be copied, which K3XPC does once before it goes online (userdata\\before_online). Does another program use it, or is the disk full?"; } }
    return {}; }
std::string online_prepare() { // the file that the game reads. Empty: done
    if (const std::string w = problem(); !w.empty()) return w; const ServerEntry& e = *chosen(); if (const std::string k = keep_save(); !k.empty()) return k; NetSettings n; if (NetSettings old; there(game_file())) { net_settings_read(game_file(), old); n.log = old.log; n.region = old.region; }
    net_server_set(n, e.address); n.server_name = e.name; n.tunnel = e.tunnel; n.name = name_at(e.id); n.player_key = me.key; n.ca = e.root; n.ca_file = user() / "online_root.der"; const std::string no = "The online settings cannot be saved in K3XPC's userdata folder.";
    { std::ofstream f(n.ca_file, std::ios::binary | std::ios::trunc); f << e.root; if (!f.flush()) return no; } return net_settings_write(game_file(), n) ? "" : no;
}

// ---- the pages
enum class Page { none, home, files, invitation, account, accounts, saved, question }; Page page = Page::none; // none: the game's own
online::Host host; std::wstring message; bool message_good = false; // message: what came of the last button, until the next one
struct Line { std::string id; std::wstring text; }; std::vector<Line> lines; size_t line_at = 0, line_from = 0, line_shown = 0; float line_top = 0; int line_held = -1; // the list on a page
constexpr float LINE = 38, LINE_X0 = 492, LINE_X1 = 1194;
struct Question { std::wstring text, yes; std::function<void()> act; Page from; } question;
Invitation invitation; bool at_start = false; /* it came with the program's start: BACK leads to the game's page */ std::vector<fs::path> files; std::vector<Account> found; std::function<void()> go_on, asked_for; fs::path saved_to; bool asks_account = false;
void tell(const std::string& t, bool good = false) { message = wide(t); message_good = good; }
bool told(const std::string& w) { if (!w.empty()) tell(w); return !w.empty(); }
const Line* line() { return line_at < lines.size() ? &lines[line_at] : nullptr; }
std::wstring when(int64_t t) { const time_t v = (time_t)t; tm x{}; if (localtime_s(&x, &v)) return L"?"; wchar_t b[64]; wcsftime(b, 64, L"%Y-%m-%d %H:%M", &x); return b; }
bool off_screen() { return getenv("KZ_LAUNCHER_SHOTS") != nullptr; } // a test: nothing of it opens on the desktop

// ---- things that take a while, away from the window; what comes of them is told in follow(). Leaving the page forgets one, but not one that changes something at a server: once it is out, only its answer tells what is true
struct Work { std::atomic<bool> over{ false }; bool sure = false; std::function<void()> then; }; std::shared_ptr<Work> work; std::wstring work_words;
template <class T> void begin(const std::wstring& words, std::function<T()> f, std::function<void(T)> then, bool sure = false) {
    auto w = std::make_shared<Work>(); w->sure = sure; auto r = std::make_shared<T>(); w->then = [r, then = std::move(then)] { then(std::move(*r)); }; work = w; work_words = words; std::thread([w, r, f = std::move(f)] { *r = f(); w->over = true; }).detach();
}
ServerRoute server_route(const ServerEntry& e, const StillWanted& wanted = {}) { return e.tunnel.empty() ? ServerRoute() : tunnel_route(e.address, e.tunnel, wanted); }
// How the servers are: asked only while ONLINE is on, each on a thread of its own, every 15 seconds. The page ONLINE asks all of them, the game's page only the chosen one
struct Seen { std::atomic<bool> over{ false }; std::string wrong; ServerInfo info; ULONGLONG at = 0; }; std::map<std::string, std::shared_ptr<Seen>> asking, seen;
// ONLINE off, another server or another way to one, the end of the launcher: a thread that still asks sees the new number, sends nothing more, and its answer goes nowhere. Nothing waits for it
std::atomic<unsigned> round_now{ 0 }; void forget_servers() { round_now++; asking.clear(); seen.clear(); }
void look_around() {
    if (!online_on || (page != Page::home && page != Page::none)) return; const ServerEntry* one = chosen(); for (const ServerEntry& e : added.servers) { if (page == Page::none && &e != one) continue; auto& a = asking[e.id]; if (a || (seen.count(e.id) && GetTickCount64() - seen[e.id]->at < 15000)) continue; a = std::make_shared<Seen>(); std::thread([a, e, wanted = StillWanted([n = round_now.load()] { return round_now == n; })] { a->wrong = server_info(e, a->info, server_route(e, wanted), wanted); a->at = GetTickCount64(); a->over = true; }).detach(); }
}
bool see() { bool news = false; for (auto& [id, a] : asking) if (a && a->over) { seen[id] = std::exchange(a, nullptr); news = true; } return news; }

const Seen* seen_of(const ServerEntry* e) { const auto s = e ? seen.find(e->id) : seen.end(); return s == seen.end() ? nullptr : s->second.get(); }
std::wstring now_words(const ServerInfo& i) { // who is on the chosen server
    if (i.players < 0 || i.players > 4096) return L"the server is on"; /* as in server_browse.cpp: no such server can have that many */ if (!i.players) return L"nobody is online"; std::wstring t = std::to_wstring(i.players) + (i.players == 1 ? L" player online" : L" players online"); if (i.matches >= 0 && i.matches <= 2048) t += L", " + std::to_wstring(i.matches) + (i.matches == 1 ? L" match open" : L" matches open"); return t; }

void find_accounts() { // those this PC keeps, and the files of others. Not the one in use
    found = accounts_kept(); for (Account& a : accounts_saved()) if (std::none_of(found.begin(), found.end(), [&](const Account& b) { return b.p.key == a.p.key; })) found.push_back(std::move(a)); std::erase_if(found, [](const Account& a) { return a.p.key == me.key; }); }
void fill_lines() {
    const std::string keep = line() ? line()->id : chosen() ? chosen()->id : ""; lines.clear(); const std::wstring dot = L"   \x00B7   ";
    if (page == Page::home) for (auto& e : added.servers) { std::wstring t = wide(e.name); if (t.size() > 28) t = t.substr(0, 27) + L"\x2026"; const auto s = seen.find(e.id);
        if (online_on) { if (s == seen.end()) t += dot + L"looking\x2026"; else if (!s->second->wrong.empty()) t += dot + (s->second->info.version ? L"another version" : L"no answer"); else { const int p = s->second->info.players; t += dot + (p < 0 ? L"is on" : p == 0 ? L"nobody online" : p == 1 ? L"1 player online" : std::to_wstring(p) + L" players online"); } }
        if (chosen() && e.id == chosen()->id) t = L"\x2713  " + t; lines.push_back({ e.id, t }); }
    if (page == Page::files) for (auto& f : files) lines.push_back({ std::to_string(lines.size()), f.filename().wstring() + dot + f.parent_path().filename().wstring() });
    if (page == Page::accounts) { find_accounts(); for (auto& a : found) lines.push_back({ a.p.mark, wide(a.p.name) + dot + (a.file.empty() ? L"used on this PC until " : L"saved ") + when(a.time) + dot + wide(a.p.mark) }); }
    line_at = 0; for (size_t k = 0; k < lines.size(); k++) if (lines[k].id == keep) line_at = k;
}
std::string copied(); void see_link(); void look_for_server();
void go(Page p, const wchar_t* choose = L"") { const bool other = p != page; page = p; if (p != Page::accounts) go_on = nullptr; if (other) { lines.clear(); line_at = 0; } if (p != Page::none) { online_load(); fill_lines(); look_around(); see_link(); } if (p == Page::home && other) look_for_server(); host.refresh(choose); }
void ask_first(const std::wstring& text, const std::wstring& yes, std::function<void()> act) { question = { text, yes, std::move(act), page }; page = Page::question; host.refresh(L"NO"); }
void type(entry::Ask a, bool first_name) { asks_account = first_name; a.cancel = [] { host.refresh(L""); }; auto d = std::move(a.done); a.done = [d](const std::string& s) { d(s); if (!entry::on()) host.refresh(L""); }; entry::open(std::move(a)); host.refresh(L""); }

// ---- who plays
void name_here(const std::string& name) { // at the servers that know the player already the old name goes on
    const std::string was = me.name; if (told(player_named(name))) return; account_keep(me); if (!was.empty() && was != name) { for (auto& e : added.servers) names.emplace(e.id, was); host.save(); } }
void ask_name(std::function<void()> then, const std::string& why = "") {
    asked_for = then; static const std::string some = "Player-" + std::to_string(1000 + GetTickCount64() % 9000); const bool first = me.name.empty(); // not the name in Windows: the others see it
    type({ .prompt = L"YOUR NAME ONLINE", .hint = first ? L"Take this one or type your own: 3 to 16 letters, digits, - or _. The other players see it. There is no password: this PC keeps your account." : L"3 to 16 letters, digits, - or _. The other players see it.", .value = wide(first ? some : me.name), .limit = 16, .why = why, .suggested = first, .problem = net_name_problem, .done = [then](const std::string& s) { message.clear(); name_here(s); if (message.empty() && then) then(); } }, first);
}
void choose_account(std::function<void()> then) { go(Page::accounts); if (then) go_on = [then] { go(invitation.entry.id.empty() ? Page::home : Page::invitation); then(); }; }
void named(std::function<void()> then) { // whoever has an account that can be used here is not made a new player without a word
    if (me_wrong.empty() && !me.name.empty() && !me.key.empty()) then(); else if (unreadable() || (me_wrong.empty() && !accounts_kept().empty())) choose_account(then); else if (!told(me_wrong)) ask_name(then); else host.refresh(L"");
}
void have_account() { if (const auto f = std::exchange(go_on, nullptr)) f(); else go(Page::account); }
void take_account(const Player& p) {
    if (me_wrong.empty() && !me.key.empty()) account_keep(me); const auto kept = accounts_kept(); if (there(user() / "player.cfg") && std::none_of(kept.begin(), kept.end(), [](const Account& a) { return a.p.key == me.key; })) if (told(player_aside(user()))) return;
    const auto then = go_on; if (told(player_save(user(), p))) return; names.clear(); host.save(); online_load(); account_keep(me); tell("You are " + me.name + " now.", true); go_on = then; have_account(); }
void use_account(const Player& p, bool file) { // file: it may be from somebody else, who then has the account too
    const std::wstring to = wide(p.name), who = L"? Use only a file that you saved yourself: whoever gave it to you plays with this account too."; if (me.name.empty() && !file) { take_account(p); return; } const auto then = go_on;
    ask_first(me.name.empty() ? L"Go on as " + to + who : L"You are " + wide(me.name) + L" now. Go on as " + to + (file ? who : L"? The other account stays on this PC, and you can choose it here again."), L"USE THIS ACCOUNT", [p, then] { go_on = then; take_account(p); }); }
void open_account(const fs::path& f) {
    if (f.empty()) return; Player p; const std::string w = account_read(f, p); const auto then = go_on; if (!w.empty()) { go(Page::accounts); go_on = then; tell(w); return; } if (page != Page::accounts) { go(Page::accounts); go_on = then; }
    if (p.key != me.key) { use_account(p, true); return; } go_on = nullptr; go(Page::account); tell("This is the account you have already.", true); }
void new_player() {
    const auto then = go_on; auto name = [then] { go_on = then; ask_name([] { have_account(); }); }; if (!unreadable()) { name(); return; }
    ask_first(L"Start as a new player? The file of the other account stays here, as player.old.cfg. Its name and points at servers do not come to the new player.", L"NEW PLAYER", [name] { if (told(player_aside(user()))) return; std::error_code ec; fs::remove(user() / "player.cfg", ec); fs::remove(game_file(), ec); online_load(); me = {}; name(); }); }

// ---- files to open and to save: Windows' own dialogs, on Linux the launcher's page
#ifdef _WIN32
fs::path dialog(const CLSID& kind, const wchar_t* title, const wchar_t* what, const wchar_t* kinds, const std::wstring& name = L"") {
    if (off_screen()) return {}; IFileDialog* d = nullptr; if (FAILED(CoCreateInstance(kind, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d)))) return {}; const COMDLG_FILTERSPEC k[] = { { what, kinds }, { L"All files", L"*.*" } }; d->SetFileTypes(name.empty() ? 2 : 1, k); d->SetTitle(title); if (!name.empty()) { d->SetDefaultExtension(kinds + 2); d->SetFileName(name.c_str()); }
    fs::path f; IShellItem* r = nullptr; wchar_t* p = nullptr; if (SUCCEEDED(d->Show((HWND)host.window)) && SUCCEEDED(d->GetResult(&r)) && SUCCEEDED(r->GetDisplayName(SIGDN_FILESYSPATH, &p))) f = p; if (p) CoTaskMemFree(p); if (r) r->Release(); d->Release(); return f; }
void show_file(const fs::path& f) { if (!off_screen()) ShellExecuteW(nullptr, L"open", L"explorer.exe", (L"/select,\"" + f.wstring() + L"\"").c_str(), nullptr, SW_SHOWNORMAL); }
fs::path pick_file(const wchar_t* title, const wchar_t* what, const wchar_t* kinds) { return dialog(CLSID_FileOpenDialog, title, what, kinds); }
fs::path pick_place(const std::wstring& name) { return dialog(CLSID_FileSaveDialog, L"SAVE MY ACCOUNT", L"Account", L"*.k2account", name); }
#else
void show_file(const fs::path& f) { if (host.show) host.show(f); }
fs::path pick_file(const wchar_t* title, const wchar_t*, const wchar_t* kinds) { return host.pick ? host.pick(title, kinds) : fs::path(); }
fs::path pick_place(const std::wstring& name) { const fs::path f = host.place ? host.place(L"SAVE MY ACCOUNT", name) : fs::path(); return f.empty() ? f : account_free(f, me); } // only the folder is chosen, so nobody is asked about a file that is there
#endif
void save_account(fs::path f) {
    if (told(me_wrong) || f.empty()) return; std::error_code ec; const fs::path in = fs::weakly_canonical(f, ec), own = fs::weakly_canonical(root, ec); if (std::mismatch(own.begin(), own.end(), in.begin(), in.end()).first == own.end()) { tell("Choose a place outside K3XPC's folder. That folder is passed on to others, and your account would go with it."); return; }
    if (told(account_write(f, me))) return; me.saved = time(nullptr); if (told(player_save(user(), me))) return; account_keep(me); saved_to = f; go(Page::saved); tell("Your account is saved.", true); }

// ---- invitations, for the one who gets one: a link, or the same as a file
void find_files() { // where a browser or a chat program puts them
    std::vector<std::pair<fs::file_time_type, fs::path>> v; std::vector<fs::path> in{ root / "invitations" }; for (const KNOWNFOLDERID& id : { FOLDERID_Downloads, FOLDERID_Desktop }) { wchar_t* p = nullptr; if (!off_screen() && SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &p))) in.push_back(p); CoTaskMemFree(p); }
    for (const fs::path& p : in) { std::error_code ec; for (fs::directory_iterator i(p, ec), end; !ec && i != end; i.increment(ec)) if (std::error_code e; is_invite(i->path()) && i->is_regular_file(e)) v.push_back({ i->last_write_time(e), i->path() }); }
    std::sort(v.begin(), v.end(), [](auto& a, auto& b) { return a.first > b.first; }); files.clear(); for (auto& [t, f] : v) if (files.size() < 20) files.push_back(f); }
void open_invite(const fs::path& f) {
    if (f.empty()) return; std::string w = invite_read(f, invitation); if (w.empty() && invitation.version != 1) { go(Page::invitation); message.clear(); return; }
    invitation = {}; go(Page::home); tell(w.empty() ? "This is an older kind of invitation, which K3XPC does not know. Ask the host for a link." : w); }
#ifndef _WIN32
std::string copied() { std::string s; if (const char* f = getenv("KZ_LAUNCHER_CLIP")) { std::ifstream i(f, std::ios::binary); s.resize(16384); i.read(s.data(), (std::streamsize)s.size()); s.resize((size_t)i.gcount()); return s; } s = clip_read(); if (s.size() > 16384) s.resize(16384); return s; }
#else
std::string copied() { // KZ_LAUNCHER_CLIP=<file> stands for the clipboard in tests; a launcher that draws off screen leaves the real one alone
    std::string s; if (const wchar_t* f = _wgetenv(L"KZ_LAUNCHER_CLIP")) { std::ifstream i(f, std::ios::binary); s.resize(16384); i.read(s.data(), (std::streamsize)s.size()); s.resize((size_t)i.gcount()); return s; } if (off_screen() || !OpenClipboard((HWND)host.window)) return s;
    if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) if (auto* t = (const wchar_t*)GlobalLock(h)) { const size_t most = std::min<size_t>(GlobalSize(h) / sizeof(wchar_t), 16384); for (size_t n = 0; n < most && t[n]; n++) s += t[n] < 128 ? (char)t[n] : '?'; GlobalUnlock(h); } CloseClipboard(); return s; }
#endif
InviteLink link_seen, link_here; // the last one that was opened: it does not come up by itself again; one that lies copied now
void see_link() { InviteLink l; link_here = page == Page::home && !work && invite_link_find(copied(), l) && !(l == link_seen) ? l : InviteLink{}; }
struct Found { std::string wrong; Invitation i; };
std::optional<Invitation> offer; std::atomic<bool> public_there{ true }; // a public server that answers, for a player without one; there is one on the list
Found ask_link(const InviteLink& l) { // who is there? Only the one with the link's key gets an answer through
    Found g; ServerInfo i; g.wrong = server_look(l.address, g.i.entry, i, tunnel_route(l.address, l.tunnel)); if (g.wrong.empty() && g.i.entry.tunnel != l.tunnel) g.wrong = "What answers at this address is not the server it says it is.";
    if (g.wrong.empty() && l.code.empty() && !g.i.entry.open) g.wrong = "This server lets in only invited players. Ask its host for an invitation."; g.i.code = l.code; return g; }
void open_link(const InviteLink& l) {
    link_seen = l; link_here = {}; go(Page::home); begin<Found>(L"Looking for the server\x2026", [l] { return ask_link(l); }, [](Found g) { if (told(g.wrong)) { host.refresh(L""); return; } invitation = g.i; go(Page::invitation); }); host.refresh(L""); }
// Who has no server yet need not look for one: the first public server that answers is offered (online/server.txt of the project, server_browse.h). Only then, and only from the page ONLINE, is the list asked for
Found ask_public() { // all at once, so that one that is off holds up nobody: the first in the list of those that answer soon, or whoever answers later
    std::vector<std::future<Found>> all; for (const InviteLink& l : public_links(user())) all.push_back(std::async(std::launch::async, ask_link, l)); public_there = !all.empty(); if (all.empty()) return {}; std::vector<Found> got(all.size()); const ULONGLONG from = GetTickCount64();
    for (size_t left = all.size(); left; Sleep(20)) { const Found* best = nullptr; for (size_t i = 0; i < all.size(); i++) { if (all[i].valid() && all[i].wait_for(std::chrono::seconds(0)) == std::future_status::ready) { got[i] = all[i].get(); left--; } if (!best && !all[i].valid() && got[i].wrong.empty()) best = &got[i]; }
        if (best && (!left || GetTickCount64() - from > 1500)) { const Found f = *best; std::thread([rest = std::move(all)] {}).detach(); return f; } }
    return { "No public server answers now. Try again later. The campaign and BOTZONE work without it." }; }
struct Look { std::atomic<bool> over{ false }; Found f; }; std::shared_ptr<Look> look; // away from the window, and told in follow()
bool newcomer() { return added_wrong.empty() && added.servers.empty() && added.skipped.empty(); }
void look_for_server() { if (look || offer || !newcomer()) return; look = std::make_shared<Look>(); std::thread([k = look] { k->f = ask_public(); k->over = true; }).detach(); }
void accept_invite() {
    named([] { struct Got { std::string wrong; JoinAnswer a; }; const Invitation i = invitation; const std::string name = me.name, key = me.key;
        begin<Got>(L"Asking the server\x2026", [i, name, key] { Got g; g.wrong = server_join(i.entry, i.code, name, key, &g.a, server_route(i.entry)); return g; }, [i](Got g) {
            if (g.a.why == Join::name_taken || g.a.why == Join::bad_name) { tell(g.wrong); ask_name([] { accept_invite(); }, g.wrong); return; } if (!g.wrong.empty() && g.a.why != Join::has_name) { tell(g.wrong); host.refresh(L""); return; }
            if (g.a.why == Join::has_name && !g.a.name.empty() && g.a.name != me.name) names[i.entry.id] = g.a.name; else names.erase(i.entry.id); // this key is there already, under that name
            ServerList l; std::string w = server_list_read(servers_file(), l); if (w.empty()) w = server_list_put(l, i.entry); l.use = i.entry.id; if (w.empty()) w = server_list_write(servers_file(), l); invitation = {}; at_start = false; if (!w.empty()) { go(Page::home); tell(w); return; }
            online_on = true; host.save(); online_load(); go(Page::none, L"PLAY"); tell(host.ready() ? "You are in. Press PLAY, then choose MULTIPLAYER in the game." : "You are in. When the game is ready, press PLAY and choose MULTIPLAYER in the game.", true); }, true); host.refresh(L""); });
}
}

namespace online {
bool key(const std::string& k, const std::string& v) {
    if (k == "online") online_on = v == "1"; else if (k == "online_name") { if (const size_t s = v.find(' '); s == 16 && net_name_problem(v.substr(17)).empty()) names[v.substr(0, 16)] = v.substr(17); } else return false; return true; }
void keys(std::ostream& f) { if (online_on) f << "online 1\n"; for (auto& [id, n] : names) f << "online_name " << id << " " << n << "\n"; }
void load() { root = game_install_root(); if (const std::string v = updater_own_version(); !v.empty()) client_says = "K3XPC " + v; online_load(); if (is_invite(given)) { if (const std::string w = invite_read(given, invitation); w.empty() && invitation.version != 1) page = Page::invitation; else { tell(w.empty() ? "Ask the host for a link." : w); page = Page::home; } at_start = true; } }
bool direct() { if (page != Page::none || !given.empty()) return false; if (!online_on) return true; if (const std::string w = online_prepare(); !w.empty()) { tell(w); page = Page::home; return false; } return true; }
LaunchChoice finish(LaunchChoice c) { if (c.play && online_on && !getenv("KZ_NET")) _wputenv_s(L"KZ_NET", game_file().c_str()); return c; }

void attach(Host h) { host = std::move(h); if (me_wrong.empty() && !me.key.empty()) account_keep(me); if (account_is(given)) open_account(std::exchange(given, {})); if (page != Page::none) fill_lines(); }
void detach() { forget_servers(); work.reset(); entry::close(); }
bool open() { return page != Page::none || entry::on(); }
void play() {
    if (!online_on) { host.start(); return; } if (!added.servers.empty() && chosen() && (me.name.empty() || unreadable())) { named([] { play(); }); return; }
    if (const std::string w = online_prepare(); !w.empty()) { go(Page::home); tell(w); return; } host.start(); }
void main_button(const Add& add) { add(L"ONLINE", [] { message.clear(); go(Page::home); }); }
int buttons(const Add& add, const std::wstring& keep) {
    if (page == Page::none && !entry::on() && !work) return -1; int n = 0, focus = -1; static int pressed = 0; static Page of = Page::none; if (page != of) pressed = 0; of = page; // a button that changed its label keeps the focus by its place
    auto put = [&](const std::wstring& l, std::function<void()> f) { if (l == keep) focus = n; add(l, [f = std::move(f), at = n] { pressed = at; message.clear(); f(); }); n++; }; auto leave = [&] { put(L"BACK", [] { back(); }); }; const Line* l = line(); const std::string id = l ? l->id : "";
    if (entry::on()) { add(L"DONE", [] { entry::accept(); }); add(L"CANCEL", [] { entry::cancel(); }); if (asks_account) add(L"I HAVE AN ACCOUNT", [] { entry::close(); if (page == Page::accounts) host.refresh(L""); else choose_account(std::exchange(asked_for, nullptr)); }); return entry::keys_chosen() ? -2 : keep == L"CANCEL" ? 1 : asks_account && keep == L"I HAVE AN ACCOUNT" ? 2 : 0; }
    if (work) { if (work->sure) put(L"PLEASE WAIT", [] {}); else put(L"CANCEL", [] { back(); }); return 0; }
    switch (page) {
    case Page::question: put(L"NO", [] { go(question.from); }); put(question.yes, [] { const auto f = question.act; page = question.from; f(); }); break;
    case Page::home:
        if (l) put(L"PLAY HERE", [id] { if (added.use != id) forget_servers(); added.use = id; if (told(server_list_write(servers_file(), added))) return; online_on = true; host.save(); if (!host.ready()) { go(Page::none); return; } play(); });
        if (!l && offer && newcomer()) put(L"JOIN", [] { if (!offer) return; invitation = *offer; go(Page::invitation); });
        put(L"OPEN INVITATION", [] { if (InviteLink c; invite_link_find(copied(), c) && !(c == link_seen)) { open_link(c); return; } find_files(); go(Page::files); });
        if (!added.servers.empty() || online_on) put(online_on ? L"ONLINE PLAY: ON" : L"ONLINE PLAY: OFF", [] { online_on = !online_on; forget_servers(); host.save(); go(Page::home); });
        put(L"MY ACCOUNT", [] { if (unreadable()) choose_account(nullptr); else go(Page::account); });
        if (l) put(L"REMOVE SERVER", [id] { ask_first(L"Take this server off your list? To come back you need an invitation again.", L"REMOVE", [id] { ServerList s; std::string w = server_list_read(servers_file(), s); if (w.empty()) { server_list_remove(s, id); w = server_list_write(servers_file(), s); } names.erase(id); if (w.empty() && s.servers.empty()) online_on = false; host.save(); go(Page::home); told(w); }); });
        leave(); break;
    case Page::files: put(L"PASTE LINK", [] { paste(); }); if (l) put(L"OPEN FILE", [] { open_invite(files[line_at]); }); put(L"OTHER FILE\x2026", [] { open_invite(pick_file(L"Open an invitation", L"Invitations", L"*.k2invite")); }); leave(); break;
    case Page::invitation: put(L"JOIN", [] { accept_invite(); }); if (!me.name.empty() && added.servers.empty()) put(L"CHANGE MY NAME", [] { ask_name(nullptr); }); put(L"NOT NOW", [] { back(); }); break;
    case Page::account: if (me.name.empty()) put(L"CHOOSE A NAME", [] { ask_name([] { go(Page::account); }); }); else put(L"SAVE MY ACCOUNT", [] { const fs::path f = account_file(me); save_account(f.empty() ? pick_place(account_name(me)) : f); }); put(me.name.empty() ? L"I HAVE AN ACCOUNT" : L"USE ANOTHER ACCOUNT", [] { choose_account(nullptr); }); leave(); break;
    case Page::accounts: if (l) put(L"USE THIS ACCOUNT", [] { if (line_at < found.size()) use_account(Player(found[line_at].p), !found[line_at].file.empty()); }); put(L"OTHER FILE\x2026", [] { open_account(pick_file(L"Open your account", L"Account", L"*.k2account")); }); if (me.name.empty()) put(L"NEW PLAYER", [] { new_player(); }); leave(); break;
    case Page::saved: if (BY_SYSTEM(true, (bool)host.show)) put(L"SHOW FILE", [] { show_file(saved_to); }); put(L"SAVE ELSEWHERE\x2026", [] { save_account(pick_place(saved_to.filename().wstring())); }); leave(); break;
    default: break;
    }
    return focus >= 0 ? focus : std::min(pressed, n - 1);
}
bool back() {
    if (entry::on()) { entry::cancel(); return true; } if (work) { if (!work->sure) { work.reset(); host.refresh(L""); } return true; } message.clear();
    switch (page) { case Page::none: return false; case Page::home: at_start = false; go(Page::none, L"ONLINE"); break; case Page::question: go(question.from); break; case Page::saved: go(Page::account); break; case Page::account: go(Page::home, L"MY ACCOUNT"); break;
    case Page::accounts: go_on = nullptr; go(!invitation.entry.id.empty() ? Page::invitation : Page::home); break; case Page::invitation: invitation = {}; go(std::exchange(at_start, false) ? Page::none : Page::home); break; default: go(Page::home, L"OPEN INVITATION"); } return true; }
bool list() { return !entry::on() && lines.size() > 1 && page != Page::none && page != Page::question && page != Page::invitation && !work; }
const wchar_t* title() {
    if (entry::on() && page == Page::none) return L"ONLINE"; switch (page) { case Page::files: return L"OPEN AN INVITATION"; case Page::invitation: return L"JOIN THIS SERVER?"; case Page::account: return L"MY ACCOUNT"; case Page::accounts: return L"CHOOSE YOUR ACCOUNT"; case Page::saved: return L"YOUR ACCOUNT IS SAVED"; case Page::question: return L"ARE YOU SURE?"; default: return L"ONLINE"; } }
const wchar_t* back_word() { return work && work->sure ? L"WAIT" : work || entry::on() ? L"CANCEL" : open() ? L"BACK" : L"QUIT"; }
bool steer(int d) { if (!list()) return false; const size_t to = d < 0 ? line_at - (line_at > 0) : std::min(lines.size() - 1, line_at + 1); if (to != line_at) { line_at = to; host.refresh(L""); } return true; }
bool click(float x, float y, bool down) {
    if (entry::on()) return entry::click(x, y, down); if (lines.empty() || !line_shown || page == Page::none || page == Page::question || x < LINE_X0 || x >= LINE_X1 || y < line_top || y >= line_top + line_shown * LINE) { line_held = -1; return false; }
    const int k = (int)(line_from + (size_t)((y - line_top) / LINE)); if (down) line_held = k; else if (std::exchange(line_held, -1) == k && k < (int)lines.size()) { line_at = (size_t)k; host.refresh(L""); } return true; }
void drop(const fs::path& f) { if (work) return; if (entry::on()) entry::close(); if (is_invite(f)) open_invite(f); else if (account_is(f)) open_account(f); else { host.refresh(L""); tell("That is not an invitation (.k2invite)."); } }
bool paste() {
    if (work) return true; InviteLink l; if (invite_link_find(copied(), l)) { if (entry::on()) entry::close(); open_link(l); return true; } if (entry::on()) return false;
    if (page == Page::none) host.refresh(L""); else { find_files(); go(Page::files); } tell("What you copied is not an invitation link."); return true; }
void focus() { if (page == Page::home && !entry::on()) see_link(); }
void follow() {
    if (work && work->over) { const auto w = std::exchange(work, nullptr); w->then(); if (!entry::on()) host.refresh(L""); }
    if (look && look->over) { const auto l = std::exchange(look, nullptr); if (newcomer()) { if (!l->f.wrong.empty()) { if (page == Page::home && message.empty()) tell(l->f.wrong); } else if (!l->f.i.entry.id.empty()) offer = l->f.i; } if (page == Page::home && !entry::on() && !work) host.refresh(offer ? L"JOIN" : L""); }
    if (static ULONGLONG next = 0; GetTickCount64() >= next) { next = GetTickCount64() + 500; if (see() && page == Page::home) fill_lines(); look_around(); } }
std::wstring key_of_page() {
    std::wstring k = entry::state() + message + work_words + wide(me.name) + L'|' + wide(added.use) + L'|' + wide(link_here.address) + L'|'; for (int v : { (int)page, (int)online_on, (int)!!work, (int)line_at, (int)!!look, (int)!!offer }) k += std::to_wstring(v) + L' '; if (const Seen* s = page == Page::none ? seen_of(chosen()) : nullptr) k += now_words(s->info) + as_is(s->wrong + s->info.message) + L'|'; for (auto& l : lines) k += l.text + L'|'; return k; }
static void draw_lines(const entry::Cell& cell, float& y, size_t most) {
    line_shown = std::min(most, lines.size()); if (line_at < line_from) line_from = line_at; if (line_at >= line_from + line_shown) line_from = line_at + 1 - line_shown; line_from = std::min(line_from, lines.size() - line_shown); line_top = y;
    for (size_t k = 0; k < line_shown; k++) cell(lines[line_from + k].text, LINE_X0, y + k * LINE, LINE_X1, y + (k + 1) * LINE - 5, line_from + k == line_at ? 4 : 3); y += line_shown * LINE + 6; }
void texts(const Row& row, const Say& say, const entry::Cell& cell, float& y) {
    if (entry::on()) { entry::draw(say, cell, y); return; } line_shown = 0; if (!message.empty()) row(message_good ? L"DONE" : L"NOTE", message, message_good ? GOOD : BAD); else if (work) row(L"WAIT", work_words, WARN);
    switch (page) {
    case Page::question: say(question.text, WARN); break;
    case Page::home: if (!added_wrong.empty()) row(L"NOTE", wide(added_wrong), BAD); if (!added.skipped.empty()) row(L"NOTE", wide(added.skipped), WARN);
        if (lines.empty()) { say(L"You have no server yet. Multiplayer needs one; the campaign and BOTZONE do not.", WHITE); y += 4; if (look) say(L"Looking for a public server\x2026", SOFT); else if (offer) say(L"JOIN: the public server " + wide(offer->entry.name) + L", which was found for you.", WHITE); else if (!public_there) say(L"No public server was found. Ask for a link where you heard of online play.", SOFT); say(L"Did a friend send you a link? Copy it, then press OPEN INVITATION or Ctrl+V. A file (.k2invite) can also be dropped on this window.", SOFT); }
        else { draw_lines(cell, y, 6); if (const Line* l = line()) if (const ServerEntry* e = server_list_find(added, l->id)) { say((e->who.empty() ? L"" : L"Run by " + wide(e->who) + L". ") + (me.name.empty() ? L"" : L"You play there as " + wide(name_at(e->id)) + L"."), SOFT); if (const auto s = seen.find(e->id); online_on && s != seen.end() && !s->second->wrong.empty()) say(wide(s->second->wrong), WARN); }
            say(online_on ? L"PLAY HERE starts the game. Choose MULTIPLAYER in it." : L"Online play is off: K3XPC and the game open no connection to these servers. PLAY HERE switches it on.", SOFT); if (lines.size() > 1) say(L"\x2190 \x2192 choose a server.", SOFT); }
        if (!link_here.address.empty()) say(L"You have copied an invitation link. OPEN INVITATION opens it.", GOOD); break;
    case Page::files: say(L"Copy the link in your friend's message, then press PASTE LINK or Ctrl+V.", WHITE); y += 4; if (lines.empty()) say(L"If you got a file instead (.k2invite): OTHER FILE\x2026, or drop it on this window.", SOFT); else { say(L"Invitation files on this PC:", SOFT); draw_lines(cell, y, 6); } break;
    case Page::invitation: { const ServerEntry& e = invitation.entry; row(L"SERVER", e.name.empty() ? L"without a name" : wide(e.name), WHITE); row(L"ADDRESS", wide(e.address), WHITE); if (!e.who.empty()) row(L"RUN BY", wide(e.who), WHITE); row(L"OPEN TO", e.open ? L"everybody" : L"those who have an invitation", WHITE); if (!e.rules.empty()) row(L"RULES", wide(e.rules), WHITE);
        if (!me.name.empty()) row(L"YOUR NAME", wide(me.name), WHITE); if (invitation.until) row(L"GOOD UNTIL", when(invitation.until), WHITE); y += 4; say(me.name.empty() ? L"JOIN asks for the name that the other players see, then puts this server on your list." : L"JOIN puts this server on your list.", WHITE); break; }
    case Page::account: row(L"YOUR NAME", me.name.empty() ? L"not chosen yet" : wide(me.name), WHITE); if (me.name.empty()) break; if (!me.mark.empty()) row(L"YOUR CODE", wide(me.mark), WHITE); row(L"SAVED", me.saved ? L"\x2713  " + when(me.saved) : L"\x2717  not yet", me.saved ? WHITE : WARN); y += 4;
        say(me.saved ? BY_SYSTEM(L"With the file that you saved you are the same player on another PC, or after Windows was installed again.", L"With the file that you saved you are the same player on another device, or after this one was reset.") : BY_SYSTEM(L"Servers know you by a key on this PC, not by a password. With a new PC or a new Windows it is gone, and with it your name and points. SAVE MY ACCOUNT writes it into a file.", L"Servers know you by a key on this device, not by a password. When it is reset or replaced the key is gone, and with it your name and points. SAVE MY ACCOUNT writes it into a file."), me.saved ? SOFT : WARN); say(L"The account is the same one in K2XPC and K3XPC.", SOFT); break;
    case Page::accounts: if (unreadable()) say(BY_SYSTEM(L"The account in this folder cannot be opened. It is from another PC or another Windows user, or Windows was installed again. An account does not come along when the folder is copied.", L"Your account cannot be opened. What it was sealed with (~/.local/share/K2XPC/online-secret) is missing, or this folder comes from another device or user.\nDid you save your account as a file? Open that file, and you are the same player again, with your name and points. NEW PLAYER starts without them."), WARN); else if (me.name.empty() && !found.empty() && found[0].file.empty()) say(L"You have played on this PC before, in K2XPC or K3XPC. Go on with that account?", WHITE); y += 4;
        if (lines.empty()) say(L"No saved account was found in Documents, Downloads, on the desktop or on a USB drive.", WHITE); else draw_lines(cell, y, 6); say(L"A saved account is a file that ends in .k2account. You can also drop it on this window.", SOFT); break;
    case Page::saved: row(L"FILE", saved_to.filename().wstring(), WHITE); row(L"FOLDER", saved_to.parent_path().wstring(), WHITE); y += 4; say(L"Whoever has this file plays as you. Never send it to anybody, no matter who asks for it.", WARN); say(L"Keep a second copy away from this PC, for example on a USB drive.", SOFT); break;
    default: break;
    }
}
void main_texts(const Row& row, bool ready) {
    if (!message.empty()) row(message_good ? L"DONE" : L"NOTE", message, message_good ? GOOD : BAD);
    if (!online_on) { if (ready && message.empty()) row(L"ONLINE", added.servers.empty() ? L"off. Multiplayer needs a server: ONLINE opens the link that a friend sent you." : L"off. ONLINE switches it on.", WHITE); return; }
    if (const std::string w = problem(); !w.empty()) { row(L"ONLINE", wide(w), WARN); return; } const ServerEntry* e = chosen(); row(L"ONLINE", L"on. MULTIPLAYER leads to " + wide(e->name) + L", as " + wide(name_at(e->id)) + L".", WHITE);
    const Seen* s = seen_of(e); if (!s) { row(L"NOW", L"looking\x2026", SOFT); return; } if (!s->wrong.empty()) { row(L"NOW", wide(s->wrong), WARN); return; } row(L"NOW", now_words(s->info), s->info.players > 0 ? GOOD : WHITE);
}
std::wstring host_message() { const Seen* s = online_on && problem().empty() ? seen_of(chosen()) : nullptr; return s && s->wrong.empty() ? as_is(s->info.message) : L""; }
}
