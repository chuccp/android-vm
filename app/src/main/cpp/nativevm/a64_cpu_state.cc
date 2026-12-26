#if defined(__APPLE__) && !defined(_XOPEN_SOURCE)
#define _XOPEN_SOURCE 700
#define _DARWIN_C_SOURCE 1
#endif

#include "nativevm/a64_cpu.h"
#include "nativevm/a64_cpu_internal.h"
#include "nativevm/a64_crypto.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <limits>
#include <mutex>
#include <setjmp.h>
#include <signal.h>
#include <sys/mman.h>
#include <ucontext.h>
#include <unistd.h>
#include <utility>

#if defined(__ANDROID__)
#include <android/log.h>
#endif

#include "nativevm/native_types.h"


namespace nestvm::nativevm {
using namespace a64_internal;

A64Cpu::A64Cpu(GuestAddressSpace& address_space, A64ThreadContext& context,
               ExternalCall external_call)
    : address_space_(address_space), context_(context),
      external_call_(std::move(external_call)) {}

A64Cpu::~A64Cpu() {
  if (exclusive_monitor_registered_) {
    address_space_.ReleaseExclusiveMonitor();
    exclusive_monitor_registered_ = false;
  }
  PurgeNativeBlocks();
  for (JitCodeChunk& chunk : native_code_chunks_) {
    if (chunk.rw != nullptr) ::munmap(chunk.rw, chunk.size);
    if (chunk.rx != nullptr) ::munmap(chunk.rx, chunk.size);
  }
  native_code_chunks_.clear();
  for (auto& [size, pages] : native_code_pool_) {
    for (uint8_t* page : pages) ::munmap(page, size);
  }
  native_code_pool_.clear();
  native_code_pool_pages_ = 0;
}

void A64Cpu::PurgeNativeBlocks() {
  for (const auto& [guest_pc, block] : native_blocks_) {
    (void)guest_pc;
    if (block.code != nullptr && block.code_size != 0) {
      if (!block.dual_mapped) {
        ::munmap(block.code, block.code_size);
      }
      A64JitBlockCountStorage().fetch_sub(1, std::memory_order_relaxed);
    }
  }
  native_blocks_.clear();
  native_block_order_.clear();
  for (JitCodeChunk& chunk : native_code_chunks_) {
    chunk.used = 0;
    chunk.free_extents.clear();
  }
  for (ChainCacheEntry& entry : chain_cache_) {
    entry.key = 0;
    entry.meta = nullptr;
    entry.entry = 0;
  }
  context_.active_jit_meta = nullptr;
  ++native_block_table_epoch_;
}

bool A64Cpu::SetStack(uintptr_t stack_base, size_t stack_size,
                      std::string* error) {
  if (stack_size < 4096 || !address_space_.IsWritable(stack_base, stack_size)) {
    if (error != nullptr) *error = "nativevm: invalid guest stack";
    return false;
  }
  context_.stack_top = stack_base + stack_size;
  context_.sp = context_.stack_top & ~uint64_t{15};
  context_.tpidr_el0 = stack_base + 0x100;
  return true;
}

uint64_t A64Cpu::ReadX(int index) const {
  if (index == kRegSp) return context_.sp;
  if (index < 0 || index >= 31) return 0;
  return context_.x[index];
}

float A64Cpu::ReadFloat(int index) const {
  if (index < 0 || index >= 32) return 0.0f;
  float value = 0.0f;
  std::memcpy(&value, context_.vector[index], sizeof(value));
  return value;
}

double A64Cpu::ReadDouble(int index) const {
  if (index < 0 || index >= 32) return 0.0;
  double value = 0.0;
  std::memcpy(&value, context_.vector[index], sizeof(value));
  return value;
}

void A64Cpu::SetFloatReturn(float value) {
  std::memcpy(context_.vector[0], &value, sizeof(value));
  uint32_t bits = 0;
  std::memcpy(&bits, &value, sizeof(bits));
  WriteW(0, bits);
}

void A64Cpu::SetDoubleReturn(double value) {
  std::memcpy(context_.vector[0], &value, sizeof(value));
  uint64_t bits = 0;
  std::memcpy(&bits, &value, sizeof(bits));
  WriteX(0, bits);
}

uint64_t A64Cpu::ReadZ(int index) const {
  return index == kRegSp ? 0 : ReadX(index);
}

uint64_t A64Cpu::ReadSp() const {
  return context_.sp;
}

void A64Cpu::WriteX(int index, uint64_t value) {
  if (index == kRegSp) {
    context_.sp = value;
    return;
  }
  if (index >= 0 && index < 31) context_.x[index] = value;
}

void A64Cpu::WriteW(int index, uint32_t value) {
  WriteX(index, value);
}

void A64Cpu::WriteZ(int index, uint64_t value, bool width64) {
  if (index == kRegSp) return;
  if (width64) {
    WriteX(index, value);
  } else {
    WriteW(index, static_cast<uint32_t>(value));
  }
}

void A64Cpu::WriteSp(uint64_t value) {
  context_.sp = value;
}

void A64Cpu::SetNzcv(bool negative, bool zero, bool carry, bool overflow) {
  context_.nzcv = (negative ? 8u : 0u) | (zero ? 4u : 0u) | (carry ? 2u : 0u) |
                  (overflow ? 1u : 0u);
}

bool A64Cpu::ConditionHolds(uint32_t condition) const {
  const bool n = (context_.nzcv & 8u) != 0;
  const bool z = (context_.nzcv & 4u) != 0;
  const bool c = (context_.nzcv & 2u) != 0;
  const bool v = (context_.nzcv & 1u) != 0;
  bool base = false;
  switch (condition >> 1) {
  case 0:
    base = z;
    break;
  case 1:
    base = c;
    break;
  case 2:
    base = n;
    break;
  case 3:
    base = v;
    break;
  case 4:
    base = c && !z;
    break;
  case 5:
    base = n == v;
    break;
  case 6:
    base = n == v && !z;
    break;
  case 7:
    base = true;
    break;
  default:
    break;
  }
  return (condition & 1u) != 0 ? !base : base;
}

bool A64Cpu::HandleExternal(uint64_t token, std::string* error) {
  if (!external_call_ || !external_call_(token, *this, error)) {
    if (error != nullptr && error->empty()) {
      *error = "nativevm: external call failed";
    }
    return false;
  }
  if (termination_requested_) {
    context_.pc = kReturnSentinel;
    WriteX(0, requested_return_value_);
    return true;
  }
  context_.pc = ReadX(30);
  return true;
}

extern "C" __attribute__((weak)) uint64_t NestVmNativeCancelEpoch();

bool A64Cpu::PollCancellation() {
  if (termination_requested_ || cancellation_check_ == nullptr) {
    return false;
  }
  if (NestVmNativeCancelEpoch != nullptr) {
    const uint64_t epoch = NestVmNativeCancelEpoch();
    if (epoch == cancel_poll_epoch_) {
      return false;
    }
    cancel_poll_epoch_ = epoch;
  }
  if (!cancellation_check_(cancellation_check_ctx_)) {
    return false;
  }
  RequestCancellation();
  context_.pc = kReturnSentinel;
  return true;
}

} // namespace nestvm::nativevm

namespace nestvm::nativevm {
void A64Cpu::FlushJitStats() {
  if (pending_jit_execs_ != 0) {
    A64JitExecutionStorage().fetch_add(pending_jit_execs_,
                                       std::memory_order_relaxed);
    pending_jit_execs_ = 0;
  }
  if (pending_jit_insns_ != 0) {
    A64JitInstructionStorage().fetch_add(pending_jit_insns_,
                                         std::memory_order_relaxed);
    pending_jit_insns_ = 0;
  }
}
}  // namespace nestvm::nativevm
