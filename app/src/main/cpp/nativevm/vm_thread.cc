#include "nativevm/vm_thread.h"
#include "core/thread_runtime.h"

#include "nativevm/thread_internal.h"
#include "runtime_lib/diag_log.h"

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <limits>
#include <pthread.h>

#if defined(__ANDROID__)
#include <android/log.h>
#include <sys/system_properties.h>
#endif

// 必须声明在文件作用域：放进匿名命名空间会变成内部链接实体，链接不到
// a64_cpu_jit.cc 里的定义。
extern "C" void NestVmEnsureThreadSignalStack();
// core 线程运行时提供：guest 原生 pthread 退出时解除该 OS 线程的 lazy Java 挂接
// （GC 上下文 / JNIEnv 生命周期）。弱符号允许 nativevm 单独测试时缺失。
extern "C" __attribute__((weak)) void NestVmGuestThreadCarrierExit();

namespace nestvm::nativevm {
std::string NativeExternalTraceDump();
namespace {
std::atomic<uint64_t> g_native_cancel_epoch{1};
}
void BumpNativeCancellationEpoch() {
  g_native_cancel_epoch.fetch_add(1, std::memory_order_acq_rel);
}
extern "C" uint64_t NestVmNativeCancelEpoch() {
  return g_native_cancel_epoch.load(std::memory_order_acquire);
}
extern "C" void NestVmBumpNativeCancelEpoch() {
  BumpNativeCancellationEpoch();
}
namespace {

// guest 宿主线程必须能收到同步故障信号。std::thread 继承创建者的信号掩码，被屏蔽的
// 同步故障（SIGSEGV/SIGBUS/SIGILL/SIGFPE）内核不会排队等投递，而是直接按默认动作
// 结束进程——没有任何处理器跑过，也没有 tombstone。
void UnblockCrashSignalsForCarrier() {
  sigset_t set;
  sigemptyset(&set);
  sigaddset(&set, SIGSEGV);
  sigaddset(&set, SIGBUS);
  sigaddset(&set, SIGILL);
  sigaddset(&set, SIGFPE);
  pthread_sigmask(SIG_UNBLOCK, &set, nullptr);
}

constexpr uint64_t kGuestStackSize = 1024 * 1024;
constexpr uint64_t kGuestTlsSize = 64 * 1024;
constexpr uint64_t kThreadPointerOffset = 256;
constexpr uint64_t kTlsSlotThreadId = 1;
constexpr uint64_t kTlsSlotErrno = 2;
constexpr uint64_t kTlsSlotStackGuard = 5;
constexpr uint64_t kPthreadIdentityOffset = 512;
constexpr uint64_t kDtvOffset = 64;
constexpr uint64_t kPthreadIdentityMagic = 0x5054485245414431ull;

thread_local GuestThread *g_current_thread = nullptr;
std::atomic<GuestExecutionCancellationCheck>
    g_guest_execution_cancellation_check{nullptr};

std::mutex g_managers_mutex;
std::vector<GuestThreadManager*> g_managers;

uint64_t AlignDown(uint64_t value, uint64_t alignment) {
  return value & ~(alignment - 1);
}

} // namespace

struct GuestTlsModule {
  uint64_t offset = 0;
  uint64_t source = 0;
  uint64_t filesz = 0;
  uint64_t memsz = 0;
};

GuestThread::GuestThread(uint32_t tid, bool main, uint64_t stack_base,
                         uint64_t stack_size, uint64_t tls_block,
                         uint64_t errno_address, uint64_t pthread_identity,
                         GuestAddressSpace &address_space,
                         A64Cpu::ExternalCall external_call,
                         A64Cpu::SyscallHandler syscall_handler,
                         const GuestThreadAttributes &attributes)
    : tid_(tid), main_(main), stack_base_(stack_base), stack_size_(stack_size),
      attributes_(attributes),
      cpu_(std::make_unique<A64Cpu>(address_space, context_,
                                    std::move(external_call))) {
  attributes_.stack_base = stack_base;
  attributes_.stack_size = stack_size;
  context_.stack_top = stack_base + stack_size;
  context_.sp = AlignDown(context_.stack_top, 16);
  context_.tpidr_el0 = tls_block;
  tls_.block = tls_block;
  tls_.pthread_identity = pthread_identity;
  tls_.errno_address = errno_address;
  cpu_->SetCancellationCheck(&GuestThread::CancellationCheckThunk, this);
  cpu_->SetSyscallHandler(std::move(syscall_handler));

  int wake_pipe[2] = {-1, -1};
  if (::pipe(wake_pipe) == 0) {
    for (int fd : wake_pipe) {
      const int flags = ::fcntl(fd, F_GETFL, 0);
      if (flags >= 0) ::fcntl(fd, F_SETFL, flags | O_NONBLOCK);
      ::fcntl(fd, F_SETFD, FD_CLOEXEC);
    }
    cancellation_wake_read_fd_ = wake_pipe[0];
    cancellation_wake_write_fd_ = wake_pipe[1];
  }
}

bool GuestThread::CancellationCheckThunk(void* ctx) {
  auto* self = static_cast<GuestThread*>(ctx);
  // should_cancel_at_point 已包含 GuestExecutionCancellationRequested()
  // 的全局判断，这里不再重复查一次（原实现每次回调做两次外部检查/TLS）。
  return self->should_cancel_at_point();
}

GuestThread::~GuestThread() {
  if (cancellation_wake_read_fd_ >= 0) ::close(cancellation_wake_read_fd_);
  if (cancellation_wake_write_fd_ >= 0) ::close(cancellation_wake_write_fd_);
}

void GuestThread::NotifyCancellation() {
  if (cancellation_wake_write_fd_ < 0) return;
  const char byte = 1;
  ssize_t written = 0;
  do {
    written = ::write(cancellation_wake_write_fd_, &byte, sizeof(byte));
  } while (written < 0 && errno == EINTR);
}

void SetGuestExecutionCancellationCheck(GuestExecutionCancellationCheck check) {
  g_guest_execution_cancellation_check.store(check, std::memory_order_release);
}

bool GuestExecutionCancellationRequested() {
  GuestExecutionCancellationCheck check =
      g_guest_execution_cancellation_check.load(std::memory_order_acquire);
  return check != nullptr && check();
}

void NotifyGuestExecutionCancellation() {
  BumpNativeCancellationEpoch();
  std::vector<GuestThreadManager*> managers;
  {
    std::lock_guard<std::mutex> lock(g_managers_mutex);
    managers = g_managers;
  }
  for (GuestThreadManager* manager : managers) {
    if (manager != nullptr) manager->NotifyCancellationAll();
  }
}

extern "C" void NestVmGuestExecutionCancelNotify() {
  NotifyGuestExecutionCancellation();
}

bool GuestThread::should_cancel_at_point() const {
  if (GuestExecutionCancellationRequested()) return true;
  if (!cancellation_requested()) return false;
  // 异步取消/VM 收卷（Shutdown 置 async+requested）不可被 guest 的
  // cancelstate=DISABLE 屏蔽：此时等价进程终止，必须让阻塞原语和
  // 执行循环尽快退出。
  return cancellation_enabled() || asynchronous_cancellation();
}

std::string GuestThread::name() const {
  std::lock_guard<std::mutex> lock(metadata_mutex_);
  return name_;
}

void GuestThread::SetName(std::string name) {
  std::lock_guard<std::mutex> lock(metadata_mutex_);
  name_ = std::move(name);
}

GuestThreadManager::GuestThreadManager(GuestAddressSpace &address_space,
                                       A64Cpu::ExternalCall external_call,
                                       A64Cpu::SyscallHandler syscall_handler)
    : address_space_(address_space), external_call_(std::move(external_call)),
      syscall_handler_(std::move(syscall_handler)) {
  std::lock_guard<std::mutex> lock(g_managers_mutex);
  g_managers.push_back(this);
}

GuestThreadManager::~GuestThreadManager() {
  {
    std::lock_guard<std::mutex> lock(g_managers_mutex);
    g_managers.erase(std::remove(g_managers.begin(), g_managers.end(), this),
                     g_managers.end());
  }
  Shutdown();
  std::vector<std::thread> carriers;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto &entry : threads_) {
      GuestThread *thread = entry.second.get();
      if (thread->carrier_.joinable()) {
        carriers.push_back(std::move(thread->carrier_));
      }
    }
  }
  for (auto &carrier : carriers) {
    if (carrier.joinable())
      carrier.join();
  }
}

