// 解释器（语义对照 third_party/art/runtime/interpreter/interpreter_common.cc）
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <atomic>
#include <string>
#include <vector>

#include "core/class_linker.h"
#include "core/execution_context.h"
#include "core/runtime_state.h"
#include "core/vm_types.h"

namespace nestvm::apk { struct ManifestInfo; }

namespace nestvm::runtime {
// GC STW 请求标志（builtins_thread.cc 定义；解释器回边内联快路径读取）。
extern std::atomic<bool> g_stw_requested;

// 帧寄存器存储：绝大多数方法 ≤31 个 vreg（64 个 32-bit payload 槽），
// 内联承接、不再每次调用 malloc/free（ART 用连续托管栈，这里做等价最小面）。
// 超过内联容量的方法才走堆（大方法体少，启动期占比低）。
class FrameRegs {
 public:
  FrameRegs() = default;
  FrameRegs(const FrameRegs&) = delete;
  FrameRegs& operator=(const FrameRegs&) = delete;
  ~FrameRegs() {
    if (data_ != InlineData()) ::operator delete(data_);
  }

  void assign(size_t n, uint32_t v) {
    Ensure(n);
    for (size_t i = 0; i < n; i++) data_[i] = v;
    size_ = n;
  }
  // Verifier 保证局部 vreg 先写后读；方法入口只需准备容量与返回值槽。
  void ResetUninitialized(size_t n) {
    Ensure(n);
    size_ = n;
  }

  void resize(size_t n, uint32_t v) {
    Ensure(n);
    for (size_t i = size_; i < n; i++) data_[i] = v;
    size_ = n;
  }

  __attribute__((always_inline)) size_t size() const { return size_; }
  uint32_t& operator[](size_t i) { return data_[i]; }
  const uint32_t& operator[](size_t i) const { return data_[i]; }
  __attribute__((always_inline)) uint32_t* data() { return data_; }
  __attribute__((always_inline)) const uint32_t* data() const { return data_; }
  __attribute__((always_inline)) uint64_t& payload(size_t i) {
    return reinterpret_cast<uint64_t*>(data_)[i];
  }
  __attribute__((always_inline)) const uint64_t& payload(size_t i) const {
    return reinterpret_cast<const uint64_t*>(data_)[i];
  }

 private:
  static constexpr size_t kInlineSlots = 64;

  uint32_t* InlineData() { return reinterpret_cast<uint32_t*>(inline_storage_); }

  void Ensure(size_t n) {
    if (n <= cap_) return;
    uint32_t* p = static_cast<uint32_t*>(::operator new(n * sizeof(uint32_t)));
    if (size_ != 0) std::memcpy(p, data_, size_ * sizeof(uint32_t));
    if (data_ != InlineData()) ::operator delete(data_);
    data_ = p;
    cap_ = n;
  }

  alignas(8) unsigned char inline_storage_[kInlineSlots * sizeof(uint32_t)];
  uint32_t* data_ = InlineData();
  size_t size_ = 0;
  size_t cap_ = kInlineSlots;
};

// 解释器帧：vreg 用 32-bit 槽（wide 占两槽）
struct Frame {
  VMethod* method = nullptr;
  const uint16_t* insns = nullptr;
  uint32_t dex_pc = 0;  // code-unit 偏移
  FrameRegs regs;
  Frame* caller = nullptr;
  // 所属 GuestTask（frame_stack 多任务共享；回溯按 owner 过滤，防止把
  // 其他协程的帧串进异常栈；不跟 caller 链——caller 可能跨 task/已回收）。
  void* owner = nullptr;
  // 本帧正在执行 JIT 机器码（JavaJitRun 进入置位、返回清零）。代码缓存回收在
  // 维护型 STW 下遍历各上下文帧栈，据此只保护在途方法对应的代码块，其余退役
  // 块照常 munmap。仅执行线程写，STW 屏障内读（与 GC 读本结构其它字段同约定）。
  bool in_jit = false;
};

struct VMState;

// ---- 任务私有槽代理（§7.1 / §7.2）----
// 调用点语法保持不变（= / -> / 隐式转换 / 容器方法），但读写落到「当前执行
// 上下文」；无上下文（宿主单流、调度器主循环）时落到槽自带的后备存储。
// 这样 175+ 处 state.pending_exception / state.frame_stack 调用点零改动，
// 而多 Carrier 下每个 GuestTask 拥有自己的异常与帧。
class ExceptionSlot {
 public:
  ExceptionSlot& operator=(ObjHeader* value) {
    Ref() = value;
    return *this;
  }
  operator ObjHeader*() const { return Ref(); }
  ObjHeader* operator->() const { return Ref(); }
  ObjHeader* get() const { return Ref(); }
  ObjHeader*& ref() const { return Ref(); }
  explicit operator bool() const { return Ref() != nullptr; }
  // 宿主线程（无 GuestTask 上下文）后备槽——GC 全量根扫描须显式覆盖。
  ObjHeader*& Fallback() const { return fallback_; }

