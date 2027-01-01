// Guest memory, threads, call dispatch and fatal-error reporting.
#include "runtime.h"
#include "cpus.h"
#include "gcm.h"
#include "port_text.h"
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <process.h>
#include <algorithm>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <csignal>
#include <cstdlib>
#include <exception>
#ifdef _WIN32
#include <new.h>
#else
#include <cerrno>
#include <cstring>
#include <ctime>
#include <dlfcn.h>
#include <new>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <unistd.h>
#endif
#include <stdexcept>
#include <utility>
#include <map>
#include <mutex>
#include <condition_variable>
#include <string>
#include <thread>
#include <vector>

u8* g_mem;
PPUFunc** kz_func_table;
static thread_local GuestThread* tl_thread;

// The log is written by a thread of its own (28 Dec 2026). Before, whoever had something to tell wrote it to the disk itself, and with the disk busy (a download manager at work) the thread that draws stood still for up to
// 1.3 s at its status lines, every 300 frames. The buffer is fixed, so telling something takes no memory and works in a crash; when it is full (1 MB, over an hour of play on average) tellers wait for the disk as before, nothing is dropped.
static constexpr u64 LOG_ROOM = 1 << 20; static char log_ring[LOG_ROOM]; static std::atomic<u64> log_told{ 0 }, log_kept{ 0 }; static SRWLOCK log_lock = SRWLOCK_INIT; static std::atomic<DWORD> log_writer{ 0 };
static void log_write() {
    log_writer = GetCurrentThreadId(); SetThreadDescription(GetCurrentThread(), L"log");
    for (u64 at = 0;;) {
        u64 to; while ((to = log_told.load()) == at) log_told.wait(at);
        while (at != to) { const u64 o = at % LOG_ROOM, n = std::min(to - at, LOG_ROOM - o); fwrite(log_ring + o, 1, n, stderr); at += n; }
        fflush(stderr); log_kept = at;
    }
}
static void log_tell(const char* s, u64 n) {
    static std::once_flag once; std::call_once(once, [] { atexit(kz_log_flush); std::thread(log_write).detach(); });
    AcquireSRWLockExclusive(&log_lock); const u64 at = log_told.load(); while (at + n - log_kept.load() > LOG_ROOM) Sleep(1);
    for (u64 i = 0; i < n;) { const u64 o = (at + i) % LOG_ROOM, m = std::min(n - i, LOG_ROOM - o); memcpy(log_ring + o, s + i, m); i += m; }
    log_told = at + n; ReleaseSRWLockExclusive(&log_lock); log_told.notify_one();
}
void kz_log_flush() { // no locks: also for crashes
    if (GetCurrentThreadId() == log_writer.load()) return; const u64 to = log_told.load(); const ULONGLONG t = GetTickCount64(); while (log_kept.load() < to && GetTickCount64() - t < 5000) Sleep(1);
}
void kz_end(int code) { kz_log_flush(); fflush(nullptr); TerminateProcess(GetCurrentProcess(), code); for (;;) Sleep(INFINITE); }
void kz_log(const char* fmt, ...) {
    char b[2048], l[2112]; int n; va_list v; va_start(v, fmt); vsnprintf(b, sizeof b, fmt, v); va_end(v);
    static const bool times = [] { const char* e = getenv("KZ_LOG_TIME"); return e && *e == '1'; }(); static const ULONGLONG t0 = GetTickCount64(); // KZ_LOG_TIME=1: milliseconds since the start before each line
    if (times) n = snprintf(l, sizeof l, "%6llu [%u] %s\n", GetTickCount64() - t0, tl_thread ? tl_thread->id : 0, b); else n = snprintf(l, sizeof l, "[%u] %s\n", tl_thread ? tl_thread->id : 0, b);
    log_tell(l, (u64)n);
}

bool guest_mapped(u32 a) {
    MEMORY_BASIC_INFORMATION m;
    return VirtualQuery(g_mem + a, &m, sizeof m) && m.State == MEM_COMMIT && !(m.Protect & (PAGE_NOACCESS | PAGE_GUARD));
}

static void dump(PPUContext& c) {
    fprintf(stderr, "  lr %08X ctr %08X cr %08X\n", (u32)c.lr, (u32)c.ctr, cr_get(c));
    for (int i = 0; i < 32; i++) fprintf(stderr, "  r%-2d %016llX%s", i, c.r[i], i % 4 == 3 ? "\n" : "");
    fprintf(stderr, "  guest stack:");
    u32 sp = (u32)c.r[1];
    for (int i = 0; i < 24 && sp && !(sp & 7) && guest_mapped(sp) && guest_mapped(sp + 16); i++) {
        fprintf(stderr, " %08X", (u32)ld64(g_mem + sp + 16));
        u32 up = (u32)ld64(g_mem + sp);
        if (up <= sp) break;
        sp = up;
    }
    fprintf(stderr, "\n");
    if (getenv("KZ_DUMP_MEM")) for (u32 at = (u32)c.r[1] & ~3u, i = 0; i < 2048 && guest_mapped(at); i++, at += 4) { // texts that the stack points to
        const u32 t = ld32(g_mem + at); if (t < 0x10000 || t >= 0xE0000000 || !guest_mapped(t) || !guest_mapped(t + 96)) continue; for (u32 o : { 0u, 16u }) { int n = 0; while (n < 80 && g_mem[t + o + n] >= 32) n++; if (n > 3) fprintf(stderr, "  [r1+%X] %08X+%u \"%.*s\"\n", i * 4, t, o, n, (const char*)g_mem + t + o); }
    }
    if (getenv("KZ_DUMP_MEM")) for (int i = 3; i < 32; i++) { // memory that registers point to
        u32 a = (u32)c.r[i] & ~15u; if (a < 0x1000000 || i == 13 || !guest_mapped(a - 64) || !guest_mapped(a + 255)) continue;
        for (u32 k = a - 64; k < a + 192; k += 32) { if (k == a - 64) fprintf(stderr, "  r%d:\n", i); fprintf(stderr, "      %08X:", k); for (u32 w = 0; w < 32; w += 4) fprintf(stderr, " %08X", ld32(g_mem + k + w)); fprintf(stderr, "\n"); }
    }
}

