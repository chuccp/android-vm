#pragma once

#include <cstdint>
#include <array>
#include <string>
#include <memory>
#include <vector>

namespace nestvm::render {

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

// Content classification independent of the host presentation path.
enum class SceneContentKind : uint8_t {
  kGroup = 1,
  kDraw = 2,
  kText = 3,
  kImage = 4,
  kSurface = 5,
  kCustomContent = 6,
};

enum class SceneRenderPath : uint8_t {
  kCanvas = 1,
  kHostView = 2,
  kPlugin = 3,
};

enum class SceneSemanticRole : uint8_t {
  kNone = 0,
  kContainer = 1,
  kTextDisplay = 2,
  kTextEditable = 3,
  kActionClick = 4,
  kToggle = 5,
  kChoice = 6,
  kRange = 7,
  kCollection = 8,
  kScrollable = 9,
  kDrawer = 10,
  kImage = 11,
  kMedia = 12,
  kSurface = 13,
  kWebContent = 14,
  kToolbar = 15,
  kDialogRoot = 16,
  kPopupRoot = 17,
};

enum SceneVisualTraitFlags : uint32_t {
  kSceneTraitClickable = 1u << 0,
  kSceneTraitLongClickable = 1u << 1,
  kSceneTraitCheckable = 1u << 2,
  kSceneTraitSelectable = 1u << 3,
  kSceneTraitFocusable = 1u << 4,
  kSceneTraitHorizontalScroll = 1u << 5,
  kSceneTraitVerticalScroll = 1u << 6,
  kSceneTraitHasText = 1u << 7,
  kSceneTraitHasImage = 1u << 8,
  kSceneTraitHasMenu = 1u << 9,
  kSceneTraitHasNavigation = 1u << 10,
};

enum class SceneLayerKind : uint8_t {
  kApp = 1,
  kPopup = 2,
  kDialog = 3,
  kSystemOverlay = 4,
};

enum class SceneOutsideTapPolicy : uint8_t {
  kNone = 0,
  kDismiss = 1,
  kPassThrough = 2,
};

enum class SceneScrollAxis : uint8_t {
  kNone = 0,
  kHorizontal = 1,
  kVertical = 2,
};

enum class SceneScrollState : uint8_t {
  kIdle = 0,
  kDragging = 1,
  kSettling = 2,
  kOverscrolled = 3,
};

enum class SceneViewportOwner : uint8_t {
  kGuestView = 1,
  kHostPlugin = 2,
};

enum class SceneDrawerSide : uint8_t {
  kStart = 1,
  kEnd = 2,
};

enum class ScenePlatformWidget : uint32_t {
  kNone = 0,
  kTextView = 1,
  kButton = 2,
  kImageButton = 3,
  kEditText = 4,
  kAutoCompleteTextView = 5,
  kCheckBox = 6,
  kRadioButton = 7,
  kSwitch = 8,
  kToggleButton = 9,
  kCheckedTextView = 10,
  kSeekBar = 11,
  kProgressBar = 12,
  kRatingBar = 13,
  kDatePicker = 14,
  kCalendarView = 15,
  kNumberPicker = 16,
  kSearchView = 17,
  kToolbar = 18,
  kImageView = 19,
  kWebView = 20,
  kVideoView = 21,
  kTextureView = 22,
  kSurfaceView = 23,
  kTimePicker = 24,
};

enum class ScenePropertyType : uint8_t {
  kBool = 1,
  kI32 = 2,
  kU32 = 3,
  kF32 = 4,
  kStringUtf8 = 5,
  kRectI32 = 6,
  kPointI32 = 7,
  kColorArgb = 8,
  kBytes = 9,
  kNodeRef = 10,
  kResourceRef = 11,
};

enum class ScenePropertyKey : uint16_t {
  kPlatformWidget = 1,  // kU32 — 平台控件样式提示（role 决定行为，本属性只选变体）
  kOverlayToken = 2,    // kU32 — 宿主弹层桥身份（PopupWindow/Dialog 外点关闭回灌）
  kHintText = 3,        // kStringUtf8 — TextView/EditText hint 文案
  kHintColor = 4,       // kU32 — TextView/EditText hint 颜色 ARGB
  kCustomFont = 5,      // kStringUtf8 — TextView 自定义字体文件绝对路径
  kOverlayDrawResource = 6,  // kResourceRef — app-owned dispatchDraw overlay 命令流
  kWebViewSettings = 7,      // kU32 — WebSettings 语义位图
  kWebViewTextZoom = 8,      // kU32 — WebSettings.getTextZoom()
  kWebViewUserAgent = 9,     // kStringUtf8 — WebSettings.getUserAgentString()
  kWebViewScriptSeq = 10,    // kU32 — 待执行 JS 序号
  kWebViewScript = 11,       // kStringUtf8 — 最近一次待执行 JS 脚本
  kForegroundDrawResource = 12, // kResourceRef — View.onDrawForeground 绘制流
  kForegroundSpecResource = 13, // kResourceRef — View.mForeground Drawable 规格
  kPlatformDefaultBackground = 14, // kU32 — 平台控件补建的默认背景标记
  kDatePickerMode = 15,      // kU32 — DatePicker 展示模式（1 spinner / 2 calendar）
  kTimePickerMode = 16,      // kU32 — TimePicker 展示模式（1 spinner / 2 clock）
  kThumbDrawableResource = 17,  // kU32 — Switch thumb drawable 资源 id
  kTrackDrawableResource = 18,  // kU32 — Switch track drawable 资源 id
  kSearchIconifiedByDefault = 19,  // kU32 — SearchView.iconifiedByDefault (0/1)
  kCalendarFirstDayOfWeek = 20,   // kU32 — CalendarView firstDayOfWeek
  kCalendarShowWeekNumber = 21,   // kU32 — CalendarView showWeekNumber
  kCalendarShownWeekCount = 22,   // kU32 — CalendarView shownWeekCount
  kCalendarSelectedWeekBg = 23,   // kU32 — CalendarView selectedWeekBackgroundColor
  kCalendarFocusedMonthColor = 24, // kU32 — CalendarView focusedMonthDateColor
  kCalendarUnfocusedMonthColor = 25, // kU32 — CalendarView unfocusedMonthDateColor
  kCalendarSelectedDateBar = 26,  // kU32 — CalendarView selectedDateVerticalBar color
  kCalendarWeekDayColor = 27,     // kU32 — CalendarView weekDayTextAppearance color
};

struct SceneProperty {
  uint16_t key = 0;
  ScenePropertyType type = ScenePropertyType::kU32;
  std::vector<uint8_t> payload;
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
  kSceneNodeSelectable = 1u << 11,
};

struct SceneResource {
  uint32_t process_id = 0;
  uint32_t resource_id = 0;
  uint32_t generation = 1;
  uint64_t content_hash = 0;
  SceneResourceKind kind = SceneResourceKind::kDrawStream;
  int32_t dimensions[2] = {0, 0};
  float density = 0.0f;
  uint32_t color_space = 0;
  std::shared_ptr<const std::vector<uint8_t>> bytes;
};

struct SceneNode {
  uint32_t process_id = 0;
  uint32_t window_id = 0;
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
  SceneContentKind content_kind = SceneContentKind::kDraw;
  SceneRenderPath render_path = SceneRenderPath::kCanvas;
  SceneSemanticRole semantic_role = SceneSemanticRole::kNone;
  uint32_t visual_traits = 0;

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
  int32_t guest_button_resource = 0;
  // TextView compound drawables: [start, top, end, bottom] guest drawable
  // resource ids + drawablePadding + drawableTint ARGB.
  int32_t compound_drawable_side[4] = {0, 0, 0, 0};
  int32_t compound_drawable_padding = 0;
  uint32_t compound_drawable_tint = 0;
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
  // 图片着色 ARGB（kPropImageTint ← guest ImageView.mImageTintColor /
  // Drawable colorFilter；如 zhihu 图标 tint ColorStateList）。
  uint32_t image_tint = 0;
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

