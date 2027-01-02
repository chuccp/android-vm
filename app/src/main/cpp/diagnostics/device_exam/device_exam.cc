#include "runtime_lib/diag_log.h"
#include "nativevm/fork_safe_mutex.h"
#include "core/thread_runtime.h"
#include "diagnostics/device_exam/device_exam_api.h"
#include "core/session_hooks.h"
#include "core/java_jit.h"
#include "framework/intrinsics/framework_service_resolver.h"

#include <dlfcn.h>
#include <setjmp.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/ucontext.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

#include <zlib.h>
#if defined(__ANDROID__)
#include <android/log.h>
#include <sys/system_properties.h>
#endif

#include "bridge/bridge.h"
#include "framework/input/ui_bridge_input.h"
#include "bridge/ui_bridge_protocol.h"
#include "framework/view_snapshot.h"
#include "core/boot_network.h"
#include "core/builtins.h"
#include "core/session_data.h"
#include "core/scope_state.h"
#include "core/builtins_api/activity_window.h"
#include "core/builtins_api/builtins.h"
#include "core/builtins_api/classloader.h"
#include "core/builtins_api/exceptions.h"
#include "core/builtins_api/io.h"
#include "core/builtins_api/ref.h"
#include "core/builtins_api/reflect.h"
#include "core/builtins_api/string.h"
#include "core/builtins_api/system.h"
#include "core/builtins_api/thread.h"
#include "core/builtins_api/tls_bridge.h"
#include "core/builtins_api/unsafe.h"
#include "core/class_linker.h"
#include "core/execution_context.h"
#include "framework/intrinsics/framework_builtins.h"
#include "hostbridge/ui_host_bridge.h"
#include "framework/intrinsics/framework_api/misc.h"
#include "framework/intrinsics/framework_dialog.h"
#include "core/gc.h"
#include "core/interpreter.h"
#include "core/intrinsic.h"
#include "dex/dex_file.h"
#include "diagnostics/progress_log.h"
#include "framework/lifecycle_driver.h"
#include "framework/render.h"
#include "framework/view_root_runtime.h"
#include "framework/ui_dispatcher.h"
#include "vm_jni/jni_env.h"
#include "memory/heap.h"
#include "classpath/loader_registry.h"
#include "apk_resources/session.h"
#include "native_binding/native_manager.h"
#include "nativevm/a64_cpu.h"
#include "nativevm/elf_image.h"
#include "runtime_session/presentation_state.h"
#include "runtime_session/session.h"
#include "runtime_session/app_process_manager.h"
#include "runtime_session/session_state.h"

namespace nestvm::runtime {
void DispatchViewTreeGlobalLayout(VMState& state, VObject* root);
bool DispatchViewTreePreDraw(VMState& state, VObject* root);
bool TakeGuestLayoutRequest(VMState& state);
bool GuestLayoutRequestPending(VMState& state);
bool TakeGuestDrawRequest(VMState& state);
bool GuestDrawRequestPending(VMState& state);
}  // namespace nestvm::runtime

namespace nestvm::diagnostics {
namespace {
nestvm::nativevm::ForkSafeRecursiveMutex g_device_library_load_mutex;
}  // namespace

namespace nestvm = ::nestvm;

// 诊断：每 2s 采样一次各 guest 线程当前解释执行的方法栈，输出
// NestVmGuestStack。用于定位某 guest 线程长时间 100% CPU / 界面冻结时
// 卡在哪段 guest 代码（无需停线程，读取解释器维护的无锁方法栈快照）。
namespace {
void GuestStackSampleOne(nestvm::runtime::ExecutionContext* ctx, void* arg) {
  if (ctx == nullptr) return;
  const bool blocked = ctx->blocked_at_safepoint.load(std::memory_order_relaxed);
  const int idepth = ctx->interpreter_depth.load(std::memory_order_relaxed);
  uint32_t raw_depth = ctx->sample_depth.load(std::memory_order_acquire);
  if (raw_depth < 8) return;
  int* printed = static_cast<int*>(arg);
  if (*printed >= 12) return;
  uint32_t sd = raw_depth;
  if (sd > nestvm::runtime::ExecutionContext::kSampleStackMax) {
    sd = nestvm::runtime::ExecutionContext::kSampleStackMax;
  }
  ++*printed;
  std::string line;
  const int kShow = 60;
  for (int i = 0; i < kShow && i < static_cast<int>(sd); ++i) {
    const nestvm::runtime::VMethod* m =
        ctx->sample_methods[sd - 1 - i].load(std::memory_order_relaxed);
    if (m == nullptr) continue;
    if (!line.empty()) line += "<-";
    line += m->declaring != nullptr ? m->declaring->descriptor : "?";
    line += ".";
    line += m->name;
  }
  __android_log_print(ANDROID_LOG_INFO, "NestVmGuestStack",
                      "host_tid=%d ctx=%p depth=%u idepth=%d%s %s",
                      ctx->host_tid.load(std::memory_order_relaxed),
                      static_cast<void*>(ctx), raw_depth, idepth,
                      blocked ? " BLOCKED" : "", line.c_str());
}
struct AllocProfSlot { uint64_t bytes = 0; uint64_t count = 0; };
thread_local std::unordered_map<nestvm::runtime::VMethod*, AllocProfSlot> g_alloc_prof;
thread_local size_t g_alloc_prof_bytes = 0;
void GuestAllocProfObserver(size_t size) {
  nestvm::runtime::ExecutionContext* ec = nestvm::runtime::CurrentExecutionContext();
  nestvm::runtime::VMethod* m = nullptr;
  if (ec != nullptr && !ec->frame_stack.empty() && ec->frame_stack.back() != nullptr) {
    m = ec->frame_stack.back()->method;
  }
  AllocProfSlot& slot = g_alloc_prof[m];
  slot.bytes += size;
  slot.count++;
  g_alloc_prof_bytes += size;
  if (g_alloc_prof_bytes < (16u << 20)) return;
  std::vector<std::pair<uint64_t, nestvm::runtime::VMethod*>> top;
  top.reserve(g_alloc_prof.size());
  for (auto& kv : g_alloc_prof) top.push_back({kv.second.bytes, kv.first});
  std::sort(top.begin(), top.end(), [](auto& a, auto& b) { return a.first > b.first; });
  std::string out;
  for (size_t i = 0; i < top.size() && i < 8; ++i) {
    auto* vm = top[i].second;
    const std::string cls = vm != nullptr && vm->declaring != nullptr ? vm->declaring->descriptor : "?";
    const std::string name = vm != nullptr ? vm->name : "?";
    const uint64_t cnt = vm != nullptr ? g_alloc_prof[vm].count : 0;
    char buf[256];
    std::snprintf(buf, sizeof(buf), " | %s.%s %lluKB x%llu", cls.c_str(), name.c_str(),
                  static_cast<unsigned long long>(top[i].first / 1024),
                  static_cast<unsigned long long>(cnt));
    out += buf;
  }
  __android_log_print(ANDROID_LOG_INFO, "NestVmAllocProf", "tid=%d bytes=%zu%s",
                      static_cast<int>(::gettid()), g_alloc_prof_bytes, out.c_str());
  g_alloc_prof.clear();
  g_alloc_prof_bytes = 0;
}
void GuestStackSamplerLoop() {
  int interval_ms = 600;
#if defined(__ANDROID__)
  char value[PROP_VALUE_MAX] = {};
  if (__system_property_get("debug.nestvm.stacksample_ms", value) > 0) {
    int parsed = std::atoi(value);
    if (parsed >= 5 && parsed <= 5000) interval_ms = parsed;
  }
#endif
  for (;;) {
    std::this_thread::sleep_for(std::chrono::milliseconds(interval_ms));
    int printed = 0;
    nestvm::runtime::ForEachExecutionContext(GuestStackSampleOne, &printed);
  }
}
void StartGuestStackSampler() {
  static std::once_flag once;
  std::call_once(once, [] {
#if defined(__ANDROID__)
    char allocprof[PROP_VALUE_MAX] = {};
    if (__system_property_get("debug.nestvm.allocprof", allocprof) > 0 &&
        std::strcmp(allocprof, "1") == 0) {
      nestvm::mem::Heap::SetAllocObserver(&GuestAllocProfObserver);
    }
    char value[PROP_VALUE_MAX] = {};
    if (__system_property_get("debug.nestvm.stacksample", value) <= 0 ||
        std::strcmp(value, "1") != 0) {
      return;  // 诊断采样默认关闭：采样开关关闭时解释器完全跳过栈采样原子写
    }
#endif
    nestvm::runtime::g_guest_stack_sampler_on.store(true, std::memory_order_release);
    std::thread(GuestStackSamplerLoop).detach();
  });
}
// 诊断：进程内读 /proc/self/smaps，按映射名聚合 PSS/RSS，输出最大若干项。
// adb shell 读不到别的进程 smaps（Permission denied），只有进程自己能读，
// 因此内存归因必须由宿主进程自己 dump。
struct SmapsAgg {
  uint64_t pss_kb = 0;
  uint64_t rss_kb = 0;
  uint32_t maps = 0;
};
bool SmapsHeaderLine(const char* line, std::string* name, uint64_t* map_size,
                     std::string* perms) {
  // 形如 "7f1234-7f5678 rw-p 00000000 00:00 0   [anon]"
  const char* p = line;
  const char* dash = nullptr;
  while (*p != '\0' && *p != ' ' && *p != '\t' && *p != '\n') {
    if (*p == '-') dash = p;
    ++p;
  }
  if (dash == nullptr || dash == line) return false;
  for (const char* q = line; q < p; ++q) {
    if (q == dash) continue;
    const char c = *q;
    const bool hex = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
    if (!hex) return false;
  }
  if (map_size != nullptr) {
    const uint64_t lo = std::strtoull(line, nullptr, 16);
    const uint64_t hi = std::strtoull(dash + 1, nullptr, 16);
    *map_size = hi > lo ? hi - lo : 0;
  }
  if (perms != nullptr) {
    const char* q = p;
    while (*q == ' ' || *q == '\t') ++q;
    std::string out;
    while (*q != '\0' && *q != ' ' && *q != '\t' && *q != '\n') out.push_back(*q++);
    *perms = out;
  }
  // 地址字段已消费；再跳过 权限/偏移/设备/inode 四项后取路径名。
  int fields = 0;
  while (*p != '\0' && fields < 4) {
    while (*p == ' ' || *p == '\t') ++p;
    if (*p == '\0' || *p == '\n') break;
    while (*p != '\0' && *p != ' ' && *p != '\t' && *p != '\n') ++p;
    ++fields;
  }
  while (*p == ' ' || *p == '\t') ++p;
  std::string out;
  while (*p != '\0' && *p != '\n') out.push_back(*p++);
  while (!out.empty() && out.back() == ' ') out.pop_back();
  *name = out.empty() ? "[anon]" : out;
  return true;
}
void DumpSelfSmapsTop(int top_n) {
#if defined(__ANDROID__)
  FILE* f = std::fopen("/proc/self/smaps", "r");
  if (f == nullptr) {
    __android_log_print(ANDROID_LOG_WARN, "NestVmSmaps", "open /proc/self/smaps failed");
    return;
  }
  std::unordered_map<std::string, SmapsAgg> agg;
  // 匿名映射按大小分桶：区分 guest 线程栈（1MB 预留）、大块堆区与大量小块 mmap。
  constexpr int kBucketCount = 8;
  static const char* const kBucketNames[kBucketCount] = {
      "<=4K", "<=16K", "<=64K", "<=256K", "<=1M", "<=4M", "<=16M", ">16M"};
  static const uint64_t kBucketLimit[kBucketCount] = {
      4u << 10, 16u << 10, 64u << 10, 256u << 10, 1u << 20, 4u << 20, 16u << 20, ~0ull};
  SmapsAgg anon_buckets[kBucketCount];
  // 匿名映射按权限聚合：PROT_NONE 预留（0 PSS）与实际可写区（栈/堆）分开看。
  std::unordered_map<std::string, SmapsAgg> anon_perms;
  // 匿名映射按精确尺寸聚合：识别「N 个 4MB pthread 栈」「N 个 1MB guest 栈」
  // 「N 个 64MB malloc arena」这类同尺寸族。
  std::unordered_map<uint64_t, SmapsAgg> anon_sizes;
  // 按「名字 + 精确尺寸」聚合：scudo 自带 [anon:scudo:secondary] 命名，不需要开
  // debug.nestvm.vmaname 就能看出 VM 自身 C++ 大块分配的尺寸族（470MB scudo 之前
  // 完全无法归因）。
  std::unordered_map<std::string, SmapsAgg> name_sizes;
  std::string cur_name_size;
  std::string cur = "[anon]";
  uint64_t cur_size = 0;
  int cur_bucket = -1;
  std::string cur_perms;
  char line[1024];
  while (std::fgets(line, sizeof(line), f) != nullptr) {
    std::string name;
    uint64_t size = 0;
    std::string perms;
    if (SmapsHeaderLine(line, &name, &size, &perms)) {
      cur = name;
      cur_size = size;
      cur_perms = perms;
      cur_bucket = -1;
      if (cur.rfind("[anon", 0) == 0 || cur == "[anon]") {
        for (int b = 0; b < kBucketCount; ++b) {
          if (size <= kBucketLimit[b]) {
            cur_bucket = b;
            break;
          }
        }
        if (cur_bucket >= 0) anon_buckets[cur_bucket].maps += 1;
        anon_perms[perms].maps += 1;
        anon_sizes[size].maps += 1;
      }
      agg[cur].maps += 1;
      cur_name_size.clear();
      if (cur.rfind("[anon", 0) == 0 || cur == "[anon]") {
        char key[192];
        std::snprintf(key, sizeof(key), "%s|%llu", cur.c_str(),
                      static_cast<unsigned long long>(size));
        cur_name_size = key;
        name_sizes[cur_name_size].maps += 1;
      }
      continue;
    }
    if (std::strncmp(line, "Pss:", 4) == 0) {
      const uint64_t v = std::strtoull(line + 4, nullptr, 10);
      agg[cur].pss_kb += v;
      if (cur_bucket >= 0) anon_buckets[cur_bucket].pss_kb += v;
      if (cur.rfind("[anon", 0) == 0 || cur == "[anon]") {
        anon_perms[cur_perms].pss_kb += v;
        anon_sizes[cur_size].pss_kb += v;
        if (!cur_name_size.empty()) name_sizes[cur_name_size].pss_kb += v;
      }
    } else if (std::strncmp(line, "Rss:", 4) == 0) {
      agg[cur].rss_kb += std::strtoull(line + 4, nullptr, 10);
    }
  }
  (void)cur_size;
  std::fclose(f);
  std::vector<std::pair<std::string, SmapsAgg>> rows;
  rows.reserve(agg.size());
  uint64_t total_pss = 0;
  uint64_t anon_pss = 0;
  uint64_t file_pss = 0;
  uint64_t memfd_pss = 0;
  uint64_t total_maps = 0;
  for (auto& kv : agg) {
    rows.push_back({kv.first, kv.second});
    total_pss += kv.second.pss_kb;
    total_maps += kv.second.maps;
    const std::string& n = kv.first;
    if (n.find("memfd") != std::string::npos) {
      memfd_pss += kv.second.pss_kb;
    } else if (!n.empty() && n[0] == '/') {
      file_pss += kv.second.pss_kb;
    } else {
      anon_pss += kv.second.pss_kb;
    }
  }
  std::sort(rows.begin(), rows.end(),
            [](const std::pair<std::string, SmapsAgg>& a,
               const std::pair<std::string, SmapsAgg>& b) {
              return a.second.pss_kb > b.second.pss_kb;
            });
  __android_log_print(ANDROID_LOG_INFO, "NestVmSmaps",
                      "TOTAL pss_kb=%llu anon_kb=%llu file_kb=%llu memfd_kb=%llu maps=%llu "
                      "names=%zu",
                      static_cast<unsigned long long>(total_pss),
                      static_cast<unsigned long long>(anon_pss),
                      static_cast<unsigned long long>(file_pss),
                      static_cast<unsigned long long>(memfd_pss),
                      static_cast<unsigned long long>(total_maps), rows.size());
  for (size_t i = 0; i < rows.size() && i < static_cast<size_t>(top_n); ++i) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmSmaps",
                        "[%zu] pss_kb=%llu rss_kb=%llu maps=%u %s", i,
                        static_cast<unsigned long long>(rows[i].second.pss_kb),
                        static_cast<unsigned long long>(rows[i].second.rss_kb),
                        rows[i].second.maps, rows[i].first.c_str());
  }
  for (int b = 0; b < kBucketCount; ++b) {
    if (anon_buckets[b].maps == 0) continue;
    __android_log_print(ANDROID_LOG_INFO, "NestVmSmaps",
                        "anon-bucket %s pss_kb=%llu maps=%u", kBucketNames[b],
                        static_cast<unsigned long long>(anon_buckets[b].pss_kb),
                        anon_buckets[b].maps);
  }
  for (const auto& kv : anon_perms) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmSmaps",
                        "anon-perms %s pss_kb=%llu maps=%u", kv.first.c_str(),
                        static_cast<unsigned long long>(kv.second.pss_kb), kv.second.maps);
  }
  {
    std::vector<std::pair<uint64_t, SmapsAgg>> sizes;
    sizes.reserve(anon_sizes.size());
    for (const auto& kv : anon_sizes) sizes.push_back({kv.first, kv.second});
    std::sort(sizes.begin(), sizes.end(),
              [](const std::pair<uint64_t, SmapsAgg>& a,
                 const std::pair<uint64_t, SmapsAgg>& b) {
                return a.second.pss_kb > b.second.pss_kb;
              });
    for (size_t i = 0; i < sizes.size() && i < 14; ++i) {
      __android_log_print(ANDROID_LOG_INFO, "NestVmSmaps",
                          "anon-size [%zu] bytes=%llu pss_kb=%llu maps=%u", i,
                          static_cast<unsigned long long>(sizes[i].first),
                          static_cast<unsigned long long>(sizes[i].second.pss_kb),
                          sizes[i].second.maps);
    }
  }
  {
    std::vector<std::pair<std::string, SmapsAgg>> ns;
    ns.reserve(name_sizes.size());
    for (const auto& kv : name_sizes) ns.push_back({kv.first, kv.second});
    std::sort(ns.begin(), ns.end(),
              [](const std::pair<std::string, SmapsAgg>& a,
                 const std::pair<std::string, SmapsAgg>& b) {
                return a.second.pss_kb > b.second.pss_kb;
              });
    for (size_t i = 0; i < ns.size() && i < 18; ++i) {
      __android_log_print(ANDROID_LOG_INFO, "NestVmSmaps",
                          "name-size [%zu] pss_kb=%llu maps=%u %s", i,
                          static_cast<unsigned long long>(ns[i].second.pss_kb),
                          ns[i].second.maps, ns[i].first.c_str());
    }
  }
#else
  (void)top_n;
#endif
}
void SelfSmapsLoop(int interval_ms, int top_n) {
  for (;;) {
    std::this_thread::sleep_for(std::chrono::milliseconds(interval_ms));
    DumpSelfSmapsTop(top_n);
  }
}
void StartSelfSmapsDumper() {
#if defined(__ANDROID__)
  static std::once_flag once;
  std::call_once(once, [] {
    char value[PROP_VALUE_MAX] = {};
    if (__system_property_get("debug.nestvm.smaps", value) <= 0 ||
        std::strcmp(value, "1") != 0) {
      return;  // 默认关闭：smaps 读取要过 mmap_sem，只在归因时打开
    }
    int interval_ms = 30000;
    char iv[PROP_VALUE_MAX] = {};
    if (__system_property_get("debug.nestvm.smaps_ms", iv) > 0) {
      const int parsed = std::atoi(iv);
      if (parsed >= 2000 && parsed <= 600000) interval_ms = parsed;
    }
    int top_n = 25;
    char tn[PROP_VALUE_MAX] = {};
    if (__system_property_get("debug.nestvm.smaps_top", tn) > 0) {
      const int parsed = std::atoi(tn);
      if (parsed >= 5 && parsed <= 200) top_n = parsed;
    }
    std::thread(SelfSmapsLoop, interval_ms, top_n).detach();
  });
#endif
}
}  // namespace

using LifecycleGuestRun = nestvm::session::SessionRun;
using StartingWindowInfo = nestvm::session::StartingWindowState;

auto& g_session_state = nestvm::session::CurrentSessionState();
#define g_session_state nestvm::session::CurrentSessionState()

bool DeviceLibraryLoader(const std::string& name, std::string* error);

void ProgressAppend(const std::string& line) {
  AppendProgress(line);
}

void ProgressClear() {
  ClearProgress();
}

uint32_t AllocateGuestChildPid(void*) {
  return static_cast<uint32_t>(
      nestvm::session::AppProcessManager::Instance().AllocateChildPid());
}

bool SessionWakePred(void* state) {
  return nestvm::session::SessionWakePredicate(state);
}

// =====================================================================
// M3 加固考卷设备化（nativeRunExam）：
// exam_smoke 同款引导 + LifecycleDriver 驱动 + 逐 phase/缺口诊断；
// System.loadLibrary 设备钩子接真实 loader（lib/<abi>/*.so 解压 ->
// Guest ELF loader -> Guest CPU JNI_OnLoad -> RegisterNatives 生效）。
// 报告：phase 序列、停点、缺口清单（分类+guest 栈）、native 库执行结果。
// =====================================================================

// ---- 最小 zip 索引 + 单 entry 解压（APK lib/<abi>/*.so 提取；
//      格式同 apk_resources/session.cc：EOCD -> central directory -> local entry）----
constexpr uint32_t kZipSigLocal = 0x04034b50;
constexpr uint32_t kZipSigCentral = 0x02014b50;
constexpr uint32_t kZipSigEocd = 0x06054b50;
constexpr uint16_t kMethodStored = 0;
constexpr uint16_t kMethodDeflate = 8;

// Guest ELF execution currently has one native ABI: AArch64. On x86_64
// emulator hosts this VM still executes packaged arm64-v8a libraries.
constexpr const char* kAbiDir = "lib/arm64-v8a/";

uint16_t Rd16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }
uint32_t Rd32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0] | (p[1] << 8) | (p[2] << 16) | (p[3] << 24));
}

bool InflateRaw(const uint8_t* src, size_t src_len, size_t dst_len, std::vector<uint8_t>* out) {
  out->resize(dst_len);
  z_stream zs{};
  zs.next_in = const_cast<Bytef*>(src);
  zs.avail_in = static_cast<uInt>(src_len);
  zs.next_out = out->data();
  zs.avail_out = static_cast<uInt>(dst_len);
  if (inflateInit2(&zs, -MAX_WBITS) != Z_OK) return false;  // raw deflate
  int rc = inflate(&zs, Z_FINISH);
  inflateEnd(&zs);
  return rc == Z_STREAM_END && zs.total_out == dst_len;
}

bool FileExists(const std::string& path) {
  struct stat st{};
  return ::stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}

std::string DirName(const std::string& path) {
  size_t slash = path.find_last_of('/');
  if (slash == std::string::npos) return ".";
  if (slash == 0) return "/";
  return path.substr(0, slash);
}

std::string BaseName(const std::string& path) {
  size_t slash = path.find_last_of('/');
  return slash == std::string::npos ? path : path.substr(slash + 1);
}

struct ApkSoEntry {
  std::string name;  // zip 内全名 "lib/<abi>/libX.so"
  uint16_t method = 0;
  uint32_t comp_size = 0;
  uint32_t uncomp_size = 0;
  uint32_t local_off = 0;
};

class ApkSoIndex {
 public:
  // 解析 central directory，收集 lib/<abi>/*.so（目标 ABI 与 VM 同架构）
  bool Build(const std::string& apk_path, std::string* error) {
    apk_path_ = apk_path;
    entries_.clear();
    abi_total_ = 0;
    other_abi_ = 0;
    FILE* f = std::fopen(apk_path.c_str(), "rb");
    if (f == nullptr) {
      *error = "cannot open apk: " + apk_path;
      return false;
    }
    auto fail = [&](const std::string& e) {
      std::fclose(f);
      *error = e;
      return false;
    };
    std::fseek(f, 0, SEEK_END);
    long fsize = std::ftell(f);
    if (fsize < 22) return fail("apk too small");
    size_t tail = fsize >= 65557 ? 65557 : static_cast<size_t>(fsize);
    std::fseek(f, fsize - static_cast<long>(tail), SEEK_SET);
    std::vector<uint8_t> buf(tail);
    if (std::fread(buf.data(), 1, tail, f) != tail) return fail("apk tail read failed");
    // EOCD（注释最长 64K）：自尾部向前扫描
    size_t eocd = std::string::npos;
    for (size_t i = tail - 22 + 1; i-- > 0;) {
      if (Rd32(buf.data() + i) == kZipSigEocd) {
        eocd = i;
        break;
      }
    }
    if (eocd == std::string::npos) return fail("zip EOCD not found");
    uint16_t count = Rd16(buf.data() + eocd + 10);
    uint32_t cd_size = Rd32(buf.data() + eocd + 12);
    uint32_t cd_off = Rd32(buf.data() + eocd + 16);
    if (cd_size > 256u * 1024u * 1024u || static_cast<long>(cd_off) + cd_size > fsize) {
      return fail("bad central directory bounds");
    }
    std::vector<uint8_t> cd(cd_size);
    std::fseek(f, static_cast<long>(cd_off), SEEK_SET);
    if (cd_size > 0 && std::fread(cd.data(), 1, cd_size, f) != cd_size) {
      return fail("central directory read failed");
    }
    std::fclose(f);
    size_t p = 0;
    for (uint16_t i = 0; i < count && p + 46 <= cd.size(); i++) {
      if (Rd32(cd.data() + p) != kZipSigCentral) return fail("bad central directory entry");
      uint16_t name_len = Rd16(cd.data() + p + 28);
      uint16_t extra_len = Rd16(cd.data() + p + 30);
      uint16_t comment_len = Rd16(cd.data() + p + 32);
      if (p + 46 + name_len > cd.size()) return fail("central name out of bounds");
      std::string name(reinterpret_cast<const char*>(cd.data() + p + 46), name_len);
      bool is_so = name.rfind("lib/", 0) == 0 && name.size() > 4 &&
                   name.compare(name.size() - 3, 3, ".so") == 0;
      if (is_so && name.rfind(kAbiDir, 0) == 0) {
        ApkSoEntry e;
        e.name = name;
        e.method = Rd16(cd.data() + p + 10);
        e.comp_size = Rd32(cd.data() + p + 20);
        e.uncomp_size = Rd32(cd.data() + p + 24);
        e.local_off = Rd32(cd.data() + p + 42);
        entries_.push_back(std::move(e));
        abi_total_ += entries_.back().uncomp_size;
      } else if (is_so) {
        other_abi_++;
      }
      p += 46u + name_len + extra_len + comment_len;
    }
    return true;
  }

  const ApkSoEntry* Find(const std::string& base_name) const {
    for (const auto& e : entries_) {
      if (BaseName(e.name) == base_name) return &e;
    }
    return nullptr;
  }

  // 解出单 entry 到 dest（stored 直拷 / deflate 经 zlib raw）
  bool ExtractTo(const ApkSoEntry& e, const std::string& dest, std::string* error) const {
    FILE* f = std::fopen(apk_path_.c_str(), "rb");
    if (f == nullptr) {
      *error = "cannot reopen apk";
      return false;
    }
    auto fail = [&](const std::string& msg) {
      std::fclose(f);
      *error = msg;
      return false;
    };
    uint8_t lh[30];
    std::fseek(f, static_cast<long>(e.local_off), SEEK_SET);
    if (std::fread(lh, 1, 30, f) != 30) return fail("local header read failed");
    if (Rd32(lh) != kZipSigLocal) return fail("bad local header sig");
    uint32_t data_off = e.local_off + 30u + Rd16(lh + 26) + Rd16(lh + 28);
    if (e.comp_size > 512u * 1024u * 1024u) return fail("entry too large");
    std::vector<uint8_t> comp(e.comp_size);
    std::fseek(f, static_cast<long>(data_off), SEEK_SET);
    if (e.comp_size > 0 && std::fread(comp.data(), 1, e.comp_size, f) != e.comp_size) {
      return fail("entry data read failed");
    }
    std::fclose(f);
    std::vector<uint8_t> out;
    if (e.method == kMethodStored) {
      out = std::move(comp);
    } else if (e.method == kMethodDeflate) {
      if (!InflateRaw(comp.data(), comp.size(), e.uncomp_size, &out)) return fail("inflate failed");
    } else {
      return fail("unsupported zip method " + std::to_string(e.method));
    }
    if (out.size() != e.uncomp_size) return fail("size mismatch after decompress");
    // 原子替换：已有映射（如 ELF 懒加载文件映射）可能仍指向旧 inode。
    // 绝不能原地 fopen("wb") 截断同名文件，否则旧映射访问被截断页会 SIGBUS；
    // 先写临时文件再 rename，旧 inode 保持完整。
    static std::atomic<uint64_t> tmp_seq{0};
    const std::string tmp = dest + ".tmp." + std::to_string(::getpid()) + "." +
                            std::to_string(tmp_seq.fetch_add(1));
    FILE* o = std::fopen(tmp.c_str(), "wb");
    if (o == nullptr) return fail("cannot write " + tmp);
    if (std::fwrite(out.data(), 1, out.size(), o) != out.size()) {
      std::fclose(o);
      ::unlink(tmp.c_str());
      return fail("short write " + tmp);
    }
    if (std::fclose(o) != 0) {
      ::unlink(tmp.c_str());
      return fail("close failed " + tmp);
    }
    if (::rename(tmp.c_str(), dest.c_str()) != 0) {
      ::unlink(tmp.c_str());
      return fail("rename failed " + dest);
    }
    return true;
  }

  const std::vector<ApkSoEntry>& entries() const { return entries_; }
  uint64_t abi_total_bytes() const { return abi_total_; }
  int other_abi_count() const { return other_abi_; }

 private:
  std::string apk_path_;
  std::vector<ApkSoEntry> entries_;
  uint64_t abi_total_ = 0;
  int other_abi_ = 0;
};

// 递归建目录（等价于 Android 安装/首次启动时准备 app 数据与 native 目录；
// 父目录尚未建立时单次 mkdir 会静默失败，导致首次安装 app 的 .so 解压失败）。
static void EnsureDirRecursive(const std::string& path) {
  if (path.empty()) return;
  std::string cur;
  cur.reserve(path.size());
  for (size_t i = 0; i < path.size(); ++i) {
    char c = path[i];
    cur.push_back(c);
    if (c == '/' && cur.size() > 1) {
      ::mkdir(cur.c_str(), 0755);
    }
  }
  if (cur.empty() || cur.back() != '/') ::mkdir(cur.c_str(), 0755);
}

// ---- 设备 System.loadLibrary 真 loader（builtins.h LibraryLoader 落点）----
// 名 -> nativeLibDir/<name>（缺则从 APK lib/<abi>/ 提取）-> NativeManager
// LoadGuestNativeLibrary（Guest ELF -> JNI_OnLoad -> RegisterNatives 生效）。
struct LibLoadRecord {
  std::string name;    // 请求名（libX.so 或路径）
  std::string path;    // 解析到的 .so 路径
  std::string extract; // 提取说明
  bool ok = false;
  std::string detail;  // Guest Native VM / JNI_OnLoad 结果或错误
};

struct ExamDeviceContext {
  nestvm::jni::JavaVMExt* vm = nullptr;
  nestvm::jni::JNIEnvExt* env = nullptr;
  nestvm::runtime::VMState* state = nullptr;
  nestvm::runtime::VObject* app_loader = nullptr;
  ApkSoIndex so_index;
  std::string native_lib_dir;
  // 应用运行时解包目录（如 files/solib/arm64-v8a）：System.load 解包库与
  // APK nativeLibDir 可互相作为 DT_NEEDED 依赖来源。
  std::string solib_dir;
  std::vector<LibLoadRecord> log;
  // JNI 面包屑（诊断）：FindClass/Get*ID/字段/字符串面调用轨迹（尾部 40 条入报告）
  std::vector<std::string> jni_trace;
  size_t jni_trace_calls = 0;  // 总笔数（环形队列丢尾前的全部调用计数）
  // VM 语义面补全单例（ContextImpl/PackageManager/PackageInfo/ApplicationInfo）
  nestvm::runtime::VObject* system_context = nullptr;
  nestvm::runtime::VObject* package_manager = nullptr;
  nestvm::runtime::VObject* package_info = nullptr;
  nestvm::runtime::VObject* application_info = nullptr;
  nestvm::runtime::VObject* package_name_str = nullptr;
  nestvm::runtime::VObject* external_storage = nullptr;  // java.io.File("/storage/emulated/0")
  std::string launch_activity;
  std::mutex native_deps_mutex;
  std::set<std::string> native_deps_checked;
};

// 会话上下文必须在所有 guest OS 线程可见（guest 主线程与 JNI 回调运行在
// 独立宿主线程上；thread_local 会让新线程读到 nullptr）。Active 表按
// VMState* 索引，当前线程优先取 thread_local，找不到时按当前 JNIEnv 的
// vmstate 反查，兼容一个进程内多个会话并存。
thread_local ExamDeviceContext* g_exam = nullptr;
std::mutex g_exam_context_mu;
std::unordered_map<nestvm::runtime::VMState*, ExamDeviceContext*> g_exam_by_state;

ExamDeviceContext* CurrentExam() {
  if (g_exam != nullptr) return g_exam;
  nestvm::jni::JNIEnvExt* env = nestvm::jni::CurrentThreadJNIEnv();
  if (env == nullptr || env->vmstate == nullptr) return nullptr;
  std::lock_guard<std::mutex> lock(g_exam_context_mu);
  auto it = g_exam_by_state.find(env->vmstate);
  return it == g_exam_by_state.end() ? nullptr : it->second;
}

uint64_t DeviceNamedMemoryMapper(nestvm::runtime::VMState& state,
                                 const char* name, const void* data,
                                 size_t size) {
  (void)state;
  ExamDeviceContext* ctx = CurrentExam();
  if (ctx == nullptr || ctx->env == nullptr || ctx->env->vm == nullptr ||
      name == nullptr) {
    return 0;
  }
  return ctx->env->vm->natives.MapGuestNamedMemory(name, data, size);
}

// AOSP ART 语义：APK 中的每个 classes*.dex 在 guest 地址空间以其入口名
// 建立可读映射（apk@classes.dex / apk@classes2.dex …），使进程 /proc/self/maps
// 与 ART 实际映射一致；加载器按名称/oat 定位已装载 dex 时可见。
void MapAppDexBlobs(nestvm::runtime::VMState& state,
                    const std::vector<nestvm::apk::DexBlob>& blobs) {
  if (nestvm::runtime::GetNamedMemoryMapper() == nullptr) return;
  for (const auto& blob : blobs) {
    std::string map_name = "apk@" + blob.name;
    uint64_t guest = DeviceNamedMemoryMapper(state, map_name.c_str(),
                                             blob.data(), blob.size());
    char buf[160];
    std::snprintf(buf, sizeof(buf), "dex mem map: %s size=%zu guest=0x%llx",
                  map_name.c_str(), blob.size(),
                  static_cast<unsigned long long>(guest));
    ProgressAppend(buf);
  }
}

void MapAppDexRegions(nestvm::runtime::VMState& state,
                      const std::string& apk_path) {
  if (nestvm::runtime::GetNamedMemoryMapper() == nullptr) return;
  std::string open_err;
  auto session = nestvm::apk::Session::Open(apk_path, &open_err);
  if (session == nullptr) {
    ProgressAppend("dex mem map: open fail " + open_err);
    return;
  }
  MapAppDexBlobs(state, session->dex_blobs());
}

void ActivateExamContext(ExamDeviceContext* ctx) {
  g_exam = ctx;
  if (ctx == nullptr || ctx->state == nullptr) return;
  std::lock_guard<std::mutex> lock(g_exam_context_mu);
  g_exam_by_state[ctx->state] = ctx;
}

void DeactivateExamContext(ExamDeviceContext* ctx, ExamDeviceContext* previous) {
  if (ctx != nullptr && ctx->state != nullptr) {
    std::lock_guard<std::mutex> lock(g_exam_context_mu);
    g_exam_by_state.erase(ctx->state);
    if (previous != nullptr && previous->state == ctx->state) {
      g_exam_by_state[ctx->state] = previous;
    }
  }
  g_exam = previous;
}

void TraceAdd(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void TraceAdd(const char* fmt, ...) {
  ExamDeviceContext* ctx = CurrentExam();
  if (ctx == nullptr) return;
  ctx->jni_trace_calls++;  // 总笔数（环形队列只留尾部；区分"循环仍在跑"与陈旧尾迹）
  if (ctx->jni_trace.size() >= 512) {
    ctx->jni_trace.erase(ctx->jni_trace.begin(), ctx->jni_trace.begin() + 128);
  }
  char buf[512];
  va_list ap;
  va_start(ap, fmt);
  int n = std::vsnprintf(buf, sizeof(buf), fmt, ap);
  va_end(ap);
  if (n > 0) ctx->jni_trace.push_back(std::string(buf, static_cast<size_t>(n)));
}

// ---- JNI 诊断面包屑：包装 guest JNIEnv 函数表（转发原实现 + 记录调用/结果）----
// 目的：JNI_OnLoad 真实执行的缺口归因（哪次 FindClass/GetFieldID/GetStringUTFChars
// 返回 NULL 导致 guest native 崩溃——诊断面，不改 jni_env 语义）。
const JNINativeInterface* g_orig_table = nullptr;
JNINativeInterface g_trace_table;

jclass JNICALL T_FindClass(JNIEnv* env, const char* name) {
  jclass r = g_orig_table->FindClass(env, name);
  TraceAdd("FindClass(%s) -> %p", name != nullptr ? name : "(null)", (void*)r);
  return r;
}
jmethodID JNICALL T_GetMethodID(JNIEnv* env, jclass c, const char* name, const char* sig) {
  jmethodID r = g_orig_table->GetMethodID(env, c, name, sig);
  TraceAdd("GetMethodID(%p, %s, %s) -> %p", (void*)c, name != nullptr ? name : "(null)",
           sig != nullptr ? sig : "(null)", (void*)r);
  return r;
}
jmethodID JNICALL T_GetStaticMethodID(JNIEnv* env, jclass c, const char* name, const char* sig) {
  jmethodID r = g_orig_table->GetStaticMethodID(env, c, name, sig);
  TraceAdd("GetStaticMethodID(%p, %s, %s) -> %p", (void*)c, name != nullptr ? name : "(null)",
           sig != nullptr ? sig : "(null)", (void*)r);
  return r;
}
jfieldID JNICALL T_GetFieldID(JNIEnv* env, jclass c, const char* name, const char* sig) {
  jfieldID r = g_orig_table->GetFieldID(env, c, name, sig);
  TraceAdd("GetFieldID(%p, %s, %s) -> %p", (void*)c, name != nullptr ? name : "(null)",
           sig != nullptr ? sig : "(null)", (void*)r);
  return r;
}
jfieldID JNICALL T_GetStaticFieldID(JNIEnv* env, jclass c, const char* name, const char* sig) {
  jfieldID r = g_orig_table->GetStaticFieldID(env, c, name, sig);
  TraceAdd("GetStaticFieldID(%p, %s, %s) -> %p", (void*)c, name != nullptr ? name : "(null)",
           sig != nullptr ? sig : "(null)", (void*)r);
  return r;
}
jobject JNICALL T_GetObjectField(JNIEnv* env, jobject o, jfieldID f) {
  jobject r = g_orig_table->GetObjectField(env, o, f);
  TraceAdd("GetObjectField(%p, fid=%p) -> %p", (void*)o, (void*)f, (void*)r);
  return r;
}
jobject JNICALL T_GetStaticObjectField(JNIEnv* env, jclass c, jfieldID f) {
  jobject r = g_orig_table->GetStaticObjectField(env, c, f);
  TraceAdd("GetStaticObjectField(%p, fid=%p) -> %p", (void*)c, (void*)f, (void*)r);
  return r;
}
const char* JNICALL T_GetStringUTFChars(JNIEnv* env, jstring s, jboolean* is_copy) {
  const char* r = g_orig_table->GetStringUTFChars(env, s, is_copy);
  std::string preview;
  if (r != nullptr) {
    preview = std::string(r, strnlen(r, 120));
  } else if (s != nullptr) {
    preview = static_cast<nestvm::runtime::VString*>(
                  reinterpret_cast<nestvm::runtime::ObjHeader*>(s))
                  ->ToModifiedUtf8();
    if (preview.size() > 120) preview = preview.substr(0, 120);
    preview = "\"" + preview + "\" -> NULL";
  } else {
    preview = "(str=null)";
  }
  TraceAdd("GetStringUTFChars(%p) -> %p %s", (void*)s, (void*)r,
           r != nullptr ? ("\"" + preview + "\"").c_str() : preview.c_str());
  return r;
}
jobject JNICALL T_CallObjectMethod(JNIEnv* env, jobject o, jmethodID m, ...) {
  va_list ap;
  va_start(ap, m);
  jobject r = g_orig_table->CallObjectMethodV(env, o, m, ap);
  va_end(ap);
  TraceAdd("CallObjectMethod(%p, mid=%p) -> %p", (void*)o, (void*)m, (void*)r);
  return r;
}
jobject JNICALL T_CallObjectMethodV(JNIEnv* env, jobject o, jmethodID m, va_list ap) {
  jobject r = g_orig_table->CallObjectMethodV(env, o, m, ap);
  TraceAdd("CallObjectMethodV(%p, mid=%p) -> %p", (void*)o, (void*)m, (void*)r);
  return r;
}
jobject JNICALL T_CallStaticObjectMethod(JNIEnv* env, jclass c, jmethodID m, ...) {
  va_list ap;
  va_start(ap, m);
  jobject r = g_orig_table->CallStaticObjectMethodV(env, c, m, ap);
  va_end(ap);
  TraceAdd("CallStaticObjectMethod(%p, mid=%p) -> %p", (void*)c, (void*)m, (void*)r);
  return r;
}
jobject JNICALL T_CallStaticObjectMethodV(JNIEnv* env, jclass c, jmethodID m, va_list ap) {
  jobject r = g_orig_table->CallStaticObjectMethodV(env, c, m, ap);
  TraceAdd("CallStaticObjectMethodV(%p, mid=%p) -> %p", (void*)c, (void*)m, (void*)r);
  return r;
}
void JNICALL T_CallStaticVoidMethod(JNIEnv* env, jclass c, jmethodID m, ...) {
  va_list ap;
  va_start(ap, m);
  g_orig_table->CallStaticVoidMethodV(env, c, m, ap);
  va_end(ap);
  TraceAdd("CallStaticVoidMethod(%p, mid=%p)", (void*)c, (void*)m);
}
void JNICALL T_CallStaticVoidMethodV(JNIEnv* env, jclass c, jmethodID m, va_list ap) {
  g_orig_table->CallStaticVoidMethodV(env, c, m, ap);
  TraceAdd("CallStaticVoidMethodV(%p, mid=%p)", (void*)c, (void*)m);
}
void JNICALL T_CallVoidMethod(JNIEnv* env, jobject o, jmethodID m, ...) {
  va_list ap;
  va_start(ap, m);
  g_orig_table->CallVoidMethodV(env, o, m, ap);
  va_end(ap);
  TraceAdd("CallVoidMethod(%p, mid=%p)", (void*)o, (void*)m);
}
void JNICALL T_CallVoidMethodV(JNIEnv* env, jobject o, jmethodID m, va_list ap) {
  g_orig_table->CallVoidMethodV(env, o, m, ap);
  TraceAdd("CallVoidMethodV(%p, mid=%p)", (void*)o, (void*)m);
}

// 挂接诊断面（InitJNIEnvExt 之后调用一次；拷表换槽，原表转发）
void InstallJniTrace(nestvm::jni::JNIEnvExt* env) {
  if (env == nullptr || env->functions == nullptr || g_orig_table != nullptr) return;
  g_orig_table = env->functions;
  g_trace_table = *g_orig_table;
  g_trace_table.FindClass = T_FindClass;
  g_trace_table.GetMethodID = T_GetMethodID;
  g_trace_table.GetStaticMethodID = T_GetStaticMethodID;
  g_trace_table.GetFieldID = T_GetFieldID;
  g_trace_table.GetStaticFieldID = T_GetStaticFieldID;
  g_trace_table.GetObjectField = T_GetObjectField;
  g_trace_table.GetStaticObjectField = T_GetStaticObjectField;
  g_trace_table.GetStringUTFChars = T_GetStringUTFChars;
  g_trace_table.CallObjectMethod = T_CallObjectMethod;
  g_trace_table.CallObjectMethodV = T_CallObjectMethodV;
  g_trace_table.CallStaticObjectMethod = T_CallStaticObjectMethod;
  g_trace_table.CallStaticObjectMethodV = T_CallStaticObjectMethodV;
  g_trace_table.CallStaticVoidMethod = T_CallStaticVoidMethod;
  g_trace_table.CallStaticVoidMethodV = T_CallStaticVoidMethodV;
  g_trace_table.CallVoidMethod = T_CallVoidMethod;
  g_trace_table.CallVoidMethodV = T_CallVoidMethodV;
  env->functions = &g_trace_table;
}

// ---- guest native 崩溃护栏（JNI_OnLoad 真实执行的 SIGSEGV 等记录为缺口，不丢报告）----
// 只包住 loader 调用（guest native 是真实执行、可崩的）；VM 自身崩溃不吞（诚实）。
// 诊断位型（可归因）：siginfo_t 的 si_code/si_addr + ucontext PC/SP 记入报告
// （"unknown signal" -> "SEGV_ACCERR @ 0x…" 形态）。jmp_buf 栈化：嵌套
// CrashGuard（loadLibrary 钩子在 guest 执行护栏内）不再互相覆写 jmp_buf/清 armed。
// 护栏状态按线程隔离：siglongjmp 跨线程是未定义行为，且别的 guest 线程上的原生
// 故障不能被本线程的护栏接管（否则会把故障记到不相干的 jmp_buf 上）。
thread_local sigjmp_buf g_crash_guard_stack[4];
thread_local volatile sig_atomic_t g_crash_depth = 0;  // 嵌套深度（栈顶 = depth-1）
thread_local volatile sig_atomic_t g_crash_guard_armed = 0;
// 第一个 CrashGuard 安装前的处理器（进程级）。未武装/跨线程故障必须转交它：
// 直接回 SIG_DFL 会顶掉 nativevm 的 JIT 故障处理器，把 guest 原生故障（空指针
// 调用等）升级成宿主进程崩溃。
constexpr int kCrashGuardSigs[4] = {SIGSEGV, SIGBUS, SIGILL, SIGFPE};
struct sigaction g_crash_previous[4] = {};
volatile sig_atomic_t g_crash_previous_valid = 0;
std::mutex g_crash_previous_mutex;  // 仅构造期（普通上下文）加锁，处理器内不碰
volatile sig_atomic_t g_crash_sig = 0;
volatile sig_atomic_t g_crash_si_code = 0;
volatile unsigned long long g_crash_fault_addr = 0;
volatile unsigned long long g_crash_pc = 0;
volatile unsigned long long g_crash_sp = 0;
volatile unsigned long long g_crash_fp = 0;
// 崩溃点栈顶摘要（64 字 @ SP）+ fp-0x10 两槽（ScanRangeWords 形参溢出槽 =
// 被扫区间 base/bytes——区间归因位型）。信号处理器内只做定长 memcpy 读。
volatile unsigned long long g_crash_stack[8] = {};
volatile unsigned long long g_crash_fparea[2] = {};

// nativevm 的 JIT 故障转交入口：故障落在 JIT 生成的代码里时必须先交回 nativevm，
// 它才知道怎么还原成 guest 侧 fault 并正确回滚（active_jit_meta / FPCR）。
extern "C" int NestVmTryHandleJitFault(int signal_number, siginfo_t* info,
                                      void* raw_context);
extern "C" void NestVmJitFaultTrace(const char* text);
extern "C" int NestVmOwnsSignalHandler(int signal_number);

extern "C" void ExamCrashHandler(int sig, siginfo_t* si, void* uc) {
  NestVmJitFaultTrace("ExamCrashHandler\n");
  // 护栏抢在 nativevm 之前接管会让 guest 的空指针调用升级成宿主进程崩溃。
  if (NestVmTryHandleJitFault(sig, si, uc) != 0) return;
  if (!g_crash_guard_armed || g_crash_depth <= 0) {
    // 本线程护栏未武装（含「故障来自其它 guest 线程」）：转交安装前的处理器。
    // 这里回 SIG_DFL 会永久顶掉 nativevm 的 JIT 故障处理器，宿主进程直接死。
    if (g_crash_previous_valid != 0) {
      for (int index = 0; index < 4; ++index) {
        if (kCrashGuardSigs[index] != sig) continue;
        const struct sigaction& previous = g_crash_previous[index];
        if ((previous.sa_flags & SA_SIGINFO) != 0 &&
            previous.sa_sigaction != nullptr) {
          previous.sa_sigaction(sig, si, uc);
          return;
        }
        if (previous.sa_handler == SIG_IGN) return;
        if (previous.sa_handler != SIG_DFL && previous.sa_handler != nullptr) {
          previous.sa_handler(sig);
          return;
        }
        break;
      }
    }
    ::signal(sig, SIG_DFL);
    ::raise(sig);
    return;
  }
  g_crash_guard_armed = 0;
  g_crash_sig = sig;
  g_crash_si_code = si != nullptr ? si->si_code : 0;
  g_crash_fault_addr =
      si != nullptr ? reinterpret_cast<unsigned long long>(si->si_addr) : 0ull;
  // 崩溃瞬间 PC/SP/FP（ucontext；各平台寄存器布局差异按宏分流，取不到置 0）
  unsigned long long pc = 0, sp = 0, fp = 0;
#if defined(__APPLE__) && defined(__aarch64__)
  if (uc != nullptr) {
    auto* m = static_cast<ucontext_t*>(uc)->uc_mcontext;
    pc = static_cast<unsigned long long>(m->__ss.__pc);
    sp = static_cast<unsigned long long>(m->__ss.__sp);
    fp = static_cast<unsigned long long>(m->__ss.__fp);
  }
#elif defined(__APPLE__) && defined(__x86_64__)
  if (uc != nullptr) {
    auto* m = static_cast<ucontext_t*>(uc)->uc_mcontext;
    pc = static_cast<unsigned long long>(m->__ss.__rip);
    sp = static_cast<unsigned long long>(m->__ss.__rsp);
    fp = static_cast<unsigned long long>(m->__ss.__rbp);
  }
#elif defined(__linux__) && defined(__aarch64__)
  if (uc != nullptr) {
    auto* m = &static_cast<ucontext_t*>(uc)->uc_mcontext;
    pc = static_cast<unsigned long long>(m->pc);
    sp = static_cast<unsigned long long>(m->sp);
    fp = static_cast<unsigned long long>(m->regs[29]);  // x29
  }
#elif defined(__linux__) && defined(__x86_64__)
  if (uc != nullptr) {
    auto* m = &static_cast<ucontext_t*>(uc)->uc_mcontext;
    pc = static_cast<unsigned long long>(m->gregs[REG_RIP]);
    sp = static_cast<unsigned long long>(m->gregs[REG_RSP]);
    fp = static_cast<unsigned long long>(m->gregs[REG_RBP]);
  }
#endif
  g_crash_pc = pc;
  g_crash_sp = sp;
  g_crash_fp = fp;
  // 栈顶摘要 + fp 形参溢出槽（区间归因位型）：SP 处为被中断帧的活跃栈，
  // 映射可读（fault 地址在他处）——定长 memcpy 读安全。fault 距 SP/FP 过近
  // （栈溢出类）则跳过读（防处理期内二次故障）。
  unsigned long long fa = g_crash_fault_addr;
  bool sp_safe = sp != 0 && (sp > fa ? sp - fa : fa - sp) > 0x10000ull;
  bool fp_safe = fp > 0x10000ull && (fp > fa ? fp - fa : fa - fp) > 0x10000ull;
  if (sp_safe) {
    std::memcpy(const_cast<unsigned long long*>(g_crash_stack), reinterpret_cast<const void*>(sp),
                sizeof(g_crash_stack));
  }
  if (fp_safe) {
    std::memcpy(const_cast<unsigned long long*>(g_crash_fparea),
                reinterpret_cast<const void*>(fp - 0x10), sizeof(g_crash_fparea));
  }
  siglongjmp(g_crash_guard_stack[g_crash_depth - 1], 1);
}

namespace {

// 信号/码名（可归因位型）：SEGV_ACCERR / BUS_ADRERR / ILL_ILLOPC / FPE_INTDIV ...
const char* CrashCodeName(int sig, int code) {
  if (sig == SIGSEGV) {
    switch (code) {
      case SEGV_MAPERR: return "SEGV_MAPERR";
      case SEGV_ACCERR: return "SEGV_ACCERR";
#ifdef SEGV_BNDERR
      case SEGV_BNDERR: return "SEGV_BNDERR";
#endif
#ifdef SEGV_PKUERR
      case SEGV_PKUERR: return "SEGV_PKUERR";
#endif
      default: break;
    }
  } else if (sig == SIGBUS) {
    switch (code) {
      case BUS_ADRALN: return "BUS_ADRALN";
      case BUS_ADRERR: return "BUS_ADRERR";
      case BUS_OBJERR: return "BUS_OBJERR";
      default: break;
    }
  } else if (sig == SIGILL) {
    switch (code) {
      case ILL_ILLOPC: return "ILL_ILLOPC";
      case ILL_ILLOPN: return "ILL_ILLOPN";
      case ILL_ILLADR: return "ILL_ILLADR";
      case ILL_ILLTRP: return "ILL_ILLTRP";
      default: break;
    }
  } else if (sig == SIGFPE) {
    switch (code) {
      case FPE_INTDIV: return "FPE_INTDIV";
      case FPE_INTOVF: return "FPE_INTOVF";
      default: break;
    }
  }
  return nullptr;
}

std::string HexAddr(unsigned long long v) {
  char b[24];
  std::snprintf(b, sizeof(b), "0x%llx", v);
  return b;
}

// 崩溃诊断串（siglongjmp 后调用）："SEGV_ACCERR @ 0x…（sig/si_code/pc/sp/fp 位型
// + 栈顶摘要 + fp 形参溢出槽——被扫区间 base/bytes 归因）"
extern "C" uint64_t NestVmDiagResolveJitGuestPc(uint64_t host_pc, uint32_t* out_insn);
std::string CrashDetailString() {
  int sig = g_crash_sig;
  int code = g_crash_si_code;
  const char* name = CrashCodeName(sig, code);
  std::string s = name != nullptr ? name : ("signal " + std::to_string(sig));
  s += " @ " + HexAddr(g_crash_fault_addr);
  s += " (sig=" + std::to_string(sig);
  s += " si_code=" + std::to_string(code);
  s += " pc=" + HexAddr(g_crash_pc);
  s += " sp=" + HexAddr(g_crash_sp);
  s += " fp=" + HexAddr(g_crash_fp);
  s += " fp[-2..-1]=" + HexAddr(g_crash_fparea[0]) + "," + HexAddr(g_crash_fparea[1]);
  // crash pc 所属模块（dladdr；guest .so / libnestvm.so 归因）
  Dl_info info{};
  if (::dladdr(reinterpret_cast<void*>(g_crash_pc), &info) != 0 && info.dli_fname != nullptr) {
    s += " module=" + std::string(info.dli_fname);
    unsigned long long off =
        g_crash_pc - reinterpret_cast<unsigned long long>(info.dli_fbase);
    s += "+" + HexAddr(off);
  }
  {
    uint32_t jit_insn = 0;
    uint64_t jit_pc = NestVmDiagResolveJitGuestPc(g_crash_pc, &jit_insn);
    if (jit_pc != 0) {
      s += " jit_guest_pc=" + HexAddr(jit_pc) + " jit_insn=" + HexAddr(jit_insn);
    }
  }
  s += " stack:";
  for (unsigned long long w : g_crash_stack) s += " " + HexAddr(w);
  s += ")";
  return s;
}

}  // namespace

class CrashGuard {
 public:
  CrashGuard() {
    g_crash_sig = 0;
    g_crash_si_code = 0;
    g_crash_fault_addr = 0;
    g_crash_pc = 0;
    g_crash_sp = 0;
    // 信号备用栈（SA_ONSTACK）：guest 递归栈溢出也可捕获（无备用栈时溢出
    // 信号在已溢出的栈上投递 -> 处理器二次故障 -> sigchain 回落 SIG_DFL）。
    // 必须线程私有：进程级 static 缓冲被多个线程同时登记成各自的备用栈，
    // 并发故障时两个处理器会踩同一段内存。
    static thread_local char* altstack = nullptr;
    if (altstack == nullptr) altstack = new char[64 * 1024];
    stack_t ss{};
    ss.ss_sp = altstack;
    ss.ss_size = 64 * 1024;
    ss.ss_flags = 0;
    ::sigaltstack(&ss, nullptr);
    {
      // 只捕获一次：并发构造时若各自捕获，后构造者会把「已安装的
      // ExamCrashHandler」当成 previous，转交时就自我递归。
      std::lock_guard<std::mutex> lock(g_crash_previous_mutex);
      if (g_crash_previous_valid == 0) {
        for (int index = 0; index < 4; ++index) {
          ::sigaction(kCrashGuardSigs[index], nullptr, &g_crash_previous[index]);
        }
        g_crash_previous_valid = 1;
      }
    }
    struct sigaction sa{};
    sa.sa_sigaction = ExamCrashHandler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_ONSTACK | SA_SIGINFO;
    for (int s : kCrashGuardSigs) {
      if (NestVmOwnsSignalHandler(s) != 0) {
        // nativevm 的 JIT 故障处理器在位：护栏不能覆盖它。nativevm 自己会把 JIT 故障
        // 还原成 guest fault 并给出错误，护栏「不丢报告」的目的已由它满足。
        NESTVM_VERBOSE_LOGI("NestVmSigGuard",
                            "skip install sig=%d (owned by nativevm JIT handler)",
                            s);
        continue;
      }
      ::sigaction(s, &sa, &old_[count_]);
      // 记下「装完之后实际生效的处理器」：sigchain 会把特殊信号的处理器收进自己的
      // 链并把 sigchain_handler 装在最前，回读到的通常不是本护栏的函数。
      struct sigaction current = {};
      ::sigaction(s, nullptr, &current);
      installed_[count_] = current;
      installed_signals_[count_] = s;
      NESTVM_VERBOSE_LOGI("NestVmSigGuard",
                          "install sig=%d prev=%p prev_flags=0x%x effective=%p", s,
                          reinterpret_cast<void*>(old_[count_].sa_sigaction),
                          old_[count_].sa_flags,
                          reinterpret_cast<void*>(installed_[count_].sa_sigaction));
      ++count_;
    }
  }
  ~CrashGuard() {
    // 仅最外层析构清 armed（嵌套：内层 loadLibrary 护栏析构不得缴掉外层）
    if (g_crash_depth == 0) g_crash_guard_armed = 0;
    for (int i = 0; i < count_; i++) {
      const int signal_number = installed_signals_[i];
      // 只在「当前处理器仍是我们装完时的那个」时恢复。护栏存活期间别人可能已经改过
      // 这个信号，盲目写回 old_ 会把它抹掉。
      struct sigaction current = {};
      if (::sigaction(signal_number, nullptr, &current) != 0) continue;
      if (current.sa_sigaction != installed_[i].sa_sigaction) {
        NESTVM_VERBOSE_LOGI("NestVmSigGuard",
                            "skip restore sig=%d current=%p installed=%p",
                            signal_number,
                            reinterpret_cast<void*>(current.sa_sigaction),
                            reinterpret_cast<void*>(installed_[i].sa_sigaction));
        continue;
      }
      ::sigaction(signal_number, &old_[i], nullptr);
    }
  }
  // true = 正常返回；false = 捕获崩溃（位型诊断记入 error：SEGV_ACCERR @ 0x…）
  bool Run(const std::function<bool(std::string*)>& fn, std::string* error) {
    if (g_crash_depth >= 4) {
      return fn(error);  // 嵌套超深：直通（最外层护栏兜底）
    }
    const int depth = g_crash_depth;
    g_crash_depth = depth + 1;
    if (sigsetjmp(g_crash_guard_stack[depth], 1) != 0) {
      g_crash_depth = depth;
      if (error != nullptr && error->empty()) {
        *error = "guest native crash: " + CrashDetailString();
      }
      return false;
    }
    g_crash_guard_armed = 1;
    bool ok = fn(error);
    if (depth == 0) g_crash_guard_armed = 0;
    g_crash_depth = depth;
    return ok;
  }

 private:
  static constexpr int kSigs[4] = {SIGSEGV, SIGBUS, SIGILL, SIGFPE};
  struct sigaction old_[4] = {};
  // 装完之后实际生效的处理器（sigchain 可能把真实 handler 换成了自己的）。
  struct sigaction installed_[4] = {};
  // 真正装过的信号（nativevm 已持有的会被跳过，索引不能直接用 kSigs）。
  int installed_signals_[4] = {};
  int count_ = 0;
};

// ---- APK 签名证书提取（PackageManager.getPackageInfo(GET_SIGNATURES) 语义：
//      APK Signature Scheme v2/v3 签名块 -> 首个 signer 证书 DER）----
bool ExtractApkSigningCert(const std::string& apk_path, std::vector<uint8_t>* cert,
                           std::string* error) {
  FILE* f = std::fopen(apk_path.c_str(), "rb");
  if (f == nullptr) {
    *error = "cannot open apk";
    return false;
  }
  auto fail = [&](const std::string& m) {
    std::fclose(f);
    *error = m;
    return false;
  };
  std::fseek(f, 0, SEEK_END);
  long fsize = std::ftell(f);
  if (fsize < 64) return fail("apk too small");
  size_t tail = fsize >= 65557 ? 65557 : static_cast<size_t>(fsize);
  std::fseek(f, fsize - static_cast<long>(tail), SEEK_SET);
  std::vector<uint8_t> buf(tail);
  if (std::fread(buf.data(), 1, tail, f) != tail) return fail("tail read failed");
  size_t eocd = std::string::npos;
  for (size_t i = tail - 22 + 1; i-- > 0;) {
    if (Rd32(buf.data() + i) == kZipSigEocd) {
      eocd = i;
      break;
    }
  }
  if (eocd == std::string::npos) return fail("EOCD not found");
  uint32_t cd_off = Rd32(buf.data() + eocd + 16);
  // 签名块尾部：size(8) + magic(16) 紧贴 central directory 之前
  if (cd_off < 24) return fail("no signing block");
  uint8_t trailer[24];
  std::fseek(f, static_cast<long>(cd_off) - 24, SEEK_SET);
  if (std::fread(trailer, 1, 24, f) != 24) return fail("signing trailer read failed");
  if (std::memcmp(trailer + 8, "APK Sig Block 42", 16) != 0) {
    return fail("no APK signing block (v2/v3)；v1 META-INF 证书解析后置");
  }
  uint64_t size_value = 0;
  std::memcpy(&size_value, trailer, 8);
  if (size_value < 24 || size_value > 64u * 1024u * 1024u) return fail("bad signing block size");
  uint64_t start = cd_off - (size_value + 8);
  std::vector<uint8_t> blk(static_cast<size_t>(size_value) + 8);
  std::fseek(f, static_cast<long>(start), SEEK_SET);
  if (std::fread(blk.data(), 1, blk.size(), f) != blk.size()) return fail("signing block read failed");
  std::fclose(f);
  // [size(8)][pairs][size(8)][magic(16)]：pair = len(8) id(4) value
  size_t off = 8;
  size_t end = blk.size() - 24;
  while (off + 12 <= end) {
    uint64_t pair_len = 0;
    std::memcpy(&pair_len, blk.data() + off, 8);
    if (pair_len < 4 || off + 8 + pair_len > end) break;
    uint32_t id = Rd32(blk.data() + off + 8);
    if (id == 0x7109871a || id == 0xf05368c0 || id == 0x1b93ad61) {  // v2/v3/v3.1
      const uint8_t* v = blk.data() + off + 12;
      size_t vlen = static_cast<size_t>(pair_len) - 4;
      // signers[0].signed_data.certificates[0]（全 length-prefixed）
      auto u32 = [&](size_t o) -> uint32_t {
        uint32_t x = 0;
        if (o + 4 <= vlen) std::memcpy(&x, v + o, 4);
        return x;
      };
      size_t sd_len = u32(8);
      const uint8_t* sd = v + 12;
      if (12 + sd_len > vlen) return fail("bad signer signed_data");
      uint32_t dig_len = u32(0);  // signed_data 内偏移 0
      std::memcpy(&dig_len, sd, 4);
      size_t certs_off = 4 + dig_len;
      uint32_t certs_len = 0;
      std::memcpy(&certs_len, sd + certs_off, 4);
      size_t c_off = certs_off + 4;
      size_t certs_end = c_off + certs_len;
      if (certs_end > sd_len) return fail("bad certificates region");
      if (c_off + 4 <= certs_end) {
        uint32_t clen = 0;
        std::memcpy(&clen, sd + c_off, 4);
        if (c_off + 4 + clen <= certs_end) {
          cert->assign(sd + c_off + 4, sd + c_off + 4 + clen);
          return true;
        }
      }
      return fail("no certificate in signer");
    }
    off += 8 + static_cast<size_t>(pair_len);
  }
  return fail("no v2/v3 signer found");
}

// ---- VM 语义面补全（M3 设备考卷引导面）：标准 Android framework API + 虚拟身份 ----
// 归因（jni trace）：壳链 JNI_OnLoad 语义需求为
//   ActivityThread.getSystemContext() -> ContextImpl.getPackageManager() ->
//   PackageManager.getPackageInfo(pkg, flags) -> PackageInfo.applicationInfo ->
//   ApplicationInfo.sourceDir/dataDir。
// 全部为标准 Android framework API 面（零壳特判）；身份/路径取真实布局：
// sourceDir=考卷 APK 路径、dataDir/nativeLibDir=宿主 files 布局、包名=manifest 身份
// （docs 29.2① 虚拟身份）。规范落点为 framework/intrinsics/framework_builtins（M3 文件约束下在
// 设备考卷引导面注册，报告如实记录补全项）。
// app 模式身份缓存按 VMState 隔离（多 AppProcess 常驻：每会话的 PackageInfo/
// ApplicationInfo/PackageName 单例属于各自 Heap，切换/回收互不影响）。
struct AppModeNameCache {
  std::string cached_name;
  nestvm::runtime::VObject* cached = nullptr;
};
struct AppModePackageInfoCache {
  std::string cached_name;
  nestvm::runtime::VObject* cached = nullptr;
};
struct AppModeApplicationInfoCache {
  std::string cached_name;
  nestvm::runtime::VObject* cached = nullptr;
};

void ResetAppModeDeviceContext() {
  if (nestvm::runtime::VMState* s = nestvm::runtime::scope::CurrentVMState()) {
    nestvm::runtime::SessionDataFor<AppModeNameCache>(s) = AppModeNameCache{};
    nestvm::runtime::SessionDataFor<AppModePackageInfoCache>(s) = AppModePackageInfoCache{};
    nestvm::runtime::SessionDataFor<AppModeApplicationInfoCache>(s) =
        AppModeApplicationInfoCache{};
  }
}

namespace semface {

using nestvm::runtime::ObjHeader;
using nestvm::runtime::ToIntrinsicSlot;
using nestvm::runtime::VArray;
using nestvm::runtime::Value;
using nestvm::runtime::VClass;

// ActivityInfo 注册表（类名 dot -> 实例；getActivityInfo 查询 + applicationInfo
// 装配回填——单例就绪在 Complete 后段，故表置于命名空间级）
using nestvm::runtime::VObject;
using nestvm::runtime::VMState;
using nestvm::runtime::VString;

// 每 VMState 的 manifest 组件注册表（ActivityInfo/ServiceInfo 对象属于本会话
// Heap；多 AppProcess 常驻时不能互相覆盖，否则切回旧会话拿到别会话的指针）。
struct SemfaceSessionState {
  std::map<std::string, VObject*> activity_registry;
  std::map<std::string, VObject*> service_registry;
  std::map<std::string, std::vector<nestvm::apk::IntentFilterEntry>> activity_filters;
  std::map<std::string, std::vector<nestvm::apk::IntentFilterEntry>> service_filters;
  VObject* launcher_activity = nullptr;
};
inline SemfaceSessionState& SemfaceState() {
  return nestvm::runtime::SessionData<SemfaceSessionState>();
}
inline SemfaceSessionState& SemfaceStateFor(VMState& state) {
  return nestvm::runtime::SessionDataFor<SemfaceSessionState>(&state);
}
#define s_activity_registry (SemfaceState().activity_registry)
#define s_service_registry (SemfaceState().service_registry)
#define s_launcher_activity (SemfaceState().launcher_activity)

VObject* MakeResolveInfo(VMState& state, VObject* activity, VObject* service);
VObject* AppModePackageInfo(VMState& state);
VObject* ResolveActivityInfo(VMState& state, VObject* intent, int32_t flags = 0);
VObject* ResolveServiceInfo(VMState& state, VObject* intent);
bool ResolveServiceComponentInfo(VMState& state, VObject* intent,
                                 std::string* package_name, std::string* class_name);

constexpr uint32_t kPublic = 0x1;
constexpr uint32_t kStatic = 0x8;

// 8 字节槽实例字段（builtin 布局约定，同 framework_builtins AddInstanceField）
void AddField(VClass* k, const char* name, const char* type, uint32_t byte_off) {
  nestvm::runtime::VField f;
  f.declaring = k;
  f.name = name;
  f.type_descriptor = type;
  f.access_flags = 0x2;  // private（读写经 JNI/VM 字段面）
  f.offset = byte_off;
  f.is_static = false;
  k->instance_fields.push_back(std::move(f));
}

// 方法骨架 + intrinsic 槽位（同 framework_builtins AddIntrinsicMethod 形态）
void AddIntrinsic(VClass* k, const char* name, std::vector<std::string> params,
                  const char* ret, uint32_t access, nestvm::runtime::IntrinsicFn fn) {
  // 同签名已存在（ApplyApiStubs 先登记的 ReturnNull/NoOp 补桩）时以真实实现
  // 覆盖：查找按方法表顺序命中第一条，追加会留下补桩优先的死实现
  // （PackageManager.getPackagesForUid 返回 null 的根因）。
  for (std::vector<nestvm::runtime::VMethod>* list :
       {&k->direct_methods, &k->virtual_methods}) {
    for (auto& m : *list) {
      if (m.name == name && m.param_types == params && m.return_type == ret) {
        m.declaring = k;
        m.access_flags = access;
        m.code = nullptr;
        m.SetNativeFn(ToIntrinsicSlot(fn));
        return;
      }
    }
  }
  nestvm::runtime::VMethod m;
  m.declaring = k;
  m.name = name;
  m.param_types = std::move(params);
  m.return_type = ret;
  m.access_flags = access;
  m.code = nullptr;
  m.SetNativeFn(ToIntrinsicSlot(fn));
  k->direct_methods.push_back(std::move(m));
}

static std::string MethodShortyForLog(const nestvm::runtime::VMethod& m) {
  std::string shorty;
  if (!m.return_type.empty()) {
    shorty.push_back(m.return_type[0] == 'L' || m.return_type[0] == '[' ? 'L'
                                                                    : m.return_type[0]);
  }
  for (const auto& p : m.param_types) {
    if (!p.empty()) shorty.push_back(p[0] == 'L' || p[0] == '[' ? 'L' : p[0]);
  }
  return shorty;
}

VObject* AllocStr(nestvm::runtime::ClassLinker* linker, const std::string& s) {
  std::u16string u(s.begin(), s.end());
  return reinterpret_cast<VObject*>(linker->AllocString(u));
}

// java.io.File 实例（guest runtime.dex 类）：直写 path 字段（AOSP File.path），
// 供 Environment.get{Data,DownloadCache}Directory 等路径投影面复用。
VObject* MakeGuestFile(nestvm::runtime::VMState& state, const char* path) {
  VClass* file_cls = state.linker->FindClass("Ljava/io/File;");
  if (file_cls == nullptr) return nullptr;
  VObject* file = state.linker->AllocObject(file_cls);
  if (file == nullptr) return nullptr;
  ObjHeader* path_str = reinterpret_cast<ObjHeader*>(AllocStr(state.linker, path));
  for (VClass* k = file_cls; k != nullptr; k = k->super_class) {
    for (const auto& f : k->instance_fields) {
      if (f.name == "path") {
        std::memcpy(file->field_data() + f.offset, &path_str, sizeof(path_str));
        return file;
      }
    }
  }
  return file;  // 无 path 字段：仍返回裸对象（getPath 等调用面兜底）
}

void SetRef(VObject* o, uint32_t byte_off, ObjHeader* v) {
  std::memcpy(o->field_data() + byte_off, &v, sizeof(v));
}

// ---- intrinsics（单例经 g_exam；真实身份/路径）----
Value I_GetSystemContext(VMState& state, VObject*, const Value*, size_t, bool* ok) {
  Value r{};
  r.ref = CurrentExam() != nullptr ? CurrentExam()->system_context : nullptr;
  if (r.ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "getSystemContext: no context");
    *ok = false;
  }
  return r;
}
Value I_GetPackageManager(VMState& state, VObject*, const Value*, size_t, bool* ok) {
  Value r{};
  r.ref = CurrentExam() != nullptr ? CurrentExam()->package_manager : nullptr;
  if (r.ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "getPackageManager: no pm");
    *ok = false;
  }
  return r;
}
// PackageInfo.getLongVersionCode()（API 28+；versionCode 真值投影）
Value I_GetLongVersionCode(VMState& state, VObject* self, const Value*, size_t, bool* ok) {
  (void)state;
  *ok = true;
  Value r{};
  int32_t code = 0;
  if (self != nullptr && self->klass != nullptr) {
    for (VClass* k = self->klass; k != nullptr; k = k->super_class) {
      for (auto& f : k->instance_fields) {
        if (f.name == "versionCode") {
          std::memcpy(&code, self->field_data() + f.offset, sizeof(code));
          break;
        }
      }
    }
  }
  r.l = code;
  return r;
}

// ApplicationInfo.loadLabel(PackageManager)：应用标签投影（包名；宿主 UI 显示
// 面同源）。lib 无图标解码面，loadIcon/loadLogo 返回 null（调用方走默认图标）。
Value I_LoadLabel(VMState& state, VObject* self, const Value*, size_t, bool* ok) {
  (void)state;
  *ok = true;
  Value r{};
  if (self != nullptr) {
    std::memcpy(&r.ref, self->field_data() + 0, sizeof(r.ref));  // packageName @0
  }
  return r;
}
Value I_ReturnNullRef(VMState& state, VObject*, const Value*, size_t, bool* ok) {
  (void)state;
  *ok = true;
  return Value{};
}

// PackageManager.getPackagesForUid(int)：当前安装的考卷包（单包）
Value I_GetPackagesForUid(VMState& state, VObject*, const Value*, size_t, bool* ok) {
  *ok = true;
  Value r{};
  VClass* arr_cls = state.linker->FindClass("[Ljava/lang/String;");
  VArray* arr = arr_cls != nullptr ? state.linker->AllocArray(arr_cls, 1) : nullptr;
  if (arr == nullptr) {
    ThrowOOM(state, "getPackagesForUid");
    *ok = false;
    return r;
  }
  ObjHeader* name = CurrentExam() != nullptr ? CurrentExam()->package_name_str : nullptr;
  if (name != nullptr) {
    std::memcpy(arr->data(), &name, sizeof(name));
  } else {
    ObjHeader* nullv = nullptr;
    std::memcpy(arr->data(), &nullv, sizeof(nullv));
  }
  r.ref = arr;
  return r;
}

VObject* AllocGuestList(VMState& state, bool* ok) {
  VClass* list_class = state.linker->FindClass("Ljava/util/ArrayList;");
  if (list_class == nullptr || !state.linker->InitializeClass(list_class, &state)) {
    state.ThrowNew("Ljava/lang/InternalError;", "ArrayList unavailable");
    *ok = false;
    return nullptr;
  }
  VObject* list = state.linker->AllocObject(list_class);
  if (list == nullptr) {
    ThrowOOM(state, "PackageManager result list");
    *ok = false;
    return nullptr;
  }
  Value ignored{};
  if (!nestvm::runtime::InvokeVirtualNamed(
          state, list, "<init>", {}, "V", nullptr, 0, &ignored)) {
    *ok = false;
    return nullptr;
  }
  return list;
}

namespace {
uint32_t FindFieldOffsetByShape(VClass* klass, const char* name) {
  for (VClass* k = klass; k != nullptr; k = k->super_class) {
    for (const auto& f : k->instance_fields) {
      if (f.name == name) return f.offset;
    }
  }
  return 0xffffffffu;
}

void SetStringField(VMState& state, VObject* obj, VClass* klass, const char* name,
                    const std::string& value) {
  const uint32_t off = FindFieldOffsetByShape(klass, name);
  if (off == 0xffffffffu) return;
  ObjHeader* str = reinterpret_cast<ObjHeader*>(AllocStr(state.linker, value));
  SetRef(obj, off, str);
}

// AOSP PackageManager.getPackageArchiveInfo：按给定归档路径解析其
// AndroidManifest.xml 并返回该归档自身的 PackageInfo；非 APK/无 manifest -> null。
// SecurityGuard 等动态插件框架用此接口读取插件 APK（例如 libsgmain.so 实为
// 内含 manifest+dex 的 ZIP）的 application meta-data。
VObject* BuildArchivePackageInfo(VMState& state, const std::string& guest_path) {
  if (guest_path.empty() || state.linker == nullptr) return nullptr;
  const std::string host_path = nestvm::runtime::VmPathToHost(guest_path);
  if (host_path.empty() || host_path.rfind("/.nestvm-denied-host-path", 0) == 0) {
    return nullptr;
  }
  std::string err;
  std::unique_ptr<nestvm::apk::Session> archive =
      nestvm::apk::Session::OpenArchive(host_path, &err);
  if (archive == nullptr || !archive->has_manifest()) {
#if defined(__ANDROID__)
    __android_log_print(ANDROID_LOG_INFO, "NestVmPm",
                        "getPackageArchiveInfo null path=%s host=%s err=%s",
                        guest_path.c_str(), host_path.c_str(),
                        err.empty() ? "not an APK archive" : err.c_str());
#endif
    return nullptr;
  }
  const nestvm::apk::ManifestInfo& mi = archive->manifest();
  VClass* pi_cls = state.linker->FindClass("Landroid/content/pm/PackageInfo;");
  VClass* ai_cls = state.linker->FindClass("Landroid/content/pm/ApplicationInfo;");
  if (pi_cls == nullptr || ai_cls == nullptr) return nullptr;
  VObject* pi = state.linker->AllocObject(pi_cls);
  VObject* ai = state.linker->AllocObject(ai_cls);
  if (pi == nullptr || ai == nullptr) return nullptr;
  if (pi_cls->object_size > sizeof(ObjHeader)) {
    std::memset(pi->field_data(), 0, pi_cls->object_size - sizeof(ObjHeader));
  }
  if (ai_cls->object_size > sizeof(ObjHeader)) {
    std::memset(ai->field_data(), 0, ai_cls->object_size - sizeof(ObjHeader));
  }
  SetStringField(state, pi, pi_cls, "packageName", mi.package_name);
  SetStringField(state, ai, ai_cls, "packageName", mi.package_name);
  SetStringField(state, ai, ai_cls, "sourceDir", guest_path);
  SetStringField(state, ai, ai_cls, "publicSourceDir", guest_path);
  const uint32_t ai_off = FindFieldOffsetByShape(pi_cls, "applicationInfo");
  if (ai_off != 0xffffffffu) {
    SetRef(pi, ai_off, reinterpret_cast<ObjHeader*>(ai));
  }
  nestvm::framework::ProjectPackageInfo(state, pi, mi);
  const uint32_t target_off = FindFieldOffsetByShape(ai_cls, "targetSdkVersion");
  if (target_off != 0xffffffffu) {
    const uint32_t v = static_cast<uint32_t>(mi.target_sdk);
    std::memcpy(ai->field_data() + target_off, &v, sizeof(v));
  }
  const uint32_t min_off = FindFieldOffsetByShape(ai_cls, "minSdkVersion");
  if (min_off != 0xffffffffu) {
    const uint32_t v = static_cast<uint32_t>(mi.min_sdk);
    std::memcpy(ai->field_data() + min_off, &v, sizeof(v));
  }
  // AOSP parseBaseApplication：hasCode/debuggable/largeHeap -> ApplicationInfo.flags
  const uint32_t flags_off = FindFieldOffsetByShape(ai_cls, "flags");
  if (flags_off != 0xffffffffu) {
    uint32_t flags = 0;
    if (mi.has_code) flags |= 0x4;
    if (mi.debuggable) flags |= 0x2;
    if (mi.large_heap) flags |= 0x1000000;
    std::memcpy(ai->field_data() + flags_off, &flags, sizeof(flags));
  }
  if (!mi.application_meta_data.empty()) {
    VObject* bundle = nestvm::framework::AssembleMetaBundle(state, mi.application_meta_data);
    const uint32_t meta_off = FindFieldOffsetByShape(ai_cls, "metaData");
    if (bundle != nullptr && meta_off != 0xffffffffu) {
      SetRef(ai, meta_off, reinterpret_cast<ObjHeader*>(bundle));
    }
  }
#if defined(__ANDROID__)
  __android_log_print(ANDROID_LOG_INFO, "NestVmPm",
                      "getPackageArchiveInfo pkg=%s ver=%s code=%d meta=%zu path=%s",
                      mi.package_name.c_str(), mi.version_name.c_str(), mi.version_code,
                      mi.application_meta_data.size(), guest_path.c_str());
#endif
  return pi;
}
}  // namespace

Value I_GetPackageArchiveInfo(
    VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Value r{};
  const std::string archive_path =
      (n > 0 && args[0].ref != nullptr) ? Mutf8Arg(args[0]) : "";
  __android_log_print(ANDROID_LOG_INFO, "NestVmPm", "getPackageArchiveInfo call path=%s",
                      archive_path.c_str());
  VObject* info = BuildArchivePackageInfo(state, archive_path);
  __android_log_print(ANDROID_LOG_INFO, "NestVmPm", "getPackageArchiveInfo ret=%p",
                      static_cast<void*>(info));
  r.ref = reinterpret_cast<ObjHeader*>(info);
  return r;
}

Value I_GetInstalledPackages(
    VMState& state, VObject*, const Value*, size_t, bool* ok) {
  *ok = true;
  VObject* list = AllocGuestList(state, ok);
  if (list == nullptr) return Value{};
  ExamDeviceContext* current_exam = CurrentExam();
  if (current_exam != nullptr && current_exam->package_info != nullptr) {
    Value item{};
    item.ref = current_exam->package_info;
    Value ignored{};
    if (!nestvm::runtime::InvokeVirtualNamed(
            state, list, "add", {"Ljava/lang/Object;"}, "Z",
            &item, 1, &ignored)) {
      *ok = false;
      return Value{};
    }
  }
  Value result{};
  result.ref = list;
  return result;
}

Value I_GetInstalledApplications(
    VMState& state, VObject*, const Value*, size_t, bool* ok) {
  *ok = true;
  VObject* list = AllocGuestList(state, ok);
  if (list == nullptr) return Value{};
  ExamDeviceContext* current_exam = CurrentExam();
  if (current_exam != nullptr && current_exam->application_info != nullptr) {
    Value item{};
    item.ref = current_exam->application_info;
    Value ignored{};
    if (!nestvm::runtime::InvokeVirtualNamed(
            state, list, "add", {"Ljava/lang/Object;"}, "Z",
            &item, 1, &ignored)) {
      *ok = false;
      return Value{};
    }
  }
  Value result{};
  result.ref = list;
  return result;
}

Value I_GetPackageGids(
    VMState& state, VObject*, const Value*, size_t, bool* ok) {
  *ok = true;
  Value result{};
  VClass* array_class =
      state.linker->FindArrayClass(state.linker->PrimitiveClass('I'));
  VArray* values =
      array_class != nullptr ? state.linker->AllocArray(array_class, 1) : nullptr;
  if (values == nullptr) {
    ThrowOOM(state, "getPackageGids");
    *ok = false;
    return result;
  }
  const uint64_t gid = static_cast<uint32_t>(::getgid());
  std::memcpy(values->data(), &gid, sizeof(gid));
  result.ref = values;
  return result;
}

Value I_GetNameForUid(
    VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Value result{};
  const int32_t uid =
      n == 0 ? -1 : static_cast<int32_t>(args[0].i);
  if (uid == static_cast<int32_t>(::getuid()) &&
      CurrentExam() != nullptr) {
    result.ref = CurrentExam()->package_name_str;
  }
  return result;
}

struct ResolvedActivity {
  VObject* info = nullptr;
  int32_t priority = 0;
};
int32_t ResolveFlagsArg(const Value* args, size_t n);
std::vector<ResolvedActivity> QueryActivitiesForIntent(VMState& state, VObject* intent,
                                                        int32_t flags);
std::vector<ResolvedActivity> QueryServicesForIntent(VMState& state, VObject* intent,
                                                      int32_t flags);

Value I_QueryIntentActivities(
    VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Value result{};
  VObject* list = AllocGuestList(state, ok);
  if (list == nullptr) return result;
  VObject* intent =
      n > 0 ? reinterpret_cast<VObject*>(args[0].ref) : nullptr;
  const int32_t flags = ResolveFlagsArg(args, n);
  auto matches = QueryActivitiesForIntent(state, intent, flags);
  for (const auto& m : matches) {
    VObject* resolved = MakeResolveInfo(state, m.info, nullptr);
    if (resolved == nullptr) continue;
    if (m.priority != 0) {
      const uint32_t poff = FindFieldOffsetByShape(resolved->klass, "priority");
      if (poff != 0xffffffffu) {
        uint64_t slot = static_cast<uint64_t>(static_cast<uint32_t>(m.priority));
        std::memcpy(resolved->field_data() + poff, &slot, sizeof(slot));
      }
    }
    Value item{};
    item.ref = reinterpret_cast<ObjHeader*>(resolved);
    Value ignored{};
    if (!nestvm::runtime::InvokeVirtualNamed(
            state, list, "add", {"Ljava/lang/Object;"}, "Z",
            &item, 1, &ignored)) {
      *ok = false;
      return result;
    }
  }
  result.ref = reinterpret_cast<ObjHeader*>(list);
  return result;
}

Value I_QueryIntentServices(
    VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Value result{};
  VObject* list = AllocGuestList(state, ok);
  if (list == nullptr) return result;
  VObject* intent =
      n > 0 ? reinterpret_cast<VObject*>(args[0].ref) : nullptr;
  const int32_t flags = ResolveFlagsArg(args, n);
  auto matches = QueryServicesForIntent(state, intent, flags);
  for (const auto& m : matches) {
    VObject* resolved = MakeResolveInfo(state, nullptr, m.info);
    if (resolved == nullptr) continue;
    if (m.priority != 0) {
      const uint32_t poff = FindFieldOffsetByShape(resolved->klass, "priority");
      if (poff != 0xffffffffu) {
        uint64_t slot = static_cast<uint64_t>(static_cast<uint32_t>(m.priority));
        std::memcpy(resolved->field_data() + poff, &slot, sizeof(slot));
      }
    }
    Value item{};
    item.ref = reinterpret_cast<ObjHeader*>(resolved);
    Value ignored{};
    if (!nestvm::runtime::InvokeVirtualNamed(
            state, list, "add", {"Ljava/lang/Object;"}, "Z",
            &item, 1, &ignored)) {
      *ok = false;
      return result;
    }
  }
  result.ref = reinterpret_cast<ObjHeader*>(list);
  return result;
}

Value I_QueryBroadcastReceivers(
    VMState& state, VObject*, const Value*, size_t, bool* ok) {
  *ok = true;
  Value result{};
  result.ref = AllocGuestList(state, ok);
  return result;
}

Value I_GetCallingUidOrThrow(
    VMState& state, VObject*, const Value*, size_t, bool* ok) {
  *ok = true;
  Value result{};
  if (state.guest.services.binder_calling_uid_override != 0) {
    result.i = state.guest.services.binder_calling_uid_override;
  } else if (state.guest.services.vm_uid != 0) {
    result.i = state.guest.services.vm_uid;
  } else {
    result.i = static_cast<int32_t>(::getuid());
  }
  return result;
}

VObject* MakeResolveInfo(VMState& state, VObject* activity, VObject* service) {
  VClass* klass = state.linker->FindClass("Landroid/content/pm/ResolveInfo;");
  VObject* info = klass != nullptr ? state.linker->AllocObject(klass) : nullptr;
  if (info == nullptr) return nullptr;
  if (klass->object_size > sizeof(ObjHeader)) {
    std::memset(info->field_data(), 0, klass->object_size - sizeof(ObjHeader));
  }
  const uint32_t aoff = FindFieldOffsetByShape(klass, "activityInfo");
  if (aoff != 0xffffffffu) {
    SetRef(info, aoff, reinterpret_cast<ObjHeader*>(activity));
  }
  const uint32_t soff = FindFieldOffsetByShape(klass, "serviceInfo");
  if (soff != 0xffffffffu) {
    SetRef(info, soff, reinterpret_cast<ObjHeader*>(service));
  }
  return info;
}

std::string IntentStringField(VObject* intent, const char* field_name) {
  if (intent == nullptr) return {};
  for (VClass* k = intent->klass; k != nullptr; k = k->super_class) {
    for (const nestvm::runtime::VField& field : k->instance_fields) {
      if (field.name != field_name) continue;
      ObjHeader* value = nullptr;
      std::memcpy(&value, intent->field_data() + field.offset, sizeof(value));
      return value != nullptr
                 ? static_cast<VString*>(value)->ToModifiedUtf8()
                 : std::string();
    }
  }
  return {};
}

std::string IntentComponentClass(VObject* intent) {
  return IntentStringField(intent, "mComponentClass");
}

std::string IntentDataString(VObject* intent) {
  if (intent == nullptr) return {};
  for (VClass* k = intent->klass; k != nullptr; k = k->super_class) {
    for (const nestvm::runtime::VField& field : k->instance_fields) {
      if (field.name != "mData") continue;
      ObjHeader* uri_ref = nullptr;
      std::memcpy(&uri_ref, intent->field_data() + field.offset, sizeof(uri_ref));
      if (uri_ref == nullptr) return {};
      VObject* uri = reinterpret_cast<VObject*>(uri_ref);
      for (VClass* uk = uri->klass; uk != nullptr; uk = uk->super_class) {
        for (const nestvm::runtime::VField& uf : uk->instance_fields) {
          if (uf.name != "mUriString") continue;
          ObjHeader* s = nullptr;
          std::memcpy(&s, uri->field_data() + uf.offset, sizeof(s));
          return s != nullptr ? static_cast<VString*>(s)->ToModifiedUtf8() : std::string();
        }
      }
      return {};
    }
  }
  return {};
}

std::vector<std::string> IntentCategories(VMState& state, VObject* intent) {
  std::vector<std::string> out;
  if (intent == nullptr) return out;
  Value cats{};
  Value ignored{};
  if (!nestvm::runtime::InvokeVirtualNamed(state, intent, "getCategories", {},
                                          "Ljava/util/Set;", nullptr, 0, &cats)) {
    return out;
  }
  if (cats.ref == nullptr) return out;
  Value arr_val{};
  if (!nestvm::runtime::InvokeVirtualNamed(
          state, reinterpret_cast<VObject*>(cats.ref), "toArray", {},
          "[Ljava/lang/Object;", nullptr, 0, &arr_val)) {
    return out;
  }
  if (arr_val.ref == nullptr) return out;
  const VArray* arr = reinterpret_cast<const VArray*>(arr_val.ref);
  const int32_t len = arr->length;
  for (int32_t i = 0; i < len; i++) {
    ObjHeader* item = nullptr;
    std::memcpy(&item, arr->data() + static_cast<size_t>(i) * arr->elem_size_bytes(),
                sizeof(item));
    if (item != nullptr) out.push_back(static_cast<VString*>(item)->ToModifiedUtf8());
  }
  return out;
}

int32_t ResolveFlagsArg(const Value* args, size_t n) {
  if (n < 2) return 0;
  // Value 是 i/ref 共用 union：primitive int 重载的 flags 是 0x10000 这类小整数，
  // 对象重载（ResolveInfoFlags）才是堆指针（Android 堆地址 > 4G）。
  const uint64_t raw_bits = static_cast<uint64_t>(args[1].i);
  if (raw_bits < 0x100000000ULL) return static_cast<int32_t>(raw_bits);
  if (args[1].ref == nullptr) return 0;
  VObject* obj = reinterpret_cast<VObject*>(args[1].ref);
  for (VClass* k = obj->klass; k != nullptr; k = k->super_class) {
    for (const nestvm::runtime::VField& f : k->instance_fields) {
      if (f.name == "mValue" || f.name == "value") {
        uint64_t raw = 0;
        std::memcpy(&raw, obj->field_data() + f.offset, sizeof(uint64_t));
        return static_cast<int32_t>(raw);
      }
    }
  }
  return 0;
}

struct ParsedUriParts {
  std::string scheme;
  std::string host;
  int port = -1;
  std::string path;
};

bool ParseIntStrict(const std::string& s, int* out) {
  if (s.empty()) return false;
  size_t i = 0;
  bool neg = false;
  if (s[0] == '-' || s[0] == '+') {
    neg = s[0] == '-';
    i = 1;
    if (s.size() == 1) return false;
  }
  long long v = 0;
  for (; i < s.size(); i++) {
    if (s[i] < '0' || s[i] > '9') return false;
    v = v * 10 + (s[i] - '0');
    if (v > 2147483647LL) return false;
  }
  *out = static_cast<int>(neg ? -v : v);
  return true;
}

ParsedUriParts ParseUriString(const std::string& uri) {
  ParsedUriParts p;
  size_t colon = uri.find(':');
  if (colon == std::string::npos) {
    p.path = uri;
    return p;
  }
  p.scheme = uri.substr(0, colon);
  std::string rest = uri.substr(colon + 1);
  size_t hash = rest.find('#');
  if (hash != std::string::npos) rest = rest.substr(0, hash);
  size_t q = rest.find('?');
  std::string no_query = q == std::string::npos ? rest : rest.substr(0, q);
  if (no_query.compare(0, 2, "//") == 0) {
    std::string after = no_query.substr(2);
    size_t slash = after.find('/');
    std::string auth = slash == std::string::npos ? after : after.substr(0, slash);
    p.path = slash == std::string::npos ? std::string() : after.substr(slash);
    size_t at = auth.rfind('@');
    if (at != std::string::npos) auth = auth.substr(at + 1);
    size_t pc = auth.rfind(':');
    if (pc != std::string::npos) {
      p.host = auth.substr(0, pc);
      int parsed_port = -1;
      if (ParseIntStrict(auth.substr(pc + 1), &parsed_port)) {
        p.port = parsed_port;
      }
    } else {
      p.host = auth;
    }
  } else {
    p.path = no_query;
  }
  return p;
}

bool WildcardMatch(const std::string& pattern, const std::string& value) {
  if (pattern == "*") return true;
  if (pattern.size() > 2 && pattern[0] == '*' && pattern[1] == '.') {
    const std::string suffix = pattern.substr(1);  // ".example.com"
    if (value.size() >= suffix.size() &&
        value.compare(value.size() - suffix.size(), suffix.size(), suffix) == 0) {
      return true;
    }
    return false;
  }
  return pattern == value;
}

// AOSP IntentFilter 的 pathPattern 匹配：把正则元字符中的 ".*" 当任意序列，
// "\\." 等转义按字面字符，其余按字面前缀/后缀约束。
bool PathPatternMatch(const std::string& pattern, const std::string& path) {
  std::string glob;
  for (size_t i = 0; i < pattern.size(); i++) {
    char c = pattern[i];
    if (c == '\\' && i + 1 < pattern.size()) {
      glob.push_back(pattern[++i]);
    } else if (c == '.' && i + 1 < pattern.size() && pattern[i + 1] == '*') {
      glob.push_back('\x01');
      i++;
    } else if (c == '(' || c == ')' || c == '^' || c == '$') {
      // ignored grouping/anchors
    } else {
      glob.push_back(c);
    }
  }
  // 简单通配匹配（\x01 = 任意序列）
  std::vector<bool> prev(path.size() + 1, false), cur(path.size() + 1, false);
  prev[0] = true;
  for (char gc : glob) {
    std::fill(cur.begin(), cur.end(), false);
    if (gc == '\x01') {
      cur[0] = prev[0];
      for (size_t j = 1; j <= path.size(); j++) cur[j] = prev[j] || cur[j - 1];
    } else {
      for (size_t j = 1; j <= path.size(); j++) cur[j] = prev[j - 1] && path[j - 1] == gc;
    }
    prev.swap(cur);
  }
  return prev[path.size()];
}

bool MimeMatches(const std::string& filter_type, const std::string& intent_type) {
  if (filter_type.empty()) return true;
  if (intent_type.empty()) return false;
  if (filter_type == intent_type) return true;
  if (filter_type == "*/*") return true;
  size_t fs = filter_type.find('/');
  size_t is = intent_type.find('/');
  if (fs == std::string::npos || is == std::string::npos) return false;
  std::string ftype = filter_type.substr(0, fs);
  std::string itype = intent_type.substr(0, is);
  if (ftype == "*" || ftype == itype) {
    std::string fsub = filter_type.substr(fs + 1);
    return fsub == "*" || fsub == intent_type.substr(is + 1);
  }
  return false;
}

bool IntentFilterMatches(const nestvm::apk::IntentFilterEntry& flt,
                         const std::string& action,
                         const std::vector<std::string>& categories,
                         const std::string& data_str,
                         const std::string& mime_type,
                         int32_t flags) {
  // action
  if (!action.empty()) {
    bool found = false;
    for (const auto& a : flt.actions) {
      if (a == action) { found = true; break; }
    }
    if (!found) return false;
  } else if (!flt.actions.empty()) {
    return false;
  }
  // category（MATCH_DEFAULT_ONLY 要求 filter 声明 DEFAULT；intent 每个 category 都必须命中）
  if ((flags & 0x00010000) != 0) {
    bool has_default = false;
    for (const auto& c : flt.categories) {
      if (c == "android.intent.category.DEFAULT") { has_default = true; break; }
    }
    if (!has_default) return false;
  }
  for (const auto& ic : categories) {
    bool found = false;
    for (const auto& fc : flt.categories) {
      if (fc == ic) { found = true; break; }
    }
    if (!found) return false;
  }
  // data：按 AOSP IntentFilter.addData* 语义合并同一 <intent-filter> 内全部
  // <data> 元素——scheme/mime 是集合，authority 是 (host,port) 列表，path 按
  // scheme 归组（不按单个 <data> 元素做 pair 组合）。
  std::vector<std::string> schemes;
  std::vector<std::string> mimes;
  struct AuthEntry { std::string host; std::string port; };
  std::vector<AuthEntry> auths;
  std::vector<const nestvm::apk::IntentFilterData*> path_entries;
  for (const auto& d : flt.data) {
    if (!d.scheme.empty()) schemes.push_back(d.scheme);
    if (!d.host.empty() || !d.port.empty()) auths.push_back({d.host, d.port});
    if (!d.mime_type.empty()) mimes.push_back(d.mime_type);
    if (!d.path.empty() || !d.path_prefix.empty() || !d.path_pattern.empty()) {
      path_entries.push_back(&d);
    }
  }
  const bool has_data = !data_str.empty();
  const bool has_type = !mime_type.empty();
  if (schemes.empty() && mimes.empty()) {
    return !has_data && !has_type;
  }
  ParsedUriParts uri = ParseUriString(data_str);
  if (!schemes.empty()) {
    if (!has_data) return false;
    bool scheme_ok = false;
    for (const auto& s : schemes) {
      if (s == uri.scheme) { scheme_ok = true; break; }
    }
    if (!scheme_ok) return false;
    if (!auths.empty()) {
      if (uri.host.empty()) return false;
      bool host_ok = false;
      for (const auto& a : auths) {
        if (a.host.empty() || !WildcardMatch(a.host, uri.host)) continue;
        if (!a.port.empty()) {
          int fport = -1;
          if (!ParseIntStrict(a.port, &fport) || uri.port != fport) continue;
        }
        host_ok = true;
        break;
      }
      if (!host_ok) return false;
    }
    if (!path_entries.empty()) {
      bool any_for_scheme = false;
      bool path_ok = false;
      for (const auto* p : path_entries) {
        if (!p->scheme.empty() && p->scheme != uri.scheme) continue;
        any_for_scheme = true;
        bool ok = true;
        if (!p->path.empty() && uri.path != p->path) ok = false;
        if (ok && !p->path_prefix.empty() &&
            uri.path.compare(0, p->path_prefix.size(), p->path_prefix) != 0) {
          ok = false;
        }
        if (ok && !p->path_pattern.empty() &&
            !PathPatternMatch(p->path_pattern, uri.path)) {
          ok = false;
        }
        if (ok) { path_ok = true; break; }
      }
      // AOSP：filter 声明了 path 时，若该 scheme 下无 path 约束才放行；
      // 有约束则必须命中一条。
      if (any_for_scheme && !path_ok) return false;
      if (!any_for_scheme) {
        // path 条目全部绑定到其他 scheme：该 filter 对此 scheme 无 path 约束
      }
    }
  } else if (has_data) {
    return false;
  }
  if (!mimes.empty()) {
    if (!has_type) return false;
    bool type_ok = false;
    for (const auto& m : mimes) {
      if (MimeMatches(m, mime_type)) { type_ok = true; break; }
    }
    if (!type_ok) return false;
  } else if (has_type) {
    return false;
  }
  return true;
}

std::vector<ResolvedActivity> QueryActivitiesForIntent(VMState& state, VObject* intent,
                                                        int32_t flags) {
  SemfaceSessionState& sf = SemfaceStateFor(state);
  std::vector<ResolvedActivity> out;
  if (intent == nullptr) return out;
  const std::string component = IntentComponentClass(intent);
  if (!component.empty()) {
    auto found = sf.activity_registry.find(component);
    if (found != sf.activity_registry.end()) out.push_back({found->second, 0});
    return out;
  }
  const std::string action = IntentStringField(intent, "mAction");
  const std::string data_str = IntentDataString(intent);
  const std::string mime_type = IntentStringField(intent, "mType");
  const std::string pkg = IntentStringField(intent, "mPackage");
  const std::vector<std::string> categories = IntentCategories(state, intent);
  for (const auto& kv : sf.activity_filters) {
    auto reg = sf.activity_registry.find(kv.first);
    if (reg == sf.activity_registry.end()) continue;
    if (!pkg.empty()) {
      // 单 app VM：仅当前包满足；其他包无匹配
      // 通过 ActivityInfo.packageName 校验
      bool pkg_ok = true;
      for (VClass* ak = reg->second->klass; ak != nullptr && pkg_ok; ak = ak->super_class) {
        for (const nestvm::runtime::VField& f : ak->instance_fields) {
          if (f.name != "packageName") continue;
          ObjHeader* ps = nullptr;
          std::memcpy(&ps, reg->second->field_data() + f.offset, sizeof(ps));
          if (ps != nullptr) {
            std::string apkg = static_cast<VString*>(ps)->ToModifiedUtf8();
            if (apkg != pkg) pkg_ok = false;
          }
          break;
        }
      }
      if (!pkg_ok) continue;
    }
    for (const auto& flt : kv.second) {
      if (IntentFilterMatches(flt, action, categories, data_str, mime_type, flags)) {
        out.push_back({reg->second, flt.priority});
        break;
      }
    }
  }
  std::stable_sort(out.begin(), out.end(),
                   [](const ResolvedActivity& a, const ResolvedActivity& b) {
                     return a.priority > b.priority;
                   });
#if defined(__ANDROID__)
  if (!action.empty() || !data_str.empty()) {
    std::string names;
    for (const auto& r : out) {
      for (VClass* ak = r.info->klass; ak != nullptr; ak = ak->super_class) {
        bool got = false;
        for (const nestvm::runtime::VField& f : ak->instance_fields) {
          if (f.name != "name") continue;
          ObjHeader* ps = nullptr;
          std::memcpy(&ps, r.info->field_data() + f.offset, sizeof(ps));
          if (ps != nullptr) names += static_cast<VString*>(ps)->ToModifiedUtf8() + ",";
          got = true;
          break;
        }
        if (got) break;
      }
    }
    std::string cats;
    for (const auto& c : categories) cats += c + ",";
    __android_log_print(ANDROID_LOG_INFO, "NestVmPm",
                        "queryIntent act=%s data=%s type=%s flags=0x%x cats=[%s] filters=%zu matches=%zu [%s]",
                        action.c_str(), data_str.c_str(), mime_type.c_str(), flags,
                        cats.c_str(), sf.activity_filters.size(), out.size(), names.c_str());
  }
#endif
  return out;
}

VObject* ResolveActivityInfo(VMState& state, VObject* intent, int32_t flags) {
  auto matches = QueryActivitiesForIntent(state, intent, flags);
  VObject* resolved = matches.empty() ? nullptr : matches.front().info;
  if (resolved == nullptr && (flags & 0x00010000) == 0) {
    // 无匹配时不做 launcher 兜底（AOSP：查无即 null）；保留空结果。
  }
#if defined(__ANDROID__)
  const std::string component = IntentComponentClass(intent);
  const std::string action = IntentStringField(intent, "mAction");
  const std::string pkg = IntentStringField(intent, "mPackage");
  const std::string data = IntentDataString(intent);
  const std::string type = IntentStringField(intent, "mType");
  SemfaceSessionState& sf = SemfaceStateFor(state);
  __android_log_print(ANDROID_LOG_INFO, "NestVmPm",
                      "resolveActivity comp=%s pkg=%s act=%s type=%s data=%s reg=%zu filters=%zu matches=%zu -> %s",
                      component.c_str(), pkg.c_str(), action.c_str(), type.c_str(),
                      data.empty() ? "(na)" : data.c_str(), sf.activity_registry.size(),
                      sf.activity_filters.size(), matches.size(),
                      resolved != nullptr ? "found" : "null");
#endif
  return resolved;
}

std::vector<ResolvedActivity> QueryServicesForIntent(VMState& state, VObject* intent,
                                                      int32_t flags) {
  SemfaceSessionState& sf = SemfaceStateFor(state);
  std::vector<ResolvedActivity> out;
  if (intent == nullptr) return out;
  const std::string component = IntentComponentClass(intent);
  if (!component.empty()) {
    auto found = sf.service_registry.find(component);
    if (found != sf.service_registry.end()) out.push_back({found->second, 0});
    return out;
  }
  const std::string action = IntentStringField(intent, "mAction");
  const std::string data_str = IntentDataString(intent);
  const std::string mime_type = IntentStringField(intent, "mType");
  const std::string pkg = IntentStringField(intent, "mPackage");
  const std::vector<std::string> categories = IntentCategories(state, intent);
  for (const auto& kv : sf.service_filters) {
    auto reg = sf.service_registry.find(kv.first);
    if (reg == sf.service_registry.end()) continue;
    if (!pkg.empty()) {
      const uint32_t pkg_off = FindFieldOffsetByShape(reg->second->klass, "packageName");
      if (pkg_off != 0xffffffffu) {
        ObjHeader* ps = nullptr;
        std::memcpy(&ps, reg->second->field_data() + pkg_off, sizeof(ps));
        if (ps != nullptr && static_cast<VString*>(ps)->ToModifiedUtf8() != pkg) continue;
      }
    }
    for (const auto& flt : kv.second) {
      if (IntentFilterMatches(flt, action, categories, data_str, mime_type, flags)) {
        out.push_back({reg->second, flt.priority});
        break;
      }
    }
  }
  std::stable_sort(out.begin(), out.end(),
                   [](const ResolvedActivity& a, const ResolvedActivity& b) {
                     return a.priority > b.priority;
                   });
#if defined(__ANDROID__)
  if (!action.empty() || !data_str.empty()) {
    std::string names;
    for (const auto& r : out) {
      const uint32_t off = FindFieldOffsetByShape(r.info->klass, "name");
      if (off != 0xffffffffu) {
        ObjHeader* ps = nullptr;
        std::memcpy(&ps, r.info->field_data() + off, sizeof(ps));
        if (ps != nullptr) names += static_cast<VString*>(ps)->ToModifiedUtf8() + ",";
      }
    }
    __android_log_print(ANDROID_LOG_INFO, "NestVmPm",
                        "queryIntentServices act=%s data=%s type=%s flags=0x%x pkg=%s filters=%zu matches=%zu [%s]",
                        action.c_str(), data_str.c_str(), mime_type.c_str(), flags,
                        pkg.c_str(), sf.service_filters.size(), out.size(), names.c_str());
  }
#endif
  return out;
}

VObject* ResolveServiceInfo(VMState& state, VObject* intent) {
  auto matches = QueryServicesForIntent(state, intent, 0);
  return matches.empty() ? nullptr : matches.front().info;
}

bool ResolveServiceComponentInfo(VMState& state, VObject* intent,
                                 std::string* package_name, std::string* class_name) {
  VObject* info = ResolveServiceInfo(state, intent);
  if (info == nullptr) return false;
  const uint32_t name_off = FindFieldOffsetByShape(info->klass, "name");
  const uint32_t pkg_off = FindFieldOffsetByShape(info->klass, "packageName");
  if (name_off == 0xffffffffu || pkg_off == 0xffffffffu) return false;
  ObjHeader* name_ref = nullptr;
  ObjHeader* pkg_ref = nullptr;
  std::memcpy(&name_ref, info->field_data() + name_off, sizeof(name_ref));
  std::memcpy(&pkg_ref, info->field_data() + pkg_off, sizeof(pkg_ref));
  if (name_ref == nullptr || pkg_ref == nullptr) return false;
  if (class_name != nullptr) {
    *class_name = static_cast<VString*>(name_ref)->ToModifiedUtf8();
  }
  if (package_name != nullptr) {
    *package_name = static_cast<VString*>(pkg_ref)->ToModifiedUtf8();
  }
  return true;
}

Value I_ResolveActivity(
    VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Value result{};
  VObject* intent =
      n > 0 ? reinterpret_cast<VObject*>(args[0].ref) : nullptr;
  const int32_t flags = ResolveFlagsArg(args, n);
  auto matches = QueryActivitiesForIntent(state, intent, flags);
  if (!matches.empty()) {
    result.ref = MakeResolveInfo(state, matches.front().info, nullptr);
  }
  return result;
}

Value I_ResolveService(
    VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Value result{};
  VObject* intent =
      n > 0 ? reinterpret_cast<VObject*>(args[0].ref) : nullptr;
  VObject* service = ResolveServiceInfo(state, intent);
  if (service != nullptr) {
    result.ref = MakeResolveInfo(state, nullptr, service);
  }
  return result;
}

// ---- app 模式身份单例（无 exam 上下文时按当前 guest 进程名构造）----
//
// 实证：直跑线在 RuntimeLibraryCompatibilityFixture.packageManagerSummary 里取
// PackageManager.getPackageInfo 时命中 NPE "getPackageInfo: no info"，整条
// runDeviceDirectLine 因此中断并回落到兜底首帧树——界面与直装不一致的直接原因。
// exam 态的 g_exam 只在考卷生命周期内有效，app 直跑时为空，需要在 app 态按
// guest 进程名现造一份身份单例。缓存对象属于当前 Heap：宿主每次打开 App 前
// 调用 ResetAppModeDeviceContext 推进 epoch，避免同址 Heap 复用后留下悬挂
// VObject*（曾导致 getPackageInfo 返回 outside-heap，直跑线回落到兜底页）。

VObject* AppModePackageName(VMState& state) {
  if (state.linker == nullptr) return nullptr;
  AppModeNameCache& cache = nestvm::runtime::SessionDataFor<AppModeNameCache>(&state);
  const std::string name = state.guest.services.current_process_name;
  if (cache.cached != nullptr && cache.cached_name == name) {
    return cache.cached;
  }
  VObject* value = AllocStr(state.linker, name);
  if (value == nullptr) return nullptr;
  if (state.heap != nullptr) state.heap->Pin(value);
  cache.cached = value;
  cache.cached_name = name;
  return value;
}

VObject* AppModeApplicationInfo(VMState& state);

VObject* AppModePackageInfo(VMState& state) {
  if (state.linker == nullptr) return nullptr;
  AppModePackageInfoCache& cache =
      nestvm::runtime::SessionDataFor<AppModePackageInfoCache>(&state);
  const std::string name = state.guest.services.current_process_name;
  const uint64_t epoch = 0;
  if (cache.cached != nullptr && cache.cached_name == name) {
    return cache.cached;
  }
  VClass* klass = nullptr;
  for (int attempt = 0; attempt < 8 && klass == nullptr; ++attempt) {
    klass = state.linker->FindClass("Landroid/content/pm/PackageInfo;");
    if (klass == nullptr) std::this_thread::yield();
  }
  if (klass == nullptr) {
#if defined(__ANDROID__)
    __android_log_print(ANDROID_LOG_WARN, "NestVmPm",
                        "AppModePackageInfo class lookup failed pkg=%s epoch=%llu",
                        name.c_str(),
                        static_cast<unsigned long long>(epoch));
#endif
    return nullptr;
  }
  VObject* info = nullptr;
  for (int attempt = 0; attempt < 4 && info == nullptr; ++attempt) {
    info = state.linker->AllocObject(klass);
    if (info == nullptr) std::this_thread::yield();
  }
  if (info == nullptr) {
#if defined(__ANDROID__)
    __android_log_print(ANDROID_LOG_WARN, "NestVmPm",
                        "AppModePackageInfo alloc failed pkg=%s epoch=%llu",
                        name.c_str(),
                        static_cast<unsigned long long>(epoch));
#endif
    return nullptr;
  }
  if (klass->object_size > sizeof(ObjHeader)) {
    std::memset(info->field_data(), 0, klass->object_size - sizeof(ObjHeader));
  }
  for (const nestvm::runtime::VField& f : klass->instance_fields) {
    if (f.name == "packageName") {
      SetRef(info, f.offset,
             reinterpret_cast<ObjHeader*>(AllocStr(state.linker, name)));
    } else if (f.name == "versionName") {
      SetRef(info, f.offset,
             reinterpret_cast<ObjHeader*>(AllocStr(state.linker, "1.0")));
    } else if (f.name == "versionCode") {
      int32_t code = 1;
      std::memcpy(info->field_data() + f.offset, &code, sizeof(code));
    } else if (f.name == "applicationInfo") {
      // ComponentInfo.applicationInfo 恒非空（AOSP 语义）：直跑线会从这里读
      // targetSdkVersion，留 null 会以 "iget on null" 中断整条线。
      SetRef(info, f.offset, reinterpret_cast<ObjHeader*>(AppModeApplicationInfo(state)));
    }
  }
  if (state.heap != nullptr) state.heap->Pin(info);
  cache.cached = info;
  cache.cached_name = name;
  return info;
}

VObject* AppModeApplicationInfo(VMState& state) {
  if (state.linker == nullptr) return nullptr;
  AppModeApplicationInfoCache& cache =
      nestvm::runtime::SessionDataFor<AppModeApplicationInfoCache>(&state);
  const std::string name = state.guest.services.current_process_name;
  const uint64_t epoch = 0;
  if (cache.cached != nullptr && cache.cached_name == name) {
    return cache.cached;
  }
  VClass* klass = nullptr;
  for (int attempt = 0; attempt < 8 && klass == nullptr; ++attempt) {
    klass = state.linker->FindClass("Landroid/content/pm/ApplicationInfo;");
    if (klass == nullptr) std::this_thread::yield();
  }
  if (klass == nullptr) {
#if defined(__ANDROID__)
    __android_log_print(ANDROID_LOG_WARN, "NestVmPm",
                        "AppModeApplicationInfo class lookup failed pkg=%s epoch=%llu",
                        name.c_str(),
                        static_cast<unsigned long long>(epoch));
#endif
    return nullptr;
  }
  VObject* info = nullptr;
  for (int attempt = 0; attempt < 4 && info == nullptr; ++attempt) {
    info = state.linker->AllocObject(klass);
    if (info == nullptr) std::this_thread::yield();
  }
  if (info == nullptr) {
#if defined(__ANDROID__)
    __android_log_print(ANDROID_LOG_WARN, "NestVmPm",
                        "AppModeApplicationInfo alloc failed pkg=%s epoch=%llu",
                        name.c_str(),
                        static_cast<unsigned long long>(epoch));
#endif
    return nullptr;
  }
  if (klass->object_size > sizeof(ObjHeader)) {
    std::memset(info->field_data(), 0, klass->object_size - sizeof(ObjHeader));
  }
  for (const nestvm::runtime::VField& f : klass->instance_fields) {
    if (f.name == "packageName") {
      SetRef(info, f.offset,
             reinterpret_cast<ObjHeader*>(AllocStr(state.linker, name)));
    } else if (f.name == "dataDir" || f.name == "sourceDir") {
      SetRef(info, f.offset,
             reinterpret_cast<ObjHeader*>(AllocStr(state.linker, "/data/local/tmp")));
    } else if (f.name == "targetSdkVersion") {
      int32_t sdk = 35;
      std::memcpy(info->field_data() + f.offset, &sdk, sizeof(sdk));
    } else if (f.name == "minSdkVersion") {
      int32_t sdk = 31;
      std::memcpy(info->field_data() + f.offset, &sdk, sizeof(sdk));
    }
  }
  if (state.heap != nullptr) state.heap->Pin(info);
  cache.cached = info;
  cache.cached_name = name;
  return info;
}

bool ExamPackageInstalled(const std::string& pkg) {
  if (pkg.empty()) return false;
  if (pkg == "android") return true;
  const std::string self = nestvm::runtime::GetContextPackageName();
  return !self.empty() && self == pkg;
}

// 参数必须是 VString；非 String 首参会导致 ToModifiedUtf8 读指针低 32 位作
// length 申请数十 GB 并触发 std::bad_alloc abort。先探针记录实际 klass，再回退到
// 当前 Context 包名，避免 VM 原生崩溃。
static std::string SafePkgArgString(VMState& state, const char* who, const Value* args,
                                    size_t n) {
  if (n >= 1 && args[0].ref != nullptr && args[0].ref->klass != nullptr) {
    const std::string& kd = args[0].ref->klass->descriptor;
    if (kd == "Ljava/lang/String;") {
      return static_cast<VString*>(args[0].ref)->ToModifiedUtf8();
    }
    __android_log_print(ANDROID_LOG_WARN, "NestVmPmBadArg", "%s n=%zu k=%s", who, n, kd.c_str());
  } else {
    __android_log_print(ANDROID_LOG_WARN, "NestVmPmBadArg", "%s n=%zu null", who, n);
  }
  std::string self = nestvm::runtime::GetContextPackageName();
  return self.empty() ? std::string("com.ss.android.lark") : self;
}

Value I_GetPackageInfo(VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
  Value r{};
  if (n < 1 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "packageName");
    *ok = false;
    return r;
  }
  const std::string pkg = SafePkgArgString(state, "getPackageInfo/getApplicationInfo", args, n);
  if (!ExamPackageInstalled(pkg)) {
    state.ThrowNew("Landroid/content/pm/PackageManager$NameNotFoundException;", pkg);
    *ok = false;
    return r;
  }
  VObject* info = CurrentExam() != nullptr ? CurrentExam()->package_info : nullptr;
  if (info == nullptr) info = AppModePackageInfo(state);
  r.ref = info;
  if (r.ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "getPackageInfo: no info");
    *ok = false;
  }
  return r;
}
Value I_GetPackageName(VMState& state, VObject*, const Value*, size_t, bool* ok) {
  Value r{};
  VObject* name = CurrentExam() != nullptr ? CurrentExam()->package_name_str : nullptr;
  if (name == nullptr) name = AppModePackageName(state);
  r.ref = name;
  if (r.ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "getPackageName: no name");
    *ok = false;
  }
  return r;
}
Value I_GetApplicationInfo(VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
  Value r{};
  if (n < 1 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "packageName");
    *ok = false;
    return r;
  }
  const std::string pkg = SafePkgArgString(state, "getPackageInfo/getApplicationInfo", args, n);
  if (!ExamPackageInstalled(pkg)) {
    state.ThrowNew("Landroid/content/pm/PackageManager$NameNotFoundException;", pkg);
    *ok = false;
    return r;
  }
  VObject* info = CurrentExam() != nullptr ? CurrentExam()->application_info : nullptr;
  if (info == nullptr) info = AppModeApplicationInfo(state);
  r.ref = info;
  if (r.ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "getApplicationInfo: no info");
    *ok = false;
  }
  return r;
}

Value I_GetCallingPid(VMState& state, VObject*, const Value*, size_t, bool* ok) {
  *ok = true;
  Value r{};
  if (state.guest.services.binder_calling_pid_override != 0) {
    r.i = state.guest.services.binder_calling_pid_override;
  } else if (state.guest.services.vm_process_id != 0) {
    r.i = state.guest.services.vm_process_id;
  } else {
    r.i = static_cast<int32_t>(::getpid());
  }
  return r;
}

Value I_GetCallingUid(VMState& state, VObject*, const Value*, size_t, bool* ok) {
  *ok = true;
  Value r{};
  if (state.guest.services.binder_calling_uid_override != 0) {
    r.i = state.guest.services.binder_calling_uid_override;
  } else if (state.guest.services.vm_uid != 0) {
    r.i = state.guest.services.vm_uid;
  } else {
    r.i = static_cast<int32_t>(::getuid());
  }
  return r;
}

Value I_GetInstallSourceInfo(VMState& state, VObject*, const Value*, size_t, bool* ok) {
  *ok = true;
  Value r{};
  VClass* klass = state.linker->FindClass("Landroid/content/pm/InstallSourceInfo;");
  if (klass == nullptr) klass = state.linker->FindClass("Landroid/content/pm/InstallSourceInfo;");
  if (klass != nullptr) {
    VObject* info = state.linker->AllocObject(klass);
    if (info != nullptr && state.heap != nullptr) state.heap->Pin(info);
    r.ref = reinterpret_cast<ObjHeader*>(info);
  }
  return r;
}

Value I_GetLaunchIntentForPackage(VMState& state, VObject*, const Value* args, size_t n,
                                  bool* ok) {
  *ok = true;
  Value r{};
  if (n < 1 || args[0].ref == nullptr) return r;
  const std::string package_name =
      SafePkgArgString(state, "getLaunchIntentForPackage", args, n);
  std::string activity;
  if (ExamDeviceContext* ctx = CurrentExam(); ctx != nullptr && !ctx->launch_activity.empty()) {
    activity = ctx->launch_activity;
  }
  if (activity.empty()) activity = package_name + ".MainActivity";
  VClass* intent_cls = state.linker->FindClass("Landroid/content/Intent;");
  if (intent_cls == nullptr) return r;
  VObject* pkg_str = AllocStr(state.linker, package_name);
  VObject* act_str = AllocStr(state.linker, activity);
  VObject* action_str = AllocStr(state.linker, "android.intent.action.MAIN");
  if (pkg_str == nullptr || act_str == nullptr || action_str == nullptr) return r;
  if (state.heap != nullptr) {
    state.heap->Pin(pkg_str);
    state.heap->Pin(act_str);
    state.heap->Pin(action_str);
  }
  VObject* intent = state.linker->AllocObject(intent_cls);
  if (intent == nullptr) return r;
  auto set_field = [&](const char* name, ObjHeader* value) {
    for (VClass* k = intent->klass; k != nullptr; k = k->super_class) {
      for (const nestvm::runtime::VField& f : k->instance_fields) {
        if (f.name == name) {
          std::memcpy(intent->field_data() + f.offset, &value, sizeof(value));
          return;
        }
      }
    }
  };
  set_field("mPackage", reinterpret_cast<ObjHeader*>(pkg_str));
  set_field("mComponentPackage", reinterpret_cast<ObjHeader*>(pkg_str));
  set_field("mComponentClass", reinterpret_cast<ObjHeader*>(act_str));
  set_field("mAction", reinterpret_cast<ObjHeader*>(action_str));
  if (state.heap != nullptr) state.heap->Pin(intent);
  r.ref = reinterpret_cast<ObjHeader*>(intent);
  return r;
}
Value I_GetExternalStorageDir(VMState& state, VObject*, const Value*, size_t, bool* ok) {
  Value r{};
  r.ref = CurrentExam() != nullptr ? CurrentExam()->external_storage : nullptr;
  if (r.ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "getExternalStorageDirectory: none");
    *ok = false;
  }
  return r;
}
// android.os.Environment.getExternalStorageState()：外部存储挂载态投影。
// 实测账户初始化链（T_AccountManagerInit -> CloudIDHelper）以本方法为可用性
// 判据；缺失时 NoSuchMethodError 使账户体系停在 currentAccount=null，进而
// 阻断 Zonfig 配置拉取与首页内容。设备存储恒为 mounted（AOSP 语义）。
Value I_GetExternalStorageState(VMState& state, VObject*, const Value*, size_t, bool* ok) {
  *ok = true;
  Value r{};
  r.ref = reinterpret_cast<ObjHeader*>(state.linker->AllocString(std::u16string(u"mounted")));
  return r;
}
// Environment.getDataDirectory()/getDownloadCacheDirectory()：设备数据区投影
//（CloudID 设备信息采集链消费；缺失时账号初始化在 currentAccount=null 处停摆）。
Value I_GetDataDirectory(VMState& state, VObject*, const Value*, size_t, bool* ok) {
  *ok = true;
  Value r{};
  r.ref = reinterpret_cast<ObjHeader*>(MakeGuestFile(state, "/data"));
  return r;
}
Value I_GetDownloadCacheDirectory(VMState& state, VObject*, const Value*, size_t, bool* ok) {
  *ok = true;
  Value r{};
  r.ref = reinterpret_cast<ObjHeader*>(MakeGuestFile(state, "/data/cache"));
  return r;
}
Value I_GetExternalStorageStateFile(VMState& state, VObject*, const Value*, size_t, bool* ok) {
  return I_GetExternalStorageState(state, nullptr, nullptr, 0, ok);
}
// Environment.getExternalStoragePublicDirectory(String type)：外部存储公共目录
// 投影（/storage/emulated/0/<type>；宿主真实外部存储根）。
Value I_GetExternalStoragePublicDirectory(VMState& state, VObject*, const Value* args, size_t n,
                                          bool* ok) {
  *ok = true;
  Value r{};
  std::string path = "/storage/emulated/0";
  if (n >= 1 && args[0].ref != nullptr) {
    std::string dir = reinterpret_cast<VString*>(args[0].ref)->ToModifiedUtf8();
    if (!dir.empty()) path += "/" + dir;
  }
  r.ref = reinterpret_cast<ObjHeader*>(MakeGuestFile(state, path.c_str()));
  return r;
}
Value I_IsExternalStorageEmulated(VMState&, VObject*, const Value*, size_t, bool* ok) {
  *ok = true;
  Value r{};
  r.i = 1;
  return r;
}
Value I_IsExternalStorageRemovable(VMState&, VObject*, const Value*, size_t, bool* ok) {
  *ok = true;
  Value r{};
  r.i = 0;
  return r;
}
// android.os.StatFs：设备存储统计面（CloudID 设备信息采集链消费）。实例字段
// 槽：path@0、blockCount@8、blockSize@16、availBlocks@24、freeBlocks@32。
// statvfs 失败按 AOSP 语义给零值（不抛，调用方只做容量展示/判空）。
uint64_t StatFsSlot(VObject* self, uint32_t off) {
  uint64_t v = 0;
  if (self != nullptr) std::memcpy(&v, self->field_data() + off, sizeof(v));
  return v;
}
Value I_StatFsInit(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Value r{};
  if (self == nullptr || n < 1 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "StatFs(path)");
    *ok = false;
    return r;
  }
  std::string path = reinterpret_cast<VString*>(args[0].ref)->ToModifiedUtf8();
  std::string host_path = nestvm::runtime::VmPathToHost(path);
  struct statvfs st{};
  uint64_t bc = 0, bs = 0, ab = 0, fb = 0;
  bool ok_stat = ::statvfs(host_path.c_str(), &st) == 0;
  if (!ok_stat) {
    // 虚拟存储目录可能尚未创建：回溯到最近存在的父目录。
    std::string probe = host_path;
    while (!probe.empty()) {
      size_t slash = probe.find_last_of('/');
      if (slash == std::string::npos) break;
      probe.resize(slash == 0 ? 1 : slash);
      if (::statvfs(probe.c_str(), &st) == 0) { ok_stat = true; break; }
      if (probe == "/") break;
    }
  }
  if (ok_stat) {
    bs = st.f_frsize != 0 ? static_cast<uint64_t>(st.f_frsize)
                          : static_cast<uint64_t>(st.f_bsize);
    bc = static_cast<uint64_t>(st.f_blocks);
    ab = static_cast<uint64_t>(st.f_bavail);
    fb = static_cast<uint64_t>(st.f_bfree);
  }
  ObjHeader* path_ref = args[0].ref;
  std::memcpy(self->field_data() + 0, &path_ref, sizeof(path_ref));
  std::memcpy(self->field_data() + 8, &bc, sizeof(bc));
  std::memcpy(self->field_data() + 16, &bs, sizeof(bs));
  std::memcpy(self->field_data() + 24, &ab, sizeof(ab));
  std::memcpy(self->field_data() + 32, &fb, sizeof(fb));
  return r;
}
Value I_StatFsBlockCount(VMState&, VObject* self, const Value*, size_t, bool* ok) {
  *ok = true;
  Value r{};
  r.i = static_cast<int32_t>(StatFsSlot(self, 8));
  return r;
}
Value I_StatFsBlockCountLong(VMState&, VObject* self, const Value*, size_t, bool* ok) {
  *ok = true;
  Value r{};
  r.l = static_cast<int64_t>(StatFsSlot(self, 8));
  return r;
}
Value I_StatFsBlockSize(VMState&, VObject* self, const Value*, size_t, bool* ok) {
  *ok = true;
  Value r{};
  r.i = static_cast<int32_t>(StatFsSlot(self, 16));
  return r;
}
Value I_StatFsBlockSizeLong(VMState&, VObject* self, const Value*, size_t, bool* ok) {
  *ok = true;
  Value r{};
  r.l = static_cast<int64_t>(StatFsSlot(self, 16));
  return r;
}
Value I_StatFsAvailableBlocks(VMState&, VObject* self, const Value*, size_t, bool* ok) {
  *ok = true;
  Value r{};
  r.i = static_cast<int32_t>(StatFsSlot(self, 24));
  return r;
}
Value I_StatFsAvailableBlocksLong(VMState&, VObject* self, const Value*, size_t, bool* ok) {
  *ok = true;
  Value r{};
  r.l = static_cast<int64_t>(StatFsSlot(self, 24));
  return r;
}
Value I_StatFsFreeBlocks(VMState&, VObject* self, const Value*, size_t, bool* ok) {
  *ok = true;
  Value r{};
  r.i = static_cast<int32_t>(StatFsSlot(self, 32));
  return r;
}
Value I_StatFsFreeBlocksLong(VMState&, VObject* self, const Value*, size_t, bool* ok) {
  *ok = true;
  Value r{};
  r.l = static_cast<int64_t>(StatFsSlot(self, 32));
  return r;
}
Value I_StatFsTotalBytes(VMState&, VObject* self, const Value*, size_t, bool* ok) {
  *ok = true;
  Value r{};
  r.l = static_cast<int64_t>(StatFsSlot(self, 8) * StatFsSlot(self, 16));
  return r;
}
Value I_StatFsAvailableBytes(VMState&, VObject* self, const Value*, size_t, bool* ok) {
  *ok = true;
  Value r{};
  r.l = static_cast<int64_t>(StatFsSlot(self, 24) * StatFsSlot(self, 16));
  return r;
}
Value I_StatFsFreeBytes(VMState&, VObject* self, const Value*, size_t, bool* ok) {
  *ok = true;
  Value r{};
  r.l = static_cast<int64_t>(StatFsSlot(self, 32) * StatFsSlot(self, 16));
  return r;
}
Value I_SignatureToByteArray(VMState& state, VObject* self, const Value*, size_t, bool* ok) {
  Value r{};
  if (self == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "Signature.toByteArray on null");
    *ok = false;
    return r;
  }
  ObjHeader* arr = nullptr;
  std::memcpy(&arr, self->field_data() + 0, sizeof(arr));  // mSignature @0
  r.ref = arr;
  return r;
}
// AOSP Signature.toCharsString()：证书字节的十六进制串。微信 SDK 的
// WXApiImplComm.validateAppSignature 直接调用它做签名比对（缺方法会抛
// NoSuchMethodError 让 DealLoginActivity 的 onResume 失败）。
Value I_SignatureToCharsString(VMState& state, VObject* self, const Value*, size_t, bool* ok) {
  Value r{};
  *ok = true;
  if (self == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "Signature.toCharsString on null");
    *ok = false;
    return r;
  }
  ObjHeader* arr = nullptr;
  std::memcpy(&arr, self->field_data() + 0, sizeof(arr));  // mSignature @0
  const VArray* bytes = reinterpret_cast<const VArray*>(arr);
  static const char kHex[] = "0123456789abcdef";
  std::string out;
  if (bytes != nullptr && bytes->length > 0) {
    out.resize(static_cast<size_t>(bytes->length) * 2);
    for (int32_t i = 0; i < bytes->length; ++i) {
      const int v = static_cast<int>(bytes->load_raw(i) & 0xFF);
      out[static_cast<size_t>(i) * 2] = kHex[v >> 4];
      out[static_cast<size_t>(i) * 2 + 1] = kHex[v & 0x0F];
    }
  }
  std::u16string u(out.begin(), out.end());
  r.ref = reinterpret_cast<ObjHeader*>(state.linker->AllocString(u));
  return r;
}
Value I_SignatureEquals(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  Value r{};
  *ok = true;
  if (self == nullptr || n < 1 || args[0].ref == nullptr) {
    r.i = self == args[0].ref ? 1 : 0;
    return r;
  }
  VObject* other = reinterpret_cast<VObject*>(args[0].ref);
  if (other->klass != self->klass) {
    r.i = 0;
    return r;
  }
  ObjHeader* a = nullptr;
  ObjHeader* b = nullptr;
  std::memcpy(&a, self->field_data() + 0, sizeof(a));
  std::memcpy(&b, other->field_data() + 0, sizeof(b));
  const VArray* aa = reinterpret_cast<const VArray*>(a);
  const VArray* bb = reinterpret_cast<const VArray*>(b);
  if (aa == bb) {
    r.i = 1;
  } else if (aa == nullptr || bb == nullptr || aa->length != bb->length) {
    r.i = 0;
  } else {
    bool same = true;
    for (int32_t i = 0; i < aa->length; ++i) {
      if ((aa->load_raw(i) & 0xFF) != (bb->load_raw(i) & 0xFF)) {
        same = false;
        break;
      }
    }
    r.i = same ? 1 : 0;
  }
  return r;
}
Value I_SignatureHashCode(VMState&, VObject* self, const Value*, size_t, bool* ok) {
  Value r{};
  *ok = true;
  if (self == nullptr) return r;
  ObjHeader* a = nullptr;
  std::memcpy(&a, self->field_data() + 0, sizeof(a));
  const VArray* bytes = reinterpret_cast<const VArray*>(a);
  int32_t hash = 1;
  if (bytes != nullptr) {
    for (int32_t i = 0; i < bytes->length; ++i) {
      hash = 31 * hash + static_cast<int8_t>(bytes->load_raw(i) & 0xFF);
    }
  }
  r.i = hash;
  return r;
}
Value I_SigningHasMultipleSigners(VMState&, VObject*, const Value*, size_t, bool* ok) {
  *ok = true;
  Value r{};
  return r;  // single APK signing identity
}
Value I_SigningApkContentsSigners(VMState& state, VObject* self, const Value*, size_t,
                                  bool* ok) {
  Value r{};
  *ok = true;
  if (self == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "SigningInfo is null");
    *ok = false;
    return r;
  }
  ObjHeader* signatures = nullptr;
  std::memcpy(&signatures, self->field_data(), sizeof(signatures));
  r.ref = signatures;
  return r;
}

Value I_GetCurrentWebViewPackage(VMState& state, VObject*, const Value*, size_t,
                                 bool* ok) {
  Value r{};
  ExamDeviceContext* ctx = CurrentExam();
  r.ref = ctx != nullptr ? ctx->package_info : nullptr;
  if (r.ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "WebView package info");
    *ok = false;
    return r;
  }
  *ok = true;
  return r;
}

Value I_GetSystemSharedLibraryNames(VMState& state, VObject*, const Value*, size_t,
                                    bool* ok) {
  static const char* kLibraries[] = {
      "android.hardware.audio", "android.hardware.bluetooth",
      "android.hardware.camera", "android.hardware.contexthub",
      "android.hardware.gnss", "android.hardware.health",
      "android.hardware.identity", "android.hardware.ir",
      "android.hardware.keymaster", "android.hardware.light",
      "android.hardware.location", "android.hardware.nfc",
      "android.hardware.opengles.aep", "android.hardware.power",
      "android.hardware.sensor", "android.hardware.telephony",
      "android.hardware.usb", "android.hardware.vibrator",
      "android.hardware.wifi"};
  VClass* str_cls = state.linker->FindClass("Ljava/lang/String;");
  VClass* arr_cls = str_cls != nullptr ? state.linker->FindArrayClass(str_cls) : nullptr;
  VArray* arr = arr_cls != nullptr
                    ? state.linker->AllocArray(arr_cls,
                          static_cast<int32_t>(sizeof(kLibraries) / sizeof(kLibraries[0])))
                    : nullptr;
  Value r{};
  if (arr != nullptr) {
    for (size_t i = 0; i < sizeof(kLibraries) / sizeof(kLibraries[0]); ++i) {
      ObjHeader* s = reinterpret_cast<ObjHeader*>(AllocStr(state.linker, kLibraries[i]));
      std::memcpy(arr->data() + i * sizeof(s), &s, sizeof(s));
    }
    r.ref = reinterpret_cast<ObjHeader*>(arr);
  }
  *ok = true;
  return r;
}

// 补全面注册 + 单例就绪。added：报告用补全清单。manifest = 值投影源
// （versionCode/versionName、ApplicationInfo.metaData 真值 = <meta-data> AXML 投影）。
void Complete(nestvm::runtime::VMState& state, nestvm::runtime::ClassLinker* linker,
              const nestvm::apk::ManifestInfo& mi, const std::string& source_dir,
              const std::string& data_dir, const std::string& native_lib_dir,
              std::vector<std::string>* added) {
  const std::string& package_name = mi.package_name;
  const int32_t target_sdk = mi.target_sdk;
  if (ExamDeviceContext* active_ctx = CurrentExam()) {
    std::string launcher = mi.launcher_activity;
    if (!launcher.empty() && launcher[0] == '.') launcher = package_name + launcher;
    active_ctx->launch_activity = launcher;
  }
  VClass* object = linker->FindClass("Ljava/lang/Object;");
  VClass* context = linker->FindClass("Landroid/content/Context;");
  VClass* class_mirror = linker->FindClass("Ljava/lang/Class;");
  if (object == nullptr || context == nullptr) return;

  // Context 文件/存储面数据根（AOSP app data dir 语义；设备考语境 = 宿主 app
  // files 目录投影，与 ApplicationInfo.dataDir 同一落点——路径自洽）。
  nestvm::runtime::SetContextDataDir(data_dir);
  nestvm::runtime::SetContextGrantedPermissions(mi.requested_permissions);
  nestvm::runtime::SetContextPackageName(mi.package_name);
  nestvm::runtime::SetContextApkPath(source_dir);
  nestvm::runtime::SetContextNativeLibDir(native_lib_dir);
  nestvm::runtime::SetContextProcessIdentity(state.guest.services.vm_process_id,
                                             state.guest.services.vm_uid);
  std::vector<uint8_t> context_certificate;
  std::string certificate_error;
  if (ExtractApkSigningCert(source_dir, &context_certificate,
                            &certificate_error)) {
    nestvm::runtime::SetContextSigningCertificate(std::string(
        context_certificate.begin(), context_certificate.end()));
  } else {
    nestvm::runtime::SetContextSigningCertificate({});
  }
  for (const auto& permission : mi.requested_permission_entries) {
    nestvm::runtime::SetContextPermissionMaxSdk(permission.name,
                                                permission.max_sdk);
  }
  for (const auto& permission : mi.permissions) {
    nestvm::runtime::RegisterContextPermissionDefinition(
        mi.package_name, permission.name, permission.protection_level,
        std::string(context_certificate.begin(), context_certificate.end()));
  }
  added->push_back("manifest requested permissions = " +
                   std::to_string(mi.requested_permissions.size()));
  added->push_back("value Context data dir = " + data_dir);
  // 主题面：<application android:theme> 优先，其次 launcher Activity 的 theme
  {
    int32_t theme = mi.application_theme;
    if (theme == 0 && !mi.launcher_activity.empty()) {
      for (const auto& ae : mi.activities) {
        std::string n = ae.name;
        if (!n.empty() && n[0] == '.') n = package_name + n;
        if (n == mi.launcher_activity) {
          theme = ae.theme;
          break;
        }
      }
    }
    nestvm::runtime::SetAppThemeResId(theme);
    {
      char buf[32];
      std::snprintf(buf, sizeof(buf), "app theme resId = 0x%08x", theme);
      ProgressAppend(std::string("value ") + buf);
      added->push_back(std::string("value ") + buf);
    }
  }

  // 覆盖前保留既有 VClass（通常来自 runtime.dex 的 AOSP 公开面）：新补全类
  // 继承其方法表，后续 AddIntrinsic 以真实实现原地覆盖同签名方法，其余公开
  // 方法（如 Environment.getRootDirectory）继续可用；Complete 结尾再补回
  // 补全类未声明的静态常量/实例字段。避免原生补全“换掉整类”丢语义。
  std::vector<std::pair<VClass*, VClass*>> replaced_classes;
  auto make = [&](const char* desc, VClass* super, uint32_t extra) -> VClass* {
    VClass* existing = linker->FindClass(desc);
    void* mem = linker->heap()->Alloc(sizeof(VClass), true);
    if (mem == nullptr) return nullptr;
    VClass* k = new (mem) VClass();
    k->descriptor = desc;
    k->super_class = super;
    k->status = nestvm::runtime::ClassStatus::kInitialized;
    k->object_size = static_cast<uint32_t>(sizeof(ObjHeader)) + extra;
    k->klass = class_mirror;
    if (existing != nullptr && existing != k) {
      if (existing->object_size > k->object_size) k->object_size = existing->object_size;
      // 既有 boot dex 类的方法体仍以原 dex 的 code_off/field_idx/method_idx 编码；
      // 复制方法表时必须保留 dex 归属，否则反射/字段解析拿不到 DexFile。
      k->dex_file = existing->dex_file;
      k->class_def_idx = existing->class_def_idx;
      k->class_loader = existing->class_loader;
      k->access_flags = existing->access_flags;
      // 既有 boot dex 类的真实父类优先于调用方给的通用 super（如 ServiceInfo
      // 必须保持 extends ComponentInfo，否则继承字段/方法全部丢失）。
      if (existing->super_class != nullptr) k->super_class = existing->super_class;
      else if (k->super_class == nullptr) k->super_class = existing->super_class;
      for (VClass* iface : existing->interfaces) {
        if (iface != nullptr &&
            std::find(k->interfaces.begin(), k->interfaces.end(), iface) == k->interfaces.end()) {
          k->interfaces.push_back(iface);
        }
      }
      for (const auto& m : existing->direct_methods) {
        nestvm::runtime::VMethod copy = m;
        copy.declaring = k;
        k->direct_methods.push_back(std::move(copy));
      }
      for (const auto& m : existing->virtual_methods) {
        nestvm::runtime::VMethod copy = m;
        copy.declaring = k;
        k->virtual_methods.push_back(std::move(copy));
      }
      replaced_classes.push_back({k, existing});
    }
    linker->RegisterBuiltinClass(k);
    added->push_back(std::string("class ") + desc);
    return k;
  };

  // android.content.pm.ApplicationInfo（String 身份/路径面，docs 29.2①；
  // targetSdkVersion = manifest 真实 targetSdk 投影；metaData = <meta-data> 投影槽；
  // flags = manifest 投影位（AOSP ApplicationInfo.FLAG_* 同值））
  VClass* ai = make("Landroid/content/pm/ApplicationInfo;", object, 256);
  if (ai != nullptr) {
    AddField(ai, "packageName", "Ljava/lang/String;", 0);
    AddField(ai, "sourceDir", "Ljava/lang/String;", 8);
    AddField(ai, "publicSourceDir", "Ljava/lang/String;", 16);
    AddField(ai, "dataDir", "Ljava/lang/String;", 24);
    AddField(ai, "nativeLibraryDir", "Ljava/lang/String;", 32);
    AddField(ai, "targetSdkVersion", "I", 40);
    AddField(ai, "metaData", "Landroid/os/Bundle;", 48);
    AddField(ai, "flags", "I", 56);
    AddField(ai, "minSdkVersion", "I", 64);
    AddField(ai, "uid", "I", 72);
    AddField(ai, "labelRes", "I", 80);
    // React Native SoLoader 初始化读 split 路径数组（单 APK 安装为 null；
    // 字段缺失会抛 NoSuchFieldError，中断 RN 引擎预初始化）。
    AddField(ai, "splitSourceDirs", "[Ljava/lang/String;", 88);
    AddField(ai, "splitPublicSourceDirs", "[Ljava/lang/String;", 96);
    AddField(ai, "splitNames", "[Ljava/lang/String;", 104);
    AddField(ai, "sharedLibraryFiles", "[Ljava/lang/String;", 112);
    AddField(ai, "processName", "Ljava/lang/String;", 120);
    AddField(ai, "enabled", "Z", 128);
    AddField(ai, "deviceProtectedDataDir", "Ljava/lang/String;", 136);
    AddField(ai, "nonLocalizedLabel", "Ljava/lang/CharSequence;", 144);
    AddField(ai, "nonLocalizedDescription", "Ljava/lang/CharSequence;", 152);
    // AOSP PackageItemInfo/ApplicationInfo 标准字段面补齐（既有偏移保持不变，
    // 追加在尾部；新增字段不再挤占 0..152 已有槽位）。
    AddField(ai, "name", "Ljava/lang/String;", 160);
    AddField(ai, "icon", "I", 168);
    AddField(ai, "logo", "I", 176);
    AddField(ai, "banner", "I", 184);
    AddField(ai, "theme", "I", 192);
    AddField(ai, "descriptionRes", "I", 200);
    AddField(ai, "className", "Ljava/lang/String;", 208);
    AddField(ai, "taskAffinity", "Ljava/lang/String;", 216);
    AddField(ai, "permission", "Ljava/lang/String;", 224);
    AddField(ai, "backupAgentName", "Ljava/lang/String;", 232);
    AddField(ai, "manageSpaceActivityName", "Ljava/lang/String;", 240);
    AddField(ai, "appComponentFactory", "Ljava/lang/String;", 248);
    // loadLabel 使用 runtime-lib ApplicationInfo 的 AOSP 实现（nonLocalizedLabel
    // → labelRes/pm.getText → packageName）；此处不再以 native 桩覆盖。
    AddIntrinsic(ai, "loadIcon", {"Landroid/content/pm/PackageManager;"},
                 "Landroid/graphics/drawable/Drawable;", kPublic, I_ReturnNullRef);
    AddIntrinsic(ai, "loadLogo", {"Landroid/content/pm/PackageManager;"},
                 "Landroid/graphics/drawable/Drawable;", kPublic, I_ReturnNullRef);
    added->push_back("method ApplicationInfo.{loadIcon,loadLogo}");
    added->push_back("field ApplicationInfo.{packageName,sourceDir,publicSourceDir,dataDir,"
                     "nativeLibraryDir,targetSdkVersion,metaData,flags}");
  }
  // android.content.pm.PackageInfo（versionCode/versionName = manifest 真值投影，
  // zonfig 请求构造链消费面）
  VClass* pi = make("Landroid/content/pm/PackageInfo;", object, 80);
  if (pi != nullptr) {
    AddField(pi, "packageName", "Ljava/lang/String;", 0);
    AddField(pi, "applicationInfo", "Landroid/content/pm/ApplicationInfo;", 8);
    AddField(pi, "signatures", "[Landroid/content/pm/Signature;", 16);
    AddField(pi, "versionName", "Ljava/lang/String;", 24);
    AddField(pi, "versionCode", "I", 32);
    AddField(pi, "requestedPermissions", "[Ljava/lang/String;", 40);
    AddField(pi, "lastUpdateTime", "J", 48);
    AddField(pi, "firstInstallTime", "J", 56);
    AddField(pi, "providers", "[Landroid/content/pm/ProviderInfo;", 64);
    AddField(pi, "signingInfo", "Landroid/content/pm/SigningInfo;", 72);
    AddIntrinsic(pi, "getLongVersionCode", {}, "J", kPublic, I_GetLongVersionCode);
    added->push_back("field PackageInfo.{packageName,applicationInfo,signatures,versionName,"
                     "versionCode}");
    added->push_back("method PackageInfo.getLongVersionCode()");
  }
  // android.content.pm.Signature（包签名证书面：真实 APK 签名块证书）
  VClass* sig_cls = make("Landroid/content/pm/Signature;", object, 8);
  if (sig_cls != nullptr) {
    AddField(sig_cls, "mSignature", "[B", 0);
    AddIntrinsic(sig_cls, "toByteArray", {}, "[B", kPublic, I_SignatureToByteArray);
    AddIntrinsic(sig_cls, "toCharsString", {}, "Ljava/lang/String;", kPublic,
                 I_SignatureToCharsString);
    AddIntrinsic(sig_cls, "toString", {}, "Ljava/lang/String;", kPublic,
                 I_SignatureToCharsString);
    AddIntrinsic(sig_cls, "equals", {"Ljava/lang/Object;"}, "Z", kPublic,
                 I_SignatureEquals);
    AddIntrinsic(sig_cls, "hashCode", {}, "I", kPublic, I_SignatureHashCode);
    added->push_back("method Signature.{toByteArray,toCharsString,equals,hashCode}");
  }
  VClass* signing_info = make("Landroid/content/pm/SigningInfo;", object, 8);
  if (signing_info != nullptr) {
    AddField(signing_info, "mSignatures", "[Landroid/content/pm/Signature;", 0);
    AddIntrinsic(signing_info, "hasMultipleSigners", {}, "Z", kPublic,
                 I_SigningHasMultipleSigners);
    AddIntrinsic(signing_info, "getApkContentsSigners",
                 {}, "[Landroid/content/pm/Signature;", kPublic,
                 I_SigningApkContentsSigners);
    AddIntrinsic(signing_info, "getSigningCertificateHistory",
                 {}, "[Landroid/content/pm/Signature;", kPublic,
                 I_SigningApkContentsSigners);
    added->push_back(
        "method SigningInfo.{hasMultipleSigners,getApkContentsSigners,"
        "getSigningCertificateHistory}");
  }
  // runtime-lib 已提供 android.content.pm.InstallSourceInfo dex 类时直接复用，
  // 不能再 make 内建副本覆盖（副本无 dex_file/字段偏移，Java 方法 iget 会失败）。
  VClass* install_source = linker->FindClass("Landroid/content/pm/InstallSourceInfo;");
  if (install_source == nullptr || install_source->dex_file == nullptr) {
    if (install_source == nullptr) {
      install_source = make("Landroid/content/pm/InstallSourceInfo;", object, 0);
    }
    if (install_source != nullptr) {
      AddIntrinsic(install_source, "getInitiatingPackageName", {},
                   "Ljava/lang/String;", kPublic,
                   [](VMState& state, VObject*, const Value*, size_t, bool* ok) {
                     *ok = true;
                     Value r{};
                     r.ref = reinterpret_cast<ObjHeader*>(
                         AllocStr(state.linker, "com.android.shell"));
                     return r;
                   });
      AddIntrinsic(install_source, "getOriginatingPackageName", {},
                   "Ljava/lang/String;", kPublic, I_ReturnNullRef);
      AddIntrinsic(install_source, "getUpdateOwnerPackageName", {},
                   "Ljava/lang/String;", kPublic, I_ReturnNullRef);
      added->push_back("class InstallSourceInfo (initiating=com.android.shell)");
    }
  }
  // android.content.pm.PackageManager（framework 内建已有类面：resolveContentProvider/
  // getResourcesForApplication；此处补身份查询面 getPackageInfo/getApplicationInfo。
  // 已注册则复用（不重复登记类——同名双 VClass 会静默换布局，builtin 断言红线））
  VClass* pm = linker->FindClass("Landroid/content/pm/PackageManager;");
  if (pm == nullptr) pm = make("Landroid/content/pm/PackageManager;", object, 0);
  if (pm != nullptr) {
    VClass* resolve_info =
        make("Landroid/content/pm/ResolveInfo;", object, 16);
    if (resolve_info != nullptr) {
      AddField(resolve_info, "activityInfo",
               "Landroid/content/pm/ActivityInfo;", 0);
      AddField(resolve_info, "serviceInfo",
               "Landroid/content/pm/ServiceInfo;", 8);
      added->push_back(
          "field ResolveInfo.{activityInfo,serviceInfo}");
    }
    AddIntrinsic(pm, "getPackageInfo",
                 {"Ljava/lang/String;", "I"}, "Landroid/content/pm/PackageInfo;", kPublic,
                 I_GetPackageInfo);
    AddIntrinsic(pm, "getPackagesForUid", {"I"}, "[Ljava/lang/String;", kPublic, I_GetPackagesForUid);
    AddIntrinsic(pm, "getNameForUid", {"I"}, "Ljava/lang/String;", kPublic,
                 I_GetNameForUid);
    AddIntrinsic(pm, "getInstalledPackages", {"I"}, "Ljava/util/List;", kPublic,
                 I_GetInstalledPackages);
    AddIntrinsic(pm, "getInstalledPackages",
                 {"Landroid/content/pm/PackageManager$PackageInfoFlags;"},
                 "Ljava/util/List;", kPublic, I_GetInstalledPackages);
    AddIntrinsic(pm, "getInstalledApplications", {"I"}, "Ljava/util/List;",
                 kPublic, I_GetInstalledApplications);
    AddIntrinsic(pm, "getInstalledApplications",
                 {"Landroid/content/pm/PackageManager$ApplicationInfoFlags;"},
                 "Ljava/util/List;", kPublic, I_GetInstalledApplications);
    AddIntrinsic(pm, "getSystemSharedLibraryNames", {}, "[Ljava/lang/String;",
                 kPublic, I_GetSystemSharedLibraryNames);
    AddIntrinsic(pm, "getPackageGids",
                 {"Ljava/lang/String;", "I"}, "[I", kPublic,
                 I_GetPackageGids);
    AddIntrinsic(pm, "getPackageGids", {"Ljava/lang/String;"}, "[I", kPublic,
                 I_GetPackageGids);
    AddIntrinsic(pm, "queryIntentActivities",
                 {"Landroid/content/Intent;", "I"}, "Ljava/util/List;",
                 kPublic, I_QueryIntentActivities);
    AddIntrinsic(pm, "queryIntentActivities",
                 {"Landroid/content/Intent;",
                  "Landroid/content/pm/PackageManager$ResolveInfoFlags;"},
                 "Ljava/util/List;", kPublic, I_QueryIntentActivities);
    AddIntrinsic(pm, "queryIntentServices",
                 {"Landroid/content/Intent;", "I"}, "Ljava/util/List;",
                 kPublic, I_QueryIntentServices);
    AddIntrinsic(pm, "queryIntentServices",
                 {"Landroid/content/Intent;",
                  "Landroid/content/pm/PackageManager$ResolveInfoFlags;"},
                 "Ljava/util/List;", kPublic, I_QueryIntentServices);
    AddIntrinsic(pm, "queryBroadcastReceivers",
                 {"Landroid/content/Intent;", "I"}, "Ljava/util/List;",
                 kPublic, I_QueryBroadcastReceivers);
    AddIntrinsic(pm, "queryBroadcastReceivers",
                 {"Landroid/content/Intent;",
                  "Landroid/content/pm/PackageManager$ResolveInfoFlags;"},
                 "Ljava/util/List;", kPublic, I_QueryBroadcastReceivers);
    AddIntrinsic(pm, "resolveActivity",
                 {"Landroid/content/Intent;", "I"},
                 "Landroid/content/pm/ResolveInfo;", kPublic,
                 I_ResolveActivity);
    AddIntrinsic(pm, "resolveActivity",
                 {"Landroid/content/Intent;",
                  "Landroid/content/pm/PackageManager$ResolveInfoFlags;"},
                 "Landroid/content/pm/ResolveInfo;", kPublic,
                 I_ResolveActivity);
    AddIntrinsic(pm, "resolveService",
                 {"Landroid/content/Intent;", "I"},
                 "Landroid/content/pm/ResolveInfo;", kPublic,
                 I_ResolveService);
    AddIntrinsic(pm, "resolveService",
                 {"Landroid/content/Intent;",
                  "Landroid/content/pm/PackageManager$ResolveInfoFlags;"},
                 "Landroid/content/pm/ResolveInfo;", kPublic,
                 I_ResolveService);
    AddIntrinsic(pm, "getApplicationInfo",
                 {"Ljava/lang/String;", "I"}, "Landroid/content/pm/ApplicationInfo;", kPublic,
                 I_GetApplicationInfo);
    AddIntrinsic(pm, "getLaunchIntentForPackage", {"Ljava/lang/String;"},
                 "Landroid/content/Intent;", kPublic,
                 I_GetLaunchIntentForPackage);
    AddIntrinsic(pm, "getInstallSourceInfo", {"Ljava/lang/String;"},
                 "Landroid/content/pm/InstallSourceInfo;", kPublic,
                 I_GetInstallSourceInfo);
    AddIntrinsic(pm, "getPackageArchiveInfo", {"Ljava/lang/String;", "I"},
                 "Landroid/content/pm/PackageInfo;", kPublic,
                 I_GetPackageArchiveInfo);
    added->push_back("method PackageManager.{getPackageInfo,getApplicationInfo,"
                     "getLaunchIntentForPackage,getInstallSourceInfo,"
                     "getPackageArchiveInfo}");
  }
  // android.app.ContextImpl（AOSP：ContextImpl extends Context）
  // runtime-lib 已提供同名 dex 类（VM 自造 base Context）时不再注册内建副本，
  // 否则同名类双重登记；此时方法面由 lib Context -> VmContext 承接。
  VClass* ci = linker->FindClass("Landroid/app/ContextImpl;");
  const bool ci_from_dex = ci != nullptr;
  if (ci == nullptr) ci = make("Landroid/app/ContextImpl;", context, 16);
  if (ci != nullptr && !ci_from_dex) {
    AddIntrinsic(ci, "getPackageManager", {}, "Landroid/content/pm/PackageManager;", kPublic,
                 I_GetPackageManager);
    AddIntrinsic(ci, "getPackageName", {}, "Ljava/lang/String;", kPublic, I_GetPackageName);
    AddIntrinsic(ci, "getApplicationInfo", {}, "Landroid/content/pm/ApplicationInfo;", kPublic,
                 I_GetApplicationInfo);
    added->push_back("method ContextImpl.{getPackageManager,getPackageName,getApplicationInfo}");
  }
  VClass* binder = linker->FindClass("Landroid/os/Binder;");
  if (binder != nullptr) {
    AddIntrinsic(binder, "getCallingUidOrThrow", {}, "I", kPublic | kStatic,
                 I_GetCallingUidOrThrow);
    AddIntrinsic(binder, "getCallingPid", {}, "I", kPublic | kStatic,
                 I_GetCallingPid);
    AddIntrinsic(binder, "getCallingUid", {}, "I", kPublic | kStatic,
                 I_GetCallingUid);
    added->push_back("method Binder.{getCallingPid,getCallingUid,getCallingUidOrThrow}");
  }
  // ActivityThread.getSystemContext()（补到既有 framework 内建类上）
  VClass* at = linker->FindClass("Landroid/app/ActivityThread;");
  if (at != nullptr) {
    AddIntrinsic(at, "getSystemContext", {}, "Landroid/app/ContextImpl;", kPublic,
                 I_GetSystemContext);
    added->push_back("method ActivityThread.getSystemContext()");
  }
  // android.os.Environment.getExternalStorageDirectory()（标准 API：外部存储根）
  VClass* env_cls = make("Landroid/os/Environment;", object, 0);
  if (env_cls != nullptr) {
    // AOSP Environment 公开常量（目录名/MEDIA_* 挂载态；业务码直读静态字段）
    auto add_env_str = [&](const char* name, const char* value) {
      nestvm::runtime::VField f;
      f.declaring = env_cls;
      f.name = name;
      f.type_descriptor = "Ljava/lang/String;";
      f.access_flags = kPublic | kStatic;
      f.offset = static_cast<uint32_t>(env_cls->static_storage.size());
      f.is_static = true;
      env_cls->static_fields.push_back(std::move(f));
      env_cls->static_storage.push_back(Value{});
      env_cls->static_storage.back().ref =
          reinterpret_cast<ObjHeader*>(AllocStr(linker, value));
    };
    add_env_str("MEDIA_MOUNTED", "mounted");
    add_env_str("MEDIA_UNMOUNTED", "unmounted");
    add_env_str("MEDIA_REMOVED", "removed");
    add_env_str("MEDIA_BAD_REMOVAL", "bad_removal");
    add_env_str("MEDIA_CHECKING", "checking");
    add_env_str("DIRECTORY_MUSIC", "Music");
    add_env_str("DIRECTORY_PODCASTS", "Podcasts");
    add_env_str("DIRECTORY_RINGTONES", "Ringtones");
    add_env_str("DIRECTORY_ALARMS", "Alarms");
    add_env_str("DIRECTORY_NOTIFICATIONS", "Notifications");
    add_env_str("DIRECTORY_PICTURES", "Pictures");
    add_env_str("DIRECTORY_MOVIES", "Movies");
    add_env_str("DIRECTORY_DOWNLOADS", "Download");
    add_env_str("DIRECTORY_DCIM", "DCIM");
    add_env_str("DIRECTORY_DOCUMENTS", "Documents");
    AddIntrinsic(env_cls, "getExternalStorageDirectory", {}, "Ljava/io/File;", kStatic,
                 I_GetExternalStorageDir);
    AddIntrinsic(env_cls, "getExternalStoragePublicDirectory", {"Ljava/lang/String;"},
                 "Ljava/io/File;", kStatic, I_GetExternalStoragePublicDirectory);
    added->push_back("field Environment.{DIRECTORY_*,MEDIA_*}");
    AddIntrinsic(env_cls, "getExternalStorageState", {}, "Ljava/lang/String;", kStatic,
                 I_GetExternalStorageState);
    AddIntrinsic(env_cls, "getExternalStorageState", {"Ljava/io/File;"}, "Ljava/lang/String;",
                 kStatic, I_GetExternalStorageStateFile);
    AddIntrinsic(env_cls, "getDataDirectory", {}, "Ljava/io/File;", kStatic, I_GetDataDirectory);
    AddIntrinsic(env_cls, "getDownloadCacheDirectory", {}, "Ljava/io/File;", kStatic,
                 I_GetDownloadCacheDirectory);
    AddIntrinsic(env_cls, "isExternalStorageEmulated", {}, "Z", kStatic,
                 I_IsExternalStorageEmulated);
    AddIntrinsic(env_cls, "isExternalStorageRemovable", {}, "Z", kStatic,
                 I_IsExternalStorageRemovable);
    added->push_back("method Environment.getExternalStorageDirectory()");
    added->push_back("method Environment.{getExternalStorageState,getDataDirectory,"
                     "getDownloadCacheDirectory,isExternalStorage*}");
  }
  // android.os.StatFs（存储统计投影；CloudID 设备信息采集链 new StatFs(path)）
  VClass* statfs_cls = make("Landroid/os/StatFs;", object, 40);
  if (statfs_cls != nullptr) {
    AddField(statfs_cls, "path", "Ljava/lang/String;", 0);
    AddField(statfs_cls, "blockCount", "J", 8);
    AddField(statfs_cls, "blockSize", "J", 16);
    AddField(statfs_cls, "availBlocks", "J", 24);
    AddField(statfs_cls, "freeBlocks", "J", 32);
    AddIntrinsic(statfs_cls, "<init>", {"Ljava/lang/String;"}, "V", kPublic, I_StatFsInit);
    AddIntrinsic(statfs_cls, "restat", {"Ljava/lang/String;"}, "V", kPublic, I_StatFsInit);
    AddIntrinsic(statfs_cls, "getBlockCount", {}, "I", kPublic, I_StatFsBlockCount);
    AddIntrinsic(statfs_cls, "getBlockCountLong", {}, "J", kPublic, I_StatFsBlockCountLong);
    AddIntrinsic(statfs_cls, "getBlockSize", {}, "I", kPublic, I_StatFsBlockSize);
    AddIntrinsic(statfs_cls, "getBlockSizeLong", {}, "J", kPublic, I_StatFsBlockSizeLong);
    AddIntrinsic(statfs_cls, "getAvailableBlocks", {}, "I", kPublic, I_StatFsAvailableBlocks);
    AddIntrinsic(statfs_cls, "getAvailableBlocksLong", {}, "J", kPublic,
                 I_StatFsAvailableBlocksLong);
    AddIntrinsic(statfs_cls, "getFreeBlocks", {}, "I", kPublic, I_StatFsFreeBlocks);
    AddIntrinsic(statfs_cls, "getFreeBlocksLong", {}, "J", kPublic, I_StatFsFreeBlocksLong);
    AddIntrinsic(statfs_cls, "getTotalBytes", {}, "J", kPublic, I_StatFsTotalBytes);
    AddIntrinsic(statfs_cls, "getAvailableBytes", {}, "J", kPublic, I_StatFsAvailableBytes);
    AddIntrinsic(statfs_cls, "getFreeBytes", {}, "J", kPublic, I_StatFsFreeBytes);
    added->push_back("class android.os.StatFs");
  }
  // java.lang.Void（TYPE = void 原始类镜像；jre-excluded VM 内建面，
  // runtime.dex 未含——guest 反射常用 Void.TYPE）
  {
    VClass* void_cls = make("Ljava/lang/Void;", object, 0);
    VClass* pv = linker->PrimitiveClass('V');
    if (pv != nullptr && pv->klass == nullptr && class_mirror != nullptr) {
      pv->klass = class_mirror;  // 镜像面：guest invoke-virtual on mirror
    }
    if (void_cls != nullptr && pv != nullptr) {
      nestvm::runtime::VField f;
      f.declaring = void_cls;
      f.name = "TYPE";
      f.type_descriptor = "Ljava/lang/Class;";
      f.access_flags = kPublic | kStatic;
      f.offset = 0;
      f.is_static = true;
      void_cls->static_fields.push_back(std::move(f));
      void_cls->static_storage.assign(1, Value{});
      void_cls->static_storage[0].ref = reinterpret_cast<ObjHeader*>(pv);
      added->push_back("class java.lang.Void + static TYPE = void class mirror");
    }
  }

  // android.content.pm.ServiceInfo（getServiceInfo 值投影面；manifest <service>
  // 全字段 + <meta-data> 投影——AGC ServiceDiscovery 消费面同型）。
  // 注册表：组件类名（dot）-> ServiceInfo；getServiceInfo(ComponentName,int) 查询。
  // AOSP：无主抛 PackageManager$NameNotFoundException（AGC 等调用方按此语义捕获）。
  {
    std::map<std::string, VObject*> service_registry;
    VClass* si_cls = make("Landroid/content/pm/ServiceInfo;", object, 48);
    if (si_cls != nullptr) {
      AddField(si_cls, "name", "Ljava/lang/String;", 0);
      AddField(si_cls, "packageName", "Ljava/lang/String;", 8);
      AddField(si_cls, "metaData", "Landroid/os/Bundle;", 16);
      AddField(si_cls, "permission", "Ljava/lang/String;", 24);
      AddField(si_cls, "processName", "Ljava/lang/String;", 32);
      AddField(si_cls, "exported", "Z", 40);
      added->push_back("field ServiceInfo.{name,packageName,metaData,permission,processName,"
                       "exported}");
    // 把被原生补全覆盖的既有 framework 类中、补全类尚未声明的字段补回：
    // 静态常量沿用原静态槽值；实例字段追加在补全类布局之后（8 字节槽）。
    // 方法体按字段名动态解析，不依赖旧偏移；原生补全自己的硬编码字段偏移不变。
    for (auto& rep : replaced_classes) {
      VClass* nk = rep.first;
      VClass* ok = rep.second;
      auto has_instance = [](VClass* k, const std::string& name) {
        for (VClass* c = k; c != nullptr; c = c->super_class) {
          for (const auto& f : c->instance_fields) {
            if (f.name == name) return true;
          }
        }
        return false;
      };
      auto has_static = [](VClass* k, const std::string& name) {
        for (VClass* c = k; c != nullptr; c = c->super_class) {
          for (const auto& f : c->static_fields) {
            if (f.name == name) return true;
          }
        }
        return false;
      };
      for (const auto& of : ok->static_fields) {
        if (has_static(nk, of.name)) continue;
        nestvm::runtime::VField nf = of;
        nf.declaring = nk;
        nf.offset = static_cast<uint32_t>(nk->static_storage.size());
        nk->static_fields.push_back(nf);
        Value v{};
        if (of.offset < ok->static_storage.size()) v = ok->static_storage[of.offset];
        nk->static_storage.push_back(v);
      }
      for (const auto& of : ok->instance_fields) {
        if (has_instance(nk, of.name)) continue;
        uint32_t rel = nk->object_size > sizeof(ObjHeader)
                           ? nk->object_size - static_cast<uint32_t>(sizeof(ObjHeader))
                           : 0;
        rel = (rel + 7u) & ~7u;
        nestvm::runtime::VField nf = of;
        nf.declaring = nk;
        nf.offset = rel;
        nk->instance_fields.push_back(nf);
        nk->object_size = static_cast<uint32_t>(sizeof(ObjHeader)) + rel + 8;
      }
    }
      auto expand_name = [](const std::string& pkg, const std::string& n) {
        if (n.empty()) return n;
        if (n[0] == '.') return pkg + n;
        if (n.find('.') == std::string::npos) return pkg + "." + n;
        return n;
      };
      for (const auto& se : mi.services) {
        VObject* info = linker->AllocObject(si_cls);
        if (info == nullptr) continue;
        // 字段区清零（AllocObject 不保证清零；条件写槽外必须零值=合法 null ref）
        std::memset(info->field_data(), 0,
                    si_cls->object_size > sizeof(ObjHeader)
                        ? si_cls->object_size - sizeof(ObjHeader) : 0);
        std::string full = expand_name(package_name, se.name);
        SetRef(info, 0, reinterpret_cast<ObjHeader*>(AllocStr(linker, full)));
        SetRef(info, 8, reinterpret_cast<ObjHeader*>(AllocStr(linker, package_name)));
        if (!se.meta_data.empty()) {
          VObject* meta = nestvm::framework::AssembleMetaBundle(state, se.meta_data);
          SetRef(info, 16, reinterpret_cast<ObjHeader*>(meta));
        }
        if (!se.permission.empty()) {
          SetRef(info, 24, reinterpret_cast<ObjHeader*>(AllocStr(linker, se.permission)));
        }
        std::string proc =
            se.process_name.empty() ? package_name
            : (se.process_name[0] == ':' ? package_name + se.process_name : se.process_name);
        SetRef(info, 32, reinterpret_cast<ObjHeader*>(AllocStr(linker, proc)));
        uint64_t slot = se.exported ? 1 : 0;
        std::memcpy(info->field_data() + 40, &slot, sizeof(slot));
        service_registry[full] = info;
        SemfaceStateFor(state).service_filters[full] = se.intent_filters;
      }
    }
    // GC 保活：注册表对象钉在 ServiceInfo 静态槽（gc.cc 扫 static_storage；
    // 原生 std::map 节点不在 GC 视野——不钉 = 回收后悬挂读 = dirty reference）。
    if (si_cls != nullptr && !service_registry.empty()) {
      VClass* obj_arr = linker->FindArrayClass(linker->FindClass("Ljava/lang/Object;"));
      VArray* pinned = obj_arr != nullptr
                          ? linker->AllocArray(obj_arr, static_cast<int32_t>(service_registry.size()))
                          : nullptr;
      if (pinned != nullptr) {
        int32_t i = 0;
        for (const auto& kv : service_registry) {
          ObjHeader* ref = reinterpret_cast<ObjHeader*>(kv.second);
          std::memcpy(pinned->data() + static_cast<size_t>(i) * 8, &ref, sizeof(ref));
          i++;
        }
        nestvm::runtime::VField f;
        f.declaring = si_cls;
        f.name = "sPinnedRegistry";
        f.type_descriptor = "[Ljava/lang/Object;";
        f.access_flags = kPublic | kStatic;
        f.offset = 0;
        f.is_static = true;
        size_t slot = si_cls->static_fields.size();
        si_cls->static_fields.push_back(std::move(f));
        if (si_cls->static_storage.size() <= slot) si_cls->static_storage.resize(slot + 1);
        si_cls->static_storage[slot].ref = reinterpret_cast<ObjHeader*>(pinned);
      }
    }
    // getServiceInfo(ComponentName,int)：mClass 查询（dot 名）；无主抛
    // NameNotFoundException（AOSP 同口径）。
    s_service_registry = std::move(service_registry);
    VClass* pm2 = linker->FindClass("Landroid/content/pm/PackageManager;");
    if (pm2 != nullptr) {
      AddIntrinsic(pm2, "getServiceInfo",
                   {"Landroid/content/ComponentName;", "I"}, "Landroid/content/pm/ServiceInfo;",
                   kPublic,
                   [](VMState& st, VObject*, const Value* a, size_t na, bool* ok) -> Value {
                     Value r{};
                     if (na < 1 || a[0].ref == nullptr) {
                       st.ThrowNew("Ljava/lang/NullPointerException;", "component");
                       *ok = false;
                       return r;
                     }
                     VObject* cn = reinterpret_cast<VObject*>(a[0].ref);
                     ObjHeader* cls_ref = nullptr;
                     for (VClass* k = cn->klass; k != nullptr && cls_ref == nullptr;
                          k = k->super_class) {
                       for (auto& f : k->instance_fields) {
                         if (f.name == "mClass") {
                           std::memcpy(&cls_ref, cn->field_data() + f.offset, sizeof(cls_ref));
                           break;
                         }
                       }
                     }
                     std::string cls_name;
                     if (cls_ref != nullptr) {
                       cls_name = reinterpret_cast<VString*>(cls_ref)->ToModifiedUtf8();
                     }
                     SemfaceSessionState& sf = SemfaceStateFor(st);
                     auto it = sf.service_registry.find(cls_name);
                     if (it != sf.service_registry.end()) {
                       r.ref = it->second;
                       *ok = true;
                       return r;
                     }
                     st.ThrowNew("Landroid/content/pm/PackageManager$NameNotFoundException;",
                                 cls_name);
                     *ok = false;
                     return r;
                   });
      added->push_back("method PackageManager.getServiceInfo(ComponentName,int)");
    }
  }

  // android.content.pm.ActivityInfo（getActivityInfo 值投影面；manifest
  // <activity>/<activity-alias> 全字段 + <meta-data>——androidx 兼容初始化/
  // 壳组件查询链；类由 framework_builtins 注册，此处只做值装配）。
  {
    using CV = nestvm::runtime::VObject;
    std::map<std::string, CV*> activity_registry;
    VClass* acls = linker->FindClass("Landroid/content/pm/ActivityInfo;");
    if (acls != nullptr) {
      auto expand_name = [](const std::string& pkg, const std::string& n) {
        if (n.empty()) return n;
        if (n[0] == '.') return pkg + n;
        if (n.find('.') == std::string::npos) return pkg + "." + n;
        return n;
      };
      auto act_field_off = [](VClass* k, const char* name) -> int {
        for (VClass* c = k; c != nullptr; c = c->super_class) {
          for (const auto& f : c->instance_fields) {
            if (f.name == name) return static_cast<int>(f.offset);
          }
        }
        return -1;
      };
      for (const auto& ae : mi.activities) {
        CV* info = linker->AllocObject(acls);
        if (info == nullptr) continue;
        std::memset(info->field_data(), 0, acls->object_size - sizeof(nestvm::runtime::ObjHeader));
        auto set_ref = [&](const char* field, ObjHeader* obj) {
          const int off = act_field_off(acls, field);
          if (off >= 0 && obj != nullptr) SetRef(info, off, obj);
        };
        auto set_int = [&](const char* field, int32_t v) {
          const int off = act_field_off(acls, field);
          if (off >= 0) {
            uint64_t slot = static_cast<uint64_t>(static_cast<uint32_t>(v));
            std::memcpy(info->field_data() + off, &slot, sizeof(slot));
          }
        };
        std::string full = expand_name(package_name, ae.name);
        set_ref("name", reinterpret_cast<ObjHeader*>(AllocStr(linker, full)));
        set_ref("packageName", reinterpret_cast<ObjHeader*>(AllocStr(linker, package_name)));
        if (!ae.meta_data.empty()) {
          VObject* meta = nestvm::framework::AssembleMetaBundle(state, ae.meta_data);
          set_ref("metaData", reinterpret_cast<ObjHeader*>(meta));
        }
        std::string proc =
            ae.process_name.empty() ? package_name
            : (ae.process_name[0] == ':' ? package_name + ae.process_name : ae.process_name);
        set_ref("processName", reinterpret_cast<ObjHeader*>(AllocStr(linker, proc)));
        set_int("exported", ae.exported ? 1 : 0);
        set_int("enabled", ae.enabled ? 1 : 0);
        set_int("theme", ae.theme);
        set_int("launchMode", ae.launch_mode);
        set_int("configChanges", ae.config_changes);
        // AOSP ActivityInfo.loadLabel：activity 自有 android:label（字面量或资源引用）
        // 优先于应用 label；未声明这两项时由 ApplicationInfo 回落。
        set_int("labelRes", ae.label_res);
        if (!ae.label.empty()) {
          set_ref("nonLocalizedLabel",
                  reinterpret_cast<ObjHeader*>(AllocStr(linker, ae.label)));
        }
        // parentActivityName（NavUtils.getParentActivityName 消费面；缺省 null）
        if (!ae.parent_name.empty()) {
          set_ref("parentActivityName", reinterpret_cast<ObjHeader*>(
                               AllocStr(linker, expand_name(package_name, ae.parent_name))));
        }
        // activity-alias：targetActivity 指向目标 Activity 全名（AOSP 语义）
        if (!ae.target_name.empty()) {
          set_ref("targetActivity", reinterpret_cast<ObjHeader*>(
                               AllocStr(linker, expand_name(package_name, ae.target_name))));
        }
        if (!ae.intent_filters.empty()) {
          SemfaceStateFor(state).activity_filters[full] = ae.intent_filters;
        }
        activity_registry[full] = info;
      }
      // GC 保活：注册表钉在 ActivityInfo 静态槽（同 ServiceInfo 口径）
      if (!activity_registry.empty()) {
        VClass* obj_arr = linker->FindArrayClass(linker->FindClass("Ljava/lang/Object;"));
        VArray* pinned =
            obj_arr != nullptr
                ? linker->AllocArray(obj_arr, static_cast<int32_t>(activity_registry.size()))
                : nullptr;
        if (pinned != nullptr) {
          int32_t i = 0;
          for (const auto& kv : activity_registry) {
            ObjHeader* ref = reinterpret_cast<ObjHeader*>(kv.second);
            std::memcpy(pinned->data() + static_cast<size_t>(i) * 8, &ref, sizeof(ref));
            i++;
          }
          nestvm::runtime::VField f;
          f.declaring = acls;
          f.name = "sPinnedRegistry";
          f.type_descriptor = "[Ljava/lang/Object;";
          f.access_flags = kPublic | kStatic;
          f.offset = 0;
          f.is_static = true;
          size_t slot = acls->static_fields.size();
          acls->static_fields.push_back(std::move(f));
          if (acls->static_storage.size() <= slot) acls->static_storage.resize(slot + 1);
          acls->static_storage[slot].ref = reinterpret_cast<ObjHeader*>(pinned);
        }
      }
      added->push_back("value ActivityInfo registry (" +
                       std::to_string(activity_registry.size()) + " activities)");
    }
    // getActivityInfo(ComponentName,int)：无主抛 NameNotFoundException（AOSP 同口径）
    s_activity_registry = std::move(activity_registry);
    auto launcher = s_activity_registry.find(mi.launcher_activity);
    s_launcher_activity =
        launcher != s_activity_registry.end() ? launcher->second : nullptr;
#if defined(__ANDROID__)
    // 诊断（临时）：manifest activity 注册表快照（MainActivity onCreate 自查询面归因）。
    __android_log_print(ANDROID_LOG_INFO, "NestVmPm", "activity registry=%zu",
                        s_activity_registry.size());
    {
      size_t n = 0;
      for (const auto& kv : s_activity_registry) {
        if (n++ >= 40) break;
        __android_log_print(ANDROID_LOG_INFO, "NestVmPm", "  act %s", kv.first.c_str());
      }
    }
#endif
    VClass* pm3 = linker->FindClass("Landroid/content/pm/PackageManager;");
    if (pm3 != nullptr) {
      AddIntrinsic(pm3, "getActivityInfo",
                   {"Landroid/content/ComponentName;", "I"},
                   "Landroid/content/pm/ActivityInfo;", kPublic,
                   [](VMState& st, VObject*, const Value* a, size_t na, bool* ok) -> Value {
                     Value r{};
                     if (na < 1 || a[0].ref == nullptr) {
                       st.ThrowNew("Ljava/lang/NullPointerException;", "component");
                       *ok = false;
                       return r;
                     }
                     VObject* cn = reinterpret_cast<VObject*>(a[0].ref);
                     std::string cls_name;
                     for (VClass* k = cn->klass; k != nullptr && cls_name.empty();
                          k = k->super_class) {
                       for (auto& f : k->instance_fields) {
                         if (f.name == "mClass") {
                           ObjHeader* s = nullptr;
                           std::memcpy(&s, cn->field_data() + f.offset, sizeof(s));
                           if (s != nullptr) {
                             cls_name = reinterpret_cast<VString*>(s)->ToModifiedUtf8();
                           }
                           break;
                         }
                       }
                     }
                     SemfaceSessionState& sf = SemfaceStateFor(st);
                     auto it = sf.activity_registry.find(cls_name);
                     if (it != sf.activity_registry.end()) {
                       r.ref = it->second;
                       *ok = true;
                       return r;
                     }
#if defined(__ANDROID__)
                     __android_log_print(ANDROID_LOG_INFO, "NestVmPm",
                                         "getActivityInfo miss cls=%s registry=%zu",
                                         cls_name.c_str(), sf.activity_registry.size());
#endif
                     st.ThrowNew("Landroid/content/pm/PackageManager$NameNotFoundException;",
                                 "Unable to find explicit activity class {" + cls_name + "}");
                     *ok = false;
                     return r;
                   });
      added->push_back("method PackageManager.getActivityInfo(ComponentName,int)");
    }
  }

  // 单例装配（真实布局：考卷 APK 即安装 APK；files 布局即宿主数据目录）
  if (ai == nullptr || pi == nullptr || pm == nullptr || ci == nullptr) return;
  ExamDeviceContext* ctx = CurrentExam();
  if (ctx == nullptr) return;
  ctx->application_info = linker->AllocObject(ai);
  ctx->package_info = linker->AllocObject(pi);
  // 字段区清零（AllocObject 不保证清零；未写槽必须零值 = 合法 null/0）
  if (ctx->application_info != nullptr) {
    std::memset(ctx->application_info->field_data(), 0,
                ai->object_size > sizeof(ObjHeader)
                    ? ai->object_size - sizeof(ObjHeader) : 0);
  }
  if (ctx->package_info != nullptr) {
    std::memset(ctx->package_info->field_data(), 0,
                pi->object_size > sizeof(ObjHeader)
                    ? pi->object_size - sizeof(ObjHeader) : 0);
  }
  ctx->package_manager = linker->AllocObject(pm);
  ctx->system_context = linker->AllocObject(ci);
  // ExamDeviceContext is a native-side singleton table; GC cannot see its
  // VObject fields (conservative scan only recognizes heap starts). Pin every
  // guest singleton here so a guest System.gc()/allocation GC cannot reclaim
  // PackageInfo/ApplicationInfo/PackageManager and reuse their memory for
  // strings (observed as dirty reference 0x31/0x32 and BufferedReader casts).
  if (state.heap != nullptr) {
    if (ctx->application_info != nullptr) state.heap->Pin(ctx->application_info);
    if (ctx->package_info != nullptr) state.heap->Pin(ctx->package_info);
    if (ctx->package_manager != nullptr) state.heap->Pin(ctx->package_manager);
    if (ctx->system_context != nullptr) state.heap->Pin(ctx->system_context);
  }
  // Context 服务桥（AOSP 同 PM 全 Context 可得）：Context.getPackageManager()
  // 基础面全局单例落点（ContextImpl 覆写仍虚分发优先）。ApplicationInfo 同口径。
  nestvm::runtime::SetContextPackageManager(ctx->package_manager);
  nestvm::runtime::SetContextApplicationInfo(ctx->application_info);
  if (VClass* webview = linker->FindClass("Landroid/webkit/WebView;")) {
    for (const auto& field : webview->static_fields) {
      if (field.name == "sCurrentPackageInfo" &&
          field.offset < webview->static_storage.size()) {
        webview->static_storage[field.offset].ref =
            reinterpret_cast<ObjHeader*>(ctx->package_info);
        break;
      }
    }
    AddIntrinsic(webview, "getCurrentWebViewPackage", {},
                 "Landroid/content/pm/PackageInfo;", kPublic | kStatic,
                 I_GetCurrentWebViewPackage);
  }
  // ActivityInfo.applicationInfo（ComponentInfo@48）= 同源单例（AOSP
  // ComponentInfo.applicationInfo 恒非空；getActivityInfo 消费方直接取用）
  for (auto& kv : s_activity_registry) {
    VClass* k = kv.second->klass;
    for (VClass* c = k; c != nullptr; c = c->super_class) {
      bool done = false;
      for (const auto& f : c->instance_fields) {
        if (f.name == "applicationInfo") {
          SetRef(kv.second, f.offset, reinterpret_cast<ObjHeader*>(ctx->application_info));
          done = true;
          break;
        }
      }
      if (done) break;
    }
  }
  added->push_back("value Context.{getPackageManager,getApplicationInfo}() = system singletons");
  {
    // Context.getResources() = app 资源表（docs 20 章 Resources 面；考卷 APK 的
    // resources.arsc 资源表——FileProvider meta-data 消费链取用）
    nestvm::runtime::VObject* app_res =
        nestvm::runtime::AllocResources(state, source_dir, package_name);
    if (app_res != nullptr) {
      nestvm::runtime::SetContextResources(app_res);
      added->push_back("value Context.getResources() = Resources(" + source_dir + ")");
    }
  }
  ctx->package_name_str = AllocStr(linker, package_name);
  if (state.heap != nullptr && ctx->package_name_str != nullptr) {
    state.heap->Pin(ctx->package_name_str);
  }
  if (ctx->application_info == nullptr || ctx->package_info == nullptr) return;
  const std::string virtual_data_dir = "/data/user/0/" + package_name;
  const std::string virtual_de_dir = "/data/user_de/0/" + package_name;
  const std::string virtual_apk = "/data/app/" + package_name + "/base.apk";
  const std::string virtual_lib_dir = "/data/app/" + package_name + "/lib/arm64";
  const int32_t virtual_uid = state.guest.services.vm_uid != 0
                                  ? state.guest.services.vm_uid
                                  : static_cast<int32_t>(nestvm::runtime::GetContextProcessUid());
  SetRef(ctx->application_info, 0, reinterpret_cast<ObjHeader*>(AllocStr(linker, package_name)));
  SetRef(ctx->application_info, 8, reinterpret_cast<ObjHeader*>(AllocStr(linker, virtual_apk)));
  SetRef(ctx->application_info, 16, reinterpret_cast<ObjHeader*>(AllocStr(linker, virtual_apk)));
  // AOSP guest-visible data dirs are virtual Android paths; file I/O maps them
  // back to the host session data root in VmPathToHost().
  SetRef(ctx->application_info, 24,
         reinterpret_cast<ObjHeader*>(AllocStr(linker, virtual_data_dir)));
  SetRef(ctx->application_info, 32,
         reinterpret_cast<ObjHeader*>(AllocStr(linker, virtual_lib_dir)));
  auto set_app_info_str = [&](const char* field_name, const std::string& value) {
    if (value.empty()) return;
    for (VClass* c = ctx->application_info->klass; c != nullptr; c = c->super_class) {
      for (const auto& f : c->instance_fields) {
        if (f.name == field_name) {
          SetRef(ctx->application_info, f.offset,
                 reinterpret_cast<ObjHeader*>(AllocStr(linker, value)));
          return;
        }
      }
    }
  };
  // @hide 但真实框架存在的 ABI/库路径字段（Tinker/SoLoader 反射读取）：
  // 字段本身由 runtime-lib ApplicationInfo 提供并在 Complete 收尾时补入本类。
  set_app_info_str("primaryCpuAbi", "arm64-v8a");
  set_app_info_str("nativeLibraryRootDir", virtual_lib_dir);
  {
    // targetSdkVersion = manifest 真实 targetSdk（虚拟身份如实投影）
    uint64_t tslot = static_cast<uint64_t>(static_cast<uint32_t>(target_sdk));
    std::memcpy(ctx->application_info->field_data() + 40, &tslot, sizeof(tslot));
    added->push_back("value ApplicationInfo.targetSdkVersion = " + std::to_string(target_sdk));
    uint64_t mslot = static_cast<uint64_t>(static_cast<uint32_t>(mi.min_sdk));
    std::memcpy(ctx->application_info->field_data() + 64, &mslot, sizeof(mslot));
    added->push_back("value ApplicationInfo.minSdkVersion = " + std::to_string(mi.min_sdk));
    uint64_t uslot = static_cast<uint64_t>(static_cast<uint32_t>(
        virtual_uid != 0 ? virtual_uid : 10000));
    std::memcpy(ctx->application_info->field_data() + 72, &uslot, sizeof(uslot));
  }
  {
    // ApplicationInfo.flags = manifest 投影位（AOSP ApplicationInfo.FLAG_* 同值；
    // 用户安装考卷非系统包：FLAG_SYSTEM 不置位；其余安装态位不伪造）：
    // hasCode -> FLAG_HAS_CODE、debuggable -> FLAG_DEBUGGABLE、
    // largeHeap -> FLAG_LARGE_HEAP（AOSP parseBaseApplication 同口径）
    constexpr uint32_t kFlagDebuggable = 0x2;
    constexpr uint32_t kFlagHasCode = 0x4;
    constexpr uint32_t kFlagLargeHeap = 0x1000000;
    uint64_t flags = 0;
    if (mi.has_code) flags |= kFlagHasCode;
    if (mi.debuggable) flags |= kFlagDebuggable;
    if (mi.large_heap) flags |= kFlagLargeHeap;
    std::memcpy(ctx->application_info->field_data() + 56, &flags, sizeof(flags));
    char fbuf[32];
    std::snprintf(fbuf, sizeof(fbuf), "0x%llx", static_cast<unsigned long long>(flags));
    added->push_back(std::string("value ApplicationInfo.flags = ") + fbuf +
                     " (hasCode=" + std::to_string(mi.has_code ? 1 : 0) +
                     ", debuggable=" + std::to_string(mi.debuggable ? 1 : 0) +
                     ", largeHeap=" + std::to_string(mi.large_heap ? 1 : 0) + ")");
  }
  {
    // ApplicationInfo.labelRes / nonLocalizedLabel = manifest <application
    // android:label> 投影（AOSP PackageItemInfo 语义）。应用身份面必须如实
    // 投影资源 id：调用方按 labelRes 调 Resources.getString(labelRes) 取标签，
    // 缺投影时读到 0 会触发 Resources$NotFoundException 中断初始化链。
    uint64_t lres = static_cast<uint64_t>(static_cast<uint32_t>(mi.application_label_res));
    std::memcpy(ctx->application_info->field_data() + 80, &lres, sizeof(lres));
    if (!mi.application_label.empty()) {
      SetRef(ctx->application_info, 144,
             reinterpret_cast<ObjHeader*>(AllocStr(linker, mi.application_label)));
    }
    char lbuf[32];
    std::snprintf(lbuf, sizeof(lbuf), "0x%08x", mi.application_label_res);
    added->push_back(std::string("value ApplicationInfo.labelRes = ") + lbuf);
    if (!mi.application_description.empty()) {
      SetRef(ctx->application_info, 152,
             reinterpret_cast<ObjHeader*>(AllocStr(linker, mi.application_description)));
    }
    // icon/logo/banner/theme/descriptionRes 等 manifest 引用投影。
    auto putInt = [&](uint32_t off, int32_t v) {
      uint64_t slot = static_cast<uint64_t>(static_cast<uint32_t>(v));
      std::memcpy(ctx->application_info->field_data() + off, &slot, sizeof(slot));
    };
    putInt(168, mi.application_icon);
    putInt(176, mi.application_logo);
    putInt(184, mi.application_banner);
    putInt(192, mi.application_theme);
    putInt(200, mi.application_description_res);
    // PackageItemInfo.name / ApplicationInfo.className = <application android:name>。
    if (!mi.application_class.empty()) {
      std::string app_cls = mi.application_class;
      if (app_cls[0] == '.') app_cls = package_name + app_cls;
      ObjHeader* app_cls_ref = reinterpret_cast<ObjHeader*>(AllocStr(linker, app_cls));
      SetRef(ctx->application_info, 160, app_cls_ref);
      SetRef(ctx->application_info, 208, app_cls_ref);
    }
  }
  {
    // metaData 真值 = <meta-data> AXML 投影（AOSP parseMetaData 同型：typed
    // value 分型入 Bundle）；无 <meta-data> = null（AOSP 同口径）
    VObject* bundle = nestvm::framework::AssembleMetaBundle(state, mi.application_meta_data);
    if (bundle != nullptr) {
      SetRef(ctx->application_info, 48, reinterpret_cast<ObjHeader*>(bundle));
      added->push_back("value ApplicationInfo.metaData = Bundle(" +
                       std::to_string(mi.application_meta_data.size()) + " entries)");
    } else if (!mi.application_meta_data.empty()) {
      added->push_back("value ApplicationInfo.metaData = null (Bundle assembly failed)");
    } else {
      added->push_back("value ApplicationInfo.metaData = null (no <meta-data>)");
    }
  }
  SetRef(ctx->package_info, 0, reinterpret_cast<ObjHeader*>(AllocStr(linker, package_name)));
  SetRef(ctx->package_info, 8, reinterpret_cast<ObjHeader*>(ctx->application_info));
  {
    // processName: manifest android:process 优先；相对进程名以 ':' 开头补包名前缀，
    // 否则默认主进程名 = packageName（AOSP LoadedApk 语义）。
    std::string process = mi.application_process_name;
    if (process.empty()) process = package_name;
    else if (process[0] == ':') process = package_name + process;
    SetRef(ctx->application_info, 120,
           reinterpret_cast<ObjHeader*>(AllocStr(linker, process)));
    *reinterpret_cast<uint64_t*>(ctx->application_info->field_data() + 128) =
        mi.application_enabled ? 1 : 0;
  }
  SetRef(ctx->application_info, 136,
         reinterpret_cast<ObjHeader*>(AllocStr(linker, virtual_de_dir)));
  {
    // PackageInfo.{firstInstallTime,lastUpdateTime} = APK 文件 mtime（毫秒；
    // 文件不可达 = 0）。CloudID/设备信息链按安装时间排序/去重消费。
    struct stat st {};
    int64_t mtime_ms = 0;
    if (::stat(source_dir.c_str(), &st) == 0) {
      mtime_ms = static_cast<int64_t>(st.st_mtime) * 1000;
    }
    std::memcpy(ctx->package_info->field_data() + 48, &mtime_ms, sizeof(mtime_ms));
    std::memcpy(ctx->package_info->field_data() + 56, &mtime_ms, sizeof(mtime_ms));
    added->push_back("value PackageInfo.{firstInstallTime,lastUpdateTime} = " +
                     std::to_string(mtime_ms));
  }
  {
    // PackageInfo.requestedPermissions = manifest 声明序快照。
    VClass* str_cls = linker->FindClass("Ljava/lang/String;");
    VClass* arr_cls = str_cls != nullptr ? linker->FindArrayClass(str_cls) : nullptr;
    VArray* arr =
        arr_cls != nullptr
            ? linker->AllocArray(
                  arr_cls, static_cast<int32_t>(mi.requested_permissions.size()))
            : nullptr;
    if (arr != nullptr) {
      for (size_t index = 0; index < mi.requested_permissions.size(); ++index) {
        const std::string& permission = mi.requested_permissions[index];
        VString* string = linker->AllocString(
            std::u16string(permission.begin(), permission.end()));
        ObjHeader* ref = reinterpret_cast<ObjHeader*>(string);
        std::memcpy(arr->data() + index * sizeof(ref), &ref, sizeof(ref));
      }
      SetRef(ctx->package_info, 40, reinterpret_cast<ObjHeader*>(arr));
    }
  }
  // PackageInfo.providers 保持 null（AOSP：未带 GET_PROVIDERS 位即 null）。
  {
    // PackageInfo.versionCode/versionName = manifest 真值（zonfig 请求构造链引用）
    nestvm::framework::ProjectPackageInfo(state, ctx->package_info, mi);
    added->push_back("value PackageInfo.versionCode = " + std::to_string(mi.version_code) +
                     ", versionName = " + (mi.version_name.empty() ? "(null)" : mi.version_name));
  }

  // PackageInfo.signatures = [Signature(真实 APK 签名块证书)]（包检查语义：考卷即
  // 真实 APK，签名证书为该包自身签名——虚拟身份如实投影，非伪造）
  if (sig_cls != nullptr) {
    std::vector<uint8_t> cert;
    std::string cerr;
    if (ExtractApkSigningCert(source_dir, &cert, &cerr) && !cert.empty()) {
      VObject* sig_obj = linker->AllocObject(sig_cls);
      VClass* byte_cls = linker->PrimitiveClass('B');
      VClass* barr_cls = byte_cls != nullptr ? linker->FindArrayClass(byte_cls) : nullptr;
      VArray* cert_arr =
          barr_cls != nullptr ? linker->AllocArray(barr_cls, static_cast<int32_t>(cert.size()))
                              : nullptr;
      if (sig_obj != nullptr && cert_arr != nullptr) {
        for (size_t i = 0; i < cert.size(); i++) {
          cert_arr->store_raw(static_cast<int32_t>(i), cert[i]);
        }
        SetRef(sig_obj, 0, reinterpret_cast<ObjHeader*>(cert_arr));
        VClass* sarr_cls = linker->FindArrayClass(sig_cls);
        VArray* sigs = sarr_cls != nullptr ? linker->AllocArray(sarr_cls, 1) : nullptr;
        if (sigs != nullptr) {
          uint64_t slot = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(sig_obj));
          std::memcpy(sigs->data(), &slot, 8);
          SetRef(ctx->package_info, 16, reinterpret_cast<ObjHeader*>(sigs));
          if (signing_info != nullptr) {
            VObject* info = linker->AllocObject(signing_info);
            if (info != nullptr) {
              SetRef(info, 0, reinterpret_cast<ObjHeader*>(sigs));
              SetRef(ctx->package_info, 72, reinterpret_cast<ObjHeader*>(info));
            }
          }
          added->push_back("value PackageInfo.signatures = [Signature(real APK cert, " +
                           std::to_string(cert.size()) + " bytes DER)]");
        }
      }
    } else {
      added->push_back("signatures: cert extract failed: " + cerr);
    }
  }

  // java.io.File 实例（guest 类，runtime.dex）：外部存储根，真实设备路径。
  // 经 guest <init>(String) 构造（resolvePath 语义）；失败回落直写 path 字段。
  VClass* file_cls = linker->FindClass("Ljava/io/File;");
  if (file_cls != nullptr) {
    VObject* file = linker->AllocObject(file_cls);
    bool built = false;
    if (file != nullptr) {
      nestvm::runtime::VMethod* ctor = nullptr;
      for (auto& m : file_cls->direct_methods) {
        if (m.name == "<init>" && m.param_types.size() == 1 &&
            m.param_types[0] == "Ljava/lang/String;") {
          ctor = &m;
          break;
        }
      }
      if (ctor != nullptr) {
        Value args[2] = {};
        args[0].ref = file;
        args[1].ref = reinterpret_cast<ObjHeader*>(AllocStr(linker, "/storage/emulated/0"));
        Value ret{};
        built = nestvm::runtime::InvokeMethod(state, ctor, args, 2, &ret) &&
                !state.HasPendingException();
        state.ClearException();
      }
      if (!built) {
        for (const auto& f : file_cls->instance_fields) {
          if (f.name == "path") {
            SetRef(file, f.offset, reinterpret_cast<ObjHeader*>(AllocStr(linker, "/storage/emulated/0")));
            built = true;
            break;
          }
        }
      }
    }
    if (built) {
      ctx->external_storage = file;
      if (state.heap != nullptr) state.heap->Pin(file);
      added->push_back("value Environment.getExternalStorageDirectory() = File(/storage/emulated/0)");
    }
    // 外部存储根（getExternal*Dirs 基；Environment 单例同源）
    nestvm::runtime::SetContextExternalRoot("/storage/emulated/0");
    added->push_back("value Context external root = /storage/emulated/0");
  }

}

}  // namespace semface

bool ResolveServiceComponentInfo(nestvm::runtime::VMState& state,
                                 nestvm::runtime::ObjHeader* intent,
                                 std::string* package_name,
                                 std::string* class_name) {
  return semface::ResolveServiceComponentInfo(
      state, reinterpret_cast<nestvm::runtime::VObject*>(intent), package_name,
      class_name);
}

// 实例字段按名取（超类链回溯；会话 loop 取 Activity.mContentView）。
nestvm::runtime::VObject* SessionFieldRef(nestvm::runtime::VObject* o, const char* name) {
  if (o == nullptr || o->klass == nullptr) return nullptr;
  for (nestvm::runtime::VClass* k = o->klass; k != nullptr; k = k->super_class) {
    for (const auto& f : k->instance_fields) {
      if (f.name == name) {
        nestvm::runtime::ObjHeader* v = nullptr;
        std::memcpy(&v, o->field_data() + f.offset, sizeof(v));
        return reinterpret_cast<nestvm::runtime::VObject*>(v);
      }
    }
  }
  return nullptr;
}

// 生命周期入口 guest 主任务装配（NativeRunApkLifecycle）：main GuestTask 上
// 完成 semface Context 单例装配 + LifecycleDriver 全链（Thread.start/Handler
// 依赖协程上下文；与考卷入口同一引导口径）。keep_alive=true 时首帧后进入
// 常驻会话循环（消息泵/增量 present/点击回灌），直到宿主 nativeSessionStop。
bool RunApkLifecycleGuest(LifecycleGuestRun* run, std::string* error) {
  if (run == nullptr || run->state == nullptr || run->linker == nullptr ||
      run->manifest == nullptr || run->cfg == nullptr || run->driver == nullptr) {
    if (error != nullptr) *error = "invalid lifecycle run args";
    return false;
  }
  const std::string native_lib_dir =
      run->files_dir + "/" + run->manifest->package_name + "/nativeLibDir";
  EnsureDirRecursive(native_lib_dir);

  // AOSP starting window（WindowManager 首帧前预览层）：launcher Activity 主题
  // 的 android:windowBackground。主题选择按 Android 口径：activity theme 非 0
  // 优先，否则 application theme。资源缝幂等挂载后由 framework 解析（宿主只
  // 按协议显示，不做主题/资源逻辑）。
  {
    nestvm::framework::InstallResourceSeam();
    int32_t sw_theme = run->manifest->application_theme;
    const std::string& launcher = run->manifest->launcher_activity;
    for (const auto& ae : run->manifest->activities) {
      std::string n = ae.name;
      if (!n.empty() && n[0] == '.') n = run->manifest->package_name + n;
      if (n == launcher && ae.theme != 0) {
        sw_theme = ae.theme;
        break;
      }
    }
    nestvm::runtime::StartingWindowTheme sw;
    const bool resolved = nestvm::runtime::ResolveStartingWindowTheme(
        run->target_apk, sw_theme, run->manifest->application_icon, &sw);
    StartingWindowInfo info;
    info.valid = resolved;
    info.color = sw.color;
    info.gravity = sw.gravity;
    info.bitmap = std::move(sw.bitmap);
    info.icon_kind = sw.icon_kind;
    info.icon_size_px = sw.icon_size_px;
    info.icon_bitmap = std::move(sw.icon_bitmap);
    info.icon_background = std::move(sw.icon_background);
    info.icon_foreground = std::move(sw.icon_foreground);
    const size_t bitmap_bytes = info.bitmap.size();
    const uint32_t icon_kind = info.icon_kind;
    const size_t icon_bytes = info.icon_bitmap.size() + info.icon_background.size() +
                              info.icon_foreground.size();
    const int32_t icon_size_px = info.icon_size_px;
    const uint32_t icon_color = info.color;
    nestvm::session::StoreStartingWindow(std::move(info));
    // 初始状态栏风格：主题的 statusBarColor / windowLightStatusBar / windowFullscreen
    // 经宿主 UI 通道下发，VM 应用运行期再由 Window/View/WindowInsetsController
    // 的实时调用（8/7/6 等请求）覆盖。
    {
      uint32_t bar_color = 0;
      if (nestvm::runtime::ResolveThemeColorAttr(run->target_apk, sw_theme,
                                                0x01010451 /* statusBarColor */,
                                                &bar_color)) {
        nestvm::runtime::PushHostUiRequest(
            {nestvm::runtime::HostUiRequestKind::kStatusBarColor,
             static_cast<int32_t>(bar_color), 0});
      }
      bool light_bars = false;
      if (nestvm::runtime::ResolveThemeBoolAttr(run->target_apk, sw_theme,
                                               0x010104e0 /* windowLightStatusBar */,
                                               &light_bars)) {
        nestvm::runtime::PushHostUiRequest(
            {nestvm::runtime::HostUiRequestKind::kInsetsAppearance,
             light_bars ? 8 : 0, 8});
      }
      bool window_fullscreen = false;
      if (nestvm::runtime::ResolveThemeBoolAttr(run->target_apk, sw_theme,
                                               0x0101020d /* windowFullscreen */,
                                               &window_fullscreen) &&
          window_fullscreen) {
        nestvm::runtime::PushHostUiRequest(
            {nestvm::runtime::HostUiRequestKind::kSystemUiVisibility, 0x4, 0});
      }
    }
    ProgressAppend(std::string("starting window: ") + (resolved ? "resolved" : "none") +
                   " theme=0x" + [&] {
                     char b[16];
                     std::snprintf(b, sizeof(b), "%08x", static_cast<uint32_t>(sw_theme));
                     return std::string(b);
                   }() +
                   " bitmap=" + std::to_string(bitmap_bytes) + "B icon_kind=" +
                   std::to_string(icon_kind) + " icon=" + std::to_string(icon_bytes) +
                   "B size=" + std::to_string(icon_size_px) + " color=0x" + [&] {
                     char b[16];
                     std::snprintf(b, sizeof(b), "%08x", icon_color);
                     return std::string(b);
                   }());
  }

  ExamDeviceContext ctx;
  ctx.state = run->state;
  ctx.native_lib_dir = native_lib_dir;
  // APK 内 native 库索引（System.loadLibrary 真实加载面；
  // 与考卷入口同口径）
  std::string so_err;
  if (!ctx.so_index.Build(run->target_apk, &so_err)) {
    ProgressAppend("apk native libs: index FAILED: " + so_err);
  } else {
    ProgressAppend("apk native libs: index ok");
    // AOSP PackageManager 安装语义：应用安装时 nativeLibraryDir 即包含该 APK
    // lib/<abi>/ 的全部 .so（DirectorySoSource/SoLoader 直接枚举目录并检查
    // File.exists，而不会走 System.loadLibrary 的按需提取）。此前只在首次
    // loadLibrary 时单库提取，SoLoader 找不到 libimagepipeline.so 导致 Fresco
    // NativeMemoryChunk <clinit> 失败。这里一次性补齐缺失库（已存在跳过）。
    size_t extracted = 0;
    size_t failed = 0;
    std::string extract_err;
    for (const auto& entry : ctx.so_index.entries()) {
      const std::string dest =
          ctx.native_lib_dir + "/" + BaseName(entry.name);
      if (FileExists(dest)) continue;
      std::string one_err;
      if (ctx.so_index.ExtractTo(entry, dest, &one_err)) {
        extracted++;
      } else {
        failed++;
        if (extract_err.empty()) extract_err = entry.name + ": " + one_err;
      }
    }
    if (extracted != 0 || failed != 0) {
      ProgressAppend("apk native libs: extracted " + std::to_string(extracted) +
                     " failed=" + std::to_string(failed) +
                     (extract_err.empty() ? std::string() : " first=" + extract_err));
    }
  }
  // guest JNI 面（壳 native System.loadLibrary -> JNI_OnLoad(VM JNIEnvExt)）
  nestvm::jni::JavaVMExt vm;
  nestvm::jni::InitJavaVMExt(&vm);
  nestvm::jni::JNIEnvExt jni_env;
  nestvm::jni::InitJNIEnvExt(&jni_env, &vm, run->state);
  ctx.vm = &vm;
  ctx.env = &jni_env;
  ctx.app_loader = run->app_loader;
  ctx.solib_dir = run->files_dir + "/" + run->manifest->package_name +
                  "/files/solib/arm64-v8a";
  nestvm::runtime::LibraryLoader previous_loader = nestvm::runtime::GetLibraryLoader();
  nestvm::runtime::NamedMemoryMapper previous_mapper =
      nestvm::runtime::GetNamedMemoryMapper();
  nestvm::runtime::SetLibraryLoader(DeviceLibraryLoader);
  nestvm::runtime::SetNamedMemoryMapper(DeviceNamedMemoryMapper);
  ExamDeviceContext* prev_exam = g_exam;
  ActivateExamContext(&ctx);
  if (run->state != nullptr) {
    if (run->app_dex_blobs != nullptr) {
      MapAppDexBlobs(*run->state, *run->app_dex_blobs);
    } else {
      MapAppDexRegions(*run->state, run->target_apk);
    }
  }
  // Interactive sessions are long-lived. Keep a multi-day safety budget
  // instead of the one-shot exam budget, otherwise an untouched VM exits
  // mid-flight after 30 minutes and all subsequent input is rejected.
  nestvm::runtime::SetGuestRunBudgetMs(7ll * 24 * 60 * 60 * 1000);
  StartGuestStackSampler();
  bool ok = nestvm::runtime::RunGuestMain(*run->state, [&](nestvm::runtime::VMState& s) -> bool {
    // RunGuestMain 已在新会话起点清空 SessionData；窗口度量必须在那之后、任何
    // Application/Activity 初始化之前写入本会话 DialogState，否则 guest 会先
    // 读到默认 720x1280 并把它缓存进设计比例/布局参数。
    nestvm::runtime::SetDialogHostView(nullptr, run->width, run->height);
    std::vector<std::string> sem_added;
    // 会话数据根：guest Context 文件面 / SharedPreferences 落盘 = 虚拟应用数据
    // 目录（<hostFiles>/apps/<package>；AOSP dataDir 语义）。未显式设置时回落
    // TMPDIR → 设备上常不可写，且跨会话不持久（账户/配置状态每次丢失）。
    const std::string data_dir =
        run->files_dir + "/" + run->manifest->package_name;
    ::mkdir(data_dir.c_str(), 0700);
    nestvm::runtime::SetContextDataDir(data_dir);
    ProgressAppend("guest data dir: " + data_dir);
    semface::Complete(s, run->linker, *run->manifest, run->target_apk, data_dir,
                      native_lib_dir, &sem_added);
    ProgressAppend("phase frameworkState ok (semface context)");
    // java.io.tmpdir = files 目录（与考卷入口同口径；lib Runtime 依赖可写临时目录）
    nestvm::runtime::VClass* sys_cls = run->linker->FindClass("Ljava/lang/System;");
    if (sys_cls != nullptr) {
      nestvm::runtime::VMethod* setp = nullptr;
      for (auto& m : sys_cls->direct_methods) {
        if (m.name == "setProperty" && m.IsStatic() && m.param_types.size() == 2 &&
            m.param_types[0] == "Ljava/lang/String;" &&
            m.param_types[1] == "Ljava/lang/String;") {
          setp = &m;
          break;
        }
      }
      if (setp != nullptr) {
        nestvm::runtime::Value sa[2] = {};
        sa[0].ref = run->linker->AllocString(u"java.io.tmpdir");
        sa[1].ref = run->linker->AllocString(
            std::u16string(run->files_dir.begin(), run->files_dir.end()));
        nestvm::runtime::Value sr{};
        nestvm::runtime::InvokeMethod(s, setp, sa, 2, &sr);
        s.ClearException();
      }
    }
    nestvm::framework::GuestUiDispatcher ui_dispatcher(s);
    ui_dispatcher.EnterUiTask();
    run->driver_ok = run->driver->Run(*run->cfg);
    ui_dispatcher.ExitUiTask();
    // ---- 常驻会话：首帧后保持 VM 存活，泵消息/增量出画/处理点击 ----
    nestvm::runtime::VObject* activity =
        run->activity_slot != nullptr ? *run->activity_slot : nullptr;
    __android_log_print(ANDROID_LOG_INFO, "NestVmAppDiag",
                        "driver_run ok=%d phases=%zu err=[%s] activity=%p",
                        run->driver_ok ? 1 : 0, run->driver->phases().size(),
                        run->driver->error().c_str(),
                        static_cast<void*>(activity));
    if (run->keep_alive && run->driver_ok && run->ui != nullptr && activity != nullptr) {
      nestvm::runtime::VObject* content =
          nestvm::runtime::ResolveActivityContentView(s, activity);
      nestvm::runtime::DialogWindowInfo session_dialogs[8] = {};
      const bool has_dialog_session =
          content == nullptr &&
          nestvm::runtime::CollectDialogWindows(session_dialogs, 8) > 0;
      __android_log_print(ANDROID_LOG_INFO, "NestVmAppDiag",
                          "keep_alive content=%p dialog_session=%d",
                          static_cast<void*>(content),
                          has_dialog_session ? 1 : 0);
      // AOSP：Activity content 可以尚未 setContentView（隐私/协议 Dialog
      // 先行覆盖窗口）；此时会话仍应接管首帧/后续输入，窗口根是 Dialog。
      if (content != nullptr || has_dialog_session) {
        // Dialog 窗口根以会话内容根为逻辑屏幕（宽高为 guest 逻辑窗口）。
        nestvm::runtime::SetDialogHostView(content, run->width, run->height);
        // 首帧 present 后、会话接管前可能已有异步 UI 更新（adapter 数据到达、
        // post 任务 addView 等）；宿主手里还是旧首帧全量，若 last_snap 直接取
        // 新树，后续 diff 会恒为空、更新永远出不了画。会话起始统一重置桥协议并
        // 重新全量导出当前树，保证宿主基线与 last_snap 同源。
        nestvm::bridge::ResetUiBridgeProtocol();
        nestvm::bridge::ViewSnapshot session_snap =
            nestvm::framework::BuildSnapshotFromGuest(s, content);
        bool session_snap_exported = nestvm::framework::ExportViewTreeFromSnapshot(
            &s, content, run->width, run->height, run->ui, session_snap);
        {
          std::lock_guard<std::mutex> lk(g_session_state.mu);
          g_session_state.active = true;
          g_session_state.pending_object_click = 0;
          g_session_state.pending_adapter_object = 0;
          g_session_state.pending_adapter_position = -1;
          g_session_state.pending_adapter_id = -1;
          g_session_state.pending_selection_object = 0;
          g_session_state.pending_selection_position = -1;
          g_session_state.pending_long_object = 0;
          g_session_state.pending_text_object = 0;
          g_session_state.pending_text.clear();
          g_session_state.pending_text_selection_start = 0;
          g_session_state.pending_text_selection_end = 0;
          g_session_state.pending_text_kind = 0;
          g_session_state.pending_ime_action_object = 0;
          g_session_state.pending_ime_action = 0;
          g_session_state.pending_seek_object = 0;
          g_session_state.pending_seek_progress = 0;
          g_session_state.pending_seek_phase = 0;
          g_session_state.pending_rating_object = 0;
          g_session_state.pending_rating_milli = 0;
          g_session_state.pending_scroll_object = 0;
          g_session_state.pending_scroll_x = 0;
          g_session_state.pending_scroll_y = 0;
          g_session_state.pending_drawer_object = 0;
          g_session_state.pending_drawer_open = 0;
          g_session_state.pending_menu_object = 0;
          g_session_state.pending_menu_index = 0;
          g_session_state.pending_fields_object = 0;
          g_session_state.pending_fields_a = 0;
          g_session_state.pending_fields_b = 0;
          g_session_state.pending_fields_c = 0;
          g_session_state.touch_events.clear();
          g_session_state.key_events.clear();
          g_session_state.generic_motion_events.clear();
          g_session_state.webview_events.clear();
          g_session_state.frames.clear();
          // 全量 envelope 入队（宿主从 full 基线开始物化）；优先用刚导出的
          // 当前树快照，导出失败则退回首帧全量。
          auto session_full = run->ui->last_view_tree_shared();
          if (session_snap_exported && session_full != nullptr && !session_full->empty()) {
            g_session_state.frames.push_back(*session_full);
            if (auto process = nestvm::session::CurrentAppProcess()) {
              std::lock_guard<std::mutex> snapshot_lock(process->snapshot_mu);
              process->last_view_tree = session_full;
            }
          } else {
            g_session_state.frames.push_back(run->ui->last_view_tree());
            if (auto process = nestvm::session::CurrentAppProcess()) {
              std::lock_guard<std::mutex> snapshot_lock(process->snapshot_mu);
              process->last_view_tree = run->ui->last_view_tree_shared();
            }
          }
        }
        // 首帧已入队宿主可立刻展示：在关键路径之外补跑 AOSP 首帧后的焦点
        // 回调 + 旧 Activity 延迟 onStop/onDestroy（不再阻塞新页面首帧可见）。
        nestvm::framework::RunPostFirstFrameFocusDispatch(s, activity, content,
                                                          run->width, run->height);
        if (run->driver->HasDeferredActivityRetire()) {
          run->driver->RunDeferredActivityRetire();
        }
        ProgressAppend("session: live (first frame ready)");
        {
          char dth[8] = {0};
          if (__system_property_get("debug.nestvm.threaddiag", dth) > 0 && dth[0] == '1') {
            std::thread([]() {
              for (int i = 0; i < 12; ++i) {
                sleep(5);
                nestvm::runtime::DumpActiveGuestThreadsDiag();
                nestvm::runtime::DumpNativeSpinSampleDiag();
              }
            }).detach();
          }
        }
        int64_t session_loops = 0;
        int64_t session_presented = session_snap_exported ? 1 : 0;
        nestvm::bridge::ViewSnapshot last_snap = session_snap_exported
            ? std::move(session_snap)
            : nestvm::framework::BuildSnapshotFromGuest(s, content);
        auto previous_tick = std::chrono::steady_clock::now();
        auto last_idle_probe = previous_tick - std::chrono::milliseconds(1000);
        auto fast_frames_until = previous_tick;
        // 与 fast_frames_until 分开：那个变量同时被用作「本帧是否允许
        // traversal」的门闩，抽屉/菜单注入会把它压到 tick_now，于是快速
        // 轮询窗口一起被清掉 —— 抽屉内容要等 1s 空闲探测才落到最终布局
        // （实测 sinceTap=1065ms 才出第二版布局）。轮询节奏单独记这里。
        auto fast_poll_until = previous_tick;
        // 自适应窗口的硬上限：避免"树一直有一处在变"时无限期停在 60fps。
        auto poll_deadline = previous_tick;
        // 最近一次可见 UI 活动（输入/遍历/快照变化）时刻：主动 GC 只在
        // 静止窗口执行，避免在列表滚动或动画帧中打断 UI 线程。
        auto last_ui_activity = previous_tick;
        // 抽屉开合回灌注入后，强制在下一个「非触摸帧」补一次 measure/layout。
        // 不能当帧强跑：抽屉开合本身伴随触摸事件，同帧 traversal 会重入并 abort。
        bool drawer_traversal_pending = false;
        // 输入期间（touch_events 非空或 fast_frames_until 未到期）本帧不跑
        // measure/layout，但布局请求不能就此丢弃：GONE→VISIBLE 的新 section
        // 需要一次真实测量才能拿到非零边界。丢弃后窗口结束时的空闲探测拿到的
        // 快照与已呈现的空白帧完全一致，tree_changed=false，于是永远不再补
        // traversal —— 实测表现为「抽屉选段后内容区整棵树 bounds 全 0，退出
        // 重进才恢复」。这里只记账，窗口结束后立刻补一次。
        bool layout_traversal_pending = false;
        // ---- 帧时钟：宿主 vsync 边界 + 自时钟兜底 ----
        // 宿主 Choreographer 每个 vsync 调 nativeBeginFrame 递增 frame_seq；UI 循环
        // 只在帧边界派发 Choreographer 回调，且每边界至多出一帧。宿主未驱动时
        // （后台/无头/设备考）按 16ms 自时钟推进，行为与旧口径一致。
        uint64_t consumed_frame_seq =
            g_session_state.frame_seq.load(std::memory_order_acquire);
        auto last_boundary_tick = previous_tick;
        auto last_host_boundary = previous_tick - std::chrono::seconds(1);
        int frame_slots_used = 0;
        // 帧节奏诊断：每 120 个帧边界报一次间隔与来源分布（宿主 vsync 信号 vs
        // 自时钟兜底）。这是「流畅度」唯一直接的度量，也用来验证 eventfd 唤醒是否
        // 真的把帧节奏从 21ms 兜底拉回 vsync。
        uint64_t boundary_count = 0;
        uint64_t boundary_host_count = 0;
        uint64_t boundary_gap_sum = 0;
        uint64_t boundary_gap_over25 = 0;
        int64_t boundary_gap_max = 0;
        nestvm::runtime::GuestEventLoopInit();
        StartGuestStackSampler();
        while (true) {
          // 多会话后台挂起：切到后台的 AppProcess 在帧循环入口协作 park（保留
          // 全部 VM/UI/动画状态），切回前台由 GuestSessionResume 唤醒继续。
          nestvm::runtime::GuestSessionMaybeSuspend(s);
          ui_dispatcher.EnterUiTask();
          auto tick_now = std::chrono::steady_clock::now();
          const auto diag_loop_t0 = tick_now;
          int64_t tick_elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                                     tick_now - previous_tick)
                                     .count();
          previous_tick = tick_now;
          // Guest Choreographer frame boundary: callbacks registered before
          // this tick run in registration order before input/traversal.
          int64_t frame_time_nanos =
              std::chrono::duration_cast<std::chrono::nanoseconds>(
                  tick_now.time_since_epoch())
                  .count();
          // 帧边界判定只依赖「距上一边界的时间」，无状态：任何唤醒（输入、消息、
          // eventfd、宿主 vsync）都不会让出帧节奏失效，也不会因为一直有输入而
          // 丢掉边界。
          //  * 宿主信号（nativeBeginFrame 递增 frame_seq）：要求距上一边界 >=11ms，
          //    高刷屏（90/120/144Hz）据此收敛到解释器跟得上的频率；
          //  * 自时钟兜底：宿主未驱动（后台/无头/设备考）时 16ms 推进；宿主驱动但
          //    信号迟到时放宽到 21ms，优先等 eventfd 唤醒而不是自己抢边界。
          const uint64_t host_frame_seq =
              g_session_state.frame_seq.load(std::memory_order_acquire);
          const int64_t host_frame_time =
              g_session_state.frame_time_nanos.load(std::memory_order_relaxed);
          const bool host_driven =
              tick_now - last_host_boundary < std::chrono::milliseconds(100);
          const auto since_boundary = tick_now - last_boundary_tick;
          bool frame_boundary = false;
          bool boundary_from_host = false;
          if (host_frame_seq != consumed_frame_seq &&
              since_boundary >= std::chrono::milliseconds(11)) {
            frame_boundary = true;
            boundary_from_host = true;
            consumed_frame_seq = host_frame_seq;
            if (host_frame_time > 0) frame_time_nanos = host_frame_time;
            last_host_boundary = tick_now;
          } else if (since_boundary >=
                     std::chrono::milliseconds(host_driven ? 21 : 16)) {
            frame_boundary = true;
          }
          if (frame_boundary) {
            if (boundary_count > 0) {
              const int64_t gap_ms = static_cast<int64_t>(
                  std::chrono::duration_cast<std::chrono::milliseconds>(
                      tick_now - last_boundary_tick)
                      .count());
              boundary_gap_sum += static_cast<uint64_t>(gap_ms);
              if (gap_ms > boundary_gap_max) boundary_gap_max = gap_ms;
              if (gap_ms > 25) ++boundary_gap_over25;
            }
            ++boundary_count;
            if (boundary_from_host) ++boundary_host_count;
            if (boundary_count % 120 == 0) {
              __android_log_print(
                  ANDROID_LOG_INFO, "NestVmFramePace",
                  "boundaries=%llu host_signal=%llu mean_gap_ms=%.1f "
                  "max_gap_ms=%lld over25ms=%llu",
                  static_cast<unsigned long long>(boundary_count),
                  static_cast<unsigned long long>(boundary_host_count),
                  boundary_count > 1
                      ? static_cast<double>(boundary_gap_sum) /
                            static_cast<double>(boundary_count - 1)
                      : 0.0,
                  static_cast<long long>(boundary_gap_max),
                  static_cast<unsigned long long>(boundary_gap_over25));
            }
            frame_slots_used = 0;
            last_boundary_tick = tick_now;
          }
          const auto diag_frame_t0 = std::chrono::steady_clock::now();
          // Choreographer 回调只在帧边界派发（AOSP doFrame 语义）；非边界 tick
          // 只读取上一帧的 pending 状态，用于决定是否等下一边界。
          bool choreographer_pending =
              frame_boundary ? ui_dispatcher.BeginFrame(frame_time_nanos)
                             : ui_dispatcher.has_pending_frame_work();
          const auto diag_frame_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                                         std::chrono::steady_clock::now() - diag_frame_t0)
                                         .count();
          // Choreographer callbacks keep the frame loop ticking at 16ms
          // (animation scheduling), but they must not force full traversal /
          // snapshot for frames that did not actually invalidate the tree.
          // Only real input, dirty flags or visual patch changes extend
          // fast_poll_until.
          nestvm::bridge::AdvanceGuestFlings(&s, std::max<int64_t>(1, tick_elapsed));
          uint32_t object_click = 0;
          uint32_t adapter_object = 0;
          int32_t adapter_position = -1;
          int64_t adapter_id = -1;
          uint32_t selection_object = 0;
          int32_t selection_position = -1;
          uint32_t long_object = 0;
          uint32_t text_object = 0;
          std::string text;
          int32_t text_selection_start = 0;
          int32_t text_selection_end = 0;
          int32_t text_kind = 0;
          uint32_t ime_action_object = 0;
          int32_t ime_action = 0;
          uint32_t seek_object = 0;
          int32_t seek_progress = 0;
          int32_t seek_phase = 0;
          uint32_t rating_object = 0;
          int32_t rating_milli = 0;
          uint32_t scroll_object = 0;
          int32_t scroll_x = 0;
          int32_t scroll_y = 0;
          uint32_t drawer_object = 0;
          int32_t drawer_open = 0;
          uint32_t menu_object = 0;
          int32_t menu_index = 0;
          uint32_t fields_object = 0;
          int32_t fields_a = 0;
          int32_t fields_b = 0;
          int32_t fields_c = 0;
          uint32_t popup_token = 0;
          int32_t popup_kind = 0;
          int32_t popup_index = 0;
          int32_t resize_width = 0;
          int32_t resize_height = 0;
          uint32_t focus_object = 0;
          int32_t focus_value = 0;
          std::deque<nestvm::session::TouchEvent> touch_events;
          std::deque<nestvm::session::GuestKeyEvent> key_events;
          std::deque<nestvm::session::GenericMotionEvent> generic_motion_events;
          std::deque<nestvm::session::WebViewEvent> webview_events;
          bool stop = false;
          bool reset_ui = false;
          {
            std::lock_guard<std::mutex> lk(g_session_state.mu);
            object_click = g_session_state.pending_object_click;
            adapter_object = g_session_state.pending_adapter_object;
            adapter_position = g_session_state.pending_adapter_position;
            adapter_id = g_session_state.pending_adapter_id;
            selection_object = g_session_state.pending_selection_object;
            selection_position = g_session_state.pending_selection_position;
            long_object = g_session_state.pending_long_object;
            text_object = g_session_state.pending_text_object;
            text.swap(g_session_state.pending_text);
            text_selection_start = g_session_state.pending_text_selection_start;
            text_selection_end = g_session_state.pending_text_selection_end;
            text_kind = g_session_state.pending_text_kind;
            ime_action_object = g_session_state.pending_ime_action_object;
            ime_action = g_session_state.pending_ime_action;
            touch_events.swap(g_session_state.touch_events);
            // AOSP 语义：宿主投递的连续 ACTION_MOVE 在队列里积压（目标
            // 处理落后）时合并为一个 MotionEvent，早期采样进 historical。
            // 未积压（每帧只有 1 个 MOVE）时不做任何合并。
            nestvm::session::CoalesceBatchedTouchMoves(touch_events);
            key_events.swap(g_session_state.key_events);
            generic_motion_events.swap(g_session_state.generic_motion_events);
            webview_events.swap(g_session_state.webview_events);
            seek_object = g_session_state.pending_seek_object;
            seek_progress = g_session_state.pending_seek_progress;
            seek_phase = g_session_state.pending_seek_phase;
            rating_object = g_session_state.pending_rating_object;
            rating_milli = g_session_state.pending_rating_milli;
            scroll_object = g_session_state.pending_scroll_object;
            scroll_x = g_session_state.pending_scroll_x;
            scroll_y = g_session_state.pending_scroll_y;
            drawer_object = g_session_state.pending_drawer_object;
            drawer_open = g_session_state.pending_drawer_open;
            menu_object = g_session_state.pending_menu_object;
            menu_index = g_session_state.pending_menu_index;
            fields_object = g_session_state.pending_fields_object;
            fields_a = g_session_state.pending_fields_a;
            fields_b = g_session_state.pending_fields_b;
            fields_c = g_session_state.pending_fields_c;
            popup_token = g_session_state.pending_popup_token;
            popup_kind = g_session_state.pending_popup_kind;
            popup_index = g_session_state.pending_popup_index;
            resize_width = g_session_state.pending_window_width;
            resize_height = g_session_state.pending_window_height;
            focus_object = g_session_state.pending_focus_object;
            focus_value = g_session_state.pending_focus_value;
            reset_ui = g_session_state.reset_ui_requested;
            g_session_state.reset_ui_requested = false;
            g_session_state.pending_object_click = 0;
            g_session_state.pending_adapter_object = 0;
            g_session_state.pending_adapter_position = -1;
            g_session_state.pending_adapter_id = -1;
            g_session_state.pending_selection_object = 0;
            g_session_state.pending_selection_position = -1;
            g_session_state.pending_long_object = 0;
            g_session_state.pending_text_object = 0;
            g_session_state.pending_text_selection_start = 0;
            g_session_state.pending_text_selection_end = 0;
            g_session_state.pending_text_kind = 0;
            g_session_state.pending_ime_action_object = 0;
            g_session_state.pending_ime_action = 0;
            g_session_state.pending_seek_object = 0;
            g_session_state.pending_seek_progress = 0;
            g_session_state.pending_seek_phase = 0;
            g_session_state.pending_rating_object = 0;
            g_session_state.pending_rating_milli = 0;
            g_session_state.pending_scroll_object = 0;
            g_session_state.pending_scroll_x = 0;
            g_session_state.pending_scroll_y = 0;
            g_session_state.pending_drawer_object = 0;
            g_session_state.pending_drawer_open = 0;
            g_session_state.pending_menu_object = 0;
            g_session_state.pending_menu_index = 0;
            g_session_state.pending_fields_object = 0;
            g_session_state.pending_fields_a = 0;
            g_session_state.pending_fields_b = 0;
            g_session_state.pending_fields_c = 0;
            g_session_state.pending_popup_token = 0;
            g_session_state.pending_popup_kind = 0;
            g_session_state.pending_popup_index = 0;
            g_session_state.pending_window_width = 0;
            g_session_state.pending_window_height = 0;
            g_session_state.pending_focus_object = 0;
            g_session_state.pending_focus_value = 0;
            stop = g_session_state.stop_requested;
          }
          if (resize_width > 0 && resize_height > 0 && content != nullptr) {
            run->width = resize_width;
            run->height = resize_height;
            nestvm::runtime::SetDialogHostView(content, resize_width, resize_height);
            semface::VObject* configuration =
                nestvm::runtime::UpdateGuestWindowConfiguration(s, resize_width, resize_height);
            if (configuration != nullptr && activity != nullptr) {
              semface::Value cfg_arg{};
              cfg_arg.ref = reinterpret_cast<semface::ObjHeader*>(configuration);
              if (!nestvm::runtime::CallVirtual(
                      s, activity, "onConfigurationChanged",
                      {"Landroid/content/res/Configuration;"}, "V", &cfg_arg, 1, nullptr)) {
                s.ClearException();
              }
            }
            nestvm::framework::PerformTraversals(s, content, resize_width, resize_height);
            nestvm::runtime::DispatchViewTreeGlobalLayout(s, content);
            nestvm::runtime::DispatchViewTreePreDraw(s, content);
            nestvm::framework::PerformTraversals(s, content, resize_width, resize_height);
            // 尺寸变更后统一走下面的 reset_ui 重基：按新宽高导出全量帧，
            // 避免旧尺寸全量帧与随后重置的协议各发一次。
            reset_ui = true;
            ProgressAppend("session window resize=" + std::to_string(resize_width) + "x" +
                           std::to_string(resize_height));
          }
          if (reset_ui) {
            nestvm::bridge::ResetUiBridgeProtocol();
            last_snap = nestvm::framework::BuildSnapshotFromGuest(s, content);
            if (nestvm::render::ViewTreeExporterFn exporter =
                    nestvm::render::GetViewTreeExporter()) {
              exporter(&s, content, run->width, run->height, run->ui);
              std::vector<uint8_t> full = run->ui->last_view_tree();
              if (!full.empty()) {
                if (auto process = nestvm::session::CurrentAppProcess()) {
                  std::lock_guard<std::mutex> snapshot_lock(process->snapshot_mu);
                  process->last_view_tree = run->ui->last_view_tree_shared();
                }
                std::lock_guard<std::mutex> lk(g_session_state.mu);
                g_session_state.frames.clear();
                g_session_state.frames.push_back(std::move(full));
              }
            }
          }
          {
            static std::chrono::steady_clock::time_point beat_last{};
            static unsigned long long beat_ticks = 0;
            ++beat_ticks;
            const auto beat_now = std::chrono::steady_clock::now();
            if (beat_now - beat_last >= std::chrono::milliseconds(2000)) {
              const long long beat_gap =
                  (long long)std::chrono::duration_cast<std::chrono::milliseconds>(
                      beat_now - beat_last)
                      .count();
              beat_last = beat_now;
              __android_log_print(ANDROID_LOG_INFO, "NestVmLoopBeat",
                  "ticks=%llu gap_ms=%lld session=%p active=%d touch=%zu key=%zu motion=%zu web=%zu",
                  beat_ticks, beat_gap, (void*)&g_session_state,
                  (int)g_session_state.active, touch_events.size(), key_events.size(),
                  generic_motion_events.size(), webview_events.size());
            }
          }
          {
#if defined(__ANDROID__)
            // 诊断：debug.nestvm.jitlookup=hex1,hex2,... 查询宿主地址对应的
            // JIT 块 guest PC（配合 simpleperf 定位热点 JIT 块来源）。默认关闭。
            char lookup[PROP_VALUE_MAX] = {};
            if (__system_property_get("debug.nestvm.jitlookup", lookup) > 0 &&
                lookup[0] != '\0') {
              static std::string last_lookup;
              if (last_lookup != lookup) {
                last_lookup = lookup;
                const char* p = lookup;
                while (*p != '\0') {
                  while (*p == ',' || *p == ' ' || *p == '\t') ++p;
                  if (*p == '\0') break;
                  char* end = nullptr;
                  const uint64_t addr = std::strtoull(p, &end, 16);
                  if (end == p) { ++p; continue; }
                  p = end;
                  uint64_t gpc = 0, base = 0, bsize = 0;
                  if (nestvm::nativevm::NestVmLookupJitCodeAddress(addr, &gpc, &base, &bsize)) {
                    __android_log_print(
                        ANDROID_LOG_INFO, "NestVmJitLookup",
                        "addr=0x%llx guest=0x%llx block=0x%llx off=0x%llx size=0x%llx",
                        static_cast<unsigned long long>(addr),
                        static_cast<unsigned long long>(gpc),
                        static_cast<unsigned long long>(base),
                        static_cast<unsigned long long>(addr - base),
                        static_cast<unsigned long long>(bsize));
                  } else {
                    __android_log_print(ANDROID_LOG_INFO, "NestVmJitLookup",
                                        "addr=0x%llx not-jit",
                                        static_cast<unsigned long long>(addr));
                  }
                }
              }
            }
#endif
          }
          nestvm::runtime::JavaJitMaybeDumpStats();
          if (focus_object != 0) {
            std::string focus_status = nestvm::bridge::InjectGuestObjectFocus(
                &s, focus_object, focus_value != 0);
            ProgressAppend("session focus objectId=" + std::to_string(focus_object) +
                           " focused=" + std::to_string(focus_value) + ": " + focus_status);
          }
          if (object_click != 0) {
            std::string click_status = nestvm::bridge::InjectGuestObjectClick(&s, object_click);
            ProgressAppend("session click objectId=" + std::to_string(object_click) + ": " +
                           click_status);
          } else if (adapter_object != 0) {
            std::string click_status = nestvm::bridge::InjectGuestObjectAdapterClick(
                &s, adapter_object, adapter_position, adapter_id);
            ProgressAppend("session item-click objectId=" + std::to_string(adapter_object) +
                           " position=" + std::to_string(adapter_position) + ": " +
                           click_status);
          } else if (selection_object != 0) {
            std::string selection_status = nestvm::bridge::InjectGuestObjectAdapterSelection(
                &s, selection_object, selection_position);
            ProgressAppend("session selection objectId=" +
                           std::to_string(selection_object) + " position=" +
                           std::to_string(selection_position) + ": " + selection_status);
          }
          if (long_object != 0) {
            std::string status = nestvm::bridge::InjectGuestObjectLongClick(&s, long_object);
            ProgressAppend("session long-click objectId=" + std::to_string(long_object) + ": " +
                           status);
          }
          if (text_object != 0) {
            std::string status = nestvm::bridge::InjectGuestObjectText(&s, text_object, text);
            ProgressAppend("session text objectId=" + std::to_string(text_object) + ": " +
                           status + " kind=" + std::to_string(text_kind));
            if (text_selection_start >= 0 && text_selection_end >= 0) {
              nestvm::bridge::InjectGuestObjectSelection(
                  &s, text_object, text_selection_start, text_selection_end);
            }
          }
          if (ime_action_object != 0) {
            std::string status = nestvm::bridge::InjectGuestObjectImeAction(
                &s, ime_action_object, ime_action);
            ProgressAppend("session ime-action objectId=" +
                           std::to_string(ime_action_object) + ": " + status);
          }
          for (const nestvm::session::WebViewEvent& event : webview_events) {
            std::string status = nestvm::bridge::InjectGuestWebViewEvent(
                &s, event.object_id, event.type, event.url, event.extra, event.extra2,
                event.progress);
            ProgressAppend("session webview objectId=" + std::to_string(event.object_id) +
                           " type=" + std::to_string(event.type) + ": " + status);
          }
          if (!touch_events.empty()) {
            __android_log_print(ANDROID_LOG_INFO, "NestVmTouchQ",
                "n=%zu content=%p a0=%d p0=%d xy=%.1f,%.1f",
                touch_events.size(), (void*)content,
                (int)(touch_events.front().action & 0xff),
                (int)touch_events.front().pointer_count,
                touch_events.front().xs[0], touch_events.front().ys[0]);
          }
          const auto diag_touch_t0 = std::chrono::steady_clock::now();
          for (const nestvm::session::TouchEvent& touch : touch_events) {
            const auto diag_ev_t0 = std::chrono::steady_clock::now();
            // AOSP：输入事件按窗口焦点投递（Dialog/Popup 获得焦点时不由底层
          // Activity 根接收），无焦点窗口回退到会话内容根。
          nestvm::runtime::VObject* touch_target = content;
          if (nestvm::runtime::VObject* focused =
                  nestvm::framework::WindowManagerFor(s).FocusedRoot()) {
            touch_target = focused;
          }
          std::string status =
              nestvm::bridge::DispatchGuestTouchEvent(&s, touch_target, touch);
          if ((touch.action & 0xff) == 0 && status.find("unhandled") != std::string::npos) {
            std::string wb;
            for (const auto& w : nestvm::framework::WindowManagerFor(s).Snapshot()) {
              if (!wb.empty()) wb += ",";
              wb += std::to_string(w.window_id) + ":" + std::to_string((int)w.window_type)
                  + ":v" + std::to_string((int)w.visibility)
                  + ":f" + std::to_string((int)w.focus);
            }
            __android_log_print(ANDROID_LOG_INFO, "NestVmTouchRoot",
                "target=%s windows=[%s]",
                touch_target != nullptr && touch_target->klass != nullptr
                    ? touch_target->klass->descriptor.c_str() : "null",
                wb.c_str());
          }
            {
              const long long ev_ms =
                  (long long)std::chrono::duration_cast<std::chrono::milliseconds>(
                      std::chrono::steady_clock::now() - diag_ev_t0)
                      .count();
              if (ev_ms >= 150) {
                std::string st =
                    "ev action=" + std::to_string((int)(touch.action & 0xff)) +
                    " ms=" + std::to_string(ev_ms);
                if (auto* ectx = nestvm::runtime::CurrentExecutionContext()) {
                  const bool b = ectx->blocked_at_safepoint.load(std::memory_order_relaxed);
                  st += b ? " BLOCKED" : "";
                  const uint32_t raw =
                      ectx->sample_depth.load(std::memory_order_acquire);
                  uint32_t sd = raw;
                  if (sd > nestvm::runtime::ExecutionContext::kSampleStackMax) {
                    sd = nestvm::runtime::ExecutionContext::kSampleStackMax;
                  }
                  st += " depth=" + std::to_string(raw) + " ";
                  for (uint32_t i = 0; i < 26 && i < sd; ++i) {
                    const nestvm::runtime::VMethod* m =
                        ectx->sample_methods[sd - 1 - i].load(std::memory_order_relaxed);
                    if (m == nullptr) continue;
                    if (i > 0) st += "<-";
                    st += m->declaring != nullptr ? m->declaring->descriptor : "?";
                    st += ".";
                    st += m->name;
                  }
                }
                __android_log_print(ANDROID_LOG_INFO, "NestVmTouchSlow", "%s", st.c_str());
              }
            }
            if ((touch.action & 0xff) == 0 || (touch.action & 0xff) == 1 ||
                (touch.action & 0xff) == 3) {
              ProgressAppend("session " + status);
            }
          }
          const auto diag_touch_ms =
              touch_events.empty()
                  ? 0LL
                  : (long long)std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now() - diag_touch_t0)
                        .count();
          for (const nestvm::session::GuestKeyEvent& key : key_events) {
            ProgressAppend("session " +
                           nestvm::bridge::DispatchGuestKeyEvent(&s, content, key));
          }
          for (const nestvm::session::GenericMotionEvent& motion :
               generic_motion_events) {
            ProgressAppend("session " +
                           nestvm::bridge::DispatchGuestGenericMotion(
                               &s, content, motion));
          }
          if (seek_object != 0) {
            std::string status = nestvm::bridge::InjectGuestObjectSeek(
                &s, seek_object, seek_progress, seek_phase);
            ProgressAppend("session seek objectId=" + std::to_string(seek_object) + ": " +
                           status);
          }
          if (rating_object != 0) {
            std::string status =
                nestvm::bridge::InjectGuestObjectRating(&s, rating_object, rating_milli);
            ProgressAppend("session rating objectId=" + std::to_string(rating_object) + ": " +
                           status);
          }
          if (scroll_object != 0) {
            std::string status =
                nestvm::bridge::InjectGuestObjectScroll(&s, scroll_object, scroll_x, scroll_y);
            ProgressAppend("session scroll objectId=" + std::to_string(scroll_object) + ": " +
                           status);
          }
          if (drawer_object != 0) {
            std::string status = nestvm::bridge::InjectGuestObjectDrawer(
                &s, drawer_object, drawer_open != 0);
            ProgressAppend("session drawer objectId=" + std::to_string(drawer_object) + ": " +
                           status);
          }
          if (menu_object != 0) {
            std::string status =
                nestvm::bridge::InjectGuestObjectMenuClick(&s, menu_object, menu_index);
            ProgressAppend("session menu objectId=" + std::to_string(menu_object) + ": " +
                           status);
          }
          if (fields_object != 0) {
            std::string status = nestvm::bridge::InjectGuestObjectFields(
                &s, fields_object, fields_a, fields_b, fields_c);
            ProgressAppend("session fields objectId=" + std::to_string(fields_object) + ": " +
                           status);
          }
          if (popup_token != 0) {
            std::string status =
                nestvm::bridge::InjectGuestObjectPopup(&s, popup_token, popup_kind, popup_index);
            ProgressAppend("session popup token=" + std::to_string(popup_token) + ": " + status);
          }
          {
            const bool has_pending_launch =
                nestvm::runtime::HasPendingActivityLaunch();
            bool stop_now = false;
            bool pending_launch_now = false;
            {
              std::lock_guard<std::mutex> lk(g_session_state.mu);
              stop_now = g_session_state.stop_requested;
              if (stop_now && g_session_state.self_exited && has_pending_launch) {
                g_session_state.relaunch_requested = true;
                pending_launch_now = true;
              }
            }
            stop = stop_now;
            if (pending_launch_now) {
              ProgressAppend("session self-exit relaunch requested");
            }
          }
          if (stop) {
            ui_dispatcher.ExitUiTask();
            break;
          }
          // 设备验证探针（marker 文件）：走真实 Dialog.show/dismiss 全链路
          // （lib Dialog/Window -> VmLayoutHost intrinsic -> 快照叠加根 ->
          // 宿主物化）。仅诊断用，marker 不存在时零行为。
          {
            const std::string appcompat_marker =
                run->files_dir + "/vm_dialog_probe_appcompat";
            if (session_loops >= 1 && ::access(appcompat_marker.c_str(), F_OK) == 0) {
              ::unlink(appcompat_marker.c_str());
              if (nestvm::runtime::DebugDialogProbeShowAppCompat(s, activity)) {
                ProgressAppend("dialog probe: appcompat show");
              } else {
                ProgressAppend("dialog probe: appcompat show FAILED");
              }
            }
            const std::string show_marker = run->files_dir + "/vm_dialog_probe";
            if (session_loops >= 1 && ::access(show_marker.c_str(), F_OK) == 0) {
              ::unlink(show_marker.c_str());
              if (nestvm::runtime::DebugDialogProbeShow(s, activity)) {
                ProgressAppend("dialog probe: show");
              } else {
                ProgressAppend("dialog probe: show FAILED");
              }
            }
            const std::string dismiss_marker = run->files_dir + "/vm_dialog_probe_dismiss";
            if (::access(dismiss_marker.c_str(), F_OK) == 0) {
              ::unlink(dismiss_marker.c_str());
              nestvm::runtime::DebugDialogProbeDismiss(s);
              ProgressAppend("dialog probe: dismiss");
            }
          }
          // 主线程消息泵（Handler post 派发；guest 线程任务经调度等待点运行）
          session_loops++;
          auto pump_t0 = std::chrono::steady_clock::now();
          std::string pump_err;
          size_t pumped = 0;
          if (!ui_dispatcher.PumpMessages(&pump_err, &pumped) &&
              !pump_err.empty()) {
            ProgressAppend("session pump error: " + pump_err);
          }
          bool stopping_after_pump = false;
          {
            std::lock_guard<std::mutex> lk(g_session_state.mu);
            stopping_after_pump = g_session_state.stop_requested;
          }
          if (!stopping_after_pump &&
              (nestvm::runtime::HasPendingActivityLaunch() ||
               nestvm::runtime::HasPendingActivityFinish())) {
            ProgressAppend("session activity resume: starting");
            nestvm::bridge::ResetUiBridgeProtocol();
            bool resumed = run->driver->ResumePendingActivities();
            if (!resumed) {
              ProgressAppend("session activity resume failed: " + run->driver->error());
            } else {
              activity = run->driver->activity();
              content = nestvm::runtime::ResolveActivityContentView(s, activity);
              if (content != nullptr) {
                nestvm::runtime::SetDialogHostView(content, run->width, run->height);
                // RunFirstFramePipeline 的 firstFrame.present 已把新 Activity 的
                // 全量树通过同一个 run->ui 导出（此前 ResetUiBridgeProtocol 已清
                // 基线）：直接复用这份 envelope 入队，省掉一次重复的
                // BuildSnapshot + BuildSceneFrame + 序列化（首帧关键路径）。
                auto presented_full = run->ui->last_view_tree_shared();
                bool exported = presented_full != nullptr && !presented_full->empty();
                if (!exported) {
                  last_snap = nestvm::framework::BuildSnapshotFromGuest(s, content);
                  exported = nestvm::framework::ExportViewTreeFromSnapshot(
                      &s, content, run->width, run->height, run->ui, last_snap);
                  presented_full = run->ui->last_view_tree_shared();
                } else {
                  last_snap = nestvm::framework::BuildSnapshotFromGuest(s, content);
                }
                if (nestvm::runtime::VerboseDiagnosticsEnabled()) {
                  nestvm::framework::DumpGuestViewTreeForDiag(content, "activity-resume", 120);
                }
                std::vector<uint8_t> full =
                    exported && presented_full != nullptr ? *presented_full : std::vector<uint8_t>();
                if (!full.empty()) {
                  session_presented++;
                  if (auto process = nestvm::session::CurrentAppProcess()) {
                    std::lock_guard<std::mutex> snapshot_lock(process->snapshot_mu);
                    process->last_view_tree = presented_full;
                  }
                  {
                    std::lock_guard<std::mutex> lk(g_session_state.mu);
                    g_session_state.frames.push_back(std::move(full));
                  }
                  // 首帧入队后、关键路径之外补跑焦点回调与旧 Activity 延迟收尾。
                  nestvm::framework::RunPostFirstFrameFocusDispatch(s, activity, content,
                                                                    run->width, run->height);
                }
              }
            }
            // 无论是否发生切换，只要还有被延后收尾的旧 Activity，就在帧入队后结算。
            if (run->driver->HasDeferredActivityRetire()) {
              run->driver->RunDeferredActivityRetire();
            }
          }
          auto pump_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                             std::chrono::steady_clock::now() - pump_t0)
                             .count();
          if (session_loops == 80 && content != nullptr) {
            nestvm::framework::DumpGuestViewTreeForDiag(content, "tick80", 2500);
          }
          if (session_loops % 40 == 0) {
            char diag_buf[8] = {0};
            if (__system_property_get("debug.nestvm.threaddiag", diag_buf) > 0 &&
                diag_buf[0] == '1') {
              nestvm::runtime::DumpActiveGuestThreadsDiag();
            }
            ProgressAppend("session loop " + std::to_string(session_loops) + " pump=" +
                           std::to_string(pump_ms) + "ms msgs=" + std::to_string(pumped) +
                           " idle=" + std::to_string(nestvm::runtime::IdleHandlerRuns(s)) +
                           " presented=" + std::to_string(session_presented) +
                           " chp=" + std::to_string(ui_dispatcher.has_pending_frame_work()) +
                           " lreq=" + std::to_string(nestvm::runtime::GuestLayoutRequestPending(s)) +
                           " dreq=" + std::to_string(nestvm::runtime::GuestDrawRequestPending(s)) +
                           " fp=" + std::to_string(
                               std::chrono::duration_cast<std::chrono::milliseconds>(
                                   fast_poll_until - tick_now).count()));
          }
          // AOSP Choreographer doFrame 口径：requestLayout/invalidate 置脏
          // 或视图树变化 → 本帧 traversal（measure/layout/draw + observer
          // 派发）。异步 UI（ViewPager/RecyclerView adapter 绑定、延迟
          // addView）全靠这个循环产生子视图。
          // Scrolling containers advance before the dirty check so scroller
          // listeners can publish a new visual state on every frame.
          nestvm::framework::DispatchViewComputeScroll(s, content);
          // 帧槽：自上一帧边界以来至多出一帧。槽已用且未到新边界时本 tick 既不
          // traversal 也不出帧，但绝不能消费脏标记 —— 否则被推迟的
          // requestLayout/invalidate 会在下一边界丢失，画面停在旧状态。
          const bool frame_slot_free = frame_boundary || frame_slots_used == 0;
          bool layout_dirty = nestvm::runtime::GuestLayoutRequestPending(s);
          bool draw_dirty = nestvm::runtime::GuestDrawRequestPending(s);
          if (frame_slot_free) {
            layout_dirty = nestvm::runtime::TakeGuestLayoutRequest(s);
            draw_dirty = nestvm::runtime::TakeGuestDrawRequest(s);
          }
          bool invalidated = layout_dirty || draw_dirty;
          // Input handlers run inside this tick. Guarantee one traversal after
          // any injected interaction so listeners that mutate view state before
          // scheduling their own invalidation still produce a visible frame.
          const bool had_input =
              object_click != 0 || adapter_object != 0 || selection_object != 0
              || long_object != 0 || text_object != 0 || seek_object != 0
              || rating_object != 0 || scroll_object != 0
              || drawer_object != 0 || menu_object != 0
              || fields_object != 0 || popup_token != 0 || !touch_events.empty()
              || !key_events.empty() || !generic_motion_events.empty()
              || !webview_events.empty();
          if (had_input) {
            // AOSP：输入事件处理完就在下一次 vsync 做 traversal（本 tick 内完成），
            // 不再人为把输入帧挡在 1.5s 窗口之外 —— 那样拖拽期间画面不刷新，
            // 手感就是"下拉很久才有反应"。触摸/语义输入与 measure/layout/draw
            // 同帧完成，脏标记照常由控件自身的 requestLayout/invalidate 决定。
            fast_poll_until = tick_now + std::chrono::milliseconds(300);
            poll_deadline = tick_now + std::chrono::milliseconds(1200);
          }
          // Raw touch already carries a host-side visual update for many
          // reflected views (DrawerLayout, Toolbar, etc.). Do not block the
          // input frame on a full recursive measure/layout pass; the next idle
          // pass reconciles any placement changes.
          // 语义性抽屉开合（回灌通道注入）必须当帧走一次 measure/layout：
          // 开抽屉总伴随触摸事件，此前被 defer_traversal 清脏，抽屉内容在离屏
          // 状态下测量一次后再也没有重新测量 —— 实测 header 容器恒为 192
          // （= padding 120 + 标题 72，副标题 47 从未进入父容器测量），
          // 而直装是 265。
          // 语义性抽屉开合（回灌通道注入）：记一次待补 traversal。开抽屉总伴随
          // 触摸事件，此前该帧被 defer_traversal 清脏，抽屉内容在离屏状态下测量
          // 一次后再没重新测量 —— 实测 header 容器恒为 192（= padding 120 +
          // 标题 72，副标题 47 从未进入父容器测量），直装是 265。
          if (drawer_object != 0) drawer_traversal_pending = true;
          // 段切换（抽屉菜单项点击）是语义性布局变更：新 section 从 GONE 变
          // VISIBLE，必须马上测一次，否则要等 fast_frames_until（点击时按
          // had_input 设成 +1500ms）到期才补 traversal —— 实测表现就是
          // "点菜单进去先整块空白，过 1~2 秒画面才出来"。这里把输入窗口就地
          // 收短，让下一个非触摸帧立刻补测（当帧仍带触摸事件，不重入）。
          // 输入不再延后 traversal（defer_traversal 移除）：拖拽/惯性帧与
          // measure/layout/draw/present 在同一 tick 内完成，与直装 ViewRootImpl
          // 的 input → vsync → performTraversals 节奏一致。
          const bool defer_traversal = false;
          const bool forced_traversal =
              (drawer_traversal_pending || layout_traversal_pending) && !defer_traversal;
          const bool probe_due = invalidated || had_input || forced_traversal ||
              tick_now < fast_poll_until ||
              tick_now - last_idle_probe >= std::chrono::milliseconds(1000);
          const auto diag_probe_t0 = std::chrono::steady_clock::now();
          long long diag_probe_snap_ms = 0, diag_trav_ms = 0, diag_listener_ms = 0,
                    diag_trav2_ms = 0, diag_final_snap_ms = 0, diag_export_ms = 0,
                    diag_diff_ms = 0;
          bool performed_traversal = false;
          std::string touch_seq;
          for (const nestvm::session::TouchEvent& te : touch_events) {
            if (touch_seq.size() < 96) {
              touch_seq += std::to_string(te.action & 0xff);
              touch_seq += " ";
            }
          }
          auto diag_ms = [](auto a, auto b) {
            return (long long)std::chrono::duration_cast<std::chrono::milliseconds>(b - a).count();
          };
          // 帧槽已用且未到新边界时把 traversal/快照/出帧推迟到下一边界，避免输入
          // 或消息洪水期间以高于刷新率的速度反复出帧（宿主队列被冲垮后只能全量
          // 重基）。脏标记保持 pending，由下一边界消费。
          if (probe_due && frame_slot_free) {
            // Keep the idle path to one snapshot. A forced input traversal
            // already knows it needs a new snapshot, so avoid the expensive
            // pre-traversal probe in that case.
            // 交互后的动画窗口里视图树每帧都在变：探针这次 4ms 的 walk 只会
            // 得到「确实变了」，随后还要再 walk 一次出帧 —— 直接走 traversal
            // 省掉一次全量快照（实测抽屉滑动期每帧 15ms 里 4ms 是白花）。
            const bool animating = tick_now < fast_poll_until;
            nestvm::bridge::ViewSnapshot probe;
            bool tree_changed = false;
            // 只有「本帧确定要 traversal、绝不需要用探针出帧」时才跳过；
            // defer 帧没有 traversal，跳过后 snap 会是空快照，Diff 会算出
            // 整树删除的假操作。
            if (defer_traversal || (!animating && !invalidated)) {
              auto ts = std::chrono::steady_clock::now();
              probe = nestvm::framework::BuildSnapshotFromGuest(s, content);
              diag_probe_snap_ms = diag_ms(ts, std::chrono::steady_clock::now());
              auto td = std::chrono::steady_clock::now();
              tree_changed =
                  !nestvm::bridge::DiffSnapshots(last_snap, probe).ops.empty();
              diag_diff_ms += diag_ms(td, std::chrono::steady_clock::now());
            }
            if (!defer_traversal &&
                (invalidated || tree_changed || forced_traversal || animating)) {
              // 本 tick 已付出 traversal/快照代价：占用帧槽，下一边界前不再重复。
              frame_slots_used = 1;
              drawer_traversal_pending = false;
              layout_traversal_pending = false;
              // AOSP ViewRootImpl: 只有 requestLayout/窗口变化才 measure+layout；
              // 动画/Choreographer 帧只重绘。
              const bool need_layout = layout_dirty || forced_traversal;
              auto tt = std::chrono::steady_clock::now();
              performed_traversal = true;
              nestvm::framework::PerformTraversals(s, content, run->width, run->height,
                                                  need_layout);
              diag_trav_ms = diag_ms(tt, std::chrono::steady_clock::now());
              auto tl = std::chrono::steady_clock::now();
              if (need_layout) {
                // AOSP: dispatchOnGlobalLayout 只在真正完成 layout 后派发。
                nestvm::runtime::DispatchViewTreeGlobalLayout(s, content);
              }
              // AOSP: dispatchOnPreDraw 属于绘制阶段（每帧 draw 前均派发）。
              nestvm::runtime::DispatchViewTreePreDraw(s, content);
              diag_listener_ms = diag_ms(tl, std::chrono::steady_clock::now());
              // Global-layout/pre-draw listeners may dirty the tree. Only pay
              // for the second measure/layout pass when they actually did so.
              if (need_layout && nestvm::runtime::TakeGuestLayoutRequest(s) && !had_input) {
                auto tt2 = std::chrono::steady_clock::now();
                nestvm::framework::PerformTraversals(s, content, run->width, run->height, true);
                diag_trav2_ms = diag_ms(tt2, std::chrono::steady_clock::now());
              }
            }
            // 视图树变化 -> present（mirror 出 patch）并入队
            auto tfs = std::chrono::steady_clock::now();
            nestvm::bridge::ViewSnapshot snap =
                (!defer_traversal && (invalidated || tree_changed || animating))
                    ? nestvm::framework::BuildSnapshotFromGuest(s, content)
                    : std::move(probe);
            if (!defer_traversal && (invalidated || tree_changed || animating))
              diag_final_snap_ms = diag_ms(tfs, std::chrono::steady_clock::now());
            auto td2 = std::chrono::steady_clock::now();
            nestvm::bridge::ViewPatch patch =
                nestvm::bridge::DiffSnapshots(last_snap, snap);
            diag_diff_ms += diag_ms(td2, std::chrono::steady_clock::now());
            if (nestvm::runtime::VerboseDiagnosticsEnabled() && session_loops % 60 == 0 &&
                !patch.ops.empty()) {
              std::string kinds;
              for (size_t oi = 0; oi < patch.ops.size() && oi < 6; ++oi) {
                const auto& op = patch.ops[oi];
                kinds += std::to_string((int)op.op) + ":" + std::to_string(op.handle.object_id) +
                         ":" + op.class_name + "(";
                for (size_t pi = 0; pi < op.props.size() && pi < 4; ++pi)
                  kinds += std::to_string(op.props[pi].key) + ",";
                kinds += ") ";
              }
              __android_log_print(ANDROID_LOG_INFO, "NestVmFrame",
                  "n=%lld dirty=%d anim=%d ops=%zu snap=%zu fast=%lld kinds=%s",
                  (long long)session_loops, (int)invalidated, (int)animating,
                  patch.ops.size(), snap.nodes().size(),
                  (long long)std::chrono::duration_cast<std::chrono::milliseconds>(
                      fast_poll_until - std::chrono::steady_clock::now()).count(),
                  kinds.c_str());
            }
            if (session_loops == 79 || session_loops == 80 || session_loops == 81) {
              __android_log_print(ANDROID_LOG_INFO, "NestVmRender",
                  "diag tick=%lld dirty=%d probe_due=%d changed=%d defer=%d ops=%zu snap=%zu last=%zu",
                  (long long)session_loops, (int)layout_dirty, (int)probe_due,
                  (int)tree_changed, (int)defer_traversal, patch.ops.size(),
                  snap.nodes().size(), last_snap.nodes().size());
            }
            if (!patch.ops.empty()) {
              // 只要树还在变就续期：抽屉滑动的真实时长由 guest 动画决定
              // （实测 >300ms），固定窗口会让后半段退回 1s 空闲探测 ——
              // 画面就"滑到一半停住、一秒后再弹到位"。上限 poll_deadline
              // 防止常变节点把循环永久钉在 60fps。
              {
                const auto extend = tick_now + std::chrono::milliseconds(300);
                fast_poll_until = extend < poll_deadline ? extend : poll_deadline;
              }
              auto te = std::chrono::steady_clock::now();
              bool exported = nestvm::framework::ExportViewTreeFromSnapshot(
                      &s, content, run->width, run->height, run->ui, snap);
              diag_export_ms = diag_ms(te, std::chrono::steady_clock::now());
              if (session_loops == 79 || session_loops == 80 || session_loops == 81) {
                __android_log_print(ANDROID_LOG_INFO, "NestVmRender", "diag tick=%lld export=%d",
                    (long long)session_loops, (int)exported);
              }
              if (exported) {
                // 真正出帧即占满本边界的帧槽。
                frame_slots_used = 1;
                last_snap = std::move(snap);
                bool overflow = false;
                {
                  std::lock_guard<std::mutex> lk(g_session_state.mu);
                  // A full Scene frame can replace every queued patch. Keep the
                  // queue short so a briefly busy host cannot replay stale
                  // animation frames and feel input as delayed.
                  overflow = g_session_state.frames.size() > 8;
                  if (overflow) g_session_state.frames.clear();
                }
                if (overflow) {
                  // 队列防线：宿主滞后太多 -> 重置 mirror 并出全量快照重基
                  nestvm::bridge::ResetUiBridgeProtocol();
                  if (nestvm::render::ViewTreeExporterFn exp2 =
                          nestvm::render::GetViewTreeExporter()) {
                    exp2(&s, content, run->width, run->height, run->ui);
                    last_snap = nestvm::framework::BuildSnapshotFromGuest(s, content);
                  }
                }
                std::vector<uint8_t> env = run->ui->last_view_tree();
                session_presented++;
                if (auto process = nestvm::session::CurrentAppProcess()) {
                  std::lock_guard<std::mutex> snapshot_lock(process->snapshot_mu);
                  process->last_view_tree = run->ui->last_view_tree_shared();
                }
                std::lock_guard<std::mutex> lk(g_session_state.mu);
                g_session_state.frames.push_back(std::move(env));
              }
            }
            last_idle_probe = tick_now;
            if (had_input || performed_traversal || !patch.ops.empty()) {
              last_ui_activity = tick_now;
            }
            const long long diag_total = diag_probe_snap_ms + diag_trav_ms + diag_listener_ms +
                diag_trav2_ms + diag_final_snap_ms + diag_export_ms + diag_diff_ms;
            if (diag_total >= 120) {
              __android_log_print(ANDROID_LOG_INFO, "NestVmFrameTiming",
                  "tick=%lld total=%lld probeSnap=%lld trav=%lld listener=%lld trav2=%lld "
                  "snap=%lld diff=%lld export=%lld ops=%zu anim=%d inval=%d",
                  (long long)session_loops, diag_total, diag_probe_snap_ms, diag_trav_ms,
                  diag_listener_ms, diag_trav2_ms, diag_final_snap_ms, diag_diff_ms,
                  diag_export_ms, (size_t)0, (int)animating, (int)invalidated);
            }
          }
          // 阻塞式 Looper 事件循环（对齐原生 MessageQueue.next/epoll 唤醒）：
          // 有活立刻回环，不人为 sleep；只有真正空闲才阻塞到
          // min(下一条消息 when, 动画 VSYNC 截止 16ms, 1s 空闲探测)，
          // 输入、消息入队、停止都会经 eventfd 立即唤醒。
          const auto wait_now = std::chrono::steady_clock::now();
          const bool traversal_pending =
              drawer_traversal_pending || layout_traversal_pending;
          const bool layout_requested_now =
              nestvm::runtime::GuestLayoutRequestPending(s) ||
              nestvm::runtime::GuestDrawRequestPending(s);
          const bool animation_active = wait_now < fast_frames_until ||
                                        wait_now < fast_poll_until ||
                                        choreographer_pending || layout_requested_now ||
                                        traversal_pending;
          // 本 tick 因帧槽已用而推迟了出帧工作：必须等下一帧边界，不能因为
          // 「本 tick 有输入/消息」就立刻空转（那样会一直等不到边界）。
          const bool frame_deferred = probe_due && !frame_slot_free;
          const bool need_immediate =
              stop || reset_ui || ((had_input || pumped > 0) && !frame_deferred);
          long long wait_deadline_ms = 0;
          int64_t scheduled_delay_ms = -1;
          if (!need_immediate) {
            if (animation_active || frame_deferred) {
              // 等下一帧边界：宿主驱动时边界由 nativeBeginFrame 经 eventfd 唤醒，
              // deadline 取上一边界 +21ms 作为信号迟到的兜底；宿主未驱动时按 16ms
              // 自时钟推进。旧口径是「本 tick 结束后相对睡 16ms」，与宿主轮询
              // 各自漂移会产生拍频抖动。
              const auto boundary_at =
                  last_boundary_tick +
                  std::chrono::milliseconds(host_driven ? 21 : 16);
              if (boundary_at <= wait_now) {
                // 兜底边界已到期：立刻回环，下一 tick 按时间判定消费它。
                wait_deadline_ms = 0;
              } else {
                const auto remain_ms =
                    std::chrono::duration_cast<std::chrono::milliseconds>(
                        boundary_at - wait_now)
                        .count();
                wait_deadline_ms =
                    nestvm::runtime::VmThreadNowMs() + (remain_ms > 0 ? remain_ms : 0);
              }
            } else {
              bool has_due = false;
              scheduled_delay_ms = nestvm::runtime::NextLooperMessageDelayMs(s, &has_due);
              if (scheduled_delay_ms < 0) scheduled_delay_ms = 0;
              if (!has_due) scheduled_delay_ms = 1000;
              if (scheduled_delay_ms > 1000) scheduled_delay_ms = 1000;
              wait_deadline_ms =
                  nestvm::runtime::VmThreadNowMs() + scheduled_delay_ms;
            }
          }
          const auto diag_wait_t0 = std::chrono::steady_clock::now();
          if (had_input || performed_traversal) {
            const long long tick_total_ms =
                std::chrono::duration_cast<std::chrono::milliseconds>(diag_wait_t0 -
                                                                      tick_now)
                    .count();
            if (nestvm::runtime::VerboseDiagnosticsEnabled() ||
                nestvm::runtime::PerfDiagnosticsEnabled()) {
              __android_log_print(ANDROID_LOG_INFO, "NestVmTick",
                  "in=%d trav=%d begin=%lld touch=%lld[%s] loop=%lld probe=%lld travms=%lld "
                  "lis=%lld trav2=%lld snap=%lld diff=%lld exp=%lld pump=%lld(%zu) total=%lld",
                  (int)had_input, (int)performed_traversal, (long long)diag_frame_ms,
                  (long long)diag_touch_ms, touch_seq.c_str(),
                  std::chrono::duration_cast<std::chrono::milliseconds>(diag_touch_t0 -
                                                                        tick_now)
                      .count(),
                  diag_probe_snap_ms, diag_trav_ms, diag_listener_ms, diag_trav2_ms,
                  diag_final_snap_ms, diag_diff_ms, diag_export_ms, (long long)pump_ms,
                  pumped, tick_total_ms);
            }
          }
          ui_dispatcher.ExitUiTask();
          // 主动 GC 空闲窗口：无待处理输入/遍历/绘制请求，且界面自最近一次
          // 可见变化起静止 >=200ms 时，在阻塞等待前执行挂起的标记清扫，
          // 避免在列表滚动、惯性滑动或布局帧中打断 UI 线程。
          if (!need_immediate && !traversal_pending && !layout_requested_now &&
              wait_now - last_ui_activity >= std::chrono::milliseconds(200) &&
              s.heap != nullptr && s.heap->TakePendingProactiveGc()) {
            nestvm::gc::CollectGarbage(s);
          }
          {
            void* self = nestvm::runtime::VmThreadCurrentHandle();
            {
              std::lock_guard<std::mutex> lk(g_session_state.mu);
              g_session_state.waiting_task = self;
              // 只有在等下一帧边界（动画/布局/绘制/推迟出帧）时才认 vsync 唤醒；
              // 等 Looper 消息或纯空闲时不该被 vsync 叫醒空转。
              g_session_state.frame_work_pending.store(
                  animation_active || frame_deferred, std::memory_order_release);
            }
            nestvm::runtime::VmThreadWaitEventLoop(self, wait_deadline_ms,
                                                  SessionWakePred,
                                                  &g_session_state);
            {
              std::lock_guard<std::mutex> lk(g_session_state.mu);
              g_session_state.waiting_task = nullptr;
              // 唤醒已消费：清掉「非输入唤醒」标志，否则谓词会一直为真而空转。
              g_session_state.wake_pending.store(false, std::memory_order_release);
            }
          }
        }
        nestvm::runtime::GuestEventLoopClose();
        {
          std::lock_guard<std::mutex> lk(g_session_state.mu);
          g_session_state.active = false;
          // 会话循环已结束就立刻清 running：RunAppProcess 的收尾（等残留 guest
          // 线程退出）实测会挂住不返回，running 若只由它清，宿主会永远认为进程
          // 还在跑——launch_app 一直返回 already_running、openGuestApp 走恢复
          // 分支、输入投给 active=false 的死会话，画面停在最后一帧。
          g_session_state.running = false;
          g_session_state.frames.clear();
        }
        {
          bool stop_req = false;
          bool self_exit = false;
          bool relaunch = false;
          {
            std::lock_guard<std::mutex> lk(g_session_state.mu);
            stop_req = g_session_state.stop_requested;
            self_exit = g_session_state.self_exited;
            relaunch = g_session_state.relaunch_requested;
          }
          char why[192];
          std::snprintf(why, sizeof(why),
                        "session: stop reason stop_requested=%d self_exited=%d relaunch=%d",
                        stop_req ? 1 : 0, self_exit ? 1 : 0, relaunch ? 1 : 0);
          ProgressAppend(why);
        }
        ProgressAppend("session: stopped");
      }
    }
    // 收卷：生命周期链完成即停调度器（残留 guest 线程不拖住 RunGuestMain）
    nestvm::runtime::RequestGuestSessionStop();
    return true;
  });
  __android_log_print(ANDROID_LOG_INFO, "NestVmThreadDrain",
                      "run_guest_main_returned host_tid=%d ok=%d", (int)::gettid(),
                      (int)ok);
  nestvm::runtime::SetLibraryLoader(previous_loader);
  nestvm::runtime::SetNamedMemoryMapper(previous_mapper);
  // 会话/生命周期收尾：清理 guest 线程上下文表（g_ctx_by_task 等跨 VM 残留
  // 会让下一次 RunGuestMain 的新 task 句柄命中旧堆 Thread peer —— dirty
  // intrinsic outside-heap。考卷入口同口径）。
  nestvm::runtime::GuestRuntimeReset(run->state);
  DeactivateExamContext(&ctx, prev_exam);
  if (!ok) {
    if (error != nullptr) *error = nestvm::runtime::GuestRunFailureReason();
    return false;
  }
  return true;
}


// System.load(路径) 缺失时按 basename 回落 nativeLibDir（安装布局等价语义：
// guest 全路径指向的 nativeLibraryDir 即本 VM 的 files/nativeLibDir）。
std::string ResolveSoPath(ExamDeviceContext* ctx, const std::string& name, LibLoadRecord* rec,
                          std::string* error) {
  if (name.find('/') != std::string::npos) {
    if (FileExists(name)) {
      rec->extract = "resolved as given path";
      return name;
    }
    // 绝对 guest 路径（如 RSo 解压到 /data/user/0/<pkg>/files/... 后
    // System.load(guestPath)）：经 VFS 投影到宿主应用数据目录。
    const std::string host_path = nestvm::runtime::VmPathToHost(name);
    if (host_path != name && FileExists(host_path)) {
      rec->extract = "resolved guest path " + name + " -> " + host_path;
      return host_path;
    }
  }
  const std::string base = BaseName(name);
  // Android Runtime.loadLibrary0 语义：先经调用方 ClassLoader.findLibrary 解析
  // （BaseDexClassLoader/DexPathList 的 nativeLibraryPathElements /
  // nativeLibraryDirectories，反射注入的搜索目录排在最前），命中即按该路径加载。
  if (ctx->state != nullptr && ctx->app_loader != nullptr) {
    const std::string guest_resolved =
        nestvm::runtime::FindNativeLibraryViaClassLoader(*ctx->state, ctx->app_loader, base);
    if (!guest_resolved.empty()) {
      const std::string host_resolved = nestvm::runtime::VmPathToHost(guest_resolved);
      if (!host_resolved.empty() && FileExists(host_resolved)) {
        rec->extract = "resolved via ClassLoader nativeLibraryPaths: " + guest_resolved;
        return host_resolved;
      }
    }
  }
  std::string path = ctx->native_lib_dir + "/" + base;
  const ApkSoEntry* e = ctx->so_index.Find(base);
  if (e == nullptr) {
    if (FileExists(path)) {
      rec->extract = name.find('/') != std::string::npos
                         ? "basename fallback from " + name + " (already in nativeLibDir)"
                         : "already in nativeLibDir";
      return path;
    }
    *error = "couldn't find " + name + " (no " + std::string(kAbiDir) + base +
             " in APK; not in nativeLibDir)";
    return "";
  }
  // 已存在且大小一致的解压产物直接复用，避免 System.loadLibrary 幂等重入
  // 时重复提取覆盖正在被 ELF 懒加载 mmap 的文件（截断会引发 SIGBUS）。
  if (FileExists(path)) {
    struct stat pst {};
    if (::stat(path.c_str(), &pst) == 0 &&
        static_cast<uint64_t>(pst.st_size) == e->uncomp_size) {
      rec->extract = "already extracted " + std::to_string(e->uncomp_size) + " bytes";
      return path;
    }
  }
  std::string xerr;
  EnsureDirRecursive(ctx->native_lib_dir);
  if (!ctx->so_index.ExtractTo(*e, path, &xerr)) {
    *error = "extract " + e->name + " -> " + path + " failed: " + xerr;
    return "";
  }
  rec->extract = "extracted " + std::to_string(e->uncomp_size) + " bytes from " + e->name +
                 (name.find('/') != std::string::npos ? " (basename fallback from " + name + ")"
                                                      : "");
  return path;
}

bool ExtractNativeDependencies(ExamDeviceContext* ctx, const std::string& path,
                               std::set<std::string>* visiting,
                               std::string* error) {
  if (ctx == nullptr || visiting == nullptr) {
    *error = "native dependency resolver is unavailable";
    return false;
  }
  if (!visiting->insert(path).second) return true;
  {
    std::lock_guard<std::mutex> lock(ctx->native_deps_mutex);
    if (ctx->native_deps_checked.find(path) != ctx->native_deps_checked.end()) {
      return true;
    }
  }
  std::ifstream input(path, std::ios::binary | std::ios::ate);
  if (!input) {
    *error = "cannot read native dependency: " + path;
    return false;
  }
  const std::streamoff file_size = input.tellg();
  if (file_size < 0) {
    *error = "cannot size native dependency: " + path;
    return false;
  }
  std::vector<uint8_t> bytes(static_cast<size_t>(file_size));
  input.seekg(0, std::ios::beg);
  if (!bytes.empty() &&
      !input.read(reinterpret_cast<char*>(bytes.data()), file_size)) {
    *error = "cannot read native dependency: " + path;
    return false;
  }
  std::vector<std::string> dependencies;
  if (!nestvm::nativevm::ElfImage::ReadDependencies(bytes, &dependencies, error)) {
    return false;
  }
  static const std::set<std::string> kPlatformLibraries = {
      "libc.so", "libm.so", "libdl.so", "liblog.so", "libandroid.so",
      "libjnigraphics.so", "libEGL.so", "libGLESv1_CM.so", "libGLESv2.so",
      "libGLESv3.so", "libz.so", "libstdc++.so", "libnativehelper.so",
      "ld-android.so", "libOpenSLES.so", "libOpenMAXAL.so", "libaaudio.so",
      "libamidi.so", "libcamera2ndk.so", "libmediandk.so",
      "libnativewindow.so", "libneuralnetworks.so", "libRS.so",
      "libsync.so", "libvulkan.so", "libbinder_ndk.so", "libicu.so",
      "libicui18n.so", "libicuuc.so", "libwebviewchromium_plat_support.so",
      "libclang_rt.hwasan-aarch64-android.so",
  };
  for (const std::string& dependency : dependencies) {
    if (kPlatformLibraries.find(dependency) != kPlatformLibraries.end()) {
      continue;
    }
    std::string target;
    const size_t slash = path.find_last_of('/');
    if (slash != std::string::npos) {
      const std::string sibling = path.substr(0, slash + 1) + dependency;
      if (FileExists(sibling)) target = sibling;
    }
    if (target.empty() && !ctx->solib_dir.empty()) {
      const std::string solib_candidate = ctx->solib_dir + "/" + dependency;
      if (FileExists(solib_candidate)) target = solib_candidate;
    }
    if (target.empty()) {
      target = ctx->native_lib_dir + "/" + dependency;
      if (!FileExists(target)) {
        const ApkSoEntry* entry = ctx->so_index.Find(dependency);
        if (entry == nullptr) {
          *error = "DT_NEEDED missing from APK: " + dependency +
                   " (required by " + path + ")";
          return false;
        }
        if (!ctx->so_index.ExtractTo(*entry, target, error)) return false;
      }
    }
    if (!ExtractNativeDependencies(ctx, target, visiting, error)) return false;
  }
  {
    std::lock_guard<std::mutex> lock(ctx->native_deps_mutex);
    ctx->native_deps_checked.insert(path);
  }
  return true;
}

// guest 异常归因串（descriptor: detailMessage，cause 链 ≤4 级；loadLibrary 段
// <clinit> 失败定位用——erroneous 收口后归因要落到底层 cause）。
std::string DescribeGuestException(nestvm::runtime::ObjHeader* ex) {
  std::string out;
  nestvm::runtime::ObjHeader* cur = ex;
  for (int depth = 0; cur != nullptr && cur->klass != nullptr && depth < 4; depth++) {
    if (depth > 0) out += " <- ";
    out += cur->klass->descriptor;
    nestvm::runtime::VObject* eo = reinterpret_cast<nestvm::runtime::VObject*>(cur);
    nestvm::runtime::ObjHeader* cause = nullptr;
    for (nestvm::runtime::VClass* kk = eo->klass; kk != nullptr; kk = kk->super_class) {
      for (const auto& f : kk->instance_fields) {
        if (f.name == "detailMessage") {
          nestvm::runtime::ObjHeader* s = nullptr;
          std::memcpy(&s, eo->field_data() + f.offset, sizeof(s));
          if (s != nullptr) {
            out += ": " + static_cast<nestvm::runtime::VString*>(s)->ToModifiedUtf8();
          }
        } else if (f.name == "cause" && cause == nullptr) {
          std::memcpy(&cause, eo->field_data() + f.offset, sizeof(cause));
        }
      }
    }
    if (cause == cur) cause = nullptr;  // cause 默认自指（未 initCause）
    if (cause == nullptr) {
      // InvocationTargetException.target（反射构造器/方法包装的根因）
      for (nestvm::runtime::VClass* kk = eo->klass; kk != nullptr; kk = kk->super_class) {
        for (const auto& f : kk->instance_fields) {
          if (f.name == "target") {
            std::memcpy(&cause, eo->field_data() + f.offset, sizeof(cause));
            break;
          }
        }
        if (cause != nullptr) break;
      }
    }
    cur = cause;
  }
  return out;
}

void ResetDeviceLibraryLoaderMutexAfterForkChild() {
  g_device_library_load_mutex.ResetAfterForkChild();
}

// LibraryLoader 实装（docs 07 章 16.2 设备端）：真 loader，不伪造。
bool DeviceLibraryLoader(const std::string& name, std::string* error) {
  // System.loadLibrary 可能被多个 guest 线程并发调用（如 provider 初始化期与
  // 启动工作线程同时触发）。AOSP linker 对 dlopen 串行化并支持同线程重入；
  // 这里同样串行化整段解析/提取/加载，避免并发修改已加载库表与 ELF 重定位。
  std::lock_guard<nestvm::nativevm::ForkSafeRecursiveMutex> load_lock(
      g_device_library_load_mutex);
  ExamDeviceContext* ctx = CurrentExam();
  LibLoadRecord rec;
  rec.name = name;
  if (ctx == nullptr || ctx->vm == nullptr || ctx->env == nullptr) {
    *error = "exam device loader not armed";
    return false;
  }
  std::string path = ResolveSoPath(ctx, name, &rec, error);
  if (path.empty()) {
    rec.detail = *error;
    rec.ok = false;
    ProgressAppend("native load FAIL " + name + ": " + *error);
    ctx->log.push_back(std::move(rec));
    return false;
  }
  rec.path = path;
  ProgressAppend("native load " + name + " -> " + path);
  // AOSP System.loadLibrary 幂等：已加载 .so 直接复用，不重复提取依赖/解析 ELF。
  if (ctx->vm->natives.FindLoadedGuestLibrary(path) != nullptr) {
    rec.ok = true;
    rec.detail = "already loaded";
    ctx->log.push_back(std::move(rec));
    return true;
  }
  const bool zstd_diag = name.find("zstd") != std::string::npos;
  if (zstd_diag) ProgressAppend("native load zstd start");
  std::set<std::string> dependency_visiting;
  if (!ExtractNativeDependencies(ctx, path, &dependency_visiting, error)) {
    rec.detail = *error;
    rec.ok = false;
    ProgressAppend("native load FAIL " + name + ": " + *error);
    ctx->log.push_back(std::move(rec));
    return false;
  }

  // Guest ELF -> Guest CPU -> Guest JNI_OnLoad。CrashGuard 只负责记录 Guest
  // VM 内的失败，不允许转交宿主 loader 执行。
  ExamDeviceContext* current = CurrentExam();
  const std::string package_name =
      current != nullptr && current->package_name_str != nullptr
          ? reinterpret_cast<nestvm::runtime::VString*>(
                current->package_name_str)->ToModifiedUtf8()
          : std::string();
  auto app_process = nestvm::session::CurrentAppProcess();
  const uint32_t virtual_pid =
      app_process == nullptr ? 0
                             : static_cast<uint32_t>(app_process->native_pid);
  const uint32_t virtual_parent_pid =
      app_process == nullptr
          ? static_cast<uint32_t>(
                nestvm::session::AppProcess::kGuestVmInitPid)
          : static_cast<uint32_t>(app_process->virtual_parent_pid);
  const uint32_t virtual_uid =
      app_process == nullptr ? 0
                             : static_cast<uint32_t>(app_process->native_uid);
  ctx->vm->natives.SetGuestProcessIdentity(
      package_name, nestvm::runtime::GetContextDataDir(), virtual_pid,
      virtual_parent_pid, virtual_uid,
      &AllocateGuestChildPid, nullptr,
      nestvm::runtime::GetContextApkPath());
  if (zstd_diag) ProgressAppend("native load zstd extract ok");
  CrashGuard guard;
  std::string load_error;
  const bool pending_before = ctx->state->HasPendingException();
  bool loaded = guard.Run(
      [&](std::string* e) {
        return ctx->vm->natives.LoadGuestNativeLibrary(
            ctx->env, path, ctx->app_loader, e);
      },
      &load_error);
  const bool pending_after = ctx->state->HasPendingException();
  if (name.find("zstd") != std::string::npos || pending_before || pending_after ||
      (!loaded && !load_error.empty())) {
    std::string pend_desc;
    if (pending_after && ctx->state->pending_exception != nullptr) {
      pend_desc = DescribeGuestException(ctx->state->pending_exception);
    }
    ProgressAppend("native load diag " + name + ": loaded=" +
                   (loaded ? "1" : "0") + " pending_before=" +
                   (pending_before ? "1" : "0") + " pending_after=" +
                   (pending_after ? "1" : "0") + " err=" + load_error +
                   " exc=" + pend_desc);
  }
  if (!loaded) {
    *error = load_error;
    rec.detail = std::move(load_error);
    rec.ok = false;
    ProgressAppend("native load FAIL " + name + ": " + *error);
    ctx->log.push_back(std::move(rec));
    return false;
  }

  const nestvm::jni::SharedLibrary* library = ctx->vm->natives.Find(path);
  rec.ok = true;
  if (library != nullptr && library->on_load_called &&
      library->on_load_version != 0) {
    rec.detail = std::string(library->guest_native ? "guest native VM" :
                             "host ABI native backend") +
                 " ok, JNI_OnLoad version=" +
                 std::to_string(library->on_load_version) + " ok";
  } else {
    rec.detail = std::string(library != nullptr && library->guest_native
                                 ? "guest native VM"
                                 : "host ABI native backend") +
                 " ok, no JNI_OnLoad";
  }
  // 不在 native load 路径上遍历 ClassLinker::all_classes()/VClass::*_methods：
  // System.loadLibrary 可能由 guest 后台线程并发调用，此时其他线程仍在链接/
  // 初始化类并修改 all_classes_ 与方法表；无锁遍历会读到 rehash/realloc 后
  // 的失效迭代器（实测同宿主多轮时 1.1GB 堆下偶发 SEGV）。该计数只用于
  // 诊断 detail 字符串，直接省略，保持加载路径线程安全。

  // JNI_OnLoad 期间 RegisterNatives/FindClass 抛出的 Guest 异常按 loadLibrary
  // 语义上抛（builtins LoadLibraryCommon 传播 pending）。
  if (ctx->state->HasPendingException()) {
    nestvm::runtime::ObjHeader* exception = ctx->state->pending_exception;
    std::string description = DescribeGuestException(exception);
    if (exception == nullptr) description = "Ljava/lang/Throwable;";
    for (size_t i = 0; i < ctx->state->last_throw_backtrace.size() && i < 4; ++i) {
      description += "\n        at " + ctx->state->last_throw_backtrace[i];
    }
    rec.ok = false;
    rec.detail += "; guest exception pending after load: " + description;
    *error = rec.detail;
    ProgressAppend("native load PENDING " + name + ": " + description);
    ctx->log.push_back(std::move(rec));
    return false;
  }
  ctx->log.push_back(std::move(rec));
  ProgressAppend("native load ok " + name + ": " + ctx->log.back().detail);
  return true;
}

// ---- 缺口分类（exam_smoke 同款；kNativeLib 建议修法按设备端措辞）----

enum class GapType {
  kMissingClass,
  kMissingMethod,
  kMissingMethodBody,
  kMissingField,
  kUnsupported,
  kException,
  kNativeLib,
  kOther,
};

const char* GapTypeName(GapType t) {
  switch (t) {
    case GapType::kMissingClass: return "missing-class";
    case GapType::kMissingMethod: return "missing-method";
    case GapType::kMissingMethodBody: return "missing-method-body";
    case GapType::kMissingField: return "missing-field";
    case GapType::kUnsupported: return "unsupported";
    case GapType::kException: return "exception";
    case GapType::kNativeLib: return "native-lib";
    default: return "other";
  }
}

struct Gap {
  GapType type = GapType::kOther;
  std::string target;   // guest 类.方法/字段（descriptor/签名文本）
  std::string phase;    // 生命周期 phase
  std::string caller;   // 调用方（guest 栈顶或 phase）
  std::vector<std::string> stack;  // guest 栈快照（抛出瞬间）
  std::string diagnosis;  // 异常类:消息 / 原始错误
  std::string fix;      // 建议修法（语义归因，非壳适配）
};

// jre-excluded 黑名单（runtime-libs/jre-excluded.txt：VM 内建职责）
bool IsJreExcluded(const std::string& desc) {
  static const char* kList[] = {
      "Ljava/lang/Object;",       "Ljava/lang/Class;",
      "Ljava/lang/ClassLoader;",  "Ljava/lang/Thread;",
      "Ljava/lang/ThreadGroup;",  "Ljava/lang/Throwable;",
      "Ljava/lang/System;",       "Ljava/lang/Runtime;",
      "Ljava/lang/Enum;",         "Ljava/lang/reflect/Method;",
      "Ljava/lang/reflect/Constructor;", "Ljava/lang/reflect/Proxy;",
      "Ljava/lang/reflect/InvocationHandler;",
      "Ljava/util/concurrent/locks/LockSupport;",
      "Ljava/io/FileDescriptor;", "Ljava/io/InputStream;",
      "Ljava/io/FileInputStream;", "Ljava/io/FileOutputStream;",
      "Ljava/net/Socket;",        "Ljava/net/ServerSocket;",
      "Ljava/lang/Process;",      "Ljava/lang/ProcessBuilder;",
      // Lsun/misc/Unsafe; 已按 §31.7 归位 lib 壳（runtime.dex 打包，转发
      // jdk.internal.misc.Unsafe）；VM 内建职责只剩 jdk 面。
      "Ljdk/internal/misc/Unsafe;",
  };
  for (const char* d : kList) {
    if (desc == d) return true;
  }
  return false;
}

// 建议修法：按缺口类型 + 目标 descriptor 家族归因（语义面，非壳特判）
std::string SuggestFix(GapType type, const std::string& target) {
  // 目标可能是类 descriptor、"Lcls;.name(sig)ret" 或 "Lcls;.name:type"
  std::string cls = target;
  size_t dot = cls.find('.');
  if (dot != std::string::npos) cls = cls.substr(0, dot);
  bool javaish = cls.rfind("Ljava/", 0) == 0 || cls.rfind("Lsun/", 0) == 0 ||
                 cls.rfind("Ljdk/", 0) == 0;
  bool androidish = cls.rfind("Landroid/", 0) == 0 || cls.rfind("Landroidx/", 0) == 0;
  bool dalvik = cls.rfind("Ldalvik/", 0) == 0;

  switch (type) {
    case GapType::kMissingClass:
      if (IsJreExcluded(cls)) {
        return "VM 内建类（jre-excluded 黑名单，core/builtins 注册）";
      }
      if (javaish) return "VM 内建类（java 常用面，core/builtins 注册）";
      if (dalvik) return "VM 内建（dalvik.system 语义面，core/builtins）";
      if (androidish) return "framework 内建类补全（framework/intrinsics/framework_builtins）";
      return "app dex 类缺失（loader 覆盖范围/类不存在——归因后置）";
    case GapType::kMissingMethod:
    case GapType::kMissingMethodBody:
      if (javaish || dalvik) return "VM intrinsic 方法面补全（core/builtins）";
      if (androidish) return "framework 内建方法面补全（framework/intrinsics/framework_builtins）";
      return "guest 方法面缺口（接口/父类语义或解释器派发语义）";
    case GapType::kMissingField:
      if (javaish || dalvik) return "VM 内建字段面补全（core/builtins）";
      if (androidish) return "framework 内建字段面补全（framework/intrinsics/framework_builtins）";
      return "guest 字段面缺口（类布局/链接语义）";
    case GapType::kUnsupported:
      return "解释器/内建语义缺口（core/interpreter 或 builtins 按 Android 语义补）";
    case GapType::kNativeLib:
      return "loadLibrary 语义面/库依赖/权限边界（设备 Guest Native VM 结果；"
             "非设备环境时为宿主特权边界 docs 29.2）";
    case GapType::kException:
      return "异常路径按 Android 语义补齐（core/exception + builtins 异常类）";
    default:
      return "按卡点诊断归因（语义缺口或宿主特权边界）";
  }
}

// 从 phase 失败诊断 + guest 栈快照提取缺口
std::vector<Gap> ClassifyFailure(const std::string& phase, const std::string& error,
                                 const std::vector<std::string>& stack) {
  std::vector<Gap> out;
  Gap g;
  g.phase = phase;
  g.diagnosis = error;
  g.stack = stack;
  g.caller = stack.empty() ? "(host) phase=" + phase : stack[0] + " (phase=" + phase + ")";

  auto trim = [](std::string s) {
    while (!s.empty() && (s.back() == ' ' || s.back() == ')')) s.pop_back();
    return s;
  };

  // 1. "class not found: <desc>"
  size_t p = error.find("class not found: ");
  if (p != std::string::npos) {
    std::string desc = error.substr(p + std::strlen("class not found: "));
    size_t cut = desc.find(" (");
    if (cut != std::string::npos) desc = desc.substr(0, cut);
    g.type = GapType::kMissingClass;
    g.target = trim(desc);
    g.fix = SuggestFix(g.type, g.target);
    out.push_back(g);
    return out;
  }
  // 2. "no such method on <cls>"
  p = error.find("no such method on ");
  if (p != std::string::npos) {
    std::string cls = error.substr(p + std::strlen("no such method on "));
    size_t cut = cls.find(" (");
    if (cut != std::string::npos) cls = cls.substr(0, cut);
    g.type = GapType::kMissingMethod;
    g.target = trim(cls);
    g.fix = SuggestFix(g.type, g.target);
    out.push_back(g);
    return out;
  }
  // 3. 异常诊断 "<desc>;: <msg>"（desc 形如 Ljava/lang/XxxError;，可被外层
  //    "(...)" 包裹——如 class init failed 包装）
  {
    size_t semi = error.rfind(";: ");
    if (semi != std::string::npos) {
      // 向前回溯 descriptor（'L' + [A-Za-z0-9_/$]* + ';'；'L' 是 alnum 会被
      // 吞进回溯，故落点即 'L' 起点，校验前一字符为分隔符）
      size_t start = semi;
      while (start > 0) {
        char c = error[start - 1];
        if (isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '$' || c == '/') {
          start--;
        } else {
          break;
        }
      }
      bool boundary_ok =
          start < semi && error[start] == 'L' &&
          (start == 0 || !(isalnum(static_cast<unsigned char>(error[start - 1])) ||
                           error[start - 1] == '_' || error[start - 1] == '$' ||
                           error[start - 1] == '/'));
      if (boundary_ok) {
        std::string desc = error.substr(start, semi + 1 - start);
        std::string msg = error.substr(semi + 3);
        while (!msg.empty() && (msg.back() == ')' || msg.back() == ' ')) msg.pop_back();
        g.diagnosis = desc + ": " + msg;
        if (desc == "Ljava/lang/NoClassDefFoundError;") {
          g.type = GapType::kMissingClass;
          g.target = trim(msg);
        } else if (desc == "Ljava/lang/NoSuchMethodError;") {
          g.type = GapType::kMissingMethod;
          g.target = trim(msg);
        } else if (desc == "Ljava/lang/NoSuchFieldError;") {
          g.type = GapType::kMissingField;
          g.target = trim(msg);
        } else if (desc == "Ljava/lang/UnsupportedOperationException;" &&
                   msg.rfind("no code: ", 0) == 0) {
          g.type = GapType::kMissingMethodBody;
          g.target = trim(msg.substr(std::strlen("no code: ")));
        } else if (desc == "Ljava/lang/UnsupportedOperationException;") {
          g.type = GapType::kUnsupported;
          g.target = trim(msg);
        } else if (desc == "Ljava/lang/UnsatisfiedLinkError;") {
          g.type = GapType::kNativeLib;
          g.target = trim(msg);
        } else if (desc == "Ljava/lang/AbstractMethodError;") {
          g.type = GapType::kMissingMethodBody;
          g.target = trim(msg);
        } else {
          g.type = GapType::kException;
          g.target = desc + (msg.empty() ? "" : ": " + trim(msg));
        }
        g.fix = SuggestFix(g.type, g.target);
        out.push_back(g);
        return out;
      }
    }
  }
  // 4. 其它（含 "no code: <sig>" 裸消息）
  p = error.find("no code: ");
  if (p != std::string::npos) {
    g.type = GapType::kMissingMethodBody;
    g.target = trim(error.substr(p + std::strlen("no code: ")));
    g.fix = SuggestFix(g.type, g.target);
    out.push_back(g);
    return out;
  }
  g.type = GapType::kOther;
  g.target = error;
  g.fix = SuggestFix(g.type, g.target);
  out.push_back(g);
  return out;
}

// ---- 语义面自检（新内建面经真实解释器执行验证，报告记录）----
struct Probe {
  std::string name;
  bool ok = false;
  std::string detail;
};

nestvm::runtime::VMethod* ProbeFindStatic(nestvm::runtime::VClass* klass, const char* name,
                                         std::vector<std::string> params, const char* ret) {
  for (auto& m : klass->direct_methods) {
    if (m.IsStatic() && m.name == name && m.return_type == ret && m.param_types == params) return &m;
  }
  return nullptr;
}
nestvm::runtime::VMethod* ProbeFindVirtual(nestvm::runtime::VClass* klass, const char* name,
                                          std::vector<std::string> params, const char* ret) {
  nestvm::runtime::VMethod probe;
  probe.name = name;
  probe.param_types = std::move(params);
  probe.return_type = ret;
  return klass->FindInterfaceImpl(&probe);
}

void RunFaceProbes(nestvm::runtime::VMState& state, nestvm::runtime::ClassLinker& linker,
                   std::vector<Probe>* out) {
  using nestvm::runtime::InvokeMethod;
  using nestvm::runtime::ObjHeader;
  using nestvm::runtime::Value;
  using nestvm::runtime::VArray;
  using nestvm::runtime::VClass;
  using nestvm::runtime::VMethod;
  using nestvm::runtime::VObject;
  using nestvm::runtime::VString;

  auto add = [&](const char* name, bool ok, const std::string& detail) {
    Probe p;
    p.name = name;
    p.ok = ok;
    p.detail = detail;
    out->push_back(std::move(p));
    state.ClearException();
  };

  // 1. 链接补全接口：java.util.ArrayList 可链接+初始化（Iterable/Cloneable 面）
  {
    VClass* al = linker.FindClass("Ljava/util/ArrayList;");
    bool ok = al != nullptr && linker.InitializeClass(al, &state) && !state.HasPendingException();
    std::string detail = al == nullptr ? linker.last_error() : "linked+initialized";
    if (!ok && state.HasPendingException()) detail += " (pending)";
    add("link java.util.ArrayList", ok, detail);
  }
  // 2. System 常用静态面：currentTimeMillis
  {
    VClass* sys = linker.FindClass("Ljava/lang/System;");
    VMethod* m = sys != nullptr ? ProbeFindStatic(sys, "currentTimeMillis", {}, "J") : nullptr;
    Value r{};
    bool ok = m != nullptr && InvokeMethod(state, m, nullptr, 0, &r) && r.l != 0;
    add("System.currentTimeMillis()", ok, ok ? std::to_string(r.l) : "invoke failed");
  }
  // 3. 反射面：Class.getDeclaredMethod + Method.invoke（docs 29 壳必用）
  {
    VClass* cls_class = linker.FindClass("Ljava/lang/Class;");
    VClass* sb = linker.FindClass("Ljava/lang/StringBuilder;");
    VClass* cls_arr = linker.FindArrayClass(cls_class);
    bool ok = false;
    std::string detail = "skipped";
    if (cls_class != nullptr && sb != nullptr) {
      // StringBuilder.append(String) 反射调用
      VArray* params = linker.AllocArray(cls_arr, 1);
      if (params != nullptr) {
        ObjHeader* str_cls = reinterpret_cast<ObjHeader*>(linker.FindClass("Ljava/lang/String;"));
        std::memcpy(params->data(), &str_cls, sizeof(str_cls));
      }
      VString* name = linker.AllocString(u"append");
      VMethod* gdm = ProbeFindVirtual(cls_class, "getDeclaredMethod",
                                      {"Ljava/lang/String;", "[Ljava/lang/Class;"},
                                      "Ljava/lang/reflect/Method;");
      Value args[3] = {};
      args[0].ref = reinterpret_cast<ObjHeader*>(sb);
      args[1].ref = reinterpret_cast<ObjHeader*>(name);
      args[2].ref = reinterpret_cast<ObjHeader*>(params);
      Value mirror{};
      if (gdm != nullptr && InvokeMethod(state, gdm, args, 3, &mirror) && mirror.ref != nullptr) {
        // setAccessible(true) + invoke(sbInstance, ["hi"])
        VMethod* sa = ProbeFindVirtual(mirror.ref->klass, "setAccessible", {"Z"}, "V");
        Value sa_a[2] = {};
        sa_a[0].ref = mirror.ref;
        sa_a[1].i = 1;
        if (sa != nullptr) InvokeMethod(state, sa, sa_a, 2, nullptr);
        VObject* sbi = linker.AllocObject(sb);
        VMethod* ctor = ProbeFindVirtual(sb, "<init>", {}, "V");
        Value cself{};
        cself.ref = sbi;
        if (ctor != nullptr) InvokeMethod(state, ctor, &cself, 1, nullptr);
        VClass* obj_arr = linker.FindArrayClass(linker.FindClass("Ljava/lang/Object;"));
        VArray* argv = linker.AllocArray(obj_arr, 1);
        ObjHeader* hi = reinterpret_cast<ObjHeader*>(linker.AllocString(u"hi"));
        if (argv != nullptr) std::memcpy(argv->data(), &hi, sizeof(hi));
        VMethod* inv = ProbeFindVirtual(mirror.ref->klass, "invoke",
                                        {"Ljava/lang/Object;", "[Ljava/lang/Object;"},
                                        "Ljava/lang/Object;");
        Value ia[3] = {};
        ia[0].ref = mirror.ref;
        ia[1].ref = reinterpret_cast<ObjHeader*>(sbi);
        ia[2].ref = reinterpret_cast<ObjHeader*>(argv);
        Value ret{};
        if (inv != nullptr && InvokeMethod(state, inv, ia, 3, &ret) && ret.ref != nullptr) {
          // append 返回 this；toString 应为 "hi"
          VMethod* ts = ProbeFindVirtual(ret.ref->klass, "toString", {}, "Ljava/lang/String;");
          Value tself{};
          tself.ref = ret.ref;
          Value outv{};
          if (ts != nullptr && InvokeMethod(state, ts, &tself, 1, &outv) && outv.ref != nullptr) {
            std::string got = static_cast<VString*>(outv.ref)->ToModifiedUtf8();
            ok = got == "hi";
            detail = ok ? "append(String) via reflection -> \"hi\"" : "got \"" + got + "\"";
          }
        }
        if (!ok && detail == "skipped") detail = "invoke chain failed";
      }
    }
    add("Class.getDeclaredMethod + Method.invoke", ok, detail);
  }
  // 4. hidden API 面：VMRuntime.setHiddenApiExemptions（docs 29.2③）
  {
    VClass* vmr = linker.FindClass("Ldalvik/system/VMRuntime;");
    VMethod* gr = vmr != nullptr ? ProbeFindStatic(vmr, "getRuntime", {}, "Ldalvik/system/VMRuntime;")
                                : nullptr;
    Value rt{};
    bool ok = gr != nullptr && InvokeMethod(state, gr, nullptr, 0, &rt) && rt.ref != nullptr;
    std::string detail = "getRuntime failed";
    if (ok) {
      VClass* str_cls2 = linker.FindClass("Ljava/lang/String;");
      VClass* str_arr = linker.FindArrayClass(str_cls2);
      VArray* ex = linker.AllocArray(str_arr, 1);
      ObjHeader* L = reinterpret_cast<ObjHeader*>(linker.AllocString(u"L"));
      if (ex != nullptr) std::memcpy(ex->data(), &L, sizeof(L));
      VMethod* se = ProbeFindVirtual(rt.ref->klass, "setHiddenApiExemptions",
                                     {"[Ljava/lang/String;"}, "V");
      Value sa[2] = {};
      sa[0].ref = rt.ref;
      sa[1].ref = reinterpret_cast<ObjHeader*>(ex);
      ok = se != nullptr && InvokeMethod(state, se, sa, 2, nullptr);
      detail = ok ? "setHiddenApiExemptions([L]) recorded" : "setHiddenApiExemptions failed";
    }
    add("VMRuntime.setHiddenApiExemptions", ok, detail);
  }
  // 5. Thread.currentThread 语义面
  {
    VClass* thr = linker.FindClass("Ljava/lang/Thread;");
    VMethod* ct = thr != nullptr ? ProbeFindStatic(thr, "currentThread", {}, "Ljava/lang/Thread;")
                                : nullptr;
    Value r{};
    bool ok = ct != nullptr && InvokeMethod(state, ct, nullptr, 0, &r) && r.ref != nullptr;
    std::string detail = ok ? "current thread allocated" : "currentThread failed";
    if (ok) {
      VMethod* gn = ProbeFindVirtual(r.ref->klass, "getName", {}, "Ljava/lang/String;");
      Value self{};
      self.ref = r.ref;
      Value nm{};
      if (gn != nullptr && InvokeMethod(state, gn, &self, 1, &nm) && nm.ref != nullptr) {
        detail += " name=" + static_cast<VString*>(nm.ref)->ToModifiedUtf8();
      }
    }
    add("Thread.currentThread()", ok, detail);
  }
  // 6. 异常类补全面
  {
    const char* kNeed[] = {"Ljava/lang/UnsatisfiedLinkError;", "Ljava/lang/IllegalAccessError;",
                           "Ljava/lang/NoSuchMethodException;", "Ljava/lang/SecurityException;",
                           "Ljava/lang/reflect/InvocationTargetException;"};
    bool ok = true;
    std::string missing;
    for (const char* d : kNeed) {
      if (linker.FindClass(d) == nullptr) {
        ok = false;
        missing += d;
      }
    }
    add("exception class batch", ok, ok ? "all present" : "missing " + missing);
  }
}

// printf 风格报告拼装
void AppendFmt(std::string* out, const char* fmt, ...) __attribute__((format(printf, 2, 3)));
void AppendFmt(std::string* out, const char* fmt, ...) {
  char stack_buf[1024];
  va_list ap;
  va_start(ap, fmt);
  int n = std::vsnprintf(stack_buf, sizeof(stack_buf), fmt, ap);
  va_end(ap);
  if (n < 0) return;
  if (static_cast<size_t>(n) < sizeof(stack_buf)) {
    out->append(stack_buf, static_cast<size_t>(n));
    return;
  }
  std::vector<char> big(static_cast<size_t>(n) + 1);
  va_start(ap, fmt);
  std::vsnprintf(big.data(), big.size(), fmt, ap);
  va_end(ap);
  out->append(big.data(), static_cast<size_t>(n));
}

std::string FirstLine(const std::string& s, size_t max_len) {
  size_t nl = s.find('\n');
  std::string one = nl == std::string::npos ? s : s.substr(0, nl);
  if (one.size() > max_len) one = one.substr(0, max_len) + "...";
  return one;
}
// M3 考试入口：exam_smoke 同款引导 + LifecycleDriver + 逐 phase/缺口诊断 +
// System.loadLibrary 设备真 loader。返回结构化报告（恒非 null）。
std::string RunDeviceExamImpl(const std::string& runtime_dex_path,
                              const std::string& apk_path) {
  const char* boot_path = runtime_dex_path.c_str();
  const char* app_path = apk_path.c_str();
  std::string report;

  using nestvm::framework::ConfigFromManifest;
  using nestvm::framework::LifecycleConfig;
  using nestvm::framework::LifecycleDriver;
  using nestvm::framework::PhaseRecord;
  using nestvm::runtime::ClassLinker;
  using nestvm::runtime::InternTable;
  using nestvm::runtime::VClass;
  using nestvm::runtime::VObject;
  using nestvm::runtime::VMState;

  do {
    if (boot_path == nullptr || app_path == nullptr) {
      report = "FAIL null path argument";
      break;
    }
    const std::string runtime_dex(boot_path);
    const std::string target_apk(app_path);
    const std::string native_lib_dir = DirName(target_apk) + "/nativeLibDir";

    // ---- 设备 loader 上下文（APK lib/<abi> 索引 + nativeLibDir）----
    ExamDeviceContext ctx;
    ctx.native_lib_dir = native_lib_dir;
    EnsureDirRecursive(native_lib_dir);
    std::string so_err;
    bool so_index_ok = ctx.so_index.Build(target_apk, &so_err);

    // ---- 引导 VM（exam_smoke 同款：RegisterBuiltins + RegisterFrameworkBuiltins）----
    nestvm::mem::Heap heap;
    InternTable intern;
    ClassLinker linker(&heap, &intern);
    nestvm::runtime::RegisterBuiltins(&linker);
    nestvm::runtime::RegisterFrameworkBuiltins(&linker);
    VMState state;
    state.heap = &heap;
    state.intern = &intern;
    state.linker = &linker;
    // 自动 GC 接线（docs 12 章 22.10）：分配失败→GC 重试链 + OOM 预留单例
    nestvm::gc::GcAttach(state);
    nestvm::runtime::EnsureOomReserve(state);

    // guest JNI 面（InitJNIEnvExt：VMState->JNIEnvExt 登记 + native 派发钩子）
    nestvm::jni::JavaVMExt vm;
    nestvm::jni::InitJavaVMExt(&vm);
    nestvm::jni::JNIEnvExt jni_env;
    nestvm::jni::InitJNIEnvExt(&jni_env, &vm, &state);
    InstallJniTrace(&jni_env);  // JNI 面包屑（诊断；缺口归因用）

    std::string err;
    std::vector<std::unique_ptr<nestvm::apk::Session>> sessions;
    std::vector<std::unique_ptr<nestvm::dex::DexFile>> owned_dex;

    // boot classpath：runtime.dex
    {
      auto boot = nestvm::apk::Session::Open(runtime_dex, &err);
      if (boot == nullptr || boot->dex_blobs().empty()) {
        report = "FAIL: open runtime.dex: " + err;
        break;
      }
      for (const auto& blob : boot->dex_blobs()) {
        std::string derr;
        auto dex_file = nestvm::dex::DexFile::Open(blob.bytes.data(), blob.bytes.size(), &derr);
        if (dex_file == nullptr) {
          report = "FAIL: parse boot dex " + blob.name + ": " + derr;
          break;
        }
        linker.AddBootDexFile(dex_file.get());
        owned_dex.push_back(std::move(dex_file));
      }
      if (!report.empty()) break;
      sessions.push_back(std::move(boot));
    }

    // 考卷 APK：app loader（18 dex / 梆梆伪加固）
    auto app_session = nestvm::apk::Session::Open(target_apk, &err);
    if (app_session == nullptr || app_session->dex_blobs().empty()) {
      report = "FAIL: open target APK: " + err;
      break;
    }
    for (const auto& blob : app_session->dex_blobs()) {
      std::string derr;
      auto dex_file = nestvm::dex::DexFile::Open(blob.bytes.data(), blob.bytes.size(), &derr);
      if (dex_file == nullptr) {
        report = "FAIL: parse app dex " + blob.name + ": " + derr;
        break;
      }
      linker.AddAppDexFile(dex_file.get());
      owned_dex.push_back(std::move(dex_file));
    }
    if (report.rfind("FAIL", 0) == 0) break;
    sessions.push_back(std::move(app_session));

    VObject* app_loader = nullptr;
    {
      VClass* cl = linker.FindClass("Ldalvik/system/PathClassLoader;");
      if (cl == nullptr) cl = linker.FindClass("Ljava/lang/ClassLoader;");
      app_loader = cl != nullptr ? linker.AllocObject(cl) : nullptr;
      if (app_loader == nullptr) {
        report = "FAIL: app loader alloc";
        break;
      }
      linker.loaders().BindObject(app_loader, linker.loaders().default_app());
      nestvm::runtime::InitializeGuestAppClassLoader(
          state, app_loader, target_apk, DirName(target_apk) + "/nativeLibDir");
      // M5 资源面：APK zip 为 app loader 资源源（META-INF/services 等 entry）
      linker.loaders().default_app()->resource_zips.push_back(target_apk);
    }

    // ---- System.loadLibrary 设备钩子（真 loader；exam 结束解除）----
    ctx.vm = &vm;
    ctx.env = &jni_env;
    ctx.state = &state;
    ctx.app_loader = app_loader;
    ActivateExamContext(&ctx);
    nestvm::runtime::SetLibraryLoader(DeviceLibraryLoader);
    nestvm::runtime::SetNamedMemoryMapper(DeviceNamedMemoryMapper);
    MapAppDexRegions(state, target_apk);

    ProgressClear();
    ProgressAppend("target: " + target_apk);
    ProgressAppend("boot: " + runtime_dex);
    // ---- Manifest（考卷身份核对 = 测试数据断言，非壳适配）----
    const nestvm::apk::ManifestInfo& mi = sessions.back()->manifest();
    if (auto app_process = nestvm::session::CurrentAppProcess()) {
      nestvm::runtime::SetContextProcessIdentity(
          static_cast<uint32_t>(app_process->native_pid),
          static_cast<uint32_t>(app_process->native_uid));
    }
    LifecycleConfig cfg = ConfigFromManifest(mi);
    bool identity_ok = !cfg.package_name.empty() && !cfg.application_class.empty();

    // ---- VM 语义面补全（标准 Android framework API + 虚拟身份，报告记录）----
    std::vector<std::string> sem_added;
    std::vector<Probe> probes;

    // ---- LifecycleDriver 驱动 + 逐 phase 记录 ----
    std::vector<PhaseRecord> records;
    std::vector<std::vector<std::string>> stack_at_failure;
    LifecycleDriver driver(state, app_loader);
    driver.set_observer([&](const std::string& phase, bool begin, const PhaseRecord* rec) {
      if (begin) {
        // messagePump 的 begin 在 PumpLooperQueues 失败后才到达（泵先行、失败
        // 才补记录）——此时 last_throw_backtrace 已是泵内抛出栈，清空会丢诊断；
        // 其余 phase 正常清空隔离。
        if (phase != "messagePump") state.last_throw_backtrace.clear();
        return;
      }
      if (rec == nullptr) return;
      records.push_back(*rec);
      if (!rec->ok) {
        stack_at_failure.push_back(state.last_throw_backtrace);
        ProgressAppend("phase " + phase + " FAIL: " + rec->error);
      } else {
        stack_at_failure.push_back({});
        ProgressAppend("phase " + phase + " ok (" + std::to_string(rec->elapsed_ms) + " ms)");
      }
    });
    // ProviderInfo 预装配/注册诊断实时汇（FileProvider resolveContentProvider 面）
    driver.set_diagnostic_sink(
        [](const std::string& line) { ProgressAppend("preg " + line); });
    // M4.3：guest 执行期 native 崩溃护栏（解释器 SIGSEGV/栈溢出等 -> 可观测
    // 停点，报告照常产出；VM 自身 bug 如实记录为 vm-crash 缺口，不吞）。
    // 覆盖 semface/探针/生命周期链全部 guest 执行面。
    bool ran = false;
    bool vm_crash = false;
    bool vm_signal_crash = false;
    std::string vm_crash_detail;
    std::vector<std::string> crash_frames;  // 崩溃瞬间帧链（innermost 先）
    std::string crash_frame_shape;          // 重复同帧 = 语义死循环；深链独帧 = 语义套娃
    {
      // M4.4：GuestTask 1:1 线程模型（docs 04 章 14.2）——guest 执行整体以
      // main GuestTask 进协程调度器（Thread.start/join、Object.wait 的协程
      // wait/wake 要求 guest 执行处于 guest task 上下文）。
          // 设备考 guest 全程预算放大（默认 60s 只救死锁；SecNeo 解密/业务链深跑
      // 数分钟，60s 命中 = mid-flight 放弃、被误报 "unknown signal"——见
      // GuestRunFailureReason 归因）。30min 仍是 hang 安全网。
      nestvm::runtime::SetGuestRunBudgetMs(30ll * 60 * 1000);
      CrashGuard guard;
      bool ok = guard.Run(
          [&](std::string* e) {
            (void)e;
            return nestvm::runtime::RunGuestMain(state, [&](nestvm::runtime::VMState&) -> bool {
              semface::Complete(state, &linker, mi, target_apk, DirName(target_apk),
                                native_lib_dir, &sem_added);
              RunFaceProbes(state, linker, &probes);
              ran = driver.Run(cfg);
              // 考卷链驱动完成即收卷（guest 进程退出策略，builtins.h
              // GuestSchedOps.request_stop 语义）：调度器残留 guest 线程（juc
              // 线程池常驻 worker）不再把 run_main 拖到 30min 预算——链完成即
              // 产出报告（预算仍兜底中途 hang）。
              nestvm::runtime::RequestGuestSessionStop();
              return true;
            });
          },
          &vm_crash_detail);
      if (!ok) {
        // 崩溃瞬间帧链快照（形态归因：重复同帧 = 语义死循环/终止条件失效；
        // 深链独帧 = 语义套娃/人工递归）。siglongjmp 跳出 run_main，fiber 栈
        // 未回收（调度器随 longjmp 弃置、栈仍映射），frame 指针可读；必须在
        // GuestRuntimeReset 清表前快照。
        const std::vector<nestvm::runtime::Frame*>& fs = state.frame_stack;
        std::map<std::string, int> freq;
        size_t depth = fs.size();
        for (size_t i = depth; i > 0 && depth - i < 48; i--) {
          const nestvm::runtime::Frame* f = fs[i - 1];
          std::string s = "<unknown frame>";
          if (f != nullptr && f->method != nullptr) {
            s = (f->method->declaring != nullptr ? f->method->declaring->descriptor : "?") +
                "." + f->method->name + " (dex_pc=" + std::to_string(f->dex_pc) + ")";
          }
          crash_frames.push_back(s);
          std::string key = f != nullptr && f->method != nullptr ? f->method->name : "?";
          freq[key]++;
        }
        std::string top;
        int top_n = 0;
        for (const auto& [name, n] : freq) {
          if (n > top_n) {
            top_n = n;
            top = name;
          }
        }
        crash_frame_shape = "guest frame depth=" + std::to_string(depth) +
                            ", distinct methods=" + std::to_string(freq.size()) +
                            ", most repeated=" + top + " x" + std::to_string(top_n) +
                            (top_n >= 8 ? " (semantic loop suspect)" : "") +
                            (depth >= 8 && top_n < 8 ? " (nesting/套娃 suspect)" : "");
      }
      // vm-crash（siglongjmp 跳出 run_main）后 guest task 句柄失效：复位防再入
      nestvm::runtime::GuestRuntimeReset(&state);
      if (!ok) {
        vm_crash = true;
        // 归因分流（"unknown signal" 误报修正）：CrashGuard 的 error 只在信号
        // 路径写入（"guest native crash: SEGV_ACCERR @ 0x…"）；空 = 非信号失败
        // （调度器预算中止/未进入），走 GuestRunFailureReason，不再冒充信号崩溃。
        vm_signal_crash = vm_crash_detail.rfind("guest native crash", 0) == 0;
        if (vm_crash_detail.empty()) {
          const char* reason = nestvm::runtime::GuestRunFailureReason();
          vm_crash_detail = std::string("guest execution failed without signal (") +
                            (reason != nullptr && reason[0] != 0 ? reason
                                                                : "RunGuestMain returned false") +
                            ")";
        }
      }
    }
    if (vm_crash) {
      PhaseRecord crash_rec;
      crash_rec.name = vm_signal_crash ? "(vm-crash)" : "(guest-run-aborted)";
      crash_rec.ok = false;
      crash_rec.error = vm_crash_detail + " during guest execution (interpreter)";
      records.push_back(crash_rec);
      stack_at_failure.push_back({});
    }

    // ---- ExceptionInInitializerError 根因 post-mortem ----
    // <clinit> 失败被 EnsureClassInitialized 包装（内层异常被遮蔽）：对失败类的
    // <clinit> 直调复跑取内层异常与抛出栈（诊断面；失败 clinit 通常在首个缺口即
    // 抛，复跑副作用可忽略）。root_cause[record 下标] = {内层诊断, 内层栈}。
    std::map<size_t, std::pair<std::string, std::vector<std::string>>> root_cause;
    if (!vm_crash) {  // vm-crash 后解释器状态不可信，不做 clinit 复跑
    for (size_t i = 0; i < records.size(); i++) {
      if (records[i].ok) continue;
      const std::string& e = records[i].error;
      size_t p = e.find("ExceptionInInitializerError;: ");
      if (p == std::string::npos) continue;
      size_t q = e.find(" <clinit> failed", p);
      if (q == std::string::npos) continue;
      std::string desc =
          e.substr(p + std::strlen("ExceptionInInitializerError;: "), q - p -
               std::strlen("ExceptionInInitializerError;: "));
      VClass* k = linker.FindClass(desc);
      nestvm::runtime::VMethod* clinit = nullptr;
      if (k != nullptr) {
        for (auto& m : k->direct_methods) {
          if (m.name == "<clinit>") {
            clinit = &m;
            break;
          }
        }
      }
      if (clinit == nullptr) continue;
      state.last_throw_backtrace.clear();
      nestvm::runtime::Value rv{};
      // 复跑同样经 guest main fiber（M4.4）：深 clinit 链递归按 4MB fiber 栈
      // 承载，不压 1MB ART 线程栈（溢出根因修复）。
      bool replay_ok = true;
      nestvm::runtime::RunGuestMain(state, [&](nestvm::runtime::VMState& s) -> bool {
        replay_ok = nestvm::runtime::InvokeMethod(s, clinit, nullptr, 0, &rv);
        nestvm::runtime::RequestGuestSessionStop();
        return true;
      });
      nestvm::runtime::GuestRuntimeReset(&state);
      if (!replay_ok && state.HasPendingException()) {
        nestvm::runtime::ObjHeader* ex = state.pending_exception;
        std::string idesc =
            ex != nullptr && ex->klass != nullptr ? ex->klass->descriptor : "Ljava/lang/Throwable;";
        std::string imsg;
        if (ex != nullptr && ex->klass != nullptr) {
          VObject* eo = reinterpret_cast<VObject*>(ex);
          for (VClass* kk = eo->klass; kk != nullptr && imsg.empty(); kk = kk->super_class) {
            for (const auto& f : kk->instance_fields) {
              if (f.name == "detailMessage") {
                nestvm::runtime::ObjHeader* s = nullptr;
                std::memcpy(&s, eo->field_data() + f.offset, sizeof(s));
                if (s != nullptr) {
                  imsg = static_cast<nestvm::runtime::VString*>(s)->ToModifiedUtf8();
                }
                break;
              }
            }
          }
        }
        state.ClearException();
        root_cause[i] = {idesc + ": " + imsg, state.last_throw_backtrace};
      } else {
        state.ClearException();
      }
    }
    }  // if (!vm_crash)

    // ---- 缺口收集（内层根因优先归类；包装异常记录于 diagnosis）----
    std::vector<Gap> gaps;
    for (size_t i = 0; i < records.size(); i++) {
      if (records[i].ok) continue;
      auto it = root_cause.find(i);
      if (it != root_cause.end()) {
        std::vector<Gap> g = ClassifyFailure(records[i].name, it->second.first,
                                             it->second.second);
        for (Gap& gap : g) {
          gap.diagnosis = it->second.first + " (wrapped: " + FirstLine(records[i].error, 160) + ")";
        }
        gaps.insert(gaps.end(), g.begin(), g.end());
      } else {
        std::vector<Gap> g = ClassifyFailure(records[i].name, records[i].error,
                                             stack_at_failure[i]);
        gaps.insert(gaps.end(), g.begin(), g.end());
      }
    }

    // loadLibrary 段：全部尝试均成功（至少一次尝试）
    const std::vector<LibLoadRecord>& loads = ctx.log;
    for (const LibLoadRecord& l : loads) {
      ProgressAppend("loadLibrary " + l.name + (l.ok ? " ok" : " FAIL") + " " + l.detail);
    }
    size_t loads_ok = 0;
    for (const auto& l : loads) {
      if (l.ok) loads_ok++;
    }
    bool loadlib_ok = !loads.empty() && loads_ok == loads.size();

    // 断言底线（M3 设备端）：通过 loadLibrary 段 / 进入 application.attachBaseContext /
    // 唯一卡点为明确记录的宿主特权·环境边界。
    bool entered_attach = false;
    for (const auto& r : records) {
      if (r.name == "application.attachBaseContext") entered_attach = true;
    }
    bool native_boundary_only = !entered_attach && !records.empty() && !records.back().ok;
    if (native_boundary_only) {
      std::vector<Gap> blocking = ClassifyFailure(records.back().name, records.back().error, {});
      for (const Gap& g : blocking) {
        if (g.type != GapType::kNativeLib) native_boundary_only = false;
      }
    }
    bool bottom_ok = entered_attach || loadlib_ok || native_boundary_only;

    const char* verdict = "FAIL";
    if (vm_crash) {
      verdict = vm_signal_crash ? "FAIL (vm-crash)" : "FAIL (guest-run-aborted)";
    } else if (identity_ok) {
      if (entered_attach) verdict = "PASS (attachBaseContext)";
      else if (loadlib_ok) verdict = "PASS (loadlib)";
      else if (native_boundary_only) verdict = "PASS (env-boundary)";
    } else {
      verdict = "FAIL (identity)";
    }

    // ---- 结构化缺口报告 ----
    AppendFmt(&report, "== device exam report (M3 设备化 语义保真验证) ==\n");
    AppendFmt(&report, "target: %s\n", target_apk.c_str());
    AppendFmt(&report, "boot: %s (builtin classes after boot: %zu)\n", runtime_dex.c_str(),
              linker.all_classes().size());
    AppendFmt(&report, "nativeLibDir: %s\n", native_lib_dir.c_str());
    if (so_index_ok) {
      AppendFmt(&report, "apk native libs: %zu entries (%s), %.1f MB, other-abi %d\n",
                ctx.so_index.entries().size(), kAbiDir,
                static_cast<double>(ctx.so_index.abi_total_bytes()) / 1024.0 / 1024.0,
                ctx.so_index.other_abi_count());
    } else {
      AppendFmt(&report, "apk native libs: index FAILED: %s\n", so_err.c_str());
    }
    AppendFmt(&report, "manifest: package=%s application=%s launcher=%s providers=%zu\n",
              mi.package_name.c_str(), cfg.application_class.c_str(),
              cfg.activity_class.c_str(), cfg.providers.size());
    AppendFmt(&report, "identity check: %s\n", identity_ok ? "ok" : "MISMATCH");

    AppendFmt(&report, "\n-- semantic face probes (%zu) --\n", probes.size());
    for (const Probe& p : probes) {
      AppendFmt(&report, "  %s %-40s %s\n", p.ok ? "ok  " : "FAIL", p.name.c_str(),
                p.detail.c_str());
    }

    AppendFmt(&report, "\n-- vm semantic face completion (M3 exam boot, %zu items) --\n",
              sem_added.size());
    for (const std::string& s : sem_added) {
      AppendFmt(&report, "  + %s\n", s.c_str());
    }

    // ProviderInfo 预装配/attach 注册诊断（FileProvider resolveContentProvider 面）
    {
      const auto& regs = driver.provider_registration();
      AppendFmt(&report, "\n-- provider registration (%zu) --\n", regs.size());
      for (const std::string& s : regs) {
        AppendFmt(&report, "  %s\n", s.c_str());
        ProgressAppend("preg " + s);
      }
    }

    AppendFmt(&report, "\n-- native library execution (%zu loads, %zu ok) --\n", loads.size(),
              loads_ok);
    for (size_t i = 0; i < loads.size(); i++) {
      const LibLoadRecord& l = loads[i];
      AppendFmt(&report, "  [%zu] %s -> %s\n", i + 1, l.name.c_str(), l.path.c_str());
      if (!l.extract.empty()) AppendFmt(&report, "      %s\n", l.extract.c_str());
      AppendFmt(&report, "      %s %s\n", l.ok ? "ok  " : "FAIL", l.detail.c_str());
    }

    // RegisterNatives 生效证据：JNI_OnLoad 登记的 native 方法清单
    {
      std::vector<std::string> natives;
      for (nestvm::runtime::VClass* k : linker.all_classes()) {
        for (const auto& m : k->direct_methods) {
          if (m.JniNativeFn() != nullptr) {
            natives.push_back(k->descriptor + "." + m.name + semface::MethodShortyForLog(m) + " (direct)");
          }
        }
        for (const auto& m : k->virtual_methods) {
          if (m.JniNativeFn() != nullptr) {
            natives.push_back(k->descriptor + "." + m.name + semface::MethodShortyForLog(m) + " (virtual)");
          }
        }
      }
      AppendFmt(&report, "\n-- registered native methods (%zu, RegisterNatives) --\n",
                natives.size());
      for (const std::string& s : natives) {
        AppendFmt(&report, "  %s\n", s.c_str());
      }
    }

    // JNI 面包屑尾部（诊断：guest native 崩溃前的 FindClass/Get*ID/字段链）
    {
      const std::vector<std::string>& tr = ctx.jni_trace;
      size_t show = tr.size() > 40 ? 40 : tr.size();
      AppendFmt(&report, "\n-- jni trace (last %zu of %zu in ring; %zu total) --\n", show, tr.size(),
                ctx.jni_trace_calls);
      for (size_t i = tr.size() - show; i < tr.size(); i++) {
        AppendFmt(&report, "  %s\n", tr[i].c_str());
      }
    }

    AppendFmt(&report, "\n-- phase sequence (%zu, chain %s) --\n", records.size(),
              ran ? "completed" : "fail-stop");
    for (size_t i = 0; i < records.size(); i++) {
      AppendFmt(&report, "  [%zu] %-32s %s %lldms\n", i + 1, records[i].name.c_str(),
                records[i].ok ? "ok  " : "FAIL",
                static_cast<long long>(records[i].elapsed_ms));
      if (!records[i].ok) {
        AppendFmt(&report, "        diagnosis: %s\n",
                  FirstLine(records[i].error, 400).c_str());
      }
    }
    AppendFmt(&report, "stop point: %s\n",
              records.empty() ? "(none)" : records.back().name.c_str());
    if (!records.empty() && !records.back().ok) {
      AppendFmt(&report, "stop diagnosis: %s\n", records.back().error.c_str());
    }
    if (!crash_frames.empty()) {
      // 崩溃帧链形态（归因：同帧重复 = 语义死循环；深链独帧 = 语义套娃）
      AppendFmt(&report, "\n-- crash frame chain (%zu innermost of %s) --\n", crash_frames.size(),
                crash_frame_shape.c_str());
      for (const std::string& f : crash_frames) {
        AppendFmt(&report, "  at %s\n", f.c_str());
      }
    }

    AppendFmt(&report, "\n-- gap list (%zu entries) --\n", gaps.size());
    for (size_t i = 0; i < gaps.size(); i++) {
      const Gap& g = gaps[i];
      AppendFmt(&report, "  #%zu [%s] %s\n", i + 1, GapTypeName(g.type), g.target.c_str());
      AppendFmt(&report, "      caller: %s\n", g.caller.c_str());
      AppendFmt(&report, "      diagnosis: %s\n", g.diagnosis.c_str());
      for (size_t f = 0; f < g.stack.size() && f < 12; f++) {
        AppendFmt(&report, "        at %s\n", g.stack[f].c_str());
      }
      AppendFmt(&report, "      fix: %s\n", g.fix.c_str());
    }
    // 分类统计（unique target）
    std::map<std::string, int> by_type;
    std::map<std::string, int> unique;
    for (const Gap& g : gaps) {
      by_type[GapTypeName(g.type)]++;
      unique[std::string(GapTypeName(g.type)) + " " + g.target]++;
    }
    AppendFmt(&report, "\n-- gap summary --\n");
    for (const auto& [k, v] : by_type) {
      AppendFmt(&report, "  %-22s %d\n", k.c_str(), v);
    }
    AppendFmt(&report, "  unique (type,target)   %zu\n", unique.size());

    AppendFmt(&report, "\n-- bottom line --\n");
    if (vm_crash) {
      AppendFmt(&report, "%s (%s)\n",
                vm_signal_crash ? "vm native crash: YES" : "guest run aborted (no signal)",
                vm_crash_detail.c_str());
    }
    // 堆水位 + 自动 GC 观测（docs 12 章 22.10 AllocateInternalWithGc 重试链）：
    // gc 轮数/累计回收/重试链救回次数。裸兜底异常诊断面：klass==null 兜底 =
    // 异常类缺失或堆分配失败；used≈capacity 即 OOM 归因（自动 GC 耗尽 =
    // 存活集超容量）。
    AppendFmt(&report, "heap: %.1f MB used / %zu MB cap, live %zu, gc %zu runs (%.1f MB freed, %zu alloc recovered)\n",
              heap.bytes_allocated() / (1024.0 * 1024.0), heap.capacity() / (1024 * 1024),
              heap.live_count(), heap.gc_runs(), heap.gc_freed_bytes() / (1024.0 * 1024.0),
              heap.alloc_recovered());
    AppendFmt(&report, "loadLibrary segment passed: %s (%zu loads, %zu ok)\n",
              loadlib_ok ? "YES" : "NO", loads.size(), loads_ok);
    AppendFmt(&report, "entered application.attachBaseContext: %s\n",
              entered_attach ? "YES" : "NO");
    if (!entered_attach && native_boundary_only) {
      AppendFmt(&report,
                "blocked at native boundary: environment/privilege limitation "
                "(docs 29.2)\n");
    }
    AppendFmt(&report, "last phase: %s\n",
              records.empty() ? "(none)" : records.back().name.c_str());
    AppendFmt(&report, "RESULT: %s\n", verdict);
    (void)bottom_ok;

    // 解除设备钩子（上下文随本调用销毁）
    nestvm::runtime::SetLibraryLoader(nullptr);
    DeactivateExamContext(&ctx, nullptr);
  } while (false);

  return report;
}

void InstallDeviceExamServices() {
  StartSelfSmapsDumper();
  nestvm::session::InstallSessionRunner(&RunApkLifecycleGuest);
  nestvm::runtime::SetDeviceContextResetHook(ResetAppModeDeviceContext);
  nestvm::framework::SetServiceComponentResolver(
      [](nestvm::runtime::VMState& state, nestvm::runtime::VObject* intent,
         std::string* package_name, std::string* class_name) {
        return ResolveServiceComponentInfo(
            state, reinterpret_cast<nestvm::runtime::ObjHeader*>(intent),
            package_name, class_name);
      });
}

std::string RunDeviceExam(const std::string& runtime_dex_path,
                          const std::string& apk_path) {
  return RunDeviceExamImpl(runtime_dex_path, apk_path);
}

}  // namespace nestvm::diagnostics