// Running out of memory. The memory the PC has and what is left of it: at the start and at every end by a failure. A little is kept back, so that there is room to say so.
static std::atomic<bool> no_memory{ false }; static void* spare = VirtualAlloc(nullptr, 24 << 20, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE); static void spare_give() { if (void* s = std::exchange(spare, nullptr)) VirtualFree(s, 0, MEM_RELEASE); }
struct MemoryLeft { u64 all, free, limit, left; }; static MemoryLeft memory_left() { MEMORYSTATUSEX m{ sizeof m }; GlobalMemoryStatusEx(&m); return { m.ullTotalPhys >> 20, m.ullAvailPhys >> 20, m.ullTotalPageFile >> 20, m.ullAvailPageFile >> 20 }; }
static bool playing = false; // the game itself, not the launcher or the preparing of shaders
void memory_log() { playing = true; const MemoryLeft m = memory_left(); kz_log("memory: %llu MB, %llu free; with the page file %llu MB, %llu left", m.all, m.free, m.limit, m.left); }
static void memory_told() { // after the reason has been written
    const MemoryLeft m = memory_left(); spare_give(); fprintf(stderr, "  memory: %llu MB, %llu free; with the page file %llu MB, %llu left\n", m.all, m.free, m.limit, m.left); fflush(stderr);
#ifdef _WIN32
    // The player is told too, by a K3XPC of its own (main.cpp, --no-memory): this one is about to end, and only then is there memory again. KZ_MEMORY_BOX=0: not
    if (!playing || !(no_memory || m.left < 300)) return; if (const char* e = getenv("KZ_MEMORY_BOX"); e && *e == '0') return;
    wchar_t me[1024], cmd[1100]; if (!GetModuleFileNameW(nullptr, me, 1024)) return; swprintf(cmd, 1100, L"\"%ls\" --no-memory %d", me, text_lang()); STARTUPINFOW si{ sizeof si }; PROCESS_INFORMATION pi;
    if (CreateProcessW(me, cmd, nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) AllowSetForegroundWindow(pi.dwProcessId);
#endif
}

static thread_local const CONTEXT* fault_context; // the host registers of an access violation: generated functions keep the guest's registers in them, so they say more than those of the context
#ifdef _WIN32
#define KZ_REG(win, lin) fault_context->win
#else
#define KZ_REG(win, lin) (unsigned long long)((const ucontext_t*)fault_context)->uc_mcontext.gregs[REG_##lin]
#endif
static void fatal_memory() { // tests: KZ_FATAL_MEM=FILE,FROM,TO,FROM,TO..: this guest memory as it was at the failure, one range after the other, then 16 KB of the host stack
    static const char* const e = getenv("KZ_FATAL_MEM"); if (!e) return; std::string n = e; const size_t c = n.find(','); if (c == n.npos) return; const char* p = e + c; n.resize(c); struct R { u32 a, b; std::vector<u8> d; }; std::vector<R> v;
    while (*p == ',') { char* q; const u32 a = strtoul(p + 1, &q, 16), b = strtoul(q + 1, &q, 16); p = q; v.push_back({ a, b, std::vector<u8>(b - a) }); }
    for (auto& r : v) { SIZE_T got; for (u32 o = 0; o < r.b - r.a; o += 0x1000) ReadProcessMemory(GetCurrentProcess(), g_mem + r.a + o, r.d.data() + o, 0x1000, &got); }
    std::vector<u8> st(0x4000); SIZE_T got; const u64 sp = fault_context ? KZ_REG(Rsp, RSP) : (u64)_AddressOfReturnAddress(); for (u32 o = 0; o < 0x4000; o += 0x1000) ReadProcessMemory(GetCurrentProcess(), (void*)(sp + o), st.data() + o, 0x1000, &got);
    if (FILE* f = fopen(n.c_str(), "wb")) { for (auto& r : v) fwrite(r.d.data(), 1, r.d.size(), f); fwrite(st.data(), 1, st.size(), f); fclose(f); }
}
[[noreturn]] void kz_fatal(PPUContext* ctx, const char* fmt, ...) {
    static std::mutex m; m.lock(); // the first failure is the one reported; later ones block here until exit
    fatal_memory();
    char b[2048]; va_list v; va_start(v, fmt); vsnprintf(b, sizeof b, fmt, v); va_end(v);
    kz_log_flush(); fprintf(stderr, "\nFATAL on thread %u (%s): %s\n", tl_thread ? tl_thread->id : 0, tl_thread ? tl_thread->name.c_str() : "host", b);
    if (fault_context) fprintf(stderr, "  host rax %llX rcx %llX rdx %llX rbx %llX rsp %llX rbp %llX rsi %llX rdi %llX\n  host r8 %llX r9 %llX r10 %llX r11 %llX r12 %llX r13 %llX r14 %llX r15 %llX; guest memory at %llX\n", KZ_REG(Rax, RAX), KZ_REG(Rcx, RCX), KZ_REG(Rdx, RDX), KZ_REG(Rbx, RBX), KZ_REG(Rsp, RSP), KZ_REG(Rbp, RBP), KZ_REG(Rsi, RSI), KZ_REG(Rdi, RDI), KZ_REG(R8, R8), KZ_REG(R9, R9), KZ_REG(R10, R10), KZ_REG(R11, R11), KZ_REG(R12, R12), KZ_REG(R13, R13), KZ_REG(R14, R14), KZ_REG(R15, R15), (u64)g_mem);
    if (ctx) dump(*ctx);
    memory_told(); if (gcm_flips()) gcm_report();
    kz_end(3);
}

void kz_bad_call(PPUContext& c, u32 from, u32 to) { kz_fatal(&c, "call from %08X to %08X, which is not a known function", from, to); }
void kz_bad_jump(PPUContext& c, u32 from, u32 to) { kz_fatal(&c, "jump from %08X to unexpected target %08X", from, to); }
void kz_trap(PPUContext& c, u32 at) { kz_fatal(&c, "trap instruction at %08X", at); }
void kz_unimplemented(PPUContext& c, u32 at, u32 w) { kz_fatal(&c, "unimplemented instruction %08X at %08X", w, at); }

// ---- the game's clock. It stands still while the game is paused from outside (a paused movie, movie_pause.cpp), and goes on from there afterwards:
// the time base, the system time and the times of sound blocks all come from it. {stopped at, time lost} change together, as one published pair.
struct GuestClock { s64 stopped, lost; }; static GuestClock clocks[64]; static std::atomic<const GuestClock*> clock_now{ &clocks[0] }; static std::mutex clock_lock;
static s64 qpc() { LARGE_INTEGER t; QueryPerformanceCounter(&t); return t.QuadPart; }
#ifdef _WIN32
static const u64 qpc_hz = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return (u64)f.QuadPart; }();
#else
static constexpr u64 qpc_hz = 10000000; // winlite.cpp's; a constant, because the divisions below are done some 10,000 times a frame
#endif
static u64 guest_qpc() { const GuestClock* c = clock_now.load(std::memory_order_acquire); return (u64)((c->stopped ? c->stopped : qpc()) - c->lost); }
void kz_clock_stop(bool stop) {
    std::lock_guard g(clock_lock); const GuestClock* c = clock_now.load(); if (stop == (c->stopped != 0)) return; static u32 n = 0; GuestClock& next = clocks[++n % 64];
    next = stop ? GuestClock{ qpc(), c->lost } : GuestClock{ 0, c->lost + (qpc() - c->stopped) }; clock_now.store(&next, std::memory_order_release);
}
u64 kz_guest_us() { const u64 q = guest_qpc(); return q / qpc_hz * 1000000ull + q % qpc_hz * 1000000ull / qpc_hz; }
u64 kz_timebase() { // 79.8 MHz, the rate the engine is told by sys_time_get_timebase_frequency
    const u64 q = guest_qpc(); return q / qpc_hz * 79800000ull + q % qpc_hz * 79800000ull / qpc_hz;
}

// ---- memory
// User memory: 256 MB, up to the mapped region at MAP_LO. The console has 213 MB; the engine takes what is free minus 106 MB as its heap
// (sub_00060C40), and update 1.29's menus with the port's additions (a 14 KB longer main menu) no longer fit the 107 MB the console's
// budget gives it ("Out of memory!"). With 256 MB it gets 150 MB; nothing else changes.
static constexpr u32 HEAP_LO = 0x20000000, HEAP_HI = 0x30000000;
static std::mutex mem_lock;
static std::map<u32, u32> mem_blocks;
static u32 mem_used;