  // Scroll viewport semantics (SCN1 v12). Guest View or platform Plugin owns the
  // semantic range; the host only renders and converts input.
  SceneScrollAxis scroll_axis = SceneScrollAxis::kNone;
  SceneScrollState scroll_state = SceneScrollState::kIdle;
  SceneViewportOwner viewport_owner = SceneViewportOwner::kGuestView;
  int32_t scroll_viewport[2] = {0, 0};
  int32_t scroll_content[2] = {0, 0};
  int32_t scroll_offset[2] = {0, 0};
  int32_t scroll_range[2] = {0, 0};

  // Drawer semantics (SCN1 v12).
  SceneDrawerSide drawer_side = SceneDrawerSide::kStart;
  bool drawer_open = false;
  float drawer_progress = 0.0f;
  uint32_t drawer_scrim_color = 0x99000000u;
  float drawer_scrim_alpha = 0.6f;

  std::vector<SceneProperty> properties;
};

struct SceneLayer {
  uint32_t layer_id = 0;
  uint32_t window_id = 0;
  uint32_t root_id = kSceneNoId;
  SceneLayerKind kind = SceneLayerKind::kApp;
  int32_t z_order = 0;
  bool modal = false;
  uint32_t dim_color = 0xFF000000u;
  float dim_alpha = 0.0f;
  uint32_t focus_scope = 0;
  SceneOutsideTapPolicy outside_tap_policy = SceneOutsideTapPolicy::kNone;
  int32_t root_card_bounds[4] = {0, 0, 0, 0};
  bool visible = true;
  float transition_progress = 0.0f;
  uint32_t flags = 0;
};

struct SceneFrame {
  uint32_t process_id = 0;
  uint64_t snapshot_id = 0;
  uint64_t frame_token = 0;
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
  uint32_t process_id = 0;
  uint64_t snapshot_id = 0;
  uint64_t frame_token = 0;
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

}  // namespace nestvm::render
