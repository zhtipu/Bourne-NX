// Bourne (2026-11-04, bourne_small_cull): UE3 skips objects too small on screen to matter.
//
// The open bazaar view's frame rate is set by UE3's rendering thread (about 60 ms a frame at 1020 MHz on the Switch):
// about 2,470 draws a frame, nearly all opaque props and buildings, each costing the game ~24 us before the renderer
// sees it. The game has no setting that removes them (DetailMode 0 removed none; cull distances live in the maps).
//
// Every object the renderer considers passes FConvexVolume::IntersectBox (sub_82A1D3C8: r3 the volume, r4 the box's
// centre, r5 its extent; 1 = inside). The volume holds TArray<FPlane> Planes (data at +0, count at +4; X, Y, Z, W
// big-endian floats, outward normals, PlaneDot = N.P - W) and the permuted copy the test reads (+12, +16). When the
// game's answer is "inside", this one also asks how big the box is in that volume: for every pair of planes facing
// apart, the box centre's distances to the two add up to the volume's width there (the screen's width or height at
// that depth for a view frustum); the smallest such width is the measure. A box whose bounding sphere spans less than
// bourne_small_cull of it is answered "outside", and UE3 drops it before any of its work (prepass, base pass, the
// renderer's capture). 0 turns it off.
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <unordered_map>
#include <vector>
#include <string>
#include <cstdio>
#include <algorithm>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/platform.h>

#if REX_PLATFORM_WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

REXCVAR_DEFINE_DOUBLE(bourne_small_cull, 0.0, "Bourne/Performance",
                      "Objects whose bounding sphere spans less than this share of the view (its smaller side) are "
                      "not drawn (UE3's frustum test answers 'outside'); 0.012 is about 6 pixels at 540p. 0 = off")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

REX_EXTERN(__imp__sub_82A1D3C8);

namespace {

const uint8_t* Guest(const uint8_t* base, uint32_t address) {
#if REX_PLATFORM_WIN32
  return base + address + (address >= 0xE0000000u ? 0x1000u : 0u);
#else
  return base + address;
#endif
}

uint32_t Be32(const uint8_t* p) {
  uint32_t v;
  std::memcpy(&v, p, 4);
  return __builtin_bswap32(v);
}

float BeFloat(const uint8_t* p) {
  const uint32_t v = Be32(p);
  float f;
  std::memcpy(&f, &v, 4);
  return f;
}

std::atomic<uint64_t> g_tested{0}, g_culled{0};

// The smallest width of the volume at 'origin' over its pairs of planes facing apart; 0 if it has none.
float VolumeWidth(const uint8_t* base, uint32_t volume, const float origin[3]) {
  const uint32_t data = Be32(Guest(base, volume));
  const uint32_t count = Be32(Guest(base, volume + 4));
  if (!data || count < 2 || count > 8)
    return 0.0f;
  float n[8][3], d[8];
  for (uint32_t i = 0; i < count; ++i) {
    const uint8_t* p = Guest(base, data + i * 16);
    n[i][0] = BeFloat(p);
    n[i][1] = BeFloat(p + 4);
    n[i][2] = BeFloat(p + 8);
    d[i] = n[i][0] * origin[0] + n[i][1] * origin[1] + n[i][2] * origin[2] - BeFloat(p + 12);
  }
  float width = 0.0f;
  for (uint32_t i = 0; i < count; ++i) {
    for (uint32_t j = i + 1; j < count; ++j) {
      const float facing = n[i][0] * n[j][0] + n[i][1] * n[j][1] + n[i][2] * n[j][2];
      if (facing > -0.3f)
        continue;
      const float w = -(d[i] + d[j]);
      if (w > 0.0f && (width == 0.0f || w < width))
        width = w;
    }
  }
  return width;
}

}  // namespace

