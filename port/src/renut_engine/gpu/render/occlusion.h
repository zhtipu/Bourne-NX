// Bourne (2026-11-04, bourne_occlusion): real answers to the game's occlusion queries.
//
// UE3 hides what its occlusion queries find hidden. Renut answered every query "visible" (1,000 samples, the bring-up
// fix for UE3 waiting forever on results nothing produced), so the open streets drew every building and prop behind
// the facades: about 95% of the bazaar's draws go through a query (measured by answering all of them "hidden").
// Here D3DQuery_Issue's begin and end become a GPU occlusion query around the draws between them (plume's
// beginOcclusionQuery / endOcclusionQuery: the samples-passed counter on deko3d, an occlusion query on D3D12), read
// back when the frame's GPU work is done; D3DQuery_GetData answers with that count when the query's latest end has
// one, and "visible" otherwise, so the game never waits for the GPU.
#pragma once

#include <cstdint>

namespace renut::gpu {
struct VideoState;
}

namespace renut::gpu::occlusion {

// The game thread, from the D3DQuery_Issue hook: an occlusion query begins or ends (queued in draw order).
void Issue(uint32_t device_va, uint32_t query_va, bool begin);
// The game thread, from FlushDeferredVertices: an indexed user-pointer draw's vertices and indices (a query's box
// while one is open: they make the key its count is kept under).
void NoteBoxData(const uint8_t *data, uint32_t bytes);
// The game thread, from the D3DQuery_GetData hook: true and the count when the query's latest end has its result.
bool Result(uint32_t query_va, uint32_t *samples);
// The render thread: a frame slot's GPU work is done (WaitSlotLocked): its queries' counts are read.
void CollectLocked(VideoState &s, uint32_t slot);
// The render thread: a command list is about to close (EndListTiming): a query still open is ended in it.
void CloseOpenLocked(VideoState &s);
bool Enabled();

}  // namespace renut::gpu::occlusion
