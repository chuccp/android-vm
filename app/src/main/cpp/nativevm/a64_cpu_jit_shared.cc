// 全局共享 JIT 块缓存与代码池。
//
// 背景：此前每个 A64Cpu（每个 guest 线程）都维护独立的 native_blocks_ 代码
// 表与 memfd 代码池。高德启动后 ~200 个 guest 线程，实测唯一 guest PC 仅
// ~17.6 万，但累计编译超 120 万块、存活块顶满上限后互相淘汰热块重编译
// （doCommandNative 单次 6 秒、帧间隔 10 秒以上）。本文件提供进程级共享：
//   - 同一 (GuestAddressSpace, guest_pc, code_epoch) 只编译一份机器码；
//   - 各线程以引用计数租约共享 NativeBlock（LRU 时间戳仍在线程私有租约里）；
//   - 代码内存来自全局 1MB 粒度双映射 memfd 池，块释放后区间可复用并 madvise；
//   - 全局块数/字节预算只随唯一块增长，不再随线程数线性膨胀。

#include "nativevm/a64_cpu.h"
#include "nativevm/a64_cpu_internal.h"
#include "nativevm/a64_cpu_jit_internal.h"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>
#if defined(__linux__)
#include <sys/syscall.h>
#endif
#if defined(__linux__)
#include <linux/falloc.h>
#endif
#if defined(__ANDROID__)
#include <android/log.h>
#include <sys/system_properties.h>
#endif

