// Bourne (2026-11-13): the XDK library routine sub_833FDEC0 (16.6% of UE3's rendering thread in the 15 fps bazaar
// view: byte shuffling with bit-field inserts, about 13 arguments, called four times in a row by sub_83400260 for
// related pieces of streamed data; most likely XGraphics texture tiling). Before replacing it, a diagnostic
// (bourne_diag_xg): the arguments of the first calls (registers and the caller's stack words) and, every 10 s, the
// calls and the time they took.
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/platform.h>

REXCVAR_DEFINE_BOOL(bourne_diag_xg, false, "Bourne/Debug",
                    "Log the arguments, calls and time of sub_833FDEC0 (the XDK routine that takes 16.6% of UE3's "
                    "rendering thread in the bazaar)")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

REX_EXTERN(__imp__sub_833FDEC0);

namespace {

uint32_t Be32At(const uint8_t* base, uint32_t address) {
#if REX_PLATFORM_WIN32
  const uint8_t* p = base + address + (address >= 0xE0000000u ? 0x1000u : 0u);
#else
  const uint8_t* p = base + address;
#endif
  uint32_t v;
  std::memcpy(&v, p, 4);
  return __builtin_bswap32(v);
}

std::atomic<uint64_t> g_calls{0}, g_ns{0};
std::atomic<int64_t> g_last_report{0};

}  // namespace

REX_HOOK_RAW(sub_833FDEC0) {
  static const bool diag = REXCVAR_GET(bourne_diag_xg);
  if (!diag) {
    __imp__sub_833FDEC0(ctx, base);
    return;
  }
  const uint64_t n = g_calls.fetch_add(1, std::memory_order_relaxed);
  if (n < 24) {
    const uint32_t sp = ctx.r1.u32;
    REXLOG_INFO("[xg] call {} from {:08X}: r3 {:08X} r4 {:08X} r5 {:08X} r6 {:08X} r7 {:08X} r8 {:08X} r9 {:08X} "
                "r10 {:08X}; stack +84 {:08X} +92 {:08X} +100 {:08X} +108 {:08X} +116 {:08X} +124 {:08X} +128 {:08X}",
                n, uint32_t(ctx.lr), ctx.r3.u32, ctx.r4.u32, ctx.r5.u32, ctx.r6.u32, ctx.r7.u32, ctx.r8.u32,
                ctx.r9.u32, ctx.r10.u32, Be32At(base, sp + 84), Be32At(base, sp + 92), Be32At(base, sp + 100),
                Be32At(base, sp + 108), Be32At(base, sp + 116), Be32At(base, sp + 124), Be32At(base, sp + 128));
  }
  const auto t0 = std::chrono::steady_clock::now();
  __imp__sub_833FDEC0(ctx, base);
  const auto t1 = std::chrono::steady_clock::now();
  g_ns.fetch_add(uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count()),
                 std::memory_order_relaxed);
  const int64_t now = std::chrono::duration_cast<std::chrono::seconds>(t1.time_since_epoch()).count();
  int64_t last = g_last_report.load(std::memory_order_relaxed);
  if (last == 0) {
    g_last_report.compare_exchange_strong(last, now);
  } else if (now - last >= 10 && g_last_report.compare_exchange_strong(last, now)) {
    const uint64_t calls = g_calls.exchange(24, std::memory_order_relaxed) - 24, ns = g_ns.exchange(0);
    REXLOG_INFO("[xg] {} s: {} calls, {:.1f} ms in all ({:.1f} us a call)", now - last, calls, double(ns) / 1e6,
                calls ? double(ns) / 1e3 / double(calls) : 0.0);
  }
}