GuestThread *GuestThreadManager::CreateMain(std::string *error) {
  std::lock_guard<std::mutex> lock(mutex_);
  if (main_tid_ != 0) {
    auto found = threads_.find(main_tid_);
    return found == threads_.end() ? nullptr : found->second.get();
  }
  GuestThread *thread = CreateThread(true, GuestThreadAttributes{}, error);
  if (thread != nullptr)
    main_tid_ = thread->tid();
  return thread;
}

GuestThread *GuestThreadManager::Create(std::string *error) {
  std::lock_guard<std::mutex> lock(mutex_);
  return CreateThread(false, GuestThreadAttributes{}, error);
}

GuestThread *GuestThreadManager::Create(const GuestThreadAttributes &attributes,
                                        std::string *error) {
  std::lock_guard<std::mutex> lock(mutex_);
  return CreateThread(false, attributes, error);
}

GuestThread *GuestThreadManager::CreateThread(
    bool main, const GuestThreadAttributes &attributes, std::string *error) {
  if (next_tid_ == 0) {
    if (error != nullptr)
      *error = "nativevm: guest tid exhausted";
    return nullptr;
  }
  const uint64_t requested_stack_size =
      attributes.stack_size == 0 ? kGuestStackSize : attributes.stack_size;
  uint64_t stack_base = attributes.stack_base;
  if (stack_base != 0) {
    if (!address_space_.IsWritable(stack_base, requested_stack_size)) {
      if (error != nullptr)
        *error = "nativevm: invalid guest thread stack";
      return nullptr;
    }
  } else {
    void *stack = address_space_.Reserve(
        static_cast<size_t>(requested_stack_size), PROT_READ | PROT_WRITE,
        main ? "guest-main-stack" : "guest-stack", error,
        GuestMemoryKind::kStack);
    if (stack == nullptr)
      return nullptr;
    stack_base = reinterpret_cast<uint64_t>(stack);
  }
  void *tls = address_space_.Reserve(static_cast<size_t>(kGuestTlsSize),
                                     PROT_READ | PROT_WRITE, "guest-tls", error,
                                     GuestMemoryKind::kTls);
  if (tls == nullptr)
    return nullptr;
  void *jni_env =
      address_space_.Reserve(8, PROT_READ | PROT_WRITE, "guest-jni-env", error,
                             GuestMemoryKind::kGeneric);
  if (jni_env == nullptr)
    return nullptr;
  const uint64_t tls_base = reinterpret_cast<uint64_t>(tls);
  const uint64_t thread_pointer = tls_base + kThreadPointerOffset;
  const uint64_t dtv_address = thread_pointer + kDtvOffset;
  const uint64_t errno_address =
      thread_pointer + kTlsSlotErrno * sizeof(uint64_t);
  const uint64_t identity = tls_base + kPthreadIdentityOffset;
  if (!address_space_.WriteU32(errno_address, 0)) {
    if (error != nullptr)
      *error = "nativevm: invalid guest TLS block";
    return nullptr;
  }
  const uint32_t tid = main ? static_cast<uint32_t>(::getpid()) : next_tid_++;
  if (main && next_tid_ <= tid)
    next_tid_ = tid + 1;
  if (!address_space_.WriteU64(thread_pointer, dtv_address) ||
      !address_space_.WriteU64(
          thread_pointer + kTlsSlotThreadId * sizeof(uint64_t), identity) ||
      !address_space_.WriteU64(thread_pointer +
                                   kTlsSlotStackGuard * sizeof(uint64_t),
                               0xA5A5A5A5A5A5A5A5ull) ||
      !address_space_.WriteU64(thread_pointer - sizeof(uint64_t),
                               thread_pointer + kDtvOffset) ||
      !address_space_.WriteU64(thread_pointer - 2 * sizeof(uint64_t), 0) ||
      !address_space_.WriteU64(thread_pointer - 3 * sizeof(uint64_t), 0) ||
      !address_space_.WriteU64(dtv_address, 0) ||
      !address_space_.WriteU64(dtv_address + sizeof(uint64_t), 0) ||
      // 与 bionic pthread_internal_t 的前置字段对齐：
      // +0 next（遍历线程链表用，必须为 0）、+8 prev、+16 tid/cached_pid。
      // VM 自身的魔数/tid/栈信息放到独立偏移，避免外部库遍历线程链表时
      // 把魔数误当成 next 指针。
      !address_space_.WriteU64(identity, 0) ||
      !address_space_.WriteU64(identity + 8, 0) ||
      !address_space_.WriteU64(identity + 16, tid) ||
      !address_space_.WriteU64(identity + 24, tid) ||
      !address_space_.WriteU64(identity + 32, kPthreadIdentityMagic) ||
      !address_space_.WriteU64(identity + 40, stack_base) ||
      !address_space_.WriteU64(identity + 48, requested_stack_size)) {
    if (error != nullptr)
      *error = "nativevm: failed to initialize Guest TLS";
    return nullptr;
  }
  auto thread = std::shared_ptr<GuestThread>(new GuestThread(
      tid, main, stack_base, requested_stack_size,
      thread_pointer, errno_address, identity, address_space_,
      external_call_, syscall_handler_, attributes));
  GuestThread *raw = thread.get();
  raw->carrier_id_ = next_carrier_id_++;
  raw->tls_base_ = tls_base;
  raw->jni_env_base_ = reinterpret_cast<uint64_t>(jni_env);
  raw->owns_stack_ = attributes.stack_base == 0;
  raw->SetJniEnv(reinterpret_cast<uint64_t>(jni_env));
  raw->SetJniAttached(main);
  raw->SetName(main ? "main" : "guest-" + std::to_string(tid));
  raw->cpu().SetBoundaryCheck(boundary_check_, boundary_check_ctx_);
  raw->cpu().SetFaultHandler(fault_handler_);
  raw->cpu().SetDirectGuestEntries(direct_guest_entries_);
  raw->cpu().SetDirectHotCallback(direct_hot_callback_, direct_hot_ctx_);
  if (!InitializeThreadTls(raw, error))
    return nullptr;
  threads_[tid] = std::move(thread);
  return raw;
}

