#include "nativevm/guest_thread.h"

#include <sys/mman.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <limits>

namespace dexvm::nativevm {
namespace {

constexpr uint64_t kGuestStackSize = 1024 * 1024;
constexpr uint64_t kGuestTlsSize = 64 * 1024;
constexpr uint64_t kThreadPointerOffset = 256;
constexpr uint64_t kTlsSlotThreadId = 1;
constexpr uint64_t kTlsSlotErrno = 2;
constexpr uint64_t kTlsSlotStackGuard = 5;
constexpr uint64_t kPthreadIdentityOffset = 512;
constexpr uint64_t kDtvOffset = 64;
constexpr uint64_t kPthreadIdentityMagic = 0x5054485245414431ull;
constexpr uint64_t kThreadStackMinimum = 16 * 1024;
constexpr size_t kThreadNameMax = 16;
constexpr int kCancelEnable = 0;
constexpr int kCancelDisable = 1;
constexpr int kCancelDeferred = 0;
constexpr int kCancelAsynchronous = 1;
constexpr auto kCancellationPollInterval = std::chrono::milliseconds(10);
thread_local GuestThread* g_current_thread = nullptr;
std::atomic<GuestExecutionCancellationCheck>
    g_guest_execution_cancellation_check{nullptr};

uint64_t AlignDown(uint64_t value, uint64_t alignment) {
  return value & ~(alignment - 1);
}

}  // namespace

struct GuestMutexState {
  std::recursive_timed_mutex native;
  int type = 0;
  int protocol = 0;
  bool robust = false;
  std::atomic<bool> inconsistent{false};
  std::atomic<bool> not_recoverable{false};
  uint32_t owner_tid = 0;
  unsigned depth = 0;
};

struct GuestSpinState {
  std::atomic_flag locked = ATOMIC_FLAG_INIT;
};

struct GuestCleanupHandler {
  uint64_t node = 0;
  uint64_t routine = 0;
  uint64_t argument = 0;
};

struct GuestTlsModule {
  uint64_t offset = 0;
  uint64_t source = 0;
  uint64_t filesz = 0;
  uint64_t memsz = 0;
};

struct GuestCondState {
  std::condition_variable_any native;
  std::atomic<uint64_t> generation{0};
  int clock_id = 0;
};

struct GuestRwLockState {
  std::mutex gate;
  std::condition_variable changed;
  unsigned readers = 0;
  uint32_t writer_tid = 0;
};

struct GuestBarrierState {
  std::mutex gate;
  std::condition_variable changed;
  unsigned threshold = 0;
  unsigned waiting = 0;
  uint64_t generation = 0;
};

struct GuestOnceState {
  std::mutex gate;
  bool done = false;
};

GuestThread::GuestThread(uint32_t tid, bool main, uint64_t stack_base,
                         uint64_t stack_size, uint64_t tls_block,
                         uint64_t errno_address, uint64_t pthread_identity,
                         GuestAddressSpace& address_space,
                         A64Cpu::ExternalCall external_call,
                         A64Cpu::SyscallHandler syscall_handler,
                         const GuestThreadAttributes& attributes)
    : tid_(tid),
      main_(main),
      stack_base_(stack_base),
      stack_size_(stack_size),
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
  cpu_->SetCancellationCheck([this] {
    GuestExecutionCancellationCheck external =
        g_guest_execution_cancellation_check.load(std::memory_order_acquire);
    return (external != nullptr && external()) ||
           (cancellation_enabled() && cancellation_requested() &&
            asynchronous_cancellation());
  });
  cpu_->SetSyscallHandler(std::move(syscall_handler));
}

void SetGuestExecutionCancellationCheck(
    GuestExecutionCancellationCheck check) {
  g_guest_execution_cancellation_check.store(check,
                                             std::memory_order_release);
}

std::string GuestThread::name() const {
  std::lock_guard<std::mutex> lock(metadata_mutex_);
  return name_;
}

void GuestThread::SetName(std::string name) {
  std::lock_guard<std::mutex> lock(metadata_mutex_);
  name_ = std::move(name);
}

GuestThreadManager::GuestThreadManager(GuestAddressSpace& address_space,
                                       A64Cpu::ExternalCall external_call,
                                       A64Cpu::SyscallHandler syscall_handler)
    : address_space_(address_space),
      external_call_(std::move(external_call)),
      syscall_handler_(std::move(syscall_handler)) {}

GuestThreadManager::~GuestThreadManager() {
  Shutdown();
  std::vector<std::thread> carriers;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto& entry : threads_) {
      GuestThread* thread = entry.second.get();
      if (thread->carrier_.joinable()) {
        carriers.push_back(std::move(thread->carrier_));
      }
    }
  }
  for (auto& carrier : carriers) {
    if (carrier.joinable()) carrier.join();
  }
}

GuestThread* GuestThreadManager::CreateMain(std::string* error) {
  std::lock_guard<std::mutex> lock(mutex_);
  if (main_tid_ != 0) {
    auto found = threads_.find(main_tid_);
    return found == threads_.end() ? nullptr : found->second.get();
  }
  GuestThread* thread = CreateThread(true, GuestThreadAttributes{}, error);
  if (thread != nullptr) main_tid_ = thread->tid();
  return thread;
}

GuestThread* GuestThreadManager::Create(std::string* error) {
  std::lock_guard<std::mutex> lock(mutex_);
  return CreateThread(false, GuestThreadAttributes{}, error);
}

GuestThread* GuestThreadManager::Create(const GuestThreadAttributes& attributes,
                                        std::string* error) {
  std::lock_guard<std::mutex> lock(mutex_);
  return CreateThread(false, attributes, error);
}

GuestThread* GuestThreadManager::CreateThread(
    bool main, const GuestThreadAttributes& attributes, std::string* error) {
  if (next_tid_ == 0) {
    if (error != nullptr) *error = "nativevm: guest tid exhausted";
    return nullptr;
  }
  const uint64_t requested_stack_size =
      attributes.stack_size == 0 ? kGuestStackSize : attributes.stack_size;
  uint64_t stack_base = attributes.stack_base;
  if (stack_base != 0) {
    if (!address_space_.IsWritable(stack_base, requested_stack_size)) {
      if (error != nullptr) *error = "nativevm: invalid guest thread stack";
      return nullptr;
    }
  } else {
    void* stack = address_space_.Reserve(
        static_cast<size_t>(requested_stack_size), PROT_READ | PROT_WRITE,
        main ? "guest-main-stack" : "guest-stack", error,
        GuestMemoryKind::kStack);
    if (stack == nullptr) return nullptr;
    stack_base = reinterpret_cast<uint64_t>(stack);
  }
  void* tls = address_space_.Reserve(
      static_cast<size_t>(kGuestTlsSize), PROT_READ | PROT_WRITE, "guest-tls",
      error, GuestMemoryKind::kTls);
  if (tls == nullptr) return nullptr;
  void* jni_env = address_space_.Reserve(
      8, PROT_READ | PROT_WRITE, "guest-jni-env", error,
      GuestMemoryKind::kGeneric);
  if (jni_env == nullptr) return nullptr;
  const uint64_t tls_base = reinterpret_cast<uint64_t>(tls);
  const uint64_t thread_pointer = tls_base + kThreadPointerOffset;
  const uint64_t dtv_address = thread_pointer + kDtvOffset;
  const uint64_t errno_address =
      thread_pointer + kTlsSlotErrno * sizeof(uint64_t);
  const uint64_t identity = tls_base + kPthreadIdentityOffset;
  if (!address_space_.WriteU32(errno_address, 0)) {
    if (error != nullptr) *error = "nativevm: invalid guest TLS block";
    return nullptr;
  }
  const uint32_t tid =
      main ? static_cast<uint32_t>(::getpid()) : next_tid_++;
  if (main && next_tid_ <= tid) next_tid_ = tid + 1;
  if (!address_space_.WriteU64(thread_pointer, dtv_address) ||
      !address_space_.WriteU64(thread_pointer + kTlsSlotThreadId * sizeof(uint64_t),
                               identity) ||
      !address_space_.WriteU64(thread_pointer + kTlsSlotStackGuard * sizeof(uint64_t),
                               0xA5A5A5A5A5A5A5A5ull) ||
      !address_space_.WriteU64(thread_pointer - sizeof(uint64_t),
                               thread_pointer + kDtvOffset) ||
      !address_space_.WriteU64(thread_pointer - 2 * sizeof(uint64_t), 0) ||
      !address_space_.WriteU64(thread_pointer - 3 * sizeof(uint64_t), 0) ||
      !address_space_.WriteU64(dtv_address, 0) ||
      !address_space_.WriteU64(dtv_address + sizeof(uint64_t), 0) ||
      !address_space_.WriteU64(identity, kPthreadIdentityMagic) ||
      !address_space_.WriteU64(identity + 8, tid) ||
      !address_space_.WriteU64(identity + 16, stack_base) ||
      !address_space_.WriteU64(identity + 24, requested_stack_size)) {
    if (error != nullptr) *error = "nativevm: failed to initialize Guest TLS";
    return nullptr;
  }
  auto thread = std::unique_ptr<GuestThread>(new GuestThread(
      tid, main, stack_base, requested_stack_size, thread_pointer,
      errno_address, identity,
      address_space_, external_call_, syscall_handler_, attributes));
  GuestThread* raw = thread.get();
  raw->carrier_id_ = next_carrier_id_++;
  raw->SetJniEnv(reinterpret_cast<uint64_t>(jni_env));
  raw->SetJniAttached(main);
  raw->SetName(main ? "main" : "guest-" + std::to_string(tid));
  raw->cpu().SetBoundaryCheck(boundary_check_);
  raw->cpu().SetFaultHandler(fault_handler_);
  if (!InitializeThreadTls(raw, error)) return nullptr;
  threads_[tid] = std::move(thread);
  return raw;
}

