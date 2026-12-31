#pragma once

#if defined(__APPLE__) && !defined(_XOPEN_SOURCE)
#define _XOPEN_SOURCE 700
#define _DARWIN_C_SOURCE 1
#endif

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <setjmp.h>
#include <signal.h>
#include <string>

#include "nativevm/a64_cpu.h"
#include "nativevm/a64_cpu_internal.h"

// a64_cpu_jit.cc 拆分后的内部共享声明：
//   a64_cpu_jit.cc         JIT 预算/统计/日志/直方图（主入口）
//   a64_cpu_jit_insn.cc    A64 指令分类与 GPR 计划（解释器/编译器共用）
//   a64_cpu_jit_fault.cc   JIT 故障信号处理与诊断导出
//   a64_cpu_jit_compile.cc A64Cpu 代码块编译与代码内存管理
//   a64_cpu_jit_run.cc     A64 块运行循环与 watch/probe 钩子
namespace nestvm::nativevm {

// 进程级 JIT 调试探针全局（module_loader 写入）
extern uint64_t g_debug_nojit_begin;
extern uint64_t g_debug_nojit_end;
extern uint64_t g_probe_gray_raster;
extern uint64_t g_probe_map_scale;
extern uint64_t g_probe_map_affine;
extern uint64_t g_probe_map_trans;
extern int g_probe_gray_n;
extern int g_probe_map_n;
extern uint64_t g_probe_last_scale_dst;
extern int g_probe_last_scale_count;

#if defined(__aarch64__)
constexpr size_t kNativeBlockLimit = kA64JitNativeBlockLimit;

struct JitFaultScope {
  sigjmp_buf jump = {};
  JitFaultScope* previous = nullptr;
  A64Cpu* cpu = nullptr;
  uintptr_t code_begin = 0;
  uintptr_t code_end = 0;
  const NativeInstructionLocation* instructions = nullptr;
  size_t instruction_count = 0;
  uint64_t block_pc = 0;
  volatile sig_atomic_t faulted = 0;
  volatile sig_atomic_t signal_number = 0;
  volatile uint64_t fault_address = 0;
  volatile uint64_t guest_pc = 0;
  volatile A64FaultKind fault_kind = A64FaultKind::kNone;
  uintptr_t host_frame = 0;
  uint64_t guest_sp_entry = 0;
  int guest_x18_host_reg = -1;
  // 连续块链式执行时，故障恢复与统计需要针对「当前正在执行的块」。
  volatile sig_atomic_t restore_host_fp = 0;
  volatile uint64_t saved_host_fpcr = 0;
  volatile uint64_t saved_host_fpsr = 0;
  volatile uint64_t completed_blocks = 0;
  volatile uint64_t completed_ops = 0;
};

extern thread_local JitFaultScope* current_jit_fault_scope;
void EnsureJitFaultHandlers();
void EnsureThreadSignalStack();
void NoteJitHandlerDrift();
void TraceJitFaultText(const char* text);
void TraceJitFaultSignal(const char* prefix, int signal_number, uint64_t value);
uint64_t ResolveJitGuestPcFrom(const NativeInstructionLocation* instructions,
                               size_t instruction_count, uint64_t code_begin,
                               uint64_t code_end, uint64_t block_pc,
                               uint64_t host_pc, uint32_t* guest_instruction);
bool TryRecoverJitFault(int signal_number, siginfo_t* info, void* raw_context,
                        JitFaultScope* scope);
void HandleJitFault(int signal_number, siginfo_t* info, void* raw_context);
#endif  // defined(__aarch64__)

#if defined(__ANDROID__)
bool JitOverlapCheckEnabled();
#endif

// ---- 统计 / 诊断（a64_cpu_jit.cc）----
struct JitShapeStats {
  std::atomic<uint64_t> blocks{0};
  std::atomic<uint64_t> fp_blocks{0};
  std::atomic<uint64_t> recompiles{0};
  std::atomic<uint64_t> guest_insns{0};
  std::atomic<uint64_t> prologue_insns{0};
  std::atomic<uint64_t> body_insns{0};
  std::atomic<uint64_t> tail_insns{0};
  std::atomic<uint64_t> evict_budget{0};
  std::atomic<uint64_t> evict_cap{0};
  std::atomic<uint64_t> evict_chunks{0};
  std::atomic<uint64_t> single_insn_blocks{0};
  std::atomic<uint64_t> shared_hits{0};
};
extern JitShapeStats g_jit_shape;
extern std::atomic<uint64_t> g_code_epoch_bumps;
extern std::atomic<uint64_t> g_publish_dups;
extern std::atomic<uint64_t> g_epoch_full;
extern std::atomic<uint64_t> g_epoch_range;
constexpr uint32_t kChainCacheBits = 12;
constexpr uint32_t kChainCacheSetBits = 11;
constexpr uint32_t kChainCacheWays = 2;
size_t ChainCacheIndex(uint64_t key);
bool NoteJitPc(uint64_t pc);
bool NoteJitPcGlobal(uint64_t pc);
bool MaybeJitPcGlobal(uint64_t pc);
// 全局共享 JIT 块缓存与代码池（a64_cpu_jit_shared.cc）
bool AllocateSharedJitCode(size_t code_size, bool allow_over_budget,
                           uint8_t** code, uint8_t** code_rw,
                           size_t* mapped_size, bool* dual_mapped,
                           std::string* error);
void ReleaseSharedJitCodeExtent(uint8_t* code, size_t size);
NativeBlock* LookupSharedNativeBlock(uintptr_t address_space_key,
                                     uint64_t guest_pc, uint64_t code_epoch);
NativeBlock* PublishSharedNativeBlock(NativeBlock* candidate);
void ReleaseSharedNativeBlock(NativeBlock* block);
void ReleaseSharedNativeBlocks(const std::vector<NativeBlock*>& blocks);
void TouchSharedNativeBlocks(const std::vector<NativeBlock*>& blocks);
// 从全局共享缓存按 LRU 淘汰无租约（仅缓存引用）的块，释放代码区间与块名额。
// address_space_key != 0 时只淘汰该地址空间；返回实际淘汰块数。
size_t EvictSharedJitCache(uintptr_t address_space_key, size_t min_blocks,
                           size_t min_bytes);
void PrivatizeSharedJitCodeAfterForkChild();
extern std::atomic<uint64_t> g_jit_unique_pcs;
void MaybeLogJitShape();
size_t CountJitPcBloom();
bool JitBudgetEvictEnabled();
bool JitMandatoryRecycleEnabled();
bool JitChainDisabled();
void MaybeLogJitMem();
void RecordBoundaryInstruction(uint32_t instruction);
void RecordUnsupportedInstruction(uint32_t instruction);
extern std::atomic<uint64_t> g_jit_code_budget_refusals;
extern std::atomic<uint64_t> g_jit_block_evictions;
// mandatory 块单次回收上限：只要腾出本块所需空间就立刻返回，上限只防碎片下
// 把整线程块表清空。
constexpr size_t kMandatoryRecycleCap = 32;

// ---- A64 指令分类 / GPR 计划（a64_cpu_jit_insn.cc）----
// 指令中真实承载通用寄存器编号的 5-bit 字段（Rd/Rn/Rm/Ra/Rt）位置。
// 仅把这些字段里的 guest x18 重写到宿主别名寄存器，不能动立即数/操作码
// 位段——它们有时恰好也等于 18。
struct NativeGprPlan {
  uint8_t shifts[8] = {};
  uint8_t count = 0;