// The console's video memory is a section with two views. The game uses the one in its address space, whose pages the renderer protects to learn what changes (gpu/watch.cpp). The renderer's own copies
// go through the second one, which is never protected: a page whose protection was ever changed costs a trip into the kernel at its next write, and moving the 130 MB of Killzone 3's texture
// pool took 20 ms instead of 6. KZ_LOCAL_VIEW=0: ordinary memory, one view.
static constexpr u32 VIDEO = 0xC0000000, VIDEO_SIZE = 0x0F900000; u8* g_video;
void mem_commit(u32 a, u32 n) {
    if (g_video && a == VIDEO && n == VIDEO_SIZE) return; // it is there from the start
    if (!VirtualAlloc(g_mem + a, n, MEM_COMMIT, PAGE_READWRITE)) kz_fatal(nullptr, "cannot commit %u bytes at %08X (error %lu)", n, a, GetLastError());
}
// The area for shared memory objects consists of placeholders, so that an object (a page file section) can be mapped at several addresses at once
// and its pages are really the same memory. The rest of the address space is reserved normally and committed on demand.
#ifndef KZ_MAP_HI // a debugging build may need part of the range for itself
#define KZ_MAP_HI 0xC0000000
#endif
static constexpr u32 MAP_LO = 0x30000000, MAP_HI = KZ_MAP_HI;
static std::mutex view_lock; static std::map<u32, u32> view_free; // placeholder runs: address -> size
#ifdef _WIN32
static decltype(&VirtualAlloc2) p_alloc2; static decltype(&MapViewOfFile3) p_map3; static decltype(&UnmapViewOfFile2) p_unmap2;
void mem_init() {
    HMODULE k = GetModuleHandleW(L"kernelbase.dll"); p_alloc2 = (decltype(p_alloc2))GetProcAddress(k, "VirtualAlloc2"); p_map3 = (decltype(p_map3))GetProcAddress(k, "MapViewOfFile3"); p_unmap2 = (decltype(p_unmap2))GetProcAddress(k, "UnmapViewOfFile2");
    if (!p_alloc2 || !p_map3 || !p_unmap2) kz_fatal(nullptr, "Windows 10 version 1803 or newer is needed");
    const u64 all = (1ull << 32) + 0x10000;      // one extra 64 KB that stays unmapped catches accesses running off the top
    g_mem = (u8*)p_alloc2(nullptr, nullptr, all, MEM_RESERVE | MEM_RESERVE_PLACEHOLDER, PAGE_NOACCESS, nullptr, 0);
    if (!g_mem) kz_fatal(nullptr, "cannot reserve guest address space (error %lu)", GetLastError());
    if (getenv("KZ_KBM_LOG")) kz_log("guest memory at %p", g_mem); // for tools that look into a running test
    auto normal = [&](u64 a, u64 n) { if (!p_alloc2(nullptr, g_mem + a, n, MEM_RESERVE | MEM_REPLACE_PLACEHOLDER, PAGE_READWRITE, nullptr, 0)) kz_fatal(nullptr, "cannot set up guest address space (error %lu)", GetLastError()); };
    VirtualFree(g_mem, MAP_LO, MEM_RELEASE | MEM_PRESERVE_PLACEHOLDER); VirtualFree(g_mem + MAP_HI, all - MAP_HI, MEM_RELEASE | MEM_PRESERVE_PLACEHOLDER);
    normal(0, MAP_LO);
    if (const char* e = getenv("KZ_LOCAL_VIEW"); MAP_HI == VIDEO && !(e && *e == '0')) {
        HANDLE h = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, VIDEO_SIZE, nullptr); if (!h) kz_fatal(nullptr, "cannot create the console's video memory (error %lu)", GetLastError());
        VirtualFree(g_mem + VIDEO, VIDEO_SIZE, MEM_RELEASE | MEM_PRESERVE_PLACEHOLDER); g_video = (u8*)MapViewOfFile(h, FILE_MAP_ALL_ACCESS, 0, 0, VIDEO_SIZE);
        if (!g_video || !p_map3(h, nullptr, g_mem + VIDEO, 0, VIDEO_SIZE, MEM_REPLACE_PLACEHOLDER, PAGE_READWRITE, nullptr, 0)) kz_fatal(nullptr, "cannot map the console's video memory (error %lu)", GetLastError());
        CloseHandle(h); normal(VIDEO + VIDEO_SIZE, all - VIDEO - VIDEO_SIZE);
        std::thread([] { for (u32 i = 0; i < VIDEO_SIZE; i += 4096) { std::atomic_ref<u32> w(*(u32*)(g_video + i)); u32 v = w.load(); w.compare_exchange_strong(v, v); } }).detach(); // (an `or` with 0 becomes a read) each page's first write is slow as well: now, not in the middle of the game
    } else normal(MAP_HI, all - MAP_HI);
     view_free[MAP_LO] = MAP_HI - MAP_LO;
}
void* section_create(u32 n) { return CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, n, nullptr); } // zeroed
void section_close(void* s) { CloseHandle((HANDLE)s); }
bool section_map(void* s, u32 a, u32 n, bool readonly) {
    std::lock_guard g(view_lock); auto i = view_free.upper_bound(a); if (a & 0xFFFF || n & 0xFFFF || i == view_free.begin()) return false; --i; u32 f = i->first, fs = i->second; if ((u64)a + n > (u64)f + fs) return false;
    if (n != fs && !VirtualFree(g_mem + a, n, MEM_RELEASE | MEM_PRESERVE_PLACEHOLDER)) kz_fatal(nullptr, "cannot split guest address space at %08X (error %lu)", a, GetLastError());
    if (!p_map3((HANDLE)s, nullptr, g_mem + a, 0, n, MEM_REPLACE_PLACEHOLDER, readonly ? PAGE_READONLY : PAGE_READWRITE, nullptr, 0)) kz_fatal(nullptr, "cannot map shared memory at %08X (error %lu)", a, GetLastError());
    view_free.erase(i); if (a > f) view_free[f] = a - f; if (a + n < f + fs) view_free[a + n] = f + fs - a - n; return true;
}
void section_unmap(u32 a, u32 n) {
    std::lock_guard g(view_lock); if (!p_unmap2(GetCurrentProcess(), g_mem + a, MEM_PRESERVE_PLACEHOLDER)) kz_fatal(nullptr, "cannot unmap shared memory at %08X (error %lu)", a, GetLastError());
    rsx_discard(a, n);
    auto i = view_free.lower_bound(a); u32 lo = a, sz = n; if (i != view_free.end() && i->first == a + n) { sz += i->second; i = view_free.erase(i); }
    if (i != view_free.begin()) { auto p = std::prev(i); if (p->first + p->second == a) { lo = p->first; sz += p->second; view_free.erase(p); } }
    if (sz != n && !VirtualFree(g_mem + lo, sz, MEM_RELEASE | MEM_COALESCE_PLACEHOLDERS)) kz_fatal(nullptr, "cannot join guest address space at %08X (error %lu)", lo, GetLastError());
    view_free[lo] = sz;
}
#else
// Linux: one reservation of address space; a shared memory object is a file in memory (memfd), mapped over a part of it wherever the guest asks for it. The console's video memory is one too, with its second view beside.
void mem_init() {
    rlimit files; if (!getrlimit(RLIMIT_NOFILE, &files)) { files.rlim_cur = files.rlim_max; setrlimit(RLIMIT_NOFILE, &files); } // each shared memory object is one
    const u64 all = (1ull << 32) + 0x10000;      // as above: the last 64 KB stay unmapped
    void* p = mmap(nullptr, all, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0); if (p == MAP_FAILED) kz_fatal(nullptr, "cannot reserve guest address space (%s)", strerror(errno));
    g_mem = (u8*)p; winlite_watch_pages(g_mem, all); if (getenv("KZ_KBM_LOG")) kz_log("guest memory at %p", g_mem); view_free[MAP_LO] = MAP_HI - MAP_LO;
    if (const char* e = getenv("KZ_LOCAL_VIEW"); MAP_HI == VIDEO && !(e && *e == '0')) {
        const int f = memfd_create("console video memory", MFD_CLOEXEC); if (f < 0 || ftruncate(f, VIDEO_SIZE)) kz_fatal(nullptr, "cannot create the console's video memory (%s)", strerror(errno));
        void* const v = mmap(nullptr, VIDEO_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, f, 0); if (v == MAP_FAILED || mmap(g_mem + VIDEO, VIDEO_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_FIXED, f, 0) == MAP_FAILED) kz_fatal(nullptr, "cannot map the console's video memory (%s)", strerror(errno));
        close(f); g_video = (u8*)v; winlite_pages_are(g_mem + VIDEO, VIDEO_SIZE, PAGE_READWRITE);
        std::thread([] { SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST); for (u32 i = 0; i < VIDEO_SIZE; i += 4096) { std::atomic_ref<u32> w(*(u32*)(g_video + i)); u32 v = w.load(); w.compare_exchange_strong(v, v); } }).detach(); // as above: each page's first write now, not in the middle of the game
    }
}
void* section_create(u32 n) { const int f = memfd_create("k3xpc shared memory", MFD_CLOEXEC); if (f < 0) return nullptr; if (ftruncate(f, n)) { close(f); return nullptr; } return (void*)(intptr_t)(f + 1); } // zeroed
void section_close(void* s) { close((int)(intptr_t)s - 1); }
bool section_map(void* s, u32 a, u32 n, bool readonly) {
    std::lock_guard g(view_lock); auto i = view_free.upper_bound(a); if (a & 0xFFFF || n & 0xFFFF || i == view_free.begin()) return false; --i; u32 f = i->first, fs = i->second; if ((u64)a + n > (u64)f + fs) return false;
    if (mmap(g_mem + a, n, readonly ? PROT_READ : PROT_READ | PROT_WRITE, MAP_SHARED | MAP_FIXED, (int)(intptr_t)s - 1, 0) == MAP_FAILED) kz_fatal(nullptr, "cannot map shared memory at %08X (%s)", a, strerror(errno));
    winlite_pages_are(g_mem + a, n, readonly ? PAGE_READONLY : PAGE_READWRITE); view_free.erase(i); if (a > f) view_free[f] = a - f; if (a + n < f + fs) view_free[a + n] = f + fs - a - n; return true;
}
void section_unmap(u32 a, u32 n) {
    std::lock_guard g(view_lock); if (mmap(g_mem + a, n, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED, -1, 0) == MAP_FAILED) kz_fatal(nullptr, "cannot unmap shared memory at %08X (%s)", a, strerror(errno));
    winlite_pages_are(g_mem + a, n, 0); rsx_discard(a, n);
    auto i = view_free.lower_bound(a); u32 lo = a, sz = n; if (i != view_free.end() && i->first == a + n) { sz += i->second; i = view_free.erase(i); }
    if (i != view_free.begin()) { auto p = std::prev(i); if (p->first + p->second == a) { lo = p->first; sz += p->second; view_free.erase(p); } }
    view_free[lo] = sz;
}
#endif
u32 mem_alloc(u32 n, u32 align) {
    std::lock_guard g(mem_lock);
    n = (n + 0xFFFF) & ~0xFFFFu; if (align < 0x10000) align = 0x10000;
    if (!n) return 0;
    u64 at = HEAP_LO;
    for (auto& [a, s] : mem_blocks) { at = (at + align - 1) & ~(u64)(align - 1); if (at + n <= a) break; at = (u64)a + s; }
    at = (at + align - 1) & ~(u64)(align - 1);
    if (at + n > HEAP_HI) return 0;
    mem_blocks[(u32)at] = n; mem_used += n; mem_commit((u32)at, n);
    return (u32)at;
}
bool mem_free(u32 a) {
    std::lock_guard g(mem_lock);
    auto it = mem_blocks.find(a); if (it == mem_blocks.end()) return false;
    VirtualFree(g_mem + a, it->second, MEM_DECOMMIT); rsx_discard(a, it->second);
    mem_used -= it->second; mem_blocks.erase(it); return true;
}
void mem_info(u32& total, u32& avail) { std::lock_guard g(mem_lock); total = HEAP_HI - HEAP_LO; avail = total - mem_used; }

