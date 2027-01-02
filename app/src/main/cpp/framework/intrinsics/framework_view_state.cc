#include "framework/intrinsics/framework_builtins.h"
#include "framework/intrinsics/framework_api/misc.h"

#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "core/class_linker.h"
#include "memory/heap.h"
#include "core/object_access.h"
#include "core/runtime_state.h"
#include "core/virtual_invoke.h"

namespace nestvm::runtime {
using namespace object_access;
namespace {

bool CallVirtual(VMState &state, VObject *object, const char *name,
                 std::vector<std::string> params, const char *ret,
                 const Value *args, size_t count, Value *result) {
  return InvokeVirtualByName(state, object, name, std::move(params), ret, args,
                             count, result);
}

void NotifyViewFocus(VMState &state, VObject *view, bool focused) {
  ObjHeader *listener = GetViewFocusListener(state, view);
  if (listener == nullptr)
    return;
  Value args[2] = {};
  args[0].ref = view;
  args[1].i = focused ? 1 : 0;
  CallVirtual(state, reinterpret_cast<VObject *>(listener), "onFocusChange",
              {"Landroid/view/View;", "Z"}, "V", args, 2, nullptr);
}

ViewSnapshotAux& AuxOf(VMState &state, VObject *view) {
  return state.guest.view.view_aux[view];
}

} // namespace

void SetViewBackgroundResource(VMState &state, VObject *view,
                               int32_t resource_id) {
  if (view == nullptr)
    return;
  AuxOf(state, view).bg_resource = resource_id;
}

// TextView 当前自定义字体文件（Typeface.mFontFile，createFromAsset/File
// 材料化落盘路径）；无自定义字体返回空串。场景桥把它投影给宿主 TextView。
std::string GetViewCustomFontFile(VMState &state, VObject *view) {
  (void)state;
  if (view == nullptr || view->klass == nullptr)
    return {};
  VField *typeface_field = FindInstanceField(view->klass, "mTypeface");
  if (typeface_field == nullptr)
    return {};
  ObjHeader *typeface_ref = GetRefField(view, typeface_field->offset);
  if (typeface_ref == nullptr || typeface_ref->klass == nullptr)
    return {};
  VField *file_field = FindInstanceField(typeface_ref->klass, "mFontFile");
  if (file_field == nullptr)
    return {};
  ObjHeader *file_ref =
      GetRefField(reinterpret_cast<VObject *>(typeface_ref), file_field->offset);
  if (file_ref == nullptr || file_ref->klass == nullptr ||
      file_ref->klass->descriptor != "Ljava/lang/String;")
    return {};
  return static_cast<VString *>(file_ref)->ToModifiedUtf8();
}

int32_t GetViewBackgroundResource(VMState &state, VObject *view) {
  auto found = state.guest.view.view_aux.find(view);
  return found == state.guest.view.view_aux.end() ? 0 : found->second.bg_resource;
}

void SetViewBackgroundDrawable(VMState &state, VObject *view,
                               ObjHeader *drawable) {
  if (view == nullptr)
    return;
  if (drawable == nullptr) {
    state.guest.view.view_background_drawable.erase(view);
    return;
  }
  state.guest.view.view_background_drawable[view] = drawable;
  if (state.heap != nullptr) {
    state.heap->Pin(view);
    state.heap->Pin(drawable);
  }
  RefreshViewDrawableState(state, view);
  RequestGuestLayout(state);
}

ObjHeader *GetViewBackgroundDrawable(VMState &state, VObject *view) {
  auto found = state.guest.view.view_background_drawable.find(view);
  return found == state.guest.view.view_background_drawable.end() ? nullptr
                                                             : found->second;
}

void RefreshViewDrawableState(VMState &state, VObject *view) {
  if (view == nullptr || state.linker == nullptr)
    return;
  ObjHeader *background = GetViewBackgroundDrawable(state, view);
  if (background == nullptr || background->klass == nullptr ||
      background->klass->descriptor !=
          "Landroid/graphics/drawable/StateListDrawable;") {
    return;
  }
  constexpr int32_t kFocused = 16842908;
  constexpr int32_t kWindowFocused = 16842909;
  constexpr int32_t kEnabled = 16842910;
  constexpr int32_t kSelected = 16842913;
  constexpr int32_t kPressed = 16842919;
  constexpr int32_t kActivated = 16843518;
  // 状态集合未变化时跳过分配 int[] 与 guest setState 虚调用（快照每帧对
  // 每个视图都会刷新 Drawable 状态，绝大多数帧状态位完全相同）。
  uint8_t state_mask = 0;
  if (IsViewEnabled(state, view)) state_mask |= 1u;
  if (state.guest.view.window_focused) state_mask |= 2u;
  if (IsViewFocused(state, view)) state_mask |= 4u;
  auto pressed = state.guest.input.touch_pressed.find(view);
  if (pressed != state.guest.input.touch_pressed.end() && pressed->second) {
    state_mask |= 8u;
  }
  if (IsViewSelected(state, view)) state_mask |= 16u;
  if (IsViewActivated(state, view)) state_mask |= 32u;
  auto applied = state.guest.view.view_drawable_state_applied.find(view);
  if (applied != state.guest.view.view_drawable_state_applied.end() &&
      applied->second.drawable == background && applied->second.mask == state_mask) {
    return;
  }
  std::vector<int32_t> values;
  values.reserve(6);
  if (state_mask & 1u) values.push_back(kEnabled);
  if (state_mask & 2u) values.push_back(kWindowFocused);
  if (state_mask & 4u) values.push_back(kFocused);
  if (state_mask & 8u) values.push_back(kPressed);
  if (state_mask & 16u) values.push_back(kSelected);
  if (state_mask & 32u) values.push_back(kActivated);

  VClass *int_array =
      state.linker->FindArrayClass(state.linker->PrimitiveClass('I'));
  VArray *args_array =
      int_array == nullptr
          ? nullptr
          : state.linker->AllocArray(int_array,
                                     static_cast<int32_t>(values.size()));
  if (args_array == nullptr)
    return;
  for (size_t i = 0; i < values.size(); ++i) {
    args_array->store_raw(static_cast<int32_t>(i), static_cast<uint32_t>(values[i]));
  }
  if (state.heap != nullptr)
    state.heap->Pin(args_array);
  Value arg{};
  arg.ref = reinterpret_cast<ObjHeader *>(args_array);
  Value changed{};
  if (!CallVirtual(state, reinterpret_cast<VObject *>(background), "setState",
                   {"[I"}, "Z", &arg, 1, &changed)) {
    state.ClearException();
  }
  state.guest.view.view_drawable_state_applied[view] =
      DrawableStateApplied{background, state_mask};
  if (state.heap != nullptr)
    state.heap->Unpin(args_array);
}

void SetViewBackgroundTint(VMState &state, VObject *view, int32_t color) {
  if (view == nullptr || color == 0)
    return;
  AuxOf(state, view).bg_tint = color;
}

int32_t GetViewBackgroundTint(VMState &state, VObject *view) {
  auto found = state.guest.view.view_aux.find(view);
  return found == state.guest.view.view_aux.end() ? 0 : found->second.bg_tint;
}

void SetViewTextStyle(VMState &state, VObject *view, int32_t style) {
  if (view == nullptr || style == 0)
    return;
  state.guest.view.view_text_style[view] = style;
}

int32_t GetViewTextStyle(VMState &state, VObject *view) {
  auto found = state.guest.view.view_text_style.find(view);
  return found == state.guest.view.view_text_style.end() ? 0 : found->second;
}

void SetViewFontFamily(VMState &state, VObject *view,
                       const std::string &family) {
  if (view == nullptr || family.empty())
    return;
  state.guest.view.view_font_family[view] = family;
}

std::string GetViewFontFamily(VMState &state, VObject *view) {
  auto found = state.guest.view.view_font_family.find(view);
  return found == state.guest.view.view_font_family.end() ? std::string()
                                                     : found->second;
}

void SetViewFocusable(VMState &state, VObject *view, bool focusable) {
  if (view != nullptr)
    state.guest.view.view_focusable[view] = focusable;
}

void SetViewNextFocusId(VMState &state, VObject *view, int direction,
                        int32_t id) {
  if (view == nullptr || direction < 0 || direction > 3)
    return;
  AuxOf(state, view).next_focus[direction] = id;
}

int32_t GetViewNextFocusId(VMState &state, VObject *view, int direction) {
  if (view == nullptr || direction < 0 || direction > 3)
    return 0;
  auto found = state.guest.view.view_aux.find(view);
  return found == state.guest.view.view_aux.end()
             ? 0
             : found->second.next_focus[direction];
}

void GetViewNextFocusIds(VMState &state, VObject *view, int32_t out_ids[4]) {
  out_ids[0] = out_ids[1] = out_ids[2] = out_ids[3] = 0;
  if (view == nullptr) return;
  auto found = state.guest.view.view_aux.find(view);
  if (found == state.guest.view.view_aux.end()) return;
  for (int i = 0; i < 4; ++i)
    out_ids[i] = found->second.next_focus[i];
}

bool IsViewFocusable(VMState &state, VObject *view) {
  if (view != nullptr && view->klass != nullptr) {
    VField *focusable =
        object_access::FindInstanceField(view->klass, "mFocusable");
    if (focusable != nullptr &&
        object_access::GetIField(view, focusable->offset) != 0) {
      return true;
    }
  }
  auto found = state.guest.view.view_focusable.find(view);
  if (found != state.guest.view.view_focusable.end() && found->second)
    return true;
  for (VClass *klass = view == nullptr ? nullptr : view->klass;
       klass != nullptr; klass = klass->super_class) {
    if (klass->descriptor == "Landroid/widget/EditText;" ||
        klass->descriptor == "Landroid/widget/AutoCompleteTextView;") {
      return true;
    }
  }
  return false;
}

bool IsViewFocused(VMState &state, VObject *view) {
  if (view != nullptr && view->klass != nullptr) {
    VField *focused = object_access::FindInstanceField(view->klass, "mFocused");
    if (focused != nullptr &&
        object_access::GetIField(view, focused->offset) != 0) {
      return true;
    }
    VField *by_default =
        object_access::FindInstanceField(view->klass, "mFocusedByDefault");
    if (by_default != nullptr &&
        object_access::GetIField(view, by_default->offset) != 0) {
      return true;
    }
  }
  auto found = state.guest.view.view_focused.find(view);
  return found != state.guest.view.view_focused.end() && found->second;
}

void SetViewFocusListener(VMState &state, VObject *view, ObjHeader *listener) {
  if (view == nullptr)
    return;
  if (listener == nullptr) {
    state.guest.view.view_focus_listener.erase(view);
    return;
  }
  state.guest.view.view_focus_listener[view] = listener;
  if (state.heap != nullptr) {
    state.heap->Pin(view);
    state.heap->Pin(listener);
  }
}

ObjHeader *GetViewFocusListener(VMState &state, VObject *view) {
  auto found = state.guest.view.view_focus_listener.find(view);
  return found == state.guest.view.view_focus_listener.end() ? nullptr
                                                        : found->second;
}

namespace {

int32_t ViewIntField(VObject *view, const char *name, int32_t fallback) {
  if (view == nullptr || view->klass == nullptr) return fallback;
  VField *f = FindInstanceField(view->klass, name);
  return f != nullptr ? GetIField(view, f->offset) : fallback;
}

VObject *FirstFocusableDescendant(VMState &state, VObject *view, int depth) {
  if (view == nullptr || view->klass == nullptr || depth > 64) return nullptr;
  VField *cf = FindInstanceField(view->klass, "mChildren");
  if (cf == nullptr) return nullptr;
  VArray *children =
      reinterpret_cast<VArray *>(GetRefField(view, cf->offset));
  if (children == nullptr) return nullptr;
  for (int32_t i = 0; i < children->length; ++i) {
    VObject *child = reinterpret_cast<VObject *>(GetArrRef(children, i));
    if (child == nullptr || child->klass == nullptr) continue;
    if (ViewIntField(child, "mVisibility", 0) != 0) continue;
    if (!IsViewEnabled(state, child)) continue;
    if (ViewIntField(child, "mDescendantFocusability",
                     0x00020000) !=
        0x00060000) {
      VObject *descendant = FirstFocusableDescendant(state, child, depth + 1);
      if (descendant != nullptr) return descendant;
    }
    if (IsViewFocusable(state, child)) return child;
  }
  return nullptr;
}

} // namespace

bool RequestViewFocus(VMState &state, VObject *view, int direction,
                      ObjHeader *previously_focused_rect) {
  if (view == nullptr) return false;
  if (view->klass != nullptr &&
      FindInstanceField(view->klass, "mChildren") != nullptr) {
    Value focus_args[2] = {};
    focus_args[0].i = direction;
    focus_args[1].ref = previously_focused_rect;
    Value handled{};
    if (CallVirtual(state, view, "onRequestFocusInDescendants",
                    {"I", "Landroid/graphics/Rect;"}, "Z", focus_args, 2,
                    &handled)) {
      if (handled.i != 0) return true;
    } else if (state.HasPendingException()) {
      state.ClearException();
    }
  }
  VObject *target = FirstFocusableDescendant(state, view, 0);
  if (target == nullptr && IsViewFocusable(state, view)) target = view;
  if (target == nullptr) return false;
  std::vector<VObject *> stale;
  for (auto &[candidate, focused] : state.guest.view.view_focused) {
    if (focused && candidate != target)
      stale.push_back(candidate);
  }
  for (VObject *candidate : stale) {
    state.guest.view.view_focused[candidate] = false;
    RefreshViewDrawableState(state, candidate);
    NotifyViewFocus(state, candidate, false);
  }
  if (state.guest.view.focused_view == target)
    return true;
  state.guest.view.focused_view = target;
  state.guest.view.view_focused[target] = true;
  RefreshViewDrawableState(state, target);
  NotifyViewFocus(state, target, true);
  RequestGuestLayout(state);
  return true;
}

void ClearViewFocus(VMState &state) {
  std::vector<VObject *> stale;
  for (auto &[candidate, focused] : state.guest.view.view_focused) {
    if (focused)
      stale.push_back(candidate);
  }
  state.guest.view.focused_view = nullptr;
  for (VObject *candidate : stale) {
    state.guest.view.view_focused[candidate] = false;
    RefreshViewDrawableState(state, candidate);
    NotifyViewFocus(state, candidate, false);
  }
  RequestGuestLayout(state);
}

void SetViewScale(VMState &state, VObject *view, float x, float y) {
  if (view == nullptr)
    return;
  ViewSnapshotAux &aux = AuxOf(state, view);
  aux.scale_x = x;
  aux.scale_y = y;
  if (view->klass != nullptr) {
    if (VField *fx = FindInstanceField(view->klass, "mScaleX")) {
      SetFField(view, fx->offset, x);
    }
    if (VField *fy = FindInstanceField(view->klass, "mScaleY")) {
      SetFField(view, fy->offset, y);
    }
  }
}

void SetViewScaleX(VMState &state, VObject *view, float x) {
  if (view != nullptr)
    AuxOf(state, view).scale_x = x;
}

void SetViewScaleY(VMState &state, VObject *view, float y) {
  if (view != nullptr)
    AuxOf(state, view).scale_y = y;
}

float GetViewScaleX(VMState &state, VObject *view) {
  auto found = state.guest.view.view_aux.find(view);
  return found == state.guest.view.view_aux.end() ? 1.0f : found->second.scale_x;
}

float GetViewScaleY(VMState &state, VObject *view) {
  auto found = state.guest.view.view_aux.find(view);
  return found == state.guest.view.view_aux.end() ? 1.0f : found->second.scale_y;
}

void SetViewRotation(VMState &state, VObject *view, float degrees) {
  if (view != nullptr)
    state.guest.view.view_rotation[view] = degrees;
}

float GetViewRotation(VMState &state, VObject *view) {
  auto found = state.guest.view.view_rotation.find(view);
  return found == state.guest.view.view_rotation.end() ? 0.0f : found->second;
}

void SetViewElevation(VMState &state, VObject *view, float elevation) {
  if (view != nullptr)
    state.guest.view.view_elevation[view] = elevation;
}

float GetViewElevation(VMState &state, VObject *view) {
  auto found = state.guest.view.view_elevation.find(view);
  return found == state.guest.view.view_elevation.end() ? 0.0f : found->second;
}

void SetViewTranslationZ(VMState &state, VObject *view, float translation_z) {
  if (view != nullptr)
    state.guest.view.view_translation_z[view] = translation_z;
}

float GetViewTranslationZ(VMState &state, VObject *view) {
  auto found = state.guest.view.view_translation_z.find(view);
  return found == state.guest.view.view_translation_z.end() ? 0.0f : found->second;
}

bool IsViewSelected(VMState &state, VObject *view) {
  auto found = state.guest.view.view_selected.find(view);
  return found != state.guest.view.view_selected.end() && found->second != 0;
}

bool IsViewActivated(VMState &state, VObject *view) {
  auto found = state.guest.view.view_activated.find(view);
  return found != state.guest.view.view_activated.end() && found->second != 0;
}

bool IsViewEnabled(VMState &state, VObject *view) {
  auto found = state.guest.view.view_enabled.find(view);
  return found == state.guest.view.view_enabled.end() || found->second;
}

void SetViewEnabled(VMState &state, VObject *view, bool enabled) {
  if (view == nullptr)
    return;
  state.guest.view.view_enabled[view] = enabled;
  RefreshViewDrawableState(state, view);
  RequestGuestLayout(state);
}

bool GetViewFitsSystemWindows(VMState &state, VObject *view) {
  auto found = state.guest.view.view_fits_system_windows.find(view);
  return found != state.guest.view.view_fits_system_windows.end() && found->second;
}

void SetViewFitsSystemWindows(VMState &state, VObject *view, bool fits) {
  if (view != nullptr)
    state.guest.view.view_fits_system_windows[view] = fits;
}

void SetViewOnApplyWindowInsetsListener(VMState &state, VObject *view,
                                        VObject *listener) {
  if (view == nullptr)
    return;
  state.guest.view.view_insets_listener[view] = listener;
  if (listener != nullptr && state.heap != nullptr) {
    state.heap->Pin(view);
    state.heap->Pin(listener);
  }
}

bool HasViewOnApplyWindowInsetsListener(VMState &state, VObject *view) {
  auto found = state.guest.view.view_insets_listener.find(view);
  return found != state.guest.view.view_insets_listener.end() &&
         found->second != nullptr;
}

void SetViewImportantForAccessibility(VMState &state, VObject *view,
                                      int value) {
  if (view != nullptr) {
    state.guest.view.view_important_for_accessibility[view] = value;
  }
}

int GetViewImportantForAccessibility(VMState &state, VObject *view) {
  auto found = state.guest.view.view_important_for_accessibility.find(view);
  return found == state.guest.view.view_important_for_accessibility.end()
             ? 0
             : found->second;
}

void SetViewAccessibilityLiveRegion(VMState &state, VObject *view, int value) {
  if (view != nullptr) {
    state.guest.view.view_accessibility_live_region[view] = value;
  }
}

int GetViewAccessibilityLiveRegion(VMState &state, VObject *view) {
  auto found = state.guest.view.view_accessibility_live_region.find(view);
  return found == state.guest.view.view_accessibility_live_region.end()
             ? 0
             : found->second;
}

std::string GetViewContentDescriptionText(VMState &state, VObject *view) {
  auto found = state.guest.view.view_content_description.find(view);
  if (found == state.guest.view.view_content_description.end() ||
      found->second == nullptr) {
    return "";
  }
  return static_cast<VString *>(found->second)->ToModifiedUtf8();
}

void SetViewIncludeFontPadding(VMState &state, VObject *view, bool include) {
  if (view != nullptr)
    state.guest.view.view_include_font_padding[view] = include;
}

bool GetViewIncludeFontPadding(VMState &state, VObject *view) {
  auto found = state.guest.view.view_include_font_padding.find(view);
  return found == state.guest.view.view_include_font_padding.end() || found->second;
}

void SetViewLineSpacing(VMState &state, VObject *view, float extra,
                        float multiplier) {
  if (view == nullptr)
    return;
  state.guest.view.view_line_spacing_extra[view] = extra;
  state.guest.view.view_line_spacing_multiplier[view] = multiplier;
}

float GetViewLineSpacingExtra(VMState &state, VObject *view) {
  auto found = state.guest.view.view_line_spacing_extra.find(view);
  return found == state.guest.view.view_line_spacing_extra.end() ? 0.0f
                                                            : found->second;
}

float GetViewLineSpacingMultiplier(VMState &state, VObject *view) {
  auto found = state.guest.view.view_line_spacing_multiplier.find(view);
  return found == state.guest.view.view_line_spacing_multiplier.end()
             ? 1.0f
             : found->second;
}

void SetViewLetterSpacing(VMState &state, VObject *view, float spacing) {
  if (view != nullptr)
    state.guest.view.view_letter_spacing[view] = spacing;
}

float GetViewLetterSpacing(VMState &state, VObject *view) {
  auto found = state.guest.view.view_letter_spacing.find(view);
  return found == state.guest.view.view_letter_spacing.end() ? 0.0f : found->second;
}

void SetViewClipChildren(VMState &state, VObject *view, bool clip) {
  if (view != nullptr)
    state.guest.view.view_clip_children[view] = clip;
}

bool GetViewClipChildren(VMState &state, VObject *view) {
  auto found = state.guest.view.view_clip_children.find(view);
  return found == state.guest.view.view_clip_children.end() || found->second;
}

void SetViewClipToPadding(VMState &state, VObject *view, bool clip) {
  if (view != nullptr)
    state.guest.view.view_clip_to_padding[view] = clip;
}

bool GetViewClipToPadding(VMState &state, VObject *view) {
  auto found = state.guest.view.view_clip_to_padding.find(view);
  return found == state.guest.view.view_clip_to_padding.end() || found->second;
}

} // namespace nestvm::runtime
