#pragma once

#include <algorithm>
#include <cstdint>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <vector>

#include "model/app_window.h"
#include "core/interpreter.h"
#include "core/runtime_state.h"

namespace nestvm::runtime {
struct VObject;
struct VMState;
}

namespace nestvm::framework {

// Runtime state for one AppWindow's root. Traversal itself stays in the
// framework renderer; this object is the authority for window identity,
// bounds, focus, visibility, insets and surface state.
class ViewRootRuntime {
 public:
  ViewRootRuntime(runtime::VObject* root, session::AppWindow window)
      : root_(root), window_(window) {}

  runtime::VObject* root() const { return root_; }
  const session::AppWindow& window() const { return window_; }
  session::AppWindow& mutable_window() { return window_; }

  void UpdateBounds(int32_t left, int32_t top, int32_t right, int32_t bottom) {
    window_.bounds[0] = left;
    window_.bounds[1] = top;
    window_.bounds[2] = right;
    window_.bounds[3] = bottom;
    window_.generation++;
  }

  void SetFocus(bool focus) { window_.focus = focus; }
  void SetVisibility(bool visible) {
    window_.visibility = visible;
    window_.generation++;
  }
  void SetRootViewId(uint32_t root_view_id) {
    if (window_.root_view_id != root_view_id) {
      window_.root_view_id = root_view_id;
      window_.generation++;
    }
  }
  void SetToken(uint32_t token) { window_.token = token; }
  void SetSurfaceState(uint32_t state) {
    if (window_.surface_state != state) {
      window_.surface_state = state;
      window_.generation++;
    }
  }
  void SetInsets(int32_t left, int32_t top, int32_t right, int32_t bottom) {
    window_.insets[0] = left;
    window_.insets[1] = top;
    window_.insets[2] = right;
    window_.insets[3] = bottom;
    window_.generation++;
  }

 private:
  runtime::VObject* root_ = nullptr;
  session::AppWindow window_{};
};

// One WindowManagerRuntime exists per VMState/AppProcess. It owns logical
// activity, dialog and popup windows and assigns stable window IDs.
class WindowManagerRuntime {
 public:
  uint32_t RegisterWindow(runtime::VObject* root, session::AppWindowType type,
                          uint32_t token, uint32_t process_id) {
    if (root == nullptr) return 0;
    std::lock_guard<std::mutex> lock(mu_);
    auto found = windows_.find(root);
    if (found != windows_.end()) {
      session::AppWindow& window = found->second->mutable_window();
      window.window_type = type;
      window.token = token;
      window.process_id = process_id;
      window.visibility = true;
      window.generation++;
      return window.window_id;
    }
    session::AppWindow window;
    window.process_id = process_id;
    window.window_id = next_window_id_++;
    window.window_type = type;
    window.token = token;
    window.visibility = true;
    window.generation = 1;
    auto runtime = std::make_unique<ViewRootRuntime>(root, window);
    uint32_t id = window.window_id;
    windows_.emplace(root, std::move(runtime));
    by_id_[id] = root;
    return id;
  }

  bool FindByRoot(runtime::VObject* root, session::AppWindow* out) const {
    if (root == nullptr || out == nullptr) return false;
    std::lock_guard<std::mutex> lock(mu_);
    auto found = windows_.find(root);
    if (found == windows_.end()) return false;
    *out = found->second->window();
    return true;
  }

  bool FindById(uint32_t window_id, session::AppWindow* out) const {
    if (window_id == 0 || out == nullptr) return false;
    std::lock_guard<std::mutex> lock(mu_);
    auto id = by_id_.find(window_id);
    if (id == by_id_.end()) return false;
    auto found = windows_.find(id->second);
    if (found == windows_.end()) return false;
    *out = found->second->window();
    return true;
  }

  uint32_t WindowIdForRoot(runtime::VObject* root) const {
    session::AppWindow window;
    return FindByRoot(root, &window) ? window.window_id : 0;
  }

  // Activity 切换：旧 Activity 窗口整体退到后台（不可见、失焦），随后由
  // 新 Activity 的 window.attach 重新登记并取得焦点/可见性。
  void HideAllActivityWindows() {
    std::lock_guard<std::mutex> lock(mu_);
    for (auto& entry : windows_) {
      session::AppWindow& w = entry.second->mutable_window();
      if (w.window_type != session::AppWindowType::kActivity) continue;
      if (w.visibility || w.focus) {
        w.visibility = false;
        w.focus = false;
        w.generation++;
      }
    }
  }

  // AOSP InputDispatcher 语义：输入事件投递给当前获得焦点且可见的窗口根。
  runtime::VObject* FocusedRoot() const {
    std::lock_guard<std::mutex> lock(mu_);
    for (const auto& entry : windows_) {
      const session::AppWindow& window = entry.second->window();
      if (window.focus && window.visibility) return entry.second->root();
    }
    return nullptr;
  }

  void UpdateBounds(runtime::VObject* root, int32_t left, int32_t top,
                    int32_t right, int32_t bottom) {
    if (root == nullptr) return;
    std::lock_guard<std::mutex> lock(mu_);
    auto found = windows_.find(root);
    if (found != windows_.end()) {
      found->second->UpdateBounds(left, top, right, bottom);
    }
  }

