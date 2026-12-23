#pragma once

#include <cstdint>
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

}  // namespace nestvm::framework