namespace nestvm::nativevm {
namespace {

struct SharedCodeChunk {
  uint8_t* rw = nullptr;
  uint8_t* rx = nullptr;
  size_t size = 0;
  size_t used = 0;
  int fd = -1;  // 保留 memfd 以便对释放区间 punch-hole 真正归还物理页
  std::vector<std::pair<size_t, size_t>> free_extents;
};

struct SharedBlockKey {
  uintptr_t space = 0;
  uint64_t pc = 0;
  bool operator==(const SharedBlockKey& other) const {
    return space == other.space && pc == other.pc;
  }
};

struct SharedBlockKeyHash {
  size_t operator()(const SharedBlockKey& key) const {
    const uint64_t h = key.pc * 0x9E3779B97F4A7C15ull ^
                       (static_cast<uint64_t>(key.space) >> 4);
    return static_cast<size_t>(h ^ (h >> 29));
  }
};

struct SharedJitState {
  std::mutex mu;
  std::vector<SharedCodeChunk> chunks;
  std::unordered_map<SharedBlockKey, NativeBlock*, SharedBlockKeyHash> blocks;
  size_t bump_hint = 0;
};

// 故意用堆上的静态单例（不析构）：进程退出阶段可能仍有线程执行 JIT 块，
// 避免静态析构顺序导致互斥量/代码池提前销毁。
SharedJitState& SharedState() {
  static SharedJitState* state = new SharedJitState();
  return *state;
}

SharedBlockKey MakeKey(const NativeBlock* block) {
  return SharedBlockKey{block->address_space_key, block->guest_pc};
}

bool GrowChunkLocked(SharedJitState& state, size_t need, uint8_t** code,
                     uint8_t** code_rw) {
#if defined(__linux__) && defined(SYS_memfd_create)
  const size_t page_size = static_cast<size_t>(::sysconf(_SC_PAGESIZE));
  // 全局共享池：1MB 粒度（物理页按需缺页，虚拟映射不占 RSS），避免上百个
  // 线程各自 64KB 页碎片化；总块数 ~18 万时也只有 ~150 个 chunk。
  const size_t kMinChunk = 1024 * 1024;
  const size_t rounded =
      std::max<size_t>(kMinChunk, ((need + page_size - 1) / page_size) * page_size);
  const int fd = static_cast<int>(
      ::syscall(SYS_memfd_create, "nestvm-jit", 1 /* MFD_CLOEXEC */));
  if (fd < 0) return false;
  if (::ftruncate(fd, static_cast<off_t>(rounded)) != 0) {
    ::close(fd);
    return false;
  }
  void* rw = ::mmap(nullptr, rounded, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
  if (rw == MAP_FAILED) {
    ::close(fd);
    return false;
  }
  void* rx = ::mmap(nullptr, rounded, PROT_READ | PROT_EXEC, MAP_SHARED, fd, 0);
  if (rx == MAP_FAILED) {
    ::close(fd);
    ::munmap(rw, rounded);
    return false;
  }
  SharedCodeChunk chunk;
  chunk.rw = static_cast<uint8_t*>(rw);
  chunk.rx = static_cast<uint8_t*>(rx);
  chunk.size = rounded;
  chunk.used = need;
  chunk.fd = fd;
  state.chunks.push_back(std::move(chunk));
  state.bump_hint = state.chunks.size() - 1;
  *code = static_cast<uint8_t*>(rx);
  *code_rw = static_cast<uint8_t*>(rw);
  A64JitCodeBytesStorage().fetch_add(static_cast<int64_t>(rounded),
                                     std::memory_order_relaxed);
#if defined(__ANDROID__)
  {
    static std::atomic<uint32_t> grow_logs{0};
    if (grow_logs.fetch_add(1, std::memory_order_relaxed) % 32 == 0) {
      __android_log_print(
          ANDROID_LOG_INFO, "NestVmMem",
          "shared_jit_chunks=%zu jit_code_mb=%.1f jit_blocks=%llu budget_mb=%lld",
          state.chunks.size(),
          static_cast<double>(
              A64JitCodeBytesStorage().load(std::memory_order_relaxed)) /
              1048576.0,
          static_cast<unsigned long long>(
              A64JitBlockCountStorage().load(std::memory_order_relaxed)),
          static_cast<long long>(A64JitCodeBudget() / 1048576));
    }
  }
#endif
  return true;
#else
  (void)state;
  (void)need;
  (void)code;
  (void)code_rw;
  return false;
#endif
}

}  // namespace

bool AllocateSharedJitCode(size_t code_size, bool allow_over_budget,
                           uint8_t** code, uint8_t** code_rw,
                           size_t* mapped_size, bool* dual_mapped,
                           std::string* error) {
  if (code == nullptr || code_rw == nullptr || mapped_size == nullptr ||
      dual_mapped == nullptr) {
    return false;
  }
  const size_t aligned_size =
      std::max<size_t>(16, (code_size + 15) & ~size_t{15});
  SharedJitState& state = SharedState();
  std::lock_guard<std::mutex> lock(state.mu);
  const int64_t live =
      A64JitCodeLiveBytesStorage().load(std::memory_order_relaxed);
  if (!allow_over_budget &&
      live + static_cast<int64_t>(aligned_size) > A64JitCodeBudget()) {
    g_jit_code_budget_refusals.fetch_add(1, std::memory_order_relaxed);
    if (error != nullptr) *error = "nativevm: JIT code budget exhausted";
    return false;
  }
  // 1) 优先从上次使用的 chunk 顺序 bump（整块共享池，绝大多数分配走这里）。
  const size_t n = state.chunks.size();
  if (n != 0) {
    for (size_t step = 0; step < n; ++step) {
      const size_t idx = (state.bump_hint + step) % n;
      SharedCodeChunk& chunk = state.chunks[idx];
      const size_t offset = (chunk.used + 15) & ~size_t{15};
      if (offset + aligned_size <= chunk.size) {
        chunk.used = offset + aligned_size;
        state.bump_hint = idx;
        *code = chunk.rx + offset;
        *code_rw = chunk.rw + offset;
        *mapped_size = aligned_size;
        *dual_mapped = true;
        A64JitCodeLiveBytesStorage().fetch_add(
            static_cast<int64_t>(aligned_size), std::memory_order_relaxed);
        return true;
      }
    }
    // 2) 再尝试复用已释放块的空闲区间（代码 epoch 变更/ purge 后回收的区间）。
    for (SharedCodeChunk& chunk : state.chunks) {
      for (auto it = chunk.free_extents.begin();
           it != chunk.free_extents.end(); ++it) {
        if (it->second < aligned_size) continue;
        const size_t offset = it->first;
        if (it->second == aligned_size) {
          chunk.free_extents.erase(it);
        } else {
          it->first += aligned_size;
          it->second -= aligned_size;
        }
        *code = chunk.rx + offset;
        *code_rw = chunk.rw + offset;
        *mapped_size = aligned_size;
        *dual_mapped = true;
        A64JitCodeLiveBytesStorage().fetch_add(
            static_cast<int64_t>(aligned_size), std::memory_order_relaxed);
        return true;
      }
    }
  }
  // 3) 新开 1MB chunk。
  if (!GrowChunkLocked(state, aligned_size, code, code_rw)) {
    if (error != nullptr) *error = "nativevm: JIT code mmap failed";
    return false;
  }
  *mapped_size = aligned_size;
  *dual_mapped = true;
  A64JitCodeLiveBytesStorage().fetch_add(static_cast<int64_t>(aligned_size),
                                         std::memory_order_relaxed);
  return true;
}

void ReleaseSharedJitCodeExtent(uint8_t* code, size_t size) {
  if (code == nullptr || size == 0) return;
  SharedJitState& state = SharedState();
  std::lock_guard<std::mutex> lock(state.mu);
  A64JitCodeLiveBytesStorage().fetch_sub(static_cast<int64_t>(size),
                                         std::memory_order_relaxed);
  const uintptr_t address = reinterpret_cast<uintptr_t>(code);
  for (SharedCodeChunk& chunk : state.chunks) {
    const uintptr_t begin = reinterpret_cast<uintptr_t>(chunk.rx);
    const uintptr_t end = begin + chunk.size;
    if (address < begin || address >= end) continue;
    const size_t offset = static_cast<size_t>(address - begin);
    auto it = chunk.free_extents.begin();
    while (it != chunk.free_extents.end() && it->first < offset) ++it;
    it = chunk.free_extents.insert(it, {offset, size});
    if (it != chunk.free_extents.begin()) {
      auto prev = it - 1;
      if (prev->first + prev->second == it->first) {
        prev->second += it->second;
        it = chunk.free_extents.erase(it);
        it = prev;
      }
    }
    auto next = it + 1;
    if (next != chunk.free_extents.end() &&
        it->first + it->second == next->first) {
      it->second += next->second;
      chunk.free_extents.erase(next);
    }
    // 只归还「合并后空闲区间完整覆盖」的整页：JIT 块按 16 字节对齐分配，
    // 同一 4K 页内可能同时有仍存活的相邻块。旧实现按被释放块自身范围把
    // 页向下/向上取整，会 punch-hole 掉邻居块所在页，表现为淘汰回收开始后
    // 其他线程执行 JIT 块时随机 SIGSEGV/读到被清零的指令。
    static const size_t page = static_cast<size_t>(::sysconf(_SC_PAGESIZE));
    const size_t merged_begin = it->first;
    const size_t merged_end = it->first + it->second;
    const size_t page_lo = (merged_begin + page - 1) & ~(page - 1);
    const size_t page_hi = merged_end & ~(page - 1);
    if (page_hi > page_lo) {
      if (chunk.rw != nullptr) {
        ::madvise(chunk.rw + page_lo, page_hi - page_lo, MADV_DONTNEED);
      }
#if defined(__linux__) && defined(SYS_fallocate) && defined(FALLOC_FL_PUNCH_HOLE) && \
    defined(FALLOC_FL_KEEP_SIZE)
      if (chunk.fd >= 0) {
        // shmem/memfd 双映射（rw + rx）下仅 madvise rw 不会释放 page cache 页，
        // rx 映射仍钉住代码页。punch-hole 保持文件大小不变并从页缓存真正丢页，
        // 下次复用该区间写入时按需重新缺页（读取已写内容前必然先写入）。
        ::syscall(SYS_fallocate, chunk.fd,
                  FALLOC_FL_PUNCH_HOLE | FALLOC_FL_KEEP_SIZE,
                  static_cast<off_t>(page_lo),
                  static_cast<off_t>(page_hi - page_lo));
      }
#endif
    }
    return;
  }
  ::munmap(code, size);
}

NativeBlock* LookupSharedNativeBlock(uintptr_t address_space_key,
                                     uint64_t guest_pc, uint64_t code_epoch) {
  SharedJitState& state = SharedState();
  std::lock_guard<std::mutex> lock(state.mu);
  auto it = state.blocks.find(SharedBlockKey{address_space_key, guest_pc});
  if (it == state.blocks.end()) return nullptr;
  NativeBlock* block = it->second;
  if (block == nullptr || block->code_epoch != code_epoch) {
    if (block != nullptr) {
      block->retired = 1;
      block->code_epoch = 0;
      A64JitBlockCountStorage().fetch_sub(1, std::memory_order_relaxed);
    }
    state.blocks.erase(it);
    return nullptr;
  }
  block->ref_count.fetch_add(1, std::memory_order_relaxed);
  return block;
}

NativeBlock* PublishSharedNativeBlock(NativeBlock* candidate) {
  if (candidate == nullptr) return nullptr;
  SharedJitState& state = SharedState();
  NativeBlock* existing = nullptr;
  {
    std::lock_guard<std::mutex> lock(state.mu);
    const SharedBlockKey key = MakeKey(candidate);
    auto it = state.blocks.find(key);
    if (it != state.blocks.end() && it->second != nullptr &&
        it->second->code_epoch == candidate->code_epoch) {
      existing = it->second;
      existing->ref_count.fetch_add(1, std::memory_order_relaxed);
    } else {
      state.blocks[key] = candidate;
      candidate->ref_count.fetch_add(1, std::memory_order_relaxed);
    }
  }
  if (existing != nullptr) {
    // 并发编译同一 PC：丢弃本次候选代码，复用先发布者的块。
    ReleaseSharedJitCodeExtent(candidate->code, candidate->code_size);
    NativeBlock::Free(candidate);
    return existing;
  }
  A64JitBlockCountStorage().fetch_add(1, std::memory_order_relaxed);
  return candidate;
}

void ReleaseSharedNativeBlock(NativeBlock* block) {
  if (block == nullptr) return;
  SharedJitState& state = SharedState();
  bool last = false;
  {
    std::lock_guard<std::mutex> lock(state.mu);
    // 引用计数递减与全局表摘除必须在同一临界区内完成，否则与 Lookup 并发
    // 时可能出现 refs 已归零但表项仍被查到并“复活”的竞态。
    const uint32_t prev =
        block->ref_count.fetch_sub(1, std::memory_order_acq_rel);
    if (prev != 1) return;
    if (!block->retired) {
      auto it = state.blocks.find(MakeKey(block));
      if (it != state.blocks.end() && it->second == block) {
        state.blocks.erase(it);
      }
      A64JitBlockCountStorage().fetch_sub(1, std::memory_order_relaxed);
    }
    last = true;
  }
  if (!last) return;
  if (block->code != nullptr) {
    ReleaseSharedJitCodeExtent(block->code, block->code_size);
  }
  NativeBlock::Free(block);
}

void RetireSharedNativeBlocksForAddressSpace(uintptr_t address_space_key) {
  if (address_space_key == 0) return;
  SharedJitState& state = SharedState();
  std::lock_guard<std::mutex> lock(state.mu);
  for (auto it = state.blocks.begin(); it != state.blocks.end();) {
    if (it->first.space != address_space_key) {
      ++it;
      continue;
    }
    NativeBlock* block = it->second;
    it = state.blocks.erase(it);
    if (block == nullptr) continue;
    // 只摘表并标记 retired；代码页必须等最后一个租约（ref_count）释放后
    // 才能回收。挂起时可能仍有线程处于 JIT 块中（未及时到安全点），若这里
    // 立即 punch-hole/复用代码区间，该线程恢复后会执行已被覆盖的机器码，
    // 表现为 guest 堆元数据被随机写坏。ReleaseSharedNativeBlock 在 ref=1→0
    // 时会统一释放代码 extent。
    block->retired = 1;
    block->code_epoch = 0;
    A64JitBlockCountStorage().fetch_sub(1, std::memory_order_relaxed);
  }
}

void PrivatizeSharedJitCodeAfterForkChild() {
#if defined(__linux__) && defined(SYS_memfd_create)
  SharedJitState& state = SharedState();
  const size_t page_size = static_cast<size_t>(::sysconf(_SC_PAGESIZE));
  for (SharedCodeChunk& chunk : state.chunks) {
    if (chunk.rw == nullptr || chunk.rx == nullptr || chunk.size == 0) continue;
    const int fd = static_cast<int>(
        ::syscall(SYS_memfd_create, "nestvm-jit", 1 /* MFD_CLOEXEC */));
    if (fd < 0) continue;
    if (::ftruncate(fd, static_cast<off_t>(chunk.size)) != 0) {
      ::close(fd);
      continue;
    }
    const size_t copy_size =
        std::min(chunk.size, (chunk.used + page_size - 1) & ~(page_size - 1));
    size_t written = 0;
    bool copy_ok = true;
    while (written < copy_size) {
      const ssize_t n = ::pwrite(fd, chunk.rw + written, copy_size - written,
                                 static_cast<off_t>(written));
      if (n <= 0) {
        copy_ok = false;
        break;
      }
      written += static_cast<size_t>(n);
    }
    if (!copy_ok) {
      ::close(fd);
      continue;
    }
    void* rw = ::mmap(chunk.rw, chunk.size, PROT_READ | PROT_WRITE,
                      MAP_SHARED | MAP_FIXED, fd, 0);
    if (rw == MAP_FAILED) {
      ::close(fd);
      continue;
    }
    void* rx = ::mmap(chunk.rx, chunk.size, PROT_READ | PROT_EXEC,
                      MAP_SHARED | MAP_FIXED, fd, 0);
    ::close(fd);
    if (rx == MAP_FAILED) continue;
    chunk.rw = static_cast<uint8_t*>(rw);
    chunk.rx = static_cast<uint8_t*>(rx);
  }
#endif
}

}  // namespace nestvm::nativevm