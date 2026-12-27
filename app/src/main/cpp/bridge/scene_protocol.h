#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "bridge/ui_bridge_protocol.h"
#include "render_contract/scene_graph.h"

namespace nestvm::bridge {

constexpr uint16_t kSceneProtocolVersion = 12;
constexpr uint32_t kSceneMaxNodes = 200000;
constexpr uint32_t kSceneMaxLayers = 32;
constexpr uint32_t kSceneMaxResources = 200000;
constexpr uint32_t kSceneMaxResourceBytes = 192u * 1024u * 1024u;
constexpr uint32_t kSceneMaxPropertiesPerNode = 4096;
constexpr uint32_t kSceneMaxPropertyBytes = 1024u * 1024u;

// Builds the product scene model from the current Guest View traversal.
// Host consumes only this model; View class names are diagnostics and never
// reach the wire as rendering instructions.
render::SceneFrame BuildSceneFrame(const ViewSnapshot& snapshot,
                                   int32_t viewport_width,
                                   int32_t viewport_height,
                                   const render::SceneFrame* previous = nullptr);

std::vector<uint8_t> SerializeSceneFrame(const render::SceneFrame& frame);
bool ParseSceneFrame(const uint8_t* data, size_t size,
                     render::SceneFrame* frame, std::string* error);
bool ParseScenePatch(const uint8_t* data, size_t size,
                     render::ScenePatch* patch, std::string* error);
bool ValidateSceneFrame(const render::SceneFrame& frame, std::string* error);

render::ScenePatch BuildScenePatch(const render::SceneFrame& base,
                                   const render::SceneFrame& next);
std::vector<uint8_t> SerializeScenePatch(const render::ScenePatch& patch);
bool ApplyScenePatch(const render::SceneFrame& base,
                     const render::ScenePatch& patch,
                     render::SceneFrame* frame, std::string* error);

// The live session uses one Scene mirror: the first submit is full, following
// submits are patches against the prior successful revision.
std::vector<uint8_t> SubmitSceneFrame(render::SceneFrame frame);
// 上一帧已提交的 Scene 模型（跨帧稳定资源身份用；无基线时返回空）。
std::shared_ptr<const render::SceneFrame> CopyLastSceneModel();

// 句柄型资源负载：WriteResource 对 >= 256KB 的负载首次整份下发，之后只下发 8 字节
// 句柄；宿主按句柄回取一次并缓存。返回 nullptr 表示句柄已淘汰（宿主应请求全量帧）。
std::shared_ptr<const std::vector<uint8_t>> GetSceneResourcePayloadByHandle(
    uint64_t handle);

// 空闲回收：连续 idle_ticks_to_drop 次检查都没有任何查询/下发就整体释放句柄表。
// 返回本次真正释放的句柄表字节数（未触发时返回 0）。
size_t TrimSceneResourceHandles(uint32_t idle_ticks_to_drop);

void CacheSceneFrame(const render::SceneFrame& frame);
std::vector<uint8_t> CopyLastSceneFrame();
void ResetSceneFrameCache();
uint32_t LastSceneRevision();

}  // namespace nestvm::bridge
