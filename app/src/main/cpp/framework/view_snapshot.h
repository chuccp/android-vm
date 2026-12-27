#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "bridge/ui_bridge_protocol.h"
#include "render_contract/render_output.h"

namespace nestvm::runtime {
struct VMState;
struct VObject;
}

namespace nestvm::framework {

// Guest View tree -> pure value snapshot; the only VM-aware snapshot entry.
bridge::ViewSnapshot BuildSnapshotFromGuest(runtime::VMState& state,
                                             runtime::VObject* content_view);
uint32_t GuestStableObjectId(runtime::VMState& state, runtime::VObject* object);

bool ExportViewTree(runtime::VMState* state, runtime::VObject* content_view,
                    int32_t width, int32_t height, render::RenderOutput* output);
bool ExportViewTreeFromSnapshot(runtime::VMState* state, runtime::VObject* content_view,
                                int32_t width, int32_t height,
                                render::RenderOutput* output,
                                const bridge::ViewSnapshot& snap);
void RegisterUiBridgeProtocol();

// 整屏像素型 Drawable 规格的句柄表：规格首次下发整份字节（[kind=5][w][h][pixels]），
// 之后同一缓冲只下发 [kind=6][id]（9 字节）；宿主按 id 回取一次并缓存。
// 未命中（从未下发 / 已被淘汰）返回 nullptr。
std::shared_ptr<const std::vector<uint8_t>> GetDrawableSpecByHandle(uint64_t id);

// 空闲回收：连续 idle_ticks_to_drop 次检查都没有任何查询/下发就整体释放句柄表。
// 返回本次真正释放的句柄表字节数（未到阈值/未触发时返回 0）。
size_t TrimDrawableSpecHandles(uint32_t idle_ticks_to_drop);

}  // namespace nestvm::framework
