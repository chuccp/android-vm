#pragma once

#include <cstdint>
#include <array>
#include <string>
#include <vector>

namespace dexvm::render {

constexpr uint32_t kSceneNoId = 0xFFFFFFFFu;

enum class SceneNodeKind : uint8_t {
  kGroup = 1,
  kDraw = 2,
  kText = 3,
  kImage = 4,
  kSurface = 5,
  kEditable = 6,
  kPlugin = 7,
  kHostView = 8,
};

enum class SceneLayerKind : uint8_t {
  kApp = 1,
  kPopup = 2,
  kDialog = 3,
  kSystemOverlay = 4,
};

enum class SceneResourceKind : uint8_t {
  kDrawStream = 1,
  kImagePixels = 2,
  kEncodedImage = 3,
  kDrawableSpec = 4,
  kTextSpans = 5,
};

enum class SceneAccessibilityRole : uint8_t {
  kNone = 0,
  kButton = 1,
  kCheckBox = 2,
  kRadioButton = 3,
  kSwitch = 4,
  kSeekBar = 5,
  kRatingBar = 6,
  kProgressBar = 7,
  kList = 8,
  kGrid = 9,
  kImage = 10,
  kEditText = 11,
  kToolbar = 12,
  kTab = 13,
};

enum class SceneCollectionKind : uint8_t {
  kNone = 0,
  kList = 1,
  kGrid = 2,
};

enum class SceneRangeType : uint8_t {
  kNone = 0,
  kInt = 1,
  kFloat = 2,
  kPercent = 3,
};

enum SceneAccessibilityCollectionFlags : uint8_t {
  kSceneCollectionHierarchical = 1u << 0,
  kSceneCollectionItemHeading = 1u << 1,
};

enum SceneNodeFlags : uint32_t {
  kSceneNodeVisible = 1u << 0,
  kSceneNodeClickable = 1u << 1,
  kSceneNodeFocusable = 1u << 2,
  kSceneNodeClipToBounds = 1u << 3,
  kSceneNodeEnabled = 1u << 4,
  kSceneNodeSelected = 1u << 5,
  kSceneNodeFocused = 1u << 6,
  kSceneNodeEditable = 1u << 7,
  kSceneNodeLongClickable = 1u << 8,
  kSceneNodeCheckable = 1u << 9,
  kSceneNodeChecked = 1u << 10,
};

struct SceneResource {
  uint32_t resource_id = 0;
  uint32_t generation = 1;
  SceneResourceKind kind = SceneResourceKind::kDrawStream;
  std::vector<uint8_t> bytes;
};

struct SceneNode {
  uint32_t object_id = kSceneNoId;
  uint32_t node_generation = 1;
  uint32_t layer_id = 0;
  uint32_t parent_id = kSceneNoId;
  uint32_t child_index = 0;
  int32_t guest_view_id = -1;
  int32_t guest_surface_id = 0;
  bool surface_external_active = false;
  uint32_t host_view_id = 0;
  SceneNodeKind kind = SceneNodeKind::kDraw;

  int32_t bounds[4] = {0, 0, 0, 0};
  float matrix[6] = {1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f};
  int32_t clip[4] = {0, 0, 0, 0};
  int32_t overscroll[2] = {0, 0};
  float alpha = 1.0f;
  float elevation = 0.0f;
  float z_order = 0.0f;
  uint32_t background_color = 0;
  uint32_t flags = kSceneNodeVisible;

