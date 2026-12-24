#pragma once

#include <cstdint>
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

void CacheSceneFrame(const render::SceneFrame& frame);
std::vector<uint8_t> CopyLastSceneFrame();
void ResetSceneFrameCache();
uint32_t LastSceneRevision();

}  // namespace nestvm::bridge
