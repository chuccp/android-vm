
// UI 桥接协议实现（P1）：序列化/revision 管理/guest View 树快照导出 +
// 缝A draw 命令流收集。docs 09 章 18.3 桥轨形制。
// 通用 framework 桥接形态：HostHandle/PropValue 泛型（View 只是 kind=kView
// 第一类，后续 Context 服务/Window/资源复用同骨架）。
#include "bridge/ui_bridge_protocol.h"
#include "bridge/draw_image_registry.h"

#include "bridge/scene_protocol.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <functional>
#include <memory>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "bridge/ui_bridge_input.h"
#include "core/class_linker.h"
#include "core/builtins_api/common.h"
#include "core/builtins_api/system.h"
#include "core/builtins_api/unsafe.h"
#include "core/framework_builtins.h"
#include "core/framework_dialog.h"
#include "core/interpreter.h"
#include "framework/view_root_runtime.h"
#include "memory/heap.h"
#include "model/object_access.h"
#include "classpath/loader_registry.h"
#include "vm/virtual_invoke.h"

namespace {

// 导出侧读 guest View 状态：状态归 guest Java（§9.6），C++ 不再持有副本。
const dexvm::runtime::VirtualCallPolicy kGuestRead = {
    false, dexvm::runtime::VirtualCallFailure::kReturnFalse};

bool GuestViewBool(dexvm::runtime::VMState& state, dexvm::runtime::VObject* view,
                   const char* name, bool fallback) {
  dexvm::runtime::Value out{};
  if (!dexvm::runtime::InvokeVirtualByName(state, view, name, {}, "Z", nullptr,
                                          0, &out, kGuestRead)) {
    return fallback;
  }
  return out.i != 0;
}

int GuestViewInt(dexvm::runtime::VMState& state, dexvm::runtime::VObject* view,
                 const char* name, int fallback) {
  dexvm::runtime::Value out{};
  if (!dexvm::runtime::InvokeVirtualByName(state, view, name, {}, "I", nullptr,
                                          0, &out, kGuestRead)) {
    return fallback;
  }
  return out.i;
}

float GuestViewFloat(dexvm::runtime::VMState& state, dexvm::runtime::VObject* view,
                     const char* name, float fallback) {
  dexvm::runtime::Value out{};
  if (!dexvm::runtime::InvokeVirtualByName(state, view, name, {}, "F", nullptr,
                                          0, &out, kGuestRead)) {
    return fallback;
  }
  return out.f;
}

dexvm::runtime::ObjHeader* GuestViewRef(dexvm::runtime::VMState& state,
                        dexvm::runtime::VObject* view, const char* name,
                        const char* ret) {
  dexvm::runtime::Value out{};
  if (!dexvm::runtime::InvokeVirtualByName(state, view, name, {}, ret, nullptr, 0,
                                          &out, kGuestRead)) {
    return nullptr;
  }
  return out.ref;
}

// 每类一次解析的 getter 字段偏移由 ui_bridge_protocol.cc 里的类信息缓存
// 提供（见 QuickClassInfo）；未覆盖 View 基类实现的 getter 直接读字段，
// 被子类覆盖则退回真实虚调用。

}  // namespace

#if defined(__ANDROID__)
#include <android/log.h>
#include <sys/system_properties.h>
#endif

