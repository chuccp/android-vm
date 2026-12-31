#pragma once

#include <atomic>
#include <array>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "nativevm/a64_cpu.h"
#include "nativevm/fork_mutex_reset.h"
#include "nativevm/a64_thread_context.h"
#include "nativevm/vm_address_space.h"
#include "nativevm/vm_futex.h"

namespace nestvm::nativevm {

class GuestThreadManager;
struct GuestMutexState;
struct GuestCondState;
struct GuestRwLockState;
struct GuestBarrierState;
struct GuestOnceState;
struct GuestSpinState;
struct GuestCleanupHandler;
struct GuestTlsModule;

struct GuestMutexAttributes {
  int type = 0;
  int protocol = 0;
  int pshared = 0;
};

struct GuestCondAttributes {
  int clock_id = 0;
  int pshared = 0;
};

struct GuestRwLockAttributes {
  int pshared = 0;
  int kind = 0;
};

struct GuestBarrierAttributes {
  int pshared = 0;
};

using GuestExecutionCancellationCheck = bool (*)();
void SetGuestExecutionCancellationCheck(
    GuestExecutionCancellationCheck check);
bool GuestExecutionCancellationRequested();
void NotifyGuestExecutionCancellation();
// 全局取消代次：全局会话取消或任一 GuestThread 本地取消位变化时递增。
// A64Cpu 缓存已检查代次，避免每个指令/基本块都回调 CurrentVMState/TLS。
void BumpNativeCancellationEpoch();

inline constexpr size_t kGuestCpuSetSize = 128;

struct GuestThreadAttributes {
  int detach_state = 0;
  uint64_t stack_base = 0;
  uint64_t stack_size = 1024 * 1024;
  uint64_t guard_size = 4096;
  int sched_policy = 0;
  int sched_priority = 0;
  int inherit_sched = 1;
  int scope = 0;
  std::array<uint8_t, kGuestCpuSetSize> affinity{};
};

enum class GuestThreadState {
  kRunnable,
  kRunning,
  kBlocked,
  kInNative,
  kTerminated,
};

struct GuestTlsState {
  uint64_t block = 0;
  uint64_t pthread_identity = 0;
  uint64_t errno_address = 0;
  std::map<uint32_t, uint64_t> pthread_specific;
};

struct GuestThreadResult {
  bool ok = false;
  uint64_t value = 0;
  uint64_t steps = 0;
  uint64_t first_pc = 0;
  uint64_t last_pc = 0;
  std::string error;
  A64CallTermination termination = A64CallTermination::kReturned;
};

class GuestThread {
 public:
  static bool CancellationCheckThunk(void* ctx);

 public:
  GuestThread(const GuestThread&) = delete;
  GuestThread& operator=(const GuestThread&) = delete;
  ~GuestThread();