  void UpdateRootViewId(runtime::VObject* root, uint32_t root_view_id) {
    if (root == nullptr) return;
    std::lock_guard<std::mutex> lock(mu_);
    auto found = windows_.find(root);
    if (found != windows_.end()) {
      found->second->SetRootViewId(root_view_id);
    }
  }

  void SetFocus(runtime::VObject* root, bool focus) {
    if (root == nullptr) return;
    std::lock_guard<std::mutex> lock(mu_);
    if (focus) {
      for (auto& entry : windows_) entry.second->SetFocus(false);
    }
    auto found = windows_.find(root);
    if (found != windows_.end()) found->second->SetFocus(focus);
  }

  bool HasVisibleDialogOrPopup() const {
    std::lock_guard<std::mutex> lock(mu_);
    for (const auto& entry : windows_) {
      const session::AppWindow& w = entry.second->window();
      if (w.visibility && w.window_type != session::AppWindowType::kActivity) {
        return true;
      }
    }
    return false;
  }

  void SetVisibility(runtime::VObject* root, bool visible) {
    if (root == nullptr) return;
    std::lock_guard<std::mutex> lock(mu_);
    auto found = windows_.find(root);
    if (found != windows_.end()) found->second->SetVisibility(visible);
  }

  void SetSurfaceState(runtime::VObject* root, uint32_t state) {
    if (root == nullptr) return;
    std::lock_guard<std::mutex> lock(mu_);
    auto found = windows_.find(root);
    if (found != windows_.end()) found->second->SetSurfaceState(state);
  }

  void SetToken(runtime::VObject* root, uint32_t token) {
    if (root == nullptr) return;
    std::lock_guard<std::mutex> lock(mu_);
    auto found = windows_.find(root);
    if (found != windows_.end()) found->second->SetToken(token);
  }

  void RemoveWindow(runtime::VObject* root) {
    if (root == nullptr) return;
    uint32_t removed_id = 0;
    bool removed_was_focus = false;
    {
      std::lock_guard<std::mutex> lock(mu_);
      auto found = windows_.find(root);
      if (found == windows_.end()) return;
      removed_id = found->second->window().window_id;
      removed_was_focus = found->second->window().focus;
      windows_.erase(found);
      by_id_.erase(removed_id);
      if (removed_was_focus) {
        // AOSP WindowManager 全局 z-order：窗口按添加顺序递增，关闭焦点窗口后
        // 焦点回到当前仍可见的最上层窗口（最新添加的 dialog/popup 优先；仅剩
        // Activity 时回退 Activity），而不是固定回退到最早创建的 Activity。
        ViewRootRuntime* fallback = nullptr;
        for (auto& entry : windows_) {
          const session::AppWindow& w = entry.second->window();
          if (!w.visibility) continue;
          const bool candidate_top = w.window_type != session::AppWindowType::kActivity;
          const bool fallback_top =
              fallback != nullptr &&
              fallback->window().window_type != session::AppWindowType::kActivity;
          if (fallback == nullptr || (candidate_top && !fallback_top) ||
              (candidate_top == fallback_top &&
               w.window_id > fallback->window().window_id)) {
            fallback = entry.second.get();
          }
        }
        if (fallback != nullptr) fallback->SetFocus(true);
      }
    }
  }

  std::vector<session::AppWindow> Snapshot() const {
    std::vector<session::AppWindow> result;
    std::lock_guard<std::mutex> lock(mu_);
    result.reserve(windows_.size());
    for (const auto& entry : windows_) {
      result.push_back(entry.second->window());
    }
    std::sort(result.begin(), result.end(),
              [](const session::AppWindow& a, const session::AppWindow& b) {
                return a.window_id < b.window_id;
              });
    return result;
  }

  size_t size() const {
    std::lock_guard<std::mutex> lock(mu_);
    return windows_.size();
  }

  void Reset() {
    std::lock_guard<std::mutex> lock(mu_);
    windows_.clear();
    by_id_.clear();
    next_window_id_ = 1;
  }

 private:
  mutable std::mutex mu_;
  std::unordered_map<runtime::VObject*, std::unique_ptr<ViewRootRuntime>> windows_;
  std::unordered_map<uint32_t, runtime::VObject*> by_id_;
  uint32_t next_window_id_ = 1;
};

inline std::mutex& WindowManagerInitMutex() {
  static std::mutex mutex;
  return mutex;
}

inline WindowManagerRuntime& WindowManagerFor(runtime::VMState& state) {
  std::lock_guard<std::mutex> lock(WindowManagerInitMutex());
  if (state.guest.services.window_manager == nullptr) {
    state.guest.services.window_manager = new WindowManagerRuntime();
  }
  return *state.guest.services.window_manager;
}

inline void ResetWindowManagerForState(runtime::VMState* state) {
  if (state == nullptr) return;
  std::lock_guard<std::mutex> lock(WindowManagerInitMutex());
  delete state->guest.services.window_manager;
  state->guest.services.window_manager = nullptr;
}

}  // namespace nestvm::framework