bool mem_charge(s64 n) {
    std::lock_guard g(mem_lock); s64 u = (s64)mem_used + n;
    if (u < 0 || u > HEAP_HI - HEAP_LO) return false; mem_used = (u32)u; return true;
}

// Thread stacks and TLS live outside the game's memory budget, as they do on the console.
static std::atomic<u32> stack_top{ 0xD0000000 };
static u32 stack_alloc(u32 n) {
    n = (n + 0xFFFF) & ~0xFFFFu;
    u32 a = stack_top.fetch_add(n + 0x10000); // unmapped gap between stacks
    if (a >= 0xDFFF0000 || n > 0xE0000000 - a) kz_fatal(nullptr, "out of guest stack space");
    mem_commit(a, n); return a;
}

// ---- precise sleeping
// Short waits spin, giving way to any thread that wants the core. A thread that polls like that for more than 1 ms, or asks for 1 ms or more, gets a
// timer instead, which ends 0.5 ms late at worst but leaves the core to others. Only the engine's main thread may spin longer (short_poll): when it waits for the
// GPU or for jobs, the next frame waits for it, and Windows' timers made it 0.3 to 1.5 ms late, twice per frame.
// Tells Windows not to save power on this thread. Nothing more: keeping these threads on the fast cores of a processor with two kinds was measured to be
// slower by a tenth, with and without moving all others to the slow ones.
void thread_critical() { if (static const bool eco = [] { const char* e = getenv("KZ_ECO"); return e && *e != '0'; }(); eco) return; if (const char* e = getenv("KZ_PRIO")) SetThreadPriority(GetCurrentThread(), atoi(e)); THREAD_POWER_THROTTLING_STATE t{ THREAD_POWER_THROTTLING_CURRENT_VERSION, THREAD_POWER_THROTTLING_EXECUTION_SPEED, 0 }; SetThreadInformation(GetCurrentThread(), ThreadPowerThrottling, &t, sizeof t); }
// The engine gives its sound threads priorities far above the rest (75 to 100, the main thread 1001; lower comes first). Windows knew nothing of that: where processors were short (a handheld at 15 W; found with
// four slow cores) a thread that needs a hundredth of a processor waited 40 to 100 ms for one, the mixer missed its 43 ms and the last sound was heard again and again. KZ_PROMPT=0: as before.
void thread_prompt() { if (static const bool on = [] { const char* e = getenv("KZ_PROMPT"); return !e || *e != '0'; }(); on) SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL); }
static bool for_sound(const std::string& n) { for (const char* s : { "snd_stream_service_thread", "StreamManager", "AmadeusScheduler", "brbDriver", "brbClient", "Bink Snd" }) if (n == s) return true; return false; }
static const bool exact_main = [] { const char* e = getenv("KZ_EXACT_MAIN"); return e ? *e != '0' : cpu_count() >= 8; }();
static bool short_poll() { thread_local const bool main = exact_main && tl_thread && tl_thread->name == "main"; return main; }
#ifndef _WIN32
// Linux wakes a thread within some 5 us of the time it asked for (timer slack 1 ns, runtime start), so nothing here waits awake: on a Steam Deck the processor and the graphics chip share 15 W, and what one wastes the other lacks.
void nap(u64 us) { static thread_local bool sharp; if (!sharp) { sharp = true; prctl(PR_SET_TIMERSLACK, 1ul, 0, 0, 0); } timespec t{ (time_t)(us / 1000000), (long)(us % 1000000) * 1000 }; nanosleep(&t, nullptr); }
#endif
void sleep_us(u64 us) {
    static const u64 hz = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return (u64)f.QuadPart; }();
    auto now = [] { LARGE_INTEGER t; QueryPerformanceCounter(&t); return (u64)t.QuadPart; };
    thread_local HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS); thread_local u64 polling_since = 0, last = 0;
    u64 t = now(); if (t - last > hz / 20000) polling_since = t; // more than 50 us of work since the last sleep: not the same poll
    if (us >= 1000 || t - polling_since > (short_poll() ? hz / 50 : hz / 1000)) {
        LARGE_INTEGER due; due.QuadPart = -(LONGLONG)std::clamp<u64>(us, 400, 1ull << 40) * 10;
        if (timer && SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE)) WaitForSingleObject(timer, INFINITE); else Sleep((DWORD)std::max<u64>(us / 1000, 1));
    }
