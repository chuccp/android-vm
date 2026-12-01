#include "nativevm/guest_thread.h"

#include <sys/mman.h>

#include <algorithm>
#include <cerrno>
#include <limits>

namespace dexvm::nativevm {
namespace {

constexpr uint64_t kGuestStackSize = 1024 * 1024;
constexpr uint64_t kGuestTlsSize = 4096;
constexpr uint64_t kTlsSlotThreadId = 1;
constexpr uint64_t kTlsSlotErrno = 2;
constexpr uint64_t kTlsSlotStackGuard = 5;
constexpr uint64_t kPthreadIdentityOffset = 256;
constexpr uint64_t kPthreadIdentityMagic = 0x5054485245414431ull;
constexpr int kCancelEnable = 0;
constexpr int kCancelDisable = 1;
constexpr int kCancelDeferred = 0;
constexpr int kCancelAsynchronous = 1;
constexpr auto kCancellationPollInterval = std::chrono::milliseconds(10);
thread_local GuestThread* g_current_thread = nullptr;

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

struct GuestCleanupHandler {
  uint64_t node = 0;
  uint64_t routine = 0;
  uint64_t argument = 0;
};

struct GuestCondState {
  std::condition_variable_any native;
  std::atomic<uint64_t> generation{0};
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

struct GuestFutexState {
  std::mutex gate;
  std::condition_variable changed;
  uint64_t generation = 0;
  unsigned waiters = 0;
};

GuestThread::GuestThread(uint32_t tid, bool main, uint64_t stack_base,
                         uint64_t stack_size, uint64_t tls_block,
                         uint64_t errno_address, GuestAddressSpace& address_space,
                         A64Cpu::ExternalCall external_call)
    : tid_(tid),
      main_(main),
      stack_base_(stack_base),
      stack_size_(stack_size),
      cpu_(std::make_unique<A64Cpu>(address_space, context_,
                                    std::move(external_call))) {
  context_.stack_top = stack_base + stack_size;
  context_.sp = AlignDown(context_.stack_top, 16);
  context_.tpidr_el0 = tls_block;
  tls_.block = tls_block;
  tls_.pthread_identity = tls_block + kPthreadIdentityOffset;
  tls_.errno_address = errno_address;
  cpu_->SetCancellationCheck([this] {
    return cancellation_enabled() && cancellation_requested() &&
           asynchronous_cancellation();
  });
}

GuestThreadManager::GuestThreadManager(GuestAddressSpace& address_space,
                                       A64Cpu::ExternalCall external_call)
    : address_space_(address_space), external_call_(std::move(external_call)) {}

GuestThreadManager::~GuestThreadManager() {
  std::vector<std::thread> carriers;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto& entry : threads_) {
      GuestThread* thread = entry.second.get();
      if (!thread->started_ || thread->completed_) {
        if (thread->carrier_.joinable()) carriers.push_back(std::move(thread->carrier_));
      } else if (thread->detached_) {
        if (thread->carrier_.joinable()) thread->carrier_.detach();
      } else if (thread->carrier_.joinable()) {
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
  GuestThread* thread = CreateThread(true, error);
  if (thread != nullptr) main_tid_ = thread->tid();
  return thread;
}

GuestThread* GuestThreadManager::Create(std::string* error) {
  std::lock_guard<std::mutex> lock(mutex_);
  return CreateThread(false, error);
}

GuestThread* GuestThreadManager::CreateThread(bool main, std::string* error) {
  if (next_tid_ == 0) {
    if (error != nullptr) *error = "nativevm: guest tid exhausted";
    return nullptr;
  }
  void* stack = address_space_.Reserve(
      static_cast<size_t>(kGuestStackSize), PROT_READ | PROT_WRITE,
      main ? "guest-main-stack" : "guest-stack", error,
      GuestMemoryKind::kStack);
  if (stack == nullptr) return nullptr;
  void* tls = address_space_.Reserve(
      static_cast<size_t>(kGuestTlsSize), PROT_READ | PROT_WRITE, "guest-tls",
      error, GuestMemoryKind::kTls);
  if (tls == nullptr) return nullptr;
  const uint64_t stack_base = reinterpret_cast<uint64_t>(stack);
  const uint64_t tls_base = reinterpret_cast<uint64_t>(tls);
  const uint64_t errno_address = tls_base + kTlsSlotErrno * sizeof(uint64_t);
  const uint64_t identity = tls_base + kPthreadIdentityOffset;
  if (!address_space_.WriteU32(errno_address, 0)) {
    if (error != nullptr) *error = "nativevm: invalid guest TLS block";
    return nullptr;
  }
  const uint32_t tid = next_tid_++;
  if (!address_space_.WriteU64(tls_base, identity) ||
      !address_space_.WriteU64(tls_base + kTlsSlotThreadId * sizeof(uint64_t),
                               identity) ||
      !address_space_.WriteU64(tls_base + kTlsSlotStackGuard * sizeof(uint64_t),
                               0xA5A5A5A5A5A5A5A5ull) ||
      !address_space_.WriteU64(identity, kPthreadIdentityMagic) ||
      !address_space_.WriteU64(identity + 8, tid) ||
      !address_space_.WriteU64(identity + 16, stack_base) ||
      !address_space_.WriteU64(identity + 24, kGuestStackSize)) {
    if (error != nullptr) *error = "nativevm: failed to initialize Guest TLS";
    return nullptr;
  }
  auto thread = std::unique_ptr<GuestThread>(new GuestThread(
      tid, main, stack_base, kGuestStackSize, tls_base, errno_address,
      address_space_, external_call_));
  GuestThread* raw = thread.get();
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

GuestThread* GuestThreadManager::Current() { return g_current_thread; }
const GuestThread* GuestThreadManager::Current() const { return g_current_thread; }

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
    std::lock_guard<std::mutex> lock(thread->completion_mutex_);
    if (thread->started_) {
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
  });
  return true;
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

int GuestThreadManager::Cancel(GuestThread* thread) {
  if (thread == nullptr) return ESRCH;
  thread->cancellation_requested_.store(true, std::memory_order_release);
  thread->completion_cv_.notify_all();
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

int GuestThreadManager::CondInit(uint64_t address) {
  if (address == 0) return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  conditions_[address] = std::make_shared<GuestCondState>();
  return 0;
}

int GuestThreadManager::CondDestroy(uint64_t address) {
  std::lock_guard<std::mutex> lock(sync_mutex_);
  conditions_.erase(address);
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
  uint32_t current = 0;
  if (!address_space_.ReadU32(address, &current)) return EFAULT;
  if (current != expected) return EAGAIN;
  std::shared_ptr<GuestFutexState> state;
  {
    std::lock_guard<std::mutex> lock(sync_mutex_);
    auto& entry = futexes_[address];
    if (!entry) entry = std::make_shared<GuestFutexState>();
    state = entry;
  }
  std::unique_lock<std::mutex> lock(state->gate);
  if (!address_space_.ReadU32(address, &current) || current != expected) {
    return current != expected ? EAGAIN : EFAULT;
  }
  const uint64_t generation = state->generation;
  ++state->waiters;
  bool changed = false;
  if (timed) {
    changed = state->changed.wait_until(lock, deadline, [&] {
      return state->generation != generation ||
             thread->should_cancel_at_point();
    });
  } else {
    state->changed.wait(lock, [&] {
      return state->generation != generation ||
             thread->should_cancel_at_point();
    });
    changed = true;
  }
  --state->waiters;
  if (thread->should_cancel_at_point() &&
      state->generation == generation) {
    return ECANCELED;
  }
  return changed ? 0 : ETIMEDOUT;
}

int GuestThreadManager::FutexWake(uint64_t address, unsigned count) {
  std::shared_ptr<GuestFutexState> state;
  {
    std::lock_guard<std::mutex> lock(sync_mutex_);
    auto found = futexes_.find(address);
    if (found == futexes_.end()) return 0;
    state = found->second;
  }
  std::lock_guard<std::mutex> lock(state->gate);
  const unsigned notified = std::min<unsigned>(count, state->waiters);
  ++state->generation;
  for (unsigned i = 0; i < notified; ++i) state->changed.notify_one();
  return static_cast<int>(notified);
}

int GuestThreadManager::FutexRequeue(uint64_t wait_address,
                                     uint64_t wake_address,
                                     unsigned wake_count,
                                     unsigned requeue_count) {
  std::shared_ptr<GuestFutexState> wait_state;
  std::shared_ptr<GuestFutexState> wake_state;
  {
    std::lock_guard<std::mutex> lock(sync_mutex_);
    auto wait_found = futexes_.find(wait_address);
    if (wait_found == futexes_.end()) return 0;
    wait_state = wait_found->second;
    auto& wake_entry = futexes_[wake_address];
    if (!wake_entry) wake_entry = std::make_shared<GuestFutexState>();
    wake_state = wake_entry;
  }
  std::scoped_lock lock(wait_state->gate, wake_state->gate);
  const unsigned woke = std::min<unsigned>(wake_count, wait_state->waiters);
  const unsigned moved =
      std::min<unsigned>(requeue_count, wait_state->waiters - woke);
  if (woke != 0) ++wait_state->generation;
  if (moved != 0) {
    wait_state->waiters -= moved;
    wake_state->waiters += moved;
    ++wait_state->generation;
    ++wake_state->generation;
  }
  for (unsigned i = 0; i < woke + moved; ++i) wait_state->changed.notify_one();
  return static_cast<int>(woke + moved);
}

void GuestThreadManager::NotifyCancellationWaiters() {
  std::vector<std::shared_ptr<GuestCondState>> conditions;
  std::vector<std::shared_ptr<GuestRwLockState>> rwlocks;
  std::vector<std::shared_ptr<GuestBarrierState>> barriers;
  std::vector<std::shared_ptr<GuestFutexState>> futexes;
  {
    std::lock_guard<std::mutex> lock(sync_mutex_);
    conditions.reserve(conditions_.size());
    for (const auto& entry : conditions_) conditions.push_back(entry.second);
    rwlocks.reserve(rwlocks_.size());
    for (const auto& entry : rwlocks_) rwlocks.push_back(entry.second);
    barriers.reserve(barriers_.size());
    for (const auto& entry : barriers_) barriers.push_back(entry.second);
    futexes.reserve(futexes_.size());
    for (const auto& entry : futexes_) futexes.push_back(entry.second);
  }
  for (const auto& condition : conditions) condition->native.notify_all();
  for (const auto& rwlock : rwlocks) rwlock->changed.notify_all();
  for (const auto& barrier : barriers) barrier->changed.notify_all();
  for (const auto& futex : futexes) futex->changed.notify_all();
}

}  // namespace dexvm::nativevm
