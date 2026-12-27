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

// A64Cpu 的 JIT 代码块编译与代码内存（RX/RW 双映射、回收、淘汰）管理。

void A64Cpu::PrivatizeJitCodeAfterForkChild() {
  PrivatizeSharedJitCodeAfterForkChild();
}

void A64Cpu::ReleaseNativeCodeExtent(uint8_t* code, size_t size) {
  ReleaseSharedJitCodeExtent(code, size);
}

thread_local int t_jit_evict_reason = 0;
bool A64Cpu::EvictOldestNativeBlockForSpace(size_t aligned_size,
                                            size_t max_evictions,
                                            bool require_cold) {
  // 近似 LRU：从队首采样，淘汰 last_use_tick 最小者，其余重新排到队尾。
  // 原实现是纯 FIFO（按编译时间），热点老块先被淘汰、随后立刻重编译
  // （run138：重编译 59%、budget_refusals 1600 万、淘汰 10 万次）。预算回收
  // （require_cold）时把样本从 8 放宽到 128：队首 8 项常是线程常驻热循环块，
  // 只看 8 个会在它们身上卡死后一直拒绝新块（run224 实测头 8 项全热后淘汰
  // 停摆、30s 内 210 万次拒绝），多扫一些才能翻到早期已冷的初始化路径块。
  size_t evicted_count = 0;
  while (!native_block_order_.empty()) {
    if (evicted_count >= max_evictions) break;
    uint64_t victim_pc = 0;
    uint64_t victim_id = 0;
    uint32_t victim_tick = 0;
    bool have_victim = false;
    uint64_t hot_pc = 0;
    uint64_t hot_id = 0;
    uint32_t hot_tick = 0;
    bool have_hot = false;
    const size_t sample_limit = require_cold ? 128 : 8;
    for (size_t sample = 0; sample < sample_limit && !native_block_order_.empty();
         ++sample) {
      const auto [pc, id] = native_block_order_.front();
      native_block_order_.pop_front();
      auto it = native_blocks_.find(pc);
      if (it == native_blocks_.end() || it->second.compile_id != id) {
        continue;
      }
      const uint32_t tick = it->second.last_use_tick;
      // 其他线程仍持有该共享块的租约时，释放本线程租约不会归还全局名额；
      // 若把它计作一次成功淘汰，后续重编译会反复摘除/重挂同一共享块，
      // 多 App 切换时表现为 evictions/budget_refusals 持续飙升而块驻留不降。
      // 这类块留给最后一个持有者释放（或其挂起时统一 Purge），这里只挑
      // 本线程独占（ref_count==1）的块作为 victim。
      if (it->second.block != nullptr &&
          it->second.block->ref_count.load(std::memory_order_relaxed) > 1) {
        native_block_order_.push_back({pc, id});
        continue;
      }
      if (require_cold) {
        // 预算回收只淘汰本线程确实已冷的块：刚执行过的块（tick 差距小于一个
        // 活跃工作集窗口）保留，宁可直接拒绝新块留在解释器，也不要把热块
        // 挤掉后立刻重编译（此前会在 200+ 线程间形成重编译风暴）。
        // tick 按「块执行次数」在单线程内递增；8192 对高频循环线程只相当于
        // 几毫秒，会把仍在周期执行的工作集误判为冷块。取 ~1M 次块执行作为
        // 冷窗口（线程真正切换阶段/空闲后才回收），配合拒绝编译避免抖动。
        if (it->second.mandatory) {
          native_block_order_.push_back({pc, id});
          continue;
        }
        // tick==0 表示编译后从未再次执行（典型的一次性初始化路径），按最冷
        // 处理；此前跳过 tick==0，配合 1M 的冷窗口导致新线程/短命线程在全局
        // 块上限后永远回收不出名额，所有新代码退回解释器（doCommandNative
        // 单次 6 秒）。冷窗口改为可调（debug.nestvm.jitcoldgap，默认 4096 次
        // 块执行），按块执行次数衡量最近活跃工作集，避免把 1M 次当阈值。
        const uint32_t cold_gap = [] {
          uint32_t gap = 65536;
#if defined(__ANDROID__)
          char value[PROP_VALUE_MAX] = {};
          if (__system_property_get("debug.nestvm.jitcoldgap", value) > 0) {
            const long parsed = std::strtol(value, nullptr, 10);
            if (parsed > 0 && parsed <= (1L << 30)) {
              gap = static_cast<uint32_t>(parsed);
            }
          }
#endif
          return gap;
        }();
        const uint32_t tick_gap =
            tick == 0 ? 0xFFFFFFFFu
                      : (jit_use_tick_ >= tick ? jit_use_tick_ - tick : jit_use_tick_);
        if (tick_gap < cold_gap) {
          native_block_order_.push_back({pc, id});
          // 冷窗口内没有冷块时退化为采样 LRU（见循环后的兜底）：只要不是
          // mandatory 块，仍可淘汰本线程最久未执行的块，避免线程在全局上限
          // 处完全退回解释器（此前高德 doCommandNative 单次 6 秒）。
          if (!have_hot || tick < hot_tick) {
            hot_pc = pc;
            hot_id = id;
            hot_tick = tick;
            have_hot = true;
          }
          continue;
        }
        // 冷块优先按实际 tick 排序：tick==0 最冷（victim_tick=0）。
        if (tick == 0) {
          victim_pc = pc;
          victim_id = id;
          victim_tick = 0;
          have_victim = true;
          break;
        }
      }
      if (!have_victim || tick < victim_tick) {
        if (have_victim) native_block_order_.push_back({victim_pc, victim_id});
        victim_pc = pc;
        victim_id = id;
        victim_tick = tick;
        have_victim = true;
      } else {
        native_block_order_.push_back({pc, id});
      }
    }
    if (!have_victim) {
      // 全局/预算上限时绝不退化为淘汰热块：热块被挤出后立刻重编译，多 App
      // 并发下会形成持续 thrash（实测 compiles 42 万、recompiles 70%）。
      // 没有冷块就拒绝新编译，让新热点暂留在解释器，等本线程/其他后台会话
      // 挂起释放租约后再恢复 JIT。
      (void)have_hot;
      break;
    }
    auto evicted = native_blocks_.find(victim_pc);
    if (evicted == native_blocks_.end() ||
        evicted->second.compile_id != victim_id) {
      continue;
    }
    NativeBlock* evicted_block = evicted->second.block;
    const uint64_t key = evicted_block->meta.chain_key;
    const size_t index = ChainCacheIndex(key);
    if (chain_cache_ != nullptr) {
      ChainCacheEntry& entry = chain_cache_[index];
      if (entry.meta == &evicted_block->meta) {
        entry.key = 0;
        entry.meta = nullptr;
        entry.entry = 0;
      }
    }
    ReleaseSharedNativeBlock(evicted_block);
    native_blocks_.erase(evicted);
    g_jit_block_evictions.fetch_add(1, std::memory_order_relaxed);
    if (t_jit_evict_reason == 0) g_jit_shape.evict_budget.fetch_add(1, std::memory_order_relaxed);
    else if (t_jit_evict_reason == 1) g_jit_shape.evict_cap.fetch_add(1, std::memory_order_relaxed);
    else g_jit_shape.evict_chunks.fetch_add(1, std::memory_order_relaxed);
    ++evicted_count;
    ++native_block_table_epoch_;
  }
  (void)aligned_size;
  return evicted_count != 0;
}

bool A64Cpu::AllocateNativeCode(size_t code_size, uint8_t** code,
                                uint8_t** code_rw, size_t* mapped_size,
                                bool* dual_mapped, std::string* error,
                                bool mandatory) {
  const bool allow_over_budget = mandatory;
  for (int attempt = 0; attempt < 8; ++attempt) {
    if (AllocateSharedJitCode(code_size, allow_over_budget, code, code_rw,
                              mapped_size, dual_mapped, error)) {
      return true;
    }
    // 预算满：只尝试回收本线程确实已冷的租约（共享块可能仍被其他线程持有，
    // 只有引用计数归零才会真正释放代码内存与全局名额）。回收不到就拒绝。
    if (!mandatory && JitBudgetEvictEnabled() &&
        error != nullptr &&
        error->find("budget exhausted") != std::string::npos) {
      if (EvictOldestNativeBlockForSpace(1, 1, /*require_cold=*/true)) {
        continue;
      }
    }
    break;
  }
  return false;
}

