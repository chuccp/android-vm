#pragma once
// 每 Java 线程私有执行上下文（OS 线程模型）。
//
// 一个 guest Java 线程 = 一个宿主 OS 线程：pending_exception / frame_stack /
// 抛点回溯都归属于该线程自己的 ExecutionContext，不再随协程任务迁移。
// 会话级注册表仅用于 GC 枚举全部存活线程的帧栈与诊断（如 getStackTrace）。
#include <atomic>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace dexvm::runtime {

struct ObjHeader;
struct Frame;
struct VMethod;
struct VMState;

// 抛点回溯的延迟快照：异常抛出时只记录 (method, dex_pc) 轻量坐标，
// 只有真正读取诊断栈（ProbeThrow 通过去重后、fillInStackTrace/测试读取）时
// 才格式化 "Lcls;.name(params)ret@pc" 字符串。异常被 try/catch 吞掉的
// 热路径（JNI 回调、解析失败等）不再为每次 throw 分配最多 32 个字符串。
struct ThrowFrameSite {
  const VMethod* method = nullptr;
  uint32_t dex_pc = 0;
};

struct ExecutionContext {
  void* owner = nullptr;   // 所属 guest 线程句柄（VmThreadContext*）
  VMState* state = nullptr;
  ObjHeader* pending_exception = nullptr;
  std::vector<Frame*> frame_stack;
  std::vector<std::string> last_throw_backtrace;
  std::array<ThrowFrameSite, 32> last_throw_sites{};
  size_t last_throw_site_count = 0;
  bool throw_backtrace_materialized = true;
  // 诊断计数按线程归属（类加载耗时采样）。
  int find_class_depth = 0;
  // 解释器执行深度：>0 表示本线程正在跑 Java 字节码（GC STW 需要它到安全点）。
  std::atomic<int> interpreter_depth{0};
  // 阻塞等待（sleep/wait/join/park）期间为 true，GC 视为已到安全点。
  std::atomic<bool> blocked_at_safepoint{false};
  // GC STW：本线程已停在安全点。
  std::atomic<bool> at_gc_safepoint{false};
  // 本 OS 线程的宿主栈边界（栈溢出护栏热路径读取，避免每次方法调用走 TLS）。
  uintptr_t stack_low = 0;
  uintptr_t stack_high = 0;
  // 虚/接口派发直接映射缓存（每 OS 线程独立；替代热路径 thread_local 数组）。
  struct DispatchCacheEntry {
    uint64_t linker = 0;
    const void* receiver_class = nullptr;
    const void* resolved = nullptr;
    void* impl = nullptr;
  };
  static constexpr size_t kDispatchCacheSize = 128;
  DispatchCacheEntry dispatch_cache[kDispatchCacheSize];
};

// 当前 OS 线程绑定的执行上下文；非 guest 线程为 nullptr。
// inline + extern thread_local：解释器每条指令都会读 pending_exception，
// 不能退化成跨 TU 函数调用。
extern thread_local ExecutionContext* g_execution_context_tls;
inline ExecutionContext* CurrentExecutionContext() { return g_execution_context_tls; }
// 把 last_throw_sites 格式化为 last_throw_backtrace（仅在读取诊断栈时调用）。
void MaterializeThrowBacktrace(ExecutionContext& ctx);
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