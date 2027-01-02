// Guest View tree -> pure ViewSnapshot/SceneFrame and bridge exporter registration.
#include "framework/view_snapshot.h"
#include "runtime_lib/diag_log.h"


#include <algorithm>
#include <atomic>
#include <chrono>
#include <ctime>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <cstdio>
#include <cstdlib>
#include <set>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "framework/render.h"
#include "bridge/bridge.h"
#include "bridge/scene_protocol.h"
#include "bridge/ui_bridge_protocol.h"
#include "classpath/loader_registry.h"
#include "common/text_utf.h"
#include "core/builtins_api/common.h"
#include "core/bitmap_pixels.h"
#include "core/builtins_api/system.h"
#include "core/builtins_api/unsafe.h"
#include "core/interpreter.h"
#include "core/object_access.h"
#include "core/virtual_invoke.h"
#include "framework/intrinsics/framework_builtins.h"
#include "framework/intrinsics/framework_dialog.h"
#include "framework/view_root_runtime.h"
#include "framework/input/ui_bridge_input.h"
#include "memory/heap.h"

#if defined(__ANDROID__)
#include <android/imagedecoder.h>
#include <android/log.h>
#include <sys/system_properties.h>
#endif

namespace nestvm::framework {
using namespace nestvm::bridge;

namespace {
using nestvm::common::Utf16ToUtf8;
using nestvm::common::Utf8ToUtf16;
using nestvm::runtime::VMState;
using nestvm::runtime::ObjHeader;
using nestvm::runtime::VArray;
using nestvm::runtime::VClass;
using nestvm::runtime::VField;
using nestvm::runtime::VObject;
using nestvm::runtime::VString;
using namespace nestvm::runtime::object_access;
using bridge::ViewSnapshot;
using bridge::ViewSnapshotBuilder;
using bridge::ViewNode;
using bridge::Prop;
using bridge::PropKey;
using bridge::PropValue;
using bridge::kNoObject;

// 导出侧读 guest View 状态：状态归 guest Java（§9.6），C++ 不再持有副本。
const nestvm::runtime::VirtualCallPolicy kGuestRead = {
    false, nestvm::runtime::VirtualCallFailure::kReturnFalse};

bool GuestViewBool(nestvm::runtime::VMState& state, nestvm::runtime::VObject* view,
                   const char* name, bool fallback) {
  nestvm::runtime::Value out{};
  if (!nestvm::runtime::InvokeVirtualByName(state, view, name, {}, "Z", nullptr,
                                          0, &out, kGuestRead)) {
    return fallback;
  }
  return out.i != 0;
}

int GuestViewInt(nestvm::runtime::VMState& state, nestvm::runtime::VObject* view,
                 const char* name, int fallback) {
  nestvm::runtime::Value out{};
  if (!nestvm::runtime::InvokeVirtualByName(state, view, name, {}, "I", nullptr,
                                          0, &out, kGuestRead)) {
    return fallback;
  }
  return out.i;
}

float GuestViewFloat(nestvm::runtime::VMState& state, nestvm::runtime::VObject* view,
                     const char* name, float fallback) {
  nestvm::runtime::Value out{};
  if (!nestvm::runtime::InvokeVirtualByName(state, view, name, {}, "F", nullptr,
                                          0, &out, kGuestRead)) {
    return fallback;
  }
  return out.f;
}

nestvm::runtime::ObjHeader* GuestViewRef(nestvm::runtime::VMState& state,
                        nestvm::runtime::VObject* view, const char* name,
                        const char* ret) {
  nestvm::runtime::Value out{};
  if (!nestvm::runtime::InvokeVirtualByName(state, view, name, {}, ret, nullptr, 0,
                                          &out, kGuestRead)) {
    return nullptr;
  }
  return out.ref;
}

// 每类一次解析的 getter 字段偏移由 ui_bridge_protocol.cc 里的类信息缓存
// 提供（见 QuickClassInfo）；未覆盖 View 基类实现的 getter 直接读字段，
// 被子类覆盖则退回真实虚调用。


bool ViewTreeLoggingEnabled() {
#if defined(__ANDROID__)
  char value[PROP_VALUE_MAX] = {};
  return __system_property_get("debug.nestvm.viewtree", value) > 0
      && std::strcmp(value, "1") == 0;
#else
  return false;
#endif
}

using nestvm::runtime::VMState;
using nestvm::runtime::ObjHeader;
using nestvm::runtime::VArray;
using nestvm::runtime::VClass;
using nestvm::runtime::VField;
using nestvm::runtime::VObject;
using nestvm::runtime::VString;
using namespace nestvm::runtime::object_access;
using bridge::ViewSnapshot;
using bridge::ViewSnapshotBuilder;
using bridge::ViewNode;
using bridge::Prop;
using bridge::PropKey;
using bridge::PropValue;
using bridge::kNoObject;

// 视图类元信息缓存：快照导出每帧要对每个节点判定 ViewGroup/ImageView/
// ScrollView 等继承事实、布局种类，并读取若干 View 状态 getter。这些事实
// 只取决于 VClass（类定义后不变），这里按类缓存一次，替代每帧几十次沿
// 父类链的 std::string 比较。
struct QuickClassInfo {
  VClass* klass = nullptr;
  std::string desc;  // 校验缓存命中（VClass 地址可能被复用）
  int32_t off_enabled = -1;
  int32_t off_selected = -1;
  int32_t off_activated = -1;
  int32_t off_rotation = -1;
  int32_t off_important_for_accessibility = -1;
  int32_t off_accessibility_live_region = -1;
  int32_t off_fits_system_windows = -1;
  int32_t off_background = -1;
  int32_t off_focusable = -1;
  int32_t off_focused = -1;
  int32_t off_focused_by_default = -1;
  int32_t off_clickable = -1;
  int32_t off_long_clickable = -1;
  int32_t off_on_click_listener = -1;
  int32_t off_on_long_click_listener = -1;
  int32_t off_on_item_click_listener = -1;
  int32_t off_navigation_click_listener = -1;
  int32_t off_typeface = -1;
  int32_t off_text = -1;
  bool background_overridden = false;
  bool is_compound_button = false;
  int8_t layout_kind = 0;
  uint8_t scroll_hint = 0;
  bool is_view_group = false;
  bool is_image_view = false;
  bool is_web_view = false;
  bool is_search_view = false;
  bool is_text_clock = false;
  bool is_text_view = false;
  bool is_toolbar = false;
  bool is_view_animator = false;
  bool is_surface_view = false;
  bool is_grid_layout = false;
  bool is_stack_view = false;
  bool is_edit_text_like = false;
  bool is_seek_bar = false;
  bool is_progress_bar = false;
  bool is_rating_bar = false;
};

// 判定 Android 框架 View 的无参 getter 在 receiver 类上是否仍解析到
// android.view.View 的基类实现；是则返回对应字段偏移（读字段与执行
// View.java 的 getter 字节码语义一致），被子类覆盖则返回 false 走真实
// 虚调用，保持多态语义。
bool BaseViewGetterFieldOffset(VClass* klass, const char* method_name,
                               const char* return_type, const char* field_name,
                               int32_t* out_offset) {
  for (VClass* k = klass; k != nullptr; k = k->super_class) {
    bool found = false;
    for (const auto& m : k->virtual_methods) {
      if (!m.param_types.empty()) continue;
      if (m.name != method_name) continue;
      if (m.return_type != return_type) continue;
      found = true;
      break;
    }
    if (!found) continue;
    if (k->descriptor != "Landroid/view/View;") return false;
    // 必须取声明类 View 上的字段：子类可能声明同名私有字段遮蔽基类字段
    // （如 AJX Image 自己维护私有 mRotation 用于 draw 旋转，而非 View 变换）。
    VField* f = FindInstanceFieldLit(k, field_name);
    if (f == nullptr) return false;
    *out_offset = static_cast<int32_t>(f->offset);
    return true;
  }
  return false;
}

QuickClassInfo& ClassInfoFor(VClass* klass) {
  // 缓存表按线程懒分配在堆上：避免 245KB 的 thread_local 数组进入动态
  // TLS 段模板（dlopen 库每个新线程都要零拷贝整段 TLS）。
  constexpr size_t kSlots = 512;
  static thread_local QuickClassInfo* cache = nullptr;
  if (cache == nullptr) cache = new QuickClassInfo[kSlots];
  uint64_t h = (reinterpret_cast<uintptr_t>(klass) >> 4) * 11400714819323198485ull;
  QuickClassInfo& slot = cache[((h >> 32) ^ (h >> 47) ^ (h >> 55)) & (kSlots - 1)];
  if (slot.klass == klass && klass != nullptr && slot.desc == klass->descriptor) return slot;
  QuickClassInfo fresh;
  fresh.klass = klass;
  if (klass != nullptr) fresh.desc = klass->descriptor;
  if (klass != nullptr) {
    bool horizontal = false;
    bool vertical = false;
    for (VClass* k = klass; k != nullptr; k = k->super_class) {
      const std::string& d = k->descriptor;
      if (d == "Landroid/view/ViewGroup;") fresh.is_view_group = true;
      if (d == "Landroid/widget/ImageView;") fresh.is_image_view = true;
      if (d == "Landroid/webkit/WebView;") fresh.is_web_view = true;
      if (d == "Landroid/widget/SearchView;") fresh.is_search_view = true;
      if (d == "Landroid/widget/TextClock;") fresh.is_text_clock = true;
      if (d == "Landroid/widget/TextView;") fresh.is_text_view = true;
      if (d == "Landroid/widget/Toolbar;" ||
          d == "Landroidx/appcompat/widget/Toolbar;") {
        fresh.is_toolbar = true;
      }
      if (d == "Landroid/widget/ViewAnimator;") fresh.is_view_animator = true;
      if (d == "Landroid/view/SurfaceView;" || d == "Landroid/view/TextureView;") {
        fresh.is_surface_view = true;
      }
      if (d == "Landroid/widget/GridLayout;") fresh.is_grid_layout = true;
      if (d == "Landroid/widget/StackView;") fresh.is_stack_view = true;
      if (d == "Landroid/widget/CompoundButton;") fresh.is_compound_button = true;
      if (d == "Landroid/widget/EditText;" ||
          d == "Landroid/widget/AutoCompleteTextView;") {
        fresh.is_edit_text_like = true;
      }
      if (d == "Landroid/widget/SeekBar;") fresh.is_seek_bar = true;
      if (d == "Landroid/widget/ProgressBar;") fresh.is_progress_bar = true;
      if (d == "Landroid/widget/RatingBar;") fresh.is_rating_bar = true;
      if (fresh.layout_kind == 0) {
        if (d == "Landroid/widget/LinearLayout;" ||
            d == "Landroidx/appcompat/widget/LinearLayoutCompat;") {
          fresh.layout_kind = 1;
        } else if (d == "Landroid/widget/FrameLayout;") {
          fresh.layout_kind = 2;
        } else if (d == "Landroid/widget/RelativeLayout;") {
          fresh.layout_kind = 3;
        } else if (d == "Landroid/widget/ScrollView;" ||
                   d == "Landroid/widget/HorizontalScrollView;") {
          fresh.layout_kind = 4;
        }
      }
      if (d.find("HorizontalScrollView") != std::string::npos ||
          d.find("HorizontalListView") != std::string::npos ||
          d.find("HorizontalGridView") != std::string::npos) {
        horizontal = true;
      }
      if (d.find("ScrollView") != std::string::npos ||
          d.find("ListView") != std::string::npos ||
          d.find("GridView") != std::string::npos ||
          d.find("RecyclerView") != std::string::npos ||
          d.find("NestedScrollView") != std::string::npos) {
        vertical = true;
      }
    }
    fresh.scroll_hint = horizontal ? 1 : (vertical ? 2 : 0);
    BaseViewGetterFieldOffset(klass, "isEnabled", "Z", "mEnabled", &fresh.off_enabled);
    BaseViewGetterFieldOffset(klass, "isSelected", "Z", "mSelected", &fresh.off_selected);
    BaseViewGetterFieldOffset(klass, "isActivated", "Z", "mActivated", &fresh.off_activated);
    BaseViewGetterFieldOffset(klass, "getRotation", "F", "mRotation", &fresh.off_rotation);
    BaseViewGetterFieldOffset(klass, "getImportantForAccessibility", "I",
                              "mImportantForAccessibility",
                              &fresh.off_important_for_accessibility);
    BaseViewGetterFieldOffset(klass, "getAccessibilityLiveRegion", "I",
                              "mAccessibilityLiveRegion",
                              &fresh.off_accessibility_live_region);
    BaseViewGetterFieldOffset(klass, "getFitsSystemWindows", "Z", "mFitsSystemWindows",
                              &fresh.off_fits_system_windows);
    // View.getBackground 快路径：mBackground 非空时等价返回字段；为空时仍走
    // 真实 guest 方法（runtime-lib 会按 mBackgroundColor 补建 ColorDrawable
    // 并缓存回字段，保持非 null 契约）。被子类覆盖则保持虚调用。
    for (VClass* k = klass; k != nullptr; k = k->super_class) {
      bool declares = false;
      for (const auto& m : k->virtual_methods) {
        if (!m.param_types.empty() || m.name != "getBackground" ||
            m.return_type != "Landroid/graphics/drawable/Drawable;") continue;
        declares = true;
        break;
      }
      if (!declares) continue;
      if (k->descriptor != "Landroid/view/View;") {
        fresh.background_overridden = true;
      } else if (VField* f = FindInstanceFieldLit(k, "mBackground")) {
        fresh.off_background = static_cast<int32_t>(f->offset);
      }
      break;
    }
    auto field_off = [&](const char* name) {
      VField* f = FindInstanceFieldLit(klass, name);
      return f != nullptr ? static_cast<int32_t>(f->offset) : -1;
    };
    fresh.off_focusable = field_off("mFocusable");
    fresh.off_focused = field_off("mFocused");
    fresh.off_focused_by_default = field_off("mFocusedByDefault");
    fresh.off_clickable = field_off("mClickable");
    fresh.off_long_clickable = field_off("mLongClickable");
    fresh.off_on_click_listener = field_off("mOnClickListener");
    fresh.off_on_long_click_listener = field_off("mOnLongClickListener");
    fresh.off_on_item_click_listener = field_off("mOnItemClickListener");
    fresh.off_navigation_click_listener = field_off("mNavigationClickListener");
    fresh.off_typeface = field_off("mTypeface");
    fresh.off_text = field_off("mText");
  }
  slot = fresh;
  return slot;
}

// 真正的可滚动容器判定要走 guest 类继承链：ZHTabLayout 等自定义类的
// simple name 不含 ScrollView，但父类是 HorizontalScrollView。
static int32_t ScrollAxisHintForView(VObject* view) {
  if (view == nullptr || view->klass == nullptr) return 0;
  return ClassInfoFor(view->klass).scroll_hint;
}

// ---- 字段槽读取（8 字节槽；同 framework/intrinsics/framework_view.cc 约定）----

VField* FindField(VClass* klass, const char* name) {
  // 名字均为字面量：走指针对缓存的快速路径（不重复哈希/比较字符串）。
  return nestvm::runtime::object_access::FindInstanceFieldLit(klass, name);
}

int32_t LocalGetIField(VObject* o, uint32_t off) {
  return nestvm::runtime::object_access::GetIField(o, off);
}

float LocalGetFField(VObject* o, uint32_t off) {
  return nestvm::runtime::object_access::GetFField(o, off);
}

// 容器布局语义（宿主 fallback measure/layout 的类事实）：按真实父类链判定，
// 不用类名后缀猜（FeedSearchView 等自定义容器名不含 Frame/Linear）。
int32_t LayoutKindOf(VObject* view) {
  if (view == nullptr || view->klass == nullptr) return 0;
  return ClassInfoFor(view->klass).layout_kind;
}

bool IsViewGroupInstance(VObject* view) {
  if (view == nullptr || view->klass == nullptr) return false;
  return ClassInfoFor(view->klass).is_view_group;
}

bool IsImageViewInstance(VObject* view) {
  if (view == nullptr || view->klass == nullptr) return false;
  return ClassInfoFor(view->klass).is_image_view;
}

bool IsWebViewInstance(VObject* view) {
  if (view == nullptr || view->klass == nullptr) return false;
  return ClassInfoFor(view->klass).is_web_view;
}

bool IsSearchViewInstance(VObject* view) {
  if (view == nullptr || view->klass == nullptr) return false;
  return ClassInfoFor(view->klass).is_search_view;
}

bool IsSeekBarInstance(VObject* view) {
  if (view == nullptr || view->klass == nullptr) return false;
  return ClassInfoFor(view->klass).is_seek_bar;
}

bool IsProgressBarInstance(VObject* view) {
  if (view == nullptr || view->klass == nullptr) return false;
  return ClassInfoFor(view->klass).is_progress_bar;
}

bool IsRatingBarInstance(VObject* view) {
  if (view == nullptr || view->klass == nullptr) return false;
  return ClassInfoFor(view->klass).is_rating_bar;
}

int32_t ViewI(VObject* v, const char* name) {
  VField* f = FindField(v->klass, name);
  return f != nullptr ? LocalGetIField(v, f->offset) : 0;
}

std::string GuestApkPath(nestvm::runtime::ClassLinker* linker) {
  if (linker == nullptr) return {};
  // 正序第一个 .apk = base APK；split APK 追加在 resource_zips 末尾，
  // 不能作为主资源表（AOSP AssetManager 以 base 为首枚 asset path）。
  auto scan = [](classpath::LoaderState* loader) -> std::string {
    if (loader == nullptr) return {};
    for (const std::string& z : loader->resource_zips) {
      if (z.size() >= 4 && z.compare(z.size() - 4, 4, ".apk") == 0) return z;
    }
    return {};
  };
  return scan(linker->loaders().default_app());
}

float ViewF(VObject* v, const char* name) {
  VField* f = FindField(v->klass, name);
  return f != nullptr ? LocalGetFField(v, f->offset) : 0.0f;
}

ObjHeader* ViewRef(VObject* v, const char* name) {
  VField* f = FindField(v->klass, name);
  return f != nullptr ? GetRefField(v, f->offset) : nullptr;
}

int32_t ArrayI(VArray* a, int32_t index) {
  if (a == nullptr || index < 0 || index >= a->length) return 0;
  return static_cast<int32_t>(a->load_raw(index));
}

uint8_t ArrayU8(VArray* a, int32_t index) {
  if (a == nullptr || index < 0 || index >= a->length) return 0;
  return static_cast<uint8_t>(a->load_raw(index));
}

float ArrayF(VArray* a, int32_t index) {
  if (a == nullptr || index < 0 || index >= a->length) return 0.0f;
  uint32_t bits = static_cast<uint32_t>(a->load_raw(index));
  float v = 0.0f;
  std::memcpy(&v, &bits, sizeof(v));
  return v;
}

void PutU8(std::vector<uint8_t>* out, uint8_t value) { out->push_back(value); }

void PutI32(std::vector<uint8_t>* out, int32_t value) {
  size_t at = out->size();
  out->resize(at + sizeof(value));
  std::memcpy(out->data() + at, &value, sizeof(value));
}

void PutF32(std::vector<uint8_t>* out, float value) {
  size_t at = out->size();
  out->resize(at + sizeof(value));
  std::memcpy(out->data() + at, &value, sizeof(value));
}

int32_t EnumOrdinal(ObjHeader* value) {
  if (value == nullptr || value->klass == nullptr) return 0;
  VField* f = FindField(value->klass, "ordinal");
  return f != nullptr ? LocalGetIField(reinterpret_cast<VObject*>(value), f->offset) : 0;
}

// 解析 Drawable 当前生效的 guest 资源 id：StateListDrawable 先按 AOSP
// 状态选择语义取 current（mCurrentDrawable 或 mDrawables[mCurrentIndex]），
// 位图像素快照（定义在文件后段；Drawable/BitmapDrawable 背景编码会复用）。

static void DownsampleArgbBox(const uint8_t* src, int32_t sw, int32_t sh,
                              uint8_t* dst, int32_t dw, int32_t dh);

std::shared_ptr<const std::vector<uint8_t>> EncodeBitmapPixels(
    ObjHeader* bitmap_ref);
std::shared_ptr<const std::vector<uint8_t>> EncodeImagePixelsForBounds(
    ObjHeader* bitmap_ref, int32_t target_width, int32_t target_height);
// 位图 Drawable 的整份规格（[kind=5][w][h][pixels]）按位图身份跨帧复用。
std::shared_ptr<const std::vector<uint8_t>> EncodeBitmapDrawableSpec(
    ObjHeader* bitmap_ref, int32_t target_width = 0, int32_t target_height = 0);
// 规格下发口径：首次整份、之后只发 [kind=6][id] 句柄（定义在
// EncodeDrawableSpecShared 之前的句柄表处）。
std::shared_ptr<const std::vector<uint8_t>> SpecForEmission(
    const std::shared_ptr<const std::vector<uint8_t>>& full);

// 通用位图 Drawable 兜底：在 Drawable 本体及其父类字段里寻找直接持有的
// android.graphics.Bitmap。AOSP BitmapDrawable/NinePatchDrawable 以及各类
// 自定义包装 Drawable（如 ShapeDrawable 子类、AImage 图片壳）通常把解码后
// 的位图直接存成 Bitmap 字段；宿主按真实像素投影，不再依赖具体子类名。
ObjHeader* FindDirectBitmapInDrawable(ObjHeader* drawable) {
  if (drawable == nullptr || drawable->klass == nullptr) return nullptr;
  VObject* obj = reinterpret_cast<VObject*>(drawable);
  for (VClass* k = obj->klass; k != nullptr; k = k->super_class) {
    for (const VField& f : k->instance_fields) {
      if (f.is_static || f.type_descriptor != "Landroid/graphics/Bitmap;") {
        continue;
      }
      ObjHeader* ref = GetRefField(obj, f.offset);
      if (ref != nullptr && ref->klass != nullptr &&
          ref->klass->descriptor == "Landroid/graphics/Bitmap;") {
        return ref;
      }
    }
  }
  return nullptr;
}

// 再让 ResolveGuestDrawableResource 在对象图中找已登记资源（如
// VectorDrawableCompat 占位）。避免直接把整个状态列表交给图遍历时
// 命中非当前分支。
uint32_t ResolveCurrentDrawableResource(ObjHeader* drawable) {
  if (drawable == nullptr || drawable->klass == nullptr) return 0;
  VObject* d = reinterpret_cast<VObject*>(drawable);
  const std::string& desc = d->klass->descriptor;
  if (desc == "Landroid/graphics/drawable/StateListDrawable;") {
    ObjHeader* current = ViewRef(d, "mCurrentDrawable");
    if (current == nullptr) {
      int32_t index = ViewI(d, "mCurrentIndex");
      VArray* data = reinterpret_cast<VArray*>(ViewRef(d, "mDrawables"));
      if (data != nullptr && data->length > 0) {
        if (index < 0 || index >= data->length) index = data->length - 1;
        std::memcpy(&current, data->data() + static_cast<size_t>(index) * 8,
                    sizeof(current));
      }
    }
    return ResolveCurrentDrawableResource(current);
  }
  return nestvm::runtime::ResolveGuestDrawableResource(d);
}

uint64_t CustomDrawableStateSignature(ObjHeader* drawable) {
  VObject* d = reinterpret_cast<VObject*>(drawable);
  uint64_t h = 1469598103934665603ull;
  auto mix = [&](uint64_t v) {
    h ^= v;
    h *= 1099511628211ull;
  };
  mix(static_cast<uint64_t>(ViewI(d, "mAlpha")));
  mix(static_cast<uint64_t>(ViewI(d, "mLevel")));
  mix(static_cast<uint64_t>(ViewI(d, "mTintColor")));
  mix(static_cast<uint64_t>(ViewI(d, "mColorFilterColor")));
  mix(static_cast<uint64_t>(ViewI(d, "mContentGeneration")));
  mix(static_cast<uint64_t>(ViewI(d, "mInstanceId")));
  VArray* states = reinterpret_cast<VArray*>(ViewRef(d, "mStateSet"));
  if (states != nullptr) {
    mix(static_cast<uint64_t>(states->length));
    for (int32_t i = 0; i < states->length && i < 16; i++) {
      mix(static_cast<uint64_t>(ArrayI(states, i)));
    }
  }
  return h;
}

// 光栅规格缓存键：Drawable 身份 + 会话代 + 目标尺寸 + 状态签名（与像素内容
// 一一对应）。缓存弱引用持有整份规格（[kind=5][w][h][pixels]）：强引用只在
// 当前帧 Scene 模型里，模型换帧即自然失效——内存由"当前帧真正在用的光栅"决定，
// 不再有"上限 128 条、每条整屏像素常驻"的隐性上限。
struct RasterKey {
  ObjHeader* drawable;
  uint64_t session;
  int32_t width;
  int32_t height;
  uint64_t sig;
};
struct RasterKeyHash {
  size_t operator()(const RasterKey& k) const {
    uint64_t x = reinterpret_cast<uintptr_t>(k.drawable) >> 4;
    x ^= static_cast<uint64_t>(k.session) * 0x9e3779b97f4a7c15ull;
    x ^= (static_cast<uint64_t>(k.width) << 32) ^ static_cast<uint32_t>(k.height);
    x ^= k.sig;
    x ^= x >> 33;
    x *= 0xff51afd7ed558ccdull;
    x ^= x >> 33;
    return static_cast<size_t>(x);
  }
};
struct RasterKeyEq {
  bool operator()(const RasterKey& a, const RasterKey& b) const {
    return a.drawable == b.drawable && a.session == b.session &&
           a.width == b.width && a.height == b.height && a.sig == b.sig;
  }
};
struct RasterSpecEntry {
  // 强引用缓存：自定义 Drawable 光栅化结果在连续 Scene 帧之间复用。
  // 之前只持 weak_ptr，Scene 模型一换帧就失效，导致 1080x2337 整屏背景
  // 每帧重新 guest 光栅化 + memcpy 10MB + 新缓冲指针无法命中句柄表，
  // 每 150ms 重发 17MB、宿主重解码 10MB 位图，主线程阻塞 30~100ms。
  std::shared_ptr<const std::vector<uint8_t>> spec;
  uint64_t last_use = 0;
  bool negative = false;
};
std::mutex g_raster_spec_mu;
std::unordered_map<RasterKey, RasterSpecEntry, RasterKeyHash, RasterKeyEq>
    g_raster_spec_cache;
size_t g_raster_spec_bytes = 0;
uint64_t g_raster_spec_clock = 0;
// 只缓存最近仍在活跃使用的少量规格；超过字节上限按 LRU 淘汰，内存有界。
constexpr size_t kRasterSpecCacheMaxBytes = 24u << 20;
constexpr size_t kRasterSpecCacheMaxEntries = 256;
// 弱引用索引：强缓存 LRU 淘汰后，只要句柄表/当前帧还持有同一规格，下一次
// 同 key 查询可直接复活共享缓冲，避免“再光栅化一份整屏像素”导致同内容双份驻留。
std::unordered_map<RasterKey, std::weak_ptr<const std::vector<uint8_t>>,
                   RasterKeyHash, RasterKeyEq>
    g_raster_spec_weak;

void StoreRasterSpecLocked(const RasterKey& key,
                           std::shared_ptr<const std::vector<uint8_t>> spec,
                           bool negative) {
  const size_t new_bytes = spec != nullptr ? spec->size() : 0;
  auto old = g_raster_spec_cache.find(key);
  if (old != g_raster_spec_cache.end()) {
    if (!old->second.negative) {
      const size_t old_bytes =
          old->second.spec != nullptr ? old->second.spec->size() : 0;
      g_raster_spec_bytes =
          g_raster_spec_bytes > old_bytes ? g_raster_spec_bytes - old_bytes : 0;
    }
    g_raster_spec_cache.erase(old);
  }
  bool cache_entry = true;
  if (spec != nullptr) {
    if (new_bytes > kRasterSpecCacheMaxBytes) cache_entry = false;
  }
  while (cache_entry &&
         (g_raster_spec_bytes + new_bytes > kRasterSpecCacheMaxBytes ||
          g_raster_spec_cache.size() >= kRasterSpecCacheMaxEntries)) {
    auto victim = g_raster_spec_cache.end();
    uint64_t oldest = UINT64_MAX;
    for (auto it = g_raster_spec_cache.begin();
         it != g_raster_spec_cache.end(); ++it) {
      if (it->second.last_use < oldest) {
        oldest = it->second.last_use;
        victim = it;
      }
    }
    if (victim == g_raster_spec_cache.end()) break;
    if (!victim->second.negative && victim->second.spec != nullptr) {
      const size_t victim_bytes = victim->second.spec->size();
      g_raster_spec_bytes = g_raster_spec_bytes > victim_bytes
                                ? g_raster_spec_bytes - victim_bytes
                                : 0;
    }
    g_raster_spec_cache.erase(victim);
  }
  if (cache_entry) {
    RasterSpecEntry entry;
    entry.spec = spec;
    entry.negative = negative;
    entry.last_use = ++g_raster_spec_clock;
    if (spec != nullptr) g_raster_spec_bytes += new_bytes;
    g_raster_spec_cache.emplace(key, std::move(entry));
  }
  if (spec != nullptr) {
    if (g_raster_spec_weak.size() > 512) {
      for (auto it = g_raster_spec_weak.begin();
           it != g_raster_spec_weak.end();) {
        if (it->second.expired()) it = g_raster_spec_weak.erase(it);
        else ++it;
      }
    }
    g_raster_spec_weak[key] = spec;
  }
}

// 自定义 Drawable（持有 Bitmap 作为阴影/遮罩等中间资源）不能把内部 Bitmap
// 直接当成最终背景像素；按其 draw(Canvas) 语义由 guest 自身光栅化到
// width×height，完整复现 Paint alpha/ColorFilter/xfermode/clip 等效果。
// 返回整份规格（[kind=5][w][h][pixels]）：像素与规格头同缓冲，调用方零拷贝追加。
std::shared_ptr<const std::vector<uint8_t>> RasterizeCustomDrawableSpec(
    VMState& state, ObjHeader* drawable, int32_t width, int32_t height) {
  if (drawable == nullptr || drawable->klass == nullptr || width <= 0 ||
      height <= 0) {
    return nullptr;
  }
  if (static_cast<int64_t>(width) * height > 16777216) return nullptr;
  const RasterKey key{drawable, state.session_generation, width, height,
                      CustomDrawableStateSignature(drawable)};
  {
    std::lock_guard<std::mutex> lock(g_raster_spec_mu);
    auto it = g_raster_spec_cache.find(key);
    if (it != g_raster_spec_cache.end()) {
      // negative：已判定光栅不可用，不再每帧重试 guest __nestvmRasterize。
      if (it->second.negative) return nullptr;
      if (it->second.spec != nullptr) {
        it->second.last_use = ++g_raster_spec_clock;
        return it->second.spec;
      }
    }
    auto wit = g_raster_spec_weak.find(key);
    if (wit != g_raster_spec_weak.end()) {
      if (auto alive = wit->second.lock()) {
        StoreRasterSpecLocked(key, alive, false);
        return alive;
      }
      g_raster_spec_weak.erase(wit);
    }
  }
  nestvm::runtime::Value args[2];
  args[0] = nestvm::runtime::Value{};
  args[1] = nestvm::runtime::Value{};
  args[0].i = width;
  args[1].i = height;
  nestvm::runtime::Value result{};
  // 光栅像素 -> 整份规格（[kind=5][w][h][pixels]）直接单缓冲构造：不再经
  // EncodeBitmapPixels 先拷一份像素再拷一份规格（整屏 1080x2400 时一次省下
  // 两份 ~10MB 的临时缓冲）。临时光栅位图由 __nestvmRasterize 每次新建，
  // 编码完立即 recycle，不等 GC 才释放堆外整屏像素。
  std::shared_ptr<const std::vector<uint8_t>> spec;
  if (InvokeVirtualByName(state, reinterpret_cast<VObject*>(drawable),
                          "__nestvmRasterize", {"I", "I"},
                          "Landroid/graphics/Bitmap;", args, 2, &result,
                          kGuestRead) &&
      result.ref != nullptr) {
    VObject* raster_bitmap = reinterpret_cast<VObject*>(result.ref);
    const int32_t bw = ViewI(raster_bitmap, "mWidth");
    const int32_t bh = ViewI(raster_bitmap, "mHeight");
    const void* pixel_buffer = nestvm::runtime::bitmap_pixels::Data(raster_bitmap);
    const int64_t pixel_capacity =
        nestvm::runtime::bitmap_pixels::Capacity(raster_bitmap);
    if (bw > 0 && bh > 0 && pixel_buffer != nullptr &&
        static_cast<int64_t>(bw) * bh <= 16777216 &&
        pixel_capacity >= static_cast<int64_t>(bw) * bh) {
      // 整屏自定义 Drawable 背景（纯色/渐变/圆角面板）不需要 1080x2337 原分辨率
      // ARGB 数据（单份 10MB，native spec 缓存 + 宿主解码 Bitmap 双份驻留）。
      // 超过 90 万像素时按面积平均降采样、保持宽高比，宿主仍按 bounds 拉伸绘制；
      // 渐变/圆角视觉几乎无差，内存降到约 1/3。
      int32_t out_w = bw;
      int32_t out_h = bh;
      const int64_t total_pixels = static_cast<int64_t>(bw) * bh;
      constexpr int64_t kMaxRasterSpecPixels = 900000;
      if (total_pixels > kMaxRasterSpecPixels) {
        out_w = std::max(1, static_cast<int32_t>(
            static_cast<double>(bw) *
            std::sqrt(static_cast<double>(kMaxRasterSpecPixels) /
                      static_cast<double>(total_pixels))));
        out_h = std::max(1, static_cast<int32_t>(
            static_cast<double>(bh) *
            std::sqrt(static_cast<double>(kMaxRasterSpecPixels) /
                      static_cast<double>(total_pixels))));
      }
      const size_t out_pixel_bytes =
          static_cast<size_t>(out_w) * static_cast<size_t>(out_h) * 4;
      auto buffer = std::make_shared<std::vector<uint8_t>>();
      buffer->resize(9 + out_pixel_bytes);
      uint8_t* out = buffer->data();
      out[0] = 5;
      std::memcpy(out + 1, &out_w, 4);
      std::memcpy(out + 5, &out_h, 4);
      if (out_w == bw && out_h == bh) {
        std::memcpy(out + 9, pixel_buffer, out_pixel_bytes);
      } else {
        DownsampleArgbBox(static_cast<const uint8_t*>(pixel_buffer), bw, bh,
                          out + 9, out_w, out_h);
      }
      spec = std::move(buffer);
    }
    nestvm::runtime::Value ignored{};
    if (!InvokeVirtualByName(state, raster_bitmap, "recycle", {}, "V",
                             nullptr, 0, &ignored, kGuestRead)) {
      state.ClearException();
    }
  } else {
    state.ClearException();
  }
  {
    std::lock_guard<std::mutex> lock(g_raster_spec_mu);
    StoreRasterSpecLocked(key, spec, spec == nullptr);
  }
  return spec;
}

void EncodeDrawableSpec(VMState& state, ObjHeader* drawable,
                        std::vector<uint8_t>* out, int depth, int32_t width,
                        int32_t height) {
  if (drawable == nullptr || out == nullptr || depth > 3) {
    PutU8(out, 0);
    return;
  }
  VObject* d = reinterpret_cast<VObject*>(drawable);
  const std::string& desc = d->klass != nullptr ? d->klass->descriptor : "";
  if (desc == "Landroid/graphics/drawable/ColorDrawable;") {
    PutU8(out, 1);
    PutI32(out, ViewI(d, "mColor"));
    return;
  }
  if (desc == "Landroid/graphics/drawable/GradientDrawable;") {
    PutU8(out, 2);
    PutI32(out, ViewI(d, "mShape"));
    PutI32(out, EnumOrdinal(ViewRef(d, "mOrientation")));
    PutI32(out, ViewI(d, "mColor"));
    VArray* colors = reinterpret_cast<VArray*>(ViewRef(d, "mColors"));
    int32_t color_count = colors != nullptr ? colors->length : 0;
    PutI32(out, color_count);
    for (int32_t i = 0; i < color_count; i++) PutI32(out, ArrayI(colors, i));
    PutF32(out, ViewF(d, "mCornerRadius"));
    VArray* radii = reinterpret_cast<VArray*>(ViewRef(d, "mCornerRadii"));
    int32_t radius_count = radii != nullptr ? radii->length : 0;
    PutI32(out, radius_count);
    for (int32_t i = 0; i < radius_count; i++) PutF32(out, ArrayF(radii, i));
    PutI32(out, ViewI(d, "mStrokeWidth"));
    PutI32(out, ViewI(d, "mStrokeColor"));
    PutF32(out, ViewF(d, "mDashWidth"));
    PutF32(out, ViewF(d, "mDashGap"));
    return;
  }
  if (desc == "Landroid/graphics/drawable/StateListDrawable;") {
    // runtime-lib StateListDrawable 的真实字段：mDrawables[] + mCurrentIndex
    // （AOSP StateListDrawable 把 current 藏在 DrawableContainerState 里；
    // 这里两形兼容：先读 mCurrentDrawable，再按 mCurrentIndex 取 mDrawables[i]）。
    ObjHeader* current = ViewRef(d, "mCurrentDrawable");
    if (current == nullptr) {
      int32_t index = ViewI(d, "mCurrentIndex");
      VArray* data = reinterpret_cast<VArray*>(ViewRef(d, "mDrawables"));
      if (data != nullptr && data->length > 0) {
        if (index < 0 || index >= data->length) {
          // 未 setState 时按 AOSP 状态列表惯例取末尾通配项。
          index = data->length - 1;
        }
        std::memcpy(&current, data->data() + static_cast<size_t>(index) * 8,
                    sizeof(current));
      }
    }
    EncodeDrawableSpec(state, current, out, depth + 1, width, height);
    return;
  }
  bool is_layer_drawable = desc == "Landroid/graphics/drawable/LayerDrawable;";
  if (!is_layer_drawable) {
    for (VClass* k = drawable->klass; k != nullptr; k = k->super_class) {
      if (k->descriptor == "Landroid/graphics/drawable/LayerDrawable;") {
        is_layer_drawable = true;
        break;
      }
    }
  }
  if (is_layer_drawable) {
    VArray* layers = reinterpret_cast<VArray*>(ViewRef(d, "mDrawables"));
    int32_t count = layers != nullptr ? layers->length : 0;
    if (count < 0) count = 0;
    if (count > 8) count = 8;
    PutU8(out, 4);
    PutI32(out, count);
    for (int32_t i = 0; i < count; i++) {
      ObjHeader* child = nullptr;
      std::memcpy(&child, layers->data() + static_cast<size_t>(i) * 8,
                  sizeof(child));
      EncodeDrawableSpec(state, child, out, depth + 1, width, height);
    }
    return;
  }
  if (desc == "Landroid/graphics/drawable/ShapeDrawable;") {
    ObjHeader* shape_ref = ViewRef(d, "mShape");
    ObjHeader* paint_ref = ViewRef(d, "mPaint");
    int32_t shape_kind = -1;
    if (shape_ref != nullptr && shape_ref->klass != nullptr) {
      const std::string& shape_desc = shape_ref->klass->descriptor;
      if (shape_desc == "Landroid/graphics/drawable/shapes/OvalShape;") {
        shape_kind = 1;
      } else if (shape_desc == "Landroid/graphics/drawable/shapes/RectShape;") {
        shape_kind = 0;
      }
    }
    if (shape_kind >= 0) {
      int32_t color = 0;
      if (paint_ref != nullptr) {
        VObject* paint = reinterpret_cast<VObject*>(paint_ref);
        color = ViewI(paint, "mColor");
        int32_t alpha = ViewI(paint, "mAlpha");
        if (alpha >= 0 && alpha < 255) {
          color = (color & 0x00FFFFFF) | ((alpha & 0xFF) << 24);
        }
      }
      PutU8(out, 2);
      PutI32(out, shape_kind);
      PutI32(out, 0);
      PutI32(out, color);
      PutI32(out, 0);
      PutF32(out, 0.0f);
      PutI32(out, 0);
      PutI32(out, 0);
      PutI32(out, 0);
      PutF32(out, 0.0f);
      PutF32(out, 0.0f);
      return;
    }
  }
  // React Native 的 View 背景统一是 ReactViewBackgroundDrawable（自定义
  // Drawable：纯色/圆角/边框），不在 AOSP Drawable 类型面内。按 AOSP
  // GradientDrawable 等价形状投影（kind=2），宿主用真实 GradientDrawable 绘制。
  if (desc == "Lcom/facebook/react/views/view/ReactViewBackgroundDrawable;") {
    auto spacing_value = [&](const char* field, float fallback) -> float {
      ObjHeader* sp_ref = ViewRef(d, field);
      if (sp_ref == nullptr) return fallback;
      VObject* sp = reinterpret_cast<VObject*>(sp_ref);
      VArray* values = reinterpret_cast<VArray*>(ViewRef(sp, "mSpacing"));
      if (values != nullptr && values->length > 8) {
        float v = ArrayF(values, 8);  // Spacing.ALL = 8
        if (!std::isnan(v)) return v;
      }
      float def = ViewF(sp, "mDefaultValue");
      return std::isnan(def) ? fallback : def;
    };
    int32_t color = ViewI(d, "mColor");
    int32_t bg_alpha = ViewI(d, "mAlpha");
    if (bg_alpha >= 0 && bg_alpha < 255) {
      int32_t ca = (color >> 24) & 0xFF;
      ca = ca * bg_alpha / 255;
      color = (color & 0x00FFFFFF) | (ca << 24);
    }
    float radius = ViewF(d, "mBorderRadius");
    if (std::isnan(radius) || radius < 0.0f) radius = 0.0f;
    ObjHeader* radii_ref = ViewRef(d, "mBorderCornerRadii");
    if (radii_ref != nullptr && radius <= 0.0f) {
      VArray* radii = reinterpret_cast<VArray*>(radii_ref);
      if (radii != nullptr && radii->length > 0) {
        float first = ArrayF(radii, 0);
        if (!std::isnan(first) && first > 0.0f) radius = first;
      }
    }
    float bw = spacing_value("mBorderWidth", 0.0f);
    if (std::isnan(bw) || bw < 0.0f) bw = 0.0f;
    int32_t stroke_color = 0;
    if (bw > 0.0f) {
      float rgb = spacing_value("mBorderRGB", 0.0f);
      float ba = spacing_value("mBorderAlpha", 255.0f);
      int32_t a = static_cast<int32_t>(ba);
      if (a < 0) a = 0;
      if (a > 255) a = 255;
      stroke_color = (a << 24) | (static_cast<int32_t>(rgb) & 0x00FFFFFF);
    }
    int32_t stroke_width = static_cast<int32_t>(bw + 0.5f);
    if (bw > 0.0f && stroke_width == 0) stroke_width = 1;
    PutU8(out, 2);
    PutI32(out, 0);               // shape: RECTANGLE
    PutI32(out, 0);               // orientation: TOP_BOTTOM
    PutI32(out, color);
    PutI32(out, 0);               // gradient colors count
    PutF32(out, radius);
    PutI32(out, 0);               // per-corner radii count
    PutI32(out, stroke_width);
    PutI32(out, stroke_color);
    PutF32(out, 0.0f);            // dashWidth
    PutF32(out, 0.0f);            // dashGap
    return;
  }
  // FocusSkinDrawable 是四层状态皮肤。四层必须一起投影：未聚焦时也要把焦点层
  // 交给宿主，宿主之后收到 focus 变化才能立即切换，同时不重复执行 guest
  // Drawable 代码。state 只作为宿主首次绘制前的当前状态快照。
  if (desc.find("FocusSkinDrawable") != std::string::npos) {
    PutU8(out, 3);
    bool focused = ViewI(d, "focused") != 0;
    bool picked = ViewI(d, "picked") != 0;
    bool pressed = ViewI(d, "pressed") != 0;
    PutU8(out, static_cast<uint8_t>((focused ? 1 : 0) | (picked ? 2 : 0) |
                                    (pressed ? 4 : 0)));
    ObjHeader* base = ViewRef(d, "base");
    EncodeDrawableSpec(state, base, out, depth + 1, width, height);
    EncodeDrawableSpec(state, ViewRef(d, "focusLayer"), out, depth + 1, width, height);
    EncodeDrawableSpec(state, ViewRef(d, "pickedLayer"), out, depth + 1, width, height);
    EncodeDrawableSpec(state, ViewRef(d, "pickedFocusLayer"), out, depth + 1, width, height);
    return;
  }
  const bool standard_bitmap_drawable =
      desc == "Landroid/graphics/drawable/BitmapDrawable;" ||
      desc == "Landroid/graphics/drawable/NinePatchDrawable;";
  int32_t drawable_gravity = 0x77;  // Gravity.FILL
  if (standard_bitmap_drawable) {
    drawable_gravity = ViewI(d, "mGravity");
    if (drawable_gravity == 0) drawable_gravity = 0x77;
  }
  if (!standard_bitmap_drawable && width > 0 && height > 0) {
    // 自定义 Drawable：若实现了自己的 draw() 语义（阴影/遮罩/着色等），
    // 走 guest 真实绘制结果；避免把内部遮罩 Bitmap 原样当成最终背景。
    // 嵌套层直接追加整份缓存规格（[kind=5][w][h][pixels]），与顶层共享同一缓冲。
    auto rendered = RasterizeCustomDrawableSpec(state, drawable, width, height);
    if (rendered != nullptr && !rendered->empty()) {
      auto emitted = SpecForEmission(rendered);
      out->insert(out->end(), emitted->begin(), emitted->end());
      return;
    }
  }
  // 位图背景：标准 BitmapDrawable / NinePatchDrawable 以及兜底自定义
  // Drawable 包装器，统一下发真实像素（kind=5），宿主按 bounds 拉伸绘制。
  if (ObjHeader* bitmap_ref = FindDirectBitmapInDrawable(drawable)) {
    // 非 FILL gravity 的 BitmapDrawable 保留 intrinsic 尺寸（不下采样），
    // 并在 kind=5 前包一层 [kind=7][gravity]，宿主用真实 BitmapDrawable
    // 按 AOSP Gravity.apply 对齐；FILL 仍走零开销的 kind=5 快路径。
    const bool keep_intrinsic = standard_bitmap_drawable && drawable_gravity != 0x77;
    auto pixels = EncodeBitmapDrawableSpec(bitmap_ref,
                                           keep_intrinsic ? 0 : width,
                                           keep_intrinsic ? 0 : height);
    if (pixels != nullptr && !pixels->empty()) {
      if (keep_intrinsic) {
        PutU8(out, 7);
        PutI32(out, drawable_gravity);
      }
      auto emitted = SpecForEmission(pixels);
      out->insert(out->end(), emitted->begin(), emitted->end());
      return;
    }
  }
  // 其他自定义 Drawable 交给宿主保留原背景，而不是错误地画一块黑底。
  PutU8(out, 0);
}

// 整屏像素型规格的零拷贝快路：位图/光栅两类规格按身份整体缓存，命中直接返回
// 同一不可变缓冲——不再每帧重建 scratch（memcpy 整屏像素）再逐字节比较。
// 返回 nullptr 表示该 Drawable 不是像素型（或光栅不可用），交回原路径处理。
std::shared_ptr<const std::vector<uint8_t>> TryEncodeDrawableSpecFast(
    VMState& state, ObjHeader* drawable, int32_t width, int32_t height) {
  if (drawable == nullptr || drawable->klass == nullptr) return nullptr;
  const std::string& desc = drawable->klass->descriptor;
  // 形状/容器型（ColorDrawable/GradientDrawable/StateList/Layer/React 背景/
  // FocusSkin）走原路径：它们的规格只有几字节，不含整屏像素。
  if (desc == "Landroid/graphics/drawable/ColorDrawable;" ||
      desc == "Landroid/graphics/drawable/GradientDrawable;" ||
      desc == "Landroid/graphics/drawable/ShapeDrawable;" ||
      desc == "Landroid/graphics/drawable/StateListDrawable;" ||
      desc == "Landroid/graphics/drawable/LayerDrawable;" ||
      desc == "Lcom/facebook/react/views/view/ReactViewBackgroundDrawable;" ||
      desc.find("FocusSkinDrawable") != std::string::npos) {
    return nullptr;
  }
  // LayerDrawable 子类（如覆写 draw 的容器）也应按层结构编码，
  // 而不是走自定义 Drawable 的光栅化路径。
  for (VClass* k = drawable->klass; k != nullptr; k = k->super_class) {
    if (k->descriptor == "Landroid/graphics/drawable/LayerDrawable;") {
      return nullptr;
    }
  }
  const bool standard_bitmap_drawable =
      desc == "Landroid/graphics/drawable/BitmapDrawable;" ||
      desc == "Landroid/graphics/drawable/NinePatchDrawable;";
  if (standard_bitmap_drawable) {
    const int32_t gravity = ViewI(reinterpret_cast<VObject*>(drawable), "mGravity");
    if (gravity != 0 && gravity != 0x77) return nullptr;
  }
  if (!standard_bitmap_drawable && width > 0 && height > 0) {
    // 自定义 Drawable：优先 guest 真实光栅；光栅不可用时回落原路径
    // （原路径会再试 FindDirectBitmapInDrawable 兜底）。
    return RasterizeCustomDrawableSpec(state, drawable, width, height);
  }
  if (ObjHeader* bitmap_ref = FindDirectBitmapInDrawable(drawable)) {
    return EncodeBitmapDrawableSpec(bitmap_ref, width, height);
  }
  return nullptr;
}

// ---- 整屏像素规格的句柄表 ----
// 规格（[kind=5][w][h][pixels]）首次下发整份字节；之后同一缓冲只下发
// [kind=6][id]（9 字节），宿主按 id 回取一次并缓存。每帧 envelope 因此不再
// 携带整屏像素：宿主每帧的大数组分配、整屏 memcmp 与 ART 大对象空闲链表都回落。
std::mutex g_spec_handle_mu;
std::unordered_map<const uint8_t*, uint64_t> g_spec_handle_ids;
std::unordered_map<uint64_t, std::shared_ptr<const std::vector<uint8_t>>>
    g_spec_handle_specs;
std::deque<uint64_t> g_spec_handle_order;
size_t g_spec_handle_bytes = 0;
uint64_t g_spec_handle_seq = 0;
constexpr size_t kSpecHandleMaxBytes = 24u << 20;  // 句柄表总字节上限（超出按 FIFO 淘汰）
constexpr size_t kSpecHandleMinBytes = 64u << 10;  // 小规格不值得走句柄

// 上限可由 debug.nestvm.speccap=<MB> 覆盖（进程内只读一次），用于在不改代码的
// 前提下 A/B「常驻字节」与「整份重发次数」的取舍。
size_t SpecHandleCapBytes() {
  static const size_t cap = []() -> size_t {
#if defined(__ANDROID__)
    char prop[PROP_VALUE_MAX] = {};
    if (__system_property_get("debug.nestvm.speccap", prop) > 0) {
      const long mb = std::strtol(prop, nullptr, 10);
      if (mb > 0) return static_cast<size_t>(mb) << 20;
    }
#endif
    return kSpecHandleMaxBytes;
  }();
  return cap;
}

std::atomic<uint64_t> g_spec_handle_hits{0};
std::atomic<uint64_t> g_spec_handle_misses{0};
std::atomic<uint64_t> g_spec_handle_evicts{0};
std::atomic<uint32_t> g_spec_handle_used{0};
std::atomic<uint64_t> g_spec_handle_idle_ticks{0};

std::shared_ptr<const std::vector<uint8_t>> SpecForEmission(
    const std::shared_ptr<const std::vector<uint8_t>>& full) {
  if (full == nullptr || full->size() < kSpecHandleMinBytes) return full;
  bool first = false;
  uint64_t id = 0;
  size_t cached_bytes = 0;
  size_t cached_entries = 0;
  {
    std::lock_guard<std::mutex> lock(g_spec_handle_mu);
    auto it = g_spec_handle_ids.find(full->data());
    if (it != g_spec_handle_ids.end() &&
        g_spec_handle_specs.find(it->second) != g_spec_handle_specs.end()) {
      id = it->second;
      g_spec_handle_hits.fetch_add(1, std::memory_order_relaxed);
    } else {
      id = ++g_spec_handle_seq;
      g_spec_handle_ids[full->data()] = id;
      g_spec_handle_specs[id] = full;
      g_spec_handle_order.push_back(id);
      g_spec_handle_bytes += full->size();
      const size_t cap = SpecHandleCapBytes();
      while (g_spec_handle_bytes > cap && !g_spec_handle_order.empty()) {
        const uint64_t victim = g_spec_handle_order.front();
        g_spec_handle_order.pop_front();
        auto vit = g_spec_handle_specs.find(victim);
        if (vit == g_spec_handle_specs.end()) continue;
        g_spec_handle_bytes -= vit->second->size();
        g_spec_handle_ids.erase(vit->second->data());
        g_spec_handle_specs.erase(vit);
        g_spec_handle_evicts.fetch_add(1, std::memory_order_relaxed);
      }
      g_spec_handle_misses.fetch_add(1, std::memory_order_relaxed);
      first = true;
    }
    cached_bytes = g_spec_handle_bytes;
    cached_entries = g_spec_handle_specs.size();
  }
  g_spec_handle_used.store(1, std::memory_order_relaxed);
#if defined(__ANDROID__)
  {
    const uint64_t hits = g_spec_handle_hits.load(std::memory_order_relaxed);
    const uint64_t misses = g_spec_handle_misses.load(std::memory_order_relaxed);
    if (((hits + misses) & 255u) == 0) {
      __android_log_print(
          ANDROID_LOG_INFO, "NestVmHandleCache",
          "spec hits=%llu misses=%llu evicts=%llu bytes=%zu entries=%zu cap=%zu",
          static_cast<unsigned long long>(hits),
          static_cast<unsigned long long>(misses),
          static_cast<unsigned long long>(
              g_spec_handle_evicts.load(std::memory_order_relaxed)),
          cached_bytes, cached_entries, SpecHandleCapBytes());
    }
  }
#endif
  if (first) return full;  // 首次（以及被淘汰后重新出现）仍下发整份
  auto handle = std::make_shared<std::vector<uint8_t>>();
  handle->reserve(9);
  handle->push_back(6);
  for (int i = 0; i < 8; i++) {
    handle->push_back(static_cast<uint8_t>((id >> (i * 8)) & 0xFF));
  }
  return handle;
}

// 空闲回收：连续 idle_ticks_to_drop 次检查都没有任何查询/下发，就整体释放。
// 帧在流动时表保持满容量（命中率高）；UI 静止后不再白占整屏像素缓冲。
// 下次下发会重新整份塞入（一次全量帧），语义与「句柄已淘汰」一致。
size_t TrimDrawableSpecHandlesInternal(uint32_t idle_ticks_to_drop) {
  // idle_ticks_to_drop == 0：无条件立即回收（会话收尾用，不等空闲周期）。
  if (idle_ticks_to_drop != 0) {
    if (g_spec_handle_used.exchange(0, std::memory_order_relaxed) != 0) {
      g_spec_handle_idle_ticks.store(0, std::memory_order_relaxed);
      return 0;
    }
    if (g_spec_handle_idle_ticks.fetch_add(1, std::memory_order_relaxed) + 1 <
        idle_ticks_to_drop) {
      return 0;
    }
  } else {
    (void)g_spec_handle_used.exchange(0, std::memory_order_relaxed);
  }
  size_t released = 0;
  size_t entries = 0;
  {
    std::lock_guard<std::mutex> lock(g_spec_handle_mu);
    if (g_spec_handle_specs.empty()) {
      g_spec_handle_idle_ticks.store(0, std::memory_order_relaxed);
      return 0;
    }
    released = g_spec_handle_bytes;
    entries = g_spec_handle_specs.size();
    g_spec_handle_ids.clear();
    g_spec_handle_specs.clear();
    g_spec_handle_order.clear();
    g_spec_handle_bytes = 0;
  }
  g_spec_handle_idle_ticks.store(0, std::memory_order_relaxed);
#if defined(__ANDROID__)
  __android_log_print(ANDROID_LOG_INFO, "NestVmHandleCache",
                      "spec idle-trim released=%zu entries=%zu", released,
                      entries);
#endif
  return released;
}

std::shared_ptr<const std::vector<uint8_t>> EncodeDrawableSpecShared(
    VMState& state, ObjHeader* drawable, int32_t width, int32_t height) {
  if (auto fast = TryEncodeDrawableSpecFast(state, drawable, width, height)) {
    return SpecForEmission(fast);
  }
  // 背景/前景 Drawable 的投影规格每帧都会重建；内容不变的视图占绝大多数。
  // 对同一 Drawable 复用不可变字节（shared_ptr 身份一致），下游 Scene 资源分配
  // 可直接走指针相等与已缓存哈希，避免每帧对数百份规格重复哈希/比较。
  thread_local std::vector<uint8_t> scratch;
  thread_local std::unordered_map<const void*, std::weak_ptr<const std::vector<uint8_t>>>
      cache;
  if (scratch.capacity() < 256) scratch.reserve(256);
  scratch.clear();
  EncodeDrawableSpec(state, drawable, &scratch, 0, width, height);
  if (scratch.empty() || (scratch.size() == 1 && scratch[0] == 0)) {
    return nullptr;
  }
  auto found = cache.find(drawable);
  if (found != cache.end()) {
    if (auto existing = found->second.lock()) {
      if (*existing == scratch) return existing;
    }
  }
  auto fresh = std::make_shared<std::vector<uint8_t>>(scratch);
  cache[drawable] = fresh;
  if (cache.size() > 2048) {
    for (auto it = cache.begin(); it != cache.end();) {
      if (it->second.expired()) it = cache.erase(it);
      else ++it;
    }
    if (cache.size() > 4096) cache.clear();
  }
  return fresh;
}

// 引用字段若为 guest String 才当字符串读（CharSequence/Spannable 等跳过）。

VString* AsGuestString(ObjHeader* ref) {
  if (ref == nullptr || ref->klass == nullptr) return nullptr;
  if (ref->klass->descriptor != "Ljava/lang/String;") return nullptr;
  return reinterpret_cast<VString*>(ref);
}

// 框架内建 CharSequence 容器的直接字符读取（AOSP 语义等价于 toString
// 的文本内容）：SpannableString/SpannedString 持有不可变 String mText；
// SpannableStringBuilder 持有 StringBuilder mText（value char[] + count）。
// 这些对象在列表帧中每帧导出，走 guest toString 虚调用/解释执行代价极高。
bool FastCharSequenceText(ObjHeader* ref, std::string* out) {
  if (ref == nullptr || ref->klass == nullptr || out == nullptr) return false;
  const std::string& desc = ref->klass->descriptor;
  if (desc == "Landroid/text/SpannableString;" ||
      desc == "Landroid/text/SpannedString;") {
    VField* f = FindInstanceFieldLit(ref->klass, "mText");
    if (f == nullptr) return false;
    ObjHeader* inner = GetRefField(reinterpret_cast<VObject*>(ref), f->offset);
    if (VString* str = AsGuestString(inner)) {
      *out = Utf16ToUtf8(str->chars(), str->length);
      return true;
    }
    return false;
  }
  if (desc == "Landroid/text/SpannableStringBuilder;") {
    VField* f = FindInstanceFieldLit(ref->klass, "mText");
    if (f == nullptr) return false;
    ObjHeader* sb_ref = GetRefField(reinterpret_cast<VObject*>(ref), f->offset);
    if (sb_ref == nullptr || sb_ref->klass == nullptr ||
        sb_ref->klass->descriptor != "Ljava/lang/StringBuilder;") {
      return false;
    }
    VObject* sb = reinterpret_cast<VObject*>(sb_ref);
    VArray* chars = reinterpret_cast<VArray*>(GetRefField(sb, 0));
    int32_t count = GetIField(sb, 8);
    if (chars == nullptr || count < 0 || count > chars->length ||
        chars->elem_size_bytes() != 2) {
      return false;
    }
    *out = Utf16ToUtf8(reinterpret_cast<const uint16_t*>(chars->data()), count);
    return true;
  }
  return false;
}

std::string TextToString(VMState& state, ObjHeader* ref) {
  if (VString* direct = AsGuestString(ref)) {
    return Utf16ToUtf8(direct->chars(), direct->length);
  }
  if (ref == nullptr) return {};
  std::string fast;
  if (FastCharSequenceText(ref, &fast)) return fast;
  const auto ts_t0 = std::chrono::steady_clock::now();
  nestvm::runtime::Value converted{};
  if (!nestvm::runtime::CallVirtual(state, reinterpret_cast<VObject*>(ref), "toString", {},
                                   "Ljava/lang/String;", nullptr, 0, &converted)) {
    state.ClearException();
#if defined(__ANDROID__)
    static int ts_fail = 0;
    if (ts_fail++ < 8) {
      __android_log_print(ANDROID_LOG_INFO, "NestVmTextDiag",
                          "toString failed desc=%s",
                          ref->klass ? ref->klass->descriptor.c_str() : "?");
    }
#endif
    return {};
  }
#if defined(__ANDROID__)
  {
    const long long ts_us = std::chrono::duration_cast<std::chrono::microseconds>(
                                std::chrono::steady_clock::now() - ts_t0)
                                .count();
    if (ts_us >= 8000) {
      static int ts_slow = 0;
      if (ts_slow++ < 40) {
        __android_log_print(ANDROID_LOG_INFO, "NestVmTextSlow",
                            "us=%lld desc=%s len=%d", ts_us,
                            ref->klass ? ref->klass->descriptor.c_str() : "?",
                            converted.ref && reinterpret_cast<ObjHeader*>(converted.ref)->klass &&
                                    reinterpret_cast<ObjHeader*>(converted.ref)->klass->descriptor ==
                                        "Ljava/lang/String;"
                                ? reinterpret_cast<VString*>(converted.ref)->length
                                : -1);
      }
    }
  }
#endif
  if (VString* text = AsGuestString(converted.ref)) {
    if (text->length == 0) {
#if defined(__ANDROID__)
      static int ts_empty = 0;
      if (ts_empty++ < 12) {
        __android_log_print(ANDROID_LOG_INFO, "NestVmTextDiag",
                            "toString empty desc=%s",
                            ref->klass ? ref->klass->descriptor.c_str() : "?");
      }
#endif
    }
    return Utf16ToUtf8(text->chars(), text->length);
  }
#if defined(__ANDROID__)
  static int ts_nonstr = 0;
  if (ts_nonstr++ < 8) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmTextDiag",
                        "toString non-string desc=%s out=%s",
                        ref->klass ? ref->klass->descriptor.c_str() : "?",
                        converted.ref && reinterpret_cast<ObjHeader*>(converted.ref)->klass
                            ? reinterpret_cast<ObjHeader*>(converted.ref)->klass->descriptor.c_str()
                            : "null");
  }
#endif
  return {};
}