  void Add(int shift) {
    if (count < sizeof(shifts)) shifts[count++] = static_cast<uint8_t>(shift);
  }
  uint32_t Field(uint32_t instruction, int shift) const {
    return (instruction >> shift) & 0x1Fu;
  }
  bool AnyFieldIs18(uint32_t instruction) const {
    for (uint8_t i = 0; i < count; ++i) {
      if (Field(instruction, shifts[i]) == 18) return true;
    }
    return false;
  }
};

bool ClassifyNativeInstructionGprFields(uint32_t instruction,
                                        NativeGprPlan* plan);
bool IsNativeIntegerVectorInstruction(uint32_t instruction);
bool IsNativeScalarFpToIntegerInstruction(uint32_t instruction);
bool IsNativeScalarFpInstruction(uint32_t instruction);
bool IsNativeSafeVectorFpInstruction(uint32_t instruction);
bool IsNativeGeneralVectorFpInstruction(uint32_t instruction);
uint32_t HostCryptoFeatures();
bool IsNativeCryptoInstruction(uint32_t instruction);
bool IsNativeTrappingVectorFpInstruction(uint32_t instruction);

inline bool IsInterpreterColdSafe(uint32_t instruction) {
  if ((instruction & 0x0E000000u) == 0x0E000000u) return false;  // SIMD/FP
  if ((instruction & 0x3F000000u) == 0x08000000u) return false;  // LDXR/STXR 独占
  if ((instruction & 0x3F000000u) == 0x38000000u) return false;  // LSE 原子
  if ((instruction & 0xFF000000u) == 0xD5000000u) return false;  // MRS/MSR
  if ((instruction & 0xFF000000u) == 0xD4000000u) return false;  // 异常/系统指令
  if ((instruction & 0xBF000000u) == 0x0C000000u) return false;  // SIMD 结构化访存
  return true;
}

inline size_t NativeBlockCacheSlot(uint64_t pc) {
  constexpr uint32_t bits = 9;  // 2^9 == A64Cpu::kNativeBlockCacheSize
  const uint32_t hash =
      static_cast<uint32_t>(pc >> 2) * 2654435761u;
  return static_cast<size_t>(hash >> (32 - bits));
}
bool IsNativeRuntimeBoundary(uint32_t instruction);
bool IsNativeNoOpInstruction(uint32_t instruction);
bool IsNativeTerminator(uint32_t instruction);
bool IsNativeSystemRegisterInstruction(uint32_t instruction);
uint32_t NativeInstructionGprUsageMask(uint32_t instruction);
// 本指令可能写回的 guest GPR(x0-x28) 位掩码；保守覆盖（宁可多算不可漏算）。
// JIT epilogue 只需把本块实际可能修改的 GPR 写回上下文，未修改的寄存器
// 在上一次块边界写回的值仍然有效，可把每块尾部 29 次 store 缩为通常 2-5 次。
uint32_t NativeInstructionWrittenGprMask(uint32_t instruction);
uint32_t RewriteNativeInstructionGprs(uint32_t instruction, int alias);

// ---- 线程上下文偏移与宿主指令编码器（仅 AArch64 宿主）----
#if defined(__aarch64__)
constexpr int kThreadSpOffset =
    static_cast<int>(offsetof(A64ThreadContext, sp));
constexpr int kThreadPcOffset =
    static_cast<int>(offsetof(A64ThreadContext, pc));
constexpr int kThreadNzcvOffset =
    static_cast<int>(offsetof(A64ThreadContext, nzcv));
constexpr int kThreadFpcrOffset =
    static_cast<int>(offsetof(A64ThreadContext, fpcr));
constexpr int kThreadFpsrOffset =
    static_cast<int>(offsetof(A64ThreadContext, fpsr));
constexpr int kThreadDaifOffset =
    static_cast<int>(offsetof(A64ThreadContext, daif));
constexpr int kThreadTpidrOffset =
    static_cast<int>(offsetof(A64ThreadContext, tpidr_el0));
constexpr int kThreadTpidrroOffset =
    static_cast<int>(offsetof(A64ThreadContext, tpidrro_el0));
constexpr int kThreadVectorOffset =
    static_cast<int>(offsetof(A64ThreadContext, vector));
constexpr int kThreadActiveMetaOffset =
    static_cast<int>(offsetof(A64ThreadContext, active_jit_meta));
constexpr int kThreadDiagChainSrcMetaOffset =
    static_cast<int>(offsetof(A64ThreadContext, diag_chain_src_meta));
constexpr int kThreadDiagChainDstOffset =
    static_cast<int>(offsetof(A64ThreadContext, diag_chain_dst_pc));
constexpr int kThreadDiagChainSeqOffset =
    static_cast<int>(offsetof(A64ThreadContext, diag_chain_seq));
constexpr int kThreadDirectBloomOffset =
    static_cast<int>(offsetof(A64ThreadContext, direct_entry_bloom));
constexpr int kThreadInlineChainHitsOffset =
    static_cast<int>(offsetof(A64ThreadContext, inline_chain_hits));

constexpr uint32_t EncodeStpX(int rt, int rt2, int rn, int32_t offset) {
  return 0xA9000000u | ((static_cast<uint32_t>(offset / 8) & 0x7Fu) << 15) |
         (static_cast<uint32_t>(rt2) << 10) |
         (static_cast<uint32_t>(rn) << 5) | static_cast<uint32_t>(rt);
}

constexpr uint32_t EncodeLdpX(int rt, int rt2, int rn, int32_t offset) {
  return 0xA9400000u | ((static_cast<uint32_t>(offset / 8) & 0x7Fu) << 15) |
         (static_cast<uint32_t>(rt2) << 10) |
         (static_cast<uint32_t>(rn) << 5) | static_cast<uint32_t>(rt);
}

constexpr uint32_t EncodeStpD(int rt, int rt2, int rn, int32_t offset) {
  return 0x6D000000u | ((static_cast<uint32_t>(offset / 8) & 0x7Fu) << 15) |
         (static_cast<uint32_t>(rt2) << 10) |
         (static_cast<uint32_t>(rn) << 5) | static_cast<uint32_t>(rt);
}

constexpr uint32_t EncodeLdpD(int rt, int rt2, int rn, int32_t offset) {
  return 0x6D400000u | ((static_cast<uint32_t>(offset / 8) & 0x7Fu) << 15) |
         (static_cast<uint32_t>(rt2) << 10) |
         (static_cast<uint32_t>(rn) << 5) | static_cast<uint32_t>(rt);
}

constexpr uint32_t EncodeStpQ(int rt, int rt2, int rn, int32_t offset) {
  return 0xAD000000u | ((static_cast<uint32_t>(offset / 16) & 0x7Fu) << 15) |
         (static_cast<uint32_t>(rt2) << 10) |
         (static_cast<uint32_t>(rn) << 5) | static_cast<uint32_t>(rt);
}

constexpr uint32_t EncodeLdpQ(int rt, int rt2, int rn, int32_t offset) {
  return 0xAD400000u | ((static_cast<uint32_t>(offset / 16) & 0x7Fu) << 15) |
         (static_cast<uint32_t>(rt2) << 10) |
         (static_cast<uint32_t>(rn) << 5) | static_cast<uint32_t>(rt);
}

constexpr uint32_t EncodeStrX(int rt, int rn, int32_t offset) {
  return 0xF9000000u |
         ((static_cast<uint32_t>(offset / 8) & 0xFFFu) << 10) |
         (static_cast<uint32_t>(rn) << 5) | static_cast<uint32_t>(rt);
}

constexpr uint32_t EncodeLdrX(int rt, int rn, int32_t offset) {
  return 0xF9400000u |
         ((static_cast<uint32_t>(offset / 8) & 0xFFFu) << 10) |
         (static_cast<uint32_t>(rn) << 5) | static_cast<uint32_t>(rt);
}

constexpr uint32_t EncodeStrW(int rt, int rn, int32_t offset) {
  return 0xB9000000u |
         ((static_cast<uint32_t>(offset / 4) & 0xFFFu) << 10) |
         (static_cast<uint32_t>(rn) << 5) | static_cast<uint32_t>(rt);
}

constexpr uint32_t EncodeLdrW(int rt, int rn, int32_t offset) {
  return 0xB9400000u |
         ((static_cast<uint32_t>(offset / 4) & 0xFFFu) << 10) |
         (static_cast<uint32_t>(rn) << 5) | static_cast<uint32_t>(rt);
}

constexpr uint32_t EncodeStrQ(int rt, int rn, int32_t offset) {
  return 0x3D800000u |
         ((static_cast<uint32_t>(offset / 16) & 0xFFFu) << 10) |
         (static_cast<uint32_t>(rn) << 5) | static_cast<uint32_t>(rt);
}

constexpr uint32_t EncodeLdrQ(int rt, int rn, int32_t offset) {
  return 0x3DC00000u |
         ((static_cast<uint32_t>(offset / 16) & 0xFFFu) << 10) |
         (static_cast<uint32_t>(rn) << 5) | static_cast<uint32_t>(rt);
}

constexpr uint32_t EncodeMovX(int rd, int rm) {
  return 0xAA0003E0u | (static_cast<uint32_t>(rm) << 16) |
         static_cast<uint32_t>(rd);
}

constexpr uint32_t EncodeMsrX(int system_register, int rt) {
  return 0xD5100000u | (static_cast<uint32_t>(system_register) << 5) |
         static_cast<uint32_t>(rt);
}

constexpr uint32_t EncodeMrsX(int system_register, int rt) {
  return 0xD5300000u | (static_cast<uint32_t>(system_register) << 5) |
         static_cast<uint32_t>(rt);
}

constexpr uint32_t EncodeMovzX(int rd, uint16_t immediate, int shift) {
  return 0xD2800000u |
         (static_cast<uint32_t>(shift / 16) << 21) |
         (static_cast<uint32_t>(immediate) << 5) |
         static_cast<uint32_t>(rd);
}

constexpr uint32_t EncodeMovkX(int rd, uint16_t immediate, int shift) {
  return 0xF2800000u |
         (static_cast<uint32_t>(shift / 16) << 21) |
         (static_cast<uint32_t>(immediate) << 5) |
         static_cast<uint32_t>(rd);
}

constexpr uint32_t EncodeLslW(int rd, int rn, unsigned shift) {
  return 0x53000000u | (((32u - shift) & 0x1Fu) << 16) |
         (((31u - shift) & 0x1Fu) << 10) | (static_cast<uint32_t>(rn) << 5) |
         static_cast<uint32_t>(rd);
}

constexpr uint32_t EncodeLsrW(int rd, int rn, unsigned shift) {
  return 0x53000000u | ((shift & 0x1Fu) << 16) | (31u << 10) |
         (static_cast<uint32_t>(rn) << 5) | static_cast<uint32_t>(rd);
}

constexpr uint32_t EncodeLsrX(int rd, int rn, unsigned shift) {
  return 0xD3400000u | ((shift & 0x3Fu) << 16) | (63u << 10) |
         (static_cast<uint32_t>(rn) << 5) | static_cast<uint32_t>(rd);
}

constexpr uint32_t EncodeLslX(int rd, int rn, unsigned shift) {
  return 0xD3400000u | (((64u - shift) & 0x3Fu) << 16) |
         (((63u - shift) & 0x3Fu) << 10) |
         (static_cast<uint32_t>(rn) << 5) | static_cast<uint32_t>(rd);
}

constexpr uint32_t EncodeEorX(int rd, int rn, int rm) {
  return 0xCA000000u | (static_cast<uint32_t>(rm) << 16) |
         (static_cast<uint32_t>(rn) << 5) | static_cast<uint32_t>(rd);
}

constexpr uint32_t EncodeAddXShifted(int rd, int rn, int rm, unsigned shift) {
  return 0x8B000000u | (static_cast<uint32_t>(rm) << 16) |
         ((shift & 0x3Fu) << 10) | (static_cast<uint32_t>(rn) << 5) |
         static_cast<uint32_t>(rd);
}

constexpr uint32_t EncodeSubXImm(int rd, int rn, uint32_t immediate) {
  return 0xD1000000u | ((immediate & 0xFFFu) << 10) |
         (static_cast<uint32_t>(rn) << 5) | static_cast<uint32_t>(rd);
}

constexpr uint32_t EncodeBCond(unsigned condition, int32_t offset) {
  return 0x54000000u |
         ((static_cast<uint32_t>(offset / 4) & 0x7FFFFu) << 5) |
         (condition & 0xFu);
}

constexpr uint32_t EncodeB(int32_t offset) {
  return 0x14000000u | (static_cast<uint32_t>(offset / 4) & 0x03FFFFFFu);
}

constexpr uint32_t EncodeCbz(int rt, int32_t offset, bool width64,
                             bool not_zero) {
  return (width64 ? 0xB4000000u : 0x34000000u) |
         (not_zero ? 0x01000000u : 0u) |
         ((static_cast<uint32_t>(offset / 4) & 0x7FFFFu) << 5) |
         static_cast<uint32_t>(rt);
}

constexpr uint32_t EncodeTbz(int rt, unsigned bit, int32_t offset,
                             bool not_zero) {
  return 0x36000000u | (not_zero ? 0x01000000u : 0u) |
         ((bit >> 5) << 31) | ((bit & 0x1Fu) << 19) |
         ((static_cast<uint32_t>(offset / 4) & 0x3FFFu) << 5) |
         static_cast<uint32_t>(rt);
}
#endif  // defined(__aarch64__)

}  // namespace nestvm::nativevm
