// kz2 <path to decrypted EBOOT.elf>: loads the original data segments and runs the recompiled entry point.
#include "cpus.h"
#include "runtime.h"
#include "game_build.h"
#include "launcher.h"
#include "launcher_online.h"
#include "rsx_backend.h"
#include "hle.h"
#include "kbm.h"
#include "port_menu.h"
#include "port_settings.h"
#include "port_text.h"
#include "sdl_pad.h"
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#ifdef _WIN32
#include <shellapi.h>
#else
#include <unistd.h>
#include "../../linux/include/deck_clock.h"
#endif
#include <cstdio>
#include <cstring>
#include <share.h>
#include <io.h>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

namespace rsx { int list_make(const std::filesystem::path& out, const std::vector<std::filesystem::path>& from); } // gpu/foresee.cpp
// --build-game EBOOT.elf [folder] [--threads N] [--shaders-only]: builds the game module as the launcher does on first launch, with progress on the console
static int build_game(int argc, char** argv) {
    static GameBuild b; b.root = game_install_root(); b.eboot = argv[2]; b.out = argc > 3 ? std::filesystem::path(argv[3]) : b.root / "game";
    for (int n = 1; n <= 3; n++) if (const wchar_t* e = _wgetenv((L"KZ_DLC_" + std::to_wstring(n)).c_str()); e && *e != L'-') b.dlc[n] = e; // map packs, as for a run without the launcher
    if (const char* e = getenv("KZ_BUILD_JOBS")) b.jobs = (unsigned)atoi(e);
    for (int i = 2; i + 1 < argc; i++) if (!strcmp(argv[i], "--threads")) b.jobs = (unsigned)atoi(argv[i + 1]); // as the launcher's THREADS; 0 or none: AUTO
    for (int i = 3; i < argc; i++) if (!strcmp(argv[i], "--shaders-only")) { b.shaders_only = true; if (i == 3) b.out = b.root / "game"; } // as the launcher's PREPARE SHADERS
    double cancel = 1e9; for (int i = 2; i + 1 < argc; i++) if (!strcmp(argv[i], "--cancel-after")) cancel = atof(argv[i + 1]); // seconds: as the launcher's CANCEL (tests)
    std::filesystem::create_directories(b.out); const ULONGLONG t0 = GetTickCount64();
    std::thread t([] { game_build_run(b); });
    static const char* names[] = { "idle", "checking the EBOOT", "recompiling the PPU code", "recompiling the SPU programs", "compiling", "linking", "collecting the shaders", "preparing the shaders", "done", "failed", "cancelled" };
    for (BuildStage last = BuildStage::idle;;) {
        const BuildStage s = b.stage; if (s != last || s == BuildStage::compile || s == BuildStage::pipelines) { printf("\r%-30s %u/%u  %5.1f s   ", names[(int)s], b.done.load(), b.total.load(), (GetTickCount64() - t0) / 1000.0); fflush(stdout); last = s; }
        if (s == BuildStage::done || s == BuildStage::failed || s == BuildStage::cancelled) break; if ((GetTickCount64() - t0) / 1000.0 >= cancel) b.cancel = true; Sleep(250);
    }
    t.join(); printf("\n"); if (b.stage != BuildStage::done) { printf("%s\n", b.message().c_str()); return 1; } return 0;
}

// --prepare-shaders GPU_DIR ARCHIVE EBOOT LIST KNOWN [THREADS [--pack N FILE]..]: the shaders of the player's copy, compiled into the driver's cache (game_build.cpp runs it)
static int prepare_shaders(int argc, wchar_t** argv) {
    rsx::PrepareShaders w; w.gpu = std::filesystem::path(argv[2]).string(); w.archive = argv[3]; w.eboot = argv[4]; w.list = argv[5]; w.known = argv[6]; w.threads = argc > 7 ? (unsigned)std::max(0, _wtoi(argv[7])) : 0;
    for (int i = 8; i + 2 < argc; i += 3) if (!wcscmp(argv[i], L"--pack")) w.packs.push_back({ _wtoi(argv[i + 1]), argv[i + 2] }); // the map packs (DLC) the player has
    const int n = rsx::prepare_pipelines(w, [](unsigned d, unsigned t) { static unsigned last = ~0u; if (d != last) { printf("prepared %u of %u\n", d, t); fflush(stdout); last = d; } });
    if (n < 0) return 1; printf("done: %d\n", n); return 0;
}