GuestThread* GuestThreadManager::Find(uint32_t tid) {
  std::lock_guard<std::mutex> lock(mutex_);
  auto found = threads_.find(tid);
  return found == threads_.end() ? nullptr : found->second.get();
}

GuestThread* GuestThreadManager::FindByPthread(uint64_t identity) {
  uint64_t magic = 0;
  uint64_t tid = 0;
  if (identity == 0 || !address_space_.ReadU64(identity, &magic) ||
      magic != kPthreadIdentityMagic ||
      !address_space_.ReadU64(identity + 8, &tid) ||
      tid > std::numeric_limits<uint32_t>::max()) {
    return nullptr;
  }
  return Find(static_cast<uint32_t>(tid));
}

std::vector<GuestThread*> GuestThreadManager::SnapshotThreads() {
  std::lock_guard<std::mutex> lock(mutex_);
  std::vector<GuestThread*> threads;
  threads.reserve(threads_.size());
  for (const auto& entry : threads_) threads.push_back(entry.second.get());
  return threads;
}

GuestThread* GuestThreadManager::Current() { return g_current_thread; }
const GuestThread* GuestThreadManager::Current() const { return g_current_thread; }

void GuestThreadManager::SetBoundaryCheck(A64Cpu::BoundaryCheck check) {
  std::lock_guard<std::mutex> lock(mutex_);
  boundary_check_ = std::move(check);
  for (const auto& entry : threads_) {
    entry.second->cpu().SetBoundaryCheck(boundary_check_);
  }
}

void GuestThreadManager::SetFaultHandler(A64Cpu::FaultHandler handler) {
  std::lock_guard<std::mutex> lock(mutex_);
  fault_handler_ = std::move(handler);
  for (const auto& entry : threads_) {
    entry.second->cpu().SetFaultHandler(fault_handler_);
  }
}

GuestThreadResult GuestThreadManager::Run(
    GuestThread* thread, uint64_t pc, const std::vector<uint64_t>& arguments,
    uint64_t max_steps) {
  GuestThreadResult result;
  if (thread == nullptr) {
    result.error = "nativevm: null guest thread";
    return result;
  }
  GuestThread* previous = g_current_thread;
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
      if (result.error.empty()) result.error = std::move(cleanup_error);
    }
  }
  g_current_thread = previous;
  return result;
}

bool GuestThreadManager::Start(GuestThread* thread, uint64_t pc,
                               const std::vector<uint64_t>& arguments,
                               std::string* error) {
  if (thread == nullptr) {
    if (error != nullptr) *error = "nativevm: null guest thread";
    return false;
  }
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (shutting_down_) {
      if (error != nullptr) *error = "nativevm: thread manager is shutting down";
      return false;
    }
    ++active_carriers_;
    std::lock_guard<std::mutex> completion(thread->completion_mutex_);
    if (thread->started_) {
      --active_carriers_;
      if (error != nullptr) *error = "nativevm: guest thread already started";
      return false;
    }
    thread->started_ = true;
  }
  thread->carrier_ = std::thread([this, thread, pc, arguments] {
    GuestThreadResult result = Run(thread, pc, arguments);
    GuestThread* previous = g_current_thread;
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
    {
      std::lock_guard<std::mutex> lock(thread->completion_mutex_);
      thread->result_ = std::move(result);
      thread->completed_ = true;
    }
    thread->completion_cv_.notify_all();
    {
      std::lock_guard<std::mutex> lock(mutex_);
      --active_carriers_;
    }
    carriers_finished_.notify_all();
  });
  return true;
}

void GuestThreadManager::Shutdown() {
  std::vector<GuestThread*> active;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!shutting_down_) shutting_down_ = true;
    for (const auto& entry : threads_) {
      GuestThread* thread = entry.second.get();
      if (thread->started_ && !thread->completed_) active.push_back(thread);
    }
  }
  for (GuestThread* thread : active) {
    thread->asynchronous_cancellation_.store(true, std::memory_order_release);
    thread->cancellation_requested_.store(true, std::memory_order_release);
    futex_table_.Cancel(thread);
  }
  if (!active.empty()) NotifyCancellationWaiters();
  std::unique_lock<std::mutex> lock(mutex_);
  carriers_finished_.wait(lock, [this] { return active_carriers_ == 0; });
}

int GuestThreadManager::Join(uint32_t tid, uint64_t* result,
                             std::string* error) {
  GuestThread* thread = nullptr;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    auto found = threads_.find(tid);
    if (found == threads_.end()) {
      if (error != nullptr) *error = "nativevm: unknown guest tid";
      return ESRCH;
    }
    thread = found->second.get();
  }
  if (thread == g_current_thread) {
    if (error != nullptr) *error = "nativevm: cannot join current guest thread";
    return EDEADLK;
  }
  {
    std::unique_lock<std::mutex> lock(thread->completion_mutex_);
    if (thread->detached_) return EINVAL;
    if (!thread->started_) {
      if (error != nullptr) *error = "nativevm: guest thread was not started";
      return EINVAL;
    }
    GuestThread* caller = Current();
    while (!thread->completed_ &&
           (caller == nullptr || !caller->should_cancel_at_point())) {
      thread->completion_cv_.wait_for(lock, kCancellationPollInterval);
    }
    if (!thread->completed_ && caller != nullptr &&
        caller->should_cancel_at_point()) {
      return ECANCELED;
    }
    if (result != nullptr) {
      *result =
          thread->result_.termination == A64CallTermination::kCancelled
              ? std::numeric_limits<uint64_t>::max()
              : (thread->result_.ok ? thread->result_.value : 0);
    }
  }
  if (thread->carrier_.joinable()) thread->carrier_.join();
  return 0;
}

int GuestThreadManager::Detach(uint32_t tid, std::string* error) {
  std::lock_guard<std::mutex> lock(mutex_);
  auto found = threads_.find(tid);
  if (found == threads_.end()) {
    if (error != nullptr) *error = "nativevm: unknown guest tid";
    return ESRCH;
  }
  GuestThread* thread = found->second.get();
  std::lock_guard<std::mutex> completion(thread->completion_mutex_);
  if (thread->detached_) return EINVAL;
  thread->detached_ = true;
  {
    std::lock_guard<std::mutex> attributes_lock(sync_mutex_);
    thread->attributes_.detach_state = 1;
  }
  if (thread->carrier_.joinable()) thread->carrier_.detach();
  return 0;
}

uint64_t GuestThreadManager::GetSpecific(GuestThread* thread,
                                         uint32_t key) const {
  if (thread == nullptr) return 0;
  auto found = thread->tls_.pthread_specific.find(key);
  return found == thread->tls_.pthread_specific.end() ? 0 : found->second;
}

