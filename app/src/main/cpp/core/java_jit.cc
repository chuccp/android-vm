// Java 层热点统计 + 轻量 DEX→ARM64 JIT（原型）。
//
// 目标不是一次实现完整 ART 优化编译器，而是建立可验证的分层执行骨架：
//   1) 入口热计数（直接映射表，零每方法内存）；
//   2) 热方法同步编译成宿主 ARM64 机器码（MAC_JIT/可执行 mmap）；
//   3) 机器码直接读写 Frame::regs（GC 现有帧扫描即可覆盖全部引用）；
//   4) invoke / static 字段 / const-string 复用解释器单条指令 helper；
//   5) 未覆盖 opcode 直接 bailout 回解释器，解释器保留作为完整兜底。
//
// 当前覆盖：move/const/return、int/long 算术与位运算（除 div/rem）、
// 条件/无条件分支（含回边安全点）、数组读写（除 aput-object）、实例字段
// 读写（编译期解析偏移）、static 字段/字符串/invoke helper、array-length。
// 已覆盖：对象分配/类型检查/switch/monitor/fill-array-data 与全部
// 标量 float/double 算术、比较与类型转换（rem 复用宿主 libm fmod）。
// move-exception / 异常抛点仍走 bailout 由解释器统一查 handler。

#include "core/java_jit.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <algorithm>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <android/log.h>
#include <sys/mman.h>
#include <unistd.h>
#if defined(__ANDROID__)
#include <sys/system_properties.h>
#endif

#include "core/class_linker.h"
#include "core/execution_context.h"
#include "core/interpreter.h"
#include "core/thread_runtime.h"
#include "core/vm_types.h"
#include "dex/opcodes.h"

#if defined(__aarch64__)
#include <sys/mman.h>
#include <unistd.h>
#if defined(__APPLE__)
#include <pthread.h>
#include <libkern/OSCacheControl.h>
#ifndef MAP_JIT
#define MAP_JIT 0x800
#endif
#endif
#endif

