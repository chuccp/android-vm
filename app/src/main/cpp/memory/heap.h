// Guest Heap（docs 02 章）：非移动 arena + 空闲链复用 + mark-sweep
// + 分配失败 GC 重试链（docs 12 章 22.10 AllocateInternalWithGc）
// + 批次 1：元数据并发保护与 GC locked accessor
//   （docs/multi-carrier-coroutine-implementation.md §8.1）
#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <map>
#include <unordered_map>
#include <vector>

#include "runtime_lib/atomic.h"
#include "runtime_lib/shared_mutex.h"

namespace nestvm::runtime {
struct ObjHeader;
struct VClass;
}  // namespace nestvm::runtime

namespace nestvm::mem {

// 挂起 GuestTask 的 fiber 栈/寄存器保存区枚举（gc.cc 保守栈扫描消费）：
// add(base, bytes, arg) 登记一段需保守扫描的内存区。由 core/builtins.cc 在
// GuestSchedOps 装接时注册（经 ops->visit_stacks 调入 coroutine/）；不链
// coroutine/ 的二进制不注册 = 仅扫本线程 C++ 栈。
using StackRangeAddFn = void (*)(void* base, size_t bytes, void* arg);
using StackRangeVisitorFn = void (*)(void* ctx, StackRangeAddFn add, void* arg);

// VM 级栈区提供者注册表（docs/multi-carrier-coroutine-implementation.md
// §7.3 / §9.5）：多 Carrier 下每个 Carrier/Scheduler 各注册一份，GC owner 必须
// 枚举全部提供者的栈区，不能只看到自己线程安装的那一份（原先是 thread_local，
// 跨 Carrier 漏扫挂起 fiber 栈）。读取高频路径可用线程局部缓存，但缓存失效必须
// 回到本注册表。
void AddGlobalStackProvider(StackRangeVisitorFn fn, void* ctx);
void RemoveGlobalStackProvider(StackRangeVisitorFn fn, void* ctx);
// 替换为单提供者（fn=nullptr 清空）；既有单调度器调用点保持原语义。
void SetGlobalStackProvider(StackRangeVisitorFn fn, void* ctx);
// 枚举全部已注册提供者（快照后锁外回调：提供者回调里再注册/注销不得自锁）。
void VisitGlobalStackRanges(StackRangeAddFn add, void* arg);

// 宿主内存暴露给 Guest 原生代码的直址范围登记表（Java Heap region、JNI
// Get*Elements/GetString* 副本、Unsafe.allocateMemory、DirectByteBuffer mmap）。
// Guest 外部 libc 包装（memcpy/strlen/...）的内存校验以 GuestAddressSpace
// 为主；这些直址指针不在 GuestAddressSpace 映射表里，但宿主确实可读写，需
// 作为合法 Guest 可访问内存放行。
void RegisterHostAccessibleRange(uintptr_t begin, size_t size,
                                 bool writable = true);
void UnregisterHostAccessibleRange(uintptr_t begin);
bool HostAccessibleRangeCovers(uintptr_t address, size_t size,
                               bool require_writable = true);
size_t HostAccessibleSpanFrom(uintptr_t address, size_t max_size,
                              bool require_writable = true);

class Heap {
 public:
  // ART kMaxGcAttempts（docs 12 章 22.10）：分配失败重试链的全堆 GC 轮数上限。
  static constexpr int kMaxGcAttempts = 5;

  // 默认容量 256MB（业务负载 64MB 偏小——messagePump 3.5 分钟即耗尽；设备 RAM 允许）。
  explicit Heap(size_t capacity = 256 * 1024 * 1024);
  ~Heap();

  Heap(const Heap&) = delete;
  Heap& operator=(const Heap&) = delete;

  // 分配 size 字节并清零；先查空闲链；失败进入 22.10 AllocateInternalWithGc
  // 重试链（gc_trigger_ 回收后重试，至 kMaxGcAttempts）；仍失败返回 nullptr
  //（调用方抛 OutOfMemoryError）。未装 GC 触发器时行为同旧语义（直接 nullptr）。
  // 分配路径在触发 GC 前必须已释放 Heap 锁（§8.1）：GC 自行取独占锁。
  // keep_pinned=true：分配结果在堆锁内原子加入钉住根，调用方在对象发布/失败
  // 收尾后必须 Unpin；用于 VClass 等在 guest 代码/GC 可介入前尚未发布到
  // all_classes_ 的半成品对象（否则并发 GC 会把它当垃圾回收）。
  void* Alloc(size_t size, bool keep_pinned = false);