GuestThread *GuestThreadManager::Find(uint32_t tid) {
  std::lock_guard<std::mutex> lock(mutex_);
  auto found = threads_.find(tid);
  return found == threads_.end() ? nullptr : found->second.get();
}

GuestThread *GuestThreadManager::FindByPthread(uint64_t identity) {
  uint64_t magic = 0;
  uint64_t tid = 0;
  if (identity == 0 || !address_space_.ReadU64(identity + 32, &magic) ||
      magic != kPthreadIdentityMagic ||
      !address_space_.ReadU64(identity + 16, &tid) ||
      tid > std::numeric_limits<uint32_t>::max()) {
    return nullptr;
  }
  return Find(static_cast<uint32_t>(tid));
}

std::vector<GuestThread *> GuestThreadManager::SnapshotThreads() {
  std::lock_guard<std::mutex> lock(mutex_);
  std::vector<GuestThread *> threads;
  threads.reserve(threads_.size());
  for (const auto &entry : threads_)
    threads.push_back(entry.second.get());
  return threads;
}

void GuestThreadManager::SetCurrentThread(GuestThread *thread) {
  g_current_thread = thread;
}

bool GuestThreadManager::FinishHostThread(GuestThread *thread,
                                          std::string *error) {
  if (thread == nullptr) return true;
  bool ok = true;
  if (thread->state() != GuestThreadState::kTerminated) {
    // 走 pthread cleanup handlers（guest 库可能注册了 TLS/锁清理）。
    ok = RunCleanupHandlers(thread, thread->cpu(), error);
  }
  ReleaseThreadResources(thread);
  thread->SetState(GuestThreadState::kTerminated);
  thread->SetJniAttached(false);
  if (g_current_thread == thread) g_current_thread = nullptr;
  // carrier 线程仍在执行 guest 返回路径时不能销毁 GuestThread（否则 carrier
  // 收尾会对已释放对象做 ReleaseThreadResources/completion 操作）。由 carrier
  // 结束时统一摘除（detached）或等待 pthread_join 摘除（joinable）。
  if (!thread->started_) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = threads_.find(thread->tid());
    if (it != threads_.end() && it->second.get() == thread) {
      thread->completed_ = true;
      threads_.erase(it);
    }
  }
  return ok;
}

void GuestThreadManager::ReleaseGuestThreadAddressSpace(GuestThread *thread) {
  if (thread == nullptr || thread->main_) {
    return;
  }
  if (thread->address_resources_released_.exchange(true,
                                                  std::memory_order_acq_rel)) {
    return;
  }
  std::string ignored;
  // 先释放 guest 自用 stack，再释放 TLS/JNIEnv。pthread 已退出：栈上不再有
  // 活跃 guest 帧，宿主 carrier 栈是独立的 host pthread 栈，不受影响。
  if (thread->owns_stack_ && thread->stack_base_ != 0 &&
      thread->stack_size_ != 0) {
    address_space_.Unmap(thread->stack_base_,
                         static_cast<size_t>(thread->stack_size_), &ignored);
  }
  if (thread->tls_base_ != 0) {
    address_space_.Unmap(thread->tls_base_, static_cast<size_t>(kGuestTlsSize),
                         &ignored);
  }
  if (thread->jni_env_base_ != 0) {
    address_space_.Unmap(thread->jni_env_base_, 8, &ignored);
  }
}

GuestThread *GuestThreadManager::Current() { return g_current_thread; }

GuestThread *CurrentGuestThread() { return g_current_thread; }
const GuestThread *GuestThreadManager::Current() const {
  return g_current_thread;
}

void GuestThreadManager::SetBoundaryCheck(A64Cpu::BoundaryCheck check,
                                          void* ctx) {
  std::lock_guard<std::mutex> lock(mutex_);
  boundary_check_ = check;
  boundary_check_ctx_ = ctx;
  for (const auto &entry : threads_) {
    entry.second->cpu().SetBoundaryCheck(boundary_check_, boundary_check_ctx_);
  }
}

void GuestThreadManager::SetFaultHandler(A64Cpu::FaultHandler handler) {
  std::lock_guard<std::mutex> lock(mutex_);
  fault_handler_ = std::move(handler);
  for (const auto &entry : threads_) {
    entry.second->cpu().SetFaultHandler(fault_handler_);
  }
}

void GuestThreadManager::SetDirectGuestEntries(
    const std::vector<uint64_t>* entries) {
  std::lock_guard<std::mutex> lock(mutex_);
  direct_guest_entries_ = entries;
  for (const auto &entry : threads_) {
    if (entry.second != nullptr) {
      entry.second->cpu().SetDirectGuestEntries(entries);
    }
  }
}

