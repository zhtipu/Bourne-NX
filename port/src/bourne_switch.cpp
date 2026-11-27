// Bourne: the console's own state the app asks for. Kept apart from the app headers because switch.h brings u8/Result
// into the global namespace.
#if defined(__SWITCH__)
#include <switch.h>
#endif

#include <rex/cvar.h>
#include <rex/logging.h>

REXCVAR_DEFINE_BOOL(bourne_gpu_boost, true, "Bourne/Graphics",
                    "Handheld: ask for the official 460.8 MHz GPU profile (the console's default is 307.2 MHz); the SDK "
                    "checks the memory clock stays unchanged and reverts if not. Docked: nothing is requested")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_INT32(bourne_cpu_mhz, 1428, "Bourne/Performance",
                     "Switch: the CPU clock asked for at start and kept (checked every 5 s, set again when the system "
                     "lowered it, e.g. after sleep or a dock change); 0 leaves the console's own clock (1020 MHz)")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_INT32(bourne_physics_core, 3, "Bourne/Performance",
                     "Switch: the core PhysX's worker thread is moved to, alone (core 1 when the process lacks it); "
                     "-1 leaves it where the game put it (core 2, shared with UE3's rendering thread)")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

#if defined(__SWITCH__)
extern "C" {
void RexSwitchApmRequestGpuMhz(int mhz);  // sdk/src/ui/switch_apm.cpp
void RexSwitchApmApply(void);
}
#endif

namespace bourne {

void ApplyCpuClock();

// The first Switch run's profile: GPU at 307.2 MHz in handheld mode, the renderer GPU-bound (40-67 ms a frame).
// As SA2's sa2_gpu_boost (app/src/cpu/sa2_gpu_boost.cpp): logs what it did on stderr (rex_stderr.log).
void ApplyGpuBoost() {
#if defined(__SWITCH__)
  // Where the NRO's code was loaded: a crash report gives host PCs only, and this turns them into ELF addresses
  // (ELF address = PC - this + the ELF's ApplyGpuBoost; tools: aarch64-none-elf-addr2line on out/nx/bourne).
  REXLOG_INFO("[bourne] code base: ApplyGpuBoost at {}", reinterpret_cast<const void*>(&ApplyGpuBoost));
  if (REXCVAR_GET(bourne_gpu_boost)) {
    RexSwitchApmRequestGpuMhz(460);
    RexSwitchApmApply();
  }
  ApplyCpuClock();
#endif
}

// Bourne (2026-11-14, bourne_cpu_mhz): the CPU clock the user asked for (1428 MHz by default), set through clkrst
// after the apm profile above (which sets the CPU too) and kept by a thread that checks it every 5 s.
void ApplyCpuClock() {
#if defined(__SWITCH__)
  const int32_t mhz = REXCVAR_GET(bourne_cpu_mhz);
  if (mhz <= 0) return;
  const u32 want = u32(mhz) * 1000000u;
  auto ensure = [want](bool log) {
    if (R_FAILED(clkrstInitialize())) {
      if (log) REXLOG_WARN("[bourne] CPU clock: clkrst is not available; the clock stays as it is");
      return;
    }
    ClkrstSession ses;
    if (R_SUCCEEDED(clkrstOpenSession(&ses, PcvModuleId_CpuBus, 3))) {
      u32 hz = 0;
      clkrstGetClockRate(&ses, &hz);
      if (hz < want) {
        const Result r = clkrstSetClockRate(&ses, want);
        u32 now = 0;
        clkrstGetClockRate(&ses, &now);
        REXLOG_INFO("[bourne] CPU clock: {:.1f} MHz -> asked {:.1f} MHz: {} (now {:.1f} MHz)", hz / 1e6, want / 1e6,
                    R_SUCCEEDED(r) ? "ok" : "refused", now / 1e6);
      } else if (log) {
        REXLOG_INFO("[bourne] CPU clock: already {:.1f} MHz", hz / 1e6);
      }
      clkrstCloseSession(&ses);
    } else if (log) {
      REXLOG_WARN("[bourne] CPU clock: no clkrst session for the CPU; the clock stays as it is");
    }
    clkrstExit();
  };
  ensure(true);
  // The keeper: a libnx thread (std::thread throws std::system_error on this runtime: the first 1428 MHz build died
  // with std::terminate right after the clock was set). No thread: the clock is set once and nothing else changes.
  static Thread keeper;
  static auto check = ensure;
  const Result r = threadCreate(
      &keeper,
      [](void *) {
        for (;;) {
          svcSleepThread(5'000'000'000ll);
          check(false);
        }
      },
      nullptr, nullptr, 0x8000, 0x3F, -2);
  if (R_SUCCEEDED(r))
    threadStart(&keeper);
  else
    REXLOG_WARN("[bourne] CPU clock: no keeper thread (0x{:X}); set once only", r);
#endif
}

// Bourne (2026-11-04, bourne_physics_core): the calling thread (PhysX's worker, at its solver's first call) moved off
// core 2. The console profile of the bazaar: UE3's rendering thread (77% of a core, the game thread waits on it) and
// PhysX (42%) both preferred core 2 while core 3 sat almost idle. Core 3 when the process has it (a homebrew launch
// gets all four), otherwise core 1 (the Renut render thread's, 40%). A thread pinned to core 0 alone (the game's
// main thread) is never moved. Logs once what it did.
void MovePhysicsThread() {
#if defined(__SWITCH__)
  static const int32_t wanted = REXCVAR_GET(bourne_physics_core);
  if (wanted < 0) return;
  s32 preferred = 0;
  u64 mask = 0;
  if (R_FAILED(svcGetThreadCoreMask(&preferred, &mask, CUR_THREAD_HANDLE)) || mask == 0x1) return;
  u64 process_mask = 0;
  svcGetInfo(&process_mask, InfoType_CoreMask, CUR_PROCESS_HANDLE, 0);
  int core = wanted;
  if (!(process_mask & (u64(1) << core))) core = 1;
  const Result r = svcSetThreadCoreMask(CUR_THREAD_HANDLE, core, u64(1) << core);
  REXLOG_INFO("[bourne] PhysX thread moved from core {} (mask {:X}) to core {} alone (process cores {:X}): {}",
              preferred, mask, core, process_mask, R_SUCCEEDED(r) ? "ok" : "refused");
#endif
}

// Docked (TV) or handheld, as libnx last heard from the applet (the graphics preset's render height follows it).
bool ConsoleDocked() {
#if defined(__SWITCH__)
  return appletGetOperationMode() == AppletOperationMode_Console;
#else
  return false;
#endif
}

}  // namespace bourne