  uint32_t tid() const { return tid_; }
  bool is_main() const { return main_; }
  GuestThreadState state() const {
    return state_.load(std::memory_order_acquire);
  }
  void SetState(GuestThreadState state) {
    state_.store(state, std::memory_order_release);
  }
  A64ThreadContext& context() { return context_; }
  A64Cpu& cpu() { return *cpu_; }
  GuestTlsState& tls() { return tls_; }
  uint64_t pthread_identity() const { return tls_.pthread_identity; }
  uint64_t stack_base() const { return stack_base_; }
  uint64_t stack_size() const { return stack_size_; }
  uint32_t carrier_id() const { return carrier_id_; }
  int host_tid() const { return host_tid_.load(std::memory_order_acquire); }
  void set_host_tid(int tid) { host_tid_.store(tid, std::memory_order_release); }
  uint64_t java_thread_peer() const {
    return java_thread_peer_.load(std::memory_order_acquire);
  }
  uint64_t jni_env() const {
    return jni_env_.load(std::memory_order_acquire);
  }
  bool jni_attached() const {
    return jni_attached_.load(std::memory_order_acquire);
  }
  std::string name() const;
  void SetName(std::string name);
  void SetJavaThreadPeer(uint64_t peer) {
    java_thread_peer_.store(peer, std::memory_order_release);
  }
  void SetJniEnv(uint64_t env) {
    jni_env_.store(env, std::memory_order_release);
  }
  void SetJniAttached(bool attached) {
    jni_attached_.store(attached, std::memory_order_release);
  }
  bool cancellation_enabled() const {
    return cancellation_enabled_.load(std::memory_order_acquire);
  }
  bool cancellation_requested() const {
    return cancellation_requested_.load(std::memory_order_acquire);
  }
  bool asynchronous_cancellation() const {
    return asynchronous_cancellation_.load(std::memory_order_acquire);
  }
  bool should_cancel_at_point() const;
  // Wake a guest thread blocked in select/poll when Shutdown() requests
  // cancellation. The descriptor is internal and must not be exposed to guest
  // fd sets.
  int cancellation_wake_fd() const { return cancellation_wake_read_fd_; }
  void NotifyCancellation();
  void ResetMutexesAfterForkChild() {
    ResetMutexAfterForkChild(metadata_mutex_);
    ResetMutexAfterForkChild(cleanup_mutex_);
    ResetMutexAfterForkChild(completion_mutex_);
  }

 private:
  friend class GuestThreadManager;

  GuestThread(uint32_t tid, bool main, uint64_t stack_base, uint64_t stack_size,
              uint64_t tls_block, uint64_t errno_address,
              uint64_t pthread_identity,
              GuestAddressSpace& address_space, A64Cpu::ExternalCall external_call,
              A64Cpu::SyscallHandler syscall_handler,
              const GuestThreadAttributes& attributes);

  uint32_t tid_ = 0;
  bool main_ = false;
  std::atomic<GuestThreadState> state_{GuestThreadState::kRunnable};
  A64ThreadContext context_;
  GuestTlsState tls_;
  uint64_t stack_base_ = 0;
  uint64_t stack_size_ = 0;
  // 宿主为 guest pthread 分配的 TLS / JNIEnv 小映射；线程退出后随 stack
  // 一并 Unmap，否则每次线程创建都会永久留下 1MB+ guest 映射（长跑泄漏）。
  // 可 join 线程必须等 pthread_join/pthread_detach 回收时才释放：pthread_t
  // 指向 TLS 内的 identity，提前释放会让 libc++ thread::join 拿到 ESRCH。
  uint64_t tls_base_ = 0;
  uint64_t jni_env_base_ = 0;
  bool owns_stack_ = true;
  std::atomic<bool> address_resources_released_{false};
  uint32_t carrier_id_ = 0;
  std::atomic<int> host_tid_{-1};
  GuestThreadAttributes attributes_;
  mutable std::mutex metadata_mutex_;
  std::string name_;
  std::unique_ptr<A64Cpu> cpu_;
  std::vector<GuestCleanupHandler> cleanup_handlers_;
  std::mutex cleanup_mutex_;
  std::atomic<bool> cancellation_requested_{false};
  std::atomic<bool> cancellation_enabled_{true};
  std::atomic<bool> asynchronous_cancellation_{false};
  int cancellation_wake_read_fd_ = -1;
  int cancellation_wake_write_fd_ = -1;
  std::atomic<uint64_t> java_thread_peer_{0};
  std::atomic<uint64_t> jni_env_{0};
  std::atomic<bool> jni_attached_{false};

  std::thread carrier_;
  bool started_ = false;
  bool detached_ = false;
  bool completed_ = false;
  std::mutex completion_mutex_;
  std::condition_variable completion_cv_;
  GuestThreadResult result_;
};

// 当前 OS 线程绑定的 GuestThread（无线程挂接时为 nullptr）。
GuestThread* CurrentGuestThread();

class GuestThreadManager {
 public:
  using ExitCallback =
      std::function<bool(GuestThread&, A64Cpu&, std::string*)>;

