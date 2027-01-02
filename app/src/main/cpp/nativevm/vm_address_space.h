#pragma once

#include "nativevm/fork_mutex_reset.h"

#include <cstddef>
#include <atomic>
#include <cstdint>
#include <map>
#include <shared_mutex>
#include <string>
#include <vector>

namespace nestvm::nativevm {

enum class GuestMemoryKind {
  kGeneric,
  kStack,
  kHeap,
  kTls,
  kModuleImage,
  kIo,
  kJitMetadata,
  kGuard,
};

struct GuestRange {
  uintptr_t begin = 0;
  uintptr_t end = 0;
  int protection = 0;
  GuestMemoryKind kind = GuestMemoryKind::kGeneric;
  size_t page_size = 0;
  uint32_t generation = 0;
  uint64_t code_epoch = 0;
  std::string name;
  // 为 true 表示宿主映射本身已是可写+可执行（匿名 execmem 或宿主允许 RWX），
  // 写 RWX 页时可直接 memcpy，不需要 mprotect 临时切 RW。
  bool host_writable = false;
  // 为 true 表示该区间的权限只投影在 guest VMA 元数据里，宿主页保持可写但
  // 不要求宿主可执行（解释器/JIT-only 模块）。mprotect 只需更新元数据。
  bool visible_only = false;
  // 模块镜像在 guest /proc/self/maps 中呈现的文件页偏移（字节，页对齐）。
  uint64_t file_offset = 0;
  // 为 false 表示这是模块镜像内不属于文件映射的匿名 BSS 页（真实内核在
  // /proc/self/maps 中显示为 [anon:.bss]、偏移 0，且不随区间切分累加偏移）。
  bool file_backed = true;
  // 真实文件映射的 dev/inode（/proc/self/maps 中 07:58 24 等字段）。
  bool has_file_identity = false;
  uint32_t dev_major = 0;
  uint32_t dev_minor = 0;
  uint64_t inode = 0;
};

struct GuestMapping {
  void* base = nullptr;
  size_t size = 0;
  int protection = 0;
  GuestMemoryKind kind = GuestMemoryKind::kGeneric;
  size_t page_size = 0;
  uint32_t generation = 0;
  std::string name;
};

enum class GuestAtomicOperation {
  kAdd,
  kClear,
  kXor,
  kOr,
  kSignedMax,
  kSignedMin,
  kUnsignedMax,
  kUnsignedMin,
  kSwap,
};

class GuestAddressSpace {
 public:
  GuestAddressSpace() = default;
  GuestAddressSpace(const GuestAddressSpace&) = delete;
  GuestAddressSpace& operator=(const GuestAddressSpace&) = delete;
  ~GuestAddressSpace();