void GuestThreadManager::SetDirectHotCallback(
    A64Cpu::DirectHotCallback callback, void* ctx) {
  std::lock_guard<std::mutex> lock(mutex_);
  direct_hot_callback_ = callback;
  direct_hot_ctx_ = ctx;
  for (const auto &entry : threads_) {
    if (entry.second != nullptr) {
      entry.second->cpu().SetDirectHotCallback(callback, ctx);
    }
  }
}

GuestThreadResult
GuestThreadManager::Run(GuestThread *thread, uint64_t pc,
                        const std::vector<uint64_t> &arguments,
                        uint64_t max_steps) {
  GuestThreadResult result;
  if (thread == nullptr) {
    result.error = "nativevm: null guest thread";
    return result;
  }
  GuestThread *previous = g_current_thread;
  g_current_thread = thread;
  thread->SetState(GuestThreadState::kRunning);
  A64CallResult call = thread->cpu().Call(pc, arguments, max_steps);
  thread->SetState(thread->is_main() &&
                           call.termination == A64CallTermination::kReturned
                       ? GuestThreadState::kRunnable
                       : GuestThreadState::kTerminated);
  result.ok = call.ok;
  result.value = call.value;
  result.steps = call.steps;
  result.first_pc = call.first_pc;
  result.last_pc = call.last_pc;
  result.error = std::move(call.error);
  result.termination = call.termination;
  if (result.termination == A64CallTermination::kExited ||
      result.termination == A64CallTermination::kCancelled) {
    std::string cleanup_error;
    if (!RunCleanupHandlers(thread, thread->cpu(), &cleanup_error)) {
      result.ok = false;
      if (result.error.empty())
        result.error = std::move(cleanup_error);
    }
  }
  g_current_thread = previous;
  return result;
}

void GuestThreadManager::DumpRunningThreadsPcDiag() {
  std::lock_guard<std::mutex> lock(mutex_);
  if (shutting_down_) return;
  for (const auto &entry : threads_) {
    GuestThread *thread = entry.second.get();
    if (thread == nullptr || !thread->started_ || thread->completed_ ||
        thread->state() != GuestThreadState::kRunning) {
      continue;
    }
    const A64ThreadContext &context = thread->context();
    NESTVM_VERBOSE_LOGI(
        "NestVmThreadPc",
        "tid=%u host=%d name=%s pc=0x%llx lr=0x%llx sp=0x%llx x0=0x%llx x1=0x%llx x2=0x%llx x3=0x%llx x8=0x%llx x29=0x%llx",
        thread->tid(), thread->host_tid(), thread->name().c_str(),
        static_cast<unsigned long long>(context.pc),
        static_cast<unsigned long long>(context.x[30]),
        static_cast<unsigned long long>(context.sp),
        static_cast<unsigned long long>(context.x[0]),
        static_cast<unsigned long long>(context.x[1]),
        static_cast<unsigned long long>(context.x[2]),
        static_cast<unsigned long long>(context.x[3]),
        static_cast<unsigned long long>(context.x[8]),
        static_cast<unsigned long long>(context.x[29]));
  }
}

void GuestThreadManager::DumpAllThreadsForDiag() {
#if defined(__ANDROID__)
  std::lock_guard<std::mutex> lock(mutex_);
  if (shutting_down_) return;
  const std::function<std::string(uint64_t)> &describer = module_describer_;
  auto describe = [&describer](uint64_t address) -> std::string {
    return describer ? describer(address) : std::string();
  };
  for (const auto &entry : threads_) {
    GuestThread *thread = entry.second.get();
    // Java 挂接线程（SetCurrentThread）永不置 started_，但它们的 context_ 与
    // A64Cpu 共用同一份，pc/lr/sp 真实有效；必须一并打印，否则持有 guest 锁的
    // Java 线程在等待图里查不到任何 guest 现场。
    if (thread == nullptr || thread->completed_) continue;
    const A64ThreadContext &context = thread->context();
    const GuestThreadState state = thread->state();
    __android_log_print(
        ANDROID_LOG_INFO, "NestVmGDump",
        "tid=%u host=%d state=%d name=%s pc=0x%llx(%s) lr=0x%llx(%s) sp=0x%llx "
        "x0=0x%llx x1=0x%llx x2=0x%llx x29=0x%llx",
        thread->tid(), thread->host_tid(), static_cast<int>(state),
        thread->name().c_str(), static_cast<unsigned long long>(context.pc),
        describe(context.pc).c_str(),
        static_cast<unsigned long long>(context.x[30]),
        describe(context.x[30]).c_str(),
        static_cast<unsigned long long>(context.sp),
        static_cast<unsigned long long>(context.x[0]),
        static_cast<unsigned long long>(context.x[1]),
        static_cast<unsigned long long>(context.x[2]),
        static_cast<unsigned long long>(context.x[29]));
    // 线程在 futex/cond/mutex 上阻塞时 GuestThreadState 不会更新成 kBlocked，
    // 因此无论状态都打印 fp 链回溯（限 12 帧），用于定位真正卡在哪个原语上。
    uint64_t fp = context.x[29];
    for (int depth = 0; depth < 12 && fp != 0; ++depth) {
      uint64_t next = 0, ret = 0;
      if (!address_space_.ReadU64(fp, &next)) break;
      if (!address_space_.ReadU64(fp + 8, &ret)) break;
      __android_log_print(ANDROID_LOG_INFO, "NestVmGDump",
                          "  tid=%u #%d fp=0x%llx ret=0x%llx(%s)",
                          thread->tid(), depth,
                          static_cast<unsigned long long>(fp),
                          static_cast<unsigned long long>(ret),
                          describe(ret).c_str());
      if (next <= fp) break;
      fp = next;
    }
  }
#endif
}

namespace {
int64_t SteadyNowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}
}  // namespace

GuestBlockRecordScope::GuestBlockRecordScope(GuestThreadManager *manager,
                                             uint32_t tid,
                                             const char *kind,
                                             uint64_t address, uint64_t aux)
    : manager(manager), tid(tid) {
  if (manager != nullptr) manager->SetBlockRecord(tid, kind, address, aux);
}

GuestBlockRecordScope::~GuestBlockRecordScope() {
  if (manager != nullptr) manager->ClearBlockRecord(tid);
}

