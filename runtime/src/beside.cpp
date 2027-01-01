// The second and third thread of Killzone 3's geometry job (docs/SPEED.md). Every frame waits for that job, 0.7 to 1.1 ms, and 19 parts of 20 of it are one long loop on one thread. spu_halves.h cuts the list the loop
// goes through; here are the threads for the other parts. They must be there at once, so they are woken when geometry starts: the loop begins some 50 us later. Where the list is cut follows from how long the
// parts took in the frames before. After Ash01Live's work on Killzone 2.
//   KZ_HALVES=0: all on one thread, as before; 3: three. Two from 12 processors on; a third gained nothing (Core i7-13700KF, 1 January 2027). When the game's threads wait for a processor (pressure.cpp), geometry stays on one.
#include "beside.h"
#include "cpus.h"
#include "gcm.h"
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <process.h>
#include <algorithm>
using namespace kz;
#if KZ_GAME == 3
namespace {
enum : u32 { REST, WARM, WORK, DONE };
struct Other : SpuBeside { SpuThread* t = nullptr; Worker worker; std::atomic<u32> state{ REST }; std::atomic<bool> asleep{ false }; SpuFn work = nullptr; u64 from = 0, took = 0; } others[2];
std::atomic<bool> taken{ false }; u32 two = 512, three[2] = { 341, 341 }; // who gets how much, of 1024 parts
std::atomic<u64> runs{ 0 }, runs3{ 0 }, whole{ 0 }, listed{ 0 }, first_ns{ 0 }, middle_ns{ 0 }, own_ns{ 0 }, wait_ns{ 0 };
void tell(Other& o, u32 s) { o.state.store(s); if (o.asleep.load()) WakeByAddressSingle(&o.state); }
unsigned __stdcall other_main(void* p) {
    Other& o = *(Other*)p; SetThreadDescription(GetCurrentThread(), &o == others ? L"geometry 2" : L"geometry 3"); thread_critical(); thread_role('e'); ULONG guard = 0x8000; SetThreadStackGuarantee(&guard); spu_bind(o.t);
    for (;;) {
        u32 s = o.state.load(std::memory_order_acquire);
        if (s == WARM) { const u64 since = gcm_time_ns(); while ((s = o.state.load(std::memory_order_acquire)) == WARM && gcm_time_ns() - since < 300000) for (int i = 0; i < 8; i++) _mm_pause(); }
        if (s == WORK) { const u64 t0 = gcm_time_ns(); _mm_setcsr(kSpuMxcsr); o.work(*o.c, o.ls, 0); o.took = gcm_time_ns() - t0; timeline(&o == others ? "wws18b" : "wws18c", GetCurrentProcessorNumber() << 16, (u32)o.took); o.state.store(DONE, std::memory_order_release); continue; }
        o.asleep = true; if (o.state.load() == s) WaitOnAddress(&o.state, &s, 4, INFINITE); o.asleep = false;
    }
}
void start(SpuBeside& b, SpuFn work) { Other& o = static_cast<Other&>(b); o.work = work; o.from = gcm_time_ns(); tell(o, WORK); }
void until_done(Other& o, u64 since) { for (u32 n = 1; o.state.load(std::memory_order_acquire) != DONE; n++) { _mm_pause(); if (!(n & 255) && gcm_time_ns() - since > 200000) SwitchToThread(); } }
void log_now_and_then() {
    static u64 next = 600; const u64 f = gcm_flips(); if (f < next) return; next = f + 20000; const u64 n = runs.exchange(0), n3 = runs3.exchange(0), all = whole.exchange(0); const double ms = 1e6 * (double)std::max<u64>(n, 1);
    kz_log("geometry: on three threads %llu times, on two %llu, on one %llu; %.0f things to draw; the first part %.2f ms, one between %.2f, the last %.2f, then %.2f ms of waiting; cut at %u or %u and %u of 1024", (unsigned long long)n3, (unsigned long long)(n - n3), (unsigned long long)all, (double)listed.exchange(0) / (double)std::max<u64>(n, 1),
        first_ns.exchange(0) / ms, middle_ns.exchange(0) / (1e6 * (double)std::max<u64>(n3, 1)), own_ns.exchange(0) / ms, wait_ns.exchange(0) / ms, two, three[0], three[0] + three[1]);
}
void wait(SpuBeside& b) { // for all that have begun
    Other& o = static_cast<Other&>(b), * d = static_cast<Other*>(o.next); if (d && d->state.load(std::memory_order_relaxed) < WORK) d = nullptr;
    const u64 t = gcm_time_ns(), own = t - (d ? d : &o)->from; until_done(o, t); if (d) until_done(*d, t);
    // All parts should end at the same time: with each frame a quarter of the way there.
    if (d) { const double r[3] = { three[0] / (double)std::max<u64>(o.took, 1), three[1] / (double)std::max<u64>(d->took, 1), (1024. - three[0] - three[1]) / (double)std::max<u64>(own, 1) }; for (int i = 0; i < 2; i++) three[i] = (u32)std::clamp(three[i] + (1024 * r[i] / (r[0] + r[1] + r[2]) - three[i]) / 4 + .5, 128., 448.); }
    else if (!o.next) { const s64 e = (s64)own - (s64)o.took, all = (s64)(own + o.took); two = (u32)std::clamp<s64>((s64)two + e * 256 / std::max<s64>(all, 1), 128, 896); }
    runs++; first_ns += o.took; if (d) middle_ns += d->took, runs3++; own_ns += own; wait_ns += gcm_time_ns() - t; listed += o.items; log_now_and_then();
}
void ready(Other& o, SpuThread& t, const Worker& me) {
    if (!o.t) { o.t = spu_new(&o == others ? "geometry 2" : "geometry 3"); o.c = &o.t->c; o.ls = o.t->ls; o.start = start; o.wait = wait; if (!_beginthreadex(nullptr, 16 << 20, other_main, &o, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr)) kz_fatal(nullptr, "cannot create a thread for geometry"); }
    Worker& w = o.worker; w.in = me.in; w.index = me.index; w.id = me.id; w.group = me.group; w.num = me.num; w.spu = o.t; w.wid = me.wid; w.policy = me.policy; w.job = me.job; w.job_base = me.job_base; std::copy(me.plugins, me.plugins + 4, w.plugins); w.plugin_next = me.plugin_next; // what the job's calls into the runtime look at
    o.next = nullptr; o.items = 0; SpuThread& n = *o.t; spu_reset(n); n.name = t.name; n.id = t.id; n.owner = &w; n.ext = t.ext; n.stop = t.stop; n.event = t.event; n.line_stored = t.line_stored; n.watch_line = t.watch_line; n.wrote = nullptr; n.dec_base = t.dec_base;
}
}
Second::Second(SpuThread& t, Worker& me, bool wanted) : on(t) {
    if (!wanted || !t.c.mem) return; static const int most = [] { const char* e = getenv("KZ_HALVES"); const int n = std::min(e ? atoi(e) : 2, cpu_count() >= 16 ? 3 : cpu_count() >= 12 ? 2 : 0); kz_log("geometry on %d threads", std::max(n, 1)); return n; }();
    if (most < 2) return; if (cpu_short() || taken.exchange(true)) { whole++; return; } mine = true;
    Other& o = others[0], & d = others[1]; ready(o, t, me); o.share = two; if (most > 2) { ready(d, t, me); o.next = &d; o.share = three[0]; d.share = three[1]; tell(d, WARM); }
    t.c.beside = &o; tell(o, WARM);
}
Second::~Second() {
    if (!mine) return; on.c.beside = nullptr; if (others[0].state.load() != DONE) whole++; for (Other& o : others) if (o.t) o.state.store(REST, std::memory_order_release); taken = false; // (one that is still awake goes to sleep by itself)
}
#else
Second::Second(SpuThread& t, Worker&, bool) : on(t) {}
Second::~Second() {}
#endif
