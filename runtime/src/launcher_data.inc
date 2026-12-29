// The launcher's knowledge of the player's copy: finding the game and its updates, judging them, putting them together. Part of launcher.cpp, inside its namespace;
// what draws and what asks the player is there.
std::wstring wide(const std::string& s) { if (s.empty()) return {}; int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0); std::wstring w(n, 0); MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n); return w; }

// ---- the game folder
// A chosen folder may be any folder on the PC (CHOOSE FOLDER): what cannot be read is passed over, never thrown. The range-for of a
// directory_iterator throws when a step fails, even with an error_code given to the constructor, so the steps are taken here.
bool there(const fs::path& p) { std::error_code ec; return fs::exists(p, ec); }
std::vector<fs::path> subdirs(const fs::path& d) {
    std::vector<fs::path> out; std::error_code ec; fs::directory_iterator it(d, fs::directory_options::skip_permission_denied, ec);
    for (int n = 0; !ec && it != fs::directory_iterator() && n < 100000; it.increment(ec), n++) { std::error_code e2; if (it->is_directory(e2)) out.push_back(it->path()); }
    std::sort(out.begin(), out.end()); return out;
}
struct Sfo { std::string title, title_id, app_ver, version; };
bool parse_sfo(const std::string& d, Sfo& o) {
    if (d.size() < 20 || d.compare(0, 4, "\0PSF", 4)) return false;
    auto u32 = [&](size_t a) { return a + 4 <= d.size() ? (uint32_t)(uint8_t)d[a] | (uint8_t)d[a + 1] << 8 | (uint8_t)d[a + 2] << 16 | (uint32_t)(uint8_t)d[a + 3] << 24 : 0u; };
    const uint32_t keys = u32(8), data = u32(12), n = u32(16);
    for (uint32_t i = 0; i < n && 20 + i * 16 + 16 <= d.size(); i++) {
        const size_t e = 20 + i * 16; const uint32_t ko = (uint8_t)d[e] | (uint8_t)d[e + 1] << 8, fmt = (uint8_t)d[e + 2] | (uint8_t)d[e + 3] << 8, len = u32(e + 4), dof = u32(e + 12);
        if (keys + ko >= d.size() || data + dof + len > d.size() || fmt == 0x0404) continue;
        const std::string k = d.c_str() + keys + ko; std::string v = d.substr(data + dof, len); v = v.substr(0, v.find('\0'));
        for (char& c : v) if (c == '\n' || c == '\r') c = ' ';
        if (k == "TITLE") o.title = v; else if (k == "TITLE_ID") o.title_id = v; else if (k == "APP_VER") o.app_ver = v; else if (k == "VERSION") o.version = v;
    }
    return !o.title_id.empty();
}
bool read_sfo(const fs::path& p, Sfo& o) { std::ifstream f(p, std::ios::binary); return parse_sfo(std::string((std::istreambuf_iterator<char>(f)), {}), o); }
// The disc's PS3_GAME folder for whatever the player picked: the game's folder, PS3_GAME itself or its USRDIR
fs::path find_ps3_game(const fs::path& picked) {
    for (const fs::path& c : { picked / "PS3_GAME", picked, picked.parent_path() }) if (c.filename() == "PS3_GAME" && there(c / "PARAM.SFO") && there(c / "USRDIR")) return c;
    return {};
}
// A folder that may be an update of the game: a USRDIR (not a disc's) with an EBOOT or the updates' data. What it is, is told by what is in it (look_at): its PARAM.SFO, which has version and region in
// writing, is missing or another update's when players extract one package over the other.
bool may_be_update(const fs::path& f) { const fs::path u = f / "USRDIR"; return !f.empty() && f.filename() != "PS3_GAME" && there(u) && !there(u / "data_ps3.psarc") && (there(u / "EBOOT.elf") || there(u / "EBOOT.BIN") || there(u / "patch_data_ps3_sp") || there(u / "patch_data_ps3_mp")); }
struct Update { fs::path folder, elf; Sfo sfo; EbootState eboot = EbootState::missing; bool data = false; }; // elf: the decrypted EBOOT; sfo: empty without a PARAM.SFO; data: the patches of 1.14
Update look_at(const fs::path& f, const std::string& disc_id) {
    Update u; u.folder = f; read_sfo(f / "PARAM.SFO", u.sfo); const fs::path d = f / "USRDIR"; std::error_code ec; const bool ours = u.sfo.title_id.empty() || u.sfo.title_id == disc_id || game_version(u.sfo.title_id);
    u.data = update_has_data(f) && (ours && !u.sfo.title_id.empty() ? true : there(d / "patch_data_ps3_sp/00BC2A20D082E818E6F7F8A00D9C58FF.pspatch")); // without a title: one of this game's patches
    for (const char* n : { "EBOOT.elf", "EBOOT.BIN" }) { const fs::path e = d / n; const auto size = fs::file_size(e, ec); if (ec || (!ours && (size < 19u << 20 || size > 23u << 20))) { ec.clear(); continue; } // another game's EBOOT is not read
        const EbootState st = eboot_check(e); if (st == EbootState::ok) { u.eboot = st; u.elf = e; return u; } if (u.eboot == EbootState::missing || (u.eboot == EbootState::encrypted && st != EbootState::encrypted)) { u.eboot = st; u.elf = e; } } // EBOOT.BIN too: decrypted, but not renamed
    return u;
}
fs::path chosen_data; // k3xpc.cfg: data_folder
unsigned build_threads = 0; // k3xpc.cfg: build_threads; THREADS in the launcher, 0 = AUTO
std::wstring threads_label() { const std::wstring n = std::to_wstring(game_build_threads()); return build_threads ? L"THREADS: " + std::to_wstring(build_threads) + L" OF " + n : L"THREADS: AUTO (" + std::to_wstring(game_build_auto_jobs()) + L" OF " + n + L")"; }
void next_threads() { unsigned& v = build_threads; const unsigned n = game_build_threads(); v = v == 0 ? n : v == 1 ? 0 : v == 2 ? 1 : v % 2 ? v - 1 : v - 2; } // AUTO, all, then fewer down to 1
// The update put together where the game can use it, without changing the player's folders: needed when its EBOOT and its patches lie in two folders, when the EBOOT is called EBOOT.BIN though it is
// decrypted, or when the PARAM.SFO is missing or another one's. <install>/userdata/update/<TITLE_ID> then holds all of it. Files are hard links where the drive allows (no space, no time), else copies.
// combined.txt records the sources; it is made again when they change. With `sfo` the PARAM.SFO there is written anew, as update 1.14 of the disc's region.
std::string utf8(const fs::path& p) { const auto u = p.u8string(); return std::string(reinterpret_cast<const char*>(u.data()), u.size()); }
std::string update_sfo_for(const std::string& title_id) { // PARAM.SFO: header, index, sorted keys, values
    const std::pair<const char*, std::string> v[] = { { "APP_VER", kGameRequired.app_ver }, { "CATEGORY", "GD" }, { "TITLE", "Killzone\xC2\xAE" "3" }, { "TITLE_ID", title_id }, { "VERSION", "01.00" } }; const size_t n = std::size(v); std::string index, keys, data; auto le = [](std::string& o, uint32_t x, int b) { while (b--) { o += (char)x; x >>= 8; } };
    for (auto& [k, x] : v) { le(index, (uint32_t)keys.size(), 2); le(index, 0x0204, 2); le(index, (uint32_t)x.size() + 1, 4); const uint32_t room = (uint32_t)(x.size() + 4) & ~3u; le(index, room, 4); le(index, (uint32_t)data.size(), 4); keys += k; keys += '\0'; data += x; data.append(room - x.size(), '\0'); } while (keys.size() % 4) keys += '\0';
    std::string f("\0PSF\1\1\0\0", 8); le(f, (uint32_t)(20 + n * 16), 4); le(f, (uint32_t)(20 + n * 16 + keys.size()), 4); le(f, (uint32_t)n, 4); return f + index + keys + data; }
