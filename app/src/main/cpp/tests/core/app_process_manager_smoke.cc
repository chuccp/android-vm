#include <cassert>
#include <thread>

#include "runtime_session/app_process_manager.h"
#include "model/app_window.h"
#include "runtime_session/window_runtime.h"
#include "runtime_session/session_state.h"

#include "core/thread_tls.h"
#include "memory/heap.h"

// 该 smoke 测试只编译 app_process_manager/session_state/window_runtime 三个源文件；
// 这里提供进程统计与 TLS 所需的最小符号，避免把解释器/堆实现牵入独立测试。
namespace nestvm::runtime {
thread_local GuestHotTls g_guest_hot_tls = {};
}
namespace nestvm::mem {
size_t Heap::bytes_allocated() const { return 0; }
}

int main() {
  using namespace nestvm::session;
  auto& manager = AppProcessManager::Instance();
  const int32_t a = manager.Create("/data/runtime.dex", "/data/app-a.apk");
  const int32_t b = manager.Create("/data/runtime.dex", "/data/app-b.apk");
  assert(a > 0 && b > 0 && a != b);

  auto process_a = manager.Find(a);
  auto process_b = manager.Find(b);
  assert(process_a != nullptr && process_b != nullptr);
  assert(&process_a->session != &process_b->session);
  assert(process_a->native_pid > 0);
  assert(process_b->native_pid > 0);
  assert(process_a->native_pid != process_b->native_pid);
  assert(process_a->native_uid > 0);
  assert(process_b->native_uid > 0);
  assert(process_a->native_uid != process_b->native_uid);
  const int32_t child_a = manager.AllocateChildPid();
  const int32_t child_b = manager.AllocateChildPid();
  assert(child_a != child_b);
  assert(child_a != process_a->native_pid);
  assert(child_a != process_b->native_pid);
  assert(child_b != process_a->native_pid);
  assert(child_b != process_b->native_pid);

  process_a->session.frames.push_back({1, 2, 3});
  process_b->session.frames.push_back({4, 5});
  assert(process_a->session.frames.size() == 1);
  assert(process_b->session.frames.size() == 1);
  assert(process_a->session.frames.front() != process_b->session.frames.front());

  bool contexts_isolated = true;
  std::thread first([&] {
    BindCurrentAppProcess(process_a);
    SetAppWindowSize(600, 900);
    contexts_isolated &= &CurrentSessionState() == &process_a->session;
    contexts_isolated &= CurrentAppWindowSize().width == 600;
    BindCurrentAppProcess(nullptr);
  });
  std::thread second([&] {
    BindCurrentAppProcess(process_b);
    SetAppWindowSize(800, 600);
    contexts_isolated &= &CurrentSessionState() == &process_b->session;
    contexts_isolated &= CurrentAppWindowSize().height == 600;
    BindCurrentAppProcess(nullptr);
  });
  first.join();
  second.join();
  assert(contexts_isolated);

  assert(manager.SetActive(a));
  assert(manager.Active() == process_a);
  manager.SetWindowSize(b, 1024, 768);
  assert(manager.Find(b)->window_width.load() == 1024);
  manager.Release(b);
  assert(manager.Find(b) == nullptr);
  manager.Release(a);
  assert(manager.Active() == nullptr);
  const int32_t reopened =
      manager.Create("/data/runtime.dex", "/data/app-a.apk");
  auto reopened_process = manager.Find(reopened);
  assert(reopened_process != nullptr);
  assert(reopened_process->native_uid == process_a->native_uid);
  assert(reopened_process->native_pid != process_a->native_pid);
  manager.Release(reopened);
  return 0;
}