  // 临时诊断：分配采样观察者（仅在 debug.nestvm.allocprof=1 时安装）。
  using AllocObserverFn = void (*)(size_t size);
  static void SetAllocObserver(AllocObserverFn fn);

  // ---- 堆外原生资源登记（对齐 ART 外部内存语义）----
  // Bitmap 像素等由 native malloc 持有的资源不属于 Guest 堆对象，登记到其
  // owner（VObject 起始地址）名下：GC 标记后、清扫前检查 owner 标记位，未
  // 标记即调用 release 释放，避免 Java 对象被回收后原生内存泄漏。owner 存续
  // 期间由 Java/native 显式释放时走 ReleaseExternalResource 反登记。
  using ExternalReleaseFn = void (*)(void* resource);
  void RegisterExternalResource(void* owner, void* resource, ExternalReleaseFn release);
  void ReleaseExternalResource(void* owner);
  void SweepExternalResourcesLocked();

  // 分配失败 GC 接线：trigger(ctx) = 一轮 mark-sweep（core/gc.cc CollectGarbage）。
  // 单流同步模型下无「在跑 GC」可等待——重试链即刻触发即刻完成；
  // GC 持独占锁期间的嵌套分配直接返回 nullptr（防自锁）。
  using GcTriggerFn = void (*)(void* ctx);
  void SetGcTrigger(GcTriggerFn fn, void* ctx);

  // ---- 主动 GC 水位（对齐 ART 的 growth-threshold 触发口径）----
  //
  // 旧语义只在「分配已经失败」时才触发 GC，堆因此是一条只涨不回收的高水位线，
  // 业务负载下会一路顶到 capacity_ 才进入 OOM 重试链——既不符合 ART 语义，也让
  // 宿主进程 RSS 白白涨到堆上限。这里按「上次 GC 后允许再涨 kProactiveGcGrowthPercent」
  // 维护水位：分配成功且 used_ 越过水位时，在不持 mu_ 处主动跑一轮 GC。
  //
  // 刚分配出的块尚未交给调用方，本轮清扫看不到它，触发前必须先 Pin。
  static constexpr size_t kMinProactiveGcBytes = 32u << 20;  // 32MB 以下不主动 GC（收紧水位，限制高水位碎片）
  static constexpr size_t kProactiveGcGrowthPercent = 20;   // 允许上次 GC 后再涨 20%（原 100% 让堆高水位翻倍，常驻偏大）
  // 越过水位后继续涨这么多仍等不到空闲窗口，就改为在分配点同步 GC：
  // 否则持续忙（无输入/无动画空闲窗口）的 App 会让堆一路涨到容量 75% 才回收
  // （实测高德忙时堆涨到约 170MB 且一轮 GC 都不跑，而清扫后 live 只有约 20MB）。
  static constexpr size_t kProactiveGcUrgentSlackBytes = 16u << 20;  // 16MB

  // 主动 GC 延迟执行（对齐 ART 并发/空闲 GC）：越过水位只登记 pending，
  // 由会话事件循环在无输入/无动画的空闲窗口调用 CollectGarbage 回收；
  // 仅当 used_ 逼近容量上限时回落到分配点同步 GC，防止堆涨破容量。
  bool HasPendingProactiveGc() const {
    return proactive_gc_pending_.load(std::memory_order_relaxed);
  }
  bool TakePendingProactiveGc() {
    return proactive_gc_pending_.exchange(false, std::memory_order_acq_rel);
  }

  // GC 钉住根（ART pre-allocated OOM 等）：Sweep 恒保留；gc.cc 标记传递闭包入口。
  void Pin(void* obj);
  void Unpin(void* obj);
  // 返回钉住根快照（持共享锁拷贝；不返回内部容器引用，避免锁外悬空）。
  std::vector<void*> pinned() const;