// --read-shaders GPU_DIR ARCHIVE THREADS [--pack N FILE]..: only the first step of it, collecting the shader programs, which the launcher has done while the game's code is compiled. THREADS 0: as few and as quietly as while a game runs
static int read_shaders(int argc, wchar_t** argv) {
    rsx::PrepareShaders w; w.gpu = std::filesystem::path(argv[2]).string(); w.archive = argv[3]; w.threads = (unsigned)std::max(0, _wtoi(argv[4]));
    for (int i = 5; i + 2 < argc; i += 3) if (!wcscmp(argv[i], L"--pack")) w.packs.push_back({ _wtoi(argv[i + 1]), argv[i + 2] });
    return rsx::read_programs(w) ? 0 : 1;
}

#ifdef K3XPC_GUI
// The logs of the last five runs: k3xpc.log is the newest, k3xpc.1.log the one before it, up to k3xpc.4.log. A player who starts K3XPC again after a crash still has the log that says why.
// A run that logged nothing (the launcher opened and closed) takes no place. While another K3XPC still writes to k3xpc.log it cannot be moved, and all of them stay as they are.
static void keep_logs(const std::filesystem::path& dir) {
    namespace fs = std::filesystem; std::error_code ec; const fs::path now = dir / "k3xpc.log", aside = dir / "k3xpc.old"; auto nth = [&](int n) { return dir / ("k3xpc." + std::to_string(n) + ".log"); };
    const auto size = fs::file_size(now, ec); if (ec || !size) return;
    fs::rename(now, aside, ec); if (ec) return;
    for (int n = 4; n > 1; n--) if (fs::exists(nth(n - 1), ec)) fs::rename(nth(n - 1), nth(n), ec);
    fs::rename(aside, nth(1), ec);
}
#endif
#ifndef _WIN32
// Ends at once: ending the usual way destroys the condition variables that worker threads still wait on, and glibc then waits for those threads for ever.
static int run(int argc, char** argv);
int main(int argc, char** argv) { const int r = run(argc, argv); kz_log_flush(); fflush(nullptr); _exit(r); }
static int run(int argc, char** argv) {
#else
int main(int argc, char** argv) {
    if (argc == 3 && !strcmp(argv[1], "--no-memory")) { // the game that ended for want of memory says so (runtime.cpp, memory_told); before anything touches the logs
        MessageBoxW(nullptr, text_wide(tr("Windows has run out of memory, so the game had to close. Close other programs and start it again.", atoi(argv[2]))).c_str(), L"K3XPC", MB_OK | MB_ICONWARNING | MB_SETFOREGROUND | MB_TOPMOST); return 0; }
#endif
    launcher_args(argc, argv);
#ifdef K3XPC_GUI
    // K3XPC.exe is a windowed program: started from Explorer it has nowhere to print, so its log goes to <install>/userdata/k3xpc.log.
    // Given somewhere (a redirected file, or the pipe of the launcher's own --prepare-shaders), it keeps it; --build-game from a
    // terminal prints there.
#ifndef _WIN32
    if (!isatty(2) && argc < 2 + (argc == 2 && !strcmp(argv[1], "--play"))) { // started from Steam or the desktop: the log goes to ~/K3XPC/userdata/k3xpc.log
        const auto dir = game_install_root() / "userdata"; std::error_code ec; std::filesystem::create_directories(dir, ec); keep_logs(dir);
        if (FILE* f = fopen((dir / "k3xpc.log").c_str(), "w")) { dup2(fileno(f), 2); dup2(fileno(f), 1); fclose(f); setvbuf(stderr, nullptr, _IONBF, 0); }
    }
#else
    if (HANDLE e = GetStdHandle(STD_ERROR_HANDLE); !e || e == INVALID_HANDLE_VALUE) {
        if (argc >= 3 && !strcmp(argv[1], "--build-game") && AttachConsole(ATTACH_PARENT_PROCESS)) { FILE* x; freopen_s(&x, "CONOUT$", "w", stdout); freopen_s(&x, "CONOUT$", "w", stderr); }
        else {
            const auto dir = game_install_root() / "userdata"; std::error_code ec; std::filesystem::create_directories(dir, ec); keep_logs(dir);
            FILE* x; FILE* f = _wfsopen((dir / "k3xpc.log").c_str(), L"w", _SH_DENYWR); // others may read it while the game runs, but a second K3XPC cannot empty it
            if (f && !_wfreopen_s(&x, L"NUL", L"w", stderr) && !_dup2(_fileno(f), _fileno(stderr))) { fclose(f); setvbuf(stderr, nullptr, _IONBF, 0); _dup2(_fileno(stderr), _fileno(stdout)); }
        }
    }
#endif
#endif
    if (argc >= 3 && !strcmp(argv[1], "--build-game")) return build_game(argc, argv);
#ifndef _WIN32
    std::vector<std::wstring> words; std::vector<wchar_t*> wide; for (int i = 0; i < argc; i++) words.push_back(std::filesystem::path(argv[i]).wstring()); for (auto& x : words) wide.push_back(x.data()); wide.push_back(nullptr);
    if (argc >= 7 && !strcmp(argv[1], "--prepare-shaders")) return prepare_shaders(argc, wide.data()); if (argc >= 5 && !strcmp(argv[1], "--read-shaders")) return read_shaders(argc, wide.data());
#else
    if (argc >= 7 && !strcmp(argv[1], "--prepare-shaders")) { int n = 0; wchar_t** w = CommandLineToArgvW(GetCommandLineW(), &n); return w && n >= 7 ? prepare_shaders(n, w) : 1; } // folders of any name: not through the local code page
    if (argc >= 5 && !strcmp(argv[1], "--read-shaders")) { int n = 0; wchar_t** w = CommandLineToArgvW(GetCommandLineW(), &n); return w && n >= 5 ? read_shaders(n, w) : 1; }
#endif
    if (argc >= 4 && !strcmp(argv[1], "--make-list")) { std::vector<std::filesystem::path> from(argv + 3, argv + argc); const int n = rsx::list_make(argv[2], from); printf("%d pipelines listed, by the hashes of their programs only\n", n); return n < 0; } // for the package
    cpu_count(); // sets the affinity asked for by tests, before there are threads
    SdlPadSession sdl_pads; // SDL initialization and shutdown belong to the host main thread
    // Without arguments: the launcher (the player's copy, the first build, Play); with them: kz2 <EBOOT.elf> [user folder]
    std::string eboot_path, user_path; const bool direct = argc == 2 && !strcmp(argv[1], "--play"); // the launcher's DESKTOP SHORTCUT
    if (argc < 2 || direct) {
#ifdef _WIN32
        DWORD ids[2]; if (GetConsoleProcessList(ids, 2) == 1) ShowWindow(GetConsoleWindow(), SW_HIDE); // started from Explorer: nobody reads this console
#endif
        const LaunchChoice c = launcher_run(direct); if (!c.play) return 0;
        eboot_path = c.eboot.string(); user_path = c.user.string();
        const auto root = game_install_root(); // the player's shaders (game_build.cpp), unless named otherwise
        if (!getenv("KZ_DISC") && !c.disc.empty()) _putenv_s("KZ_DISC", c.disc.string().c_str()); // the disc the update goes with (fs.cpp)
        if (!getenv("KZ_ADDED_DATA")) _wputenv_s(L"KZ_ADDED_DATA", c.added.empty() ? L"-" : c.added.wstring().c_str()); // the update's added data (fs.cpp)
        for (int n = 1; n <= 3; n++) if (const std::wstring v = L"KZ_DLC_" + std::to_wstring(n); !_wgetenv(v.c_str())) _wputenv_s(v.c_str(), c.dlc[n].empty() ? L"-" : c.dlc[n].wstring().c_str()); // the map packs (fs.cpp)
        if (!getenv("KZ_KNOWN_PIPELINES")) _wputenv_s(L"KZ_KNOWN_PIPELINES", (root / "game/shaders/pipelines_known.bin").wstring().c_str());
        if (!getenv("KZ_GPU_CACHE")) _putenv_s("KZ_GPU_CACHE", (c.user / "gpu").string().c_str());
    } else { eboot_path = argv[1]; user_path = argc > 2 ? argv[2] : "userdata"; }
    if (!getenv("KZ_BUGS")) _putenv_s("KZ_BUGS", (std::filesystem::path(user_path) / "bug_reports").string().c_str()); // F9: a picture and a recording of two frames (rsx_main.cpp), however the game was started
    FILE* f = fopen(eboot_path.c_str(), "rb");
    if (!f) { fprintf(stderr, "cannot open %s\n", eboot_path.c_str()); return 1; }
    _fseeki64(f, 0, SEEK_END); std::vector<u8> elf((size_t)_ftelli64(f)); rewind(f);
    if (fread(elf.data(), 1, elf.size(), f) != elf.size()) { fprintf(stderr, "short read\n"); return 1; }
    fclose(f);
    if (elf.size() < 64 || ld32(elf.data()) != 0x7F454C46) { fprintf(stderr, "not an ELF file\n"); return 1; }

    mem_init();
    u64 entry = ld64(&elf[24]), ph = ld64(&elf[32]); u32 tls[3] = {}, malloc_page = 0x100000;
    for (u32 i = 0, n = ld16(&elf[56]); i < n; i++) {
        u8* p = &elf[ph + i * 56];
        u32 type = ld32(p), va = (u32)ld64(p + 16), fsz = (u32)ld64(p + 32), msz = (u32)ld64(p + 40); u64 off = ld64(p + 8);
        if (off + fsz > elf.size()) { fprintf(stderr, "segment outside file\n"); return 1; }
        if (type == 1 && msz) { mem_commit(va, msz); memcpy(g_mem + va, &elf[off], fsz); }
        if (type == 7) { tls[0] = va; tls[1] = fsz; tls[2] = msz; }
    }

    // The executable must be the one the code was generated from, otherwise addresses do not line up.
    // The game module: built from the player's EBOOT by the launcher (game\\), or next to the exe by CMake; KZ_GAME_MODULE names another one
    std::wstring module; if (const wchar_t* e = _wgetenv(L"KZ_GAME_MODULE")) module = e; else { const auto root = game_install_root(); module = (std::filesystem::exists(root / "game" / KZ_GAME_MODULE_FILE) ? root / "game" / KZ_GAME_MODULE_FILE : root / KZ_GAME_MODULE_FILE).wstring(); } // built by the launcher, or by CMake next to the exe
    if (const char* e = kz_game_attach(module.c_str())) { fprintf(stderr, "%s: %ls\n", e, module.c_str()); return 1; }
    u32 code = ld32(g_mem + (u32)entry);
    if (code < kz_text_begin || code >= kz_text_end || !kz_func_table[(code - kz_text_begin) / 4]) { fprintf(stderr, "this EBOOT does not match the recompiled code\n"); return 1; }
    fs_init(eboot_path.c_str(), user_path.c_str()); // before anybody asks for an import: with that online play starts, and it reads the player's folder
    u32 named = 0, done = 0;
    for (u32 i = 0; i < kz_import_count; i++) if (const char* n = import_name(kz_imports[i].nid)) { named++; done += import_lookup(n) != nullptr; }
    memory_log();
    kz_log("loaded: entry %08X, %u functions, %u imports (%u named, %u implemented)", code, kz_func_count, kz_import_count, named, done);

    port_settings_load(); port_menu_init(); kbm_init(); movie_pause_start();

    // process arguments, laid out on the main stack
    GuestThread* t = thread_new((u32)entry, 0, 1001, 0x100000, "main", false);
    PPUContext& c = t->ctx;
    u32 args = (u32)c.r[1] - 0x100; c.r[1] = args - 0x100;
    const char* path = "/dev_bdvd/PS3_GAME/USRDIR/EBOOT.BIN";
    strcpy((char*)g_mem + args + 0x20, path);
    st64(g_mem + args, args + 0x20); st64(g_mem + args + 8, 0); st64(g_mem + args + 16, 0);
    c.r[3] = 1; c.r[4] = args; c.r[5] = args + 16; c.r[6] = 0;
    c.r[7] = t->id; c.r[8] = tls[0]; c.r[9] = tls[1]; c.r[10] = tls[2]; c.r[11] = entry; c.r[12] = malloc_page;
    profile_start(); thread_start(t);
#ifndef _WIN32
    deck_clock_start();
#endif
#ifdef KZ_SDL3_PADS
    // SDL HIDAPI creates its Windows device-notification window on this thread.
    // Keep dispatching device changes while the guest thread runs, without busy polling.
    const HANDLE game_thread = t->handle;
    for (;;) {
        const DWORD wait = MsgWaitForMultipleObjectsEx(1, &game_thread, sdl_pad_poll_gyro(), QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        if (wait == WAIT_TIMEOUT) continue;
        if (wait == WAIT_FAILED) { WaitForSingleObject(game_thread, INFINITE); break; }
        if (wait != WAIT_OBJECT_0 + 1) break;
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg); DispatchMessageW(&msg);
        }
    }
#else
    WaitForSingleObject(t->handle, INFINITE);
#endif
    kz_log("main thread returned");
    return 0;
}