#ifndef _WIN32
    else if (us > 5) nap(us);
    else if (t - polling_since > hz / 100000) nap(40); // the main thread asks some thousand times a frame, a few us apart, whether jobs are done; the first 10 us awake, then with short sleeps
#endif
    else for (const u64 end = t + us * hz / 1000000; now() < end;) { if (us > 20) SwitchToThread(); for (int i = 0; i < 8; i++) _mm_pause(); }
    last = now();
}

void nap_us(u64 us) {
    thread_local HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS); LARGE_INTEGER due; due.QuadPart = -(LONGLONG)us * 10;
    if (timer && SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE)) WaitForSingleObject(timer, INFINITE); else Sleep(1);
}

// The engine's pause between two looks at something it waits for (sys_timer_usleep). Where the main thread waits for all jobs of a frame (1.29: sub_62720) it looks once per
// millisecond, which costs nothing at 30 fps; here it looks at the same counters all the time and goes on when all are zero.
extern std::atomic<u64> main_loop_start; // sampler.cpp
static bool main_timeline();
// Killzone 3's waits for loading, all of them "not there yet, sleep". Where a level goes on in its next part, the main thread asks 322308 (31F79C: gives a load up) every 30 ms whether it is there, and the picture stands
// still. The thread that loads the parts (323940) looks for work every 60 ms, says that it is done only after another 60 ms, and looks every 10 ms whether four frames have been shown since (they may still use what it takes
// away). Here the main thread asks every millisecond, and the loader looks when it is asked and else every 10 ms: a part that was hinted early stops nothing, another stops play only for its loading. KZ_LOAD_POLL=0: as
// before. KZ_LOAD_LOG=1: every sleep of 10 ms and more, by thread and place, once the stop is over.
static const bool load_log = getenv("KZ_LOAD_LOG") != nullptr;
extern std::atomic<u64> hitch_all; // hitch.cpp
static void kz3_load_sleep(PPUContext& ctx, u64 us) {
    static const bool quick = [] { const char* e = getenv("KZ_LOAD_POLL"); return !e || *e != '0'; }();
    static std::mutex lock; static std::condition_variable asked; static u64 asks = 0; const u32 lr = (u32)ctx.lr; const u64 t0 = load_log ? gcm_time_ns() : 0;
    static thread_local const bool main = tl_thread && tl_thread->name == "main", loads = tl_thread && tl_thread->name == "Asset Streaming Thread";
    if (quick && main && (lr == 0x322394 || lr == 0x31F848)) { if (load_log) hitch_all = gcm_time_ns() + 60000000; { std::lock_guard l(lock); asks++; } asked.notify_one(); sleep_us(1000); }
    else if (quick && loads && (lr == 0x323D14 || lr == 0x323B50 || lr == 0x323A38)) { // no work, or done; the file system is busy; four frames
        // It gives up (it stops the game) when it has looked 1,000 times for the frames: there it only looks early when a frame has come.
        const bool frames = lr == 0x323A38; const auto shown = [] { return ld32(g_mem + ld32(g_mem + 0x13A56BC) + 0x5B8); }; const u32 had = frames ? shown() : 0;
        std::unique_lock l(lock); const u64 seen = asks; asked.wait_for(l, std::chrono::milliseconds(10), [&] { return asks != seen && (!frames || shown() != had); });
    } else if (quick && loads && (lr == 0x4B750 || lr == 0x3190E8)) sleep_us(1000); // until a texture's memory is free; until a sound has ended (5.3 ms: a block of sound)
    else sleep_us(us);
    if (load_log) { // per thread: the place, how often, how long in all; told when it sleeps somewhere else or worked for 200 ms between
        static thread_local struct { u32 lr = 0, n = 0; u64 from = 0, last = 0; } st; const u64 t = gcm_time_ns();
        if (st.n && (st.lr != lr || t0 - st.last > 200000000)) { if (main || st.last - st.from > 50000000) kz_log("load wait: %s at %X, %u looks, %.0f ms", tl_thread ? tl_thread->name.c_str() : "?", st.lr, st.n, (st.last - st.from) / 1e6); st.n = 0; }
        if (!st.n) { st.lr = lr; st.from = t0; } st.n++; st.last = t;
    }
}
void game_sleep(PPUContext& ctx) {
    const u64 us = ctx.r[3];
    if (KZ_GAME == 2 && (u32)ctx.lr == 0x627CC && us <= 1000 && short_poll()) {
        const u32 n = ld32(g_mem + 0x11F1460), table = ld32(g_mem + 0x11F1464); if (n && n <= 64 && table) {
            for (const u64 t0 = gcm_time_ns(); gcm_time_ns() - t0 < us * 1000;) { bool busy = false; for (u32 i = 0; i < n && !busy; i++) busy = ld32(g_mem + ld32(g_mem + table + i * 4) + 16) != 0; if (!busy) { main_loop_start = gcm_time_ns(); return; } if (static const bool tl = getenv("KZ_TIMELINE"); tl) { static u32 last; u32 m = 0; for (u32 i = 0; i < n; i++) if (ld32(g_mem + ld32(g_mem + table + i * 4) + 16)) m |= 1u << i; if (m != last) timeline("busy queues", last = m, ld32(g_mem + table + 4 * __builtin_ctz(m | 1u << 31))); } for (int i = 0; i < 24; i++) _mm_pause(); }
            return; } }
    // Killzone 3's main thread waits for its jobs by trying a lock every 100 us (8B56C, and the like for particles and occlusion): the next frame begins up to 0.1 ms
    // late each time. Here it tries again after 3 us; after 20 ms of that sleep_us lets the core go as before. KZ_MAIN_POLL=0: the engine's 100 us.
    if (KZ_GAME == 3 && us <= 100 && short_poll()) {
        if (static const bool tl = getenv("KZ_TIMELINE") != nullptr; tl && main_timeline()) { // tests: each wait of the main thread, where it began ("mw begin": the caller, and the label value awaited at 65000) and how long the one before took ("mw was")
            thread_local u64 began, last_end; thread_local u32 last_lr; const u64 t = gcm_time_ns(); const u32 lr = (u32)ctx.lr;
            if (t - last_end > 30000 || lr != last_lr) { if (began) timeline("mw was", last_lr, (u32)(last_end - began)); began = t; timeline("mw begin", lr, lr == 0x65000 ? (u32)ctx.r[5] : 0); if (lr == 0x8B5F4) { u32 sp = (u32)ld64(g_mem + (u32)ctx.r[1]), f[8] = {}; for (u32& x : f) { sp = (u32)ld64(g_mem + sp); if (sp < 0x10000) break; x = (u32)ld64(g_mem + sp + 16); } timeline("mw from", f[0], f[1]); timeline("mw above", f[2], f[3]); timeline("mw higher", f[4], f[5]); timeline("mw top", f[6], f[7]); } } // ("mw from", "mw above": who called that, outwards)
            static const bool fast = [] { const char* e = getenv("KZ_MAIN_POLL"); return !e || *e != '0'; }(); if ((u32)ctx.lr == 0x8B5F4) { thread_local u64 last; if (t - last > 1000000) main_loop_start = t; last = t; }
            sleep_us(fast ? std::min<u64>(us, 3) : us); last_end = gcm_time_ns(); last_lr = lr; return; }
        static const bool fast = [] { const char* e = getenv("KZ_MAIN_POLL"); return !e || *e != '0'; }();
        if ((u32)ctx.lr == 0x8B5F4) { thread_local u64 last; const u64 t = gcm_time_ns(); if (t - last > 1000000) main_loop_start = t; last = t; } // the long wait begins: where the profiles count a loop from (KZ_MAIN_STACKS)
        if (fast && cpu_short()) { // the job it waits for may be waiting for this very processor
            thread_local u64 since = 0, last = 0; const u64 t = gcm_time_ns(); if (t - last > 100000) since = t; static const u64 hold = [] { const char* e = getenv("KZ_SHORT_MAIN"); return e ? strtoull(e, nullptr, 10) : 100ull; }() * 1000;
            if (t - since < hold) { if (!SwitchToThread()) for (int i = 0; i < 24; i++) _mm_pause(); } else nap_us(300); last = gcm_time_ns(); return; }
        if (fast) return sleep_us(std::min<u64>(us, 3));
    }
    if (KZ_GAME == 3 && (us >= 10000 || us == 5333)) return kz3_load_sleep(ctx, us);
    sleep_us(us);
}