 private:
  ObjHeader*& Ref() const {
    ExecutionContext* ctx = CurrentExecutionContext();
    return ctx != nullptr ? ctx->pending_exception : fallback_;
  }
  mutable ObjHeader* fallback_ = nullptr;
};

class FrameStackSlot {
 public:
  std::vector<Frame*>& get() const {
    ExecutionContext* ctx = CurrentExecutionContext();
    return ctx != nullptr ? ctx->frame_stack : fallback_;
  }
  operator std::vector<Frame*>&() const { return get(); }
  void push_back(Frame* f) { get().push_back(f); }
  void pop_back() { get().pop_back(); }
  void clear() { get().clear(); }
  bool empty() const { return get().empty(); }
  size_t size() const { return get().size(); }
  Frame* back() const { return get().back(); }
  Frame* front() const { return get().front(); }
  Frame*& operator[](size_t i) { return get()[i]; }
  std::vector<Frame*>::iterator begin() { return get().begin(); }
  std::vector<Frame*>::iterator end() { return get().end(); }
  std::vector<Frame*>::const_iterator begin() const { return get().begin(); }
  std::vector<Frame*>::const_iterator end() const { return get().end(); }
  std::vector<Frame*>::reverse_iterator rbegin() { return get().rbegin(); }
  std::vector<Frame*>::reverse_iterator rend() { return get().rend(); }
  std::vector<Frame*>::const_reverse_iterator rbegin() const { return get().rbegin(); }
  std::vector<Frame*>::const_reverse_iterator rend() const { return get().rend(); }
  // 宿主线程（无 GuestTask 上下文）后备槽——GC 全量根扫描须显式覆盖。
  std::vector<Frame*>& Fallback() const { return fallback_; }

 private:
  mutable std::vector<Frame*> fallback_;
};

class BacktraceSlot {
 public:
  std::vector<std::string>& get() const {
    ExecutionContext* ctx = CurrentExecutionContext();
    if (ctx != nullptr) {
      if (!ctx->throw_backtrace_materialized) {
        MaterializeThrowBacktrace(*ctx);
      }
      return ctx->last_throw_backtrace;
    }
    return fallback_;
  }
  operator std::vector<std::string>&() const { return get(); }
  void clear() {
    ExecutionContext* ctx = CurrentExecutionContext();
    if (ctx != nullptr) {
      ctx->last_throw_site_count = 0;
      ctx->last_throw_backtrace.clear();
      ctx->throw_backtrace_materialized = true;
      return;
    }
    fallback_.clear();
  }
  void push_back(std::string s) { get().push_back(std::move(s)); }
  bool empty() const { return get().empty(); }
  size_t size() const { return get().size(); }
  const std::string& operator[](size_t i) const { return get()[i]; }
  const std::string& front() const { return get().front(); }
  const std::string& back() const { return get().back(); }
  std::vector<std::string>::const_reverse_iterator rbegin() const { return get().rbegin(); }
  std::vector<std::string>::const_reverse_iterator rend() const { return get().rend(); }
  std::vector<std::string>::const_iterator begin() const { return get().begin(); }
  std::vector<std::string>::const_iterator end() const { return get().end(); }
  // 宿主线程（无 GuestTask 上下文）后备槽。
  std::vector<std::string>& Fallback() const { return fallback_; }

 private:
  mutable std::vector<std::string> fallback_;
};

// core 解释器到 JNI native ABI 的会话内派发入口。由 JNIEnv 初始化时绑定，
// 不依赖宿主 ART、符号拦截或进程级 Hook。
using NativeMethodDispatch = bool (*)(VMState*, VMethod*, const Value*, size_t, Value*);

// VM 全局状态（M1 单执行流；协程接入后按 GuestTask 分离）
struct VMState {
  mem::Heap* heap = nullptr;
  InternTable* intern = nullptr;
  ClassLinker* linker = nullptr;
  NativeMethodDispatch native_method_dispatch = nullptr;
  // 任务私有槽（§7.1/§7.2）：解析到当前 GuestTask 的 ExecutionContext。
  ExceptionSlot pending_exception;
  std::atomic<bool> execution_cancel_requested{false};
  // 多 AppProcess 常驻（VM 内部多会话）：
  //   - session_suspended：非前台会话被冻结，guest 线程在安全点/方法入口/事件
  //     循环等待处 park，直到前台切回（Android cached process freeze 语义）。
  //   - session_stop_requested：本会话的协作停止请求（替代旧全局单会话标志）。
  //   - session_generation：本会话单调代次（识别陈旧 TLS/懒挂接上下文）。
  //   - session_thread_state：RunGuestMainImpl 建立的本会话线程运行时指针。
  std::atomic<bool> session_suspended{false};
  std::atomic<bool> session_stop_requested{false};
  uint64_t session_generation = 0;
  void* session_thread_state = nullptr;
  // 本会话 JIT 使用的 GuestAddressSpace 标识（nativevm 在首次编译/进入 JIT
  // 时回填；仅作为不透明指针，供会话挂起时回收该地址空间的共享 JIT 块）。
  void* native_address_space = nullptr;
  // GC 重入护栏（docs/multi-carrier-coroutine-implementation.md §7.3，VM 级）：
  // 多 Carrier 下「已有 GC owner」必须让后来者立刻返回；Safepoint/epoch 与
  // owner 选举落地后由选举接管。
  std::atomic<bool> gc_in_progress{false};
  FrameStackSlot frame_stack;
  // 最近一次 Throw/ThrowNew 的 guest 栈快照（innermost 先；fillInStackTrace
  // 语义的诊断面）。ClearException 不清（供失败诊断读取）；Throw 时整体覆盖。
  BacktraceSlot last_throw_backtrace;
  GuestVmState guest;
  // Current session APK manifest (implicit intent filter resolution).
  const apk::ManifestInfo* manifest = nullptr;