void GuestThreadManager::SetSpecific(GuestThread* thread, uint32_t key,
                                     uint64_t value) {
  if (thread != nullptr) thread->tls_.pthread_specific[key] = value;
}

uint64_t GuestThreadManager::ErrnoAddress(GuestThread* thread) const {
  return thread == nullptr ? 0 : thread->tls_.errno_address;
}

uint64_t GuestThreadManager::ReserveTlsOffset(uint64_t size,
                                              uint64_t alignment) {
  if (size == 0) return 0;
  if (alignment < 16) alignment = 16;
  if ((alignment & (alignment - 1)) != 0) return 0;
  std::lock_guard<std::mutex> lock(tls_mutex_);
  const uint64_t offset =
      (next_tls_offset_ + alignment - 1) & ~(alignment - 1);
  const uint64_t available = kGuestTlsSize - kThreadPointerOffset;
  if (size > available || offset > available - size) return 0;
  next_tls_offset_ = offset + size;
  return offset;
}

bool GuestThreadManager::InitializeThreadTls(GuestThread* thread,
                                             std::string* error) {
  if (thread == nullptr) return false;
  std::vector<std::pair<uint64_t, GuestTlsModule>> modules;
  {
    std::lock_guard<std::mutex> lock(tls_mutex_);
    modules.reserve(tls_modules_.size());
    for (const auto& entry : tls_modules_) {
      modules.emplace_back(entry.first, entry.second);
    }
  }
  for (const auto& entry : modules) {
    const GuestTlsModule& module = entry.second;
    if (!InitializeThreadTlsModule(thread, module.offset, module.source,
                                   module.filesz, module.memsz, error)) {
      return false;
    }
  }
  return true;
}

bool GuestThreadManager::InitializeThreadTlsModule(
    GuestThread* thread, uint64_t tls_offset, uint64_t source, uint64_t filesz,
    uint64_t memsz, std::string* error) {
  const uint64_t target = thread->tls_.block + tls_offset;
  std::vector<uint8_t> initial(static_cast<size_t>(memsz), 0);
  if (filesz != 0 &&
      !address_space_.Read(source, initial.data(), static_cast<size_t>(filesz))) {
    if (error != nullptr) *error = "nativevm: Guest TLS image fault";
    return false;
  }
  if (!address_space_.Write(target, initial.data(), initial.size())) {
    if (error != nullptr) *error = "nativevm: Guest TLS target fault";
    return false;
  }
  return true;
}