bool GuestThreadManager::WaitGraphDiagEnabled() {
#if defined(__ANDROID__)
  static const bool enabled = [] {
    char value[PROP_VALUE_MAX] = {};
    return __system_property_get("debug.nestvm.waitgraph", value) > 0 &&
           value[0] == '1';
  }();
  return enabled;
#else
  return false;
#endif
}

void GuestThreadManager::SetBlockRecord(uint32_t tid, const char *kind,
                                        uint64_t address, uint64_t aux) {
  if (!WaitGraphDiagEnabled()) return;
  std::lock_guard<std::mutex> lock(block_diag_mutex_);
  BlockRecord &rec = block_records_[tid];
  rec.kind = kind;
  rec.address = address;
  rec.aux = aux;
  rec.since_ms = SteadyNowMs();
  rec.host = static_cast<int>(::gettid());
}

void GuestThreadManager::ClearBlockRecord(uint32_t tid) {
  if (!WaitGraphDiagEnabled()) return;
  std::lock_guard<std::mutex> lock(block_diag_mutex_);
  block_records_.erase(tid);
}

void GuestThreadManager::DumpWaitGraphForDiag() {
#if defined(__ANDROID__)
  if (!WaitGraphDiagEnabled()) return;
  std::map<uint32_t, BlockRecord> blocks;
  {
    std::lock_guard<std::mutex> lock(block_diag_mutex_);
    blocks = block_records_;
  }
  struct OwnedMutex {
    uint32_t owner = 0;
    int owner_host = -1;
    unsigned depth = 0;
    int type = 0;
  };
  std::map<uint64_t, OwnedMutex> owned;
  {
    std::lock_guard<std::mutex> lock(sync_mutex_);
    for (const auto &entry : mutexes_) {
      const GuestMutexState &state = *entry.second;
      if (state.owner_tid == 0 && state.depth == 0) continue;
      owned[entry.first] = {state.owner_tid, state.owner_host, state.depth,
                            state.type};
    }
  }
  // 线程表用 shared_ptr 快照，释放 mutex_ 之后再读字段，避免与销毁竞争。
  std::map<uint32_t, std::shared_ptr<GuestThread>> threads;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (shutting_down_) return;
    threads = threads_;
  }
  const int64_t now = SteadyNowMs();
  auto describe_thread = [&threads](uint32_t tid) -> std::string {
    auto found = threads.find(tid);
    if (found == threads.end() || found->second == nullptr) return "gone";
    GuestThread *t = found->second.get();
    char buf[192];
    std::snprintf(buf, sizeof(buf), "name=%s state=%d java=%d",
                  t->name().c_str(), static_cast<int>(t->state()),
                  t->java_thread_peer() != 0 ? 1 : 0);
    return buf;
  };
  int printed = 0;
  for (const auto &entry : owned) {
    if (printed++ >= 128) break;
    const OwnedMutex &m = entry.second;
    auto block = blocks.find(m.owner);
    const bool blocked = block != blocks.end() && block->second.kind != nullptr;
    __android_log_print(
        ANDROID_LOG_INFO, "NestVmWait",
        "mutex addr=0x%llx owner=%u owner_host=%d depth=%u type=%d owner[%s] "
        "owner_block=%s owner_block_addr=0x%llx owner_block_ms=%lld",
        static_cast<unsigned long long>(entry.first), m.owner, m.owner_host,
        m.depth, m.type,
        describe_thread(m.owner).c_str(), blocked ? block->second.kind : "none",
        blocked ? static_cast<unsigned long long>(block->second.address) : 0ULL,
        blocked ? static_cast<long long>(now - block->second.since_ms) : 0LL);
  }
  for (const auto &entry : blocks) {
    const BlockRecord &rec = entry.second;
    if (rec.kind == nullptr) continue;
    uint32_t holder = 0;
    int holder_host = -1;
    if (std::strcmp(rec.kind, "mutex") == 0) {
      auto found = owned.find(rec.address);
      if (found != owned.end()) {
        holder = found->second.owner;
        holder_host = found->second.owner_host;
      }
    }
    __android_log_print(
        ANDROID_LOG_INFO, "NestVmWait",
        "blocked tid=%u host=%d [%s] kind=%s addr=0x%llx aux=0x%llx "
        "waited_ms=%lld holder=%u holder_host=%d",
        entry.first, rec.host, describe_thread(entry.first).c_str(), rec.kind,
        static_cast<unsigned long long>(rec.address),
        static_cast<unsigned long long>(rec.aux),
        static_cast<long long>(now - rec.since_ms), holder, holder_host);
  }
  __android_log_print(ANDROID_LOG_INFO, "NestVmWait",
                      "summary owned_mutexes=%zu blocked_threads=%zu",
                      owned.size(), blocks.size());
#endif
}

void GuestThreadManager::StartThreadPcDiagIfRequested() {
#if defined(__ANDROID__)
  static std::atomic<bool> started{false};
  char value[PROP_VALUE_MAX] = {};
  const bool want_pc =
      __system_property_get("debug.nestvm.threadpc", value) > 0 &&
      value[0] == '1';
  const bool want_all =
      __system_property_get("debug.nestvm.gdump", value) > 0 && value[0] == '1';
  const bool want_graph =
      __system_property_get("debug.nestvm.waitgraph", value) > 0 &&
      value[0] == '1';
  if (!want_pc && !want_all && !want_graph) return;
  bool expected = false;
  if (!started.compare_exchange_strong(expected, true)) return;
  const int period = want_all ? 10 : (want_graph ? 5 : 2);
  std::thread([this, want_pc, want_all, want_graph, period] {
    for (;;) {
      std::this_thread::sleep_for(std::chrono::seconds(period));
      if (want_pc) DumpRunningThreadsPcDiag();
      if (want_all) DumpAllThreadsForDiag();
      if (want_graph) DumpWaitGraphForDiag();
    }
  }).detach();
#endif
}

