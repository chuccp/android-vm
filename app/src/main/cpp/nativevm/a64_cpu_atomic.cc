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

bool A64Cpu::ExecuteAtomicMemory(uint32_t instruction,
                                        uint64_t current_pc,
                                        bool* handled,
                                        std::string* error) {
  *handled = false;
  const uint32_t exclusive_pattern = instruction & 0x3F200C00u;
  const bool exclusive_non_pair = exclusive_pattern == 0x08000C00u;
  // LDXP/LDAXP/STXP/STLXP：bit21=1 表示 pair，bit[14:10] 是 Rt2（任意值）；
  // 非 pair 版本 bit21=0 且 bit[14:10]=11111。此前 pair 掩码要求 bit[11:10]=11，
  // 把 Rt2=22（Rt2 低两位=10）的 LDAXP 漏成 unsupported（0xC87FDA95）；后来又
  // 整体停用，导致解释器把 LDAXP 误送进 CASP 分支并报 SIGILL/SIGSEGV。
  // bit31=1（size=2/3）排除 CASP（bit31=0）；bit23=0 排除 CAS/CASAL（bit23=1）。
  const bool exclusive_pair =
      (instruction & 0xBFA00000u) == 0x88200000u;
  if (exclusive_non_pair || exclusive_pair) {
    const unsigned encoded_size = instruction >> 30;
    const bool pair = exclusive_pair;
    const bool load = (instruction & 0x00400000u) != 0;
    if (pair && encoded_size != 2 && encoded_size != 3) {
      if (error != nullptr) *error = "nativevm: unsupported exclusive size";
      *handled = true; return false;
    }
    const size_t size = pair
                            ? (encoded_size == 3 ? sizeof(uint64_t) : sizeof(uint32_t))
                            : (size_t{1} << encoded_size);
    const int status_register = static_cast<int>((instruction >> 16) & 0x1Fu);
    const int base_register = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int first_register = static_cast<int>(instruction & 0x1Fu);
    const int second_register = static_cast<int>((instruction >> 10) & 0x1Fu);
    const uint64_t address =
        base_register == kRegSp ? ReadSp() : ReadZ(base_register);
    // LDXP/LDAXP/STXP/STLXP 的 pair 形式要求整体 2*size 自然对齐（实测宿主
    // arm64 对 8 字节对齐的 16 字节 LDAXP 直接报 SIGBUS）。
    const size_t alignment = pair ? size * 2 : size;
    if ((address & (alignment - 1)) != 0) {
      *handled = true; return Fault(A64FaultKind::kAlignment, address,
                   "unaligned exclusive access", error);
    }
    if (load) {
      uint64_t first = 0;
      uint64_t second = 0;
      if (pair) {
        if (!address_space_.LoadPairAtomic(address, size, &first, &second)) {
          *handled = true; return MemoryFault(address, "exclusive pair load",
                                              error);
        }
      } else if (!ReadMemoryValue(address, size, &first, "exclusive load",
                                  error)) {
        *handled = true; return false;
      }
      WriteZ(first_register, first, size == 8);
      if (pair) WriteZ(second_register, second, size == 8);
      if (!exclusive_monitor_registered_) {
        address_space_.AcquireExclusiveMonitor();
        exclusive_monitor_registered_ = true;
      }
      exclusive_address_ = address;
      exclusive_epoch_ = address_space_.MemoryEpoch();
      exclusive_size_ = size;
      exclusive_value_ = first;
      exclusive_value_2_ = second;
      exclusive_pair_ = pair;
      context_.pc += 4;
      *handled = true; return true;
    }
    uint64_t first = ReadZ(first_register);
    uint64_t second = pair ? ReadZ(second_register) : 0;
    if (!pair && status_register == kRegSp) {
      if (!WriteMemoryValue(address, size, first, "store-release", error)) {
        *handled = true; return false;
      }
      context_.pc += 4;
      *handled = true; return true;
    }
    const bool reserved = exclusive_address_ == address &&
                          exclusive_size_ == size && exclusive_pair_ == pair &&
                          exclusive_epoch_ == address_space_.MemoryEpoch();
    uint32_t status = 1;
    if (reserved) {
      if (pair) {
        uint64_t current_first = 0;
        uint64_t current_second = 0;
        // 用 128 位/(2*32) 位原子比较交换完成条件写，避免两段 8B 写之间被
        // 其它线程的原子操作插入；比较失败时返回实际旧值并清 exclusive。
        if (!address_space_.CompareExchangePair(
                address, size, exclusive_value_, exclusive_value_2_, first,
                second, &current_first, &current_second)) {
          *handled = true; return MemoryFault(address, "exclusive pair store",
                                              error);
        }
        if (current_first == exclusive_value_ &&
            current_second == exclusive_value_2_) {
          status = 0;
        }
      } else {
        uint64_t current = 0;
        if (!address_space_.CompareExchange(address, size, exclusive_value_,
                                            first, &current)) {
          *handled = true; return MemoryFault(address, "exclusive store", error);
        }
        if (current == exclusive_value_) {
          status = 0;
        }
      }
    }
    ClearExclusiveMonitor();
    WriteW(status_register, status);
    context_.pc += 4;
    *handled = true; return true;
  }
  if ((instruction & 0x3B200C00u) == 0x38200000u) {
    const unsigned encoded_size = instruction >> 30;
    const size_t size = size_t{1} << encoded_size;
    const int operand_register = static_cast<int>((instruction >> 16) & 0x1Fu);
    const int base_register = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int result_register = static_cast<int>(instruction & 0x1Fu);
    const unsigned operation = (instruction >> 12) & 0xFu;
    const uint64_t address =
        base_register == kRegSp ? ReadSp() : ReadZ(base_register);
    if ((address & (size - 1)) != 0) {
      *handled = true; return Fault(A64FaultKind::kAlignment, address,
                   "unaligned atomic access", error);
    }
    // 掩码必须取操作宽度：size 已是 1<<encoded_size 字节，而 (encoded_size + 1) * 8
    // 会把 32/64 位原子算成 24/32 位，0xFFFFFFFF 的操作数被截成 0x00FFFFFF
    // （实测让 guest 的 fetch_add(-1) 变成 +0x00FFFFFF，引用计数每次漂移 2^24）。
    const uint64_t mask = WidthMask(static_cast<unsigned>(size) * 8);
    const uint64_t operand = ReadZ(operand_register) & mask;
    GuestAtomicOperation atomic_operation;
    switch (operation) {
    case 0:
      atomic_operation = GuestAtomicOperation::kAdd;
      break;
    case 1:
      atomic_operation = GuestAtomicOperation::kClear;
      break;
    case 2:
      atomic_operation = GuestAtomicOperation::kXor;
      break;
    case 3:
      atomic_operation = GuestAtomicOperation::kOr;
      break;
    case 4:
      atomic_operation = GuestAtomicOperation::kSignedMax;
      break;
    case 5:
      atomic_operation = GuestAtomicOperation::kSignedMin;
      break;
    case 6:
      atomic_operation = GuestAtomicOperation::kUnsignedMax;
      break;
    case 7:
      atomic_operation = GuestAtomicOperation::kUnsignedMin;
      break;
    case 8:
      atomic_operation = GuestAtomicOperation::kSwap;
      break;
    default:
      if (error != nullptr) {
        *error = "nativevm: unsupported atomic memory operation";
      }
      *handled = true; return Fault(A64FaultKind::kIll, current_pc, "atomic memory operation",
                   error);
    }
    uint64_t old = 0;
    if (!address_space_.AtomicReadModifyWrite(address, size, operand,
                                              atomic_operation, &old)) {
      *handled = true; return MemoryFault(address, "atomic memory operation", error);
    }
    WriteZ(result_register, old & mask, encoded_size == 3);
    ClearExclusiveMonitor();
    context_.pc += 4;
    *handled = true; return true;
  }
  if ((instruction & 0x3F200C00u) == 0x08200C00u &&
      (instruction & 0x00800000u) == 0) {
    const unsigned encoded_size = instruction >> 30;
    const size_t size = size_t{4} << encoded_size;
    const int expected_register =
        static_cast<int>((instruction >> 16) & 0x1Fu);
    const int base_register = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int desired_register = static_cast<int>(instruction & 0x1Fu);
    if ((expected_register & 1) != 0 || (desired_register & 1) != 0 ||
        expected_register >= 31 || desired_register >= 31) {
      *handled = true;
      return Fault(A64FaultKind::kIll, current_pc, "CASP register pair",
                   error);
    }
    const uint64_t address =
        base_register == kRegSp ? ReadSp() : ReadZ(base_register);
    if ((address & (size * 2 - 1)) != 0) {
      *handled = true;
      return Fault(A64FaultKind::kAlignment, address, "unaligned CASP", error);
    }
    uint64_t old_a = 0;
    uint64_t old_b = 0;
    const uint64_t mask = WidthMask(encoded_size == 0 ? 32 : 64);
    if (!address_space_.CompareExchangePair(
            address, size, ReadZ(expected_register) & mask,
            ReadZ(expected_register + 1) & mask,
            ReadZ(desired_register) & mask, ReadZ(desired_register + 1) & mask,
            &old_a, &old_b)) {
      *handled = true;
      return MemoryFault(address, "CASP", error);
    }
    WriteZ(expected_register, old_a, encoded_size == 1);
    WriteZ(expected_register + 1, old_b, encoded_size == 1);
    ClearExclusiveMonitor();
    context_.pc += 4;
    *handled = true;
    return true;
  }
  if ((instruction & 0x3F200C00u) == 0x08200C00u) {
    const unsigned encoded_size = instruction >> 30;
    const size_t size = size_t{1} << encoded_size;
    const int expected_register = static_cast<int>((instruction >> 16) & 0x1Fu);
    const int base_register = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int desired_register = static_cast<int>(instruction & 0x1Fu);
    const uint64_t address =
        base_register == kRegSp ? ReadSp() : ReadZ(base_register);
    if ((address & (size - 1)) != 0) {
      *handled = true; return Fault(A64FaultKind::kAlignment, address,
                   "unaligned compare-exchange", error);
    }
    // 同 LSE 分支：CAS 的比较值与新值必须按操作宽度取掩码。
    const uint64_t mask = WidthMask(static_cast<unsigned>(size) * 8);
    const uint64_t expected = ReadZ(expected_register) & mask;
    uint64_t old = 0;
    if (!address_space_.CompareExchange(address, size, expected,
                                        ReadZ(desired_register) & mask, &old)) {
      *handled = true; return MemoryFault(address, "compare-exchange", error);
    }
    // CAS <Xs>, <Xt>, [Xn]：比较值在 Xs、新值在 Xt，且无论成败 Xs 都必须接收
    // 内存旧值（ARM ARM：X[s] = oldvalue；CASP 分支同理写回期望寄存器对）。
    // 旧实现把旧值写进 Xt，调用方拿 Xs 判断 CAS 成败时就永远成立——无锁队列的
    // 失败 CAS 被当成成功，同一个元素会被两个消费者同时取走并二次析构，
    // 进而在对象析构路径踩到虚表 deleting-dtor 槽位触发 llvm.trap。
    WriteZ(expected_register, old, encoded_size == 3);
    ClearExclusiveMonitor();
    context_.pc += 4;
    *handled = true; return true;
  }
  return true;
}

} // namespace nestvm::nativevm