  uint32_t draw_resource_id = 0;
  uint32_t image_resource_id = 0;
  uint32_t text_span_resource_id = 0;
  uint32_t background_resource_id = 0;
  int32_t guest_image_resource = 0;
  int32_t guest_background_resource = 0;
  int32_t image_scale_type = 0;
  int32_t input_type = 0;
  uint32_t background_tint = 0;
  int32_t text_gravity = 0;
  int32_t text_max_lines = 0;
  int32_t text_ellipsize = 0;
  int32_t text_style = 0;
  float letter_spacing = 0.0f;
  float line_spacing_extra = 0.0f;
  float line_spacing_multiplier = 1.0f;
  bool include_font_padding = true;
  // Toolbar 显式设置过导航（汉堡）图标：宿主据此在工具栏左侧画三横。
  bool has_nav_icon = false;
  // Toolbar 有菜单项：宿主在右侧画溢出（⋮）图标。
  bool has_menu = false;
  // 溢出图标着色 ARGB（kPropIconTint ← guest Toolbar.mOverflowIconTint）。
  // 0 表示帧里没带，宿主按 Material 浅色主题的等价值兜底。
  uint32_t icon_tint = 0;
  // 视图内距（left/top/right/bottom）：宿主张贴到控件 padding，缺了文字会贴边。
  int32_t padding[4] = {0, 0, 0, 0};
  std::string text;
  float text_size = 0.0f;
  uint32_t text_color = 0;
  std::string content_description;
  // 节点类名（ViewNode.class_name 的快照）：宿主侧按它物化真实控件类。
  std::string class_name;
  // Toolbar 副标题（guest mSubtitle）：宿主 Toolbar 有第二行小字，此前从不
  // 下发，桥接版只有标题、副标题整行缺失。
  std::string subtitle;

  SceneAccessibilityRole accessibility_role = SceneAccessibilityRole::kNone;
  uint8_t accessibility_importance = 0;
  uint8_t accessibility_live_region = 0;
  SceneRangeType accessibility_range_type = SceneRangeType::kNone;
  float accessibility_range_min = 0.0f;
  float accessibility_range_max = 0.0f;
  float accessibility_range_current = 0.0f;
  SceneCollectionKind accessibility_collection_kind = SceneCollectionKind::kNone;
  uint8_t accessibility_collection_selection_mode = 0;
  uint8_t accessibility_collection_flags = 0;
  int32_t accessibility_collection_rows = 0;
  int32_t accessibility_collection_columns = 0;
  int32_t accessibility_collection_row = 0;
  int32_t accessibility_collection_column = 0;
  int32_t accessibility_collection_row_span = 0;
  int32_t accessibility_collection_column_span = 0;
  // 控件状态（选择类叶子控件回灌）：宿主物化 CheckBox/RadioButton/SeekBar/
  // RatingBar 时用它恢复勾选、进度与星级，否则控件只有默认外观。
  uint8_t checked = 0;
  uint8_t num_stars = 0;
  int32_t progress = 0;
  int32_t progress_max = 0;
  float rating = 0.0f;
  // guest 主题的 colorAccent（ARGB）：ProgressBar/Switch/SeekBar 的轨道与滑块
  // 由宿主平台控件绘制，默认取宿主自己的强调色（系统蓝）。回灌主题绿才能
  // 和直装一致。0 表示 guest 侧没有可用强调色，宿主保持默认。
  uint32_t accent_color = 0;
};

struct SceneLayer {
  uint32_t layer_id = 0;
  uint32_t root_id = kSceneNoId;
  SceneLayerKind kind = SceneLayerKind::kApp;
  int32_t z_order = 0;
  float dim = 0.0f;
  uint32_t flags = 0;
};

struct SceneFrame {
  uint32_t revision = 0;
  int32_t viewport_width = 0;
  int32_t viewport_height = 0;
  std::vector<SceneLayer> layers;
  std::vector<SceneNode> nodes;
  std::vector<SceneResource> resources;
};

// A patch replaces the layer table, upserts changed nodes and resources, and
// removes the explicitly listed identities. Unchanged resources stay live on
// the host; a revision mismatch forces a new full frame.
struct ScenePatch {
  uint32_t base_revision = 0;
  uint32_t revision = 0;
  int32_t viewport_width = 0;
  int32_t viewport_height = 0;
  int32_t damage[4] = {0, 0, 0, 0};
  std::vector<std::array<int32_t, 4>> damage_rects;
  std::vector<SceneLayer> layers;
  std::vector<SceneNode> nodes;
  std::vector<uint32_t> removed_object_ids;
  std::vector<SceneResource> resources;
  std::vector<uint32_t> released_resource_ids;
};

}  // namespace dexvm::render
