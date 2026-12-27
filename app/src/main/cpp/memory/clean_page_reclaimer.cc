#include "memory/clean_page_reclaimer.h"

#include <sys/mman.h>
#include <unistd.h>

#include <malloc.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#if defined(__ANDROID__)
#include <android/log.h>
#include <sys/system_properties.h>
#endif

namespace nestvm::memory {
namespace {

struct Range {
  uintptr_t base = 0;
  size_t size = 0;
};

struct VmaInfo {
  uintptr_t begin = 0;
  uintptr_t end = 0;
  bool clean_file = false;  // 只读 + 普通文件后备（可安全 DONTNEED）
};

std::mutex& RegistryMutex() {
  static std::mutex m;
  return m;
}

std::vector<Range>& Registry() {
  static std::vector<Range> r;
  return r;
}

// 解析 /proc/self/maps：每个 VMA 一行
//   begin-end perms offset dev inode [path]
bool ReadSelfMaps(std::vector<VmaInfo>* out) {
  FILE* f = ::fopen("/proc/self/maps", "re");
  if (f == nullptr) return false;
  char line[1024];
  while (std::fgets(line, sizeof(line), f) != nullptr) {
    unsigned long long b = 0;
    unsigned long long e = 0;
    char perms[8] = {};
    if (std::sscanf(line, "%llx-%llx %7s", &b, &e, perms) < 3) continue;
    const char* p = line;
    int fields = 0;
    while (*p != '\0' && fields < 5) {
      while (*p != '\0' && *p != ' ' && *p != '\n') ++p;
      while (*p == ' ') ++p;
      ++fields;
    }
    std::string path(p);
    while (!path.empty() && (path.back() == '\n' || path.back() == ' ')) {
      path.pop_back();
    }
    VmaInfo v;
    v.begin = static_cast<uintptr_t>(b);
    v.end = static_cast<uintptr_t>(e);
    const bool writable = perms[1] == 'w';
    const bool file_backed =
        !path.empty() && path[0] == '/' &&
        path.rfind("/memfd:", 0) != 0 &&
        path.rfind("/dev/", 0) != 0 &&
        path.find("(deleted)") == std::string::npos;
    v.clean_file = file_backed && !writable;
    out->push_back(v);
  }
  ::fclose(f);
  return true;
}

}  // namespace

void RegisterCleanFileRange(const void* base, size_t size) {
  if (base == nullptr || size == 0) return;
  const uintptr_t b = reinterpret_cast<uintptr_t>(base);
  std::lock_guard<std::mutex> lk(RegistryMutex());
  auto& ranges = Registry();
  for (const auto& r : ranges) {
    if (r.base == b && r.size == size) return;
  }
  ranges.push_back(Range{b, size});
}

size_t CleanFileRangeCount() {
  std::lock_guard<std::mutex> lk(RegistryMutex());
  return Registry().size();
}

size_t ReclaimCleanFilePages() {
  std::vector<Range> snapshot;
  {
    std::lock_guard<std::mutex> lk(RegistryMutex());
    snapshot = Registry();
  }
  if (snapshot.empty()) return 0;
  std::vector<VmaInfo> vmas;
  vmas.reserve(8192);
  if (!ReadSelfMaps(&vmas)) return 0;
  std::sort(vmas.begin(), vmas.end(),
            [](const VmaInfo& x, const VmaInfo& y) { return x.begin < y.begin; });

  size_t reclaimed = 0;
  std::vector<Range> stale;
  for (const auto& cand : snapshot) {
    const uintptr_t end = cand.base + cand.size;
    if (end <= cand.base) {
      stale.push_back(cand);
      continue;
    }
    // 必须被「只读文件」VMA 完整覆盖才动手；有空洞/匿名/可写 VMA 覆盖则视为
    // 已失效条目直接剔除。
    uintptr_t cursor = cand.base;
    bool ok = true;
    for (const auto& v : vmas) {
      if (v.end <= cursor) continue;
      if (v.begin > cursor) break;  // 空洞
      if (!v.clean_file) {
        ok = false;
        break;
      }
      cursor = std::min(v.end, end);
      if (cursor >= end) break;
    }
    if (!ok || cursor < end) {
      stale.push_back(cand);
      continue;
    }
    if (::madvise(reinterpret_cast<void*>(cand.base), cand.size,
                  MADV_DONTNEED) == 0) {
      reclaimed += cand.size;
    }
  }
  if (!stale.empty()) {
    std::lock_guard<std::mutex> lk(RegistryMutex());
    auto& ranges = Registry();
    ranges.erase(std::remove_if(ranges.begin(), ranges.end(),
                                [&stale](const Range& r) {
                                  for (const auto& s : stale) {
                                    if (s.base == r.base && s.size == r.size)
                                      return true;
                                  }
                                  return false;
                                }),
                 ranges.end());
  }
  return reclaimed;
}

// ---- guest 模块 ELF 镜像私有文件映射的空闲回收 ----
namespace {

struct ModuleImageEntry {
  uintptr_t base = 0;
  size_t size = 0;
  long long file_offset = 0;
  bool tail_page = false;
  std::string path;
};

std::mutex& ModuleImageMutex() {
  static std::mutex m;
  return m;
}

std::vector<ModuleImageEntry>& ModuleImages() {
  static std::vector<ModuleImageEntry> v;
  return v;
}

struct SmapsVma {
  uintptr_t begin = 0;
  uintptr_t end = 0;
  char perms[8] = {};
  std::string path;
  long long rss_kb = 0;
  long long shared_dirty_kb = 0;
  long long private_dirty_kb = 0;
};

// 解析 /proc/self/smaps：头行起一个新 VMA，缩进字段行累加脏页/驻留统计。
bool ReadSelfSmaps(std::vector<SmapsVma>* out) {
  FILE* f = ::fopen("/proc/self/smaps", "re");
  if (f == nullptr) return false;
  char line[1024];
  bool in_vma = false;
  while (std::fgets(line, sizeof(line), f) != nullptr) {
    unsigned long long b = 0, e = 0, pgoff = 0;
    char perms[8] = {};
    if (line[0] >= '0' && line[0] <= '9' &&
        std::sscanf(line, "%llx-%llx %7s %llx", &b, &e, perms, &pgoff) == 4) {
      SmapsVma v;
      v.begin = static_cast<uintptr_t>(b);
      v.end = static_cast<uintptr_t>(e);
      std::memcpy(v.perms, perms, sizeof(v.perms));
      const char* p = line;
      int fields = 0;
      while (*p != '\0' && fields < 5) {
        while (*p != '\0' && *p != ' ' && *p != '\n') ++p;
        while (*p == ' ') ++p;
        ++fields;
      }
      v.path.assign(p);
      while (!v.path.empty() &&
             (v.path.back() == '\n' || v.path.back() == ' ')) {
        v.path.pop_back();
      }
      out->push_back(std::move(v));
      in_vma = true;
      continue;
    }
    if (!in_vma || out->empty()) continue;
    SmapsVma& cur = out->back();
    if (std::strncmp(line, "Rss:", 4) == 0) {
      cur.rss_kb = std::atoll(line + 4);
    } else if (std::strncmp(line, "Shared_Dirty:", 13) == 0) {
      cur.shared_dirty_kb = std::atoll(line + 13);
    } else if (std::strncmp(line, "Private_Dirty:", 14) == 0) {
      cur.private_dirty_kb = std::atoll(line + 14);
    }
  }
  ::fclose(f);
  return true;
}

}  // namespace

void RegisterReclaimableModuleImage(const void* base, size_t size,
                                    const char* host_path, long long file_offset,
                                    bool tail_page_touched) {
  if (base == nullptr || size == 0 || host_path == nullptr || host_path[0] == '\0')
    return;
  const long page = ::sysconf(_SC_PAGESIZE);
  if (page <= 0) return;
  const uintptr_t b = reinterpret_cast<uintptr_t>(base);
  if ((b % static_cast<uintptr_t>(page)) != 0 ||
      (size % static_cast<size_t>(page)) != 0) {
    return;
  }
  ModuleImageEntry e;
  e.base = b;
  e.size = size;
  e.file_offset = file_offset;
  e.tail_page = tail_page_touched;
  e.path = host_path;
  std::lock_guard<std::mutex> lk(ModuleImageMutex());
  auto& entries = ModuleImages();
  for (const auto& x : entries) {
    if (x.base == e.base && x.size == e.size) return;
  }
  entries.push_back(std::move(e));
}

ModuleImageReclaimStats ReclaimColdModuleImagePages() {
  using clock = std::chrono::steady_clock;
  const auto t0 = clock::now();
  ModuleImageReclaimStats stats;
  std::vector<ModuleImageEntry> entries;
  {
    std::lock_guard<std::mutex> lk(ModuleImageMutex());
    entries = ModuleImages();
  }
  stats.entries = entries.size();
  if (entries.empty()) return stats;
  const long page = ::sysconf(_SC_PAGESIZE);
  if (page <= 0) return stats;
  const size_t page_sz = static_cast<size_t>(page);
  std::vector<SmapsVma> vmas;
  vmas.reserve(4096);
  if (!ReadSelfSmaps(&vmas)) return stats;

  std::vector<bool> entry_seen(entries.size(), false);
  for (const auto& v : vmas) {
    if (v.path.empty()) continue;
    if (v.perms[0] != 'r' || v.perms[1] != 'w' || v.perms[3] != 'p') continue;
    std::vector<const ModuleImageEntry*> ov;
    std::vector<size_t> ov_idx;
    for (size_t ei = 0; ei < entries.size(); ++ei) {
      const ModuleImageEntry& e = entries[ei];
      if (e.path != v.path) continue;
      const uintptr_t eb = e.base;
      const uintptr_t ee = e.base + e.size;
      if (eb >= v.end || ee <= v.begin) continue;
      ov.push_back(&e);
      ov_idx.push_back(ei);
      entry_seen[ei] = true;
    }
    if (ov.empty()) continue;
    std::sort(ov.begin(), ov.end(),
              [](const ModuleImageEntry* a, const ModuleImageEntry* b) {
                return a->base < b->base;
              });
    // 校验 VMA 被同路径登记段完整覆盖（防止部分区域已被别的映射/复用）。
    uintptr_t cur = v.begin;
    for (const ModuleImageEntry* e : ov) {
      const uintptr_t eb = e->base;
      const uintptr_t ee = e->base + e->size;
      if (eb > cur) break;
      if (ee > cur) cur = ee;
      if (cur >= v.end) break;
    }
    if (cur < v.end) {
      stats.vmas_unmatched++;
      continue;
    }
    // 允许保留的脏页：装载器清零过的每段尾页（真实脏页，不可丢弃）。
    std::vector<uintptr_t> allowed;
    for (const ModuleImageEntry* e : ov) {
      if (!e->tail_page || e->size < page_sz) continue;
      const uintptr_t t = e->base + e->size - page_sz;
      if (t >= v.begin && t < v.end &&
          (t % static_cast<uintptr_t>(page_sz)) == 0) {
        allowed.push_back(t);
      }
    }
    std::sort(allowed.begin(), allowed.end());
    allowed.erase(std::unique(allowed.begin(), allowed.end()), allowed.end());
    const long long allowed_bytes =
        static_cast<long long>(allowed.size()) * static_cast<long long>(page_sz);
    const long long dirty_bytes = v.private_dirty_kb * 1024;
    if (v.shared_dirty_kb != 0 || dirty_bytes > allowed_bytes) {
      stats.vmas_skipped_dirty++;
      continue;
    }
    // 整段 MADV_DONTNEED，跳过登记的尾页（脏页保留其 COW 内容）。
    size_t advised = 0;
    uintptr_t rcur = v.begin;
    for (uintptr_t t : allowed) {
      if (t > rcur) {
        if (::madvise(reinterpret_cast<void*>(rcur), t - rcur,
                      MADV_DONTNEED) == 0) {
          advised += t - rcur;
        }
      }
      rcur = std::min(v.end, t + page_sz);
    }
    if (rcur < v.end) {
      if (::madvise(reinterpret_cast<void*>(rcur), v.end - rcur,
                    MADV_DONTNEED) == 0) {
        advised += v.end - rcur;
      }
    }
    stats.advised_bytes += advised;
    const long long kept_kb =
        static_cast<long long>(allowed.size()) * (page_sz / 1024);
    if (v.rss_kb > kept_kb) {
      stats.advised_rss_kb += static_cast<size_t>(v.rss_kb - kept_kb);
    }
    stats.vmas_reclaimed++;
  }
  // 剔除已失效登记段：模块被卸载/地址被复用后对应路径的 VMA 已消失。避免
  // 多会话反复拉起时登记表无界增长（每次新会话所有模块都会重新登记）。
  {
    std::vector<ModuleImageEntry> live;
    live.reserve(entries.size());
    for (size_t i = 0; i < entries.size(); ++i) {
      if (entry_seen[i]) live.push_back(entries[i]);
      else stats.stale_entries++;
    }
    if (stats.stale_entries != 0) {
      std::lock_guard<std::mutex> lk(ModuleImageMutex());
      ModuleImages() = std::move(live);
    }
  }
  stats.took_ms = static_cast<int>(
      std::chrono::duration_cast<std::chrono::milliseconds>(clock::now() - t0)
          .count());
  return stats;
}

void ConfigureAllocatorForLowMemory() {
#if defined(__ANDROID__)
#ifdef M_CACHE_SIZE_MAX
  char prop[PROP_VALUE_MAX] = {};
  if (__system_property_get("debug.nestvm.scache", prop) > 0 &&
      std::strcmp(prop, "0") == 0) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmMem",
                        "scache disabled by prop");
    return;
  }
  // 只缓存 <=1MB 的 secondary 空闲块；>1MB 的整屏像素/规格缓冲释放后
  // 直接 munmap/madvise 回内核，不再停在 secondary cache 里。
  size_t size_max = 1u << 20;
  if (__system_property_get("debug.nestvm.scache_size", prop) > 0 &&
      prop[0] != '\0') {
    const long kb = std::strtol(prop, nullptr, 10);
    if (kb >= 0) size_max = static_cast<size_t>(kb) << 10;
  }
  int count_max = 1;
  if (__system_property_get("debug.nestvm.scache_count", prop) > 0 &&
      prop[0] != '\0') {
    const long n = std::strtol(prop, nullptr, 10);
    if (n >= 1) count_max = static_cast<int>(n);
  }
  if (size_max > 0x7fffffffull) size_max = 0x7fffffffull;
  const int rc_size = ::mallopt(M_CACHE_SIZE_MAX, static_cast<int>(size_max));