bool GuestThreadManager::RegisterTlsModule(
    uint32_t module_id, uint64_t tls_offset, uint64_t source, uint64_t filesz,
    uint64_t memsz, std::string* error) {
  std::vector<GuestThread*> threads;
  GuestTlsModule module{tls_offset, source, filesz, memsz};
  {
    std::lock_guard<std::mutex> threads_lock(mutex_);
    threads.reserve(threads_.size());
    for (const auto& entry : threads_) threads.push_back(entry.second.get());
    std::lock_guard<std::mutex> tls_lock(tls_mutex_);
    tls_modules_[module_id] = module;
  }
  for (GuestThread* thread : threads) {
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

uint64_t GuestThreadManager::TlsGetAddr(GuestThread* thread,
                                        uint32_t module_id,
                                        uint64_t offset) const {
  if (thread == nullptr) return 0;
  std::lock_guard<std::mutex> lock(tls_mutex_);
  auto module = tls_modules_.find(module_id);
  if (module == tls_modules_.end() || offset >= module->second.memsz) {
    return 0;
  }
  return thread->tls_.block + module->second.offset + offset;
}

namespace {

template <typename Mutate>
int UpdateThreadAttributes(
    std::map<uint64_t, GuestThreadAttributes>& attributes, uint64_t address,
    Mutate&& mutate) {
  if (address == 0) return EINVAL;
  auto found = attributes.find(address);
  if (found == attributes.end()) return EINVAL;
  return mutate(found->second);
}

template <typename Read>
int ReadThreadAttributes(
    const std::map<uint64_t, GuestThreadAttributes>& attributes,
    uint64_t address, Read&& read) {
  if (address == 0) return EINVAL;
  auto found = attributes.find(address);
  if (found == attributes.end()) return EINVAL;
  return read(found->second);
}

}  // namespace

bool GuestThreadManager::WriteThreadAttributes(
    uint64_t address, const GuestThreadAttributes& attributes) {
  const uint32_t flags =
      (attributes.detach_state != 0 ? 1u : 0u) |
      (attributes.inherit_sched != 0 ? 2u : 0u);
  return address_space_.WriteU32(address, flags) &&
         address_space_.WriteU64(address + 8, attributes.stack_base) &&
         address_space_.WriteU64(address + 16, attributes.stack_size) &&
         address_space_.WriteU64(address + 24, attributes.guard_size) &&
         address_space_.WriteU32(address + 32,
                                 static_cast<uint32_t>(attributes.sched_policy)) &&
         address_space_.WriteU32(address + 36,
                                 static_cast<uint32_t>(attributes.sched_priority)) &&
         address_space_.WriteU32(address + 40,
                                 static_cast<uint32_t>(attributes.inherit_sched)) &&
         address_space_.WriteU32(address + 44,
                                 static_cast<uint32_t>(attributes.scope));
}

int GuestThreadManager::ThreadAttrInit(uint64_t address) {
  if (address == 0) return EINVAL;
  GuestThreadAttributes attributes;
  attributes.affinity[0] = 0xff;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  thread_attributes_[address] = attributes;
  return WriteThreadAttributes(address, attributes) ? 0 : EFAULT;
}

int GuestThreadManager::ThreadAttrDestroy(uint64_t address) {
  std::lock_guard<std::mutex> lock(sync_mutex_);
  thread_attributes_.erase(address);
  std::array<uint8_t, 56> poisoned;
  poisoned.fill(0x42);
  return address_space_.Write(address, poisoned.data(), poisoned.size()) ? 0
                                                                        : EFAULT;
}

int GuestThreadManager::ThreadAttrSetDetachState(uint64_t address, int state) {
  if (state != 0 && state != 1) return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  const int status = UpdateThreadAttributes(
      thread_attributes_, address,
      [&](GuestThreadAttributes& attributes) {
        attributes.detach_state = state;
        return 0;
      });
  if (status == 0) {
    WriteThreadAttributes(address, thread_attributes_[address]);
  }
  return status;
}

int GuestThreadManager::ThreadAttrGetDetachState(uint64_t address,
                                                 int* state) const {
  if (state == nullptr) return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  return ReadThreadAttributes(
      thread_attributes_, address,
      [&](const GuestThreadAttributes& attributes) {
        *state = attributes.detach_state;
        return 0;
      });
}

int GuestThreadManager::ThreadAttrSetStackSize(uint64_t address,
                                               uint64_t size) {
  if (size < kThreadStackMinimum) return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  const int status = UpdateThreadAttributes(
      thread_attributes_, address,
      [&](GuestThreadAttributes& attributes) {
        attributes.stack_base = 0;
        attributes.stack_size = size;
        return 0;
      });
  if (status == 0) {
    WriteThreadAttributes(address, thread_attributes_[address]);
  }
  return status;
}

int GuestThreadManager::ThreadAttrGetStackSize(uint64_t address,
                                               uint64_t* size) const {
  if (size == nullptr) return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  return ReadThreadAttributes(
      thread_attributes_, address,
      [&](const GuestThreadAttributes& attributes) {
        *size = attributes.stack_size;
        return 0;
      });
}

int GuestThreadManager::ThreadAttrSetStack(uint64_t address,
                                           uint64_t stack_base,
                                           uint64_t stack_size) {
  if (stack_base == 0 || stack_size < kThreadStackMinimum) return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  const int status = UpdateThreadAttributes(
      thread_attributes_, address,
      [&](GuestThreadAttributes& attributes) {
        attributes.stack_base = stack_base;
        attributes.stack_size = stack_size;
        return 0;
      });
  if (status == 0) {
    WriteThreadAttributes(address, thread_attributes_[address]);
  }
  return status;
}

int GuestThreadManager::ThreadAttrGetStack(uint64_t address,
                                           uint64_t* stack_base,
                                           uint64_t* stack_size) const {
  if (stack_base == nullptr || stack_size == nullptr) return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  return ReadThreadAttributes(
      thread_attributes_, address,
      [&](const GuestThreadAttributes& attributes) {
        *stack_base = attributes.stack_base;
        *stack_size = attributes.stack_size;
        return 0;
      });
}

int GuestThreadManager::ThreadAttrSetGuardSize(uint64_t address,
                                               uint64_t size) {
  std::lock_guard<std::mutex> lock(sync_mutex_);
  const int status = UpdateThreadAttributes(
      thread_attributes_, address,
      [&](GuestThreadAttributes& attributes) {
        attributes.guard_size = size;
        return 0;
      });
  if (status == 0) {
    WriteThreadAttributes(address, thread_attributes_[address]);
  }
  return status;
}

int GuestThreadManager::ThreadAttrGetGuardSize(uint64_t address,
                                               uint64_t* size) const {
  if (size == nullptr) return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  return ReadThreadAttributes(
      thread_attributes_, address,
      [&](const GuestThreadAttributes& attributes) {
        *size = attributes.guard_size;
        return 0;
      });
}

int GuestThreadManager::ThreadAttrSetSchedPolicy(uint64_t address,
                                                 int policy) {
  std::lock_guard<std::mutex> lock(sync_mutex_);
  const int status = UpdateThreadAttributes(
      thread_attributes_, address,
      [&](GuestThreadAttributes& attributes) {
        attributes.sched_policy = policy;
        return 0;
      });
  if (status == 0) {
    WriteThreadAttributes(address, thread_attributes_[address]);
  }
  return status;
}

int GuestThreadManager::ThreadAttrGetSchedPolicy(uint64_t address,
                                                 int* policy) const {
  if (policy == nullptr) return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  return ReadThreadAttributes(
      thread_attributes_, address,
      [&](const GuestThreadAttributes& attributes) {
        *policy = attributes.sched_policy;
        return 0;
      });
}

int GuestThreadManager::ThreadAttrSetSchedPriority(uint64_t address,
                                                   int priority) {
  if (priority < 0) return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  const int status = UpdateThreadAttributes(
      thread_attributes_, address,
      [&](GuestThreadAttributes& attributes) {
        attributes.sched_priority = priority;
        return 0;
      });
  if (status == 0) {
    WriteThreadAttributes(address, thread_attributes_[address]);
  }
  return status;
}

int GuestThreadManager::ThreadAttrGetSchedPriority(uint64_t address,
                                                   int* priority) const {
  if (priority == nullptr) return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  return ReadThreadAttributes(
      thread_attributes_, address,
      [&](const GuestThreadAttributes& attributes) {
        *priority = attributes.sched_priority;
        return 0;
      });
}

int GuestThreadManager::ThreadAttrSetInheritSched(uint64_t address,
                                                  int inherit) {
  if (inherit != 0 && inherit != 1) return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  const int status = UpdateThreadAttributes(
      thread_attributes_, address,
      [&](GuestThreadAttributes& attributes) {
        attributes.inherit_sched = inherit;
        return 0;
      });
  if (status == 0) {
    WriteThreadAttributes(address, thread_attributes_[address]);
  }
  return status;
}

int GuestThreadManager::ThreadAttrGetInheritSched(uint64_t address,
                                                  int* inherit) const {
  if (inherit == nullptr) return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  return ReadThreadAttributes(
      thread_attributes_, address,
      [&](const GuestThreadAttributes& attributes) {
        *inherit = attributes.inherit_sched;
        return 0;
      });
}

int GuestThreadManager::ThreadAttrSetScope(uint64_t address, int scope) {
  if (scope == 1) return ENOTSUP;
  if (scope != 0) return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  const int status = UpdateThreadAttributes(
      thread_attributes_, address,
      [&](GuestThreadAttributes& attributes) {
        attributes.scope = scope;
        return 0;
      });
  if (status == 0) {
    WriteThreadAttributes(address, thread_attributes_[address]);
  }
  return status;
}

int GuestThreadManager::ThreadAttrGetScope(uint64_t address,
                                           int* scope) const {
  if (scope == nullptr) return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  return ReadThreadAttributes(
      thread_attributes_, address,
      [&](const GuestThreadAttributes& attributes) {
        *scope = attributes.scope;
        return 0;
      });
}

int GuestThreadManager::GetThreadAttributes(
    GuestThread* thread, GuestThreadAttributes* attributes) const {
  if (thread == nullptr) return ESRCH;
  if (attributes == nullptr) return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  *attributes = thread->attributes_;
  return 0;
}

int GuestThreadManager::SetThreadName(GuestThread* thread,
                                      const std::string& name) {
  if (thread == nullptr) return ESRCH;
  if (name.size() >= kThreadNameMax) return ERANGE;
  thread->SetName(name);
  return 0;
}

int GuestThreadManager::GetThreadName(GuestThread* thread,
                                      std::string* name) const {
  if (thread == nullptr) return ESRCH;
  if (name == nullptr) return EINVAL;
  *name = thread->name();
  return 0;
}

int GuestThreadManager::SetThreadSchedParam(GuestThread* thread, int policy,
                                            int priority) {
  if (thread == nullptr) return ESRCH;
  if (priority < 0) return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  thread->attributes_.sched_policy = policy;
  thread->attributes_.sched_priority = priority;
  return 0;
}

int GuestThreadManager::GetThreadSchedParam(GuestThread* thread, int* policy,
                                            int* priority) const {
  if (thread == nullptr) return ESRCH;
  if (policy == nullptr || priority == nullptr) return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  *policy = thread->attributes_.sched_policy;
  *priority = thread->attributes_.sched_priority;
  return 0;
}

int GuestThreadManager::SetThreadAffinity(GuestThread* thread,
                                          const void* mask, size_t size) {
  if (thread == nullptr) return ESRCH;
  if (mask == nullptr || size < kGuestCpuSetSize) return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  std::memcpy(thread->attributes_.affinity.data(), mask, kGuestCpuSetSize);
  return 0;
}

int GuestThreadManager::GetThreadAffinity(GuestThread* thread, void* mask,
                                          size_t size) const {
  if (thread == nullptr) return ESRCH;
  if (mask == nullptr || size < kGuestCpuSetSize) return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  std::memcpy(mask, thread->attributes_.affinity.data(), kGuestCpuSetSize);
  return 0;
}

int GuestThreadManager::Cancel(GuestThread* thread) {
  if (thread == nullptr) return ESRCH;
  thread->cancellation_requested_.store(true, std::memory_order_release);
  thread->completion_cv_.notify_all();
  futex_table_.Cancel(thread);
  NotifyCancellationWaiters();
  return 0;
}

int GuestThreadManager::TestCancel(GuestThread* thread) const {
  return thread != nullptr && thread->should_cancel_at_point() ? ECANCELED : 0;
}

int GuestThreadManager::SetCancelState(GuestThread* thread, int state,
                                       int* old_state) {
  if (thread == nullptr) return ESRCH;
  if (state != kCancelEnable && state != kCancelDisable) return EINVAL;
  if (old_state != nullptr) {
    *old_state = thread->cancellation_enabled() ? kCancelEnable : kCancelDisable;
  }
  thread->cancellation_enabled_.store(state == kCancelEnable,
                                      std::memory_order_release);
  return 0;
}

int GuestThreadManager::SetCancelType(GuestThread* thread, int type,
                                      int* old_type) {
  if (thread == nullptr) return ESRCH;
  if (type != kCancelDeferred && type != kCancelAsynchronous) return EINVAL;
  if (old_type != nullptr) {
    *old_type = thread->asynchronous_cancellation() ? kCancelAsynchronous
                                                    : kCancelDeferred;
  }
  thread->asynchronous_cancellation_.store(type == kCancelAsynchronous,
                                           std::memory_order_release);
  return 0;
}

int GuestThreadManager::PushCleanup(GuestThread* thread, uint64_t node,
                                    uint64_t routine, uint64_t argument) {
  if (thread == nullptr) return ESRCH;
  if (node == 0 || routine == 0) return EINVAL;
  uint64_t previous = 0;
  {
    std::lock_guard<std::mutex> lock(thread->cleanup_mutex_);
    if (!thread->cleanup_handlers_.empty()) {
      previous = thread->cleanup_handlers_.back().node;
    }
  }
  if (!address_space_.WriteU64(node, previous) ||
      !address_space_.WriteU64(node + 8, routine) ||
      !address_space_.WriteU64(node + 16, argument)) {
    return EFAULT;
  }
  std::lock_guard<std::mutex> lock(thread->cleanup_mutex_);
  thread->cleanup_handlers_.push_back({node, routine, argument});
  return 0;
}

int GuestThreadManager::PopCleanup(GuestThread* thread, uint64_t node,
                                   bool execute, A64Cpu& cpu,
                                   std::string* error) {
  if (thread == nullptr) return ESRCH;
  GuestCleanupHandler handler;
  {
    std::lock_guard<std::mutex> lock(thread->cleanup_mutex_);
    if (thread->cleanup_handlers_.empty() ||
        thread->cleanup_handlers_.back().node != node) {
      return EINVAL;
    }
    handler = thread->cleanup_handlers_.back();
    thread->cleanup_handlers_.pop_back();
  }
  if (!execute) return 0;
  A64CallResult result = cpu.CallNested(handler.routine, {handler.argument});
  if (!result.ok) {
    if (error != nullptr) *error = result.error;
    return EINVAL;
  }
  return 0;
}

bool GuestThreadManager::RunCleanupHandlers(GuestThread* thread, A64Cpu& cpu,
                                            std::string* error) {
  if (thread == nullptr) return false;
  const bool cancellation_was_enabled = thread->cancellation_enabled();
  thread->cancellation_enabled_.store(false, std::memory_order_release);
  for (;;) {
    GuestCleanupHandler handler;
    {
      std::lock_guard<std::mutex> lock(thread->cleanup_mutex_);
      if (thread->cleanup_handlers_.empty()) break;
      handler = thread->cleanup_handlers_.back();
      thread->cleanup_handlers_.pop_back();
    }
    A64CallResult result = cpu.CallNested(handler.routine, {handler.argument});
    if (!result.ok) {
      thread->cancellation_enabled_.store(cancellation_was_enabled,
                                          std::memory_order_release);
      if (error != nullptr) *error = result.error;
      return false;
    }
  }
  thread->cancellation_enabled_.store(cancellation_was_enabled,
                                      std::memory_order_release);
  return true;
}

int GuestThreadManager::MutexAttrInit(uint64_t address) {
  if (address == 0) return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  mutex_attributes_[address] = GuestMutexAttributes{};
  return 0;
}

int GuestThreadManager::MutexAttrDestroy(uint64_t address) {
  std::lock_guard<std::mutex> lock(sync_mutex_);
  mutex_attributes_.erase(address);
  return 0;
}

int GuestThreadManager::MutexAttrSetType(uint64_t address, int type) {
  if (type < 0 || type > 2) return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  auto found = mutex_attributes_.find(address);
  if (found == mutex_attributes_.end()) return EINVAL;
  found->second.type = type;
  return 0;
}

int GuestThreadManager::MutexAttrGetType(uint64_t address, int* type) const {
  if (type == nullptr) return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  auto found = mutex_attributes_.find(address);
  if (found == mutex_attributes_.end()) return EINVAL;
  *type = found->second.type;
  return 0;
}

int GuestThreadManager::MutexAttrSetProtocol(uint64_t address, int protocol) {
  if (protocol != 0 && protocol != 1) return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  auto found = mutex_attributes_.find(address);
  if (found == mutex_attributes_.end()) return EINVAL;
  found->second.protocol = protocol;
  return 0;
}

int GuestThreadManager::MutexAttrGetProtocol(uint64_t address,
                                             int* protocol) const {
  if (protocol == nullptr) return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  auto found = mutex_attributes_.find(address);
  if (found == mutex_attributes_.end()) return EINVAL;
  *protocol = found->second.protocol;
  return 0;
}

int GuestThreadManager::MutexAttrSetPshared(uint64_t address, int pshared) {
  if (pshared != 0 && pshared != 1) return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  auto found = mutex_attributes_.find(address);
  if (found == mutex_attributes_.end()) return EINVAL;
  found->second.pshared = pshared;
  return 0;
}

int GuestThreadManager::MutexAttrGetPshared(uint64_t address,
                                            int* pshared) const {
  if (pshared == nullptr) return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  auto found = mutex_attributes_.find(address);
  if (found == mutex_attributes_.end()) return EINVAL;
  *pshared = found->second.pshared;
  return 0;
}

int GuestThreadManager::MutexInit(uint64_t address, int type, bool robust,
                                  int protocol) {
  if (address == 0) return EINVAL;
  auto state = std::make_shared<GuestMutexState>();
  state->type = type;
  state->protocol = protocol;
  state->robust = robust;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  mutexes_[address] = std::move(state);
  return 0;
}

int GuestThreadManager::MutexDestroy(uint64_t address) {
  std::shared_ptr<GuestMutexState> state;
  {
    std::lock_guard<std::mutex> lock(sync_mutex_);
    auto found = mutexes_.find(address);
    if (found == mutexes_.end()) return 0;
    state = found->second;
  }
  if (!state->native.try_lock()) return EBUSY;
  if (state->owner_tid != 0) {
    state->native.unlock();
    return EBUSY;
  }
  state->native.unlock();
  std::lock_guard<std::mutex> lock(sync_mutex_);
  mutexes_.erase(address);
  return 0;
}

int GuestThreadManager::AcquireMutex(
    uint64_t address, GuestThread* thread,
    std::chrono::system_clock::time_point deadline, bool timed,
    bool nonblocking) {
  if (address == 0 || thread == nullptr) return EINVAL;
  std::shared_ptr<GuestMutexState> state;
  {
    std::lock_guard<std::mutex> lock(sync_mutex_);
    auto& entry = mutexes_[address];
    if (!entry) entry = std::make_shared<GuestMutexState>();
    state = entry;
  }
  for (;;) {
    if (thread->should_cancel_at_point()) return ECANCELED;
    if (state->not_recoverable) return ENOTRECOVERABLE;
    bool acquired = false;
    if (nonblocking) {
      acquired = state->native.try_lock();
    } else if (timed) {
      acquired = state->native.try_lock_until(
          std::min(deadline, std::chrono::system_clock::now() +
                                 kCancellationPollInterval));
    } else {
      acquired = state->native.try_lock_for(kCancellationPollInterval);
    }
    if (!acquired) {
      if (nonblocking) return EBUSY;
      if (timed && std::chrono::system_clock::now() >= deadline) {
        return ETIMEDOUT;
      }
      continue;
    }
    if (state->not_recoverable) {
      state->native.unlock();
      return ENOTRECOVERABLE;
    }
    if (state->owner_tid == thread->tid() && state->type != 1) {
      state->native.unlock();
      return nonblocking ? EBUSY : EDEADLK;
    }
    if (state->owner_tid == thread->tid()) {
      ++state->depth;
    } else {
      state->owner_tid = thread->tid();
      state->depth = 1;
    }
    return state->inconsistent ? EOWNERDEAD : 0;
  }
}

int GuestThreadManager::MutexLock(uint64_t address, GuestThread* thread) {
  return AcquireMutex(address, thread,
                      std::chrono::system_clock::time_point::max(), false,
                      false);
}

int GuestThreadManager::MutexTryLock(uint64_t address, GuestThread* thread) {
  return AcquireMutex(address, thread,
                      std::chrono::system_clock::time_point::max(), false, true);
}

int GuestThreadManager::MutexTimedLock(
    uint64_t address, GuestThread* thread,
    std::chrono::system_clock::time_point deadline) {
  return AcquireMutex(address, thread, deadline, true, false);
}

int GuestThreadManager::MutexUnlock(uint64_t address, GuestThread* thread) {
  std::shared_ptr<GuestMutexState> state;
  {
    std::lock_guard<std::mutex> lock(sync_mutex_);
    auto found = mutexes_.find(address);
    if (found == mutexes_.end() || thread == nullptr) return EPERM;
    state = found->second;
  }
  if (state->owner_tid != thread->tid() || state->depth == 0) return EPERM;
  --state->depth;
  const bool needs_recovery_check =
      state->depth == 0 && state->inconsistent && state->robust;
  if (state->depth == 0) {
    state->owner_tid = 0;
    if (needs_recovery_check) {
      state->inconsistent = false;
      state->not_recoverable = true;
    }
  }
  state->native.unlock();
  return needs_recovery_check ? ENOTRECOVERABLE : 0;
}

int GuestThreadManager::MutexConsistent(uint64_t address,
                                        GuestThread* thread) {
  std::shared_ptr<GuestMutexState> state;
  {
    std::lock_guard<std::mutex> lock(sync_mutex_);
    auto found = mutexes_.find(address);
    if (found == mutexes_.end() || thread == nullptr) return EINVAL;
    state = found->second;
  }
  if (state->owner_tid != thread->tid() || !state->inconsistent) {
    return EPERM;
  }
  state->inconsistent = false;
  return 0;
}

void GuestThreadManager::ReleaseThreadResources(GuestThread* thread) {
  if (thread == nullptr) return;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  for (auto& entry : mutexes_) {
    GuestMutexState& state = *entry.second;
    if (state.owner_tid != thread->tid()) continue;
    const unsigned depth = state.depth;
    state.owner_tid = 0;
    state.depth = 0;
    if (state.robust) {
      state.inconsistent = true;
    }
    for (unsigned i = 0; i < depth; ++i) state.native.unlock();
  }
}

int GuestThreadManager::SpinInit(uint64_t address) {
  if (address == 0) return EINVAL;
  auto state = std::make_shared<GuestSpinState>();
  std::lock_guard<std::mutex> lock(sync_mutex_);
  spinlocks_[address] = std::move(state);
  return 0;
}

int GuestThreadManager::SpinDestroy(uint64_t address) {
  std::lock_guard<std::mutex> lock(sync_mutex_);
  auto found = spinlocks_.find(address);
  if (found == spinlocks_.end()) return 0;
  if (found->second->locked.test(std::memory_order_acquire)) return EBUSY;
  spinlocks_.erase(found);
  return 0;
}

int GuestThreadManager::SpinLock(uint64_t address) {
  if (address == 0) return EINVAL;
  std::shared_ptr<GuestSpinState> state;
  {
    std::lock_guard<std::mutex> lock(sync_mutex_);
    auto& entry = spinlocks_[address];
    if (!entry) entry = std::make_shared<GuestSpinState>();
    state = entry;
  }
  while (state->locked.test_and_set(std::memory_order_acquire)) {
    std::this_thread::yield();
  }
  return 0;
}

int GuestThreadManager::SpinTryLock(uint64_t address) {
  if (address == 0) return EINVAL;
  std::shared_ptr<GuestSpinState> state;
  {
    std::lock_guard<std::mutex> lock(sync_mutex_);
    auto& entry = spinlocks_[address];
    if (!entry) entry = std::make_shared<GuestSpinState>();
    state = entry;
  }
  return state->locked.test_and_set(std::memory_order_acquire) ? EBUSY : 0;
}

int GuestThreadManager::SpinUnlock(uint64_t address) {
  std::shared_ptr<GuestSpinState> state;
  {
    std::lock_guard<std::mutex> lock(sync_mutex_);
    auto found = spinlocks_.find(address);
    if (found == spinlocks_.end()) return EINVAL;
    state = found->second;
  }
  if (!state->locked.test(std::memory_order_relaxed)) return EPERM;
  state->locked.clear(std::memory_order_release);
  return 0;
}

int GuestThreadManager::CondInit(uint64_t address) {
  return CondInit(address, 0);
}

int GuestThreadManager::CondInit(uint64_t address, int clock_id) {
  if (address == 0) return EINVAL;
  if (clock_id != 0 && clock_id != 1) return EINVAL;
  auto state = std::make_shared<GuestCondState>();
  state->clock_id = clock_id;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  conditions_[address] = std::move(state);
  return 0;
}

int GuestThreadManager::CondDestroy(uint64_t address) {
  std::lock_guard<std::mutex> lock(sync_mutex_);
  conditions_.erase(address);
  return 0;
}

int GuestThreadManager::CondGetClock(uint64_t address, int* clock_id) const {
  if (clock_id == nullptr) return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  auto found = conditions_.find(address);
  if (found == conditions_.end()) return EINVAL;
  *clock_id = found->second->clock_id;
  return 0;
}

int GuestThreadManager::CondAttrInit(uint64_t address) {
  if (address == 0) return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  condition_attributes_[address] = GuestCondAttributes{};
  return 0;
}

int GuestThreadManager::CondAttrDestroy(uint64_t address) {
  std::lock_guard<std::mutex> lock(sync_mutex_);
  condition_attributes_.erase(address);
  return 0;
}

int GuestThreadManager::CondAttrSetClock(uint64_t address, int clock_id) {
  if (clock_id != 0 && clock_id != 1) return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  auto found = condition_attributes_.find(address);
  if (found == condition_attributes_.end()) return EINVAL;
  found->second.clock_id = clock_id;
  return 0;
}

int GuestThreadManager::CondAttrGetClock(uint64_t address,
                                         int* clock_id) const {
  if (clock_id == nullptr) return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  auto found = condition_attributes_.find(address);
  if (found == condition_attributes_.end()) return EINVAL;
  *clock_id = found->second.clock_id;
  return 0;
}

int GuestThreadManager::CondAttrSetPshared(uint64_t address, int pshared) {
  if (pshared != 0 && pshared != 1) return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  auto found = condition_attributes_.find(address);
  if (found == condition_attributes_.end()) return EINVAL;
  found->second.pshared = pshared;
  return 0;
}

int GuestThreadManager::CondAttrGetPshared(uint64_t address,
                                           int* pshared) const {
  if (pshared == nullptr) return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  auto found = condition_attributes_.find(address);
  if (found == condition_attributes_.end()) return EINVAL;
  *pshared = found->second.pshared;
  return 0;
}

int GuestThreadManager::CondWait(uint64_t cond, uint64_t mutex_address,
                                 GuestThread* thread) {
  if (thread == nullptr) return EINVAL;
  std::shared_ptr<GuestCondState> condition;
  std::shared_ptr<GuestMutexState> mutex;
  {
    std::lock_guard<std::mutex> lock(sync_mutex_);
    auto& cond_entry = conditions_[cond];
    if (!cond_entry) cond_entry = std::make_shared<GuestCondState>();
    condition = cond_entry;
    auto mutex_entry = mutexes_.find(mutex_address);
    if (mutex_entry == mutexes_.end()) return EINVAL;
    mutex = mutex_entry->second;
  }
  if (mutex->owner_tid != thread->tid() || mutex->depth != 1) return EPERM;
  std::unique_lock<std::recursive_timed_mutex> lock(mutex->native, std::adopt_lock);
  const uint64_t generation =
      condition->generation.load(std::memory_order_acquire);
  mutex->owner_tid = 0;
  mutex->depth = 0;
  condition->native.wait(lock, [&] {
    return condition->generation.load(std::memory_order_acquire) != generation ||
           thread->should_cancel_at_point();
  });
  if (thread->should_cancel_at_point()) {
    lock.unlock();
    return ECANCELED;
  }
  mutex->owner_tid = thread->tid();
  mutex->depth = 1;
  lock.release();
  return 0;
}

int GuestThreadManager::CondTimedWait(
    uint64_t cond, uint64_t mutex_address, GuestThread* thread,
    std::chrono::system_clock::time_point deadline) {
  if (thread == nullptr) return EINVAL;
  std::shared_ptr<GuestCondState> condition;
  std::shared_ptr<GuestMutexState> mutex;
  {
    std::lock_guard<std::mutex> lock(sync_mutex_);
    auto& cond_entry = conditions_[cond];
    if (!cond_entry) cond_entry = std::make_shared<GuestCondState>();
    condition = cond_entry;
    auto mutex_entry = mutexes_.find(mutex_address);
    if (mutex_entry == mutexes_.end()) return EINVAL;
    mutex = mutex_entry->second;
  }
  if (mutex->owner_tid != thread->tid() || mutex->depth != 1) return EPERM;
  std::unique_lock<std::recursive_timed_mutex> lock(mutex->native, std::adopt_lock);
  const uint64_t generation =
      condition->generation.load(std::memory_order_acquire);
  mutex->owner_tid = 0;
  mutex->depth = 0;
  const bool completed = condition->native.wait_until(
      lock, deadline, [&] {
        return condition->generation.load(std::memory_order_acquire) !=
                   generation ||
               thread->should_cancel_at_point();
      });
  if (thread->should_cancel_at_point()) {
    lock.unlock();
    return ECANCELED;
  }
  mutex->owner_tid = thread->tid();
  mutex->depth = 1;
  lock.release();
  return completed &&
                 condition->generation.load(std::memory_order_acquire) !=
                     generation
             ? 0
             : ETIMEDOUT;
}

int GuestThreadManager::CondSignal(uint64_t address) {
  std::shared_ptr<GuestCondState> state;
  {
    std::lock_guard<std::mutex> lock(sync_mutex_);
    auto found = conditions_.find(address);
    if (found == conditions_.end()) return 0;
    state = found->second;
  }
  state->generation.fetch_add(1, std::memory_order_acq_rel);
  state->native.notify_one();
  return 0;
}

int GuestThreadManager::CondBroadcast(uint64_t address) {
  std::shared_ptr<GuestCondState> state;
  {
    std::lock_guard<std::mutex> lock(sync_mutex_);
    auto found = conditions_.find(address);
    if (found == conditions_.end()) return 0;
    state = found->second;
  }
  state->generation.fetch_add(1, std::memory_order_acq_rel);
  state->native.notify_all();
  return 0;
}

int GuestThreadManager::RwLockInit(uint64_t address) {
  if (address == 0) return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  rwlocks_[address] = std::make_shared<GuestRwLockState>();
  return 0;
}

int GuestThreadManager::RwLockDestroy(uint64_t address) {
  std::lock_guard<std::mutex> lock(sync_mutex_);
  auto found = rwlocks_.find(address);
  if (found == rwlocks_.end()) return 0;
  std::lock_guard<std::mutex> state_lock(found->second->gate);
  if (found->second->readers != 0 || found->second->writer_tid != 0) return EBUSY;
  rwlocks_.erase(found);
  return 0;
}

int GuestThreadManager::RwLockReadLock(uint64_t address, GuestThread* thread) {
  if (thread == nullptr) return EINVAL;
  std::shared_ptr<GuestRwLockState> state;
  {
    std::lock_guard<std::mutex> lock(sync_mutex_);
    auto& entry = rwlocks_[address];
    if (!entry) entry = std::make_shared<GuestRwLockState>();
    state = entry;
  }
  std::unique_lock<std::mutex> lock(state->gate);
  if (thread->should_cancel_at_point()) return ECANCELED;
  if (state->writer_tid == thread->tid()) return EDEADLK;
  state->changed.wait(lock, [&] {
    return state->writer_tid == 0 || thread->should_cancel_at_point();
  });
  if (thread->should_cancel_at_point()) return ECANCELED;
  ++state->readers;
  return 0;
}

int GuestThreadManager::RwLockTimedReadLock(
    uint64_t address, GuestThread* thread,
    std::chrono::system_clock::time_point deadline) {
  if (thread == nullptr) return EINVAL;
  std::shared_ptr<GuestRwLockState> state;
  {
    std::lock_guard<std::mutex> lock(sync_mutex_);
    auto& entry = rwlocks_[address];
    if (!entry) entry = std::make_shared<GuestRwLockState>();
    state = entry;
  }
  std::unique_lock<std::mutex> lock(state->gate);
  if (thread->should_cancel_at_point()) return ECANCELED;
  if (state->writer_tid == thread->tid()) return EDEADLK;
  while (state->writer_tid != 0) {
    if (thread->should_cancel_at_point()) return ECANCELED;
    if (state->changed.wait_until(lock, deadline) ==
            std::cv_status::timeout &&
        state->writer_tid != 0) {
      return ETIMEDOUT;
    }
  }
  ++state->readers;
  return 0;
}

int GuestThreadManager::RwLockTryReadLock(uint64_t address,
                                          GuestThread* thread) {
  if (thread == nullptr) return EINVAL;
  std::shared_ptr<GuestRwLockState> state;
  {
    std::lock_guard<std::mutex> lock(sync_mutex_);
    auto& entry = rwlocks_[address];
    if (!entry) entry = std::make_shared<GuestRwLockState>();
    state = entry;
  }
  std::lock_guard<std::mutex> lock(state->gate);
  if (state->writer_tid == thread->tid()) return EDEADLK;
  if (state->writer_tid != 0) return EBUSY;
  ++state->readers;
  return 0;
}

int GuestThreadManager::RwLockWriteLock(uint64_t address, GuestThread* thread) {
  if (thread == nullptr) return EINVAL;
  std::shared_ptr<GuestRwLockState> state;
  {
    std::lock_guard<std::mutex> lock(sync_mutex_);
    auto& entry = rwlocks_[address];
    if (!entry) entry = std::make_shared<GuestRwLockState>();
    state = entry;
  }
  std::unique_lock<std::mutex> lock(state->gate);
  if (thread->should_cancel_at_point()) return ECANCELED;
  if (state->writer_tid == thread->tid()) return EDEADLK;
  state->changed.wait(lock, [&] {
    return (state->writer_tid == 0 && state->readers == 0) ||
           thread->should_cancel_at_point();
  });
  if (thread->should_cancel_at_point()) return ECANCELED;
  state->writer_tid = thread->tid();
  return 0;
}

int GuestThreadManager::RwLockTimedWriteLock(
    uint64_t address, GuestThread* thread,
    std::chrono::system_clock::time_point deadline) {
  if (thread == nullptr) return EINVAL;
  std::shared_ptr<GuestRwLockState> state;
  {
    std::lock_guard<std::mutex> lock(sync_mutex_);
    auto& entry = rwlocks_[address];
    if (!entry) entry = std::make_shared<GuestRwLockState>();
    state = entry;
  }
  std::unique_lock<std::mutex> lock(state->gate);
  if (thread->should_cancel_at_point()) return ECANCELED;
  if (state->writer_tid == thread->tid()) return EDEADLK;
  while (state->writer_tid != 0 || state->readers != 0) {
    if (thread->should_cancel_at_point()) return ECANCELED;
    if (state->changed.wait_until(lock, deadline) ==
            std::cv_status::timeout &&
        (state->writer_tid != 0 || state->readers != 0)) {
      return ETIMEDOUT;
    }
  }
  state->writer_tid = thread->tid();
  return 0;
}

int GuestThreadManager::RwLockTryWriteLock(uint64_t address,
                                           GuestThread* thread) {
  if (thread == nullptr) return EINVAL;
  std::shared_ptr<GuestRwLockState> state;
  {
    std::lock_guard<std::mutex> lock(sync_mutex_);
    auto& entry = rwlocks_[address];
    if (!entry) entry = std::make_shared<GuestRwLockState>();
    state = entry;
  }
  std::lock_guard<std::mutex> lock(state->gate);
  if (state->writer_tid == thread->tid()) return EDEADLK;
  if (state->writer_tid != 0 || state->readers != 0) return EBUSY;
  state->writer_tid = thread->tid();
  return 0;
}

int GuestThreadManager::RwLockUnlock(uint64_t address, GuestThread* thread) {
  if (thread == nullptr) return EINVAL;
  std::shared_ptr<GuestRwLockState> state;
  {
    std::lock_guard<std::mutex> lock(sync_mutex_);
    auto found = rwlocks_.find(address);
    if (found == rwlocks_.end()) return EPERM;
    state = found->second;
  }
  std::lock_guard<std::mutex> lock(state->gate);
  if (state->writer_tid == thread->tid()) {
    state->writer_tid = 0;
    state->changed.notify_all();
    return 0;
  }
  if (state->readers == 0) return EPERM;
  --state->readers;
  if (state->readers == 0) state->changed.notify_all();
  return 0;
}

int GuestThreadManager::RwLockAttrInit(uint64_t address) {
  if (address == 0) return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  rwlock_attributes_[address] = GuestRwLockAttributes{};
  return 0;
}

int GuestThreadManager::RwLockAttrDestroy(uint64_t address) {
  std::lock_guard<std::mutex> lock(sync_mutex_);
  rwlock_attributes_.erase(address);
  return 0;
}

int GuestThreadManager::RwLockAttrSetPshared(uint64_t address, int pshared) {
  if (pshared != 0 && pshared != 1) return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  auto found = rwlock_attributes_.find(address);
  if (found == rwlock_attributes_.end()) return EINVAL;
  found->second.pshared = pshared;
  return 0;
}

int GuestThreadManager::RwLockAttrGetPshared(uint64_t address,
                                             int* pshared) const {
  if (pshared == nullptr) return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  auto found = rwlock_attributes_.find(address);
  if (found == rwlock_attributes_.end()) return EINVAL;
  *pshared = found->second.pshared;
  return 0;
}

int GuestThreadManager::RwLockAttrSetKind(uint64_t address, int kind) {
  if (kind != 0 && kind != 1) return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  auto found = rwlock_attributes_.find(address);
  if (found == rwlock_attributes_.end()) return EINVAL;
  found->second.kind = kind;
  return 0;
}

int GuestThreadManager::RwLockAttrGetKind(uint64_t address, int* kind) const {
  if (kind == nullptr) return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  auto found = rwlock_attributes_.find(address);
  if (found == rwlock_attributes_.end()) return EINVAL;
  *kind = found->second.kind;
  return 0;
}

int GuestThreadManager::BarrierInit(uint64_t address, unsigned count) {
  if (address == 0 || count == 0) return EINVAL;
  auto state = std::make_shared<GuestBarrierState>();
  state->threshold = count;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  barriers_[address] = std::move(state);
  return 0;
}

int GuestThreadManager::BarrierDestroy(uint64_t address) {
  std::lock_guard<std::mutex> lock(sync_mutex_);
  auto found = barriers_.find(address);
  if (found == barriers_.end()) return 0;
  std::lock_guard<std::mutex> state_lock(found->second->gate);
  if (found->second->waiting != 0) return EBUSY;
  barriers_.erase(found);
  return 0;
}

int GuestThreadManager::BarrierWait(uint64_t address, GuestThread* thread) {
  if (thread == nullptr) return EINVAL;
  std::shared_ptr<GuestBarrierState> state;
  {
    std::lock_guard<std::mutex> lock(sync_mutex_);
    auto found = barriers_.find(address);
    if (found == barriers_.end()) return EINVAL;
    state = found->second;
  }
  std::unique_lock<std::mutex> lock(state->gate);
  const uint64_t generation = state->generation;
  ++state->waiting;
  if (thread->should_cancel_at_point()) {
    --state->waiting;
    state->changed.notify_all();
    return ECANCELED;
  }
  if (state->waiting == state->threshold) {
    state->waiting = 0;
    ++state->generation;
    state->changed.notify_all();
    return -1;
  }
  state->changed.wait(lock, [&] {
    return state->generation != generation ||
           thread->should_cancel_at_point();
  });
  if (thread->should_cancel_at_point() &&
      state->generation == generation) {
    --state->waiting;
    state->changed.notify_all();
    return ECANCELED;
  }
  return 0;
}

int GuestThreadManager::BarrierAttrInit(uint64_t address) {
  if (address == 0) return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  barrier_attributes_[address] = GuestBarrierAttributes{};
  return 0;
}

int GuestThreadManager::BarrierAttrDestroy(uint64_t address) {
  std::lock_guard<std::mutex> lock(sync_mutex_);
  barrier_attributes_.erase(address);
  return 0;
}

int GuestThreadManager::BarrierAttrSetPshared(uint64_t address, int pshared) {
  if (pshared != 0 && pshared != 1) return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  auto found = barrier_attributes_.find(address);
  if (found == barrier_attributes_.end()) return EINVAL;
  found->second.pshared = pshared;
  return 0;
}

int GuestThreadManager::BarrierAttrGetPshared(uint64_t address,
                                              int* pshared) const {
  if (pshared == nullptr) return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  auto found = barrier_attributes_.find(address);
  if (found == barrier_attributes_.end()) return EINVAL;
  *pshared = found->second.pshared;
  return 0;
}

int GuestThreadManager::Once(uint64_t control, uint64_t init_routine,
                             GuestThread* thread, std::string* error) {
  if (control == 0 || init_routine == 0 || thread == nullptr) return EINVAL;
  std::shared_ptr<GuestOnceState> state;
  {
    std::lock_guard<std::mutex> lock(sync_mutex_);
    auto& entry = once_controls_[control];
    if (!entry) entry = std::make_shared<GuestOnceState>();
    state = entry;
  }
  std::lock_guard<std::mutex> lock(state->gate);
  if (state->done) return 0;
  A64CallResult result = thread->cpu().CallNested(init_routine, {});
  if (!result.ok) {
    if (error != nullptr) *error = result.error;
    return EINVAL;
  }
  state->done = true;
  return 0;
}

int GuestThreadManager::FutexWait(
    uint64_t address, uint32_t expected, GuestThread* thread,
    std::chrono::system_clock::time_point deadline, bool timed) {
  if (address == 0 || thread == nullptr) return EINVAL;
  return futex_table_.Wait(address, thread, deadline, timed, [&] {
    uint32_t current = 0;
    if (!address_space_.ReadU32(address, &current)) return EFAULT;
    return current == expected ? 0 : EAGAIN;
  });
}

int GuestThreadManager::FutexWake(uint64_t address, unsigned count) {
  return futex_table_.Wake(address, count);
}

int GuestThreadManager::FutexRequeue(uint64_t wait_address,
                                     uint64_t wake_address,
                                     unsigned wake_count,
                                     unsigned requeue_count) {
  return futex_table_.Requeue(wait_address, wake_address, wake_count,
                              requeue_count);
}

int GuestThreadManager::FutexWakeOp(uint64_t wake_address, unsigned wake_count,
                                    uint64_t operation_address,
                                    unsigned operation_wake_count,
                                    uint32_t operation) {
  int woken = FutexWake(wake_address, wake_count);
  uint32_t value = 0;
  {
    std::lock_guard<std::mutex> lock(sync_mutex_);
    if (!address_space_.ReadU32(operation_address, &value)) return EFAULT;
    const uint32_t operation_code = (operation >> 28) & 0xf;
    const uint32_t comparison = (operation >> 24) & 0xf;
    uint32_t argument = (operation >> 12) & 0xfff;
    const uint32_t compare_argument = operation & 0xfff;
    if ((argument & 0x800) != 0) argument |= 0xfffff000u;
    if ((operation & 0x8) != 0) argument <<= 12;

    uint32_t result = 0;
    switch (operation_code) {
      case 0:
        result = argument;
        break;
      case 1:
        result = value + argument;
        break;
      case 2:
        result = value | argument;
        break;
      case 3:
        result = value & ~argument;
        break;
      case 4:
        result = value ^ argument;
        break;
      default:
        return EINVAL;
    }
    const int32_t signed_value = static_cast<int32_t>(value);
    const int32_t signed_compare = static_cast<int32_t>(compare_argument);
    bool condition = false;
    switch (comparison) {
      case 0:
        condition = signed_value == signed_compare;
        break;
      case 1:
        condition = signed_value != signed_compare;
        break;
      case 2:
        condition = signed_value < signed_compare;
        break;
      case 3:
        condition = signed_value <= signed_compare;
        break;
      case 4:
        condition = signed_value > signed_compare;
        break;
      case 5:
        condition = signed_value >= signed_compare;
        break;
      default:
        return EINVAL;
    }
    if (!address_space_.WriteU32(operation_address, result)) return EFAULT;
    if (condition) woken += FutexWake(operation_address, operation_wake_count);
  }
  return woken;
}

void GuestThreadManager::NotifyCancellationWaiters() {
  std::vector<std::shared_ptr<GuestCondState>> conditions;
  std::vector<std::shared_ptr<GuestRwLockState>> rwlocks;
  std::vector<std::shared_ptr<GuestBarrierState>> barriers;
  {
    std::lock_guard<std::mutex> lock(sync_mutex_);
    conditions.reserve(conditions_.size());
    for (const auto& entry : conditions_) conditions.push_back(entry.second);
    rwlocks.reserve(rwlocks_.size());
    for (const auto& entry : rwlocks_) rwlocks.push_back(entry.second);
    barriers.reserve(barriers_.size());
    for (const auto& entry : barriers_) barriers.push_back(entry.second);
  }
  for (const auto& condition : conditions) condition->native.notify_all();
  for (const auto& rwlock : rwlocks) rwlock->changed.notify_all();
  for (const auto& barrier : barriers) barrier->changed.notify_all();
}

}  // namespace dexvm::nativevm