  // GC 观测（runtime_contract 堆水位行扩展）：轮数/累计回收字节/
  // 重试链救回（分配失败→GC→重试成功）次数。
  void NoteGcRun(size_t freed_bytes, uint64_t elapsed_us = 0);
  size_t gc_runs() const;
  size_t gc_freed_bytes() const;
  size_t gc_time_us() const;
  size_t alloc_recovered() const;
  // 累计经 madvise(MADV_DONTNEED) 归还内核的堆字节数（GC 收尾裁剪）。
  size_t trimmed_bytes() const;

  // 是否为在堆对象起始地址（存活对象）
  bool IsHeapStart(const void* p) const;
  // 粗地址区间过滤（持堆锁/GC 期间调用）：非该区间的字面量直接跳过，
  // 保守栈扫描/静态根扫描无需逐个进入 1MB 桶查找。
  bool MaybeHeapAddressLocked(uintptr_t addr) const {
    return addr >= region_span_lo_ && addr < region_span_hi_;
  }
  uint32_t ObjectIdentity(const void* p) const;

  // 是否为堆分配区地址（快速范围判别：O(#regions)，无哈希查找）。
  // 解释器引用卫生墙的常驻判真路径——ART debug IsValidObject 同型空间范围
  // 判别；完全在堆外的野指针仍会落到诊断路径。
  bool IsHeapPointer(const void* p) const;

  // 脏指针形态诊断（CheckRef 卫生墙注记；仅失败路径调用，O(live)）：
  //   kNull        空
  //   kHeapStart   存活对象起点（调用方已先行判真）
  //   kHeapInterior 落在某存活对象【内部】（owner/owner_off 给出包含对象与
  //                内偏移——半写/槽错位的直接证据）
  //   kReclaimed   落在堆分配区（[base,used)）但不落在任何存活对象——
  //                清扫残骸（死对象槽：槽存旧指针、对象已被 mark-sweep 回收）
  //   kOutside     完全在堆分配区外（栈/映射垃圾位型）
  enum class PtrShape : uint8_t { kNull, kHeapStart, kHeapInterior, kReclaimed, kOutside };
  PtrShape ClassifyPtr(const void* p, const void** owner, size_t* owner_off) const;

  // 遍历全部在堆对象起点（gc.cc framework 单例兜底扫描用）
  void ForEachAllocated(void (*fn)(void* obj, void* arg), void* arg) const;

  // 清扫：保留 live 中的块（+ pinned 钉住根），其余按块回收进空闲链复用
  void Sweep(const std::vector<void*>& live);

  size_t bytes_allocated() const;
  size_t capacity() const { return capacity_; }
  // 调整堆预算（AOSP android:largeHeap -> heapmaxsize 512MB）；仅允许在
  // Guest 线程启动前的单线程装配期放大，不缩小已有预算。
  void SetCapacity(size_t capacity);
  // 堆实例代号（进程内单调递增，永不复用）。供「按堆缓存的外部单例」校验归属：
  // 堆销毁后其地址可能被新堆复用，只比指针不足以识别陈旧缓存。
  uint64_t id() const { return id_; }
  size_t live_count() const;

  // ---- GC 独占锁与 locked accessor（§8.1）----
  //
  // GC owner 用 GcExclusiveLock 取得 Heap 独占锁；持锁期间只能调用 *Locked
  // 接口。公共接口在 DEBUG 构建下断言「本线程未持 GC 独占锁」，用于识别「GC
  // 持锁后再次进入公共 Heap API」的自锁（§8.1 要求）。判定按线程作用域：
  // 其他线程在 GC 期间调用公共接口属正常排队（阻塞在 mu_），不触发断言。
  class GcExclusiveLock {
   public:
    explicit GcExclusiveLock(Heap& heap);
    ~GcExclusiveLock();
    GcExclusiveLock(const GcExclusiveLock&) = delete;
    GcExclusiveLock& operator=(const GcExclusiveLock&) = delete;

   private:
    Heap* heap_;
    const Heap* prev_owner_ = nullptr;  // 支持嵌套（同线程重入）恢复
  };

