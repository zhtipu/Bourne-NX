// Bourne: stand-ins for the sa2-nx app services the Renut engine calls (src/renut_engine uses the sa2:: names as
// sa2-nx's app provides them). SA2 has real implementations (enhancement switches, resolution scale, capture); Bourne
// has none of those yet, so each is a no-op or a safe default. Replace one when the feature is wanted.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string>
#include <thread>
#include <vector>

#include <sys/stat.h>

#include <rex/cvar.h>
#include <rex/platform.h>
#include <rex/ui/presenter.h>

#include "bourne_graphics.h"

namespace banjo::renut_gpu {
void StartLongLivedThread(void (*fn)(), size_t stack_bytes);  // banjo_renut_tuning.cpp: the Switch capture thread
}
#include "cpu/sa2_enhancements.h"
#include "me/sa2_render_mode.h"
#include "sa2_capture.h"

std::atomic<uint64_t> g_sa2_game_frames{0};

// The console profiler's stack sampler (sdk/src/ui/switch_perf.cpp reads it by name; SA2 defines it in its app, so in
// Bourne a toml key alone was ignored). On: rex_profile.log gets each thread's sampled stacks (slows the game while on).
REXCVAR_DEFINE_BOOL(switch_profile_stacks, false, "Bourne/Debug",
                    "Switch: sample every thread's stack into logs/rex/rex_profile.log (tools/switch_profile_report.py)")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_INT32(bourne_capture_every_s, 0, "Bourne/Debug",
                     "Switch: save the frame every this many seconds to /switch/bourne-nx/captures (0 = off)")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_INT32(bourne_capture_max, 12, "Bourne/Debug", "Switch: how many frames bourne_capture_every_s saves")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

namespace bourne {
bool ConsoleDocked();  // src/bourne_switch.cpp
}

// Renut proves cached vertex / index / texture copies by the generated "store cards" (tools/store_cards.py, run on
// this tree's generated code 2026-11-04; the native memcpy/memset hooks mark theirs) instead of hashing them every frame.
extern "C" const bool g_banjo_store_cards = true;

#if !REX_PLATFORM_SWITCH
// The console profiler's counter (the SDK defines it on the Switch).
extern "C" void RexSwitchPerfCount(unsigned) {}
#endif

// Frame pacing: a frame that misses its refresh goes at once (the player's default in sa2-nx).
SA2_ENHANCEMENT(g_vsync_relaxed, sa2_vsync_relaxed, sa2::enh::kNonCpu, true,
                "A frame that misses its refresh is shown as soon as it is ready");

namespace sa2::enh {

namespace {
std::vector<Enhancement*>& All() {
  static std::vector<Enhancement*> all;
  return all;
}
}  // namespace

bool Register(Enhancement* e) {
  All().push_back(e);
  return true;
}

void Resolve() {
  for (Enhancement* e : All()) e->active = e->own ? e->own() : false;
}

bool CpuMaster() { return true; }
bool NonCpuMaster() { return true; }
void StartReport() {}
void VerifyCheck(uint64_t) {}
void VerifyDifference() {}
bool VerifyMode() { return false; }
void CodegenChecksInit() {}
void CodegenChecksReport(int) {}
void FormsSelfCheck() {}
void ApplyGpuBoost() {}
bool GuestCodeMatches(const uint8_t*, uint32_t, uint32_t, uint64_t, const char*) { return true; }

}  // namespace sa2::enh

namespace sa2::render {

// Bourne draws at 1280x720 (the Xbox 360 game's own size); scale in quarters, 4 = 1x.
uint32_t WantedScaleQuarters() { return 4; }
uint32_t ScaleQuartersOf(bool) { return 4; }
// The console's mode (src/bourne_switch.cpp; always handheld on the PC) and the graphics preset's height for it
// (src/bourne_graphics.h).
bool Docked() { return bourne::ConsoleDocked(); }
int32_t RenderHeightOf(bool docked) { return bourne::graphics::RenderHeight(docked); }
void ToggleDocked() {}
void OnPresented(uint64_t) {}
uint32_t MsaaSamples() { return 1; }
void NoteRescale() {}
void NoteMsaaUse(uint64_t) {}
void RegisterKeys() {}

}  // namespace sa2::render

namespace sa2::capture {

void Start(std::function<rex::ui::Presenter*()>) {}

// Debug: saves the renderer's own frame as capture_<n>.ppm every few seconds.
//   PC: BOURNE_CAPTURE_EVERY_S=<seconds>, BOURNE_CAPTURE_DIR (default: the current directory), BOURNE_CAPTURE_MAX
//       (default 12).
//   Switch: bourne_capture_every_s / bourne_capture_max in bourne.toml, into /switch/bourne-nx/captures.
namespace {

struct Capturer {
  std::function<bool(rex::ui::RawImage&)> grab;
  int period = 0, max_files = 12;
  std::string dir;
};
Capturer g_capturer;

void SaveCaptures() {
  const Capturer& c = g_capturer;
  for (int i = 0; i < c.max_files; ++i) {
    std::this_thread::sleep_for(std::chrono::seconds(c.period));
    rex::ui::RawImage image;
    if (!c.grab(image) || image.width == 0 || image.height == 0) continue;
    char name[512];
    std::snprintf(name, sizeof(name), "%s/capture_%02d.ppm", c.dir.c_str(), i);
    if (FILE* f = std::fopen(name, "wb")) {
      std::fprintf(f, "P6\n%u %u\n255\n", image.width, image.height);
      std::vector<uint8_t> row(size_t(image.width) * 3);
      for (uint32_t y = 0; y < image.height; ++y) {
        const uint8_t* src = image.data.data() + size_t(y) * image.stride;
        for (uint32_t x = 0; x < image.width; ++x) {
          row[x * 3 + 0] = src[x * 4 + 0];
          row[x * 3 + 1] = src[x * 4 + 1];
          row[x * 3 + 2] = src[x * 4 + 2];
        }
        std::fwrite(row.data(), 1, row.size(), f);
      }
      std::fclose(f);
    }
  }
}

}  // namespace

void StartWithSource(std::function<bool(rex::ui::RawImage&)> grab) {
#if REX_PLATFORM_SWITCH
  g_capturer.period = REXCVAR_GET(bourne_capture_every_s);
  g_capturer.max_files = std::max(1, int(REXCVAR_GET(bourne_capture_max)));
  g_capturer.dir = "/switch/bourne-nx/captures";
  if (g_capturer.period <= 0) return;
  mkdir(g_capturer.dir.c_str(), 0777);
  g_capturer.grab = std::move(grab);
  // Not std::thread::detach, which throws on the Switch (banjo_renut_tuning.h).
  banjo::renut_gpu::StartLongLivedThread(SaveCaptures, 256 * 1024);
#else
  const char* every = std::getenv("BOURNE_CAPTURE_EVERY_S");
  if (!every || !*every) return;
  g_capturer.period = std::max(1, std::atoi(every));
  const char* dir_env = std::getenv("BOURNE_CAPTURE_DIR");
  g_capturer.dir = dir_env && *dir_env ? dir_env : ".";
  const char* max_env = std::getenv("BOURNE_CAPTURE_MAX");
  g_capturer.max_files = max_env && *max_env ? std::max(1, std::atoi(max_env)) : 12;
  g_capturer.grab = std::move(grab);
  std::thread(SaveCaptures).detach();
#endif
}
bool RenutLockstepOn() { return false; }
void RenutLockstepFrame(uint64_t, const rex::ui::RawImage*) {}
void Stop() {}
void BeforeFlip() {}

}  // namespace sa2::capture