bool GuestThreadManager::Start(GuestThread *thread, uint64_t pc,
                               const std::vector<uint64_t> &arguments,
                               std::string *error) {
  if (thread == nullptr) {
    if (error != nullptr)
      *error = "nativevm: null guest thread";
    return false;
  }
  std::shared_ptr<GuestThread> holder;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (shutting_down_) {
      if (error != nullptr)
        *error = "nativevm: thread manager is shutting down";
      return false;
    }
    auto found = threads_.find(thread->tid());
    if (found == threads_.end() || found->second.get() != thread) {
      if (error != nullptr)
        *error = "nativevm: guest thread not registered";
      return false;
    }
    holder = found->second;
    ++active_carriers_;
    std::lock_guard<std::mutex> completion(thread->completion_mutex_);
    if (thread->started_) {
      --active_carriers_;
      if (error != nullptr)
        *error = "nativevm: guest thread already started";
      return false;
    }
    thread->started_ = true;
  }
  StartThreadPcDiagIfRequested();
  thread->carrier_ = std::thread([this, holder, pc, arguments] {
    GuestThread *thread = holder.get();
    // guest 原生 pthread 默认继承创建者调度属性；VM 会把前台会话主线程提升到
    // nice -20，这里必须恢复默认 nice 0，否则后台原生线程会继承最高优先级
    // 反过来与 UI 主线程争抢单核 CPU。
    ::setpriority(PRIO_PROCESS, 0, 0);
    thread->set_host_tid(static_cast<int>(::gettid()));
    // 每个 guest 宿主线程都要能跑故障处理器：解除继承来的崩溃信号屏蔽，并装好
    // 备用信号栈（SA_ONSTACK）。缺任何一项，guest 原生故障都会静默带走宿主进程。
    UnblockCrashSignalsForCarrier();
    NestVmEnsureThreadSignalStack();
#if defined(__ANDROID__)
    {
      char thread_log[8] = {0};
      __system_property_get("debug.nestvm.threadlog", thread_log);
      if (thread_log[0] == '1') {
        __android_log_print(ANDROID_LOG_INFO, "NestVmThreadStart",
                            "tid=%u host_tid=%d pc=0x%llx name=%s",
                            thread->tid(), static_cast<int>(::gettid()),
                            static_cast<unsigned long long>(pc),
                            thread->name().c_str());
      }
    }
    NESTVM_VERBOSE_LOGI("NestVmSem",
                        "guest-thread start tid=%u host_tid=%d pc=0x%llx",
                        thread->tid(), static_cast<int>(::gettid()),
                        static_cast<unsigned long long>(pc));
#endif
    GuestThreadResult result = Run(thread, pc, arguments);
#if defined(__ANDROID__)
    {
      char thread_log[8] = {0};
      __system_property_get("debug.nestvm.threadlog", thread_log);
      if (thread_log[0] == '1' || !result.ok) {
        __android_log_print(ANDROID_LOG_INFO, "NestVmThreadExit",
                            "tid=%u host_tid=%d ok=%d term=%d err=%s",
                            thread->tid(), static_cast<int>(::gettid()),
                            result.ok ? 1 : 0,
                            static_cast<int>(result.termination),
                            result.error.c_str());
      }
    }
    NESTVM_VERBOSE_LOGI(
        "NestVmSem",
        "guest-thread exit tid=%u host_tid=%d ok=%d term=%d steps=%llu err=%s ext=%s",
        thread->tid(), static_cast<int>(::gettid()), result.ok ? 1 : 0,
        static_cast<int>(result.termination),
        static_cast<unsigned long long>(result.steps), result.error.c_str(),
        NativeExternalTraceDump().c_str());
#endif
    GuestThread *previous = g_current_thread;
    g_current_thread = thread;
    if ((result.ok || result.termination != A64CallTermination::kReturned) &&
        exit_callback_) {
      std::string exit_error;
      if (!exit_callback_(*thread, thread->cpu(), &exit_error)) {
        result.ok = false;
        result.error = std::move(exit_error);
      }
    }
    ReleaseThreadResources(thread);
    g_current_thread = previous;
    if (NestVmGuestThreadCarrierExit != nullptr) {
      NestVmGuestThreadCarrierExit();
    }
    // 捕获 tid 后再释放 completion_mutex_：Detach 看到 completed_ 后可能在
    // 我们拿 manager 锁之前把表项摘掉并销毁 GuestThread，此后不能再访问成员。
    const uint32_t self_tid = thread->tid();
    bool erase_detached = false;
    {
      std::lock_guard<std::mutex> lock(thread->completion_mutex_);
      thread->result_ = std::move(result);
      thread->completed_ = true;
      erase_detached = thread->detached_;
    }
    thread->completion_cv_.notify_all();
    // 可 join 线程的 guest 栈/TLS 必须保留到 pthread_join 或 pthread_detach：
    // pthread_t 的 identity 位于 TLS 块中，提前 Unmap 会让 join 查不到线程
    // 而返回 ESRCH（libc++ std::thread::join 随之抛 system_error 并 abort）。
    if (erase_detached) ReleaseGuestThreadAddressSpace(thread);
    {
      std::lock_guard<std::mutex> lock(mutex_);
      --active_carriers_;
      if (erase_detached) {
        auto it = threads_.find(self_tid);
        if (it != threads_.end() && it->second.get() == thread) {
          threads_.erase(it);
        }
      }
      // 在持锁状态通知，避免析构/Shutdown 在解锁到 notify 之间提前结束。
      carriers_finished_.notify_all();
    }
  });
  return true;
}

void GuestThreadManager::NotifyCancellationAll() {
  std::vector<std::shared_ptr<GuestThread>> all;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    all.reserve(threads_.size());
    for (const auto &entry : threads_) {
      if (entry.second) all.push_back(entry.second);
    }
  }
  for (const auto &thread : all) {
    futex_table_.Cancel(thread.get());
    thread->NotifyCancellation();
  }
  if (!all.empty()) NotifyCancellationWaiters();
}

void GuestThreadManager::RequestSessionCancel() {
  // 必须先递增取消代次再置各线程取消标志：否则线程可能已看到取消并抛出
  // InternalError 走 ReportUncaught（在部分大型应用会触发 JavaCrashHandler），而
  // 此时 epoch 尚未变化，抑制逻辑检查不到。
  BumpNativeCancellationEpoch();
  std::vector<std::shared_ptr<GuestThread>> all;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    all.reserve(threads_.size());
    for (const auto &entry : threads_) {
      if (entry.second) all.push_back(entry.second);
    }
  }
  if (all.empty()) return;
  for (const auto &thread : all) {
    thread->asynchronous_cancellation_.store(true, std::memory_order_release);
    thread->cancellation_enabled_.store(true, std::memory_order_release);
    thread->cancellation_requested_.store(true, std::memory_order_release);
    futex_table_.Cancel(thread.get());
    thread->NotifyCancellation();
  }
  NotifyCancellationWaiters();
}