bool IsSpanSubclass(VClass* klass, const char* base_descriptor) {
  for (VClass* k = klass; k != nullptr; k = k->super_class) {
    if (k->descriptor == base_descriptor) return true;
  }
  return false;
}

bool IsClickableSpanClass(VClass* klass) {
  return IsSpanSubclass(klass, "Landroid/text/style/ClickableSpan;");
}

void PutTextSpanEntry(std::vector<uint8_t>* out, int32_t type, int32_t start,
                      int32_t end, int32_t payload) {
  PutI32(out, type);
  PutI32(out, start);
  PutI32(out, end);
  PutI32(out, payload);
}

// 自定义 ClickableSpan 的绘制态语义（颜色/加粗/下划线）由 updateDrawState
// 写到 TextPaint：这里真实调用一次并把结果投影成宿主已有 span 类型。
bool EncodeClickableSpanState(VMState& state, VObject* span, int32_t start,
                              int32_t end, std::vector<uint8_t>* entries) {
  if (state.linker == nullptr) return false;
  VClass* tp_cls = state.linker->FindClass("Landroid/text/TextPaint;");
  if (tp_cls == nullptr || !state.linker->InitializeClass(tp_cls, &state)) {
    state.ClearException();
    return false;
  }
  VObject* tp = state.linker->AllocObject(tp_cls);
  if (tp == nullptr) return false;
  nestvm::runtime::VirtualCallPolicy policy;
  policy.throw_on_null = false;
  policy.missing_method = nestvm::runtime::VirtualCallFailure::kReturnFalse;
  nestvm::runtime::Value ignored{};
  if (!InvokeVirtualByName(state, tp, "<init>", {}, "V", nullptr, 0, &ignored,
                           policy)) {
    state.ClearException();
    return false;
  }
  nestvm::runtime::Value args[1] = {};
  args[0].ref = reinterpret_cast<ObjHeader*>(tp);
  if (!InvokeVirtualByName(state, span, "updateDrawState",
                           {"Landroid/text/TextPaint;"}, "V", args, 1,
                           &ignored, policy)) {
    state.ClearException();
    return false;
  }
  const int32_t color = ViewI(tp, "mColor");
  const int32_t flags = ViewI(tp, "mFlags");
  const bool fake_bold = ViewI(tp, "mFakeBoldText") != 0 || (flags & 0x20) != 0;
  bool emitted = false;
  if ((static_cast<uint32_t>(color) >> 24) != 0) {
    PutTextSpanEntry(entries, 1, start, end, color);
    emitted = true;
  }
  if (fake_bold) {
    PutTextSpanEntry(entries, 3, start, end, 1);
    emitted = true;
  }
  return emitted;
}

