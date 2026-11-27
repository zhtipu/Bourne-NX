// Bourne: Unreal Engine 3's short waits, without the busy loop.
//
// appSleep(float seconds) (sub_827B25A0) calls Sleep(int(seconds * 1000)). UE3 waits for its rendering thread
// (FRenderCommandFence::Wait, sub_82A8F560: while the fence is ahead, sub_82B1CDD0 -> appSleep(0.0001)) and in other
// loops with sleeps under a millisecond, which truncate to Sleep(0): a yield. Each turn of such a loop also runs the
// game's checks around it. On the PC the main thread took 97.6% of a core at 30 fps this way (8 of 10 stack samples in
// the wait); on the Switch it is the game thread on core 0, the core it shares with the other game threads.
//
// A sleep under 1 ms becomes a real one of bourne_short_sleep_us (the wait loop then turns a few thousand times a
// second less, and the thread gives its core away); longer sleeps run the original.
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <thread>

#include <rex/system/xmemory.h>
#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/platform.h>

REXCVAR_DEFINE_INT32(bourne_short_sleep_us, 250, "Bourne",
                     "UE3's sleeps under 1 ms (appSleep: its rendering thread fence wait and other polling loops, a "
                     "yield on the console) sleep this many microseconds instead (0 = the game's own yield)")
    .range(0, 2000)
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

// PhysX 2.x NpScene::setTiming(maxTimestep, maxIter, method) (sub_832162E8: f1, r5, r6, stored at scene +1168, +1172
// and +1176; method 0 = NX_TIMESTEP_FIXED). With a fixed step, every simulate() runs elapsed / maxTimestep sub-steps
// (up to maxIter): the slower the frame, the more physics in it. On the Switch PhysX is the busiest thread
// (sub_8313BC20 and the solver loops around it). bourne_physics_hz > 0 makes the fixed step at least 1 / that.
REXCVAR_DEFINE_INT32(bourne_physics_hz, 0, "Bourne",
                     "PhysX fixed step rate cap: 30 = steps of at least 1/30 s (fewer sub-steps a frame, about half the "
                     "physics work at 30 fps when the game steps at 60); 0 = the game's own timing")
    .range(0, 240)
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

REX_EXTERN(__imp__sub_827B25A0);
REX_EXTERN(__imp__sub_832162E8);
REX_EXTERN(__imp__sub_83228DE8);

// The C runtime's memcpy (sub_82EA6E80: byte, word and doubleword loops with dcbt) and memset (sub_82EA73B0), in
// every heavy thread of the console profile (memcpy 5.8% of PhysX's samples, 4.9% of the game thread's). Bytes in,
// bytes out: endianness does not matter, so the host's own routines on guest memory give the same result.
// bourne_native_memcpy / bourne_native_memset = false keep the recompiled ones.
REXCVAR_DEFINE_BOOL(bourne_native_memcpy, true, "Bourne",
                    "The game's memcpy runs as the host's (the same bytes, several times faster)")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(bourne_native_memset, true, "Bourne",
                    "The game's memset runs as the host's (the same bytes, several times faster)")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REX_EXTERN(__imp__sub_82EA6E80);
REX_EXTERN(__imp__sub_82EA73B0);

namespace {

// A guest address as the generated code reaches it (REX_RAW_ADDR in the generated pch header): on Windows the
// 0xE0000000 physical view sits one page further in the host arena. Without it the first PC test hung: copies into
// GPU memory landed 4 KB off, and UE3's rendering thread waited forever for a value written there.
uint8_t* GuestBytes(uint8_t* base, uint32_t address) {
#if REX_PLATFORM_WIN32
  return base + address + (address >= 0xE0000000u ? 0x1000u : 0u);
#else
  return base + address;
#endif
}

}  // namespace