// ---- TLS
static u32 tls_image, tls_filesz, tls_memsz;
void tls_configure(u32 i, u32 f, u32 m) { tls_image = i; tls_filesz = f; tls_memsz = m; }
u32 tls_create() {
    u32 a = stack_alloc(tls_memsz + 0x30);
    memcpy(g_mem + a + 0x30, g_mem + tls_image, tls_filesz);
    return a + 0x30 + 0x7000; // PPC64 ELF TLS bias
}

// ---- threads
static std::atomic<u32> next_thread{ 0x1000001 };
static std::mutex threads_lock;
static std::map<u64, GuestThread*> threads; // entries are kept for the life of the process
GuestThread* thread_self() { return tl_thread; }
GuestThread* thread_named(const char* name) { std::lock_guard g(threads_lock); for (auto& [id, t] : threads) if (t->name == name) return t; return nullptr; } // tests (hitch.cpp)
GuestThread* thread_main() { std::lock_guard g(threads_lock); for (auto& [id, t] : threads) if (t->name == "main") return t; return nullptr; }
u64 thread_main_cycles() { static HANDLE h = nullptr; if (!h) if (GuestThread* g = thread_main(); g && g->handle) h = (HANDLE)g->handle; ULONG64 n = 0; if (h) QueryThreadCycleTime(h, &n); return n; } // how long the engine's main thread has run, in the processor's clock
GuestThread* thread_find(u64 id) { std::lock_guard g(threads_lock); auto i = threads.find(id); return i == threads.end() ? nullptr : i->second; }

GuestThread* thread_new(u32 opd, u64 arg, s32 prio, u32 stack, const char* name, bool joinable) {
    auto* t = new GuestThread;
    t->id = next_thread++; t->opd = opd; t->arg = arg; t->prio = prio; t->name = name ? name : ""; t->joinable = joinable;
    t->stack_size = std::max(stack, 0x4000u); t->stack = stack_alloc(t->stack_size);
    PPUContext& c = t->ctx;
    c.thread = t;
    c.r[1] = t->stack + ((t->stack_size + 0xFFFF) & ~0xFFFFu) - 0x200;
    c.r[3] = arg;
    if (tls_memsz) c.r[13] = tls_create();
    { std::lock_guard g(threads_lock); threads[t->id] = t; }
    return t;
}

static LONG CALLBACK on_fault(EXCEPTION_POINTERS* e) {
    auto& r = *e->ExceptionRecord;
    if (r.ExceptionCode == EXCEPTION_ACCESS_VIOLATION && tl_thread) {
        fault_context = e->ContextRecord;
        u64 a = r.ExceptionInformation[1] - (u64)g_mem;
        if (a < (1ull << 32) + 0x10000) { // where in the host code: a generated function of the game module, named by its PDB (llvm-symbolizer)
#ifdef _WIN32
            HMODULE m = nullptr; wchar_t mn[MAX_PATH] = L"?"; GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)r.ExceptionAddress, &m); if (m) GetModuleFileNameW(m, mn, MAX_PATH);
            const wchar_t* base_name = wcsrchr(mn, L'\\'); kz_fatal(&tl_thread->ctx, "guest %s of unmapped address %08llX (host code %ls+%llX)", r.ExceptionInformation[0] ? "write" : "read", a, base_name ? base_name + 1 : mn, (u64)((u8*)r.ExceptionAddress - (u8*)m));
#else
            std::string at; winlite_calls(at, e->ContextRecord); kz_fatal(&tl_thread->ctx, "guest %s of unmapped address %08llX (host code%s)", r.ExceptionInformation[0] ? "write" : "read", a, at.c_str());
#endif
        }
        kz_fatal(&tl_thread->ctx, "host access violation at %p, address %llX", r.ExceptionAddress, r.ExceptionInformation[1]);
    }
    if (r.ExceptionCode == EXCEPTION_STACK_OVERFLOW) { kz_log_flush(); fputs("FATAL: host stack overflow\n", stderr); TerminateProcess(GetCurrentProcess(), 3); }
    return EXCEPTION_CONTINUE_SEARCH;
}

#ifdef _WIN32
// The calls that led to a place in the host's code: offsets into kz2.exe and k2xpc_game.dll. llvm-symbolizer --obj=kz2.exe --relative-address ...
static void told_stack(std::string& o, CONTEXT c) {
    char b[400]; for (int i = 0; i < 24 && c.Rip; i++) { HMODULE m = nullptr; wchar_t mn[MAX_PATH] = L"?"; GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)c.Rip, &m); if (m) GetModuleFileNameW(m, mn, MAX_PATH);
        const wchar_t* n = wcsrchr(mn, L'\\'); snprintf(b, sizeof b, "%s%ls+%llX", i ? " < " : " ", n ? n + 1 : mn, (u64)c.Rip - (u64)m); o += b; DWORD64 at = 0; PRUNTIME_FUNCTION f = RtlLookupFunctionEntry(c.Rip, &at, nullptr);
        if (f) { void* h = nullptr; DWORD64 fr = 0; RtlVirtualUnwind(UNW_FLAG_NHANDLER, at, c.Rip, f, &c, &h, &fr, nullptr); } else { if (IsBadReadPtr((void*)c.Rsp, 8)) break; c.Rip = *(DWORD64*)c.Rsp; c.Rsp += 8; } }
}
// Whatever nobody else took: an illegal instruction (the compiler's mark for what cannot happen), a fault on a thread of our own. Without this the game was simply gone, with nothing in the log and nothing from Windows.
static std::atomic<bool> told_end{ false };
static LONG WINAPI on_nobodys_fault(EXCEPTION_POINTERS* e) {
    if (told_end.exchange(true)) { Sleep(INFINITE); } auto& r = *e->ExceptionRecord; std::string o; char b[400];
    wchar_t* name = nullptr; GetThreadDescription(GetCurrentThread(), &name); snprintf(b, sizeof b, "\nFATAL on thread %u (%ls): exception %08lX at", tl_thread ? tl_thread->id : 0, name ? name : L"", r.ExceptionCode); o = b; told_stack(o, *e->ContextRecord);
    if (r.ExceptionCode == EXCEPTION_ACCESS_VIOLATION) { snprintf(b, sizeof b, " (address %llX)", (u64)r.ExceptionInformation[1]); o += b; } o += "\n"; kz_log_flush(); fputs(o.c_str(), stderr); fflush(stderr); memory_told(); TerminateProcess(GetCurrentProcess(), 3); return EXCEPTION_EXECUTE_HANDLER;
}
// The C++ library ends the program by itself (abort) when memory runs out or an exception has no taker, and Windows then never asks the filter above: the game was gone within seconds of its window, without a line in the
// log (issue 30). Now memory that cannot be had is told with its size, and so is every other abort.
static int on_no_memory(size_t n) { if (told_end.exchange(true)) Sleep(INFINITE); spare_give(); CONTEXT c; RtlCaptureContext(&c); std::string o; char b[200]; wchar_t* name = nullptr; GetThreadDescription(GetCurrentThread(), &name);
    snprintf(b, sizeof b, "\nFATAL on thread %u (%ls): out of memory, %.1f MB more were asked for, at", tl_thread ? tl_thread->id : 0, name ? name : L"", n / 1048576.0); o = b; told_stack(o, c); o += "\n"; no_memory = true; kz_log_flush(); fputs(o.c_str(), stderr); fflush(stderr); memory_told(); TerminateProcess(GetCurrentProcess(), 3); return 0; }