std::vector<uint8_t> EncodeTextSpans(VMState& state, ObjHeader* text) {
  std::vector<uint8_t> out;
  if (text == nullptr || text->klass == nullptr ||
      text->klass->descriptor.find("Spannable") == std::string::npos) {
    return out;
  }
  VObject* value = reinterpret_cast<VObject*>(text);
  ObjHeader* spans_ref = ViewRef(value, "mSpans");
  ObjHeader* ranges_ref = ViewRef(value, "mSpanRange");
  if (spans_ref == nullptr || ranges_ref == nullptr) return out;
  VObject* spans = reinterpret_cast<VObject*>(spans_ref);
  VArray* span_data = reinterpret_cast<VArray*>(ViewRef(spans, "elementData"));
  int32_t span_count = ViewI(spans, "size");
  VObject* ranges = reinterpret_cast<VObject*>(ranges_ref);
  VArray* range_data = reinterpret_cast<VArray*>(ViewRef(ranges, "elementData"));
  int32_t range_count = ViewI(ranges, "size");
  int32_t count = std::min(span_count, range_count);
  std::vector<uint8_t> entries;
  for (int32_t i = 0; i < count; i++) {
    ObjHeader* span_ref = nullptr;
    ObjHeader* range_ref = nullptr;
    if (span_data != nullptr && i < span_data->length) {
      std::memcpy(&span_ref, span_data->data() + static_cast<size_t>(i) * 8,
                  sizeof(span_ref));
    }
    if (range_data != nullptr && i < range_data->length) {
      std::memcpy(&range_ref, range_data->data() + static_cast<size_t>(i) * 8,
                  sizeof(range_ref));
    }
    if (span_ref == nullptr || range_ref == nullptr || span_ref->klass == nullptr) continue;
    VArray* range = reinterpret_cast<VArray*>(range_ref);
    int32_t start = ArrayI(range, 0);
    int32_t end = ArrayI(range, 1);
    if (start < 0 || end <= start) continue;
    VObject* span = reinterpret_cast<VObject*>(span_ref);
    // Android span 语义按类继承判定（instanceof），不能只匹配基类精确类名：
    // React Native 用 ReactForegroundColorSpan/ReactBackgroundColorSpan/
    // ReactAbsoluteSizeSpan/ReactStrikethroughSpan 等子类承载 Text 样式。
    const std::string& desc = span->klass->descriptor;
    if (IsSpanSubclass(span->klass, "Landroid/text/style/ForegroundColorSpan;")) {
      PutTextSpanEntry(&entries, 1, start, end, ViewI(span, "mColor"));
    } else if (IsSpanSubclass(span->klass, "Landroid/text/style/BackgroundColorSpan;")) {
      PutTextSpanEntry(&entries, 2, start, end, ViewI(span, "mColor"));
    } else if (IsSpanSubclass(span->klass, "Landroid/text/style/StyleSpan;")) {
      PutTextSpanEntry(&entries, 3, start, end, ViewI(span, "mStyle"));
    } else if (IsSpanSubclass(span->klass, "Landroid/text/style/RelativeSizeSpan;")) {
      PutTextSpanEntry(&entries, 4, start, end,
                       static_cast<int32_t>(ViewF(span, "mProportion") * 1000.0f));
    } else if (IsSpanSubclass(span->klass, "Landroid/text/style/StrikethroughSpan;")) {
      PutTextSpanEntry(&entries, 5, start, end, 0);
    } else if (IsSpanSubclass(span->klass, "Landroid/text/style/TypefaceSpan;")) {
      int32_t payload = 0;
      ObjHeader* family = ViewRef(span, "mFamily");
      VString* family_text = AsGuestString(family);
      if (family_text != nullptr && family_text->length > 0) {
        std::string name = Utf16ToUtf8(family_text->chars(), family_text->length);
        if (name == "monospace") payload = 1;
      }
      PutTextSpanEntry(&entries, 6, start, end, payload);
    } else if (IsSpanSubclass(span->klass, "Landroid/text/style/AbsoluteSizeSpan;")) {
      PutTextSpanEntry(&entries, 7, start, end, ViewI(span, "mSize"));
    } else if (IsSpanSubclass(span->klass, "Landroid/text/style/UnderlineSpan;")) {
      PutTextSpanEntry(&entries, 8, start, end, 0);
    } else if (IsClickableSpanClass(span->klass)) {
      EncodeClickableSpanState(state, span, start, end, &entries);
    }
    (void)desc;
  }
  if (entries.empty()) return out;
  const int32_t entry_count =
      static_cast<int32_t>(entries.size() / (sizeof(int32_t) * 4));
  PutI32(&out, entry_count);
  out.insert(out.end(), entries.begin(), entries.end());
  return out;
}