namespace dexvm::bridge {

namespace {

bool ViewTreeLoggingEnabled() {
#if defined(__ANDROID__)
  char value[PROP_VALUE_MAX] = {};
  return __system_property_get("debug.dexvm.viewtree", value) > 0
      && std::strcmp(value, "1") == 0;
#else
  return false;
#endif
}

using dexvm::runtime::VMState;
using dexvm::runtime::ObjHeader;
using dexvm::runtime::VArray;
using dexvm::runtime::VClass;
using dexvm::runtime::VField;
using dexvm::runtime::VObject;
using dexvm::runtime::VString;
using namespace dexvm::runtime::object_access;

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
  constexpr size_t kSlots = 512;
  static thread_local QuickClassInfo cache[kSlots] = {};
  uint64_t h = (reinterpret_cast<uintptr_t>(klass) >> 4) * 11400714819323198485ull;
  QuickClassInfo& slot = cache[(h >> 55) & (kSlots - 1)];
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
      __android_log_print(ANDROID_LOG_INFO, "DexVmQCI",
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

// ---- 字段槽读取（8 字节槽；同 core/framework_view.cc 约定）----

VField* FindField(VClass* klass, const char* name) {
  // 名字均为字面量：走指针对缓存的快速路径（不重复哈希/比较字符串）。
  return dexvm::runtime::object_access::FindInstanceFieldLit(klass, name);
}

int32_t LocalGetIField(VObject* o, uint32_t off) {
  return dexvm::runtime::object_access::GetIField(o, off);
}

float LocalGetFField(VObject* o, uint32_t off) {
  return dexvm::runtime::object_access::GetFField(o, off);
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

int32_t ViewI(VObject* v, const char* name) {
  VField* f = FindField(v->klass, name);
  return f != nullptr ? LocalGetIField(v, f->offset) : 0;
}

std::string GuestApkPath(dexvm::runtime::ClassLinker* linker) {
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
  return dexvm::runtime::ResolveGuestDrawableResource(d);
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
std::string Utf16ToUtf8(const uint16_t* chars, int32_t len);  // 定义于本 TU 后段

VString* AsGuestString(ObjHeader* ref) {
  if (ref == nullptr || ref->klass == nullptr) return nullptr;
  if (ref->klass->descriptor != "Ljava/lang/String;") return nullptr;
  return reinterpret_cast<VString*>(ref);
}

std::string TextToString(VMState& state, ObjHeader* ref) {
  if (VString* direct = AsGuestString(ref)) {
    return Utf16ToUtf8(direct->chars(), direct->length);
  }
  if (ref == nullptr) return {};
  dexvm::runtime::Value converted{};
  if (!dexvm::runtime::CallVirtual(state, reinterpret_cast<VObject*>(ref), "toString", {},
                                   "Ljava/lang/String;", nullptr, 0, &converted)) {
    state.ClearException();
#if defined(__ANDROID__)
    static int ts_fail = 0;
    if (ts_fail++ < 8) {
      __android_log_print(ANDROID_LOG_INFO, "DexVmTextDiag",
                          "toString failed desc=%s",
                          ref->klass ? ref->klass->descriptor.c_str() : "?");
    }
#endif
    return {};
  }
  if (VString* text = AsGuestString(converted.ref)) {
    if (text->length == 0) {
#if defined(__ANDROID__)
      static int ts_empty = 0;
      if (ts_empty++ < 12) {
        __android_log_print(ANDROID_LOG_INFO, "DexVmTextDiag",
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
    __android_log_print(ANDROID_LOG_INFO, "DexVmTextDiag",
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
  dexvm::runtime::VirtualCallPolicy policy;
  policy.throw_on_null = false;
  policy.missing_method = dexvm::runtime::VirtualCallFailure::kReturnFalse;
  dexvm::runtime::Value ignored{};
  if (!InvokeVirtualByName(state, tp, "<init>", {}, "V", nullptr, 0, &ignored,
                           policy)) {
    state.ClearException();
    return false;
  }
  dexvm::runtime::Value args[1] = {};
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

std::vector<uint8_t> EncodeBitmapPixels(ObjHeader* bitmap_ref) {
  std::vector<uint8_t> out;
  if (bitmap_ref == nullptr) return out;
  VObject* bitmap = reinterpret_cast<VObject*>(bitmap_ref);
  int32_t width = ViewI(bitmap, "mWidth");
  int32_t height = ViewI(bitmap, "mHeight");
  VArray* buffer = reinterpret_cast<VArray*>(ViewRef(bitmap, "mBuffer"));
  if (width <= 0 || height <= 0 || buffer == nullptr ||
      static_cast<int64_t>(width) * height > 16777216 ||
      buffer->length < width * height) {
    return out;
  }
  PutI32(&out, width);
  PutI32(&out, height);
  const size_t pixel_count = static_cast<size_t>(width) * static_cast<size_t>(height);
  const size_t base = out.size();
  out.resize(base + pixel_count * 4);
  if (buffer->elem_size_bytes() == 4) {
    std::memcpy(out.data() + base, buffer->data(), pixel_count * 4);
  } else {
    for (size_t i = 0; i < pixel_count; i++) {
      int32_t v = static_cast<int32_t>(buffer->load_raw(static_cast<int32_t>(i)));
      std::memcpy(out.data() + base + i * 4, &v, 4);
    }
  }
  return out;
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

// ---- UTF-16 <-> UTF-8 ----

std::string Utf16ToUtf8(const uint16_t* chars, int32_t len) {
  std::string out;
  if (chars == nullptr || len <= 0) return out;
  out.reserve(static_cast<size_t>(len));
  for (int32_t i = 0; i < len; i++) {
    uint32_t cp = chars[i];
    if (cp >= 0xD800 && cp <= 0xDBFF && i + 1 < len && chars[i + 1] >= 0xDC00 &&
        chars[i + 1] <= 0xDFFF) {
      cp = 0x10000u + ((cp - 0xD800u) << 10) + (chars[i + 1] - 0xDC00u);
      i++;
    } else if (cp >= 0xD800 && cp <= 0xDFFF) {
      cp = '?';  // 孤立代理项（实践不出现）
    }
    if (cp < 0x80) {
      out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800) {
      out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
      out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
      out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
      out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
      out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
      out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
      out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
      out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
      out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
  }
  return out;
}

std::u16string Utf8ToUtf16(const std::string& s) {
  std::u16string out;
  size_t i = 0;
  while (i < s.size()) {
    uint32_t cp = 0;
    unsigned char c = static_cast<unsigned char>(s[i]);
    int extra = 0;
    if (c < 0x80) {
      cp = c;
    } else if ((c & 0xE0) == 0xC0) {
      cp = c & 0x1F;
      extra = 1;
    } else if ((c & 0xF0) == 0xE0) {
      cp = c & 0x0F;
      extra = 2;
    } else if ((c & 0xF8) == 0xF0) {
      cp = c & 0x07;
      extra = 3;
    } else {
      i++;
      continue;
    }
    i++;
    for (int k = 0; k < extra && i < s.size(); k++, i++) {
      cp = (cp << 6) | (static_cast<unsigned char>(s[i]) & 0x3F);
    }
    if (cp >= 0x10000) {
      cp -= 0x10000;
      out.push_back(static_cast<char16_t>(0xD800 + (cp >> 10)));
      out.push_back(static_cast<char16_t>(0xDC00 + (cp & 0x3FF)));
    } else {
      out.push_back(static_cast<char16_t>(cp));
    }
  }
  return out;
}

// ---- 线格式读写（小端）----

void PutU8(std::vector<uint8_t>& b, uint8_t v) { b.push_back(v); }
void PutU16(std::vector<uint8_t>& b, uint16_t v) {
  b.push_back(static_cast<uint8_t>(v));
  b.push_back(static_cast<uint8_t>(v >> 8));
}
void PutU32(std::vector<uint8_t>& b, uint32_t v) {
  for (int i = 0; i < 4; i++) b.push_back(static_cast<uint8_t>(v >> (8 * i)));
}
void PutI32(std::vector<uint8_t>& b, int32_t v) { PutU32(b, static_cast<uint32_t>(v)); }
void PutF32(std::vector<uint8_t>& b, float v) {
  uint32_t u = 0;
  std::memcpy(&u, &v, sizeof(u));
  PutU32(b, u);
}
// 字符串线形：u16 字节长 + UTF-16LE（与 Java UTF_16LE 精确互转）。
void PutStr16(std::vector<uint8_t>& b, const std::u16string& s) {
  PutU16(b, static_cast<uint16_t>(s.size() * 2));
  for (char16_t c : s) PutU16(b, static_cast<uint16_t>(c));
}

struct Reader {
  const uint8_t* p;
  size_t n;
  size_t off = 0;
  bool ok = true;
  bool Need(size_t k) {
    if (off + k > n) {
      ok = false;
      return false;
    }
    return true;
  }
  uint8_t U8() {
    if (!Need(1)) return 0;
    return p[off++];
  }
  uint16_t U16() {
    if (!Need(2)) return 0;
    uint16_t v = static_cast<uint16_t>(p[off] | (p[off + 1] << 8));
    off += 2;
    return v;
  }
  uint32_t U32() {
    if (!Need(4)) return 0;
    uint32_t v = static_cast<uint32_t>(p[off]) | (static_cast<uint32_t>(p[off + 1]) << 8) |
                 (static_cast<uint32_t>(p[off + 2]) << 16) |
                 (static_cast<uint32_t>(p[off + 3]) << 24);
    off += 4;
    return v;
  }
  int32_t I32() { return static_cast<int32_t>(U32()); }
  float F32() {
    uint32_t u = U32();
    float f = 0;
    std::memcpy(&f, &u, sizeof(f));
    return f;
  }
  std::u16string Str16() {
    uint16_t bytes = U16();
    std::u16string s;
    if (!Need(bytes)) return s;
    s.reserve(bytes / 2);
    for (uint16_t i = 0; i + 1 < bytes; i += 2) {
      s.push_back(static_cast<char16_t>(p[off + i] | (p[off + i + 1] << 8)));
    }
    off += bytes;
    return s;
  }
};

std::string Str16ToUtf8(Reader& r) {
  std::u16string s = r.Str16();
  return Utf16ToUtf8(reinterpret_cast<const uint16_t*>(s.data()),
                     static_cast<int32_t>(s.size()));
}

void PutProp(std::vector<uint8_t>& b, const Prop& pr) {
  PutU16(b, pr.key);
  PutU8(b, static_cast<uint8_t>(pr.value.type));
  PutU8(b, 0);
  switch (pr.value.type) {
    case PropType::kInt:
    case PropType::kBool:
      PutI32(b, pr.value.i);
      break;
    case PropType::kFloat:
      PutF32(b, pr.value.f);
      break;
    case PropType::kString:
      PutStr16(b, Utf8ToUtf16(pr.value.s));
      break;
    case PropType::kRect:
      for (int i = 0; i < 4; i++) PutI32(b, pr.value.rect[i]);
      break;
    case PropType::kPoint:
      PutI32(b, pr.value.rect[0]);
      PutI32(b, pr.value.rect[1]);
      break;
    case PropType::kHandle:
      PutU32(b, pr.value.handle.object_id);
      PutU8(b, static_cast<uint8_t>(pr.value.handle.kind));
      PutU8(b, 0);
      PutU16(b, 0);
      break;
    case PropType::kBytes: {
      const size_t bytes_size = pr.value.bytes ? pr.value.bytes->size() : 0;
      PutU32(b, static_cast<uint32_t>(bytes_size));
      if (bytes_size > 0) {
        b.insert(b.end(), pr.value.bytes->begin(), pr.value.bytes->end());
      }
      break;
    }
  }
}

Prop GetProp(Reader& r) {
  Prop pr;
  pr.key = r.U16();
  pr.value.type = static_cast<PropType>(r.U8());
  r.U8();
  switch (pr.value.type) {
    case PropType::kInt:
    case PropType::kBool:
      pr.value.i = r.I32();
      break;
    case PropType::kFloat:
      pr.value.f = r.F32();
      break;
    case PropType::kString:
      pr.value.s = Str16ToUtf8(r);
      break;
    case PropType::kRect:
      for (int i = 0; i < 4; i++) pr.value.rect[i] = r.I32();
      break;
    case PropType::kPoint:
      pr.value.rect[0] = r.I32();
      pr.value.rect[1] = r.I32();
      break;
    case PropType::kHandle:
      pr.value.handle.object_id = r.U32();
      pr.value.handle.kind = static_cast<HostObjectKind>(r.U8());
      r.U8();
      r.U16();
      break;
    case PropType::kBytes: {
      uint32_t len = r.U32();
      if (!r.Need(static_cast<size_t>(len))) {
        r.ok = false;
        break;
      }
      auto parsed = std::make_shared<std::vector<uint8_t>>();
      parsed->assign(r.p + r.off, r.p + r.off + len);
      pr.value.bytes = std::move(parsed);
      r.off += len;
      break;
    }
    default:
      r.ok = false;
      break;
  }
  return pr;
}

void PutNodeFull(std::vector<uint8_t>& b, const ViewNode& nd) {
  PutU32(b, nd.handle.object_id);
  PutU8(b, static_cast<uint8_t>(nd.handle.kind));
  PutU8(b, 0);
  PutU16(b, 0);
  PutU32(b, nd.parent_id);
  PutU32(b, nd.child_index);
  PutI32(b, nd.guest_view_id);
  PutStr16(b, Utf8ToUtf16(nd.class_name));
  PutU16(b, static_cast<uint16_t>(nd.props.size()));
  for (const Prop& pr : nd.props) PutProp(b, pr);
}

ViewNode GetNodeFull(Reader& r) {
  ViewNode nd;
  nd.handle.object_id = r.U32();
  nd.handle.kind = static_cast<HostObjectKind>(r.U8());
  r.U8();
  r.U16();
  nd.parent_id = r.U32();
  nd.child_index = r.U32();
  nd.guest_view_id = r.I32();
  nd.class_name = Str16ToUtf8(r);
  uint16_t props = r.U16();
  nd.props.reserve(props);
  for (uint16_t i = 0; i < props && r.ok; i++) nd.props.push_back(GetProp(r));
  return nd;
}

void PutU32ArrayRaw(std::vector<uint8_t>& b, const uint32_t* data, size_t count) {
  if (count == 0 || data == nullptr) return;
  const uint8_t* bytes = reinterpret_cast<const uint8_t*>(data);
  b.insert(b.end(), bytes, bytes + count * sizeof(uint32_t));
}

namespace {
uint64_t DrawImagePayloadHash(const std::vector<uint8_t>& bytes) {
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
struct DrawImageEntry {
  std::weak_ptr<const std::vector<uint32_t>> pixels;
  uint32_t token = 0;
  DrawImagePayload payload;
};
std::mutex g_draw_image_mu;
std::unordered_map<const void*, DrawImageEntry> g_draw_images_by_pixels;
std::unordered_map<uint32_t, DrawImageEntry> g_draw_images_by_token;
uint32_t g_next_draw_image_token = 1;

void PruneDrawImagesLocked() {
  if (g_draw_images_by_token.size() <= 512) return;
  for (auto it = g_draw_images_by_token.begin(); it != g_draw_images_by_token.end();) {
    if (it->second.pixels.expired()) {
      g_draw_images_by_pixels.erase(it->second.payload.bytes.get());
      it = g_draw_images_by_token.erase(it);
    } else {
      ++it;
    }
  }
}
}  // namespace
}  // namespace

uint32_t RegisterDrawImage(const std::shared_ptr<const std::vector<uint32_t>>& pixels,
                           int32_t width, int32_t height) {
  if (!pixels || width <= 0 || height <= 0) return 0;
  const uint64_t count = static_cast<uint64_t>(width) * static_cast<uint64_t>(height);
  if (count != pixels->size() || count > (16ull << 20)) return 0;
  std::lock_guard<std::mutex> lock(g_draw_image_mu);
  auto existing = g_draw_images_by_pixels.find(pixels.get());
  if (existing != g_draw_images_by_pixels.end()) {
    auto owner = existing->second.pixels.lock();
    if (owner && owner.get() == pixels.get()) {
      return existing->second.token;
    }
  }
  auto payload = std::make_shared<std::vector<uint8_t>>(
      8 + static_cast<size_t>(count) * sizeof(uint32_t));
  (*payload)[0] = static_cast<uint8_t>(width);
  (*payload)[1] = static_cast<uint8_t>(width >> 8);
  (*payload)[2] = static_cast<uint8_t>(width >> 16);
  (*payload)[3] = static_cast<uint8_t>(width >> 24);
  (*payload)[4] = static_cast<uint8_t>(height);
  (*payload)[5] = static_cast<uint8_t>(height >> 8);
  (*payload)[6] = static_cast<uint8_t>(height >> 16);
  (*payload)[7] = static_cast<uint8_t>(height >> 24);
  std::memcpy(payload->data() + 8, pixels->data(),
              static_cast<size_t>(count) * sizeof(uint32_t));
  DrawImagePayload info;
  info.hash = DrawImagePayloadHash(*payload);
  info.bytes = std::move(payload);
  const uint32_t token = g_next_draw_image_token++;
  DrawImageEntry entry{pixels, token, info};
  g_draw_images_by_pixels[pixels.get()] = entry;
  g_draw_images_by_token[token] = std::move(entry);
  PruneDrawImagesLocked();
  return token;
}

uint32_t RegisterDrawImageRaw(const uint32_t* pixels, int32_t width, int32_t height) {
  if (pixels == nullptr || width <= 0 || height <= 0) return 0;
  const size_t count = static_cast<size_t>(width) * static_cast<size_t>(height);
  if (count == 0 || count > (16u << 20)) return 0;
  auto copy = std::make_shared<std::vector<uint32_t>>(count);
  std::memcpy(copy->data(), pixels, count * sizeof(uint32_t));
  return RegisterDrawImage(copy, width, height);
}

DrawImagePayload LookupDrawImagePayload(uint32_t token) {
  if (token == 0) return {};
  std::lock_guard<std::mutex> lock(g_draw_image_mu);
  auto it = g_draw_images_by_token.find(token);
  if (it == g_draw_images_by_token.end()) return {};
  return it->second.payload;
}

void ResetDrawImageRegistryForTests() {
  std::lock_guard<std::mutex> lock(g_draw_image_mu);
  g_draw_images_by_pixels.clear();
  g_draw_images_by_token.clear();
  g_next_draw_image_token = 1;
}

namespace {

void PutDrawCmd(std::vector<uint8_t>& b, const DrawCommand& c) {
  uint8_t wire_op = static_cast<uint8_t>(c.op);
  uint32_t image_token = 0;
  if (c.op == DrawOp::kDrawBitmap && c.image_bits != nullptr) {
    image_token = RegisterDrawImage(c.image_bits, c.i[0], c.i[1]);
    if (image_token != 0) {
      wire_op = static_cast<uint8_t>(DrawOp::kDrawImageResource);
    }
  }
  PutU8(b, wire_op);
  PutU8(b, 0);
  PutU16(b, 0);
  for (int i = 0; i < 4; i++) PutF32(b, c.f[i]);
  for (int i = 0; i < 8; i++) {
    if (i == 6 && image_token != 0) {
      PutI32(b, static_cast<int32_t>(image_token));
    } else {
      PutI32(b, c.i[i]);
    }
  }
  PutU32(b, c.color);
  if (c.op == DrawOp::kDrawText) {
    PutStr16(b, c.text);
  } else if (wire_op == static_cast<uint8_t>(DrawOp::kDrawImageResource)) {
    PutU32(b, 0);
  } else if (c.op == DrawOp::kDrawBitmap) {
    if (c.image_bits != nullptr) {
      PutU32(b, static_cast<uint32_t>(c.image_bits->size()));
      PutU32ArrayRaw(b, c.image_bits->data(), c.image_bits->size());
    } else {
      PutU32(b, static_cast<uint32_t>(c.bits.size()));
      PutU32ArrayRaw(b, c.bits.data(), c.bits.size());
    }
  } else if (c.op == DrawOp::kClipPath || c.op == DrawOp::kFillRectGradient) {
    PutU32(b, static_cast<uint32_t>(c.bits.size()));
    PutU32ArrayRaw(b, c.bits.data(), c.bits.size());
  } else {
    PutU32(b, 0);
  }
}

namespace {
struct DrawStreamCacheEntry {
  std::vector<DrawCommand> commands;
  std::shared_ptr<const std::vector<uint8_t>> encoded;
};
bool DrawCmdsSame(const DrawCommand& a, const DrawCommand& b) {
  if (a.op != b.op || a.color != b.color || a.text != b.text) return false;
  for (int i = 0; i < 4; ++i) {
    if (a.f[i] != b.f[i]) return false;
  }
  for (int i = 0; i < 8; ++i) {
    if (a.i[i] != b.i[i]) return false;
  }
  if (a.render_node != b.render_node) return false;
  if (a.image_bits != nullptr || b.image_bits != nullptr) {
    if (a.image_bits == b.image_bits) return true;
    if (a.image_bits == nullptr || b.image_bits == nullptr) {
      const std::vector<uint32_t>& x =
          a.image_bits != nullptr ? *a.image_bits : a.bits;
      const std::vector<uint32_t>& y =
          b.image_bits != nullptr ? *b.image_bits : b.bits;
      return x == y;
    }
    return *a.image_bits == *b.image_bits;
  }
  return a.bits == b.bits;
}
bool DrawCmdListsSame(const std::vector<DrawCommand>& a,
                      const std::vector<DrawCommand>& b) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); ++i) {
    if (!DrawCmdsSame(a[i], b[i])) return false;
  }
  return true;
}
std::mutex g_draw_stream_cache_mu;
std::unordered_map<const void*, DrawStreamCacheEntry> g_draw_stream_cache;

// 把 views 的 display list 编码为宿主协议字节流；命令未变时复用上一帧编码缓冲。
std::shared_ptr<const std::vector<uint8_t>> EncodeDrawStreamCached(
    const void* view, const std::vector<DrawCommand>& commands, bool overlay) {
  (void)overlay;
  std::lock_guard<std::mutex> lock(g_draw_stream_cache_mu);
  auto it = g_draw_stream_cache.find(view);
  if (it != g_draw_stream_cache.end() && it->second.encoded != nullptr) {
    if (DrawCmdListsSame(it->second.commands, commands)) {
      return it->second.encoded;
    }
  }
  size_t estimate = 0;
  for (const DrawCommand& c : commands) {
    estimate += 60 + c.text.size() * 2;
    if (c.op == DrawOp::kDrawText) {
      estimate += 2;
    } else if (c.image_bits != nullptr) {
      estimate += c.image_bits->size() * 4;
    } else {
      estimate += c.bits.size() * 4;
    }
  }
  auto mutable_encoded = std::make_shared<std::vector<uint8_t>>();
  mutable_encoded->reserve(estimate);
  for (const DrawCommand& command : commands) PutDrawCmd(*mutable_encoded, command);
  std::shared_ptr<const std::vector<uint8_t>> encoded = std::move(mutable_encoded);
  if (g_draw_stream_cache.size() > 512) g_draw_stream_cache.clear();
  g_draw_stream_cache[view] = DrawStreamCacheEntry{commands, encoded};
  return encoded;
}
}  // namespace

DrawCommand GetDrawCmd(Reader& r) {
  DrawCommand c;
  c.op = static_cast<DrawOp>(r.U8());
  r.U8();
  r.U16();
  for (int i = 0; i < 4; i++) c.f[i] = r.F32();
  for (int i = 0; i < 8; i++) c.i[i] = r.I32();
  c.color = r.U32();
  if (c.op == DrawOp::kDrawText) {
    c.text = r.Str16();
  } else if (c.op == DrawOp::kDrawBitmap || c.op == DrawOp::kClipPath ||
             c.op == DrawOp::kFillRectGradient) {
    uint32_t bits_len = r.U32();
    if (!r.Need(static_cast<size_t>(bits_len) * 4)) {
      r.ok = false;
      return c;
    }
    c.bits.resize(bits_len);
    for (uint32_t i = 0; i < bits_len; i++) c.bits[i] = r.U32();
  } else {
    r.U32();
  }
  return c;
}

void RebuildChildren(std::vector<ViewNode>& nodes) {
  std::map<uint32_t, size_t> index;
  for (size_t i = 0; i < nodes.size(); i++) {
    index[nodes[i].handle.object_id] = i;
    nodes[i].children.clear();
  }
  for (ViewNode& nd : nodes) {
    auto it = index.find(nd.parent_id);
    if (it != index.end()) nodes[it->second].children.push_back(nd.handle.object_id);
  }
}

constexpr uint32_t kMagic = 0x52424955u;  // "UIBR" 小端
constexpr uint16_t kVersion = 1;
constexpr uint8_t kKindFull = 1;
constexpr uint8_t kKindPatch = 2;

std::vector<uint8_t> MakeEnvelope(uint8_t kind, uint32_t revision,
                                  const std::vector<uint8_t>& snapshot_seg,
                                  const std::vector<uint8_t>& draw_seg) {
  std::vector<uint8_t> b;
  b.reserve(24 + snapshot_seg.size() + draw_seg.size());
  PutU32(b, kMagic);
  PutU16(b, kVersion);
  PutU8(b, kind);
  PutU8(b, 0);
  PutU32(b, revision);
  PutU32(b, static_cast<uint32_t>(snapshot_seg.size()));
  PutU32(b, static_cast<uint32_t>(draw_seg.size()));
  b.insert(b.end(), snapshot_seg.begin(), snapshot_seg.end());
  b.insert(b.end(), draw_seg.begin(), draw_seg.end());
  return b;
}

std::vector<uint8_t> SerializeDraw(const std::vector<DrawCommand>& draw) {
  std::vector<uint8_t> b;
  PutU32(b, static_cast<uint32_t>(draw.size()));
  for (const DrawCommand& c : draw) PutDrawCmd(b, c);
  return b;
}

// ---- 节点属性 diff ----

const Prop* FindProp(const ViewNode& nd, uint16_t key) {
  // props 已按 key 稳定排序（ViewSnapshotBuilder::Build）：二分查找首个匹配。
  size_t lo = 0;
  size_t hi = nd.props.size();
  while (lo < hi) {
    const size_t mid = lo + ((hi - lo) >> 1);
    if (nd.props[mid].key < key) {
      lo = mid + 1;
    } else {
      hi = mid;
    }
  }
  if (lo < nd.props.size() && nd.props[lo].key == key) return &nd.props[lo];
  return nullptr;
}

}  // namespace

// ---- PropValue ----

PropValue PropValue::Int(int32_t v) {
  PropValue p;
  p.type = PropType::kInt;
  p.i = v;
  return p;
}
PropValue PropValue::Float(float v) {
  PropValue p;
  p.type = PropType::kFloat;
  p.f = v;
  return p;
}
PropValue PropValue::Bool(bool v) {
  PropValue p;
  p.type = PropType::kBool;
  p.i = v ? 1 : 0;
  return p;
}
PropValue PropValue::String(std::string v) {
  PropValue p;
  p.type = PropType::kString;
  p.s = std::move(v);
  return p;
}
PropValue PropValue::Rect(int32_t l, int32_t t, int32_t r, int32_t b) {
  PropValue p;
  p.type = PropType::kRect;
  p.rect[0] = l;
  p.rect[1] = t;
  p.rect[2] = r;
  p.rect[3] = b;
  return p;
}
PropValue PropValue::Point(int32_t x, int32_t y) {
  PropValue p;
  p.type = PropType::kPoint;
  p.rect[0] = x;
  p.rect[1] = y;
  return p;
}
PropValue PropValue::Bytes(std::vector<uint8_t> v) {
  PropValue p;
  p.type = PropType::kBytes;
  p.bytes = std::make_shared<const std::vector<uint8_t>>(std::move(v));
  return p;
}

PropValue PropValue::SharedBytes(std::shared_ptr<const std::vector<uint8_t>> v) {
  PropValue p;
  p.type = PropType::kBytes;
  p.bytes = std::move(v);
  return p;
}

bool PropValue::operator==(const PropValue& o) const {
  if (type != o.type) return false;
  switch (type) {
    case PropType::kInt:
    case PropType::kBool:
      return i == o.i;
    case PropType::kFloat:
      return f == o.f;
    case PropType::kString:
      return s == o.s;
    case PropType::kRect:
      return std::memcmp(rect, o.rect, sizeof(rect)) == 0;
    case PropType::kPoint:
      return rect[0] == o.rect[0] && rect[1] == o.rect[1];
    case PropType::kHandle:
      return handle.object_id == o.handle.object_id && handle.kind == o.handle.kind;
    case PropType::kBytes:
      if (bytes == o.bytes) return true;
      if (!bytes || !o.bytes) return false;
      return *bytes == *o.bytes;
  }
  return false;
}

// ---- 序列化 ----

std::vector<uint8_t> SerializeFull(const ViewSnapshot& snap,
                                   const std::vector<DrawCommand>& draw) {
  std::vector<uint8_t> seg;
  PutU32(seg, static_cast<uint32_t>(snap.nodes().size()));
  for (const ViewNode& nd : snap.nodes()) PutNodeFull(seg, nd);
  return MakeEnvelope(kKindFull, snap.revision(), seg, SerializeDraw(draw));
}

std::vector<uint8_t> SerializePatch(const ViewPatch& patch,
                                    const std::vector<DrawCommand>& draw) {
  std::vector<uint8_t> seg;
  PutU32(seg, patch.base_revision);
  PutU32(seg, static_cast<uint32_t>(patch.ops.size()));
  for (const NodePatch& op : patch.ops) {
    PutU8(seg, static_cast<uint8_t>(op.op));
    PutU8(seg, 0);
    PutU16(seg, 0);
    PutU32(seg, op.handle.object_id);
    PutU8(seg, static_cast<uint8_t>(op.handle.kind));
    PutU8(seg, 0);
    PutU16(seg, 0);
    PutU32(seg, op.parent_id);
    PutU32(seg, op.child_index);
    PutI32(seg, op.guest_view_id);
    PutStr16(seg, Utf8ToUtf16(op.class_name));
    PutU16(seg, static_cast<uint16_t>(op.props.size()));
    for (const Prop& pr : op.props) PutProp(seg, pr);
  }
  return MakeEnvelope(kKindPatch, patch.revision, seg, SerializeDraw(draw));
}

bool ParseEnvelope(const std::vector<uint8_t>& bytes, ViewSnapshot* full,
                   ViewPatch* patch, std::vector<DrawCommand>* draw,
                   uint32_t* revision, bool* is_patch) {
  Reader r{bytes.data(), bytes.size()};
  if (r.U32() != kMagic) return false;
  if (r.U16() != kVersion) return false;
  uint8_t kind = r.U8();
  r.U8();
  uint32_t rev = r.U32();
  uint32_t snap_bytes = r.U32();
  uint32_t draw_bytes = r.U32();
  if (!r.ok) return false;
  if (r.off + snap_bytes + draw_bytes != bytes.size()) return false;
  if (revision != nullptr) *revision = rev;
  bool is_p = kind == kKindPatch;
  if (is_patch != nullptr) *is_patch = is_p;

  Reader sr{r.p + r.off, snap_bytes};
  if (kind == kKindFull) {
    ViewSnapshotBuilder builder;
    builder.revision = rev;
    uint32_t count = sr.U32();
    if (!sr.ok) return false;
    builder.nodes.reserve(count);
    for (uint32_t i = 0; i < count && sr.ok; i++) builder.nodes.push_back(GetNodeFull(sr));
    if (!sr.ok) return false;
    RebuildChildren(builder.nodes);
    if (full != nullptr) *full = builder.Build();
  } else if (kind == kKindPatch) {
    ViewPatch local;
    ViewPatch* target = patch != nullptr ? patch : &local;
    target->revision = rev;
    target->ops.clear();
    target->base_revision = sr.U32();
    uint32_t count = sr.U32();
    if (!sr.ok) return false;
    for (uint32_t i = 0; i < count && sr.ok; i++) {
      NodePatch op;
      op.op = static_cast<PatchOpKind>(sr.U8());
      sr.U8();
      sr.U16();
      op.handle.object_id = sr.U32();
      op.handle.kind = static_cast<HostObjectKind>(sr.U8());
      sr.U8();
      sr.U16();
      op.parent_id = sr.U32();
      op.child_index = sr.U32();
      op.guest_view_id = sr.I32();
      op.class_name = Str16ToUtf8(sr);
      uint16_t props = sr.U16();
      for (uint16_t k = 0; k < props && sr.ok; k++) op.props.push_back(GetProp(sr));
      if (!sr.ok) return false;
      target->ops.push_back(std::move(op));
    }
    if (!sr.ok) return false;
  } else {
    return false;
  }

  if (draw != nullptr) {
    *draw = ParseDrawSegment(r.p + r.off + snap_bytes, draw_bytes);
    // ParseDrawSegment 遇坏数据返回空——与"0 命令"无法区分，这里再校验一遍。
    Reader dr{r.p + r.off + snap_bytes, draw_bytes};
    uint32_t count = dr.U32();
    for (uint32_t i = 0; i < count && dr.ok; i++) GetDrawCmd(dr);
    if (!dr.ok) return false;
  }
  return true;
}

std::vector<DrawCommand> ParseDrawSegment(const uint8_t* data, uint32_t len) {
  std::vector<DrawCommand> out;
  Reader r{data, len};
  uint32_t count = r.U32();
  if (!r.ok) return out;
  out.reserve(count);
  for (uint32_t i = 0; i < count && r.ok; i++) out.push_back(GetDrawCmd(r));
  if (!r.ok) out.clear();
  return out;
}

bool ApplyPatch(const ViewSnapshot& base, const ViewPatch& patch, ViewSnapshot* out) {
  if (out == nullptr) return false;
  if (patch.base_revision != 0 && patch.base_revision != base.revision()) return false;
  std::map<uint32_t, ViewNode> nodes;
  std::map<uint32_t, size_t> order;  // 保留基线先根序
  size_t seq = 0;
  for (const ViewNode& nd : base.nodes()) {
    nodes[nd.handle.object_id] = nd;
    order[nd.handle.object_id] = seq++;
  }
  for (const NodePatch& op : patch.ops) {
    switch (op.op) {
      case PatchOpKind::kAdd: {
        ViewNode nd;
        nd.handle = op.handle;
        nd.guest_view_id = op.guest_view_id;
        nd.class_name = op.class_name;
        nd.parent_id = op.parent_id;
        nd.child_index = op.child_index;
        nd.props = op.props;
        nodes[nd.handle.object_id] = nd;
        order[nd.handle.object_id] = seq++;
        break;
      }
      case PatchOpKind::kRemove: {
        nodes.erase(op.handle.object_id);
        order.erase(op.handle.object_id);
        break;
      }
      case PatchOpKind::kUpdate: {
        auto it = nodes.find(op.handle.object_id);
        if (it == nodes.end()) return false;
        for (const Prop& pr : op.props) {
          bool replaced = false;
          for (Prop& have : it->second.props) {
            if (have.key == pr.key) {
              have = pr;
              replaced = true;
              break;
            }
          }
          if (!replaced) it->second.props.push_back(pr);
        }
        if (op.guest_view_id != -1) it->second.guest_view_id = op.guest_view_id;
        break;
      }
    }
  }
  // 重建先根展开序（父在子前；同父按 child_index）。
  ViewSnapshotBuilder builder(base);
  builder.revision = patch.revision;
  builder.nodes.clear();
  std::map<uint32_t, std::vector<uint32_t>> kids;
  std::vector<uint32_t> roots;
  for (auto& [id, nd] : nodes) {
    if (nodes.count(nd.parent_id) != 0) {
      kids[nd.parent_id].push_back(id);
    } else {
      roots.push_back(id);
    }
    nd.children.clear();
  }
  for (auto& [pid, list] : kids) {
    std::sort(list.begin(), list.end(), [&](uint32_t a, uint32_t b) {
      if (nodes[a].child_index != nodes[b].child_index) {
        return nodes[a].child_index < nodes[b].child_index;
      }
      return order[a] < order[b];
    });
    nodes[pid].children = list;
  }
  std::function<void(uint32_t)> emit = [&](uint32_t id) {
    builder.nodes.push_back(nodes[id]);
    for (uint32_t c : nodes[id].children) emit(c);
  };
  std::sort(roots.begin(), roots.end(), [&](uint32_t a, uint32_t b) {
    return order[a] < order[b];
  });
  for (uint32_t id : roots) emit(id);
  *out = builder.Build();
  return true;
}

// ---- revision 管理 ----

ViewPatch DiffSnapshots(const ViewSnapshot& base, const ViewSnapshot& next) {
  ViewPatch patch;
  patch.base_revision = base.revision();
  patch.revision = next.revision();
  std::map<uint32_t, const ViewNode*> old_nodes;
  for (const ViewNode& nd : base.nodes()) old_nodes[nd.handle.object_id] = &nd;
  std::map<uint32_t, bool> seen;
  for (const ViewNode& nd : next.nodes()) {
    seen[nd.handle.object_id] = true;
    auto it = old_nodes.find(nd.handle.object_id);
    if (it == old_nodes.end()) {
      NodePatch op;
      op.op = PatchOpKind::kAdd;
      op.handle = nd.handle;
      op.guest_view_id = nd.guest_view_id;
      op.class_name = nd.class_name;
      op.parent_id = nd.parent_id;
      op.child_index = nd.child_index;
      op.props = nd.props;
      patch.ops.push_back(std::move(op));
      continue;
    }
    const ViewNode& old = *it->second;
    // 结构位移（换父）：退化为 Remove + Add（P1 口径）。
    if (old.parent_id != nd.parent_id) {
      NodePatch rm;
      rm.op = PatchOpKind::kRemove;
      rm.handle = nd.handle;
      rm.parent_id = old.parent_id;
      rm.child_index = old.child_index;
      patch.ops.push_back(rm);
      NodePatch op;
      op.op = PatchOpKind::kAdd;
      op.handle = nd.handle;
      op.guest_view_id = nd.guest_view_id;
      op.class_name = nd.class_name;
      op.parent_id = nd.parent_id;
      op.child_index = nd.child_index;
      op.props = nd.props;
      patch.ops.push_back(std::move(op));
      continue;
    }
    NodePatch up;
    up.op = PatchOpKind::kUpdate;
    up.handle = nd.handle;
    for (const Prop& pr : nd.props) {
      const Prop* old_pr = FindProp(old, pr.key);
      if (old_pr == nullptr || !(old_pr->value == pr.value)) up.props.push_back(pr);
    }
    // guest_view_id 变更随 Update 行（-1 = 未变更；ApplyPatch 同口径）。
    if (old.guest_view_id != nd.guest_view_id) {
      up.guest_view_id = nd.guest_view_id;
    }
    if (!up.props.empty() || up.guest_view_id != -1) patch.ops.push_back(std::move(up));
  }
  for (const ViewNode& nd : base.nodes()) {
    if (seen.count(nd.handle.object_id) == 0) {
      NodePatch rm;
      rm.op = PatchOpKind::kRemove;
      rm.handle = nd.handle;
      rm.parent_id = nd.parent_id;
      rm.child_index = nd.child_index;
      patch.ops.push_back(rm);
    }
  }
  return patch;
}

std::vector<uint8_t> ViewTreeMirror::Submit(const ViewSnapshot& next,
                                            const std::vector<DrawCommand>& draw) {
  revision_++;
  ViewSnapshotBuilder builder(next);
  builder.revision = revision_;
  ViewSnapshot snap = builder.Build();
  std::vector<uint8_t> env;
  if (!has_baseline_) {
    has_baseline_ = true;
    last_ = snap;
    return SerializeFull(snap, draw);
  }
  ViewPatch patch = DiffSnapshots(last_, snap);
  if (patch.ops.size() >= snap.nodes().size()) {
    last_ = snap;
    return SerializeFull(snap, draw);
  }
  last_ = snap;
  return SerializePatch(patch, draw);
}

void ViewTreeMirror::Reset() {
  last_ = ViewSnapshot{};
  has_baseline_ = false;
  revision_ = 0;
}

// ---- viewId 映射 ----

std::map<int32_t, uint32_t> BuildViewIdMap(const ViewSnapshot& snap) {
  std::map<int32_t, uint32_t> m;
  for (const ViewNode& nd : snap.nodes()) {
    if (nd.guest_view_id != -1) m.emplace(nd.guest_view_id, nd.handle.object_id);
  }
  return m;
}

const ViewNode* FindByGuestId(const ViewSnapshot& snap, int32_t guest_view_id) {
  for (const ViewNode& nd : snap.nodes()) {
    if (nd.guest_view_id == guest_view_id) return &nd;
  }
  return nullptr;
}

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
  const dexvm::runtime::ResourceSeam* seam = dexvm::runtime::GetResourceSeam();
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
uint32_t StableViewId(dexvm::mem::Heap* heap, dexvm::runtime::VObject* view) {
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

uint32_t NextGuestNodeGeneration(dexvm::runtime::VMState& state,
                                 uint32_t object_id,
                                 dexvm::runtime::VObject* view) {
  auto& table = state.guest.object_generations;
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

uint32_t GuestStableObjectId(dexvm::runtime::VMState& state,
                             dexvm::runtime::VObject* object) {
  return object == nullptr ? 0 : StableViewId(state.heap, object);
}

ViewSnapshot BuildSnapshotFromGuest(VMState& state, VObject* content_view) {
  ViewSnapshotBuilder snap;
  snap.process_id = static_cast<uint32_t>(state.guest.vm_process_id);
  snap.snapshot_id = state.guest.next_snapshot_id++;
  snap.frame_token = state.guest.frame_token;
  snap.captured_at_nanos =
      std::chrono::duration_cast<std::chrono::nanoseconds>(
          std::chrono::steady_clock::now().time_since_epoch())
          .count();
  uint32_t accent_color = 0;
  const std::string apk_path = GuestApkPath(state.linker);
  if (!apk_path.empty()) {
    dexvm::runtime::ResolveThemeColorAttr(apk_path, dexvm::runtime::GetAppThemeResId(),
                                          0x01010435 /* android:colorAccent */, &accent_color);
  }
  // 点击登记表代号推进（walk 到的视图标记为本代活视图；离树旧视图随后淘汰）。
  BeginGuestSnapshotWalk(state);
  std::map<uint32_t, VObject*> used_ids;
  std::set<VObject*> visited_views;
  long long sx_text = 0, sx_span = 0, sx_bg = 0, sx_draw = 0, sx_img = 0, sx_extra = 0;
  long long sx_t0 = 0;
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
        sx_nodes++;
        ViewNode nd;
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
        // GuestSurfaceHostView 正是拿 node.text 当 payload 去 loadData 的。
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
        auto host_handle_it = state.guest.host_view_handles.find(view);
        if (host_handle_it != state.guest.host_view_handles.end() &&
            host_handle_it->second != 0) {
          add(kPropHostViewHandle,
              PropValue::Int(static_cast<int32_t>(host_handle_it->second)));
        }
        if (dexvm::runtime::VField* host_handle =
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
        int32_t background_res = dexvm::runtime::GetViewBackgroundResource(state, view);
        add(kPropBackgroundTint,
            PropValue::Int(dexvm::runtime::GetViewBackgroundTint(state, view)));
        add(kPropIsViewGroup, PropValue::Bool(IsViewGroupInstance(view)));
        add(kPropIsImageView, PropValue::Bool(IsImageViewInstance(view)));
        add(kPropIsWebView, PropValue::Bool(IsWebViewInstance(view)));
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
        add(kPropBackgroundResource, PropValue::Int(background_res));
        if (bg_drawable != nullptr) {
          sx_begin();
          dexvm::runtime::RefreshViewDrawableState(state, view);
          std::vector<uint8_t> encoded;
          EncodeDrawableSpec(bg_drawable, &encoded, 0);
          sx_end(sx_bg);
          // kind=0 表示 guest Drawable 暂无可编码规格；不要下发空规格，
          // 否则宿主会把它当成"背景资源解码失败"并覆盖真实背景/画红框。
          const bool has_spec =
              !encoded.empty() && !(encoded.size() == 1 && encoded[0] == 0);
          if (has_spec) add(kPropBackgroundDrawable, PropValue::Bytes(std::move(encoded)));
        }
        sx_begin();
        auto custom_draw = state.guest.view_draws.find(view);
        if (custom_draw != state.guest.view_draws.end()) {
          auto encoded = EncodeDrawStreamCached(view, custom_draw->second, false);
          // 空命令流也是有效状态：增量 patch 必须显式下发空值，才能清掉
          // 上一帧仍有焦点时的覆盖层。
          add(kPropCustomDraw, PropValue::SharedBytes(encoded));
        }
        auto overlay_draw = state.guest.view_overlay_draws.find(view);
        if (overlay_draw != state.guest.view_overlay_draws.end()) {
          auto encoded = EncodeDrawStreamCached(
              reinterpret_cast<const void*>(reinterpret_cast<const uint8_t*>(view) + 1),
              overlay_draw->second, true);
          add(kPropOverlayDraw, PropValue::SharedBytes(encoded));
        }
        sx_end(sx_draw);
        if (accent_color != 0) add(kPropAccentColor, PropValue::Int(accent_color));
        add(kPropTextStyle, PropValue::Int(dexvm::runtime::GetViewTextStyle(state, view)));
        add(kPropFontFamily,
            PropValue::String(dexvm::runtime::GetViewFontFamily(state, view)));
        const std::string custom_font =
            dexvm::runtime::GetViewCustomFontFile(state, view);
        if (!custom_font.empty()) {
          add(kPropCustomFont, PropValue::String(custom_font));
        }
        if (cinfo.is_text_view && FindField(view->klass, "mText") != nullptr) {
          add(kPropIncludeFontPadding,
              PropValue::Bool(dexvm::runtime::GetViewIncludeFontPadding(state, view)));
          std::vector<uint8_t> spacing;
          PutF32(&spacing, dexvm::runtime::GetViewLineSpacingExtra(state, view));
          PutF32(&spacing, dexvm::runtime::GetViewLineSpacingMultiplier(state, view));
          add(kPropLineSpacing, PropValue::Bytes(std::move(spacing)));
          add(kPropLetterSpacing,
              PropValue::Float(dexvm::runtime::GetViewLetterSpacing(state, view)));
        }
        add(kPropAlpha, PropValue::Float(ViewF(view, "mAlpha")));
        add(kPropRotation, PropValue::Float(
            cinfo.off_rotation >= 0
                ? LocalGetFField(view, static_cast<uint32_t>(cinfo.off_rotation))
                : GuestViewFloat(state, view, "getRotation", 0.0f)));
        add(kPropElevation, PropValue::Float(dexvm::runtime::GetViewElevation(state, view)));
        add(kPropTranslationZ,
            PropValue::Float(dexvm::runtime::GetViewTranslationZ(state, view)));
        add(kPropScroll, PropValue::Point(ViewI(view, "mScrollX"), ViewI(view, "mScrollY")));
        auto overscroll = state.guest.view_overscroll.find(view);
#if defined(__ANDROID__)
        if (overscroll != state.guest.view_overscroll.end()) {
          state.guest.overscroll_snapshot_seen = true;
          state.guest.overscroll_age_ms = 0;
        }
#endif
        add(kPropOverscroll,
            overscroll == state.guest.view_overscroll.end()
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
              PropValue::Bool(dexvm::runtime::GetViewClipChildren(state, view)));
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
        add(kPropHasClickListener, PropValue::Bool(HasGuestClickListener(state, view)));
        add(kPropHasLongClickListener, PropValue::Bool(HasGuestLongClickListener(state, view)));
        add(kPropHasItemClick,
            PropValue::Bool(ViewRef(view, "mOnItemClickListener") != nullptr));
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
              ids[i] = static_cast<int32_t>(dexvm::runtime::ResolveGuestDrawableResource(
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
            ? dexvm::runtime::FindGuestBitmapDrawableInGraph(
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
            std::vector<uint8_t> pixels = EncodeBitmapPixels(bitmap_ref);
            if (!pixels.empty()) {
              add(kPropImagePixels, PropValue::Bytes(std::move(pixels)));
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
          ObjHeader* surface_bitmap = nullptr;
          bool external_active = false;
          if (surface_ref != nullptr && surface_ref->klass != nullptr) {
            VObject* guest_surface = reinterpret_cast<VObject*>(surface_ref);
            add(kPropGuestSurfaceObjectId,
                PropValue::Int(static_cast<int32_t>(StableViewId(
                    state.heap, guest_surface))));
            external_active =
                state.guest.egl_external_surface_objects.count(guest_surface) != 0;
            if (surface_ref->klass->descriptor == "Landroid/view/Surface;") {
              surface_bitmap = ViewRef(reinterpret_cast<VObject*>(surface_ref),
                                       "mBitmap");
              if (surface_bitmap == nullptr) {
                ObjHeader* texture =
                    ViewRef(reinterpret_cast<VObject*>(surface_ref),
                            "mSurfaceTexture");
                if (texture != nullptr) {
                  external_active =
                      external_active ||
                      state.guest.egl_external_surface_objects.count(
                          reinterpret_cast<VObject*>(texture)) != 0;
                  surface_bitmap =
                      ViewRef(reinterpret_cast<VObject*>(texture), "mBitmap");
                }
              }
            } else if (surface_ref->klass->descriptor ==
                       "Landroid/graphics/SurfaceTexture;") {
              surface_bitmap =
                  ViewRef(reinterpret_cast<VObject*>(surface_ref), "mBitmap");
            }
          }
          add(kPropGuestSurfaceExternalActive, PropValue::Bool(external_active));
          if (surface_bitmap != nullptr) {
            std::vector<uint8_t> pixels = EncodeBitmapPixels(surface_bitmap);
            if (!pixels.empty()) {
              add(kPropSurfacePixels, PropValue::Bytes(std::move(pixels)));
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
              dexvm::runtime::ProjectGuestSpinnerItems(state, view, &selected_position);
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
              dexvm::runtime::ProjectGuestSpinnerItems(state, view, &selected_position);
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
        bool focused = dexvm::runtime::IsViewFocused(state, view);
        add(kPropFocused, PropValue::Bool(focused));
        add(kPropFocusable, PropValue::Bool(dexvm::runtime::IsViewFocusable(state, view)));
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
            dexvm::runtime::GetViewContentDescriptionText(state, view);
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
        add(kPropNextFocusUp, PropValue::Int(dexvm::runtime::GetViewNextFocusId(state, view, 0)));
        add(kPropNextFocusDown, PropValue::Int(dexvm::runtime::GetViewNextFocusId(state, view, 1)));
        add(kPropNextFocusLeft, PropValue::Int(dexvm::runtime::GetViewNextFocusId(state, view, 2)));
        add(kPropNextFocusRight, PropValue::Int(dexvm::runtime::GetViewNextFocusId(state, view, 3)));
        add(kPropScale,
            PropValue::Point(
                static_cast<int32_t>(dexvm::runtime::GetViewScaleX(state, view) * 4096.0f),
                static_cast<int32_t>(dexvm::runtime::GetViewScaleY(state, view) * 4096.0f)));

        uint32_t self_id = nd.handle.object_id;
        snap.nodes.push_back(std::move(nd));

        VArray* children = reinterpret_cast<VArray*>(ViewRef(view, "mChildren"));
        if (children != nullptr) {
          for (int32_t i = 0; i < children->length; i++) {
            ObjHeader* ref = nullptr;
            std::memcpy(&ref, children->data() + static_cast<size_t>(i) * 8, sizeof(ref));
            if (ref == nullptr) continue;
            walk(reinterpret_cast<VObject*>(ref), self_id, static_cast<uint32_t>(i));
          }
        }
      };
  auto attach_window_props = [&](size_t node_index, VObject* root) {
    if (root == nullptr || node_index >= snap.nodes.size()) return;
    dexvm::framework::WindowManagerRuntime& windows =
        dexvm::framework::WindowManagerFor(state);
    dexvm::session::GuestWindow window;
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
  dexvm::runtime::LayoutDialogWindows(state);
  dexvm::runtime::DialogWindowInfo dialogs[8] = {};
  const size_t dialog_count = dexvm::runtime::CollectDialogWindows(dialogs, 8);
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
  snap.windows = dexvm::framework::WindowManagerFor(state).Snapshot();
  EndGuestSnapshotWalk(state);
  {
    const long long sx_total =
        (long long)std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch())
            .count() -
        snap.captured_at_nanos / 1000000LL;
    if (sx_total >= 30 && ViewTreeLoggingEnabled()) {
      __android_log_print(ANDROID_LOG_INFO, "DexVmSnap",
                          "nodes=%zu total=%lldms text=%lld span=%lld bg=%lld draw=%lld img=%lld",
                          sx_nodes, sx_total, sx_text / 1000, sx_span / 1000, sx_bg / 1000,
                          sx_draw / 1000, sx_img / 1000);
    }
  }
  return snap.Build();
}

// ---- 全局面 ----

ProtocolDrawSink& GlobalProtocolSink() {
  static thread_local ProtocolDrawSink sink;
  return sink;
}

ViewTreeMirror& GlobalViewTreeMirror() {
  static thread_local ViewTreeMirror mirror;
  return mirror;
}

void ResetUiBridgeProtocol() {
  GlobalProtocolSink().Clear();
  GlobalViewTreeMirror().Reset();
  ResetSceneFrameCache();
}

bool ExportViewTree(VMState* state, VObject* content_view, int32_t width, int32_t height,
                    dexvm::render::RenderOutput* output) {
  if (state == nullptr || output == nullptr) return false;
  ViewSnapshot snap = BuildSnapshotFromGuest(*state, content_view);
#if defined(__ANDROID__)
  if (ViewTreeLoggingEnabled()) {
  __android_log_print(ANDROID_LOG_INFO, "DexVmViewTree", "present root=%s nodes=%zu",
                      content_view != nullptr && content_view->klass != nullptr
                          ? content_view->klass->descriptor.c_str()
                          : "(dialog-only)",
                      snap.nodes().size());
  // TEMP DIAG: 节点树明细（首帧/快照结构分析；事后移除）。
  for (size_t i = 0; i < snap.nodes().size(); i++) {
    const ViewNode& node = snap.nodes()[i];
    __android_log_print(ANDROID_LOG_INFO, "DexVmViewTree", "  [%zu] %s id=0x%x parent=%u",
                        i, node.class_name.c_str(), node.guest_view_id, node.parent_id);
  }
  }
#endif
  return ExportViewTreeFromSnapshot(state, content_view, width, height, output, snap);
}

bool ExportViewTreeFromSnapshot(VMState* state, VObject* content_view, int32_t width,
                               int32_t height, dexvm::render::RenderOutput* output,
                               const ViewSnapshot& snap) {
  (void)content_view;
  if (state == nullptr || output == nullptr) return false;
  if (snap.nodes().empty()) return false;
  // Product path: Guest traversal -> class-agnostic Scene -> full/patch.
  dexvm::render::SceneFrame scene = BuildSceneFrame(snap, width, height);
  std::vector<uint8_t> env = SubmitSceneFrame(scene);
  return output->PresentViewTree(std::move(env));
}

bool ExportViewTreeErased(void* state, void* content_view, int32_t width,
                          int32_t height, dexvm::render::RenderOutput* output) {
  return ExportViewTree(static_cast<VMState*>(state),
                        static_cast<VObject*>(content_view), width, height,
                        output);
}

void RegisterUiBridgeProtocol() {
  SetViewTreeExporter(&ExportViewTree);
  dexvm::render::SetViewTreeExporter(&ExportViewTreeErased);
  SetGlobalDrawSink(&GlobalProtocolSink());
}

namespace {
// 加载自注册（app：ui_bridge_jni.cc 锚定本 TU；测试：显式 Register 亦可）。
struct ProtocolAutoRegister {
  ProtocolAutoRegister() { RegisterUiBridgeProtocol(); }
} g_protocol_auto_register;
}  // namespace

}  // namespace dexvm::bridge
