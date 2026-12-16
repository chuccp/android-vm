#pragma once
// 每 Java 线程私有执行上下文（OS 线程模型）。
//
// 一个 guest Java 线程 = 一个宿主 OS 线程：pending_exception / frame_stack /
// 抛点回溯都归属于该线程自己的 ExecutionContext，不再随协程任务迁移。
// 会话级注册表仅用于 GC 枚举全部存活线程的帧栈与诊断（如 getStackTrace）。
#include <atomic>
#include <cstddef>
#include <string>
#include <vector>

namespace dexvm::runtime {

struct ObjHeader;
struct Frame;
struct VMState;

struct ExecutionContext {
  void* owner = nullptr;   // 所属 guest 线程句柄（VmThreadContext*）
  VMState* state = nullptr;
  ObjHeader* pending_exception = nullptr;
  std::vector<Frame*> frame_stack;
  std::vector<std::string> last_throw_backtrace;
  // 诊断计数按线程归属（类加载耗时采样）。
  int find_class_depth = 0;
  // 解释器执行深度：>0 表示本线程正在跑 Java 字节码（GC STW 需要它到安全点）。
  std::atomic<int> interpreter_depth{0};
  // 阻塞等待（sleep/wait/join/park）期间为 true，GC 视为已到安全点。
  std::atomic<bool> blocked_at_safepoint{false};
  // GC STW：本线程已停在安全点。
  std::atomic<bool> at_gc_safepoint{false};
};

// 当前 OS 线程绑定的执行上下文；非 guest 线程为 nullptr。
ExecutionContext* CurrentExecutionContext();
// 安装并返回旧值（nullptr = 卸下）。
ExecutionContext* InstallExecutionContext(ExecutionContext* ctx);
// 注册/注销到 VM 级表（GC 枚举）。
void RegisterExecutionContext(ExecutionContext* ctx);
void UnregisterExecutionContext(ExecutionContext* ctx);
// 枚举全部已注册上下文（快照后锁外回调）。
void ForEachExecutionContext(void (*fn)(ExecutionContext*, void*), void* arg);
// 兼容旧接口：按 owner 创建并注册上下文（新线程运行时内部使用）。
ExecutionContext* AcquireExecutionContext(void* owner);
void ReleaseExecutionContext(void* owner);
size_t LiveExecutionContextCount();
// 会话收尾：清空注册表（RunGuestMain 结束 / GuestRuntimeReset）。
// 注意：只清表，不释放仍在运行的线程所持有的上下文对象。
void ResetExecutionContexts();

}  // namespace dexvm::runtime