  void ThrowNew(std::string_view descriptor, std::string_view msg);
  void Throw(ObjHeader* exception);
  bool HasPendingException() const { return pending_exception != nullptr; }
  void ClearException() { pending_exception = nullptr; }
};

// 执行一个方法（已选好实现）；args 按 jvalue 语义（wide 一个 Value 装 64 位）
// 成功返回 true 且 *result 填返回值；失败（抛异常）返回 false，
// 异常挂在 state.pending_exception。
// 启动期慢方法采样（设备诊断）：记录当前执行的 guest 方法。
void SetGuestMethodProfile(bool on);
bool GuestMethodProfileEnabled();
VMethod* CurrentGuestMethod();
// 采样线程专用：锁内读取当前 guest 方法并拷出 "declaring.name"（VMethod
// 生命周期与会话 linker 绑定；直接返回裸指针跨线程解引用不安全）。
bool FormatCurrentGuestMethod(std::string* out);
void DumpActiveGuestThreadsDiag();
void DumpNativeSpinSampleDiag();
void DumpMainGuestThreadDiag();

bool InvokeMethod(VMState& state, VMethod* method, const Value* args, size_t arg_count,
                  Value* result);

// Session-owned execution cancellation. A stop request is visible to every
// active GuestTask and aborts guest code without fabricating a Java exception.
void RequestGuestExecutionCancel();
void RequestGuestExecutionCancelForState(void* state);
void SetCurrentVMStateForExecution(VMState* state);
void ResetGuestExecutionCancel();
bool GuestExecutionCancelled();
// 取消 epoch 标记：core/nativevm 可能运行在不同静态库，借弱符号通知
// nativevm 递增全局取消代次；nativevm 每个 A64Cpu 缓存已检查代次，
// 未发生新的取消请求时热路径无需回调 CurrentVMState（零 TLS/零原子读）。
extern "C" __attribute__((weak)) void NestVmBumpNativeCancelEpoch();
inline void MarkGuestExecutionCancelPending() {
  if (NestVmBumpNativeCancelEpoch != nullptr) {
    NestVmBumpNativeCancelEpoch();
  }
}

// JNI NewObject(String, ...) 承接面：ART 中 String.<init> 是真实构造器，JNI
// 与解释器同语义；本 VM 的 String 为 VString 布局、<init> 是骨架，JNI 直调
// InvokeMethod 不会填充内容。此入口按 StringFactory 同一套规则从构造器实参
// （不含 this）生成字符内容并分配 VString；失败挂异常返回 false。
bool BuildJniStringCtor(VMState& state, VMethod* ctor, const Value* args, size_t argc,
                        VString** out);

// 类定义完整性防御（M4.3）：InitializeClass 前校验——定义未完成的残留类
// （DefineClassImpl 中 super/interface 解析失败：停在 kLoaded、LinkClass 未跑、
// static_storage 未建）进入 <clinit> 静态值解码会写空槽崩（SIGSEGV 根因）。
// 残留类按 Java 语义抛 NoClassDefFoundError；健康类返回 true。
bool CheckClassDefinition(VMState& state, VClass* klass);

// 帧内执行（供 InvokeMethod 与异常 unwind 使用）
bool ExecuteFrame(VMState& state, Frame& frame);

// 调试面：guest 方法入口 trace（类 descriptor 子串匹配，逗号分隔；空串=关闭）。
// 仅设备诊断用；开启后每条命中方法一行 logcat（tag=NestVmTrace），默认关闭。
void SetGuestMethodTrace(std::string patterns);

}  // namespace nestvm::runtime