bool A64Cpu::CompileNativeBlock(uint64_t guest_pc,
                                size_t max_instructions,
                                std::string* error) {
#if !defined(__aarch64__)
  (void)guest_pc;
  (void)max_instructions;
  if (error != nullptr) *error = "nativevm: AArch64 JIT requires ARM64 host";
  return false;
#else
  auto is_conditional_branch = [](uint32_t instruction) {
    return (instruction & 0xFF000010u) == 0x54000000u ||
           (instruction & 0x7E000000u) == 0x34000000u ||
           (instruction & 0x7E000000u) == 0x36000000u;
  };
  const uint64_t shared_epoch = address_space_.CodeEpoch();
  const uintptr_t space_key = reinterpret_cast<uintptr_t>(&address_space_);
  // 编译期初始 tick 用当前执行计数而非 0：0 语义是"编译后从未执行"的最冷块，
  // 新编译块尚未跑第一遍前会在下一轮上限回收中被当成最冷 victim 立即淘汰，
  // 多 App 并发时造成刚编译就回收的编译风暴。首次真正执行后 tick 照常刷新。
  const uint32_t initial_tick =
      jit_use_tick_ == 0 ? 1u : (jit_use_tick_ & 0x7FFFFFFFu);
  // 0) 全局共享缓存命中：同一 (GuestAddressSpace, guest_pc, code_epoch) 已由
  //    其他线程编译过就直接建立本线程租约，完全跳过解码与代码生成。
  if (NativeBlock* shared =
          LookupSharedNativeBlock(space_key, guest_pc, shared_epoch)) {
    const uint32_t compile_id = ++native_block_compile_seq_;
    auto old = native_blocks_.find(guest_pc);
    if (old != native_blocks_.end()) {
      if (old->second.block != nullptr) {
        NativeBlock* old_block = old->second.block;
        const size_t old_index = ChainCacheIndex(old_block->meta.chain_key);
        if (chain_cache_ != nullptr &&
            chain_cache_[old_index].meta == &old_block->meta) {
          chain_cache_[old_index].key = 0;
          chain_cache_[old_index].meta = nullptr;
          chain_cache_[old_index].entry = 0;
        }
        ReleaseSharedNativeBlock(old_block);
      }
      old->second = NativeBlockLease{shared, compile_id, initial_tick, compile_mandatory_};
    } else {
      native_blocks_.insert_or_assign(
          guest_pc, NativeBlockLease{shared, compile_id, initial_tick, compile_mandatory_});
    }
    ++native_block_table_epoch_;
    native_block_order_.push_back({guest_pc, compile_id});
    g_jit_shape.shared_hits.fetch_add(1, std::memory_order_relaxed);
    return true;
  }
  // 1) 全局共享块名额预检（在解码/代码生成之前）：上限已满时只尝试回收本
  //    线程冷租约；回收不到就立刻拒绝（留在解释器），不再把热块挤出重编译。
  const bool caps_enabled = A64JitHotnessThreshold() != 0;
  if (!compile_mandatory_ &&
      A64JitBlockCountStorage().load(std::memory_order_relaxed) >=
          A64JitGlobalBlockLimit()) {
    t_jit_evict_reason = 0;
    bool reclaimed = false;
    if (JitBudgetEvictEnabled() &&
        EvictOldestNativeBlockForSpace(1, 4, /*require_cold=*/true) &&
        A64JitBlockCountStorage().load(std::memory_order_relaxed) <
            A64JitGlobalBlockLimit()) {
      reclaimed = true;
      ++native_block_table_epoch_;
    }
    if (!reclaimed) {
      A64JitBudgetRefusalStorage().fetch_add(1, std::memory_order_relaxed);
      if (error != nullptr) *error = "nativevm: JIT block budget exhausted";
      return false;
    }
  }
  // 编译热点的临时缓冲按线程复用：收紧后的块预算会持续淘汰/重编，每次编译
  // 都新分配 guest_instructions/code 两个 vector 会在多线程下制造每秒数万个
  // 小分配与分配器锁竞争（实测 80s 内 ~3.5M 次、~3.7GB churn）。
  static thread_local std::vector<uint32_t> guest_instructions;
  guest_instructions.clear();
  uint64_t pc = guest_pc;
  bool has_terminator = false;
  bool runtime_boundary = false;
  bool uses_fp_or_vector = false;
  for (size_t count = 0; count < max_instructions; ++count) {
    uint32_t instruction = 0;
    if (!address_space_.ReadU32(pc, &instruction)) break;
    if (!IsNativeCompilableInstruction(instruction)) {
      A64JitFallbackStorage().fetch_add(1, std::memory_order_relaxed);
      RecordUnsupportedInstruction(instruction);
      A64JitUnsupportedPcStorage().store(pc, std::memory_order_relaxed);
      A64JitUnsupportedInstructionStorage().store(
          instruction, std::memory_order_relaxed);
      break;
    }
    // 运行期边界指令必须留给 C++ 分派，不把它和后续指令编进同一个
    // 原生块；块首即为边界时保留原有单指令边界块语义。
    if (IsNativeRuntimeBoundary(instruction)) {
      if (count == 0) {
        guest_instructions.push_back(instruction);
        has_terminator = true;
        runtime_boundary = true;
      }
      break;
    }
    // 仅当块内确实出现 FP/SIMD/向量或系统寄存器指令时才切换并保存宿主
    // FPCR/FPSR 与向量寄存器；纯整数块可跳过 32 个 Q 寄存器的装载/回写和
    // 宿主 q8-q15 保存，显著降低解释热点循环时每块的固定开销。
    if (!uses_fp_or_vector &&
        (((instruction & 0x0E000000u) == 0x0E000000u) ||
         (((instruction & 0x0A000000u) == 0x08000000u) &&
          (instruction & 0x04000000u) != 0) ||
         IsNativeScalarFpInstruction(instruction) ||
         IsNativeCryptoInstruction(instruction) ||
         (IsNativeSystemRegisterInstruction(instruction) &&
          (((instruction >> 5) & 0xFFFFu) == 0xDA20u ||
           ((instruction >> 5) & 0xFFFFu) == 0xDA21u)))) {
      uses_fp_or_vector = true;
    }
    guest_instructions.push_back(instruction);
    pc += 4;
    // 条件分支不再截断块：未跳转路径继续顺序翻译，跳转目标在块内则直接
    // 宿主机内分支，块外则走块尾退出桩写回目标 PC。只有无条件分支、
    // 跳转/调用寄存器等真正改变控制流且无法继续顺序执行的指令才终止块。
    if (IsNativeTerminator(instruction) && !is_conditional_branch(instruction)) {
      has_terminator = true;
      runtime_boundary = false;
      break;
    }
  }
  if (guest_instructions.empty()) {
    if (error != nullptr) {
      *error = "nativevm: no native-compilable instruction at block entry";
    }
    return false;
  }
  // 「必须编译」仅针对解释器已经真实报过缺口（kIll/unsupported）的块：
  // 由 force_jit 布防后走 compile_mandatory_。此前把所有含 FP/SIMD/原子/
  // MRS 的块都预判为 mandatory 会绕过进程代码预算，实测 24MB 预算下
  // jit_live 仍涨到 40–64MB；现在这些块与其他块一样受预算约束，留在解释器
  // 里执行，一旦解释器真遇到不支持的指令会自动布防强制编译，不丢正确性。
  const bool forced = compile_mandatory_;
  compile_mandatory_ = false;
  bool mandatory = forced;

  // guest x18 是普通通用寄存器（AAPCS64 虽列为平台寄存器，手写汇编/加密
  // 代码仍可自由使用），但宿主 x18 被 JIT 固定用作帧指针。若块内引用了
  // guest x18，就为本块挑一个块内未使用的宿主 GPR 作为别名，在块入口从
  // 上下文装载 guest x18、块出口写回；块内所有 guest x18 操作数重写到该
  // 别名，宿主 x18 帧指针保持不变。
  uint32_t used_gpr_mask = 0;
  for (uint32_t instruction : guest_instructions) {
    used_gpr_mask |= NativeInstructionGprUsageMask(instruction);
  }
  int guest_x18_alias = -1;
  if ((used_gpr_mask & (1u << 18)) != 0) {
    static constexpr int kAliasCandidates[] = {
        19, 20, 21, 22, 23, 24, 25, 26, 27, 28,
        0,  1,  2,  3,  4,  5,  6,  7,  8,  9,
        10, 11, 12, 13, 14, 15, 16, 17};
    for (int candidate : kAliasCandidates) {
      if ((used_gpr_mask & (1u << candidate)) == 0) {
        guest_x18_alias = candidate;
        break;
      }
    }
    if (guest_x18_alias < 0) {
      if (error != nullptr) {
        *error = "nativevm: no free host register for guest x18";
      }
      return false;
    }
  }
  auto map_gpr = [&](int reg) {
    return reg == 18 ? guest_x18_alias : reg;
  };

  // 预算预检：代码生成是每块最贵的部分（60+ 条固定 prologue/epilogue 加
  // 指令翻译）；预算已满且本线程没有确实已冷的可回收块时直接拒绝，避免
  // 「完整编译后才发现没额度」在拒绝重试路径上反复烧 CPU 与分配器。
  if (!mandatory) {
    const size_t est_bytes =
        4 * (90 + 10 * static_cast<size_t>(guest_instructions.size()));
    if (A64JitCodeLiveBytesStorage().load(std::memory_order_relaxed) +
            static_cast<int64_t>(est_bytes) >
        A64JitCodeBudget()) {
      t_jit_evict_reason = 0;
      if (!(JitBudgetEvictEnabled() &&
            EvictOldestNativeBlockForSpace(1, 1, /*require_cold=*/true))) {
        g_jit_code_budget_refusals.fetch_add(1, std::memory_order_relaxed);
        if (error != nullptr) *error = "nativevm: JIT code budget exhausted";
        return false;
      }
    }
  }
  static thread_local std::vector<uint32_t> code;
  code.clear();
  if (code.capacity() < 128 + guest_instructions.size()) {
    code.reserve(128 + guest_instructions.size());
  }
  static thread_local std::vector<NativeInstructionLocation> instruction_locations;
  instruction_locations.clear();
  if (instruction_locations.capacity() < guest_instructions.size()) {
    instruction_locations.reserve(guest_instructions.size());
  }
  auto emit = [&](uint32_t instruction) { code.push_back(instruction); };
  auto emit_mov_wide = [&](int rd, uint64_t value) {
    emit(EncodeMovzX(rd, static_cast<uint16_t>(value), 0));
    for (int shift = 16; shift < 64; shift += 16) {
      const uint16_t part = static_cast<uint16_t>(value >> shift);
      if (part != 0) emit(EncodeMovkX(rd, part, shift));
    }
  };

  // Host frame: save x18-x30, context pointer, and guest x29/x30 spill.
  emit(0xD1000000u | (256u << 10) | (31u << 5) | 31u);  // sub sp, sp, #256
  emit(EncodeStpX(18, 19, 31, 0));
  emit(EncodeStpX(20, 21, 31, 16));
  emit(EncodeStpX(22, 23, 31, 32));
  emit(EncodeStpX(24, 25, 31, 48));
  emit(EncodeStpX(26, 27, 31, 64));
  emit(EncodeStpX(28, 29, 31, 80));
  emit(EncodeStrX(30, 31, 96));
  emit(EncodeStrX(0, 31, 104));
  if (uses_fp_or_vector) {
    emit(EncodeStpQ(8, 9, 31, 128));
    emit(EncodeStpQ(10, 11, 31, 144));
    emit(EncodeStpQ(12, 13, 31, 160));
    emit(EncodeStpQ(14, 15, 31, 176));
    emit(EncodeMrsX(0xDA20, 2));
    emit(EncodeStrW(2, 31, 192));
    emit(EncodeMrsX(0xDA21, 2));
    emit(EncodeStrW(2, 31, 196));
  }
  emit(0x91000000u | (31u << 5) | 18u);  // mov x18, sp
  // 帧槽 224 保存链式跳转预算：连续链式执行若干块后强制回到 C++ 做
  // 边界/取消检查与统计，避免长时间脱离调度器。帧槽 232 缓存链缓存
  // 基址（线程内不变），避免每个链式块都用 movz/movk 重新拼 64 位地址。
  // 含 FP/向量状态的块也走同一内联链式出口，因此同样需要初始化这两个槽。
  emit(EncodeMovzX(2, 0, 0));
  emit(EncodeStrX(2, 18, 208));  // 帧槽 208：链内当前块 meta 指针（0=用 context 默认）
  emit(EncodeMovzX(2, 256, 0));
  emit(EncodeStrX(2, 18, 224));
  // 链式缓存基址由 C++ 分派时通过 x1 传入并写入帧槽 232：共享块可能在
  // 任意线程上执行，不能固化编译线程的 chain_cache_，也不能依赖会被
  // CallNested 等路径整体保存/恢复的 A64ThreadContext 字段。
  emit(EncodeStrX(1, 18, 232));
  // 帧槽 216 保存本块 epilogue 地址，供链式进入 FP 块时发现 guest FPCR
  // 陷阱位已置位后直接跳回当前块 epilogue 退出 C++（地址稍后回填）。
  const size_t epilogue_adr_index = code.size();
  emit(0);  // adr x2, <epilogue>
  emit(EncodeStrX(2, 18, 216));
  // 帧槽 248：链内宿主 FP/向量状态是否已装载（1=已装载 guest q/FPCR/FPSR）。
  emit(EncodeMovzX(2, uses_fp_or_vector ? 1 : 0, 0));
  emit(EncodeStrX(2, 18, 248));
  emit(EncodeMovX(30, 0));   // x30 initially holds A64ThreadContext*.

  emit(EncodeLdrW(2, 30, kThreadNzcvOffset));
  emit(EncodeLslW(2, 2, 28));
  emit(EncodeMsrX(0xDA10, 2));
  if (uses_fp_or_vector) {
    emit(EncodeLdrW(2, 30, kThreadFpcrOffset));
    emit(EncodeMsrX(0xDA20, 2));
    emit(EncodeLdrW(2, 30, kThreadFpsrOffset));
    emit(EncodeMsrX(0xDA21, 2));
  }
  for (int reg = 0; reg <= 16; reg += 2) {
    if (guest_x18_alias == reg) {
      emit(EncodeLdrX(reg, 30, 18 * 8));
      emit(EncodeLdrX(reg + 1, 30, (reg + 1) * 8));
    } else if (guest_x18_alias == reg + 1) {
      emit(EncodeLdrX(reg, 30, reg * 8));
      emit(EncodeLdrX(reg + 1, 30, 18 * 8));
    } else {
      emit(EncodeLdpX(reg, reg + 1, 30, reg * 8));
    }
  }
  // Host x18 holds the JIT frame pointer. Guest x18 lives in the block's
  // dedicated alias register when referenced, otherwise stays in the context.
  for (int reg = 19; reg <= 28; ++reg) {
    if (guest_x18_alias == reg) {
      emit(EncodeLdrX(reg, 30, 18 * 8));
    } else {
      emit(EncodeLdrX(reg, 30, reg * 8));
    }
  }
  emit(EncodeLdrX(29, 30, 29 * 8));
  if (uses_fp_or_vector) {
    for (int reg = 0; reg < 32; ++reg) {
      emit(EncodeLdrQ(reg, 30, kThreadVectorOffset + reg * 16));
    }
  }
  emit(EncodeLdrX(30, 30, kThreadSpOffset));
  emit(0x91000000u | (30u << 5) | 31u);  // mov sp, x30
  emit(EncodeLdrX(30, 18, 104));
  emit(EncodeLdrX(30, 30, 30 * 8));
  // 链式进入入口：x29/x30 已由上一块退出时溢出到帧槽 112/120；链式命中
  // 直接跳到此处恢复 guest x29/x30 后进入指令体，跳过完整 prologue。
  const size_t skip_chain_entry_index = code.size();
  emit(EncodeB(0));
  const size_t chain_entry_index = code.size();
  if (uses_fp_or_vector) {
    // FP/向量块的链式入口先看宿主 FP 状态是否已装载（帧槽 248）。
    // 从纯整数块链入时（flag=0）在此一次性保存宿主 q8-q15/FPCR/FPSR、装载
    // guest q0-q31/FPCR/FPSR 并置位；此后链内任意 FP/整数块混跑都保持
    // guest FP 状态常驻，不再重复整组载入。若 guest FPCR 陷阱位已置位，
    // 则不装载，直接跳回上一块 epilogue 返回 C++ 交给解释器逐条执行。
    emit(EncodeLdrX(29, 18, 248));
    const size_t fp_loaded_cbnz_index = code.size();
    emit(EncodeCbz(29, 0, true, true));  // cbnz x29, normal chain entry
    emit(EncodeStrX(30, 18, 208));       // 暂存入口地址（216 已被上一块占）
    emit(EncodeLdrX(29, 18, 104));       // x29 = context
    emit(EncodeLdrW(30, 29, kThreadFpcrOffset));
    // ubfx w30, w30, #8, #5  测试 guest FPCR 陷阱位
    emit(0x53000000u | (8u << 16) | (12u << 10) | (30u << 5) | 30u);
    const size_t fp_trap_abort_cbnz = code.size();
    emit(EncodeCbz(30, 0, true, true));  // cbnz w30 -> abort stub
    // 保存宿主 q8-q15 与 FPCR/FPSR 到当前帧（上一块可能是整数块，尚未保存）。
    emit(EncodeStpQ(8, 9, 18, 128));
    emit(EncodeStpQ(10, 11, 18, 144));
    emit(EncodeStpQ(12, 13, 18, 160));
    emit(EncodeStpQ(14, 15, 18, 176));
    emit(EncodeMrsX(0xDA20, 30));
    emit(EncodeStrW(30, 18, 192));
    emit(EncodeMrsX(0xDA21, 30));
    emit(EncodeStrW(30, 18, 196));
    emit(EncodeMovzX(30, 1, 0));
    emit(EncodeStrX(30, 18, 248));
    emit(EncodeLdrX(29, 18, 104));       // context
    emit(EncodeLdrW(30, 29, kThreadFpcrOffset));
    emit(EncodeMsrX(0xDA20, 30));
    emit(EncodeLdrW(30, 29, kThreadFpsrOffset));
    emit(EncodeMsrX(0xDA21, 30));
    for (int reg = 0; reg < 32; ++reg) {
      emit(EncodeLdrQ(reg, 29, kThreadVectorOffset + reg * 16));
    }
    emit(EncodeLdrX(30, 18, 208));       // 取回入口地址
    const size_t fp_skip_abort_branch = code.size();
    emit(EncodeB(0));                    // b normal chain entry (patched)
    const size_t fp_abort_insn_index = code.size();
    emit(EncodeLdrX(30, 18, 216));       // 当前块 epilogue
    emit(0xD61F03C0u);                   // br x30
    const size_t fp_normal_entry_index = code.size();
    code[fp_skip_abort_branch] = EncodeB(
        static_cast<int32_t>((fp_normal_entry_index -
                              fp_skip_abort_branch) * 4));
    code[fp_loaded_cbnz_index] = EncodeCbz(
        29, static_cast<int32_t>((fp_normal_entry_index -
                                  fp_loaded_cbnz_index) * 4),
        true, true);
    code[fp_trap_abort_cbnz] = EncodeCbz(
        30, static_cast<int32_t>((fp_abort_insn_index -
                                  fp_trap_abort_cbnz) * 4),
        true, true);
  }
  emit(EncodeLdrX(29, 18, 112));
  emit(EncodeLdrX(30, 18, 120));
  const size_t guest_body_index = code.size();
  code[skip_chain_entry_index] = EncodeB(static_cast<int32_t>(
      (guest_body_index - skip_chain_entry_index) * 4));

  struct ConditionalBranchFixup {
    size_t branch_index = 0;
    uint32_t instruction = 0;
    uint64_t target_pc = 0;
  };
  std::vector<ConditionalBranchFixup> conditional_fixups;
  const size_t data_count =
      guest_instructions.size() - (has_terminator ? 1u : 0u);
  for (size_t index = 0; index < data_count; ++index) {
    const uint32_t instruction = guest_instructions[index];
    const uint64_t instruction_pc = guest_pc + index * 4;
    instruction_locations.push_back(
        {static_cast<uint32_t>(code.size() * sizeof(uint32_t)), instruction});
    if (IsNativeNoOpInstruction(instruction)) continue;
    if (is_conditional_branch(instruction)) {
      const size_t branch_index = code.size();
      uint64_t target_pc = 0;
      if ((instruction & 0xFF000010u) == 0x54000000u) {
        const int64_t delta = SignExtend((instruction >> 5) & 0x7FFFFu, 19) << 2;
        target_pc =
            static_cast<uint64_t>(static_cast<int64_t>(instruction_pc) + delta);
        emit(EncodeBCond(instruction & 0xFu, 0));
      } else if ((instruction & 0x7E000000u) == 0x34000000u) {
        const bool not_zero = (instruction & 0x01000000u) != 0;
        const bool width64 = (instruction & 0x80000000u) != 0;
        const int rt = map_gpr(static_cast<int>(instruction & 0x1Fu));
        const int64_t delta =
            SignExtend((instruction >> 5) & 0x7FFFFu, 19) << 2;
        target_pc = static_cast<uint64_t>(
            static_cast<int64_t>(instruction_pc) + delta);
        emit(EncodeCbz(rt, 0, width64, not_zero));
      } else {
        const bool not_zero = (instruction & 0x01000000u) != 0;
        const unsigned bit = static_cast<unsigned>(
            ((instruction >> 26) & 0x20u) | ((instruction >> 19) & 0x1Fu));
        const int rt = map_gpr(static_cast<int>(instruction & 0x1Fu));
        const int64_t delta =
            SignExtend((instruction >> 5) & 0x3FFFu, 14) << 2;
        target_pc = static_cast<uint64_t>(
            static_cast<int64_t>(instruction_pc) + delta);
        emit(EncodeTbz(rt, bit, 0, not_zero));
      }
      conditional_fixups.push_back({branch_index, instruction, target_pc});
      continue;
    }
    const bool system_register =
        IsNativeSystemRegisterInstruction(instruction);
    const bool pc_relative_address =
        (instruction & 0x1F000000u) == 0x10000000u;
    const bool literal_load =
        (instruction & 0x3B000000u) == 0x18000000u;
    if (system_register) {
      const bool read = (instruction & 0x00200000u) != 0;
      const uint16_t system_id =
          static_cast<uint16_t>((instruction >> 5) & 0xFFFFu);
      const int rt = map_gpr(static_cast<int>(instruction & 0x1Fu));
      if (read) {
        uint64_t constant = 0;
        bool has_constant = false;
        switch (system_id) {
        case 0xD801:
          constant = 0x8444u;
          has_constant = true;
          break;
        case 0xC000:
          constant = 0x410FD034u;
          has_constant = true;
          break;
        case 0xC005:
          constant = 0x80000000u;
          has_constant = true;
          break;
        case 0xC020:
          constant = 0xFF11u;
          has_constant = true;
          break;
        case 0xC030:
          constant = 0x100u;
          has_constant = true;
          break;
        case 0xDF00:
          constant = 1000000000ULL;
          has_constant = true;
          break;
        case 0xC006:
        case 0xC021:
        case 0xC031:
        case 0xC032:
        case 0xC038:
        case 0xC039:
        case 0xC03A:
        case 0xC080:
          has_constant = true;
          break;
        default:
          break;
        }
        if (has_constant) {
          emit_mov_wide(rt, constant);
          continue;
        }
        emit(EncodeLdrX(rt, 18, 104));
        switch (system_id) {
        case 0xDA10:
          emit(EncodeLdrW(rt, rt, kThreadNzcvOffset));
          emit(EncodeLslW(rt, rt, 28));
          break;
        case 0xDA11:
          emit(EncodeLdrW(rt, rt, kThreadDaifOffset));
          break;
        case 0xDA20:
          emit(EncodeLdrW(rt, rt, kThreadFpcrOffset));
          break;
        case 0xDA21:
          emit(EncodeLdrW(rt, rt, kThreadFpsrOffset));
          break;
        case 0xDE82:
          emit(EncodeLdrX(rt, rt, kThreadTpidrOffset));
          break;
        case 0xDE83:
          emit(EncodeLdrX(rt, rt, kThreadTpidrroOffset));
          break;
        default:
          break;
        }
      } else {
        emit(EncodeStrX(29, 18, 112));
        emit(EncodeStrX(30, 18, 120));
        if (rt == 31) {
          emit_mov_wide(30, 0);
        } else if (rt != 30) {
          emit(EncodeMovX(30, rt));
        }
        emit(EncodeLdrX(29, 18, 104));
        if (system_id == 0xDA10) {
          emit(EncodeLsrW(30, 30, 28));
          emit(EncodeStrW(30, 29, kThreadNzcvOffset));
          emit(EncodeLslW(30, 30, 28));
          emit(EncodeMsrX(0xDA10, 30));
        } else if (system_id == 0xDA20) {
          emit(EncodeStrW(30, 29, kThreadFpcrOffset));
          emit(EncodeMsrX(0xDA20, 30));
        } else if (system_id == 0xDE82) {
          emit(EncodeStrX(30, 29, kThreadTpidrOffset));
        }
        emit(EncodeLdrX(30, 18, 120));
        emit(EncodeLdrX(29, 18, 112));
      }
      continue;
    }
    if (pc_relative_address) {
      const bool page = (instruction & 0x80000000u) != 0;
      const uint64_t immlo = (instruction >> 29) & 0x3u;
      const uint64_t immhi = (instruction >> 5) & 0x7FFFFu;
      const int64_t immediate =
          static_cast<int64_t>((immhi << 2) | immlo);
      const uint64_t base =
          page ? (instruction_pc & ~uint64_t{0xFFF}) : instruction_pc;
      const uint64_t delta =
          page ? static_cast<uint64_t>(SignExtend(immediate, 21) << 12)
               : static_cast<uint64_t>(SignExtend(immediate, 21));
      emit_mov_wide(map_gpr(static_cast<int>(instruction & 0x1Fu)),
                    base + delta);
      continue;
    }
    if (literal_load) {
      const int raw_destination = static_cast<int>(instruction & 0x1Fu);
      const int64_t offset =
          SignExtend((instruction >> 5) & 0x7FFFFu, 19) << 2;
      const uint64_t address =
          static_cast<uint64_t>(static_cast<int64_t>(instruction_pc) + offset);
      const unsigned opc = instruction >> 30;
      if ((instruction & 0x04000000u) != 0) {
        emit(EncodeStrX(29, 18, 112));
        emit_mov_wide(29, address);
        const uint32_t load = opc == 0 ? 0xBD400000u
                              : opc == 1 ? 0xFD400000u
                                         : 0x3DC00000u;
        emit(load | (29u << 5) | static_cast<uint32_t>(raw_destination));
        emit(EncodeLdrX(29, 18, 112));
      } else {
        const int destination = map_gpr(raw_destination);
        emit_mov_wide(destination, address);
        const uint32_t load = opc == 0 ? 0xB9400000u
                              : opc == 1 ? 0xF9400000u
                                         : 0xB9800000u;
        emit(load | (static_cast<uint32_t>(destination) << 5) |
             static_cast<uint32_t>(destination));
      }
      continue;
    }
    emit(RewriteNativeInstructionGprs(instruction, guest_x18_alias));
  }
  emit(EncodeStrX(29, 18, 112));
  emit(EncodeStrX(30, 18, 120));

  if (!has_terminator) {
    emit_mov_wide(29, guest_pc + guest_instructions.size() * 4);
    emit(EncodeStrX(29, 18, 200));
  } else {
    const uint32_t terminator = guest_instructions.back();
    const uint64_t terminator_pc =
        guest_pc + static_cast<uint64_t>(data_count) * 4;
    instruction_locations.push_back(
        {static_cast<uint32_t>(code.size() * sizeof(uint32_t)), terminator});
    const uint64_t fallthrough_pc = terminator_pc + 4;
    auto emit_selected_pc = [&](uint64_t target) {
      emit_mov_wide(29, target);
      emit(EncodeStrX(29, 18, 200));
    };
    auto find_internal_target = [&](uint64_t target_pc,
                                     uint32_t* out_offset) -> bool {
      if (target_pc < guest_pc || target_pc >= terminator_pc) return false;
      if (((target_pc - guest_pc) & 3u) != 0) return false;
      const size_t index = static_cast<size_t>((target_pc - guest_pc) / 4);
      if (index >= data_count || index >= instruction_locations.size()) {
        return false;
      }
      *out_offset = instruction_locations[index].code_offset;
      return true;
    };
    auto emit_two_way_exit = [&](auto encode_branch, uint64_t taken_pc) {
      uint32_t internal_offset = 0;
      if (find_internal_target(taken_pc, &internal_offset)) {
        // 条件回跳到当前块内已生成代码时，直接在 JIT 代码内循环，直到条件
        // 不再成立才走公共出口写回上下文；避免每次循环迭代都返回 C++。
        const size_t condition_index = code.size();
        emit(encode_branch(0));
        emit_selected_pc(fallthrough_pc);
        const int32_t delta =
            static_cast<int32_t>(internal_offset -
                                 static_cast<uint32_t>(condition_index * 4));
        code[condition_index] = encode_branch(delta);
        return;
      }
      const size_t condition_index = code.size();
      emit(encode_branch(0));
      emit_mov_wide(29, fallthrough_pc);
      const size_t fallthrough_jump_index = code.size();
      emit(EncodeB(0));
      const size_t taken_index = code.size();
      emit_mov_wide(29, taken_pc);
      const size_t merge_index = code.size();
      code[condition_index] = encode_branch(
          static_cast<int32_t>((taken_index - condition_index) * 4));
      code[fallthrough_jump_index] = EncodeB(
          static_cast<int32_t>((merge_index - fallthrough_jump_index) * 4));
      emit(EncodeStrX(29, 18, 200));
    };

    if (IsNativeRuntimeBoundary(terminator)) {
      emit_selected_pc(terminator_pc);
    } else if ((terminator & 0x7C000000u) == 0x14000000u) {
      const bool link = (terminator & 0x80000000u) != 0;
      if (link) {
        emit_mov_wide(30, fallthrough_pc);
        emit(EncodeStrX(30, 18, 120));
      }
      const int64_t delta = SignExtend(terminator & 0x03FFFFFFu, 26) << 2;
      emit_selected_pc(
          static_cast<uint64_t>(static_cast<int64_t>(terminator_pc) + delta));
    } else if ((terminator & 0xFF000010u) == 0x54000000u) {
      const int64_t delta = SignExtend((terminator >> 5) & 0x7FFFFu, 19) << 2;
      const unsigned condition = terminator & 0xFu;
      emit_two_way_exit(
          [&](int32_t offset) { return EncodeBCond(condition, offset); },
          static_cast<uint64_t>(static_cast<int64_t>(terminator_pc) + delta));
    } else if ((terminator & 0x7E000000u) == 0x34000000u) {
      const bool not_zero = (terminator & 0x01000000u) != 0;
      const bool width64 = (terminator & 0x80000000u) != 0;
      const int rt = map_gpr(static_cast<int>(terminator & 0x1Fu));
      const int64_t delta =
          SignExtend((terminator >> 5) & 0x7FFFFu, 19) << 2;
      const uint64_t taken_pc =
          static_cast<uint64_t>(static_cast<int64_t>(terminator_pc) + delta);
      emit_two_way_exit(
          [&](int32_t offset) {
            return EncodeCbz(rt, offset, width64, not_zero);
          },
          taken_pc);
    } else if ((terminator & 0x7E000000u) == 0x36000000u) {
      const bool not_zero = (terminator & 0x01000000u) != 0;
      const unsigned bit = static_cast<unsigned>(
          ((terminator >> 26) & 0x20u) | ((terminator >> 19) & 0x1Fu));
      const int rt = map_gpr(static_cast<int>(terminator & 0x1Fu));
      const int64_t delta =
          SignExtend((terminator >> 5) & 0x3FFFu, 14) << 2;
      const uint64_t taken_pc =
          static_cast<uint64_t>(static_cast<int64_t>(terminator_pc) + delta);
      emit_two_way_exit(
          [&](int32_t offset) {
            return EncodeTbz(rt, bit, offset, not_zero);
          },
          taken_pc);
    } else {
      const int source =
          map_gpr(static_cast<int>((terminator >> 5) & 0x1Fu));
      const bool link = (terminator & 0xFFFFFC1Fu) == 0xD63F0000u;
      if (source == 30) {
        emit(EncodeMovX(29, 30));
      } else if (source != 29) {
        emit(EncodeMovX(29, source));
      }
      if (link) {
        emit_mov_wide(30, fallthrough_pc);
        emit(EncodeStrX(30, 18, 120));
      }
      emit(EncodeStrX(29, 18, 200));
    }
  }

  // 条件分支目标在块内时直接修正为宿主机 PC 相对分支；块外目标走块尾
  // 退出桩（只写目标 guest PC 然后跳公共尾声），避免一次 C++ 往返。
  if (!conditional_fixups.empty()) {
    std::unordered_map<uint64_t, size_t> exit_stub_offsets;
    std::vector<size_t> stub_epilogue_patches;
    // 主指令流/终结指令写回 PC 后原本直接顺序落入公共尾声；退出桩插在
    // 两者之间，因此这里先放一条跳过退出桩的无条件分支。
    const size_t skip_stubs_jump = code.size();
    emit(EncodeB(0));
    auto patch_branch = [&](const ConditionalBranchFixup& fixup,
                            int32_t offset) {
      const uint32_t instruction = fixup.instruction;
      if ((instruction & 0xFF000010u) == 0x54000000u) {
        code[fixup.branch_index] = EncodeBCond(instruction & 0xFu, offset);
      } else if ((instruction & 0x7E000000u) == 0x34000000u) {
        const bool not_zero = (instruction & 0x01000000u) != 0;
        const bool width64 = (instruction & 0x80000000u) != 0;
        code[fixup.branch_index] = EncodeCbz(
            map_gpr(static_cast<int>(instruction & 0x1Fu)), offset, width64,
            not_zero);
      } else {
        const bool not_zero = (instruction & 0x01000000u) != 0;
        const unsigned bit = static_cast<unsigned>(
            ((instruction >> 26) & 0x20u) | ((instruction >> 19) & 0x1Fu));
        code[fixup.branch_index] = EncodeTbz(
            map_gpr(static_cast<int>(instruction & 0x1Fu)), bit, offset,
            not_zero);
      }
    };
    for (const ConditionalBranchFixup& fixup : conditional_fixups) {
      bool internal = false;
      size_t target_code_offset = 0;
      if (fixup.target_pc >= guest_pc) {
        const uint64_t delta = fixup.target_pc - guest_pc;
        if ((delta & 3u) == 0) {
          const size_t target_index = static_cast<size_t>(delta / 4);
          if (target_index < data_count &&
              guest_pc + static_cast<uint64_t>(target_index) * 4 ==
                  fixup.target_pc) {
            target_code_offset =
                instruction_locations[target_index].code_offset;
            internal = true;
          }
        }
      }
      if (internal) {
        const int64_t byte_delta =
            static_cast<int64_t>(target_code_offset) -
            static_cast<int64_t>(fixup.branch_index * 4);
        patch_branch(fixup, static_cast<int32_t>(byte_delta));
      } else {
        auto found = exit_stub_offsets.find(fixup.target_pc);
        size_t stub_index = 0;
        if (found == exit_stub_offsets.end()) {
          stub_index = code.size();
          // 分支可能从主指令流中段直接跳到退出桩，尚未执行块尾的 x29/x30
          // 溢出；桩内先用 x29 写目标 PC 前必须保存这两个 guest 寄存器。
          emit(EncodeStrX(29, 18, 112));
          emit(EncodeStrX(30, 18, 120));
          emit_mov_wide(29, fixup.target_pc);
          emit(EncodeStrX(29, 18, 200));
          const size_t jump_index = code.size();
          emit(EncodeB(0));
          stub_epilogue_patches.push_back(jump_index);
          exit_stub_offsets.emplace(fixup.target_pc, stub_index);
        } else {
          stub_index = found->second;
        }
        const int64_t byte_delta =
            static_cast<int64_t>(stub_index * 4) -
            static_cast<int64_t>(fixup.branch_index * 4);
        patch_branch(fixup, static_cast<int32_t>(byte_delta));
      }
    }
    const size_t epilogue_index = code.size();
    code[skip_stubs_jump] = EncodeB(static_cast<int32_t>(
        (epilogue_index - skip_stubs_jump) * 4));
    for (const size_t jump_index : stub_epilogue_patches) {
      code[jump_index] = EncodeB(static_cast<int32_t>(
          (epilogue_index - jump_index) * 4));
    }
  }

  if (guest_x18_alias < 0 && !JitChainDisabled()) {
    // 诊断：链式出口每次尝试前把源块 meta 指针、目标 guest PC 与序号写入
    // context；仅用 scratch x29/x30（guest x29/x30 已在槽 112/120 溢出）。
    emit(EncodeLdrX(29, 18, 104));  // context
    emit(EncodeLdrX(30, 29, kThreadDiagChainSeqOffset));
    emit(0x91000400u | (30u << 5) | 30u);  // add x30, x30, #1
    emit(EncodeStrX(30, 29, kThreadDiagChainSeqOffset));
    emit(EncodeLdrX(30, 18, 200));  // target guest pc
    emit(EncodeStrX(30, 29, kThreadDiagChainDstOffset));
    emit(EncodeLdrX(30, 18, 208));  // current (source) block meta or 0
    emit(EncodeStrX(30, 29, kThreadDiagChainSrcMetaOffset));
    // 公共链式出口：按目标 guest PC 查直接映射块缓存，命中则把目标块 meta
    // 指针写入帧槽 208（故障恢复用）后直接进入目标块指令体，省掉一轮 C++
    // 分派和整组寄存器 prologue/epilogue；预算耗尽/未命中落入 epilogue。
    // 全程不写 NZCV 以保留 guest 标志位。
    // 哈希：index = ((pc ^ (pc >> 15)) >> 2) & (kChainCacheSize-1)，
    // 对应生成指令为 eor(shifted) + ubfx，2 条指令完成。
    size_t fp_trap_guard_index = 0;
    if (uses_fp_or_vector) {
      // guest FPCR 陷阱位(0x1F00)置位时不得继续原生链式执行 FP 指令。
      emit(EncodeMrsX(0xDA20, 29));  // mrs x29, fpcr
      emit(0x53000000u | (8u << 16) | (12u << 10) | (29u << 5) | 30u);
      fp_trap_guard_index = code.size();
      emit(EncodeCbz(30, 0, true, true));
    }
    emit(EncodeLdrX(29, 18, 224));
    emit(EncodeSubXImm(29, 29, 1));
    emit(EncodeStrX(29, 18, 224));
    const size_t budget_cbz_index = code.size();
    emit(EncodeCbz(29, 0, true, false));
    emit(EncodeLdrX(29, 18, 200));  // guest.next pc (key)
    if (uses_fp_or_vector) {
      // ORR (imm): N=1, immr=0, imms=0 -> 掩码 #1（类型位）。之前误置 imms=1
      // 编码成了 #3。
      emit(0xB2400000u | (29u << 5) | 29u);  // orr x29, x29, #1
    }
    // eor x30, x29, x29, lsr #15  (shift type LSR = 0b01 at bit22)
    emit(0xCA000000u | (1u << 22) | (29u << 16) | (15u << 10) | (29u << 5) |
         30u);
    // ubfx x30, x30, #2, #kChainCacheBits
    // 64-bit UBFM 基址 0xD3400000，imms = lsb + width - 1。
    emit(0xD3400000u | (2u << 16) | ((2u + kChainCacheBits - 1u) << 10) |
         (30u << 5) | 30u);
    emit(EncodeLdrX(29, 18, 232));  // chain cache base
    emit(EncodeAddXShifted(29, 29, 30, 5));
    emit(EncodeStrX(29, 18, 208));  // 帧槽 208 暂存 slot 指针
    emit(EncodeLdrX(30, 29, 0));    // slot.key
    emit(EncodeLdrX(29, 18, 200));  // pc
    if (uses_fp_or_vector) {
      // 比较也必须用带类型位的 key，否则 FP 块会链进同 pc 的纯整数块，
      // 跳过本块 epilogue 导致 guest q/FPCR 状态丢失。
      emit(0xB2400000u | (29u << 5) | 29u);  // orr x29, x29, #1
    }
    emit(EncodeEorX(30, 30, 29));
    const size_t key_cbnz_index = code.size();
    emit(EncodeCbz(30, 0, true, true));
    emit(EncodeLdrX(29, 18, 208));  // slot
    emit(EncodeStrX(29, 18, 240));  // 暂存 slot 指针（240 空闲）
    emit(EncodeLdrX(29, 29, 8));    // meta
    emit(EncodeStrX(29, 18, 208));  // 当前块 meta（覆盖 slot 指针）
    // 链式入口只做一次间接跳转；不再维护每线程 32KB 块环诊断缓冲
    // （382 个 guest 线程曾常驻 ~12.5MB，并给每次链式跳转增加 12 条
    // 访存指令）。崩溃诊断改由 C++ 层块迹覆盖。
    emit(EncodeLdrX(29, 18, 240));  // chain slot
    emit(EncodeLdrX(29, 29, 16));   // entry
    emit(EncodeStrX(29, 18, 240));  // 暂存 entry（240 改写为 entry）
    emit(EncodeLdrX(30, 18, 240));  // entry
    emit(0xD61F03C0u);  // br x30
    const size_t epilogue_index = code.size();
    code[budget_cbz_index] = EncodeCbz(
        29, static_cast<int32_t>((epilogue_index - budget_cbz_index) * 4), true,
        false);
    code[key_cbnz_index] = EncodeCbz(
        30, static_cast<int32_t>((epilogue_index - key_cbnz_index) * 4), true,
        true);
    if (fp_trap_guard_index != 0) {
      code[fp_trap_guard_index] = EncodeCbz(
          30, static_cast<int32_t>((epilogue_index - fp_trap_guard_index) * 4),
          true, true);
    }
  }
  const size_t guest_code_start =
      instruction_locations.empty()
          ? code.size() * sizeof(uint32_t)
          : instruction_locations.front().code_offset;
  const size_t guest_code_end = code.size() * sizeof(uint32_t);
  emit(EncodeLdrX(30, 18, 104));  // context
  emit(0x91000000u | (31u << 5) | 29u);  // mov x29, sp
  emit(EncodeStrX(29, 30, kThreadSpOffset));
  for (int reg = 0; reg <= 16; reg += 2) {
    if (guest_x18_alias == reg) {
      emit(EncodeStrX(reg + 1, 30, (reg + 1) * 8));
      emit(EncodeStrX(reg, 30, 18 * 8));
    } else if (guest_x18_alias == reg + 1) {
      emit(EncodeStrX(reg, 30, reg * 8));
      emit(EncodeStrX(reg + 1, 30, 18 * 8));
    } else {
      emit(EncodeStpX(reg, reg + 1, 30, reg * 8));
    }
  }
  for (int reg = 19; reg <= 28; ++reg) {
    if (guest_x18_alias == reg) {
      emit(EncodeStrX(reg, 30, 18 * 8));
    } else {
      emit(EncodeStrX(reg, 30, reg * 8));
    }
  }
  emit(EncodeLdrX(29, 18, 112));
  emit(EncodeStrX(29, 30, 29 * 8));
  emit(EncodeLdrX(29, 18, 120));
  emit(EncodeStrX(29, 30, 30 * 8));
  emit(EncodeMrsX(0xDA10, 29));
  emit(EncodeLsrW(29, 29, 28));
  emit(EncodeStrW(29, 30, kThreadNzcvOffset));
  emit(EncodeLdrX(29, 18, 200));
  emit(EncodeStrX(29, 30, kThreadPcOffset));
  size_t epilogue_finish_index = 0;
  if (uses_fp_or_vector) {
    // FP/向量块：无条件回写 guest q0-q31 与 FPCR/FPSR，并恢复宿主 q8-q15
    // 与宿主 FPCR/FPSR。链式入口保证进入本块前宿主 FP 槽位已保存（flag 248
    // 只用于链式入口决定是否装载 guest FP 状态）。
    for (int reg = 0; reg < 32; ++reg) {
      emit(EncodeStrQ(reg, 30, kThreadVectorOffset + reg * 16));
    }
    emit(EncodeMrsX(0xDA20, 2));
    emit(EncodeStrW(2, 30, kThreadFpcrOffset));
    emit(EncodeMrsX(0xDA21, 2));
    emit(EncodeStrW(2, 30, kThreadFpsrOffset));
    emit(EncodeLdrW(2, 18, 192));
    emit(EncodeMsrX(0xDA20, 2));
    emit(EncodeLdrW(2, 18, 196));
    emit(EncodeMsrX(0xDA21, 2));
    emit(0x91000000u | (18u << 5) | 31u);  // mov sp, x18
    emit(EncodeLdpQ(14, 15, 31, 176));
    emit(EncodeLdpQ(12, 13, 31, 160));
    emit(EncodeLdpQ(10, 11, 31, 144));
    emit(EncodeLdpQ(8, 9, 31, 128));
    epilogue_finish_index = code.size();
    emit(EncodeLdpX(28, 29, 31, 80));
    emit(EncodeLdpX(26, 27, 31, 64));
    emit(EncodeLdpX(24, 25, 31, 48));
    emit(EncodeLdpX(22, 23, 31, 32));
    emit(EncodeLdpX(20, 21, 31, 16));
    emit(EncodeLdpX(18, 19, 31, 0));
    emit(EncodeLdrX(30, 31, 96));
    emit(0x91000000u | (256u << 10) | (31u << 5) | 31u);  // add sp, sp, #256
    emit(0xD65F03C0u);                                     // ret
  } else {
    emit(0x91000000u | (18u << 5) | 31u);  // mov sp, x18
    epilogue_finish_index = code.size();
    emit(EncodeLdpX(28, 29, 31, 80));
    emit(EncodeLdpX(26, 27, 31, 64));
    emit(EncodeLdpX(24, 25, 31, 48));
    emit(EncodeLdpX(22, 23, 31, 32));
    emit(EncodeLdpX(20, 21, 31, 16));
    emit(EncodeLdpX(18, 19, 31, 0));
    emit(EncodeLdrX(30, 31, 96));
    emit(0x91000000u | (256u << 10) | (31u << 5) | 31u);  // add sp, sp, #256
    emit(0xD65F03C0u);                                     // ret
  }
  {
    // 回填 prologue 里 adr x2, <epilogue> 的 PC 相对偏移。
    const int64_t delta_bytes =
        static_cast<int64_t>(epilogue_finish_index - epilogue_adr_index) * 4;
    const uint32_t imm = static_cast<uint32_t>(delta_bytes) & 0x1FFFFFu;
    code[epilogue_adr_index] = 0x10000000u | ((imm & 3u) << 29) |
                               (((imm >> 2) & 0x7FFFFu) << 5) | 2u;
  }

  const size_t code_size = code.size() * sizeof(uint32_t);
  uint8_t* code_ptr = nullptr;
  uint8_t* code_rw_ptr = nullptr;
  size_t mapped_size = 0;
  bool dual_mapped = false;
  if (!AllocateNativeCode(code_size, &code_ptr, &code_rw_ptr, &mapped_size,
                          &dual_mapped, error, mandatory)) {
    return false;
  }
#if defined(__ANDROID__)
  // 线上诊断：仅在 debug.nestvm.jitcheck=1 时全表校验代码区间重叠。
  // 之前每次编译都对 native_blocks_ 做 O(n) 扫描，在 4~5 万个块的热 native
  // 库路径上单次编译退化到百万级比较，实测占宿主总 CPU 约 25%+。
  if (JitOverlapCheckEnabled()) {
    uintptr_t nb = reinterpret_cast<uintptr_t>(code_ptr);
    uintptr_t ne = nb + mapped_size;
    for (const auto& kv : native_blocks_) {
      if (kv.first == guest_pc || kv.second.block == nullptr) continue;
      const NativeBlock* ob = kv.second.block;
      uintptr_t ob_b = reinterpret_cast<uintptr_t>(ob->code);
      uintptr_t ob_e = ob_b + ob->code_size;
      if (nb < ob_e && ob_b < ne) {
        __android_log_print(ANDROID_LOG_ERROR, "NestVmJit",
            "LIVE-OVERLAP tid=%d new_pc=%llx new=[%llx,%llx) new_cs=%zx old_pc=%llx old=[%llx,%llx) old_cs=%zx",
            gettid(), (unsigned long long)guest_pc,
            (unsigned long long)nb, (unsigned long long)ne, code_size,
            (unsigned long long)kv.first,
            (unsigned long long)ob_b, (unsigned long long)ob_e, ob->code_size);
      }
    }
  }
#endif
  std::memcpy(code_rw_ptr, code.data(), code_size);
  __builtin___clear_cache(reinterpret_cast<char*>(code_rw_ptr),
                          reinterpret_cast<char*>(code_rw_ptr) + code_size);
  if (!dual_mapped &&
      ::mprotect(code_ptr, mapped_size, PROT_READ | PROT_EXEC) != 0) {
    ::munmap(code_ptr, mapped_size);
    if (error != nullptr) *error = "nativevm: JIT code mprotect failed";
    return false;
  }
  auto invalidate_chain_cache = [&](const A64JitBlockMeta* meta) {
    if (chain_cache_ == nullptr) return;
    // 每个块只可能插入以其 guest PC 哈希得到的唯一直接映射槽位，失效只需
    // 检查该槽位；此前逐项扫描整个 32K 链缓存，在淘汰期会退化成二次复杂度。
    const uint64_t key = meta->chain_key;
    const size_t index = ChainCacheIndex(key);
    ChainCacheEntry& entry = chain_cache_[index];
    if (entry.meta == meta) {
      entry.key = 0;
      entry.meta = nullptr;
      entry.entry = 0;
    }
  };
  auto existing = native_blocks_.find(guest_pc);
  if (existing != native_blocks_.end() && existing->second.block != nullptr) {
    invalidate_chain_cache(&existing->second.block->meta);
    ReleaseSharedNativeBlock(existing->second.block);
    native_blocks_.erase(existing);
    ++native_block_table_epoch_;
  }
  NativeBlock* block = NativeBlock::Allocate(instruction_locations.size());
  block->code = code_ptr;
  block->code_size = mapped_size;
  block->dual_mapped = dual_mapped;
  block->code_epoch = address_space_.CodeEpoch();
  block->uses_fp_or_vector = uses_fp_or_vector;
  block->instruction_count = guest_instructions.size();
  block->native_instruction_count =
      guest_instructions.size() - (runtime_boundary ? 1u : 0u);
  block->runtime_boundary = runtime_boundary;
  block->guest_code_offset = guest_code_start;
  block->guest_code_size = guest_code_end - guest_code_start;
  block->guest_pc = guest_pc;
  block->address_space_key = space_key;
  for (NativeInstructionLocation& location : instruction_locations) {
    location.code_offset -= static_cast<uint32_t>(guest_code_start);
  }
  const size_t instruction_location_count = instruction_locations.size();
  if (instruction_location_count != 0) {
    std::memcpy(block->instructions_data(), instruction_locations.data(),
                instruction_location_count * sizeof(NativeInstructionLocation));
  }
  block->chain_entry_offset = chain_entry_index * sizeof(uint32_t);
  block->meta.code_begin =
      reinterpret_cast<uintptr_t>(code_ptr + block->guest_code_offset);
  block->meta.code_end = block->meta.code_begin + block->guest_code_size;
  block->meta.instructions = block->instructions_data();
  block->meta.instruction_count =
      static_cast<uint32_t>(instruction_location_count);
  block->meta.block_pc = guest_pc;
  block->meta.guest_x18_host_reg = guest_x18_alias;
  block->meta.chain_key = guest_pc | (uses_fp_or_vector ? 1ull : 0ull);
  // 发布到全局共享表：若并发线程已先编译同一 PC，则采用其块并回收本次候选。
  NativeBlock* shared = PublishSharedNativeBlock(block);
  if (shared != block) {
    g_jit_shape.shared_hits.fetch_add(1, std::memory_order_relaxed);
  }
  const uint32_t compile_id = ++native_block_compile_seq_;
  native_blocks_.insert_or_assign(
      guest_pc, NativeBlockLease{shared, compile_id, initial_tick, mandatory});
  ++native_block_table_epoch_;
  native_block_order_.push_back({guest_pc, compile_id});
  NoteJitPcGlobal(guest_pc | (uses_fp_or_vector ? 1ull : 0ull));
  if (NoteJitPc(guest_pc)) {
    g_jit_shape.recompiles.fetch_add(1, std::memory_order_relaxed);
  }
  g_jit_shape.blocks.fetch_add(1, std::memory_order_relaxed);
  if (uses_fp_or_vector) {
    g_jit_shape.fp_blocks.fetch_add(1, std::memory_order_relaxed);
  }
  if (guest_instructions.size() <= 1) {
    g_jit_shape.single_insn_blocks.fetch_add(1, std::memory_order_relaxed);
  }
  g_jit_shape.guest_insns.fetch_add(guest_instructions.size(),
                                    std::memory_order_relaxed);
  g_jit_shape.prologue_insns.fetch_add(guest_body_index,
                                       std::memory_order_relaxed);
  g_jit_shape.body_insns.fetch_add(
      code.size() > guest_body_index ? code.size() - guest_body_index : 0,
      std::memory_order_relaxed);
  g_jit_shape.tail_insns.fetch_add(
      code.size() > guest_code_end / 4 ? code.size() - guest_code_end / 4 : 0,
      std::memory_order_relaxed);
  MaybeLogJitMem();
#if defined(__ANDROID__)
  {
    static std::atomic<uint32_t> shape_logs{0};
    if ((shape_logs.fetch_add(1, std::memory_order_relaxed) & 32767u) == 0) {
      MaybeLogJitShape();
    }
  }
#endif
  {
    // 块元数据体积诊断（低频）：NativeBlock + 每条指令的故障定位项是 scudo
    // 里的常驻大户，量出来才知道该压哪个字段。
    static std::atomic<uint32_t> meta_logs{0};
    if (meta_logs.fetch_add(1, std::memory_order_relaxed) % 32768 == 0) {
      size_t instr_bytes = 0;
      for (const auto& kv : native_blocks_) {
        if (kv.second.block != nullptr) {
          instr_bytes += kv.second.block->meta.instruction_count *
                         sizeof(NativeInstructionLocation);
        }
      }
      __android_log_print(
          ANDROID_LOG_INFO, "NestVmMem",
          "block_meta sizeof(NativeBlock)=%zu sizeof(meta)=%zu sizeof(loc)=%zu "
          "cpu_blocks=%zu cpu_instr_bytes=%zu cpu_order=%zu",
          sizeof(NativeBlock), sizeof(A64JitBlockMeta),
          sizeof(NativeInstructionLocation), native_blocks_.size(), instr_bytes,
          native_block_order_.size());
    }
  }
  return true;
#endif
}

}  // namespace nestvm::nativevm