// ARGB_8888（4 字节/像素）面积平均下采样：按目标尺寸对源像素区域取均值，
// 用于视图 bounds 远小于原图时压缩下发规格/图像负载，避免每张 720×720 头像
// 在 guest 规格与宿主 Bitmap 两端各占 2MB。通道顺序保持不变。
static void DownsampleArgbBox(const uint8_t* src, int32_t sw, int32_t sh,
                              uint8_t* dst, int32_t dw, int32_t dh) {
  for (int32_t dy = 0; dy < dh; ++dy) {
    const int32_t sy0 =
        static_cast<int32_t>(static_cast<int64_t>(dy) * sh / dh);
    int32_t sy1 =
        static_cast<int32_t>(static_cast<int64_t>(dy + 1) * sh / dh);
    if (sy1 <= sy0) sy1 = sy0 + 1;
    if (sy1 > sh) sy1 = sh;
    for (int32_t dx = 0; dx < dw; ++dx) {
      const int32_t sx0 =
          static_cast<int32_t>(static_cast<int64_t>(dx) * sw / dw);
      int32_t sx1 =
          static_cast<int32_t>(static_cast<int64_t>(dx + 1) * sw / dw);
      if (sx1 <= sx0) sx1 = sx0 + 1;
      if (sx1 > sw) sx1 = sw;
      uint32_t sum0 = 0, sum1 = 0, sum2 = 0, sum3 = 0;
      uint32_t count = 0;
      for (int32_t sy = sy0; sy < sy1; ++sy) {
        const uint8_t* row =
            src + (static_cast<size_t>(sy) * sw + sx0) * 4;
        for (int32_t sx = sx0; sx < sx1; ++sx, row += 4) {
          sum0 += row[0];
          sum1 += row[1];
          sum2 += row[2];
          sum3 += row[3];
          ++count;
        }
      }
      if (count == 0) count = 1;
      uint8_t* p = dst + (static_cast<size_t>(dy) * dw + dx) * 4;
      p[0] = static_cast<uint8_t>((sum0 + count / 2) / count);
      p[1] = static_cast<uint8_t>((sum1 + count / 2) / count);
      p[2] = static_cast<uint8_t>((sum2 + count / 2) / count);
      p[3] = static_cast<uint8_t>((sum3 + count / 2) / count);
    }
  }
}

// 位图像素快照：按 (Bitmap 对象, mBuffer, 尺寸, mGeneration) 跨帧复用同一份
// 只读像素缓冲（共享指针），避免每帧为每张图重新拷贝 4B/px 像素并重算哈希。
// Canvas(Bitmap) 可写目标（volatile）不缓存，保证画面实时更新。
struct SnapshotBitmapKey {
  const void* bitmap;
  const void* buffer;
  int32_t width;
  int32_t height;
  int32_t generation;
  int32_t out_width;
  int32_t out_height;
  bool operator==(const SnapshotBitmapKey& o) const {
    return bitmap == o.bitmap && buffer == o.buffer && width == o.width &&
           height == o.height && generation == o.generation &&
           out_width == o.out_width && out_height == o.out_height;
  }
};
struct SnapshotBitmapKeyHash {
  size_t operator()(const SnapshotBitmapKey& k) const {
    size_t h = std::hash<const void*>{}(k.bitmap);
    h ^= std::hash<const void*>{}(k.buffer) + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2);
    h ^= static_cast<size_t>(k.width) * 73856093u ^
         static_cast<size_t>(k.height) * 19349663u ^
         static_cast<size_t>(k.generation) * 83492791u ^
         static_cast<size_t>(k.out_width) * 28701773u ^
         static_cast<size_t>(k.out_height) * 39064331u;
    return h;
  }
};
std::mutex g_bitmap_last_mu;
std::unordered_map<ObjHeader*, std::weak_ptr<const std::vector<uint8_t>>>
    g_bitmap_last_payloads;
// 大位图（>=1MB）最近编码 payload 的弱引用列表：Surface 位图对象/像素指针
// 可能每帧重建，但静止画面内容相同；按内容 memcmp 复用上一份 shared_ptr。
std::vector<std::weak_ptr<const std::vector<uint8_t>>>
    g_bitmap_recent_large_payloads;

std::shared_ptr<const std::vector<uint8_t>> EncodeBitmapPixels(ObjHeader* bitmap_ref) {
  if (bitmap_ref == nullptr) return nullptr;
  auto payload =
      nestvm::framework::EncodeGuestBitmapPayload(reinterpret_cast<VObject*>(bitmap_ref));
  return payload != nullptr ? payload->bytes : nullptr;
}

// 位图 Drawable 整份规格（[kind=5][w][h][pixels]）缓存：与像素快照同键
// （Bitmap 对象 + mBuffer + 尺寸 + mGeneration），非 volatile 位图跨帧复用
// 同一不可变缓冲；volatile（Canvas 可写目标）不缓存，保证画面实时更新。
std::mutex g_snapshot_spec_mu;
std::unordered_map<SnapshotBitmapKey,
                   std::weak_ptr<const std::vector<uint8_t>>,
                   SnapshotBitmapKeyHash>
    g_snapshot_spec_cache;

std::shared_ptr<const std::vector<uint8_t>> EncodeBitmapDrawableSpec(
    ObjHeader* bitmap_ref, int32_t target_width, int32_t target_height) {
  if (bitmap_ref == nullptr) return nullptr;
  VObject* bitmap = reinterpret_cast<VObject*>(bitmap_ref);
  const int32_t width = ViewI(bitmap, "mWidth");
  const int32_t height = ViewI(bitmap, "mHeight");
  const void* pixel_buffer = nestvm::runtime::bitmap_pixels::Data(bitmap);
  int64_t pixel_capacity = nestvm::runtime::bitmap_pixels::Capacity(bitmap);
  if (width <= 0 || height <= 0 ||
      static_cast<int64_t>(width) * height > 16777216) {
    return nullptr;
  }
  // AOSP BitmapDrawable 可能持有只带编码字节的资源位图（BitmapFactory 懒惰
  // 像素语义）：绘制/快照时按需解码成 ARGB_8888。只对此类位图启用，普通已
  // 解码位图仍走零拷贝堆外像素缓冲。
  std::vector<uint8_t> decoded_argb;
  bool lazy_decoded = false;
  if (pixel_buffer == nullptr ||
      pixel_capacity < static_cast<int64_t>(width) * height) {
#if defined(__ANDROID__)
    VArray* encoded = reinterpret_cast<VArray*>(ViewRef(bitmap, "mEncodedBytes"));
    if (encoded != nullptr && encoded->length > 0 &&
        encoded->length <= (8 << 20)) {
      std::vector<uint8_t> bytes(static_cast<size_t>(encoded->length));
      const int32_t n = encoded->length;
      if (encoded->elem_size_bytes() == 1) {
        std::memcpy(bytes.data(), encoded->data(), static_cast<size_t>(n));
      } else {
        for (int32_t i = 0; i < n; i++) bytes[i] = ArrayU8(encoded, i);
      }
      AImageDecoder* decoder = nullptr;
      if (AImageDecoder_createFromBuffer(bytes.data(), bytes.size(), &decoder) == 0 &&
          decoder != nullptr) {
        const AImageDecoderHeaderInfo* info = AImageDecoder_getHeaderInfo(decoder);
        const int32_t dw = info != nullptr ? AImageDecoderHeaderInfo_getWidth(info) : 0;
        const int32_t dh = info != nullptr ? AImageDecoderHeaderInfo_getHeight(info) : 0;
        if (dw == width && dh == height &&
            AImageDecoder_setUnpremultipliedRequired(decoder, true) == 0 &&
            AImageDecoder_setAndroidBitmapFormat(
                decoder, ANDROID_BITMAP_FORMAT_RGBA_8888) == 0) {
          const size_t stride = AImageDecoder_getMinimumStride(decoder);
          const size_t pixels = static_cast<size_t>(dw) * static_cast<size_t>(dh);
          if (stride == static_cast<size_t>(dw) * 4) {
            decoded_argb.resize(pixels * 4);
            if (AImageDecoder_decodeImage(decoder, decoded_argb.data(), stride,
                                          decoded_argb.size()) == 0) {
              uint8_t* raw = decoded_argb.data();
              for (size_t i = 0; i < pixels; ++i) {
                const uint8_t r = raw[i * 4];
                raw[i * 4] = raw[i * 4 + 2];
                raw[i * 4 + 2] = r;
              }
              pixel_buffer = decoded_argb.data();
              pixel_capacity = static_cast<int64_t>(pixels);
              lazy_decoded = true;
            }
          } else if (stride >= static_cast<size_t>(dw) * 4) {
            std::vector<uint8_t> tmp(stride * static_cast<size_t>(dh));
            if (AImageDecoder_decodeImage(decoder, tmp.data(), stride, tmp.size()) == 0) {
              decoded_argb.resize(pixels * 4);
              uint32_t* dst32 = reinterpret_cast<uint32_t*>(decoded_argb.data());
              for (int32_t y = 0; y < dh; ++y) {
                const uint8_t* row = tmp.data() + static_cast<size_t>(y) * stride;
                for (int32_t x = 0; x < dw; ++x) {
                  const uint8_t* p = row + static_cast<size_t>(x) * 4;
                  dst32[static_cast<size_t>(y) * dw + x] =
                      (static_cast<uint32_t>(p[3]) << 24) |
                      (static_cast<uint32_t>(p[0]) << 16) |
                      (static_cast<uint32_t>(p[1]) << 8) |
                      static_cast<uint32_t>(p[2]);
                }
              }
              pixel_buffer = decoded_argb.data();
              pixel_capacity = static_cast<int64_t>(pixels);
              lazy_decoded = true;
            }
          }
        }
        AImageDecoder_delete(decoder);
      }
    }
#endif
  }
  if (pixel_buffer == nullptr ||
      pixel_capacity < static_cast<int64_t>(width) * height) {
    return nullptr;
  }
  // 背景位图按视图 bounds 下采样后再下发：feed 头像等 720×720 原图常被画到
  // ~150px，若按原图整份编码，guest 规格缓冲 + 宿主解码 Bitmap 每张都占
  // 2MB；按目标尺寸做面积平均后只有几十 KB，画面与宿主拉伸绘制一致。
  // 只在确实更小时下采样；保留宽高比不变（与宿主 bounds 拉伸语义一致）。
  int32_t out_w = width;
  int32_t out_h = height;
  if (target_width > 0 && target_height > 0 &&
      target_width < width * 4 && target_height < height * 4) {
    if (target_width < out_w) out_w = target_width;
    if (target_height < out_h) out_h = target_height;
    if (out_w < 1) out_w = 1;
    if (out_h < 1) out_h = 1;
  }
  const bool downscale = out_w != width || out_h != height;
  const int32_t generation = ViewI(bitmap, "mGeneration");
  const bool volatile_bitmap = IsGuestBitmapVolatile(bitmap);
  // 懒惰解码的像素是本次调用的临时缓冲，缓存键不能依赖其地址；改用位图身份。
  const void* cache_pixel_key =
      lazy_decoded ? reinterpret_cast<const void*>(bitmap_ref) : pixel_buffer;
  const SnapshotBitmapKey key{bitmap_ref, cache_pixel_key, width, height,
                              generation, out_w, out_h};
  if (!volatile_bitmap) {
    std::lock_guard<std::mutex> lock(g_snapshot_spec_mu);
    auto found = g_snapshot_spec_cache.find(key);
    if (found != g_snapshot_spec_cache.end()) {
      if (auto existing = found->second.lock()) return existing;
    }
  }
  const size_t pixel_bytes =
      static_cast<size_t>(out_w) * static_cast<size_t>(out_h) * 4;
  // SurfaceView / 软件画布位图每帧被标 volatile（generation 变化），但高德静止
  // 首页等场景像素实际未变：与上一份编码缓冲逐字节比较，相同则复用同一
  // shared_ptr，避免每帧白拷 10MB + 场景资源全量哈希/memcmp。
  if (!downscale) {
    std::shared_ptr<const std::vector<uint8_t>> previous;
    {
      std::lock_guard<std::mutex> lock(g_bitmap_last_mu);
      auto lit = g_bitmap_last_payloads.find(bitmap_ref);
      if (lit != g_bitmap_last_payloads.end()) previous = lit->second.lock();
    }
    auto same_pixels = [&](const std::vector<uint8_t>* candidate) {
      if (candidate == nullptr || candidate->size() != 9 + pixel_bytes) {
        return false;
      }
      int32_t prev_w = 0, prev_h = 0;
      std::memcpy(&prev_w, candidate->data() + 1, 4);
      std::memcpy(&prev_h, candidate->data() + 5, 4);
      return prev_w == out_w && prev_h == out_h &&
             std::memcmp(candidate->data() + 9, pixel_buffer, pixel_bytes) == 0;
    };
    if (previous == nullptr || !same_pixels(previous.get())) {
      previous.reset();
      if (pixel_bytes >= (1u << 20)) {
        std::vector<std::shared_ptr<const std::vector<uint8_t>>> candidates;
        {
          std::lock_guard<std::mutex> lock(g_bitmap_last_mu);
          for (auto& weak : g_bitmap_recent_large_payloads) {
            if (auto alive = weak.lock()) candidates.push_back(std::move(alive));
          }
        }
        for (auto& candidate : candidates) {
          if (same_pixels(candidate.get())) {
            previous = std::move(candidate);
            break;
          }
        }
      }
    }
    if (previous != nullptr) return previous;
  }
  auto buffer = std::make_shared<std::vector<uint8_t>>();
  buffer->resize(9 + pixel_bytes);
  uint8_t* out = buffer->data();
  out[0] = 5;
  std::memcpy(out + 1, &out_w, 4);
  std::memcpy(out + 5, &out_h, 4);
  const uint8_t* src = static_cast<const uint8_t*>(pixel_buffer);
  uint8_t* dst = out + 9;
  if (!downscale) {
    std::memcpy(dst, src, pixel_bytes);
  } else {
    DownsampleArgbBox(src, width, height, dst, out_w, out_h);
  }
  std::shared_ptr<const std::vector<uint8_t>> spec = std::move(buffer);
  if (!volatile_bitmap) {
    std::lock_guard<std::mutex> lock(g_snapshot_spec_mu);
    if (g_snapshot_spec_cache.size() > 256) {
      for (auto it = g_snapshot_spec_cache.begin();
           it != g_snapshot_spec_cache.end();) {
        if (it->second.expired()) it = g_snapshot_spec_cache.erase(it);
        else ++it;
      }
    }
    g_snapshot_spec_cache[key] = spec;
  }
  if (!downscale) {
    std::lock_guard<std::mutex> lock(g_bitmap_last_mu);
    if (g_bitmap_last_payloads.size() > 512) {
      for (auto it = g_bitmap_last_payloads.begin();
           it != g_bitmap_last_payloads.end();) {
        if (it->second.expired()) it = g_bitmap_last_payloads.erase(it);
        else ++it;
      }
    }
    g_bitmap_last_payloads[bitmap_ref] = spec;
    if (pixel_bytes >= (1u << 20)) {
      for (auto it = g_bitmap_recent_large_payloads.begin();
           it != g_bitmap_recent_large_payloads.end();) {
        if (it->expired()) it = g_bitmap_recent_large_payloads.erase(it);
        else ++it;
      }
      if (g_bitmap_recent_large_payloads.size() >= 8) {
        g_bitmap_recent_large_payloads.erase(
            g_bitmap_recent_large_payloads.begin());
      }
      g_bitmap_recent_large_payloads.push_back(spec);
    }
  }
  return spec;
}

