#if defined(__APPLE__) && !defined(_XOPEN_SOURCE)
#define _XOPEN_SOURCE 700
#define _DARWIN_C_SOURCE 1
#endif

#include "nativevm/a64_cpu.h"
#include "nativevm/a64_cpu_internal.h"
#include "nativevm/a64_cpu_jit_internal.h"
#include "nativevm/a64_crypto.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <chrono>
#include <cstring>
#include <ctime>
#include <limits>
#include <mutex>
#include <thread>
#include <dirent.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <setjmp.h>
#include <signal.h>
#include <sys/mman.h>
#if defined(__linux__)
#include <sys/syscall.h>
#endif
#include <ucontext.h>
#include <unistd.h>
#include <utility>

#if defined(__ANDROID__)
#include <android/log.h>
#include <malloc.h>
#include <atomic>
#include <sys/syscall.h>
#include <sys/system_properties.h>
#include <unistd.h>
#endif
#if defined(__aarch64__) && defined(__APPLE__)
#include <sys/sysctl.h>
#elif defined(__aarch64__) && defined(__linux__)
#include <sys/auxv.h>
#endif

#include "nativevm/native_types.h"


namespace nestvm::nativevm {
using namespace a64_internal;

// A64 指令分类：整数向量/FP/SIMD/加密/系统寄存器/边界/终止指令，
// 以及 guest x18 重写计划；被 JIT 编译与运行循环共同使用。

bool IsNativeIntegerVectorInstruction(uint32_t instruction) {
  const uint32_t three_same = instruction & 0xBF20FC00u;
  if (three_same == 0x0E208400u || three_same == 0x2E208400u ||
      three_same == 0x0E209C00u || three_same == 0x0E206400u ||
      three_same == 0x0E206C00u || three_same == 0x2E206400u ||
      three_same == 0x2E206C00u || three_same == 0x0E20BC00u ||
      three_same == 0x0E204400u || three_same == 0x2E204400u ||
      three_same == 0x0E200C00u || three_same == 0x2E200C00u ||
      three_same == 0x0E202C00u || three_same == 0x2E202C00u ||
      three_same == 0x0E209400u || three_same == 0x2E209400u ||
      three_same == 0x2E209C00u || three_same == 0x0E207C00u ||
      three_same == 0x2E207C00u || three_same == 0x0E207400u ||
      three_same == 0x2E207400u) {
    return true;
  }
  const uint32_t comparison = instruction & 0xBF20FC00u;
  if (comparison == 0x2E208C00u || comparison == 0x0E208C00u ||
      comparison == 0x0E203C00u || comparison == 0x0E203400u ||
      comparison == 0x2E203400u || comparison == 0x2E203C00u ||
      comparison == 0x0E20A800u || comparison == 0x2E209800u ||
      comparison == 0x0E209800u || comparison == 0x0E208800u ||
      comparison == 0x2E208800u) {
    return true;
  }
  const uint32_t unary = instruction & 0xBF3FFC00u;
  if (unary == 0x0E20B800u || unary == 0x2E20B800u ||
      unary == 0x0E200800u || unary == 0x2E200800u ||
      unary == 0x0E201800u || unary == 0x2E204800u ||
      (instruction & 0xBFFFFC00u) == 0x2E605800u ||
      unary == 0x2E205800u) {
    return true;
  }
  const uint32_t saturating_narrow = instruction & 0xBF3FFC00u;
  if (saturating_narrow == 0x0E214800u ||
      saturating_narrow == 0x2E214800u) {
    return true;
  }
  const uint32_t multiply_high = instruction & 0xBF20FC00u;
  if (multiply_high == 0x0E20B400u || multiply_high == 0x2E20B400u) {
    return true;
  }
  const uint32_t shift_narrow = instruction & 0xAF00FC00u;
  if (((instruction >> 19) & 0xFu) != 0 &&
      (shift_narrow == 0x0F008400u || shift_narrow == 0x0F008C00u ||
       shift_narrow == 0x0F009400u || shift_narrow == 0x0F009C00u ||
       shift_narrow == 0x2F009400u || shift_narrow == 0x2F009C00u ||
       shift_narrow == 0x2F008400u || shift_narrow == 0x2F008C00u)) {
    return true;
  }
  const uint32_t reduction = instruction & 0xBF3FFC00u;
  if (reduction == 0x0E30A800u || reduction == 0x0E31A800u ||
      reduction == 0x2E30A800u || reduction == 0x2E31A800u ||
      reduction == 0x0E31B800u || reduction == 0x0E303800u ||
      reduction == 0x2E303800u) {
    return true;
  }
  const uint32_t long_operation = instruction & 0xBF20FC00u;
  if (long_operation == 0x0E200000u || long_operation == 0x2E200000u ||
      long_operation == 0x0E201000u || long_operation == 0x2E201000u) {
    return true;
  }
  const uint32_t long_multiply = instruction & 0xFF20FC00u;
  if (long_multiply == 0x0E20C000u || long_multiply == 0x4E20C000u ||
      long_multiply == 0x2E20C000u || long_multiply == 0x6E20C000u ||
      long_multiply == 0x0E208000u || long_multiply == 0x4E208000u ||
      long_multiply == 0x2E208000u || long_multiply == 0x6E208000u ||
      long_multiply == 0x0E20D000u || long_multiply == 0x4E20D000u) {
    return true;
  }
  const uint32_t logical = instruction & 0xBFE0FC00u;
  if (logical == 0x0E201C00u || logical == 0x0EA01C00u ||
      logical == 0x0E601C00u || logical == 0x2E201C00u ||
      logical == 0x2EA01C00u || logical == 0x2E601C00u) {
    return true;
  }
  const uint32_t immediate_shift = instruction & 0xBF80FC00u;
  if (immediate_shift == 0x0F005400u ||
      immediate_shift == 0x0F003C00u ||
      immediate_shift == 0x2F003C00u ||
      immediate_shift == 0x0F001400u ||
      immediate_shift == 0x2F001400u ||
      immediate_shift == 0x2F004400u ||
      immediate_shift == 0x2F005400u) {
    return true;
  }
  if ((instruction & 0xBFFFFC00u) == 0x0E205800u ||
      (instruction & 0xBFFFFC00u) == 0x2E303800u ||
      (instruction & 0xBFFFFC00u) == 0x0E020000u ||
      (instruction & 0xBFE0FC00u) == 0x0E000C00u ||
      (instruction & 0xBFE0FC00u) == 0x0E000400u ||
      (instruction & 0x9F800400u) == 0x0F000400u ||
      (instruction & 0xBFF8FC00u) == 0x2E004000u) {
    return true;
  }
  const uint32_t move_lane = instruction & 0x3FE0FC00u;
  if (move_lane == 0x0E003C00u || move_lane == 0x0E002C00u) {
    return true;
  }
  const uint32_t tbl = instruction & 0xBFE09C00u;
  if (tbl == 0x0E000000u || tbl == 0x0E001000u) return true;
  const uint32_t permute = instruction & 0xBF20FC00u;
  return permute == 0x0E001800u || permute == 0x0E003800u ||
         permute == 0x0E002800u || permute == 0x0E202800u;
}

bool IsNativeScalarFpToIntegerInstruction(uint32_t instruction) {
  if ((instruction & 0x5F200000u) != 0x1E200000u) return false;
  const uint32_t conversion = instruction & 0x7F3E7C00u;
  return conversion == 0x1E200000u || conversion == 0x1E240000u ||
         conversion == 0x1E280000u || conversion == 0x1E300000u ||
         conversion == 0x1E380000u;
}

bool IsNativeScalarFpInstruction(uint32_t instruction) {
  // 标量 FP 指令（含浮点->整数转换）统一由宿主 AArch64 原生执行：宿主指令
  // 与 A64 架构语义（饱和、NaN->0、FPSR 累计标志、舍入模式）一致，且块的
  // prologue/epilogue 已保存/恢复 guest FPCR/FPSR；不再把高频的 FCVT*S/Z
  // 退回解释器而造成每个转换一次块边界往返。
  return (instruction & 0x5F000000u) == 0x1E000000u;
}

bool IsNativeSafeVectorFpInstruction(uint32_t instruction) {
  const uint32_t unary = instruction & 0x3FFFFC00u;
  if (unary == 0x0EA0F800u || unary == 0x0EE0F800u ||
      unary == 0x2EA0F800u || unary == 0x2EE0F800u ||
      unary == 0x0EF8F800u || unary == 0x2EF8F800u) {
    return true;
  }
  const uint32_t binary = instruction & 0x3FE0FC00u;
  if (binary == 0x0E20D400u || binary == 0x0E60D400u ||
      binary == 0x0EA0D400u || binary == 0x0EE0D400u ||
      binary == 0x2EA0D400u || binary == 0x2EE0D400u ||
      binary == 0x2E20DC00u || binary == 0x2E60DC00u ||
      binary == 0x0E20F400u || binary == 0x0E60F400u ||
      binary == 0x2EA0F400u || binary == 0x2EE0F400u ||
      binary == 0x0E20C400u || binary == 0x0E60C400u ||
      binary == 0x0EA0C400u || binary == 0x0EE0C400u ||
      binary == 0x0E20E400u || binary == 0x0E60E400u ||
      binary == 0x2E20E400u || binary == 0x2E60E400u ||
      binary == 0x2EA0E400u || binary == 0x2EE0E400u) {
    return true;
  }
  const uint32_t pairwise = instruction & 0xBF80FC00u;
  if (pairwise == 0x2E00D400u || pairwise == 0x2E00F400u ||
      pairwise == 0x2E80F400u || pairwise == 0x2E00C400u ||
      pairwise == 0x2E80C400u) {
    return true;
  }
  const uint32_t reduction = instruction & 0xBFFFFC00u;
  if (reduction == 0x2E30F800u || reduction == 0x2EB0F800u ||
      reduction == 0x2E30C800u || reduction == 0x2EB0C800u) {
    return true;
  }
  return (instruction & 0x3F20FC00u) == 0x0E20CC00u;
}

bool IsNativeGeneralVectorFpInstruction(uint32_t instruction) {
  // AArch64 宿主与 guest 同构：寄存器型 SIMD/FP 指令可直接由宿主执行。
  // 排除需要 GPR 字段分类/重写（guest x18 别名）的向量-通用寄存器传输。
  if ((instruction & 0x80000000u) != 0 ||
      (instruction & 0x0E000000u) != 0x0E000000u) {
    return false;
  }
  const uint32_t op = instruction & 0xBFE0FC00u;
  if (op == 0x0E000C00u ||  // DUP (general)
      op == 0x0E001C00u ||  // MOV/INS (general)
      op == 0x0E003C00u ||  // UMOV/MOV (vector element -> general)
      op == 0x0E002C00u) {  // SMOV
    return false;
  }
  return true;
}

uint32_t HostCryptoFeatures() {
#if defined(__aarch64__)
  static const uint32_t features = [] {
    uint32_t result = 0;
#if defined(__APPLE__)
    const auto enabled = [](const char *name) {
      int value = 0;
      size_t size = sizeof(value);
      return ::sysctlbyname(name, &value, &size, nullptr, 0) == 0 &&
             value != 0;
    };
    if (enabled("hw.optional.arm.FEAT_AES")) {
      result |= kA64JitCryptoAes;
    }
    if (enabled("hw.optional.arm.FEAT_PMULL")) {
      result |= kA64JitCryptoPmull;
    }
    if (enabled("hw.optional.arm.FEAT_SHA1")) {
      result |= kA64JitCryptoSha1;
    }
    if (enabled("hw.optional.arm.FEAT_SHA2") ||
        enabled("hw.optional.arm.FEAT_SHA256")) {
      result |= kA64JitCryptoSha2;
    }
    if (enabled("hw.optional.arm.FEAT_SHA3")) {
      result |= kA64JitCryptoSha3;
    }
    if (enabled("hw.optional.arm.FEAT_SHA512")) {
      result |= kA64JitCryptoSha512;
    }
#elif defined(__linux__)
    // Values from the Linux AArch64 asm/hwcap.h user ABI.
    const unsigned long hwcap = ::getauxval(AT_HWCAP);
    if ((hwcap & (1ul << 3)) != 0) result |= kA64JitCryptoAes;
    if ((hwcap & (1ul << 4)) != 0) result |= kA64JitCryptoPmull;
    if ((hwcap & (1ul << 5)) != 0) result |= kA64JitCryptoSha1;
    if ((hwcap & (1ul << 6)) != 0) result |= kA64JitCryptoSha2;
    if ((hwcap & (1ul << 17)) != 0) result |= kA64JitCryptoSha3;
    if ((hwcap & (1ul << 21)) != 0) result |= kA64JitCryptoSha512;
#endif
    return result;
  }();
  return features;
#else
  return 0;
#endif
}

bool IsNativeCryptoInstruction(uint32_t instruction) {
  const uint32_t features = HostCryptoFeatures();
  if (features == 0) return false;

  const uint32_t pmull = instruction & 0xFFE0FC00u;
  if (pmull == 0x0EE0E000u || pmull == 0x4EE0E000u ||
      pmull == 0x0E20E000u || pmull == 0x4E20E000u) {
    return (features & kA64JitCryptoPmull) != 0;
  }
  const uint32_t aes = instruction & 0xFF3FFC00u;
  if (aes == 0x4E284800u || aes == 0x4E285800u || aes == 0x4E286800u ||
      aes == 0x4E287800u) {
    return (features & kA64JitCryptoAes) != 0;
  }
  const uint32_t sha1 = instruction & 0xFF20FC00u;
  if (sha1 == 0x5E000000u || sha1 == 0x5E001000u ||
      sha1 == 0x5E002000u || sha1 == 0x5E003000u ||
      sha1 == 0x5E201800u ||
      (instruction & 0xFFFFFC00u) == 0x5E280800u) {
    return (features & kA64JitCryptoSha1) != 0;
  }
  const uint32_t sha256 = instruction & 0xFF20FC00u;
  if (sha256 == 0x5E004000u || sha256 == 0x5E005000u ||
      sha256 == 0x5E202800u || sha256 == 0x5E006000u) {
    return (features & kA64JitCryptoSha2) != 0;
  }
  const uint32_t sha512 = instruction & 0xFF20FC00u;
  if (sha512 == 0xCE208000u || sha512 == 0xCE208400u ||
      sha512 == 0xCE008000u || sha512 == 0xCE208800u) {
    return (features & kA64JitCryptoSha512) != 0;
  }
  const uint32_t sha3 = instruction & 0xFFE00000u;
  if (sha3 == 0xCE000000u || sha3 == 0xCE200000u ||
      sha3 == 0xCE600000u ||
      (instruction & 0xFFC00C00u) == 0xCE800400u) {
    return (features & kA64JitCryptoSha3) != 0;
  }
  return false;
}

#if defined(__aarch64__)
bool IsNativeTrappingVectorFpInstruction(uint32_t instruction) {
  const uint32_t binary = instruction & 0x3FE0FC00u;
  if (binary == 0x0E20D400u || binary == 0x0E60D400u ||
      binary == 0x0EA0D400u || binary == 0x0EE0D400u ||
      binary == 0x2EA0D400u || binary == 0x2EE0D400u ||
      binary == 0x2E20DC00u || binary == 0x2E60DC00u ||
      binary == 0x0E20F400u || binary == 0x0E60F400u ||
      binary == 0x2EA0F400u || binary == 0x2EE0F400u ||
      binary == 0x0E20C400u || binary == 0x0E60C400u ||
      binary == 0x0EA0C400u || binary == 0x0EE0C400u ||
      binary == 0x0E20E400u || binary == 0x0E60E400u ||
      binary == 0x2E20E400u || binary == 0x2E60E400u ||
      binary == 0x2EA0E400u || binary == 0x2EE0E400u ||
      (instruction & 0x3F20FC00u) == 0x0E20CC00u) {
    return true;
  }
  const uint32_t pairwise = instruction & 0xBF80FC00u;
  if (pairwise == 0x2E00D400u || pairwise == 0x2E00F400u ||
      pairwise == 0x2E80F400u || pairwise == 0x2E00C400u ||
      pairwise == 0x2E80C400u) {
    return true;
  }
  const uint32_t reduction = instruction & 0xBFFFFC00u;
  return reduction == 0x2E30F800u || reduction == 0x2EB0F800u ||
         reduction == 0x2E30C800u || reduction == 0x2EB0C800u;
}
#endif

// 冷块能否交给解释器执行：只放行解释器成熟的整数/分支/普通访存指令族。
// 向量/FP/SIMD、独占访问、LSE 原子、系统寄存器等族在解释器里存在缺口或语义
// 偏差风险（实测会把 guest 寄存器写成字符串字节），这些族一律立即编译。


bool IsNativeRuntimeBoundary(uint32_t instruction) {
  const bool literal_load =
      (instruction & 0x3B000000u) == 0x18000000u;
  const uint32_t vector_class = instruction & 0x0E000000u;
  if (!literal_load && !IsNativeIntegerVectorInstruction(instruction) &&
      !IsNativeSafeVectorFpInstruction(instruction) &&
      !IsNativeGeneralVectorFpInstruction(instruction) &&
      !IsNativeScalarFpInstruction(instruction) &&
      !IsNativeCryptoInstruction(instruction) &&
      (instruction & 0x80000000u) == 0 &&
      vector_class == 0x0E000000u) {
    return true;
  }
  if ((instruction & 0xFFE0001Fu) == 0xD4000001u ||
      (instruction & 0xFFE0001Fu) == 0xD4200000u) {
    return true;
  }
  if ((instruction & 0xFFF00000u) == 0xD5300000u) {
    const uint16_t system_register =
        static_cast<uint16_t>((instruction >> 5) & 0xFFFFu);
    return system_register == 0xDF01 || system_register == 0xDF02 ||
           system_register == 0xDCE8;
  }
  if ((instruction & 0xFFF00000u) == 0xD5100000u) {
    const uint16_t system_register =
        static_cast<uint16_t>((instruction >> 5) & 0xFFFFu);
    return system_register == 0xDA11 || system_register == 0xDA20 ||
           system_register == 0xDA21;
  }
  if ((instruction & 0xFFFFFFE0u) == 0xD50B7420u ||
      (instruction & 0xFFFFFFE0u) == 0xD50B7520u ||
      instruction == 0xD508751Fu || instruction == 0xD508711Fu) {
    return true;
  }
  return false;
}

bool IsNativeNoOpInstruction(uint32_t instruction) {
  // 仅真正的 hint（NOP/BTI/PAC；PAC 在虚拟 CPU 中统一关闭）和缓存维护
  // DC CVAU 可当空操作。DMB/DSB/ISB/CLREX 是共享内存同步语义的一部分：
  // JIT 直接执行 guest 访存时必须真的发射宿主屏障，不能吞掉，否则多线程
  // 下锁/引用计数会因宿主乱序看到撕裂状态（历史崩溃：字段被写成小整数）。
  return (instruction & 0xFFFFF01Fu) == 0xD503201Fu ||
         (instruction & 0xFFFFFFE0u) == 0xD50B7B20u;
}

bool IsNativeBarrierInstruction(uint32_t instruction) {
  return (instruction & 0xFFFFF09Fu) == 0xD503309Fu ||
         (instruction & 0xFFFFF0FFu) == 0xD503305Fu;
}

bool IsNativeTerminator(uint32_t instruction) {
  return IsNativeRuntimeBoundary(instruction) ||
         (instruction & 0x7C000000u) == 0x14000000u ||
         (instruction & 0xFF000010u) == 0x54000000u ||
         (instruction & 0x7E000000u) == 0x34000000u ||
         (instruction & 0x7E000000u) == 0x36000000u ||
         (instruction & 0xFFFFFC1Fu) == 0xD65F0000u ||
         (instruction & 0xFFFFFC1Fu) == 0xD61F0000u ||
         (instruction & 0xFFFFFC1Fu) == 0xD63F0000u;
}

bool IsNativeSystemRegisterInstruction(uint32_t instruction) {
  if ((instruction & 0xFFF00000u) != 0xD5300000u &&
      (instruction & 0xFFF00000u) != 0xD5100000u) {
    return false;
  }
  const bool read = (instruction & 0x00200000u) != 0;
  const uint16_t system_register =
      static_cast<uint16_t>((instruction >> 5) & 0xFFFFu);
  if (read) {
    switch (system_register) {
    case 0xD801:
    case 0xC000:
    case 0xC005:
    case 0xC006:
    case 0xC020:
    case 0xC021:
    case 0xC030:
    case 0xC031:
    case 0xC032:
    case 0xC038:
    case 0xC039:
    case 0xC03A:
    case 0xC080:
    case 0xDA10:
    case 0xDA11:
    case 0xDA20:
    case 0xDA21:
    case 0xDE82:
    case 0xDE83:
    case 0xDF00:
      return true;
    default:
      return false;
    }
  }
  return system_register == 0xDA10 || system_register == 0xDA20 ||
         system_register == 0xDE82;
}



bool ClassifyNativeInstructionGprFields(uint32_t instruction,
                                        NativeGprPlan* plan) {
  if (plan == nullptr) return false;
  *plan = NativeGprPlan{};
  if (IsNativeNoOpInstruction(instruction)) return true;
  if (IsNativeBarrierInstruction(instruction)) return true;
  const bool pc_relative_address =
      (instruction & 0x1F000000u) == 0x10000000u;
  const bool literal_load =
      (instruction & 0x3B000000u) == 0x18000000u;
  if (pc_relative_address) {
    plan->Add(0);  // Rd
    return true;
  }
  if (literal_load) {
    const unsigned opc = instruction >> 30;
    if (opc == 3u) return false;
    // SIMD&FP literal load 的 Rt 字段是 V 寄存器，不是 GPR。
    if ((instruction & 0x04000000u) == 0) plan->Add(0);  // Rt
    return true;
  }
  if (IsNativeSystemRegisterInstruction(instruction)) {
    plan->Add(0);  // Rt
    return true;
  }
  if (IsNativeTerminator(instruction)) {
    const bool branch_register =
        (instruction & 0xFFFFFC1Fu) == 0xD65F0000u ||
        (instruction & 0xFFFFFC1Fu) == 0xD61F0000u ||
        (instruction & 0xFFFFFC1Fu) == 0xD63F0000u;
    if (branch_register) {
      plan->Add(5);  // Rn
    } else if ((instruction & 0x7E000000u) == 0x34000000u ||
               (instruction & 0x7E000000u) == 0x36000000u) {
      plan->Add(0);  // Rt
    }
    return true;
  }
  const uint32_t vector_data = (instruction & 0x04000000u) != 0;
  const bool add_sub_immediate =
      (instruction & 0x1F000000u) == 0x11000000u;
  const bool add_sub_shifted =
      ((instruction & 0x1F200000u) == 0x0B000000u ||
       (instruction & 0x1F200000u) == 0x0B200000u);
  const bool add_sub_carry =
      (instruction & 0x1FE00000u) == 0x1A000000u;
  const bool conditional_compare =
      (instruction & 0x7FE00C10u) == 0x3A400800u ||
      (instruction & 0x7FE00C10u) == 0x7A400800u ||
      (instruction & 0x7FE00C10u) == 0x3A400000u ||
      (instruction & 0x7FE00C10u) == 0x7A400000u ||
      (instruction & 0x7FE00800u) == 0x7A400000u;
  const bool conditional_select =
      (instruction & 0x1FE00000u) == 0x1A800000u;
  const bool multiply_add =
      (instruction & 0x7FE00000u) == 0x1B000000u;
  const bool long_multiply =
      (instruction & 0x7FE08000u) == 0x1B200000u ||
      (instruction & 0x7FE08000u) == 0x1BA00000u;
  const bool high_multiply =
      (instruction & 0x7FE0FC00u) == 0x1B407C00u ||
      (instruction & 0x7FE0FC00u) == 0x1BC07C00u;
  const bool divide =
      (instruction & 0x7FE0FC00u) == 0x1AC00800u ||
      (instruction & 0x7FE0FC00u) == 0x1AC00C00u;
  const bool variable_shift =
      (instruction & 0x7FE0FC00u) == 0x1AC02000u ||
      (instruction & 0x7FE0FC00u) == 0x1AC02400u ||
      (instruction & 0x7FE0FC00u) == 0x1AC02800u ||
      (instruction & 0x7FE0FC00u) == 0x1AC02C00u;
  const bool extract =
      (instruction & 0x7FE00000u) == 0x13800000u ||
      (instruction & 0x7FE00000u) == 0x13C00000u;
  const bool logical_shifted =
      (instruction & 0x1F000000u) == 0x0A000000u;
  const bool logical_immediate =
      (instruction & 0x1F800000u) == 0x12000000u;
  const bool move_wide =
      (instruction & 0x1F800000u) == 0x12800000u;
  const bool bitfield =
      (instruction & 0x7F800000u) == 0x13000000u ||
      (instruction & 0x7F800000u) == 0x53000000u ||
      (instruction & 0x7F800000u) == 0x33000000u;
  const bool one_source =
      (instruction & 0xFFFF0000u) == 0x5AC00000u ||
      (instruction & 0xFFFF0000u) == 0xDAC00000u;
  const bool sign_extend_word =
      (instruction & 0xFFFFFC00u) == 0x93407C00u;
  const bool crc =
      (instruction & 0x7FE0C000u) == 0x1AC04000u &&
      (((instruction >> 10) & 0x1Fu) >= 16) &&
      (((instruction >> 10) & 0x1Fu) <= 23);
  const bool scalar_pair =
      (instruction & 0x3A000000u) == 0x28000000u;
  const bool scalar_unsigned =
      (instruction & 0x3B000000u) == 0x39000000u;
  const bool scalar_register =
      (instruction & 0x3B200C00u) == 0x38200800u;
  const bool scalar_unscaled =
      (instruction & 0x3B200000u) == 0x38000000u;
  const bool scalar_memory =
      scalar_pair || scalar_unsigned || scalar_register || scalar_unscaled;
  const bool load_store_atomic =
      (instruction & 0x3F000000u) == 0x08000000u ||
      (instruction & 0x3B200C00u) == 0x38200000u;
  const bool scalar_fp = IsNativeScalarFpInstruction(instruction);
  const bool integer_vector = IsNativeIntegerVectorInstruction(instruction);
  const bool safe_vector_fp = IsNativeSafeVectorFpInstruction(instruction);
  const bool general_vector_fp =
      IsNativeGeneralVectorFpInstruction(instruction);
  const bool crypto = IsNativeCryptoInstruction(instruction);
  const bool vector_memory = (instruction & 0x0E000000u) == 0x0C000000u;

  bool matched = false;
  if (add_sub_immediate) {
    plan->Add(0);  // Rd
    plan->Add(5);  // Rn
    matched = true;
  }
  if (add_sub_shifted || add_sub_carry || logical_shifted) {
    plan->Add(0);   // Rd
    plan->Add(5);   // Rn
    plan->Add(16);  // Rm
    matched = true;
  }
  if (conditional_compare) {
    plan->Add(5);  // Rn
    // Bit 11 selects immediate form (imm5 in bits 20..16); only the register
    // form names Rm in bits 20..16.
    if ((instruction & 0x00000800u) == 0) plan->Add(16);
    matched = true;
  }
  if (conditional_select) {
    plan->Add(0);   // Rd
    plan->Add(5);   // Rn
    plan->Add(16);  // Rm
    matched = true;
  }
  if (multiply_add || long_multiply) {
    plan->Add(0);   // Rd
    plan->Add(5);   // Rn
    plan->Add(16);  // Rm
    plan->Add(10);  // Ra
    matched = true;
  }
  if (high_multiply || divide || variable_shift || crc) {
    plan->Add(0);   // Rd
    plan->Add(5);   // Rn
    plan->Add(16);  // Rm
    matched = true;
  }
  if (extract) {
    plan->Add(0);   // Rd
    plan->Add(5);   // Rn
    plan->Add(16);  // Rm
    matched = true;
  }
  if (logical_immediate || bitfield || one_source || sign_extend_word) {
    plan->Add(0);  // Rd
    plan->Add(5);  // Rn
    matched = true;
  }
  if (move_wide) {
    plan->Add(0);  // Rd
    matched = true;
  }
  if (scalar_memory) {
    if (scalar_pair) {
      plan->Add(5);  // Rn
      if (!vector_data) {
        plan->Add(0);   // Rt
        plan->Add(10);  // Rt2
      }
    } else if (scalar_unsigned || scalar_unscaled) {
      plan->Add(5);  // Rn
      if (!vector_data) plan->Add(0);  // Rt
    } else if (scalar_register) {
      plan->Add(5);   // Rn
      plan->Add(16);  // Rm
      if (!vector_data) plan->Add(0);  // Rt
    }
    matched = true;
  }
  if (load_store_atomic) {
    // 独占访存 / acquire-release / LSE 原子：字段与普通访存一致，
    // Rt(bits 0)、Rn(bits 5)、Rt2(bits 10)、Rs(bits 16) 均可映射 guest GPR。
    // 这些指令在 ARM64 宿主上与 guest 同构，JIT 直接发射即可，避免逐条
    // 回退到 C++ interpreter（自旋锁/引用计数热路径会因此损失数十倍性能）。
    plan->Add(0);   // Rt
    plan->Add(5);   // Rn
    plan->Add(10);  // Rt2 / LSE reserved(0/31)
    plan->Add(16);  // Rs
    matched = true;
  }
  if (scalar_fp) {
    const uint32_t fp_base = instruction & 0xFFFFFC00u;
    if (fp_base == 0x1E260000u || fp_base == 0x9E660000u) {
      plan->Add(0);  // FMOV Wd/Xd, Sn/Dn: Rd
    } else if (fp_base == 0x1E270000u || fp_base == 0x9E670000u) {
      plan->Add(5);  // FMOV Sd/Dd, Wn/Xn: Rn
    } else if ((instruction & 0x7F3E7C00u) == 0x1E220000u &&
               (instruction & 0x00008000u) == 0) {
      plan->Add(5);  // SCVTF/UCVTF scalar integer -> FP: Rn
    } else if (IsNativeScalarFpToIntegerInstruction(instruction)) {
      plan->Add(0);  // FCVT* S/D -> W/X: 只有 Rd 是通用寄存器
    } else if ((instruction & 0xFFFFFC00u) == 0x1E7E0000u) {
      plan->Add(0);  // FJCVTZS Wd, Dn: 只有 Rd 是通用寄存器
    } else {
      // 其余标量 FP 编码只操作 FP 寄存器，不引用 GPR；此前用通用位段
      // 检查 guest x18 会把 opcode 位误判为 GPR18 而退回 fallback。
    }
    matched = true;
  }
  if (integer_vector) {
    if ((instruction & 0xBFE0FC00u) == 0x0E000C00u) {
      plan->Add(5);  // DUP (general): Rn
    }
    const uint32_t move_lane = instruction & 0x3FE0FC00u;
    if (move_lane == 0x0E003C00u || move_lane == 0x0E002C00u) {
      plan->Add(0);  // UMOV/SMOV/MOV vector element -> GPR: Rd
    }
    matched = true;
  }
  if (safe_vector_fp || general_vector_fp || crypto) {
    matched = true;
  }
  if (vector_memory) {
    plan->Add(5);  // base address Rn
    matched = true;
  }
  return matched;
}

uint32_t NativeInstructionGprUsageMask(uint32_t instruction) {
  NativeGprPlan plan;
  if (!ClassifyNativeInstructionGprFields(instruction, &plan)) return 0;
  uint32_t mask = 0;
  for (uint8_t i = 0; i < plan.count; ++i) {
    const uint32_t reg = plan.Field(instruction, plan.shifts[i]);
    if (reg < 31) mask |= (1u << reg);
  }
  return mask;
}

uint32_t NativeInstructionWrittenGprMask(uint32_t instruction) {
  constexpr uint32_t kAllGprs = (1u << 29) - 1u;  // x0-x28（x29/x30 由尾部固定槽处理）
  if (IsNativeNoOpInstruction(instruction) ||
      IsNativeBarrierInstruction(instruction)) {
    return 0;
  }
  const bool pc_relative_address =
      (instruction & 0x1F000000u) == 0x10000000u;
  const bool literal_load =
      (instruction & 0x3B000000u) == 0x18000000u;
  if (pc_relative_address) {
    const uint32_t rd = instruction & 0x1Fu;
    return rd < 31 ? (1u << rd) : 0;
  }
  if (literal_load) {
    const unsigned opc = instruction >> 30;
    if (opc == 3u) return kAllGprs;
    if ((instruction & 0x04000000u) == 0) {
      const uint32_t rt = instruction & 0x1Fu;
      return rt < 31 ? (1u << rt) : 0;
    }
    return 0;
  }
  if (IsNativeSystemRegisterInstruction(instruction)) {
    // 只有 MRS 写 GPR；MSR 的 Rt 是源寄存器。
    const bool read = (instruction & 0x00200000u) != 0;
    const uint32_t rt = instruction & 0x1Fu;
    return (read && rt < 31) ? (1u << rt) : 0;
  }
  if (IsNativeTerminator(instruction) ||
      (instruction & 0xFF000010u) == 0x54000000u ||
      (instruction & 0x7E000000u) == 0x34000000u ||
      (instruction & 0x7E000000u) == 0x36000000u) {
    // 分支/返回/条件分支不写 x0-x28；BL/BLR 写的 x30 由公共尾部固定槽写回。
    return 0;
  }
  const bool vector_data = (instruction & 0x04000000u) != 0;
  const bool add_sub_immediate = (instruction & 0x1F000000u) == 0x11000000u;
  const bool add_sub_shifted =
      ((instruction & 0x1F200000u) == 0x0B000000u ||
       (instruction & 0x1F200000u) == 0x0B200000u);
  const bool add_sub_carry = (instruction & 0x1FE00000u) == 0x1A000000u;
  const bool conditional_compare =
      (instruction & 0x7FE00C10u) == 0x3A400800u ||
      (instruction & 0x7FE00C10u) == 0x7A400800u ||
      (instruction & 0x7FE00C10u) == 0x3A400000u ||
      (instruction & 0x7FE00C10u) == 0x7A400000u ||
      (instruction & 0x7FE00800u) == 0x7A400000u;
  const bool conditional_select = (instruction & 0x1FE00000u) == 0x1A800000u;
  const bool multiply_add = (instruction & 0x7FE00000u) == 0x1B000000u;
  const bool long_multiply =
      (instruction & 0x7FE08000u) == 0x1B200000u ||
      (instruction & 0x7FE08000u) == 0x1BA00000u;
  const bool high_multiply =
      (instruction & 0x7FE0FC00u) == 0x1B407C00u ||
      (instruction & 0x7FE0FC00u) == 0x1BC07C00u;
  const bool divide =
      (instruction & 0x7FE0FC00u) == 0x1AC00800u ||
      (instruction & 0x7FE0FC00u) == 0x1AC00C00u;
  const bool variable_shift =
      (instruction & 0x7FE0FC00u) == 0x1AC02000u ||
      (instruction & 0x7FE0FC00u) == 0x1AC02400u ||
      (instruction & 0x7FE0FC00u) == 0x1AC02800u ||
      (instruction & 0x7FE0FC00u) == 0x1AC02C00u;
  const bool extract =
      (instruction & 0x7FE00000u) == 0x13800000u ||
      (instruction & 0x7FE00000u) == 0x13C00000u;
  const bool logical_shifted = (instruction & 0x1F000000u) == 0x0A000000u;
  const bool logical_immediate = (instruction & 0x1F800000u) == 0x12000000u;
  const bool move_wide = (instruction & 0x1F800000u) == 0x12800000u;
  const bool bitfield =
      (instruction & 0x7F800000u) == 0x13000000u ||
      (instruction & 0x7F800000u) == 0x53000000u ||
      (instruction & 0x7F800000u) == 0x33000000u;
  const bool one_source =
      (instruction & 0xFFFF0000u) == 0x5AC00000u ||
      (instruction & 0xFFFF0000u) == 0xDAC00000u;
  const bool sign_extend_word = (instruction & 0xFFFFFC00u) == 0x93407C00u;
  const bool crc =
      (instruction & 0x7FE0C000u) == 0x1AC04000u &&
      (((instruction >> 10) & 0x1Fu) >= 16) &&
      (((instruction >> 10) & 0x1Fu) <= 23);
  const bool scalar_pair = (instruction & 0x3A000000u) == 0x28000000u;
  const bool scalar_unsigned = (instruction & 0x3B000000u) == 0x39000000u;
  const bool scalar_register = (instruction & 0x3B200C00u) == 0x38200800u;
  const bool scalar_unscaled = (instruction & 0x3B200000u) == 0x38000000u;
  const bool scalar_memory =
      scalar_pair || scalar_unsigned || scalar_register || scalar_unscaled;
  const bool load_store_atomic =
      (instruction & 0x3F000000u) == 0x08000000u ||
      (instruction & 0x3B200C00u) == 0x38200000u;
  const bool scalar_fp = IsNativeScalarFpInstruction(instruction);
  const bool integer_vector = IsNativeIntegerVectorInstruction(instruction);
  const bool safe_vector_fp = IsNativeSafeVectorFpInstruction(instruction);
  const bool general_vector_fp = IsNativeGeneralVectorFpInstruction(instruction);
  const bool crypto = IsNativeCryptoInstruction(instruction);
  const bool vector_memory = (instruction & 0x0E000000u) == 0x0C000000u;

  auto rd_bit = [&](void) -> uint32_t {
    const uint32_t rd = instruction & 0x1Fu;
    return rd < 31 ? (1u << rd) : 0;
  };
  if (add_sub_immediate || add_sub_shifted || add_sub_carry ||
      logical_shifted || logical_immediate || move_wide || bitfield ||
      one_source || sign_extend_word || conditional_select || multiply_add ||
      long_multiply || high_multiply || divide || variable_shift || extract ||
      crc) {
    return rd_bit();
  }
  if (conditional_compare) return 0;  // 只写 NZCV
  if (scalar_memory) {
    uint32_t mask = 1u << ((instruction >> 5) & 0x1Fu);  // Rn 可能 writeback
    if (((instruction >> 5) & 0x1Fu) == 31u) mask = 0;
    // 普通 load/store 的 opc 在 [23:22]：00=store，01=LDR，10/11=LDRS/SB/SH/SW。
    // 符号扩展 load 的 bit22 为 0，不能只用 bit22 判断是否 load。
    const bool load = scalar_pair ? ((instruction & 0x00400000u) != 0)
                                  : ((instruction & 0x00C00000u) != 0);
    if (scalar_pair) {
      if (!vector_data && load) {
        const uint32_t rt = instruction & 0x1Fu;
        const uint32_t rt2 = (instruction >> 10) & 0x1Fu;
        if (rt < 31) mask |= (1u << rt);
        if (rt2 < 31) mask |= (1u << rt2);
      }
    } else if (!vector_data && load) {
      const uint32_t rt = instruction & 0x1Fu;
      if (rt < 31) mask |= (1u << rt);
    }
    return mask;
  }
  if (load_store_atomic) {
    // 独占/原子指令的 Rt/状态寄存器语义复杂，保守全部写回。
    return kAllGprs;
  }
  if (scalar_fp) {
    // GPR 目标一定是 Rd(bits0..4)；对只写 FP 的标量指令多算一个 Rd 只会
    // 多写回一次未变化的 GPR，语义安全，且能覆盖 FP16 FMOV 等编码。
    return rd_bit();
  }
  if (integer_vector) {
    // UMOV/SMOV 等 vector->GPR 写 Rd；其他向量指令多算 Rd 也是无害的。
    return rd_bit();
  }
  if (safe_vector_fp || general_vector_fp || crypto) return rd_bit();
  if (vector_memory) {
    const uint32_t rn = (instruction >> 5) & 0x1Fu;
    return rn < 31 ? (1u << rn) : 0;
  }
  return kAllGprs;  // 未知编码不冒险：整组写回
}

uint32_t RewriteNativeInstructionGprs(uint32_t instruction, int alias) {
  if (alias < 0) return instruction;
  NativeGprPlan plan;
  if (!ClassifyNativeInstructionGprFields(instruction, &plan)) return instruction;
  for (uint8_t i = 0; i < plan.count; ++i) {
    const int shift = plan.shifts[i];
    if (plan.Field(instruction, shift) == 18) {
      instruction = (instruction & ~(0x1Fu << shift)) |
                    (static_cast<uint32_t>(alias) << shift);
    }
  }
  return instruction;
}

}  // namespace nestvm::nativevm