void GuestThreadManager::Shutdown() {
  std::vector<std::shared_ptr<GuestThread>> active;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!shutting_down_)
      shutting_down_ = true;
    for (const auto &entry : threads_) {
      const auto &thread = entry.second;
      if (thread && thread->started_ && !thread->completed_)
        active.push_back(thread);
    }
#if defined(__ANDROID__)
    __android_log_print(ANDROID_LOG_INFO, "NestVmThreadDrain",
                        "native_shutdown_enter host_tid=%d active=%zu total=%zu carriers=%d",
                        (int)::gettid(), active.size(), threads_.size(),
                        active_carriers_);
#endif
  }
  for (const auto &thread : active) {
    thread->asynchronous_cancellation_.store(true, std::memory_order_release);
    thread->cancellation_enabled_.store(true, std::memory_order_release);
    thread->cancellation_requested_.store(true, std::memory_order_release);
    futex_table_.Cancel(thread.get());
    thread->NotifyCancellation();
  }
  if (!active.empty()) BumpNativeCancellationEpoch();
  if (!active.empty())
    NotifyCancellationWaiters();
  std::unique_lock<std::mutex> lock(mutex_);
#if defined(__ANDROID__)
  int wait_ticks = 0;
  while (active_carriers_ != 0) {
    if (carriers_finished_.wait_for(lock, std::chrono::milliseconds(500),
                                    [this] { return active_carriers_ == 0; }))
      break;
    if ((++wait_ticks % 2) == 0) {
      for (const auto &t : active) {
        __android_log_print(
            ANDROID_LOG_INFO, "NestVmThreadDrain",
            "native_shutdown_wait carriers=%d tid=%u host_tid=%d name=%s "
            "cancel_req=%d async=%d completed=%d",
            active_carriers_, (unsigned)t->tid(), t->host_tid(),
            t->name().c_str(), (int)t->cancellation_requested(),
            (int)t->asynchronous_cancellation(), (int)t->completed_);
      }
      // 防御性重广播：新进入阻塞原语的 carrier 可能错过首轮通知。
      for (const auto &t : active) {
        futex_table_.Cancel(t.get());
        t->NotifyCancellation();
      }
      lock.unlock();
      NotifyCancellationWaiters();
      lock.lock();
    }
  }
#else
  carriers_finished_.wait(lock, [this] { return active_carriers_ == 0; });
#endif
}

int GuestThreadManager::Join(uint32_t tid, uint64_t *result,
                             std::string *error) {
  std::shared_ptr<GuestThread> holder;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    auto found = threads_.find(tid);
    if (found == threads_.end()) {
      if (error != nullptr)
        *error = "nativevm: unknown guest tid";
      return ESRCH;
    }
    holder = found->second;
  }
  GuestThread *thread = holder.get();
  if (thread == g_current_thread) {
    if (error != nullptr)
      *error = "nativevm: cannot join current guest thread";
    return EDEADLK;
  }
  {
    std::unique_lock<std::mutex> lock(thread->completion_mutex_);
    if (thread->detached_)
      return EINVAL;
    if (!thread->started_) {
      if (error != nullptr)
        *error = "nativevm: guest thread was not started";
      return EINVAL;
    }
    GuestThread *caller = Current();
    while (!thread->completed_ &&
           (caller == nullptr || !caller->should_cancel_at_point())) {
      thread->completion_cv_.wait_for(lock, kCancellationPollInterval);
    }
    if (!thread->completed_ && caller != nullptr &&
        caller->should_cancel_at_point()) {
      return ECANCELED;
    }
    if (result != nullptr) {
      *result = thread->result_.termination == A64CallTermination::kCancelled
                    ? std::numeric_limits<uint64_t>::max()
                    : (thread->result_.ok ? thread->result_.value : 0);
    }
  }
  if (thread->carrier_.joinable())
    thread->carrier_.join();
  ReleaseGuestThreadAddressSpace(thread);
  {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = threads_.find(tid);
    if (it != threads_.end() && it->second.get() == thread) {
      threads_.erase(it);
    }
  }
  return 0;
}

int GuestThreadManager::Detach(uint32_t tid, std::string *error) {
  std::lock_guard<std::mutex> lock(mutex_);
  auto found = threads_.find(tid);
  if (found == threads_.end()) {
    if (error != nullptr)
      *error = "nativevm: unknown guest tid";
    return ESRCH;
  }
  std::shared_ptr<GuestThread> holder = found->second;
  GuestThread *thread = holder.get();
  bool completed = false;
  {
    std::lock_guard<std::mutex> completion(thread->completion_mutex_);
    if (thread->detached_)
      return EINVAL;
    thread->detached_ = true;
    {
      std::lock_guard<std::mutex> attributes_lock(sync_mutex_);
      thread->attributes_.detach_state = 1;
    }
    if (thread->carrier_.joinable())
      thread->carrier_.detach();
    completed = thread->completed_;
  }
  if (completed) {
    // carrier 已走完（它当时尚未看到 detached_），由这里释放 guest 栈/TLS 并摘除表项。
    // 必须在释放 completion_mutex_ 后再销毁 GuestThread，避免销毁仍被锁住的 mutex。
    ReleaseGuestThreadAddressSpace(thread);
    auto it = threads_.find(tid);
    if (it != threads_.end() && it->second.get() == thread) {
      threads_.erase(it);
    }
  }
  return 0;
}

uint64_t GuestThreadManager::GetSpecific(GuestThread *thread,
                                         uint32_t key) const {
  if (thread == nullptr)
    return 0;
  auto found = thread->tls_.pthread_specific.find(key);
  return found == thread->tls_.pthread_specific.end() ? 0 : found->second;
}

void GuestThreadManager::SetSpecific(GuestThread *thread, uint32_t key,
                                     uint64_t value) {
  if (thread != nullptr)
    thread->tls_.pthread_specific[key] = value;
}

uint64_t GuestThreadManager::ErrnoAddress(GuestThread *thread) const {
  return thread == nullptr ? 0 : thread->tls_.errno_address;
}

