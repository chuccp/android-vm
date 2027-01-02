#pragma once

#include <atomic>
#include <cstdint>
#include <array>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "render_contract/draw_model.h"

namespace nestvm::framework {
class WindowManagerRuntime;
}

namespace nestvm::runtime {

struct VObject;
struct ObjHeader;

struct ClickEntry {
  VObject* view = nullptr;
  VObject* listener = nullptr;
  VObject* long_listener = nullptr;
  std::vector<ObjHeader*> text_watchers;
  uint32_t object_id = 0;
  uint64_t seen_gen = 0;
};

struct PopupRef {
  uint32_t token = 0;
  VObject* popup = nullptr;
  VObject* anchor = nullptr;
};

struct GuestFlingState {
  VObject* view = nullptr;
  float velocity_x = 0.0f;
  float velocity_y = 0.0f;
  int32_t elapsed_ms = 0;
};

struct GuestServiceBinding {
  VObject* connection = nullptr;
  VObject* binder = nullptr;
  VObject* intent = nullptr;
};

// AOSP startService/bindService 不在此调用栈内同步执行 Service.onCreate：
// 服务生命周期必须作为主 Looper 上的后续消息派发，保证 Application.onCreate
// 返回前启动任务（如 ServiceFacade 注册）已完成。操作在调用瞬间排队，
// 真正执行时才创建实例并触发生命周期回调。
struct DeferredServiceOp {
  bool bind = false;
  std::string descriptor;
  std::string process_name;
  VObject* context = nullptr;
  VObject* intent = nullptr;
  VObject* connection = nullptr;
  VObject* component_name = nullptr;
  int32_t start_id = 0;
};

struct GuestServiceRecord {
  VObject* instance = nullptr;
  std::string process_name;
  int32_t next_start_id = 1;
  int32_t last_start_id = 0;
  int32_t start_count = 0;
  int32_t bind_count = 0;
  bool started = false;
  bool dispatch_depth = false;
  bool rebind_pending = false;
  bool foreground = false;
  int32_t foreground_id = 0;
  VObject* foreground_notification = nullptr;
  std::vector<GuestServiceBinding> bindings;
  VObject* last_bind_intent = nullptr;
  VObject* last_binder = nullptr;
};

// Heap-bound side tables owned by one VMState. This object must die with the
// heap that produced its VObject pointers. Domain state is grouped by owner
// (services/input/view/activity/render/looper) instead of a flat field bag.

struct GuestServiceState {
  std::map<std::string, GuestServiceRecord> service_records;
  std::map<int64_t, DeferredServiceOp> deferred_service_ops;
  int64_t next_deferred_service_op = 1;
  std::vector<ObjHeader*> shutdown_hooks;
  std::string current_process_name;
  VObject* initial_application = nullptr;
  size_t idle_handler_runs = 0;
  std::map<std::string, VObject*> provider_instances;
  std::map<std::string, std::string> provider_processes;
  VObject* content_resolver = nullptr;
  VObject* notification_manager = nullptr;
  VObject* audio_manager = nullptr;
  VObject* telephony_manager = nullptr;
  VObject* sensor_manager = nullptr;
  VObject* location_manager = nullptr;
  VObject* display_manager = nullptr;
  VObject* vibrator = nullptr;
  VObject* input_method_manager = nullptr;
  VObject* display_metrics_fallback = nullptr;
  int32_t vm_process_id = 0;
  int32_t binder_calling_pid_override = 0;
  int32_t binder_calling_uid_override = 0;
  int32_t vm_parent_process_id = 10000;
  int32_t vm_uid = 0;
  int32_t vm_child_process_id = 0;
  int32_t host_process_id = 0;
  nestvm::framework::WindowManagerRuntime* window_manager = nullptr;
};

struct GuestInputState {
  std::unordered_map<VObject*, ObjHeader*> touch_delegates;
  std::unordered_map<VObject*, ObjHeader*> touch_listeners;
  std::unordered_map<VObject*, bool> touch_pressed;
  std::unordered_map<VObject*, int64_t> touch_down_time;
  std::unordered_map<VObject*, float> touch_down_x;
  std::unordered_map<VObject*, float> touch_down_y;
  std::unordered_map<VObject*, bool> touch_long_dispatched;
  std::unordered_map<VObject*, std::pair<int32_t, int32_t>> text_selection;
  VObject* pointer_target = nullptr;
  float pointer_down_global_x = 0.0f;
  float pointer_down_global_y = 0.0f;
  float pointer_target_x = 0.0f;
  float pointer_target_y = 0.0f;
  float pointer_last_global_x = 0.0f;
  float pointer_last_global_y = 0.0f;
  int64_t pointer_down_time = 0;
  int64_t pointer_last_event_time = 0;
  float pointer_velocity_x = 0.0f;
  float pointer_velocity_y = 0.0f;
  bool pointer_handled = false;
  VObject* pointer_capture_view = nullptr;
  std::vector<GuestFlingState> active_flings;
  std::unordered_map<VObject*, std::pair<int32_t, int32_t>> view_overscroll;
  int32_t overscroll_age_ms = -1;
  bool overscroll_snapshot_seen = false;
};

struct DrawableStateApplied {
  ObjHeader* drawable = nullptr;
  uint8_t mask = 0;
};

struct ViewSnapshotAux {
  int32_t bg_resource = 0;
  int32_t bg_tint = 0;
  int32_t next_focus[4] = {0, 0, 0, 0};
  float scale_x = 1.0f;
  float scale_y = 1.0f;
};

struct GuestViewState {
  // object_id -> (view identity, generation) used by the UI snapshot walker.
  std::unordered_map<uint32_t, std::pair<VObject*, uint32_t>> object_generations;
  std::unordered_map<VObject*, VObject*> context_themes;
  std::unordered_map<VObject*, VObject*> view_overlays;
  std::unordered_map<VObject*, std::vector<VObject*>> component_callbacks;
  std::unordered_map<VObject*, std::vector<std::string>> intent_filter_actions;
  std::unordered_map<VObject*, std::vector<std::string>> intent_filter_categories;
  std::unordered_map<VObject*, std::pair<int32_t, int32_t>> view_min_sizes;
  // VmHostView 绑定出来的宿主真 View 句柄（guest View 实例 -> HostUiBridge 句柄）。
  std::unordered_map<VObject*, int64_t> host_view_handles;
  std::unordered_map<VObject*, VObject*> view_tree_observers;
  std::set<VObject*> layout_requested_views;
  // requestLayout/invalidate 可在任意 guest 线程调用（AOSP：失效标记由 UI 线程
  // 消费），跨线程读写必须用原子量。
  std::atomic<bool> layout_requested{false};
  std::atomic<bool> draw_requested{false};
  bool window_focused = false;
  bool view_attached = false;
  std::unordered_map<VObject*, int> view_selected;
  std::unordered_map<VObject*, int> view_activated;
  std::unordered_map<VObject*, float> view_rotation;
  std::unordered_map<VObject*, ObjHeader*> view_content_description;
  // 快照热路径辅助状态合并表：背景资源/tint、nextFocus 四向、scale 单次
  // 哈希查找取齐（原先每节点 5 次独立 unordered_map 查找）。
  std::unordered_map<VObject*, ViewSnapshotAux> view_aux;
  std::unordered_map<VObject*, ObjHeader*> view_background_drawable;
  std::unordered_map<VObject*, int32_t> view_text_style;
  std::unordered_map<VObject*, std::string> view_font_family;
  std::unordered_map<VObject*, bool> view_focusable;
  std::unordered_map<VObject*, bool> view_focused;
  std::unordered_map<VObject*, ObjHeader*> view_focus_listener;
  std::unordered_map<VObject*, float> view_elevation;
  std::unordered_map<VObject*, float> view_translation_z;
  std::unordered_map<VObject*, bool> view_include_font_padding;
  std::unordered_map<VObject*, float> view_line_spacing_extra;
  std::unordered_map<VObject*, float> view_line_spacing_multiplier;
  std::unordered_map<VObject*, float> view_letter_spacing;
  std::unordered_map<VObject*, bool> view_clip_children;
  std::unordered_map<VObject*, bool> view_clip_to_padding;
  std::unordered_map<VObject*, bool> view_enabled;
  std::unordered_map<VObject*, bool> view_fits_system_windows;
  std::unordered_map<VObject*, int> view_important_for_accessibility;
  std::unordered_map<VObject*, int> view_accessibility_live_region;
  std::unordered_map<VObject*, VObject*> view_insets_listener;
  std::unordered_map<VObject*, VObject*> view_animation;
  std::unordered_map<VObject*, VObject*> view_layout_animation;
  std::unordered_map<VObject*, VObject*> view_layout_transition;
  // 已下发给 StateListDrawable 的最后状态集合（drawable + 状态位），避免每帧
  // 对同一视图重复分配 int[] 并执行 guest setState 虚调用。
  std::unordered_map<VObject*, DrawableStateApplied> view_drawable_state_applied;
  std::unordered_map<VObject*, ClickEntry> click_entries;
  uint64_t click_generation = 0;
  uint64_t next_snapshot_id = 1;
  uint64_t frame_token = 1;
  std::vector<PopupRef> popup_refs;
  uint32_t next_popup_token = 1;
  VObject* focused_view = nullptr;
};

struct GuestActivityState {
  std::map<VObject*, VObject*> fragment_manager_by_activity;
  std::map<VObject*, VObject*> fragment_manager_host;
  std::map<VObject*, std::vector<VObject*>> fragment_lists;
  std::map<VObject*, std::vector<VObject*>> fragment_transactions;
  std::map<VObject*, std::vector<VObject*>> added_content_views;
  std::map<VObject*, VObject*> layout_inflaters;
  std::unordered_map<ObjHeader*, ObjHeader*> window_callback;
  std::unordered_map<ObjHeader*, VObject*> decor_by_window;
  std::unordered_map<ObjHeader*, VObject*> content_by_window;
};

struct GuestRenderState {
  std::map<void*, VObject*> egl_window_surfaces;
  std::set<VObject*> egl_gpu_surfaces;
  std::set<void*> egl_external_surfaces;
  std::set<VObject*> egl_external_surface_objects;
  std::unordered_map<VObject*, std::vector<render::DrawCommand>> view_draws;
  // app-owned ViewGroup 覆写 dispatchDraw 的自绘命令流（AOSP dispatchDraw 语义：
  // 在子树之后/之前绘制），宿主在子树之后按层合成。
  std::unordered_map<VObject*, std::vector<render::DrawCommand>> view_overlay_draws;
  // View.onDrawForeground 绘制的 mForeground Drawable（含应用自定义 Drawable）
  // 命令流：AOSP 语义在子树之后绘制，录制与缓存策略同 onDraw。
  std::unordered_map<VObject*, std::vector<render::DrawCommand>> view_foreground_draws;
  // 显示列表缓存（AOSP RenderNode/display-list 语义）：被 invalidate 过的
  // app-owned 自绘视图才需要在下一帧重新录制 onDraw/dispatchDraw 命令流。
  // invalidate()/invalidateDisplayList() 可在任意 guest 线程调用（AOSP 的
  // View 失效标记由 UI 线程消费），此表跨线程读写，必须加锁。
  std::mutex draw_capture_mu;
  std::set<VObject*> draw_capture_dirty;
};

struct GuestLooperState {
  std::vector<VObject*> loopers;
  std::map<VObject*, VObject*> thread_looper;
  VObject* main_thread = nullptr;
  bool pumping = false;
  VObject* message_pool = nullptr;
  int32_t message_pool_size = 0;
};

struct GuestVmState {
  GuestServiceState services;
  GuestInputState input;
  GuestViewState view;
  GuestActivityState activity;
  GuestRenderState render;
  GuestLooperState looper;
};

}  // namespace nestvm::runtime