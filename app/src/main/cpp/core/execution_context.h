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

#include "core/thread_tls.h"

namespace nestvm::runtime {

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
  // 所属 guest 会话代次：VMState 地址可能跨会话复用（同一宿主线程栈帧），
  // 指针相等不足以判定同一会话，必须用单调代次识别陈旧 TLS/上下文。
  uint64_t session_generation = 0;
  ObjHeader* pending_exception = nullptr;
  std::vector<Frame*> frame_stack;
  std::vector<std::string> last_throw_backtrace;
  std::array<ThrowFrameSite, 32> last_throw_sites{};
  size_t last_throw_site_count = 0;
  bool throw_backtrace_materialized = true;
  // 诊断：标记本执行上下文是否属于会话主线程（仅用于诊断采样过滤）。
  bool is_main_guest_context = false;
  // 诊断计数按线程归属（类加载耗时采样）。
  int find_class_depth = 0;
  // guest Java 调用进入深度（顶层 0->1 才置 in_guest 标志）。放上下文里，
  // 避免每次 InvokeMethodWithContext 都走动态 TLS resolver。
  int guest_call_depth = 0;
  int cancellation_delivered = 0;
  // native 阻塞段栈（原 thread_local）：随执行上下文保存，热路径零 TLS。
  struct NativeBlockEntry {
    ExecutionContext* ec;
    bool prev;
  };
  static constexpr int kMaxNativeBlockDepth = 64;
  NativeBlockEntry native_block_stack[kMaxNativeBlockDepth] = {};
  int native_block_depth = 0;
  int native_block_overflow = 0;
  // 解释器执行深度：>0 表示本线程正在跑 Java 字节码（GC STW 需要它到安全点）。
  std::atomic<int> interpreter_depth{0};
  // 本线程当前嵌套的解释器帧数（仅执行线程读写）。只有 0->1 / 1->0 才更新
  // interpreter_depth 原子变量，避免每次 Java 方法调用都做两次原子 RMW。
  int interpreter_nesting = 0;
  // 阻塞等待（sleep/wait/join/park）期间为 true，GC 视为已到安全点。
  std::atomic<bool> blocked_at_safepoint{false};
  // GC STW：本线程已停在安全点。
  std::atomic<bool> at_gc_safepoint{false};
  // GC 保守根：停在安全点/阻塞点前保存的 ABI 保留寄存器（aarch64 x19..x30）。
  // 栈扫描看不到这些寄存器里的 C++ 局部引用，漏扫会把在构造中的 VClass /
  // 宿主 C++ 持有对象当垃圾回收（实证：GC 期间 activity.create 出现类链损坏）。
  static constexpr size_t kGcSavedRegWords = 16;
  uint64_t gc_saved_regs[kGcSavedRegWords] = {};
  std::atomic<uint32_t> gc_saved_reg_count{0};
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
  // 2 路组相联：64 组 × 2 = 128 项（4KB/线程）。每个 guest 线程都常驻一份，
  // 单线程虚/接口派发工作集远小于 128 项；从 256 项压到 128 项在 300+ 线程
  // 下再省 ~1.5MB，未命中回落到类级 dispatch_cache，语义不变。
  static constexpr size_t kDispatchCacheSets = 64;
  static constexpr size_t kDispatchCacheWays = 2;
  static constexpr size_t kDispatchCacheSize = kDispatchCacheSets * kDispatchCacheWays;
  DispatchCacheEntry dispatch_cache[kDispatchCacheSize];
  // 诊断采样：当前线程正在解释执行的 Java 方法栈（只读快照，诊断 watchdog
  // 无锁读取用于定位主线程长时间卡在哪个 guest 方法）。写入仅在
  // ExecuteFrameWithSlots 进出时各一次，正常执行路径成本可忽略。
  static constexpr size_t kSampleStackMax = 192;
  std::atomic<const VMethod*> sample_methods[kSampleStackMax]{};
  std::atomic<uint32_t> sample_depth{0};
  // 宿主 OS tid（诊断采样输出关联 top/debuggerd 线程）
  std::atomic<int> host_tid{0};
};

// 诊断栈采样开关：默认关闭，避免每次 guest 方法调用的 sample_depth 原子写
// 进入正常执行热路径；仅在诊断（debug.nestvm.stacksample=1）时由采样线程置位。
extern std::atomic<bool> g_guest_stack_sampler_on;

// 当前 OS 线程绑定的执行上下文；非 guest 线程为 nullptr。
// 存放在 GuestHotTls 唯一 TLS 结构里：热路径一次解析即可同时取得
// ExecutionContext / VMState / 挂接句柄，避免每次访问都过 TLS resolver。
inline ExecutionContext* CurrentExecutionContext() { return g_guest_hot_tls.exec_ctx; }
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
// 保存/清除当前线程在 GC 安全点等待时的 ABI 保留寄存器（供 GC 保守根扫描）。
void CaptureCalleeSavedRegisters(uint64_t* out);
inline void SaveGcRegisters(ExecutionContext* ctx) {
  if (ctx == nullptr) return;
  CaptureCalleeSavedRegisters(ctx->gc_saved_regs);
  ctx->gc_saved_reg_count.store(12, std::memory_order_release);
}
inline void ClearGcRegisters(ExecutionContext* ctx) {
  if (ctx != nullptr) ctx->gc_saved_reg_count.store(0, std::memory_order_release);
}
// 会话收尾：清空注册表（RunGuestMain 结束 / GuestRuntimeReset）。
// state == nullptr 时清空全部（旧单会话/测试口径）；否则只回收该 VMState
// 所属上下文，不触碰同进程内其他常驻 AppProcess 会话。
// 注意：只清表，不释放仍在运行的线程所持有的上下文对象。
void ResetExecutionContexts(VMState* state = nullptr);

}  // namespace nestvm::runtime