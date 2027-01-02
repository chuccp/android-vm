#include "bridge/scene_protocol.h"
#include "bridge/draw_image_registry.h"
#include "render_contract/draw_model.h"

#if defined(__ANDROID__)
#include <android/log.h>
#include <sys/system_properties.h>
#else
#define ANDROID_LOG_INFO 0
#define __android_log_print(level, tag, ...) ((void)0)
#endif

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cmath>
#include <cstring>
#include <deque>
#include <iterator>
#include <limits>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <unordered_set>

namespace nestvm::bridge {
namespace {

constexpr uint8_t kSceneFrameKindFull = 1;
constexpr uint8_t kSceneFrameKindPatch = 2;
constexpr size_t kSceneHeaderBytes = 19;
std::mutex g_scene_cache_mu;
std::shared_ptr<const render::SceneFrame> g_last_scene_model;
// 上一帧模型：只用于在切换帧时给宿主 Java 侧渲染留一帧句柄宽限；空闲 trim 时清掉。
std::shared_ptr<const render::SceneFrame> g_prev_scene_model;
bool g_has_scene_baseline = false;
uint32_t g_last_scene_revision = 0;

void PutU8(std::vector<uint8_t>* out, uint8_t value) {
  out->push_back(value);
}

void PutU16(std::vector<uint8_t>* out, uint16_t value) {
  out->push_back(static_cast<uint8_t>(value));
  out->push_back(static_cast<uint8_t>(value >> 8));
}

void PutU32(std::vector<uint8_t>* out, uint32_t value) {
  out->push_back(static_cast<uint8_t>(value));
  out->push_back(static_cast<uint8_t>(value >> 8));
  out->push_back(static_cast<uint8_t>(value >> 16));
  out->push_back(static_cast<uint8_t>(value >> 24));
}

void PutU64(std::vector<uint8_t>* out, uint64_t value) {
  for (int shift = 0; shift < 64; shift += 8) {
    out->push_back(static_cast<uint8_t>(value >> shift));
  }
}

void PutI32(std::vector<uint8_t>* out, int32_t value) {
  PutU32(out, static_cast<uint32_t>(value));
}

void PutF32(std::vector<uint8_t>* out, float value) {
  uint32_t bits = 0;
  std::memcpy(&bits, &value, sizeof(bits));
  PutU32(out, bits);
}

void PutBytes(std::vector<uint8_t>* out, const std::vector<uint8_t>& bytes) {
  PutU32(out, static_cast<uint32_t>(bytes.size()));
  out->insert(out->end(), bytes.begin(), bytes.end());
}

void PutString(std::vector<uint8_t>* out, const std::string& value) {
  PutU32(out, static_cast<uint32_t>(value.size()));
  out->insert(out->end(), value.begin(), value.end());
}

class Reader {
 public:
  Reader(const uint8_t* data, size_t size) : data_(data), size_(size) {}

  bool U8(uint8_t* out) {
    if (!Need(1)) return false;
    *out = data_[offset_++];
    return true;
  }

  bool U16(uint16_t* out) {
    if (!Need(2)) return false;
    *out = static_cast<uint16_t>(data_[offset_] |
                                 (data_[offset_ + 1] << 8));
    offset_ += 2;
    return true;
  }

  bool U32(uint32_t* out) {
    if (!Need(4)) return false;
    *out = static_cast<uint32_t>(data_[offset_]) |
           (static_cast<uint32_t>(data_[offset_ + 1]) << 8) |
           (static_cast<uint32_t>(data_[offset_ + 2]) << 16) |
           (static_cast<uint32_t>(data_[offset_ + 3]) << 24);
    offset_ += 4;
    return true;
  }

  bool U64(uint64_t* out) {
    if (!Need(8)) return false;
    uint64_t value = 0;
    for (int shift = 0; shift < 64; shift += 8) {
      value |= static_cast<uint64_t>(data_[offset_++]) << shift;
    }
    *out = value;
    return true;
  }

  bool I32(int32_t* out) {
    uint32_t value = 0;
    if (!U32(&value)) return false;
    *out = static_cast<int32_t>(value);
    return true;
  }

  bool F32(float* out) {
    uint32_t bits = 0;
    if (!U32(&bits)) return false;
    std::memcpy(out, &bits, sizeof(bits));
    return true;
  }

  bool String(std::string* out, uint32_t limit = 1024u * 1024u) {
    uint32_t size = 0;
    if (!U32(&size) || size > limit || !Need(size)) return false;
    out->assign(reinterpret_cast<const char*>(data_ + offset_), size);
    offset_ += size;
    return true;
  }

  bool Bytes(std::vector<uint8_t>* out, uint32_t limit) {
    uint32_t size = 0;
    if (!U32(&size) || size > limit || !Need(size)) return false;
    out->assign(data_ + offset_, data_ + offset_ + size);
    offset_ += size;
    return true;
  }

  bool Skip(size_t count) {
    if (!Need(count)) return false;
    offset_ += count;
    return true;
  }

  bool Take(uint32_t count, std::vector<uint8_t>* out) {
    if (count > kSceneMaxPropertyBytes || !Need(count)) return false;
    out->assign(data_ + offset_, data_ + offset_ + count);
    offset_ += count;
    return true;
  }

  size_t remaining() const { return size_ - offset_; }
  size_t offset() const { return offset_; }

 private:
  bool Need(size_t size) const {
    return size <= size_ - offset_;
  }