  void* Reserve(size_t size, int protection, const std::string& name,
                std::string* error,
                GuestMemoryKind kind = GuestMemoryKind::kGeneric,
                uint32_t generation = 0, size_t page_size = 0);
  bool Register(uintptr_t begin, size_t size, int protection,
                const std::string& name, std::string* error,
                GuestMemoryKind kind = GuestMemoryKind::kGeneric,
                uint32_t generation = 0, size_t page_size = 0);
  bool Adopt(void* base, size_t size, int protection, const std::string& name,
             std::string* error,
             GuestMemoryKind kind = GuestMemoryKind::kGeneric,
             uint32_t generation = 0, size_t page_size = 0,
             uint64_t file_offset = 0, bool file_backed = true,
             bool has_file_identity = false, uint32_t dev_major = 0,
             uint32_t dev_minor = 0, uint64_t inode = 0);
  bool Unmap(uintptr_t begin, size_t size, std::string* error);
  bool Protect(uintptr_t begin, size_t size, int protection,
               std::string* error);
  // 只更新 guest 可见 VMA 权限，不改宿主页保护：用于仅由解释器/JIT 读取的
  // 模块镜像（宿主无需执行页权限），/proc/self/maps 与 mprotect 语义保持
  // 与真实加载器一致，同时避免无谓的宿主 mprotect/execmod 失败。
  bool ProtectVisible(uintptr_t begin, size_t size, int protection,
                      std::string* error, uint64_t file_offset = ~uint64_t{0},
                      const char* label = nullptr, bool file_backed = true);
  // 判断整段是否都处于 visible_only 元数据投影模式。
  bool IsVisibleOnlyRange(uintptr_t begin, size_t size) const;
  // 判断整段 guest 语义可执行且宿主页真的可执行（非 visible_only 投影）。
  bool IsHostExecutableRange(uintptr_t begin, size_t size) const;
  // 把已经可读、非可写、非可执行的连续页原子快照为私有 RX 页：整个过程持有
  // 地址空间独占锁，避免其它 JIT/翻译线程在 mmap MAP_FIXED 替换页面的瞬间从
  // 旧页取指。按连续范围批量处理（单次 memfd/mmap + 单次 ranges 更新），
  // 避免大库整段代码逐页快照时 O(页数 × VMA 数) 的字符串拷贝开销。
  bool SnapshotExecutableRange(uintptr_t begin, size_t size, std::string* error,
                               bool guest_writable = false);
  bool SnapshotExecutablePage(uintptr_t begin, size_t size, std::string* error) {
    return SnapshotExecutableRange(begin, size, error);
  }
  bool InvalidateCode(uintptr_t begin, uintptr_t end, std::string* error);
  // 会话挂起时使该地址空间全部 JIT 块代次失效（不改变任何 guest 内存内容）。
  void InvalidateAllCode();
  void Clear();

  bool Contains(uintptr_t address, size_t size = 1) const;
  bool IsReadable(uintptr_t address, size_t size = 1) const;
  bool IsWritable(uintptr_t address, size_t size = 1) const;
  size_t WritableBytesFrom(uintptr_t address) const;
  bool HasExecutableRange() const;
  bool IsExecutable(uintptr_t address) const;
  bool HostWritableExecutableRange(uintptr_t address, size_t size) const;
  uint64_t CodeEpoch() const;
  uint64_t CodeEpochFor(uintptr_t address) const;
  // 地址落在可执行且非文件映射的页内（guest 运行时生成/解密出的代码）。
  bool IsRuntimeGeneratedExecutable(uintptr_t address) const;
  uint64_t CodeTouchSeq() const;
  uint64_t MemoryEpoch() const;
  void NoteMemoryWrite();
  void AcquireExclusiveMonitor();
  void ReleaseExclusiveMonitor();

  bool Read(uintptr_t address, void* out, size_t size) const;
  bool Write(uintptr_t address, const void* data, size_t size);
  bool ReadU8(uintptr_t address, uint8_t* out) const;
  bool ReadU16(uintptr_t address, uint16_t* out) const;
  bool ReadU32(uintptr_t address, uint32_t* out) const;
  bool ReadU64(uintptr_t address, uint64_t* out) const;
  enum class CStringReadResult { kOk, kNoTerminator, kFault };
  CStringReadResult ReadCString(uintptr_t address, size_t max_len,
                                std::string* out) const;
  uint64_t CStringLength(uintptr_t address, size_t max_len) const;
  size_t ReadableBytesFrom(uintptr_t address, size_t max_size) const;
  bool WriteU8(uintptr_t address, uint8_t value);
  // guest 内部 memcpy/memmove/memset 安全路径：目标落在 guest RWX 页（宿主是
  // RX 以满足 W^X）时不能直接对宿主地址 memmove/memset，必须走 Write 的临时
  // 切 RW 慢路径；普通数据页保持零拷贝快路径。
  bool MoveMemory(uintptr_t destination, uintptr_t source, size_t size);
  bool FillMemory(uintptr_t destination, uint8_t value, size_t size);
  bool WriteU16(uintptr_t address, uint16_t value);
  bool WriteU32(uintptr_t address, uint32_t value);
  bool WriteU64(uintptr_t address, uint64_t value);
  bool AtomicReadModifyWrite(uintptr_t address, size_t size, uint64_t operand,
                             GuestAtomicOperation operation,
                             uint64_t* previous);
  bool CompareExchange(uintptr_t address, size_t size, uint64_t expected,
                       uint64_t desired, uint64_t* previous);
  bool CompareExchangePair(uintptr_t address, size_t size, uint64_t expected_a,
                           uint64_t expected_b, uint64_t desired_a,
                           uint64_t desired_b, uint64_t* previous_a,
                           uint64_t* previous_b);
  // LDXP/LDAXP 的原子双字读取：与 CompareExchangePair 共用地址空间写锁，
  // 保证相对其它模拟原子操作不会读到撕裂的一半（host 16B 对齐由调用方保证）。
  bool LoadPairAtomic(uintptr_t address, size_t size, uint64_t* first,
                      uint64_t* second);