// 图像内容（kPropImagePixels）按视图测量尺寸下采样：与背景 Drawable 不同，
// 图片节点可能使用 fitCenter/centerCrop，必须保持宽高比——取 cover 缩放
// （max(tw/w, th/h)）仅在两个方向都明显更小时缩小，输出仍为 [w][h][ARGB]。
std::shared_ptr<const std::vector<uint8_t>> EncodeImagePixelsForBounds(
    ObjHeader* bitmap_ref, int32_t target_width, int32_t target_height) {
  if (bitmap_ref == nullptr || target_width <= 0 || target_height <= 0) {
    return EncodeBitmapPixels(bitmap_ref);
  }
  VObject* bitmap = reinterpret_cast<VObject*>(bitmap_ref);
  const int32_t width = ViewI(bitmap, "mWidth");
  const int32_t height = ViewI(bitmap, "mHeight");
  const void* pixel_buffer = nestvm::runtime::bitmap_pixels::Data(bitmap);
  int64_t pixel_capacity = nestvm::runtime::bitmap_pixels::Capacity(bitmap);
  if (width <= 0 || height <= 0 ||
      static_cast<int64_t>(width) * height > 16777216) {
    return nullptr;
  }
  // AOSP BitmapDrawable 可能持有只带编码字节的资源位图（BitmapFactory 懒惰
  // 像素语义）：绘制/快照时按需解码成 ARGB_8888。只对此类位图启用，普通已
  // 解码位图仍走零拷贝堆外像素缓冲。
  std::vector<uint8_t> decoded_argb;
  bool lazy_decoded = false;
  if (pixel_buffer == nullptr ||
      pixel_capacity < static_cast<int64_t>(width) * height) {
#if defined(__ANDROID__)
    VArray* encoded = reinterpret_cast<VArray*>(ViewRef(bitmap, "mEncodedBytes"));
    if (encoded != nullptr && encoded->length > 0 &&
        encoded->length <= (8 << 20)) {
      std::vector<uint8_t> bytes(static_cast<size_t>(encoded->length));
      const int32_t n = encoded->length;
      if (encoded->elem_size_bytes() == 1) {
        std::memcpy(bytes.data(), encoded->data(), static_cast<size_t>(n));
      } else {
        for (int32_t i = 0; i < n; i++) bytes[i] = ArrayU8(encoded, i);
      }
      AImageDecoder* decoder = nullptr;
      if (AImageDecoder_createFromBuffer(bytes.data(), bytes.size(), &decoder) == 0 &&
          decoder != nullptr) {
        const AImageDecoderHeaderInfo* info = AImageDecoder_getHeaderInfo(decoder);
        const int32_t dw = info != nullptr ? AImageDecoderHeaderInfo_getWidth(info) : 0;
        const int32_t dh = info != nullptr ? AImageDecoderHeaderInfo_getHeight(info) : 0;
        if (dw == width && dh == height &&
            AImageDecoder_setUnpremultipliedRequired(decoder, true) == 0 &&
            AImageDecoder_setAndroidBitmapFormat(
                decoder, ANDROID_BITMAP_FORMAT_RGBA_8888) == 0) {
          const size_t stride = AImageDecoder_getMinimumStride(decoder);
          const size_t pixels = static_cast<size_t>(dw) * static_cast<size_t>(dh);
          if (stride == static_cast<size_t>(dw) * 4) {
            decoded_argb.resize(pixels * 4);
            if (AImageDecoder_decodeImage(decoder, decoded_argb.data(), stride,
                                          decoded_argb.size()) == 0) {
              uint8_t* raw = decoded_argb.data();
              for (size_t i = 0; i < pixels; ++i) {
                const uint8_t r = raw[i * 4];
                raw[i * 4] = raw[i * 4 + 2];
                raw[i * 4 + 2] = r;
              }
              pixel_buffer = decoded_argb.data();
              pixel_capacity = static_cast<int64_t>(pixels);
              lazy_decoded = true;
            }
          } else if (stride >= static_cast<size_t>(dw) * 4) {
            std::vector<uint8_t> tmp(stride * static_cast<size_t>(dh));
            if (AImageDecoder_decodeImage(decoder, tmp.data(), stride, tmp.size()) == 0) {
              decoded_argb.resize(pixels * 4);
              uint32_t* dst32 = reinterpret_cast<uint32_t*>(decoded_argb.data());
              for (int32_t y = 0; y < dh; ++y) {
                const uint8_t* row = tmp.data() + static_cast<size_t>(y) * stride;
                for (int32_t x = 0; x < dw; ++x) {
                  const uint8_t* p = row + static_cast<size_t>(x) * 4;
                  dst32[static_cast<size_t>(y) * dw + x] =
                      (static_cast<uint32_t>(p[3]) << 24) |
                      (static_cast<uint32_t>(p[0]) << 16) |
                      (static_cast<uint32_t>(p[1]) << 8) |
                      static_cast<uint32_t>(p[2]);
                }
              }
              pixel_buffer = decoded_argb.data();
              pixel_capacity = static_cast<int64_t>(pixels);
              lazy_decoded = true;
            }
          }
        }
        AImageDecoder_delete(decoder);
      }
    }
#endif
  }
  if (pixel_buffer == nullptr ||
      pixel_capacity < static_cast<int64_t>(width) * height) {
    return nullptr;
  }
  if (target_width >= width || target_height >= height) {
    return EncodeBitmapPixels(bitmap_ref);
  }
  const double scale_w =
      static_cast<double>(target_width) / static_cast<double>(width);
  const double scale_h =
      static_cast<double>(target_height) / static_cast<double>(height);
  const double scale = scale_w > scale_h ? scale_w : scale_h;
  int32_t out_w = static_cast<int32_t>(width * scale);
  int32_t out_h = static_cast<int32_t>(height * scale);
  if (out_w >= width && out_h >= height) return EncodeBitmapPixels(bitmap_ref);
  if (out_w < 1) out_w = 1;
  if (out_h < 1) out_h = 1;
  if (out_w > width) out_w = width;
  if (out_h > height) out_h = height;
  const int32_t generation = ViewI(bitmap, "mGeneration");
  const bool volatile_bitmap = IsGuestBitmapVolatile(bitmap);
  // 懒惰解码的像素是本次调用的临时缓冲，缓存键不能依赖其地址；改用位图身份。
  const void* cache_pixel_key =
      lazy_decoded ? reinterpret_cast<const void*>(bitmap_ref) : pixel_buffer;
  const SnapshotBitmapKey key{bitmap_ref, cache_pixel_key, width, height,
                              generation, out_w, out_h};
  static std::mutex image_pixels_cache_mu;
  static std::unordered_map<SnapshotBitmapKey,
                            std::weak_ptr<const std::vector<uint8_t>>,
                            SnapshotBitmapKeyHash>
      image_pixels_cache;
  if (!volatile_bitmap) {
    std::lock_guard<std::mutex> lock(image_pixels_cache_mu);
    auto found = image_pixels_cache.find(key);
    if (found != image_pixels_cache.end()) {
      if (auto existing = found->second.lock()) return existing;
    }
  }
  const size_t pixel_bytes =
      static_cast<size_t>(out_w) * static_cast<size_t>(out_h) * 4;
  auto bytes = std::make_shared<std::vector<uint8_t>>(8 + pixel_bytes);
  std::memcpy(bytes->data(), &out_w, sizeof(out_w));
  std::memcpy(bytes->data() + 4, &out_h, sizeof(out_h));
  DownsampleArgbBox(static_cast<const uint8_t*>(pixel_buffer), width, height,
                    bytes->data() + 8, out_w, out_h);
  std::shared_ptr<const std::vector<uint8_t>> result = std::move(bytes);
  if (!volatile_bitmap) {
    std::lock_guard<std::mutex> lock(image_pixels_cache_mu);
    if (image_pixels_cache.size() > 256) {
      for (auto it = image_pixels_cache.begin(); it != image_pixels_cache.end();) {
        if (it->second.expired()) it = image_pixels_cache.erase(it);
        else ++it;
      }
    }
    image_pixels_cache[key] = result;
  }
  return result;
}

// String[] 字段 -> '\n' 连接（菜单标题/建议项镜像）。
std::string JoinStringArray(VArray* array) {
  std::string joined;
  if (array == nullptr) return joined;
  for (int32_t i = 0; i < array->length; i++) {
    ObjHeader* sref = nullptr;
    std::memcpy(&sref, array->data() + static_cast<size_t>(i) * 8, sizeof(sref));
    if (i > 0) joined.push_back('\n');
    if (VString* s = AsGuestString(sref)) {
      joined += Utf16ToUtf8(s->chars(), s->length);
    }
  }
  return joined;
}


// 快照 walk 每帧要维护三个临时表：已访问视图、object_id 碰撞检查、children
// 重建索引。std::unordered_map/set 每个节点一次堆分配；改为开放寻址扁平表，
// 整次快照只分配一块连续数组，避免每帧数百次 malloc/free。
inline size_t FlatPointerHash(const void* p) {
  uint64_t x = reinterpret_cast<uintptr_t>(p) >> 4;
  x ^= x >> 33;
  x *= 0xff51afd7ed558ccdULL;
  x ^= x >> 33;
  return static_cast<size_t>(x);
}

class FlatViewSet {
 public:
  explicit FlatViewSet(size_t expected) {
    size_t cap = 64;
    while (cap < expected * 2) cap <<= 1;
    slots_.assign(cap, nullptr);
    mask_ = cap - 1;
  }
  bool Insert(VObject* view) {
    size_t i = FlatPointerHash(view) & mask_;
    while (slots_[i] != nullptr) {
      if (slots_[i] == view) return false;
      i = (i + 1) & mask_;
    }
    slots_[i] = view;
    return true;
  }

 private:
  std::vector<VObject*> slots_;
  size_t mask_ = 0;
};

class FlatIdViewMap {
 public:
  struct Slot {
    uint32_t id = 0;
    VObject* view = nullptr;
  };
  explicit FlatIdViewMap(size_t expected) {
    size_t cap = 64;
    while (cap < expected * 2) cap <<= 1;
    slots_.assign(cap, Slot{});
    mask_ = cap - 1;
  }
  VObject* Find(uint32_t id) const {
    size_t i = (id * 2654435761u) & mask_;
    while (slots_[i].id != 0) {
      if (slots_[i].id == id) return slots_[i].view;
      i = (i + 1) & mask_;
    }
    return nullptr;
  }
  void Insert(uint32_t id, VObject* view) {
    size_t i = (id * 2654435761u) & mask_;
    while (slots_[i].id != 0) {
      if (slots_[i].id == id) {
        slots_[i].view = view;
        return;
      }
      i = (i + 1) & mask_;
    }
    slots_[i].id = id;
    slots_[i].view = view;
  }

 private:
  std::vector<Slot> slots_;
  size_t mask_ = 0;
};

class FlatIdIndexMap {
 public:
  struct Slot {
    uint32_t id = 0;
    uint32_t index_plus_one = 0;
  };
  explicit FlatIdIndexMap(size_t expected) {
    size_t cap = 64;
    while (cap < expected * 2) cap <<= 1;
    slots_.assign(cap, Slot{});
    mask_ = cap - 1;
  }
  void Insert(uint32_t id, size_t index) {
    size_t i = (id * 2654435761u) & mask_;
    while (slots_[i].id != 0) {
      if (slots_[i].id == id) {
        slots_[i].index_plus_one = static_cast<uint32_t>(index + 1);
        return;
      }
      i = (i + 1) & mask_;
    }
    slots_[i].id = id;
    slots_[i].index_plus_one = static_cast<uint32_t>(index + 1);
  }
  bool Find(uint32_t id, size_t* out_index) const {
    if (id == 0) return false;
    size_t i = (id * 2654435761u) & mask_;
    while (slots_[i].id != 0) {
      if (slots_[i].id == id) {
        *out_index = slots_[i].index_plus_one - 1;
        return true;
      }
      i = (i + 1) & mask_;
    }
    return false;
  }

 private:
  std::vector<Slot> slots_;
  size_t mask_ = 0;
};

void RebuildChildren(std::vector<ViewNode>& nodes) {
  FlatIdIndexMap index(nodes.size() + 16);
  for (size_t i = 0; i < nodes.size(); i++)
    index.Insert(nodes[i].handle.object_id, i);
  for (ViewNode& nd : nodes) {
    nd.children.clear();
    size_t parent_index = 0;
    if (index.Find(nd.parent_id, &parent_index)) {
      nodes[parent_index].children.push_back(nd.handle.object_id);
    }
  }
}


}  // namespace

// guest ImageView 资源 id -> APK 内资源文件字节（PNG 等；宿主解码出画）。
// app APK 取 default_app loader 的 resource_zips（设备/宿主单 app 会话同源）。
// 返回共享不可变缓冲：同一资源在多帧/多节点间复用，避免每帧复制图片字节。
struct ImageResourceCacheKey {
  const void* loader = nullptr;
  uint32_t res_id = 0;
  bool operator==(const ImageResourceCacheKey& o) const {
    return loader == o.loader && res_id == o.res_id;
  }
};
struct ImageResourceCacheKeyHash {
  size_t operator()(const ImageResourceCacheKey& k) const {
    uint64_t h = reinterpret_cast<uintptr_t>(k.loader) >> 4;
    h ^= static_cast<uint64_t>(k.res_id) * 0x9e3779b97f4a7c15ull;
    return static_cast<size_t>(h ^ (h >> 32));
  }
};
std::shared_ptr<const std::vector<uint8_t>> LoadImageResourceBytesShared(
    VMState& state, uint32_t res_id) {
  if (state.linker == nullptr || res_id == 0) return nullptr;
  classpath::LoaderState* st = state.linker->loaders().default_app();
  if (st == nullptr) return nullptr;
  // 有界图片资源字节缓存：旧实现是 thread_local 强引用 map，无容量/字节上限，
  // 长跑时每个被 ImageView/DraweeView 引用过的 APK 资源字节（单张上限 4MB）
  // 永久驻留；应用不断切换页面/换图后宿主 native heap 持续增长。这里改为
  // 12MB 字节预算，超限时先按固定步长淘汰最旧条目（不整表清空，避免热点
  // 资源反复解压/读取 APK）。
  struct ImageResourceCache {
    std::unordered_map<ImageResourceCacheKey,
                       std::shared_ptr<const std::vector<uint8_t>>,
                       ImageResourceCacheKeyHash>
        map;
    std::vector<ImageResourceCacheKey> order;
    size_t bytes = 0;
  };
  static thread_local ImageResourceCache cache;
  constexpr size_t kImageResourceCacheBudget = 12u << 20;
  const ImageResourceCacheKey key{st, res_id};
  auto hit = cache.map.find(key);
  if (hit != cache.map.end()) return hit->second;
  std::string apk;
  for (const std::string& z : st->resource_zips) {
    if (z.size() >= 4 && z.compare(z.size() - 4, 4, ".apk") == 0) {
      apk = z;
      break;
    }
  }
  if (apk.empty()) return nullptr;
  const nestvm::runtime::ResourceSeam* seam = nestvm::runtime::GetResourceSeam();
  if (seam == nullptr || seam->open_resource_file == nullptr) return nullptr;
  std::string entry_path;
  std::string err;
  std::vector<uint8_t> bytes;
  if (!seam->open_resource_file(apk, res_id, &entry_path, &bytes, &err)) return nullptr;
  if (bytes.empty() || bytes.size() > (4u << 20)) return nullptr;
  auto shared = std::make_shared<const std::vector<uint8_t>>(std::move(bytes));
  if (shared->size() > kImageResourceCacheBudget) return shared;
  if (cache.bytes + shared->size() > kImageResourceCacheBudget) {
    // 淘汰约 1/4 预算的旧条目（FIFO），保持热资源命中率同时给新资源腾空间。
    const size_t target = kImageResourceCacheBudget * 3 / 4;
    while (cache.bytes > target && !cache.order.empty()) {
      ImageResourceCacheKey victim = cache.order.front();
      cache.order.erase(cache.order.begin());
      auto it = cache.map.find(victim);
      if (it == cache.map.end()) continue;
      cache.bytes -= it->second->size();
      cache.map.erase(it);
    }
  }
  cache.bytes += shared->size();
  cache.map.emplace(key, shared);
  cache.order.push_back(key);
  return shared;
}

// ---- guest View 树 -> 快照 ----

namespace {
// object_id 必须随 guest View 身份稳定：位置序 id 在树结构变化（插入/删除
// 子树、RecyclerView 复用 item）时整体错位，DiffSnapshots 会把"新节点"
// 误判成"旧节点属性更新"，宿主镜像因此丢失新子树或保留错误类/父级
// （底部导航/空视图子项不物化、"布局有些乱"的根因）。Heap 身份是主键，
// 未登记对象再退回对象地址哈希；同一快照内仍用 map 兜底防碰撞。
uint32_t StableViewId(nestvm::mem::Heap* heap, nestvm::runtime::VObject* view) {
  if (heap != nullptr) {
    uint32_t identity = heap->ObjectIdentity(view);
    if (identity != 0u) return identity;
  }
  uint64_t h = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(view)) >> 4;
  h ^= h >> 33;
  h *= 0xff51afd7ed558ccdULL;
  h ^= h >> 33;
  h *= 0xc4ceb9fe1a85ec53ULL;
  h ^= h >> 33;
  uint32_t id = static_cast<uint32_t>(h);
  if (id == 0u || id == 0xFFFFFFFFu) id ^= 0xa5a5a5a5u;
  return id;
}

uint32_t NextGuestNodeGeneration(nestvm::runtime::VMState& state,
                                 uint32_t object_id,
                                 nestvm::runtime::VObject* view) {
  auto& table = state.guest.view.object_generations;
  auto existing = table.find(object_id);
  if (existing == table.end()) {
    table.emplace(object_id, std::make_pair(view, 1u));
    return 1u;
  }
  if (existing->second.first == view) return existing->second.second;
  uint32_t next = existing->second.second + 1u;
  if (next == 0u) next = 2u;
  existing->second = std::make_pair(view, next);
  return next;
}
}  // namespace

uint32_t GuestStableObjectId(nestvm::runtime::VMState& state,
                             nestvm::runtime::VObject* object) {
  return object == nullptr ? 0 : StableViewId(state.heap, object);
}

