// 全局共享 JIT 块缓存与代码池。
//
// 背景：此前每个 A64Cpu（每个 guest 线程）都维护独立的 native_blocks_ 代码
// 表与 memfd 代码池。大型应用启动后 ~200 个 guest 线程，实测唯一 guest PC 仅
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
  // 全局块缓存 LRU：head 最新、tail 最旧。表自身持有一份强引用，线程退出
  // 不再释放热块，避免新线程/短生命周期线程重复编译同一批 guest 代码。
  NativeBlock* lru_head = nullptr;
  NativeBlock* lru_tail = nullptr;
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

void LruUnlinkLocked(SharedJitState& state, NativeBlock* block) {
  if (block == nullptr) return;
  if (block->cache_prev != nullptr) {
    block->cache_prev->cache_next = block->cache_next;
  } else if (state.lru_head == block) {
    state.lru_head = block->cache_next;
  }
  if (block->cache_next != nullptr) {
    block->cache_next->cache_prev = block->cache_prev;
  } else if (state.lru_tail == block) {
    state.lru_tail = block->cache_prev;
  }
  block->cache_prev = nullptr;
  block->cache_next = nullptr;
}

void LruPushHeadLocked(SharedJitState& state, NativeBlock* block) {
  block->cache_prev = nullptr;
  block->cache_next = state.lru_head;
  if (state.lru_head != nullptr) state.lru_head->cache_prev = block;
  state.lru_head = block;
  if (state.lru_tail == nullptr) state.lru_tail = block;
}

void LruTouchLocked(SharedJitState& state, NativeBlock* block) {
  if (block == nullptr || state.lru_head == block) return;
  LruUnlinkLocked(state, block);
  LruPushHeadLocked(state, block);
}

// 释放表持有的缓存强引用；返回 true 表示没有任何线程租约，可立即回收。
bool DropCacheRefLocked(NativeBlock* block) {
  const uint32_t after =
      block->ref_count.fetch_sub(1, std::memory_order_acq_rel) - 1;
  return after == 0;
}

void FreeDeadSharedBlocks(std::vector<NativeBlock*>& dead) {
  for (NativeBlock* block : dead) {
    if (block == nullptr) continue;
    if (block->code != nullptr) {
      ReleaseSharedJitCodeExtent(block->code, block->code_size);
    }
    NativeBlock::Free(block);
  }
  dead.clear();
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
  NativeBlock* dead = nullptr;
  NativeBlock* result = nullptr;
  {
    std::lock_guard<std::mutex> lock(state.mu);
    auto it = state.blocks.find(SharedBlockKey{address_space_key, guest_pc});
    if (it != state.blocks.end()) {
      NativeBlock* block = it->second;
      if (block == nullptr || block->retired ||
          block->code_epoch != code_epoch) {
        state.blocks.erase(it);
        if (block != nullptr) {
          LruUnlinkLocked(state, block);
          block->retired = 1;
          block->code_epoch = 0;
          A64JitBlockCountStorage().fetch_sub(1, std::memory_order_relaxed);
          if (DropCacheRefLocked(block)) dead = block;
        }
      } else {
        block->ref_count.fetch_add(1, std::memory_order_relaxed);
        LruTouchLocked(state, block);
        result = block;
      }
    }
  }
  if (dead != nullptr) {
    if (dead->code != nullptr) {
      ReleaseSharedJitCodeExtent(dead->code, dead->code_size);
    }
    NativeBlock::Free(dead);
  }
  return result;
}

NativeBlock* PublishSharedNativeBlock(NativeBlock* candidate) {
  if (candidate == nullptr) return nullptr;
  SharedJitState& state = SharedState();
  NativeBlock* existing = nullptr;
  NativeBlock* stale_dead = nullptr;
  {
    std::lock_guard<std::mutex> lock(state.mu);
    const SharedBlockKey key = MakeKey(candidate);
    auto it = state.blocks.find(key);
    if (it != state.blocks.end() && it->second != nullptr &&
        !it->second->retired &&
        it->second->code_epoch == candidate->code_epoch) {
      existing = it->second;
      existing->ref_count.fetch_add(1, std::memory_order_relaxed);
      LruTouchLocked(state, existing);
    } else {
      if (it != state.blocks.end()) {
        NativeBlock* old = it->second;
        state.blocks.erase(it);
        if (old != nullptr) {
          LruUnlinkLocked(state, old);
          old->retired = 1;
          old->code_epoch = 0;
          A64JitBlockCountStorage().fetch_sub(1, std::memory_order_relaxed);
          if (DropCacheRefLocked(old)) stale_dead = old;
        }
      }
      state.blocks[key] = candidate;
      // 表缓存持一份强引用 + 编译线程租约一份。
      candidate->ref_count.fetch_add(2, std::memory_order_relaxed);
      LruPushHeadLocked(state, candidate);
    }
  }
  if (stale_dead != nullptr) {
    if (stale_dead->code != nullptr) {
      ReleaseSharedJitCodeExtent(stale_dead->code, stale_dead->code_size);
    }
    NativeBlock::Free(stale_dead);
  }
  if (existing != nullptr) {
    g_publish_dups.fetch_add(1, std::memory_order_relaxed);
    // 并发编译同一 PC：丢弃本次候选代码，复用先发布者的块。
    ReleaseSharedJitCodeExtent(candidate->code, candidate->code_size);
    NativeBlock::Free(candidate);
    return existing;
  }
  A64JitBlockCountStorage().fetch_add(1, std::memory_order_relaxed);
  return candidate;
}