  // 以下接口要求调用方已持有 GcExclusiveLock；内部不再取锁。
  bool IsHeapStartLocked(const void* p) const;
  inline __attribute__((always_inline)) bool IsHeapStartLockedFast(const void* p) const;
  uint32_t ObjectIdentityLocked(const void* p) const;
  PtrShape ClassifyPtrLocked(const void* p, const void** owner, size_t* owner_off) const;
  void ForEachAllocatedLocked(void (*fn)(void* obj, void* arg), void* arg) const;
  void SweepLocked();
  std::vector<void*> PinnedLocked() const;
  size_t bytes_allocated_locked() const;
  size_t live_count_locked() const { return alloc_count_; }
  size_t AllocationSizeLocked(const void* p) const;
  // GC 标记位：非堆起点/已标记返回 false；首次标记返回 true。
  inline bool MarkBitTestAndSetLocked(const void* p);
  void ClearMarkBitsLocked();
  void NoteGcRunLocked(size_t freed_bytes, uint64_t elapsed_us);

 private:
  // 固定槽位而非 vector：IsHeapStart/IsHeapPointer 的无锁快路径直接读取
  // 已发布槽位，槽位地址必须稳定（0 初始化的 base=nullptr 视为未使用）。
  static constexpr size_t kMaxRegions = 128;
  struct Region {
    uint8_t* base = nullptr;
    size_t size = 0;
    std::atomic<size_t> used{0};
    // 对象起点位图：每 kAlign(16) 字节 1 bit，与 region 等长覆盖。
    // 分配/清扫在 mu_ 独占锁内更新，读路径无锁原子读取。
    std::atomic<uint64_t>* starts = nullptr;
    // 直址分配元数据：每 kAlign(16) 字节槽位一个 uint8（原 uint16，堆元数据
    // 占堆 12.5%→6.25%，90MB 堆省 ~5.6MB）。0 = 非对象起点；1..254 = size/16；
    // 255 = 大对象（>4KB，尺寸见 large_allocs_）。顺序分配时与对象写入同一
    // 缓存行推进。
    uint8_t* meta = nullptr;
    // GC 标记位图（每槽 1 bit，GC 持独占锁期间使用）：与 starts 同布局，
    // 使标记/清扫直接按槽位 O(1) 读写，替代开放寻址哈希表。
    uint64_t* mark_bits = nullptr;
  };
  static constexpr uint8_t kMetaLarge = 0xFF;
  // 由地址定位所属 region（无对齐要求）。
  const Region* RegionContainingLocked(uintptr_t addr) const;
  // 由对齐地址定位所属 region 与槽位（未落入任何 region 返回 nullptr）。
  Region* FindRegionLocked(const void* p, size_t* slot_out);
  const Region* FindRegionLocked(const void* p, size_t* slot_out) const;
  // 槽位对象字节数（元数据编码 / 大对象表）。
  size_t SlotSizeLocked(const Region& r, size_t slot) const;
  void InsertAllocationLocked(void* p, size_t size);
  // 已知归属 region 与槽位时的登记快路径（分配路径已解析过 region）。
  void InsertAllocationInRegionLocked(Region* r, size_t slot, void* p, size_t size);

  // 纯分配（空闲链复用 + arena bump + 扩区）；失败返回 nullptr，无 GC。
  // 调用方必须持有 mu_ 独占锁。
  // deferred_zero：大块空闲链复用返回 true 时，块已从空闲链摘除但尚未清零、
  // 尚未登记分配元数据/used_；调用方须在锁外 memset 清零后再重新取锁提交登记。
  void* AllocRawLocked(size_t size, bool* deferred_zero = nullptr);

  // p..p+size 是否完全落在某个 region 内（空闲链坏块诊断用）。调用方持锁。
  bool InAnyRegionLocked(const void* p, size_t size) const;

  // 位图辅助（调用方持写锁或为已发布不可变 region）。
  bool CreateRegionLocked(size_t size, size_t initial_used, uint8_t** base_out);
  void MarkStartLocked(void* p);
  void ClearStartLocked(void* p);

  // DEBUG：公共 API 在 GC 持独占锁期间被调用即 abort（自锁识别）。
  void AssertNoGcLock(const char* api) const;

