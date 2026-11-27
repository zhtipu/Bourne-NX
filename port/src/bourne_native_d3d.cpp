// Bourne (2026-11-13, bourne_native_d3d): the hottest Direct3D runtime functions of UE3's rendering thread as native
// code. The bazaar profile's bottleneck thread spends ~3.7 % in the two shader constant setters alone (sub_822F6610,
// sub_822F66F0): a loop of unaligned 16-byte vector loads (lvlx/lvrx, emulated with permutes in the translated code)
// and aligned stores into the device's constant table, then the dirty bits ORed into m_Pending. Natively that is one
// copy and one OR: both sides are big-endian guest memory, so the bytes move as they are.
//
//   void SetVertexShaderConstantF(D3DDevice* r3, UINT start r4, const float* src r5, UINT vec4s r6, u64 dirty r7)
//     -> device + (start + 120) * 16 (VertexShaderF, +0x780), m_Pending[0] |= dirty
//   SetPixelShaderConstantF: the same with + 376 (PixelShaderF, +0x1780) and m_Pending[1].
//
// bourne_native_d3d_verify (PC): every call runs the original on the guest memory, keeps its result, puts the memory
// back, runs the native one and compares the two byte for byte ("[codegen] DIFFERENCE" on a mismatch).
#include <atomic>
#include <cstdint>
#include <cstring>
#include <vector>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/platform.h>
#include <rex/system/xmemory.h>

REXCVAR_DEFINE_BOOL(bourne_native_d3d, true, "Bourne/Performance",
                    "Native versions of the Direct3D shader constant setters (the hottest D3D functions of UE3's "
                    "rendering thread); false runs the translated ones")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(bourne_native_d3d_verify, false, "Bourne/Debug",
                    "PC: run the translated constant setter too and compare its result with the native one")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

REX_EXTERN(__imp__sub_822F6610);
REX_EXTERN(__imp__sub_822F66F0);

namespace {

uint8_t* GuestBytes(uint8_t* base, uint32_t address) {
#if REX_PLATFORM_WIN32
  return base + address + (address >= 0xE0000000u ? 0x1000u : 0u);
#else
  return base + address;
#endif
}

// The native body: count 16-byte constants from src to the device's table at register `first`, then the dirty bits
// into the big-endian m_Pending word.
void SetConstants(uint8_t* base, uint32_t device, uint32_t first, uint32_t src, uint32_t count, uint64_t dirty,
                  uint32_t pending_offset) {
  const uint32_t dest = device + first * 16;
  if (count) {
    rex::memory::MarkStoreCardsAt(base, dest, count * 16);
    std::memmove(GuestBytes(base, dest), GuestBytes(base, src), size_t(count) * 16);
  }
  uint8_t* p = GuestBytes(base, device + pending_offset);
  uint64_t v;
  std::memcpy(&v, p, 8);
  v = __builtin_bswap64(__builtin_bswap64(v) | dirty);
  std::memcpy(p, &v, 8);
}

std::atomic<uint64_t> g_verified{0}, g_mismatched{0};

void Run(PPCContext& ctx, uint8_t* base, uint32_t first_base, uint32_t pending_offset,
         void (*original)(PPCContext&, uint8_t*)) {
  static const bool native = REXCVAR_GET(bourne_native_d3d);
  if (!native) {
    original(ctx, base);
    return;
  }
  const uint32_t device = ctx.r3.u32, first = ctx.r4.u32 + first_base, src = ctx.r5.u32, count = ctx.r6.u32;
  const uint64_t dirty = ctx.r7.u64;
#if !defined(__SWITCH__)
  static const bool verify = REXCVAR_GET(bourne_native_d3d_verify);
  if (verify && count <= 512) {
    const uint32_t dest = device + first * 16;
    std::vector<uint8_t> before(size_t(count) * 16), theirs(size_t(count) * 16);
    uint8_t pending_before[8], pending_theirs[8];
    std::memcpy(before.data(), GuestBytes(base, dest), before.size());
    std::memcpy(pending_before, GuestBytes(base, device + pending_offset), 8);
    PPCContext copy = ctx;
    original(copy, base);
    std::memcpy(theirs.data(), GuestBytes(base, dest), theirs.size());
    std::memcpy(pending_theirs, GuestBytes(base, device + pending_offset), 8);
    std::memcpy(GuestBytes(base, dest), before.data(), before.size());
    std::memcpy(GuestBytes(base, device + pending_offset), pending_before, 8);
    SetConstants(base, device, first, src, count, dirty, pending_offset);
    const bool same = std::memcmp(theirs.data(), GuestBytes(base, dest), theirs.size()) == 0 &&
                      std::memcmp(pending_theirs, GuestBytes(base, device + pending_offset), 8) == 0;
    const uint64_t n = g_verified.fetch_add(1, std::memory_order_relaxed) + 1;
    if (!same && g_mismatched.fetch_add(1, std::memory_order_relaxed) < 16)
      REXLOG_ERROR("[codegen] DIFFERENCE: native shader constant setter: register {} count {} from {:08X} differs "
                   "from the translated one",
                   first, count, src);
    if ((n & 0xFFFFF) == 0)
      REXLOG_INFO("[codegen] native shader constant setters: {} calls compared with the translated ones, {} differ",
                  n, g_mismatched.load());
    return;
  }
#endif
  SetConstants(base, device, first, src, count, dirty, pending_offset);
}

}  // namespace

// SetVertexShaderConstantF
REX_HOOK_RAW(sub_822F6610) {
  Run(ctx, base, 120, 0, __imp__sub_822F6610);
}

// SetPixelShaderConstantF
REX_HOOK_RAW(sub_822F66F0) {
  Run(ctx, base, 376, 8, __imp__sub_822F66F0);
}
