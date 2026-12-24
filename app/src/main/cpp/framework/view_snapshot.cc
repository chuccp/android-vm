// Guest View tree -> pure ViewSnapshot/SceneFrame and bridge exporter registration.
#include "framework/view_snapshot.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <map>
#include <mutex>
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
  bool background_overridden = false;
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
    VField* f = FindInstanceFieldLit(klass, field_name);
    if (f == nullptr) return false;
    *out_offset = static_cast<int32_t>(f->offset);
    return true;
  }
  return false;
}

QuickClassInfo& ClassInfoFor(VClass* klass) {
  constexpr size_t kSlots = 2048;
  static thread_local QuickClassInfo cache[kSlots] = {};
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
      if (d == "Landroid/widget/EditText;" ||
          d == "Landroid/widget/AutoCompleteTextView;") {
        fresh.is_edit_text_like = true;
      }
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
  }
  slot = fresh;
#if defined(__ANDROID__)
  {
    static std::atomic<int> qci_logs{0};
    if (fresh.klass != nullptr && qci_logs.fetch_add(1, std::memory_order_relaxed) < 14) {
      __android_log_print(ANDROID_LOG_INFO, "NestVmQCI",
                          "%s en=%d sel=%d act=%d rot=%d imp=%d live=%d fits=%d vg=%d iv=%d lay=%d",
                          fresh.klass->descriptor.c_str(), fresh.off_enabled,
                          fresh.off_selected, fresh.off_activated, fresh.off_rotation,
                          fresh.off_important_for_accessibility,
                          fresh.off_accessibility_live_region,
                          fresh.off_fits_system_windows, (int)fresh.is_view_group,
                          (int)fresh.is_image_view, (int)fresh.layout_kind);
    }
  }
#endif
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

void EncodeDrawableSpec(ObjHeader* drawable, std::vector<uint8_t>* out, int depth) {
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
    EncodeDrawableSpec(current, out, depth + 1);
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
    EncodeDrawableSpec(base, out, depth + 1);
    EncodeDrawableSpec(ViewRef(d, "focusLayer"), out, depth + 1);
    EncodeDrawableSpec(ViewRef(d, "pickedLayer"), out, depth + 1);
    EncodeDrawableSpec(ViewRef(d, "pickedFocusLayer"), out, depth + 1);
    return;
  }
  // 其他自定义 Drawable 交给宿主保留原背景，而不是错误地画一块黑底。
  PutU8(out, 0);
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

bool IsClickableSpanClass(VClass* klass) {
  for (VClass* k = klass; k != nullptr; k = k->super_class) {
    if (k->descriptor == "Landroid/text/style/ClickableSpan;") return true;
  }
  return false;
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
    const std::string& desc = span->klass->descriptor;
    if (desc == "Landroid/text/style/ForegroundColorSpan;") {
      PutTextSpanEntry(&entries, 1, start, end, ViewI(span, "mColor"));
    } else if (desc == "Landroid/text/style/BackgroundColorSpan;") {
      PutTextSpanEntry(&entries, 2, start, end, ViewI(span, "mColor"));
    } else if (desc == "Landroid/text/style/StyleSpan;") {
      PutTextSpanEntry(&entries, 3, start, end, ViewI(span, "mStyle"));
    } else if (desc == "Landroid/text/style/RelativeSizeSpan;") {
      PutTextSpanEntry(&entries, 4, start, end,
                       static_cast<int32_t>(ViewF(span, "mProportion") * 1000.0f));
    } else if (desc == "Landroid/text/style/StrikethroughSpan;") {
      PutTextSpanEntry(&entries, 5, start, end, 0);
    } else if (desc == "Landroid/text/style/TypefaceSpan;") {
      int32_t payload = 0;
      ObjHeader* family = ViewRef(span, "mFamily");
      VString* family_text = AsGuestString(family);
      if (family_text != nullptr && family_text->length > 0) {
        std::string name = Utf16ToUtf8(family_text->chars(), family_text->length);
        if (name == "monospace") payload = 1;
      }
      PutTextSpanEntry(&entries, 6, start, end, payload);
    } else if (IsClickableSpanClass(span->klass)) {
      EncodeClickableSpanState(state, span, start, end, &entries);
    }
  }
  if (entries.empty()) return out;
  const int32_t entry_count =
      static_cast<int32_t>(entries.size() / (sizeof(int32_t) * 4));
  PutI32(&out, entry_count);
  out.insert(out.end(), entries.begin(), entries.end());
  return out;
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
  bool operator==(const SnapshotBitmapKey& o) const {
    return bitmap == o.bitmap && buffer == o.buffer && width == o.width &&
           height == o.height && generation == o.generation;
  }
};
struct SnapshotBitmapKeyHash {
  size_t operator()(const SnapshotBitmapKey& k) const {
    size_t h = std::hash<const void*>{}(k.bitmap);
    h ^= std::hash<const void*>{}(k.buffer) + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2);
    h ^= static_cast<size_t>(k.width) * 73856093u ^
         static_cast<size_t>(k.height) * 19349663u ^
         static_cast<size_t>(k.generation) * 83492791u;
    return h;
  }
};
std::mutex g_snapshot_bitmap_mu;
std::unordered_map<SnapshotBitmapKey, std::weak_ptr<const std::vector<uint8_t>>,
                   SnapshotBitmapKeyHash>
    g_snapshot_bitmap_cache;

