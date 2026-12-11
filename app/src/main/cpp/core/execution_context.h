#pragma once
// 任务私有执行上下文（docs/multi-carrier-coroutine-implementation.md §7.1 / §7.2）
//
// 多 Carrier 下 pending_exception / frame_stack / 抛点回溯必须随 GuestTask
// 迁移，不能继续挂在共享 VMState 上。本头提供：
//   - ExecutionContext：任务私有槽；
//   - 当前上下文安装/卸下（Carrier 绑定/解绑任务时由调度器钩子驱动）；
//   - VM 级注册表：GC owner 必须能枚举全部存活任务的帧，不能只看自己线程。
#include <cstddef>
#include <string>
#include <vector>

namespace dexvm::runtime {

struct ObjHeader;
struct Frame;
struct VMState;

struct ExecutionContext {
  void* task = nullptr;   // GuestTask* 句柄
  VMState* state = nullptr;
  ObjHeader* pending_exception = nullptr;
  std::vector<Frame*> frame_stack;
  std::vector<std::string> last_throw_backtrace;
  // 诊断计数按任务归属：任务可在任意 Carrier 间迁移（§6.2），thread_local
  // 计数会让「递增/递减落在不同 OS 线程」而漂移。
  int find_class_depth = 0;
};

// 当前 OS 线程绑定的执行上下文；非任务上下文为 nullptr。
ExecutionContext* CurrentExecutionContext();
// 安装并返回旧值（nullptr = 卸下）。
ExecutionContext* InstallExecutionContext(ExecutionContext* ctx);
// VM 级注册表：按 task 取（或创建）上下文；task 为 nullptr 返回 nullptr。
ExecutionContext* AcquireExecutionContext(void* task);
// 枚举全部上下文（快照后锁外回调）。
void ForEachExecutionContext(void (*fn)(ExecutionContext*, void*), void* arg);
// 任务终止：注销其上下文（GuestTask fiber 已回收，帧不得再被 GC 枚举）。
void ReleaseExecutionContext(void* task);
size_t LiveExecutionContextCount();
// 会话收尾：清空注册表（RunGuestMain 结束 / GuestRuntimeReset）。
void ResetExecutionContexts();

}  // namespace dexvm::runtime