REX_HOOK_RAW(sub_82A1D3C8) {
  static const float share = float(REXCVAR_GET(bourne_small_cull));
  const uint32_t volume = ctx.r3.u32, centre = ctx.r4.u32, extent = ctx.r5.u32;
  static std::atomic<uint64_t> calls{0};
  const uint64_t call = calls.fetch_add(1, std::memory_order_relaxed) + 1;
  if ((call & (call - 1)) == 0 && call >= 1024)
    REXLOG_INFO("[bourne] small cull: {} frustum tests so far", call);
  __imp__sub_82A1D3C8(ctx, base);
  if (share <= 0.0f || ctx.r3.u32 == 0)
    return;
  const uint8_t* c = Guest(base, centre);
  const uint8_t* e = Guest(base, extent);
  const float origin[3] = {BeFloat(c), BeFloat(c + 4), BeFloat(c + 8)};
  const float ex = BeFloat(e), ey = BeFloat(e + 4), ez = BeFloat(e + 8);
  const float diameter = 2.0f * std::sqrt(ex * ex + ey * ey + ez * ez);
  const float width = VolumeWidth(base, volume, origin);
  const uint64_t tested = g_tested.fetch_add(1, std::memory_order_relaxed) + 1;
  if (width > 0.0f && diameter < share * width) {
    ctx.r3.u64 = 0;
    g_culled.fetch_add(1, std::memory_order_relaxed);
  }
  if ((tested & (tested - 1)) == 0 && tested >= 1024)
    REXLOG_INFO("[bourne] small cull (bourne_small_cull {}): {} of {} visible boxes dropped", share,
                g_culled.load(std::memory_order_relaxed), tested);
}

// Diagnostic (bourne_diag_drawstack): which game code issues the mesh draws. UE3's draw-mesh wrapper (sub_827B4A48,
// SetIndices then DrawIndexedVertices; every mesh draw) records its return address and those of three callers above
// it (the stack's back chain: [r1] is the caller's frame, its caller's return address sits 8 bytes below that frame),
// and every 100,000 draws logs the 12 most common chains. Finds UE3's draw-list loop and the visibility it reads.
REXCVAR_DEFINE_BOOL(bourne_diag_drawstack, false, "Bourne/Debug",
                    "Log the most common game call chains of mesh draws (finding UE3's draw lists)")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

REX_EXTERN(__imp__sub_827B4A48);

REX_HOOK_RAW(sub_827B4A48) {
  static const bool diag = REXCVAR_GET(bourne_diag_drawstack);
  if (diag) {
    static std::mutex mutex;
    static std::unordered_map<uint64_t, uint64_t> chains;  // two 32-bit halves: (lr0, lr1) and (lr2, lr3) in a second map
    static std::unordered_map<uint64_t, uint64_t> deep;
    static uint64_t draws = 0;
    // With elide_lr_stores (codegen_flavor.toml) ctx.lr is not the caller's return address any more: the chains'
    // first entry is stale there; the back chain's saved addresses below it stay right.
    uint32_t lr[4] = {uint32_t(ctx.lr), 0, 0, 0};
    uint32_t sp = ctx.r1.u32;
    for (int i = 1; i < 4 && sp; ++i) {
      const uint32_t next = Be32(Guest(base, sp));
      if (!next || next <= sp || next - sp > 0x10000)
        break;
      lr[i] = Be32(Guest(base, next - 8));
      sp = next;
    }
    std::lock_guard lock(mutex);
    ++chains[uint64_t(lr[0]) << 32 | lr[1]];
    ++deep[uint64_t(lr[2]) << 32 | lr[3]];
    if (++draws % 100000 == 0) {
      for (auto* map : {&chains, &deep}) {
        std::vector<std::pair<uint64_t, uint64_t>> top(map->begin(), map->end());
        std::sort(top.begin(), top.end(), [](auto& a, auto& b) { return a.second > b.second; });
        for (size_t i = 0; i < top.size() && i < 12; ++i)
          REXLOG_INFO("[drawstack] {} {:08X} <- {:08X}: {} draws", map == &chains ? "near" : "far",
                      uint32_t(top[i].first >> 32), uint32_t(top[i].first), top[i].second);
      }
      chains.clear();
      deep.clear();
    }
  }
  __imp__sub_827B4A48(ctx, base);
}