std::shared_ptr<const std::vector<uint8_t>> EncodeBitmapPixels(ObjHeader* bitmap_ref) {
  if (bitmap_ref == nullptr) return nullptr;
  VObject* bitmap = reinterpret_cast<VObject*>(bitmap_ref);
  int32_t width = ViewI(bitmap, "mWidth");
  int32_t height = ViewI(bitmap, "mHeight");
  const void* pixel_buffer = nestvm::runtime::bitmap_pixels::Data(bitmap);
  const int64_t pixel_capacity = nestvm::runtime::bitmap_pixels::Capacity(bitmap);
  if (width <= 0 || height <= 0 || pixel_buffer == nullptr ||
      static_cast<int64_t>(width) * height > 16777216 ||
      pixel_capacity < static_cast<int64_t>(width) * height) {
    return nullptr;
  }
  const int32_t generation = ViewI(bitmap, "mGeneration");
  const bool volatile_bitmap = IsGuestBitmapVolatile(bitmap);
  SnapshotBitmapKey key{bitmap, pixel_buffer, width, height, generation};
  if (!volatile_bitmap) {
    std::lock_guard<std::mutex> lock(g_snapshot_bitmap_mu);
    auto found = g_snapshot_bitmap_cache.find(key);
    if (found != g_snapshot_bitmap_cache.end()) {
      if (auto existing = found->second.lock()) return existing;
    }
  }
  auto out = std::make_shared<std::vector<uint8_t>>();
  PutI32(out.get(), width);
  PutI32(out.get(), height);
  const size_t pixel_count = static_cast<size_t>(width) * static_cast<size_t>(height);
  const size_t base = out->size();
  out->resize(base + pixel_count * 4);
  std::memcpy(out->data() + base, pixel_buffer, pixel_count * 4);
  std::shared_ptr<const std::vector<uint8_t>> result = out;
  if (!volatile_bitmap) {
    std::lock_guard<std::mutex> lock(g_snapshot_bitmap_mu);
    if (g_snapshot_bitmap_cache.size() > 256) {
      for (auto it = g_snapshot_bitmap_cache.begin();
           it != g_snapshot_bitmap_cache.end();) {
        if (it->second.expired()) it = g_snapshot_bitmap_cache.erase(it);
        else ++it;
      }
    }
    g_snapshot_bitmap_cache[key] = result;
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


void RebuildChildren(std::vector<ViewNode>& nodes) {
  std::unordered_map<uint32_t, size_t> index;
  index.reserve(nodes.size() * 2 + 16);
  for (size_t i = 0; i < nodes.size(); i++) index.emplace(nodes[i].handle.object_id, i);
  for (ViewNode& nd : nodes) {
    nd.children.clear();
    auto it = index.find(nd.parent_id);
    if (it != index.end()) nodes[it->second].children.push_back(nd.handle.object_id);
  }
}


}  // namespace

// guest ImageView 资源 id -> APK 内资源文件字节（PNG 等；宿主解码出画）。
// app APK 取 default_app loader 的 resource_zips（设备/宿主单 app 会话同源）。
bool LoadImageResourceBytes(VMState& state, uint32_t res_id, std::vector<uint8_t>* out) {
  static std::map<std::string, std::vector<uint8_t>> cache;
  if (state.linker == nullptr || out == nullptr || res_id == 0) return false;
  std::string apk;
  classpath::LoaderState* st = state.linker->loaders().default_app();
  for (const std::string& z : st->resource_zips) {
    if (z.size() >= 4 && z.compare(z.size() - 4, 4, ".apk") == 0) {
      apk = z;
      break;
    }
  }
  if (apk.empty()) return false;
  const std::string key = apk + "#" + std::to_string(res_id);
  auto hit = cache.find(key);
  if (hit != cache.end()) {
    *out = hit->second;
    return !out->empty();
  }
  const nestvm::runtime::ResourceSeam* seam = nestvm::runtime::GetResourceSeam();
  if (seam == nullptr || seam->open_resource_file == nullptr) return false;
  std::string entry_path;
  std::string err;
  std::vector<uint8_t> bytes;
  if (!seam->open_resource_file(apk, res_id, &entry_path, &bytes, &err)) return false;
  if (bytes.empty() || bytes.size() > (4u << 20)) return false;
  cache.emplace(key, bytes);
  *out = std::move(bytes);
  return true;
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
  const auto sx_prof_theme0 = std::chrono::steady_clock::now();
  const std::string apk_path = GuestApkPath(state.linker);
  if (!apk_path.empty()) {
    nestvm::runtime::ResolveThemeColorAttr(apk_path, nestvm::runtime::GetAppThemeResId(),
                                          0x01010435 /* android:colorAccent */, &accent_color);
  }
  const auto sx_prof_theme_ms = (long long)std::chrono::duration_cast<std::chrono::milliseconds>(
      std::chrono::steady_clock::now() - sx_prof_theme0).count();
  long long sx_prof_walk_ms = 0, sx_prof_tail_ms = 0, sx_prof_windows_ms = 0;
  long long sx_prof_body_ns = 0, sx_prof_child_ns = 0;
  long long sx_prof_head_ns = 0, sx_prof_mid_ns = 0, sx_prof_tail2_ns = 0;
  const auto sx_prof_walk0 = std::chrono::steady_clock::now();
  // 点击登记表代号推进（walk 到的视图标记为本代活视图；离树旧视图随后淘汰）。
  BeginGuestSnapshotWalk(state);
  std::unordered_map<uint32_t, VObject*> used_ids;
  used_ids.reserve(1024);
  std::unordered_set<VObject*> visited_views;
  visited_views.reserve(1024);
  long long sx_t0 = 0;
  long long sx_text = 0, sx_span = 0, sx_bg = 0, sx_draw = 0, sx_img = 0;
  long long sx_h_a = 0, sx_h_b = 0, sx_h_c = 0;
  long long sx_t_style = 0, sx_t_lp = 0, sx_t_click = 0, sx_t_img = 0;
  long long sx_t_a11y = 0, sx_t_tail = 0;
  size_t sx_nodes = 0;
  auto sx_us = []() {
    return (long long)std::chrono::duration_cast<std::chrono::microseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
  };
  auto sx_begin = [&]() { sx_t0 = sx_us(); };
  auto sx_end = [&](long long& acc) { acc += sx_us() - sx_t0; };
  std::function<void(VObject*, uint32_t, uint32_t)> walk =
      [&](VObject* view, uint32_t parent_id, uint32_t child_index) {
        if (view == nullptr) return;
        // 同一视图对象可能同时作为 content_view 与 dialog/popup 根被遍历
        // （或出现在多条窗口登记里）。重复遍历必须跳过，否则会沿用同一
        // object_id 产出重复节点，导致宿主 SceneReader 整帧拒绝。
        if (!visited_views.insert(view).second) return;
        const auto node_prof_t0 = std::chrono::steady_clock::now();
        const long long sx_ht0 = sx_us();
        sx_nodes++;
        ViewNode nd;
        nd.props.reserve(48);
        uint32_t object_id = StableViewId(state.heap, view);
        auto clash = used_ids.find(object_id);
        while (clash != used_ids.end() && clash->second != view) {
          ++object_id;
          if (object_id == 0u || object_id == 0xFFFFFFFFu) object_id = 1;
          clash = used_ids.find(object_id);
        }
        used_ids.emplace(object_id, view);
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
          sx_begin();
          add(kPropText, PropValue::String(TextToString(state, text_ref)));
          sx_end(sx_text);
          sx_begin();
          std::vector<uint8_t> spans = EncodeTextSpans(state, text_ref);
          sx_end(sx_span);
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
        add(kPropBackgroundColor, PropValue::Int(ViewI(view, "mBackgroundColor")));
        const long long sx_ht1 = sx_us();
        sx_h_a += sx_ht1 - sx_ht0;
        int32_t background_res = nestvm::runtime::GetViewBackgroundResource(state, view);
        add(kPropBackgroundTint,
            PropValue::Int(nestvm::runtime::GetViewBackgroundTint(state, view)));
        add(kPropIsViewGroup, PropValue::Bool(IsViewGroupInstance(view)));
        add(kPropIsImageView, PropValue::Bool(IsImageViewInstance(view)));
        add(kPropIsWebView, PropValue::Bool(IsWebViewInstance(view)));
        add(kPropIsSearchView, PropValue::Bool(IsSearchViewInstance(view)));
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
        const long long sx_ht2 = sx_us();
        sx_h_b += sx_ht2 - sx_ht1;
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
        add(kPropBackgroundResource, PropValue::Int(background_res));
        sx_h_c += sx_us() - sx_ht2;
        if (bg_drawable != nullptr) {
          sx_begin();
          nestvm::runtime::RefreshViewDrawableState(state, view);
          std::vector<uint8_t> encoded;
          EncodeDrawableSpec(bg_drawable, &encoded, 0);
          sx_end(sx_bg);
          // kind=0 表示 guest Drawable 暂无可编码规格；不要下发空规格，
          // 否则宿主会把它当成"背景资源解码失败"并覆盖真实背景/画红框。
          const bool has_spec =
              !encoded.empty() && !(encoded.size() == 1 && encoded[0] == 0);
          if (has_spec) add(kPropBackgroundDrawable, PropValue::Bytes(std::move(encoded)));
        }
        // View.mForeground：AOSP 在子树之后绘制；已知形状走 DrawableSpec，
        // 应用自定义 Drawable 走 onDrawForeground 录制的命令流。
        ObjHeader* fg_drawable = ViewRef(view, "mForeground");
        if (fg_drawable != nullptr) {
          sx_begin();
          nestvm::runtime::RefreshViewDrawableState(state, view);
          std::vector<uint8_t> encoded;
          EncodeDrawableSpec(fg_drawable, &encoded, 0);
          sx_end(sx_bg);
          const bool has_spec =
              !encoded.empty() && !(encoded.size() == 1 && encoded[0] == 0);
          if (has_spec) add(kPropForegroundDrawable, PropValue::Bytes(std::move(encoded)));
        }
        const auto node_prof_head1 = std::chrono::steady_clock::now();
        sx_prof_head_ns += std::chrono::duration_cast<std::chrono::nanoseconds>(
                               node_prof_head1 - node_prof_t0)
                               .count();
        auto fg_stream = state.guest.render.view_foreground_draws.find(view);
        if (fg_stream != state.guest.render.view_foreground_draws.end()) {
          auto encoded = EncodeDrawStreamCached(
              reinterpret_cast<const void*>(reinterpret_cast<const uint8_t*>(view) + 2),
              fg_stream->second, true);
          if (encoded != nullptr && !encoded->empty()) {
            add(kPropForegroundDraw, PropValue::SharedBytes(encoded));
          }
        }
        sx_begin();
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
        sx_end(sx_draw);
        const auto node_prof_draw1 = std::chrono::steady_clock::now();
        sx_prof_mid_ns += std::chrono::duration_cast<std::chrono::nanoseconds>(
                              node_prof_draw1 - node_prof_head1)
                              .count();
        const long long sx_q0 = sx_us();
        if (accent_color != 0) add(kPropAccentColor, PropValue::Int(accent_color));
        add(kPropTextStyle, PropValue::Int(nestvm::runtime::GetViewTextStyle(state, view)));
        add(kPropFontFamily,
            PropValue::String(nestvm::runtime::GetViewFontFamily(state, view)));
        const std::string custom_font =
            nestvm::runtime::GetViewCustomFontFile(state, view);
        if (!custom_font.empty()) {
          add(kPropCustomFont, PropValue::String(custom_font));
        }
        if (cinfo.is_text_view && FindField(view->klass, "mText") != nullptr) {
          add(kPropIncludeFontPadding,
              PropValue::Bool(nestvm::runtime::GetViewIncludeFontPadding(state, view)));
          std::vector<uint8_t> spacing;
          PutF32(&spacing, nestvm::runtime::GetViewLineSpacingExtra(state, view));
          PutF32(&spacing, nestvm::runtime::GetViewLineSpacingMultiplier(state, view));
          add(kPropLineSpacing, PropValue::Bytes(std::move(spacing)));
          add(kPropLetterSpacing,
              PropValue::Float(nestvm::runtime::GetViewLetterSpacing(state, view)));
        }
        add(kPropAlpha, PropValue::Float(ViewF(view, "mAlpha")));
        add(kPropRotation, PropValue::Float(
            cinfo.off_rotation >= 0
                ? LocalGetFField(view, static_cast<uint32_t>(cinfo.off_rotation))
                : GuestViewFloat(state, view, "getRotation", 0.0f)));
        add(kPropElevation, PropValue::Float(nestvm::runtime::GetViewElevation(state, view)));
        add(kPropTranslationZ,
            PropValue::Float(nestvm::runtime::GetViewTranslationZ(state, view)));
        add(kPropScroll, PropValue::Point(ViewI(view, "mScrollX"), ViewI(view, "mScrollY")));
        auto overscroll = state.guest.input.view_overscroll.find(view);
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
          add(kPropClipChildren,
              PropValue::Bool(nestvm::runtime::GetViewClipChildren(state, view)));
        }
        sx_t_style += sx_us() - sx_q0;
        const long long sx_q1 = sx_us();
        VObject* lp = reinterpret_cast<VObject*>(ViewRef(view, "mLayoutParams"));
        if (lp != nullptr) {
          add(kPropLayoutParams, PropValue::Point(ViewI(lp, "width"), ViewI(lp, "height")));
          add(kPropLayoutGravity, PropValue::Int(ViewI(lp, "gravity")));
          add(kPropLayoutMargins,
              PropValue::Rect(ViewI(lp, "leftMargin"), ViewI(lp, "topMargin"),
                              ViewI(lp, "rightMargin"), ViewI(lp, "bottomMargin")));
          add(kPropLayoutWeight, PropValue::Float(ViewF(lp, "weight")));
        }
        sx_t_lp += sx_us() - sx_q1;
        const long long sx_q2 = sx_us();
        add(kPropHasClickListener, PropValue::Bool(HasGuestClickListener(state, view)));
        add(kPropHasLongClickListener, PropValue::Bool(HasGuestLongClickListener(state, view)));
        add(kPropHasItemClick,
            PropValue::Bool(ViewRef(view, "mOnItemClickListener") != nullptr));
        add(kPropGravity, PropValue::Int(ViewI(view, "mGravity")));
        sx_t_click += sx_us() - sx_q2;
        const long long sx_q3 = sx_us();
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
        sx_begin();
        VObject* bitmap_drawable = drawable != nullptr
            ? nestvm::runtime::FindGuestBitmapDrawableInGraph(
                  reinterpret_cast<VObject*>(drawable))
            : nullptr;
        ObjHeader* bitmap_ref = ViewRef(view, "mBitmap");
        if (bitmap_ref == nullptr && bitmap_drawable != nullptr) {
          bitmap_ref = ViewRef(bitmap_drawable, "mBitmap");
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
            auto pixels = EncodeBitmapPixels(bitmap_ref);
            if (pixels != nullptr && !pixels->empty()) {
              add(kPropImagePixels, PropValue::SharedBytes(std::move(pixels)));
              image_payload_emitted = true;
            }
          }
        }
        if (!image_payload_emitted && image_res != 0) {
          std::vector<uint8_t> image_bytes;
          if (LoadImageResourceBytes(state, static_cast<uint32_t>(image_res), &image_bytes)) {
            // XML 资源字节交给宿主 drawableLoader（kPropImageResource）装载；
            // 只对真实编码位图下发 kPropImageBytes，避免宿主 decode 失败标错。
            const bool raster = image_bytes.size() >= 4 &&
                ((image_bytes[0] == 0x89 && image_bytes[1] == 'P' &&
                  image_bytes[2] == 'N' && image_bytes[3] == 'G') ||
                 (image_bytes[0] == 0xff && image_bytes[1] == 0xd8) ||
                 (image_bytes[0] == 'G' && image_bytes[1] == 'I' &&
                  image_bytes[2] == 'F') ||
                 (image_bytes[0] == 'B' && image_bytes[1] == 'M') ||
                 (image_bytes.size() >= 12 && image_bytes[0] == 'R' &&
                  image_bytes[1] == 'I' && image_bytes[2] == 'F' &&
                  image_bytes[3] == 'F'));
            if (raster) {
              add(kPropImageBytes, PropValue::Bytes(std::move(image_bytes)));
            }
          }
        }
        sx_end(sx_img);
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
          if (surface_bitmap != nullptr) {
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
        sx_t_img += sx_us() - sx_q3;
        const long long sx_q4 = sx_us();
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
        bool focused = nestvm::runtime::IsViewFocused(state, view);
        add(kPropFocused, PropValue::Bool(focused));
        add(kPropFocusable, PropValue::Bool(nestvm::runtime::IsViewFocusable(state, view)));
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
        std::string content_description =
            nestvm::runtime::GetViewContentDescriptionText(state, view);
        if (!content_description.empty()) {
          add(kPropContentDescription, PropValue::String(content_description));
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
        add(kPropNextFocusUp, PropValue::Int(nestvm::runtime::GetViewNextFocusId(state, view, 0)));
        add(kPropNextFocusDown, PropValue::Int(nestvm::runtime::GetViewNextFocusId(state, view, 1)));
        add(kPropNextFocusLeft, PropValue::Int(nestvm::runtime::GetViewNextFocusId(state, view, 2)));
        add(kPropNextFocusRight, PropValue::Int(nestvm::runtime::GetViewNextFocusId(state, view, 3)));
        add(kPropScale,
            PropValue::Point(
                static_cast<int32_t>(nestvm::runtime::GetViewScaleX(state, view) * 4096.0f),
                static_cast<int32_t>(nestvm::runtime::GetViewScaleY(state, view) * 4096.0f)));

        sx_t_tail += sx_us() - sx_q4;
        uint32_t self_id = nd.handle.object_id;
        snap.nodes.push_back(std::move(nd));
        const auto node_prof_t1 = std::chrono::steady_clock::now();
        sx_prof_body_ns += std::chrono::duration_cast<std::chrono::nanoseconds>(
                               node_prof_t1 - node_prof_t0)
                               .count();
        sx_prof_tail2_ns += std::chrono::duration_cast<std::chrono::nanoseconds>(
                                node_prof_t1 - node_prof_draw1)
                                .count();

        VArray* children = reinterpret_cast<VArray*>(ViewRef(view, "mChildren"));
        if (children != nullptr) {
          for (int32_t i = 0; i < children->length; i++) {
            ObjHeader* ref = nullptr;
            std::memcpy(&ref, children->data() + static_cast<size_t>(i) * 8, sizeof(ref));
            if (ref == nullptr) continue;
            walk(reinterpret_cast<VObject*>(ref), self_id, static_cast<uint32_t>(i));
          }
        }
        sx_prof_child_ns += std::chrono::duration_cast<std::chrono::nanoseconds>(
                                std::chrono::steady_clock::now() - node_prof_t1)
                                .count();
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
  sx_prof_walk_ms = (long long)std::chrono::duration_cast<std::chrono::milliseconds>(
      std::chrono::steady_clock::now() - sx_prof_walk0).count();
  const auto sx_prof_tail0 = std::chrono::steady_clock::now();
  RebuildChildren(snap.nodes);  // children 向量（由 parent_id 重建）
  const auto sx_prof_win0 = std::chrono::steady_clock::now();
  snap.windows = nestvm::framework::WindowManagerFor(state).Snapshot();
  sx_prof_windows_ms = (long long)std::chrono::duration_cast<std::chrono::milliseconds>(
      std::chrono::steady_clock::now() - sx_prof_win0).count();
  sx_prof_tail_ms = (long long)std::chrono::duration_cast<std::chrono::milliseconds>(
      std::chrono::steady_clock::now() - sx_prof_tail0).count();
  EndGuestSnapshotWalk(state);
  {
    const long long sx_total =
        (long long)std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch())
            .count() -
        snap.captured_at_nanos / 1000000LL;
    if (sx_total >= 30 && ViewTreeLoggingEnabled()) {
      __android_log_print(ANDROID_LOG_INFO, "NestVmSnap",
                          "nodes=%zu total=%lldms text=%lld span=%lld bg=%lld draw=%lld img=%lld "
                          "theme=%lld walk=%lld tail=%lld win=%lld body=%lld child=%lld "
                          "head=%lld mid=%lld tail2=%lld ha=%lld hb=%lld hc=%lld "
                          "style=%lld lp=%lld click=%lld imgs=%lld a11y=%lld tailx=%lld",
                          sx_nodes, sx_total, sx_text / 1000, sx_span / 1000, sx_bg / 1000,
                          sx_draw / 1000, sx_img / 1000, sx_prof_theme_ms, sx_prof_walk_ms,
                          sx_prof_tail_ms, sx_prof_windows_ms,
                          (long long)(sx_prof_body_ns / 1000000),
                          (long long)(sx_prof_child_ns / 1000000),
                          (long long)(sx_prof_head_ns / 1000000),
                          (long long)(sx_prof_mid_ns / 1000000),
                          (long long)(sx_prof_tail2_ns / 1000000),
                          sx_h_a / 1000, sx_h_b / 1000, sx_h_c / 1000,
                          sx_t_style / 1000, sx_t_lp / 1000, sx_t_click / 1000,
                          sx_t_img / 1000, sx_t_a11y / 1000, sx_t_tail / 1000);
    }
  }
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
  std::shared_ptr<const nestvm::render::SceneFrame> previous =
      CopyLastSceneModel();
  nestvm::render::SceneFrame scene =
      BuildSceneFrame(snap, width, height, previous.get());
  std::vector<uint8_t> env = SubmitSceneFrame(std::move(scene));
  return output->PresentViewTree(std::move(env));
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

}  // namespace nestvm::framework