  GuestThreadManager(GuestAddressSpace& address_space,
                     A64Cpu::ExternalCall external_call,
                     A64Cpu::SyscallHandler syscall_handler = {});
  GuestThreadManager(const GuestThreadManager&) = delete;
  GuestThreadManager& operator=(const GuestThreadManager&) = delete;
  ~GuestThreadManager();

  GuestThread* CreateMain(std::string* error);
  GuestThread* Create(std::string* error);
  GuestThread* Create(const GuestThreadAttributes& attributes,
                      std::string* error);
  GuestThread* Find(uint32_t tid);
  GuestThread* FindByPthread(uint64_t identity);
  std::vector<GuestThread*> SnapshotThreads();
  GuestThread* Current();
  const GuestThread* Current() const;
  // 把既有宿主机线程（Java OS 线程）绑定到新建的 GuestThread：
  // 不启动 carrier，由调用方 OS 线程长期持有 current 身份。
  void SetCurrentThread(GuestThread* thread);
  // 宿主机线程退出：运行清理处理器、释放 guest TLS/栈/同步资源并置 terminated。
  bool FinishHostThread(GuestThread* thread, std::string* error);
  void ReleaseGuestThreadAddressSpace(GuestThread* thread);

  bool Start(GuestThread* thread, uint64_t pc,
             const std::vector<uint64_t>& arguments, std::string* error);
  // 步数上限只是失控保护，不是语义：真实 Android 的原生线程没有指令数上限，
  // 5000 万步（约几十毫秒）会把加固库的正常计算线程直接杀掉（实测
  // "nativevm: instruction step limit exceeded" 带走一个工作线程）。放宽到
  // 实际不可达，保留机制作为兜底。
  GuestThreadResult Run(GuestThread* thread, uint64_t pc,
                        const std::vector<uint64_t>& arguments,
                        uint64_t max_steps = 1ull << 40);
  int Join(uint32_t tid, uint64_t* result, std::string* error);
  int Detach(uint32_t tid, std::string* error);
  uint64_t GetSpecific(GuestThread* thread, uint32_t key) const;
  void SetSpecific(GuestThread* thread, uint32_t key, uint64_t value);
  uint64_t ErrnoAddress(GuestThread* thread) const;
  uint64_t ReserveTlsOffset(uint64_t size, uint64_t alignment);
  bool RegisterTlsModule(uint32_t module_id, uint64_t tls_offset,
                         uint64_t source, uint64_t filesz, uint64_t memsz,
                         std::string* error);
  void UnregisterTlsModule(uint32_t module_id);
  uint64_t TlsGetAddr(GuestThread* thread, uint32_t module_id,
                      uint64_t offset) const;
  int ThreadAttrInit(uint64_t address);
  int ThreadAttrDestroy(uint64_t address);
  int ThreadAttrSetDetachState(uint64_t address, int state);
  int ThreadAttrGetDetachState(uint64_t address, int* state) const;
  int ThreadAttrSetStackSize(uint64_t address, uint64_t size);
  int ThreadAttrGetStackSize(uint64_t address, uint64_t* size) const;
  int ThreadAttrSetStack(uint64_t address, uint64_t stack_base,
                         uint64_t stack_size);
  int ThreadAttrGetStack(uint64_t address, uint64_t* stack_base,
                         uint64_t* stack_size) const;
  int ThreadAttrSetGuardSize(uint64_t address, uint64_t size);
  int ThreadAttrGetGuardSize(uint64_t address, uint64_t* size) const;
  int ThreadAttrSetSchedPolicy(uint64_t address, int policy);
  int ThreadAttrGetSchedPolicy(uint64_t address, int* policy) const;
  int ThreadAttrSetSchedPriority(uint64_t address, int priority);
  int ThreadAttrGetSchedPriority(uint64_t address, int* priority) const;
  int ThreadAttrSetInheritSched(uint64_t address, int inherit);
  int ThreadAttrGetInheritSched(uint64_t address, int* inherit) const;
  int ThreadAttrGetScope(uint64_t address, int* scope) const;
  int ThreadAttrSetScope(uint64_t address, int scope);
  int GetThreadAttributes(GuestThread* thread,
                          GuestThreadAttributes* attributes) const;
  int SetThreadName(GuestThread* thread, const std::string& name);
  int GetThreadName(GuestThread* thread, std::string* name) const;
  int SetThreadSchedParam(GuestThread* thread, int policy, int priority);
  int GetThreadSchedParam(GuestThread* thread, int* policy,
                          int* priority) const;
  int SetThreadAffinity(GuestThread* thread, const void* mask, size_t size);
  int GetThreadAffinity(GuestThread* thread, void* mask, size_t size) const;