// void* memcpy(void* dst, const void* src, size_t n): r3, r4, r5; returns dst in r3 (left as it is). memmove, so an
// overlapping copy the guest got away with stays defined.
REX_HOOK_RAW(sub_82EA6E80) {
  static const bool native = REXCVAR_GET(bourne_native_memcpy);
  if (!native) {
    __imp__sub_82EA6E80(ctx, base);
    return;
  }
  const uint32_t n = ctx.r5.u32;
  if (n) {
    // The store cards (tools/store_cards.py): the renderer proves its copies of guest data by them, so a host write
    // of guest memory marks its pages as the recompiled loop's stores would have.
    rex::memory::MarkStoreCardsAt(base, ctx.r3.u32, n);
    std::memmove(GuestBytes(base, ctx.r3.u32), GuestBytes(base, ctx.r4.u32), n);
  }
}

namespace bourne {
void MovePhysicsThread();  // src/bourne_switch.cpp
}

// PhysX's constraint solver (sub_8313BC20, 29% of its worker thread in the console profile): the first call on a
// thread moves that thread to its own core (bourne_physics_core); then only a thread-local test per call.
REX_EXTERN(__imp__sub_8313BC20);
REX_HOOK_RAW(sub_8313BC20) {
  thread_local bool placed = false;
  if (!placed) {
    placed = true;
    bourne::MovePhysicsThread();
  }
  __imp__sub_8313BC20(ctx, base);
}

// void* memset(void* dst, int c, size_t n): r3, r4, r5; returns dst in r3.
REX_HOOK_RAW(sub_82EA73B0) {
  static const bool native = REXCVAR_GET(bourne_native_memset);
  if (!native) {
    __imp__sub_82EA73B0(ctx, base);
    return;
  }
  const uint32_t n = ctx.r5.u32;
  if (n) {
    rex::memory::MarkStoreCardsAt(base, ctx.r3.u32, n);
    std::memset(GuestBytes(base, ctx.r3.u32), int(ctx.r4.u32 & 0xFF), n);
  }
}

namespace {

// Both setTiming calls: f1 the step, r5 the sub-step limit, r6 the method (0 = fixed).
void CapPhysicsStep(PPCContext& ctx, const char* what) {
  static const int32_t hz = REXCVAR_GET(bourne_physics_hz);
  const double asked = ctx.f1.f64;
  const uint32_t max_iter = ctx.r5.u32, method = ctx.r6.u32;
  if (hz > 0 && method == 0 && asked > 0.0 && asked < 1.0 / hz)
    ctx.f1.f64 = 1.0 / hz;
  static int logged = 0;
  if (logged++ < 16)
    REXLOG_INFO("[bourne] PhysX {} setTiming: step {:.5f} s ({:.1f} Hz), {} sub-steps at most, method {}{}", what,
                asked, asked > 0.0 ? 1.0 / asked : 0.0, max_iter, method,
                ctx.f1.f64 != asked ? fmt::format(" -> step {:.5f} s (bourne_physics_hz {})", ctx.f1.f64, hz) : "");
}

}  // namespace

REX_HOOK_RAW(sub_832162E8) {
  CapPhysicsStep(ctx, "scene");
  __imp__sub_832162E8(ctx, base);
}

// NpCompartment::setTiming (sub_83228DE8, same arguments, stored in the compartment's descriptor at +44/+48/+52):
// UE3's ragdoll, cloth and fluid compartments simulate apart from the scene, at their own step.
REX_HOOK_RAW(sub_83228DE8) {
  CapPhysicsStep(ctx, "compartment");
  __imp__sub_83228DE8(ctx, base);
}

REX_HOOK_RAW(sub_827B25A0) {
  static const int32_t us = REXCVAR_GET(bourne_short_sleep_us);
  const double seconds = ctx.f1.f64;
  if (us <= 0 || !(seconds >= 0.0) || seconds >= 0.001) {
    __imp__sub_827B25A0(ctx, base);
    return;
  }
  std::this_thread::sleep_for(std::chrono::microseconds(us));
}