bool combine(const fs::path& upd, const fs::path& elf, const fs::path& data, const fs::path& out, const std::string& sfo, std::string& why) {
    std::error_code ec; std::string sig; auto note = [&](const fs::path& f) { sig += utf8(f) + " " + std::to_string(fs::file_size(f, ec)) + " " + std::to_string(fs::last_write_time(f, ec).time_since_epoch().count()) + "\n"; };
    std::vector<std::pair<fs::path, fs::path>> files; // from, to: the patches first, so that the files beside the EBOOT win
    if (data != upd) for (auto& f : fs::recursive_directory_iterator(data / "USRDIR", ec)) if (f.is_regular_file(ec)) { const fs::path rel = fs::relative(f.path(), data / "USRDIR", ec); const std::string top = rel.begin()->string(); if (top == "patch_data_ps3_sp" || top == "patch_data_ps3_mp" || top == "added_data_ps3.psarc" || top == "added_data_ps3.psarc.edat") files.push_back({ f.path(), out / "USRDIR" / rel }); }
    for (auto& f : fs::recursive_directory_iterator(upd, ec)) if (f.is_regular_file(ec)) { const fs::path rel = fs::relative(f.path(), upd, ec); if (rel.filename() != "EBOOT.BIN" && rel != "USRDIR/EBOOT.elf" && !(rel == "PARAM.SFO" && !sfo.empty())) files.push_back({ f.path(), out / rel }); } files.push_back({ elf, out / "USRDIR/EBOOT.elf" });
    for (auto& [a, b] : files) note(a); if (!sfo.empty()) sig += "PARAM.SFO written for " + out.filename().string() + "\n"; const fs::path mark = out / "combined.txt";
    { std::ifstream m(mark, std::ios::binary); std::string old((std::istreambuf_iterator<char>(m)), {}); if (old == sig && update_has_data(out) && fs::exists(out / "USRDIR/EBOOT.elf")) return true; }
    fs::remove_all(out, ec); if (ec) { why = "cannot clear " + utf8(out); return false; } // K3XPC's own folder
    for (auto& [a, b] : files) { fs::create_directories(b.parent_path(), ec); fs::remove(b, ec); ec.clear(); fs::create_hard_link(a, b, ec); if (ec) { ec.clear(); fs::copy_file(a, b, fs::copy_options::overwrite_existing, ec); if (ec) { why = "cannot copy " + utf8(a) + ": " + ec.message(); return false; } } }
    if (!sfo.empty()) { fs::remove(out / "PARAM.SFO", ec); std::ofstream f(out / "PARAM.SFO", std::ios::binary); f << sfo; if (!f.flush()) { why = "cannot write " + utf8(out / "PARAM.SFO"); return false; } } // a new file, never through a link into the player's folder
    std::ofstream(mark, std::ios::binary) << sig; return true;
}

