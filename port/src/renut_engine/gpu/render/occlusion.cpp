// Bourne (2026-11-04, bourne_occlusion): see occlusion.h.
#include "renut_engine/gpu/render/occlusion.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <iterator>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <vector>

#include <rex/cvar.h>

#include "renut_engine/gpu/backend/queued.h"
#include "renut_engine/gpu/backend/render_thread.h"
#include "renut_engine/gpu/backend/video.h"
#include "renut_engine/gpu/backend/video_internal.h"
#include "renut_engine/gpu/log.h"
#include "renut_engine/gpu/guest/callbacks.h"
#include "renut_engine/gpu/guest/command_buffers.h"
#include "renut_engine/gpu/guest/guest_memory.h"
#include "renut_engine/gpu/render/draw.h"

REXCVAR_DEFINE_BOOL(bourne_occlusion, false, "Bourne/Performance",
                    "Answer the game's occlusion queries with real GPU sample counts, so UE3 skips what is hidden "
                    "behind other geometry (off: every query answers 'visible', as before)")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

namespace renut::gpu {
uint32_t TraceDrawsLocked();  // render/draw.cpp: draws since the frame began
}

namespace renut::gpu::occlusion {
namespace {

constexpr uint32_t kQueriesPerFrame = 8192;

// 2026-11-14, the fix of the environment glitch: results belong to the BOX a query tested, not to the query object.
// UE3 (sub_82E506E0, its per-primitive occlusion history) reads a query once, the frame after it issued it, then
// hands the query object back to its pool (sub_82E3C6B8) and the next frame gives it to another primitive
// (sub_827BD738). Answering "the query object's newest count" served one primitive's count to another, and the wrong
// buildings vanished. Each query's box vertices (drawn through BeginIndexedVertices between its begin and end, world
// space) make a key; a count that comes back is stored under that key, and GetData answers a query with the newest
// count of the box the query's latest issue tested, if one at most kMaxAge frames old exists; otherwise "visible".
//
// Game thread and render thread: per query object, the key of its latest issue; per key, the newest count.
struct QueryState {
  uint64_t key = 0;
};
struct BoxState {
  uint32_t samples = 0;
  uint64_t frame = 0;  // g_collects when the count came back
};
std::mutex g_mutex;
std::unordered_map<uint32_t, QueryState> g_queries;
std::unordered_map<uint64_t, BoxState> g_boxes;
uint64_t g_collects = 0;           // frames whose counts were read (under g_mutex)
constexpr uint64_t kMaxAge = 4;    // frames a box's count serves
constexpr uint64_t kPruneAge = 120;

// Game thread only (UE3's rendering thread issues the queries and draws their boxes): the open query's box key.
thread_local bool t_open = false;
thread_local uint64_t t_key = 0;
thread_local uint32_t t_bytes = 0;

// Render thread only.
struct Record {
  uint64_t key = 0;
  bool complete = false;
};
struct Slot {
  std::unique_ptr<plume::RenderQueryPool> pool;
  std::vector<Record> records;
  uint32_t used = 0;
};
Slot g_slots[kFramesInFlight];
struct Open {
  bool active = false;
  uint32_t index = 0, query_va = 0, slot = 0, draws = 0;
  const plume::RenderCommandList *list = nullptr;
};
Open g_open;
bool g_unsupported = false;
uint64_t g_logged = 0;
std::atomic<uint64_t> g_answered{0}, g_unknown{0}, g_hidden{0};
uint64_t g_why[4];  // ends with no draws since the begin, in another list, in another frame, ends without its begin

}  // namespace

// The open query ended in the list it began in, without a count to trust unless EndLocked marks it complete: before a
// command list closes (EndListTiming), when a begin comes without the previous end, and at the query's own end.
void CloseOpenLocked(VideoState &s) {
  if (!g_open.active)
    return;
  g_open.active = false;
  if (s.command_list && s.command_list == g_open.list)
    s.command_list->endOcclusionQuery(g_slots[g_open.slot].pool.get(), g_open.index);
}

namespace {

void BeginLocked(uint32_t query_va) {
  VideoState &s = State();
  if (g_unsupported || !Video::EnsureCommandListLocked())
    return;
  Slot &slot = g_slots[s.frame];
  if (!slot.pool) {
    slot.pool = s.device->createOcclusionQueryPool(kQueriesPerFrame);
    if (!slot.pool) {
      g_unsupported = true;
      RGPU_WARN("[bourne] occlusion queries: the backend has none; every query stays 'visible'");
      return;
    }
    slot.records.resize(kQueriesPerFrame);
  }
  if (g_open.active)
    CloseOpenLocked(s);  // a begin without its end: ended here (D3D12 needs every begin ended in its list)
  if (slot.used >= kQueriesPerFrame)
    return;
  const uint32_t index = slot.used++;
  slot.records[index] = {0, false};
  s.command_list->beginOcclusionQuery(slot.pool.get(), index);
  g_open = {true, index, query_va, s.frame, TraceDrawsLocked(), s.command_list};
}

void EndLocked(uint32_t query_va, uint64_t key) {
  VideoState &s = State();
  if (!g_open.active || g_open.query_va != query_va) {
    ++g_why[3];
    return;
  }
  Slot &slot = g_slots[g_open.slot];
  const bool drew = TraceDrawsLocked() != g_open.draws;
  const bool same = g_open.slot == s.frame && s.command_list == g_open.list;
  g_why[0] += !drew;
  g_why[1] += s.command_list != g_open.list;
  g_why[2] += g_open.slot != s.frame;
  CloseOpenLocked(s);
  // Only a query that began and ended in the same command list, with draws between, has a count to trust.
  if (same && drew && key)
    slot.records[g_open.index] = {key, true};
}

}  // namespace


bool Enabled() {
  static const bool on = REXCVAR_GET(bourne_occlusion);
  return on;
}

void Issue(uint32_t device_va, uint32_t query_va, bool begin) {
  if (!Enabled())
    return;
  FlushDeferredVertices(device_va);
  RunReadyCallbacks();
  if (begin) {
    t_open = true;
    t_key = 0xCBF29CE484222325ull;
    t_bytes = 0;
    render_thread::Queue([query_va] { BeginLocked(query_va); });
    return;
  }
  // The box drawn between begin and end (FlushDeferredVertices above fed it to NoteBoxData). No box data: no key, the
  // query answers "visible".
  const uint64_t key = t_open && t_bytes ? (t_key ^ t_bytes) | 1 : 0;
  t_open = false;
  {
    std::lock_guard lock(g_mutex);
    g_queries[query_va].key = key;
  }
  render_thread::Queue([query_va, key] { EndLocked(query_va, key); });
}

void NoteBoxData(const uint8_t *data, uint32_t bytes) {
  if (!t_open || !data)
    return;
  // FNV-1a over 8-byte words: the box's world-space corners (and the indices that follow them).
  uint64_t h = t_key;
  uint32_t i = 0;
  for (; i + 8 <= bytes; i += 8) {
    uint64_t w;
    std::memcpy(&w, data + i, 8);
    h = (h ^ w) * 0x100000001B3ull;
  }
  for (; i < bytes; ++i)
    h = (h ^ data[i]) * 0x100000001B3ull;
  t_key = h;
  t_bytes += bytes;
}

bool Result(uint32_t query_va, uint32_t *samples) {
  std::lock_guard lock(g_mutex);
  const auto it = g_queries.find(query_va);
  const auto box = it == g_queries.end() || !it->second.key ? g_boxes.end() : g_boxes.find(it->second.key);
  if (box == g_boxes.end() || g_collects - box->second.frame > kMaxAge) {
    g_unknown.fetch_add(1, std::memory_order_relaxed);
    return false;
  }
  *samples = box->second.samples;
  g_answered.fetch_add(1, std::memory_order_relaxed);
  if (!box->second.samples)
    g_hidden.fetch_add(1, std::memory_order_relaxed);
  return true;
}

void CollectLocked(VideoState &s, uint32_t slot_index) {
  (void)s;
  Slot &slot = g_slots[slot_index];
  if (!slot.pool || !slot.used)
    return;
  slot.pool->queryResults(slot.used);
  const uint64_t *counts = slot.pool->getResults();
  {
    std::lock_guard lock(g_mutex);
    const uint64_t frame = ++g_collects;
    for (uint32_t i = 0; i < slot.used; ++i) {
      const Record &r = slot.records[i];
      if (!r.complete)
        continue;
      BoxState &b = g_boxes[r.key];
      const uint32_t n = uint32_t(counts[i] > 0xFFFFFFFFull ? 0xFFFFFFFFull : counts[i]);
      // The same box tested twice in one frame (two views): visible if either saw it.
      b.samples = b.frame == frame ? std::max(b.samples, n) : n;
      b.frame = frame;
    }
    if ((frame & 63) == 0)
      for (auto at = g_boxes.begin(); at != g_boxes.end();)
        at = frame - at->second.frame > kPruneAge ? g_boxes.erase(at) : std::next(at);
  }
  if (g_logged < 5 || (++g_logged % 600) == 0) {
    uint32_t zero = 0, complete = 0;
    uint64_t total = 0;
    for (uint32_t i = 0; i < slot.used; ++i) {
      if (!slot.records[i].complete)
        continue;
      ++complete;
      zero += counts[i] == 0;
      total += counts[i];
    }
    if (g_logged < 5)
      ++g_logged;
    RGPU_INFO("[bourne] occlusion: frame of {} queries ({} with a count, {} of them 0 samples, {} samples in all); "
              "game asked: {} answered ({} hidden), {} not back yet (answered visible); ends without a count: {} no draws, {} "
              "other list, {} other frame, {} without a begin; {} boxes known",
              slot.used, complete, zero, total, g_answered.load(), g_hidden.load(), g_unknown.load(), g_why[0], g_why[1],
              g_why[2], g_why[3], g_boxes.size());
  }
  slot.used = 0;
}

}  // namespace renut::gpu::occlusion
