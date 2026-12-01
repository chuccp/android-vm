#include "nativevm/guest_thread.h"

#include <sys/mman.h>

#include <algorithm>
#include <cerrno>
#include <limits>

namespace dexvm::nativevm {
namespace {

constexpr uint64_t kGuestStackSize = 1024 * 1024;
constexpr uint64_t kGuestTlsSize = 4096;
constexpr uint64_t kGuestErrnoOffset = 128;
thread_local GuestThread* g_current_thread = nullptr;

uint64_t AlignDown(uint64_t value, uint64_t alignment) {
  return value & ~(alignment - 1);
}

}  // namespace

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
  tls_.errno_address = errno_address;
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
  const uint64_t errno_address = tls_base + kGuestErrnoOffset;
  if (!address_space_.WriteU32(errno_address, 0)) {
    if (error != nullptr) *error = "nativevm: invalid guest TLS block";
    return nullptr;
  }
  const uint32_t tid = next_tid_++;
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
  thread->SetState(thread->is_main() ? GuestThreadState::kRunnable
                                    : GuestThreadState::kTerminated);
  g_current_thread = previous;
  result.ok = call.ok;
  result.value = call.value;
  result.steps = call.steps;
  result.first_pc = call.first_pc;
  result.last_pc = call.last_pc;
  result.error = std::move(call.error);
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
    thread->completion_cv_.wait(lock, [&] { return thread->completed_; });
    if (result != nullptr) {
      *result = thread->result_.ok ? thread->result_.value : 0;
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

}  // namespace dexvm::nativevm