#ifdef M_CACHE_COUNT_MAX
  const int rc_count = ::mallopt(M_CACHE_COUNT_MAX, count_max);
#else
  const int rc_count = -1;
#endif
  __android_log_print(ANDROID_LOG_INFO, "NestVmMem",
                      "scache rc_size=%d rc_count=%d size_max_kb=%zu "
                      "count_max=%d",
                      rc_size, rc_count, size_max >> 10, count_max);
#endif
#endif
}

void ReleaseQuarantinedLargeBlocksToOs(size_t churn_bytes) {
#if defined(__ANDROID__)
  if (churn_bytes == 0) churn_bytes = 384ull << 20;
  constexpr size_t kChunk = 32ull << 20;
  const size_t chunks = (churn_bytes + kChunk - 1) / kChunk;
  size_t ok = 0;
  for (size_t i = 0; i < chunks; ++i) {
    void* p = ::malloc(kChunk);
    if (p == nullptr) break;
    // 不触碰内容：scudo 只在 mmap 头部写块头（~1 页），其余页零常驻。
    ++ok;
    ::free(p);
  }
#ifdef M_PURGE_ALL
  const int purge_rc = ::mallopt(M_PURGE_ALL, 0);
#else
  const int purge_rc = -1;
#endif
  __android_log_print(ANDROID_LOG_INFO, "NestVmMem",
                      "qflush chunks=%zu/%zu churn_mb=%zu purge_rc=%d",
                      ok, chunks, (ok * kChunk) >> 20, purge_rc);
#endif
}