  mutable runtime_lib::VmSharedMutex mu_;  // 保护以下全部元数据
  // 惰性身份表独立锁：快照每帧对数百 View 读 ObjectIdentity，若与全堆分配
  // 共用 mu_ 独占锁会与 guest 线程分配互相争抢；身份表只增删查自身条目。
  mutable runtime_lib::VmSharedMutex identity_mu_;
  const uint64_t id_;                       // 堆实例代号（构造时取号，先于其余成员）

  std::array<Region, kMaxRegions> regions_;
  // 1MB 桶直接映射到 Region，加速 IsHeapStart 的热路径（桶冲突时回退扫描）。
  // 256 桶在 128 个 region 下几乎必然冲突：被覆盖的 region 每次地址判定都
  // 退化为 O(regions) 线性扫描；放大到 16384 桶（128KB/堆）基本消除冲突。
  static constexpr size_t kRegionBucketBits = 14;
  static constexpr size_t kRegionBucketCount = 1u << kRegionBucketBits;
  std::array<std::atomic<Region*>, kRegionBucketCount> region_buckets_{};
  void IndexRegionLocked(Region* region, uint8_t* base, size_t size);
  size_t region_count_ = 0;
  // 全部堆 region 地址的最小/最大边界（持锁更新/读取）：保守栈扫描先做一次
  // 区间粗过滤，绝大多数非堆字面量无需进入 1MB 桶查找。
  uintptr_t region_span_lo_ = ~static_cast<uintptr_t>(0);
  uintptr_t region_span_hi_ = 0;
  size_t bump_hint_ = 0;  // 下次 bump 优先尝试的 region（持 mu_）
  std::atomic<size_t> published_region_count_{0};
  // 惰性身份表（仅调用过 ObjectIdentity 的对象有记录）；调用方持独占锁。
  mutable std::unordered_map<const void*, uint32_t> identities_;
  // 大对象（> (kMetaLarge-1)*16 ≈ 4KB）尺寸表：极小比例，普通对象不触碰。
  std::unordered_map<const void*, size_t> large_allocs_;
  struct ExternalResource {
    void* resource = nullptr;
    ExternalReleaseFn release = nullptr;
  };
  std::unordered_map<const void*, ExternalResource> external_resources_;
  size_t alloc_count_ = 0;
  // 空闲链：小块（<=64KB，覆盖绝大多数对象/数组/临时缓冲）按 16B 槽位尺寸分桶，
  // 用 257 个桶头 + 64 位非空位图 O(1) 找最合适尺寸；大块用 size->桶头 map。
  // 链接节点统一放宿主侧紧凑节点池（FreeNode 8B），空闲块本体不写任何东西——
  // 保持 GC madvise(DONTNEED) 裁剪安全；此前 map<size, vector<token>> 每次
  // 分配切分剩余块都新建/销毁 map 节点+vector 缓冲，实测知乎 25s 内 290 万次
  // 64B 小分配，是 scudo primary 膨胀/碎片和 UI 线程抖动的主因之一。
  static constexpr size_t kSmallFreeMaxBytes = 65536;
  static constexpr size_t kSmallFreeBins = kSmallFreeMaxBytes / 16 + 1;  // 0..256
  static constexpr size_t kSmallFreeMaskWords = (kSmallFreeBins + 63) / 64;
  static constexpr size_t kLargeFreeStepBytes = 4096;
  static constexpr size_t kLargeFreeBins =
      (8u * 1024u * 1024u - kSmallFreeMaxBytes) / kLargeFreeStepBytes + 1;
  static constexpr size_t kLargeFreeMaskWords = (kLargeFreeBins + 63) / 64;
  struct FreeNode {
    uint32_t token;
    uint32_t next;  // 节点下标 +1；0 = 链尾
    uint32_t bytes; // 空闲块精确字节数（大块 4KB 粗桶内需精确值切分）
  };
  std::array<uint32_t, kSmallFreeBins> small_free_heads_{};
  std::array<uint64_t, kSmallFreeMaskWords> small_free_mask_{};
  // >64KB 空闲块按 4KB 粗桶索引：最多浪费 <4KB 块尾，且分桶/拆块是无堆
  // 分配的 O(1) 节点池操作（此前精确 size map 在每次小块切分大空闲块时
  // emplace/erase 节点，实测 25s 55 万次 map 节点分配，scudo 碎片主因）。
  std::array<uint32_t, kLargeFreeBins> large_free_heads_{};
  std::array<uint64_t, kLargeFreeMaskWords> large_free_mask_{};
  std::vector<FreeNode> free_nodes_;
  uint32_t free_node_free_head_ = 0xFFFFFFFFu;
  void PushFreeBlockLocked(uint32_t token, size_t bytes);
  uint32_t AllocFreeNodeLocked(uint32_t token, uint32_t next, uint32_t bytes);
  void ReleaseFreeNodeLocked(uint32_t index);
  bool PopSmallFreeBlockLocked(size_t bin, uint32_t* token);
  bool PopLargeFreeBlockLocked(size_t min_bytes, size_t* block_bytes,
                               uint32_t* token);
  void ClearFreeListsLocked();
  size_t free_block_total_ = 0;
  // 已从空闲链摘出、锁外清零中的大块（未登记 starts/meta/used）。
  // GC 重建空闲链时必须跳过，避免把正在清零的块再次入链造成重复分配。
  std::vector<std::pair<void*, size_t>> deferred_blocks_;
  size_t capacity_;
  size_t used_ = 0;