void TouchSharedNativeBlocks(const std::vector<NativeBlock*>& blocks) {
  if (blocks.empty()) return;
  SharedJitState& state = SharedState();
  std::lock_guard<std::mutex> lock(state.mu);
  // 块在本地租约存活期间不会被释放；全局表摘除时必先置 retired 并同步
  // 摘离 LRU。这里在锁内只检查 retired 即可安全 touch，无需对每个块做
  // 一次随机访存的 unordered_map 查找（256 块 × 多线程高频调用时全局锁
  // 临界区过长，实测导致 2 个热线程 90% CPU 耗在 LruTouch/LruUnlink 锁竞争）。
  for (NativeBlock* block : blocks) {
    if (block == nullptr || block->retired != 0) continue;
    LruTouchLocked(state, block);
  }
}

static void ReleaseSharedNativeBlocksImpl(NativeBlock* const* blocks,
                                          size_t count) {
  if (blocks == nullptr || count == 0) return;
  SharedJitState& state = SharedState();
  // 绝大多数租约释放只是把 ref_count 减一（全局表自身持有的强引用仍在），
  // 完全不需要拿全局互斥锁。本地租约表裁剪一次释放两千个块时，旧实现会
  // 持锁遍历全部 2000 项，把其他线程卡在 Lookup/Evict/Touch 上（实测几十
  // 个线程排队等 state.mu，UI 帧间隔飙升到 39s）。这里先无锁递减，仅把
  // 真正归零（prev==1）的块收集起来，再短时间持锁清理。
  std::vector<NativeBlock*> dead;
  std::vector<NativeBlock*> last_refs;
  for (size_t i = 0; i < count; ++i) {
    NativeBlock* block = blocks[i];
    if (block == nullptr) continue;
    const uint32_t prev =
        block->ref_count.fetch_sub(1, std::memory_order_acq_rel);
    if (prev == 1) last_refs.push_back(block);
  }
  if (!last_refs.empty()) {
    std::lock_guard<std::mutex> lock(state.mu);
    for (NativeBlock* block : last_refs) {
      // 已 retired 的块最后一个租约释放；或异常情况下脱离了表。
      if (!block->retired) {
        auto it = state.blocks.find(MakeKey(block));
        if (it != state.blocks.end() && it->second == block) {
          state.blocks.erase(it);
          A64JitBlockCountStorage().fetch_sub(1, std::memory_order_relaxed);
        }
        LruUnlinkLocked(state, block);
        block->retired = 1;
      }
      dead.push_back(block);
    }
  }
  for (NativeBlock* block : dead) {
    if (block->code != nullptr) {
      ReleaseSharedJitCodeExtent(block->code, block->code_size);
    }
    NativeBlock::Free(block);
  }
}

void ReleaseSharedNativeBlocks(const std::vector<NativeBlock*>& blocks) {
  ReleaseSharedNativeBlocksImpl(blocks.data(), blocks.size());
}

void ReleaseSharedNativeBlock(NativeBlock* block) {
  ReleaseSharedNativeBlocksImpl(&block, 1);
}