  const uint8_t* data_ = nullptr;
  size_t size_ = 0;
  size_t offset_ = 0;
};

const PropValue* FindProp(const ViewNode& node, uint16_t key) {
  // props 已按 key 稳定排序（ViewSnapshotBuilder::Build）：二分查找首个匹配。
  size_t lo = 0;
  size_t hi = node.props.size();
  while (lo < hi) {
    const size_t mid = lo + ((hi - lo) >> 1);
    if (node.props[mid].key < key) {
      lo = mid + 1;
    } else {
      hi = mid;
    }
  }
  if (lo < node.props.size() && node.props[lo].key == key) return &node.props[lo].value;
  return nullptr;
}

int32_t IntProp(const ViewNode& node, uint16_t key, int32_t fallback = 0) {
  const PropValue* value = FindProp(node, key);
  return value == nullptr ? fallback : value->i;
}

float FloatProp(const ViewNode& node, uint16_t key, float fallback = 0.0f) {
  const PropValue* value = FindProp(node, key);
  return value == nullptr ? fallback : value->f;
}

uint32_t ColorProp(const ViewNode& node, uint16_t key) {
  const PropValue* value = FindProp(node, key);
  return value == nullptr ? 0 : static_cast<uint32_t>(value->i);
}

void ReadBounds(const ViewNode& node, int32_t out[4]) {
  const PropValue* bounds = FindProp(node, kPropBounds);
  if (bounds != nullptr) {
    std::copy(bounds->rect, bounds->rect + 4, out);
    return;
  }
  const PropValue* measured = FindProp(node, kPropMeasured);
  if (measured != nullptr) {
    out[0] = 0;
    out[1] = 0;
    out[2] = measured->rect[0];
    out[3] = measured->rect[1];
    return;
  }
  out[0] = out[1] = out[2] = out[3] = 0;
}

void BuildMatrix(const ViewNode& node, float matrix[6]) {
  const PropValue* translation = FindProp(node, kPropTranslation);
  const PropValue* scale = FindProp(node, kPropScale);
  float tx = translation != nullptr ? static_cast<float>(translation->rect[0]) : 0.0f;
  float ty = translation != nullptr ? static_cast<float>(translation->rect[1]) : 0.0f;
  float sx = scale != nullptr ? static_cast<float>(scale->rect[0]) / 4096.0f : 1.0f;
  float sy = scale != nullptr ? static_cast<float>(scale->rect[1]) / 4096.0f : 1.0f;
  float rotation = FloatProp(node, kPropRotation, 0.0f) * 3.14159265358979323846f / 180.0f;
  const float c = std::cos(rotation);
  const float s = std::sin(rotation);
  matrix[0] = c * sx;
  matrix[1] = -s * sy;
  matrix[2] = tx;
  matrix[3] = s * sx;
  matrix[4] = c * sy;
  matrix[5] = ty;
  if (const PropValue* pivot = FindProp(node, kPropPivot)) {
    const float dx = static_cast<float>(pivot->rect[0]) / 4096.0f;
    const float dy = static_cast<float>(pivot->rect[1]) / 4096.0f;
    // 宿主按节点中心应用旋转/缩放；将显式 pivot 与中心之差折算为平移补偿。
    matrix[2] += dx - (matrix[0] * dx + matrix[1] * dy);
    matrix[5] += dy - (matrix[3] * dx + matrix[4] * dy);
  }
}

bool IsViewGroup(const ViewNode& node) {
  return IntProp(node, kPropIsViewGroup, 0) != 0;
}

bool ClassNameEndsWith(const ViewNode& node, const char* suffix) {
  const size_t suffix_len = std::strlen(suffix);
  return node.class_name.size() >= suffix_len &&
         node.class_name.compare(node.class_name.size() - suffix_len,
                                 suffix_len, suffix) == 0;
}

bool IsEditableView(const ViewNode& node) {
  if (IntProp(node, kPropIsViewGroup, 0) != 0) return false;
  return ClassNameEndsWith(node, "EditText") ||
         ClassNameEndsWith(node, "TextInputEditText") ||
         ClassNameEndsWith(node, "AutoCompleteTextView");
}

bool IsPluginView(const ViewNode& node) {
  if (FindProp(node, kPropIsWebView) != nullptr) {
    return IntProp(node, kPropIsWebView, 0) != 0;
  }
  return ClassNameEndsWith(node, "WebView");
}

bool IsSurfaceView(const ViewNode& node) {
  return ClassNameEndsWith(node, "SurfaceView") ||
         ClassNameEndsWith(node, "TextureView") ||
         ClassNameEndsWith(node, "VideoView");
}

bool ClassNameContains(const ViewNode& node, const char* needle) {
  return node.class_name.find(needle) != std::string::npos;
}

bool IsCollectionView(const ViewNode& node) {
  return ClassNameEndsWith(node, "RecyclerView") ||
         ClassNameEndsWith(node, "ListView") ||
         ClassNameEndsWith(node, "GridView") ||
         ClassNameEndsWith(node, "ExpandableListView") ||
         ClassNameEndsWith(node, "ViewPager") ||
         ClassNameEndsWith(node, "ViewPager2") ||
         ClassNameEndsWith(node, "Spinner") ||
         ClassNameEndsWith(node, "StackView");
}

bool IsScrollableView(const ViewNode& node) {
  if (IntProp(node, kPropScrollAxisHint, 0) != 0) return true;
  return ClassNameContains(node, "ScrollView") ||
         ClassNameEndsWith(node, "ListView") ||
         ClassNameEndsWith(node, "GridView") ||
         ClassNameEndsWith(node, "ExpandableListView") ||
         ClassNameEndsWith(node, "RecyclerView") ||
         ClassNameEndsWith(node, "ViewPager") ||
         ClassNameEndsWith(node, "ViewPager2");
}

bool IsSearchViewWidget(const ViewNode& node) {
  return IntProp(node, kPropIsSearchView, 0) != 0;
}

bool IsSeekBarWidget(const ViewNode& node) {
  return IntProp(node, kPropIsSeekBar, 0) != 0 ||
         ClassNameEndsWith(node, "SeekBar");
}

bool IsRatingBarWidget(const ViewNode& node) {
  return IntProp(node, kPropIsRatingBar, 0) != 0 ||
         ClassNameEndsWith(node, "RatingBar");
}

bool IsProgressBarWidget(const ViewNode& node) {
  if (IsSeekBarWidget(node) || IsRatingBarWidget(node)) return false;
  return IntProp(node, kPropIsProgressBar, 0) != 0 ||
         ClassNameEndsWith(node, "ProgressBar");
}

bool IsButtonView(const ViewNode& node) {
  // Custom ViewGroups often end with "Button" (e.g. PassProButton extends
  // LinearLayout); they are containers even if clickable, not leaf Buttons.
  if (IntProp(node, kPropIsViewGroup, 0) != 0) return false;
  return ClassNameEndsWith(node, "Button");
}

render::SceneSemanticRole SemanticRoleForView(const ViewNode& node) {
  using Role = render::SceneSemanticRole;
  if (IsEditableView(node) || IsSearchViewWidget(node)) {
    return Role::kTextEditable;
  }
  if (IsPluginView(node)) return Role::kWebContent;
  if (ClassNameEndsWith(node, "VideoView")) return Role::kMedia;
  if (ClassNameEndsWith(node, "SurfaceView") ||
      ClassNameEndsWith(node, "TextureView")) {
    return Role::kSurface;
  }
  // TextureView/SurfaceView 的应用自定义子类（如 PAGView）类名不以框架类结尾，
  // 但快照已经导出了真实 Surface/SurfaceTexture 稳定 id，同样走 surface 通道。
  if (IntProp(node, kPropGuestSurfaceObjectId, 0) != 0) {
    return Role::kSurface;
  }
  if (ClassNameEndsWith(node, "Toolbar")) return Role::kToolbar;
  if (ClassNameEndsWith(node, "RadioButton")) return Role::kChoice;
  if (ClassNameEndsWith(node, "CheckBox") ||
      ClassNameEndsWith(node, "Switch") ||
      ClassNameEndsWith(node, "SwitchCompat") ||
      ClassNameEndsWith(node, "ToggleButton") ||
      ClassNameEndsWith(node, "CheckedTextView")) {
    return Role::kToggle;
  }
  if (IsSeekBarWidget(node) ||
      IsProgressBarWidget(node) ||
      IsRatingBarWidget(node) ||
      ClassNameEndsWith(node, "NumberPicker") ||
      ClassNameEndsWith(node, "DatePicker") ||
      ClassNameEndsWith(node, "CalendarView") ||
      ClassNameEndsWith(node, "TimePicker")) {
    return Role::kRange;
  }
  if (IsButtonView(node)) return Role::kActionClick;
  if (IsScrollableView(node)) return Role::kScrollable;
  if (IsCollectionView(node)) return Role::kCollection;
  if (IntProp(node, kPropIsImageView, 0) != 0 ||
      ClassNameEndsWith(node, "ImageView")) {
    return Role::kImage;
  }
  if (ClassNameEndsWith(node, "TextView")) return Role::kTextDisplay;
  if (IntProp(node, kPropImageResource, 0) != 0) return Role::kImage;
  if (FindProp(node, kPropIsViewGroup) != nullptr &&
      IntProp(node, kPropIsViewGroup, 0) != 0) {
    return Role::kContainer;
  }
  if (FindProp(node, kPropImagePixels) != nullptr ||
      FindProp(node, kPropImageBytes) != nullptr ||
      FindProp(node, kPropSurfacePixels) != nullptr) {
    return Role::kImage;
  }
  if (FindProp(node, kPropText) != nullptr) return Role::kTextDisplay;
  if (FindProp(node, kPropHasClickListener) != nullptr ||
      FindProp(node, kPropHasLongClickListener) != nullptr) {
    return Role::kActionClick;
  }
  return Role::kContainer;
}

render::SceneRenderPath RenderPathFor(render::SceneSemanticRole role,
                                      const ViewNode& node) {
  using Role = render::SceneSemanticRole;
  using Path = render::SceneRenderPath;
  switch (role) {
    case Role::kTextEditable:
    case Role::kToggle:
    case Role::kChoice:
    case Role::kRange:
      return Path::kHostView;
    case Role::kActionClick:
      return IsButtonView(node) ? Path::kHostView : Path::kCanvas;
    case Role::kSurface:
    case Role::kMedia:
    case Role::kWebContent:
      return Path::kPlugin;
    default:
      return Path::kCanvas;
  }
}

render::ScenePlatformWidget PlatformWidgetForView(const ViewNode& node) {
  using Widget = render::ScenePlatformWidget;
  if (IsSearchViewWidget(node)) return Widget::kSearchView;
  if (ClassNameEndsWith(node, "AutoCompleteTextView")) {
    return Widget::kAutoCompleteTextView;
  }
  if (ClassNameEndsWith(node, "EditText")) return Widget::kEditText;
  if (ClassNameEndsWith(node, "ImageButton")) return Widget::kImageButton;
  if (ClassNameEndsWith(node, "CheckBox")) return Widget::kCheckBox;
  if (ClassNameEndsWith(node, "RadioButton")) return Widget::kRadioButton;
  if (ClassNameEndsWith(node, "Switch")) return Widget::kSwitch;
  if (ClassNameEndsWith(node, "SwitchCompat")) return Widget::kSwitch;
  if (ClassNameEndsWith(node, "ToggleButton")) return Widget::kToggleButton;
  if (ClassNameEndsWith(node, "CheckedTextView")) return Widget::kCheckedTextView;
  if (IsSeekBarWidget(node)) return Widget::kSeekBar;
  if (IsRatingBarWidget(node)) return Widget::kRatingBar;
  if (IsProgressBarWidget(node)) return Widget::kProgressBar;
  if (ClassNameEndsWith(node, "DatePicker")) return Widget::kDatePicker;
  if (ClassNameEndsWith(node, "CalendarView")) return Widget::kCalendarView;
  if (ClassNameEndsWith(node, "TimePicker")) return Widget::kTimePicker;
  if (ClassNameEndsWith(node, "NumberPicker")) return Widget::kNumberPicker;
  if (ClassNameEndsWith(node, "Toolbar")) return Widget::kToolbar;
  if (ClassNameEndsWith(node, "ImageView")) return Widget::kImageView;
  if (ClassNameEndsWith(node, "WebView")) return Widget::kWebView;
  if (ClassNameEndsWith(node, "VideoView")) return Widget::kVideoView;
  if (ClassNameEndsWith(node, "TextureView")) return Widget::kTextureView;
  if (ClassNameEndsWith(node, "SurfaceView")) return Widget::kSurfaceView;
  if (IsButtonView(node)) return Widget::kButton;
  if (ClassNameEndsWith(node, "TextView")) return Widget::kTextView;
  return Widget::kNone;
}

void AddU32Property(render::SceneNode* node, render::ScenePropertyKey key,
                    uint32_t value) {
  render::SceneProperty property;
  property.key = static_cast<uint16_t>(key);
  property.type = render::ScenePropertyType::kU32;
  property.payload.resize(4);
  property.payload[0] = static_cast<uint8_t>(value);
  property.payload[1] = static_cast<uint8_t>(value >> 8);
  property.payload[2] = static_cast<uint8_t>(value >> 16);
  property.payload[3] = static_cast<uint8_t>(value >> 24);
  node->properties.push_back(std::move(property));
}

void AddResourceRefProperty(render::SceneNode* node,
                            render::ScenePropertyKey key,
                            uint32_t resource_id) {
  render::SceneProperty property;
  property.key = static_cast<uint16_t>(key);
  property.type = render::ScenePropertyType::kResourceRef;
  property.payload.resize(4);
  property.payload[0] = static_cast<uint8_t>(resource_id);
  property.payload[1] = static_cast<uint8_t>(resource_id >> 8);
  property.payload[2] = static_cast<uint8_t>(resource_id >> 16);
  property.payload[3] = static_cast<uint8_t>(resource_id >> 24);
  node->properties.push_back(std::move(property));
}

void AddStringProperty(render::SceneNode* node, render::ScenePropertyKey key,
                       const std::string& value) {
  if (value.empty()) return;
  render::SceneProperty property;
  property.key = static_cast<uint16_t>(key);
  property.type = render::ScenePropertyType::kStringUtf8;
  property.payload.assign(value.begin(), value.end());
  node->properties.push_back(std::move(property));
}

void AddPlatformWidgetProperty(render::SceneNode* node,
                               render::ScenePlatformWidget widget) {
  if (widget == render::ScenePlatformWidget::kNone) return;
  AddU32Property(node, render::ScenePropertyKey::kPlatformWidget,
                 static_cast<uint32_t>(widget));
}

render::SceneAccessibilityRole AccessibilityRoleForView(const ViewNode& node) {
  using render::SceneAccessibilityRole;
  if (IsEditableView(node)) return SceneAccessibilityRole::kEditText;
  if (IsSeekBarWidget(node)) return SceneAccessibilityRole::kSeekBar;
  if (IsRatingBarWidget(node)) return SceneAccessibilityRole::kRatingBar;
  if (ClassNameEndsWith(node, "CheckBox")) return SceneAccessibilityRole::kCheckBox;
  if (ClassNameEndsWith(node, "RadioButton")) return SceneAccessibilityRole::kRadioButton;
  if (ClassNameEndsWith(node, "Switch") || ClassNameEndsWith(node, "SwitchCompat")) {
    return SceneAccessibilityRole::kSwitch;
  }
  if (IsButtonView(node)) return SceneAccessibilityRole::kButton;
  if (ClassNameEndsWith(node, "ImageView")) return SceneAccessibilityRole::kImage;
  if (IsProgressBarWidget(node)) {
    return SceneAccessibilityRole::kProgressBar;
  }
  if (ClassNameEndsWith(node, "RecyclerView") ||
      ClassNameEndsWith(node, "ListView") ||
      ClassNameEndsWith(node, "ViewPager") ||
      ClassNameEndsWith(node, "ViewPager2") ||
      ClassNameEndsWith(node, "Spinner") ||
      ClassNameEndsWith(node, "StackView")) {
    return SceneAccessibilityRole::kList;
  }
  if (ClassNameEndsWith(node, "GridView")) return SceneAccessibilityRole::kGrid;
  if (ClassNameEndsWith(node, "Toolbar")) return SceneAccessibilityRole::kToolbar;
  if (ClassNameEndsWith(node, "TabLayout") || ClassNameEndsWith(node, "TabWidget")) {
    return SceneAccessibilityRole::kTab;
  }
  return SceneAccessibilityRole::kNone;
}

int32_t CollectionItemCount(const ViewNode& view) {
  const PropValue* items = FindProp(view, kPropAdapterItems);
  if (items == nullptr || items->s.empty()) return 0;
  return 1 + static_cast<int32_t>(
                 std::count(items->s.begin(), items->s.end(), '\n'));
}

bool NodeEqual(const render::SceneNode& a, const render::SceneNode& b) {
  return a.process_id == b.process_id && a.window_id == b.window_id &&
         a.object_id == b.object_id && a.node_generation == b.node_generation &&
         a.layer_id == b.layer_id && a.parent_id == b.parent_id &&
         a.child_index == b.child_index && a.guest_view_id == b.guest_view_id &&
         a.guest_surface_id == b.guest_surface_id &&
         a.surface_external_active == b.surface_external_active &&
         a.host_view_id == b.host_view_id &&
         a.kind == b.kind && a.content_kind == b.content_kind &&
         std::equal(std::begin(a.bounds), std::end(a.bounds), std::begin(b.bounds)) &&
         std::equal(std::begin(a.matrix), std::end(a.matrix), std::begin(b.matrix)) &&
         std::equal(std::begin(a.clip), std::end(a.clip), std::begin(b.clip)) &&
         std::equal(std::begin(a.overscroll), std::end(a.overscroll),
                    std::begin(b.overscroll)) &&
         a.alpha == b.alpha && a.elevation == b.elevation &&
         a.z_order == b.z_order && a.background_color == b.background_color &&
         a.flags == b.flags && a.draw_resource_id == b.draw_resource_id &&
         a.image_resource_id == b.image_resource_id &&
         a.background_resource_id == b.background_resource_id &&
         a.guest_image_resource == b.guest_image_resource &&
         a.guest_background_resource == b.guest_background_resource &&
         a.guest_button_resource == b.guest_button_resource &&
         std::equal(std::begin(a.compound_drawable_side),
                    std::end(a.compound_drawable_side),
                    std::begin(b.compound_drawable_side)) &&
         a.compound_drawable_padding == b.compound_drawable_padding &&
         a.compound_drawable_tint == b.compound_drawable_tint &&
         a.image_scale_type == b.image_scale_type && a.input_type == b.input_type &&
         a.background_tint == b.background_tint &&
         a.text_gravity == b.text_gravity &&
         a.text_max_lines == b.text_max_lines &&
         a.text_ellipsize == b.text_ellipsize &&
         a.text_style == b.text_style &&
         a.letter_spacing == b.letter_spacing &&
         a.line_spacing_extra == b.line_spacing_extra &&
         a.line_spacing_multiplier == b.line_spacing_multiplier &&
         a.include_font_padding == b.include_font_padding &&
         a.has_nav_icon == b.has_nav_icon && a.has_menu == b.has_menu &&
         a.icon_tint == b.icon_tint && a.image_tint == b.image_tint &&
         a.padding[0] == b.padding[0] && a.padding[1] == b.padding[1] &&
         a.padding[2] == b.padding[2] && a.padding[3] == b.padding[3] &&
         a.text_span_resource_id == b.text_span_resource_id && a.text == b.text &&
         a.text_size == b.text_size && a.text_color == b.text_color &&
         a.content_description == b.content_description &&
         a.accessibility_role == b.accessibility_role &&
         a.accessibility_importance == b.accessibility_importance &&
         a.accessibility_live_region == b.accessibility_live_region &&
         a.accessibility_range_type == b.accessibility_range_type &&
         a.accessibility_range_min == b.accessibility_range_min &&
         a.accessibility_range_max == b.accessibility_range_max &&
         a.accessibility_range_current == b.accessibility_range_current &&
         a.accessibility_collection_kind == b.accessibility_collection_kind &&
         a.accessibility_collection_selection_mode ==
             b.accessibility_collection_selection_mode &&
         a.accessibility_collection_flags == b.accessibility_collection_flags &&
         a.accessibility_collection_rows == b.accessibility_collection_rows &&
         a.accessibility_collection_columns == b.accessibility_collection_columns &&
         a.accessibility_collection_row == b.accessibility_collection_row &&
         a.accessibility_collection_column == b.accessibility_collection_column &&
         a.accessibility_collection_row_span ==
             b.accessibility_collection_row_span &&
         a.accessibility_collection_column_span ==
             b.accessibility_collection_column_span &&
         a.checked == b.checked && a.num_stars == b.num_stars &&
         a.progress == b.progress && a.progress_max == b.progress_max &&
         a.rating == b.rating && a.accent_color == b.accent_color &&
         a.subtitle == b.subtitle &&
         a.render_path == b.render_path &&
         a.semantic_role == b.semantic_role &&
         a.visual_traits == b.visual_traits &&
         a.scroll_axis == b.scroll_axis &&
         a.scroll_state == b.scroll_state &&
         a.viewport_owner == b.viewport_owner &&
         std::equal(std::begin(a.scroll_viewport), std::end(a.scroll_viewport),
                    std::begin(b.scroll_viewport)) &&
         std::equal(std::begin(a.scroll_content), std::end(a.scroll_content),
                    std::begin(b.scroll_content)) &&
         std::equal(std::begin(a.scroll_offset), std::end(a.scroll_offset),
                    std::begin(b.scroll_offset)) &&
         std::equal(std::begin(a.scroll_range), std::end(a.scroll_range),
                    std::begin(b.scroll_range)) &&
         a.drawer_side == b.drawer_side && a.drawer_open == b.drawer_open &&
         a.drawer_progress == b.drawer_progress &&
         a.drawer_scrim_color == b.drawer_scrim_color &&
         a.drawer_scrim_alpha == b.drawer_scrim_alpha &&
         a.properties.size() == b.properties.size() &&
         std::equal(a.properties.begin(), a.properties.end(),
                    b.properties.begin(),
                    [](const render::SceneProperty& left,
                       const render::SceneProperty& right) {
                      return left.key == right.key &&
                             left.type == right.type &&
                             left.payload == right.payload;
                    });
}

bool ResourceEqual(const render::SceneResource& a,
                   const render::SceneResource& b) {
  if (a.process_id != b.process_id || a.resource_id != b.resource_id ||
      a.generation != b.generation || a.content_hash != b.content_hash ||
      a.kind != b.kind || a.dimensions[0] != b.dimensions[0] ||
      a.dimensions[1] != b.dimensions[1] || a.density != b.density ||
      a.color_space != b.color_space) {
    return false;
  }
  if (a.bytes == b.bytes) return true;
  if (!a.bytes || !b.bytes) return false;
  if (a.bytes->size() != b.bytes->size()) return false;
  return *a.bytes == *b.bytes;
}

uint64_t HashResourceBytes(const std::vector<uint8_t>& bytes) {
  // 8 字节字处理的内容哈希：只有内部等价/去重判别用途，不要求逐字节
  // FNV（逐字节版本对每帧数百 KB 图片资源是显著热点）。
  const uint8_t* p = bytes.data();
  const size_t n = bytes.size();
  uint64_t h = 0x9e3779b97f4a7c15ull ^ (static_cast<uint64_t>(n) * 0xff51afd7ed558ccdull);
  size_t i = 0;
  while (i + 8 <= n) {
    uint64_t w = 0;
    std::memcpy(&w, p + i, 8);
    h ^= w;
    h *= 0xff51afd7ed558ccdull;
    h = (h << 31) | (h >> 33);
    i += 8;
  }
  if (i < n) {
    uint64_t tail = 0;
    std::memcpy(&tail, p + i, n - i);
    h ^= tail;
    h *= 0xc4ceb9fe1a85ec53ull;
  }
  h ^= h >> 33;
  h *= 0xff51afd7ed558ccdull;
  h ^= h >> 29;
  return h;
}

uint32_t ReadLe32(const std::vector<uint8_t>& bytes, size_t offset) {
  if (offset + 4 > bytes.size()) return 0;
  return static_cast<uint32_t>(bytes[offset]) |
         (static_cast<uint32_t>(bytes[offset + 1]) << 8) |
         (static_cast<uint32_t>(bytes[offset + 2]) << 16) |
         (static_cast<uint32_t>(bytes[offset + 3]) << 24);
}

struct ContentHashCacheEntry {
  std::weak_ptr<const std::vector<uint8_t>> owner;
  uint64_t hash = 0;
};
std::mutex g_content_hash_cache_mu;
std::unordered_map<const void*, ContentHashCacheEntry> g_content_hash_cache;

uint64_t CachedContentHash(const std::shared_ptr<const std::vector<uint8_t>>& bytes) {
  if (!bytes) return 0;
  const void* key = bytes.get();
  {
    std::lock_guard<std::mutex> lock(g_content_hash_cache_mu);
    auto found = g_content_hash_cache.find(key);
    if (found != g_content_hash_cache.end()) {
      auto owner = found->second.owner.lock();
      if (owner && owner.get() == key) return found->second.hash;
    }
  }
  uint64_t hash = 0;
  if (bytes->size() >= (1u << 20)) {
    // 大图像资源（整屏 Surface/像素）每帧都换新 payload：用同一 shared_ptr
    // 生命期内稳定的唯一身份值代替全量扫描哈希（10MB 哈希在多线程抢占下
    // 单次 5~17ms），避免主线程阻塞；逐字节去重由前级像素缓存完成。
    static std::atomic<uint64_t> large_seq{0};
    hash = (large_seq.fetch_add(1, std::memory_order_relaxed) + 1) |
           0x8000000000000000ull;
  } else {
    hash = HashResourceBytes(*bytes);
  }
  {
    std::lock_guard<std::mutex> lock(g_content_hash_cache_mu);
    if (g_content_hash_cache.size() > 1024) {
      for (auto it = g_content_hash_cache.begin(); it != g_content_hash_cache.end();) {
        if (it->second.owner.expired()) it = g_content_hash_cache.erase(it);
        else ++it;
      }
    }
    g_content_hash_cache[key] = ContentHashCacheEntry{bytes, hash};
  }
  return hash;
}

void FinalizeResource(render::SceneResource* resource, uint32_t process_id) {
  resource->process_id = process_id;
  if (!resource->bytes) return;
  if (resource->content_hash == 0) {
    resource->content_hash = CachedContentHash(resource->bytes);
  }
  if (resource->kind == render::SceneResourceKind::kImagePixels &&
      resource->bytes->size() >= 8) {
    resource->dimensions[0] =
        static_cast<int32_t>(ReadLe32(*resource->bytes, 0));
    resource->dimensions[1] =
        static_cast<int32_t>(ReadLe32(*resource->bytes, 4));
  }
}

uint64_t ImageResourceKey(uint64_t content_hash, size_t size) {
  uint64_t h = content_hash ^ (static_cast<uint64_t>(size) * 0x9e3779b97f4a7c15ull);
  return h != 0 ? h : 1;
}

int32_t ReadLeI32(const std::vector<uint8_t>& bytes, size_t offset) {
  uint32_t raw = ReadLe32(bytes, offset);
  int32_t value = 0;
  std::memcpy(&value, &raw, sizeof(value));
  return value;
}

// Draw 命令流里的位图已经由 ui_bridge 层替换为 kDrawImageResource + 稳定
// token（AOSP DisplayList 位图引用语义）。这里缓存「源码流 -> token 模板」，
// 只有源流变化才重新扫描；BuildSceneFrame 每帧只把 token 重映射为本帧的
// resource_id，不复制像素、不重新哈希大位图。
struct DrawStreamTemplateEntry {
  std::weak_ptr<const std::vector<uint8_t>> source;
  // compact 仅在 source 存活期间复用；插入时清理 source 已释放的旧条目，
  // 避免动画每帧新模板永久占住已解析流。
  std::shared_ptr<const std::vector<uint8_t>> compact;
};
std::mutex g_draw_template_mu;
std::unordered_map<const void*, DrawStreamTemplateEntry> g_draw_template_cache;

std::shared_ptr<const std::vector<uint8_t>> DrawStreamTemplateFor(
    const std::shared_ptr<const std::vector<uint8_t>>& src) {
  using render::DrawOp;
  if (!src || src->empty()) return nullptr;
  const void* key = src.get();
  {
    std::lock_guard<std::mutex> lock(g_draw_template_mu);
    auto it = g_draw_template_cache.find(key);
    if (it != g_draw_template_cache.end()) {
      auto owner = it->second.source.lock();
      if (owner && owner.get() == key && it->second.compact) {
        return it->second.compact;
      }
    }
  }
  const std::vector<uint8_t>& bytes = *src;
  auto dst = std::make_shared<std::vector<uint8_t>>();
  dst->reserve(std::min<size_t>(bytes.size(), 4096));
  std::vector<uint32_t> raw_tokens;
  size_t off = 0;
  bool ok = true;
  while (off < bytes.size()) {
    if (bytes.size() - off < 60) { ok = false; break; }
    const uint8_t op = bytes[off];
    size_t payload_len = 0;
    if (op == static_cast<uint8_t>(DrawOp::kDrawText)) {
      if (bytes.size() - off < 58) { ok = false; break; }
      const uint16_t text_bytes = static_cast<uint16_t>(
          bytes[off + 56] | (static_cast<uint16_t>(bytes[off + 57]) << 8));
      payload_len = 2 + static_cast<size_t>(text_bytes);
    } else {
      const uint32_t count = ReadLe32(bytes, off + 56);
      if (static_cast<uint64_t>(count) * 4ull >
          static_cast<uint64_t>(bytes.size() - off - 60)) {
        ok = false;
        break;
      }
      payload_len = 4 + static_cast<size_t>(count) * 4;
    }
    if (off + 56 + payload_len > bytes.size()) { ok = false; break; }
    bool handled = false;
    if (op == static_cast<uint8_t>(DrawOp::kDrawBitmap)) {
      const int32_t sw = ReadLeI32(bytes, off + 20);
      const int32_t sh = ReadLeI32(bytes, off + 24);
      const uint32_t count = ReadLe32(bytes, off + 56);
      if (sw > 0 && sh > 0 && count > 0 && count <= 16777216u &&
          static_cast<uint64_t>(count) ==
              static_cast<uint64_t>(sw) * static_cast<uint64_t>(sh)) {
        const uint32_t token = RegisterDrawImageRaw(
            reinterpret_cast<const uint32_t*>(bytes.data() + off + 60), sw, sh);
        if (token != 0) {
          raw_tokens.push_back(token);
          const size_t base = dst->size();
          dst->insert(dst->end(), bytes.begin() + static_cast<ptrdiff_t>(off),
                      bytes.begin() + static_cast<ptrdiff_t>(off + 56));
          (*dst)[base] = static_cast<uint8_t>(DrawOp::kDrawImageResource);
          (*dst)[base + 44] = static_cast<uint8_t>(token);
          (*dst)[base + 45] = static_cast<uint8_t>(token >> 8);
          (*dst)[base + 46] = static_cast<uint8_t>(token >> 16);
          (*dst)[base + 47] = static_cast<uint8_t>(token >> 24);
          PutU32(dst.get(), 0);
          handled = true;
        }
      }
    } else if (op == static_cast<uint8_t>(DrawOp::kDrawImageResource) ||
               op == static_cast<uint8_t>(DrawOp::kDrawPathShader)) {
      const uint32_t token = ReadLe32(bytes, off + 44);
      if (token != 0) raw_tokens.push_back(token);
    }
    if (!handled) {
      dst->insert(dst->end(), bytes.begin() + static_cast<ptrdiff_t>(off),
                  bytes.begin() +
                      static_cast<ptrdiff_t>(off + 56 + payload_len));
    }
    off += 56 + payload_len;
  }
  if (!ok) {
    auto fallback = std::make_shared<std::vector<uint8_t>>(bytes);
    std::lock_guard<std::mutex> lock(g_draw_template_mu);
    return fallback;
  }
  std::shared_ptr<const std::vector<uint8_t>> compact = dst;
  for (uint32_t token : raw_tokens) BindDrawImageTokenOwner(token, compact);
  {
    std::lock_guard<std::mutex> lock(g_draw_template_mu);
    if (g_draw_template_cache.size() >= 64) {
      for (auto it = g_draw_template_cache.begin(); it != g_draw_template_cache.end();) {
        if (it->second.source.expired()) it = g_draw_template_cache.erase(it);
        else ++it;
      }
    }
    g_draw_template_cache[key] = DrawStreamTemplateEntry{src, compact};
  }
  return compact;
}

// 跨帧稳定的场景资源分配器：
// 资源身份只取决于内容（kind/generation/像素尺寸/内容哈希），与节点遍历顺序
// 无关。未变化的资源沿用上一帧的 resource_id 并共享字节，ScenePatch 才能
// 跳过它们，避免滚动时视图顺序变化导致整帧大位图反复重发与宿主 GC 抖动。
struct SceneResourceAllocator {
  const render::SceneFrame* previous = nullptr;
  render::SceneFrame* frame = nullptr;
  uint32_t process_id = 0;
  uint32_t next_resource_id = 1;
  std::unordered_map<uint64_t, uint32_t> prev_by_key;
  std::unordered_map<uint32_t, const render::SceneResource*> prev_by_id;
  std::unordered_map<const void*, const render::SceneResource*> prev_by_bytes;
  std::unordered_set<uint32_t> used_rids;
  std::unordered_map<uint64_t, uint32_t> content_to_rid;
  long long debug_alloc_us = 0, debug_finalize_us = 0, debug_alloc_bytes = 0;
  int debug_alloc_calls = 0, debug_hash_calls = 0;
  int debug_kind_calls[16] = {};

  void Init(render::SceneFrame* target, const render::SceneFrame* prev) {
    frame = target;
    process_id = target->process_id;
    previous = prev;
    if (prev == nullptr) return;
    prev_by_id.reserve(prev->resources.size());
    prev_by_key.reserve(prev->resources.size());
    prev_by_bytes.reserve(prev->resources.size());
    for (const render::SceneResource& resource : prev->resources) {
      if (!resource.bytes) continue;
      prev_by_id.emplace(resource.resource_id, &resource);
      prev_by_key.emplace(Key(resource), resource.resource_id);
      prev_by_bytes.emplace(resource.bytes.get(), &resource);
    }
  }

  static uint64_t Key(const render::SceneResource& r) {
    uint64_t h = r.content_hash;
    h ^= static_cast<uint64_t>(r.kind) * 0x9e3779b97f4a7c15ull;
    h = (h << 13) | (h >> 51);
    h ^= static_cast<uint64_t>(r.generation) * 0xc4ceb9fe1a85ec53ull;
    h ^= (static_cast<uint64_t>(static_cast<uint32_t>(r.dimensions[0])) << 32) |
         static_cast<uint32_t>(r.dimensions[1]);
    h ^= static_cast<uint64_t>(r.color_space) * 0xbf58476d1ce4e5b9ull;
    uint32_t density_bits = 0;
    std::memcpy(&density_bits, &r.density, sizeof(density_bits));
    h ^= static_cast<uint64_t>(density_bits) * 0x94d049bb133111ebull;
    h ^= r.bytes ? static_cast<uint64_t>(r.bytes->size()) * 0xff51afd7ed558ccdull : 0;
    return h;
  }

  static bool SameContent(const render::SceneResource& a,
                          const render::SceneResource& b) {
    if (a.process_id != b.process_id || a.generation != b.generation ||
        a.content_hash != b.content_hash || a.kind != b.kind ||
        a.dimensions[0] != b.dimensions[0] || a.dimensions[1] != b.dimensions[1] ||
        a.density != b.density || a.color_space != b.color_space) {
      return false;
    }
    if (a.bytes == b.bytes) return true;
    if (!a.bytes || !b.bytes) return false;
    if (a.bytes->size() != b.bytes->size()) return false;
    return *a.bytes == *b.bytes;
  }