  const std::vector<GuestMapping>& mappings() const { return mappings_; }
  const std::vector<GuestRange>& ranges() const { return ranges_; }
  // 跨线程读取 /proc/self/maps 等材料化路径需要稳定快照：ranges_ 会随其他线程
  // 加载 native 库 / mmap / munmap 重建，直接持引用遍历会踩到 vector 重分配后的
  // 失效 std::string 导致长度垃圾和巨量分配崩溃。
  std::vector<GuestRange> SnapshotRanges() const {
    std::shared_lock<std::shared_mutex> lock(mutex_);
    return ranges_;
  }
  void ResetMutexesAfterForkChild() { ResetMutexAfterForkChild(mutex_); }

 private:
  bool RegisterLocked(uintptr_t begin, size_t size, int protection,
                      const std::string& name, GuestMemoryKind kind,
                      uint32_t generation, size_t page_size,
                      std::string* error);
  const GuestRange* FindRangeLocked(uintptr_t address) const;
  // 检查 [address, end) 是否被若干相邻 range 连续覆盖，返回所有覆盖 range 的权限交集。
  // 真实 Linux 上跨相邻 VMA（例如 ELF 文件映射尾页与匿名 BSS 页）的访问是合法的，
  // 尤其 16 字节 SIMD 读写可能横跨页/range 边界。
  bool SpanProtectionLocked(uintptr_t address, uintptr_t end,
                            int* protection) const;
  bool ContainsLocked(uintptr_t address, size_t size) const;
  bool IsReadableLocked(uintptr_t address, size_t size) const;
  bool IsWritableLocked(uintptr_t address, size_t size) const;
  uint64_t TouchCodeLocked(uintptr_t begin, size_t size);

  mutable std::shared_mutex mutex_;
  std::atomic<uint64_t> code_epoch_{0};
  std::atomic<uint64_t> code_touch_seq_{0};
  std::atomic<uint64_t> memory_epoch_{0};
  std::atomic<uint32_t> exclusive_monitors_{0};
  std::atomic<uint64_t> range_generation_{0};
  std::vector<GuestMapping> mappings_;
  std::vector<GuestRange> ranges_;
  // 已逻辑 munmap 的极小匿名 RWX 页短暂保留为只读宿主映射：加固壳/反调试类代码
  // 会先读 /proc/self/maps 再逐个探测其中 rwxp 地址，其它线程的瞬态映射在
  // munmap 后仍可能被旧快照解引用。保留 2 秒只读页可消除这种慢速 VM 下被放大的
  // 竞态；只对 <=64KB 的 guest-mmap 匿名 RWX 生效，总量有上限，新映射复用地址
  // 时会立即清除记录。
  struct RetiredRange {
    uintptr_t end = 0;
    uint64_t deadline_ms = 0;
  };
  mutable std::map<uintptr_t, RetiredRange> retired_ranges_;
  size_t retired_bytes_ = 0;
  void ReapRetiredLocked(bool expire_all);
  bool RetiredReadableLocked(uintptr_t address, size_t size) const;
  void EraseRetiredOverlappingLocked(uintptr_t begin, uintptr_t end);
};

}  // namespace nestvm::nativevm
