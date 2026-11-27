// Bourne: the PC side of the post-codegen steps (porting-kit/tools/codegen-post, tools/indirect_calls.py). The Switch
// build has no code at these places: the generated pch's macros are the bare operation there. Off the Switch each
// keeps the old operation next to the new one, counts itself and reports a difference here, so every PC run tests
// what it executes:
//   - flush_mode_flow.py: a flush-mode check proven redundant still tests the mode (RexFlushFlowMismatch if it had to
//     switch it after all);
//   - ro_constants.py: a load from read-only data folded to its constant still loads (RexRoMismatch if the memory does
//     not hold the constant);
//   - indirect_calls.py: a promoted indirect call checks that the dispatch table's entry for its target is the function
//     it calls (RexPromotedMismatch), and with bourne_diag_indirect_census every tagged call site reports where it
//     went (RexIndirectCensus): the census tools/indirect_promotions.py turns into the list of sites to promote.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/sys_counters.h>

REXCVAR_DEFINE_STRING(bourne_diag_indirect_census, "", "Bourne/Debug",
                      "Diagnostic (PC): a file that gets, every 10 s, the census of the game's indirect calls (per "
                      "call site: calls and targets) for tools/indirect_promotions.py. Empty = no census")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(bourne_diag_flush_census, false, "Bourne/Debug",
                    "Diagnostic (PC): log every 10 s how often guest code switched the host flush mode (the Switch's "
                    "costly FPCR writes) and the code addresses (module offsets) that switch it most")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

#if !defined(__SWITCH__)
extern "C" char __ImageBase;
extern "C" {
volatile unsigned long long g_rex_flush_flow_checked = 0;  // plain lossy counts: "at least this many"
volatile unsigned long long g_rex_ro_checked = 0;
volatile unsigned long long g_rex_promoted_calls = 0;
// tools/lr_preserve.py --rewrite: link-register write-backs proven redundant, checked on the PC.
volatile unsigned long long g_rex_lr_write_checked = 0;
unsigned char g_rex_indirect_census = 0;
}

namespace {
std::atomic<uint64_t> g_flush_flow_mismatches{0};
std::atomic<uint64_t> g_ro_mismatches{0};
std::atomic<uint64_t> g_promoted_mismatches{0};

// One call site: (function address << 32) | ordinal. Up to four targets are told apart; the rest is "other".
struct Site {
  uint64_t total = 0;
  uint32_t target[4] = {};
  uint64_t count[4] = {};
  uint64_t other = 0;
};
constexpr size_t kStripes = 64;
struct Stripe {
  std::mutex mutex;
  std::unordered_map<uint64_t, Site> sites;
};
Stripe g_stripes[kStripes];

void WriteCensus(const std::string& path) {
  struct Row {
    uint64_t key;
    Site site;
  };
  std::vector<Row> rows;
  for (Stripe& stripe : g_stripes) {
    std::lock_guard<std::mutex> lock(stripe.mutex);
    for (const auto& [key, site] : stripe.sites)
      rows.push_back({key, site});
  }
  std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) {
    return a.site.total != b.site.total ? a.site.total > b.site.total : a.key < b.key;
  });
  uint64_t calls = 0;
  for (const Row& r : rows)
    calls += r.site.total;
  const std::string temp = path + ".tmp";
  FILE* f = std::fopen(temp.c_str(), "w");
  if (!f) {
    REXLOG_WARN("[census] indirect calls: cannot write {}", temp);
    return;
  }
  std::fprintf(f, "# bourne indirect call census (cumulative): <function> <site> <calls> <target>:<calls>... "
                  "other:<calls>\n");
  for (const Row& r : rows) {
    std::fprintf(f, "%08X %u %llu", unsigned(r.key >> 32), unsigned(r.key & 0xFFFFFFFFu),
                 static_cast<unsigned long long>(r.site.total));
    for (int i = 0; i < 4; ++i)
      if (r.site.count[i])
        std::fprintf(f, " %08X:%llu", r.site.target[i], static_cast<unsigned long long>(r.site.count[i]));
    std::fprintf(f, " other:%llu\n", static_cast<unsigned long long>(r.site.other));
  }
  std::fclose(f);
  std::remove(path.c_str());
  std::rename(temp.c_str(), path.c_str());
  REXLOG_INFO("[census] indirect calls: {} sites, {} calls so far; promoted calls checked {}, {} wrong", rows.size(),
              calls, g_rex_promoted_calls, g_promoted_mismatches.load());
}

}  // namespace