// Diagnostic (bourne_diag_bounds, PC only): where a static mesh's world bounds and the view's frustum live, found by
// their shape. UE3's FBoxSphereBounds is 7 floats (centre, extent, sphere radius = the extent's length); a view frustum
// is a TArray of 4-6 planes with unit normals. For visible elements of the draw lists (sub_82E7AD48) the element's 128
// bytes and what its pointer-like words point at (two levels) are searched for the bounds shape, and the view (r4) for
// the frustum; every 200 lists the paths found most often are logged.
REXCVAR_DEFINE_BOOL(bourne_diag_bounds, false, "Bourne/Debug",
                    "PC: log where mesh bounds and the view frustum sit (finding them for bourne_small_cull)")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

REX_EXTERN(__imp__sub_82E7AD48);

namespace {

bool Readable(const uint8_t* base, uint32_t address, uint32_t size) {
  if (address < 0x10000000u || address >= 0xFFFF0000u)
    return false;
#if REX_PLATFORM_WIN32
  return !IsBadReadPtr(Guest(base, address), size);
#else
  return false;
#endif
}

bool BoundsShape(const uint8_t* p) {
  float f[7];
  for (int i = 0; i < 7; ++i) {
    f[i] = BeFloat(p + 4 * i);
    if (!std::isfinite(f[i]))
      return false;
  }
  for (int i = 0; i < 3; ++i)
    if (std::fabs(f[i]) > 1e6f || !(f[3 + i] > 0.5f && f[3 + i] < 1e5f))
      return false;
  const float len = std::sqrt(f[3] * f[3] + f[4] * f[4] + f[5] * f[5]);
  return std::fabs(f[6] - len) < 0.01f * len + 0.01f && (std::fabs(f[0]) + std::fabs(f[1]) + std::fabs(f[2])) > 1.0f;
}

bool FrustumShape(const uint8_t* base, uint32_t at) {
  const uint32_t data = Be32(Guest(base, at)), count = Be32(Guest(base, at + 4)), max = Be32(Guest(base, at + 8));
  if (count < 4 || count > 6 || max < count || max > 64 || !Readable(base, data, count * 16))
    return false;
  for (uint32_t i = 0; i < count; ++i) {
    const uint8_t* p = Guest(base, data + i * 16);
    const float x = BeFloat(p), y = BeFloat(p + 4), z = BeFloat(p + 8);
    if (std::fabs(x * x + y * y + z * z - 1.0f) > 0.01f)
      return false;
  }
  return true;
}

void SearchBounds(const uint8_t* base, uint32_t element, std::unordered_map<std::string, uint32_t>& paths,
                  std::unordered_map<std::string, std::string>& samples) {
  auto note = [&](const std::string& path, const uint8_t* p) {
    if (++paths[path] == 1) {
      char buf[160];
      std::snprintf(buf, sizeof buf, "centre %.0f %.0f %.0f extent %.0f %.0f %.0f r %.0f", BeFloat(p), BeFloat(p + 4),
                    BeFloat(p + 8), BeFloat(p + 12), BeFloat(p + 16), BeFloat(p + 20), BeFloat(p + 24));
      samples[path] = buf;
    }
  };
  for (uint32_t o = 0; o + 28 <= 128; o += 4)
    if (BoundsShape(Guest(base, element + o)))
      note("e+" + std::to_string(o), Guest(base, element + o));
  for (uint32_t a = 0; a < 128; a += 4) {
    const uint32_t p1 = Be32(Guest(base, element + a));
    if (!Readable(base, p1, 512))
      continue;
    for (uint32_t b = 0; b + 28 <= 512; b += 4)
      if (BoundsShape(Guest(base, p1 + b)))
        note("e+" + std::to_string(a) + " ->+" + std::to_string(b), Guest(base, p1 + b));
    for (uint32_t b = 0; b < 64; b += 4) {
      const uint32_t p2 = Be32(Guest(base, p1 + b));
      if (!Readable(base, p2, 512))
        continue;
      for (uint32_t c = 0; c + 28 <= 512; c += 4)
        if (BoundsShape(Guest(base, p2 + c)))
          note("e+" + std::to_string(a) + " ->+" + std::to_string(b) + " ->+" + std::to_string(c), Guest(base, p2 + c));
    }
  }
}

}  // namespace