ViewSnapshot BuildSnapshotFromGuest(VMState& state, VObject* content_view) {
  ViewSnapshotBuilder snap;
  snap.process_id = static_cast<uint32_t>(state.guest.services.vm_process_id);
  snap.snapshot_id = state.guest.view.next_snapshot_id++;
  snap.frame_token = state.guest.view.frame_token;
  snap.captured_at_nanos =
      std::chrono::duration_cast<std::chrono::nanoseconds>(
          std::chrono::steady_clock::now().time_since_epoch())
          .count();
  uint32_t accent_color = 0;
  const std::string apk_path = GuestApkPath(state.linker);
  if (!apk_path.empty()) {
    nestvm::runtime::ResolveThemeColorAttr(apk_path, nestvm::runtime::GetAppThemeResId(),
                                          0x01010435 /* android:colorAccent */, &accent_color);
  }
  // 点击登记表代号推进（walk 到的视图标记为本代活视图；离树旧视图随后淘汰）。
  BeginGuestSnapshotWalk(state);
  snap.nodes.reserve(768);
  FlatIdViewMap used_ids(1024);
  FlatViewSet visited_views(1024);
  std::function<void(VObject*, uint32_t, uint32_t)> walk =
      [&](VObject* view, uint32_t parent_id, uint32_t child_index) {
        if (view == nullptr) return;
        // 同一视图对象可能同时作为 content_view 与 dialog/popup 根被遍历
        // （或出现在多条窗口登记里）。重复遍历必须跳过，否则会沿用同一
        // object_id 产出重复节点，导致宿主 SceneReader 整帧拒绝。
        if (!visited_views.Insert(view)) return;
        ViewNode nd = nestvm::bridge::AcquirePooledViewNode();
        // 池化节点保留上一帧 props 容量（通常 64~128 槽）；首次构造预留 64，
        // 避免 8->16->32->64 多次扩容拷贝/释放（实测 28s 7.5 万次/330MB churn）。
        if (nd.props.capacity() < 8) nd.props.reserve(8);
        uint32_t object_id = StableViewId(state.heap, view);
        VObject* clash = used_ids.Find(object_id);
        while (clash != nullptr && clash != view) {
          ++object_id;
          if (object_id == 0u || object_id == 0xFFFFFFFFu) object_id = 1;
          clash = used_ids.Find(object_id);
        }
        used_ids.Insert(object_id, view);
        nd.handle.object_id = object_id;
        nd.node_generation = NextGuestNodeGeneration(state, object_id, view);
        nd.parent_id = parent_id;
        nd.child_index = child_index;
        nd.guest_view_id = ViewI(view, "mId");
        // 类名（descriptor 末段）：Landroid/widget/TextView; -> "TextView"
        const std::string& desc = view->klass != nullptr ? view->klass->descriptor : "";
        size_t slash = desc.rfind('/');
        size_t semi = desc.rfind(';');
        if (semi == std::string::npos) semi = desc.size();
        nd.class_name = slash == std::string::npos
                            ? desc.substr(0, semi)
                            : desc.substr(slash + 1, semi - slash - 1);
        const QuickClassInfo& cinfo = ClassInfoFor(view->klass);
        auto add = [&](uint16_t key, PropValue v) {
          Prop pr;
          pr.key = key;
          pr.value = std::move(v);
          nd.props.push_back(std::move(pr));
        };
        // WebView：lib 侧 loadData/loadUrl 把 HTML 存在 mUrl 里，宿主
        // SurfaceHostView 正是拿 node.text 当 payload 去 loadData 的。
        // 此前 mUrl 从未导出，WebView 因此永远是空白。
        // 仅 WebView 才把 mUrl 当作内容下发；ImageView 家族（如 DraweeView）也可能
        // 有同名 mUrl 字段保存图片 URL，不能误判成文本节点。
        if (IsWebViewInstance(view)) {
          VString* web = AsGuestString(ViewRef(view, "mData"));
          if (web == nullptr) web = AsGuestString(ViewRef(view, "mUrl"));
          if (web != nullptr) {
            add(kPropText, PropValue::String(Utf16ToUtf8(web->chars(), web->length)));
          }
        }
        // SearchView 的提示词：guest 侧 mQueryHint 是真实状态后才有内容，借
        // kPropText 下发（SearchView 不是 TextView，不会和 mText 冲突），宿主
        // 侧再调 setQueryHint 显示。
        if (FindField(view->klass, "mQueryHint") != nullptr) {
          if (VString* hint = AsGuestString(ViewRef(view, "mQueryHint"))) {
            if (hint->length > 0) {
              add(kPropText, PropValue::String(Utf16ToUtf8(hint->chars(), hint->length)));
            }
          }
        }
        // AOSP 中只有 TextView 家族把 mText 作为界面文本渲染；自定义 View
        // 可以声明同名字段（如底部导航项保存标签文案）但不会由框架绘制，
        // 不能导出成宿主可见文本行，否则会出现重复/错误的文字叠层。
        ObjHeader* text_ref = cinfo.is_text_view ? ViewRef(view, "mText") : nullptr;
        if (text_ref != nullptr) {
          // 注意：target-app 的 strings.xml 里 xml_toggle="ToggleButton"、
          // xml_checkedtext="CheckedTextView" —— 文本与类名相同是应用自己的
          // 取值，不能当"类名误当文本"过滤掉（过滤会让 CheckedTextView 那行
          // 只剩勾选标记、标签消失）。
          add(kPropText, PropValue::String(TextToString(state, text_ref)));
          std::vector<uint8_t> spans = EncodeTextSpans(state, text_ref);
          if (!spans.empty()) add(kPropTextSpans, PropValue::Bytes(std::move(spans)));
        }
        if (cinfo.is_text_clock) {
          if (ObjHeader* time_zone = ViewRef(view, "timeZone")) {
            add(kPropTextClockTimeZone,
                PropValue::String(TextToString(state, time_zone)));
          }
          if (ObjHeader* format_24 = ViewRef(view, "format24Hour")) {
            add(kPropTextClockFormat24,
                PropValue::String(TextToString(state, format_24)));
          }
          if (ObjHeader* format_12 = ViewRef(view, "format12Hour")) {
            add(kPropTextClockFormat12,
                PropValue::String(TextToString(state, format_12)));
          }
        }
        if (cinfo.is_view_animator && FindField(view->klass, "displayedChild") != nullptr) {
          add(kPropDisplayedChild, PropValue::Int(ViewI(view, "displayedChild")));
        }
        NoteGuestView(state, view, object_id);  // object_id -> view 映射（点击回灌查路）
        add(kPropVisibility, PropValue::Int(ViewI(view, "mVisibility")));
        // VmHostView 绑定出的宿主真 View 句柄优先（guest View 实例 -> 句柄）。
        auto host_handle_it = state.guest.view.host_view_handles.find(view);
        if (host_handle_it != state.guest.view.host_view_handles.end() &&
            host_handle_it->second != 0) {
          add(kPropHostViewHandle,
              PropValue::Int(static_cast<int32_t>(host_handle_it->second)));
        }
        if (nestvm::runtime::VField* host_handle =
                FindInstanceField(view->klass, "__hostHandle")) {
          int64_t handle = 0;
          std::memcpy(&handle, view->field_data() + host_handle->offset,
                      sizeof(handle));
          if (handle != 0) {
            add(kPropHostViewHandle,
                PropValue::Int(static_cast<int32_t>(handle)));
          }
        }
        add(kPropScrollAxisHint, PropValue::Int(ScrollAxisHintForView(view)));
        add(kPropBounds, PropValue::Rect(ViewI(view, "mLeft"), ViewI(view, "mTop"),
                                         ViewI(view, "mRight"), ViewI(view, "mBottom")));
        add(kPropPadding,
            PropValue::Rect(ViewI(view, "mPaddingLeft"), ViewI(view, "mPaddingTop"),
                            ViewI(view, "mPaddingRight"), ViewI(view, "mPaddingBottom")));
        add(kPropTextSize, PropValue::Float(ViewF(view, "mTextSize")));
        add(kPropTextColor, PropValue::Int(ViewI(view, "mTextColor")));
        if (FindField(view->klass, "mHint") != nullptr) {
          ObjHeader* hint_ref = ViewRef(view, "mHint");
          if (hint_ref != nullptr) {
            add(kPropHint, PropValue::String(TextToString(state, hint_ref)));
          }
        }
        add(kPropTextColorHint, PropValue::Int(ViewI(view, "mHintTextColor")));
        int32_t node_background_color = ViewI(view, "mBackgroundColor");
        if (parent_id == kNoObject && node_background_color == 0) {
          bool root_has_drawable = false;
          if (VField* root_bg_field = FindInstanceField(view->klass, "mBackground")) {
            root_has_drawable = GetRefField(view, root_bg_field->offset) != nullptr;
          }
          if (!root_has_drawable) {
            int32_t decor_color =
                nestvm::runtime::ActivityWindowBackgroundColorForContent(state, view);
            if (decor_color != 0) node_background_color = decor_color;
          }
        }
        add(kPropBackgroundColor, PropValue::Int(node_background_color));
        // 背景资源/tint、nextFocus、scale 合并为单次辅助状态查找。
        int32_t background_res = 0;
        int32_t background_tint = 0;
        int32_t next_focus_ids[4] = {0, 0, 0, 0};
        float scale_x = 1.0f;
        float scale_y = 1.0f;
        if (FindInstanceField(view->klass, "mScaleX") != nullptr) {
          scale_x = ViewF(view, "mScaleX");
        }
        if (FindInstanceField(view->klass, "mScaleY") != nullptr) {
          scale_y = ViewF(view, "mScaleY");
        }
        if (!state.guest.view.view_aux.empty()) {
          auto aux_it = state.guest.view.view_aux.find(view);
          if (aux_it != state.guest.view.view_aux.end()) {
            const auto &aux = aux_it->second;
            background_res = aux.bg_resource;
            background_tint = aux.bg_tint;
            for (int i = 0; i < 4; ++i) next_focus_ids[i] = aux.next_focus[i];
            if (FindInstanceField(view->klass, "mScaleX") == nullptr) scale_x = aux.scale_x;
            if (FindInstanceField(view->klass, "mScaleY") == nullptr) scale_y = aux.scale_y;
          }
        }
        add(kPropBackgroundTint, PropValue::Int(background_tint));
        add(kPropIsViewGroup, PropValue::Bool(IsViewGroupInstance(view)));
        add(kPropIsImageView, PropValue::Bool(IsImageViewInstance(view)));
        add(kPropIsWebView, PropValue::Bool(IsWebViewInstance(view)));
        add(kPropIsSearchView, PropValue::Bool(IsSearchViewInstance(view)));
        if (IsSearchViewInstance(view)) {
          bool iconified_by_default = true;
          if (FindInstanceField(view->klass, "mIconifiedByDefault") != nullptr) {
            iconified_by_default = ViewI(view, "mIconifiedByDefault") != 0;
          }
          add(kPropSearchIconifiedByDefault,
              PropValue::Bool(iconified_by_default));
        }
        add(kPropIsSeekBar, PropValue::Bool(IsSeekBarInstance(view)));
        add(kPropIsProgressBar, PropValue::Bool(IsProgressBarInstance(view)));
        add(kPropIsRatingBar, PropValue::Bool(IsRatingBarInstance(view)));
        if (ViewI(view, "mPlatformDefaultBackground") != 0) {
          add(kPropPlatformDefaultBackground, PropValue::Bool(true));
        }
        if (IsWebViewInstance(view)) {
          VObject* web_settings =
              reinterpret_cast<VObject*>(ViewRef(view, "mSettings"));
          if (web_settings != nullptr) {
            int32_t flags = 0;
            if (ViewI(web_settings, "mJavaScriptEnabled") != 0) flags |= 1;
            if (ViewI(web_settings, "mDomStorageEnabled") != 0) flags |= 2;
            if (ViewI(web_settings, "mUseWideViewPort") != 0) flags |= 4;
            if (ViewI(web_settings, "mLoadWithOverviewMode") != 0) flags |= 8;
            if (ViewI(web_settings, "mSupportZoom") != 0) flags |= 16;
            if (ViewI(web_settings, "mLoadsImagesAutomatically") != 0) flags |= 32;
            if (ViewI(web_settings, "mMediaPlaybackRequiresUserGesture") != 0) flags |= 64;
            add(kPropWebViewSettings, PropValue::Int(flags));
            int32_t zoom = ViewI(web_settings, "mTextZoom");
            add(kPropWebViewTextZoom, PropValue::Int(zoom > 0 ? zoom : 100));
            ObjHeader* ua = ViewRef(web_settings, "mUserAgent");
            if (ua != nullptr) {
              add(kPropWebViewUserAgent, PropValue::String(TextToString(state, ua)));
            }
          } else {
            add(kPropWebViewSettings, PropValue::Int(32));
            add(kPropWebViewTextZoom, PropValue::Int(100));
          }
          add(kPropWebViewScriptSeq, PropValue::Int(ViewI(view, "mScriptSeq")));
          ObjHeader* script_ref = ViewRef(view, "mScript");
          if (script_ref != nullptr) {
            add(kPropWebViewScript, PropValue::String(TextToString(state, script_ref)));
          }
        }
        ObjHeader* bg_drawable = nullptr;
        if (cinfo.off_background >= 0 && !cinfo.background_overridden) {
          bg_drawable = GetRefField(view, static_cast<uint32_t>(cinfo.off_background));
          if (bg_drawable == nullptr) {
            // 首次（mBackground==null）：走真实方法补齐 ColorDrawable 契约。
            bg_drawable = GuestViewRef(state, view, "getBackground",
                                       "Landroid/graphics/drawable/Drawable;");
          }
        } else {
          bg_drawable = GuestViewRef(state, view, "getBackground",
                                     "Landroid/graphics/drawable/Drawable;");
        }
        if (background_res == 0 && bg_drawable != nullptr) {
          background_res = static_cast<int32_t>(
              ResolveCurrentDrawableResource(bg_drawable));
        }
        // 窗口级背景（主题 windowBackground / BackgroundManager）写在
        // Window.getDecorView() 的 decor 上；宿主快照根是 Activity 内容根。
        // 内容根自身没有背景时，将 decor 背景作为根背景输出。
        if (parent_id == kNoObject && background_res == 0 &&
            ViewI(view, "mBackgroundColor") == 0) {
          bool has_own_bg = false;
          if (cinfo.off_background >= 0) {
            has_own_bg = GetRefField(view, static_cast<uint32_t>(cinfo.off_background)) != nullptr;
          }
          if (!has_own_bg) {
            if (ObjHeader* decor_bg =
                    nestvm::runtime::ActivityWindowBackgroundForContent(state, view)) {
              bg_drawable = decor_bg;
              background_res = static_cast<int32_t>(
                  ResolveCurrentDrawableResource(bg_drawable));
            }
          }
        }
        add(kPropBackgroundResource, PropValue::Int(background_res));
        const int32_t view_w =
            std::max(0, ViewI(view, "mRight") - ViewI(view, "mLeft"));
        const int32_t view_h =
            std::max(0, ViewI(view, "mBottom") - ViewI(view, "mTop"));
        if (bg_drawable != nullptr) {
          nestvm::runtime::RefreshViewDrawableState(state, view);
          // kind=0 表示 guest Drawable 暂无可编码规格；不要下发空规格，
          // 否则宿主会把它当成"背景资源解码失败"并覆盖真实背景/画红框。
          auto encoded = EncodeDrawableSpecShared(state, bg_drawable, view_w, view_h);
          if (encoded != nullptr) {
            add(kPropBackgroundDrawable, PropValue::SharedBytes(std::move(encoded)));
          }
        }
        // View.mForeground：AOSP 在子树之后绘制；已知形状走 DrawableSpec，
        // 应用自定义 Drawable 走 onDrawForeground 录制的命令流。
        ObjHeader* fg_drawable = ViewRef(view, "mForeground");
        if (fg_drawable != nullptr) {
          nestvm::runtime::RefreshViewDrawableState(state, view);
          auto encoded = EncodeDrawableSpecShared(state, fg_drawable, view_w, view_h);
          if (encoded != nullptr) {
            add(kPropForegroundDrawable, PropValue::SharedBytes(std::move(encoded)));
          }
        }
        auto fg_stream = state.guest.render.view_foreground_draws.find(view);
        if (fg_stream != state.guest.render.view_foreground_draws.end()) {
          auto encoded = EncodeDrawStreamCached(
              reinterpret_cast<const void*>(reinterpret_cast<const uint8_t*>(view) + 2),
              fg_stream->second, true);
          if (encoded != nullptr && !encoded->empty()) {
            add(kPropForegroundDraw, PropValue::SharedBytes(encoded));
          }
        }
        auto custom_draw = state.guest.render.view_draws.find(view);
        if (custom_draw != state.guest.render.view_draws.end()) {
          auto encoded = EncodeDrawStreamCached(view, custom_draw->second, false);
          // 空命令流也是有效状态：增量 patch 必须显式下发空值，才能清掉
          // 上一帧仍有焦点时的覆盖层。
          add(kPropCustomDraw, PropValue::SharedBytes(encoded));
        }
        auto overlay_draw = state.guest.render.view_overlay_draws.find(view);
        if (overlay_draw != state.guest.render.view_overlay_draws.end()) {
          auto encoded = EncodeDrawStreamCached(
              reinterpret_cast<const void*>(reinterpret_cast<const uint8_t*>(view) + 1),
              overlay_draw->second, true);
          add(kPropOverlayDraw, PropValue::SharedBytes(encoded));
        }
        if (accent_color != 0) add(kPropAccentColor, PropValue::Int(accent_color));
        if (cinfo.is_text_view) {
          int32_t text_style = 0;
          if (!state.guest.view.view_text_style.empty()) {
            auto it = state.guest.view.view_text_style.find(view);
            if (it != state.guest.view.view_text_style.end()) text_style = it->second;
          }
          std::string font_family;
          if (!state.guest.view.view_font_family.empty()) {
            auto it = state.guest.view.view_font_family.find(view);
            if (it != state.guest.view.view_font_family.end()) font_family = it->second;
          }
          std::string custom_font;
          if (cinfo.off_typeface >= 0) {
            ObjHeader* typeface_ref =
                GetRefField(view, static_cast<uint32_t>(cinfo.off_typeface));
            if (typeface_ref != nullptr && typeface_ref->klass != nullptr) {
              VField* file_field =
                  FindInstanceFieldLit(typeface_ref->klass, "mFontFile");
              if (file_field != nullptr) {
                ObjHeader* file_ref = GetRefField(
                    reinterpret_cast<VObject*>(typeface_ref), file_field->offset);
                if (file_ref != nullptr && file_ref->klass != nullptr &&
                    file_ref->klass->descriptor == "Ljava/lang/String;") {
                  custom_font = static_cast<VString*>(file_ref)->ToModifiedUtf8();
                }
              }
              // 程序化 setTypeface(Typeface.create("sans-serif-medium", ...))
              // 不在 inflate 属性表里；从 Typeface 实例补全字族与粗斜体态。
              if (font_family.empty()) {
                VField* family_field =
                    FindInstanceFieldLit(typeface_ref->klass, "mFamilyName");
                if (family_field != nullptr) {
                  ObjHeader* family_ref = GetRefField(
                      reinterpret_cast<VObject*>(typeface_ref), family_field->offset);
                  if (family_ref != nullptr && family_ref->klass != nullptr &&
                      family_ref->klass->descriptor == "Ljava/lang/String;") {
                    font_family = static_cast<VString*>(family_ref)->ToModifiedUtf8();
                  }
                }
              }
              VField* style_field =
                  FindInstanceFieldLit(typeface_ref->klass, "mStyle");
              if (style_field != nullptr) {
                text_style |= static_cast<int32_t>(LocalGetIField(
                    reinterpret_cast<VObject*>(typeface_ref),
                    static_cast<uint32_t>(style_field->offset))) & 3;
              }
            }
          }
          add(kPropTextStyle, PropValue::Int(text_style));
          add(kPropFontFamily, PropValue::String(std::move(font_family)));
          if (!custom_font.empty()) {
            add(kPropCustomFont, PropValue::String(std::move(custom_font)));
          }
        }
        if (cinfo.is_text_view && cinfo.off_text >= 0) {
          bool include_padding = true;
          if (!state.guest.view.view_include_font_padding.empty()) {
            auto it = state.guest.view.view_include_font_padding.find(view);
            if (it != state.guest.view.view_include_font_padding.end()) {
              include_padding = it->second;
            }
          }
          add(kPropIncludeFontPadding, PropValue::Bool(include_padding));
          float spacing_extra = 0.0f;
          if (!state.guest.view.view_line_spacing_extra.empty()) {
            auto it = state.guest.view.view_line_spacing_extra.find(view);
            if (it != state.guest.view.view_line_spacing_extra.end()) {
              spacing_extra = it->second;
            }
          }
          float spacing_multiplier = 1.0f;
          if (!state.guest.view.view_line_spacing_multiplier.empty()) {
            auto it = state.guest.view.view_line_spacing_multiplier.find(view);
            if (it != state.guest.view.view_line_spacing_multiplier.end()) {
              spacing_multiplier = it->second;
            }
          }
          std::vector<uint8_t> spacing;
          PutF32(&spacing, spacing_extra);
          PutF32(&spacing, spacing_multiplier);
          add(kPropLineSpacing, PropValue::Bytes(std::move(spacing)));
          float letter_spacing = 0.0f;
          if (!state.guest.view.view_letter_spacing.empty()) {
            auto it = state.guest.view.view_letter_spacing.find(view);
            if (it != state.guest.view.view_letter_spacing.end()) {
              letter_spacing = it->second;
            }
          }
          add(kPropLetterSpacing, PropValue::Float(letter_spacing));
        }
        add(kPropAlpha, PropValue::Float(ViewF(view, "mAlpha")));
        add(kPropRotation, PropValue::Float(
            cinfo.off_rotation >= 0
                ? LocalGetFField(view, static_cast<uint32_t>(cinfo.off_rotation))
                : GuestViewFloat(state, view, "getRotation", 0.0f)));
        float elevation = ViewF(view, "mElevation");
        if (!state.guest.view.view_elevation.empty()) {
          auto it = state.guest.view.view_elevation.find(view);
          if (it != state.guest.view.view_elevation.end()) elevation = it->second;
        }
        add(kPropElevation, PropValue::Float(elevation));
        float translation_z = ViewF(view, "mTranslationZ");
        if (!state.guest.view.view_translation_z.empty()) {
          auto it = state.guest.view.view_translation_z.find(view);
          if (it != state.guest.view.view_translation_z.end()) {
            translation_z = it->second;
          }
        }
        add(kPropTranslationZ, PropValue::Float(translation_z));
        add(kPropScroll, PropValue::Point(ViewI(view, "mScrollX"), ViewI(view, "mScrollY")));
        auto overscroll = state.guest.input.view_overscroll.end();
        if (!state.guest.input.view_overscroll.empty()) {
          overscroll = state.guest.input.view_overscroll.find(view);
        }
#if defined(__ANDROID__)
        if (overscroll != state.guest.input.view_overscroll.end()) {
          state.guest.input.overscroll_snapshot_seen = true;
          state.guest.input.overscroll_age_ms = 0;
        }
#endif
        add(kPropOverscroll,
            overscroll == state.guest.input.view_overscroll.end()
                ? PropValue::Point(0, 0)
                : PropValue::Point(overscroll->second.first,
                                   overscroll->second.second));
        add(kPropMeasured,
            PropValue::Point(ViewI(view, "mMeasuredWidth"), ViewI(view, "mMeasuredHeight")));
        add(kPropOrientation, PropValue::Int(ViewI(view, "mOrientation")));
        int32_t layout_kind = LayoutKindOf(view);
        add(kPropLayoutKind, PropValue::Int(layout_kind));
        // clipChildren is a ViewGroup property, not a layout-kind property.
        // Custom containers (AutoGridLayout/CenteredColumn/etc.) also expose it
        // and rely on false to let focus glow draw outside child bounds.
        if (FindField(view->klass, "mChildren") != nullptr) {
          bool clip_children = true;
          if (!state.guest.view.view_clip_children.empty()) {
            auto it = state.guest.view.view_clip_children.find(view);
            if (it != state.guest.view.view_clip_children.end()) {
              clip_children = it->second;
            }
          }
          add(kPropClipChildren, PropValue::Bool(clip_children));
        }
        VObject* lp = reinterpret_cast<VObject*>(ViewRef(view, "mLayoutParams"));
        if (lp != nullptr) {
          add(kPropLayoutParams, PropValue::Point(ViewI(lp, "width"), ViewI(lp, "height")));
          add(kPropLayoutGravity, PropValue::Int(ViewI(lp, "gravity")));
          add(kPropLayoutMargins,
              PropValue::Rect(ViewI(lp, "leftMargin"), ViewI(lp, "topMargin"),
                              ViewI(lp, "rightMargin"), ViewI(lp, "bottomMargin")));
          add(kPropLayoutWeight, PropValue::Float(ViewF(lp, "weight")));
        }
        bool has_click = false;
        bool has_long_click = false;
        if (!state.guest.view.click_entries.empty()) {
          auto ce = state.guest.view.click_entries.find(view);
          if (ce != state.guest.view.click_entries.end()) {
            if (ce->second.listener != nullptr) has_click = true;
            if (ce->second.long_listener != nullptr) has_long_click = true;
          }
        }
        if (!has_click) {
          if (cinfo.off_on_click_listener >= 0 &&
              GetRefField(view, static_cast<uint32_t>(cinfo.off_on_click_listener)) !=
                  nullptr) {
            has_click = true;
          } else if (cinfo.off_navigation_click_listener >= 0 &&
                     GetRefField(view, static_cast<uint32_t>(
                                          cinfo.off_navigation_click_listener)) !=
                         nullptr) {
            has_click = true;
          } else if (cinfo.is_compound_button) {
            has_click = true;
          }
        }
        if (!has_long_click && cinfo.off_on_long_click_listener >= 0 &&
            GetRefField(view, static_cast<uint32_t>(
                                 cinfo.off_on_long_click_listener)) != nullptr) {
          has_long_click = true;
        }
        // AOSP View.isClickable/isLongClickable = 对应字段 || 已注册监听器；
        // 仅看监听器会漏掉 setClickable(true) 的控件语义与触摸消费。
        if (cinfo.off_clickable >= 0
                && LocalGetIField(view, static_cast<uint32_t>(cinfo.off_clickable)) != 0) {
          has_click = true;
        } else if (cinfo.off_clickable < 0) {
          if (GuestViewBool(state, view, "isClickable", false)) has_click = true;
        }
        if (cinfo.off_long_clickable >= 0
                && LocalGetIField(view, static_cast<uint32_t>(cinfo.off_long_clickable)) != 0) {
          has_long_click = true;
        } else if (cinfo.off_long_clickable < 0) {
          if (GuestViewBool(state, view, "isLongClickable", false)) has_long_click = true;
        }
        add(kPropHasClickListener, PropValue::Bool(has_click));
        add(kPropHasLongClickListener, PropValue::Bool(has_long_click));
        add(kPropHasItemClick,
            PropValue::Bool(
                cinfo.off_on_item_click_listener >= 0 &&
                GetRefField(view, static_cast<uint32_t>(
                                     cinfo.off_on_item_click_listener)) != nullptr));
        add(kPropGravity, PropValue::Int(ViewI(view, "mGravity")));
        int32_t image_res = ViewI(view, "mImageResource");
        ObjHeader* drawable = ViewRef(view, "mDrawable");
        if (image_res == 0) {
          // setImageDrawable 路径（AppCompatImageView + Resources.getDrawable，
          // 以及 Fresco 等把实际 Drawable 藏在 holder/hierarchy/Drawable[] 内的
          // 容器）：登记过 resId 时投影给宿主，由宿主持 guest APK 真实资源表
          // 装载（XML vector/shape/位图的通用出画通路）。
          image_res = static_cast<int32_t>(ResolveCurrentDrawableResource(drawable));
        }
        {
          // TextView compound drawables（drawableStart/End/Top/Bottom）：
          // 数组元素 Drawable 经 ResolveGuestDrawableResource 取回 guest APK
          // 资源 id，宿主按同一资源表装载并绘制图标（含 tint/padding）。
          ObjHeader* cd = ViewRef(view, "mCompoundDrawablesRelative");
          if (cd == nullptr) cd = ViewRef(view, "mCompoundDrawables");
          if (cd != nullptr && cd->klass != nullptr && cd->klass->is_array) {
            VArray* arr = reinterpret_cast<VArray*>(cd);
            int32_t ids[4] = {0, 0, 0, 0};
            bool any = false;
            for (int32_t i = 0; i < arr->length && i < 4; ++i) {
              uint64_t raw = arr->load_raw(i);
              ObjHeader* elem = nullptr;
              std::memcpy(&elem, &raw, sizeof(elem));
              if (elem == nullptr) continue;
              ids[i] = static_cast<int32_t>(nestvm::runtime::ResolveGuestDrawableResource(
                  reinterpret_cast<VObject*>(elem)));
              if (ids[i] != 0) any = true;
            }
            if (any) {
              int32_t packed[6] = {ids[0], ids[1], ids[2], ids[3],
                                   ViewI(view, "mCompoundDrawablePadding"),
                                   ViewI(view, "mCompoundDrawableTintColor")};
              std::vector<uint8_t> bytes(sizeof(packed));
              std::memcpy(bytes.data(), packed, sizeof(packed));
              add(kPropCompoundDrawables, PropValue::Bytes(std::move(bytes)));
            }
          }
        }
        add(kPropImageResource, PropValue::Int(image_res));
        {
          int32_t image_tint = ViewI(view, "mImageTintColor");
          if (image_tint == 0 && drawable != nullptr) {
            image_tint = ViewI(reinterpret_cast<VObject*>(drawable), "mColorFilterColor");
          }
          if (image_tint != 0) {
            add(kPropImageTint, PropValue::Int(image_tint));
          }
        }
        // 通用 Drawable 持有者解析：mDrawable 指向的层级/Drawable[] 内实际
        // 绘制的 BitmapDrawable（Fresco/DrawableWrapper 等）。
        VObject* bitmap_obj = drawable != nullptr
            ? nestvm::runtime::FindGuestBitmapInGraph(
                  reinterpret_cast<VObject*>(drawable))
            : nullptr;
        ObjHeader* bitmap_ref = ViewRef(view, "mBitmap");
        if (bitmap_ref == nullptr && bitmap_obj != nullptr) {
          bitmap_ref = reinterpret_cast<ObjHeader*>(bitmap_obj);
        }
        bool image_payload_emitted = false;
        if (bitmap_ref != nullptr) {
          VObject* bitmap = reinterpret_cast<VObject*>(bitmap_ref);
          VArray* encoded = reinterpret_cast<VArray*>(ViewRef(bitmap, "mEncodedBytes"));
          if (encoded != nullptr && encoded->length > 0 && encoded->length <= (8 << 20)) {
            std::vector<uint8_t> bytes;
            const int32_t n = encoded->length;
            bytes.resize(static_cast<size_t>(n));
            if (encoded->elem_size_bytes() == 1) {
              // byte[] guest 数组按紧凑 1 字节元素连续排布：整块拷贝，
              // 不再逐字节做边界检查的 load_raw（大图每帧数百 KB）。
              std::memcpy(bytes.data(), encoded->data(), static_cast<size_t>(n));
            } else {
              for (int32_t i = 0; i < n; i++) bytes[i] = ArrayU8(encoded, i);
            }
            add(kPropImageBytes, PropValue::Bytes(std::move(bytes)));
            image_payload_emitted = true;
          } else {
            auto pixels = EncodeImagePixelsForBounds(
                bitmap_ref, ViewI(view, "mMeasuredWidth"),
                ViewI(view, "mMeasuredHeight"));
            if (pixels != nullptr && !pixels->empty()) {
              add(kPropImagePixels, PropValue::SharedBytes(std::move(pixels)));
              image_payload_emitted = true;
            }
          }
        }
        if (!image_payload_emitted && image_res != 0) {
          auto image_bytes =
              LoadImageResourceBytesShared(state, static_cast<uint32_t>(image_res));
          if (image_bytes != nullptr && image_bytes->size() >= 4) {
            // XML 资源字节交给宿主 drawableLoader（kPropImageResource）装载；
            // 只对真实编码位图下发 kPropImageBytes，避免宿主 decode 失败标错。
            const std::vector<uint8_t>& b = *image_bytes;
            const bool raster = b.size() >= 4 &&
                ((b[0] == 0x89 && b[1] == 'P' && b[2] == 'N' && b[3] == 'G') ||
                 (b[0] == 0xff && b[1] == 0xd8) ||
                 (b[0] == 'G' && b[1] == 'I' && b[2] == 'F') ||
                 (b[0] == 'B' && b[1] == 'M') ||
                 (b.size() >= 12 && b[0] == 'R' && b[1] == 'I' &&
                  b[2] == 'F' && b[3] == 'F'));
            if (raster) {
              add(kPropImageBytes, PropValue::SharedBytes(std::move(image_bytes)));
            }
          }
        }
        const bool surface_view =
            cinfo.is_surface_view || FindField(view->klass, "mSurface") != nullptr;
        if (surface_view) {
          ObjHeader* surface_ref = ViewRef(view, "mSurface");
          if (surface_ref == nullptr) {
            surface_ref = ViewRef(view, "mSurfaceTexture");
          }
          ObjHeader* surface_bitmap = nullptr;
          bool external_active = false;
          uint32_t guest_surface_id = 0;
          if (surface_ref != nullptr && surface_ref->klass != nullptr) {
            VObject* guest_surface = reinterpret_cast<VObject*>(surface_ref);
            if (surface_ref->klass->descriptor == "Landroid/view/Surface;") {
              surface_bitmap = ViewRef(guest_surface, "mBitmap");
              ObjHeader* texture = ViewRef(guest_surface, "mSurfaceTexture");
              if (texture != nullptr && texture->klass != nullptr) {
                VObject* guest_texture = reinterpret_cast<VObject*>(texture);
                // 宿主 SurfaceHostView 按 SurfaceTexture 的稳定 id 注册
                // ANativeWindow；guest 侧（libpag 等）从 SurfaceTexture 构造
                // 临时 Surface 再调 ANativeWindow_fromSurface，两边都按
                // SurfaceTexture id 对齐。
                guest_surface_id = StableViewId(state.heap, guest_texture);
                external_active =
                    state.guest.render.egl_external_surface_objects.count(
                        guest_surface) != 0 ||
                    state.guest.render.egl_external_surface_objects.count(
                        guest_texture) != 0;
                if (surface_bitmap == nullptr) {
                  surface_bitmap = ViewRef(guest_texture, "mBitmap");
                }
              } else {
                guest_surface_id = StableViewId(state.heap, guest_surface);
                external_active =
                    state.guest.render.egl_external_surface_objects.count(
                        guest_surface) != 0;
              }
            } else if (surface_ref->klass->descriptor ==
                       "Landroid/graphics/SurfaceTexture;") {
              guest_surface_id = StableViewId(state.heap, guest_surface);
              external_active =
                  state.guest.render.egl_external_surface_objects.count(
                      guest_surface) != 0;
              surface_bitmap = ViewRef(guest_surface, "mBitmap");
            }
          }
          if (guest_surface_id != 0) {
            add(kPropGuestSurfaceObjectId,
                PropValue::Int(static_cast<int32_t>(guest_surface_id)));
          }
          add(kPropGuestSurfaceExternalActive, PropValue::Bool(external_active));
          // guest_surface_id 非 0 的节点统一走宿主 SurfaceHostView 通道（外部
          // Surface 直连 ANativeWindow 或等待 EGL 激活）；mBitmap 只是占位/
          // 回灌缓冲，宿主 pattern 不消费 kPropSurfacePixels。此前每帧整屏
          // 编码 10MB 纯属浪费，且早期帧残留会占住句柄表/堆几十 MB。
          if (surface_bitmap != nullptr && guest_surface_id == 0 && !external_active) {
            auto pixels = EncodeBitmapPixels(surface_bitmap);
            if (pixels != nullptr && !pixels->empty()) {
              add(kPropSurfacePixels, PropValue::SharedBytes(std::move(pixels)));
            }
          }
        }
        if (FindField(view->klass, "mScaleType") != nullptr) {
          add(kPropImageScaleType,
              PropValue::Int(EnumOrdinal(ViewRef(view, "mScaleType"))));
        }
        if (VArray* radii = reinterpret_cast<VArray*>(ViewRef(view, "radiiPx"))) {
          if (radii->length == 8) {
            std::vector<uint8_t> encoded;
            for (int32_t i = 0; i < 8; i++) PutF32(&encoded, ArrayF(radii, i));
            add(kPropImageRadii, PropValue::Bytes(std::move(encoded)));
          }
        }
        // 复用 progress/progress_max 两个既有槽回灌 NumberPicker（值/上限）与
        // CalendarView（日期按天折算），避免为一个控件新增字段、动 full/patch
        // 两条编码路径。
        if (FindField(view->klass, "mValue") != nullptr &&
            FindField(view->klass, "mMaxValue") != nullptr) {
          add(kPropProgress, PropValue::Int(ViewI(view, "mValue")));
          add(kPropProgressMax, PropValue::Int(ViewI(view, "mMaxValue")));
          // NumberPicker 不消费 num_stars 槽，借它回灌最小可选值（guest 常设 1）。
          if (FindField(view->klass, "mMinValue") != nullptr) {
            add(kPropNumStars, PropValue::Int(ViewI(view, "mMinValue")));
          }
        } else if (FindField(view->klass, "mDateDays") != nullptr) {
          add(kPropProgress, PropValue::Int(ViewI(view, "mDateDays")));
          if (FindField(view->klass, "mFirstDayOfWeek") != nullptr) {
            add(kPropCalendarFirstDayOfWeek, PropValue::Int(ViewI(view, "mFirstDayOfWeek")));
          }
          if (FindField(view->klass, "mShowWeekNumber") != nullptr) {
            add(kPropCalendarShowWeekNumber,
                PropValue::Bool(ViewI(view, "mShowWeekNumber") != 0));
          }
          if (FindField(view->klass, "mShownWeekCount") != nullptr) {
            add(kPropCalendarShownWeekCount, PropValue::Int(ViewI(view, "mShownWeekCount")));
          }
          if (FindField(view->klass, "mSelectedWeekBackgroundColor") != nullptr) {
            add(kPropCalendarSelectedWeekBg,
                PropValue::Int(ViewI(view, "mSelectedWeekBackgroundColor")));
          }
          if (FindField(view->klass, "mFocusedMonthDateColor") != nullptr) {
            add(kPropCalendarFocusedMonthColor,
                PropValue::Int(ViewI(view, "mFocusedMonthDateColor")));
          }
          if (FindField(view->klass, "mUnfocusedMonthDateColor") != nullptr) {
            add(kPropCalendarUnfocusedMonthColor,
                PropValue::Int(ViewI(view, "mUnfocusedMonthDateColor")));
          }
          if (FindField(view->klass, "mSelectedDateVerticalBarColor") != nullptr) {
            add(kPropCalendarSelectedDateBar,
                PropValue::Int(ViewI(view, "mSelectedDateVerticalBarColor")));
          }
          if (FindField(view->klass, "mWeekDayTextColor") != nullptr) {
            add(kPropCalendarWeekDayColor, PropValue::Int(ViewI(view, "mWeekDayTextColor")));
          }
        } else {
          add(kPropProgress, PropValue::Int(ViewI(view, "mProgress")));
          if (FindField(view->klass, "mMax") != nullptr) {
            add(kPropProgressMax, PropValue::Int(ViewI(view, "mMax")));
          }
        }
        if (FindField(view->klass, "mCurrentItem") != nullptr) {
          add(kPropPagerItem, PropValue::Int(ViewI(view, "mCurrentItem")));
        }
        if (FindField(view->klass, "mCheckedId") != nullptr) {
          add(kPropRadioCheckedId, PropValue::Int(ViewI(view, "mCheckedId")));
        }
        if (FindField(view->klass, "mNumColumns") != nullptr) {
          add(kPropGridColumns, PropValue::Int(ViewI(view, "mNumColumns")));
        }
        if (cinfo.is_grid_layout && FindField(view->klass, "columnCount") != nullptr) {
          add(kPropGridColumns, PropValue::Int(ViewI(view, "columnCount")));
        }
        if (FindField(view->klass, "mSelectedPosition") != nullptr) {
          int32_t selected_position = -1;
          std::vector<std::string> adapter_items =
              nestvm::runtime::ProjectGuestSpinnerItems(state, view, &selected_position);
          std::string joined_items;
          for (size_t i = 0; i < adapter_items.size(); i++) {
            if (i != 0) joined_items.push_back('\n');
            joined_items += adapter_items[i];
          }
          add(kPropAdapterItems, PropValue::String(std::move(joined_items)));
          add(kPropAdapterSelection, PropValue::Int(selected_position));
        }
        if (cinfo.is_stack_view && FindField(view->klass, "mAdapter") != nullptr) {
          int32_t selected_position = -1;
          std::vector<std::string> adapter_items =
              nestvm::runtime::ProjectGuestSpinnerItems(state, view, &selected_position);
          std::string joined_items;
          for (size_t i = 0; i < adapter_items.size(); i++) {
            if (i != 0) joined_items.push_back('\n');
            joined_items += adapter_items[i];
          }
          add(kPropAdapterItems, PropValue::String(std::move(joined_items)));
          add(kPropAdapterSelection, PropValue::Int(selected_position));
        }
        // RatingBar：rating/numStars（宿主原生星级拖拽回灌）。
        if (FindField(view->klass, "mRating") != nullptr) {
          add(kPropRating, PropValue::Float(ViewF(view, "mRating")));
        }
        if (FindField(view->klass, "mNumStars") != nullptr) {
          add(kPropNumStars, PropValue::Int(ViewI(view, "mNumStars")));
        }
        // CompoundButton/CheckedTextView 选中态（宿主可勾选控件状态同步）。
        if (FindField(view->klass, "mChecked") != nullptr) {
          add(kPropChecked, PropValue::Bool(ViewI(view, "mChecked") != 0));
          add(kPropCheckable, PropValue::Bool(true));
        }
        // CompoundButton 的 android:button 自定义 drawable（CheckBox/RadioButton 等）。
        if (FindField(view->klass, "mButtonResource") != nullptr) {
          add(kPropButtonDrawableResource, PropValue::Int(ViewI(view, "mButtonResource")));
        }
        if (FindField(view->klass, "mThumbResource") != nullptr) {
          add(kPropThumbDrawableResource, PropValue::Int(ViewI(view, "mThumbResource")));
        }
        if (FindField(view->klass, "mTrackResource") != nullptr) {
          add(kPropTrackDrawableResource, PropValue::Int(ViewI(view, "mTrackResource")));
        }
        add(kPropViewInputType, PropValue::Int(ViewI(view, "mInputType")));
        add(kPropMaxLines, PropValue::Int(ViewI(view, "mMaxLines")));
        if (ObjHeader* ellipsize = ViewRef(view, "mEllipsize")) {
          add(kPropEllipsize, PropValue::Int(EnumOrdinal(ellipsize)));
        }
        // DrawerLayout 开合态（宿主真 androidx DrawerLayout 按此状态开合；
        // 宿主手势开合经 nativeDispatchViewDrawer 反向回灌 guest）。
        if (FindField(view->klass, "mDrawerOpen") != nullptr) {
          add(kPropDrawerOpen, PropValue::Bool(ViewI(view, "mDrawerOpen") != 0));
        }
        // Toolbar：标题/子标题/导航点击/菜单项标题（宿主真 Toolbar 重建）。
        // 仅真实 Toolbar 家族才把 mTitle 当标题；普通自定义 View 也可能
        // 声明 mTitle 保存自身标签（如底部导航项），不能导出成可见标题。
        if (cinfo.is_toolbar) {
        if (VString* title = AsGuestString(ViewRef(view, "mTitle"))) {
          add(kPropText, PropValue::String(Utf16ToUtf8(title->chars(), title->length)));
        }
        if (VString* subtitle = AsGuestString(ViewRef(view, "mSubtitle"))) {
          add(kPropSubtitle,
              PropValue::String(Utf16ToUtf8(subtitle->chars(), subtitle->length)));
        }
        if (FindField(view->klass, "mNavigationClickListener") != nullptr) {
          add(kPropNavClick,
              PropValue::Bool(ViewRef(view, "mNavigationClickListener") != nullptr));
          add(kPropNavIcon, PropValue::Bool(ViewI(view, "mNavigationIconSet") != 0));
          // 溢出图标着色：此前宿主把 #666666 写死在绘制代码里，换主题即失效。
          if (FindField(view->klass, "mOverflowIconTint") != nullptr) {
            add(kPropIconTint, PropValue::Int(ViewI(view, "mOverflowIconTint")));
          }
        }
        if (VObject* menu = reinterpret_cast<VObject*>(ViewRef(view, "mMenu"))) {
          VArray* titles = reinterpret_cast<VArray*>(ViewRef(menu, "mTitleArray"));
          if (titles != nullptr) {
            add(kPropMenuItems, PropValue::String(JoinStringArray(titles)));
          }
        }
        }
        // AutoCompleteTextView：建议项镜像（宿主重建原生下拉项）。
        if (VArray* suggestions = reinterpret_cast<VArray*>(ViewRef(view, "mSuggestions"))) {
          add(kPropSuggestions, PropValue::String(JoinStringArray(suggestions)));
        }
        // DatePicker / TimePicker：状态字段（宿主原生选择器同步）。
        if (FindField(view->klass, "mYear") != nullptr &&
            FindField(view->klass, "mMonth") != nullptr &&
            FindField(view->klass, "mDay") != nullptr) {
          add(kPropDate, PropValue::Rect(ViewI(view, "mYear"), ViewI(view, "mMonth"),
                                         ViewI(view, "mDay"), 0));
        }
        if (FindField(view->klass, "mDatePickerMode") != nullptr) {
          add(kPropDatePickerMode, PropValue::Int(ViewI(view, "mDatePickerMode")));
        }
        if (FindField(view->klass, "mTimePickerMode") != nullptr) {
          add(kPropTimePickerMode, PropValue::Int(ViewI(view, "mTimePickerMode")));
        }
        if (FindField(view->klass, "mHour") != nullptr &&
            FindField(view->klass, "mMinute") != nullptr) {
          add(kPropTime, PropValue::Point(ViewI(view, "mHour"), ViewI(view, "mMinute")));
        }
        VString* video_path = reinterpret_cast<VString*>(ViewRef(view, "mVideoPath"));
        if (video_path != nullptr && video_path->length > 0) {
          add(kPropVideoPath,
              PropValue::String(Utf16ToUtf8(video_path->chars(), video_path->length)));
          add(kPropVideoSeek, PropValue::Int(ViewI(view, "mVideoSeek")));
          add(kPropVideoPlaying, PropValue::Bool(ViewI(view, "mVideoPlaying") != 0));
        }
        add(kPropTranslation,
            PropValue::Point(static_cast<int32_t>(ViewF(view, "mTranslationX")),
                             static_cast<int32_t>(ViewF(view, "mTranslationY"))));
        bool focused = false;
        if (cinfo.off_focused >= 0 &&
            LocalGetIField(view, static_cast<uint32_t>(cinfo.off_focused)) != 0) {
          focused = true;
        } else if (cinfo.off_focused_by_default >= 0 &&
                   LocalGetIField(
                       view, static_cast<uint32_t>(cinfo.off_focused_by_default)) != 0) {
          focused = true;
        } else if (!state.guest.view.view_focused.empty()) {
          auto it = state.guest.view.view_focused.find(view);
          if (it != state.guest.view.view_focused.end()) focused = it->second;
        }
        add(kPropFocused, PropValue::Bool(focused));
        bool focusable = false;
        if (cinfo.off_focusable >= 0 &&
            LocalGetIField(view, static_cast<uint32_t>(cinfo.off_focusable)) != 0) {
          focusable = true;
        } else if (!state.guest.view.view_focusable.empty()) {
          auto it = state.guest.view.view_focusable.find(view);
          if (it != state.guest.view.view_focusable.end() && it->second) {
            focusable = true;
          }
        }
        if (!focusable && cinfo.is_edit_text_like) focusable = true;
        add(kPropFocusable, PropValue::Bool(focusable));
        add(kPropEnabled,
            PropValue::Bool(cinfo.off_enabled >= 0
                                ? LocalGetIField(view, static_cast<uint32_t>(cinfo.off_enabled)) != 0
                                : GuestViewBool(state, view, "isEnabled", true)));
        add(kPropSelected,
            PropValue::Bool(cinfo.off_selected >= 0
                                ? LocalGetIField(view, static_cast<uint32_t>(cinfo.off_selected)) != 0
                                : GuestViewBool(state, view, "isSelected", false)));
        add(kPropActivated,
            PropValue::Bool(cinfo.off_activated >= 0
                                ? LocalGetIField(view, static_cast<uint32_t>(cinfo.off_activated)) != 0
                                : GuestViewBool(state, view, "isActivated", false)));
        if (!state.guest.view.view_content_description.empty()) {
          auto it = state.guest.view.view_content_description.find(view);
          if (it != state.guest.view.view_content_description.end() &&
              it->second != nullptr) {
            std::string content_description =
                static_cast<VString*>(it->second)->ToModifiedUtf8();
            if (!content_description.empty()) {
              add(kPropContentDescription, PropValue::String(std::move(content_description)));
            }
          }
        }
        add(kPropAccessibilityImportance,
            PropValue::Int(cinfo.off_important_for_accessibility >= 0
                               ? LocalGetIField(view, static_cast<uint32_t>(
                                                            cinfo.off_important_for_accessibility))
                               : GuestViewInt(state, view, "getImportantForAccessibility", 0)));
        add(kPropAccessibilityLiveRegion,
            PropValue::Int(cinfo.off_accessibility_live_region >= 0
                               ? LocalGetIField(view, static_cast<uint32_t>(
                                                            cinfo.off_accessibility_live_region))
                               : GuestViewInt(state, view, "getAccessibilityLiveRegion", 0)));
        add(kPropFitsSystemWindows,
            PropValue::Bool(cinfo.off_fits_system_windows >= 0
                                ? LocalGetIField(view, static_cast<uint32_t>(
                                                          cinfo.off_fits_system_windows)) != 0
                                : GuestViewBool(state, view, "getFitsSystemWindows", false)));
        add(kPropNextFocusUp, PropValue::Int(next_focus_ids[0]));
        add(kPropNextFocusDown, PropValue::Int(next_focus_ids[1]));
        add(kPropNextFocusLeft, PropValue::Int(next_focus_ids[2]));
        add(kPropNextFocusRight, PropValue::Int(next_focus_ids[3]));
        add(kPropScale,
            PropValue::Point(static_cast<int32_t>(scale_x * 4096.0f),
                             static_cast<int32_t>(scale_y * 4096.0f)));
        {
          const float view_w = static_cast<float>(ViewI(view, "mRight") - ViewI(view, "mLeft"));
          const float view_h = static_cast<float>(ViewI(view, "mBottom") - ViewI(view, "mTop"));
          float pivot_dx = 0.0f;
          float pivot_dy = 0.0f;
          if (FindInstanceField(view->klass, "mPivotExplicitX") != nullptr &&
              ViewI(view, "mPivotExplicitX") != 0) {
            pivot_dx = ViewF(view, "mPivotX") - view_w * 0.5f;
          }
          if (FindInstanceField(view->klass, "mPivotExplicitY") != nullptr &&
              ViewI(view, "mPivotExplicitY") != 0) {
            pivot_dy = ViewF(view, "mPivotY") - view_h * 0.5f;
          }
          if (pivot_dx != 0.0f || pivot_dy != 0.0f) {
            add(kPropPivot,
                PropValue::Point(static_cast<int32_t>(pivot_dx * 4096.0f),
                                 static_cast<int32_t>(pivot_dy * 4096.0f)));
          }
        }

        uint32_t self_id = nd.handle.object_id;
        snap.nodes.push_back(std::move(nd));

        VArray* children = reinterpret_cast<VArray*>(ViewRef(view, "mChildren"));
        if (children != nullptr) {
          const int32_t child_count = children->length;
          std::vector<int32_t> drawing_order;
          if (child_count > 1 && ViewI(view, "mChildrenDrawingOrderEnabled") != 0) {
            drawing_order.resize(static_cast<size_t>(child_count));
            std::vector<uint8_t> used(static_cast<size_t>(child_count), 0);
            int32_t next_natural = 0;
            for (int32_t pos = 0; pos < child_count; ++pos) {
              int32_t candidate = -1;
              nestvm::runtime::Value args[2] = {};
              args[0].i = child_count;
              args[1].i = pos;
              nestvm::runtime::Value out{};
              if (nestvm::runtime::InvokeVirtualByName(
                      state, view, "getChildDrawingOrder", {"I", "I"}, "I",
                      args, 2, &out, kGuestRead)) {
                candidate = out.i;
              }
              if (candidate < 0 || candidate >= child_count ||
                  used[static_cast<size_t>(candidate)] != 0) {
                while (next_natural < child_count &&
                       used[static_cast<size_t>(next_natural)] != 0) {
                  ++next_natural;
                }
                candidate = next_natural < child_count ? next_natural : -1;
                if (candidate < 0) {
                  for (int32_t k = 0; k < child_count; ++k) {
                    if (used[static_cast<size_t>(k)] == 0) {
                      candidate = k;
                      break;
                    }
                  }
                }
              }
              if (candidate < 0) break;
              used[static_cast<size_t>(candidate)] = 1;
              drawing_order[static_cast<size_t>(pos)] = candidate;
            }
          }
          for (int32_t pos = 0; pos < child_count; pos++) {
            const int32_t child_index =
                drawing_order.empty() ? pos : drawing_order[static_cast<size_t>(pos)];
            ObjHeader* ref = nullptr;
            std::memcpy(&ref,
                        children->data() + static_cast<size_t>(child_index) * 8,
                        sizeof(ref));
            if (ref == nullptr) continue;
            walk(reinterpret_cast<VObject*>(ref), self_id,
                 static_cast<uint32_t>(pos));
          }
        }
      };
  auto attach_window_props = [&](size_t node_index, VObject* root) {
    if (root == nullptr || node_index >= snap.nodes.size()) return;
    nestvm::framework::WindowManagerRuntime& windows =
        nestvm::framework::WindowManagerFor(state);
    nestvm::session::AppWindow window;
    if (!windows.FindByRoot(root, &window)) return;
    windows.UpdateRootViewId(root, snap.nodes[node_index].handle.object_id);
    Prop id;
    id.key = kPropWindowId;
    id.value = PropValue::Int(static_cast<int32_t>(window.window_id));
    snap.nodes[node_index].props.push_back(std::move(id));
    Prop type;
    type.key = kPropWindowType;
    type.value = PropValue::Int(static_cast<int32_t>(window.window_type));
    snap.nodes[node_index].props.push_back(std::move(type));
  };
  if (content_view != nullptr) {
    walk(content_view, kNoObject, 0);
    attach_window_props(0, content_view);
  }
  // Dialog / PopupWindow 窗口根：guest 侧登记的叠加内容树（Dialog 对象不出
  // guest；宿主只看到视图根 + kPropWindowDim/kPropWindowPopupToken）。逻辑
  // 窗口布局在 walk 前由 VM 完成。
  nestvm::runtime::LayoutDialogWindows(state);
  nestvm::runtime::DialogWindowInfo dialogs[8] = {};
  const size_t dialog_count = nestvm::runtime::CollectDialogWindows(dialogs, 8);
  for (size_t i = 0; i < dialog_count; i++) {
    if (dialogs[i].content == nullptr) continue;
    const size_t before = snap.nodes.size();
    walk(dialogs[i].content, kNoObject, static_cast<uint32_t>(i + 1));
    if (snap.nodes.size() > before) {
      attach_window_props(before, dialogs[i].content);
      Prop dim;
      dim.key = kPropWindowDim;
      dim.value = PropValue::Float(dialogs[i].dim);
      snap.nodes[before].props.push_back(std::move(dim));
      if (dialogs[i].kind == 1) {
        Prop popup_token;
        popup_token.key = kPropWindowPopupToken;
        popup_token.value = PropValue::Int(static_cast<int32_t>(dialogs[i].token));
        snap.nodes[before].props.push_back(std::move(popup_token));
      }
      if (dialogs[i].token != 0) {
        Prop overlay_token;
        overlay_token.key = kPropWindowOverlayToken;
        overlay_token.value = PropValue::Int(static_cast<int32_t>(dialogs[i].token));
        snap.nodes[before].props.push_back(std::move(overlay_token));
      }
      if (dialogs[i].outside_touchable) {
        Prop outside_tap;
        outside_tap.key = kPropWindowOutsideTap;
        outside_tap.value = PropValue::Bool(true);
        snap.nodes[before].props.push_back(std::move(outside_tap));
      }
    }
  }
  RebuildChildren(snap.nodes);  // children 向量（由 parent_id 重建）
  snap.windows = nestvm::framework::WindowManagerFor(state).Snapshot();
  EndGuestSnapshotWalk(state);
#if defined(__ANDROID__)
  if (ViewTreeLoggingEnabled()) {
    const long long total_ms =
        (long long)std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch())
            .count() -
        snap.captured_at_nanos / 1000000LL;
    if (total_ms >= 20) {
      __android_log_print(ANDROID_LOG_INFO, "NestVmSnap", "nodes=%zu total=%lldms",
                          snap.nodes.size(), total_ms);
    }
    char vt_dump[PROP_VALUE_MAX] = {};
    bool vt_dump_on = __system_property_get("debug.nestvm.viewdump", vt_dump) > 0 &&
                      std::strcmp(vt_dump, "1") == 0;
    static long long last_vt_dump_ms = 0;
    long long vt_now = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
    if (vt_dump_on && snap.nodes.size() >= 1 && vt_now - last_vt_dump_ms >= 500) {
      last_vt_dump_ms = vt_now;
      __android_log_print(ANDROID_LOG_INFO, "NestVmVT",
                          "=== BEGIN present nodes=%zu ===", snap.nodes.size());
      size_t limit = snap.nodes.size() < 400 ? snap.nodes.size() : 400;
      for (size_t i = 0; i < limit; i++) {
        const ViewNode& n = snap.nodes[i];
        int32_t l=0,t=0,r=0,b=0, vis=-1, bg=0, bgr=0, tc=0, bgdMode=0;
        float a=1.0f, dim=-1.0f;
        std::string txt, desc, hint;
        bool hasBgDrawable=false;
        int clip=1;
        for (const Prop& pr : n.props) {
          if (pr.key == kPropBounds) { l=pr.value.rect[0]; t=pr.value.rect[1]; r=pr.value.rect[2]; b=pr.value.rect[3]; }
          else if (pr.key == kPropVisibility) vis = pr.value.i;
          else if (pr.key == kPropAlpha) a = pr.value.f;
          else if (pr.key == kPropBackgroundColor) bg = pr.value.i;
          else if (pr.key == kPropBackgroundResource) bgr = pr.value.i;
          else if (pr.key == kPropTextColor) tc = pr.value.i;
          else if (pr.key == kPropText) txt = pr.value.s;
          else if (pr.key == kPropHint) hint = pr.value.s;
          else if (pr.key == kPropContentDescription) desc = pr.value.s;
          else if (pr.key == kPropWindowDim) dim = pr.value.f;
          else if (pr.key == kPropBackgroundDrawable) hasBgDrawable = true;
          else if (pr.key == kPropClipChildren) clip = pr.value.i != 0 ? 1 : 0;
        }
        if (txt.size() > 32) txt.resize(32);
        std::string clean;
        for (char ch : txt) clean += (ch == '\n' ? ' ' : ch);
        __android_log_print(ANDROID_LOG_INFO, "NestVmVT",
            "#%zu p=%u %s [%d,%d,%d,%d] vis=%d a=%.2f clip=%d bg=%08x bgr=%08x bgd=%d tc=%08x t=%s h=%s%s%s dim=%.2f",
            i, n.parent_id, n.class_name.c_str(),
            l,t,r,b, vis, a, clip, (unsigned)bg, (unsigned)bgr, (int)hasBgDrawable, (unsigned)tc,
            clean.c_str(), hint.substr(0, 40).c_str(), desc.empty() ? "" : " cd=", desc.empty() ? "" : desc.substr(0,24).c_str(), dim);
      }
    }
  }