namespace bourne {

// At start, once the configuration is read (BourneApp::OnPreSetup): the census on when bourne_diag_indirect_census
// names a file, and a thread that writes it every 10 s.
void StartCodegenChecks() {
  if (REXCVAR_GET(bourne_diag_flush_census)) {
    rex::syscount::CensusSitesEnable(true);
    std::thread([] {
      uint64_t last = 0;
      for (;;) {
        std::this_thread::sleep_for(std::chrono::seconds(10));
        const uint64_t now = rex::syscount::CensusRead(rex::syscount::kCensusFlushWrite);
        uint64_t addresses[24], counts[24];
        const size_t n = rex::syscount::CensusSites(addresses, counts, 24);
        std::string top;
        for (size_t i = 0; i < n; ++i)
          top += fmt::format(" {:x}:{}", addresses[i] - reinterpret_cast<uint64_t>(&__ImageBase), counts[i]);
        REXLOG_INFO("[census] flush-mode switches: {} in 10 s ({} in all); top sites (module offset:count, "
                    "cumulative):{}",
                    now - last, now, top);
        last = now;
      }
    }).detach();
  }
  const std::string path = REXCVAR_GET(bourne_diag_indirect_census);
  if (path.empty())
    return;
  g_rex_indirect_census = 1;
  REXLOG_INFO("[census] indirect calls: every tagged call site reports its target; the table goes to {}", path);
  std::thread([path] {
    for (;;) {
      std::this_thread::sleep_for(std::chrono::seconds(10));
      WriteCensus(path);
    }
  }).detach();
}

}  // namespace bourne

extern "C" void RexFlushFlowMismatch(int on) noexcept {
  if (g_flush_flow_mismatches.fetch_add(1, std::memory_order_relaxed) < 16)
    REXLOG_ERROR("[codegen] DIFFERENCE: flush-mode flow: a check proven redundant had to switch the mode {} (return "
                 "address {})",
                 on ? "on" : "off", static_cast<const void*>(__builtin_return_address(0)));
}

extern "C" void RexRoMismatch(unsigned address) noexcept {
  if (g_ro_mismatches.fetch_add(1, std::memory_order_relaxed) < 16)
    REXLOG_ERROR("[codegen] DIFFERENCE: read-only constants: guest memory at {:08X} does not hold the constant the "
                 "generated code uses",
                 address);
}

extern "C" void RexPromotedMismatch(unsigned target) noexcept {
  if (g_promoted_mismatches.fetch_add(1, std::memory_order_relaxed) < 16)
    REXLOG_ERROR("[codegen] DIFFERENCE: promoted indirect call: the dispatch table's entry for {:08X} is not the "
                 "function the generated code calls",
                 target);
}

extern "C" void RexLrWriteMismatch(unsigned long long held, unsigned long long written) noexcept {
  static std::atomic<uint64_t> mismatches{0};
  if (mismatches.fetch_add(1, std::memory_order_relaxed) < 16)
    REXLOG_ERROR("[codegen] DIFFERENCE: link-register write-back proven redundant: ctx.lr {:#x}, the epilogue writes "
                 "{:#x} (return address {})",
                 held, written, static_cast<const void*>(__builtin_return_address(0)));
}

extern "C" void RexIndirectCensus(unsigned function, unsigned site, unsigned target) noexcept {
  const uint64_t key = (uint64_t(function) << 32) | site;
  Stripe& stripe = g_stripes[(key * 0x9E3779B97F4A7C15ull) >> 58];
  std::lock_guard<std::mutex> lock(stripe.mutex);
  Site& s = stripe.sites[key];
  ++s.total;
  for (int i = 0; i < 4; ++i) {
    if (s.target[i] == target || s.count[i] == 0) {
      s.target[i] = target;
      ++s.count[i];
      return;
    }
  }
  ++s.other;
}
#else
namespace bourne {
void StartCodegenChecks() {}
}  // namespace bourne
#endif