// ---- the folder the player puts everything in: <install>/UPDATE AND GAME DATA HERE
// The disc (a folder holding PS3_GAME, or an .iso) and update 1.14 (PARAM.SFO and USRDIR with the decrypted EBOOT.elf) are looked for anywhere in it,
// four folders deep, whatever the folders are called: a PS3_GAME or an update folder is not looked into, nor is any USRDIR. Links to folders elsewhere count.
const wchar_t* const kDataFolderName = L"UPDATE AND GAME DATA HERE";
struct Scan { std::vector<fs::path> discs, updates, isos; };
void scan(const fs::path& d, int depth, Scan& out) {
    { std::error_code ec; std::vector<fs::path> l; fs::directory_iterator it(d, fs::directory_options::skip_permission_denied, ec); for (int n = 0; !ec && it != fs::directory_iterator() && n < 100000; it.increment(ec), n++) { std::error_code e2; if (!_wcsicmp(it->path().extension().c_str(), L".iso") && it->is_regular_file(e2)) l.push_back(it->path()); } std::sort(l.begin(), l.end()); out.isos.insert(out.isos.end(), l.begin(), l.end()); }
    for (const fs::path& x : subdirs(d)) {
        const std::wstring n = x.filename().wstring();
        if (n == L"PS3_GAME") { if (there(x / "PARAM.SFO") && there(x / "USRDIR")) out.discs.push_back(d); continue; }
        if (n == L"USRDIR") continue;
        if (may_be_update(x)) { out.updates.push_back(x); continue; }
        if (depth < 4) scan(x, depth + 1, out);
    }
}
fs::path given_game, given_update, given_dlc[4]; // --game, --update, --dlc1 to --dlc3: the player's files by their paths; what is not given is looked for in the data folder
struct Found { fs::path disc; Sfo sfo; std::vector<fs::path> updates, isos; };
Found find_in(const fs::path& folder) {
    Scan sc; if (may_be_update(folder)) sc.updates.push_back(folder); scan(folder, 1, sc); Found f; f.updates = sc.updates; f.isos = sc.isos;
    for (const fs::path& d : sc.discs) { Sfo s; if (!read_sfo(d / "PS3_GAME/PARAM.SFO", s)) continue; if (f.disc.empty() || (game_version(s.title_id) && !game_version(f.sfo.title_id))) { f.disc = d; f.sfo = s; } } // a disc K3XPC knows first
    return f;
}
// The same for the paths given: the game's folder (or its PS3_GAME) or .iso, and the update's folder (or its USRDIR, or a folder that holds the update)
Found find_copy(const fs::path& folder) {
    Found f; std::error_code ec; if (given_game.empty() && given_update.empty()) return find_in(folder);
    if (given_game.empty()) f = find_in(folder); else if (fs::is_regular_file(given_game, ec)) f.isos = { given_game }; else { const fs::path p = find_ps3_game(given_game); f = find_in(p.empty() ? given_game : p.parent_path()); }
    f.updates = find_in(given_update.empty() ? folder : given_update.filename() == L"USRDIR" ? given_update.parent_path() : given_update).updates; return f;
}
// The disc as an .iso, for players who have it that way: looked for in the same places, and used when there is no game folder there. Decrypted ones only; about any other, `problem` says what is wrong.
struct Iso { fs::path file; Sfo sfo; std::string problem; };
Iso find_iso(const std::vector<fs::path>& isos) {
    Iso best; int most = 0; for (const fs::path& f : isos) {
        const IsoLook l = iso_look(f); Iso i; i.file = f; const bool titled = parse_sfo(l.sfo, i.sfo), known = titled && game_version(i.sfo.title_id); const std::string name = "\"" + utf8(f.filename()) + "\"";
        kz_log("launcher: iso %s: %s, %s", utf8(f).c_str(), titled ? i.sfo.title_id.c_str() : "no PS3 game", l.state == IsoState::game ? "decrypted" : l.state == IsoState::encrypted ? "still encrypted" : l.state == IsoState::incomplete ? "incomplete" : "not used");
        if (l.state == IsoState::encrypted) i.problem = name + " is still encrypted, and K3XPC does not decrypt anything. Decrypt it with your own tools, or put the game here as a folder, then SCAN AGAIN.";
        else if (l.state == IsoState::incomplete) i.problem = name + " is incomplete or damaged: files in it are cut off. Copy it again, then SCAN AGAIN.";
        else if (l.state == IsoState::other) i.problem = name + " is not a Killzone 3 disc. Put the game (a folder or a decrypted .iso) in the DATA FOLDER, then SCAN AGAIN.";
        const int n = l.state == IsoState::game ? (known ? 6 : 4) : l.state == IsoState::other ? 1 : known ? 5 : 2; if (n > most) { most = n; best = i; } }
    return best;
}
// The update's added data (added_data_ps3.psarc.edat in its USRDIR): encrypted as Sony ships it, and K3XPC leaves it so. Required (the user, 28 December 2026): a decrypted copy, whole, in the update's USRDIR or anywhere in the data
// folder, gives BOTZONE the update's versions of the maps. (The game itself goes on without it, with the disc's descriptions of the maps: port_menu.cpp.) What a file is, is told by what is in it (added_check), not by its name.
struct Added { fs::path file; bool locked = false, odd = false; };                 // file: usable; locked: only the encrypted one is there; odd: a decrypted one that is damaged, or something else under the name
void look_added(const fs::path& d, Added& out) { for (const char* n : { "added_data_ps3.psarc", "added_data_ps3.psarc.edat" }) { const fs::path p = d / n; std::error_code ec; if (!out.file.empty() || !fs::is_regular_file(p, ec)) continue; const PackState s = added_check(p); if (s == PackState::whole) out.file = p; else (s == PackState::encrypted ? out.locked : out.odd) = true; } }
void find_added(const fs::path& d, int depth, Added& out) { look_added(d, out); for (const fs::path& x : subdirs(d)) { if (!out.file.empty()) return; const std::wstring n = x.filename().wstring(); if (n == L"PS3_GAME") continue; if (n == L"USRDIR") look_added(x, out); else if (depth > 0) find_added(x, depth - 1, out); } }
// The map packs (DLC): dlc_1_data_ps3.psarc to dlc_3, in any folder, also in the update's or the game's USRDIR. Optional: without them everything else is the same, and nothing of them is built. The game needs them decrypted. Any region's
// will do. Which pack a file is, is told by what is in it (dlc_check), not by its name's number, and Killzone 2's, which are called the same, are not taken.
struct Dlc { fs::path file[10]; bool locked[10] = {}, odd[10] = {}; };            // file: usable; locked: only the encrypted one is there; odd: damaged, or not Killzone 3's
void find_dlc(const fs::path& d, int depth, Dlc& out) {
    std::error_code ec; for (fs::directory_iterator it(d, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
        std::wstring n = it->path().filename().wstring(); for (wchar_t& c : n) c = (wchar_t)towlower(c); if (n.size() < 20 || n.compare(0, 4, L"dlc_") || n[4] < L'1' || n[4] > L'9' || n.compare(5, 15, L"_data_ps3.psarc") || (n.size() > 20 && n[20] != L'.')) continue;
        std::error_code e; if (!it->is_regular_file(e)) continue; int is = 0; const int named = n[4] - L'0'; const PackState st = dlc_check(it->path(), is);
        if (st == PackState::whole) { if (out.file[is].empty()) out.file[is] = it->path(); } else (st == PackState::encrypted ? out.locked : out.odd)[named] = true; }
    for (const fs::path& x : subdirs(d)) { const std::wstring n = x.filename().wstring(); if (n == L"PS3_GAME") { if (there(x / "USRDIR")) find_dlc(x / "USRDIR", 0, out); } else if (n == L"USRDIR") find_dlc(x, 0, out); else if (depth > 0) find_dlc(x, depth - 1, out); }
}
std::string dlc_list(const Dlc& d, int what) { std::string s; for (int n = 1; n <= 9; n++) if (what == 0 ? !d.file[n].empty() : d.file[n].empty() && (what == 1 ? d.locked[n] : !d.locked[n] && d.odd[n])) s += (s.empty() ? "" : ", ") + std::to_string(n); return s; } // 0 usable, 1 encrypted, 2 damaged or another game's
fs::path chosen_update; // update_folder: the update, when it is not next to the game
// For a game chosen with an earlier launcher: the folders chosen for its updates (themselves, or up to two levels in), and those beside the disc
std::vector<fs::path> updates_near(const fs::path& disc) {
    std::vector<fs::path> r; auto add = [&](const fs::path& f) { if (may_be_update(f) && std::find(r.begin(), r.end(), f) == r.end()) { r.push_back(f); return true; } return false; };
    for (const fs::path& c : { chosen_update, chosen_data }) if (!c.empty() && !add(c)) for (const fs::path& a : subdirs(c)) if (!add(a)) for (const fs::path& b : subdirs(a)) add(b);
    for (const fs::path& d : subdirs(disc.parent_path())) if (d != disc) add(d); return r;
}
// Which of the folders is 1.14, which has its patches, and when something does not fit, what
struct Picked { Update update, data; bool found = false; };
Picked pick(const std::vector<fs::path>& folders, const std::string& disc_id) {
    std::vector<Update> all; for (const fs::path& f : folders) all.push_back(look_at(f, disc_id)); Picked p; auto best = [&](auto&& points) { const Update* b = nullptr; int most = 0; for (auto& u : all) if (const int n = points(u); n > most) { most = n; b = &u; } return b; };
    auto own = [&](const Update& u) { return u.sfo.title_id == disc_id; }; auto ours = [&](const Update& u) { return own(u) || game_version(u.sfo.title_id) || (u.sfo.title_id.empty() && u.eboot != EbootState::missing); }; auto is114 = [&](const Update& u) { return u.sfo.app_ver == kGameRequired.app_ver; };
    // the right EBOOT decides; without one, the folder that comes closest is what the messages are about
    const Update* u = best([&](const Update& u) { return !ours(u) && u.eboot != EbootState::ok ? 0 : (u.eboot == EbootState::ok ? 100 : 0) + (is114(u) ? 40 : 0) + (own(u) ? 8 : 0) + (u.data ? 4 : 0) + (u.eboot != EbootState::missing ? 2 : 0) + 1; }); if (!u) return p; p.found = true; p.update = *u;
    if (u->data) p.data = *u; else if (const Update* d = best([&](const Update& u) { return !u.data ? 0 : (own(u) ? 4 : 0) + (u.sfo.app_ver == kGameRequired.app_ver ? 2 : 0) + 1; })) p.data = *d; return p;
}
const char* const kDataFolderNote =
    "Put your own copy of Killzone 3 in this folder, in folders of any name:\r\n"
    "\r\n"
    "  1. The game: the disc copied to your PC, the folder that holds PS3_GAME (USA BCUS98234, Europe BCES01007 or Asia BCAS25008).\r\n"
    "     A decrypted .iso of the disc works too. Leave it as it is, K3XPC reads the game from it.\r\n"
    "  2. Update 1.14, extracted (a folder with PARAM.SFO and USRDIR), with its EBOOT decrypted and saved as USRDIR\\EBOOT.elf.\r\n"
    "     Its folders patch_data_ps3_sp and patch_data_ps3_mp must be in USRDIR too. K3XPC does not decrypt anything.\r\n"
    "  3. The update's added data, decrypted. The update has it encrypted, as USRDIR\\added_data_ps3.psarc.edat: save your decrypted\r\n"
    "     copy beside it, as USRDIR\\added_data_ps3.psarc. BOTZONE needs it for the update's versions of the multiplayer maps.\r\n"
    "\r\n"
    "Optional: the map packs (DLC), dlc_1_data_ps3.psarc, dlc_2_data_ps3.psarc and dlc_3_data_ps3.psarc, decrypted, in any folder in here.\r\n"
    "BOTZONE has their maps then. One or two of them are fine too, and without them nothing else changes.\r\n"
    "\r\n"
    "For example:\r\n"
    "  UPDATE AND GAME DATA HERE\\Killzone 3\\PS3_GAME\r\n"
    "  UPDATE AND GAME DATA HERE\\Update 1.14\\USRDIR\\EBOOT.elf\r\n"
    "  UPDATE AND GAME DATA HERE\\Update 1.14\\USRDIR\\added_data_ps3.psarc\r\n"
    "  UPDATE AND GAME DATA HERE\\DLC\\dlc_1_data_ps3.psarc\r\n"
    "\r\n"
    "Other discs of Killzone 3 (Asia) have not been tested. They work if their own update 1.14 holds the same game code; K3XPC checks it.\r\n"
    "\r\n"
    "Then press SCAN AGAIN in K3XPC (or start it again). K3XPC only reads these files: it never changes them.\r\n";
void make_data_folder(const fs::path& f) {
    std::error_code ec; fs::create_directories(f, ec); const fs::path note = f / "READ ME - WHAT GOES HERE.txt";
    if (!fs::exists(note, ec)) std::ofstream(note, std::ios::binary) << kDataFolderNote;
}

// ---- what the launcher knows about the copy
enum class Status { checking, combining, no_folder, no_game, iso_problem, other_disc, bad_archive, no_update, no_update_data, no_added_data, no_eboot, encrypted, not_elf, other_copy, needs_build, needs_shaders, building, build_failed, ready };
struct Info {
    bool from_data_folder = false; // found in UPDATE AND GAME DATA HERE (else in the folders k3xpc.cfg names, from before)
    Status status = Status::checking; fs::path folder, iso, ps3_game, update, eboot, data, combined; Sfo sfo, update_sfo; std::string detail; bool have_update = false; Added added; Dlc dlc; Films3d films; std::string note; // have_update: 1.14 is there, by its EBOOT or by its papers; note: what is odd about it, though it works. folder: the disc's (holding PS3_GAME); iso: the file it was opened from, if it is one; update: update 1.14's; data: where its patches are, when not there; combined: put together, what the game runs
};
std::mutex info_lock; Info info; std::atomic<int> check_serial{ 0 };
std::unique_ptr<GameBuild> build; std::thread build_thread; ULONGLONG build_started = 0;
fs::path root, config_file, data_folder; // data_folder: where the launcher looks, root / kDataFolderName unless the player chose another (k3xpc.cfg: scan_folder)
fs::path chosen_scan; // k3xpc.cfg: scan_folder; empty: the default one
fs::path default_data_folder() { return root / kDataFolderName; }
LaunchChoice ready_choice() { LaunchChoice c{ true, info.eboot, root / "userdata", info.folder }; c.added = info.added.file; std::copy(std::begin(info.dlc.file), std::end(info.dlc.file), c.dlc); return c; } // with info_lock held
// The note goes only into K3XPC's own folder: a folder the player chose is theirs, and K3XPC only reads it.
void ensure_data_folder() { if (data_folder == default_data_folder()) make_data_folder(data_folder); }

// Folders chosen with launchers before the data folder (k3xpc.cfg): used when the data folder holds no game, so that an existing install keeps working.
fs::path chosen_game;   // game_folder
bool look_up = true;    // update_check 0 in k3xpc.cfg: the launcher does not ask GitHub for a newer version
fs::path load_folder() { std::ifstream f(config_file); std::string k, v; fs::path game; while (f >> k && std::getline(f >> std::ws, v)) { if (k == "game_folder") chosen_game = game = fs::u8path(v); else if (k == "update_folder") chosen_update = fs::u8path(v); else if (k == "data_folder") chosen_data = fs::u8path(v); else if (k == "scan_folder") chosen_scan = fs::u8path(v); else if (k == "update_check") look_up = v != "0"; else if (k == "build_threads") build_threads = std::min((unsigned)atoi(v.c_str()), game_build_threads()); } data_folder = chosen_scan.empty() ? default_data_folder() : chosen_scan; return game; }
void save_folder(const fs::path& p = chosen_game) {
    std::ofstream f(config_file, std::ios::trunc); auto put = [&](const char* k, const fs::path& v) { const auto u = v.u8string(); if (!u.empty()) f << k << " " << std::string(reinterpret_cast<const char*>(u.data()), u.size()) << "\n"; };
    put("game_folder", p); put("update_folder", chosen_update); put("data_folder", chosen_data); put("scan_folder", chosen_scan); if (build_threads) f << "build_threads " << build_threads << "\n"; if (!look_up) f << "update_check 0\n";
}

void check() {
    const int serial = ++check_serial; { std::lock_guard g(info_lock); info = {}; info.status = Status::checking; }
    std::thread([serial] { try {
        Info r; if (given_game.empty() || given_update.empty()) ensure_data_folder(); const Found f = find_copy(data_folder); std::vector<fs::path> folders; const fs::path& beside = given_update.empty() ? data_folder : given_update; // beside: where the added data and map packs may lie, too
        if (!f.disc.empty()) { r.folder = f.disc; r.ps3_game = f.disc / "PS3_GAME"; r.sfo = f.sfo; folders = f.updates; r.from_data_folder = true; }
        else if (given_game.empty() && !chosen_game.empty() && !find_ps3_game(chosen_game).empty()) { r.ps3_game = find_ps3_game(chosen_game); r.folder = r.ps3_game.parent_path(); read_sfo(r.ps3_game / "PARAM.SFO", r.sfo); folders = updates_near(r.folder); }
        if (r.ps3_game.empty() || (r.from_data_folder && !game_version(r.sfo.title_id))) if (const Iso i = find_iso(f.isos); !i.file.empty() && (r.ps3_game.empty() || (i.problem.empty() && game_version(i.sfo.title_id)))) {
            std::string why = i.problem; fs::path at; if (why.empty()) if (at = iso_open(i.file, why); at.empty()) why = SYSTEM + std::string(" could not open \"") + utf8(i.file.filename()) + "\" (" + why + "). Unpack it into a folder in the DATA FOLDER, then SCAN AGAIN.";
            r.iso = i.file; folders = f.updates; if (at.empty()) { r.status = Status::iso_problem; r.detail = why; kz_log("launcher: %s", why.c_str()); if (game_version(i.sfo.title_id)) r.sfo = i.sfo; } else { r.folder = at; r.ps3_game = at / "PS3_GAME"; r.sfo = i.sfo; r.from_data_folder = true; } }
        if (r.iso.empty() || r.ps3_game.empty()) iso_close(); // not needed, or not any more
        const GameVersion* gv = game_version(r.sfo.title_id); std::vector<fs::path> fit = folders; // a disc K3XPC does not know: only updates of its own, or without papers
        if (!gv || !gv->alike) std::erase_if(fit, [&](const fs::path& x) { Sfo s; read_sfo(x / "PARAM.SFO", s); return !s.title_id.empty() && s.title_id != r.sfo.title_id; });
        const Picked p = pick(fit, r.sfo.title_id); const Update& u = p.update;
        r.update = u.folder; r.update_sfo = u.sfo; r.have_update = p.found && (u.eboot == EbootState::ok || u.sfo.app_ver == kGameRequired.app_ver); if (p.found && p.data.folder != u.folder) r.data = p.data.folder;
        for (const fs::path& x : folders) { Sfo s; read_sfo(x / "PARAM.SFO", s); kz_log("launcher: update folder %s: %s %s%s", utf8(x).c_str(), s.title_id.empty() ? "no PARAM.SFO" : s.title_id.c_str(), s.app_ver.c_str(), x == u.folder ? u.eboot == EbootState::ok ? ", its EBOOT is 1.14's" : u.eboot == EbootState::encrypted ? ", its EBOOT is encrypted" : u.eboot == EbootState::missing ? ", no EBOOT" : ", its EBOOT is another one" : ""); }
        if (p.found) look_added(u.folder / "USRDIR", r.added); if (r.added.file.empty()) find_added(beside, 4, r.added); // the update's own first
        kz_log("launcher: the update's added data: %s", !r.added.file.empty() ? utf8(r.added.file).c_str() : r.added.odd ? "damaged or something else" : r.added.locked ? "still encrypted" : "not there");
        for (const fs::path& g : given_dlc) if (int is = 0; !g.empty() && dlc_check(g, is) == PackState::whole && r.dlc.file[is].empty()) r.dlc.file[is] = g; // whatever slot it was given in
        find_dlc(beside, 4, r.dlc); if (!r.from_data_folder && !r.folder.empty()) find_dlc(r.folder.parent_path(), 2, r.dlc); // beside a game chosen with an earlier launcher too, as with its updates
        for (int n = 1; n <= 9; n++) if (!r.dlc.file[n].empty() || r.dlc.locked[n] || r.dlc.odd[n]) kz_log("launcher: map pack %d: %s", n, !r.dlc.file[n].empty() ? utf8(r.dlc.file[n]).c_str() : r.dlc.locked[n] ? "still encrypted, not used" : "damaged or not Killzone 3's, not used");
        const bool papers = u.sfo.title_id == r.sfo.title_id && u.sfo.app_ver == kGameRequired.app_ver; const std::string called = u.sfo.title_id.empty() ? "has no PARAM.SFO" : "says it is version " + (u.sfo.app_ver.empty() ? std::string("?") : u.sfo.app_ver) + (u.sfo.title_id != r.sfo.title_id ? " of " + u.sfo.title_id : ""), name = "\"" + utf8(u.folder.filename()) + "\"";
        if (r.status == Status::iso_problem) {} // said already
        else if (r.ps3_game.empty() || r.sfo.title_id.empty()) r.status = Status::no_game;
        else if (!gv && u.eboot != EbootState::ok) { r.status = Status::other_disc; r.detail = u.eboot == EbootState::other_copy ? "other" : ""; } // a disc K3XPC does not know: its update's EBOOT tells whether it is the same game
        else if (std::string why = archive_problem(r.ps3_game / "USRDIR/data_ps3.psarc"); !why.empty()) { r.status = Status::bad_archive; r.detail = why + (why.ends_with('.') ? " Then SCAN AGAIN." : ""); kz_log("launcher: %s: %s", utf8(r.folder).c_str(), why.c_str()); }
        else if (!p.found) r.status = Status::no_update;
        else if (u.eboot != EbootState::ok && !r.have_update) { r.status = Status::no_update; r.detail = name + " " + called + ", and " + (u.eboot == EbootState::missing ? "it has no EBOOT" : u.eboot == EbootState::encrypted ? "its EBOOT is still encrypted" : "its EBOOT is not update 1.14's"); }
        else if (u.eboot == EbootState::missing) r.status = Status::no_eboot;
        else if (u.eboot == EbootState::encrypted) r.status = Status::encrypted;
        else if (u.eboot == EbootState::other_copy) r.status = Status::other_copy;
        else if (u.eboot != EbootState::ok) r.status = Status::not_elf;
        else if (p.data.folder.empty()) r.status = Status::no_update_data;
        else if (r.added.file.empty()) r.status = Status::no_added_data;
        else {
            if (!papers) r.note = name + " " + called + ", but its EBOOT is update 1.14's, so K3XPC uses it.";
            r.eboot = u.elf; bool ok = true; // the update's EBOOT is the game; the disc keeps the data the update patches
            if (!r.data.empty() || !papers || _wcsicmp(u.elf.filename().c_str(), L"EBOOT.elf")) { // the patches from another folder, other papers or another name: put together as the game wants it
                { std::lock_guard g(info_lock); if (serial == check_serial) { info = r; info.status = Status::combining; } }
                r.combined = root / "userdata/update" / r.sfo.title_id; const ULONGLONG t0 = GetTickCount64(); ok = combine(u.folder, u.elf, p.data.folder, r.combined, papers ? "" : update_sfo_for(r.sfo.title_id), r.detail); kz_log("launcher: combined in %.1f s%s%s", (GetTickCount64() - t0) / 1000.0, ok ? "" : ": ", ok ? "" : r.detail.c_str()); if (!ok) r.status = Status::no_update_data; r.eboot = r.combined / "USRDIR/EBOOT.elf"; }
            if (ok) r.status = !game_build_current(root, r.eboot, root / "game") ? Status::needs_build : game_shaders_ready(root / "game", root / "userdata/gpu", packs_id(r.dlc.file)) ? Status::ready : Status::needs_shaders;
        }
        if (r.iso.empty() && (r.status == Status::ready || r.status == Status::needs_build || r.status == Status::needs_shaders)) r.films = films3d_find(r.ps3_game); // what the launcher can offer to remove (films3d.h)
        std::lock_guard g(info_lock); if (serial == check_serial) info = r;
    } catch (const std::exception& e) { kz_log("launcher: looking through %s failed: %s", utf8(data_folder).c_str(), e.what()); Info r; r.status = Status::no_game; std::lock_guard g(info_lock); if (serial == check_serial) info = r; } }).detach();
}

// ---- the build, as the window and --prepare start and show it
std::unique_ptr<GameBuild> new_build(const Info& i, bool shaders_only) {
    auto b = std::make_unique<GameBuild>(); b->root = root; b->eboot = i.eboot; b->disc = i.folder; b->out = root / "game"; b->gpu = root / "userdata/gpu"; b->shaders_only = shaders_only; b->jobs = build_threads; std::copy(std::begin(i.dlc.file), std::end(i.dlc.file), b->dlc);
    std::error_code ec; fs::create_directories(b->out, ec); return b;
}
float build_part(const GameBuild& b) { // how much of it is done, 0 to 1
    const BuildStage s = b.stage; const uint32_t d = b.done, n = b.total; const float from = b.shaders_only ? .03f : .70f;
    return s == BuildStage::compile && n ? 0.08f + 0.58f * d / n : s == BuildStage::link ? 0.67f : s == BuildStage::shaders ? from : s == BuildStage::pipelines ? from + (n ? (1 - from) * d / n : 0) : s == BuildStage::spu ? 0.05f : s == BuildStage::ppu ? 0.03f : 0.01f;
}
std::wstring build_says(const GameBuild& b) {
    static const wchar_t* names[] = { L"", L"Checking the EBOOT", L"Translating the game's code", L"Translating the SPU programs", L"Compiling", L"Linking", L"Collecting the shaders from your copy", L"Preparing the shaders for your graphics card", L"Done", L"Failed", L"Cancelled" };
    const BuildStage s = b.stage; const uint32_t d = b.done, n = b.total; return names[(int)s] + (s == BuildStage::compile ? L"  " + std::to_wstring(d) + L" of " + std::to_wstring(n) + L" files" : s == BuildStage::pipelines && n ? L"  " + std::to_wstring(d) + L" of " + std::to_wstring(n) : std::wstring());
}

// ---- without the window: what is wrong, for a program that started this one. Each has an exit code of its own (docs/LAUNCHER.md, recomplauncher.json)
struct Trouble { int code; std::string input, text; }; // input: which of the player's files it is about: game, update, dlc1 to dlc3
std::string plain(std::string s) { // the window's words without its buttons
    static const std::pair<const char*, const char*> words[] = { { "\n", " " }, { ", then SCAN AGAIN", "" }, { " Then SCAN AGAIN.", "" }, { " in the DATA FOLDER", "" }, { "Put the game (", "Choose the game (" }, { "put the game here as a folder", "choose the game as a folder" } };
    for (auto& [a, b] : words) for (size_t at; (at = s.find(a)) != std::string::npos;) s.replace(at, strlen(a), b); return s;
}
#pragma clang diagnostic push
#pragma clang diagnostic error "-Wswitch" // as status_line: every status says what is missing
Trouble trouble(const Info& i) {
    const std::string discs = "USA BCUS98234, Europe BCES01007 or Asia BCAS25008";
    switch (i.status) {
    case Status::no_folder: case Status::no_game: return { 20, "game", "Killzone 3 was not found there. Choose the folder that holds PS3_GAME, or a decrypted .iso (" + discs + ")." };
    case Status::iso_problem: return { 21, "game", plain(i.detail) };
    case Status::other_disc: return { 22, "game", "This disc is " + i.sfo.title_id + ", not one K3XPC knows. It needs Killzone 3 (" + discs + ")." };
    case Status::bad_archive: return { 23, "game", plain(i.detail) };
    case Status::no_update: return { 24, "update", i.detail.empty() ? "Update 1.14 was not found there. Choose its extracted folder, the one that holds USRDIR." : "This is not update 1.14: " + plain(i.detail) + "." };
    case Status::no_update_data: if (!i.detail.empty()) return { 35, "", "Putting the update together failed: " + plain(i.detail) };
        return { 25, "update", "The update's patches are missing: patch_data_ps3_sp and patch_data_ps3_mp must be in its USRDIR. Extract update 1.14 again." };
    case Status::no_added_data: return { 26, "update", i.added.odd ? "The update's added_data_ps3.psarc is damaged or a different file." : i.added.locked ? "The update's added_data_ps3.psarc.edat is still encrypted. K3XPC needs it decrypted, as USRDIR\\added_data_ps3.psarc." : "The update's added data is missing. K3XPC needs it decrypted, as USRDIR\\added_data_ps3.psarc." };
    case Status::no_eboot: return { 27, "update", "Update 1.14 has no EBOOT.elf. K3XPC needs its EBOOT decrypted, as USRDIR\\EBOOT.elf." };
    case Status::encrypted: return { 28, "update", "The update's EBOOT is still encrypted. K3XPC needs it decrypted, as USRDIR\\EBOOT.elf." };
    case Status::not_elf: return { 29, "update", "The update's EBOOT.elf is not a PS3 program." };
    case Status::other_copy: return { 29, "update", "This EBOOT.elf is not the one of Killzone 3's update 1.14." };
    case Status::checking: case Status::combining: case Status::building: case Status::build_failed: case Status::ready: break;
    case Status::needs_build: return { 31, "", "The game code has not been built for this copy and this version of K3XPC yet. Run the setup again." };
    case Status::needs_shaders: return { 31, "", "The shaders have not been prepared yet. Run the setup again." };
    }
    return { 0, "", "" };
}
#pragma clang diagnostic pop
// The map packs given must be some: the window leaves out what it cannot use, but here the player chose that very file
Trouble dlc_trouble() {
    for (int n = 1; n <= 3; n++) if (int is = 0; !given_dlc[n].empty()) if (const PackState s = dlc_check(given_dlc[n], is); s != PackState::whole)
        return { 30, "dlc" + std::to_string(n), s == PackState::encrypted ? "This map pack is still encrypted. K3XPC needs it decrypted." : "This file is damaged or not a map pack of Killzone 3." };
    return { 0, "", "" };
}
Status checked() { check(); for (;; Sleep(10)) { std::lock_guard g(info_lock); if (info.status != Status::checking && info.status != Status::combining) return info.status; } } // check, and wait for what it finds
