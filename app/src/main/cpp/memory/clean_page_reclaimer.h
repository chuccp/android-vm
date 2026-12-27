#pragma once

#include <cstddef>
#include <cstdint>

namespace nestvm::memory {

// 干净文件页回收（clean file-backed page reclaim）。
//
// 映射到只读文件（dex 缓存 mmap、APK 只读视图、guest 对系统字体/jar 的
// PROT_READ 文件 mmap、guest 模块 ELF 的只读段等）的页，一旦缺页调入就计入
// 进程的 PSS/RSS，但内容与磁盘完全一致。对这类区间 madvise(MADV_DONTNEED)
// 会解除页表映射、把进程侧 PSS 直接降回 0；之后访问由内核从 page cache 重新
// 建页表（minor fault，微秒级），语义不变。
//
// 约定：只有「只读、文件后备」的区间可以登记。回收时还会与 /proc/self/maps
// 复核：条目已被 munmap 或被复用成匿名/可写映射时直接剔除、绝不下手。
void RegisterCleanFileRange(const void* base, size_t size);

// 立即回收全部已登记的干净文件页；返回本次成功 madvise 的总字节数。
size_t ReclaimCleanFilePages();

// 幂等启动后台回收线程：周期回收 + 定期 mallopt(M_PURGE) 把 scudo 空闲页
// 归还内核。interval_ms <= 0 表示不启动。
void StartCleanPageReclaimer(int interval_ms);

// 进程启动早期（JNI_OnLoad）调用：收紧 scudo secondary cache 的单块上限，
// 让 >1MB 的大块（整屏像素/Drawable 规格等 10MB 级资源缓冲）释放后直接
// 归还内核，而不是留在 secondary cache 里攒成 5~7 块常驻（实测空闲态约
// 66MB）。debug.nestvm.scache=0 关闭；debug.nestvm.scache_size=<KB>、
// debug.nestvm.scache_count=<N> 可覆盖参数做 A/B。
void ConfigureAllocatorForLowMemory();

// 空闲期调用：Scudo 的 quarantine（默认上限 256MB）会暂存最近释放的块，
// 已释放的整屏像素/规格缓冲（10MB 级）因此仍常驻 RSS（实测空闲 5×10MB +
// 2×8.7MB ≈ 66MB，且 ptrscan 证实无任何外部引用）。这里连续 malloc/free
// 一批未触碰页的大块（默认共 384MB 虚拟、几乎 0 常驻），把旧块挤出
// quarantine；被挤出的块落到 secondary cache，而 ConfigureAllocatorForLowMemory
// 已把可缓存块上限压到 1MB，于是直接 munmap 归还内核。仅应在空闲时调用。
void ReleaseQuarantinedLargeBlocksToOs(size_t churn_bytes);

// 便于诊断：当前登记的区间数量。
size_t CleanFileRangeCount();

// ---- guest 模块 ELF 镜像私有可写文件映射的空闲回收 ----
//
// 延迟文件映射（elf_image.cc）把 guest 库的 PT_LOAD 直接 MAP_PRIVATE 到宿主
// ELF 文件上（rw-p + MADV_RANDOM）：只有真正被读到/写的页常驻，但运行一段时间
// 后大库仍会整库驻留（合计 ~60MB 的 Private_Clean 文件页 + 每段 4KB COW 脏页）。
// 这些干净页与磁盘内容完全一致，可安全 MADV_DONTNEED 交还物理页（下次访问从
// page cache 缺页恢复，语义不变）；
//
// 安全前提（调用方负责）：必须在严格 stop-the-world（RunWithMaintenanceStw）
// 下调用 ReclaimColdModuleImagePages，确保没有 guest 线程正在写这些页。
// 函数内部再逐 VMA 用 /proc/self/smaps 核对：只回收「rw-p + 路径与登记一致 +
// 被登记段完整覆盖 + 脏页量不超过装载器清零过的尾页（每段至多 1 页）」的
// VMA；任何含预期外脏页（重定位/运行时写入）的 VMA 一律整段跳过，绝不清掉
// 运行时写入的数据。
void RegisterReclaimableModuleImage(const void* base, size_t size,
                                    const char* host_path,
                                    long long file_offset,
                                    bool tail_page_touched);

struct ModuleImageReclaimStats {
  size_t entries = 0;           // 已登记的懒映射段数
  size_t vmas_reclaimed = 0;    // 本次执行了干净页回收的 VMA 数
  size_t vmas_skipped_dirty = 0;  // 因含预期外脏页而跳过的 VMA 数
  size_t vmas_unmatched = 0;    // 覆盖校验不通过而跳过的 VMA 数
  size_t advised_bytes = 0;     // 已 MADV_DONTNEED 的地址范围字节数
  size_t advised_rss_kb = 0;    // 回收前这些 VMA 的 Rss 估计（扣除保留尾页）
  size_t stale_entries = 0;     // 已失效（映射消失/被复用）而剔除的登记段数
  int took_ms = 0;
};

ModuleImageReclaimStats ReclaimColdModuleImagePages();

}  // namespace nestvm::memory