static void on_abort(int) { if (told_end.exchange(true)) Sleep(INFINITE); spare_give(); CONTEXT c; RtlCaptureContext(&c); std::string o; char b[400]; wchar_t* name = nullptr; GetThreadDescription(GetCurrentThread(), &name);
    snprintf(b, sizeof b, "\nFATAL on thread %u (%ls): the program ended itself (abort)", tl_thread ? tl_thread->id : 0, name ? name : L""); o = b;
    if (auto x = std::current_exception()) try { std::rethrow_exception(x); } catch (const std::exception& e) { snprintf(b, sizeof b, ", %s", e.what()); o += b; } catch (...) { o += ", an exception"; }
    o += ", at"; told_stack(o, c); o += "\n"; kz_log_flush(); fputs(o.c_str(), stderr); fflush(stderr); memory_told(); TerminateProcess(GetCurrentProcess(), 3); }
static const bool faults_told = [] { SetUnhandledExceptionFilter(on_nobodys_fault); _set_new_handler(on_no_memory); signal(SIGABRT, on_abort);
    if (const char* e = getenv("KZ_TRAP_TEST")) std::thread([e] { char* k; Sleep(strtoul(e, &k, 10)); if (*k == 'a') abort(); if (*k == 't') throw std::runtime_error("a test"); if (*k == 'm') { static volatile size_t much = (size_t)1 << 46; static char* volatile p; p = new char[much]; } __builtin_trap(); }).detach(); return true; }(); // KZ_TRAP_TEST=MS: tests it; MSa an abort, MSt an exception, MSm more memory than there is
#else
// The same on Linux: a signal nobody took, memory that cannot be had, abort. The calls that led there as offsets into K3XPC and k3xpc_game.so (llvm-symbolizer --obj=... --relative-address). KZ_TRAP_TEST as above.
static std::atomic<bool> told_end{ false };
static void tell_end(const char* what, const CONTEXT* from) {
    if (told_end.exchange(true)) Sleep(INFINITE); spare_give(); std::string o; char b[400]; wchar_t* name = nullptr; GetThreadDescription(GetCurrentThread(), &name); snprintf(b, sizeof b, "\nFATAL on thread %u (%ls): %s, at", tl_thread ? tl_thread->id : 0, name ? name : L"", what); o = b;
    winlite_calls(o, from); o += "\n"; kz_log_flush(); fputs(o.c_str(), stderr); fflush(stderr); memory_told(); TerminateProcess(GetCurrentProcess(), 3);
}
static LONG on_nobodys_fault(EXCEPTION_POINTERS* e) { char b[120]; auto& r = *e->ExceptionRecord; snprintf(b, sizeof b, r.ExceptionCode == EXCEPTION_ACCESS_VIOLATION ? "exception %08X (address %llX)" : "exception %08X", (unsigned)r.ExceptionCode, (unsigned long long)r.ExceptionInformation[1]); tell_end(b, e->ContextRecord); return EXCEPTION_EXECUTE_HANDLER; }
static void on_no_memory() { spare_give(); no_memory = true; tell_end("out of memory", nullptr); }
static void on_abort(int) { std::string w = "the program ended itself (abort)"; if (auto x = std::current_exception()) try { std::rethrow_exception(x); } catch (const std::exception& e) { w += std::string(", ") + e.what(); } catch (...) { w += ", an exception"; } tell_end(w.c_str(), nullptr); }
static const bool faults_told = [] { SetUnhandledExceptionFilter(on_nobodys_fault); std::set_new_handler(on_no_memory); signal(SIGABRT, on_abort);
    if (const char* e = getenv("KZ_TRAP_TEST")) std::thread([e] { char* k; Sleep(strtoul(e, &k, 10)); if (*k == 'a') abort(); if (*k == 't') throw std::runtime_error("a test"); if (*k == 'm') { static volatile size_t much = (size_t)1 << 46; static char* volatile p; p = new char[much]; } __builtin_trap(); }).detach(); return true; }();
#endif