  int Cancel(GuestThread* thread);
  int TestCancel(GuestThread* thread) const;
  int SetCancelState(GuestThread* thread, int state, int* old_state);
  int SetCancelType(GuestThread* thread, int type, int* old_type);
  int PushCleanup(GuestThread* thread, uint64_t node, uint64_t routine,
                  uint64_t argument);
  int PopCleanup(GuestThread* thread, uint64_t node, bool execute, A64Cpu& cpu,
                 std::string* error);
  bool RunCleanupHandlers(GuestThread* thread, A64Cpu& cpu, std::string* error);

  int MutexAttrInit(uint64_t address);
  int MutexAttrDestroy(uint64_t address);
  int MutexAttrSetType(uint64_t address, int type);
  int MutexAttrGetType(uint64_t address, int* type) const;
  int MutexAttrSetProtocol(uint64_t address, int protocol);
  int MutexAttrGetProtocol(uint64_t address, int* protocol) const;
  int MutexAttrSetPshared(uint64_t address, int pshared);
  int MutexAttrGetPshared(uint64_t address, int* pshared) const;
  int MutexInit(uint64_t address, int type, bool robust = false,
                int protocol = 0);
  int MutexDestroy(uint64_t address);
  int MutexLock(uint64_t address, GuestThread* thread);
  int MutexTryLock(uint64_t address, GuestThread* thread);
  int MutexTimedLock(uint64_t address, GuestThread* thread,
                     std::chrono::system_clock::time_point deadline);
  int MutexUnlock(uint64_t address, GuestThread* thread);
  int MutexConsistent(uint64_t address, GuestThread* thread);
  void ReleaseThreadResources(GuestThread* thread);

  int SpinInit(uint64_t address);
  int SpinDestroy(uint64_t address);
  int SpinLock(uint64_t address);
  int SpinTryLock(uint64_t address);
  int SpinUnlock(uint64_t address);

  int CondInit(uint64_t address);
  int CondInit(uint64_t address, int clock_id);
  int CondDestroy(uint64_t address);
  int CondGetClock(uint64_t address, int* clock_id) const;
  int CondAttrInit(uint64_t address);
  int CondAttrDestroy(uint64_t address);
  int CondAttrSetClock(uint64_t address, int clock_id);
  int CondAttrGetClock(uint64_t address, int* clock_id) const;
  int CondAttrSetPshared(uint64_t address, int pshared);
  int CondAttrGetPshared(uint64_t address, int* pshared) const;
  int CondWait(uint64_t cond, uint64_t mutex, GuestThread* thread);
  int CondTimedWait(uint64_t cond, uint64_t mutex, GuestThread* thread,
                    std::chrono::system_clock::time_point deadline);
  int CondSignal(uint64_t address);
  int CondBroadcast(uint64_t address);