uint64_t GuestThreadManager::ReserveTlsOffset(uint64_t size,
                                              uint64_t alignment) {
  if (size == 0)
    return 0;
  if (alignment < 16)
    alignment = 16;
  if ((alignment & (alignment - 1)) != 0)
    return 0;
  std::lock_guard<std::mutex> lock(tls_mutex_);
  const uint64_t offset = (next_tls_offset_ + alignment - 1) & ~(alignment - 1);
  const uint64_t available = kGuestTlsSize - kThreadPointerOffset;
  if (size > available || offset > available - size)
    return 0;
  next_tls_offset_ = offset + size;
  return offset;
}

bool GuestThreadManager::InitializeThreadTls(GuestThread *thread,
                                             std::string *error) {
  if (thread == nullptr)
    return false;
  std::vector<std::pair<uint64_t, GuestTlsModule>> modules;
  {
    std::lock_guard<std::mutex> lock(tls_mutex_);
    modules.reserve(tls_modules_.size());
    for (const auto &entry : tls_modules_) {
      modules.emplace_back(entry.first, entry.second);
    }
  }
  for (const auto &entry : modules) {
    const GuestTlsModule &module = entry.second;
    if (!InitializeThreadTlsModule(thread, module.offset, module.source,
                                   module.filesz, module.memsz, error)) {
      return false;
    }
  }
  return true;
}

bool GuestThreadManager::InitializeThreadTlsModule(
    GuestThread *thread, uint64_t tls_offset, uint64_t source, uint64_t filesz,
    uint64_t memsz, std::string *error) {
  const uint64_t target = thread->tls_.block + tls_offset;
  std::vector<uint8_t> initial(static_cast<size_t>(memsz), 0);
  if (filesz != 0 && !address_space_.Read(source, initial.data(),
                                          static_cast<size_t>(filesz))) {
    if (error != nullptr)
      *error = "nativevm: Guest TLS image fault";
    return false;
  }
  if (!address_space_.Write(target, initial.data(), initial.size())) {
    if (error != nullptr)
      *error = "nativevm: Guest TLS target fault";
    return false;
  }
  return true;
}

bool GuestThreadManager::RegisterTlsModule(uint32_t module_id,
                                           uint64_t tls_offset, uint64_t source,
                                           uint64_t filesz, uint64_t memsz,
                                           std::string *error) {
  std::vector<GuestThread *> threads;
  GuestTlsModule module{tls_offset, source, filesz, memsz};
  {
    std::lock_guard<std::mutex> threads_lock(mutex_);
    threads.reserve(threads_.size());
    for (const auto &entry : threads_)
      threads.push_back(entry.second.get());
    std::lock_guard<std::mutex> tls_lock(tls_mutex_);
    tls_modules_[module_id] = module;
  }
  for (GuestThread *thread : threads) {
    if (!InitializeThreadTlsModule(thread, module.offset, module.source,
                                   module.filesz, module.memsz, error)) {
      return false;
    }
  }
  return true;
}

void GuestThreadManager::UnregisterTlsModule(uint32_t module_id) {
  std::lock_guard<std::mutex> lock(tls_mutex_);
  tls_modules_.erase(module_id);
}

uint64_t GuestThreadManager::TlsGetAddr(GuestThread *thread, uint32_t module_id,
                                        uint64_t offset) const {
  if (thread == nullptr)
    return 0;
  std::lock_guard<std::mutex> lock(tls_mutex_);
  auto module = tls_modules_.find(module_id);
  if (module == tls_modules_.end() || offset >= module->second.memsz) {
    return 0;
  }
  return thread->tls_.block + module->second.offset + offset;
}

void GuestThreadManager::NotifyCancellationWaiters() {
  std::vector<std::shared_ptr<GuestCondState>> conditions;
  std::vector<std::shared_ptr<GuestRwLockState>> rwlocks;
  std::vector<std::shared_ptr<GuestBarrierState>> barriers;
  {
    std::lock_guard<std::mutex> lock(sync_mutex_);
    conditions.reserve(conditions_.size());
    for (const auto &entry : conditions_)
      conditions.push_back(entry.second);
    rwlocks.reserve(rwlocks_.size());
    for (const auto &entry : rwlocks_)
      rwlocks.push_back(entry.second);
    barriers.reserve(barriers_.size());
    for (const auto &entry : barriers_)
      barriers.push_back(entry.second);
  }
  for (const auto &condition : conditions)
    condition->native.notify_all();
  for (const auto &rwlock : rwlocks)
    rwlock->changed.notify_all();
  for (const auto &barrier : barriers)
    barrier->changed.notify_all();
}

void GuestThreadManager::ResetMutexesAfterForkChild() {
  ResetMutexAfterForkChild(mutex_);
  ResetMutexAfterForkChild(sync_mutex_);
  ResetMutexAfterForkChild(tls_mutex_);
  futex_table_.ResetMutexesAfterForkChild();
  for (auto &entry : threads_) {
    if (entry.second) entry.second->ResetMutexesAfterForkChild();
  }
  for (auto &entry : mutexes_) {
    if (entry.second) ResetMutexAfterForkChild(entry.second->native);
  }
  for (auto &entry : rwlocks_) {
    if (entry.second) ResetMutexAfterForkChild(entry.second->gate);
  }
  for (auto &entry : barriers_) {
    if (entry.second) ResetMutexAfterForkChild(entry.second->gate);
  }
  for (auto &entry : once_controls_) {
    if (entry.second) ResetMutexAfterForkChild(entry.second->gate);
  }
}


namespace {
void NestVmReleaseJitOnSessionSuspend(nestvm::runtime::VMState* /*state*/) {
  GuestThread* thread = CurrentGuestThread();
  if (thread == nullptr) return;
  if (thread->cpu().ReleaseNativeBlocksForSessionSuspend()) {
#if defined(__ANDROID__)
    static std::atomic<uint32_t> logs{0};
    if (logs.fetch_add(1, std::memory_order_relaxed) < 24) {
      __android_log_print(ANDROID_LOG_INFO, "NestVmJitSuspend",
                          "released thread jit leases host_tid=%d",
                          (int)::gettid());
    }
#endif
  }
}
struct NestVmSessionSuspendHookRegistrar {
  NestVmSessionSuspendHookRegistrar() {
    nestvm::runtime::SetGuestSessionSuspendHook(
        &NestVmReleaseJitOnSessionSuspend);
  }
};
NestVmSessionSuspendHookRegistrar g_nestvm_session_suspend_hook_registrar;
} // namespace

} // namespace nestvm::nativevm