void StartCleanPageReclaimer(int interval_ms) {
  static std::once_flag once;
  std::call_once(once, [interval_ms] {
    if (interval_ms <= 0) return;
    std::thread([interval_ms] {
      uint64_t tick = 0;
      for (;;) {
        std::this_thread::sleep_for(std::chrono::milliseconds(interval_ms));
        ++tick;
        const size_t dropped = ReclaimCleanFilePages();
        // 每 2 个周期把 scudo 线程缓存与空闲 secondary/primary slab 归还内核。
        // M_PURGE 只清 TSD 缓存，真正把空闲页 unmap/madvise 回去需要
        // M_PURGE_ALL（bionic scudo，-104）；此前仅 12s 一次 M_PURGE，
        // 大量释放后 native heap RSS 长期停在 ~570MB。
        if ((tick & 1) == 1) {
          (void)::mallopt(M_PURGE, 0);
#if defined(M_PURGE_ALL)
          (void)::mallopt(M_PURGE_ALL, 0);
#endif
        }
#if defined(__ANDROID__)
        static int64_t last_log_ns = 0;
        (void)last_log_ns;
        if (dropped >= (8ull << 20)) {
          __android_log_print(ANDROID_LOG_INFO, "NestVmReclaim",
                              "clean_file_drop_mb=%.1f ranges=%zu",
                              static_cast<double>(dropped) / (1024.0 * 1024.0),
                              CleanFileRangeCount());
        }
#endif
      }
    }).detach();
  });
}

}  // namespace nestvm::memory