  int RwLockInit(uint64_t address);
  int RwLockDestroy(uint64_t address);
  int RwLockReadLock(uint64_t address, GuestThread* thread);
  int RwLockTimedReadLock(uint64_t address, GuestThread* thread,
                          std::chrono::system_clock::time_point deadline);
  int RwLockTryReadLock(uint64_t address, GuestThread* thread);
  int RwLockWriteLock(uint64_t address, GuestThread* thread);
  int RwLockTimedWriteLock(uint64_t address, GuestThread* thread,
                           std::chrono::system_clock::time_point deadline);
  int RwLockTryWriteLock(uint64_t address, GuestThread* thread);
  int RwLockUnlock(uint64_t address, GuestThread* thread);
  int RwLockAttrInit(uint64_t address);
  int RwLockAttrDestroy(uint64_t address);
  int RwLockAttrSetPshared(uint64_t address, int pshared);
  int RwLockAttrGetPshared(uint64_t address, int* pshared) const;
  int RwLockAttrSetKind(uint64_t address, int kind);
  int RwLockAttrGetKind(uint64_t address, int* kind) const;

  int BarrierInit(uint64_t address, unsigned count);
  int BarrierDestroy(uint64_t address);
  int BarrierWait(uint64_t address, GuestThread* thread);
  int BarrierAttrInit(uint64_t address);
  int BarrierAttrDestroy(uint64_t address);
  int BarrierAttrSetPshared(uint64_t address, int pshared);
  int BarrierAttrGetPshared(uint64_t address, int* pshared) const;

  int Once(uint64_t control, uint64_t init_routine, GuestThread* thread,
           std::string* error);
  int FutexWait(uint64_t address, uint32_t expected, GuestThread* thread,
                std::chrono::system_clock::time_point deadline, bool timed,
                uint32_t bitset = 0xffffffffu);
  int FutexWake(uint64_t address, unsigned count,
                uint32_t bitset = 0xffffffffu);
  int FutexRequeue(uint64_t wait_address, uint64_t wake_address,
                   unsigned wake_count, unsigned requeue_count);
  size_t FutexWaiterCount(uint64_t address) const {
    return futex_table_.WaiterCount(address);
  }
  int FutexWakeOp(uint64_t wake_address, unsigned wake_count,
                  uint64_t operation_address, unsigned operation_wake_count,
                  uint32_t operation);
  void SetExitCallback(ExitCallback callback) {
    exit_callback_ = std::move(callback);
  }
  void SetBoundaryCheck(A64Cpu::BoundaryCheck check, void* ctx = nullptr);
  void SetFaultHandler(A64Cpu::FaultHandler handler);
  void SetDirectGuestEntries(const std::vector<uint64_t>* entries);
  void SetDirectHotCallback(A64Cpu::DirectHotCallback callback, void* ctx);
  void StopAll() { Shutdown(); }
  // 仅取消本管理器的全部 guest 线程（单会话收卷/停止），不影响同进程内
  // 其它 AppProcess 会话的线程。置每线程持久取消标志并唤醒所有阻塞原语，
  // 不依赖 CurrentVMState()/TLS，因此纯 native carrier 线程也能观察到取消。
  void RequestSessionCancel();
  void NotifyCancellationAll();
  void ResetMutexesAfterForkChild();
  void DumpRunningThreadsPcDiag();
  void StartThreadPcDiagIfRequested();
  // 临时诊断：debug.nestvm.gdump=1 时打印全部 guest 原生线程（含阻塞态）的
  // pc/lr/sp 与 fp 链回溯，用于定位 guest 侧「既无请求也无崩溃」的静默卡死。
  // describer 由 NativeRuntime 提供，把 guest 地址翻译成「模块+偏移」。
  void SetModuleDescriber(std::function<std::string(uint64_t)> describer) {
    module_describer_ = std::move(describer);
  }
  void DumpAllThreadsForDiag();
  // 诊断：debug.nestvm.waitgraph=1 时登记/清除每线程当前阻塞原语，并周期打印
  // 「谁持有哪把 guest mutex、持有者自己又在等什么」的等待图，用于定位跨层死锁
  // （Java 监视器 ↔ guest pthread mutex 互等）。默认关闭。
  bool WaitGraphDiagEnabled();
  void SetBlockRecord(uint32_t tid, const char* kind, uint64_t address,
                      uint64_t aux);
  void ClearBlockRecord(uint32_t tid);
  void DumpWaitGraphForDiag();