#endif
  return snap.Build();
}


bool ExportViewTree(VMState* state, VObject* content_view, int32_t width, int32_t height,
                    nestvm::render::RenderOutput* output) {
  if (state == nullptr || output == nullptr) return false;
  ViewSnapshot snap = BuildSnapshotFromGuest(*state, content_view);
#if defined(__ANDROID__)
  if (ViewTreeLoggingEnabled()) {
  __android_log_print(ANDROID_LOG_INFO, "NestVmViewTree", "present root=%s nodes=%zu",
                      content_view != nullptr && content_view->klass != nullptr
                          ? content_view->klass->descriptor.c_str()
                          : "(dialog-only)",
                      snap.nodes().size());
  }
#endif
  return ExportViewTreeFromSnapshot(state, content_view, width, height, output, snap);
}

bool ExportViewTreeFromSnapshot(VMState* state, VObject* content_view, int32_t width,
                               int32_t height, nestvm::render::RenderOutput* output,
                               const ViewSnapshot& snap) {
  (void)content_view;
  if (state == nullptr || output == nullptr) return false;
  if (snap.nodes().empty()) return false;
  // Product path: Guest traversal -> class-agnostic Scene -> full/patch.
  const auto exp_t0 = std::chrono::steady_clock::now();
  std::shared_ptr<const nestvm::render::SceneFrame> previous =
      CopyLastSceneModel();
  nestvm::render::SceneFrame scene =
      BuildSceneFrame(snap, width, height, previous.get());
  const auto exp_t1 = std::chrono::steady_clock::now();
  std::vector<uint8_t> env = SubmitSceneFrame(std::move(scene));
  const size_t env_bytes = env.size();
  const auto exp_t2 = std::chrono::steady_clock::now();
  bool ok = output->PresentViewTree(std::move(env));
  const auto exp_t3 = std::chrono::steady_clock::now();
  const long long exp_total = std::chrono::duration_cast<std::chrono::milliseconds>(
                                  exp_t3 - exp_t0).count();
  if (exp_total >= 10) {
    __android_log_print(
        ANDROID_LOG_INFO, "NestVmExp",
        "total=%lld build=%lld submit=%lld present=%lld nodes=%zu bytes=%zu",
        exp_total,
        (long long)std::chrono::duration_cast<std::chrono::milliseconds>(
            exp_t1 - exp_t0).count(),
        (long long)std::chrono::duration_cast<std::chrono::milliseconds>(
            exp_t2 - exp_t1).count(),
        (long long)std::chrono::duration_cast<std::chrono::milliseconds>(
            exp_t3 - exp_t2).count(),
        snap.nodes().size(), env_bytes);
  }
  return ok;
}

bool ExportViewTreeErased(void* state, void* content_view, int32_t width,
                          int32_t height, nestvm::render::RenderOutput* output) {
  return ExportViewTree(static_cast<VMState*>(state),
                        static_cast<VObject*>(content_view), width, height,
                        output);
}

void RegisterUiBridgeProtocol() {
  nestvm::render::SetViewTreeExporter(&ExportViewTreeErased);
  SetGlobalDrawSink(&GlobalProtocolSink());
}


namespace {
struct ProtocolAutoRegister {
  ProtocolAutoRegister() { RegisterUiBridgeProtocol(); }
} g_protocol_auto_register;
}  // namespace

size_t TrimDrawableSpecHandles(uint32_t idle_ticks_to_drop) {
  return TrimDrawableSpecHandlesInternal(idle_ticks_to_drop);
}

std::shared_ptr<const std::vector<uint8_t>> GetDrawableSpecByHandle(uint64_t id) {
  g_spec_handle_used.store(1, std::memory_order_relaxed);
  std::lock_guard<std::mutex> lock(g_spec_handle_mu);
  auto it = g_spec_handle_specs.find(id);
  return it == g_spec_handle_specs.end() ? nullptr : it->second;
}

}  // namespace nestvm::framework