  GcTriggerFn gc_trigger_ = nullptr;
  void* gc_ctx_ = nullptr;
  size_t bad_free_blocks_ = 0;   // 空闲链坏块丢弃计数（堆元数据被踩诊断）
  std::vector<void*> pinned_;    // 钉住根（Sweep 恒保留）
  size_t gc_runs_ = 0;
  size_t gc_freed_bytes_ = 0;
  uint64_t gc_time_us_ = 0;
  size_t alloc_recovered_ = 0;
  // 下一次主动 GC 的 used_ 阈值；0 = 未装 GC 触发器（不主动 GC）。调用方持锁。
  size_t gc_watermark_ = 0;
  // 越水位后待执行的主动 GC（由会话事件循环空闲窗口消费）。
  std::atomic<bool> proactive_gc_pending_{false};
  // 由当前 used_ 推出下一水位：clamp(used + used*50%, kMinProactiveGcBytes, capacity_)。
  size_t NextGcWatermarkLocked(size_t used) const;

  // GC 收尾把已空闲的堆页还给内核（madvise MADV_DONTNEED）；调用方持 mu_ 独占。
  // 按「连续空闲区间」扫描每个 region：清扫后相邻死对象连成大片空闲，逐个空闲块
  // madvise 既贵又达不到阈值（实测 76 万个空闲块、平均 200B），只有按区间扫才能
  // 真正放出内存。空闲内存不带块内元数据（尺寸由空闲链桶键/节点记录），复用路径
  // 一律 memset（>= 4KB 的大块走锁外 deferred_zero），丢弃页内容不改变语义，只在
  // 下次复用时多一次缺页清零。返回本轮归还字节数。
  size_t TrimFreeMemoryLocked();
  static constexpr size_t kTrimMinRunBytes = 4u << 10;   // 小于 4KB 的空闲区间不归还
  static constexpr size_t kTrimMaxRunsPerGc = 8192;      // 单轮 madvise 上限（限制 GC 停顿）
  size_t trimmed_bytes_ = 0;
};


inline __attribute__((always_inline)) bool Heap::IsHeapStartLockedFast(const void* p) const {
  if (p == nullptr) return false;
  const uintptr_t addr = reinterpret_cast<uintptr_t>(p);
  if ((addr & (16u - 1)) != 0) return false;
  const Region* bucketed =
      region_buckets_[(addr >> 20) & (kRegionBucketCount - 1)].load(std::memory_order_acquire);
  if (__builtin_expect(bucketed != nullptr, 1)) {
    const uintptr_t base = reinterpret_cast<uintptr_t>(bucketed->base);
    if (__builtin_expect(addr >= base && addr < base + bucketed->size, 1)) {
      const uint64_t* starts = reinterpret_cast<const uint64_t*>(bucketed->starts);
      if (starts == nullptr) return false;
      const size_t idx = (addr - base) / 16u;
      const uint64_t word =
          reinterpret_cast<const std::atomic<uint64_t>*>(starts)[idx >> 6].load(
              std::memory_order_relaxed);
      return (word & (1ull << (idx & 63))) != 0;
    }
  }
  const size_t count = published_region_count_.load(std::memory_order_acquire);
  for (size_t i = count; i > 0;) {
    const Region& r = regions_[--i];
    const uintptr_t base = reinterpret_cast<uintptr_t>(r.base);
    if (addr < base || addr >= base + r.size) continue;
    if (r.starts == nullptr) return false;
    const size_t idx = (addr - base) / 16u;
    const uint64_t word = r.starts[idx >> 6].load(std::memory_order_relaxed);
    return (word & (1ull << (idx & 63))) != 0;
  }
  return false;
}

inline __attribute__((always_inline)) bool Heap::MarkBitTestAndSetLocked(const void* p) {
  if (p == nullptr) return false;
  const uintptr_t addr = reinterpret_cast<uintptr_t>(p);
  if ((addr & (16u - 1)) != 0) return false;
  if (__builtin_expect(addr < region_span_lo_ || addr >= region_span_hi_, 0)) return false;
  const Region* r =
      region_buckets_[(addr >> 20) & (kRegionBucketCount - 1)].load(std::memory_order_relaxed);
  if (__builtin_expect(r != nullptr, 1)) {
    const uintptr_t base = reinterpret_cast<uintptr_t>(r->base);
    if (__builtin_expect(addr < base || addr - base >= r->size, 0)) r = nullptr;
  }
  if (__builtin_expect(r == nullptr, 0)) r = RegionContainingLocked(addr);
  if (__builtin_expect(r == nullptr || r->starts == nullptr || r->mark_bits == nullptr, 0)) {
    return false;
  }
  const size_t slot = (addr - reinterpret_cast<uintptr_t>(r->base)) / 16u;
  const uint64_t start_mask = 1ull << (slot & 63);
  const uint64_t start_word =
      reinterpret_cast<const std::atomic<uint64_t>*>(r->starts)[slot >> 6].load(
          std::memory_order_relaxed);
  if (__builtin_expect((start_word & start_mask) == 0, 0)) return false;
  uint64_t& word = r->mark_bits[slot >> 6];
  if (word & start_mask) return false;
  word |= start_mask;
  return true;
}

inline __attribute__((always_inline)) bool Heap::IsHeapStart(const void* p) const {
  if (p == nullptr) return false;
#if defined(NESTVM_HEAP_SELF_LOCK_CHECK)
  AssertNoGcLock("IsHeapStart");
#endif
  const uintptr_t addr = reinterpret_cast<uintptr_t>(p);
  if ((addr & (16u - 1)) != 0) return false;
  // 快路径：1MB 地址桶直指 Region（CreateRegionLocked 在发布前写入）。
  const Region* bucketed = region_buckets_[(addr >> 20) & (kRegionBucketCount - 1)].load(std::memory_order_acquire);
  if (__builtin_expect(bucketed != nullptr, 1)) {
    const uintptr_t base = reinterpret_cast<uintptr_t>(bucketed->base);
    if (__builtin_expect(addr >= base && addr < base + bucketed->size, 1)) {
      const uint64_t* starts = reinterpret_cast<const uint64_t*>(bucketed->starts);
      if (starts == nullptr) return false;
      const size_t idx = (addr - base) / 16u;
      const uint64_t word = reinterpret_cast<const std::atomic<uint64_t>*>(starts)[idx >> 6].load(std::memory_order_relaxed);
      return (word & (1ull << (idx & 63))) != 0;
    }
  }
  const size_t count = published_region_count_.load(std::memory_order_acquire);
  for (size_t i = count; i > 0;) {
    const Region& r = regions_[--i];
    const uintptr_t base = reinterpret_cast<uintptr_t>(r.base);
    if (addr < base || addr >= base + r.size) continue;
    if (r.starts == nullptr) return false;
    const size_t idx = (addr - base) / 16u;
    const uint64_t word = r.starts[idx >> 6].load(std::memory_order_relaxed);
    return (word & (1ull << (idx & 63))) != 0;
  }
  return false;
}

}  // namespace nestvm::mem