namespace {

std::atomic<uint64_t> g_list_visible{0}, g_list_culled{0}, g_list_unknown{0};

// bourne_small_cull in the static draw lists (found 2026-11-04 with bourne_diag_bounds on the PC): a list element's
// mesh at +80, its scene object at +24 of that, the object's world FBoxSphereBounds at +188 of that (centre, extent,
// sphere radius); the view's frustum (TArray<FPlane>) at view +400. The list's elements are a TSparseArray: data at
// link +40, allocation flags at link +52 (heap bits, or inline from +56 when that is null), their count at link +72.
// A visible element (its id's bit set in the view's map, r5) whose sphere spans less than the share of the frustum's
// width there has the bit cleared: UE3 then skips it in this and every later pass of the frame that reads the map.
void CullSmall(const uint8_t* base, uint32_t list, uint32_t view, uint32_t map, float share) {
  const uint32_t map_heap = Be32(Guest(base, map));
  uint8_t* bits = const_cast<uint8_t*>(Guest(base, map_heap ? map_heap : map + 4));
  const uint32_t links = Be32(Guest(base, list)), nlinks = Be32(Guest(base, list + 4));
  uint64_t visible = 0, culled = 0, unknown = 0;
  for (uint32_t i = 0; i < nlinks; ++i) {
    const uint32_t link = Be32(Guest(base, links + 4 * i));
    if (!link)
      continue;
    const uint32_t data = Be32(Guest(base, link + 40)), count = Be32(Guest(base, link + 72));
    const uint32_t alloc_heap = Be32(Guest(base, link + 52));
    const uint8_t* alloc = Guest(base, alloc_heap ? alloc_heap : link + 56);
    if (!data || count > 0x40000)
      continue;
    for (uint32_t k = 0; k < count; ++k) {
      if (!(Be32(alloc + (k >> 5) * 4) & (1u << (k & 31))))
        continue;
      const uint32_t element = data + k * 128;
      const uint32_t id = Be32(Guest(base, element));
      if (id >= 0x400000)
        continue;
      uint8_t* word = bits + (id >> 5) * 4;
      const uint32_t mask = 1u << (id & 31);
      if (!(Be32(word) & mask))
        continue;
      ++visible;
      const uint32_t mesh = Be32(Guest(base, element + 80));
      const uint32_t object = mesh ? Be32(Guest(base, mesh + 24)) : 0;
      if (!object || object < 0x10000000u) {
        ++unknown;
        continue;
      }
      const uint8_t* b = Guest(base, object + 188);
      const float origin[3] = {BeFloat(b), BeFloat(b + 4), BeFloat(b + 8)};
      const float ex = BeFloat(b + 12), ey = BeFloat(b + 16), ez = BeFloat(b + 20), r = BeFloat(b + 24);
      const float len = std::sqrt(ex * ex + ey * ey + ez * ez);
      if (!std::isfinite(r) || !(r > 0.0f) || std::fabs(r - len) > 0.02f * len + 0.1f) {
        ++unknown;  // not bounds: leave it drawn
        continue;
      }
      const float width = VolumeWidth(base, view + 400, origin);
      if (width > 0.0f && 2.0f * r < share * width) {
        const uint32_t w = Be32(word) & ~mask;
        const uint32_t be = __builtin_bswap32(w);
        std::memcpy(word, &be, 4);
        ++culled;
      }
    }
  }
  g_list_visible.fetch_add(visible, std::memory_order_relaxed);
  g_list_culled.fetch_add(culled, std::memory_order_relaxed);
  g_list_unknown.fetch_add(unknown, std::memory_order_relaxed);
}

}  // namespace