namespace nestvm::runtime {
namespace {

#if defined(__ANDROID__)
constexpr const char* kJitLogTag = "NestVmJavaJit";
#define JIT_LOG(level, fmt, ...) \
  __android_log_print(ANDROID_LOG_##level, kJitLogTag, fmt, ##__VA_ARGS__)
#else
#define JIT_LOG(level, fmt, ...) ((void)0)
#endif

std::atomic<int> g_enabled_override{-1};
std::atomic<uint32_t> g_threshold{200};

bool DefaultEnabled() {
#if defined(__aarch64__)
#if defined(__ANDROID__)
  static const bool on = [] {
    char v[PROP_VALUE_MAX] = {0};
    if (__system_property_get("debug.nestvm.javajit", v) > 0 && v[0] == '0' &&
        v[1] == '\0') {
      return false;
    }
    return true;
  }();
  return on;
#else
  return true;
#endif
#else
  return false;
#endif
}

// JIT 浮点取余：复用宿主 libm fmod，保持与解释器 std::fmod 完全一致
// （NaN/Inf/0 的边界语义由同一实现保证）。
static float JitFmodF(float x, float y) { return std::fmod(x, y); }
static double JitFmodD(double x, double y) { return std::fmod(x, y); }

bool JitVerboseProperty() {
#if defined(__ANDROID__)
  char v[PROP_VALUE_MAX] = {0};
  return __system_property_get("debug.nestvm.javajitverbose", v) > 0 &&
         v[0] == '1' && v[1] == '\0';
#else
  return false;
#endif
}

// ---- 热点表 ----
// 2 路组相联（8192 组 × 2 路，总槽数不变）：两个热方法哈希到同组时可以
// 共存，不会像直接映射那样互相清零导致永远达不到阈值。
constexpr size_t kHeatSlots = 16384;
constexpr size_t kHeatWays = 2;
constexpr size_t kHeatSets = kHeatSlots / kHeatWays;
struct HeatSlot {
  std::atomic<uintptr_t> method{0};
  std::atomic<uint32_t> count{0};
};
[[maybe_unused]] HeatSlot g_heat[kHeatSets][kHeatWays];

// 诊断：编译期按 opcode 屏蔽（debug.nestvm.javajitnoops=54,fa,...），
// 仅用于二分语义回归，默认空=全部允许。解析为 256 位位图，单次编译复用。
bool ParseDisabledOpcodeMask(uint64_t mask[4]) {
  mask[0] = mask[1] = mask[2] = mask[3] = 0;
#if defined(__ANDROID__)
  char v[PROP_VALUE_MAX] = {0};
  const int n = __system_property_get("debug.nestvm.javajitnoops", v);
  if (n <= 0) return false;
  const char* p = v;
  bool any = false;
  while (*p != '\0') {
    while (*p == ' ' || *p == ',' || *p == ';') ++p;
    if (*p == '\0') break;
    uint32_t val = 0;
    bool digits = false;
    while (*p != '\0' && *p != ',' && *p != ' ' && *p != ';') {
      const char ch = *p++;
      uint32_t d = 0;
      if (ch >= '0' && ch <= '9') d = static_cast<uint32_t>(ch - '0');
      else if (ch >= 'a' && ch <= 'f') d = static_cast<uint32_t>(ch - 'a' + 10);
      else if (ch >= 'A' && ch <= 'F') d = static_cast<uint32_t>(ch - 'A' + 10);
      else if (ch == 'x' || ch == 'X') continue;
      else continue;
      val = (val << 4) | d;
      digits = true;
    }
    if (digits && val < 256u) {
      mask[val >> 6] |= 1ull << (val & 63u);
      any = true;
    }
  }
  return any;
#else
  return false;
#endif
}

// 编译/统计状态
std::timed_mutex g_compile_mutex;
std::unordered_set<const VMethod*> g_rejected;
std::atomic<uint32_t> g_compiled{0};
std::atomic<uint32_t> g_compile_failed{0};
std::atomic<uint64_t> g_jit_runs{0};
std::atomic<uint64_t> g_jit_returns{0};
std::atomic<uint32_t> g_bailouts[256];
// 按方法统计 bailout：直接映射原子表，热路径不加锁；碰撞只会推迟惩罚。
constexpr size_t kBailoutSlots = 4096;
constexpr uint32_t kBailoutDisableThreshold = 256;
struct BailoutSlot {
  std::atomic<uintptr_t> method{0};
  std::atomic<uint32_t> count{0};
};
[[maybe_unused]] BailoutSlot g_method_bailouts[kBailoutSlots];
std::atomic<uint32_t> g_bailout_disabled{0};
std::atomic<uint64_t> g_code_bytes_mapped{0};
[[maybe_unused]] constexpr uint64_t kMaxCodeBytesMapped = 4ull * 1024 * 1024;
std::atomic<bool> g_exec_mem_failed{false};

// ---- 可回收代码缓存 ----
// 每个已编译方法一块独立 mmap。预算吃紧时把冷方法的入口清空（后续调用回落
// 解释器），再由后台回收线程在维护型 STW 下确认没有线程停在 JIT 机器码里，
// 然后 munmap 把内存还给系统。被淘汰的方法不写 g_rejected，热度回升后可重编。
constexpr uint32_t kJitTickShift = 6;  // 每 64 次 JIT 运行推进一个 tick
constexpr uint32_t kDefaultColdTicks = 1024;         // 连续这么多 tick 未被采样到才算冷
constexpr uint32_t kDefaultMinResidencyTicks = 256;  // 编译后至少驻留这么多 tick
constexpr uint64_t kReclaimHeadroomBytes = 256 * 1024;
constexpr uint64_t kRetiredReclaimThresholdBytes = 512 * 1024;
constexpr int kReclaimStwTimeoutMs = 20;
constexpr int kReclaimAttempts = 8;
constexpr int kReclaimRetryMs = 20;

std::atomic<uint64_t> g_code_budget{kMaxCodeBytesMapped};
std::atomic<uint32_t> g_cold_ticks{kDefaultColdTicks};
std::atomic<uint32_t> g_min_residency_ticks{kDefaultMinResidencyTicks};
std::atomic<uint32_t> g_compile_deferred{0};
// 没有 ExecutionContext 的宿主单流线程（JavaJitRun 的 context == nullptr）无法
// 逐帧保护：只要有这类线程停在 JIT 帧里，回收回调整轮跳过（保守）。
std::atomic<uint32_t> g_untracked_jit_frames{0};

struct CodeRecord {
  VMethod* method = nullptr;
  void* mem = nullptr;
  uint32_t map_size = 0;
  uint32_t compile_tick = 0;
  uint32_t last_used_tick = 0;
  bool retired = false;
  // 复制产生的共享块：多个 VMethod 指向同一段代码，munmap 会让另一方悬空，
  // 所以共享块永不 munmap、永不淘汰（记录里的方法指针只做键，不再解引用）。
  bool shared = false;
};

// 记录表与回收线程用堆分配且永不析构：回收线程是 detach 的常驻线程，
// 进程退出/静态析构期不能再碰已销毁的锁与条件变量。
struct CodeCacheState {
  std::mutex mu;
  std::condition_variable cv;
  std::vector<CodeRecord> records;
  std::unordered_map<const VMethod*, size_t> index;
  uint64_t retired_bytes = 0;
  bool reclaim_requested = false;
  bool worker_started = false;
  std::atomic<uint32_t> evicted{0};
  std::atomic<uint64_t> reclaimed_bytes{0};
  std::atomic<uint32_t> reclaim_rounds{0};
  std::atomic<uint32_t> reclaim_skips{0};
  std::atomic<uint32_t> protected_blocks{0};
};

CodeCacheState& CodeCache() {
  static CodeCacheState* state = new CodeCacheState();
  return *state;
}

uint32_t CurrentJitTick() {
  return static_cast<uint32_t>(g_jit_runs.load(std::memory_order_relaxed) >>
                               kJitTickShift);
}

// 淘汰后把该方法的热计数清零：入口已空，重新数到阈值才能再次编译。
void ResetHeatSlot(const VMethod* method) {
  const uintptr_t key = reinterpret_cast<uintptr_t>(method);
  const size_t set = ((key >> 4) * 2654435761u) % kHeatSets;
  for (size_t w = 0; w < kHeatWays; ++w) {
    if (g_heat[set][w].method.load(std::memory_order_relaxed) == key) {
      g_heat[set][w].count.store(0, std::memory_order_relaxed);
    }
  }
}

void NoteMethodUsed(const VMethod* method) {
  if (method == nullptr) return;
  CodeCacheState& s = CodeCache();
  std::lock_guard<std::mutex> lock(s.mu);
  auto it = s.index.find(method);
  if (it == s.index.end()) return;
  s.records[it->second].last_used_tick = CurrentJitTick();
}

void RegisterCodeRecord(VMethod* method, void* mem, uint32_t map_size) {
  CodeCacheState& s = CodeCache();
  std::lock_guard<std::mutex> lock(s.mu);
  auto it = s.index.find(method);
  if (it != s.index.end() && !s.records[it->second].retired) {
    // 防御：旧块仍登记为有效（编译前提是入口为空，正常不会发生），退役旧块
    // 交给回收线程，避免记账泄漏。
    CodeRecord& old = s.records[it->second];
    old.retired = true;
    s.retired_bytes += old.map_size;
  }
  const uint32_t tick = CurrentJitTick();
  CodeRecord r;
  r.method = method;
  r.mem = mem;
  r.map_size = map_size;
  r.compile_tick = tick;
  r.last_used_tick = tick;
  s.index[method] = s.records.size();
  s.records.push_back(r);
}

void ReclaimWorker();

void RequestReclaimLocked(CodeCacheState& s) {
  s.reclaim_requested = true;
  if (!s.worker_started) {
    s.worker_started = true;
    // 维护型 STW 只允许宿主侧线程调用：这里起一条常驻回收线程。
    std::thread(ReclaimWorker).detach();
  }
  s.cv.notify_all();
}

// bailout 停用后把该方法的代码块标记退役（入口已清空），交给回收线程 munmap。
void RetireMethodCode(const VMethod* method) {
  CodeCacheState& s = CodeCache();
  std::lock_guard<std::mutex> lock(s.mu);
  auto it = s.index.find(method);
  if (it == s.index.end()) return;
  CodeRecord& r = s.records[it->second];
  if (r.retired) return;
  r.retired = true;
  s.retired_bytes += r.map_size;
  if (s.retired_bytes >= kRetiredReclaimThresholdBytes) RequestReclaimLocked(s);
}

// 预算吃紧时调用（调用方持有 g_compile_mutex）：按最久未用淘汰冷方法，只清
// 入口不动内存；真正 munmap 由回收线程在 STW 下做。返回本次退役的块数。
uint32_t RetireColdCode(uint64_t need_bytes) {
  CodeCacheState& s = CodeCache();
  std::lock_guard<std::mutex> lock(s.mu);
  const uint32_t tick = CurrentJitTick();
  const uint32_t cold_ticks = g_cold_ticks.load(std::memory_order_relaxed);
  const uint32_t residency = g_min_residency_ticks.load(std::memory_order_relaxed);
  std::vector<size_t> victims;
  for (size_t i = 0; i < s.records.size(); ++i) {
    const CodeRecord& r = s.records[i];
    if (r.retired) continue;
    // 共享块（复制产生的多 owner）不淘汰：清了入口也腾不出内存（永不 munmap）。
    if (r.shared) continue;
    if (tick - r.last_used_tick < cold_ticks) continue;
    if (tick - r.compile_tick < residency) continue;
    victims.push_back(i);
  }
  uint32_t retired = 0;
  if (!victims.empty()) {
    std::sort(victims.begin(), victims.end(), [&s](size_t a, size_t b) {
      return s.records[a].last_used_tick < s.records[b].last_used_tick;
    });
    uint64_t pending = s.retired_bytes;
    for (size_t i : victims) {
      if (pending >= need_bytes + kReclaimHeadroomBytes) break;
      CodeRecord& r = s.records[i];
      r.retired = true;
      r.method->SetJitEntry(nullptr);
      ResetHeatSlot(r.method);
      pending += r.map_size;
      s.retired_bytes += r.map_size;
      s.evicted.fetch_add(1, std::memory_order_relaxed);
      ++retired;
    }
  }
  if (retired != 0 || s.retired_bytes >= kRetiredReclaimThresholdBytes) {
    RequestReclaimLocked(s);
  }
  return retired;
}

// 在途 JIT 帧所属方法（STW 下读帧栈无竞争）。
struct InFlightMethods {
  std::vector<const VMethod*> methods;
};

void CollectInFlightMethods(ExecutionContext* ctx, void* arg) {
  auto* out = static_cast<InFlightMethods*>(arg);
  if (ctx == nullptr) return;
  for (const Frame* f : ctx->frame_stack) {
    if (f != nullptr && f->in_jit && f->method != nullptr) {
      out->methods.push_back(f->method);
    }
  }
}

// 维护型 STW 回调：此刻全部 guest 线程都停在安全点，帧栈与 in_jit 读起来没有
// 竞争。只保护在途方法对应的代码块——有线程正跑在某个已退役方法的机器码里时，
// 那一块留到它退出 JIT 帧后的下一轮再 munmap；其余退役块照常释放，不再整轮跳过。
void ReclaimAtSafepoint(void*) {
  InFlightMethods inflight;
  ForEachExecutionContext(&CollectInFlightMethods, &inflight);
  CodeCacheState& s = CodeCache();
  if (g_untracked_jit_frames.load(std::memory_order_acquire) != 0) {
    // 宿主单流线程（无 ExecutionContext）无法逐帧保护：整轮跳过，绝不带病回收。
    s.reclaim_skips.fetch_add(1, std::memory_order_relaxed);
    return;
  }
  std::lock_guard<std::mutex> lock(s.mu);
  size_t keep = 0;
  uint64_t freed = 0;
  uint64_t retired_left = 0;
  uint32_t protected_now = 0;
  bool had_retired = false;
  for (size_t i = 0; i < s.records.size(); ++i) {
    const CodeRecord r = s.records[i];
    if (!r.retired) {
      s.records[keep++] = r;
      continue;
    }
    had_retired = true;
    if (r.shared) continue;  // 共享块：丢弃记录但不 munmap（另一 owner 仍在用）
    if (std::find(inflight.methods.begin(), inflight.methods.end(), r.method) !=
        inflight.methods.end()) {
      // 在途方法：保留退役状态，等它退出 JIT 帧后的下一轮再 munmap。
      s.records[keep++] = r;
      retired_left += r.map_size;
      ++protected_now;
      continue;
    }
    ::munmap(r.mem, r.map_size);
    g_code_bytes_mapped.fetch_sub(r.map_size, std::memory_order_relaxed);
    freed += r.map_size;
  }
  s.records.resize(keep);
  s.index.clear();
  for (size_t i = 0; i < s.records.size(); ++i) {
    s.index[s.records[i].method] = i;
  }
  s.retired_bytes = retired_left;
  if (freed != 0) {
    s.reclaimed_bytes.fetch_add(freed, std::memory_order_relaxed);
    s.reclaim_rounds.fetch_add(1, std::memory_order_relaxed);
  }
  if (protected_now != 0) {
    s.protected_blocks.fetch_add(protected_now, std::memory_order_relaxed);
  }
  if (had_retired && freed == 0) {
    s.reclaim_skips.fetch_add(1, std::memory_order_relaxed);
  }
}

void ReclaimWorker() {
  CodeCacheState& s = CodeCache();
  for (;;) {
    {
      std::unique_lock<std::mutex> lock(s.mu);
      s.cv.wait(lock, [&s] { return s.reclaim_requested; });
      s.reclaim_requested = false;
    }
    for (int attempt = 0; attempt < kReclaimAttempts; ++attempt) {
      bool has_retired = false;
      {
        std::lock_guard<std::mutex> lock(s.mu);
        has_retired = s.retired_bytes != 0;
      }
      if (!has_retired) break;
      // 抢不到 GC 串行锁 / 有线程未到安全点 / 仍有线程停在 JIT 帧内：都留待
      // 下一轮，绝不带病回收。
      RunWithMaintenanceStw(kReclaimStwTimeoutMs, &ReclaimAtSafepoint, nullptr);
      {
        std::lock_guard<std::mutex> lock(s.mu);
        has_retired = s.retired_bytes != 0;
      }
      if (!has_retired) break;
      std::this_thread::sleep_for(std::chrono::milliseconds(kReclaimRetryMs));
    }
  }
}

#if defined(__aarch64__)
// 可执行内存分配：Android/Linux 先 RWX，失败再 memfd/RW->RX；macOS 使用
// MAP_JIT + pthread_jit_write_protect_np（Apple Silicon W^X 要求）。
void* AllocateExecutable(size_t size, std::vector<uint32_t>* code,
                         size_t* map_size_out = nullptr) {
  const size_t bytes = code->size() * sizeof(uint32_t);
  if (bytes == 0) return nullptr;
  size_t map_size = (bytes + 4095u) & ~size_t{4095u};
  if (map_size_out != nullptr) *map_size_out = map_size;
  void* mem = nullptr;
#if defined(__APPLE__)
  mem = mmap(nullptr, map_size, PROT_READ | PROT_WRITE | PROT_EXEC,
             MAP_PRIVATE | MAP_ANONYMOUS | MAP_JIT, -1, 0);
  if (mem == MAP_FAILED) {
    mem = mmap(nullptr, map_size, PROT_READ | PROT_WRITE | PROT_EXEC,
               MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (mem == MAP_FAILED) mem = nullptr;
  }
  if (mem != nullptr) {
    pthread_jit_write_protect_np(0);
    std::memcpy(mem, code->data(), bytes);
    sys_icache_invalidate(mem, map_size);
    pthread_jit_write_protect_np(1);
  }
#else
  // 先试 RWX（部分 Android 版本允许）。
  mem = mmap(nullptr, map_size, PROT_READ | PROT_WRITE | PROT_EXEC,
             MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (mem == MAP_FAILED) {
    mem = mmap(nullptr, map_size, PROT_READ | PROT_WRITE,
               MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (mem == MAP_FAILED) {
      mem = nullptr;
    } else {
      std::memcpy(mem, code->data(), bytes);
      __builtin___clear_cache(static_cast<char*>(mem),
                              static_cast<char*>(mem) + bytes);
      if (mprotect(mem, map_size, PROT_READ | PROT_EXEC) != 0) {
        munmap(mem, map_size);
        mem = nullptr;
      } else {
        __builtin___clear_cache(static_cast<char*>(mem),
                                static_cast<char*>(mem) + bytes);
      }
    }
  } else {
    std::memcpy(mem, code->data(), bytes);
    __builtin___clear_cache(static_cast<char*>(mem),
                            static_cast<char*>(mem) + bytes);
  }
#endif
  if (mem != nullptr) {
    g_code_bytes_mapped.fetch_add(map_size, std::memory_order_relaxed);
  }
  return mem;
}

// ---- 极简 AArch64 机器码发射器（仅本文件使用的子集）----
class Arm64Jit {
 public:
  explicit Arm64Jit(uint32_t nregs) : nregs_(nregs) {}

  bool ok() const { return ok_; }
  std::vector<uint32_t>& code() { return code_; }

  static constexpr int SP = 31;

  enum Cond : uint8_t {
    EQ = 0, NE = 1, HS = 2, LO = 3, MI = 4, PL = 5, VS = 6, VC = 7,
    GE = 10, LT = 11, GT = 12, LE = 13,
  };

  // 本地标签/退出块
  int NewLocal() {
    locals_.push_back(kUnbound);
    return static_cast<int>(locals_.size()) - 1;
  }
  void BindLocal(int id) {
    if (id >= 0 && static_cast<size_t>(id) < locals_.size()) {
      locals_[id] = code_.size();
    }
  }
  int EpilogueLabel() { return epilogue_; }
  int BailoutLabel() { return bailout_; }
  int AbortLabel() { return abort_; }
  void InitExitLabels() {
    epilogue_ = NewLocal();
    bailout_ = NewLocal();
    abort_ = NewLocal();
  }
  void FinishExitBlocks() {
    BindLocal(bailout_);
    MovzW(0, 1);  // kBailToInterpreter
    BL(epilogue_);
    BindLocal(abort_);
    MovzW(0, 2);  // kAborted
    BindLocal(epilogue_);  // 正常返回路径也跳到这里（w0=0）
    LdrX(29, SP, 0);
    LdrX(30, SP, 8);
    LdrX(19, SP, 16);
    LdrX(20, SP, 24);
    LdrX(21, SP, 32);
    LdrX(22, SP, 40);
    AddSpImm(48);
    Ret();
  }

  // ---- 指令 ----
  void Raw(uint32_t v) { code_.push_back(v); }
  static uint32_t R(int r) { return static_cast<uint32_t>(r & 31); }

  // ---- 标量浮点/双精度（V0..V7 为调用者保存暂存；不进 JIT 帧状态）----
  void FmovSFromW(int sd, int wn) { Raw(0x1E270000u | (R(wn) << 5) | R(sd)); }
  void FmovWFromS(int wd, int sn) { Raw(0x1E260000u | (R(sn) << 5) | R(wd)); }
  void FmovDFromX(int dd, int xn) { Raw(0x9E670000u | (R(xn) << 5) | R(dd)); }
  void FmovXFromD(int xd, int dn) { Raw(0x9E660000u | (R(dn) << 5) | R(xd)); }
  void Fp3(uint32_t base, int d, int n, int m) {
    Raw(base | (R(m) << 16) | (R(n) << 5) | R(d));
  }
  void FaddS(int d, int n, int m) { Fp3(0x1E202800u, d, n, m); }
  void FaddD(int d, int n, int m) { Fp3(0x1E602800u, d, n, m); }
  void FsubS(int d, int n, int m) { Fp3(0x1E203800u, d, n, m); }
  void FsubD(int d, int n, int m) { Fp3(0x1E603800u, d, n, m); }
  void FmulS(int d, int n, int m) { Fp3(0x1E200800u, d, n, m); }
  void FmulD(int d, int n, int m) { Fp3(0x1E600800u, d, n, m); }
  void FdivS(int d, int n, int m) { Fp3(0x1E201800u, d, n, m); }
  void FdivD(int d, int n, int m) { Fp3(0x1E601800u, d, n, m); }
  void FnegS(int d, int n) { Raw(0x1E214000u | (R(n) << 5) | R(d)); }
  void FnegD(int d, int n) { Raw(0x1E614000u | (R(n) << 5) | R(d)); }
  void FcmpS(int n, int m) { Raw(0x1E202000u | (R(m) << 16) | (R(n) << 5)); }
  void FcmpD(int n, int m) { Raw(0x1E602000u | (R(m) << 16) | (R(n) << 5)); }
  void FcvtDFromS(int dd, int sn) { Raw(0x1E22C000u | (R(sn) << 5) | R(dd)); }
  void FcvtSFromD(int sd, int dn) { Raw(0x1E624000u | (R(dn) << 5) | R(sd)); }
  void ScvtfSFromW(int sd, int wn) { Raw(0x1E220000u | (R(wn) << 5) | R(sd)); }
  void ScvtfSFromX(int sd, int xn) { Raw(0x9E220000u | (R(xn) << 5) | R(sd)); }
  void ScvtfDFromW(int dd, int wn) { Raw(0x1E620000u | (R(wn) << 5) | R(dd)); }
  void ScvtfDFromX(int dd, int xn) { Raw(0x9E620000u | (R(xn) << 5) | R(dd)); }
  void FcvtzsWFromS(int wd, int sn) { Raw(0x1E380000u | (R(sn) << 5) | R(wd)); }
  void FcvtzsXFromS(int xd, int sn) { Raw(0x9E380000u | (R(sn) << 5) | R(xd)); }
  void FcvtzsWFromD(int wd, int dn) { Raw(0x1E780000u | (R(dn) << 5) | R(wd)); }
  void FcvtzsXFromD(int xd, int dn) { Raw(0x9E780000u | (R(dn) << 5) | R(xd)); }

  void MovX(int rd, int rn) { Raw(0xAA0003E0u | (R(rn) << 16) | R(rd)); }
  void MovW(int rd, int rn) { Raw(0x2A0003E0u | (R(rn) << 16) | R(rd)); }
  void MovzX(int rd, uint16_t imm, int hw = 0) {
    Raw(0xD2800000u | (static_cast<uint32_t>(hw) << 21) |
        (static_cast<uint32_t>(imm) << 5) | R(rd));
  }
  void MovzW(int rd, uint16_t imm, int hw = 0) {
    Raw(0x52800000u | (static_cast<uint32_t>(hw) << 21) |
        (static_cast<uint32_t>(imm) << 5) | R(rd));
  }
  void MovkX(int rd, uint16_t imm, int hw) {
    Raw(0xF2800000u | (static_cast<uint32_t>(hw) << 21) |
        (static_cast<uint32_t>(imm) << 5) | R(rd));
  }
  void MovImm64(int rd, uint64_t v) {
    for (int hw = 0; hw < 4; ++hw) {
      const uint16_t part = static_cast<uint16_t>((v >> (16 * hw)) & 0xffffu);
      if (hw == 0) {
        MovzX(rd, part, 0);
      } else if (part != 0) {
        MovkX(rd, part, hw);
      }
    }
  }
  void AddSpImm(uint32_t imm) {
    if (imm > 4095u) { ok_ = false; return; }
    Raw(0x91000000u | (imm << 10) | (R(31) << 5) | R(31));
  }
  void SubSpImm(uint32_t imm) {
    if (imm > 4095u) { ok_ = false; return; }
    Raw(0xD1000000u | (imm << 10) | (R(31) << 5) | R(31));
  }
  void AddXImm(int rd, int rn, uint32_t imm) {
    if (imm > 4095u) { ok_ = false; return; }
    Raw(0x91000000u | (imm << 10) | (R(rn) << 5) | R(rd));
  }
  void AddX(int rd, int rn, int rm) {
    Raw(0x8B000000u | (R(rm) << 16) | (R(rn) << 5) | R(rd));
  }
  void SubX(int rd, int rn, int rm) {
    Raw(0xCB000000u | (R(rm) << 16) | (R(rn) << 5) | R(rd));
  }
  void NegX(int rd, int rm) { Raw(0xCB0003E0u | (R(rm) << 16) | R(rd)); }
  void MvnX(int rd, int rm) { Raw(0xAA2003E0u | (R(rm) << 16) | R(rd)); }
  void AddW(int rd, int rn, int rm) {
    Raw(0x0B000000u | (R(rm) << 16) | (R(rn) << 5) | R(rd));
  }
  void SubW(int rd, int rn, int rm) {
    Raw(0x4B000000u | (R(rm) << 16) | (R(rn) << 5) | R(rd));
  }
  void MulW(int rd, int rn, int rm) {
    Raw(0x1B000000u | (R(rm) << 16) | (R(31) << 10) | (R(rn) << 5) | R(rd));
  }
  void MulX(int rd, int rn, int rm) {
    Raw(0x9B000000u | (R(rm) << 16) | (R(31) << 10) | (R(rn) << 5) | R(rd));
  }
  void SdivW(int rd, int rn, int rm) {
    Raw(0x1AC00C00u | (R(rm) << 16) | (R(rn) << 5) | R(rd));
  }
  void SdivX(int rd, int rn, int rm) {
    Raw(0x9AC00C00u | (R(rm) << 16) | (R(rn) << 5) | R(rd));
  }
  void MsubW(int rd, int rn, int rm, int ra) {
    Raw(0x1B008000u | (R(rm) << 16) | (R(ra) << 10) | (R(rn) << 5) | R(rd));
  }
  void MsubX(int rd, int rn, int rm, int ra) {
    Raw(0x9B008000u | (R(rm) << 16) | (R(ra) << 10) | (R(rn) << 5) | R(rd));
  }
  void AndW(int rd, int rn, int rm) {
    Raw(0x0A000000u | (R(rm) << 16) | (R(rn) << 5) | R(rd));
  }
  void OrW(int rd, int rn, int rm) {
    Raw(0x2A000000u | (R(rm) << 16) | (R(rn) << 5) | R(rd));
  }
  void EorW(int rd, int rn, int rm) {
    Raw(0x4A000000u | (R(rm) << 16) | (R(rn) << 5) | R(rd));
  }
  void AndX(int rd, int rn, int rm) {
    Raw(0x8A000000u | (R(rm) << 16) | (R(rn) << 5) | R(rd));
  }
  void OrX(int rd, int rn, int rm) {
    Raw(0xAA000000u | (R(rm) << 16) | (R(rn) << 5) | R(rd));
  }
  void EorX(int rd, int rn, int rm) {
    Raw(0xCA000000u | (R(rm) << 16) | (R(rn) << 5) | R(rd));
  }
  void NegW(int rd, int rm) { Raw(0x4B0003E0u | (R(rm) << 16) | R(rd)); }
  void MvnW(int rd, int rm) { Raw(0x2A2003E0u | (R(rm) << 16) | R(rd)); }
  void LslvW(int rd, int rn, int rm) {
    Raw(0x1AC02000u | (R(rm) << 16) | (R(rn) << 5) | R(rd));
  }
  void LsrvW(int rd, int rn, int rm) {
    Raw(0x1AC02400u | (R(rm) << 16) | (R(rn) << 5) | R(rd));
  }
  void AsrvW(int rd, int rn, int rm) {
    Raw(0x1AC02800u | (R(rm) << 16) | (R(rn) << 5) | R(rd));
  }
  void LslvX(int rd, int rn, int rm) {
    Raw(0x9AC02000u | (R(rm) << 16) | (R(rn) << 5) | R(rd));
  }
  void LsrvX(int rd, int rn, int rm) {
    Raw(0x9AC02400u | (R(rm) << 16) | (R(rn) << 5) | R(rd));
  }
  void AsrvX(int rd, int rn, int rm) {
    Raw(0x9AC02800u | (R(rm) << 16) | (R(rn) << 5) | R(rd));
  }
  void LslImmX(int rd, int rn, uint32_t shift) {
    if (shift == 0) { MovX(rd, rn); return; }
    if (shift >= 64) { ok_ = false; return; }
    const uint32_t immr = (64u - shift) & 63u;
    const uint32_t imms = 63u - shift;
    Raw(0xD3400000u | (immr << 16) | (imms << 10) | (R(rn) << 5) | R(rd));
  }
  void SxtbW(int rd, int rn) { Raw(0x13001C00u | (R(rn) << 5) | R(rd)); }
  void SxthW(int rd, int rn) { Raw(0x13003C00u | (R(rn) << 5) | R(rd)); }
  void SxtbX(int rd, int rn) { Raw(0x93401C00u | (R(rn) << 5) | R(rd)); }
  void SxthX(int rd, int rn) { Raw(0x93403C00u | (R(rn) << 5) | R(rd)); }
  void SxtwX(int rd, int rn) { Raw(0x93407C00u | (R(rn) << 5) | R(rd)); }
  void UxtbW(int rd, int rn) { Raw(0x53001C00u | (R(rn) << 5) | R(rd)); }
  void UxthW(int rd, int rn) { Raw(0x53003C00u | (R(rn) << 5) | R(rd)); }

  void CmpW(int ra, int rb) {
    Raw(0x6B00001Fu | (R(rb) << 16) | (R(ra) << 5));
  }
  void CmpX(int ra, int rb) {
    Raw(0xEB00001Fu | (R(rb) << 16) | (R(ra) << 5));
  }
  void CmpWImm(int ra, uint32_t imm) {
    if (imm > 4095u) { ok_ = false; return; }
    Raw(0x7100001Fu | (imm << 10) | (R(ra) << 5));
  }
  void CsetW(int rd, Cond cond) {
    Raw(0x1A9F07E0u | (((static_cast<uint32_t>(cond) ^ 1u) & 0xfu) << 12) | R(rd));
  }
  void CsetmW(int rd, Cond cond) {
    Raw(0x5A9F03E0u | (((static_cast<uint32_t>(cond) ^ 1u) & 0xfu) << 12) | R(rd));
  }

  void LdrX(int rt, int rn, uint32_t off) {
    if ((off & 7u) != 0 || off > 32760u) { ok_ = false; return; }
    Raw(0xF9400000u | ((off >> 3) << 10) | (R(rn) << 5) | R(rt));
  }
  void StrX(int rt, int rn, uint32_t off) {
    if ((off & 7u) != 0 || off > 32760u) { ok_ = false; return; }
    Raw(0xF9000000u | ((off >> 3) << 10) | (R(rn) << 5) | R(rt));
  }
  void LdrW(int rt, int rn, uint32_t off) {
    if ((off & 3u) != 0 || off > 16380u) { ok_ = false; return; }
    Raw(0xB9400000u | ((off >> 2) << 10) | (R(rn) << 5) | R(rt));
  }
  void StrW(int rt, int rn, uint32_t off) {
    if ((off & 3u) != 0 || off > 16380u) { ok_ = false; return; }
    Raw(0xB9000000u | ((off >> 2) << 10) | (R(rn) << 5) | R(rt));
  }

  // 数组/寄存器偏移访存（Xm 已为字节偏移）
  // LDAR/STLR（无立即数偏移）：volatile 实例字段的 acquire/release 原子读写。
  // 字段槽恒 8 字节对齐，统一用 64-bit 原子访存再按字段类型窄化，与解释器
  // ExecuteFieldSlow(LoadSlotVolatile/StoreSlotVolatile, NarrowRead/Write) 一致。
  void LdarX(int rt, int rn) { Raw(0xC8DFFC00u | (R(rn) << 5) | R(rt)); }
  void StlrX(int rt, int rn) { Raw(0xC89FFC00u | (R(rn) << 5) | R(rt)); }
  void LdrXReg(int rt, int rn, int rm) {
    Raw(0xF8606800u | (R(rm) << 16) | (R(rn) << 5) | R(rt));
  }
  void StrXReg(int rt, int rn, int rm) {
    Raw(0xF8206800u | (R(rm) << 16) | (R(rn) << 5) | R(rt));
  }
  void LdrWReg(int rt, int rn, int rm) {
    Raw(0xB8606800u | (R(rm) << 16) | (R(rn) << 5) | R(rt));
  }
  void StrWReg(int rt, int rn, int rm) {
    Raw(0xB8206800u | (R(rm) << 16) | (R(rn) << 5) | R(rt));
  }
  void LdrBReg(int rt, int rn, int rm) {
    Raw(0x38606800u | (R(rm) << 16) | (R(rn) << 5) | R(rt));
  }
  void LdrSBReg(int rt, int rn, int rm) {
    // ldrsb Wt, [Xn, Xm]：低 32 位符号扩展（与 NarrowRead 32-bit 语义一致）
    Raw(0x38E06800u | (R(rm) << 16) | (R(rn) << 5) | R(rt));
  }
  void LdrHReg(int rt, int rn, int rm) {
    Raw(0x78606800u | (R(rm) << 16) | (R(rn) << 5) | R(rt));
  }
  void LdrSHReg(int rt, int rn, int rm) {
    // ldrsh Wt, [Xn, Xm]
    Raw(0x78E06800u | (R(rm) << 16) | (R(rn) << 5) | R(rt));
  }
  void StrBReg(int rt, int rn, int rm) {
    Raw(0x38206800u | (R(rm) << 16) | (R(rn) << 5) | R(rt));
  }
  void StrHReg(int rt, int rn, int rm) {
    Raw(0x78206800u | (R(rm) << 16) | (R(rn) << 5) | R(rt));
  }

  // ---- 分支/fixup ----
  enum class FixKind : uint8_t { kB, kBCond, kCbzW, kCbnzW, kCbzX, kCbnzX };
  struct Fixup {
    size_t pos = 0;
    FixKind kind = FixKind::kB;
    uint8_t cond = 0;
    int local = -1;
    uint32_t target_pc = 0;
  };

  void EmitB_Pc(uint32_t pc) {
    Fixup f; f.pos = code_.size(); f.kind = FixKind::kB; f.target_pc = pc;
    code_.push_back(0x14000000u);
    fixups_.push_back(f);
  }
  void EmitBCond_Pc(Cond cond, uint32_t pc) {
    Fixup f; f.pos = code_.size(); f.kind = FixKind::kBCond; f.cond = cond;
    f.target_pc = pc;
    code_.push_back(0x54000000u | (static_cast<uint32_t>(cond) & 0xfu));
    fixups_.push_back(f);
  }
  void BL(int local) { EmitLocal(FixKind::kB, 0, local, 0); }
  void BLocal(int local) { EmitLocal(FixKind::kB, 0, local, 0); }
  void BCondLocal(Cond cond, int local) {
    EmitLocal(FixKind::kBCond, static_cast<uint8_t>(cond), local, 0);
  }
  void CbzWLocal(int rt, int local) {
    EmitLocal(FixKind::kCbzW, 0, local, rt);
  }
  void CbnzWLocal(int rt, int local) {
    EmitLocal(FixKind::kCbnzW, 0, local, rt);
  }
  void CbzXLocal(int rt, int local) {
    EmitLocal(FixKind::kCbzX, 0, local, rt);
  }
  void CbnzXLocal(int rt, int local) {
    EmitLocal(FixKind::kCbnzX, 0, local, rt);
  }

  void Ret() { Raw(0xD65F03C0u); }
  void Blr(int rn) { Raw(0xD63F0000u | (R(rn) << 5)); }

  // ---- 常用组合 ----
  bool VRegOff(uint32_t v, uint32_t* out) const {
    const uint64_t off = static_cast<uint64_t>(v) * 8ull;
    if (off > 32760ull) return false;
    *out = static_cast<uint32_t>(off);
    return true;
  }
  void LdrVregX(int rt, uint32_t v) {
    uint32_t off = 0;
    if (!VRegOff(v, &off)) { ok_ = false; return; }
    LdrX(rt, 22, off);
  }
  void LdrVregW(int rt, uint32_t v) {
    uint32_t off = 0;
    if (!VRegOff(v, &off)) { ok_ = false; return; }
    LdrW(rt, 22, off);
  }
  void StrVregX(int rt, uint32_t v) {
    uint32_t off = 0;
    if (!VRegOff(v, &off)) { ok_ = false; return; }
    StrX(rt, 22, off);
  }
  void StrVregXMirror(int rt, uint32_t v) {
    StrVregX(rt, v);
    if (v + 1u < nregs_) StrVregX(rt, v + 1u);
  }
  void SetFramePc(uint32_t pc, uint32_t dex_pc_off) {
    if (pc <= 0xffffu) {
      MovzW(9, static_cast<uint16_t>(pc));
    } else {
      MovImm64(9, pc);
    }
    StrW(9, 21, dex_pc_off);
  }
  void CallHelper(const void* fn) {
    MovImm64(16, reinterpret_cast<uintptr_t>(fn));
    Blr(16);
  }

  // 最终补丁：PC 目标用 pc_offsets，局部标签用 locals。
  bool PatchAll(const std::vector<uint32_t>& pc_offsets) {
    if (!ok_) return false;
    for (const Fixup& f : fixups_) {
      size_t target = 0;
      if (f.local >= 0) {
        if (static_cast<size_t>(f.local) >= locals_.size()) return false;
        target = locals_[f.local];
      } else {
        if (f.target_pc >= pc_offsets.size()) return false;
        target = pc_offsets[f.target_pc];
      }
      if (target == kUnbound) return false;
      // f.pos / locals_ / pc_offsets 均以 32-bit 指令 word 为单位；A64 分支立即数
      // 也是「相对当前 PC 的指令条数」，不能按字节再除 4。
      const ptrdiff_t words = static_cast<ptrdiff_t>(target) -
                              static_cast<ptrdiff_t>(f.pos);
      uint32_t& insn = code_[f.pos];
      switch (f.kind) {
        case FixKind::kB: {
          if (words < -(1 << 25) || words >= (1 << 25)) return false;
          insn = 0x14000000u | (static_cast<uint32_t>(words) & 0x03FFFFFFu);
          break;
        }
        case FixKind::kBCond: {
          if (words < -(1 << 18) || words >= (1 << 18)) return false;
          insn = 0x54000000u | ((static_cast<uint32_t>(words) & 0x7FFFFu) << 5) |
                 (f.cond & 0xfu);
          break;
        }
        case FixKind::kCbzW: case FixKind::kCbnzW:
        case FixKind::kCbzX: case FixKind::kCbnzX: {
          if (words < -(1 << 18) || words >= (1 << 18)) return false;
          if (f.kind == FixKind::kCbzW) insn = 0x34000000u;
          else if (f.kind == FixKind::kCbnzW) insn = 0x35000000u;
          else if (f.kind == FixKind::kCbzX) insn = 0xB4000000u;
          else insn = 0xB5000000u;
          insn |= ((static_cast<uint32_t>(words) & 0x7FFFFu) << 5) | R(f.cond);
          break;
        }
      }
    }
    return ok_;
  }

  void InitPrologue() {
    SubSpImm(48);
    StrX(29, SP, 0);
    StrX(30, SP, 8);
    StrX(19, SP, 16);
    StrX(20, SP, 24);
    StrX(21, SP, 32);
    StrX(22, SP, 40);
    MovX(19, 0);  // state
    MovX(20, 1);  // context
    MovX(21, 2);  // frame
    MovX(22, 3);  // regs
  }

 private:
  static constexpr size_t kUnbound = static_cast<size_t>(-1);
  void EmitLocal(FixKind kind, uint8_t cond, int local, int rt) {
    Fixup f; f.pos = code_.size(); f.kind = kind; f.cond = cond; f.local = local;
    switch (kind) {
      case FixKind::kB: code_.push_back(0x14000000u); break;
      case FixKind::kBCond:
        code_.push_back(0x54000000u | (static_cast<uint32_t>(cond) & 0xfu));
        break;
      case FixKind::kCbzW: code_.push_back(0x34000000u | R(rt)); break;
      case FixKind::kCbnzW: code_.push_back(0x35000000u | R(rt)); break;
      case FixKind::kCbzX: code_.push_back(0xB4000000u | R(rt)); break;
      case FixKind::kCbnzX: code_.push_back(0xB5000000u | R(rt)); break;
    }
    if (kind == FixKind::kCbzW || kind == FixKind::kCbnzW ||
        kind == FixKind::kCbzX || kind == FixKind::kCbnzX) {
      f.cond = static_cast<uint8_t>(rt);
    }
    fixups_.push_back(f);
  }

  uint32_t nregs_ = 0;
  bool ok_ = true;
  std::vector<uint32_t> code_;
  std::vector<size_t> locals_;
  std::vector<Fixup> fixups_;
  int epilogue_ = -1;
  int bailout_ = -1;
  int abort_ = -1;
};
#endif  // __aarch64__

}  // namespace

// ---- 公共开关/统计 ----
bool JavaJitEnabled() {
  const int ov = g_enabled_override.load(std::memory_order_relaxed);
  if (ov >= 0) return ov != 0;
  return DefaultEnabled();
}
void JavaJitSetEnabled(bool on) {
  g_enabled_override.store(on ? 1 : 0, std::memory_order_relaxed);
}
void JavaJitSetThreshold(uint32_t calls) {
  g_threshold.store(calls == 0 ? 1 : calls, std::memory_order_relaxed);
}
uint32_t JavaJitThreshold() {
  return g_threshold.load(std::memory_order_relaxed);
}

void JavaJitSetCodeBudget(uint64_t bytes) {
  g_code_budget.store(bytes == 0 ? 1 : bytes, std::memory_order_relaxed);
}
uint64_t JavaJitCodeBudget() {
  return g_code_budget.load(std::memory_order_relaxed);
}
void JavaJitSetCodeCachePolicy(uint32_t cold_ticks, uint32_t min_residency_ticks) {
  g_cold_ticks.store(cold_ticks, std::memory_order_relaxed);
  g_min_residency_ticks.store(min_residency_ticks, std::memory_order_relaxed);
}
uint32_t JavaJitRequestCodeReclaim(uint64_t need_bytes) {
  // 与编译路径共用 g_compile_mutex：避免与同一方法的编译/安装交错。
  std::lock_guard<std::timed_mutex> lock(g_compile_mutex);
  const uint32_t retired = RetireColdCode(need_bytes);
  // 即使本轮没淘汰出新的冷代码也要唤醒回收线程：可能有此前退役（例如方法析构
  // 钩子标记的）代码块在等 STW 下 munmap。
  CodeCacheState& s = CodeCache();
  std::lock_guard<std::mutex> clock(s.mu);
  if (s.retired_bytes != 0) RequestReclaimLocked(s);
  return retired;
}
void JavaJitGetCodeCacheStats(JavaJitCodeCacheStats* out) {
  if (out == nullptr) return;
  CodeCacheState& s = CodeCache();
  std::lock_guard<std::mutex> lock(s.mu);
  uint32_t live = 0;
  uint32_t retired = 0;
  for (const CodeRecord& r : s.records) {
    if (r.retired) {
      ++retired;
    } else {
      ++live;
    }
  }
  out->budget_bytes = g_code_budget.load(std::memory_order_relaxed);
  out->mapped_bytes = g_code_bytes_mapped.load(std::memory_order_relaxed);
  out->live_blocks = live;
  out->retired_blocks = retired;
  out->evicted = s.evicted.load(std::memory_order_relaxed);
  out->deferred = g_compile_deferred.load(std::memory_order_relaxed);
  out->reclaimed_bytes = s.reclaimed_bytes.load(std::memory_order_relaxed);
  out->reclaim_rounds = s.reclaim_rounds.load(std::memory_order_relaxed);
  out->reclaim_skips = s.reclaim_skips.load(std::memory_order_relaxed);
  out->protected_blocks = s.protected_blocks.load(std::memory_order_relaxed);
}

// ---- VMethod 生命周期钩子（core/object_model.cc 调用）----
// 只拿代码缓存自己的叶子锁 s.mu，不碰 g_compile_mutex：钩子会在类链接/析构
// 上下文里被调用，绝不能与编译路径互锁；也绝不解引用正在搬移/析构的方法。

// 移动构造/赋值：native_data（连同 jit_entry）搬到 to，记录改键。
void JavaJitMoveCodeRecord(const VMethod* from, const VMethod* to) {
  if (from == nullptr || to == nullptr || from == to) return;
  CodeCacheState& s = CodeCache();
  std::lock_guard<std::mutex> lock(s.mu);
  auto it = s.index.find(from);
  if (it == s.index.end()) return;
  const size_t idx = it->second;
  s.index.erase(it);
  auto dup = s.index.find(to);
  if (dup != s.index.end()) {
    // 防御：目标已有记录（正常路径由 ForgetMethod 先清掉），退役它避免记账泄漏。
    CodeRecord& old = s.records[dup->second];
    if (!old.retired) {
      old.retired = true;
      s.retired_bytes += old.map_size;
    }
    s.index.erase(dup);
  }
  s.records[idx].method = const_cast<VMethod*>(to);
  s.index[to] = idx;
}

// 复制构造/赋值：to 拿到同一段代码的入口副本。共享块永不 munmap、永不淘汰，
// 所以给 to 登记一条 shared 记录，并把 from 的记录也标成 shared。
void JavaJitCopyCodeRecord(const VMethod* from, const VMethod* to, void* entry) {
  if (from == nullptr || to == nullptr || from == to || entry == nullptr) return;
  CodeCacheState& s = CodeCache();
  std::lock_guard<std::mutex> lock(s.mu);
  uint32_t map_size = 0;
  auto it = s.index.find(from);
  if (it != s.index.end()) {
    CodeRecord& src = s.records[it->second];
    src.shared = true;
    map_size = src.map_size;
  }
  auto dup = s.index.find(to);
  if (dup != s.index.end()) {
    s.records[dup->second].shared = true;
    return;
  }
  CodeRecord r;
  r.method = const_cast<VMethod*>(to);
  r.mem = entry;
  r.map_size = map_size;
  r.compile_tick = CurrentJitTick();
  r.last_used_tick = r.compile_tick;
  r.shared = true;
  s.index[to] = s.records.size();
  s.records.push_back(r);
}

// 析构：记录退役（只当键用，不解引用——对象正在析构，native_data 即将删除）。
// 不在这里唤醒回收线程：析构可能发生在会话收尾，起线程/STW 不安全；下一次
// 预算吃紧或显式请求时再统一回收。
void JavaJitForgetMethod(const VMethod* method) {
  if (method == nullptr) return;
  CodeCacheState& s = CodeCache();
  std::lock_guard<std::mutex> lock(s.mu);
  auto it = s.index.find(method);
  if (it == s.index.end()) return;
  CodeRecord& r = s.records[it->second];
  s.index.erase(it);
  if (r.retired) return;
  r.retired = true;
  if (!r.shared) s.retired_bytes += r.map_size;
}

void JavaJitNoteBailout(uint32_t opcode) {
  if (opcode < 256) g_bailouts[opcode].fetch_add(1, std::memory_order_relaxed);
}

void JavaJitDumpStats() {
  JIT_LOG(INFO, "stats compiled=%u failed=%u runs=%llu returns=%llu codeKB=%llu "
               "exec_mem_failed=%d bailout_disabled=%u",
          g_compiled.load(std::memory_order_relaxed),
          g_compile_failed.load(std::memory_order_relaxed),
          static_cast<unsigned long long>(g_jit_runs.load(std::memory_order_relaxed)),
          static_cast<unsigned long long>(g_jit_returns.load(std::memory_order_relaxed)),
          static_cast<unsigned long long>(g_code_bytes_mapped.load(std::memory_order_relaxed) >> 10),
          g_exec_mem_failed.load(std::memory_order_relaxed) ? 1 : 0,
          g_bailout_disabled.load(std::memory_order_relaxed));
  JavaJitCodeCacheStats ccs{};
  JavaJitGetCodeCacheStats(&ccs);
  JIT_LOG(INFO,
          "code cache budgetKB=%llu mappedKB=%llu live=%u retired=%u evicted=%u "
          "deferred=%u reclaimedKB=%llu rounds=%u skips=%u protected=%u",
          static_cast<unsigned long long>(ccs.budget_bytes >> 10),
          static_cast<unsigned long long>(ccs.mapped_bytes >> 10),
          ccs.live_blocks, ccs.retired_blocks, ccs.evicted, ccs.deferred,
          static_cast<unsigned long long>(ccs.reclaimed_bytes >> 10),
          ccs.reclaim_rounds, ccs.reclaim_skips, ccs.protected_blocks);
  std::string top;
  for (int i = 0; i < 256; ++i) {
    const uint32_t n = g_bailouts[i].load(std::memory_order_relaxed);
    if (n == 0) continue;
    char buf[32];
    std::snprintf(buf, sizeof(buf), "0x%02x:%u ", i, n);
    top += buf;
  }
  if (!top.empty()) {
    JIT_LOG(INFO, "bailout ops: %s", top.c_str());
  }
}

void JavaJitMaybeDumpStats() {
#if defined(__ANDROID__)
  char v[PROP_VALUE_MAX] = {0};
  if (__system_property_get("debug.nestvm.javajitstats", v) <= 0 || v[0] != '1' ||
      v[1] != '\0') {
    return;
  }
  const int64_t now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                             std::chrono::steady_clock::now().time_since_epoch())
                             .count();
  static std::atomic<int64_t> last_dump_ms{0};
  int64_t prev = last_dump_ms.load(std::memory_order_relaxed);
  if (now_ms - prev < 5000) return;
  if (!last_dump_ms.compare_exchange_strong(prev, now_ms)) return;
  JavaJitDumpStats();
#endif
}

#if defined(__aarch64__)
namespace {
using namespace dex;

constexpr uint32_t PackS32(uint32_t lo16, uint32_t hi16) {
  return (lo16 & 0xffffu) | ((hi16 & 0xffffu) << 16);
}
constexpr int32_t Sgn4(uint32_t v) {
  return (v & 8u) ? static_cast<int32_t>(v | ~0xfu) : static_cast<int32_t>(v);
}
constexpr int32_t Sgn8(uint32_t v) {
  return (v & 0x80u) ? static_cast<int32_t>(v | ~0xffu) : static_cast<int32_t>(v);
}
constexpr int32_t Sgn16(uint32_t v) {
  return (v & 0x8000u) ? static_cast<int32_t>(v | ~0xffffu) : static_cast<int32_t>(v);
}
constexpr int32_t Sgn32(uint32_t v) { return static_cast<int32_t>(v); }

enum class ElemKind : uint8_t { kWord, kWide, kRef, kBool, kByte, kChar, kShort };

// 编译器：逐条 DEX 指令发射 ARM64；未覆盖的 opcode 发射 bailout 返回解释器。
class JavaJitCompiler {
 public:
  JavaJitCompiler(VMState& state, VMethod* method)
      : state_(state), method_(method), nregs_(0), asm_(0) {}

  bool Compile(std::vector<uint32_t>* out_code);

 private:
  void EmitBailout(uint32_t pc, uint32_t op) {
    if (pc == 0) unsupported_first_ = true;
    asm_.SetFramePc(pc, dex_pc_off_);
    if (op < 256) {
      asm_.MovzW(0, static_cast<uint16_t>(op));
      asm_.CallHelper(reinterpret_cast<const void*>(&JavaJitNoteBailout));
    }
    asm_.BLocal(asm_.BailoutLabel());
  }
  void EmitSetPc(uint32_t pc) { asm_.SetFramePc(pc, dex_pc_off_); }
  void EmitCallBoolHelper3(const void* fn, uint32_t pc) {
    EmitSetPc(pc);
    asm_.MovX(0, 19);
    asm_.MovX(1, 20);
    asm_.MovX(2, 21);
    asm_.MovImm64(3, pc);
    asm_.CallHelper(fn);
    asm_.CbzWLocal(0, asm_.BailoutLabel());
  }
  void EmitCallBoolHelper2(const void* fn, uint32_t pc) {
    EmitSetPc(pc);
    asm_.MovX(0, 19);
    asm_.MovX(1, 21);
    asm_.MovImm64(2, pc);
    asm_.CallHelper(fn);
    asm_.CbzWLocal(0, asm_.BailoutLabel());
  }
  void EmitNullCheck(int obj_reg, int32_t what, uint32_t pc) {
    const int ok_label = asm_.NewLocal();
    asm_.CbnzXLocal(obj_reg, ok_label);
    asm_.MovX(0, 19);
    asm_.MovX(1, 21);
    asm_.MovzW(2, static_cast<uint16_t>(what));
    asm_.CallHelper(reinterpret_cast<const void*>(&JavaJitThrowNull));
    asm_.BLocal(asm_.BailoutLabel());
    asm_.BindLocal(ok_label);
    (void)pc;
  }
  void EmitBoundsCheck(int idx_w, int len_w) {
    const int ok_label = asm_.NewLocal();
    const int fault_label = asm_.NewLocal();
    asm_.CmpW(idx_w, len_w);
    asm_.BCondLocal(Arm64Jit::HS, fault_label);
    asm_.BLocal(ok_label);
    asm_.BindLocal(fault_label);
    asm_.MovX(0, 19);
    asm_.MovX(1, 21);
    asm_.MovW(2, idx_w);
    asm_.MovW(3, len_w);
    asm_.CallHelper(reinterpret_cast<const void*>(&JavaJitThrowBounds));
    asm_.BLocal(asm_.BailoutLabel());
    asm_.BindLocal(ok_label);
  }

  // 将元素大小/类型映射到 load/store 策略。
  void EmitSwitch(const uint16_t* ins, uint32_t pc, bool packed);
  void EmitIntDivRem(bool is_rem, uint32_t dst, int wd, int wv);
  void EmitLongDivRem(bool is_rem, uint32_t dst, int xd, int xv);
  void EmitFloatBinOp(uint32_t op, uint32_t dst, uint32_t vb, uint32_t vc,
                      uint32_t pc);
  void EmitDoubleBinOp(uint32_t op, uint32_t dst, uint32_t vb, uint32_t vc,
                       uint32_t pc);
  void EmitFpCompare(bool is_double, bool nan_is_one, uint32_t dst,
                      uint32_t vb, uint32_t vc, uint32_t pc);
  void EmitArrayGet(const uint16_t* ins, uint32_t u0, uint32_t pc, ElemKind kind);
  void EmitArrayPut(const uint16_t* ins, uint32_t u0, uint32_t pc, ElemKind kind);
  void EmitInstanceField(bool is_get, const uint16_t* ins, uint32_t u0, uint32_t pc,
                         ElemKind kind);

  void EmitIntBinOp(uint32_t op, uint32_t dst, int wa, int wb, uint32_t pc);
  void EmitLongBinOp(uint32_t op, uint32_t dst, int xa, int xb, uint32_t pc);
  void EmitConstWide(uint32_t dst, uint64_t bits);
  void EmitReturnStatus(uint32_t status);

  bool EmitInstruction(uint32_t pc, const uint16_t* ins, uint32_t op, uint32_t width);
  void EmitPrologue();
  bool Finalize(std::vector<uint32_t>* out_code);

  VMState& state_;
  VMethod* method_ = nullptr;
  uint32_t nregs_ = 0;
  Arm64Jit asm_;
  uint32_t dex_pc_off_ = 0;
  uint64_t disabled_mask_[4] = {0, 0, 0, 0};
  bool first_instruction_ = true;
  bool unsupported_first_ = false;
  std::vector<uint32_t> pc_offsets_;
};

void JavaJitCompiler::EmitPrologue() {
  Frame dummy;
  dex_pc_off_ = static_cast<uint32_t>(
      reinterpret_cast<char*>(&dummy.dex_pc) - reinterpret_cast<char*>(&dummy));
  asm_.InitPrologue();
  // 默认返回状态 0 由各 return 指令设置；退出块负责非正常状态。
  asm_.InitExitLabels();
}

void JavaJitCompiler::EmitReturnStatus(uint32_t status) {
  if (status == 0) {
    asm_.MovzW(0, 0);
  } else {
    asm_.MovzW(0, static_cast<uint16_t>(status));
  }
  asm_.BL(asm_.EpilogueLabel());
}

void JavaJitCompiler::EmitConstWide(uint32_t dst, uint64_t bits) {
  asm_.MovImm64(9, bits);
  asm_.StrVregXMirror(9, dst);
}

void JavaJitCompiler::EmitIntBinOp(uint32_t op, uint32_t dst, int wa, int wb,
                                   uint32_t pc) {
  (void)pc;
  switch (op) {
    case kAddInt: asm_.AddW(9, wa, wb); break;
    case kSubInt: asm_.SubW(9, wa, wb); break;
    case kMulInt: asm_.MulW(9, wa, wb); break;
    case kAndInt: asm_.AndW(9, wa, wb); break;
    case kOrInt: asm_.OrW(9, wa, wb); break;
    case kXorInt: asm_.EorW(9, wa, wb); break;
    case kShlInt: asm_.LslvW(9, wa, wb); break;
    case kShrInt: asm_.AsrvW(9, wa, wb); break;
    case kUshrInt: asm_.LsrvW(9, wa, wb); break;
    default: asm_.MovzW(9, 0); break;
  }
  asm_.StrVregX(9, dst);
}

void JavaJitCompiler::EmitLongBinOp(uint32_t op, uint32_t dst, int xa, int xb,
                                    uint32_t pc) {
  (void)pc;
  switch (op) {
    case kAddLong: asm_.AddX(9, xa, xb); break;
    case kSubLong: asm_.SubX(9, xa, xb); break;
    case kMulLong: asm_.MulX(9, xa, xb); break;
    case kAndLong: asm_.AndX(9, xa, xb); break;
    case kOrLong: asm_.OrX(9, xa, xb); break;
    case kXorLong: asm_.EorX(9, xa, xb); break;
    case kShlLong: asm_.LslvX(9, xa, xb); break;
    case kShrLong: asm_.AsrvX(9, xa, xb); break;
    case kUshrLong: asm_.LsrvX(9, xa, xb); break;
    default: asm_.MovImm64(9, 0); break;
  }
  asm_.StrVregXMirror(9, dst);
}

void JavaJitCompiler::EmitSwitch(const uint16_t* ins, uint32_t pc, bool packed) {
  const uint32_t op = ins[0] & 0xffu;
  const uint32_t aa = (ins[0] >> 8) & 0xffu;
  const dex::CodeItem* code = method_ != nullptr ? method_->Code() : nullptr;
  if (code == nullptr || code->insns == nullptr) {
    EmitBailout(pc, op);
    return;
  }
  const int32_t rel = static_cast<int32_t>(
      ins[1] | (static_cast<uint32_t>(ins[2]) << 16));
  const int64_t payload_pc = static_cast<int64_t>(pc) + rel;
  const uint16_t expect =
      packed ? dex::kPackedSwitchPayload : dex::kSparseSwitchPayload;
  if (payload_pc < 0 || payload_pc + 2 > code->insns_size) {
    EmitBailout(pc, op);
    return;
  }
  const uint16_t* payload = code->insns + payload_pc;
  if (payload[0] != expect) {
    EmitBailout(pc, op);
    return;
  }
  const uint32_t count = payload[1];
  const int64_t need = packed ? 4 + 2 * count : 2 + 4 * count;
  if (payload_pc + need > code->insns_size) {
    EmitBailout(pc, op);
    return;
  }
  std::vector<int32_t> keys;
  std::vector<uint32_t> targets;
  keys.reserve(count);
  targets.reserve(count);
  bool ok = true;
  if (packed) {
    const int32_t first = static_cast<int32_t>(
        payload[2] | (static_cast<uint32_t>(payload[3]) << 16));
    for (uint32_t i = 0; i < count; ++i) {
      const uint32_t w = 4 + 2 * i;
      const int32_t delta =
          static_cast<int32_t>(payload[w] | (static_cast<uint32_t>(payload[w + 1]) << 16));
      const int64_t target = static_cast<int64_t>(pc) + delta;
      if (target < 0 || target >= code->insns_size) { ok = false; break; }
      keys.push_back(static_cast<int32_t>(static_cast<uint32_t>(first) + i));
      targets.push_back(static_cast<uint32_t>(target));
    }
  } else {
    const uint32_t targets_base = 2 + 2 * count;
    for (uint32_t i = 0; i < count; ++i) {
      const uint32_t kw = 2 + 2 * i;
      const uint32_t tw = targets_base + 2 * i;
      const int32_t key =
          static_cast<int32_t>(payload[kw] | (static_cast<uint32_t>(payload[kw + 1]) << 16));
      const int32_t delta = static_cast<int32_t>(
          payload[tw] | (static_cast<uint32_t>(payload[tw + 1]) << 16));
      const int64_t target = static_cast<int64_t>(pc) + delta;
      if (target < 0 || target >= code->insns_size) { ok = false; break; }
      keys.push_back(key);
      targets.push_back(static_cast<uint32_t>(target));
    }
  }
  if (!ok) {
    EmitBailout(pc, op);
    return;
  }
  asm_.LdrVregW(9, aa);
  std::vector<int> labels;
  labels.reserve(count);
  for (uint32_t i = 0; i < count; ++i) {
    const int local = asm_.NewLocal();
    asm_.MovImm64(10, static_cast<uint32_t>(keys[i]));
    asm_.CmpW(9, 10);
    asm_.BCondLocal(Arm64Jit::EQ, local);
    labels.push_back(local);
  }
  const int end = asm_.NewLocal();
  asm_.BLocal(end);
  for (uint32_t i = 0; i < count; ++i) {
    asm_.BindLocal(labels[i]);
    const uint32_t target = targets[i];
    if (target < pc) {
      EmitSetPc(target);
      asm_.MovX(0, 19);
      asm_.MovX(1, 20);
      asm_.CallHelper(reinterpret_cast<const void*>(&JavaJitBackedgeCheck));
      asm_.CbzWLocal(0, asm_.AbortLabel());
    }
    asm_.EmitB_Pc(target);
  }
  asm_.BindLocal(end);
}

void JavaJitCompiler::EmitIntDivRem(bool is_rem, uint32_t dst, int wd, int wv) {
  asm_.CbzWLocal(wv, asm_.BailoutLabel());
  const int normal = asm_.NewLocal();
  asm_.MovImm64(11, 0xFFFFFFFFull);
  asm_.CmpW(wv, 11);
  asm_.BCondLocal(Arm64Jit::NE, normal);
  asm_.MovImm64(12, 0x80000000ull);
  asm_.CmpW(wd, 12);
  asm_.BCondLocal(Arm64Jit::EQ, asm_.BailoutLabel());
  asm_.BindLocal(normal);
  if (!is_rem) {
    asm_.SdivW(9, wd, wv);
  } else {
    asm_.SdivW(11, wd, wv);
    asm_.MsubW(9, 11, wv, wd);
  }
  asm_.StrVregX(9, dst);
}

void JavaJitCompiler::EmitLongDivRem(bool is_rem, uint32_t dst, int xd, int xv) {
  asm_.CbzXLocal(xv, asm_.BailoutLabel());
  const int normal = asm_.NewLocal();
  asm_.MovImm64(11, ~0ull);
  asm_.CmpX(xv, 11);
  asm_.BCondLocal(Arm64Jit::NE, normal);
  asm_.MovImm64(12, 0x8000000000000000ull);
  asm_.CmpX(xd, 12);
  asm_.BCondLocal(Arm64Jit::EQ, asm_.BailoutLabel());
  asm_.BindLocal(normal);
  if (!is_rem) {
    asm_.SdivX(9, xd, xv);
  } else {
    asm_.SdivX(11, xd, xv);
    asm_.MsubX(9, 11, xv, xd);
  }
  asm_.StrVregXMirror(9, dst);
}

void JavaJitCompiler::EmitFloatBinOp(uint32_t op, uint32_t dst, uint32_t vb,
                                      uint32_t vc, uint32_t pc) {
  asm_.LdrVregW(9, vb);
  asm_.LdrVregW(10, vc);
  asm_.FmovSFromW(0, 9);
  asm_.FmovSFromW(1, 10);
  switch (op) {
    case kAddFloat: case kAddFloat2addr: asm_.FaddS(0, 0, 1); break;
    case kSubFloat: case kSubFloat2addr: asm_.FsubS(0, 0, 1); break;
    case kMulFloat: case kMulFloat2addr: asm_.FmulS(0, 0, 1); break;
    case kDivFloat: case kDivFloat2addr: asm_.FdivS(0, 0, 1); break;
    case kRemFloat: case kRemFloat2addr:
      EmitSetPc(pc);
      asm_.CallHelper(reinterpret_cast<const void*>(&JitFmodF));
      break;
    default:
      asm_.MovzW(0, 0);
      break;
  }
  asm_.FmovWFromS(9, 0);
  asm_.StrVregX(9, dst);
}

void JavaJitCompiler::EmitDoubleBinOp(uint32_t op, uint32_t dst, uint32_t vb,
                                       uint32_t vc, uint32_t pc) {
  asm_.LdrVregX(9, vb);
  asm_.LdrVregX(10, vc);
  asm_.FmovDFromX(0, 9);
  asm_.FmovDFromX(1, 10);
  switch (op) {
    case kAddDouble: case kAddDouble2addr: asm_.FaddD(0, 0, 1); break;
    case kSubDouble: case kSubDouble2addr: asm_.FsubD(0, 0, 1); break;
    case kMulDouble: case kMulDouble2addr: asm_.FmulD(0, 0, 1); break;
    case kDivDouble: case kDivDouble2addr: asm_.FdivD(0, 0, 1); break;
    case kRemDouble: case kRemDouble2addr:
      EmitSetPc(pc);
      asm_.CallHelper(reinterpret_cast<const void*>(&JitFmodD));
      break;
    default:
      asm_.MovzW(0, 0);
      break;
  }
  asm_.FmovXFromD(9, 0);
  asm_.StrVregXMirror(9, dst);
}

void JavaJitCompiler::EmitFpCompare(bool is_double, bool nan_is_one,
                                     uint32_t dst, uint32_t vb, uint32_t vc,
                                     uint32_t pc) {
  (void)pc;
  if (is_double) {
    asm_.LdrVregX(9, vb);
    asm_.LdrVregX(10, vc);
    asm_.FmovDFromX(0, 9);
    asm_.FmovDFromX(1, 10);
    asm_.FcmpD(0, 1);
  } else {
    asm_.LdrVregW(9, vb);
    asm_.LdrVregW(10, vc);
    asm_.FmovSFromW(0, 9);
    asm_.FmovSFromW(1, 10);
    asm_.FcmpS(0, 1);
  }
  // FCMP 后：EQ 相等，MI 有序小于；VS 为无序（NaN）。cmpl 把 NaN 归为 -1，
  // cmpg 把 NaN 归为 +1；有序大于均为 +1。
  const int zero_lbl = asm_.NewLocal();
  const int neg_lbl = asm_.NewLocal();
  const int done_lbl = asm_.NewLocal();
  asm_.CsetW(11, Arm64Jit::EQ);
  asm_.CbnzWLocal(11, zero_lbl);
  asm_.CsetW(11, Arm64Jit::MI);
  if (!nan_is_one) {
    asm_.CsetW(12, Arm64Jit::VS);
    asm_.OrW(11, 11, 12);
  }
  asm_.CbnzWLocal(11, neg_lbl);
  asm_.MovzW(9, 1);
  asm_.BLocal(done_lbl);
  asm_.BindLocal(zero_lbl);
  asm_.MovzW(9, 0);
  asm_.BLocal(done_lbl);
  asm_.BindLocal(neg_lbl);
  asm_.MovImm64(9, 0xFFFFFFFFull);
  asm_.BindLocal(done_lbl);
  asm_.StrVregX(9, dst);
}

void JavaJitCompiler::EmitArrayGet(const uint16_t* ins, uint32_t u0, uint32_t pc,
                                   ElemKind kind) {
  (void)u0;
  const uint32_t aa = (ins[0] >> 8) & 0xffu;
  const uint32_t arr_reg = ins[1] & 0xffu;
  const uint32_t idx_reg = (ins[1] >> 8) & 0xffu;
  EmitSetPc(pc);
  asm_.LdrVregX(10, arr_reg);
  EmitNullCheck(10, 1, pc);
  asm_.LdrVregW(11, idx_reg);
  asm_.LdrW(12, 10, 8);  // VArray::length
  EmitBoundsCheck(11, 12);
  asm_.AddXImm(13, 10, 16);  // VArray::data()
  uint32_t shift = 0;
  switch (kind) {
    case ElemKind::kWord: shift = 2; break;
    case ElemKind::kWide: case ElemKind::kRef: shift = 3; break;
    case ElemKind::kChar: case ElemKind::kShort: shift = 1; break;
    default: shift = 0; break;
  }
  asm_.LslImmX(14, 11, shift);
  switch (kind) {
    case ElemKind::kWord:
      asm_.LdrWReg(9, 13, 14);
      asm_.StrVregX(9, aa);
      break;
    case ElemKind::kWide:
    case ElemKind::kRef:
      asm_.LdrXReg(9, 13, 14);
      if (kind == ElemKind::kWide) {
        asm_.StrVregXMirror(9, aa);
      } else {
        asm_.StrVregX(9, aa);
      }
      break;
    case ElemKind::kBool:
      asm_.LdrBReg(9, 13, 14);
      asm_.CmpWImm(9, 0);
      asm_.CsetW(9, Arm64Jit::NE);
      asm_.StrVregX(9, aa);
      break;
    case ElemKind::kByte:
      asm_.LdrSBReg(9, 13, 14);
      asm_.StrVregX(9, aa);
      break;
    case ElemKind::kChar:
      asm_.LdrHReg(9, 13, 14);
      asm_.StrVregX(9, aa);
      break;
    case ElemKind::kShort:
      asm_.LdrSHReg(9, 13, 14);
      asm_.StrVregX(9, aa);
      break;
  }
}

void JavaJitCompiler::EmitArrayPut(const uint16_t* ins, uint32_t u0, uint32_t pc,
                                   ElemKind kind) {
  (void)u0;
  const uint32_t src = (ins[0] >> 8) & 0xffu;
  const uint32_t arr_reg = ins[1] & 0xffu;
  const uint32_t idx_reg = (ins[1] >> 8) & 0xffu;
  EmitSetPc(pc);
  asm_.LdrVregX(10, arr_reg);
  EmitNullCheck(10, 2, pc);
  asm_.LdrVregW(11, idx_reg);
  asm_.LdrW(12, 10, 8);
  EmitBoundsCheck(11, 12);
  asm_.LdrVregX(9, src);
  asm_.AddXImm(13, 10, 16);
  uint32_t shift = 0;
  switch (kind) {
    case ElemKind::kWord: shift = 2; break;
    case ElemKind::kWide: case ElemKind::kRef: shift = 3; break;
    case ElemKind::kChar: case ElemKind::kShort: shift = 1; break;
    default: shift = 0; break;
  }
  asm_.LslImmX(14, 11, shift);
  switch (kind) {
    case ElemKind::kWord:
      asm_.StrWReg(9, 13, 14);
      break;
    case ElemKind::kWide:
    case ElemKind::kRef:
      asm_.StrXReg(9, 13, 14);
      break;
    case ElemKind::kBool:
    case ElemKind::kByte:
      asm_.StrBReg(9, 13, 14);
      break;
    case ElemKind::kChar:
    case ElemKind::kShort:
      asm_.StrHReg(9, 13, 14);
      break;
  }
}

void JavaJitCompiler::EmitInstanceField(bool is_get, const uint16_t* ins,
                                       uint32_t u0, uint32_t pc, ElemKind kind) {
  const uint32_t field_idx = ins[1];
  VField* f = nullptr;
  if (state_.linker != nullptr) {
    f = state_.linker->ResolveField(method_->DexFile(), field_idx);
  }
  // 编译期解析失败不能把异常遗留给随后正常执行的方法：这里只决定是否可编译，
  // 真正运行期若仍走到 iget/iput 会由解释器按标准异常路径处理。
  if (state_.HasPendingException()) state_.ClearException();
  const uint32_t a4 = (u0 >> 8) & 0xfu;
  const uint32_t b4 = (u0 >> 12) & 0xfu;
  if (f == nullptr || f->is_static || f->declaring == nullptr) {
    if (JitVerboseProperty()) {
      __android_log_print(ANDROID_LOG_INFO, "NestVmJavaJit",
                          "field-bail %s.%s op=%02x idx=%u f=%p static=%d decl=%p",
                          method_ && method_->declaring ? method_->declaring->descriptor.c_str() : "?",
                          method_ ? method_->name.c_str() : "?", u0 & 0xffu, field_idx,
                          (void*)f, f ? (int)f->is_static : -1,
                          f ? (void*)f->declaring : nullptr);
    }
    EmitBailout(pc, u0 & 0xffu);
    return;
  }
  const bool is_volatile = (f->access_flags & 0x40u) != 0;
  const uint64_t off64 = 8ull + f->offset;  // ObjHeader 8B + field offset
  if ((off64 & 7ull) != 0 || off64 > 32760ull) {
    EmitBailout(pc, u0 & 0xffu);
    return;
  }
  const uint32_t off = static_cast<uint32_t>(off64);
  EmitSetPc(pc);
  asm_.LdrVregX(10, b4);  // receiver
  if (is_get) {
    EmitNullCheck(10, 3, pc);
    if (is_volatile) {
      asm_.AddXImm(13, 10, off);
      asm_.LdarX(9, 13);
    } else {
      asm_.LdrX(9, 10, off);
    }
    switch (kind) {
      case ElemKind::kWord: asm_.MovW(9, 9); break;
      case ElemKind::kRef: break;
      case ElemKind::kWide: break;
      case ElemKind::kBool:
        asm_.UxtbW(9, 9);
        asm_.CmpWImm(9, 0);
        asm_.CsetW(9, Arm64Jit::NE);
        break;
      case ElemKind::kByte: asm_.SxtbW(9, 9); break;
      case ElemKind::kChar: asm_.UxthW(9, 9); break;
      case ElemKind::kShort: asm_.SxthW(9, 9); break;
    }
    if (kind == ElemKind::kWide) {
      asm_.StrVregXMirror(9, a4);
    } else {
      asm_.StrVregX(9, a4);
    }
  } else {
    EmitNullCheck(10, 4, pc);
    asm_.LdrVregX(9, a4);
    switch (kind) {
      case ElemKind::kWord: asm_.MovW(9, 9); break;
      case ElemKind::kRef: break;
      case ElemKind::kWide: break;
      case ElemKind::kBool: asm_.UxtbW(9, 9); break;
      case ElemKind::kByte: asm_.SxtbX(9, 9); break;
      case ElemKind::kChar: asm_.UxthW(9, 9); break;
      case ElemKind::kShort: asm_.SxthX(9, 9); break;
    }
    if (is_volatile) {
      asm_.AddXImm(13, 10, off);
      asm_.StlrX(9, 13);
    } else {
      asm_.StrX(9, 10, off);
    }
  }
}

bool JavaJitCompiler::EmitInstruction(uint32_t pc, const uint16_t* ins, uint32_t op,
                                      uint32_t width) {
  (void)width;
  const uint32_t u0 = ins[0];
  const uint32_t aa = (u0 >> 8) & 0xffu;
  const uint32_t a4 = (u0 >> 8) & 0xfu;
  const uint32_t b4 = (u0 >> 12) & 0xfu;
  const bool is_first = first_instruction_;
  first_instruction_ = false;

  auto note_unsupported = [&]() {
    if (is_first) unsupported_first_ = true;
    EmitBailout(pc, op);
  };

  if (op < 256 && (disabled_mask_[op >> 6] & (1ull << (op & 63u))) != 0) {
    note_unsupported();
    return asm_.ok();
  }

  switch (op) {
    case kNop: {
      if (u0 != 0) {  // switch/array-data payload：非指令，按不可编译处理
        note_unsupported();
      }
      break;
    }
    case kMove:
      asm_.LdrVregX(9, b4);
      asm_.StrVregX(9, a4);
      break;
    case kMoveFrom16:
      asm_.LdrVregX(9, ins[1]);
      asm_.StrVregX(9, aa);
      break;
    case kMove16:
      asm_.LdrVregX(9, ins[2]);
      asm_.StrVregX(9, ins[1]);
      break;
    case kMoveWide:
      asm_.LdrVregX(9, b4);
      asm_.StrVregXMirror(9, a4);
      break;
    case kMoveWideFrom16:
      asm_.LdrVregX(9, ins[1]);
      asm_.StrVregXMirror(9, aa);
      break;
    case kMoveWide16:
      asm_.LdrVregX(9, ins[2]);
      asm_.StrVregXMirror(9, ins[1]);
      break;
    case kMoveObject:
      asm_.LdrVregX(9, b4);
      asm_.StrVregX(9, a4);
      break;
    case kMoveObjectFrom16:
      asm_.LdrVregX(9, ins[1]);
      asm_.StrVregX(9, aa);
      break;
    case kMoveObject16:
      asm_.LdrVregX(9, ins[2]);
      asm_.StrVregX(9, ins[1]);
      break;
    case kMoveResult:
      asm_.LdrVregW(9, nregs_);
      asm_.StrVregX(9, aa);
      break;
    case kMoveResultWide:
      asm_.LdrVregX(9, nregs_);
      asm_.StrVregXMirror(9, aa);
      break;
    case kMoveResultObject:
      asm_.LdrVregX(9, nregs_);
      asm_.StrVregX(9, aa);
      break;
    case kReturnVoid:
      EmitReturnStatus(0);
      break;
    case kReturn:
      asm_.LdrVregW(9, aa);
      asm_.StrVregX(9, nregs_);
      EmitReturnStatus(0);
      break;
    case kReturnWide:
      asm_.LdrVregX(9, aa);
      asm_.StrVregX(9, nregs_);
      EmitReturnStatus(0);
      break;
    case kReturnObject:
      asm_.LdrVregX(9, aa);
      asm_.StrVregX(9, nregs_);
      EmitReturnStatus(0);
      break;

    // ---- const ----
    case kConst4: {
      const int32_t v = Sgn4(b4);
      asm_.MovImm64(9, static_cast<uint32_t>(v));
      asm_.StrVregX(9, a4);
      break;
    }
    case kConst16: {
      const int32_t v = Sgn16(ins[1]);
      asm_.MovImm64(9, static_cast<uint32_t>(v));
      asm_.StrVregX(9, aa);
      break;
    }
    case kConst: {
      const uint32_t v = PackS32(ins[1], ins[2]);
      asm_.MovImm64(9, v);
      asm_.StrVregX(9, aa);
      break;
    }
    case kConstHigh16: {
      const uint32_t v = static_cast<uint32_t>(ins[1]) << 16;
      asm_.MovImm64(9, v);
      asm_.StrVregX(9, aa);
      break;
    }
    case kConstWide16: {
      const int64_t v = Sgn16(ins[1]);
      EmitConstWide(aa, static_cast<uint64_t>(v));
      break;
    }
    case kConstWide32: {
      const int64_t v = Sgn32(PackS32(ins[1], ins[2]));
      EmitConstWide(aa, static_cast<uint64_t>(v));
      break;
    }
    case kConstWide: {
      const uint64_t v = static_cast<uint64_t>(ins[1]) |
                         (static_cast<uint64_t>(ins[2]) << 16) |
                         (static_cast<uint64_t>(ins[3]) << 32) |
                         (static_cast<uint64_t>(ins[4]) << 48);
      EmitConstWide(aa, v);
      break;
    }
    case kConstWideHigh16: {
      const uint64_t v = static_cast<uint64_t>(ins[1]) << 48;
      EmitConstWide(aa, v);
      break;
    }
    case kConstString:
    case kConstStringJumbo:
      EmitCallBoolHelper2(reinterpret_cast<const void*>(&JavaJitConstStringOpcode), pc);
      break;
    case kConstClass:
      EmitCallBoolHelper2(reinterpret_cast<const void*>(&JavaJitConstClassOpcode), pc);
      break;
    case kNewInstance:
      EmitCallBoolHelper2(reinterpret_cast<const void*>(&JavaJitNewInstanceOpcode), pc);
      break;
    case kNewArray:
      EmitCallBoolHelper2(reinterpret_cast<const void*>(&JavaJitNewArrayOpcode), pc);
      break;
    case kFilledNewArray:
    case kFilledNewArrayRange:
      EmitCallBoolHelper2(reinterpret_cast<const void*>(&JavaJitFilledNewArrayOpcode), pc);
      break;
    case kCheckCast:
      EmitCallBoolHelper2(reinterpret_cast<const void*>(&JavaJitCheckCastOpcode), pc);
      break;
    case kInstanceOf:
      EmitCallBoolHelper2(reinterpret_cast<const void*>(&JavaJitInstanceOfOpcode), pc);
      break;
    case kThrow:
      EmitCallBoolHelper2(reinterpret_cast<const void*>(&JavaJitThrowOpcode), pc);
      break;
    case kMonitorEnter:
      EmitCallBoolHelper2(reinterpret_cast<const void*>(&JavaJitMonitorEnterOpcode), pc);
      break;
    case kMonitorExit:
      EmitCallBoolHelper2(reinterpret_cast<const void*>(&JavaJitMonitorExitOpcode), pc);
      break;
    case kFillArrayData:
      EmitCallBoolHelper2(reinterpret_cast<const void*>(&JavaJitFillArrayDataOpcode), pc);
      break;

    // ---- goto / branch ----
    case kGoto: {
      const int32_t rel = Sgn8(u0 >> 8);
      const uint32_t target = static_cast<uint32_t>(static_cast<int32_t>(pc) + rel);
      if (target < pc) {
        EmitSetPc(target);
        asm_.MovX(0, 19);
        asm_.MovX(1, 20);
        asm_.CallHelper(reinterpret_cast<const void*>(&JavaJitBackedgeCheck));
        asm_.CbzWLocal(0, asm_.AbortLabel());
      }
      asm_.EmitB_Pc(target);
      break;
    }
    case kGoto16: {
      const int32_t rel = Sgn16(ins[1]);
      const uint32_t target = static_cast<uint32_t>(static_cast<int32_t>(pc) + rel);
      if (target < pc) {
        EmitSetPc(target);
        asm_.MovX(0, 19);
        asm_.MovX(1, 20);
        asm_.CallHelper(reinterpret_cast<const void*>(&JavaJitBackedgeCheck));
        asm_.CbzWLocal(0, asm_.AbortLabel());
      }
      asm_.EmitB_Pc(target);
      break;
    }
    case kGoto32: {
      const int32_t rel = Sgn32(PackS32(ins[1], ins[2]));
      const uint32_t target = static_cast<uint32_t>(static_cast<int32_t>(pc) + rel);
      if (target < pc) {
        EmitSetPc(target);
        asm_.MovX(0, 19);
        asm_.MovX(1, 20);
        asm_.CallHelper(reinterpret_cast<const void*>(&JavaJitBackedgeCheck));
        asm_.CbzWLocal(0, asm_.AbortLabel());
      }
      asm_.EmitB_Pc(target);
      break;
    }
    case kPackedSwitch:
      EmitSwitch(ins, pc, true);
      break;
    case kSparseSwitch:
      EmitSwitch(ins, pc, false);
      break;
    case kIfEq: case kIfNe: case kIfLt: case kIfGe: case kIfGt: case kIfLe: {
      const int32_t rel = Sgn16(ins[1]);
      const uint32_t target = static_cast<uint32_t>(static_cast<int32_t>(pc) + rel);
      Arm64Jit::Cond cond = Arm64Jit::EQ;
      switch (op) {
        case kIfEq: cond = Arm64Jit::EQ; break;
        case kIfNe: cond = Arm64Jit::NE; break;
        case kIfLt: cond = Arm64Jit::LT; break;
        case kIfGe: cond = Arm64Jit::GE; break;
        case kIfGt: cond = Arm64Jit::GT; break;
        default: cond = Arm64Jit::LE; break;
      }
      asm_.LdrVregW(9, a4);
      asm_.LdrVregW(10, b4);
      asm_.CmpW(9, 10);
      if (target < pc) {
        const int skip = asm_.NewLocal();
        asm_.BCondLocal(static_cast<Arm64Jit::Cond>(cond ^ 1), skip);
        EmitSetPc(target);
        asm_.MovX(0, 19);
        asm_.MovX(1, 20);
        asm_.CallHelper(reinterpret_cast<const void*>(&JavaJitBackedgeCheck));
        asm_.CbzWLocal(0, asm_.AbortLabel());
        asm_.EmitB_Pc(target);
        asm_.BindLocal(skip);
      } else {
        asm_.EmitBCond_Pc(cond, target);
      }
      break;
    }
    case kIfEqz: case kIfNez: case kIfLtz: case kIfGez: case kIfGtz: case kIfLez: {
      const int32_t rel = Sgn16(ins[1]);
      const uint32_t target = static_cast<uint32_t>(static_cast<int32_t>(pc) + rel);
      Arm64Jit::Cond cond = Arm64Jit::EQ;
      switch (op) {
        case kIfEqz: cond = Arm64Jit::EQ; break;
        case kIfNez: cond = Arm64Jit::NE; break;
        case kIfLtz: cond = Arm64Jit::LT; break;
        case kIfGez: cond = Arm64Jit::GE; break;
        case kIfGtz: cond = Arm64Jit::GT; break;
        default: cond = Arm64Jit::LE; break;
      }
      asm_.LdrVregW(9, aa);
      asm_.CmpWImm(9, 0);
      if (target < pc) {
        const int skip = asm_.NewLocal();
        asm_.BCondLocal(static_cast<Arm64Jit::Cond>(cond ^ 1), skip);
        EmitSetPc(target);
        asm_.MovX(0, 19);
        asm_.MovX(1, 20);
        asm_.CallHelper(reinterpret_cast<const void*>(&JavaJitBackedgeCheck));
        asm_.CbzWLocal(0, asm_.AbortLabel());
        asm_.EmitB_Pc(target);
        asm_.BindLocal(skip);
      } else {
        asm_.EmitBCond_Pc(cond, target);
      }
      break;
    }
    case kCmpLong: {
      const uint32_t vb = ins[1] & 0xffu;
      const uint32_t vc = (ins[1] >> 8) & 0xffu;
      asm_.LdrVregX(9, vb);
      asm_.LdrVregX(10, vc);
      asm_.CmpX(9, 10);
      // cmp-long 语义：a>b -> 1，a==b -> 0，a<b -> -1。
      // 先前 EQ + LT 的组合把 a>b 也算成 0，BitSet.checkInvariants 等
      // “cmp-long 与 0 判非零”会误判为相等并抛错。
      asm_.CsetW(9, Arm64Jit::GT);
      asm_.CsetmW(10, Arm64Jit::LT);
      asm_.AddW(9, 9, 10);
      asm_.StrVregX(9, aa);
      break;
    }

    case kCmplFloat:
      EmitFpCompare(false, false, aa, ins[1] & 0xffu, (ins[1] >> 8) & 0xffu, pc);
      break;
    case kCmpgFloat:
      EmitFpCompare(false, true, aa, ins[1] & 0xffu, (ins[1] >> 8) & 0xffu, pc);
      break;
    case kCmplDouble:
      EmitFpCompare(true, false, aa, ins[1] & 0xffu, (ins[1] >> 8) & 0xffu, pc);
      break;
    case kCmpgDouble:
      EmitFpCompare(true, true, aa, ins[1] & 0xffu, (ins[1] >> 8) & 0xffu, pc);
      break;

    // ---- array ----
    case kAget: EmitArrayGet(ins, u0, pc, ElemKind::kWord); break;
    case kAgetWide: EmitArrayGet(ins, u0, pc, ElemKind::kWide); break;
    case kAgetObject: EmitArrayGet(ins, u0, pc, ElemKind::kRef); break;
    case kAgetBoolean: EmitArrayGet(ins, u0, pc, ElemKind::kBool); break;
    case kAgetByte: EmitArrayGet(ins, u0, pc, ElemKind::kByte); break;
    case kAgetChar: EmitArrayGet(ins, u0, pc, ElemKind::kChar); break;
    case kAgetShort: EmitArrayGet(ins, u0, pc, ElemKind::kShort); break;
    case kAput: EmitArrayPut(ins, u0, pc, ElemKind::kWord); break;
    case kAputWide: EmitArrayPut(ins, u0, pc, ElemKind::kWide); break;
    case kAputBoolean: EmitArrayPut(ins, u0, pc, ElemKind::kBool); break;
    case kAputByte: EmitArrayPut(ins, u0, pc, ElemKind::kByte); break;
    case kAputChar: EmitArrayPut(ins, u0, pc, ElemKind::kChar); break;
    case kAputShort: EmitArrayPut(ins, u0, pc, ElemKind::kShort); break;
    case kAputObject:
      EmitCallBoolHelper2(reinterpret_cast<const void*>(&JavaJitAputObjectOpcode), pc);
      break;
    case kArrayLength: {
      EmitSetPc(pc);
      asm_.LdrVregX(10, b4);
      EmitNullCheck(10, 0, pc);
      asm_.LdrW(9, 10, 8);
      asm_.StrVregX(9, a4);
      break;
    }

    // ---- instance fields ----
    case kIget: EmitInstanceField(true, ins, u0, pc, ElemKind::kWord); break;
    case kIgetWide: EmitInstanceField(true, ins, u0, pc, ElemKind::kWide); break;
    case kIgetObject: EmitInstanceField(true, ins, u0, pc, ElemKind::kRef); break;
    case kIgetBoolean: EmitInstanceField(true, ins, u0, pc, ElemKind::kBool); break;
    case kIgetByte: EmitInstanceField(true, ins, u0, pc, ElemKind::kByte); break;
    case kIgetChar: EmitInstanceField(true, ins, u0, pc, ElemKind::kChar); break;
    case kIgetShort: EmitInstanceField(true, ins, u0, pc, ElemKind::kShort); break;
    case kIput: EmitInstanceField(false, ins, u0, pc, ElemKind::kWord); break;
    case kIputWide: EmitInstanceField(false, ins, u0, pc, ElemKind::kWide); break;
    case kIputObject: EmitInstanceField(false, ins, u0, pc, ElemKind::kRef); break;
    case kIputBoolean: EmitInstanceField(false, ins, u0, pc, ElemKind::kBool); break;
    case kIputByte: EmitInstanceField(false, ins, u0, pc, ElemKind::kByte); break;
    case kIputChar: EmitInstanceField(false, ins, u0, pc, ElemKind::kChar); break;
    case kIputShort: EmitInstanceField(false, ins, u0, pc, ElemKind::kShort); break;

    // ---- static fields ----
    case kSget: case kSgetWide: case kSgetObject: case kSgetBoolean:
    case kSgetByte: case kSgetChar: case kSgetShort:
    case kSput: case kSputWide: case kSputObject: case kSputBoolean:
    case kSputByte: case kSputChar: case kSputShort:
      EmitCallBoolHelper3(reinterpret_cast<const void*>(&JavaJitStaticFieldOpcode), pc);
      break;

    // ---- invoke ----
    case kInvokeVirtual: case kInvokeSuper: case kInvokeDirect:
    case kInvokeStatic: case kInvokeInterface:
    case kInvokeVirtualRange: case kInvokeSuperRange: case kInvokeDirectRange:
    case kInvokeStaticRange: case kInvokeInterfaceRange:
      EmitCallBoolHelper3(reinterpret_cast<const void*>(&JavaJitInvokeOpcode), pc);
      break;
    case kInvokePolymorphic: case kInvokePolymorphicRange:
      EmitCallBoolHelper3(reinterpret_cast<const void*>(&JavaJitInvokePolymorphicOpcode), pc);
      break;

    // ---- unary / convert ----
    case kNegInt:
      asm_.LdrVregW(9, b4);
      asm_.NegW(9, 9);
      asm_.StrVregX(9, a4);
      break;
    case kNotInt:
      asm_.LdrVregW(9, b4);
      asm_.MvnW(9, 9);
      asm_.StrVregX(9, a4);
      break;
    case kNegLong:
      asm_.LdrVregX(9, b4);
      asm_.NegX(9, 9);
      asm_.StrVregXMirror(9, a4);
      break;
    case kNotLong:
      asm_.LdrVregX(9, b4);
      asm_.MvnX(9, 9);
      asm_.StrVregXMirror(9, a4);
      break;
    case kNegFloat:
      asm_.LdrVregW(9, b4);
      asm_.FmovSFromW(0, 9);
      asm_.FnegS(0, 0);
      asm_.FmovWFromS(9, 0);
      asm_.StrVregX(9, a4);
      break;
    case kNegDouble:
      asm_.LdrVregX(9, b4);
      asm_.FmovDFromX(0, 9);
      asm_.FnegD(0, 0);
      asm_.FmovXFromD(9, 0);
      asm_.StrVregXMirror(9, a4);
      break;
    case kIntToFloat:
      asm_.LdrVregW(9, b4);
      asm_.ScvtfSFromW(0, 9);
      asm_.FmovWFromS(9, 0);
      asm_.StrVregX(9, a4);
      break;
    case kIntToDouble:
      asm_.LdrVregW(9, b4);
      asm_.ScvtfDFromW(0, 9);
      asm_.FmovXFromD(9, 0);
      asm_.StrVregXMirror(9, a4);
      break;
    case kLongToFloat:
      asm_.LdrVregX(9, b4);
      asm_.ScvtfSFromX(0, 9);
      asm_.FmovWFromS(9, 0);
      asm_.StrVregX(9, a4);
      break;
    case kLongToDouble:
      asm_.LdrVregX(9, b4);
      asm_.ScvtfDFromX(0, 9);
      asm_.FmovXFromD(9, 0);
      asm_.StrVregXMirror(9, a4);
      break;
    case kFloatToInt:
      asm_.LdrVregW(9, b4);
      asm_.FmovSFromW(0, 9);
      asm_.FcvtzsWFromS(9, 0);
      asm_.StrVregX(9, a4);
      break;
    case kFloatToLong:
      asm_.LdrVregW(9, b4);
      asm_.FmovSFromW(0, 9);
      asm_.FcvtzsXFromS(9, 0);
      asm_.StrVregXMirror(9, a4);
      break;
    case kDoubleToInt:
      asm_.LdrVregX(9, b4);
      asm_.FmovDFromX(0, 9);
      asm_.FcvtzsWFromD(9, 0);
      asm_.StrVregX(9, a4);
      break;
    case kDoubleToLong:
      asm_.LdrVregX(9, b4);
      asm_.FmovDFromX(0, 9);
      asm_.FcvtzsXFromD(9, 0);
      asm_.StrVregXMirror(9, a4);
      break;
    case kFloatToDouble:
      asm_.LdrVregW(9, b4);
      asm_.FmovSFromW(0, 9);
      asm_.FcvtDFromS(0, 0);
      asm_.FmovXFromD(9, 0);
      asm_.StrVregXMirror(9, a4);
      break;
    case kDoubleToFloat:
      asm_.LdrVregX(9, b4);
      asm_.FmovDFromX(0, 9);
      asm_.FcvtSFromD(0, 0);
      asm_.FmovWFromS(9, 0);
      asm_.StrVregX(9, a4);
      break;
    case kIntToLong:
      asm_.LdrVregW(9, b4);
      asm_.SxtwX(9, 9);
      asm_.StrVregXMirror(9, a4);
      break;
    case kLongToInt:
      asm_.LdrVregW(9, b4);
      asm_.StrVregX(9, a4);
      break;
    case kIntToByte:
      asm_.LdrVregW(9, b4);
      asm_.SxtbW(9, 9);
      asm_.StrVregX(9, a4);
      break;
    case kIntToChar:
      asm_.LdrVregW(9, b4);
      asm_.UxthW(9, 9);
      asm_.StrVregX(9, a4);
      break;
    case kIntToShort:
      asm_.LdrVregW(9, b4);
      asm_.SxthW(9, 9);
      asm_.StrVregX(9, a4);
      break;

    // ---- int binop 23x ----
    case kAddInt: case kSubInt: case kMulInt: case kAndInt: case kOrInt:
    case kXorInt: case kShlInt: case kShrInt: case kUshrInt: {
      const uint32_t vb = ins[1] & 0xffu;
      const uint32_t vc = (ins[1] >> 8) & 0xffu;
      asm_.LdrVregW(9, vb);
      asm_.LdrVregW(10, vc);
      EmitIntBinOp(op, aa, 9, 10, pc);
      break;
    }
    // ---- long binop 23x ----
    case kAddLong: case kSubLong: case kMulLong: case kAndLong: case kOrLong:
    case kXorLong: case kShlLong: case kShrLong: case kUshrLong: {
      const uint32_t vb = ins[1] & 0xffu;
      const uint32_t vc = (ins[1] >> 8) & 0xffu;
      asm_.LdrVregX(9, vb);
      asm_.LdrVregX(10, vc);
      EmitLongBinOp(op, aa, 9, 10, pc);
      break;
    }
    // ---- float/double binop 23x ----
    case kAddFloat: case kSubFloat: case kMulFloat: case kDivFloat:
    case kRemFloat: {
      const uint32_t vb = ins[1] & 0xffu;
      const uint32_t vc = (ins[1] >> 8) & 0xffu;
      EmitFloatBinOp(op, aa, vb, vc, pc);
      break;
    }
    case kAddDouble: case kSubDouble: case kMulDouble: case kDivDouble:
    case kRemDouble: {
      const uint32_t vb = ins[1] & 0xffu;
      const uint32_t vc = (ins[1] >> 8) & 0xffu;
      EmitDoubleBinOp(op, aa, vb, vc, pc);
      break;
    }
    // ---- float/double binop 2addr ----
    case kAddFloat2addr: case kSubFloat2addr: case kMulFloat2addr:
    case kDivFloat2addr: case kRemFloat2addr:
      EmitFloatBinOp(op, a4, a4, b4, pc);
      break;
    case kAddDouble2addr: case kSubDouble2addr: case kMulDouble2addr:
    case kDivDouble2addr: case kRemDouble2addr:
      EmitDoubleBinOp(op, a4, a4, b4, pc);
      break;

    // ---- int binop 2addr ----
    case kAddInt2addr: case kSubInt2addr: case kMulInt2addr: case kAndInt2addr:
    case kOrInt2addr: case kXorInt2addr: case kShlInt2addr: case kShrInt2addr:
    case kUshrInt2addr: {
      const uint32_t base = op - kAddInt2addr + kAddInt;
      asm_.LdrVregW(9, a4);
      asm_.LdrVregW(10, b4);
      EmitIntBinOp(base, a4, 9, 10, pc);
      break;
    }
    // ---- int div/rem ----
    case kDivInt: case kRemInt: {
      const uint32_t vb = ins[1] & 0xffu;
      const uint32_t vc = (ins[1] >> 8) & 0xffu;
      EmitSetPc(pc);
      asm_.LdrVregW(9, vb);
      asm_.LdrVregW(10, vc);
      EmitIntDivRem(op == kRemInt, aa, 9, 10);
      break;
    }
    case kDivLong: case kRemLong: {
      const uint32_t vb = ins[1] & 0xffu;
      const uint32_t vc = (ins[1] >> 8) & 0xffu;
      EmitSetPc(pc);
      asm_.LdrVregX(9, vb);
      asm_.LdrVregX(10, vc);
      EmitLongDivRem(op == kRemLong, aa, 9, 10);
      break;
    }
    // ---- long binop 2addr ----
    case kAddLong2addr: case kSubLong2addr: case kMulLong2addr: case kAndLong2addr:
    case kOrLong2addr: case kXorLong2addr: case kShlLong2addr: case kShrLong2addr:
    case kUshrLong2addr: {
      const uint32_t base = op - kAddLong2addr + kAddLong;
      asm_.LdrVregX(9, a4);
      asm_.LdrVregX(10, b4);
      EmitLongBinOp(base, a4, 9, 10, pc);
      break;
    }
    // ---- int div/rem 2addr ----
    case kDivInt2addr: case kRemInt2addr: {
      EmitSetPc(pc);
      asm_.LdrVregW(9, a4);
      asm_.LdrVregW(10, b4);
      EmitIntDivRem(op == kRemInt2addr, a4, 9, 10);
      break;
    }
    case kDivLong2addr: case kRemLong2addr: {
      EmitSetPc(pc);
      asm_.LdrVregX(9, a4);
      asm_.LdrVregX(10, b4);
      EmitLongDivRem(op == kRemLong2addr, a4, 9, 10);
      break;
    }
    // ---- int binop/lit16 ----
    case kDivIntLit16: case kRemIntLit16: {
      const int32_t y = Sgn16(ins[1]);
      EmitSetPc(pc);
      if (y == 0) {
        // 编译期整除零：交给解释器按异常路径处理（保持 frame.pc 指向本条）。
        asm_.BLocal(asm_.BailoutLabel());
        break;
      }
      asm_.LdrVregW(9, b4);
      asm_.MovImm64(10, static_cast<uint32_t>(y));
      EmitIntDivRem(op == kRemIntLit16, a4, 9, 10);
      break;
    }
    case kAddIntLit16: case kRsubInt: case kMulIntLit16: case kAndIntLit16:
    case kOrIntLit16: case kXorIntLit16: {
      const int32_t y = Sgn16(ins[1]);
      asm_.LdrVregW(9, b4);
      asm_.MovImm64(10, static_cast<uint32_t>(y));
      uint32_t base = op;
      if (op == kRsubInt) base = kSubInt;
      else if (op >= kAddIntLit16) {
        // 映射 lit16 opcode 到 23x 基准（仅数值接近的几项）
        switch (op) {
          case kAddIntLit16: base = kAddInt; break;
          case kMulIntLit16: base = kMulInt; break;
          case kAndIntLit16: base = kAndInt; break;
          case kOrIntLit16: base = kOrInt; break;
          case kXorIntLit16: base = kXorInt; break;
          default: base = op; break;
        }
      }
      if (op == kRsubInt) {
        asm_.SubW(9, 10, 9);  // y - x
        asm_.StrVregX(9, a4);
      } else {
        EmitIntBinOp(base, a4, 9, 10, pc);
      }
      break;
    }
    case kDivIntLit8: case kRemIntLit8: {
      const uint32_t src = ins[1] & 0xffu;
      const int32_t y = Sgn8(ins[1] >> 8);
      EmitSetPc(pc);
      if (y == 0) {
        asm_.BLocal(asm_.BailoutLabel());
        break;
      }
      asm_.LdrVregW(9, src);
      asm_.MovImm64(10, static_cast<uint32_t>(y));
      EmitIntDivRem(op == kRemIntLit8, aa, 9, 10);
      break;
    }
    // ---- int binop/lit8 ----
    case kAddIntLit8: case kRsubIntLit8: case kMulIntLit8: case kAndIntLit8:
    case kOrIntLit8: case kXorIntLit8: case kShlIntLit8: case kShrIntLit8:
    case kUshrIntLit8: {
      const uint32_t src = ins[1] & 0xffu;
      const int32_t y = Sgn8(ins[1] >> 8);
      asm_.LdrVregW(9, src);
      asm_.MovImm64(10, static_cast<uint32_t>(y));
      if (op == kRsubIntLit8) {
        asm_.SubW(9, 10, 9);
        asm_.StrVregX(9, aa);
        break;
      }
      uint32_t base = kAddInt;
      switch (op) {
        case kAddIntLit8: base = kAddInt; break;
        case kMulIntLit8: base = kMulInt; break;
        case kAndIntLit8: base = kAndInt; break;
        case kOrIntLit8: base = kOrInt; break;
        case kXorIntLit8: base = kXorInt; break;
        case kShlIntLit8: base = kShlInt; break;
        case kShrIntLit8: base = kShrInt; break;
        case kUshrIntLit8: base = kUshrInt; break;
        default: break;
      }
      if (base == kShlInt || base == kShrInt || base == kUshrInt) {
        const uint32_t amount = static_cast<uint32_t>(y) & 31u;
        asm_.MovImm64(10, amount);
      }
      EmitIntBinOp(base, aa, 9, 10, pc);
      break;
    }

    default:
      note_unsupported();
      break;
  }
  return asm_.ok();
}

bool JavaJitCompiler::Compile(std::vector<uint32_t>* out_code) {
  if (method_ == nullptr || method_->DexFile() == nullptr) return false;
  const dex::CodeItem* code = method_->Code();
  if (code == nullptr || code->insns == nullptr || code->insns_size == 0) return false;
  nregs_ = code->registers_size;
  if (nregs_ == 0 || nregs_ > 4000) return false;  // 偏移须落入 LDR/STR 立即数范围
  ParseDisabledOpcodeMask(disabled_mask_);
  asm_ = Arm64Jit(nregs_);
  EmitPrologue();

  pc_offsets_.assign(code->insns_size + 1, UINT32_MAX);
  uint32_t pc = 0;
  // 线性扫描所有 code unit；payload（nop 变长）按 InsnWidth 跳过/落回。
  while (pc < code->insns_size) {
    const uint16_t* ins = code->insns + pc;
    const uint32_t u0 = ins[0];
    const uint8_t op = static_cast<uint8_t>(u0 & 0xffu);
    const uint32_t width = (op == dex::kNop) ? dex::InsnWidth(ins)
                                             : dex::kInsnWidthTable[op];
    if (width == 0 || pc + width > code->insns_size) {
      return false;
    }
    pc_offsets_[pc] = asm_.code().size();
    if (!EmitInstruction(pc, ins, op, width) || !asm_.ok()) return false;
    pc += width;
  }

  // 正常返回路径在 Epilogue 前设置 w0=0，然后跳转 epilogue；这里把末尾
  // 未落的执行流也导向 bailout（防止 verifier 外非法落出）。
  asm_.SetFramePc(pc, dex_pc_off_);
  asm_.BLocal(asm_.BailoutLabel());
  asm_.FinishExitBlocks();
  if (!asm_.PatchAll(pc_offsets_)) return false;
  if (unsupported_first_) return false;  // 首条就落回解释器：编译无意义
  *out_code = asm_.code();
  return true;
}

bool JavaJitCompiler::Finalize(std::vector<uint32_t>* out_code) { return true; }

enum class CompileResult { kInstalled, kFailed, kDeferredBudget };

// 编译并安装。调用方持有 g_compile_mutex。
CompileResult CompileMethodLocked(VMState& state, VMethod* method) {
  if (method == nullptr || method->JitEntry() != nullptr) {
    return CompileResult::kInstalled;
  }
  if (method->DexFile() == nullptr || method->Code() == nullptr) {
    return CompileResult::kFailed;
  }
  JavaJitCompiler compiler(state, method);
  std::vector<uint32_t> code;
  if (!compiler.Compile(&code)) {
    g_rejected.insert(method);
    g_compile_failed.fetch_add(1, std::memory_order_relaxed);
    return CompileResult::kFailed;
  }
  const uint64_t mapped = g_code_bytes_mapped.load(std::memory_order_relaxed);
  const uint64_t need = ((code.size() * 4ull + 4095ull) & ~size_t{4095ull});
  if (mapped + need > g_code_budget.load(std::memory_order_relaxed)) {
    // 预算不足：先淘汰冷代码（清入口 + 唤醒回收线程在 STW 下 munmap），本轮
    // 推迟编译；不写 g_rejected，热度回升后可重新编译。
    RetireColdCode(need);
    g_compile_deferred.fetch_add(1, std::memory_order_relaxed);
    return CompileResult::kDeferredBudget;
  }
  size_t map_size = 0;
  void* mem = AllocateExecutable(code.size() * sizeof(uint32_t), &code, &map_size);
  if (mem == nullptr) {
    if (!g_exec_mem_failed.exchange(true)) {
      JIT_LOG(WARN, "executable mmap failed; Java JIT disabled for session");
    }
    g_rejected.insert(method);
    g_compile_failed.fetch_add(1, std::memory_order_relaxed);
    return CompileResult::kFailed;
  }
  method->SetJitEntry(mem);
  RegisterCodeRecord(method, mem, static_cast<uint32_t>(map_size));
  const uint32_t n = g_compiled.fetch_add(1, std::memory_order_relaxed);
  if (n < 24 || JitVerboseProperty()) {
    JIT_LOG(INFO, "compiled %s.%s regs=%u bytes=%zu",
            method->declaring != nullptr ? method->declaring->descriptor.c_str() : "?",
            method->name.c_str(), method->Code()->registers_size, code.size() * 4);
  }
  return CompileResult::kInstalled;
}

}  // namespace

void JavaJitOnInvoke(VMState& state, VMethod* method) {
  if (method == nullptr || method->JitEntry() != nullptr) return;
  if (!method->HasCode()) return;
  if (method->NativeFn() != nullptr || method->JniNativeFn() != nullptr ||
      method->BridgeFn() != nullptr) {
    return;
  }
  const uint32_t threshold = g_threshold.load(std::memory_order_relaxed);
  const size_t set =
      ((reinterpret_cast<uintptr_t>(method) >> 4) * 2654435761u) % kHeatSets;
  HeatSlot* slots = g_heat[set];
  const uintptr_t key = reinterpret_cast<uintptr_t>(method);
  HeatSlot* slot = nullptr;
  for (size_t w = 0; w < kHeatWays; ++w) {
    if (slots[w].method.load(std::memory_order_relaxed) == key) {
      slot = &slots[w];
      break;
    }
  }
  if (slot == nullptr) {
    // 未命中：淘汰计数较小的一路（相等时淘汰另一路，即 way 1），替换旧条目
    // 而非按阈值封锁，冷方法不会永久占死槽位。
    const uint32_t c0 = slots[0].count.load(std::memory_order_relaxed);
    const uint32_t c1 = slots[1].count.load(std::memory_order_relaxed);
    HeatSlot& victim = (c0 < c1) ? slots[0] : slots[1];
    victim.method.store(key, std::memory_order_relaxed);
    victim.count.store(1, std::memory_order_relaxed);
    return;
  }
  const uint32_t c = slot->count.fetch_add(1, std::memory_order_relaxed) + 1;
  if (c != threshold) return;
  slot->count.store(0, std::memory_order_relaxed);
  if (g_exec_mem_failed.load(std::memory_order_relaxed)) return;
  // 编译锁不可阻塞：另一线程正在编译（或编译锁意外遗留）时本轮直接按
  // 解释执行返回，后续调用到达阈值再尝试编译，绝不让调用线程卡死。
  std::unique_lock<std::timed_mutex> lock(g_compile_mutex, std::try_to_lock);
  if (!lock.owns_lock()) return;
  if (method->JitEntry() != nullptr) return;
  if (g_rejected.find(method) != g_rejected.end()) {
    // 让后续调用在无锁快路径上直接越过阈值判断，避免每次都撞到编译锁。
    slot->count.store(threshold, std::memory_order_relaxed);
    return;
  }
  const CompileResult result = CompileMethodLocked(state, method);
  if (result == CompileResult::kFailed) {
    slot->count.store(threshold, std::memory_order_relaxed);
  } else if (result == CompileResult::kDeferredBudget) {
    // 预算不足已请求回收：清零让下一个阈值周期重试（回收腾出空间后即可编译）。
    slot->count.store(0, std::memory_order_relaxed);
  }
}

namespace {
// 按方法累计 bailout；达到阈值后停用该方法的 JIT 入口，避免每次调用都先跑
// JIT 前缀再整帧落回解释器。不释放已生成代码：可能有在途调用仍持有入口指针，
// 且清空 JitEntry 已足够让后续调用直接走解释器。
void MaybeDisableMethodAfterBailout(VMethod* method) {
  if (method == nullptr) return;
  const uintptr_t key = reinterpret_cast<uintptr_t>(method);
  const size_t idx = ((key >> 4) * 2654435761u) % kBailoutSlots;
  BailoutSlot& slot = g_method_bailouts[idx];
  if (slot.method.load(std::memory_order_relaxed) != key) {
    slot.method.store(key, std::memory_order_relaxed);
    slot.count.store(1, std::memory_order_relaxed);
    return;
  }
  const uint32_t n = slot.count.fetch_add(1, std::memory_order_relaxed) + 1;
  if (n < kBailoutDisableThreshold) return;
  // 不阻塞等编译锁：锁被占用时下次 bailout 再试，避免调用线程卡死。
  std::unique_lock<std::timed_mutex> lock(g_compile_mutex, std::try_to_lock);
  if (!lock.owns_lock()) return;
  if (g_rejected.find(method) != g_rejected.end()) return;
  // 加入拒绝集合避免再次编译；与编译路径共用 g_compile_mutex 保证一致。
  if (g_rejected.insert(method).second) {
    method->SetJitEntry(nullptr);
    RetireMethodCode(method);
    g_bailout_disabled.fetch_add(1, std::memory_order_relaxed);
  }
}
}  // namespace

JitRunResult JavaJitRun(VMState& state, ExecutionContext* context, Frame& frame,
                        void* entry) {
  using JitFn = int (*)(VMState*, ExecutionContext*, Frame*, uint64_t*);
  JitFn fn = reinterpret_cast<JitFn>(entry);
  const uint32_t runs = g_jit_runs.fetch_add(1, std::memory_order_relaxed) + 1;
  // 进入 JIT 帧：置帧标志，回收屏障在 STW 下据此只保护本方法对应的代码块。
  frame.in_jit = true;
  // 无 ExecutionContext 的宿主单流线程无法逐帧保护：额外计数，回收整轮跳过。
  const bool untracked = (context == nullptr);
  if (untracked) g_untracked_jit_frames.fetch_add(1, std::memory_order_acq_rel);
  // 入口可能在被读取后被回收流程清空（甚至已 munmap）：复核一次，入口变了
  // 就从方法首条指令落回解释器，绝不执行可能已释放的代码。
  if (frame.method == nullptr || frame.method->JitEntry() != entry) {
    frame.in_jit = false;
    if (untracked) g_untracked_jit_frames.fetch_sub(1, std::memory_order_acq_rel);
    frame.dex_pc = 0;
    return JitRunResult::kBailToInterpreter;
  }
  if ((runs & ((1u << kJitTickShift) - 1u)) == 0) NoteMethodUsed(frame.method);
  const int status = fn(&state, context, &frame,
                        reinterpret_cast<uint64_t*>(frame.regs.data()));
  frame.in_jit = false;
  if (untracked) g_untracked_jit_frames.fetch_sub(1, std::memory_order_acq_rel);
  if (status == 0) {
    g_jit_returns.fetch_add(1, std::memory_order_relaxed);
    return JitRunResult::kReturned;
  }
  if (status == 2) return JitRunResult::kAborted;
  MaybeDisableMethodAfterBailout(frame.method);
  return JitRunResult::kBailToInterpreter;
}

#else  // !__aarch64__

void JavaJitOnInvoke(VMState&, VMethod*) {}
JitRunResult JavaJitRun(VMState&, ExecutionContext*, Frame&, void*) {
  return JitRunResult::kBailToInterpreter;
}

#endif  // __aarch64__

}  // namespace nestvm::runtime