size_t EvictSharedJitCache(uintptr_t address_space_key, size_t min_blocks,
                           size_t min_bytes) {
  SharedJitState& state = SharedState();
  std::vector<NativeBlock*> dead;
  size_t freed_blocks = 0;
  size_t freed_bytes = 0;
  {
    std::lock_guard<std::mutex> lock(state.mu);
    auto evict_node = [&](NativeBlock* cur) {
      auto it = state.blocks.find(MakeKey(cur));
      if (it != state.blocks.end() && it->second == cur) {
        state.blocks.erase(it);
      }
      LruUnlinkLocked(state, cur);
      cur->retired = 1;
      cur->code_epoch = 0;
      const size_t bytes = cur->code_size;
      A64JitBlockCountStorage().fetch_sub(1, std::memory_order_relaxed);
      if (DropCacheRefLocked(cur)) {
        dead.push_back(cur);
        freed_bytes += bytes;
      }
      ++freed_blocks;
    };
    const size_t initial_blocks = state.blocks.size();
    // 第一轮只回收无租约的纯缓存块，代码立即归还。扫描必须有预算：
    // 65k 块里绝大多数被各线程本地租约持有的时候，从 LRU 尾部线性扫完整表
    // 会把全局 JIT 锁按住数毫秒甚至更久，所有线程在共享表锁上排队，
    // 表现为主线程 UI 卡死（NestVmNativeStuck/top 400%+）。这里只快速看
    // 最近一段 LRU；找不到足够无租约块就交给下面的“摘表 retired”快路径。
    const size_t scan_limit =
        min_blocks > 0 ? std::min<size_t>(initial_blocks, 1024)
                       : std::min<size_t>(initial_blocks, 2048);
    size_t scanned = 0;
    NativeBlock* cur = state.lru_tail;
    while (cur != nullptr && scanned < scan_limit &&
           (freed_blocks < min_blocks || freed_bytes < min_bytes)) {
      ++scanned;
      NativeBlock* newer = cur->cache_prev;
      if (address_space_key != 0 &&
          cur->address_space_key != address_space_key) {
        cur = newer;
        continue;
      }
      if (cur->retired ||
          cur->ref_count.load(std::memory_order_acquire) != 1) {
        cur = newer;
        continue;
      }
      evict_node(cur);
      cur = newer;
    }
    // 第二淘汰轮：无租约冷块不够时，按 LRU 尾部把租约块摘表并标记 retired，
    // 块名额立即释放；代码由最后一个租约释放时真正回收。否则每个线程本地
    // 租约表都可能长期持有冷块（~200 线程 × 数千租约），全局表满后所有块
    // ref_count>1，永远找不到“无租约块”，新编译全部被拒绝、进程永久退回
    // 解释器（实测地图初始化卡死）。LRU 尾部是全局最久未命中/未链式 touch
    // 的块；摘除后热块会经 Lookup 重新挂回队首，冷块不再重编译。
    // guard 防止任何异常链表损坏导致持锁死循环。
    if (freed_blocks < min_blocks) {
      size_t guard = initial_blocks + 8;
      cur = state.lru_tail;
      while (cur != nullptr && freed_blocks < min_blocks && guard-- > 0) {
        NativeBlock* newer = cur->cache_prev;
        if (cur->retired ||
            (address_space_key != 0 &&
             cur->address_space_key != address_space_key)) {
          cur = newer;
          continue;
        }
        evict_node(cur);
        cur = newer;
      }
    }
  }
  FreeDeadSharedBlocks(dead);
  return freed_blocks;
}

void RetireSharedNativeBlocksForAddressSpace(uintptr_t address_space_key) {
  if (address_space_key == 0) return;
  SharedJitState& state = SharedState();
  std::vector<NativeBlock*> dead;
  {
    std::lock_guard<std::mutex> lock(state.mu);
    for (auto it = state.blocks.begin(); it != state.blocks.end();) {
      if (it->first.space != address_space_key) {
        ++it;
        continue;
      }
      NativeBlock* block = it->second;
      it = state.blocks.erase(it);
      if (block == nullptr) continue;
      // 摘表并标记 retired；代码页必须等最后一个租约（ref_count）释放后
      // 才能回收。若当前没有租约，表缓存引用一释放即可立即回收代码。
      LruUnlinkLocked(state, block);
      block->retired = 1;
      block->code_epoch = 0;
      A64JitBlockCountStorage().fetch_sub(1, std::memory_order_relaxed);
      if (DropCacheRefLocked(block)) dead.push_back(block);
    }
  }
  FreeDeadSharedBlocks(dead);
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

bool NestVmLookupJitCodeAddress(uint64_t host_address, uint64_t* guest_pc,
                                uint64_t* block_base, uint64_t* block_size) {
  SharedJitState& state = SharedState();
  std::lock_guard<std::mutex> lock(state.mu);
  for (const auto& kv : state.blocks) {
    NativeBlock* block = kv.second;
    if (block == nullptr || block->code == nullptr || block->retired) continue;
    const uint64_t base = reinterpret_cast<uint64_t>(block->code);
    if (host_address < base || host_address >= base + block->code_size) continue;
    if (guest_pc != nullptr) *guest_pc = block->guest_pc;
    if (block_base != nullptr) *block_base = base;
    if (block_size != nullptr) *block_size = block->code_size;
    return true;
  }
  return false;
}

}  // namespace nestvm::nativevm