REX_HOOK_RAW(sub_82E7AD48) {
  static const float share = float(REXCVAR_GET(bourne_small_cull));
  if (share > 0.0f && Be32(Guest(base, ctx.r3.u32 + 4)) != 0) {
    CullSmall(base, ctx.r3.u32, ctx.r4.u32, ctx.r5.u32, share);
    static std::atomic<uint64_t> lists{0};
    const uint64_t n = lists.fetch_add(1, std::memory_order_relaxed) + 1;
    if (n % 300 == 0)
      REXLOG_INFO("[bourne] small cull in the draw lists (bourne_small_cull {}): {} visible meshes, {} dropped, {} "
                  "without bounds", share, g_list_visible.load(), g_list_culled.load(), g_list_unknown.load());
  }
  static const bool diag = REXCVAR_GET(bourne_diag_bounds);
  if (diag) {
    static std::mutex mutex;
    static std::unordered_map<std::string, uint32_t> paths, frustum;
    static std::unordered_map<std::string, std::string> samples;
    static uint32_t lists = 0, elements = 0;
    static uint64_t why[4];  // unreadable element data, id out of range, bit clear, visible
    static uint32_t calls = 0;
    std::lock_guard lock(mutex);
    const uint32_t list = ctx.r3.u32, view = ctx.r4.u32, map = ctx.r5.u32;
    if (Be32(Guest(base, list + 4)) == 0 || ++calls % 5 != 0) {  // non-empty lists, a sample: the search is slow
      __imp__sub_82E7AD48(ctx, base);
      return;
    }
    if (lists % 50 == 0 && Readable(base, view, 0x1000))
      for (uint32_t o = 0; o + 12 <= 0x1000; o += 4)
        if (FrustumShape(base, view + o))
          ++frustum["view+" + std::to_string(o)];
    const uint32_t map_heap = Be32(Guest(base, map));
    const uint32_t bits = map_heap ? map_heap : map + 4;
    const uint32_t links = Be32(Guest(base, list)), nlinks = Be32(Guest(base, list + 4));
    for (uint32_t i = 0; i < nlinks && i < 64; ++i) {
      const uint32_t link = Be32(Guest(base, links + 4 * i));
      const uint32_t data = Be32(Guest(base, link + 40)), count = Be32(Guest(base, link + 72));
      if (!Readable(base, data, 128) || count > 65536) {
        ++why[0];
        continue;
      }
      for (uint32_t k = 0, searched = 0; k < count && k < 4096 && searched < 2 && elements < 3000; ++k) {
        const uint32_t element = data + k * 128;
        const uint32_t id = Be32(Guest(base, element));
        if (id > 0x100000 || !Readable(base, bits + (id >> 5) * 4, 4)) {
          ++why[1];
          continue;
        }
        if (!(Be32(Guest(base, bits + (id >> 5) * 4)) & (1u << (id & 31)))) {
          ++why[2];
          continue;
        }
        ++why[3];
        ++elements;
        ++searched;
        SearchBounds(base, element, paths, samples);
      }
    }
    if (++lists % 20 == 0) {
      for (auto* m : {&frustum, &paths}) {
        std::vector<std::pair<std::string, uint32_t>> top(m->begin(), m->end());
        std::sort(top.begin(), top.end(), [](auto& a, auto& b) { return a.second > b.second; });
        for (size_t i = 0; i < top.size() && i < 10; ++i)
          REXLOG_INFO("[bounds] {} {}: {}{}", m == &frustum ? "frustum" : "bounds", top[i].first, top[i].second,
                      m == &paths ? "  (" + samples[top[i].first] + ")" : std::string());
      }
      REXLOG_INFO("[bounds] {} lists, {} visible elements searched; list {:08X} links {} map {:08X} (heap {:08X})",
                  lists, elements, list, nlinks, map, map_heap);
      REXLOG_INFO("[bounds] elements: {} lists unreadable, {} ids out of range, {} not visible, {} visible", why[0],
                  why[1], why[2], why[3]);
    }
  }
  __imp__sub_82E7AD48(ctx, base);
}