// KZ_STACKS=20 writes the guest call stack of every thread 20 s after start, to find out what a hang is waiting for.
void stacks_now() {
    if (gcm_flips()) { u32 put = ld32(g_mem + 0xE0000040), get = ld32(g_mem + 0xE0000044), e = gcm_io_to_ea(get); kz_log("command queue: put %08X, get %08X, words there: %08X %08X %08X %08X", put, get, e ? ld32(g_mem + e) : 0, e ? ld32(g_mem + e + 4) : 0, e ? ld32(g_mem + e + 8) : 0, e ? ld32(g_mem + e + 12) : 0); }
    std::lock_guard g(threads_lock);
    for (auto& [id, t] : threads) {
        if (WaitForSingleObject(t->handle, 0) != WAIT_TIMEOUT) continue; std::string s; char b[24]; u32 sp = (u32)t->ctx.r[1];
        for (int i = 0; i < 16 && sp && !(sp & 7) && guest_mapped(sp) && guest_mapped(sp + 16); i++) { snprintf(b, sizeof b, " %08X", (u32)ld64(g_mem + sp + 16)); s += b; u32 up = (u32)ld64(g_mem + sp); if (up <= sp) break; sp = up; }
        kz_log("stack %llu %s: lr %08X r11 %llX r3 %llX:%s", id, t->name.c_str(), (u32)t->ctx.lr, t->ctx.r[11], t->ctx.r[3], s.c_str());
    }
}
void spurs_dump();
static void stacks_after(double sec) { Sleep((DWORD)(sec * 1000)); stacks_now(); spurs_dump(); }
static unsigned __stdcall thread_main(void* p) {
    auto* t = (GuestThread*)p; tl_thread = t; { std::wstring n(t->name.begin(), t->name.end()); SetThreadDescription(GetCurrentThread(), (n.empty() ? L"guest " + std::to_wstring(t->id) : n).c_str()); }
    ULONG guard = 0x8000; SetThreadStackGuarantee(&guard);
    if (t->name == "main") { thread_critical(); thread_role('m'); static const int prio = [] { const char* e = getenv("KZ_MAINPRIO"); return e ? atoi(e) : THREAD_PRIORITY_ABOVE_NORMAL; }();
        if (prio) SetThreadPriority(GetCurrentThread(), prio); } // every frame waits for it; it gives its processor away where it waits for jobs. Four slow cores: 15.9 -> 13.2 ms a frame
    else if (for_sound(t->name) || t->name == "gcm interrupts") thread_prompt();
    guest_call(t->ctx, t->opd);
    thread_exit(t->ctx.r[3]);
}
void thread_start(GuestThread* t) {
    static std::once_flag once; std::call_once(once, [] { AddVectoredExceptionHandler(1, on_fault); if (const char* e = getenv("KZ_STACKS")) std::thread(stacks_after, atof(e)).detach(); });
    // Guest call depth maps to host frames, so host stacks are reserved generously; pages commit on use.
    t->handle = (void*)_beginthreadex(nullptr, 64 << 20, thread_main, t, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
    if (!t->handle) kz_fatal(nullptr, "cannot create host thread");
}
void thread_exit(u64 code) {
    kz_log("thread ended: %s, code %llX", tl_thread->name.c_str(), code);
    tl_thread->exit_code = code; tl_thread = nullptr;
    _endthreadex(0); for (;;) Sleep(INFINITE);
}

// ---- dispatch
void guest_call(PPUContext& ctx, u32 opd) {
    u32 code = ld32(g_mem + opd); u64 toc = ctx.r[2];
    ctx.r[2] = ld32(g_mem + opd + 4);
    u8* base = g_mem; KZ_CALL_INDIRECT(0, code);
    ctx.r[2] = toc;
}

static std::vector<ImportFn> import_fn;
// ---- standing still (movie_pause.cpp): game threads wait at their next system or library call. A thread that is waiting already stays where it is.
static std::atomic<bool> frozen{ false }; static std::mutex freeze_lock; static std::condition_variable freeze_cv;
void kz_freeze(bool on) { { std::lock_guard g(freeze_lock); frozen = on; } if (!on) freeze_cv.notify_all(); }
// KZ_TIMELINE also shows what the engine's main thread waits for: calls of more than 15 us, with their return address
u64 gcm_time_ns();
// Tests: KZ_AB_FILE=path holds a number that is read four times a second into kz_ab, for trying a change against the code before it in one run of the same scene (build/ab.sh,
// tools/bench/ab.py read the "ab:" lines). Code under test asks kz_ab; nothing in a shipped path does.
std::atomic<int> kz_ab{ 0 };
static const int ab_started = [] {
    const char* f = getenv("KZ_AB_FILE"); if (!f) return 0;
    std::thread([f] { for (int last = 0;;) { char b[16] = ""; if (FILE* h = fopen(f, "rb")) { size_t n = fread(b, 1, 15, h); b[n] = 0; fclose(h); const int v = atoi(b); if (v != last) { kz_ab = last = v; kz_log("ab: %d from flip %llu", v, (unsigned long long)gcm_flips()); } } Sleep(250); } }).detach(); return 1;
}();
static bool main_timeline() { static const bool on = getenv("KZ_TIMELINE") != nullptr; return on && tl_thread && tl_thread->name == "main"; }
static void freeze_gate() { if (!frozen.load(std::memory_order_relaxed) || !tl_thread) return; std::unique_lock l(freeze_lock); freeze_cv.wait(l, [] { return !frozen.load(); }); }
void kz_import(PPUContext& ctx, u8* base, u32 i) {
    static std::once_flag once;
    std::call_once(once, [] { for (u32 k = 0; k < kz_import_count; k++) { const char* n = import_name(kz_imports[k].nid); import_fn.push_back(n ? import_lookup(n) : nullptr); } });
    if (!import_fn[i]) {
        const char* n = import_name(kz_imports[i].nid);
        // Diagnostic only (KZ_PROBE=1): logs the missing call, returns 0 and goes on, to see what the engine asks for next.
        // Everything after the first such line runs on made-up results and says nothing about correctness.
        static const bool probe = [] { const char* e = getenv("KZ_PROBE"); return e && *e == '1'; }();
        if (probe) {
            static std::atomic<u32> seen; if (++seen > 2000) kz_fatal(&ctx, "probe: 2000 missing calls logged, stopping");
            kz_log("PROBE %s.%s (%08X) args %llX %llX %llX %llX %llX %llX %llX %llX  lr %08X", kz_imports[i].lib, n ? n : "?", kz_imports[i].nid, ctx.r[3], ctx.r[4], ctx.r[5], ctx.r[6], ctx.r[7], ctx.r[8], ctx.r[9], ctx.r[10], (u32)ctx.lr);
            ctx.r[3] = 0; return;
        }
        kz_fatal(&ctx, "import not implemented: %s.%s (nid %08X), args %llX %llX %llX %llX", kz_imports[i].lib, n ? n : "?", kz_imports[i].nid, ctx.r[3], ctx.r[4], ctx.r[5], ctx.r[6]);
    }
    if (static const u32 trace = [] { const char* e = getenv("KZ_TRACE_IMPORTS"); return e ? (u32)atoi(e) : 0u; }(); trace) { // KZ_TRACE_IMPORTS=N: the first N calls, for bring-up
        static std::atomic<u32> n; if (n++ < trace) { const char* nm = import_name(kz_imports[i].nid); u32 a0 = (u32)ctx.r[3], a1 = (u32)ctx.r[4];
            auto str = [](u32 a) -> std::string { if (a < 0x10000 || a >= 0xF0000000u || !g_mem || !guest_mapped(a) || !guest_mapped(a + 79)) return {}; const char* c = (const char*)(g_mem + a); std::string r; for (int k = 0; k < 80 && c[k] >= 32 && c[k] < 127; k++) r += c[k]; return r.size() >= 3 ? " \"" + r + "\"" : std::string(); };
            kz_log("call %s.%s (%08X, %08X%s%s) lr %08X", kz_imports[i].lib, nm ? nm : "?", a0, a1, str(a0).c_str(), str(a1).c_str(), (u32)ctx.lr); } }
    freeze_gate();
    if (main_timeline()) { const u64 t0 = gcm_time_ns(); const u32 lr = (u32)ctx.lr; import_fn[i](ctx, base); if (const u64 d = gcm_time_ns() - t0; d > 15000) timeline("main import", lr, (u32)d); return; }
    import_fn[i](ctx, base);
}
void kz_syscall(PPUContext& ctx, u8* base) {
    freeze_gate();
    struct Note { u64 t0; u32 lr, n; bool on; ~Note() { if (on) if (const u64 d = gcm_time_ns() - t0; d > 15000) timeline("main call", n << 24 ^ (lr & 0xFFFFFF), (u32)d); } } note{ 0, (u32)ctx.lr, (u32)ctx.r[11], main_timeline() }; if (note.on) note.t0 = gcm_time_ns();
    u32 n = (u32)ctx.r[11]; static const bool slow_log = getenv("KZ_SLOW_CALLS") != nullptr; const u64 t0 = slow_log ? GetTickCount64() : 0; const u64 a3 = ctx.r[3], a4 = ctx.r[4], lr = ctx.lr;
    if (slow_log) { struct Done { u64 t0, a3, a4, lr; u32 n; ~Done() { u64 d = GetTickCount64() - t0; if (d >= 300) kz_log("slow call %u (%llX, %llX) from %08llX: %llu ms", n, a3, a4, lr, d); } } done{ t0, a3, a4, lr, n }; if (!syscall_dispatch(ctx, base, n)) kz_fatal(&ctx, "syscall not implemented: %u", n); return; }
    if (!syscall_dispatch(ctx, base, n)) kz_fatal(&ctx, "syscall not implemented: %u, args %llX %llX %llX %llX", n, ctx.r[3], ctx.r[4], ctx.r[5], ctx.r[6]);
}
