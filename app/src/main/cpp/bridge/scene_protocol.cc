#include "bridge/scene_protocol.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>
#include <limits>
#include <mutex>
#include <unordered_map>

namespace dexvm::bridge {
namespace {

constexpr uint8_t kSceneFrameKindFull = 1;
constexpr uint8_t kSceneFrameKindPatch = 2;
constexpr size_t kSceneHeaderBytes = 16;
std::mutex g_scene_cache_mu;
std::vector<uint8_t> g_last_scene_frame;
render::SceneFrame g_last_scene_model;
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
  for (const Prop& prop : node.props) {
    if (prop.key == key) return &prop.value;
  }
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
  return ClassNameEndsWith(node, "EditText") ||
         ClassNameEndsWith(node, "TextInputEditText") ||
         ClassNameEndsWith(node, "AutoCompleteTextView");
}

bool IsPluginView(const ViewNode& node) {
  return ClassNameEndsWith(node, "WebView");
}

bool IsSurfaceView(const ViewNode& node) {
  return ClassNameEndsWith(node, "SurfaceView") ||
         ClassNameEndsWith(node, "TextureView") ||
         ClassNameEndsWith(node, "VideoView");
}

render::SceneAccessibilityRole AccessibilityRoleForView(const ViewNode& node) {
  using render::SceneAccessibilityRole;
  if (IsEditableView(node)) return SceneAccessibilityRole::kEditText;
  if (ClassNameEndsWith(node, "SeekBar")) return SceneAccessibilityRole::kSeekBar;
  if (ClassNameEndsWith(node, "RatingBar")) return SceneAccessibilityRole::kRatingBar;
  if (ClassNameEndsWith(node, "CheckBox")) return SceneAccessibilityRole::kCheckBox;
  if (ClassNameEndsWith(node, "RadioButton")) return SceneAccessibilityRole::kRadioButton;
  if (ClassNameEndsWith(node, "Switch") || ClassNameEndsWith(node, "SwitchCompat")) {
    return SceneAccessibilityRole::kSwitch;
  }
  if (ClassNameEndsWith(node, "Button")) return SceneAccessibilityRole::kButton;
  if (ClassNameEndsWith(node, "ImageView")) return SceneAccessibilityRole::kImage;
  if (ClassNameEndsWith(node, "ProgressBar")) {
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
  return a.object_id == b.object_id && a.node_generation == b.node_generation &&
         a.layer_id == b.layer_id && a.parent_id == b.parent_id &&
         a.child_index == b.child_index && a.guest_view_id == b.guest_view_id &&
         a.guest_surface_id == b.guest_surface_id &&
         a.surface_external_active == b.surface_external_active &&
         a.host_view_id == b.host_view_id &&
         a.kind == b.kind &&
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
         a.icon_tint == b.icon_tint &&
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
         a.subtitle == b.subtitle;
}

bool ResourceEqual(const render::SceneResource& a,
                   const render::SceneResource& b) {
  return a.resource_id == b.resource_id && a.generation == b.generation &&
         a.kind == b.kind && a.bytes == b.bytes;
}

uint32_t FindLayerRoot(
    uint32_t node_id,
    const std::unordered_map<uint32_t, uint32_t>& parents,
    const std::unordered_map<uint32_t, uint32_t>& layer_by_root) {
  uint32_t current = node_id;
  for (size_t depth = 0; depth < 512; ++depth) {
    auto layer = layer_by_root.find(current);
    if (layer != layer_by_root.end()) return layer->second;
    auto parent = parents.find(current);
    if (parent == parents.end() || parent->second == kNoObject) return 0;
    current = parent->second;
  }
  return 0;
}

}  // namespace

render::SceneFrame BuildSceneFrame(const ViewSnapshot& snapshot,
                                   int32_t viewport_width,
                                   int32_t viewport_height) {
  using render::SceneFrame;
  using render::SceneLayer;
  using render::SceneLayerKind;
  using render::SceneAccessibilityCollectionFlags;
  using render::SceneAccessibilityRole;
  using render::SceneCollectionKind;
  using render::SceneNode;
  using render::SceneNodeFlags;
  using render::SceneNodeKind;
  using render::SceneRangeType;
  using render::SceneResource;
  using render::SceneResourceKind;

  SceneFrame frame;
  frame.revision = snapshot.revision;
  frame.viewport_width = std::max(0, viewport_width);
  frame.viewport_height = std::max(0, viewport_height);

  std::unordered_map<uint32_t, uint32_t> parents;
  std::unordered_map<uint32_t, int32_t> child_counts;
  for (const ViewNode& node : snapshot.nodes) {
    parents[node.handle.object_id] = node.parent_id;
    if (node.parent_id != kNoObject) child_counts[node.parent_id]++;
  }

  std::unordered_map<uint32_t, uint32_t> layer_by_root;
  for (const ViewNode& node : snapshot.nodes) {
    if (node.parent_id != kNoObject) continue;
    if (frame.layers.size() >= kSceneMaxLayers) break;
    SceneLayer layer;
    layer.layer_id = node.handle.object_id == 0 ? 1 : node.handle.object_id;
    layer.root_id = node.handle.object_id;
    layer.z_order = static_cast<int32_t>(frame.layers.size());
    const bool popup = FindProp(node, kPropWindowPopupToken) != nullptr;
    const bool dialog = FindProp(node, kPropWindowDim) != nullptr;
    layer.kind = popup ? SceneLayerKind::kPopup
                       : dialog ? SceneLayerKind::kDialog
                                : SceneLayerKind::kApp;
    layer.dim = FloatProp(node, kPropWindowDim, 0.0f);
    layer.flags = FindProp(node, kPropHasClickListener) != nullptr ? 1u : 0u;
    layer_by_root[node.handle.object_id] = layer.layer_id;
    frame.layers.push_back(layer);
  }
  if (frame.layers.empty() && !snapshot.nodes.empty()) {
    SceneLayer layer;
    layer.layer_id = 1;
    layer.root_id = snapshot.nodes.front().handle.object_id;
    layer_by_root[layer.root_id] = layer.layer_id;
    frame.layers.push_back(layer);
  }

  uint32_t next_resource_id = 1;
  for (const ViewNode& view : snapshot.nodes) {
    if (frame.nodes.size() >= kSceneMaxNodes) break;
    SceneNode node;
    node.object_id = view.handle.object_id;
    node.class_name = view.class_name;
    // object_id is stable for the lifetime of a Guest bridge object. A new
    // generation is assigned by the bridge when an identity is recycled.
    node.node_generation = 1;
    node.parent_id = view.parent_id;
    node.child_index = view.child_index;
    node.guest_view_id = view.guest_view_id;
    node.guest_surface_id = IntProp(view, kPropGuestSurfaceObjectId, 0);
    node.surface_external_active =
        IntProp(view, kPropGuestSurfaceExternalActive, 0) != 0;
    node.layer_id = FindLayerRoot(node.object_id, parents, layer_by_root);
    ReadBounds(view, node.bounds);
    BuildMatrix(view, node.matrix);
    const PropValue* overscroll = FindProp(view, kPropOverscroll);
    if (overscroll != nullptr) {
      node.overscroll[0] = overscroll->rect[0];
      node.overscroll[1] = overscroll->rect[1];
    }
    node.alpha = FloatProp(view, kPropAlpha, 1.0f);
    node.elevation = FloatProp(view, kPropElevation, 0.0f);
    node.background_color = ColorProp(view, kPropBackgroundColor);
    node.background_tint = ColorProp(view, kPropBackgroundTint);
    node.text_gravity = IntProp(view, kPropGravity, 0);
    node.icon_tint = static_cast<uint32_t>(IntProp(view, kPropIconTint, 0));
    const int32_t max_lines = IntProp(view, kPropMaxLines, 0x7fffffff);
    node.text_max_lines = max_lines > 0 && max_lines != 0x7fffffff ? max_lines : 0;
    const PropValue* ellipsize = FindProp(view, kPropEllipsize);
    node.text_ellipsize = ellipsize == nullptr ? -1 : ellipsize->i;
    node.text_style = IntProp(view, kPropTextStyle, 0);
    node.letter_spacing = FloatProp(view, kPropLetterSpacing, 0.0f);
  {
    const PropValue* checked_prop = FindProp(view, kPropChecked);
    node.checked = (checked_prop != nullptr && checked_prop->i != 0) ? 1 : 0;
  }
  node.progress = IntProp(view, kPropProgress, 0);
  node.progress_max = IntProp(view, kPropProgressMax, 0);
  node.rating = FloatProp(view, kPropRating, 0.0f);
  node.num_stars = IntProp(view, kPropNumStars, 0);
  // Toolbar 副标题：直装标题下方还有一行小字（当前 section 名），此前整行缺失。
  if (const PropValue* subtitle = FindProp(view, kPropSubtitle)) {
    node.subtitle = subtitle->s;
  }
  node.accent_color = static_cast<uint32_t>(IntProp(view, kPropAccentColor, 0));
    const PropValue* spacing = FindProp(view, kPropLineSpacing);
    if (spacing != nullptr && spacing->bytes.size() >= sizeof(float) * 2) {
      std::memcpy(&node.line_spacing_extra, spacing->bytes.data(), sizeof(float));
      std::memcpy(&node.line_spacing_multiplier,
                  spacing->bytes.data() + sizeof(float), sizeof(float));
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
    const bool editable = IsEditableView(view);
    const bool plugin = IsPluginView(view);
    const bool surface = IsSurfaceView(view);
    // 宿主真 View 只保留输入（IME）与视频/表面节点；其余节点不再导出为宿主 View 节点
    // （宿主不挂载、不由宿主控件绘制），改由宿主画布按节点属性自绘。句柄仍随节点下发，
    // 仅作为宿主侧反射读取文本状态（text/size/color）的来源。
    // TextView 也走 UI 桥：lib 侧只保留文本状态，宿主侧由 createView 物化真实
    // 控件并把文本推过去（否则 guest 的 TextView 只在画布上自绘，桥接不参与）。
    const bool bridged_text = ClassNameEndsWith(view, "TextView");
    // 选择类叶子控件（勾选框/单选/开关/进度条/星级）没有文字就不带 TextView
    // 后缀，此前拿不到宿主句柄、kind 也不是 kHostView，宿主侧物化循环永远
    // 不处理它们 —— 实测 Selection 段只剩文字标签，控件本体完全不画。
    const bool bridged_leaf =
        ClassNameEndsWith(view, "CheckBox") ||
        ClassNameEndsWith(view, "RadioButton") ||
        ClassNameEndsWith(view, "ToggleButton") ||
        ClassNameEndsWith(view, "Switch") ||
        ClassNameEndsWith(view, "SeekBar") ||
        ClassNameEndsWith(view, "RatingBar") ||
        ClassNameEndsWith(view, "CheckedTextView") ||
        ClassNameEndsWith(view, "DatePicker") ||
        // 这三个在 guest 侧是纯状态垫片（无子视图、无自绘）：不给宿主句柄就只能
        // 占着 144/360/660px 的空白高度什么都不画。物化成宿主真控件由平台负责
        // 绘制（NumberPicker 的滚轮、CalendarView 的日历、SearchView 的搜索框）。
        ClassNameEndsWith(view, "NumberPicker") ||
        ClassNameEndsWith(view, "CalendarView") ||
        ClassNameEndsWith(view, "SearchView") ||
        // ProgressBar：直装 Basics 段 Switch 下方有一条主题绿进度条，桥接版此前
        // 是空白——它没进 bridged_leaf，既不是宿主视图、画布上也没有可画内容。
        ClassNameEndsWith(view, "ProgressBar");
    // Button 类：lib 的 android.widget.Button 以 TextView 结尾吗？不 —— 类名是
    // "android.widget.Button"，不以 "TextView" 结尾，所以 bridged_text 不命中，
    // 此前 Button 只被画布当普通文字画：没有 Material 底色/圆角、文字也不居中
    // （实测 Network 段 "Fetch Baidu HTML (OkHttp)" 与 Dialog 段按钮全是裸文字）。
    // 后缀判断同时覆盖 RadioButton/ToggleButton/ImageButton。
    const bool bridged_button = ClassNameEndsWith(view, "Button");
    const bool keep_host_view = editable || surface || node.surface_external_active ||
                                bridged_text || bridged_leaf || bridged_button;
    node.host_view_id =
        static_cast<uint32_t>(IntProp(view, kPropHostViewHandle, 0));
    // VM 侧物化：需要宿主视图（可编辑 / 表面）但还没有宿主句柄时，给一个
    // 合成句柄（0x40000000 | object_id）。宿主侧拿到 kHostView 节点后按类名
    // 走 HostUiBridge.createView 真正物化，并把真实句柄写回节点。
    // 句柄由 object_id 派生，跨帧稳定；真实句柄是小整数，不会与合成段冲突。
    if (keep_host_view && node.host_view_id == 0) {
      node.host_view_id = 0x40000000u | (node.object_id & 0x3FFFFFFFu);
    }
    node.kind = keep_host_view && node.host_view_id != 0 ? SceneNodeKind::kHostView
                : editable ? SceneNodeKind::kEditable
                : plugin ? SceneNodeKind::kPlugin
                : node.surface_external_active ? SceneNodeKind::kSurface
                : surface && surface_pixels != nullptr ? SceneNodeKind::kImage
                : surface ? SceneNodeKind::kSurface
                : IsViewGroup(view) ? SceneNodeKind::kGroup
                : text != nullptr ? SceneNodeKind::kText
                : image != nullptr || encoded != nullptr || surface_pixels != nullptr
                      ? SceneNodeKind::kImage
                                                          : SceneNodeKind::kDraw;
    if (editable) node.flags |= SceneNodeFlags::kSceneNodeEditable;
    if (text != nullptr) {
      node.text = text->s;
      node.text_size = FloatProp(view, kPropTextSize, 0.0f);
      node.text_color = ColorProp(view, kPropTextColor);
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
      auto direct_children = child_counts.find(node.object_id);
      const int32_t item_count = std::max(
          CollectionItemCount(view),
          direct_children == child_counts.end() ? 0 : direct_children->second);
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

    if (draw != nullptr && !draw->bytes.empty() && next_resource_id < kSceneMaxResources) {
      SceneResource resource;
      resource.resource_id = next_resource_id++;
      resource.generation = node.node_generation;
      resource.kind = SceneResourceKind::kDrawStream;
      resource.bytes = draw->bytes;
      node.draw_resource_id = resource.resource_id;
      frame.resources.push_back(std::move(resource));
    }
    const PropValue* background = FindProp(view, kPropBackgroundDrawable);
    if (background != nullptr && !background->bytes.empty() &&
        next_resource_id < kSceneMaxResources) {
      SceneResource resource;
      resource.resource_id = next_resource_id++;
      resource.generation = node.node_generation;
      resource.kind = SceneResourceKind::kDrawableSpec;
      resource.bytes = background->bytes;
      node.background_resource_id = resource.resource_id;
      frame.resources.push_back(std::move(resource));
    }
    const PropValue* spans = FindProp(view, kPropTextSpans);
    if (spans != nullptr && !spans->bytes.empty() &&
        next_resource_id < kSceneMaxResources) {
      SceneResource resource;
      resource.resource_id = next_resource_id++;
      resource.generation = node.node_generation;
      resource.kind = SceneResourceKind::kTextSpans;
      resource.bytes = spans->bytes;
      node.text_span_resource_id = resource.resource_id;
      frame.resources.push_back(std::move(resource));
    }
    const PropValue* image_bytes =
        image != nullptr && !image->bytes.empty() ? image
        : encoded != nullptr && !encoded->bytes.empty() ? encoded
        : surface_pixels != nullptr && !surface_pixels->bytes.empty()
              ? surface_pixels
              : nullptr;
    if (image_bytes != nullptr && next_resource_id < kSceneMaxResources) {
      SceneResource resource;
      resource.resource_id = next_resource_id++;
      resource.generation = node.node_generation;
      resource.kind = image != nullptr || surface_pixels != nullptr
                          ? SceneResourceKind::kImagePixels
                          : SceneResourceKind::kEncodedImage;
      resource.bytes = image_bytes->bytes;
      node.image_resource_id = resource.resource_id;
      frame.resources.push_back(std::move(resource));
    }
    frame.nodes.push_back(std::move(node));
  }
  std::unordered_map<uint32_t, SceneNode*> by_id;
  by_id.reserve(frame.nodes.size());
  for (SceneNode& node : frame.nodes) by_id[node.object_id] = &node;
  for (SceneNode& node : frame.nodes) {
    if (node.parent_id == kNoObject) continue;
    auto parent = by_id.find(node.parent_id);
    if (parent == by_id.end() ||
        parent->second->accessibility_collection_kind ==
            SceneCollectionKind::kNone) {
      continue;
    }
    const SceneNode& collection = *parent->second;
    const int32_t columns = std::max(1, collection.accessibility_collection_columns);
    node.accessibility_collection_row =
        static_cast<int32_t>(node.child_index) / columns;
    node.accessibility_collection_column =
        static_cast<int32_t>(node.child_index) % columns;
    node.accessibility_collection_row_span = 1;
    node.accessibility_collection_column_span = 1;
  }
  return frame;
}

std::vector<uint8_t> SerializeSceneFrame(const render::SceneFrame& frame) {
  std::vector<uint8_t> payload;
  PutI32(&payload, frame.viewport_width);
  PutI32(&payload, frame.viewport_height);
  PutU32(&payload, static_cast<uint32_t>(frame.layers.size()));
  for (const render::SceneLayer& layer : frame.layers) {
    PutU32(&payload, layer.layer_id);
    PutU32(&payload, layer.root_id);
    PutU8(&payload, static_cast<uint8_t>(layer.kind));
    PutU8(&payload, 0);
    PutU16(&payload, 0);
    PutI32(&payload, layer.z_order);
    PutF32(&payload, layer.dim);
    PutU32(&payload, layer.flags);
  }
  PutU32(&payload, static_cast<uint32_t>(frame.nodes.size()));
  for (const render::SceneNode& node : frame.nodes) {
    PutU32(&payload, node.object_id);
    PutU32(&payload, node.node_generation);
    PutU32(&payload, node.layer_id);
    PutU32(&payload, node.parent_id);
    PutU32(&payload, node.child_index);
    PutI32(&payload, node.guest_view_id);
    PutI32(&payload, node.guest_surface_id);
    PutU8(&payload, static_cast<uint8_t>(node.kind));
    PutU8(&payload, node.surface_external_active ? 1 : 0);
    PutU32(&payload, node.host_view_id);
    for (int32_t value : node.bounds) PutI32(&payload, value);
    for (float value : node.matrix) PutF32(&payload, value);
    for (int32_t value : node.clip) PutI32(&payload, value);
    for (int32_t value : node.overscroll) PutI32(&payload, value);
    PutF32(&payload, node.alpha);
    PutF32(&payload, node.elevation);
    PutF32(&payload, node.z_order);
    PutU32(&payload, node.background_color);
    PutU32(&payload, node.flags);
    PutU32(&payload, node.draw_resource_id);
    PutU32(&payload, node.image_resource_id);
    PutU32(&payload, node.background_resource_id);
    PutI32(&payload, node.guest_image_resource);
    PutI32(&payload, node.guest_background_resource);
    PutI32(&payload, node.image_scale_type);
    PutI32(&payload, node.input_type);
    PutU32(&payload, node.background_tint);
    PutI32(&payload, node.text_gravity);
    PutI32(&payload, node.text_max_lines);
    PutI32(&payload, node.text_ellipsize);
    PutI32(&payload, node.text_style);
    PutF32(&payload, node.letter_spacing);
    PutF32(&payload, node.line_spacing_extra);
    PutF32(&payload, node.line_spacing_multiplier);
    PutU8(&payload, node.include_font_padding ? 1 : 0);
    // 原 reserved 字节：承载 Toolbar 导航图标标记（帧长不变）。
    PutU8(&payload, node.has_nav_icon ? 1 : 0);
    for (int i = 0; i < 4; ++i) PutI32(&payload, node.padding[i]);
    // 原 version 占位：低字节承载「Toolbar 有菜单项」标记。
    PutU16(&payload, node.has_menu ? 1 : 0);
    PutU32(&payload, node.text_span_resource_id);
    PutString(&payload, node.text);
    PutF32(&payload, node.text_size);
    PutU32(&payload, node.text_color);
    PutString(&payload, node.content_description);
    // 节点类名：宿主按它物化真实控件（TextView/Switch/…），而不是一律建容器。
    PutString(&payload, node.class_name);
    PutString(&payload, node.subtitle);
    PutU8(&payload, static_cast<uint8_t>(node.accessibility_role));
    PutU8(&payload, node.accessibility_importance);
    PutU8(&payload, node.accessibility_live_region);
    PutU8(&payload, static_cast<uint8_t>(node.accessibility_range_type));
    PutU8(&payload, static_cast<uint8_t>(node.accessibility_collection_kind));
    PutU8(&payload, node.accessibility_collection_selection_mode);
    PutU8(&payload, node.accessibility_collection_flags);
    PutU8(&payload, 0);
    PutF32(&payload, node.accessibility_range_min);
    PutF32(&payload, node.accessibility_range_max);
    PutF32(&payload, node.accessibility_range_current);
    PutI32(&payload, node.accessibility_collection_rows);
    PutI32(&payload, node.accessibility_collection_columns);
    PutI32(&payload, node.accessibility_collection_row);
    PutI32(&payload, node.accessibility_collection_column);
    PutI32(&payload, node.accessibility_collection_row_span);
    PutI32(&payload, node.accessibility_collection_column_span);
    PutU8(&payload, node.checked);
    PutU8(&payload, node.num_stars);
    PutI32(&payload, node.progress);
    PutI32(&payload, node.progress_max);
    PutF32(&payload, node.rating);
    PutU32(&payload, node.accent_color);
    PutU32(&payload, node.icon_tint);
  }
  PutU32(&payload, static_cast<uint32_t>(frame.resources.size()));
  for (const render::SceneResource& resource : frame.resources) {
    PutU32(&payload, resource.resource_id);
    PutU32(&payload, resource.generation);
    PutU8(&payload, static_cast<uint8_t>(resource.kind));
    PutU8(&payload, 0);
    PutU16(&payload, 0);
    PutBytes(&payload, resource.bytes);
  }

  std::vector<uint8_t> out;
  out.reserve(kSceneHeaderBytes + payload.size());
  out.push_back('S');
  out.push_back('C');
  out.push_back('N');
  out.push_back('1');
  PutU16(&out, kSceneProtocolVersion);
  PutU8(&out, kSceneFrameKindFull);
  PutU8(&out, 0);
  PutU32(&out, frame.revision);
  PutU32(&out, static_cast<uint32_t>(payload.size()));
  out.insert(out.end(), payload.begin(), payload.end());
  return out;
}

bool ParseSceneFrame(const uint8_t* data, size_t size,
                     render::SceneFrame* frame, std::string* error) {
  auto fail = [&](const char* message) {
    if (error != nullptr) *error = message;
    return false;
  };
  if (data == nullptr || frame == nullptr) return fail("null scene input");
  if (size < kSceneHeaderBytes ||
      std::memcmp(data, "SCN1", 4) != 0) {
    return fail("bad scene magic");
  }
  Reader header(data, size);
  uint8_t magic[4] = {};
  for (uint8_t& byte : magic) {
    if (!header.U8(&byte)) return fail("short scene header");
  }
  uint16_t version = 0;
  uint8_t kind = 0;
  uint8_t reserved = 0;
  uint32_t revision = 0;
  uint32_t payload_size = 0;
  if (!header.U16(&version) || !header.U8(&kind) || !header.U8(&reserved) ||
      !header.U32(&revision) || !header.U32(&payload_size)) {
    return fail("short scene header");
  }
  if (version != kSceneProtocolVersion || kind != kSceneFrameKindFull) {
    return fail("unsupported scene version");
  }
  if (payload_size > size - kSceneHeaderBytes) return fail("scene payload overflow");
  Reader in(data + kSceneHeaderBytes, payload_size);

  render::SceneFrame parsed;
  parsed.revision = revision;
  if (!in.I32(&parsed.viewport_width) || !in.I32(&parsed.viewport_height)) {
    return fail("short scene viewport");
  }
  uint32_t count = 0;
  if (!in.U32(&count) || count > kSceneMaxLayers) return fail("bad scene layer count");
  for (uint32_t i = 0; i < count; ++i) {
    render::SceneLayer layer;
    uint8_t layer_kind = 0;
    if (!in.U32(&layer.layer_id) || !in.U32(&layer.root_id) ||
        !in.U8(&layer_kind) || !in.U8(&reserved) || !in.U16(&version) ||
        !in.I32(&layer.z_order) || !in.F32(&layer.dim) ||
        !in.U32(&layer.flags)) {
      return fail("short scene layer");
    }
    layer.kind = static_cast<render::SceneLayerKind>(layer_kind);
    parsed.layers.push_back(layer);
  }
  if (!in.U32(&count) || count > kSceneMaxNodes) return fail("bad scene node count");
  for (uint32_t i = 0; i < count; ++i) {
    render::SceneNode node;
    uint8_t node_kind = 0;
    uint8_t surface_external_active = 0;
    uint8_t include_font_padding = 0;
    uint8_t has_nav_icon = 0;
    uint8_t accessibility_role = 0;
    uint8_t accessibility_range_type = 0;
    uint8_t accessibility_collection_kind = 0;
    if (!in.U32(&node.object_id) || !in.U32(&node.node_generation) ||
        !in.U32(&node.layer_id) || !in.U32(&node.parent_id) ||
        !in.U32(&node.child_index) || !in.I32(&node.guest_view_id) ||
        !in.I32(&node.guest_surface_id) ||
        !in.U8(&node_kind) || !in.U8(&surface_external_active) ||
        !in.U32(&node.host_view_id)) {
      return fail("short scene node");
    }
    node.kind = static_cast<render::SceneNodeKind>(node_kind);
    node.surface_external_active = surface_external_active != 0;
    for (int32_t& value : node.bounds) {
      if (!in.I32(&value)) return fail("short scene bounds");
    }
    for (float& value : node.matrix) {
      if (!in.F32(&value)) return fail("short scene matrix");
    }
    for (int32_t& value : node.clip) {
      if (!in.I32(&value)) return fail("short scene clip");
    }
    for (int32_t& value : node.overscroll) {
      if (!in.I32(&value)) return fail("short scene overscroll");
    }
    if (!in.F32(&node.alpha) || !in.F32(&node.elevation) ||
        !in.F32(&node.z_order) || !in.U32(&node.background_color) ||
        !in.U32(&node.flags) || !in.U32(&node.draw_resource_id) ||
        !in.U32(&node.image_resource_id) ||
        !in.U32(&node.background_resource_id) ||
        !in.I32(&node.guest_image_resource) ||
        !in.I32(&node.guest_background_resource) ||
        !in.I32(&node.image_scale_type) || !in.I32(&node.input_type) ||
        !in.U32(&node.background_tint) || !in.I32(&node.text_gravity) ||
        !in.I32(&node.text_max_lines) || !in.I32(&node.text_ellipsize) ||
        !in.I32(&node.text_style) || !in.F32(&node.letter_spacing) ||
        !in.F32(&node.line_spacing_extra) ||
        !in.F32(&node.line_spacing_multiplier) ||
        !in.U8(&include_font_padding) || !in.U8(&has_nav_icon) ||
        !in.I32(&node.padding[0]) || !in.I32(&node.padding[1]) ||
        !in.I32(&node.padding[2]) || !in.I32(&node.padding[3]) ||
        !in.U16(&version) ||
        !in.U32(&node.text_span_resource_id) ||
        !in.String(&node.text) || !in.F32(&node.text_size) ||
        !in.U32(&node.text_color) || !in.String(&node.content_description) ||
        !in.U8(&accessibility_role) || !in.U8(&node.accessibility_importance) ||
        !in.U8(&node.accessibility_live_region) ||
        !in.U8(&accessibility_range_type) ||
        !in.U8(&accessibility_collection_kind) ||
        !in.U8(&node.accessibility_collection_selection_mode) ||
        !in.U8(&node.accessibility_collection_flags) ||
        !in.U8(&reserved) ||
        !in.F32(&node.accessibility_range_min) ||
        !in.F32(&node.accessibility_range_max) ||
        !in.F32(&node.accessibility_range_current) ||
        !in.I32(&node.accessibility_collection_rows) ||
        !in.I32(&node.accessibility_collection_columns) ||
        !in.I32(&node.accessibility_collection_row) ||
        !in.I32(&node.accessibility_collection_column) ||
        !in.I32(&node.accessibility_collection_row_span) ||
        !in.I32(&node.accessibility_collection_column_span)) {
      return fail("short scene node payload");
    }
    if (!in.U8(&node.checked) || !in.U8(&node.num_stars) ||
        !in.I32(&node.progress) || !in.I32(&node.progress_max) ||
        !in.F32(&node.rating) || !in.U32(&node.accent_color) ||
        !in.U32(&node.icon_tint)) {
      return fail("short scene widget state");
    }
    node.include_font_padding = include_font_padding != 0;
    node.has_nav_icon = has_nav_icon != 0;
    node.has_menu = (version & 0x1u) != 0;
    node.accessibility_role =
        static_cast<render::SceneAccessibilityRole>(accessibility_role);
    node.accessibility_range_type =
        static_cast<render::SceneRangeType>(accessibility_range_type);
    node.accessibility_collection_kind =
        static_cast<render::SceneCollectionKind>(accessibility_collection_kind);
    parsed.nodes.push_back(std::move(node));
  }
  if (!in.U32(&count) || count > kSceneMaxResources) {
    return fail("bad scene resource count");
  }
  size_t total_bytes = 0;
  for (uint32_t i = 0; i < count; ++i) {
    render::SceneResource resource;
    uint8_t resource_kind = 0;
    if (!in.U32(&resource.resource_id) || !in.U32(&resource.generation) ||
        !in.U8(&resource_kind) || !in.U8(&reserved) || !in.U16(&version) ||
        !in.Bytes(&resource.bytes, kSceneMaxResourceBytes)) {
      return fail("short scene resource");
    }
    total_bytes += resource.bytes.size();
    if (total_bytes > kSceneMaxResourceBytes) return fail("scene resources overflow");
    resource.kind = static_cast<render::SceneResourceKind>(resource_kind);
    parsed.resources.push_back(std::move(resource));
  }
  if (in.remaining() != 0) return fail("trailing scene payload");
  *frame = std::move(parsed);
  return true;
}

render::ScenePatch BuildScenePatch(const render::SceneFrame& base,
                                   const render::SceneFrame& next) {
  render::ScenePatch patch;
  patch.base_revision = base.revision;
  patch.revision = next.revision;
  patch.viewport_width = next.viewport_width;
  patch.viewport_height = next.viewport_height;
  patch.layers = next.layers;

  std::unordered_map<uint32_t, const render::SceneNode*> previous;
  previous.reserve(base.nodes.size());
  for (const render::SceneNode& node : base.nodes) {
    previous[node.object_id] = &node;
  }
  std::unordered_map<uint32_t, const render::SceneNode*> current;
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
      left += current_node->bounds[0];
      top += current_node->bounds[1];
      if (current_node->parent_id == kNoObject) break;
      auto parent = lookup.find(current_node->parent_id);
      current_node = parent == lookup.end() ? nullptr : parent->second;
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
  std::unordered_map<uint32_t, const render::SceneResource*> old_resources;
  for (const render::SceneResource& resource : base.resources) {
    old_resources[resource.resource_id] = &resource;
  }
  std::unordered_map<uint32_t, const render::SceneResource*> next_resources;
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
  if (base.layers.size() != next.layers.size()) {
    full_damage = true;
  } else {
    for (size_t i = 0; i < base.layers.size(); ++i) {
      const auto& a = base.layers[i];
      const auto& b = next.layers[i];
      if (a.layer_id != b.layer_id || a.root_id != b.root_id ||
          a.kind != b.kind || a.z_order != b.z_order ||
          a.dim != b.dim || a.flags != b.flags) {
        full_damage = true;
        break;
      }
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
  PutU32(&payload, patch.base_revision);
  PutI32(&payload, patch.viewport_width);
  PutI32(&payload, patch.viewport_height);
  for (int32_t value : patch.damage) PutI32(&payload, value);
  PutU32(&payload, static_cast<uint32_t>(patch.damage_rects.size()));
  for (const auto& rect : patch.damage_rects) {
    for (int32_t value : rect) PutI32(&payload, value);
  }

  PutU32(&payload, static_cast<uint32_t>(patch.layers.size()));
  for (const render::SceneLayer& layer : patch.layers) {
    PutU32(&payload, layer.layer_id);
    PutU32(&payload, layer.root_id);
    PutU8(&payload, static_cast<uint8_t>(layer.kind));
    PutU8(&payload, 0);
    PutU16(&payload, 0);
    PutI32(&payload, layer.z_order);
    PutF32(&payload, layer.dim);
    PutU32(&payload, layer.flags);
  }

  PutU32(&payload, static_cast<uint32_t>(patch.nodes.size()));
  for (const render::SceneNode& node : patch.nodes) {
    PutU32(&payload, node.object_id);
    PutU32(&payload, node.node_generation);
    PutU32(&payload, node.layer_id);
    PutU32(&payload, node.parent_id);
    PutU32(&payload, node.child_index);
    PutI32(&payload, node.guest_view_id);
    PutI32(&payload, node.guest_surface_id);
    PutU8(&payload, static_cast<uint8_t>(node.kind));
    PutU8(&payload, node.surface_external_active ? 1 : 0);
    PutU32(&payload, node.host_view_id);
    for (int32_t value : node.bounds) PutI32(&payload, value);
    for (float value : node.matrix) PutF32(&payload, value);
    for (int32_t value : node.clip) PutI32(&payload, value);
    for (int32_t value : node.overscroll) PutI32(&payload, value);
    PutF32(&payload, node.alpha);
    PutF32(&payload, node.elevation);
    PutF32(&payload, node.z_order);
    PutU32(&payload, node.background_color);
    PutU32(&payload, node.flags);
    PutU32(&payload, node.draw_resource_id);
    PutU32(&payload, node.image_resource_id);
    PutU32(&payload, node.background_resource_id);
    PutI32(&payload, node.guest_image_resource);
    PutI32(&payload, node.guest_background_resource);
    PutI32(&payload, node.image_scale_type);
    PutI32(&payload, node.input_type);
    PutU32(&payload, node.background_tint);
    PutI32(&payload, node.text_gravity);
    PutI32(&payload, node.text_max_lines);
    PutI32(&payload, node.text_ellipsize);
    PutI32(&payload, node.text_style);
    PutF32(&payload, node.letter_spacing);
    PutF32(&payload, node.line_spacing_extra);
    PutF32(&payload, node.line_spacing_multiplier);
    PutU8(&payload, node.include_font_padding ? 1 : 0);
    // 原 reserved 字节：承载 Toolbar 导航图标标记（帧长不变）。
    PutU8(&payload, node.has_nav_icon ? 1 : 0);
    for (int i = 0; i < 4; ++i) PutI32(&payload, node.padding[i]);
    // 原 version 占位：低字节承载「Toolbar 有菜单项」标记。
    PutU16(&payload, node.has_menu ? 1 : 0);
    PutU32(&payload, node.text_span_resource_id);
    PutString(&payload, node.text);
    PutF32(&payload, node.text_size);
    PutU32(&payload, node.text_color);
    PutString(&payload, node.content_description);
    // 节点类名：宿主按它物化真实控件（TextView/Switch/…），而不是一律建容器。
    PutString(&payload, node.class_name);
    PutString(&payload, node.subtitle);
    PutU8(&payload, static_cast<uint8_t>(node.accessibility_role));
    PutU8(&payload, node.accessibility_importance);
    PutU8(&payload, node.accessibility_live_region);
    PutU8(&payload, static_cast<uint8_t>(node.accessibility_range_type));
    PutU8(&payload, static_cast<uint8_t>(node.accessibility_collection_kind));
    PutU8(&payload, node.accessibility_collection_selection_mode);
    PutU8(&payload, node.accessibility_collection_flags);
    PutU8(&payload, 0);
    PutF32(&payload, node.accessibility_range_min);
    PutF32(&payload, node.accessibility_range_max);
    PutF32(&payload, node.accessibility_range_current);
    PutI32(&payload, node.accessibility_collection_rows);
    PutI32(&payload, node.accessibility_collection_columns);
    PutI32(&payload, node.accessibility_collection_row);
    PutI32(&payload, node.accessibility_collection_column);
    PutI32(&payload, node.accessibility_collection_row_span);
    PutI32(&payload, node.accessibility_collection_column_span);
    PutU8(&payload, node.checked);
    PutU8(&payload, node.num_stars);
    PutI32(&payload, node.progress);
    PutI32(&payload, node.progress_max);
    PutF32(&payload, node.rating);
    PutU32(&payload, node.accent_color);
    PutU32(&payload, node.icon_tint);
  }
  PutU32(&payload, static_cast<uint32_t>(patch.removed_object_ids.size()));
  for (uint32_t id : patch.removed_object_ids) PutU32(&payload, id);

  PutU32(&payload, static_cast<uint32_t>(patch.resources.size()));
  for (const render::SceneResource& resource : patch.resources) {
    PutU32(&payload, resource.resource_id);
    PutU32(&payload, resource.generation);
    PutU8(&payload, static_cast<uint8_t>(resource.kind));
    PutU8(&payload, 0);
    PutU16(&payload, 0);
    PutBytes(&payload, resource.bytes);
  }
  PutU32(&payload, static_cast<uint32_t>(patch.released_resource_ids.size()));
  for (uint32_t id : patch.released_resource_ids) PutU32(&payload, id);

  std::vector<uint8_t> out;
  out.reserve(kSceneHeaderBytes + payload.size());
  out.push_back('S');
  out.push_back('C');
  out.push_back('N');
  out.push_back('1');
  PutU16(&out, kSceneProtocolVersion);
  PutU8(&out, kSceneFrameKindPatch);
  PutU8(&out, 0);
  PutU32(&out, patch.revision);
  PutU32(&out, static_cast<uint32_t>(payload.size()));
  out.insert(out.end(), payload.begin(), payload.end());
  return out;
}

bool ApplyScenePatch(const render::SceneFrame& base,
                     const render::ScenePatch& patch,
                     render::SceneFrame* frame, std::string* error) {
  auto fail = [&](const char* message) {
    if (error != nullptr) *error = message;
    return false;
  };
  if (frame == nullptr) return fail("null patch output");
  if (patch.base_revision != base.revision) return fail("scene patch revision mismatch");
  render::SceneFrame next;
  next.revision = patch.revision;
  next.viewport_width = patch.viewport_width;
  next.viewport_height = patch.viewport_height;
  next.layers = patch.layers;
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
  for (size_t i = 0; i < next.nodes.size(); ++i) node_index[next.nodes[i].object_id] = i;
  for (const render::SceneNode& node : patch.nodes) {
    auto at = node_index.find(node.object_id);
    if (at == node_index.end()) {
      node_index[node.object_id] = next.nodes.size();
      next.nodes.push_back(node);
    } else {
      next.nodes[at->second] = node;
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
  *frame = std::move(next);
  return true;
}

std::vector<uint8_t> SubmitSceneFrame(const render::SceneFrame& input) {
  std::lock_guard<std::mutex> lock(g_scene_cache_mu);
  render::SceneFrame next = input;
  next.revision = g_has_scene_baseline ? g_last_scene_revision + 1 : 1;
  std::vector<uint8_t> bytes;
  if (!g_has_scene_baseline) {
    bytes = SerializeSceneFrame(next);
  } else {
    bytes = SerializeScenePatch(BuildScenePatch(g_last_scene_model, next));
  }
  g_last_scene_frame = bytes;
  g_last_scene_model = std::move(next);
  g_last_scene_revision = g_last_scene_model.revision;
  g_has_scene_baseline = true;
  return bytes;
}

void CacheSceneFrame(const render::SceneFrame& frame) {
  std::vector<uint8_t> bytes = SerializeSceneFrame(frame);
  std::lock_guard<std::mutex> lock(g_scene_cache_mu);
  g_last_scene_frame = std::move(bytes);
  g_last_scene_model = frame;
  g_last_scene_revision = frame.revision;
  g_has_scene_baseline = true;
}

std::vector<uint8_t> CopyLastSceneFrame() {
  std::lock_guard<std::mutex> lock(g_scene_cache_mu);
  return g_last_scene_frame;
}

void ResetSceneFrameCache() {
  std::lock_guard<std::mutex> lock(g_scene_cache_mu);
  g_last_scene_frame.clear();
  g_last_scene_model = render::SceneFrame();
  g_has_scene_baseline = false;
  g_last_scene_revision = 0;
}

uint32_t LastSceneRevision() {
  std::lock_guard<std::mutex> lock(g_scene_cache_mu);
  return g_last_scene_revision;
}

}  // namespace dexvm::bridge