 private:
  GuestThread* CreateThread(bool main, const GuestThreadAttributes& attributes,
                            std::string* error);
  void Shutdown();
  bool InitializeThreadTlsModule(GuestThread* thread, uint64_t tls_offset,
                                 uint64_t source, uint64_t filesz,
                                 uint64_t memsz, std::string* error);
  bool InitializeThreadTls(GuestThread* thread, std::string* error);
  int AcquireMutex(uint64_t address, GuestThread* thread,
                   std::chrono::system_clock::time_point deadline,
                   bool timed, bool nonblocking);
  bool WriteThreadAttributes(uint64_t address,
                             const GuestThreadAttributes& attributes);
  void NotifyCancellationWaiters();

  GuestAddressSpace& address_space_;
  A64Cpu::ExternalCall external_call_;
  A64Cpu::SyscallHandler syscall_handler_;
  std::mutex mutex_;
  // 用 shared_ptr 持有线程对象：Shutdown/取消路径会跨锁快照活跃线程，
  // detached 线程完成后会从表里摘除自身；shared_ptr 防止快照出现悬空指针。
  std::map<uint32_t, std::shared_ptr<GuestThread>> threads_;
  mutable std::mutex sync_mutex_;
  std::map<uint64_t, GuestThreadAttributes> thread_attributes_;
  std::map<uint64_t, GuestMutexAttributes> mutex_attributes_;
  std::map<uint64_t, GuestCondAttributes> condition_attributes_;
  std::map<uint64_t, GuestRwLockAttributes> rwlock_attributes_;
  std::map<uint64_t, GuestBarrierAttributes> barrier_attributes_;
  std::map<uint64_t, std::shared_ptr<GuestMutexState>> mutexes_;
  std::map<uint64_t, std::shared_ptr<GuestSpinState>> spinlocks_;
  std::map<uint64_t, std::shared_ptr<GuestCondState>> conditions_;
  std::map<uint64_t, std::shared_ptr<GuestRwLockState>> rwlocks_;
  std::map<uint64_t, std::shared_ptr<GuestBarrierState>> barriers_;
  std::map<uint64_t, std::shared_ptr<GuestOnceState>> once_controls_;
  GuestFutexTable futex_table_;
  mutable std::mutex tls_mutex_;
  std::map<uint32_t, GuestTlsModule> tls_modules_;
  uint64_t next_tls_offset_ = 512;
  ExitCallback exit_callback_;
  A64Cpu::BoundaryCheck boundary_check_ = nullptr;
  void* boundary_check_ctx_ = nullptr;
  A64Cpu::FaultHandler fault_handler_;
  const std::vector<uint64_t>* direct_guest_entries_ = nullptr;
  A64Cpu::DirectHotCallback direct_hot_callback_ = nullptr;
  void* direct_hot_ctx_ = nullptr;
  uint32_t next_tid_ = 1;
  uint32_t main_tid_ = 0;
  uint32_t next_carrier_id_ = 1;
  size_t active_carriers_ = 0;
  bool shutting_down_ = false;
  std::condition_variable carriers_finished_;
  // 仅诊断用：地址 → 「模块+偏移」文本，缺省为空实现。
  std::function<std::string(uint64_t)> module_describer_;
  // 仅诊断用：每线程当前阻塞原语（debug.nestvm.waitgraph=1）。
  struct BlockRecord {
    const char* kind = nullptr;
    uint64_t address = 0;
    uint64_t aux = 0;
    int64_t since_ms = 0;
    // 阻塞发生时本线程的宿主 tid（Java 挂接线程的 host_tid_ 恒为 -1）。
    int host = -1;
  };
  std::mutex block_diag_mutex_;
  std::map<uint32_t, BlockRecord> block_records_;
};

}  // namespace nestvm::nativevm