  uint32_t Allocate(render::SceneResource resource) {
    if (!resource.bytes) return 0;
    const auto alloc_t0 = std::chrono::steady_clock::now();
    // 指针同一即内容同一：快照缓存复用的 payload 不重新全量哈希/逐字节比较。
    // 整屏像素资源每帧可达 30MB+，此前 FinalizeResource 全量哈希 + SameContent
    // 全量 memcmp 占满主线程 17~25ms。
    if (previous != nullptr) {
      auto pit = prev_by_bytes.find(resource.bytes.get());
      if (pit != prev_by_bytes.end() && pit->second != nullptr) {
        const render::SceneResource& prior = *pit->second;
        if (prior.kind == resource.kind &&
            prior.generation == resource.generation &&
            prior.dimensions[0] == resource.dimensions[0] &&
            prior.dimensions[1] == resource.dimensions[1] &&
            prior.density == resource.density &&
            prior.color_space == resource.color_space &&
            used_rids.find(prior.resource_id) == used_rids.end()) {
          const uint32_t rid = prior.resource_id;
          resource.resource_id = rid;
          resource.process_id = prior.process_id;
          resource.content_hash = prior.content_hash;
          resource.bytes = prior.bytes;
          frame->resources.push_back(std::move(resource));
          used_rids.insert(rid);
          content_to_rid.emplace(Key(frame->resources.back()), rid);
          debug_alloc_us += std::chrono::duration_cast<std::chrono::microseconds>(
                                std::chrono::steady_clock::now() - alloc_t0)
                                .count();
          return rid;
        }
      }
    }
    if (resource.content_hash == 0) ++debug_hash_calls;
    ++debug_alloc_calls;
    if (static_cast<size_t>(resource.kind) < 16) ++debug_kind_calls[static_cast<size_t>(resource.kind)];
    debug_alloc_bytes += static_cast<long long>(resource.bytes->size());
    FinalizeResource(&resource, process_id);
    const auto alloc_t1 = std::chrono::steady_clock::now();
    debug_finalize_us += std::chrono::duration_cast<std::chrono::microseconds>(
                             alloc_t1 - alloc_t0)
                             .count();
    const uint64_t key = Key(resource);
    auto same = content_to_rid.find(key);
    if (same != content_to_rid.end()) {
      debug_alloc_us += std::chrono::duration_cast<std::chrono::microseconds>(
                            std::chrono::steady_clock::now() - alloc_t0)
                            .count();
      return same->second;
    }
    if (previous != nullptr) {
      auto found = prev_by_key.find(key);
      if (found != prev_by_key.end()) {
        auto old = prev_by_id.find(found->second);
        if (old != prev_by_id.end() && old->second->bytes &&
            SameContent(*old->second, resource) &&
            used_rids.find(old->second->resource_id) == used_rids.end()) {
          const render::SceneResource& prior = *old->second;
          const uint32_t rid = prior.resource_id;
          resource.resource_id = rid;
          resource.process_id = prior.process_id;
          resource.bytes = prior.bytes;
          resource.content_hash = prior.content_hash;
          frame->resources.push_back(std::move(resource));
          used_rids.insert(rid);
          content_to_rid.emplace(key, rid);
          debug_alloc_us += std::chrono::duration_cast<std::chrono::microseconds>(
                                std::chrono::steady_clock::now() - alloc_t0)
                                .count();
          return rid;
        }
      }
    }
    uint32_t rid = next_resource_id;
    while (rid < kSceneMaxResources &&
           (used_rids.find(rid) != used_rids.end() ||
            prev_by_id.find(rid) != prev_by_id.end())) {
      ++rid;
    }
    if (rid >= kSceneMaxResources) return 0;
    next_resource_id = rid + 1;
    resource.resource_id = rid;
    resource.process_id = process_id;
    frame->resources.push_back(std::move(resource));
    used_rids.insert(rid);
    content_to_rid.emplace(key, rid);
    debug_alloc_us += std::chrono::duration_cast<std::chrono::microseconds>(
                          std::chrono::steady_clock::now() - alloc_t0)
                          .count();
    return rid;
  }
};

// 把模板中的稳定 token 映射为本帧 SceneFrame 的 resource_id；shared payload
// 直接挂到 SceneResource 上（零拷贝、哈希已预计算）。
// 解析后的 draw stream 缓存：同一模板在资源映射不变时直接复用上一帧的
// 已解析字节（shared_ptr 身份也保持一致，跨帧资源比对走指针快路径）。
struct ResolvedDrawStreamEntry {
  std::weak_ptr<const std::vector<uint8_t>> tmpl;
  std::vector<uint32_t> tokens;
  std::vector<uint32_t> rids;
  // 不能强持有 resolved：模板失效后它只应随上一帧 SceneResource 一起释放，
  // 否则动画每帧新模板都会把整份已解析流留在缓存里，宿主 native 堆持续膨胀。
  std::weak_ptr<const std::vector<uint8_t>> resolved;
};
std::mutex g_resolved_stream_mu;
std::unordered_map<const void*, ResolvedDrawStreamEntry> g_resolved_stream_cache;

std::shared_ptr<const std::vector<uint8_t>> ResolveDrawStreamTemplate(
    const std::shared_ptr<const std::vector<uint8_t>>& tmpl,
    SceneResourceAllocator* allocator,
    std::unordered_map<uint32_t, uint32_t>* token_to_rid,
    uint32_t node_generation) {
  using render::DrawOp;
  using render::SceneResource;
  using render::SceneResourceKind;
  if (!tmpl || tmpl->empty()) return tmpl;
  const std::vector<uint8_t>& bytes = *tmpl;
  // 快速路径：缓存里保存了该模板解析出的 token 列表，直接按当前资源表重映射，
  // 不必每帧重新扫描整段 draw stream。纯文字/矩形等无图片 token 的流直接复用原字节。
  std::vector<uint32_t> tokens;
  std::shared_ptr<const std::vector<uint8_t>> cached_resolved;
  std::vector<uint32_t> cached_rids;
  {
    std::lock_guard<std::mutex> lock(g_resolved_stream_mu);
    auto found = g_resolved_stream_cache.find(tmpl.get());
    if (found != g_resolved_stream_cache.end()) {
      auto owner = found->second.tmpl.lock();
      if (owner && owner.get() == tmpl.get()) {
        tokens = found->second.tokens;
        cached_rids = found->second.rids;
        cached_resolved = found->second.resolved.lock();
      }
    }
  }
  if (!cached_resolved) {
    size_t off = 0;
    while (off + 60 <= bytes.size()) {
      const uint8_t op = bytes[off];
      if (op == static_cast<uint8_t>(DrawOp::kDrawText)) {
        if (off + 58 > bytes.size()) break;
        const uint16_t text_bytes = static_cast<uint16_t>(
            bytes[off + 56] | (static_cast<uint16_t>(bytes[off + 57]) << 8));
        const size_t payload_len = 2 + static_cast<size_t>(text_bytes);
        if (off + 56 + payload_len > bytes.size()) break;
        off += 56 + payload_len;
        continue;
      }
      const uint32_t count = ReadLe32(bytes, off + 56);
      const uint64_t payload_bytes = static_cast<uint64_t>(count) * 4ull;
      if (payload_bytes > static_cast<uint64_t>(bytes.size() - off - 60)) break;
      const size_t payload_len = 4 + static_cast<size_t>(payload_bytes);
      if (off + 56 + payload_len > bytes.size()) break;
      if (op == static_cast<uint8_t>(DrawOp::kDrawImageResource) ||
          op == static_cast<uint8_t>(DrawOp::kDrawPathShader)) {
        tokens.push_back(ReadLe32(bytes, off + 44));
      }
      off += 56 + payload_len;
    }
  }
  std::vector<uint32_t> rids;
  rids.reserve(tokens.size());
  for (uint32_t token : tokens) {
    uint32_t rid = 0;
    auto mapped = token_to_rid->find(token);
    if (mapped != token_to_rid->end()) {
      rid = mapped->second;
    } else {
      const DrawImagePayload payload = LookupDrawImagePayload(token);
      if (payload.bytes != nullptr && allocator != nullptr) {
        SceneResource resource;
        resource.generation = node_generation;
        resource.kind = SceneResourceKind::kImagePixels;
        resource.bytes = payload.bytes;
        resource.content_hash = payload.hash;
        rid = allocator->Allocate(std::move(resource));
      }
      (*token_to_rid)[token] = rid;
    }
    rids.push_back(rid);
  }
  if (cached_resolved && rids == cached_rids) {
    return cached_resolved;
  }
  if (tokens.empty()) {
    // 无资源 token 的流直接复用模板即可；缓存只会用强引用把模板永久留住。
    return tmpl;
  }
  auto out = std::make_shared<std::vector<uint8_t>>(bytes);
  // 按顺序把每个 token 对应的 rid 写回副本中所有引用位置。
  {
    size_t pos = 0, off2 = 0;
    while (off2 + 60 <= bytes.size()) {
      const uint8_t op = bytes[off2];
      if (op == static_cast<uint8_t>(DrawOp::kDrawText)) {
        if (off2 + 58 > bytes.size()) break;
        const uint16_t text_bytes = static_cast<uint16_t>(
            bytes[off2 + 56] | (static_cast<uint16_t>(bytes[off2 + 57]) << 8));
        const size_t payload_len = 2 + static_cast<size_t>(text_bytes);
        if (off2 + 56 + payload_len > bytes.size()) break;
        off2 += 56 + payload_len;
        continue;
      }
      const uint32_t count = ReadLe32(bytes, off2 + 56);
      const uint64_t payload_bytes = static_cast<uint64_t>(count) * 4ull;
      if (payload_bytes > static_cast<uint64_t>(bytes.size() - off2 - 60)) break;
      const size_t payload_len = 4 + static_cast<size_t>(payload_bytes);
      if (off2 + 56 + payload_len > bytes.size()) break;
      if (op == static_cast<uint8_t>(DrawOp::kDrawImageResource) ||
          op == static_cast<uint8_t>(DrawOp::kDrawPathShader)) {
        if (pos < rids.size() && rids[pos] != 0) {
          const uint32_t rid = rids[pos];
          (*out)[off2 + 44] = static_cast<uint8_t>(rid);
          (*out)[off2 + 45] = static_cast<uint8_t>(rid >> 8);
          (*out)[off2 + 46] = static_cast<uint8_t>(rid >> 16);
          (*out)[off2 + 47] = static_cast<uint8_t>(rid >> 24);
        }
        ++pos;
      }
      off2 += 56 + payload_len;
    }
  }
  std::shared_ptr<const std::vector<uint8_t>> result = out;
  {
    std::lock_guard<std::mutex> lock(g_resolved_stream_mu);
    if (g_resolved_stream_cache.size() >= 256) {
      for (auto it = g_resolved_stream_cache.begin();
           it != g_resolved_stream_cache.end();) {
        if (it->second.tmpl.expired()) it = g_resolved_stream_cache.erase(it);
        else ++it;
      }
    }
    ResolvedDrawStreamEntry entry;
    entry.tmpl = tmpl;
    entry.tokens = std::move(tokens);
    entry.rids = std::move(rids);
    entry.resolved = result;
    g_resolved_stream_cache[tmpl.get()] = std::move(entry);
  }
  return result;
}

render::SceneContentKind ContentKindFor(render::SceneNodeKind kind) {
  using render::SceneContentKind;
  using render::SceneNodeKind;
  switch (kind) {
    case SceneNodeKind::kGroup: return SceneContentKind::kGroup;
    case SceneNodeKind::kDraw: return SceneContentKind::kDraw;
    case SceneNodeKind::kText: return SceneContentKind::kText;
    case SceneNodeKind::kImage: return SceneContentKind::kImage;
    case SceneNodeKind::kSurface: return SceneContentKind::kSurface;
    case SceneNodeKind::kEditable:
    case SceneNodeKind::kPlugin:
    case SceneNodeKind::kHostView:
      return SceneContentKind::kCustomContent;
  }
  return SceneContentKind::kCustomContent;
}

bool LayerEqual(const render::SceneLayer& a, const render::SceneLayer& b) {
  return a.layer_id == b.layer_id && a.window_id == b.window_id &&
         a.root_id == b.root_id &&
         a.kind == b.kind && a.z_order == b.z_order && a.modal == b.modal &&
         a.dim_color == b.dim_color && a.dim_alpha == b.dim_alpha &&
         a.focus_scope == b.focus_scope &&
         a.outside_tap_policy == b.outside_tap_policy &&
         std::equal(std::begin(a.root_card_bounds),
                    std::end(a.root_card_bounds),
                    std::begin(b.root_card_bounds)) &&
         a.visible == b.visible &&
         a.transition_progress == b.transition_progress &&
         a.flags == b.flags;
}

// 逐节点计时（debug.nestvm.scene_profile=1，进程内只读一次）：默认关，关闭时
// 热路径完全不取 steady_clock::now()、不累加、不打聚合日志。
bool SceneBuildTimingEnabled() {
  static const bool enabled = []() {
#if defined(__ANDROID__)
    char value[PROP_VALUE_MAX] = {0};
    if (__system_property_get("debug.nestvm.scene_profile", value) > 0) {
      return value[0] == '1' || value[0] == 'y' || value[0] == 'Y';
    }
#endif
    return false;
  }();
  return enabled;
}

}  // namespace

render::SceneFrame BuildSceneFrame(const ViewSnapshot& snapshot,
                                   int32_t viewport_width,
                                   int32_t viewport_height,
                                   const render::SceneFrame* previous) {
  using render::SceneFrame;
  using render::SceneLayer;
  using render::SceneLayerKind;
  using render::SceneDrawerSide;
  using render::SceneRenderPath;
  using render::SceneScrollAxis;
  using render::SceneScrollState;
  using render::SceneSemanticRole;
  using render::SceneViewportOwner;
  using render::SceneVisualTraitFlags;
  using render::SceneAccessibilityCollectionFlags;
  using render::SceneAccessibilityRole;
  using render::SceneCollectionKind;
  using render::SceneNode;
  using render::SceneNodeFlags;
  using render::SceneNodeKind;
  using render::SceneOutsideTapPolicy;
  using render::SceneRangeType;
  using render::SceneResource;
  using render::SceneResourceKind;

  const bool scene_timing = SceneBuildTimingEnabled();
  const auto build_t0 = scene_timing ? std::chrono::steady_clock::now()
                                     : std::chrono::steady_clock::time_point{};
  SceneFrame frame;
  frame.process_id = snapshot.process_id();
  frame.snapshot_id = snapshot.snapshot_id();
  frame.frame_token = snapshot.frame_token();
  frame.revision = snapshot.revision();
  frame.viewport_width = std::max(0, viewport_width);
  frame.viewport_height = std::max(0, viewport_height);

  const size_t snapshot_node_count = snapshot.nodes().size();
  // 每帧临时容器线程局部复用：clear()/assign() 保留容量，避免逐帧重新分配。
  thread_local std::unordered_map<uint32_t, uint32_t> id_to_index;
  id_to_index.clear();
  id_to_index.reserve(snapshot_node_count * 2 + 8);
  id_to_index.max_load_factor(0.7f);
  for (size_t i = 0; i < snapshot_node_count; ++i) {
    id_to_index.emplace(snapshot.nodes()[i].handle.object_id,
                        static_cast<uint32_t>(i));
  }
  thread_local std::vector<int32_t> child_counts;
  child_counts.assign(snapshot_node_count, 0);
  for (size_t i = 0; i < snapshot_node_count; ++i) {
    const ViewNode& node = snapshot.nodes()[i];
    if (node.parent_id == kNoObject) continue;
    auto parent_at = id_to_index.find(node.parent_id);
    if (parent_at != id_to_index.end()) child_counts[parent_at->second]++;
  }

  frame.layers.reserve(4);
  frame.nodes.reserve(
      std::min<size_t>(snapshot_node_count, static_cast<size_t>(kSceneMaxNodes)));
  if (previous != nullptr) {
    frame.resources.reserve(previous->resources.size() + 16);
  }
  thread_local std::unordered_map<uint32_t, uint32_t> layer_by_root;
  layer_by_root.clear();
  layer_by_root.reserve(8);
  for (size_t i = 0; i < snapshot_node_count; ++i) {
    const ViewNode& node = snapshot.nodes()[i];
    if (node.parent_id != kNoObject) continue;
    if (frame.layers.size() >= kSceneMaxLayers) break;
    SceneLayer layer;
    layer.layer_id = node.handle.object_id == 0 ? 1 : node.handle.object_id;
    layer.root_id = node.handle.object_id;
    layer.z_order = static_cast<int32_t>(frame.layers.size());
    const bool popup = FindProp(node, kPropWindowPopupToken) != nullptr;
    const bool dialog = FindProp(node, kPropWindowDim) != nullptr;
    const int32_t window_id = IntProp(node, kPropWindowId, 0);
    layer.window_id =
        window_id > 0 ? static_cast<uint32_t>(window_id) : layer.layer_id;
    const int32_t window_type = IntProp(node, kPropWindowType, 0);
    if (window_type == 1) {
      layer.kind = SceneLayerKind::kApp;
    } else if (window_type == 2) {
      layer.kind = SceneLayerKind::kDialog;
    } else if (window_type == 3) {
      layer.kind = SceneLayerKind::kPopup;
    } else if (window_type == 4) {
      layer.kind = SceneLayerKind::kSystemOverlay;
    } else {
      layer.kind = popup ? SceneLayerKind::kPopup
                         : dialog ? SceneLayerKind::kDialog
                                  : SceneLayerKind::kApp;
    }
    layer.dim_alpha = FloatProp(node, kPropWindowDim, 0.0f);
    layer.modal = layer.kind == SceneLayerKind::kDialog ||
                  layer.kind == SceneLayerKind::kSystemOverlay;
    layer.dim_color = 0xFF000000u;
    layer.focus_scope = layer.layer_id;
    const bool outside_tap =
        popup || IntProp(node, kPropWindowOutsideTap, 0) != 0;
    layer.outside_tap_policy = outside_tap ? SceneOutsideTapPolicy::kDismiss
                                           : SceneOutsideTapPolicy::kNone;
    layer.visible = true;
    layer.transition_progress = layer.dim_alpha;
    layer.flags = FindProp(node, kPropHasClickListener) != nullptr ? 1u : 0u;
    layer_by_root[node.handle.object_id] = layer.layer_id;
    frame.layers.push_back(layer);
  }
  if (frame.layers.empty() && !snapshot.nodes().empty()) {
    SceneLayer layer;
    layer.layer_id = 1;
    layer.window_id = layer.layer_id;
    layer.root_id = snapshot.nodes().front().handle.object_id;
    layer_by_root[layer.root_id] = layer.layer_id;
    frame.layers.push_back(layer);
  }

  thread_local std::vector<uint32_t> layer_id_by_index;
  layer_id_by_index.assign(snapshot_node_count, 0);
  for (size_t i = 0; i < snapshot_node_count; ++i) {
    const ViewNode& node = snapshot.nodes()[i];
    auto root_layer = layer_by_root.find(node.handle.object_id);
    if (root_layer != layer_by_root.end()) {
      layer_id_by_index[i] = root_layer->second;
      continue;
    }
    if (node.parent_id == kNoObject) continue;
    auto parent_at = id_to_index.find(node.parent_id);
    if (parent_at != id_to_index.end() &&
        parent_at->second < layer_id_by_index.size()) {
      layer_id_by_index[i] = layer_id_by_index[parent_at->second];
    }
  }

  SceneResourceAllocator allocator;
  allocator.Init(&frame, previous);
  long long build_pre_us = 0;
  if (scene_timing) {
    build_pre_us = std::chrono::duration_cast<std::chrono::microseconds>(
                       std::chrono::steady_clock::now() - build_t0)
                       .count();
  }
  long long build_base_us = 0, build_helpers_us = 0, build_res_us = 0;
  long long build_draw_us = 0, build_bg_us = 0, build_img_us = 0;
  thread_local std::vector<uint32_t> frame_index_by_snapshot_index;
  frame_index_by_snapshot_index.assign(snapshot_node_count, UINT32_MAX);
  thread_local std::unordered_map<uint32_t, uint32_t> draw_token_to_rid;
  for (size_t node_index = 0; node_index < snapshot_node_count; ++node_index) {
    const ViewNode& view = snapshot.nodes()[node_index];
    if (frame.nodes.size() >= kSceneMaxNodes) break;
    const auto node_t0 = scene_timing ? std::chrono::steady_clock::now()
                                      : std::chrono::steady_clock::time_point{};
    SceneNode node;
    node.process_id = frame.process_id;
    node.object_id = view.handle.object_id;
    node.class_name = view.class_name;
    // StableViewId normally never recycles IDs; the snapshot walker still
    // bumps the generation if an address-hash/collision path reuses an id for
    // a different view, so (object_id, generation) remains a unique binding key.
    node.node_generation = view.node_generation;
    node.parent_id = view.parent_id;
    node.child_index = view.child_index;
    node.guest_view_id = view.guest_view_id;
    node.guest_surface_id = IntProp(view, kPropGuestSurfaceObjectId, 0);
    node.surface_external_active =
        IntProp(view, kPropGuestSurfaceExternalActive, 0) != 0;
    node.layer_id = layer_id_by_index[node_index];
    node.window_id = 0;
    for (const SceneLayer& layer : frame.layers) {
      if (layer.layer_id == node.layer_id) {
        node.window_id = layer.window_id;
        break;
      }
    }
    ReadBounds(view, node.bounds);
    BuildMatrix(view, node.matrix);
    const PropValue* overscroll = FindProp(view, kPropOverscroll);
    if (overscroll != nullptr) {
      node.overscroll[0] = overscroll->rect[0];
      node.overscroll[1] = overscroll->rect[1];
    }
    node.alpha = FloatProp(view, kPropAlpha, 1.0f);
    node.elevation = FloatProp(view, kPropElevation, 0.0f) +
                     FloatProp(view, kPropTranslationZ, 0.0f);
    node.background_color = ColorProp(view, kPropBackgroundColor);
    node.background_tint = ColorProp(view, kPropBackgroundTint);
    node.text_gravity = IntProp(view, kPropGravity, 0);
    node.icon_tint = static_cast<uint32_t>(IntProp(view, kPropIconTint, 0));
    node.image_tint = ColorProp(view, kPropImageTint);
    const int32_t max_lines = IntProp(view, kPropMaxLines, 0x7fffffff);
    node.text_max_lines = max_lines > 0 && max_lines != 0x7fffffff ? max_lines : 0;
    const PropValue* ellipsize = FindProp(view, kPropEllipsize);
    node.text_ellipsize = ellipsize == nullptr ? -1 : ellipsize->i;
    int32_t text_style = IntProp(view, kPropTextStyle, 0);
    if (const PropValue* family_prop = FindProp(view, kPropFontFamily);
        family_prop != nullptr && !family_prop->s.empty()) {
      const std::string& family = family_prop->s;
      if (family.find("medium") != std::string::npos ||
          family.find("semibold") != std::string::npos ||
          family.find("demibold") != std::string::npos) {
        if ((text_style & 1) == 0) text_style |= 4;
      } else if (family.find("light") != std::string::npos ||
                 family.find("thin") != std::string::npos) {
        text_style |= 8;
      } else if (family.find("black") != std::string::npos ||
                 family.find("heavy") != std::string::npos ||
                 family.find("bold") != std::string::npos) {
        text_style |= 1;
      }
    }
    node.text_style = text_style;
    node.letter_spacing = FloatProp(view, kPropLetterSpacing, 0.0f);
  {
    const PropValue* checked_prop = FindProp(view, kPropChecked);
    node.checked = (checked_prop != nullptr && checked_prop->i != 0) ? 1 : 0;
  }
  node.progress = IntProp(view, kPropProgress, 0);
  node.progress_max = IntProp(view, kPropProgressMax, 0);
  node.rating = FloatProp(view, kPropRating, 0.0f);
  node.num_stars = IntProp(view, kPropNumStars, 0);
  // SCN1 v12 has no dedicated date/time node fields. The generic control-state
  // slot carries picker values for the host RangeAdapter:
  //   DatePicker -> yyyymmdd (month is the 0-based DatePicker month)
  //   TimePicker -> minutes since midnight + 1 (0 means "not provided")
  if (const PropValue* date = FindProp(view, kPropDate);
      date != nullptr && date->type == PropType::kRect) {
    node.progress = date->rect[0] * 10000 + date->rect[1] * 100 + date->rect[2];
  }
  if (const PropValue* time = FindProp(view, kPropTime);
      time != nullptr && time->type == PropType::kPoint) {
    node.progress = time->rect[0] * 60 + time->rect[1] + 1;
  }
  // Toolbar 副标题：直装标题下方还有一行小字（当前 section 名），此前整行缺失。
  if (const PropValue* subtitle = FindProp(view, kPropSubtitle)) {
    node.subtitle = subtitle->s;
  }
  node.accent_color = static_cast<uint32_t>(IntProp(view, kPropAccentColor, 0));
    const PropValue* spacing = FindProp(view, kPropLineSpacing);
    if (spacing != nullptr && spacing->bytes && spacing->bytes->size() >= sizeof(float) * 2) {
      std::memcpy(&node.line_spacing_extra, spacing->bytes->data(), sizeof(float));
      std::memcpy(&node.line_spacing_multiplier,
                  spacing->bytes->data() + sizeof(float), sizeof(float));
    }
    node.include_font_padding =
        IntProp(view, kPropIncludeFontPadding, 1) != 0;
    node.has_nav_icon = IntProp(view, kPropNavIcon, 0) != 0;
    if (const PropValue* menu_prop = FindProp(view, kPropMenuItems)) {
      node.has_menu = !menu_prop->s.empty();
    }
    if (const PropValue* pad_prop = FindProp(view, kPropPadding)) {
      for (int i = 0; i < 4; ++i) node.padding[i] = pad_prop->rect[i];
    }
    node.guest_background_resource = IntProp(view, kPropBackgroundResource, 0);
    node.guest_image_resource = IntProp(view, kPropImageResource, 0);
    node.guest_button_resource = IntProp(view, kPropButtonDrawableResource, 0);
    if (const PropValue* cdp = FindProp(view, kPropCompoundDrawables)) {
      if (cdp->bytes && cdp->bytes->size() >= sizeof(int32_t) * 6) {
        int32_t packed[6];
        std::memcpy(packed, cdp->bytes->data(), sizeof(packed));
        for (int i = 0; i < 4; ++i) node.compound_drawable_side[i] = packed[i];
        node.compound_drawable_padding = packed[4];
        node.compound_drawable_tint = static_cast<uint32_t>(packed[5]);
      }
    }
    node.image_scale_type = IntProp(view, kPropImageScaleType, 0);
    node.input_type = IntProp(view, kPropViewInputType, 0);
    node.flags = IntProp(view, kPropVisibility, 0) == 0 ? SceneNodeFlags::kSceneNodeVisible : 0;
    if (IntProp(view, kPropHasClickListener, 0) != 0) {
      node.flags |= SceneNodeFlags::kSceneNodeClickable;
    }
    if (IntProp(view, kPropFocusable, 0) != 0) {
      node.flags |= SceneNodeFlags::kSceneNodeFocusable;
    }
    if (IntProp(view, kPropEnabled, 1) != 0) {
      node.flags |= SceneNodeFlags::kSceneNodeEnabled;
    }
    if (IntProp(view, kPropSelected, 0) != 0) {
      node.flags |= SceneNodeFlags::kSceneNodeSelected;
    }
    if (IntProp(view, kPropFocused, 0) != 0) {
      node.flags |= SceneNodeFlags::kSceneNodeFocused;
    }
    if (IntProp(view, kPropHasLongClickListener, 0) != 0) {
      node.flags |= SceneNodeFlags::kSceneNodeLongClickable;
    }
    if (IntProp(view, kPropCheckable, 0) != 0) {
      node.flags |= SceneNodeFlags::kSceneNodeCheckable;
    }
    if (IntProp(view, kPropChecked, 0) != 0) {
      node.flags |= SceneNodeFlags::kSceneNodeChecked;
    }
    if (IntProp(view, kPropClipChildren, 0) != 0) {
      node.flags |= SceneNodeFlags::kSceneNodeClipToBounds;
      std::copy(node.bounds, node.bounds + 4, node.clip);
    } else {
      const int32_t full_clip[4] = {0, 0, frame.viewport_width, frame.viewport_height};
      std::copy(full_clip, full_clip + 4, node.clip);
    }

    const PropValue* text = FindProp(view, kPropText);
    const PropValue* image = FindProp(view, kPropImagePixels);
    const PropValue* encoded = FindProp(view, kPropImageBytes);
    const PropValue* surface_pixels = FindProp(view, kPropSurfacePixels);
    const PropValue* draw = FindProp(view, kPropCustomDraw);
    const auto node_t1 = scene_timing ? std::chrono::steady_clock::now()
                                      : std::chrono::steady_clock::time_point{};
    if (scene_timing) {
      build_base_us += std::chrono::duration_cast<std::chrono::microseconds>(
                           node_t1 - node_t0)
                           .count();
    }
    const bool editable = IsEditableView(view);
    const bool plugin = IsPluginView(view);
    const bool surface = IsSurfaceView(view);
    // SCN1 v12: presentation is chosen by semantic role (not by host class
    // names). One node selects exactly one primary render path.
    node.semantic_role = SemanticRoleForView(view);
    node.render_path = RenderPathFor(node.semantic_role, view);
    const bool host_path = node.render_path == SceneRenderPath::kHostView;
    AddPlatformWidgetProperty(&node, PlatformWidgetForView(view));
    const int32_t overlay_token = IntProp(view, kPropWindowOverlayToken, 0);
    const int32_t overlay_token_fallback =
        overlay_token != 0 ? overlay_token
                           : IntProp(view, kPropWindowPopupToken, 0);
    if (overlay_token_fallback != 0) {
      // 弹层窗口根（PopupWindow/Dialog）带宿主 overlay token；Scene 层把它固化为
      // typed property，宿主 InputRouter 外点关闭时可直接回灌。
      AddU32Property(&node, render::ScenePropertyKey::kOverlayToken,
                     static_cast<uint32_t>(overlay_token_fallback));
    }
    node.host_view_id =
        static_cast<uint32_t>(IntProp(view, kPropHostViewHandle, 0));
    // Stable synthetic host handle for Host View nodes without a real handle.
    // The host adapter binding is keyed by objectId + generation.
    if (host_path && node.host_view_id == 0) {
      node.host_view_id = 0x40000000u | (node.object_id & 0x3FFFFFFFu);
    }
    if (node.render_path == SceneRenderPath::kHostView) {
      node.kind = node.semantic_role == SceneSemanticRole::kTextEditable
                      ? SceneNodeKind::kEditable
                      : SceneNodeKind::kHostView;
    } else if (node.render_path == SceneRenderPath::kPlugin) {
      node.kind = node.semantic_role == SceneSemanticRole::kWebContent
                      ? SceneNodeKind::kPlugin
                      : SceneNodeKind::kSurface;
    } else if (node.semantic_role == SceneSemanticRole::kImage) {
      node.kind = SceneNodeKind::kImage;
    } else {
      node.kind = IsViewGroup(view) ? SceneNodeKind::kGroup
                  : text != nullptr ? SceneNodeKind::kText
                  : image != nullptr || encoded != nullptr || surface_pixels != nullptr ||
                            node.guest_image_resource != 0
                        ? SceneNodeKind::kImage
                        : SceneNodeKind::kDraw;
    }
    if (editable) node.flags |= SceneNodeFlags::kSceneNodeEditable;
    if (const PropValue* hint = FindProp(view, kPropHint);
        hint != nullptr && !hint->s.empty()) {
      AddStringProperty(&node, render::ScenePropertyKey::kHintText, hint->s);
    }
    if (const PropValue* custom_font = FindProp(view, kPropCustomFont);
        custom_font != nullptr && !custom_font->s.empty()) {
      AddStringProperty(&node, render::ScenePropertyKey::kCustomFont, custom_font->s);
    }
    if (int32_t hint_color = IntProp(view, kPropTextColorHint, 0); hint_color != 0) {
      AddU32Property(&node, render::ScenePropertyKey::kHintColor,
                     static_cast<uint32_t>(hint_color));
    }
    if (IntProp(view, kPropPlatformDefaultBackground, 0) != 0) {
      AddU32Property(&node, render::ScenePropertyKey::kPlatformDefaultBackground, 1u);
    }
    if (int32_t date_picker_mode = IntProp(view, kPropDatePickerMode, 0);
        date_picker_mode > 0) {
      AddU32Property(&node, render::ScenePropertyKey::kDatePickerMode,
                     static_cast<uint32_t>(date_picker_mode));
    }
    if (int32_t time_picker_mode = IntProp(view, kPropTimePickerMode, 0);
        time_picker_mode > 0) {
      AddU32Property(&node, render::ScenePropertyKey::kTimePickerMode,
                     static_cast<uint32_t>(time_picker_mode));
    }
    if (IsSearchViewWidget(view)) {
      AddU32Property(&node, render::ScenePropertyKey::kSearchIconifiedByDefault,
                     IntProp(view, kPropSearchIconifiedByDefault, 1) != 0 ? 1u : 0u);
    }
    if (int32_t v = IntProp(view, kPropCalendarFirstDayOfWeek, 0); v > 0) {
      AddU32Property(&node, render::ScenePropertyKey::kCalendarFirstDayOfWeek,
                     static_cast<uint32_t>(v));
    }
    if (IntProp(view, kPropCalendarShowWeekNumber, 0) != 0) {
      AddU32Property(&node, render::ScenePropertyKey::kCalendarShowWeekNumber, 1u);
    }
    if (int32_t v = IntProp(view, kPropCalendarShownWeekCount, 0); v > 0) {
      AddU32Property(&node, render::ScenePropertyKey::kCalendarShownWeekCount,
                     static_cast<uint32_t>(v));
    }
    if (int32_t v = IntProp(view, kPropCalendarSelectedWeekBg, 0); v != 0) {
      AddU32Property(&node, render::ScenePropertyKey::kCalendarSelectedWeekBg,
                     static_cast<uint32_t>(v));
    }
    if (int32_t v = IntProp(view, kPropCalendarFocusedMonthColor, 0); v != 0) {
      AddU32Property(&node, render::ScenePropertyKey::kCalendarFocusedMonthColor,
                     static_cast<uint32_t>(v));
    }
    if (int32_t v = IntProp(view, kPropCalendarUnfocusedMonthColor, 0); v != 0) {
      AddU32Property(&node, render::ScenePropertyKey::kCalendarUnfocusedMonthColor,
                     static_cast<uint32_t>(v));
    }
    if (int32_t v = IntProp(view, kPropCalendarSelectedDateBar, 0); v != 0) {
      AddU32Property(&node, render::ScenePropertyKey::kCalendarSelectedDateBar,
                     static_cast<uint32_t>(v));
    }
    if (int32_t v = IntProp(view, kPropCalendarWeekDayColor, 0); v != 0) {
      AddU32Property(&node, render::ScenePropertyKey::kCalendarWeekDayColor,
                     static_cast<uint32_t>(v));
    }
    if (int32_t thumb_resource = IntProp(view, kPropThumbDrawableResource, 0);
        thumb_resource > 0) {
      AddU32Property(&node, render::ScenePropertyKey::kThumbDrawableResource,
                     static_cast<uint32_t>(thumb_resource));
    }
    if (int32_t track_resource = IntProp(view, kPropTrackDrawableResource, 0);
        track_resource > 0) {
      AddU32Property(&node, render::ScenePropertyKey::kTrackDrawableResource,
                     static_cast<uint32_t>(track_resource));
    }
    if (int32_t wv_settings = IntProp(view, kPropWebViewSettings, -1);
        wv_settings >= 0) {
      AddU32Property(&node, render::ScenePropertyKey::kWebViewSettings,
                     static_cast<uint32_t>(wv_settings));
    }
    if (int32_t wv_zoom = IntProp(view, kPropWebViewTextZoom, 0); wv_zoom > 0) {
      AddU32Property(&node, render::ScenePropertyKey::kWebViewTextZoom,
                     static_cast<uint32_t>(wv_zoom));
    }
    if (const PropValue* wv_ua = FindProp(view, kPropWebViewUserAgent);
        wv_ua != nullptr && !wv_ua->s.empty()) {
      AddStringProperty(&node, render::ScenePropertyKey::kWebViewUserAgent, wv_ua->s);
    }
    if (int32_t wv_script_seq = IntProp(view, kPropWebViewScriptSeq, 0);
        wv_script_seq > 0) {
      AddU32Property(&node, render::ScenePropertyKey::kWebViewScriptSeq,
                     static_cast<uint32_t>(wv_script_seq));
    }
    if (const PropValue* wv_script = FindProp(view, kPropWebViewScript);
        wv_script != nullptr && !wv_script->s.empty()) {
      AddStringProperty(&node, render::ScenePropertyKey::kWebViewScript, wv_script->s);
    }
    if (text != nullptr) {
      node.text = text->s;
      node.text_size = FloatProp(view, kPropTextSize, 0.0f);
      node.text_color = ColorProp(view, kPropTextColor);
    }
    // AOSP TextView.onDraw：正文为空时绘制 hint 文案（hintTextColor 优先，
    // 否则沿用正文色）；仅叶子 TextView，不作用于 ViewGroup。
    if (node.text.empty() && !IsViewGroup(view)) {
      if (const PropValue* hint = FindProp(view, kPropHint);
          hint != nullptr && !hint->s.empty()) {
        node.text = hint->s;
        if (node.text_size <= 0.0f) {
          node.text_size = FloatProp(view, kPropTextSize, 0.0f);
        }
        if (int32_t hint_color = IntProp(view, kPropTextColorHint, 0);
            hint_color != 0) {
          node.text_color = static_cast<uint32_t>(hint_color);
        } else if (node.text_color == 0) {
          node.text_color = ColorProp(view, kPropTextColor);
        }
      }
    }
    if (plugin && node.text.empty()) {
      const PropValue* html = FindProp(view, kPropText);
      if (html != nullptr) node.text = html->s;
    }
    if (surface && node.text.empty()) {
      const PropValue* video = FindProp(view, kPropVideoPath);
      if (video != nullptr) node.text = video->s;
    }
    const PropValue* description = FindProp(view, kPropContentDescription);
    if (description != nullptr) node.content_description = description->s;
    node.accessibility_role = AccessibilityRoleForView(view);
    node.accessibility_importance =
        static_cast<uint8_t>(IntProp(view, kPropAccessibilityImportance, 0));
    node.accessibility_live_region =
        static_cast<uint8_t>(IntProp(view, kPropAccessibilityLiveRegion, 0));
    if (node.accessibility_role == SceneAccessibilityRole::kSeekBar ||
        node.accessibility_role == SceneAccessibilityRole::kProgressBar) {
      node.accessibility_range_type = SceneRangeType::kInt;
      node.accessibility_range_min = 0.0f;
      node.accessibility_range_max =
          static_cast<float>(std::max(1, IntProp(view, kPropProgressMax, 100)));
      node.accessibility_range_current =
          static_cast<float>(IntProp(view, kPropProgress, 0));
    } else if (node.accessibility_role == SceneAccessibilityRole::kRatingBar) {
      node.accessibility_range_type = SceneRangeType::kFloat;
      node.accessibility_range_min = 0.0f;
      node.accessibility_range_max =
          static_cast<float>(std::max(1, IntProp(view, kPropNumStars, 5)));
      node.accessibility_range_current = FloatProp(view, kPropRating, 0.0f);
    }
    if (node.accessibility_role == SceneAccessibilityRole::kList ||
        node.accessibility_role == SceneAccessibilityRole::kGrid) {
      const int32_t item_count = std::max(
          CollectionItemCount(view),
          child_counts[node_index]);
      const int32_t columns = node.accessibility_role == SceneAccessibilityRole::kGrid
                                  ? std::max(1, IntProp(view, kPropGridColumns, 1))
                                  : 1;
      node.accessibility_collection_kind =
          node.accessibility_role == SceneAccessibilityRole::kGrid
              ? SceneCollectionKind::kGrid
              : SceneCollectionKind::kList;
      node.accessibility_collection_rows =
          std::max(0, (item_count + columns - 1) / columns);
      node.accessibility_collection_columns = columns;
      const int32_t selected = IntProp(view, kPropAdapterSelection, -1);
      node.accessibility_collection_selection_mode = selected >= 0 ? 1 : 0;
      if (item_count > 0) {
        node.accessibility_collection_flags |=
            SceneAccessibilityCollectionFlags::kSceneCollectionHierarchical;
      }
    }
    const auto node_t2 = scene_timing ? std::chrono::steady_clock::now()
                                      : std::chrono::steady_clock::time_point{};
    if (scene_timing) {
      build_helpers_us += std::chrono::duration_cast<std::chrono::microseconds>(
                              node_t2 - node_t1)
                              .count();
    }
    draw_token_to_rid.clear();
    if (draw != nullptr && draw->bytes != nullptr && !draw->bytes->empty()) {
      auto tmpl = DrawStreamTemplateFor(draw->bytes);
      auto compact = ResolveDrawStreamTemplate(
          tmpl, &allocator, &draw_token_to_rid, node.node_generation);
      SceneResource resource;
      resource.generation = node.node_generation;
      resource.kind = SceneResourceKind::kDrawStream;
      resource.bytes = compact != nullptr ? std::move(compact) : draw->bytes;
      node.draw_resource_id = allocator.Allocate(std::move(resource));
    }
    const PropValue* overlay_draw = FindProp(view, kPropOverlayDraw);
    if (overlay_draw != nullptr && overlay_draw->bytes != nullptr &&
        !overlay_draw->bytes->empty()) {
      auto tmpl = DrawStreamTemplateFor(overlay_draw->bytes);
      auto compact = ResolveDrawStreamTemplate(
          tmpl, &allocator, &draw_token_to_rid, node.node_generation);
      SceneResource resource;
      resource.generation = node.node_generation;
      resource.kind = SceneResourceKind::kDrawStream;
      resource.bytes = compact != nullptr ? std::move(compact) : overlay_draw->bytes;
      const uint32_t rid = allocator.Allocate(std::move(resource));
      if (rid != 0) {
        AddResourceRefProperty(&node, render::ScenePropertyKey::kOverlayDrawResource,
                               rid);
      }
    } else if (overlay_draw != nullptr) {
      // 空命令流表示 overlay 已清除，必须显式下发 0 覆盖上一帧的引用。
      AddResourceRefProperty(&node, render::ScenePropertyKey::kOverlayDrawResource, 0);
    }
    const auto node_t3 = scene_timing ? std::chrono::steady_clock::now()
                                      : std::chrono::steady_clock::time_point{};
    if (scene_timing) {
      build_draw_us += std::chrono::duration_cast<std::chrono::microseconds>(
                           node_t3 - node_t2)
                           .count();
    }
    const PropValue* background = FindProp(view, kPropBackgroundDrawable);
    if (background != nullptr && background->bytes != nullptr &&
        !background->bytes->empty()) {
      SceneResource resource;
      resource.generation = node.node_generation;
      resource.kind = SceneResourceKind::kDrawableSpec;
      resource.bytes = background->bytes;
      node.background_resource_id = allocator.Allocate(std::move(resource));
    }
    const PropValue* foreground_spec = FindProp(view, kPropForegroundDrawable);
    if (foreground_spec != nullptr && foreground_spec->bytes != nullptr &&
        !foreground_spec->bytes->empty()) {
      SceneResource resource;
      resource.generation = node.node_generation;
      resource.kind = SceneResourceKind::kDrawableSpec;
      resource.bytes = foreground_spec->bytes;
      const uint32_t rid = allocator.Allocate(std::move(resource));
      if (rid != 0) {
        AddResourceRefProperty(&node, render::ScenePropertyKey::kForegroundSpecResource,
                               rid);
      }
    }
    const PropValue* foreground_draw = FindProp(view, kPropForegroundDraw);
    if (foreground_draw != nullptr && foreground_draw->bytes != nullptr &&
        !foreground_draw->bytes->empty()) {
      auto tmpl = DrawStreamTemplateFor(foreground_draw->bytes);
      auto compact = ResolveDrawStreamTemplate(
          tmpl, &allocator, &draw_token_to_rid, node.node_generation);
      SceneResource resource;
      resource.generation = node.node_generation;
      resource.kind = SceneResourceKind::kDrawStream;
      resource.bytes = compact != nullptr ? std::move(compact)
                                          : foreground_draw->bytes;
      const uint32_t rid = allocator.Allocate(std::move(resource));
      if (rid != 0) {
        AddResourceRefProperty(&node, render::ScenePropertyKey::kForegroundDrawResource,
                               rid);
      }
    }
    const PropValue* spans = FindProp(view, kPropTextSpans);
    if (spans != nullptr && spans->bytes != nullptr &&
        !spans->bytes->empty()) {
      SceneResource resource;
      resource.generation = node.node_generation;
      resource.kind = SceneResourceKind::kTextSpans;
      resource.bytes = spans->bytes;
      node.text_span_resource_id = allocator.Allocate(std::move(resource));
    }
    const auto node_t4 = scene_timing ? std::chrono::steady_clock::now()
                                      : std::chrono::steady_clock::time_point{};
    if (scene_timing) {
      build_bg_us += std::chrono::duration_cast<std::chrono::microseconds>(
                         node_t4 - node_t3)
                         .count();
    }
    const PropValue* image_bytes =
        image != nullptr && image->bytes != nullptr && !image->bytes->empty() ? image
        : encoded != nullptr && encoded->bytes != nullptr && !encoded->bytes->empty() ? encoded
        : surface_pixels != nullptr && surface_pixels->bytes != nullptr &&
                  !surface_pixels->bytes->empty()
              ? surface_pixels
              : nullptr;
    if (image_bytes != nullptr) {
      const bool raw_pixels = image != nullptr || surface_pixels != nullptr;
      if (raw_pixels) {
        SceneResource resource;
        resource.generation = node.node_generation;
        resource.kind = SceneResourceKind::kImagePixels;
        resource.bytes = image_bytes->bytes;
        const uint32_t rid = allocator.Allocate(std::move(resource));
        if (rid != 0) node.image_resource_id = rid;
      } else {
        SceneResource resource;
        resource.generation = node.node_generation;
        resource.kind = SceneResourceKind::kEncodedImage;
        resource.bytes = image_bytes->bytes;
        const uint32_t rid = allocator.Allocate(std::move(resource));
        if (rid != 0) node.image_resource_id = rid;
      }
    }
    // A SurfaceView/TextureView whose guest side only produced a CPU bitmap
    // (no live guest Surface/SurfaceTexture and no external Surface) has no
    // plugin window to own the picture. Export it as a Canvas image instead of
    // an empty PLUGIN shell. 有真实 guest Surface/SurfaceTexture 的节点必须保留
    // PLUGIN 路径，宿主才有机会注册 ANativeWindow 并让 native EGL 生效。
    if ((node.semantic_role == SceneSemanticRole::kSurface ||
         node.semantic_role == SceneSemanticRole::kMedia) &&
        node.image_resource_id != 0 && node.text.empty() &&
        node.guest_surface_id == 0 && !node.surface_external_active) {
      node.render_path = SceneRenderPath::kCanvas;
      node.kind = SceneNodeKind::kImage;
    }
    const auto node_t5 = scene_timing ? std::chrono::steady_clock::now()
                                      : std::chrono::steady_clock::time_point{};
    if (scene_timing) {
      build_img_us += std::chrono::duration_cast<std::chrono::microseconds>(
                          node_t5 - node_t4)
                          .count();
      build_res_us += std::chrono::duration_cast<std::chrono::microseconds>(
                          std::chrono::steady_clock::now() - node_t2)
                          .count();
    }
    frame_index_by_snapshot_index[node_index] = static_cast<uint32_t>(frame.nodes.size());
    frame.nodes.push_back(std::move(node));
  }
  thread_local std::vector<uint32_t> frame_node_snapshot_index;
  frame_node_snapshot_index.clear();
  frame_node_snapshot_index.reserve(frame.nodes.size());
  for (size_t i = 0; i < snapshot_node_count; ++i) {
    if (frame_index_by_snapshot_index[i] != UINT32_MAX) {
      frame_node_snapshot_index.push_back(static_cast<uint32_t>(i));
    }
  }
  thread_local std::vector<uint32_t> parent_snapshot_index;
  parent_snapshot_index.assign(snapshot_node_count, UINT32_MAX);
  for (size_t i = 0; i < snapshot_node_count; ++i) {
    const ViewNode& view = snapshot.nodes()[i];
    if (view.parent_id == kNoObject) continue;
    auto parent_at = id_to_index.find(view.parent_id);
    if (parent_at != id_to_index.end()) {
      parent_snapshot_index[i] = parent_at->second;
    }
  }
  for (size_t fi = 0; fi < frame.nodes.size(); ++fi) {
    SceneNode& node = frame.nodes[fi];
    const uint32_t si = frame_node_snapshot_index[fi];
    if (parent_snapshot_index[si] == UINT32_MAX) continue;
    const uint32_t parent_frame = frame_index_by_snapshot_index[parent_snapshot_index[si]];
    if (parent_frame == UINT32_MAX ||
        frame.nodes[parent_frame].accessibility_collection_kind ==
            SceneCollectionKind::kNone) {
      continue;
    }
    const SceneNode& collection = frame.nodes[parent_frame];
    const int32_t columns = std::max(1, collection.accessibility_collection_columns);
    node.accessibility_collection_row =
        static_cast<int32_t>(node.child_index) / columns;
    node.accessibility_collection_column =
        static_cast<int32_t>(node.child_index) % columns;
    node.accessibility_collection_row_span = 1;
    node.accessibility_collection_column_span = 1;
  }

  thread_local std::vector<std::pair<int32_t, int32_t>> child_extent;
  child_extent.assign(snapshot_node_count, {0, 0});
  for (size_t i = 0; i < snapshot_node_count; ++i) {
    if (parent_snapshot_index[i] == UINT32_MAX) continue;
    const ViewNode& view = snapshot.nodes()[i];
    int32_t bounds[4] = {0, 0, 0, 0};
    ReadBounds(view, bounds);
    auto& extent = child_extent[parent_snapshot_index[i]];
    extent.first = std::max(extent.first, std::max(bounds[2], bounds[2] - bounds[0]));
    extent.second = std::max(extent.second,
                             std::max(bounds[3], bounds[3] - bounds[1]));
  }

  // Post-pass: layer roots, drawers, scroll semantics and visual traits.
  for (SceneLayer& layer : frame.layers) {
    auto root_at = id_to_index.find(layer.root_id);
    if (root_at == id_to_index.end()) continue;
    const uint32_t root_frame = frame_index_by_snapshot_index[root_at->second];
    if (root_frame == UINT32_MAX) continue;
    SceneNode& root = frame.nodes[root_frame];
    for (int i = 0; i < 4; ++i) layer.root_card_bounds[i] = root.bounds[i];
    if (layer.kind == SceneLayerKind::kDialog) {
      root.semantic_role = SceneSemanticRole::kDialogRoot;
      root.render_path = SceneRenderPath::kCanvas;
    } else if (layer.kind == SceneLayerKind::kPopup) {
      root.semantic_role = SceneSemanticRole::kPopupRoot;
      root.render_path = SceneRenderPath::kCanvas;
    }
  }

  for (size_t fi = 0; fi < frame.nodes.size(); ++fi) {
    SceneNode& node = frame.nodes[fi];
    const uint32_t si = frame_node_snapshot_index[fi];
    const ViewNode* view = &snapshot.nodes()[si];
    const ViewNode* parent_view = nullptr;
    if (parent_snapshot_index[si] != UINT32_MAX) {
      parent_view = &snapshot.nodes()[parent_snapshot_index[si]];
    }

    if (parent_view != nullptr &&
        ClassNameContains(*parent_view, "DrawerLayout")) {
      const int32_t width = node.bounds[2] - node.bounds[0];
      const int32_t height = node.bounds[3] - node.bounds[1];
      if (width >= 120 && width < frame.viewport_width &&
          height >= frame.viewport_height * 9 / 10) {
        node.semantic_role = SceneSemanticRole::kDrawer;
        node.render_path = SceneRenderPath::kCanvas;
        node.kind = SceneNodeKind::kGroup;
        node.drawer_side = node.bounds[0] <= 0 ? SceneDrawerSide::kStart
                                               : SceneDrawerSide::kEnd;
        node.drawer_open = IntProp(*parent_view, kPropDrawerOpen, 0) != 0;
        node.drawer_scrim_color = 0xFF000000u;
        node.drawer_scrim_alpha = 0.6f;
        if (width > 0) {
          const float progress = node.drawer_side == SceneDrawerSide::kStart
              ? static_cast<float>(node.bounds[2]) / static_cast<float>(width)
              : static_cast<float>(frame.viewport_width - node.bounds[0]) /
                    static_cast<float>(width);
          node.drawer_progress =
              std::max(0.0f, std::min(1.0f, progress));
        }
      }
    }

    if (node.semantic_role == SceneSemanticRole::kScrollable && view != nullptr) {
      const int32_t axis_hint = IntProp(*view, kPropScrollAxisHint, 0);
      const bool horizontal = axis_hint == 1 || ClassNameContains(*view, "Horizontal") ||
                              ClassNameEndsWith(*view, "ViewPager") ||
                              ClassNameEndsWith(*view, "ViewPager2");
      node.scroll_axis = horizontal ? SceneScrollAxis::kHorizontal
                                    : SceneScrollAxis::kVertical;
      // Plugin-backed content owns its internal scrolling and reports its
      // state through Scene; guest ScrollViews use the host viewport path.
      node.viewport_owner = node.render_path == SceneRenderPath::kPlugin
          ? SceneViewportOwner::kHostPlugin
          : SceneViewportOwner::kGuestView;
      node.scroll_state = SceneScrollState::kIdle;
      node.scroll_viewport[0] = std::max(0, node.bounds[2] - node.bounds[0]);
      node.scroll_viewport[1] = std::max(0, node.bounds[3] - node.bounds[1]);
      auto extent = child_extent[si];
      const int32_t content_width = extent.first;
      const int32_t content_height = extent.second;
      node.scroll_content[0] = std::max(node.scroll_viewport[0], content_width);
      node.scroll_content[1] = std::max(node.scroll_viewport[1], content_height);
      const PropValue* scroll = FindProp(*view, kPropScroll);
      if (scroll != nullptr) {
        node.scroll_offset[0] = scroll->rect[0];
        node.scroll_offset[1] = scroll->rect[1];
      }
      node.scroll_range[0] =
          std::max(0, node.scroll_content[0] - node.scroll_viewport[0]);
      node.scroll_range[1] =
          std::max(0, node.scroll_content[1] - node.scroll_viewport[1]);
      // 与 AOSP View.scrollTo 语义一致：通用 View 的 mScrollX/mScrollY
      // 可以为负（ViewPager 在首帧前设置 currentItem 后页面坐标相对当前项
      // 排布，使用负 scroll 值把相邻页移入视口）。ScrollView /
      // HorizontalScrollView 自身在 guest 侧负责夹紧到合法范围，宿主不得
      // 统一夹到 [0, range]，否则负 scroll 会被抹成 0 导致页面整体偏移。
    }

    uint32_t traits = 0;
    if ((node.flags & SceneNodeFlags::kSceneNodeClickable) != 0) {
      traits |= SceneVisualTraitFlags::kSceneTraitClickable;
    }
    if ((node.flags & SceneNodeFlags::kSceneNodeLongClickable) != 0) {
      traits |= SceneVisualTraitFlags::kSceneTraitLongClickable;
    }
    if ((node.flags & SceneNodeFlags::kSceneNodeCheckable) != 0) {
      traits |= SceneVisualTraitFlags::kSceneTraitCheckable;
    }
    if ((node.flags & SceneNodeFlags::kSceneNodeSelectable) != 0) {
      traits |= SceneVisualTraitFlags::kSceneTraitSelectable;
    }
    if ((node.flags & SceneNodeFlags::kSceneNodeFocusable) != 0) {
      traits |= SceneVisualTraitFlags::kSceneTraitFocusable;
    }
    if (node.scroll_axis == SceneScrollAxis::kHorizontal) {
      traits |= SceneVisualTraitFlags::kSceneTraitHorizontalScroll;
    } else if (node.scroll_axis == SceneScrollAxis::kVertical) {
      traits |= SceneVisualTraitFlags::kSceneTraitVerticalScroll;
    }
    if (!node.text.empty()) traits |= SceneVisualTraitFlags::kSceneTraitHasText;
    if (node.image_resource_id != 0 || node.guest_image_resource != 0) {
      traits |= SceneVisualTraitFlags::kSceneTraitHasImage;
    }
    if (node.has_menu) traits |= SceneVisualTraitFlags::kSceneTraitHasMenu;
    if (node.has_nav_icon) {
      traits |= SceneVisualTraitFlags::kSceneTraitHasNavigation;
    }
    node.visual_traits = traits;
  }
  for (SceneNode& node : frame.nodes) {
    node.content_kind = ContentKindFor(node.kind);
  }
  long long build_total_us = 0;
  if (scene_timing) {
    build_total_us = std::chrono::duration_cast<std::chrono::microseconds>(
                         std::chrono::steady_clock::now() - build_t0)
                         .count();
  }
  if (scene_timing && build_total_us >= 8000) {
    __android_log_print(
        ANDROID_LOG_INFO, "NestVmBuild",
        "total=%lld pre=%lld base=%lld helpers=%lld res=%lld(draw=%lld bg=%lld img=%lld) rest=%lld nodes=%zu res_count=%zu",
        build_total_us / 1000, build_pre_us / 1000, build_base_us / 1000,
        build_helpers_us / 1000, build_res_us / 1000, build_draw_us / 1000,
        build_bg_us / 1000, build_img_us / 1000,
        (build_total_us - build_pre_us - build_base_us - build_helpers_us -
         build_res_us) / 1000,
        frame.nodes.size(), frame.resources.size());
    __android_log_print(
        ANDROID_LOG_INFO, "NestVmBuild",
        "alloc_us=%lld finalize_us=%lld calls=%d hash_calls=%d bytes=%lld kinds=%d,%d,%d,%d,%d,%d,%d,%d",
        allocator.debug_alloc_us, allocator.debug_finalize_us,
        allocator.debug_alloc_calls, allocator.debug_hash_calls,
        allocator.debug_alloc_bytes, allocator.debug_kind_calls[0],
        allocator.debug_kind_calls[1], allocator.debug_kind_calls[2],
        allocator.debug_kind_calls[3], allocator.debug_kind_calls[4],
        allocator.debug_kind_calls[5], allocator.debug_kind_calls[6],
        allocator.debug_kind_calls[7]);
  }
  PruneExpiredDrawImages();
  return frame;
}

struct PendingRefs {
  std::vector<uint32_t> node_refs;
  std::vector<uint32_t> resource_refs;
};

bool FixedPropertyLength(render::ScenePropertyType type, uint32_t* length) {
  using Type = render::ScenePropertyType;
  switch (type) {
    case Type::kBool: *length = 1; return true;
    case Type::kI32:
    case Type::kU32:
    case Type::kF32:
    case Type::kColorArgb:
    case Type::kNodeRef:
    case Type::kResourceRef: *length = 4; return true;
    case Type::kRectI32: *length = 16; return true;
    case Type::kPointI32: *length = 8; return true;
    case Type::kStringUtf8:
    case Type::kBytes: *length = 0; return true;
  }
  return false;
}

uint32_t ReadU32(const std::vector<uint8_t>& bytes) {
  if (bytes.size() < 4) return 0;
  return static_cast<uint32_t>(bytes[0]) |
         (static_cast<uint32_t>(bytes[1]) << 8) |
         (static_cast<uint32_t>(bytes[2]) << 16) |
         (static_cast<uint32_t>(bytes[3]) << 24);
}

bool IsKnownPropertyKey(uint16_t key) {
  return key == static_cast<uint16_t>(render::ScenePropertyKey::kPlatformWidget)
      || key == static_cast<uint16_t>(render::ScenePropertyKey::kOverlayToken)
      || key == static_cast<uint16_t>(render::ScenePropertyKey::kHintText)
      || key == static_cast<uint16_t>(render::ScenePropertyKey::kHintColor)
      || key == static_cast<uint16_t>(render::ScenePropertyKey::kCustomFont)
      || key == static_cast<uint16_t>(render::ScenePropertyKey::kOverlayDrawResource)
      || key == static_cast<uint16_t>(render::ScenePropertyKey::kWebViewSettings)
      || key == static_cast<uint16_t>(render::ScenePropertyKey::kWebViewTextZoom)
      || key == static_cast<uint16_t>(render::ScenePropertyKey::kWebViewUserAgent)
      || key == static_cast<uint16_t>(render::ScenePropertyKey::kWebViewScriptSeq)
      || key == static_cast<uint16_t>(render::ScenePropertyKey::kWebViewScript)
      || key == static_cast<uint16_t>(render::ScenePropertyKey::kForegroundDrawResource)
      || key == static_cast<uint16_t>(render::ScenePropertyKey::kForegroundSpecResource)
      || key == static_cast<uint16_t>(render::ScenePropertyKey::kPlatformDefaultBackground)
      || key == static_cast<uint16_t>(render::ScenePropertyKey::kDatePickerMode)
      || key == static_cast<uint16_t>(render::ScenePropertyKey::kTimePickerMode)
      || key == static_cast<uint16_t>(render::ScenePropertyKey::kThumbDrawableResource)
      || key == static_cast<uint16_t>(render::ScenePropertyKey::kTrackDrawableResource)
      || key == static_cast<uint16_t>(render::ScenePropertyKey::kSearchIconifiedByDefault)
      || key == static_cast<uint16_t>(render::ScenePropertyKey::kCalendarFirstDayOfWeek)
      || key == static_cast<uint16_t>(render::ScenePropertyKey::kCalendarShowWeekNumber)
      || key == static_cast<uint16_t>(render::ScenePropertyKey::kCalendarShownWeekCount)
      || key == static_cast<uint16_t>(render::ScenePropertyKey::kCalendarSelectedWeekBg)
      || key == static_cast<uint16_t>(render::ScenePropertyKey::kCalendarFocusedMonthColor)
      || key == static_cast<uint16_t>(render::ScenePropertyKey::kCalendarUnfocusedMonthColor)
      || key == static_cast<uint16_t>(render::ScenePropertyKey::kCalendarSelectedDateBar)
      || key == static_cast<uint16_t>(render::ScenePropertyKey::kCalendarWeekDayColor);
}

bool PropertyKeyTypeMatches(uint16_t key, render::ScenePropertyType type) {
  using Key = render::ScenePropertyKey;
  using Type = render::ScenePropertyType;
  if (key == static_cast<uint16_t>(Key::kPlatformWidget) ||
      key == static_cast<uint16_t>(Key::kOverlayToken) ||
      key == static_cast<uint16_t>(Key::kHintColor) ||
      key == static_cast<uint16_t>(Key::kWebViewSettings) ||
      key == static_cast<uint16_t>(Key::kWebViewTextZoom) ||
      key == static_cast<uint16_t>(Key::kWebViewScriptSeq) ||
      key == static_cast<uint16_t>(Key::kPlatformDefaultBackground) ||
      key == static_cast<uint16_t>(Key::kDatePickerMode) ||
      key == static_cast<uint16_t>(Key::kTimePickerMode) ||
      key == static_cast<uint16_t>(Key::kThumbDrawableResource) ||
      key == static_cast<uint16_t>(Key::kTrackDrawableResource) ||
      key == static_cast<uint16_t>(Key::kSearchIconifiedByDefault) ||
      key == static_cast<uint16_t>(Key::kCalendarFirstDayOfWeek) ||
      key == static_cast<uint16_t>(Key::kCalendarShowWeekNumber) ||
      key == static_cast<uint16_t>(Key::kCalendarShownWeekCount) ||
      key == static_cast<uint16_t>(Key::kCalendarSelectedWeekBg) ||
      key == static_cast<uint16_t>(Key::kCalendarFocusedMonthColor) ||
      key == static_cast<uint16_t>(Key::kCalendarUnfocusedMonthColor) ||
      key == static_cast<uint16_t>(Key::kCalendarSelectedDateBar) ||
      key == static_cast<uint16_t>(Key::kCalendarWeekDayColor)) {
    return type == Type::kU32;
  }
  if (key == static_cast<uint16_t>(Key::kHintText) ||
      key == static_cast<uint16_t>(Key::kCustomFont) ||
      key == static_cast<uint16_t>(Key::kWebViewUserAgent) ||
      key == static_cast<uint16_t>(Key::kWebViewScript)) {
    return type == Type::kStringUtf8;
  }
  if (key == static_cast<uint16_t>(Key::kOverlayDrawResource) ||
      key == static_cast<uint16_t>(Key::kForegroundDrawResource) ||
      key == static_cast<uint16_t>(Key::kForegroundSpecResource)) {
    return type == Type::kResourceRef;
  }
  return true;
}

void WriteProperties(std::vector<uint8_t>* out,
                     const std::vector<render::SceneProperty>& properties) {
  PutU32(out, static_cast<uint32_t>(properties.size()));
  for (const render::SceneProperty& property : properties) {
    PutU16(out, property.key);
    PutU8(out, static_cast<uint8_t>(property.type));
    PutU32(out, static_cast<uint32_t>(property.payload.size()));
    out->insert(out->end(), property.payload.begin(), property.payload.end());
  }
}

bool ReadProperties(Reader& in, render::SceneNode* node, PendingRefs* pending,
                    std::string* error) {
  auto fail = [&](const char* message) {
    if (error != nullptr) *error = message;
    return false;
  };
  uint32_t count = 0;
  if (!in.U32(&count) || count > kSceneMaxPropertiesPerNode) {
    return fail("bad scene property count");
  }
  std::unordered_set<uint16_t> seen;
  for (uint32_t i = 0; i < count; ++i) {
    uint16_t key = 0;
    uint8_t type_value = 0;
    uint32_t length = 0;
    if (!in.U16(&key) || !in.U8(&type_value) || !in.U32(&length)) {
      return fail("short scene property");
    }
    if (type_value < 1 || type_value > 11) {
      return fail("bad scene property type");
    }
    const auto type = static_cast<render::ScenePropertyType>(type_value);
    uint32_t fixed_length = 0;
    if (!FixedPropertyLength(type, &fixed_length)) {
      return fail("bad scene property type");
    }
    if (fixed_length != 0 && length != fixed_length) {
      return fail("bad scene property length");
    }
    if (length > kSceneMaxPropertyBytes) {
      return fail("scene property overflow");
    }
    if (!seen.insert(key).second) {
      return fail("duplicate scene property key");
    }
    const bool known = IsKnownPropertyKey(key);
    const bool is_ref = type == render::ScenePropertyType::kNodeRef ||
                        type == render::ScenePropertyType::kResourceRef;
    if (!known && !is_ref) {
      if (!in.Skip(length)) return fail("short scene property payload");
      continue;
    }
    std::vector<uint8_t> payload;
    if (!in.Take(length, &payload)) return fail("short scene property payload");
    if (type == render::ScenePropertyType::kNodeRef) {
      if (pending != nullptr) pending->node_refs.push_back(ReadU32(payload));
    } else if (type == render::ScenePropertyType::kResourceRef) {
      if (pending != nullptr) pending->resource_refs.push_back(ReadU32(payload));
    }
    if (known) {
      if (!PropertyKeyTypeMatches(key, type)) {
        return fail("scene property type mismatch");
      }
      render::SceneProperty property;
      property.key = key;
      property.type = type;
      property.payload = std::move(payload);
      node->properties.push_back(std::move(property));
    }
  }
  return true;
}

void WriteLayer(std::vector<uint8_t>* out, const render::SceneLayer& layer) {
  PutU32(out, layer.layer_id);
  PutU32(out, layer.window_id);
  PutU32(out, layer.root_id);
  PutU8(out, static_cast<uint8_t>(layer.kind));
  PutU8(out, layer.modal ? 1 : 0);
  PutU8(out, static_cast<uint8_t>(layer.outside_tap_policy));
  PutU8(out, layer.visible ? 1 : 0);
  PutI32(out, layer.z_order);
  PutU32(out, layer.dim_color);
  PutF32(out, layer.dim_alpha);
  PutU32(out, layer.focus_scope);
  for (int32_t value : layer.root_card_bounds) PutI32(out, value);
  PutF32(out, layer.transition_progress);
  PutU32(out, layer.flags);
}

bool ReadLayer(Reader& in, render::SceneLayer* layer, std::string* error) {
  auto fail = [&](const char* message) {
    if (error != nullptr) *error = message;
    return false;
  };
  uint8_t kind = 0;
  uint8_t modal = 0;
  uint8_t outside_tap = 0;
  uint8_t visible = 0;
  if (!in.U32(&layer->layer_id) || !in.U32(&layer->window_id) ||
      !in.U32(&layer->root_id) ||
      !in.U8(&kind) || !in.U8(&modal) || !in.U8(&outside_tap) ||
      !in.U8(&visible) || !in.I32(&layer->z_order) ||
      !in.U32(&layer->dim_color) || !in.F32(&layer->dim_alpha) ||
      !in.U32(&layer->focus_scope)) {
    return fail("short scene layer");
  }
  for (int32_t& value : layer->root_card_bounds) {
    if (!in.I32(&value)) return fail("short scene layer");
  }
  if (!in.F32(&layer->transition_progress) || !in.U32(&layer->flags)) {
    return fail("short scene layer");
  }
  if (kind < 1 || kind > 4) return fail("bad scene layer kind");
  if (outside_tap > 2) return fail("bad scene layer tap policy");
  layer->kind = static_cast<render::SceneLayerKind>(kind);
  layer->modal = modal != 0;
  layer->outside_tap_policy =
      static_cast<render::SceneOutsideTapPolicy>(outside_tap);
  layer->visible = visible != 0;
  return true;
}

void WriteNode(std::vector<uint8_t>* out, const render::SceneNode& node) {
  PutU32(out, node.process_id);
  PutU32(out, node.window_id);
  PutU32(out, node.object_id);
  PutU32(out, node.node_generation);
  PutU32(out, node.layer_id);
  PutU32(out, node.parent_id);
  PutU32(out, node.child_index);
  PutU8(out, static_cast<uint8_t>(node.render_path));
  PutU8(out, static_cast<uint8_t>(node.semantic_role));
  PutU8(out, static_cast<uint8_t>(node.kind));
  PutU8(out, static_cast<uint8_t>(node.content_kind));
  PutU8(out, node.surface_external_active ? 1 : 0);
  PutU32(out, node.visual_traits);
  PutU32(out, node.host_view_id);
  PutI32(out, node.guest_view_id);
  PutI32(out, node.guest_surface_id);
  for (int32_t value : node.bounds) PutI32(out, value);
  for (float value : node.matrix) PutF32(out, value);
  for (int32_t value : node.clip) PutI32(out, value);
  PutF32(out, node.z_order);
  for (int32_t value : node.overscroll) PutI32(out, value);
  PutF32(out, node.alpha);
  PutF32(out, node.elevation);
  PutU32(out, node.flags);
  PutU32(out, node.background_color);
  PutU32(out, node.background_tint);
  PutU32(out, node.draw_resource_id);
  PutU32(out, node.image_resource_id);
  PutU32(out, node.text_span_resource_id);
  PutU32(out, node.background_resource_id);
  PutI32(out, node.guest_image_resource);
  PutI32(out, node.guest_background_resource);
  PutI32(out, node.guest_button_resource);
  for (int i = 0; i < 4; ++i) PutI32(out, node.compound_drawable_side[i]);
  PutI32(out, node.compound_drawable_padding);
  PutU32(out, node.compound_drawable_tint);
  PutI32(out, node.image_scale_type);
  PutI32(out, node.input_type);
  PutString(out, node.text);
  PutF32(out, node.text_size);
  PutU32(out, node.text_color);
  PutI32(out, node.text_gravity);
  PutI32(out, node.text_max_lines);
  PutI32(out, node.text_ellipsize);
  PutI32(out, node.text_style);
  PutF32(out, node.letter_spacing);
  PutF32(out, node.line_spacing_extra);
  PutF32(out, node.line_spacing_multiplier);
  PutU8(out, node.include_font_padding ? 1 : 0);
  PutU8(out, node.has_nav_icon ? 1 : 0);
  PutU8(out, node.has_menu ? 1 : 0);
  for (int i = 0; i < 4; ++i) PutI32(out, node.padding[i]);
  PutString(out, node.content_description);
  PutString(out, node.subtitle);
  PutString(out, node.class_name);
  PutU8(out, static_cast<uint8_t>(node.accessibility_role));
  PutU8(out, node.accessibility_importance);
  PutU8(out, node.accessibility_live_region);
  PutU8(out, static_cast<uint8_t>(node.accessibility_range_type));
  PutU8(out, static_cast<uint8_t>(node.accessibility_collection_kind));
  PutU8(out, node.accessibility_collection_selection_mode);
  PutU8(out, node.accessibility_collection_flags);
  PutU8(out, 0);
  PutF32(out, node.accessibility_range_min);
  PutF32(out, node.accessibility_range_max);
  PutF32(out, node.accessibility_range_current);
  PutI32(out, node.accessibility_collection_rows);
  PutI32(out, node.accessibility_collection_columns);
  PutI32(out, node.accessibility_collection_row);
  PutI32(out, node.accessibility_collection_column);
  PutI32(out, node.accessibility_collection_row_span);
  PutI32(out, node.accessibility_collection_column_span);
  PutU8(out, node.checked);
  PutU8(out, node.num_stars);
  PutI32(out, node.progress);
  PutI32(out, node.progress_max);
  PutF32(out, node.rating);
  PutU32(out, node.accent_color);
  PutU32(out, node.icon_tint);
  PutU32(out, node.image_tint);
  PutU8(out, static_cast<uint8_t>(node.scroll_axis));
  PutU8(out, static_cast<uint8_t>(node.scroll_state));
  PutU8(out, static_cast<uint8_t>(node.viewport_owner));
  PutU8(out, static_cast<uint8_t>(node.drawer_side));
  PutU8(out, node.drawer_open ? 1 : 0);
  PutU8(out, 0);
  PutF32(out, node.drawer_progress);
  PutF32(out, node.drawer_scrim_alpha);
  PutU32(out, node.drawer_scrim_color);
  for (int32_t value : node.scroll_viewport) PutI32(out, value);
  for (int32_t value : node.scroll_content) PutI32(out, value);
  for (int32_t value : node.scroll_offset) PutI32(out, value);
  for (int32_t value : node.scroll_range) PutI32(out, value);
  WriteProperties(out, node.properties);
}

bool ReadNode(Reader& in, render::SceneNode* node, PendingRefs* pending,
              std::string* error) {
  auto fail = [&](const char* message) {
    if (error != nullptr) *error = message;
    return false;
  };
  uint8_t render_path = 0;
  uint8_t semantic_role = 0;
  uint8_t kind = 0;
  uint8_t content_kind = 0;
  uint8_t surface_external_active = 0;
  uint8_t include_font_padding = 0;
  uint8_t has_nav_icon = 0;
  uint8_t has_menu = 0;
  uint8_t accessibility_role = 0;
  uint8_t accessibility_range_type = 0;
  uint8_t accessibility_collection_kind = 0;
  uint8_t scroll_axis = 0;
  uint8_t scroll_state = 0;
  uint8_t viewport_owner = 0;
  uint8_t drawer_side = 0;
  uint8_t drawer_open = 0;
  if (!in.U32(&node->process_id) || !in.U32(&node->window_id) ||
      !in.U32(&node->object_id) || !in.U32(&node->node_generation) ||
      !in.U32(&node->layer_id) || !in.U32(&node->parent_id) ||
      !in.U32(&node->child_index) || !in.U8(&render_path) ||
      !in.U8(&semantic_role) || !in.U8(&kind) ||
      !in.U8(&content_kind) ||
      !in.U8(&surface_external_active) || !in.U32(&node->visual_traits) ||
      !in.U32(&node->host_view_id) || !in.I32(&node->guest_view_id) ||
      !in.I32(&node->guest_surface_id)) {
    return fail("short scene node");
  }
  if (render_path < 1 || render_path > 3) return fail("bad scene render path");
  if (semantic_role > 17) return fail("bad scene semantic role");
  if (kind < 1 || kind > 8) return fail("bad scene node kind");
  if (content_kind < 1 || content_kind > 6) {
    return fail("bad scene content kind");
  }
  node->render_path = static_cast<render::SceneRenderPath>(render_path);
  node->semantic_role = static_cast<render::SceneSemanticRole>(semantic_role);
  node->kind = static_cast<render::SceneNodeKind>(kind);
  node->content_kind = static_cast<render::SceneContentKind>(content_kind);
  node->surface_external_active = surface_external_active != 0;
  for (int32_t& value : node->bounds) {
    if (!in.I32(&value)) return fail("short scene bounds");
  }
  for (float& value : node->matrix) {
    if (!in.F32(&value)) return fail("short scene matrix");
  }
  for (int32_t& value : node->clip) {
    if (!in.I32(&value)) return fail("short scene clip");
  }
  if (!in.F32(&node->z_order)) return fail("short scene node");
  for (int32_t& value : node->overscroll) {
    if (!in.I32(&value)) return fail("short scene overscroll");
  }
  if (!in.F32(&node->alpha) || !in.F32(&node->elevation) ||
      !in.U32(&node->flags) || !in.U32(&node->background_color) ||
      !in.U32(&node->background_tint) || !in.U32(&node->draw_resource_id) ||
      !in.U32(&node->image_resource_id) ||
      !in.U32(&node->text_span_resource_id) ||
      !in.U32(&node->background_resource_id) ||
      !in.I32(&node->guest_image_resource) ||
      !in.I32(&node->guest_background_resource) ||
      !in.I32(&node->guest_button_resource) ||
      !in.I32(&node->compound_drawable_side[0]) ||
      !in.I32(&node->compound_drawable_side[1]) ||
      !in.I32(&node->compound_drawable_side[2]) ||
      !in.I32(&node->compound_drawable_side[3]) ||
      !in.I32(&node->compound_drawable_padding) ||
      !in.U32(&node->compound_drawable_tint) ||
      !in.I32(&node->image_scale_type) || !in.I32(&node->input_type) ||
      !in.String(&node->text) || !in.F32(&node->text_size) ||
      !in.U32(&node->text_color) || !in.I32(&node->text_gravity) ||
      !in.I32(&node->text_max_lines) || !in.I32(&node->text_ellipsize) ||
      !in.I32(&node->text_style) || !in.F32(&node->letter_spacing) ||
      !in.F32(&node->line_spacing_extra) ||
      !in.F32(&node->line_spacing_multiplier) ||
      !in.U8(&include_font_padding) || !in.U8(&has_nav_icon) ||
      !in.U8(&has_menu) || !in.I32(&node->padding[0]) ||
      !in.I32(&node->padding[1]) || !in.I32(&node->padding[2]) ||
      !in.I32(&node->padding[3]) || !in.String(&node->content_description) ||
      !in.String(&node->subtitle) || !in.String(&node->class_name) ||
      !in.U8(&accessibility_role) || !in.U8(&node->accessibility_importance) ||
      !in.U8(&node->accessibility_live_region) ||
      !in.U8(&accessibility_range_type) ||
      !in.U8(&accessibility_collection_kind) ||
      !in.U8(&node->accessibility_collection_selection_mode) ||
      !in.U8(&node->accessibility_collection_flags) || !in.Skip(1) ||
      !in.F32(&node->accessibility_range_min) ||
      !in.F32(&node->accessibility_range_max) ||
      !in.F32(&node->accessibility_range_current) ||
      !in.I32(&node->accessibility_collection_rows) ||
      !in.I32(&node->accessibility_collection_columns) ||
      !in.I32(&node->accessibility_collection_row) ||
      !in.I32(&node->accessibility_collection_column) ||
      !in.I32(&node->accessibility_collection_row_span) ||
      !in.I32(&node->accessibility_collection_column_span) ||
      !in.U8(&node->checked) || !in.U8(&node->num_stars) ||
      !in.I32(&node->progress) || !in.I32(&node->progress_max) ||
      !in.F32(&node->rating) || !in.U32(&node->accent_color) ||
      !in.U32(&node->icon_tint) || !in.U32(&node->image_tint) || !in.U8(&scroll_axis) ||
      !in.U8(&scroll_state) || !in.U8(&viewport_owner) ||
      !in.U8(&drawer_side) || !in.U8(&drawer_open) || !in.Skip(1) ||
      !in.F32(&node->drawer_progress) ||
      !in.F32(&node->drawer_scrim_alpha) ||
      !in.U32(&node->drawer_scrim_color)) {
    return fail("short scene node payload");
  }
  if (accessibility_role > 13) return fail("bad accessibility role");
  if (accessibility_range_type > 3) return fail("bad accessibility range");
  if (accessibility_collection_kind > 2) {
    return fail("bad accessibility collection");
  }
  if (scroll_axis > 2) return fail("bad scroll axis");
  if (scroll_state > 3) return fail("bad scroll state");
  if (viewport_owner < 1 || viewport_owner > 2) {
    return fail("bad viewport owner");
  }
  if (drawer_side < 1 || drawer_side > 2) return fail("bad drawer side");
  for (int32_t& value : node->scroll_viewport) {
    if (!in.I32(&value)) return fail("short scene scroll");
  }
  for (int32_t& value : node->scroll_content) {
    if (!in.I32(&value)) return fail("short scene scroll");
  }
  for (int32_t& value : node->scroll_offset) {
    if (!in.I32(&value)) return fail("short scene scroll");
  }
  for (int32_t& value : node->scroll_range) {
    if (!in.I32(&value)) return fail("short scene scroll");
  }
  node->include_font_padding = include_font_padding != 0;
  node->has_nav_icon = has_nav_icon != 0;
  node->has_menu = has_menu != 0;
  node->accessibility_role =
      static_cast<render::SceneAccessibilityRole>(accessibility_role);
  node->accessibility_range_type =
      static_cast<render::SceneRangeType>(accessibility_range_type);
  node->accessibility_collection_kind =
      static_cast<render::SceneCollectionKind>(accessibility_collection_kind);
  node->scroll_axis = static_cast<render::SceneScrollAxis>(scroll_axis);
  node->scroll_state = static_cast<render::SceneScrollState>(scroll_state);
  node->viewport_owner = static_cast<render::SceneViewportOwner>(viewport_owner);
  node->drawer_side = static_cast<render::SceneDrawerSide>(drawer_side);
  node->drawer_open = drawer_open != 0;
  if (!ReadProperties(in, node, pending, error)) return false;
  return true;
}

// ---- 资源负载句柄表 ----
// 整屏像素型资源（kImagePixels / kDrawableSpec，单份可达 10MB+）首次整份下发，
// 之后同一缓冲只下发 8 字节句柄，宿主按句柄回取一次并缓存。每帧 envelope 因此
// 不再内嵌整屏像素：native 侧不再为每帧分配/拷贝 20MB 输出缓冲，宿主侧也不再为
// 每帧分配大数组并长期保留多份帧 blob（资源负载不再钉住整帧数组）。
namespace {

std::mutex g_res_handle_mu;
std::unordered_map<const uint8_t*, uint64_t> g_res_handle_ids;
std::unordered_map<uint64_t, std::shared_ptr<const std::vector<uint8_t>>>
    g_res_handle_payloads;
std::deque<uint64_t> g_res_handle_order;
// 句柄最近一次被下发/回取的时间：宿主渲染可能落后 guest 数帧，句柄负载不能
// 在模型切换时立刻销毁，否则宿主解码/绘制时回取失败触发全量重基风暴。
std::unordered_map<uint64_t, std::chrono::steady_clock::time_point> g_res_handle_last_use;
constexpr auto kResHandleRetention = std::chrono::seconds(3);
size_t g_res_handle_bytes = 0;
uint64_t g_res_handle_seq = 0;
constexpr size_t kResHandleMaxBytes = 128u << 20;   // 句柄表总字节上限（超出按 FIFO 淘汰）
constexpr size_t kResHandleMinBytes = 256u << 10;  // 小资源不值得走句柄
constexpr uint8_t kResourcePayloadInline = 0;
constexpr uint8_t kResourcePayloadHandle = 1;

// 上限可由 debug.nestvm.rescap=<MB> 覆盖（进程内只读一次），用于 A/B「常驻字节」
// 与「整份重发次数」的取舍。
size_t ResHandleCapBytes() {
  static const size_t cap = []() -> size_t {
#if defined(__ANDROID__)
    char prop[PROP_VALUE_MAX] = {};
    if (__system_property_get("debug.nestvm.rescap", prop) > 0) {
      const long mb = std::strtol(prop, nullptr, 10);
      if (mb > 0) return static_cast<size_t>(mb) << 20;
    }
#endif
    return kResHandleMaxBytes;
  }();
  return cap;
}

std::atomic<uint64_t> g_res_handle_hits{0};
std::atomic<uint64_t> g_res_handle_misses{0};
std::atomic<uint64_t> g_res_handle_evicts{0};
std::atomic<uint32_t> g_res_handle_used{0};
std::atomic<uint64_t> g_res_handle_idle_ticks{0};

// 返回 0 表示负载太小、不走句柄；first=true 表示本次必须整份下发。
uint64_t ResourceHandleFor(const std::shared_ptr<const std::vector<uint8_t>>& bytes,
                           bool* first) {
  *first = false;
  if (bytes == nullptr || bytes->size() < kResHandleMinBytes) return 0;
  size_t cached_bytes = 0;
  size_t cached_entries = 0;
  uint64_t id = 0;
  {
    std::lock_guard<std::mutex> lock(g_res_handle_mu);
    auto it = g_res_handle_ids.find(bytes->data());
    if (it != g_res_handle_ids.end() &&
        g_res_handle_payloads.find(it->second) != g_res_handle_payloads.end()) {
      id = it->second;
      g_res_handle_hits.fetch_add(1, std::memory_order_relaxed);
    } else {
      id = ++g_res_handle_seq;
      g_res_handle_ids[bytes->data()] = id;
      g_res_handle_payloads[id] = bytes;
      g_res_handle_order.push_back(id);
      g_res_handle_bytes += bytes->size();
      const size_t cap = ResHandleCapBytes();
      while (g_res_handle_bytes > cap && !g_res_handle_order.empty()) {
        const uint64_t victim = g_res_handle_order.front();
        g_res_handle_order.pop_front();
        auto vit = g_res_handle_payloads.find(victim);
        if (vit == g_res_handle_payloads.end()) continue;
        g_res_handle_bytes -= vit->second->size();
        g_res_handle_ids.erase(vit->second->data());
        g_res_handle_payloads.erase(vit);
        g_res_handle_last_use.erase(victim);
        g_res_handle_evicts.fetch_add(1, std::memory_order_relaxed);
      }
      g_res_handle_misses.fetch_add(1, std::memory_order_relaxed);
      *first = true;
    }
    g_res_handle_last_use[id] = std::chrono::steady_clock::now();
    cached_bytes = g_res_handle_bytes;
    cached_entries = g_res_handle_payloads.size();
  }
  g_res_handle_used.store(1, std::memory_order_relaxed);
#if defined(__ANDROID__)
  {
    const uint64_t hits = g_res_handle_hits.load(std::memory_order_relaxed);
    const uint64_t misses = g_res_handle_misses.load(std::memory_order_relaxed);
    if (((hits + misses) & 255u) == 0) {
      __android_log_print(
          ANDROID_LOG_INFO, "NestVmHandleCache",
          "res hits=%llu misses=%llu evicts=%llu bytes=%zu entries=%zu cap=%zu",
          static_cast<unsigned long long>(hits),
          static_cast<unsigned long long>(misses),
          static_cast<unsigned long long>(
              g_res_handle_evicts.load(std::memory_order_relaxed)),
          cached_bytes, cached_entries, ResHandleCapBytes());
    }
  }
#endif
  return id;
}

// 空闲回收：连续 idle_ticks_to_drop 次检查都没有任何查询/下发，就整体释放。
// 只保留 bytes 仍被给定模型集合引用的句柄负载。注意 payload 与模型共享同一个
// shared_ptr：真正决定字节能否释放的是模型是否还引用它；以前 idle-trim 无脑清空
// 句柄表，但模型仍持有这些 shared_ptr，字节并没有释放，反而令宿主下次解码 miss
// 触发 requestFullScene 重新下发/登记同一批负载（日志每 4s 重复 released=10MB）。
// 反过来滚动时模型不断切换，被释放资源的句柄却滞留到下一次 idle trim，字节跟着
// shared_ptr 常驻，滚动越多原生堆越高。这里在帧切换与空闲 trim 时按模型清理。
void PruneSceneResourceHandlesToModelsLocked(
    const render::SceneFrame* current, const render::SceneFrame* previous) {
  std::unordered_set<const void*> live_ptrs;
  auto add_model = [&](const render::SceneFrame* model) {
    if (model == nullptr) return;
    for (const render::SceneResource& resource : model->resources) {
      if (resource.bytes != nullptr) live_ptrs.insert(resource.bytes.get());
    }
  };
  add_model(current);
  add_model(previous);
  const auto now = std::chrono::steady_clock::now();
  for (auto it = g_res_handle_payloads.begin();
       it != g_res_handle_payloads.end();) {
    if (it->second != nullptr && live_ptrs.count(it->second.get()) != 0) {
      ++it;
      continue;
    }
    auto used = g_res_handle_last_use.find(it->first);
    if (used != g_res_handle_last_use.end() &&
        now - used->second < kResHandleRetention) {
      ++it;
      continue;
    }
    g_res_handle_bytes -= it->second ? it->second->size() : 0;
    if (it->second != nullptr) g_res_handle_ids.erase(it->second->data());
    g_res_handle_last_use.erase(it->first);
    it = g_res_handle_payloads.erase(it);
  }
}

// 帧提交后立即清理不再被当前/上一帧引用的句柄负载（调用方持有 g_scene_cache_mu）。
void PruneSceneResourceHandlesToCurrentModels() {
  std::lock_guard<std::mutex> lock(g_res_handle_mu);
  PruneSceneResourceHandlesToModelsLocked(g_last_scene_model.get(),
                                          g_prev_scene_model.get());
}

size_t TrimSceneResourceHandlesInternal(uint32_t idle_ticks_to_drop) {
  // idle_ticks_to_drop == 0：无条件立即回收（会话收尾用，不等空闲周期）。
  if (idle_ticks_to_drop != 0) {
    if (g_res_handle_used.exchange(0, std::memory_order_relaxed) != 0) {
      g_res_handle_idle_ticks.store(0, std::memory_order_relaxed);
      return 0;
    }
    if (g_res_handle_idle_ticks.fetch_add(1, std::memory_order_relaxed) + 1 <
        idle_ticks_to_drop) {
      return 0;
    }
  } else {
    (void)g_res_handle_used.exchange(0, std::memory_order_relaxed);
  }
  size_t released = 0;
  size_t entries = 0;
  {
    // 锁顺序同 SubmitSceneFrame：scene -> handle。
    std::lock_guard<std::mutex> scene_lock(g_scene_cache_mu);
    g_prev_scene_model.reset();
    // 会话收尾（无条件回收）时当前模型也必须一起释放：模型持有资源
    // shared_ptr，只清句柄表的话大块整屏像素仍被模型钉住，会话重开后
    // Native Heap 逐轮阶梯上涨。
    if (idle_ticks_to_drop == 0) g_last_scene_model.reset();
    std::lock_guard<std::mutex> lock(g_res_handle_mu);
    if (g_res_handle_payloads.empty()) {
      g_res_handle_idle_ticks.store(0, std::memory_order_relaxed);
      return 0;
    }
    const size_t before = g_res_handle_bytes;
    const size_t before_entries = g_res_handle_payloads.size();
    if (idle_ticks_to_drop == 0) {
      // 收尾不留 3s 保留窗口：此时 guest 已停、宿主场景已清，迟到回取会走
      // miss 回调重新请求全量帧，不会悬空。
      g_res_handle_payloads.clear();
      g_res_handle_ids.clear();
      g_res_handle_order.clear();
      g_res_handle_last_use.clear();
      g_res_handle_bytes = 0;
    } else {
      PruneSceneResourceHandlesToModelsLocked(g_last_scene_model.get(), nullptr);
      // order 里移除已被 prune 的 id，避免 deque 永远增长。
      if (g_res_handle_order.size() > g_res_handle_payloads.size() * 2 + 64) {
        std::deque<uint64_t> kept;
        for (uint64_t id : g_res_handle_order) {
          if (g_res_handle_payloads.find(id) != g_res_handle_payloads.end()) {
            kept.push_back(id);
          }
        }
        g_res_handle_order.swap(kept);
      }
    }
    released = before - g_res_handle_bytes;
    entries = before_entries - g_res_handle_payloads.size();
  }
  g_res_handle_idle_ticks.store(0, std::memory_order_relaxed);
  if (released == 0) return 0;
#if defined(__ANDROID__)
  __android_log_print(ANDROID_LOG_INFO, "NestVmHandleCache",
                      "res idle-trim released=%zu entries=%zu", released,
                      entries);
#endif
  return released;
}

}  // namespace

size_t TrimSceneResourceHandles(uint32_t idle_ticks_to_drop) {
  return TrimSceneResourceHandlesInternal(idle_ticks_to_drop);
}

std::shared_ptr<const std::vector<uint8_t>> GetSceneResourcePayloadByHandle(
    uint64_t handle) {
  g_res_handle_used.store(1, std::memory_order_relaxed);
  std::lock_guard<std::mutex> lock(g_res_handle_mu);
  auto it = g_res_handle_payloads.find(handle);
  if (it == g_res_handle_payloads.end()) return nullptr;
  g_res_handle_last_use[handle] = std::chrono::steady_clock::now();
  return it->second;
}

void WriteResource(std::vector<uint8_t>* out,
                   const render::SceneResource& resource) {
  PutU32(out, resource.process_id);
  PutU32(out, resource.resource_id);
  PutU32(out, resource.generation);
  PutU64(out, resource.content_hash);
  PutU8(out, static_cast<uint8_t>(resource.kind));
  bool first = false;
  const uint64_t handle = ResourceHandleFor(resource.bytes, &first);
  // 首次也走句柄：payload 已登记在进程级 handle 表，宿主可按句柄直接解码
  // （raw 图走 native JNI 直解，不入 Java 堆）。此前首次内联会把数 MB 负载
  // 塞进 scene 帧 blob，并被 SceneResource.bytes 整帧引用，ART 大对象空间
  // 长期多占 20~30MB，且每帧序列化还要多拷一份。
  const bool by_handle = handle != 0;
  PutU8(out, by_handle ? kResourcePayloadHandle : kResourcePayloadInline);
  PutU16(out, 0);
  PutI32(out, resource.dimensions[0]);
  PutI32(out, resource.dimensions[1]);
  PutF32(out, resource.density);
  PutU32(out, resource.color_space);
  if (by_handle) {
    PutU32(out, 8);
    PutU64(out, handle);
  } else if (resource.bytes != nullptr) {
    PutBytes(out, *resource.bytes);
  } else {
    PutU32(out, 0);
  }
}

bool ReadResource(Reader& in, render::SceneResource* resource,
                  std::string* error) {
  auto fail = [&](const char* message) {
    if (error != nullptr) *error = message;
    return false;
  };
  uint8_t kind = 0;
  uint8_t payload_mode = 0;
  if (!in.U32(&resource->process_id) || !in.U32(&resource->resource_id) ||
      !in.U32(&resource->generation) || !in.U64(&resource->content_hash) ||
      !in.U8(&kind) || !in.U8(&payload_mode) || !in.Skip(2) ||
      !in.I32(&resource->dimensions[0]) ||
      !in.I32(&resource->dimensions[1]) || !in.F32(&resource->density) ||
      !in.U32(&resource->color_space)) {
    return fail("short scene resource");
  }
  if (kind < 1 || kind > 5) return fail("bad scene resource kind");
  if (payload_mode > kResourcePayloadHandle) {
    return fail("bad scene resource payload mode");
  }
  resource->kind = static_cast<render::SceneResourceKind>(kind);
  if (payload_mode == kResourcePayloadHandle) {
    uint32_t length = 0;
    uint64_t handle = 0;
    if (!in.U32(&length) || length != 8 || !in.U64(&handle)) {
      return fail("short scene resource handle");
    }
    resource->bytes = GetSceneResourcePayloadByHandle(handle);
    return true;
  }
  auto parsed_bytes = std::make_shared<std::vector<uint8_t>>();
  if (!in.Bytes(parsed_bytes.get(), kSceneMaxResourceBytes)) {
    return fail("short scene resource");
  }
  resource->bytes = std::move(parsed_bytes);
  return true;
}

// 就地补写 envelope 头：payload 已序列化在 out[kSceneHeaderBytes, size)。避免
// 「先写 payload 再整体拷进带头的另一份缓冲」的第二份整帧拷贝（整屏像素内联时
// 单份可达 20MB+）。
void PatchSceneEnvelope(std::vector<uint8_t>* out, uint8_t kind,
                        uint32_t revision, uint32_t flags) {
  size_t off = 0;
  auto put8 = [&](uint8_t value) { (*out)[off++] = value; };
  auto put16 = [&](uint16_t value) {
    put8(static_cast<uint8_t>(value));
    put8(static_cast<uint8_t>(value >> 8));
  };
  auto put32 = [&](uint32_t value) {
    for (int shift = 0; shift < 32; shift += 8) {
      put8(static_cast<uint8_t>(value >> shift));
    }
  };
  put8('S');
  put8('C');
  put8('N');
  put8('1');
  put16(kSceneProtocolVersion);
  put8(kind);
  put32(flags);
  put32(revision);
  put32(static_cast<uint32_t>(out->size() - kSceneHeaderBytes));
}

std::vector<uint8_t> WrapSceneEnvelope(uint8_t kind, uint32_t revision,
                                       uint32_t flags,
                                       const std::vector<uint8_t>& payload) {
  std::vector<uint8_t> out;
  out.reserve(kSceneHeaderBytes + payload.size());
  out.push_back('S');
  out.push_back('C');
  out.push_back('N');
  out.push_back('1');
  PutU16(&out, kSceneProtocolVersion);
  PutU8(&out, kind);
  PutU32(&out, flags);
  PutU32(&out, revision);
  PutU32(&out, static_cast<uint32_t>(payload.size()));
  out.insert(out.end(), payload.begin(), payload.end());
  return out;
}

struct EnvelopeHeader {
  uint32_t flags = 0;
  uint32_t revision = 0;
  uint32_t payload_size = 0;
};

bool ReadEnvelopeHeader(const uint8_t* data, size_t size, uint8_t expected_kind,
                        EnvelopeHeader* header, std::string* error) {
  auto fail = [&](const char* message) {
    if (error != nullptr) *error = message;
    return false;
  };
  if (data == nullptr || header == nullptr) return fail("null scene input");
  if (size < kSceneHeaderBytes || std::memcmp(data, "SCN1", 4) != 0) {
    return fail("bad scene magic");
  }
  Reader in(data, size);
  if (!in.Skip(4)) return fail("short scene header");
  uint16_t version = 0;
  uint8_t kind = 0;
  if (!in.U16(&version) || !in.U8(&kind) || !in.U32(&header->flags) ||
      !in.U32(&header->revision) || !in.U32(&header->payload_size)) {
    return fail("short scene header");
  }
  if (version != kSceneProtocolVersion) return fail("unsupported scene version");
  if (kind != expected_kind) return fail("unexpected scene kind");
  if (header->payload_size != size - kSceneHeaderBytes) {
    return fail("scene payload length mismatch");
  }
  return true;
}

std::vector<uint8_t> SerializeSceneFrame(const render::SceneFrame& frame) {
  std::vector<uint8_t> payload;
  payload.reserve(kSceneHeaderBytes + 256 + frame.layers.size() * 128 +
                  frame.nodes.size() * 512);
  payload.resize(kSceneHeaderBytes, 0);
  PutU32(&payload, frame.process_id);
  PutU64(&payload, frame.snapshot_id);
  PutU64(&payload, frame.frame_token);
  PutI32(&payload, frame.viewport_width);
  PutI32(&payload, frame.viewport_height);
  PutU32(&payload, static_cast<uint32_t>(frame.layers.size()));
  for (const render::SceneLayer& layer : frame.layers) {
    WriteLayer(&payload, layer);
  }
  PutU32(&payload, static_cast<uint32_t>(frame.nodes.size()));
  for (const render::SceneNode& node : frame.nodes) {
    WriteNode(&payload, node);
  }
  PutU32(&payload, static_cast<uint32_t>(frame.resources.size()));
  for (const render::SceneResource& resource : frame.resources) {
    WriteResource(&payload, resource);
  }
  PatchSceneEnvelope(&payload, kSceneFrameKindFull, frame.revision, 0);
  return payload;
}

bool ValidateSceneFrame(const render::SceneFrame& frame, std::string* error) {
  auto fail = [&](const char* message) {
    if (error != nullptr) *error = message;
    return false;
  };
  if (frame.layers.size() > kSceneMaxLayers) return fail("too many scene layers");
  if (frame.nodes.size() > kSceneMaxNodes) return fail("too many scene nodes");
  if (frame.resources.size() > kSceneMaxResources) {
    return fail("too many scene resources");
  }
  std::unordered_map<uint32_t, const render::SceneLayer*> layers;
  for (const render::SceneLayer& layer : frame.layers) {
    if (!layers.emplace(layer.layer_id, &layer).second) {
      return fail("duplicate scene layer id");
    }
    if (frame.process_id != 0 && layer.window_id == 0) {
      return fail("scene layer window missing");
    }
  }
  std::unordered_map<uint32_t, const render::SceneNode*> nodes;
  nodes.reserve(frame.nodes.size());
  for (const render::SceneNode& node : frame.nodes) {
    if (!nodes.emplace(node.object_id, &node).second) {
      return fail("duplicate scene node id");
    }
  }
  std::unordered_map<uint32_t, const render::SceneResource*> resources;
  resources.reserve(frame.resources.size());
  size_t total_resource_bytes = 0;
  for (const render::SceneResource& resource : frame.resources) {
    if (!resources.emplace(resource.resource_id, &resource).second) {
      return fail("duplicate scene resource id");
    }
    if (frame.process_id != 0 && resource.process_id != frame.process_id) {
      return fail("scene resource process mismatch");
    }
    total_resource_bytes += resource.bytes ? resource.bytes->size() : 0;
    if (total_resource_bytes > kSceneMaxResourceBytes) {
      return fail("scene resources overflow");
    }
  }
  for (const render::SceneLayer& layer : frame.layers) {
    auto root = nodes.find(layer.root_id);
    if (root == nodes.end()) return fail("scene layer root missing");
    if (root->second->layer_id != layer.layer_id) {
      return fail("scene layer root mismatch");
    }
    if (layer.focus_scope != 0 && layers.find(layer.focus_scope) == layers.end()) {
      return fail("scene focus scope missing");
    }
  }
  for (const render::SceneNode& node : frame.nodes) {
    auto layer_at = layers.find(node.layer_id);
    if (layer_at == layers.end()) {
      return fail("scene node layer missing");
    }
    if (frame.process_id != 0) {
      if (node.process_id != frame.process_id) {
        return fail("scene node process mismatch");
      }
      if (node.window_id != layer_at->second->window_id) {
        return fail("scene node window mismatch");
      }
    }
    if (node.parent_id != kNoObject && nodes.find(node.parent_id) == nodes.end()) {
      return fail("scene node parent missing");
    }
    if (node.parent_id != kNoObject) {
      const render::SceneNode* parent = nodes.find(node.parent_id)->second;
      if (node.window_id != 0 && parent->window_id != 0 &&
          node.window_id != parent->window_id) {
        return fail("scene node parent window mismatch");
      }
    }
    if (node.parent_id == node.object_id) return fail("scene node parent cycle");
    if (node.draw_resource_id != 0 &&
        resources.find(node.draw_resource_id) == resources.end()) {
      return fail("scene node draw resource missing");
    }
    if (node.image_resource_id != 0 &&
        resources.find(node.image_resource_id) == resources.end()) {
      return fail("scene node image resource missing");
    }
    if (node.text_span_resource_id != 0 &&
        resources.find(node.text_span_resource_id) == resources.end()) {
      return fail("scene node text resource missing");
    }
    if (node.background_resource_id != 0 &&
        resources.find(node.background_resource_id) == resources.end()) {
      return fail("scene node background resource missing");
    }
    std::unordered_set<uint16_t> seen_keys;
    for (const render::SceneProperty& property : node.properties) {
      if (!seen_keys.insert(property.key).second) {
        return fail("duplicate scene property key");
      }
      uint32_t fixed_length = 0;
      if (!FixedPropertyLength(property.type, &fixed_length)) {
        return fail("bad scene property type");
      }
      if (property.payload.size() > kSceneMaxPropertyBytes) {
        return fail("scene property overflow");
      }
      if (fixed_length != 0 && property.payload.size() != fixed_length) {
        return fail("bad scene property length");
      }
      if (!PropertyKeyTypeMatches(property.key, property.type)) {
        return fail("scene property type mismatch");
      }
      if (property.type == render::ScenePropertyType::kNodeRef) {
        if (nodes.find(ReadU32(property.payload)) == nodes.end()) {
          return fail("scene node reference missing");
        }
      } else if (property.type == render::ScenePropertyType::kResourceRef) {
        const uint32_t resource_id = ReadU32(property.payload);
        if (resource_id != 0 && resources.find(resource_id) == resources.end()) {
          return fail("scene resource reference missing");
        }
      }
    }
  }
  // Detect cycles in the parent chain in linear time.
  std::unordered_map<uint32_t, uint8_t> state;
  for (const render::SceneNode& node : frame.nodes) {
    uint32_t current = node.object_id;
    std::vector<uint32_t> stack;
    while (current != kNoObject) {
      auto known = state.find(current);
      if (known != state.end()) {
        if (known->second == 1) return fail("scene node parent cycle");
        break;
      }
      state[current] = 1;
      stack.push_back(current);
      auto parent = nodes.find(current)->second->parent_id;
      if (parent == kNoObject) {
        current = kNoObject;
        break;
      }
      auto parent_node = nodes.find(parent);
      if (parent_node == nodes.end()) return fail("scene node parent missing");
      current = parent;
    }
    for (uint32_t id : stack) state[id] = 2;
  }
  return true;
}

bool ParseSceneFrame(const uint8_t* data, size_t size,
                     render::SceneFrame* frame, std::string* error) {
  auto fail = [&](const char* message) {
    if (error != nullptr) *error = message;
    return false;
  };
  if (frame == nullptr) return fail("null scene input");
  EnvelopeHeader header;
  if (!ReadEnvelopeHeader(data, size, kSceneFrameKindFull, &header, error)) {
    return false;
  }
  Reader in(data + kSceneHeaderBytes, header.payload_size);
  render::SceneFrame parsed;
  parsed.revision = header.revision;
  if (!in.U32(&parsed.process_id) || !in.U64(&parsed.snapshot_id) ||
      !in.U64(&parsed.frame_token) || !in.I32(&parsed.viewport_width) ||
      !in.I32(&parsed.viewport_height)) {
    return fail("short scene viewport");
  }
  uint32_t count = 0;
  if (!in.U32(&count) || count > kSceneMaxLayers) {
    return fail("bad scene layer count");
  }
  for (uint32_t i = 0; i < count; ++i) {
    render::SceneLayer layer;
    if (!ReadLayer(in, &layer, error)) return false;
    parsed.layers.push_back(layer);
  }
  if (!in.U32(&count) || count > kSceneMaxNodes) {
    return fail("bad scene node count");
  }
  PendingRefs pending;
  for (uint32_t i = 0; i < count; ++i) {
    render::SceneNode node;
    if (!ReadNode(in, &node, &pending, error)) return false;
    parsed.nodes.push_back(std::move(node));
  }
  if (!in.U32(&count) || count > kSceneMaxResources) {
    return fail("bad scene resource count");
  }
  for (uint32_t i = 0; i < count; ++i) {
    render::SceneResource resource;
    if (!ReadResource(in, &resource, error)) return false;
    parsed.resources.push_back(std::move(resource));
  }
  if (in.remaining() != 0) return fail("trailing scene payload");
  for (uint32_t id : pending.node_refs) {
    bool found = false;
    for (const render::SceneNode& node : parsed.nodes) {
      if (node.object_id == id) {
        found = true;
        break;
      }
    }
    if (!found) return fail("scene node reference missing");
  }
  for (uint32_t id : pending.resource_refs) {
    if (id == 0) continue;
    bool found = false;
    for (const render::SceneResource& resource : parsed.resources) {
      if (resource.resource_id == id) {
        found = true;
        break;
      }
    }
    if (!found) return fail("scene resource reference missing");
  }
  if (!ValidateSceneFrame(parsed, error)) return false;
  *frame = std::move(parsed);
  return true;
}

bool ParseScenePatch(const uint8_t* data, size_t size,
                     render::ScenePatch* patch, std::string* error) {
  auto fail = [&](const char* message) {
    if (error != nullptr) *error = message;
    return false;
  };
  if (patch == nullptr) return fail("null scene patch input");
  EnvelopeHeader header;
  if (!ReadEnvelopeHeader(data, size, kSceneFrameKindPatch, &header, error)) {
    return false;
  }
  Reader in(data + kSceneHeaderBytes, header.payload_size);
  render::ScenePatch parsed;
  parsed.revision = header.revision;
  if (!in.U32(&parsed.process_id) || !in.U32(&parsed.base_revision) ||
      !in.U64(&parsed.snapshot_id) || !in.U64(&parsed.frame_token) ||
      !in.I32(&parsed.viewport_width) || !in.I32(&parsed.viewport_height)) {
    return fail("short scene patch viewport");
  }
  for (int32_t& value : parsed.damage) {
    if (!in.I32(&value)) return fail("short scene damage");
  }
  uint32_t count = 0;
  if (!in.U32(&count) || count > kSceneMaxLayers) {
    return fail("bad scene damage count");
  }
  for (uint32_t i = 0; i < count; ++i) {
    std::array<int32_t, 4> rect{};
    for (int32_t& value : rect) {
      if (!in.I32(&value)) return fail("short scene damage");
    }
    parsed.damage_rects.push_back(rect);
  }
  if (!in.U32(&count) || count > kSceneMaxLayers) {
    return fail("bad scene layer count");
  }
  for (uint32_t i = 0; i < count; ++i) {
    render::SceneLayer layer;
    if (!ReadLayer(in, &layer, error)) return false;
    parsed.layers.push_back(layer);
  }
  if (!in.U32(&count) || count > kSceneMaxNodes) {
    return fail("bad scene node count");
  }
  PendingRefs pending;
  for (uint32_t i = 0; i < count; ++i) {
    render::SceneNode node;
    if (!ReadNode(in, &node, &pending, error)) return false;
    parsed.nodes.push_back(std::move(node));
  }
  if (!in.U32(&count) || count > kSceneMaxNodes) {
    return fail("bad scene remove count");
  }
  for (uint32_t i = 0; i < count; ++i) {
    uint32_t id = 0;
    if (!in.U32(&id)) return fail("short scene remove list");
    parsed.removed_object_ids.push_back(id);
  }
  uint32_t resource_count = 0;
  if (!in.U32(&resource_count) || resource_count > kSceneMaxResources) {
    return fail("bad scene resource count");
  }
  for (uint32_t i = 0; i < resource_count; ++i) {
    render::SceneResource resource;
    if (!ReadResource(in, &resource, error)) return false;
    parsed.resources.push_back(std::move(resource));
  }
  if (!in.U32(&count) || count > kSceneMaxResources) {
    return fail("bad scene release count");
  }
  for (uint32_t i = 0; i < count; ++i) {
    uint32_t id = 0;
    if (!in.U32(&id)) return fail("short scene release list");
    parsed.released_resource_ids.push_back(id);
  }
  if (in.remaining() != 0) return fail("trailing scene payload");
  *patch = std::move(parsed);
  return true;
}

render::ScenePatch BuildScenePatch(const render::SceneFrame& base,
                                   const render::SceneFrame& next) {
  render::ScenePatch patch;
  patch.process_id = next.process_id;
  patch.snapshot_id = next.snapshot_id;
  patch.frame_token = next.frame_token;
  patch.base_revision = base.revision;
  patch.revision = next.revision;
  patch.viewport_width = next.viewport_width;
  patch.viewport_height = next.viewport_height;

  // 每帧临时表线程局部复用，避免六张哈希表逐帧重建分配。
  thread_local std::unordered_map<uint32_t, const render::SceneNode*> previous;
  previous.clear();
  previous.reserve(base.nodes.size());
  for (const render::SceneNode& node : base.nodes) {
    previous[node.object_id] = &node;
  }
  thread_local std::unordered_map<uint32_t, const render::SceneNode*> current;
  current.clear();
  current.reserve(next.nodes.size());
  for (const render::SceneNode& node : next.nodes) {
    current[node.object_id] = &node;
    auto old = previous.find(node.object_id);
    if (old == previous.end() || !NodeEqual(*old->second, node)) {
      patch.nodes.push_back(node);
    }
  }
  for (const render::SceneNode& node : base.nodes) {
    if (current.find(node.object_id) == current.end()) {
      patch.removed_object_ids.push_back(node.object_id);
    }
  }
  int32_t damage_left = std::numeric_limits<int32_t>::max();
  int32_t damage_top = std::numeric_limits<int32_t>::max();
  int32_t damage_right = std::numeric_limits<int32_t>::min();
  int32_t damage_bottom = std::numeric_limits<int32_t>::min();
  std::vector<std::array<int32_t, 4>> damage_rects;
  auto include_node = [&](const render::SceneNode& node,
                          const auto& lookup) {
    int32_t left = 0;
    int32_t top = 0;
    const render::SceneNode* current_node = &node;
    for (int depth = 0; current_node != nullptr && depth < 512; ++depth) {
      left += current_node->bounds[0]
              + static_cast<int32_t>(std::lround(current_node->matrix[2]));
      top += current_node->bounds[1]
             + static_cast<int32_t>(std::lround(current_node->matrix[5]));
      if (current_node->parent_id == kNoObject) break;
      auto parent = lookup.find(current_node->parent_id);
      if (parent == lookup.end()) {
        current_node = nullptr;
        break;
      }
      current_node = parent->second;
      // Scene bounds are parent-relative layout boxes. Their screen position
      // also subtracts each scrolling ancestor's current offset; without this
      // a scrolled row's damage lands at its unscrolled content coordinate and
      // the host never repaints the visible region.
      if (current_node->semantic_role == render::SceneSemanticRole::kScrollable) {
        left -= current_node->scroll_offset[0];
        top -= current_node->scroll_offset[1];
      }
    }
    const int32_t width = std::max(0, node.bounds[2] - node.bounds[0]);
    const int32_t height = std::max(0, node.bounds[3] - node.bounds[1]);
    damage_left = std::min(damage_left, left);
    damage_top = std::min(damage_top, top);
    damage_right = std::max(damage_right, left + width);
    damage_bottom = std::max(damage_bottom, top + height);
    if (width > 0 && height > 0) {
      damage_rects.push_back({
          std::clamp(left, 0, next.viewport_width),
          std::clamp(top, 0, next.viewport_height),
          std::clamp(left + width, 0, next.viewport_width),
          std::clamp(top + height, 0, next.viewport_height)});
    }
  };
  for (const render::SceneNode& node : patch.nodes) {
    include_node(node, current);
    auto old = previous.find(node.object_id);
    if (old != previous.end()) include_node(*old->second, previous);
  }
  for (uint32_t removed_id : patch.removed_object_ids) {
    auto old = previous.find(removed_id);
    if (old != previous.end()) include_node(*old->second, previous);
  }

  bool full_damage = patch.nodes.size() > 256 ||
                     patch.removed_object_ids.size() > 128;
  thread_local std::unordered_map<uint32_t, const render::SceneResource*> old_resources;
  old_resources.clear();
  for (const render::SceneResource& resource : base.resources) {
    old_resources[resource.resource_id] = &resource;
  }
  thread_local std::unordered_map<uint32_t, const render::SceneResource*> next_resources;
  next_resources.clear();
  for (const render::SceneResource& resource : next.resources) {
    next_resources[resource.resource_id] = &resource;
    auto old = old_resources.find(resource.resource_id);
    if (old == old_resources.end() || !ResourceEqual(*old->second, resource)) {
      patch.resources.push_back(resource);
      full_damage = true;
    }
  }
  for (const render::SceneResource& resource : base.resources) {
    if (next_resources.find(resource.resource_id) == next_resources.end()) {
      patch.released_resource_ids.push_back(resource.resource_id);
      full_damage = true;
    }
  }
  thread_local std::unordered_map<uint32_t, const render::SceneLayer*> old_layers;
  old_layers.clear();
  for (const render::SceneLayer& layer : base.layers) {
    old_layers[layer.layer_id] = &layer;
  }
  thread_local std::unordered_map<uint32_t, const render::SceneLayer*> new_layers;
  new_layers.clear();
  for (const render::SceneLayer& layer : next.layers) {
    new_layers[layer.layer_id] = &layer;
    auto old = old_layers.find(layer.layer_id);
    if (old == old_layers.end() || !LayerEqual(*old->second, layer)) {
      patch.layers.push_back(layer);
      full_damage = true;
    }
  }
  for (const render::SceneLayer& layer : base.layers) {
    if (new_layers.find(layer.layer_id) == new_layers.end()) {
      full_damage = true;
    }
  }
  if (full_damage) {
    patch.damage[0] = 0;
    patch.damage[1] = 0;
    patch.damage[2] = next.viewport_width;
    patch.damage[3] = next.viewport_height;
    patch.damage_rects.push_back({0, 0, next.viewport_width, next.viewport_height});
  } else if (damage_right > damage_left && damage_bottom > damage_top) {
    patch.damage[0] = std::clamp(damage_left, 0, next.viewport_width);
    patch.damage[1] = std::clamp(damage_top, 0, next.viewport_height);
    patch.damage[2] = std::clamp(damage_right, 0, next.viewport_width);
    patch.damage[3] = std::clamp(damage_bottom, 0, next.viewport_height);
    bool merged = true;
    while (merged) {
      merged = false;
      for (size_t i = 0; i < damage_rects.size() && !merged; ++i) {
        for (size_t j = i + 1; j < damage_rects.size(); ++j) {
          const auto& a = damage_rects[i];
          const auto& b = damage_rects[j];
          if (b[0] > a[2] + 8 || b[2] < a[0] - 8 ||
              b[1] > a[3] + 8 || b[3] < a[1] - 8) {
            continue;
          }
          damage_rects[i] = {
              std::min(a[0], b[0]), std::min(a[1], b[1]),
              std::max(a[2], b[2]), std::max(a[3], b[3])};
          damage_rects.erase(damage_rects.begin() + j);
          merged = true;
          break;
        }
      }
    }
    if (damage_rects.size() > kSceneMaxLayers) {
      patch.damage_rects.push_back(
          {0, 0, next.viewport_width, next.viewport_height});
    } else if (!damage_rects.empty()) {
      patch.damage_rects = std::move(damage_rects);
    }
  }
  return patch;
}

std::vector<uint8_t> SerializeScenePatch(const render::ScenePatch& patch) {
  std::vector<uint8_t> payload;
  payload.reserve(kSceneHeaderBytes + 256 + patch.layers.size() * 128 +
                  patch.nodes.size() * 512);
  payload.resize(kSceneHeaderBytes, 0);
  PutU32(&payload, patch.process_id);
  PutU32(&payload, patch.base_revision);
  PutU64(&payload, patch.snapshot_id);
  PutU64(&payload, patch.frame_token);
  PutI32(&payload, patch.viewport_width);
  PutI32(&payload, patch.viewport_height);
  for (int32_t value : patch.damage) PutI32(&payload, value);
  PutU32(&payload, static_cast<uint32_t>(patch.damage_rects.size()));
  for (const auto& rect : patch.damage_rects) {
    for (int32_t value : rect) PutI32(&payload, value);
  }
  PutU32(&payload, static_cast<uint32_t>(patch.layers.size()));
  for (const render::SceneLayer& layer : patch.layers) {
    WriteLayer(&payload, layer);
  }
  PutU32(&payload, static_cast<uint32_t>(patch.nodes.size()));
  for (const render::SceneNode& node : patch.nodes) {
    WriteNode(&payload, node);
  }
  PutU32(&payload, static_cast<uint32_t>(patch.removed_object_ids.size()));
  for (uint32_t id : patch.removed_object_ids) PutU32(&payload, id);
  PutU32(&payload, static_cast<uint32_t>(patch.resources.size()));
  for (const render::SceneResource& resource : patch.resources) {
    WriteResource(&payload, resource);
  }
  PutU32(&payload, static_cast<uint32_t>(patch.released_resource_ids.size()));
  for (uint32_t id : patch.released_resource_ids) PutU32(&payload, id);
  PatchSceneEnvelope(&payload, kSceneFrameKindPatch, patch.revision, 0);
  return payload;
}

bool ApplyScenePatch(const render::SceneFrame& base,
                     const render::ScenePatch& patch,
                     render::SceneFrame* frame, std::string* error) {
  auto fail = [&](const char* message) {
    if (error != nullptr) *error = message;
    return false;
  };
  if (frame == nullptr) return fail("null patch output");
  if (patch.base_revision != base.revision) {
    return fail("scene patch revision mismatch");
  }
  if (patch.process_id != 0 && base.process_id != 0 &&
      patch.process_id != base.process_id) {
    return fail("scene patch process mismatch");
  }
  {
    std::unordered_set<uint32_t> ids;
    for (const render::SceneNode& node : patch.nodes) {
      if (!ids.insert(node.object_id).second) {
        return fail("duplicate scene patch node id");
      }
    }
    ids.clear();
    for (const render::SceneLayer& layer : patch.layers) {
      if (!ids.insert(layer.layer_id).second) {
        return fail("duplicate scene patch layer id");
      }
    }
    ids.clear();
    for (const render::SceneResource& resource : patch.resources) {
      if (!ids.insert(resource.resource_id).second) {
        return fail("duplicate scene patch resource id");
      }
    }
  }
  render::SceneFrame next;
  next.revision = patch.revision;
  next.process_id = patch.process_id != 0 ? patch.process_id : base.process_id;
  next.snapshot_id = patch.snapshot_id != 0 ? patch.snapshot_id : base.snapshot_id;
  next.frame_token = patch.frame_token != 0 ? patch.frame_token : base.frame_token;
  next.viewport_width = patch.viewport_width;
  next.viewport_height = patch.viewport_height;
  next.layers = base.layers;
  next.nodes = base.nodes;
  next.resources = base.resources;

  if (!patch.removed_object_ids.empty()) {
    std::unordered_map<uint32_t, bool> removed;
    for (uint32_t id : patch.removed_object_ids) removed[id] = true;
    next.nodes.erase(std::remove_if(next.nodes.begin(), next.nodes.end(),
                                    [&](const render::SceneNode& node) {
                                      return removed.find(node.object_id) != removed.end();
                                    }),
                     next.nodes.end());
  }
  std::unordered_map<uint32_t, size_t> node_index;
  for (size_t i = 0; i < next.nodes.size(); ++i) {
    node_index[next.nodes[i].object_id] = i;
  }
  for (const render::SceneNode& node : patch.nodes) {
    auto at = node_index.find(node.object_id);
    if (at == node_index.end()) {
      node_index[node.object_id] = next.nodes.size();
      next.nodes.push_back(node);
    } else {
      next.nodes[at->second] = node;
    }
  }
  {
    std::unordered_map<uint32_t, size_t> layer_index;
    for (size_t i = 0; i < next.layers.size(); ++i) {
      layer_index[next.layers[i].layer_id] = i;
    }
    for (const render::SceneLayer& layer : patch.layers) {
      auto at = layer_index.find(layer.layer_id);
      if (at == layer_index.end()) {
        layer_index[layer.layer_id] = next.layers.size();
        next.layers.push_back(layer);
      } else {
        next.layers[at->second] = layer;
      }
    }
  }

  if (!patch.released_resource_ids.empty()) {
    std::unordered_map<uint32_t, bool> released;
    for (uint32_t id : patch.released_resource_ids) released[id] = true;
    next.resources.erase(
        std::remove_if(next.resources.begin(), next.resources.end(),
                       [&](const render::SceneResource& resource) {
                         return released.find(resource.resource_id) != released.end();
                       }),
        next.resources.end());
  }
  std::unordered_map<uint32_t, size_t> resource_index;
  for (size_t i = 0; i < next.resources.size(); ++i) {
    resource_index[next.resources[i].resource_id] = i;
  }
  for (const render::SceneResource& resource : patch.resources) {
    auto at = resource_index.find(resource.resource_id);
    if (at == resource_index.end()) {
      resource_index[resource.resource_id] = next.resources.size();
      next.resources.push_back(resource);
    } else {
      next.resources[at->second] = resource;
    }
  }
  if (!ValidateSceneFrame(next, error)) return false;
  *frame = std::move(next);
  return true;
}

std::vector<uint8_t> SubmitSceneFrame(render::SceneFrame next) {
  std::lock_guard<std::mutex> lock(g_scene_cache_mu);
  // revision 在进程内单调递增：重基后的全量帧也必须拿到比此前所有帧都新的
  // revision，避免旧队列里残留的 patch 与新基线 revision 撞号。
  next.revision = g_last_scene_revision + 1;
  std::vector<uint8_t> bytes;
  bool layers_removed = false;
  if (g_has_scene_baseline) {
    std::unordered_set<uint32_t> next_layers;
    for (const render::SceneLayer& layer : next.layers) {
      next_layers.insert(layer.layer_id);
    }
    for (const render::SceneLayer& layer : g_last_scene_model->layers) {
      if (next_layers.find(layer.layer_id) == next_layers.end()) {
        layers_removed = true;
        break;
      }
    }
  }
  if (!g_has_scene_baseline || layers_removed) {
    bytes = SerializeSceneFrame(next);
  } else {
    render::ScenePatch patch = BuildScenePatch(*g_last_scene_model, next);
    bytes = SerializeScenePatch(patch);
  }
  g_last_scene_revision = next.revision;
  g_prev_scene_model = g_last_scene_model;
  g_last_scene_model = std::make_shared<const render::SceneFrame>(std::move(next));
  g_has_scene_baseline = true;
  // 被本轮帧移除的资源句柄立即同步清理（保留上一帧模型一帧宽限给宿主渲染），
  // 避免滚动期间旧图字节一直挂在句柄表直到空闲 trim。
  PruneSceneResourceHandlesToCurrentModels();
  return bytes;
}

void CacheSceneFrame(const render::SceneFrame& frame) {
  std::lock_guard<std::mutex> lock(g_scene_cache_mu);
  g_prev_scene_model = g_last_scene_model;
  g_last_scene_model = std::make_shared<const render::SceneFrame>(frame);
  g_last_scene_revision = frame.revision;
  g_has_scene_baseline = true;
  PruneSceneResourceHandlesToCurrentModels();
}

std::shared_ptr<const render::SceneFrame> CopyLastSceneModel() {
  std::lock_guard<std::mutex> lock(g_scene_cache_mu);
  if (!g_has_scene_baseline) return nullptr;
  return g_last_scene_model;
}

std::vector<uint8_t> CopyLastSceneFrame() {
  std::lock_guard<std::mutex> lock(g_scene_cache_mu);
  if (!g_has_scene_baseline || g_last_scene_model == nullptr) return {};
  // 不再常驻上一帧字节副本（整屏光栅内联时单份可达 20MB+）：按需从模型重新
  // 序列化，取回的仍是可独立消费的全量帧。
  return SerializeSceneFrame(*g_last_scene_model);
}

void ResetSceneFrameCache() {
  std::lock_guard<std::mutex> lock(g_scene_cache_mu);
  g_prev_scene_model.reset();
  g_last_scene_model.reset();
  g_has_scene_baseline = false;
  // 保留 g_last_scene_revision：下一个全量帧继续用更大的 revision，
  // 旧基线下的 patch 只会因过期被忽略，不会与新基线产生 revision 歧义。
}

uint32_t LastSceneRevision() {
  std::lock_guard<std::mutex> lock(g_scene_cache_mu);
  return g_last_scene_revision;
}

}  // namespace nestvm::bridge
