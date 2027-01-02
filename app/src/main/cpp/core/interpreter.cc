// 解释器：switch 解释循环 + DoCall/StringFactory 重写 + 异常投递。
// 语义对照：
//   - interpreter_switch_impl-inl.h      主循环 / opcode 行为
//   - interpreter_common.cc:1192-1387    DoCallCommon（first_dest_reg/receiver/wide）
//   - interpreter_common.cc:283-315      SetStringInitValueToAllAliases
//   - art_method.cc:328-365              FindCatchBlock（exception.cc）
//
// Frame vreg 物理布局（重要）：
//   regs 是 uint32 槽；每个【字节码 vreg】占 2 个物理槽（64-bit payload）：
//     P(v) = regs[2v] | regs[2v+1] << 32（小端）
//   - 32 位值：写入零扩展，读取取低 32 位（有符号按需解释）
//   - wide（J/D）：完整 64 位存于 P(v)；字节码层面仍"占两 vreg 号"
//     （v+1 号被占用跳过，与 ART 指令布局一致），move-wide 同步复制 P(v+1)
//   - 引用：完整 64 位宿主指针存于 P(v)；null = 0
//   这样 32-bit vreg 槽宽下引用/wide 无损（宿主 64 位指针不可截断）。
//   regs 容量 = 2 * (registers_size + 1)；payload[registers_size] 为返回值槽。
#include "core/interpreter.h"
#include "core/java_jit.h"
#include "core/object_access.h"
#include "core/execution_context.h"
#include "core/thread_runtime.h"
#include "runtime_lib/diag_log.h"

#include <sys/syscall.h>
#include <unistd.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <unordered_map>
#include <shared_mutex>
#include <string>
#include <vector>

#if defined(__ANDROID__)
#include <android/log.h>
#include <sys/system_properties.h>
#include <unistd.h>
#endif

#include "core/builtins.h"
#include "core/builtins_api/unsafe.h"
#include "core/class_linker.h"
#include "core/exception.h"
#include "core/interpreter_diagnostics.h"
#include "core/intrinsic.h"
#include "core/view_diag.h"
#include "dex/dex_file.h"
#include "dex/opcodes.h"

namespace nestvm::runtime {
extern "C" void NestVmGuestNativeBlockBegin();
void NestVmGuestNativeBlockBeginFor(ExecutionContext* ec);
void NestVmGuestNativeBlockEndFor(ExecutionContext* ec);
extern "C" void NestVmGuestNativeBlockEnd();
extern "C" void NestVmGuestSafepointPollIfNeeded();
namespace {
// 进入宿主 intrinsic / JNI native 调用期间，本线程不执行 guest 字节码：
// 标记为 GC 安全（blocked_at_safepoint），避免长阻塞调用（SQLite 宿主桥、
// 原生库初始化等）把 STW 拖满 5s 兜底后并发 GC 踩堆。若 native 回调重入
// guest Java，ExecuteFrameWithSlots 会临时清除该标志并恢复。
struct GuestNativeBlockScope {
  ExecutionContext* ec;
  explicit GuestNativeBlockScope(ExecutionContext* context) : ec(context) {
    NestVmGuestNativeBlockBeginFor(ec);
  }
  ~GuestNativeBlockScope() { NestVmGuestNativeBlockEndFor(ec); }
};
}  // namespace


bool InvokeMethodWithContext(VMState& state, ExecutionContext* context,
                             VMethod* method, const Value* args,
                             size_t arg_count, Value* result);

namespace {

// ---- payload 访问 ----
// 解释器主循环每条指令都调用这些读写器：强制内联，使其折叠成「帧寄存
// 器基址 + 偏移」的单条访存（不再走函数调用 + payload() 二次调用）。
#define NESTVM_REG_INLINE inline __attribute__((always_inline))

NESTVM_REG_INLINE uint64_t GetP(const Frame& f, uint32_t v) {
  return f.regs.payload(v);
}

// vreg 最近写点环（CheckRef 槽来源注记；诊断升级用，语义零影响）：
// 每笔 vreg payload 写入登记 (frame, vreg, bits, dex_pc, method)；
// 脏引用上抛时按 (frame, vreg) 倒查最近写点，注记进 InternalError 消息
// ——「该 vreg 最近一次写点」。环定长（thread_local，多 GuestTask 各自独立）。
struct VregWriteRec {
  const Frame* frame = nullptr;
  const VMethod* method = nullptr;
  uint64_t bits = 0;
  uint32_t vreg = 0;
  uint32_t dex_pc = 0;
};
constexpr size_t kVregWriteRing = 64;
thread_local VregWriteRec g_vreg_writes[kVregWriteRing] = {};
thread_local uint32_t g_vreg_write_pos = 0;

// 诊断环默认关闭（DQ 性能面：ART 发布构建同样不带逐指令写点记录）。
// 归因需要时 -DNESTVM_VREG_DIAG=1 重新打开。
#ifndef NESTVM_VREG_DIAG
#define NESTVM_VREG_DIAG 0
#endif

inline void NoteVregWrite(const Frame& f, uint32_t v, uint64_t bits) {
#if NESTVM_VREG_DIAG
  VregWriteRec& rec = g_vreg_writes[g_vreg_write_pos++ & (kVregWriteRing - 1u)];
  rec.frame = &f;
  rec.method = f.method;
  rec.bits = bits;
  rec.vreg = v;
  rec.dex_pc = f.dex_pc;
#else
  (void)f;
  (void)v;
  (void)bits;
#endif
}

// 倒查 (frame, vreg) 最近写点 → 文本（无命中返回 nullptr）
const char* VregSrcNote(const Frame& frame, uint32_t vreg, char* buf, size_t buf_sz);

NESTVM_REG_INLINE void SetP(Frame& f, uint32_t v, uint64_t bits) {
  f.regs.payload(v) = bits;
  NoteVregWrite(f, v, bits);
}

// wide 值写入（头注释布局不变式：P(v+1) 与 P(v) 同步镜像）。
// v+1 越出 vreg 文件（return 槽或更后）时只写 P(v)——return 槽不是 wide 对。
NESTVM_REG_INLINE void SetWideP(Frame& f, uint32_t v, uint64_t bits) {
  SetP(f, v, bits);
  // regs 容量 = 2*(nregs+1)，vreg 文件 = 2*nregs 槽；v+1 必须仍在 vreg 文件内
  if (2 * (v + 1) + 1 < f.regs.size() - 2) {
    SetP(f, v + 1, bits);
  }
}

NESTVM_REG_INLINE int32_t GetI(const Frame& f, uint32_t v) { return static_cast<int32_t>(GetP(f, v)); }

NESTVM_REG_INLINE void SetI(Frame& f, uint32_t v, int32_t x) {
  SetP(f, v, static_cast<uint32_t>(x));  // 零扩展高位
}

NESTVM_REG_INLINE int64_t GetL(const Frame& f, uint32_t v) { return static_cast<int64_t>(GetP(f, v)); }

NESTVM_REG_INLINE void SetL(Frame& f, uint32_t v, int64_t x) { SetWideP(f, v, static_cast<uint64_t>(x)); }

NESTVM_REG_INLINE ObjHeader* GetRef(const Frame& f, uint32_t v) {
  return reinterpret_cast<ObjHeader*>(static_cast<uintptr_t>(GetP(f, v)));
}

NESTVM_REG_INLINE void SetRef(Frame& f, uint32_t v, ObjHeader* o) {
  SetP(f, v, static_cast<uint64_t>(reinterpret_cast<uintptr_t>(o)));
}

NESTVM_REG_INLINE float GetF(const Frame& f, uint32_t v) {
  uint32_t bits = static_cast<uint32_t>(GetP(f, v));
  float out;
  std::memcpy(&out, &bits, sizeof(out));
  return out;
}

NESTVM_REG_INLINE void SetF(Frame& f, uint32_t v, float x) {
  uint32_t bits;
  std::memcpy(&bits, &x, sizeof(bits));
  SetP(f, v, bits);
}

NESTVM_REG_INLINE double GetD(const Frame& f, uint32_t v) {
  uint64_t bits = GetP(f, v);
  double out;
  std::memcpy(&out, &bits, sizeof(out));
  return out;
}

NESTVM_REG_INLINE void SetD(Frame& f, uint32_t v, double x) {
  uint64_t bits;
  std::memcpy(&bits, &x, sizeof(bits));
  SetWideP(f, v, bits);
}

// ---- 脏引用防御（docs 03 章 12；对照 gc.cc IsHeapStart 判别法）----
// 非空引用必须命中堆对象起始地址（Alloc 登记表）。半槽写/悬垂/垃圾位型
// （如 0xb400007a00000000：指针高 32 位 + 低 32 位清零）按 InternalError 语义
// 带位型+来源诊断上抛，不裸解引用 SIGSEGV（ART 对野引用 abort 的可恢复投影）。
// 诊断升级（卫生墙注记；语义不变——仍只做 IsHeapStart 判真，修语义不修防御）：
//   位型   ClassifyPtr 形态（reclaimed = 清扫残骸 = 死对象槽；interior = 半写/错位）
//   来源   槽来源注记：iget/sget 给出字段槽（declaring/name/type/@offset/receiver），
//          vreg 面倒查最近写点环（该 vreg 最近一次写点 pc/method/bits）
const char* PtrShapeName(mem::Heap::PtrShape s) {
  switch (s) {
    case mem::Heap::PtrShape::kNull: return "null";
    case mem::Heap::PtrShape::kHeapStart: return "heap-start";
    case mem::Heap::PtrShape::kHeapInterior: return "heap-interior";
    case mem::Heap::PtrShape::kReclaimed: return "reclaimed-block";
    case mem::Heap::PtrShape::kOutside: return "outside-heap";
  }
  return "?";
}

const char* VregSrcNote(const Frame& frame, uint32_t vreg, char* buf, size_t buf_sz) {
  for (uint32_t i = 0; i < kVregWriteRing; i++) {
    // 倒查：最近写点优先（环位从写点-1 回溯）
    uint32_t idx = (g_vreg_write_pos - 1u - i) & (kVregWriteRing - 1u);
    const VregWriteRec& rec = g_vreg_writes[idx];
    if (rec.frame == &frame && rec.vreg == vreg) {
      std::snprintf(buf, buf_sz, "vreg-src=pc=%u in %s%s wrote 0x%016llx", rec.dex_pc,
                    rec.method != nullptr && rec.method->declaring != nullptr
                        ? rec.method->declaring->descriptor.c_str()
                        : "?",
                    rec.method != nullptr ? rec.method->name.c_str() : "?",
                    static_cast<unsigned long long>(rec.bits));
      return buf;
    }
  }
  return "vreg-src=<no write recorded>";
}

// ---- 悬挂引用反查（诊断；仅 CheckRefFailed 失败路径、限次调用）----
// 目标：dirty reference 上抛时给出「还有谁持有这个已被清扫的对象指针」的证据，
// 用来区分 GC 根集缺口的两种形态：
//   (a) 持有者是【存活 guest 对象】的字段槽 —— 传递闭包漏标（字段类型/偏移/
//       继承链口径问题），应修 gc.cc 的 Marker::Process；
//   (b) 持有者在【堆外内存】（C++ 容器 / TLS / 栈 / nestvm 静态段）—— 根枚举
//       缺面，应补根访问器或保守扫描面。
// 做法：按 /proc/self/maps 逐个可读、不可执行的 VMA 做 8 字节对齐字扫描，命中
// 原值即报告所在 VMA（区间/权限/路径）与该地址在 guest 堆内的归属（ClassifyPtr
// 给出 owner+偏移）。解释器帧 regs 是 uint32 对且向量基址未必 8 字节对齐，单独
// 按 64 位对再扫一遍并报告 method/vreg。
void LocateDanglingRef(VMState& state, const void* target) {
  if (target == nullptr) return;
  static std::atomic<int> s_locate_budget{8};  // 单进程只做前 8 次，避免失败循环拖垮现场
  if (s_locate_budget.fetch_sub(1) <= 0) return;
  const uint64_t needle = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(target));
  int frame_hits = 0;

  {
    struct FrameProbe {
      uint64_t needle;
      int hits;
      void Scan(const std::vector<Frame*>& stack) const {
        for (Frame* f : stack) {
          if (f == nullptr) continue;
          for (size_t i = 0; i + 1 < f->regs.size(); i += 2) {
            const uint64_t v = static_cast<uint64_t>(f->regs[i]) |
                               (static_cast<uint64_t>(f->regs[i + 1]) << 32);
            if (v != needle) continue;
            __android_log_print(
                ANDROID_LOG_ERROR, "NestVmRefLocate",
                "needle=0x%016llx in FRAME %s%s v%zu pc=%u",
                static_cast<unsigned long long>(needle),
                f->method != nullptr && f->method->declaring != nullptr
                    ? f->method->declaring->descriptor.c_str()
                    : "?",
                f->method != nullptr ? f->method->name.c_str() : "?", i / 2, f->dex_pc);
            ++const_cast<FrameProbe*>(this)->hits;
          }
        }
      }
    } fp{needle, 0};
    fp.Scan(state.frame_stack.get());
    ForEachExecutionContext(
        [](ExecutionContext* ctx, void* arg) {
          static_cast<FrameProbe*>(arg)->Scan(ctx->frame_stack);
        },
        &fp);
    frame_hits = fp.hits;
    __android_log_print(ANDROID_LOG_ERROR, "NestVmRefLocate",
                        "needle=0x%016llx frame_hits=%d",
                        static_cast<unsigned long long>(needle), fp.hits);
  }

#if defined(__ANDROID__)
  // 逐 VMA 原样扫描会与其他线程的 munmap/mprotect 竞争（读到已撤销映射会
  // SIGBUS 直接把宿主带走），诊断价值低于稳定性：设备端只保留 frame 反查。
  __android_log_print(ANDROID_LOG_ERROR, "NestVmRefLocate",
                      "needle=0x%016llx frame_hits=%d (vma scan skipped on device)",
                      static_cast<unsigned long long>(needle), frame_hits);
  return;
#endif
  std::FILE* maps = std::fopen("/proc/self/maps", "r");
  if (maps == nullptr) {
    __android_log_print(ANDROID_LOG_ERROR, "NestVmRefLocate",
                        "needle=0x%016llx /proc/self/maps unavailable",
                        static_cast<unsigned long long>(needle));
    return;
  }
  char line[512];
  int hits = 0;
  size_t scanned = 0;
  while (hits < 24 && std::fgets(line, sizeof(line), maps) != nullptr) {
    unsigned long long lo = 0, hi = 0;
    char perm[8] = {};
    char path[256] = {};
    const int n = std::sscanf(line, "%llx-%llx %7s %*s %*s %*s %255s", &lo, &hi, perm, path);
    if (n < 3) continue;
    if (perm[0] != 'r') continue;  // 只读可读映射
    if (perm[2] == 'x') continue;  // 可执行段不持有对象引用
    const size_t span = static_cast<size_t>(hi - lo);
    if (span > (1u << 30)) continue;  // >1GB 的单映射跳过（宿主超大保留区）
    scanned += span;
    for (uintptr_t p = (static_cast<uintptr_t>(lo) + 7u) & ~static_cast<uintptr_t>(7u);
         p + sizeof(uint64_t) <= static_cast<uintptr_t>(hi) && hits < 24; p += sizeof(uint64_t)) {
      uint64_t w = 0;
      std::memcpy(&w, reinterpret_cast<const void*>(p), sizeof(w));
      if (w != needle) continue;
      const void* owner = nullptr;
      size_t owner_off = 0;
      const mem::Heap::PtrShape shape =
          state.heap != nullptr
              ? state.heap->ClassifyPtr(reinterpret_cast<const void*>(p), &owner, &owner_off)
              : mem::Heap::PtrShape::kOutside;
      const bool in_heap = state.heap != nullptr &&
                           state.heap->IsHeapPointer(reinterpret_cast<const void*>(p));
      __android_log_print(ANDROID_LOG_ERROR, "NestVmRefLocate",
                          "needle=0x%016llx hit@0x%016llx shape=%s in_heap=%d owner=%p +%zu "
                          "vma=%llx-%llx %s %s",
                          static_cast<unsigned long long>(needle),
                          static_cast<unsigned long long>(p), PtrShapeName(shape),
                          in_heap ? 1 : 0, owner, owner_off, lo, hi, perm,
                          path[0] != '\0' ? path : "[anon]");
      ++hits;
    }
  }
  std::fclose(maps);
  __android_log_print(ANDROID_LOG_ERROR, "NestVmRefLocate",
                      "needle=0x%016llx vma_hits=%d scanned=%zuMB",
                      static_cast<unsigned long long>(needle), hits, scanned >> 20);
}

__attribute__((noinline)) bool CheckRefFailed(VMState& state, const Frame& frame,
                                             ObjHeader* obj, uint32_t vreg,
                                             const char* what,
                                             const char* slot_note) {
  const void* owner = nullptr;
  size_t owner_off = 0;
  mem::Heap::PtrShape shape = mem::Heap::PtrShape::kOutside;
  if (state.heap != nullptr) shape = state.heap->ClassifyPtr(obj, &owner, &owner_off);
  char src[192];
  if (slot_note == nullptr) slot_note = VregSrcNote(frame, vreg, src, sizeof(src));
  char extra[256];
  if (shape == mem::Heap::PtrShape::kHeapInterior) {
    std::snprintf(extra, sizeof(extra), " [shape=%s owner=0x%016llx +%zu; %s]",
                  PtrShapeName(shape), static_cast<unsigned long long>(
                                            reinterpret_cast<uintptr_t>(owner)),
                  owner_off, slot_note);
  } else {
    std::snprintf(extra, sizeof(extra), " [shape=%s; %s]", PtrShapeName(shape), slot_note);
  }
  char msg[560];
  std::snprintf(msg, sizeof(msg),
                "dirty reference 0x%016llx at v%u pc=%u in %s%s (%s)%s",
                static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(obj)), vreg,
                frame.dex_pc,
                frame.method != nullptr && frame.method->declaring != nullptr
                    ? frame.method->declaring->descriptor.c_str()
                    : "?",
                frame.method != nullptr ? frame.method->name.c_str() : "?", what, extra);
  // 反查：还有谁持有这个已被清扫的指针（区分闭包漏标 vs 根枚举缺面）。
  LocateDanglingRef(state, obj);
  state.ThrowNew("Ljava/lang/InternalError;", msg);
  return false;
}

// ART release 不在每条引用指令上做堆成员校验：引用由 verifier/GC 保证，
// JNI/宿主边界保留校验。仅在调试脏引用时打开 NESTVM_STRICT_REF_CHECK。
#ifndef NESTVM_STRICT_REF_CHECK
#define NESTVM_STRICT_REF_CHECK 0
#endif
inline __attribute__((always_inline)) bool CheckRef(VMState& state, const Frame& frame, ObjHeader* obj,
                                uint32_t vreg, const char* what,
                                const char* slot_note = nullptr) {
#if !NESTVM_STRICT_REF_CHECK
  (void)state; (void)frame; (void)obj; (void)vreg; (void)what; (void)slot_note;
  return true;
#else
  if (__builtin_expect(obj == nullptr, 0)) return true;
  if (__builtin_expect(state.heap != nullptr && state.heap->IsHeapStart(obj), 1)) return true;
  return CheckRefFailed(state, frame, obj, vreg, what, slot_note);
#endif
}

// ---- 数值语义（Java 窄化/除法）----

inline int32_t Sgn4(uint32_t x) {
  uint32_t v = x & 0xfu;
  return (v & 0x8u) != 0 ? static_cast<int32_t>(v | 0xfffffff0u) : static_cast<int32_t>(v);
}
inline int32_t Sgn8(uint32_t x) { return static_cast<int32_t>(static_cast<int8_t>(x)); }
inline int32_t Sgn16(uint32_t x) { return static_cast<int32_t>(static_cast<int16_t>(x)); }

bool IntDiv(VMState& state, int32_t a, int32_t b, int32_t* out) {
  if (b == 0) {
    ThrowArithmeticException(state, "divide by zero");
    return false;
  }
  if (a == INT32_MIN && b == -1) {
    *out = INT32_MIN;  // Java：不抛异常
    return true;
  }
  *out = a / b;
  return true;
}

bool IntRem(VMState& state, int32_t a, int32_t b, int32_t* out) {
  if (b == 0) {
    ThrowArithmeticException(state, "divide by zero");
    return false;
  }
  if (a == INT32_MIN && b == -1) {
    *out = 0;
    return true;
  }
  *out = a % b;
  return true;
}

bool LongDiv(VMState& state, int64_t a, int64_t b, int64_t* out) {
  if (b == 0) {
    ThrowArithmeticException(state, "divide by zero");
    return false;
  }
  if (a == INT64_MIN && b == -1) {
    *out = INT64_MIN;
    return true;
  }
  *out = a / b;
  return true;
}

bool LongRem(VMState& state, int64_t a, int64_t b, int64_t* out) {
  if (b == 0) {
    ThrowArithmeticException(state, "divide by zero");
    return false;
  }
  if (a == INT64_MIN && b == -1) {
    *out = 0;
    return true;
  }
  *out = a % b;
  return true;
}

int32_t NarrowFloatToInt(float x) {
  if (std::isnan(x)) return 0;
  if (x >= 2147483647.0f) return INT32_MAX;
  if (x <= -2147483648.0f) return INT32_MIN;
  return static_cast<int32_t>(x);
}

int64_t NarrowFloatToLong(float x) {
  if (std::isnan(x)) return 0;
  if (x >= 9223372036854775808.0) return INT64_MAX;
  if (x <= -9223372036854775808.0) return INT64_MIN;
  return static_cast<int64_t>(x);
}

int32_t NarrowDoubleToInt(double x) {
  if (std::isnan(x)) return 0;
  if (x >= 2147483647.0) return INT32_MAX;
  if (x <= -2147483648.0) return INT32_MIN;
  return static_cast<int32_t>(x);
}

int64_t NarrowDoubleToLong(double x) {
  if (std::isnan(x)) return 0;
  if (x >= 9223372036854775808.0) return INT64_MAX;
  if (x <= -9223372036854775808.0) return INT64_MIN;
  return static_cast<int64_t>(x);
}

// ---- 槽位窄化读写（aget/iget/sget 家族，8 字节槽）----

enum class Narrow : uint8_t { kWord, kWide, kRef, kBool, kByte, kChar, kShort };

uint64_t NarrowRead(Narrow n, uint64_t slot) {
  switch (n) {
    case Narrow::kWide:
    case Narrow::kRef:
      return slot;
    case Narrow::kBool:
      return (slot & 0xffu) != 0 ? 1u : 0u;
    case Narrow::kByte:
      return static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(slot)));
    case Narrow::kChar:
      return static_cast<uint32_t>(slot & 0xffffu);
    case Narrow::kShort:
      return static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(slot)));
    case Narrow::kWord:
    default:
      return static_cast<uint32_t>(slot);
  }
}

uint64_t NarrowWrite(Narrow n, uint64_t bits) {
  switch (n) {
    case Narrow::kWide:
    case Narrow::kRef:
      return bits;
    case Narrow::kBool:
      return bits & 0xffu;
    case Narrow::kByte:
      return static_cast<uint64_t>(static_cast<int64_t>(static_cast<int8_t>(bits)));
    case Narrow::kChar:
      return bits & 0xffffu;
    case Narrow::kShort:
      return static_cast<uint64_t>(static_cast<int64_t>(static_cast<int16_t>(bits)));
    case Narrow::kWord:
    default:
      return static_cast<uint32_t>(bits);
  }
}

uint64_t LoadSlot(const void* p) {
  uint64_t v;
  std::memcpy(&v, p, sizeof(v));
  return v;
}

void StoreSlot(void* p, uint64_t v) { std::memcpy(p, &v, sizeof(v)); }

// 字段槽恒为 8 字节对齐槽；volatile 字段必须走原子访存（ARM64 弱内存序下
// 单纯 fence + 非原子读写会被编译器重排/缓存且构成 C++ 数据竞争）。
uint64_t LoadSlotVolatile(const void* p) {
  return __atomic_load_n(reinterpret_cast<const uint64_t*>(p), __ATOMIC_ACQUIRE);
}

void StoreSlotVolatile(void* p, uint64_t v) {
  __atomic_store_n(reinterpret_cast<uint64_t*>(p), v, __ATOMIC_RELEASE);
}

// ---- 类初始化（<clinit> 失败包装 ExceptionInInitializerError）----

__attribute__((noinline)) bool EnsureClassInitialized(VMState& state, VClass* klass) {
  if (klass == nullptr) {
    ThrowUnsupportedOperationException(state, "null class");
    return false;
  }
  if (klass->status == ClassStatus::kInitialized) return true;
  // erroneous 语义（docs 03 章 12，Android 行为）：<clinit> 曾失败的类
  // active use 抛 NoClassDefFoundError，【不再重跑 <clinit>】。不收口则
  // InitializeClass 失败路径（状态退回 kResolved）会让失败 <clinit> 反复
  // 重跑——每次重跑把该类的静态字面量解密清单原地重走一遍（"循环不推进"
  // 周期打转的机制来源）。
  if (IsClinitFailed(&state, klass)) {
    state.ThrowNew("Ljava/lang/NoClassDefFoundError;",
                   klass->descriptor + " (erroneous: <clinit> previously failed)");
    return false;
  }
  if (!CheckClassDefinition(state, klass)) return false;
  if (state.linker == nullptr) return true;
  if (state.linker->InitializeClass(klass, &state)) return true;
  // 收卷取消导致的等待中断不是 <clinit> 失败：不能错误标记 erroneous，也不能
  // 把 ThreadDeath 包装成 ExceptionInInitializerError 让 guest 继续执行。
  if (GuestExecutionCancelled()) {
    if (!state.HasPendingException()) {
      state.ThrowNew("Ljava/lang/ThreadDeath;", "guest execution cancelled");
    }
    return false;
  }
  // <clinit> 异常：登记 erroneous（此后 active use 短路，不再重跑）
  if (state.HasPendingException()) NoteClinitFailure(&state, klass);
  // docs 03 章 12：<clinit> 异常包装为 ExceptionInInitializerError。
  // 诊断面：内层异常类+消息并入包装消息（ExceptionInInitializerError cause
  // 语义的可观察投影；缺口归因需要根因，不丢内层）。
  ObjHeader* cause = state.pending_exception;
  std::string cause_diag;
  if (cause != nullptr && cause->klass != nullptr) {
    cause_diag = cause->klass->descriptor;
    VObject* cobj = reinterpret_cast<VObject*>(cause);
    for (VClass* k = cobj->klass; k != nullptr; k = k->super_class) {
      bool done = false;
      for (const auto& f : k->instance_fields) {
        if (f.name == "detailMessage") {
          ObjHeader* s = nullptr;
          std::memcpy(&s, cobj->field_data() + f.offset, sizeof(s));
          if (s != nullptr) {
            cause_diag += ": ";
            cause_diag += static_cast<VString*>(s)->ToModifiedUtf8();
          }
          done = true;
          break;
        }
      }
      if (done) break;
    }
  }
#if defined(__ANDROID__)
  // <clinit> 根因诊断：内层异常 + 抛点栈（OkHttp Util/OkHttpClient 等被
  // erroneous 短路后表象为 NoClassDefFound，根因只在此可见）。
  for (size_t i = 0; i < state.last_throw_backtrace.size() && i < 16; i++) {
  }
#endif
  state.ClearException();
  state.ThrowNew("Ljava/lang/ExceptionInInitializerError;",
                 klass->descriptor + " <clinit> failed" +
                     (cause_diag.empty() ? "" : " <- " + cause_diag));
  return false;
}

// ---- 解析失败诊断（错误消息带未解析成员，对照 ART LinkError 文本语义）----

std::string TypeRefStr(const dex::DexFile* dex, uint32_t type_idx) {
  return dex != nullptr ? std::string(dex->GetTypeDescriptor(type_idx)) : "?";
}

// const-class/check-cast/instance-of/new-array 等类型解析失败统一抛点：
// 消息并入 linker.last_error()（缺具体缺失面时归因悬空——残骸类/壳 loadClass
// 失败的根因坐标）。ResolveType 传真实 state：Java loadClass 回落路径的异常
// 语义/诊断依赖它。
void ThrowTypeResolveError(VMState& state, const dex::DexFile* dex, uint32_t type_idx) {
  std::string desc = TypeRefStr(dex, type_idx);
  std::string why = state.linker != nullptr ? state.linker->last_error() : "";
  state.ThrowNew("Ljava/lang/NoClassDefFoundError;",
                 desc + (why.empty() ? "" : " (define/link failed: " + why + ")"));
}

std::string MethodRefStr(const dex::DexFile* dex, uint32_t method_idx) {
  if (dex == nullptr) return "?";
  const dex::MethodId& mid = dex->GetMethodId(method_idx);
  std::string s(dex->GetTypeDescriptor(mid.class_idx));
  s += ".";
  s += dex->GetString(mid.name_idx);
  s += "(";
  for (uint32_t i = 0; i < dex->GetProtoParamCount(mid.proto_idx); i++) {
    s += dex->GetTypeDescriptor(dex->GetProtoParamTypeIdx(mid.proto_idx, i));
  }
  s += ")";
  s += dex->GetTypeDescriptor(dex->GetProto(mid.proto_idx).return_type_idx);
  return s;
}

std::string FieldRefStr(const dex::DexFile* dex, uint32_t field_idx) {
  if (dex == nullptr) return "?";
  const dex::FieldId& fid = dex->GetFieldId(field_idx);
  std::string s(dex->GetTypeDescriptor(fid.class_idx));
  s += ".";
  s += dex->GetString(fid.name_idx);
  s += ":";
  s += dex->GetTypeDescriptor(fid.type_idx);
  return s;
}

// 方法签名文本（declaring 名 + 名称 + proto）
std::string MethodSigStr(const VMethod* m) {
  if (m == nullptr) return "?";
  std::string s;
  if (m->declaring != nullptr) {
    s += m->declaring->descriptor;
    s += ".";
  }
  s += m->name;
  s += "(";
  for (const auto& p : m->param_types) s += p;
  s += ")";
  s += m->return_type;
  return s;
}

// ---- 派发辅助 ----

bool SameSignature(const VMethod& a, const VMethod& b) {
  return a.name == b.name && a.return_type == b.return_type && a.param_types == b.param_types;
}

// invoke-super：从 caller 的父类起向上找同签名实现（对照 FindSuperMethodToCall）
// 无码抽象实现跳过（<init>/<clinit> 骨架除外：空实现可直接执行）
VMethod* FindSuperMethod(VClass* caller_class, VMethod* resolved) {
  for (VClass* k = (caller_class != nullptr) ? caller_class->super_class : nullptr; k != nullptr;
       k = k->super_class) {
    for (auto& m : k->virtual_methods) {
      bool callable = m.HasImplementation() || m.name == "<init>" || m.name == "<clinit>";
      if (callable && SameSignature(m, *resolved)) return &m;
    }
    for (auto& m : k->direct_methods) {
      bool callable = m.HasImplementation() || m.name == "<init>" || m.name == "<clinit>";
      if (!m.IsStatic() && callable && SameSignature(m, *resolved)) return &m;
    }
  }
  return resolved;
}

// 接口 default 方法深搜（Java 8 语义）：FindInterfaceImpl 只查类链 + 直接接口，
// 漏掉【超接口】携带的 default 体（如 List 接收者继承 Collection.isEmpty）。
// 命中抽象无码声明时沿接口闭包（含超接口）找带码同签名实现回落派发。
VMethod* FindImplDeep(VClass* k, const VMethod& target) {
  for (VClass* c = k; c != nullptr; c = c->super_class) {
    for (auto& m : c->virtual_methods) {
      if (m.HasImplementation() && SameSignature(m, target)) return &m;
    }
    for (auto& m : c->direct_methods) {
      if (!m.IsStatic() && m.HasImplementation() && SameSignature(m, target)) return &m;
    }
    for (VClass* iface : c->interfaces) {
      std::vector<VClass*> stack{iface};
      while (!stack.empty()) {
        VClass* cur = stack.back();
        stack.pop_back();
        if (cur == nullptr) continue;
        for (auto& m : cur->virtual_methods) {
          if (m.HasImplementation() && SameSignature(m, target)) return &m;
        }
        for (VClass* pi : cur->interfaces) stack.push_back(pi);
      }
    }
  }
  return nullptr;
}

// ---- invoke 操作数（35c 五寄存器 / 3rc 连续）----

struct CallSite {
  bool is_range = false;
  uint16_t count = 0;   // 参数 word 数（A）
  uint32_t reg[5] = {};  // 35c：按 word 索引
  uint32_t base = 0;    // 3rc：首寄存器
  uint32_t idx = 0;     // method/type idx
};

CallSite DecodeCallSite35c(const uint16_t* ins) {
  CallSite cs;
  cs.is_range = false;
  cs.count = static_cast<uint16_t>(ins[0] >> 12);
  cs.idx = ins[1];
  uint32_t reg_list = ins[2];
  cs.reg[0] = reg_list & 0xfu;
  cs.reg[1] = (reg_list >> 4) & 0xfu;
  cs.reg[2] = (reg_list >> 8) & 0xfu;
  cs.reg[3] = (reg_list >> 12) & 0xfu;
  cs.reg[4] = (ins[0] >> 8) & 0xfu;  // G
  return cs;
}

CallSite DecodeCallSite3rc(const uint16_t* ins) {
  CallSite cs;
  cs.is_range = true;
  cs.count = static_cast<uint16_t>(ins[0] >> 8);
  cs.idx = ins[1];
  cs.base = ins[2];
  return cs;
}

uint32_t WordReg(const CallSite& cs, uint32_t word) {
  return cs.is_range ? cs.base + word : cs.reg[word % 5];
}

enum class InvokeKind { kStatic, kDirect, kSuper, kVirtual, kInterface };

// ---- StringFactory 重写（docs 12 章 22.5）----

// 字节流按 UTF-8 解码（malformed -> U+FFFD，对照 newStringFromUtf8Bytes）
void Utf8ToChars(const std::vector<uint8_t>& bytes, std::u16string* out) {
  size_t i = 0;
  const size_t n = bytes.size();
  while (i < n) {
    uint8_t b = bytes[i];
    if (b < 0x80) {
      out->push_back(static_cast<char16_t>(b));
      i++;
      continue;
    }
    int extra;
    uint32_t cp;
    if ((b & 0xE0) == 0xC0) {
      extra = 1;
      cp = b & 0x1Fu;
    } else if ((b & 0xF0) == 0xE0) {
      extra = 2;
      cp = b & 0x0Fu;
    } else if ((b & 0xF8) == 0xF0) {
      extra = 3;
      cp = b & 0x07u;
    } else {
      out->push_back(0xFFFD);
      i++;
      continue;
    }
    if (i + extra >= n) {  // 截断
      out->push_back(0xFFFD);
      i++;
      continue;
    }
    bool ok = true;
    for (int k = 1; k <= extra; k++) {
      uint8_t c = bytes[i + k];
      if ((c & 0xC0) != 0x80) {
        ok = false;
        break;
      }
      cp = (cp << 6) | (c & 0x3Fu);
    }
    if (!ok) {
      out->push_back(0xFFFD);
      i++;
      continue;
    }
    i += extra + 1;
    if (cp >= 0x10000) {
      cp -= 0x10000;
      out->push_back(static_cast<char16_t>(0xD800 + (cp >> 10)));
      out->push_back(static_cast<char16_t>(0xDC00 + (cp & 0x3FF)));
    } else {
      out->push_back(static_cast<char16_t>(cp));
    }
  }
}

// 字符集名归一（大小写折叠 + 丢弃 -_. 空格；与 builtins_string 同口径）
std::string NormalizeCharsetForName(const uint16_t* chars, int32_t len) {
  std::string out;
  for (int32_t i = 0; i < len; i++) {
    char16_t c = chars[i];
    if (c == u'-' || c == u'_' || c == u'.' || c == u' ') continue;
    if (c >= u'a' && c <= u'z') c = static_cast<char16_t>(c - u'a' + u'A');
    if (c > 0x7F) continue;  // 非 ASCII 名不进本地快路径
    out.push_back(static_cast<char>(c));
  }
  return out;
}

bool DecodeUtf16Bytes(const std::vector<uint8_t>& bytes, bool little, std::u16string* out) {
  size_t n = bytes.size();
  size_t i = 0;
  while (i + 1 < n) {
    uint16_t unit = little
                        ? static_cast<uint16_t>(bytes[i] | (bytes[i + 1] << 8))
                        : static_cast<uint16_t>((bytes[i] << 8) | bytes[i + 1]);
    out->push_back(static_cast<char16_t>(unit));
    i += 2;
  }
  if (i < n) out->push_back(0xFFFD);
  return true;
}

// 常见字符集本地解码（UTF-8/ASCII/Latin-1/UTF-16 族）；未知返回 false。
bool DecodeByCharsetName(const std::vector<uint8_t>& bytes, const std::string& name,
                         std::u16string* out) {
  if (name == "UTF8" || name == "UNICODE11UTF8") {
    Utf8ToChars(bytes, out);
    return true;
  }
  if (name == "USASCII" || name == "ASCII" || name == "ISO646US" || name == "ANSIX341968") {
    for (uint8_t b : bytes) out->push_back(b < 0x80 ? static_cast<char16_t>(b) : 0xFFFD);
    return true;
  }
  if (name == "ISO88591" || name == "LATIN1" || name == "88591" || name == "CSISOLATIN1") {
    for (uint8_t b : bytes) out->push_back(static_cast<char16_t>(b));
    return true;
  }
  if (name == "UTF16BE" || name == "UNICODEBIGUNMARKED") {
    return DecodeUtf16Bytes(bytes, /*little=*/false, out);
  }
  if (name == "UTF16LE" || name == "UNICODELITTLEUNMARKED") {
    return DecodeUtf16Bytes(bytes, /*little=*/true, out);
  }
  if (name == "UTF16") {
    if (bytes.size() >= 2 && bytes[0] == 0xFE && bytes[1] == 0xFF) {
      std::vector<uint8_t> rest(bytes.begin() + 2, bytes.end());
      return DecodeUtf16Bytes(rest, /*little=*/false, out);
    }
    if (bytes.size() >= 2 && bytes[0] == 0xFF && bytes[1] == 0xFE) {
      std::vector<uint8_t> rest(bytes.begin() + 2, bytes.end());
      return DecodeUtf16Bytes(rest, /*little=*/true, out);
    }
    return DecodeUtf16Bytes(bytes, /*little=*/false, out);
  }
  return false;
}

// 取 byte[] 实参（可选子区间）；失败时挂 pending exception 并返回 false。
bool StringBytesArg(VMState& state, Frame& frame, uint32_t vreg, int32_t offset, int32_t count,
                    bool whole, std::vector<uint8_t>* out) {
  ObjHeader* src = GetRef(frame, vreg);
  if (src != nullptr && !CheckRef(state, frame, src, vreg, "StringFactory arg")) return false;
  if (src == nullptr) {
    ThrowNullPointerException(state, "data == null");
    return false;
  }
  VArray* arr = static_cast<VArray*>(src);
  if (whole) {
    offset = 0;
    count = arr->length;
  }
  if (offset < 0 || count < 0 || offset > arr->length || count > arr->length - offset) {
    state.ThrowNew("Ljava/lang/StringIndexOutOfBoundsException;",
                   "offset=" + std::to_string(offset) + ",count=" + std::to_string(count) +
                       ",length=" + std::to_string(arr->length));
    return false;
  }
  out->reserve(static_cast<size_t>(count));
  for (int32_t i = 0; i < count; i++) {
    out->push_back(static_cast<uint8_t>(arr->load_raw(offset + i) & 0xffu));
  }
  return true;
}

// Charset 对象 → 归一字符集名（name() 虚拟调用）；失败返回 false。
bool CharsetObjectName(VMState& state, VObject* charset, std::string* name_out) {
  if (charset == nullptr || charset->klass == nullptr) return false;
  VMethod probe;
  probe.name = "name";
  probe.param_types = {};
  probe.return_type = "Ljava/lang/String;";
  VMethod* m = charset->klass->FindInterfaceImpl(&probe);
  if (m == nullptr) return false;
  Value args[1] = {};
  args[0].ref = charset;
  Value r{};
  if (!InvokeMethod(state, m, args, 1, &r) || r.ref == nullptr) return false;
  VString* s = static_cast<VString*>(r.ref);
  *name_out = NormalizeCharsetForName(s->chars(), s->length);
  return true;
}

bool DoStringFactory(VMState& state, Frame& frame, VMethod* resolved, const CallSite& cs,
                     ObjHeader*& pending_exception) {
  // 丢 this：参数自 word 1 起（对照 DoCallCommon string_init 重写 + vregC 修正）
  std::u16string chars;
  const ParamTypes& pt = resolved->param_types;
  if (pt.empty()) {
    // <init>() -> 空串
  } else if (pt.size() == 1 && pt[0] == "Ljava/lang/String;") {
    ObjHeader* src = GetRef(frame, WordReg(cs, 1));
    if (src != nullptr && !CheckRef(state, frame, src, WordReg(cs, 1), "StringFactory arg")) {
      return false;
    }
    if (src == nullptr) {
      ThrowNullPointerException(state, "toCopy == null");
      return false;
    }
    VString* s = static_cast<VString*>(src);
    chars.assign(s->chars(), s->chars() + s->length);
  } else if (pt.size() == 1 && pt[0] == "[C") {
    ObjHeader* src = GetRef(frame, WordReg(cs, 1));
    if (src != nullptr && !CheckRef(state, frame, src, WordReg(cs, 1), "StringFactory arg")) {
      return false;
    }
    if (src == nullptr) {
      ThrowNullPointerException(state, "data == null");
      return false;
    }
    VArray* arr = static_cast<VArray*>(src);
    chars.reserve(static_cast<size_t>(arr->length));
    for (int32_t i = 0; i < arr->length; i++) {
      chars.push_back(static_cast<char16_t>(arr->load_raw(i) & 0xffffu));
    }
  } else if (pt.size() == 3 && pt[0] == "[C" && pt[1] == "I" && pt[2] == "I") {
    ObjHeader* src = GetRef(frame, WordReg(cs, 1));
    if (src != nullptr && !CheckRef(state, frame, src, WordReg(cs, 1), "StringFactory arg")) {
      return false;
    }
    if (src == nullptr) {
      ThrowNullPointerException(state, "data == null");
      return false;
    }
    VArray* arr = static_cast<VArray*>(src);
    int32_t offset = GetI(frame, WordReg(cs, 2));
    int32_t count = GetI(frame, WordReg(cs, 3));  // word0=this, 1=char[], 2=offset, 3=count
    if (offset < 0 || count < 0 || offset > arr->length || count > arr->length - offset) {
      state.ThrowNew("Ljava/lang/StringIndexOutOfBoundsException;",
                     "length=" + std::to_string(arr->length) +
                         "; regionStart=" + std::to_string(offset) +
                         "; regionLength=" + std::to_string(count));
      return false;
    }
    for (int32_t i = 0; i < count; i++) {
      chars.push_back(static_cast<char16_t>(arr->load_raw(offset + i) & 0xffffu));
    }
  } else if (pt.size() == 1 && pt[0] == "[B") {
    ObjHeader* src = GetRef(frame, WordReg(cs, 1));
    if (src != nullptr && !CheckRef(state, frame, src, WordReg(cs, 1), "StringFactory arg")) {
      return false;
    }
    if (src == nullptr) {
      ThrowNullPointerException(state, "data == null");
      return false;
    }
    VArray* arr = static_cast<VArray*>(src);
    std::vector<uint8_t> bytes;
    bytes.reserve(static_cast<size_t>(arr->length));
    for (int32_t i = 0; i < arr->length; i++) {
      bytes.push_back(static_cast<uint8_t>(arr->load_raw(i) & 0xffu));
    }
    Utf8ToChars(bytes, &chars);
  } else if (pt.size() == 3 && pt[0] == "[B" && pt[1] == "I" && pt[2] == "I") {
    // String(byte[], offset, count)：默认 UTF-8 解码（libcore newStringFromUtf8Bytes）
    ObjHeader* src = GetRef(frame, WordReg(cs, 1));
    if (src != nullptr && !CheckRef(state, frame, src, WordReg(cs, 1), "StringFactory arg")) {
      return false;
    }
    if (src == nullptr) {
      ThrowNullPointerException(state, "data == null");
      return false;
    }
    VArray* arr = static_cast<VArray*>(src);
    int32_t offset = GetI(frame, WordReg(cs, 2));
    int32_t count = GetI(frame, WordReg(cs, 3));
    if (offset < 0 || count < 0 || offset > arr->length || count > arr->length - offset) {
      state.ThrowNew("Ljava/lang/StringIndexOutOfBoundsException;",
                     "offset=" + std::to_string(offset) + ",count=" + std::to_string(count) +
                         ",length=" + std::to_string(arr->length));
      return false;
    }
    std::vector<uint8_t> bytes;
    bytes.reserve(static_cast<size_t>(count));
    for (int32_t i = 0; i < count; i++) {
      bytes.push_back(static_cast<uint8_t>(arr->load_raw(offset + i) & 0xffu));
    }
    Utf8ToChars(bytes, &chars);
  } else if (pt.size() == 4 && pt[0] == "[B" && pt[1] == "I" && pt[2] == "I" &&
             pt[3] == "I") {
    // String(byte[] ascii, int hibyte, int offset, int count)：Java/Android 历史 API
    ObjHeader* src = GetRef(frame, WordReg(cs, 1));
    if (src != nullptr && !CheckRef(state, frame, src, WordReg(cs, 1), "StringFactory arg")) {
      return false;
    }
    if (src == nullptr) {
      ThrowNullPointerException(state, "data == null");
      return false;
    }
    VArray* arr = static_cast<VArray*>(src);
    int32_t hibyte = GetI(frame, WordReg(cs, 2)) & 0xff;
    int32_t offset = GetI(frame, WordReg(cs, 3));
    int32_t count = GetI(frame, WordReg(cs, 4));
    if (offset < 0 || count < 0 || offset > arr->length || count > arr->length - offset) {
      state.ThrowNew("Ljava/lang/StringIndexOutOfBoundsException;",
                     "offset=" + std::to_string(offset) + ",count=" + std::to_string(count) +
                         ",length=" + std::to_string(arr->length));
      return false;
    }
    chars.reserve(static_cast<size_t>(count));
    for (int32_t i = 0; i < count; i++) {
      uint32_t b = static_cast<uint32_t>(arr->load_raw(offset + i) & 0xffu);
      chars.push_back(static_cast<char16_t>((static_cast<uint32_t>(hibyte) << 8) | b));
    }
  } else if ((pt.size() == 2 || pt.size() == 4) && pt[0] == "[B" &&
             pt[pt.size() - 1] == "Ljava/nio/charset/Charset;") {
    // String(byte[] / byte[],off,len, Charset)：Okio readString / JSON 解码
    std::vector<uint8_t> bytes;
    const bool whole = pt.size() == 2;
    int32_t offset = whole ? 0 : GetI(frame, WordReg(cs, 2));
    int32_t count = whole ? 0 : GetI(frame, WordReg(cs, 3));
    if (!StringBytesArg(state, frame, WordReg(cs, 1), offset, count, whole, &bytes)) return false;
    VObject* charset = reinterpret_cast<VObject*>(GetRef(frame, WordReg(cs, pt.size())));
    if (charset == nullptr) {
      ThrowNullPointerException(state, "charset == null");
      return false;
    }
    std::string name;
    if (!CharsetObjectName(state, charset, &name) || !DecodeByCharsetName(bytes, name, &chars)) {
      // 未知字符集：保守回落 UTF-8（JSON 响应实际字符集恒 UTF-8）
      if (pending_exception != nullptr) pending_exception = nullptr;
      chars.clear();
      Utf8ToChars(bytes, &chars);
    }
  } else if ((pt.size() == 2 || pt.size() == 4) && pt[0] == "[B" &&
             pt[pt.size() - 1] == "Ljava/lang/String;") {
    // String(byte[] / byte[],off,len, String charsetName)（受检异常语义）
    std::vector<uint8_t> bytes;
    const bool whole = pt.size() == 2;
    int32_t offset = whole ? 0 : GetI(frame, WordReg(cs, 2));
    int32_t count = whole ? 0 : GetI(frame, WordReg(cs, 3));
    if (!StringBytesArg(state, frame, WordReg(cs, 1), offset, count, whole, &bytes)) return false;
    ObjHeader* name_obj = GetRef(frame, WordReg(cs, pt.size()));
    if (name_obj == nullptr) {
      ThrowNullPointerException(state, "charsetName == null");
      return false;
    }
    VString* name_str = static_cast<VString*>(name_obj);
    std::string name = NormalizeCharsetForName(name_str->chars(), name_str->length);
    if (!DecodeByCharsetName(bytes, name, &chars)) {
      std::string raw;
      for (int32_t i = 0; i < name_str->length; i++) {
        char16_t c = name_str->chars()[i];
        raw.push_back(c <= 0x7F ? static_cast<char>(c) : '?');
      }
      state.ThrowNew("Ljava/io/UnsupportedEncodingException;", raw);
      return false;
    }
  } else if (pt.size() == 1 && (pt[0] == "Ljava/lang/StringBuilder;" ||
                                pt[0] == "Ljava/lang/StringBuffer;" ||
                                pt[0] == "Ljava/lang/CharSequence;")) {
    // String(StringBuilder/StringBuffer/CharSequence)：取 toString 内容拷贝
    ObjHeader* src = GetRef(frame, WordReg(cs, 1));
    if (src != nullptr && !CheckRef(state, frame, src, WordReg(cs, 1), "StringFactory arg")) {
      return false;
    }
    if (src == nullptr) {
      ThrowNullPointerException(state, "toCopy == null");
      return false;
    }
    if (src->klass != nullptr && src->klass->descriptor == "Ljava/lang/StringBuilder;") {
      // StringBuilder 内部 char[] value + int count（builtins.cc 布局）
      const uint8_t* base = static_cast<VObject*>(src)->field_data();
      uint64_t slot;
      std::memcpy(&slot, base + 0, sizeof(slot));
      VArray* buf = reinterpret_cast<VArray*>(static_cast<uintptr_t>(slot));
      std::memcpy(&slot, base + 8, sizeof(slot));
      int32_t count = static_cast<int32_t>(slot);
      if (buf != nullptr) {
        for (int32_t i = 0; i < count && i < buf->length; i++) {
          chars.push_back(static_cast<char16_t>(buf->load_raw(i) & 0xffffu));
        }
      }
    } else {
      // CharSequence/其他：toString 虚拟调用
      VMethod probe;
      probe.name = "toString";
      probe.param_types = {};
      probe.return_type = "Ljava/lang/String;";
      VMethod* m = src->klass != nullptr ? src->klass->FindInterfaceImpl(&probe) : nullptr;
      if (m == nullptr) {
        ThrowUnsupportedOperationException(state, "String.<init>(CharSequence): no toString");
        return false;
      }
      Value call_args[1] = {};
      call_args[0].ref = src;
      Value r{};
      if (!InvokeMethod(state, m, call_args, 1, &r)) return false;
      VString* s = r.ref != nullptr ? static_cast<VString*>(r.ref) : nullptr;
      if (s != nullptr) chars.assign(s->chars(), s->chars() + s->length);
    }
  } else {
    ThrowUnsupportedOperationException(state, "String.<init> signature not supported");
    return false;
  }

  VString* created = nullptr;
  if (state.linker != nullptr) created = state.linker->AllocString(chars);
  if (created == nullptr) {
    ThrowOOM(state, "StringFactory allocation failed");
    return false;
  }

  // 结果写回 this vreg 及持有同一旧引用的所有 alias vreg
  // （对照 interpreter_common.cc:283-315 SetStringInitValueToAllAliases）
  uint32_t this_vreg = WordReg(cs, 0);
  uint64_t old_bits = GetP(frame, this_vreg);
  uint64_t new_bits = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(created));
  if (old_bits == 0) {
    SetP(frame, this_vreg, new_bits);
  } else {
    for (uint32_t i = 0; i < frame.method->Code()->registers_size; i++) {
      if (GetP(frame, i) == old_bits) SetP(frame, i, new_bits);
    }
  }
  return true;
}

namespace {
// 启动期慢方法采样：DoCall 入口记录当前 guest 方法（仅 profile 开启时做
// 原子交换）；宿主侧采样线程周期性读取，定位 MainActivity.onCreate 内的热点。
// 采样开关进程级（多 Carrier 下宿主开启后各 Carrier 线程都要看到）。
std::atomic<bool> g_method_profile_on{false};
std::atomic<VMethod*> g_current_method{nullptr};
// 采样读者闸门：采样线程在共享锁内读取 g_current_method 并拷出描述串；
// 关闭采样（随后调用方会销毁 linker）取独占锁——保证返回后不再有读者
// 解引用 VMethod*（修复会话失败拆栈时采样线程踩释放内存的 SIGSEGV）。
std::shared_mutex g_profile_gate;

// Virtual/interface dispatch cache is per receiver VClass. The original
// "single-carrier cooperative" assumption no longer holds: the GMP scheduler
// can run different guest threads on multiple Carriers concurrently. A plain
// std::vector mutated/read by several carriers is a data race that corrupts
// the native heap (Scudo chunk-header aborts during target startup). Stripe
// the lock by class address so unrelated receiver classes rarely contend.
constexpr size_t kDispatchCacheStripes = 64;
std::mutex g_dispatch_cache_locks[kDispatchCacheStripes];

std::mutex& DispatchCacheLock(const VClass* klass) {
  uintptr_t bits = reinterpret_cast<uintptr_t>(klass);
  return g_dispatch_cache_locks[(bits >> 4) % kDispatchCacheStripes];
}

struct MethodProfileGuard {
  VMethod* prev = nullptr;
  bool active = false;
  explicit MethodProfileGuard(VMethod* m) {
    if (__builtin_expect(g_method_profile_on.load(std::memory_order_relaxed), 0)) {
      active = true;
      prev = g_current_method.exchange(m, std::memory_order_relaxed);
    }
  }
  ~MethodProfileGuard() {
    if (active) g_current_method.store(prev, std::memory_order_relaxed);
  }
};
}  // namespace

// ---- DoCall（docs 03 章 11.6 / 12 章 22.5）----

bool DoCall(VMState& state, ExecutionContext* context, Frame& frame,
            VMethod* resolved, InvokeKind kind, const CallSite& cs,
            Value* result, ObjHeader*& pending_exception) {
  // String.<init> -> StringFactory 重写（跳过真实构造）
  VClass* string_class =
      state.linker != nullptr ? state.linker->StringClass() : nullptr;
  bool string_init =
      resolved->declaring != nullptr &&
      (resolved->declaring == string_class ||
       (string_class == nullptr &&
        resolved->declaring->descriptor == "Ljava/lang/String;")) &&
      resolved->name == "<init>";
  if (string_init) {
    if (!DoStringFactory(state, frame, resolved, cs, pending_exception)) return false;
    result->l = 0;
    return true;
  }

  VMethod* target = resolved;
  switch (kind) {
    case InvokeKind::kStatic:
    case InvokeKind::kDirect:
      target = resolved;
      break;
    case InvokeKind::kSuper:
      target = FindSuperMethod(frame.method->declaring, resolved);
      break;
    case InvokeKind::kVirtual:
    case InvokeKind::kInterface: {
      ObjHeader* receiver = GetRef(frame, WordReg(cs, 0));
      if (receiver == nullptr) {
        // 诊断面：带上被调方法与调用点（归因缺口必需）
        std::string msg = "receiver == null at " + MethodSigStr(resolved);
        if (frame.method != nullptr) {
          msg += " from ";
          if (frame.method->declaring != nullptr) msg += frame.method->declaring->descriptor;
          msg += "." + frame.method->name + "@" + std::to_string(frame.dex_pc);
        }
        ThrowNullPointerException(state, msg);
        return false;
      }
      if (!CheckRef(state, frame, receiver, WordReg(cs, 0), "invoke receiver")) return false;
      const uintptr_t recv_ptr_bits = reinterpret_cast<uintptr_t>(receiver);
      // VClass 类镜像对象是宿主指针（非 guest 堆起点），因此不能要求 IsHeapStart；
      // 这里只拦截明显不可能映射的低地址/未对齐接收者（如 0x8_00000000）。
      if (__builtin_expect(recv_ptr_bits < 0x1000000000ULL ||
                               (recv_ptr_bits & 7u) != 0, 0)) {
        // 宿主绘图/生命周期驱动把损坏的引用当接收者传入（例如 0x8_00000000），
        // 按 JVM 语义抛异常而不是解引用导致宿主进程 SIGSEGV。
        char buf[640];
        const std::string where = frame.method != nullptr
            ? (frame.method->declaring != nullptr ? frame.method->declaring->descriptor : "?")
                  + ("." + frame.method->name)
            : "?";
        std::snprintf(buf, sizeof(buf),
            "invalid invoke receiver 0x%llx at %s@%u callee=%s",
            static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(receiver)),
            where.c_str(), frame.dex_pc, MethodSigStr(resolved).c_str());
        __android_log_print(ANDROID_LOG_ERROR, "NestVmBadReceiver", "%s", buf);
        ThrowNullPointerException(state, buf);
        return false;
      }
      const uintptr_t recv_bits = reinterpret_cast<uintptr_t>(receiver);
      if (__builtin_expect(recv_bits != 0 && (recv_bits < 0x10000 || (recv_bits & 3) != 0), 0)) {
        // 诊断面：非法接收者引用（如整型值被当作对象）直接触发宿主 SIGSEGV。
        // 按 Android/JVM 语义此处应为 NullPointerException，同时输出调用点与
        // 当前 guest 帧栈，便于定位解释器寄存器/调用语义缺口。
        std::string where = frame.method != nullptr
            ? (frame.method->declaring != nullptr ? frame.method->declaring->descriptor : "?")
                  + ("." + frame.method->name)
            : "?";
        char buf[640];
        int off = std::snprintf(buf, sizeof(buf),
            "invalid invoke receiver 0x%llx at %s@%u callee=%s",
            static_cast<unsigned long long>(recv_bits), where.c_str(),
            frame.dex_pc, MethodSigStr(resolved).c_str());
        off = std::min(off, static_cast<int>(sizeof(buf)));
        std::vector<Frame*>& fstack = context != nullptr ? context->frame_stack
                                                         : state.frame_stack.Fallback();
        for (auto it = fstack.rbegin();
             it != fstack.rend() && off + 64 < (int)sizeof(buf); ++it) {
          Frame* f = *it;
          if (f == nullptr || f->method == nullptr) continue;
          const std::string d = f->method->declaring != nullptr
              ? std::string(f->method->declaring->descriptor) : std::string("?");
          off += std::snprintf(buf + off, sizeof(buf) - off, " <- %s.%s@%u",
                               d.c_str(), f->method->name.c_str(), f->dex_pc);
        }
#if defined(__ANDROID__)
        __android_log_print(ANDROID_LOG_ERROR, "NestVmBadReceiver", "%s", buf);
#endif
        ThrowNullPointerException(state, buf);
        return false;
      }
      if (receiver->klass == nullptr) {
        // M4.3 防御：类镜像面——primitive/array 镜像（VClass 自身即对象）的
        // klass 槽未挂 class_class 时，虚调用回落到 resolved 声明类的实现
        //（Class.* intrinsic 的 self 即镜像；不改镜像布局语义）。
        target = resolved->declaring != nullptr ? resolved->declaring->FindInterfaceImpl(resolved)
                                                : nullptr;
        if (target == nullptr) {
          state.ThrowNew("Ljava/lang/NoSuchMethodError;", MethodSigStr(resolved));
          return false;
        }
        break;
      }
      // 派发缓存（ART vtable/IMT 等价最小面）：首次线性签名查找后按
      // (接收者类, 已解析方法) 命中，避免每次虚调用重复字符串签名比较。
      // 线程局部直接映射快路径先命中：绝大多数热点调用点重复同一
      // (rk, resolved)，无需每次取全局条带锁。
      {
        VClass* rk = receiver->klass;
        if (__builtin_expect(rk == nullptr || rk->vclass_magic != VClass::kMagic, 0)) {
#if defined(__ANDROID__)
          uint64_t rw[6] = {0}, kw[4] = {0};
          std::memcpy(rw, receiver, sizeof(rw));
          if (rk != nullptr && state.heap != nullptr && state.heap->IsHeapPointer(rk)) {
            std::memcpy(kw, rk, sizeof(kw));
          }
          __android_log_print(
              ANDROID_LOG_ERROR, "NestVmBadRk",
              "receiver=%p rk=%p magic=0x%llx recv_words=%p,%p,%p,%p,%p,%p "
              "rk_words=%p,%p,%p,%p caller=%s.%s@%u callee=%s",
              receiver, rk,
              (rk != nullptr && state.heap != nullptr && state.heap->IsHeapPointer(rk))
                  ? static_cast<unsigned long long>(rk->vclass_magic) : 0ull,
              reinterpret_cast<void*>(rw[0]), reinterpret_cast<void*>(rw[1]),
              reinterpret_cast<void*>(rw[2]), reinterpret_cast<void*>(rw[3]),
              reinterpret_cast<void*>(rw[4]), reinterpret_cast<void*>(rw[5]),
              reinterpret_cast<void*>(kw[0]), reinterpret_cast<void*>(kw[1]),
              reinterpret_cast<void*>(kw[2]), reinterpret_cast<void*>(kw[3]),
              frame.method != nullptr && frame.method->declaring != nullptr
                  ? frame.method->declaring->descriptor.c_str() : "?",
              frame.method != nullptr ? frame.method->name.c_str() : "?", frame.dex_pc,
              MethodSigStr(resolved).c_str());
          if (state.linker != nullptr) {
            auto all = state.linker->AllClassesSnapshot();
            const VClass* exact = nullptr;
            const VClass* owner = nullptr;
            for (VClass* k : all) {
              if (k == rk) exact = k;
              if (k != nullptr && k->klass == rk) owner = k;
            }
            __android_log_print(ANDROID_LOG_ERROR, "NestVmBadRk",
                "rk_in_classes=%s exact_desc=%s owner_desc=%s recv_in_heap=%d nclasses=%zu",
                exact ? "yes" : "no",
                exact ? exact->descriptor.c_str() : "-",
                owner ? owner->descriptor.c_str() : "-",
                (state.heap != nullptr && state.heap->IsHeapPointer(receiver)) ? 1 : 0,
                all.size());
          }
#endif
          state.ThrowNew("Ljava/lang/InternalError;", "invalid receiver class");
          return false;
        }
        // 缓存未命中必须走 FindInterfaceImpl（不能回落 resolved 抽象声明）。
        target = nullptr;
        const uint64_t linker_id =
            state.linker != nullptr ? state.linker->InstanceId() : 0;
        const size_t set =
            ((reinterpret_cast<uintptr_t>(rk) >> 4) ^
             (reinterpret_cast<uintptr_t>(resolved) >> 4)) &
            (ExecutionContext::kDispatchCacheSets - 1);
        ExecutionContext::DispatchCacheEntry* cache_entry = nullptr;
        ExecutionContext::DispatchCacheEntry* cache_way0 = nullptr;
        ExecutionContext::DispatchCacheEntry* cache_way1 = nullptr;
        if (context != nullptr) {
          cache_way0 = &context->dispatch_cache[set * ExecutionContext::kDispatchCacheWays];
          cache_way1 = cache_way0 + 1;
          if (cache_way0->linker == linker_id &&
              cache_way0->receiver_class == rk &&
              cache_way0->resolved == resolved) {
            target = static_cast<VMethod*>(cache_way0->impl);
          } else if (cache_way1->linker == linker_id &&
                     cache_way1->receiver_class == rk &&
                     cache_way1->resolved == resolved) {
            target = static_cast<VMethod*>(cache_way1->impl);
          }
        }
        if (target == nullptr) {
          std::lock_guard<std::mutex> guard(DispatchCacheLock(rk));
          for (const auto& kv : rk->dispatch_cache) {
            if (kv.first == resolved) {
              target = kv.second;
              break;
            }
          }
        }
        if (target == nullptr) {
          target = rk->FindInterfaceImpl(resolved);
          if (target == nullptr) {
#if defined(__ANDROID__)
            __android_log_print(ANDROID_LOG_INFO, "NestVmNoSuchMethod",
                                "dispatch-miss recv=%s resolved.declaring=%s name=%s np=%zu pc=%d m=%s.%s heap_ptr=%d recv_ptr=%p rk=%p",
                                rk->descriptor.c_str(),
                                resolved->declaring != nullptr
                                    ? resolved->declaring->descriptor.c_str()
                                    : "?",
                                resolved->name.c_str(), resolved->param_types.size(),
                                frame.dex_pc,
                                frame.method != nullptr && frame.method->declaring != nullptr
                                    ? frame.method->declaring->descriptor.c_str()
                                    : "?",
                                frame.method != nullptr ? frame.method->name.c_str() : "?",
                                state.heap != nullptr &&
                                    state.heap->IsHeapPointer(reinterpret_cast<VObject*>(receiver))
                                    ? 1 : 0,
                                (void*)receiver, (void*)rk);
#endif
            state.ThrowNew("Ljava/lang/NoSuchMethodError;",
                           "No virtual method " + MethodSigStr(resolved) + " in " +
                               rk->descriptor);
            return false;
          }
          if (!target->HasImplementation()) {
            // 命中抽象无码声明：接口 default 深搜回落（Java 8 超接口 default 体，
            // 如 List <- Collection.isEmpty；见 FindImplDeep 注释）
            if (VMethod* impl = FindImplDeep(rk, *resolved)) target = impl;
          }
          {
            std::lock_guard<std::mutex> guard(DispatchCacheLock(rk));
            bool cached = false;
            for (const auto& kv : rk->dispatch_cache) {
              if (kv.first == resolved) {
                target = kv.second;
                cached = true;
                break;
              }
            }
            if (!cached) {
              // 满表后轮转覆盖最旧项：旧实现整表 clear 会让该类全部调用点
              // 重新走一遍 FindInterfaceImpl（周期性抖动），轮转只牺牲一项。
              constexpr size_t kDispatchCacheCapacity = 64;
              if (rk->dispatch_cache.size() < kDispatchCacheCapacity) {
                rk->dispatch_cache.emplace_back(resolved, target);
              } else {
                rk->dispatch_cache[rk->dispatch_cache_next] = {resolved, target};
                rk->dispatch_cache_next =
                    (rk->dispatch_cache_next + 1) %
                    static_cast<uint32_t>(kDispatchCacheCapacity);
              }
            }
          }
        }
        if (target != nullptr && cache_way0 != nullptr) {
          // 未命中时把新条目放入 way0，原 way0 降到 way1（近似 LRU）。
          bool hit_way0 = cache_way0->linker == linker_id &&
                          cache_way0->receiver_class == rk &&
                          cache_way0->resolved == resolved;
          if (!hit_way0) {
            cache_entry = cache_way0;
            ExecutionContext::DispatchCacheEntry fresh;
            fresh.receiver_class = rk;
            fresh.resolved = resolved;
            fresh.impl = target;
            fresh.linker = linker_id;
            *cache_way1 = *cache_way0;
            *cache_entry = fresh;
          }
        }
      }
      break;
    }
  }
  if (target == nullptr) {
#if defined(__ANDROID__)
    __android_log_print(ANDROID_LOG_INFO, "NestVmNoSuchMethod",
                        "target-null resolved.declaring=%s name=%s np=%zu code=%d bridge=%d",
                        resolved->declaring != nullptr
                            ? resolved->declaring->descriptor.c_str()
                            : "?",
                        resolved->name.c_str(), resolved->param_types.size(),
                        resolved->Code() != nullptr ? 1 : 0,
                        resolved->BridgeFn() != nullptr ? 1 : 0);
#endif
    state.ThrowNew("Ljava/lang/NoSuchMethodError;", MethodSigStr(resolved));
    return false;
  }
  // 参数铺陈（对照 DoCallCommon：receiver 首参槽、J/D 占两连续 vreg）。
  // 8 槽内栈缓冲（调用面绝大多数 ≤8 参）——避免每次方法调用一次 std::vector
  // 堆分配（ART 用连续托管栈，这里做最小对齐）。
  const size_t arg_capacity = 1 + resolved->param_types.size();
  Value small_args[8];
  std::vector<Value> heap_args;
  Value* args = small_args;
  if (arg_capacity > 8) {
    heap_args.resize(arg_capacity);
    args = heap_args.data();
  }
  size_t argc = 0;
  uint32_t word = 0;
  if (!resolved->IsStatic()) {
    Value v{};
    v.ref = GetRef(frame, WordReg(cs, word));
    if (v.ref != nullptr && !CheckRef(state, frame, v.ref, WordReg(cs, word), "invoke arg0")) {
      return false;
    }
    args[argc++] = v;
    word += 1;
  }
  for (const auto& p : resolved->param_types) {
    if (word >= cs.count) break;
    uint32_t src = WordReg(cs, word);
    Value v{};
    // 直接读描述符首字符与长度，避免 std::string 与字面量比较触发 strlen/
    // operator== 等库函数调用（每次 invoke 的每个参数都会走到这里）。
    const size_t plen = p.size();
    const char p0 = plen != 0 ? p.data()[0] : '\0';
    if (plen == 1 && (p0 == 'J' || p0 == 'D')) {
      v.l = GetL(frame, src);
      word += 2;
    } else if (p0 == 'L' || p0 == '[') {
      v.ref = GetRef(frame, src);
      if (v.ref != nullptr && !CheckRef(state, frame, v.ref, src, "invoke arg")) return false;
      word += 1;
    } else {
      v.i = GetI(frame, src);
      word += 1;
    }
    args[argc++] = v;
  }
  return InvokeMethodWithContext(state, context, target, args, argc, result);
}

// ---- invoke-polymorphic：java.lang.invoke marker/accessor 面（最小语义）----
// 背景：d8 min-api 26（dex 038）把 javac 的 signature-polymorphic 调用点
// （VarHandle accessor / MethodHandle.invokeBasic/linkTo*）保留为 invoke-polymorphic
// 真 opcode；min-api 24（dex 037）下 d8 整体替换为 "Instruction is unrepresentable"
// 抛出桩（juc VarHandle 面全灭）——故打包侧 min-api 已升 26。
// 语义分层（docs 14 章 §31.7：JLI 引擎是 Java，C++ 只做 opcode 面派发）：
//   1. VarHandle accessor 形 → d8 脱糖形状 VarHandleGuards.guard_*（按字段读写
//      语义转发到 VarHandle.access——语义核心全在 Java）；
//   2. MethodHandle.invoke/invokeExact/invokeBasic/linkToStatic/Virtual/Special/
//      Interface marker 形 → MemberName 目标基础派发（LambdaForm 引擎后置）。

// 客体字段按名读取（MemberName/MethodHandle 布局契约 = 字段名级；8 字节槽）
ObjHeader* GuestFieldRef(VObject* obj, const char* name) {
  if (obj == nullptr || obj->klass == nullptr) return nullptr;
  for (VClass* k = obj->klass; k != nullptr; k = k->super_class) {
    for (const auto& f : k->instance_fields) {
      if (f.name == name) {
        uint64_t slot = LoadSlot(obj->field_data() + f.offset);
        return reinterpret_cast<ObjHeader*>(static_cast<uintptr_t>(slot));
      }
    }
  }
  return nullptr;
}

int32_t GuestFieldInt(VObject* obj, const char* name) {
  if (obj == nullptr || obj->klass == nullptr) return 0;
  for (VClass* k = obj->klass; k != nullptr; k = k->super_class) {
    for (const auto& f : k->instance_fields) {
      if (f.name == name) {
        uint64_t slot = LoadSlot(obj->field_data() + f.offset);
        return static_cast<int32_t>(slot);
      }
    }
  }
  return 0;
}

std::string GuestStringUtf8(ObjHeader* o) {
  if (o == nullptr) return "";
  return static_cast<VString*>(o)->ToModifiedUtf8();
}

// 描述符 "(IJ)Ljava/lang/String;" → params + return
bool SplitMethodDescriptor(const std::string& desc, std::vector<std::string>* params,
                           std::string* ret) {
  if (desc.empty() || desc[0] != '(') return false;
  size_t i = 1;
  while (i < desc.size() && desc[i] != ')') {
    size_t start = i;
    while (i < desc.size() && desc[i] == '[') i++;
    if (i >= desc.size()) return false;
    if (desc[i] == 'L') {
      size_t semi = desc.find(';', i);
      if (semi == std::string::npos) return false;
      i = semi + 1;
    } else {
      i++;
    }
    params->push_back(desc.substr(start, i - start));
  }
  if (i >= desc.size() || desc[i] != ')') return false;
  *ret = desc.substr(i + 1);
  return true;
}

// 按 name+descriptor 找实现（类链优先，接口闭包回落——marker 目标可达 default 体）
VMethod* ResolveBySig(VClass* k, const std::string& name, const std::string& desc) {
  if (k == nullptr) return nullptr;
  std::vector<std::string> params;
  std::string ret;
  if (!SplitMethodDescriptor(desc, &params, &ret)) return nullptr;
  auto match = [&](VMethod& m) {
    return m.name == name && m.param_types == params && m.return_type == ret;
  };
  for (VClass* c = k; c != nullptr; c = c->super_class) {
    for (auto& m : c->direct_methods) if (match(m)) return &m;
    for (auto& m : c->virtual_methods) if (match(m)) return &m;
  }
  std::vector<VClass*> stack{k};
  while (!stack.empty()) {
    VClass* c = stack.back();
    stack.pop_back();
    for (VClass* iface : c->interfaces) {
      for (auto& m : iface->direct_methods) if (match(m)) return &m;
      for (auto& m : iface->virtual_methods) if (match(m)) return &m;
      stack.push_back(iface);
    }
    if (c != k) stack.push_back(c->super_class);
  }
  return nullptr;
}

// 静态方法按 name+参数形找（guard_*/AccessDescriptor.of 派发面）
VMethod* FindStaticBySig(VClass* k, const std::string& name, const std::vector<std::string>& params,
                         const std::string& ret) {
  if (k == nullptr) return nullptr;
  for (auto& m : k->direct_methods) {
    if (m.IsStatic() && m.name == name && m.param_types == params && m.return_type == ret) return &m;
  }
  for (auto& m : k->virtual_methods) {
    if (m.IsStatic() && m.name == name && m.param_types == params && m.return_type == ret) return &m;
  }
  return nullptr;
}

// basic type 擦除（LambdaForm 形状约定：Z/B/C/S → I；L/[ → L）
char EraseShapeChar(const std::string& desc) {
  if (desc.empty()) return 'V';
  switch (desc[0]) {
    case 'L':
    case '[': return 'L';
    case 'J': return 'J';
    case 'F': return 'F';
    case 'D': return 'D';
    case 'V': return 'V';
    default: return 'I';
  }
}

// 从 word 基址按 target 签名铺 args（对照 DoCall 参数铺陈；receiver 首参槽）
bool MarshalFromWords(VMState& state, Frame& frame, const CallSite& cs, uint32_t word0,
                      VMethod* target, std::vector<Value>* args) {
  uint32_t word = word0;
  if (!target->IsStatic()) {
    if (word >= cs.count) {
      state.ThrowNew("Ljava/lang/IllegalArgumentException;", "polymorphic: no receiver");
      return false;
    }
    Value v{};
    v.ref = GetRef(frame, WordReg(cs, word));
    if (v.ref != nullptr && !CheckRef(state, frame, v.ref, WordReg(cs, word), "poly receiver")) {
      return false;
    }
    args->push_back(v);
    word += 1;
  }
  for (const auto& p : target->param_types) {
    if (word >= cs.count) break;
    uint32_t src = WordReg(cs, word);
    Value v{};
    if (p == "J" || p == "D") {
      v.l = GetL(frame, src);
      word += 2;
    } else if (p[0] == 'L' || p[0] == '[') {
      v.ref = GetRef(frame, src);
      if (v.ref != nullptr && !CheckRef(state, frame, v.ref, src, "poly arg")) return false;
      word += 1;
    } else {
      v.i = GetI(frame, src);
      word += 1;
    }
    args->push_back(v);
  }
  return true;
}


// ---- VarHandle 实例字段 accessor 快速路径（通用 jdk.internal.misc.Unsafe 语义）----
// VarHandle accessor 走 invoke-polymorphic；默认路径每次构造 AccessDescriptor/
// MethodType 描述符字符串并解释执行 guard_*（坐标装箱 + Object[] varargs）。
// 对“实例字段 + int/long/引用类型 + 常用 access mode”直接按 VarHandle.java
// accessInstanceInt/Long/Object 的同一 Unsafe 原语语义在 C++ 内执行，避免描述符/
// 装箱/guard 解释开销；任何形状/类型不匹配（static/array/float/double/boolean 等）
// 一律回落到原 guard 路径，行为保持等价。
namespace {

struct VarHandleFastCache {
  uint64_t linker_id = 0;
  VClass* cls = nullptr;
  uint32_t kind_off = 0;
  uint32_t type_off = 0;
  uint32_t offset_off = 0;
  bool ok = false;
};
thread_local VarHandleFastCache g_vh_fast_cache;

int VarHandleAccessModeFromName(std::string_view n) {
  if (n == "get") return 0;
  if (n == "set") return 1;
  if (n == "getVolatile") return 2;
  if (n == "setVolatile") return 3;
  if (n == "getAcquire") return 4;
  if (n == "setRelease") return 5;
  if (n == "getOpaque") return 6;
  if (n == "setOpaque") return 7;
  if (n == "compareAndSet") return 8;
  if (n == "compareAndExchange") return 9;
  if (n == "compareAndExchangeAcquire") return 10;
  if (n == "compareAndExchangeRelease") return 11;
  if (n == "weakCompareAndSetPlain") return 12;
  if (n == "weakCompareAndSet") return 13;
  if (n == "weakCompareAndSetAcquire") return 14;
  if (n == "weakCompareAndSetRelease") return 15;
  if (n == "getAndSet") return 16;
  if (n == "getAndSetAcquire") return 17;
  if (n == "getAndSetRelease") return 18;
  if (n == "getAndAdd") return 19;
  if (n == "getAndAddAcquire") return 20;
  if (n == "getAndAddRelease") return 21;
  if (n == "getAndBitwiseOr") return 22;
  if (n == "getAndBitwiseOrRelease") return 23;
  if (n == "getAndBitwiseOrAcquire") return 24;
  if (n == "getAndBitwiseAnd") return 25;
  if (n == "getAndBitwiseAndRelease") return 26;
  if (n == "getAndBitwiseAndAcquire") return 27;
  if (n == "getAndBitwiseXor") return 28;
  if (n == "getAndBitwiseXorRelease") return 29;
  if (n == "getAndBitwiseXorAcquire") return 30;
  return -1;
}

bool VarHandleCacheOffsets(const VMState& state, VClass* cls, VarHandleFastCache* out) {
  uint64_t id = state.linker != nullptr ? state.linker->InstanceId() : 0;
  if (out->cls == cls && out->linker_id == id) return out->ok;
  out->linker_id = id;
  out->cls = cls;
  out->ok = false;
  bool have_kind = false, have_type = false, have_off = false;
  for (const auto& f : cls->instance_fields) {
    if (f.name == "kind") {
      out->kind_off = f.offset;
      have_kind = true;
    } else if (f.name == "type") {
      out->type_off = f.offset;
      have_type = true;
    } else if (f.name == "fieldOffset") {
      out->offset_off = f.offset;
      have_off = true;
    }
  }
  out->ok = have_kind && have_type && have_off;
  return out->ok;
}

bool VarHandleShapeMatchesField(std::string_view desc, char field_kind) {
  if (field_kind == 'I') return desc == "I";
  if (field_kind == 'J') return desc == "J";
  return !desc.empty() && (desc[0] == 'L' || desc[0] == '[');
}

// 返回：0=不适用（回落 guard 路径），1=已执行，-1=已抛异常。
__attribute__((noinline)) int TryVarHandleInstanceFieldFast(VMState& state, Frame& frame, const CallSite& cs,
                                  uint16_t proto_idx, const std::string& name,
                                  ObjHeader* handle, Value* result) {
  const int mode = VarHandleAccessModeFromName(name);
  if (mode < 0 || mode > 30) return 0;

  VClass* hcls = reinterpret_cast<VObject*>(handle)->klass;
  if (hcls == nullptr || hcls->vclass_magic != VClass::kMagic) return 0;
  VarHandleFastCache* cache = &g_vh_fast_cache;
  if (!VarHandleCacheOffsets(state, hcls, cache)) return 0;

  const uint8_t* hbase = reinterpret_cast<VObject*>(handle)->field_data();
  int32_t kind = 0;
  int64_t field_off = -1;
  ObjHeader* type_obj = nullptr;
  std::memcpy(&kind, hbase + cache->kind_off, sizeof(kind));
  std::memcpy(&type_obj, hbase + cache->type_off, sizeof(type_obj));
  std::memcpy(&field_off, hbase + cache->offset_off, sizeof(field_off));
  if (kind != 0 || field_off < 0 || type_obj == nullptr) return 0;
  VClass* tcls = reinterpret_cast<VClass*>(type_obj);
  if (tcls->vclass_magic != VClass::kMagic) return 0;
  char field_kind = 0;
  if (tcls->is_primitive) {
    if (tcls->primitive_type == 'I') field_kind = 'I';
    else if (tcls->primitive_type == 'J') field_kind = 'J';
    else return 0;
  } else {
    field_kind = 'L';
  }

  const dex::DexFile* dex = frame.method->DexFile();
  const uint32_t np = dex->GetProtoParamCount(proto_idx);
  if (np == 0 || np > 4) return 0;
  auto ptype = [&](uint32_t i) -> std::string_view {
    return dex->GetTypeDescriptor(dex->GetProtoParamTypeIdx(proto_idx, i));
  };
  std::string_view ret = dex->GetTypeDescriptor(dex->GetProto(proto_idx).return_type_idx);

  // 按 access mode 校验调用点形状（与 VarHandle.accessModeType 对应）
  bool is_get = false, is_set = false, is_cas = false, is_cae = false;
  bool is_get_set = false, is_get_add = false, is_bitwise = false;
  switch (mode) {
    case 0: case 2: case 4: case 6: is_get = true; break;
    case 1: case 3: case 5: case 7: is_set = true; break;
    case 8: case 12: case 13: case 14: case 15: is_cas = true; break;
    case 9: case 10: case 11: is_cae = true; break;
    case 16: case 17: case 18: is_get_set = true; break;
    case 19: case 20: case 21: is_get_add = true; break;
    case 22: case 23: case 24: case 25: case 26: case 27:
    case 28: case 29: case 30: is_bitwise = true; break;
    default: return 0;
  }
  if (field_kind == 'L' && (is_get_add || is_bitwise)) return 0;

  std::string_view p0 = ptype(0);
  if (p0.empty() || (p0[0] != 'L' && p0[0] != '[')) return 0;
  if (is_get) {
    if (np != 1 || !VarHandleShapeMatchesField(ret, field_kind)) return 0;
  } else if (is_set) {
    if (np != 2 || ret != "V" || !VarHandleShapeMatchesField(ptype(1), field_kind)) return 0;
  } else if (is_cas) {
    if (np != 3 || ret != "Z" || !VarHandleShapeMatchesField(ptype(1), field_kind) ||
        !VarHandleShapeMatchesField(ptype(2), field_kind)) return 0;
  } else if (is_cae) {
    if (np != 3 || !VarHandleShapeMatchesField(ret, field_kind) ||
        !VarHandleShapeMatchesField(ptype(1), field_kind) ||
        !VarHandleShapeMatchesField(ptype(2), field_kind)) return 0;
  } else {  // get_set / get_add / bitwise
    if (np != 2 || !VarHandleShapeMatchesField(ret, field_kind) ||
        !VarHandleShapeMatchesField(ptype(1), field_kind)) return 0;
  }

  // 坐标读取（word 0 = VarHandle receiver；坐标从 word 1 起）；先校验槽范围，
  // 参数/寄存器布局异常时回落原路径处理，避免半途失败。
  {
    uint32_t cursor = 1;
    for (uint32_t i = 0; i < np; i++) {
      std::string_view p = ptype(i);
      const uint32_t need = (p == "J" || p == "D") ? 2 : 1;
      if (cursor + need > cs.count) return 0;
      if (WordReg(cs, cursor) + need * 2 > frame.regs.size()) return 0;
      cursor += need;
    }
  }
  uint32_t word = 1;
  const uint32_t recv_word = WordReg(cs, word);
  ObjHeader* recv = GetRef(frame, recv_word);
  if (recv == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "VarHandle receiver");
    return -1;
  }
  if (!CheckRef(state, frame, recv, recv_word, "poly coord")) return -1;
  word += 1;
  bool check_failed = false;
  auto fetch_coord = [&](std::string_view p, Value* out) -> void {
    const bool wide = (p == "J" || p == "D");
    const uint32_t src = WordReg(cs, word);
    *out = Value{};
    if (wide) {
      out->l = GetL(frame, src);
    } else if (!p.empty() && (p[0] == 'L' || p[0] == '[')) {
      out->ref = GetRef(frame, src);
      if (out->ref != nullptr && !CheckRef(state, frame, out->ref, src, "poly coord")) {
        check_failed = true;
      }
    } else {
      out->i = GetI(frame, src);
    }
    word += wide ? 2 : 1;
  };
  Value v1{}, v2{};
  if (np >= 2) fetch_coord(ptype(1), &v1);
  if (!check_failed && np >= 3) fetch_coord(ptype(2), &v2);
  if (check_failed) return -1;

  Value uargs[4] = {};
  uargs[0].ref = recv;
  uargs[1].l = field_off;
  bool ok = true;
  Value r{};
  auto finish = [&]() -> int {
    if (!ok || state.HasPendingException()) return -1;
    *result = r;
    return 1;
  };

  if (field_kind == 'I') {
    if (is_get) {
      r = UnsafeGetInt(state, nullptr, uargs, 2, &ok);
    } else if (is_set) {
      uargs[2].i = v1.i;
      UnsafePutInt(state, nullptr, uargs, 3, &ok);
      r = Value{};
    } else if (is_cas) {
      uargs[2].i = v1.i;
      uargs[3].i = v2.i;
      r = UnsafeCompareAndSetInt(state, nullptr, uargs, 4, &ok);
    } else if (is_cae) {
      uargs[2].i = v1.i;
      uargs[3].i = v2.i;
      r = UnsafeCompareAndExchangeInt(state, nullptr, uargs, 4, &ok);
    } else if (is_get_set) {
      uargs[2].i = v1.i;
      r = UnsafeGetAndSetInt(state, nullptr, uargs, 3, &ok);
    } else if (is_get_add) {
      uargs[2].i = v1.i;
      r = UnsafeGetAndAddInt(state, nullptr, uargs, 3, &ok);
    } else {
      const int32_t arg = v1.i;
      for (;;) {
        Value old = UnsafeGetInt(state, nullptr, uargs, 2, &ok);
        if (!ok) return -1;
        int32_t next = (mode <= 24) ? (old.i | arg)
                                      : (mode <= 27 ? (old.i & arg) : (old.i ^ arg));
        Value c[4] = {};
        c[0] = uargs[0];
        c[1] = uargs[1];
        c[2].i = old.i;
        c[3].i = next;
        Value cas = UnsafeCompareAndSetInt(state, nullptr, c, 4, &ok);
        if (!ok) return -1;
        if (cas.i != 0) {
          r = old;
          break;
        }
      }
    }
    return finish();
  }

  if (field_kind == 'J') {
    if (is_get) {
      r = UnsafeGetLong(state, nullptr, uargs, 2, &ok);
    } else if (is_set) {
      uargs[2].l = v1.l;
      UnsafePutLong(state, nullptr, uargs, 3, &ok);
      r = Value{};
    } else if (is_cas) {
      uargs[2].l = v1.l;
      uargs[3].l = v2.l;
      r = UnsafeCompareAndSetLong(state, nullptr, uargs, 4, &ok);
    } else if (is_cae) {
      uargs[2].l = v1.l;
      uargs[3].l = v2.l;
      r = UnsafeCompareAndExchangeLong(state, nullptr, uargs, 4, &ok);
    } else if (is_get_set) {
      uargs[2].l = v1.l;
      r = UnsafeGetAndSetLong(state, nullptr, uargs, 3, &ok);
    } else if (is_get_add) {
      uargs[2].l = v1.l;
      r = UnsafeGetAndAddLong(state, nullptr, uargs, 3, &ok);
    } else {
      const int64_t arg = v1.l;
      for (;;) {
        Value old = UnsafeGetLong(state, nullptr, uargs, 2, &ok);
        if (!ok) return -1;
        int64_t next = (mode <= 24) ? (old.l | arg)
                                     : (mode <= 27 ? (old.l & arg) : (old.l ^ arg));
        Value c[4] = {};
        c[0] = uargs[0];
        c[1] = uargs[1];
        c[2].l = old.l;
        c[3].l = next;
        Value cas = UnsafeCompareAndSetLong(state, nullptr, c, 4, &ok);
        if (!ok) return -1;
        if (cas.i != 0) {
          r = old;
          break;
        }
      }
    }
    return finish();
  }

  // 引用字段（含对象数组类型字段）
  if (is_get) {
    r = UnsafeGetObject(state, nullptr, uargs, 2, &ok);
  } else if (is_set) {
    uargs[2].ref = v1.ref;
    UnsafePutObject(state, nullptr, uargs, 3, &ok);
    r = Value{};
  } else if (is_cas) {
    uargs[2].ref = v1.ref;
    uargs[3].ref = v2.ref;
    r = UnsafeCompareAndSetObject(state, nullptr, uargs, 4, &ok);
  } else if (is_cae) {
    uargs[2].ref = v1.ref;
    uargs[3].ref = v2.ref;
    r = UnsafeCompareAndExchangeObject(state, nullptr, uargs, 4, &ok);
  } else if (is_get_set) {
    uargs[2].ref = v1.ref;
    r = UnsafeGetAndSetObject(state, nullptr, uargs, 3, &ok);
  } else {
    return 0;
  }
  return finish();
}

}  // namespace


bool DoPolymorphicCall(VMState& state, Frame& frame, const CallSite& cs, uint16_t proto_idx,
                       Value* result) {
  const dex::DexFile* dex = frame.method->DexFile();
  const dex::MethodId& mid = dex->GetMethodId(cs.idx);
  const std::string_view name = dex->GetString(mid.name_idx);
  const std::string_view decl = dex->GetTypeDescriptor(mid.class_idx);

  // 调用点 proto：坐标形 + 返回（不含 handle/MemberName 所在的 receiver 槽）。
  // 延迟构建：VarHandle 快速路径命中时无需构造 ptypes/ret 字符串。
  const uint32_t np = dex->GetProtoParamCount(proto_idx);
  std::vector<std::string> ptypes;
  std::string ret;
  bool proto_loaded = false;
  auto load_proto = [&]() {
    if (proto_loaded) return;
    proto_loaded = true;
    ptypes.reserve(np);
    for (uint32_t i = 0; i < np; i++) {
      ptypes.emplace_back(dex->GetTypeDescriptor(dex->GetProtoParamTypeIdx(proto_idx, i)));
    }
    ret.assign(dex->GetTypeDescriptor(dex->GetProto(proto_idx).return_type_idx));
  };

  // ---- 形状 1：VarHandle accessor → VarHandleGuards.guard_* ----
  if (decl == "Ljava/lang/invoke/VarHandle;") {
    ObjHeader* handle = GetRef(frame, WordReg(cs, 0));
    if (handle == nullptr) {
      state.ThrowNew("Ljava/lang/NullPointerException;", "VarHandle accessor receiver");
      return false;
    }
    if (!CheckRef(state, frame, handle, WordReg(cs, 0), "VarHandle")) return false;
    const int fast = TryVarHandleInstanceFieldFast(state, frame, cs, proto_idx, std::string(name), handle, result);
    if (fast != 0) return fast > 0;
    load_proto();
    std::string shape;
    for (const auto& p : ptypes) shape.push_back(EraseShapeChar(p));
    std::string guard_name = "guard_" + shape + "_" + std::string(1, EraseShapeChar(ret));
    if (ret == "Z") guard_name = "guard_" + shape + "_Z";  // Z 返回保留 Z 形
    if (ret == "V") guard_name = "guard_" + shape + "_V";

    VClass* guard_cls = state.linker->FindClass("Ljava/lang/invoke/VarHandleGuards;");
    if (!EnsureClassInitialized(state, guard_cls)) return false;
    // guard 签名：(VarHandle, <coords…>, AccessDescriptor)<ret>
    std::vector<std::string> gparams;
    gparams.emplace_back("Ljava/lang/invoke/VarHandle;");
    for (const auto& p : ptypes) {
      char c = EraseShapeChar(p);
      switch (c) {
        case 'J': gparams.emplace_back("J"); break;
        case 'F': gparams.emplace_back("F"); break;
        case 'D': gparams.emplace_back("D"); break;
        case 'L': gparams.emplace_back("Ljava/lang/Object;"); break;
        default: gparams.emplace_back("I"); break;
      }
    }
    gparams.emplace_back("Ljava/lang/invoke/VarHandle$AccessDescriptor;");
    std::string gret;
    {
      char c = EraseShapeChar(ret);
      switch (c) {
        case 'V': gret = "V"; break;
        case 'J': gret = "J"; break;
        case 'F': gret = "F"; break;
        case 'D': gret = "D"; break;
        case 'L': gret = "Ljava/lang/Object;"; break;
        case 'Z': gret = "Z"; break;
        default: gret = "I"; break;
      }
      if (ret == "Z") gret = "Z";
    }
    VMethod* guard = FindStaticBySig(guard_cls, guard_name, gparams, gret);
    if (guard == nullptr) {
      state.ThrowNew("Ljava/lang/NoSuchMethodError;",
                     "Ljava/lang/invoke/VarHandleGuards;." + guard_name);
      return false;
    }

    // AccessDescriptor.of(opName, returnType)（语义核心在 Java：name→mode 映射）
    VClass* ad_cls = state.linker->FindClass("Ljava/lang/invoke/VarHandle$AccessDescriptor;");
    if (!EnsureClassInitialized(state, ad_cls)) return false;
    VMethod* ad_of = FindStaticBySig(ad_cls, "of",
                                     {"Ljava/lang/String;", "Ljava/lang/Class;"},
                                     "Ljava/lang/invoke/VarHandle$AccessDescriptor;");
    if (ad_of == nullptr) {
      state.ThrowNew("Ljava/lang/NoSuchMethodError;", "VarHandle$AccessDescriptor.of");
      return false;
    }
    Value of_args[2] = {};
    {
      std::u16string chars(name.begin(), name.end());
      VString* s = state.linker != nullptr ? state.linker->AllocString(chars) : nullptr;
      if (s == nullptr) {
        ThrowOOM(state, "AccessDescriptor.of name");
        return false;
      }
      of_args[0].ref = reinterpret_cast<ObjHeader*>(s);
      if (ret != "V") of_args[1].ref = reinterpret_cast<ObjHeader*>(state.linker->FindClass(ret));
    }
    Value ad{};
    if (!InvokeMethod(state, ad_of, of_args, 2, &ad)) return false;

    // 铺陈：handle + coords（按 proto 宽型走 word）+ ad
    std::vector<Value> args;
    args.reserve(gparams.size());
    Value hv{};
    hv.ref = handle;
    args.push_back(hv);
    uint32_t word = 1;
    for (const auto& p : ptypes) {
      if (word >= cs.count) break;
      uint32_t src = WordReg(cs, word);
      Value v{};
      if (p == "J" || p == "D") {
        v.l = GetL(frame, src);
        word += 2;
      } else if (p[0] == 'L' || p[0] == '[') {
        v.ref = GetRef(frame, src);
        if (v.ref != nullptr && !CheckRef(state, frame, v.ref, src, "poly coord")) return false;
        word += 1;
      } else {
        v.i = GetI(frame, src);
        word += 1;
      }
      args.push_back(v);
    }
    args.push_back(ad);
    return InvokeMethod(state, guard, args.data(), args.size(), result);
  }

  // ---- 形状 2：MethodHandle marker → MemberName 目标基础派发 ----
  if (decl == "Ljava/lang/invoke/MethodHandle;" ||
      decl == "Ljava/lang/invoke/MethodHandleNatives;") {
    load_proto();
    const bool is_link =
        name == "linkToStatic" || name == "linkToVirtual" || name == "linkToSpecial" ||
        name == "linkToInterface";
    ObjHeader* mn_obj = nullptr;
    uint32_t arg0_word = 0;
    if (is_link) {
      // linkTo*：末参为 MemberName（proto 参数尾）
      uint32_t word = 0;
      uint32_t last_word = 0;
      for (size_t i = 0; i < ptypes.size(); i++) {
        last_word = word;
        word += (ptypes[i] == "J" || ptypes[i] == "D") ? 2 : 1;
      }
      mn_obj = GetRef(frame, WordReg(cs, last_word));
      arg0_word = 0;
    } else {
      // invoke/invokeExact/invokeBasic：word 0 = MethodHandle，其 member 为目标
      ObjHeader* mh = GetRef(frame, WordReg(cs, 0));
      if (mh == nullptr) {
        state.ThrowNew("Ljava/lang/NullPointerException;", "MethodHandle receiver");
        return false;
      }
      if (!CheckRef(state, frame, mh, WordReg(cs, 0), "MethodHandle")) return false;
      mn_obj = GuestFieldRef(reinterpret_cast<VObject*>(mh), "member");
      arg0_word = 1;
    }
    if (mn_obj == nullptr) {
      state.ThrowNew("Ljava/lang/IllegalStateException;",
                     "MethodHandle marker without MemberName: " + std::string(name));
      return false;
    }
    VObject* mno = reinterpret_cast<VObject*>(mn_obj);
    VClass* decl_cls = reinterpret_cast<VClass*>(GuestFieldRef(mno, "declaringClass"));
    std::string mname = GuestStringUtf8(GuestFieldRef(mno, "name"));
    std::string mdesc = GuestStringUtf8(GuestFieldRef(mno, "descriptor"));
    int ref_kind = GuestFieldInt(mno, "refKind");
    // 字段句柄（REF_getField/getStatic/putField/putStatic）：按字段类型描述符
    // 沿继承链解析并直接读写实例槽/静态槽（java.lang.invoke 字段访问语义）。
    if (ref_kind >= 1 && ref_kind <= 4 && decl_cls != nullptr) {
      const bool is_static_kind = (ref_kind == 2 || ref_kind == 4);
      const bool is_get = (ref_kind <= 2);
      VField* f = nullptr;
      for (VClass* k = decl_cls; k != nullptr && f == nullptr; k = k->super_class) {
        const auto& vec = is_static_kind ? k->static_fields : k->instance_fields;
        for (const auto& cand : vec) {
          if (cand.name == mname && cand.type_descriptor == mdesc) {
            f = const_cast<VField*>(&cand);
            break;
          }
        }
      }
      if (f == nullptr) {
        state.ThrowNew("Ljava/lang/NoSuchFieldError;", decl_cls->descriptor + "." + mname);
        return false;
      }
      if (is_static_kind && !EnsureClassInitialized(state, f->declaring)) return false;
      char tc = mdesc.empty() ? 'L' : mdesc[0];
      auto read_slot = [&](uint64_t raw) -> Value {
        Value out{};
        switch (tc) {
          case 'Z': out.i = NarrowRead(Narrow::kBool, raw); break;
          case 'B': out.i = static_cast<int32_t>(NarrowRead(Narrow::kByte, raw)); break;
          case 'C': out.i = static_cast<int32_t>(NarrowRead(Narrow::kChar, raw)); break;
          case 'S': out.i = static_cast<int32_t>(NarrowRead(Narrow::kShort, raw)); break;
          case 'I': out.i = static_cast<int32_t>(NarrowRead(Narrow::kWord, raw)); break;
          case 'J': case 'D': out.l = raw; break;
          default: out.ref = reinterpret_cast<ObjHeader*>(static_cast<uintptr_t>(raw)); break;
        }
        return out;
      };
      auto write_value = [&](uint64_t& raw, uint32_t word_index) -> bool {
        if (word_index >= cs.count) {
          state.ThrowNew("Ljava/lang/IllegalArgumentException;", "put handle: missing value");
          return false;
        }
        uint32_t src = WordReg(cs, word_index);
        if (tc == 'J' || tc == 'D') {
          raw = GetL(frame, src);
        } else if (tc == 'L' || tc == '[') {
          ObjHeader* ref = GetRef(frame, src);
          if (ref != nullptr && !CheckRef(state, frame, ref, src, "put handle")) return false;
          raw = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(ref));
        } else {
          uint64_t bits = GetP(frame, src);
          switch (tc) {
            case 'Z': raw = NarrowWrite(Narrow::kBool, bits); break;
            case 'B': raw = NarrowWrite(Narrow::kByte, bits); break;
            case 'C': raw = NarrowWrite(Narrow::kChar, bits); break;
            case 'S': raw = NarrowWrite(Narrow::kShort, bits); break;
            default: raw = NarrowWrite(Narrow::kWord, bits); break;
          }
        }
        return true;
      };
      if (is_get) {
        if (is_static_kind) {
          if (f->offset >= f->declaring->static_storage.size()) {
            state.ThrowNew("Ljava/lang/NoSuchFieldError;", "static storage missing: " + mname);
            return false;
          }
          Value& slot = f->declaring->static_storage[f->offset];
          *result = read_slot(static_cast<uint64_t>(slot.l));
        } else {
          if (arg0_word >= cs.count) {
            state.ThrowNew("Ljava/lang/IllegalArgumentException;", "get handle: missing receiver");
            return false;
          }
          ObjHeader* obj = GetRef(frame, WordReg(cs, arg0_word));
          if (obj == nullptr) {
            ThrowNullPointerException(state, "getField on null: " + mname);
            return false;
          }
          if (!CheckRef(state, frame, obj, WordReg(cs, arg0_word), "get handle receiver")) {
            return false;
          }
          uint64_t raw = LoadSlot(reinterpret_cast<VObject*>(obj)->field_data() + f->offset);
          *result = read_slot(raw);
        }
      } else {
        uint64_t raw = 0;
        if (is_static_kind) {
          if (!write_value(raw, arg0_word)) return false;
          if (f->offset >= f->declaring->static_storage.size()) {
            state.ThrowNew("Ljava/lang/NoSuchFieldError;", "static storage missing: " + mname);
            return false;
          }
          f->declaring->static_storage[f->offset].l = static_cast<int64_t>(raw);
        } else {
          if (arg0_word + 1 >= cs.count) {
            state.ThrowNew("Ljava/lang/IllegalArgumentException;", "put handle: missing args");
            return false;
          }
          ObjHeader* obj = GetRef(frame, WordReg(cs, arg0_word));
          if (obj == nullptr) {
            ThrowNullPointerException(state, "putField on null: " + mname);
            return false;
          }
          if (!CheckRef(state, frame, obj, WordReg(cs, arg0_word), "put handle receiver")) {
            return false;
          }
          if (!write_value(raw, arg0_word + 1)) return false;
          StoreSlot(reinterpret_cast<VObject*>(obj)->field_data() + f->offset, raw);
        }
        result->l = 0;
      }
      return true;
    }
    VMethod* resolved = ResolveBySig(decl_cls, mname, mdesc);
    if (resolved == nullptr && decl_cls != nullptr && state.linker != nullptr) {
      // 借用父类（host-backed）上的方法可能不在类表里：按方法引用补一条再重试，
      // 否则这里会以 NoSuchMethodError 结束，而宿主其实有该方法。
      std::vector<std::string> probe_params;
      std::string probe_ret;
      if (SplitMethodDescriptor(mdesc, &probe_params, &probe_ret)) {
        VMethod probe;
        probe.declaring = decl_cls;
        probe.name = mname;
        probe.param_types = probe_params;
        probe.return_type = probe_ret;
        if (state.linker->EnsureBridgeMethod(decl_cls, probe) != nullptr) {
          resolved = ResolveBySig(decl_cls, mname, mdesc);
        }
      }
    }
    if (resolved == nullptr) {
      state.ThrowNew("Ljava/lang/NoSuchMethodError;",
                     (decl_cls != nullptr ? decl_cls->descriptor : "?") + "." + mname + mdesc);
      return false;
    }
    VMethod* target = resolved;
    constexpr int kRefInvokeStatic = 6;
    constexpr int kRefInvokeSpecial = 7;
    if (ref_kind != kRefInvokeStatic && ref_kind != kRefInvokeSpecial && !resolved->IsStatic()) {
      // 虚派发（linkToVirtual/Interface、invokeBasic 对虚目标）
      ObjHeader* recv = GetRef(frame, WordReg(cs, arg0_word));
      if (recv == nullptr) {
        state.ThrowNew("Ljava/lang/NullPointerException;", "marker target receiver");
        return false;
      }
      if (!CheckRef(state, frame, recv, WordReg(cs, arg0_word), "marker receiver")) return false;
      if (recv->klass != nullptr) {
        target = recv->klass->FindInterfaceImpl(resolved);
        if (target == nullptr || !target->HasImplementation()) {
          if (VMethod* impl = FindImplDeep(recv->klass, *resolved)) target = impl;
        }
      }
    }
    if (target == nullptr) {
      state.ThrowNew("Ljava/lang/NoSuchMethodError;", MethodSigStr(resolved));
      return false;
    }
    std::vector<Value> args;
    args.reserve(1 + target->param_types.size());
    if (!MarshalFromWords(state, frame, cs, arg0_word, target, &args)) return false;
    return InvokeMethod(state, target, args.data(), args.size(), result);
  }

  ThrowUnsupportedOperationException(state, "invoke-polymorphic on " + std::string(decl) + "." + std::string(name));
  return false;
}

}  // namespace

// 采样控制面定义放在外层匿名命名空间之外，保证外部链接（jni 可引用）。
void SetGuestMethodProfile(bool on) {
  // 开关切换与采样读者的生命周期同步：开 = 先清残留指针再放开（上一个
  // 会话的 VMethod 可能已随 linker 销毁）；关 = 先置位再排空读者，返回后
  // 调用方可安全销毁 linker。
  if (on) {
    std::unique_lock<std::shared_mutex> lk(g_profile_gate);
    g_current_method.store(nullptr, std::memory_order_relaxed);
    g_method_profile_on.store(true, std::memory_order_relaxed);
  } else {
    g_method_profile_on.store(false, std::memory_order_relaxed);
    std::unique_lock<std::shared_mutex> lk(g_profile_gate);
    g_current_method.store(nullptr, std::memory_order_relaxed);
  }
}

bool GuestMethodProfileEnabled() {
  return g_method_profile_on.load(std::memory_order_relaxed);
}

VMethod* CurrentGuestMethod() {
  return g_current_method.load(std::memory_order_relaxed);
}

bool FormatCurrentGuestMethod(std::string* out) {
  if (!g_method_profile_on.load(std::memory_order_relaxed)) return false;
  std::shared_lock<std::shared_mutex> lk(g_profile_gate);
  if (!g_method_profile_on.load(std::memory_order_relaxed)) return false;
  VMethod* m = g_current_method.load(std::memory_order_relaxed);
  if (m == nullptr || m->declaring == nullptr) return false;
  if (out != nullptr) *out = m->declaring->descriptor + "." + m->name;
  return true;
}

// 类定义完整性防御（interpreter.h；M4.3 SIGSEGV 根因防御，见声明注释）
bool CheckClassDefinition(VMState& state, VClass* klass) {
  if (klass == nullptr) return true;
  if (klass->status == ClassStatus::kLoaded ||
      klass->static_storage.size() < klass->static_fields.size()) {
    // 诊断升级：并入 linker.last_error()（super/interface 解析失败的具体
    // 缺失面——残骸类根因坐标，归因不再悬空）。
    std::string why = state.linker != nullptr ? state.linker->last_error() : "";
    state.ThrowNew("Ljava/lang/NoClassDefFoundError;",
                   klass->descriptor + " (definition incomplete: link failed" +
                       (why.empty() ? "" : ": " + why) + ")");
    return false;
  }
  return true;
}

// ---- InvokeMethod / ExecuteFrame ----

// JNI NewObject(String, ...) 承接面（interpreter.h 声明）。
// ART 中 String.<init> 是真实构造器，JNI NewObject 与解释器 invoke 同语义；
// 本 VM 的 String 是 VString 布局、<init> 为无 code 骨架，JNI 直调
// InvokeMethod 不会填充内容（加固 native 以 new String(byte[]) 重建字符串
// 常量时得到空串）。此处按 DoStringFactory 同一套规则
// 从构造器实参（不含 this）生成内容并分配 VString。
bool BuildJniStringCtor(VMState& state, VMethod* ctor, const Value* args, size_t argc,
                        VString** out) {
  if (out == nullptr) return false;
  *out = nullptr;
  if (ctor == nullptr) {
    ThrowNullPointerException(state, "constructor == null");
    return false;
  }
  const ParamTypes& pt = ctor->param_types;
  if (argc < pt.size()) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "String.<init> arity mismatch");
    return false;
  }
  auto ref_at = [&](size_t i) -> ObjHeader* { return args[i].ref; };
  auto read_bytes = [&](ObjHeader* src, int32_t offset, int32_t count, bool whole,
                        std::vector<uint8_t>* bytes) -> bool {
    if (src == nullptr) {
      ThrowNullPointerException(state, "data == null");
      return false;
    }
    VArray* arr = static_cast<VArray*>(src);
    if (whole) {
      offset = 0;
      count = arr->length;
    }
    if (offset < 0 || count < 0 || offset > arr->length ||
        count > arr->length - offset) {
      state.ThrowNew("Ljava/lang/StringIndexOutOfBoundsException;",
                     "offset=" + std::to_string(offset) +
                         ",count=" + std::to_string(count) +
                         ",length=" + std::to_string(arr->length));
      return false;
    }
    bytes->reserve(static_cast<size_t>(count));
    for (int32_t i = 0; i < count; i++) {
      bytes->push_back(static_cast<uint8_t>(arr->load_raw(offset + i) & 0xffu));
    }
    return true;
  };
  std::u16string chars;
  if (pt.empty()) {
    // <init>() -> 空串
  } else if (pt.size() == 1 && pt[0] == "Ljava/lang/String;") {
    ObjHeader* src = ref_at(0);
    if (src == nullptr) {
      ThrowNullPointerException(state, "toCopy == null");
      return false;
    }
    VString* s = static_cast<VString*>(src);
    chars.assign(s->chars(), s->chars() + s->length);
  } else if (pt.size() == 1 && pt[0] == "[C") {
    VArray* arr = static_cast<VArray*>(ref_at(0));
    if (arr == nullptr) {
      ThrowNullPointerException(state, "data == null");
      return false;
    }
    chars.reserve(static_cast<size_t>(arr->length));
    for (int32_t i = 0; i < arr->length; i++) {
      chars.push_back(static_cast<char16_t>(arr->load_raw(i) & 0xffffu));
    }
  } else if (pt.size() == 3 && pt[0] == "[C" && pt[1] == "I" && pt[2] == "I") {
    VArray* arr = static_cast<VArray*>(ref_at(0));
    if (arr == nullptr) {
      ThrowNullPointerException(state, "data == null");
      return false;
    }
    int32_t offset = args[1].i;
    int32_t count = args[2].i;
    if (offset < 0 || count < 0 || offset > arr->length ||
        count > arr->length - offset) {
      state.ThrowNew("Ljava/lang/StringIndexOutOfBoundsException;",
                     "length=" + std::to_string(arr->length) +
                         "; regionStart=" + std::to_string(offset) +
                         "; regionLength=" + std::to_string(count));
      return false;
    }
    for (int32_t i = 0; i < count; i++) {
      chars.push_back(
          static_cast<char16_t>(arr->load_raw(offset + i) & 0xffffu));
    }
  } else if (pt.size() == 1 && pt[0] == "[B") {
    std::vector<uint8_t> bytes;
    if (!read_bytes(ref_at(0), 0, 0, /*whole=*/true, &bytes)) return false;
    Utf8ToChars(bytes, &chars);
  } else if (pt.size() == 3 && pt[0] == "[B" && pt[1] == "I" && pt[2] == "I") {
    std::vector<uint8_t> bytes;
    if (!read_bytes(ref_at(0), args[1].i, args[2].i, /*whole=*/false, &bytes)) return false;
    Utf8ToChars(bytes, &chars);
  } else if ((pt.size() == 2 || pt.size() == 4) && pt[0] == "[B" &&
             pt[pt.size() - 1] == "Ljava/nio/charset/Charset;") {
    std::vector<uint8_t> bytes;
    const bool whole = pt.size() == 2;
    if (!read_bytes(ref_at(0), whole ? 0 : args[1].i, whole ? 0 : args[2].i, whole,
                    &bytes)) {
      return false;
    }
    ObjHeader* charset = ref_at(pt.size() - 1);
    if (charset == nullptr) {
      ThrowNullPointerException(state, "charset == null");
      return false;
    }
    std::string name;
    if (!CharsetObjectName(state, reinterpret_cast<VObject*>(charset), &name) ||
        !DecodeByCharsetName(bytes, name, &chars)) {
      if (state.HasPendingException()) state.ClearException();
      chars.clear();
      Utf8ToChars(bytes, &chars);
    }
  } else if ((pt.size() == 2 || pt.size() == 4) && pt[0] == "[B" &&
             pt[pt.size() - 1] == "Ljava/lang/String;") {
    std::vector<uint8_t> bytes;
    const bool whole = pt.size() == 2;
    if (!read_bytes(ref_at(0), whole ? 0 : args[1].i, whole ? 0 : args[2].i, whole,
                    &bytes)) {
      return false;
    }
    ObjHeader* name_obj = ref_at(pt.size() - 1);
    if (name_obj == nullptr) {
      ThrowNullPointerException(state, "charsetName == null");
      return false;
    }
    VString* name_str = static_cast<VString*>(name_obj);
    std::string name = NormalizeCharsetForName(name_str->chars(), name_str->length);
    if (!DecodeByCharsetName(bytes, name, &chars)) {
      std::string raw;
      for (int32_t i = 0; i < name_str->length; i++) {
        char16_t c = name_str->chars()[i];
        raw.push_back(c <= 0x7F ? static_cast<char>(c) : '?');
      }
      state.ThrowNew("Ljava/io/UnsupportedEncodingException;", raw);
      return false;
    }
  } else if (pt.size() == 1 && (pt[0] == "Ljava/lang/StringBuilder;" ||
                                pt[0] == "Ljava/lang/StringBuffer;" ||
                                pt[0] == "Ljava/lang/CharSequence;")) {
    ObjHeader* src = ref_at(0);
    if (src == nullptr) {
      ThrowNullPointerException(state, "toCopy == null");
      return false;
    }
    if (src->klass != nullptr && src->klass->descriptor == "Ljava/lang/StringBuilder;") {
      const uint8_t* base = reinterpret_cast<VObject*>(src)->field_data();
      uint64_t slot;
      std::memcpy(&slot, base + 0, sizeof(slot));
      VArray* buf = reinterpret_cast<VArray*>(static_cast<uintptr_t>(slot));
      std::memcpy(&slot, base + 8, sizeof(slot));
      int32_t count = static_cast<int32_t>(slot);
      if (buf != nullptr) {
        for (int32_t i = 0; i < count && i < buf->length; i++) {
          chars.push_back(static_cast<char16_t>(buf->load_raw(i) & 0xffffu));
        }
      }
    } else {
      VMethod probe;
      probe.name = "toString";
      probe.param_types = {};
      probe.return_type = "Ljava/lang/String;";
      VMethod* m = src->klass != nullptr ? src->klass->FindInterfaceImpl(&probe) : nullptr;
      if (m == nullptr) {
        ThrowUnsupportedOperationException(state, "String.<init>(CharSequence): no toString");
        return false;
      }
      Value call_args[1] = {};
      call_args[0].ref = src;
      Value r{};
      if (!InvokeMethod(state, m, call_args, 1, &r)) return false;
      if (r.ref != nullptr) {
        VString* s = static_cast<VString*>(r.ref);
        chars.assign(s->chars(), s->chars() + s->length);
      }
    }
  } else {
    ThrowUnsupportedOperationException(state, "String.<init> signature not supported");
    return false;
  }
  VString* created = state.linker != nullptr ? state.linker->AllocString(chars) : nullptr;
  if (created == nullptr) {
    ThrowOOM(state, "String.<init> allocation failed");
    return false;
  }
  *out = created;
  return true;
}

// 解释器 C++ 栈护栏（StackOverflowError 预检）：JNI->guest->JNI 递归解释帧
// 深撞 fiber guard page = SIGSEGV/SIGBUS（vm-crash 位型；2MB/4MB fiber 都有
// 深链打穿面）。按当前 guest task 的 fiber 栈边界动态判定
// （GuestSchedOps::current_stack_bounds）：剩余栈 < kStackGuardSlack 时抛
// java.lang.StackOverflowError（可 catch 的 Java 语义，不崩）。未装协程接线 /
// 非 guest task 上下文 = 护栏停用（既有宿主单流测试行为不变）。
constexpr uintptr_t kStackGuardSlack = 512u * 1024u;

bool StackGuardTripped(VMState& state, ExecutionContext* context) {
  uintptr_t lo = context != nullptr ? context->stack_low : 0;
  if (lo == 0) {
    if (!CurrentGuestThreadStackBounds(&lo, nullptr)) return false;
  }
  if (lo == 0) return false;
  uintptr_t sp = reinterpret_cast<uintptr_t>(__builtin_frame_address(0));
  if (sp <= lo || sp - lo < kStackGuardSlack) {
    char dbgv[PROP_VALUE_MAX] = {0};
    const bool dbg_on = __system_property_get("debug.nestvm.mcurdbg", dbgv) > 0 &&
                        dbgv[0] == '1';
    if (dbg_on && context != nullptr) {
      const auto& fs = context->frame_stack;
      __android_log_print(ANDROID_LOG_ERROR, "NestVmMcurDbg",
                          "stack guard depth=%zu sp=%p lo=%p", fs.size(), (void*)sp,
                          (void*)lo);
      size_t printed = 0;
      for (size_t i = fs.size(); i > 0 && printed < 40; --i) {
        Frame* fr = fs[i - 1];
        if (fr == nullptr || fr->method == nullptr) continue;
        __android_log_print(ANDROID_LOG_ERROR, "NestVmMcurDbg", "  frame[%zu]=%s@%u",
                            i - 1, MethodSigStr(fr->method).c_str(), fr->dex_pc);
        ++printed;
      }
    }
    state.ThrowNew("Ljava/lang/StackOverflowError;",
                   "deep recursion (interpreter C++ stack guard)");
    return true;
  }
  return false;
}

inline bool CheckStackGuard(VMState& state, ExecutionContext* context) {
  uintptr_t lo = context != nullptr ? context->stack_low : 0;
  if (__builtin_expect(lo != 0, 1)) {
    const uintptr_t sp =
        reinterpret_cast<uintptr_t>(__builtin_frame_address(0));
    if (__builtin_expect(sp > lo && sp - lo >= kStackGuardSlack, 1)) return false;
  }
  return StackGuardTripped(state, context);
}

namespace {

}  // namespace

bool ExecuteFrameWithSlots(VMState& state, ExecutionContext* context,
                           Frame& frame, std::vector<Frame*>& frame_stack,
                           ObjHeader*& pending_exception);

bool InvokeMethod(VMState& state, VMethod* method, const Value* args,
                  size_t arg_count, Value* result) {
  return InvokeMethodWithContext(state, CurrentExecutionContext(), method, args,
                                 arg_count, result);
}

bool InvokeMethodWithContext(VMState& state, ExecutionContext* context,
                             VMethod* method, const Value* args,
                             size_t arg_count, Value* result) {
  // 热路径：嵌套调用直接复用调用方传入的 ExecutionContext，所有状态直接从
  // 上下文读取，不再每次 Java 调用都做一次动态 TLS resolver + 匹配校验。
  // 只有 context 缺失/会话代次不匹配（JNI 懒挂接等冷路径）才读 TLS 并 ensure。
  bool context_valid = context != nullptr && context->state == &state &&
                       context->session_generation == state.session_generation;
  if (__builtin_expect(!context_valid, 0)) {
    GuestHotTls& hot = g_guest_hot_tls;
    if (!GuestThreadContextMatchesCtx(&state, hot.exec_ctx, hot.current_ctx)) {
      NESTVM_VERBOSE_LOGI("NestVmAttachDbg", "Ensure from invoke method=%s cur=%p ctx=%p state=%p tid=%d",
                         method ? method->name.c_str() : "(null)",
                         CurrentGuestThreadHandle(), hot.exec_ctx, &state,
                         (int)syscall(SYS_gettid));
      EnsureGuestThreadForJava(&state);
    }
    context = g_guest_hot_tls.exec_ctx;
    if (context == nullptr) context = hot.exec_ctx;
  }
  // 记录本线程当前处于 guest Java 调用栈内（顶层 0->1 才写原子标志）。
  int* t_guest_call_depth = context != nullptr ? &context->guest_call_depth : nullptr;
  struct GuestCallPresence {
    int* depth;
    explicit GuestCallPresence(int* d) : depth(d) {
      if (depth != nullptr && (*depth)++ == 0) GuestThreadSetInGuest(true);
    }
    ~GuestCallPresence() {
      if (depth != nullptr && --(*depth) == 0) GuestThreadSetInGuest(false);
    }
  } guest_call_presence(t_guest_call_depth);
#if defined(__ANDROID__)
  static const bool rpctrace = [] {
    char v[PROP_VALUE_MAX] = {0};
    return __system_property_get("debug.nestvm.rpctrace", v) > 0 && v[0] == '1';
  }();
  static const bool dumpall = [] {
    char v[PROP_VALUE_MAX] = {0};
    return __system_property_get("debug.nestvm.dumpall", v) > 0 && v[0] == '1';
  }();
  if (__builtin_expect(dumpall, 0)) {
    void MaybePeriodicAllThreadDumpDiag();
    MaybePeriodicAllThreadDumpDiag();
  }
  static const bool mtrace = [] {
    char v[PROP_VALUE_MAX] = {0};
    return __system_property_get("debug.nestvm.mtrace", v) > 0 && v[0] == '1';
  }();
  static const bool ajxlog = [] {
    char v[PROP_VALUE_MAX] = {0};
    return __system_property_get("debug.nestvm.ajxlog", v) > 0 && v[0] == '1';
  }();
  if (__builtin_expect(ajxlog, 0) && method != nullptr && method->declaring != nullptr) {
    const std::string sig = MethodSigStr(method);
    const bool is_scene = sig.find("scenerecommend/") != std::string::npos ||
                          sig.find("AbstractModuleSceneRecommend") != std::string::npos;
    const bool is_ajx_log = sig.find("AjxModuleLog;.info") != std::string::npos ||
                            sig.find("AjxModuleLog;.warning") != std::string::npos ||
                            sig.find("AjxModuleLog;.error") != std::string::npos ||
                            sig.find("AMapLog;.g") != std::string::npos;
    if (is_scene || is_ajx_log) {
      std::string line = "AJX " + sig;
      bool has_interesting = is_scene;
      const size_t lim = method->param_types.size();
      for (size_t pi = 0; pi < lim && pi < 4; pi++) {
        if (method->param_types[pi] == "Ljava/lang/String;") {
          const size_t ai = method->IsStatic() ? pi : pi + 1;
          if (ai < arg_count && args[ai].ref != nullptr &&
              args[ai].ref->klass != nullptr &&
              args[ai].ref->klass->descriptor == "Ljava/lang/String;") {
            std::string sv = GuestStringUtf8(args[ai].ref);
            std::string lower = sv;
            for (char& c : lower) if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
            if (lower.find("recommend") != std::string::npos ||
                lower.find("scene") != std::string::npos ||
                lower.find("tools") != std::string::npos) {
              has_interesting = true;
            }
            if (sv.size() > 500) sv.resize(500);
            line += " | ";
            line += sv;
          }
        }
      }
      if (has_interesting) {
        static std::atomic<int> ajxlog_n{0};
        if (ajxlog_n.fetch_add(1, std::memory_order_relaxed) < 1200) {
          __android_log_print(ANDROID_LOG_ERROR, "NestVmAjxLog", "%s", line.c_str());
        }
      }
    }
  }
  if (__builtin_expect(mtrace, 0) && method != nullptr && method->declaring != nullptr) {
    char pat[PROP_VALUE_MAX] = {0};
    __system_property_get("debug.nestvm.mtrace.pat", pat);
    const std::string sig = MethodSigStr(method);
    {
      static thread_local int tr_remaining = 0;
      static std::atomic<int> tr_starts{0};
      if (sig.find("NativeCallback;.nativeOnSuccess") != std::string::npos) {
        const int c = tr_starts.fetch_add(1, std::memory_order_relaxed);
        if (c >= 6 && c < 8) tr_remaining = 1500;
      } else if (tr_remaining > 0) {
        --tr_remaining;
        if (sig.rfind("Ljava/", 0) != 0 && sig.rfind("Landroid/", 0) != 0 &&
            sig.rfind("Lsun/", 0) != 0 && sig.rfind("Lkotlin", 0) != 0 &&
            sig.find("RequestStats") == std::string::npos &&
            sig.find("NetworkTracer") == std::string::npos &&
            sig.find("NetworkABTest") == std::string::npos &&
            sig.find("ALCManager") == std::string::npos &&
            sig.find("AMapLog") == std::string::npos &&
            sig.find("SignalStrength") == std::string::npos &&
            sig.find("LogService") == std::string::npos)
          __android_log_print(ANDROID_LOG_ERROR, "NestVmTR", "%s", sig.c_str());
      }
    }
    bool hit = pat[0] == 0;
    if (!hit) {
      std::string pats(pat);
      size_t p0 = 0;
      while (p0 <= pats.size()) {
        size_t p1 = pats.find('|', p0);
        std::string part = pats.substr(p0, p1 == std::string::npos ? std::string::npos : p1 - p0);
        if (!part.empty() && sig.find(part) != std::string::npos) { hit = true; break; }
        if (p1 == std::string::npos) break;
        p0 = p1 + 1;
      }
    }
    if (hit) {
      __android_log_print(ANDROID_LOG_ERROR, "NestVmMT", "%s", sig.c_str());
      if (sig.find("NativeCallback;.nativeOnSuccess") != std::string::npos && arg_count >= 4) {
        static std::atomic<int> dbg_n{0};
        if (dbg_n.fetch_add(1) < 400) {
          ObjHeader* ra = args[2].ref;
          ObjHeader* hr = nullptr;
          if (ra != nullptr && ra->klass != nullptr) {
            VField* fa = object_access::FindInstanceFieldLit(ra->klass, "a");
            if (fa != nullptr) hr = object_access::GetRefField(reinterpret_cast<VObject*>(ra), fa->offset);
          }
          char db[192];
          if (hr != nullptr && hr->klass != nullptr) {
            VField* fz = object_access::FindInstanceFieldLit(hr->klass, "z");
            ObjHeader* z = fz ? object_access::GetRefField(reinterpret_cast<VObject*>(hr), fz->offset) : nullptr;
            if (z != nullptr && z->klass != nullptr) {
              VArray* za = reinterpret_cast<VArray*>(z);
              int n = za->length;
              int show = n < 8 ? n : 8;
              std::string hex;
              for (int i = 0; i < show; i++) {
                char hb[8];
                std::snprintf(hb, sizeof(hb), "%02x", za->data()[i]);
                hex += hb;
              }
              std::snprintf(db, sizeof(db), "  DBG z.len=%d head=%s", n, hex.c_str());
            } else {
              std::snprintf(db, sizeof(db), "  DBG z=null");
            }
          } else {
            std::snprintf(db, sizeof(db), "  DBG hr=null");
          }
          std::string url;
          ObjHeader* reqobj = nullptr;
          if (hr != nullptr && hr->klass != nullptr) {
            VField* fc = object_access::FindInstanceFieldLit(hr->klass, "C");
            if (fc != nullptr) reqobj = object_access::GetRefField(reinterpret_cast<VObject*>(hr), fc->offset);
          }
          if (reqobj != nullptr && reqobj->klass != nullptr) {
            VField* fu = object_access::FindInstanceFieldLit(reqobj->klass, "mUrl");
            if (fu != nullptr) {
              ObjHeader* uo = object_access::GetRefField(reinterpret_cast<VObject*>(reqobj), fu->offset);
              if (uo != nullptr && uo->klass != nullptr && uo->klass->descriptor == "Ljava/lang/String;")
                url = GuestStringUtf8(uo);
            }
          }
          const char* rk = (ra && ra->klass) ? ra->klass->descriptor.c_str() : "?";
          const char* hk = (hr && hr->klass) ? hr->klass->descriptor.c_str() : "?";
          __android_log_print(ANDROID_LOG_ERROR, "NestVmMT", "%s ra=%s hr=%s url=%.140s", db, rk, hk, url.c_str());
        }
      }
      {
        static const bool qdbg = [] {
          char v[PROP_VALUE_MAX] = {0};
          return __system_property_get("debug.nestvm.mtrace.q", v) > 0 && v[0] == '1';
        }();
        if (qdbg && arg_count >= 2 &&
            (sig.find("NetworkClient;.send") != std::string::npos ||
             sig.find("RequestTask;.run") != std::string::npos ||
             sig.find("RequestTask;.g") != std::string::npos ||
             sig.find("RequestTask;.h") != std::string::npos ||
             sig.find("HurlNetworkImpl;.send") != std::string::npos ||
             sig.find("NetworkClient;.b") != std::string::npos ||
             sig.find("NetworkClient;.c") != std::string::npos)) {
          ObjHeader* req = args[1].ref;
          if (req != nullptr && req->klass != nullptr) {
            std::string uy, uz;
            VField* fy = object_access::FindInstanceFieldLit(req->klass, "y");
            VField* fz = object_access::FindInstanceFieldLit(req->klass, "z");
            if (fy) { ObjHeader* o = object_access::GetRefField(reinterpret_cast<VObject*>(req), fy->offset); if (o && o->klass && o->klass->descriptor == "Ljava/lang/String;") uy = GuestStringUtf8(o); }
            if (fz) { ObjHeader* o = object_access::GetRefField(reinterpret_cast<VObject*>(req), fz->offset); if (o && o->klass && o->klass->descriptor == "Ljava/lang/String;") uz = GuestStringUtf8(o); }
            if (uz.find("main-page") != std::string::npos || uz.find("aocs/updatable") != std::string::npos || uz.find("galaxy") != std::string::npos) {
              char th[32] = {0}; pthread_getname_np(pthread_self(), th, sizeof(th));
              const char* extra = "";
              std::string extra_storage;
              if (arg_count >= 3 && args[2].ref != nullptr && args[2].ref->klass != nullptr &&
                  (sig.find("NetworkClient;.b") != std::string::npos ||
                   sig.find("NetworkClient;.c") != std::string::npos)) {
                extra_storage = args[2].ref->klass->descriptor;
                extra = extra_storage.c_str();
              }
              __android_log_print(ANDROID_LOG_ERROR, "NestVmMT", "  QDBG sig=%s th=%s u=%s r=%s", sig.c_str(), th, uz.substr(0,140).c_str(), extra);
            }
          }
        }
      }
      static const bool mtrace_args = [] {
        char v[PROP_VALUE_MAX] = {0};
        return __system_property_get("debug.nestvm.mtrace.args", v) > 0 && v[0] == '1';
      }();
      if (mtrace_args) {
        std::string av = "  args=";
        const size_t limit = arg_count < 8 ? static_cast<size_t>(arg_count) : 8;
        for (size_t ai = 0; ai < limit; ai++) {
          if (ai != 0) av += ",";
          if (!method->IsStatic() && ai == 0) {
            av += "this";
            continue;
          }
          const size_t pi = method->IsStatic() ? ai : ai - 1;
          if (pi >= method->param_types.size()) {
            av += "?";
            continue;
          }
          const std::string& pt = method->param_types[pi];
          const char c = pt.empty() ? '\0' : pt[0];
          char buf[3200];
          if (c == 'Z' || c == 'I' || c == 'S' || c == 'B' || c == 'C') {
            std::snprintf(buf, sizeof(buf), "%d", args[ai].i);
          } else if (c == 'J') {
            std::snprintf(buf, sizeof(buf), "%lld", static_cast<long long>(args[ai].l));
          } else if (c == 'F') {
            std::snprintf(buf, sizeof(buf), "%g", static_cast<double>(args[ai].f));
          } else if (c == 'D') {
            std::snprintf(buf, sizeof(buf), "%g", args[ai].d);
          } else {
            ObjHeader* o = args[ai].ref;
            if (o == nullptr) {
              std::snprintf(buf, sizeof(buf), "null");
            } else {
              const char* kd = (o->klass != nullptr) ? o->klass->descriptor.c_str() : "?";
              if (pt == "Ljava/lang/String;") {
                std::string sv = GuestStringUtf8(o);
                if (sv.size() > 700) {
                  for (size_t off = 0; off < sv.size(); off += 700) {
                    std::string chunk = sv.substr(off, 700);
                    __android_log_print(ANDROID_LOG_ERROR, "NestVmMTS", "[%zu/%zu]%s",
                                        off, sv.size(), chunk.c_str());
                  }
                  std::snprintf(buf, sizeof(buf), "String(long:%zu)", sv.size());
                } else {
                  std::snprintf(buf, sizeof(buf), "String(%s)", sv.c_str());
                }
              } else if (pt == "Ljava/lang/Boolean;") {
                int v = -1;
                if (o->klass != nullptr) {
                  VField* f = object_access::FindInstanceField(o->klass, "value");
                  if (f != nullptr)
                    v = object_access::GetIField(reinterpret_cast<VObject*>(o), f->offset) & 0xff;
                }
                std::snprintf(buf, sizeof(buf), "Boolean(%d)", v);
              } else {
                std::snprintf(buf, sizeof(buf), "%p(%s)", static_cast<void*>(o), kd);
              }
            }
          }
          av += buf;
        }
        __android_log_print(ANDROID_LOG_ERROR, "NestVmMT", "%s", av.c_str());
      }
    }
  }
  if (__builtin_expect(rpctrace, 0) &&
      method != nullptr && method->declaring != nullptr) {
    const std::string& tdbg = method->declaring->descriptor;
    const std::string& ndbg = method->name;
    bool hit = tdbg.find("NativeRpcModule") != std::string::npos ||
               tdbg.find("RpcInnerDispatcher") != std::string::npos ||
               tdbg.find("module/reactnative/rpc/b;") != std::string::npos ||
               tdbg.find("MsgUnpackUtils;") != std::string::npos ||
               tdbg.find("sl1/d0") != std::string::npos ||
               tdbg.find("Lee0/") != std::string::npos ||
               (tdbg.find("core/jsbridge/b;") != std::string::npos &&
                (ndbg == "getHandler" || ndbg == "dispatchRpcMessage" ||
                 ndbg == "invokeThreadType"));
    bool sfcdbg = tdbg.find("common/ServiceFacade;") != std::string::npos &&
                  (ndbg == "get" || ndbg == "put" || ndbg == "putProvider");
    if (sfcdbg && arg_count >= 1 && method->IsStatic() && args[0].ref != nullptr) {
      VClass* kk = reinterpret_cast<VClass*>(args[0].ref);
      if (kk->vclass_magic == VClass::kMagic) {
        const std::string& kd = kk->descriptor;
        if (ndbg != "get" || kd.find("INetworkService") != std::string::npos ||
            kd.find("ICustomConfig") != std::string::npos ||
            kd.find("monitor/Monitor;") != std::string::npos) hit = true;
      }
    }
    if (tdbg.find("reactnative/w0;") != std::string::npos && ndbg == "<init>") hit = true;
    if (tdbg.find("reactnative/d0;") != std::string::npos && ndbg == "h") hit = true;
    auto task_name = [&](size_t ai) -> std::string {
      if (ai >= arg_count || args[ai].ref == nullptr) return "null";
      ObjHeader* o = args[ai].ref;
      if (o->klass == nullptr) return "?";
      VField* f = object_access::FindInstanceField(o->klass, "name");
      if (f == nullptr) return "?";
      ObjHeader* sn = object_access::GetRefField(reinterpret_cast<VObject*>(o), f->offset);
      if (sn == nullptr) return "null";
      if (sn->klass == nullptr || sn->klass->descriptor != "Ljava/lang/String;") return "?";
      return GuestStringUtf8(sn);
    };
    const bool startup_dbg =
        (tdbg.find("ei/g0;") != std::string::npos && (ndbg == "u" || ndbg == "t")) ||
        (tdbg.find("ei/u;") != std::string::npos && ndbg == "n") ||
        (tdbg.find("core/startup/StartupTask;") != std::string::npos &&
         (ndbg == "run" || ndbg == "setDone"));
    if (startup_dbg) {
      if (tdbg.find("ei/u;") != std::string::npos && ndbg == "n") {
        std::string ectx = "?";
        if (arg_count > 1 && args[1].ref != nullptr && args[1].ref->klass != nullptr)
          ectx = args[1].ref->klass->descriptor;
        __android_log_print(ANDROID_LOG_INFO, "NestVmRpc",
                            "StartupTask THROW task=%s ex=%s tid=%d",
                            task_name(2).c_str(), ectx.c_str(), (int)syscall(SYS_gettid));
      } else if (tdbg.find("ei/g0;") != std::string::npos && ndbg == "t") {
        long ms = -1;
        if (arg_count > 2) ms = static_cast<long>(args[2].l);
        __android_log_print(ANDROID_LOG_INFO, "NestVmRpc",
                            "StartupTask DONE task=%s ms=%ld tid=%d",
                            task_name(1).c_str(), ms, (int)syscall(SYS_gettid));
      } else if (tdbg.find("ei/g0;") != std::string::npos && ndbg == "u") {
        __android_log_print(ANDROID_LOG_INFO, "NestVmRpc",
                            "StartupTask START task=%s tid=%d",
                            task_name(1).c_str(), (int)syscall(SYS_gettid));
      } else {
        __android_log_print(ANDROID_LOG_INFO, "NestVmRpc",
                            "StartupTask CALL %s task=%s tid=%d", ndbg.c_str(),
                            task_name(1).c_str(), (int)syscall(SYS_gettid));
      }
    }
    if (hit) {
      auto describe_arg = [&](size_t ai) -> std::string {
        if (ai >= arg_count) return "-";
        if (!method->IsStatic() && ai == 0) return "this";
        size_t pi = method->IsStatic() ? ai : ai - 1;
        if (pi >= method->param_types.size()) return "-";
        const std::string& pt = method->param_types[pi];
        char c = pt.empty() ? '\0' : pt[0];
        if (c != 'L' && c != '[') return "prim";
        ObjHeader* o = args[ai].ref;
        if (o == nullptr) return "null";
        if (pt == "Ljava/lang/Class;") {
          VClass* k = reinterpret_cast<VClass*>(o);
          char buf[512];
          std::snprintf(buf, sizeof(buf), "Class@%p(%s)%s", (void*)k,
                        k->descriptor.empty() ? "?" : k->descriptor.c_str(),
                        (k->vclass_magic == VClass::kMagic) ? "" : "?");
          return std::string(buf);
        }
        std::string r = o->klass != nullptr ? std::string(o->klass->descriptor) : std::string("?");
        if (r == "Ljava/lang/String;") r += "(" + GuestStringUtf8(o) + ")";
        return r;
      };
      const size_t dai1 = method->IsStatic() ? 0 : 1;
      const size_t dai2 = method->IsStatic() ? 1 : 2;
      __android_log_print(ANDROID_LOG_INFO, "NestVmRpc",
                          "call %s.%s argc=%zu a1=%s a2=%s tid=%d",
                          tdbg.c_str(), ndbg.c_str(), arg_count,
                          describe_arg(dai1).c_str(), describe_arg(dai2).c_str(),
                          (int)syscall(SYS_gettid));
    }
  }
#endif
  if (::nestvm::runtime::VerboseDiagnosticsEnabled() && t_guest_call_depth != nullptr &&
      *t_guest_call_depth >= 400 && *t_guest_call_depth < 430 && method != nullptr) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmRecur", "depth=%d decl=%s name=%s sig=%s",
                        *t_guest_call_depth,
                        method->declaring ? method->declaring->descriptor.c_str() : "(null)",
                        method->name.c_str(), method->return_type.c_str());
  }
  // 方法入口也是 GC 安全点（对齐 ART 解释器方法入口/回边 poll）：纯递归或
  // 长调用链没有回边，只在回边 poll 会让 GC STW 等满兜底超时后并发踩堆。
  // 快路径直接读已解析的 hot 结构 + 全局 atomic，仅 STW/挂起时才进慢路径。
  {
    VMState* st = context != nullptr ? context->state : &state;
    const bool suspended = st != nullptr && st->session_suspended.load(std::memory_order_relaxed);
    if (__builtin_expect(g_stw_requested.load(std::memory_order_relaxed) || suspended, 0)) {
      NestVmGuestSafepointPollIfNeeded();
    }
  }
  Value local_result{};
  if (result == nullptr) result = &local_result;
  result->l = 0;
  std::vector<Frame*>& frame_stack =
      context != nullptr ? context->frame_stack : state.frame_stack.Fallback();
  ObjHeader*& pending_exception =
      context != nullptr ? context->pending_exception
                         : state.pending_exception.Fallback();
  int local_cancel_delivered = 0;
  int* cancellation_delivered = context != nullptr
      ? &context->cancellation_delivered : &local_cancel_delivered;
  bool cancelled = context != nullptr
                       ? state.execution_cancel_requested.load(std::memory_order_relaxed)
                       : GuestExecutionCancelled();
  if (__builtin_expect(!cancelled, 1)) {
    *cancellation_delivered = 0;
  } else {
    // 以 ThreadDeath 作为收卷中止异常：沿 Java 帧栈正常分发，执行 finally /
    // monitor-exit / ReentrantLock.unlock 等清理，避免线程被硬截断后把锁留给
    // 其他线程（ART/JVM Thread.stop 语义，非进程级 SIGKILL 的近似）。
    // 每线程只投递一次（对照 JVM Thread.stop 语义）；若 guest 捕获
    // ThreadDeath 后仍继续调用方法，则静默中止调用链，避免每次调用都重新
    // 分配异常形成 GC 风暴/死循环。
    if (!*cancellation_delivered) {
      *cancellation_delivered = 1;
      ObjHeader*& pend = context != nullptr ? context->pending_exception
                                            : state.pending_exception.Fallback();
      if (pend == nullptr) {
        state.ThrowNew("Ljava/lang/ThreadDeath;", "VM shutdown");
      }
    }
    return false;
  }
  if (method == nullptr) {
    ThrowUnsupportedOperationException(state, "invoke null method");
    return false;
  }
  if (__builtin_expect(CheckStackGuard(state, context), 0)) return false;
  // 深递归硬护栏：fiber 边界判定在 JNI 调用密集路径上可能晚于宿主 Java
  // 线程栈上限（ART 直接 abort）。frame_stack 为多 GuestTask 共享，必须按
  // owner 统计"本任务"深度（全局深度会把并发任务的活跃帧叠加，误报 SOE——
  // 实测 re2j 正则编译链被误杀）。仅在高水位时做 O(n) 统计，常态零开销。
  if (frame_stack.size() > 400) {
    void* owner = frame_stack.back() != nullptr ? frame_stack.back()->owner
                                                      : nullptr;
    size_t task_depth = 0;
    for (Frame* fr : frame_stack) {
      if (fr != nullptr && fr->owner == owner) task_depth++;
    }
    if (task_depth > 2500) {
#if defined(__ANDROID__)
      static std::atomic<int> soe_logs{0};
      if (soe_logs.fetch_add(1, std::memory_order_relaxed) < 4) {
        int printed = 0;
        for (size_t i = frame_stack.size(); i > 0 && printed < 24; i--) {
          Frame* fr = frame_stack[i - 1];
          if (fr == nullptr || fr->owner != owner || fr->method == nullptr) continue;
          printed++;
        }
      }
#endif
      state.ThrowNew("Ljava/lang/StackOverflowError;", "guest task frame depth > 2500");
      return false;
    }
  }
#if defined(__ANDROID__)
  // 深递归归因：栈深每 +100 打一次最近 12 帧（重复方法链 = 自递归根因）。
  if (frame_stack.size() >= 200 && frame_stack.size() % 100 == 0) {
    static std::atomic<int> deep_logs{0};
    if (deep_logs.fetch_add(1, std::memory_order_relaxed) < 8) {
      const size_t total = frame_stack.size();
      for (size_t i = 0; i < 12 && i < total; i++) {
        Frame* f = frame_stack[total - 1 - i];
        if (f == nullptr || f->method == nullptr) continue;
      }
    }
  }
#endif
  if (GuestTraceEnabled() && method->declaring != nullptr &&
      GuestTraceMatches(method->declaring->descriptor)) {
#if defined(__ANDROID__)
    __android_log_print(ANDROID_LOG_INFO, "NestVmTrace",
                        "%s.%s argc=%zu a0=%d a1=%d a2=%d",
                        method->declaring->descriptor.c_str(), method->name.c_str(),
                        arg_count,
                        arg_count > 0 ? static_cast<int>(args[0].i) : -999999,
                        arg_count > 1 ? static_cast<int>(args[1].i) : -999999,
                        arg_count > 2 ? static_cast<int>(args[2].i) : -999999);
#endif
  }
  // JNI native 派发：RegisterNatives 的方法走当前 VMState 绑定的 JNI 派发器。
  if (method->BridgeFn() != nullptr) {
    auto fn = reinterpret_cast<BridgeMethodFn>(method->BridgeFn());
    VObject* bridge_self = nullptr;
    const Value* bridge_args = args;
    size_t bridge_arg_count = arg_count;
    if (!method->IsStatic()) {
      if (arg_count == 0 || args[0].ref == nullptr) {
        ThrowNullPointerException(state, "bridge receiver == null");
        return false;
      }
      bridge_self = reinterpret_cast<VObject*>(args[0].ref);
      bridge_args = args + 1;
      bridge_arg_count = arg_count - 1;
    }
    bool bridge_ok = true;
    Value bridge_result;
    {
      GuestNativeBlockScope native_block(context);
      bridge_result = fn(state, method, bridge_self, bridge_args,
                         bridge_arg_count, &bridge_ok);
    }
    if (!bridge_ok) return false;
    if (result != nullptr) *result = bridge_result;
    return true;
  }

  if (method->JniNativeFn() != nullptr) {
    NativeMethodDispatch dispatch = state.native_method_dispatch;
    if (dispatch == nullptr) {
      ThrowUnsupportedOperationException(state, "JNI native dispatcher not installed");
      return false;
    }
  }
  // Intrinsic 派发（M2，core/intrinsic.h 约定）：native_fn 非空走 IntrinsicFn 直调。
  // self 语义：实例方法 = args[0].ref（receiver），static = nullptr；args/n 不含 self。
  if (method->NativeFn() != nullptr) {
    IntrinsicFn fn = AsIntrinsic(method->NativeFn());
#if NESTVM_VIEW_DIAG
    // 取证：默认返回族（补桩 / 显式空实现）命中统计。首命中逐条记录，
    // 之后只按阈值打汇总，避免日志淹没。
    if (IsDefaultReturnIntrinsic(fn)) {
      const std::string key =
          (method->declaring != nullptr ? method->declaring->descriptor : std::string("?")) +
          "#" + method->name + "->" + method->return_type;
      const uint32_t hits = ViewDiagBump("stub:" + key);
      if (hits == 1) NESTVM_VIEW_LOG("stub-hit %s", key.c_str());
      if (hits == 500 || hits % 20000 == 0) {
        NESTVM_VIEW_LOG("stub-summary distinct=%zu hits=%u", ViewDiagDistinct(), hits);
      }
    }
#endif
    VObject* self = nullptr;
    const Value* params = args;
    size_t n = arg_count;
    if (!method->IsStatic()) {
      if (arg_count == 0 || args[0].ref == nullptr) {
        ThrowNullPointerException(state, "intrinsic receiver == null");
        return false;
      }
      self = reinterpret_cast<VObject*>(args[0].ref);
      params = args + 1;
      n = arg_count - 1;
    }
    bool ok = true;
    Value r;
    {
      GuestNativeBlockScope native_block(context);
      r = fn(state, self, params, n, &ok);
    }
    if (!ok) return false;
    // 返回值卫生（根因防御纵深；对照 vm_types.h NSDMI 注释）：
    //   窄型（Z B C S I F V）按 32 位语义清高半槽；J/D 全宽由 intrinsic 承诺；
    //   引用型过 IsHeapStart 校验——脏引用按 InternalError 诊断（带来源），
    //   不让联合体尾半槽垃圾流进 move-result-object/check-cast 解引用面。
    {
      char rt = method->return_type.empty() ? 'V' : method->return_type[0];
      switch (rt) {
        case 'Z':
        case 'B':
        case 'C':
        case 'S':
        case 'I':
        case 'F':
          r.l = static_cast<int64_t>(static_cast<uint32_t>(r.l));
          break;
        case 'V':
          r.l = 0;
          break;
        case 'J':
        case 'D':
          break;
        default: {  // L / [
#if NESTVM_STRICT_REF_CHECK
          if (r.ref != nullptr && state.heap != nullptr && !state.heap->IsHeapStart(r.ref)) {
            const void* owner = nullptr;
            size_t owner_off = 0;
            mem::Heap::PtrShape shape = state.heap->ClassifyPtr(r.ref, &owner, &owner_off);
            char dmsg[320];
            if (shape == mem::Heap::PtrShape::kHeapInterior) {
              std::snprintf(dmsg, sizeof(dmsg),
                            "dirty intrinsic result 0x%016llx from %s [shape=%s owner=0x%016llx +%zu]",
                            static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(r.ref)),
                            MethodSigStr(method).c_str(), PtrShapeName(shape),
                            static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(owner)),
                            owner_off);
            } else {
              std::snprintf(dmsg, sizeof(dmsg),
                            "dirty intrinsic result 0x%016llx from %s [shape=%s]",
                            static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(r.ref)),
                            MethodSigStr(method).c_str(), PtrShapeName(shape));
            }
            state.ThrowNew("Ljava/lang/InternalError;", dmsg);
            return false;
          }
#endif
          break;
        }
      }
    }
    *result = r;
    return true;
  }
  if (!method->HasCode()) {
    // 骨架方法：<init>/<clinit> 无码 = 空实现（builtin 构造器）
    if (method->name == "<init>" || method->name == "<clinit>") return true;
    // ART 语义（interpreter_common.cc / art_method.cc）：
    //   abstract 无实现 -> AbstractMethodError；
    //   native 未注册实现 -> UnsatisfiedLinkError("No implementation found for: ...")；
    //   其余无码骨架（VM 内建面缺口）-> UnsupportedOperationException 诊断。
    constexpr uint32_t kAccAbstract = 0x400;
    constexpr uint32_t kAccNative = 0x100;
    if ((method->access_flags & kAccAbstract) != 0) {
      state.ThrowNew("Ljava/lang/AbstractMethodError;", MethodSigStr(method));
      return false;
    }
    if ((method->access_flags & kAccNative) != 0) {
      // JNI 导出符号回落（art_jni_dlsym_lookup 等价）：未 RegisterNatives
      // 绑定的 native 经 trampoline 尝试 Java_* 导出符号解析+派发（未命中由
      // trampoline 抛 UnsatisfiedLinkError，诊断保真）；JNI 模块未装时直接抛。
      NativeMethodDispatch dispatch = state.native_method_dispatch;
      if (dispatch != nullptr) {
        GuestNativeBlockScope native_block(context);
        return dispatch(&state, method, args, arg_count, result);
      }
      state.ThrowNew("Ljava/lang/UnsatisfiedLinkError;",
                     "No implementation found for: " + MethodSigStr(method));
      return false;
    }
    ThrowUnsupportedOperationException(state, "no code: " + MethodSigStr(method));
    return false;
  }
  const dex::CodeItem* code = method->Code();
  if (JavaJitEnabled()) JavaJitOnInvoke(state, method);

  Frame frame;
  frame.method = method;
  frame.insns = code->insns;
  frame.dex_pc = 0;
  frame.caller = frame_stack.empty() ? nullptr : frame_stack.back();
  frame.owner = context != nullptr ? context->owner : CurrentGuestThreadHandle();
  // +1 个 payload 为返回值槽
  frame.regs.ResetUninitialized(2u * (code->registers_size + 1u));
  frame.regs.payload(code->registers_size) = 0;

  // 铺 ins 区：first_dest_reg = registers_size - inputs_size
  uint32_t ins_words = code->ins_size < code->registers_size ? code->ins_size : code->registers_size;
  uint32_t dest = code->registers_size - ins_words;
  size_t ai = 0;
  if (!method->IsStatic()) {
    // receiver 首参槽
    if (ai < arg_count && dest < code->registers_size) SetRef(frame, dest, args[ai].ref);
    ai += 1;
    dest += 1;
  }
  for (const auto& p : method->param_types) {
    if (ai >= arg_count || dest >= code->registers_size + 1) break;
    if (p == "J" || p == "D") {
      SetL(frame, dest, args[ai].l);
      dest += 2;
    } else if (p[0] == 'L' || p[0] == '[') {
      SetRef(frame, dest, args[ai].ref);
      dest += 1;
    } else {
      SetI(frame, dest, args[ai].i);
      dest += 1;
    }
    ai += 1;
  }

  if (!ExecuteFrameWithSlots(state, context, frame, frame_stack,
                             pending_exception)) {
    return false;
  }
  result->l = static_cast<int64_t>(GetP(frame, code->registers_size));
  return true;
}

__attribute__((always_inline)) inline VString* CachedString(const VMethod* method, uint32_t idx) {
  DexCache* dc = (method != nullptr && method->DexFile() != nullptr) ? method->DexFile()->dex_cache : nullptr;
  return dc != nullptr && idx < dc->strings.size()
             ? dc->strings.Load(idx)
             : nullptr;
}
__attribute__((always_inline)) inline VClass* CachedType(const VMethod* method, uint32_t idx) {
  DexCache* dc = (method != nullptr && method->DexFile() != nullptr) ? method->DexFile()->dex_cache : nullptr;
  return dc != nullptr && idx < dc->types.size()
             ? dc->types.Load(idx)
             : nullptr;
}
__attribute__((always_inline)) inline VField* CachedField(const VMethod* method, uint32_t idx) {
  DexCache* dc = (method != nullptr && method->DexFile() != nullptr) ? method->DexFile()->dex_cache : nullptr;
  return dc != nullptr && idx < dc->fields.size()
             ? dc->fields.Load(idx)
             : nullptr;
}
__attribute__((always_inline)) inline VMethod* CachedMethod(const VMethod* method, uint32_t idx) {
  DexCache* dc = (method != nullptr && method->DexFile() != nullptr) ? method->DexFile()->dex_cache : nullptr;
  return dc != nullptr && idx < dc->methods.size()
             ? dc->methods.Load(idx)
             : nullptr;
}


// 单独抽出 invoke 族指令语义：解释器 switch 与 Java JIT 的 invoke helper 共用，
// 避免两处派发/参数铺陈/异常语义分叉。ins 指向当前 DEX 指令（ins[0] 已含 op）。
bool ExecuteInvokeOpcode(VMState& state, ExecutionContext* context, Frame& frame,
                         uint32_t pc, uint32_t op, const uint16_t* ins,
                         Value* result, ObjHeader*& pending_exception) {
  const VMethod* method = frame.method;
  bool is_range = op >= dex::kInvokeVirtualRange;
  CallSite cs = is_range ? DecodeCallSite3rc(ins) : DecodeCallSite35c(ins);
  InvokeKind kind;
  if (op == dex::kInvokeVirtual || op == dex::kInvokeVirtualRange) {
    kind = InvokeKind::kVirtual;
  } else if (op == dex::kInvokeSuper || op == dex::kInvokeSuperRange) {
    kind = InvokeKind::kSuper;
  } else if (op == dex::kInvokeDirect || op == dex::kInvokeDirectRange) {
    kind = InvokeKind::kDirect;
  } else if (op == dex::kInvokeStatic || op == dex::kInvokeStaticRange) {
    kind = InvokeKind::kStatic;
  } else {
    kind = InvokeKind::kInterface;
  }
  VMethod* resolved = CachedMethod(method, cs.idx);
  if (resolved == nullptr && state.linker != nullptr && method->DexFile() != nullptr) {
    resolved = state.linker->ResolveMethod(method->DexFile(), cs.idx, &state);
  }
  if (resolved == nullptr && state.linker != nullptr && method->DexFile() != nullptr) {
    // marker 形回落：d8 把 MethodHandle.invokeBasic/linkTo* 调用点脱糖为
    // 【精确 proto method id 的常规 invoke】（非 invoke-polymorphic opcode；
    // VarHandle accessor 才走 opcode 形）。method id 的 proto 即调用点 proto，
    // 按名回落到 DoPolymorphicCall（java.lang.invoke 三类上的未解析调用）。
    const dex::MethodId& rmid = method->DexFile()->GetMethodId(cs.idx);
    std::string rdecl(method->DexFile()->GetTypeDescriptor(rmid.class_idx));
    if (rdecl == "Ljava/lang/invoke/MethodHandle;" ||
        rdecl == "Ljava/lang/invoke/MethodHandleNatives;" ||
        rdecl == "Ljava/lang/invoke/VarHandle;") {
      Value call_result{};
      if (!DoPolymorphicCall(state, frame, cs, rmid.proto_idx, &call_result)) return false;
      *result = call_result;
      return true;
    }
  }
  if (resolved == nullptr) {
    // ART 诊断语义（art_method.cc / interpreter_common）：区分【声明类解析/定义失败】
    // 与【类在但方法缺失】——前者 NoClassDefFoundError（类级失败），后者
    // NoSuchMethodError。此前一律报 NoSuchMethodError 会把类定义/链接失败误诊为方法缺失
    // （如 Math.<clinit> 依赖缺失导致类无法初始化的上游、DefineClass 中途失败留残骸）。
    if (state.linker != nullptr && method->DexFile() != nullptr) {
      const dex::MethodId& rmid = method->DexFile()->GetMethodId(cs.idx);
      VClass* rdecl = state.linker->ResolveType(method->DexFile(), rmid.class_idx);
      if (rdecl == nullptr) {
        state.ThrowNew("Ljava/lang/NoClassDefFoundError;",
                       TypeRefStr(method->DexFile(), rmid.class_idx) +
                           " (define/link failed: " + state.linker->last_error() + ")");
      } else {
        state.ThrowNew("Ljava/lang/NoSuchMethodError;",
                       MethodRefStr(method->DexFile(), cs.idx));
      }
    } else {
      state.ThrowNew("Ljava/lang/NoSuchMethodError;", MethodRefStr(method->DexFile(), cs.idx));
    }
    return false;
  }
  if (kind == InvokeKind::kStatic && !EnsureClassInitialized(state, resolved->declaring)) {
    return false;
  }
  Value call_result{};
  if (!DoCall(state, context, frame, resolved, kind, cs, &call_result, pending_exception)) {
    // 异常驱动控制流：DoCall 失败必须挂 pending exception（否则本 pc 无前进
    // 无限重试——intrinsic 裸 *ok=false 挂死根因防御）。无异常按内部错误兜底。
    // 收卷时 InvokeMethodWithContext 挂 ThreadDeath，同样走这里分发到
    // 当前帧的 catch/finally（不能直接 return false 跳过 finally）。
    if (pending_exception == nullptr) {
      if (GuestExecutionCancelled()) return false;
      state.ThrowNew("Ljava/lang/InternalError;",
                     "call failed without exception: " + MethodSigStr(resolved));
    }
    return false;
  }
  *result = call_result;
  (void)pc;
  return true;
}


// ---- 字段指令快路径辅助 ----
inline __attribute__((noinline)) VField* ResolveFieldSlow(VMState& state,
                                                          const VMethod* method,
                                                          uint32_t idx) {
  if (method == nullptr || method->DexFile() == nullptr) {
    __android_log_print(ANDROID_LOG_ERROR, "NestVmFieldDbg",
                        "dex-null method=%s decl=%s decl_ptr=%p dex=%p defidx=%d",
                        method ? method->name.c_str() : "(null)",
                        method && method->declaring ? method->declaring->descriptor.c_str() : "(null)",
                        method && method->declaring ? (void*)method->declaring : nullptr,
                        method && method->declaring ? (void*)method->declaring->dex_file : nullptr,
                        method && method->declaring ? method->declaring->class_def_idx : -1);
  }
  VField* f = (state.linker != nullptr && method != nullptr && method->DexFile() != nullptr)
                  ? state.linker->ResolveField(method->DexFile(), idx)
                  : nullptr;
  if (f == nullptr) {
    state.ThrowNew("Ljava/lang/NoSuchFieldError;",
                   FieldRefStr(method != nullptr ? method->DexFile() : nullptr, idx));
  }
  return f;
}
inline __attribute__((noinline)) void ThrowFieldNull(VMState& state, VField* f, bool is_get) {
  std::string npe = is_get ? "iget on null: " : "iput on null: ";
  if (f->declaring != nullptr) npe += f->declaring->descriptor;
  npe += "->" + f->name + " " + f->type_descriptor;
  ThrowNullPointerException(state, npe);
}
inline __attribute__((noinline)) bool ExecuteFieldSlow(VMState& state, Frame& frame, VField* f,
                                                       ObjHeader* obj, uint32_t vreg, bool is_get,
                                                       Narrow n) {
  uint8_t* slot_ptr = static_cast<VObject*>(obj)->field_data() + f->offset;
  if (is_get) {
    SetP(frame, vreg, NarrowRead(n, LoadSlotVolatile(slot_ptr)));
  } else {
    StoreSlotVolatile(slot_ptr, NarrowWrite(n, GetP(frame, vreg)));
  }
  return true;
}

static const bool g_mcur_dbg = [] {
  char v[PROP_VALUE_MAX] = {0};
  return __system_property_get("debug.nestvm.mcurdbg", v) > 0 && v[0] == '1';
}();

#define NESTVM_IGET_CASE(OPC, NARROW)                                                     \
  case dex::OPC: {                                                                      \
    VField* f = CachedField(method, ins[1]);                                           \
    if (__builtin_expect(f == nullptr, 0)) {                                           \
      f = ResolveFieldSlow(state, method, ins[1]);                                     \
      if (f == nullptr) continue;                                                      \
    }                                                                                  \
    ObjHeader* obj = GetRef(frame, b4);                                                \
    if (__builtin_expect(obj == nullptr, 0)) {                                         \
      ThrowFieldNull(state, f, true);                                                  \
      continue;                                                                        \
    }                                                                                  \
    if (__builtin_expect(reinterpret_cast<uintptr_t>(obj) < 0x10000u, 0)) {            \
      __android_log_print(ANDROID_LOG_ERROR, "NestVmBadRef",                           \
                          "iget bad obj=%p method=%s.%s field=%s pc=%u",               \
                          (void*)obj,                                                  \
                          frame.method && frame.method->declaring                       \
                              ? frame.method->declaring->descriptor.c_str() : "?",       \
                          frame.method ? frame.method->name.c_str() : "?",              \
                          f ? f->name.c_str() : "?", frame.dex_pc);                     \
      ThrowNullPointerException(state, "iget invalid receiver");                        \
      continue;                                                                        \
    }                                                                                  \
    if (__builtin_expect((f->access_flags & 0x40u) != 0, 0)) {                         \
      if (!ExecuteFieldSlow(state, frame, f, obj, a4, true, Narrow::NARROW)) continue; \
      break;                                                                           \
    }                                                                                  \
    uint8_t* slot_ptr = static_cast<VObject*>(obj)->field_data() + f->offset;           \
    uint64_t loaded = NarrowRead(Narrow::NARROW, LoadSlot(slot_ptr));                   \
    if (__builtin_expect(g_mcur_dbg && f->name == "mCurTransaction", 0)) {              \
      __android_log_print(ANDROID_LOG_ERROR, "NestVmMcurDbg",                           \
                          "iget obj=%p off=%u val=%p pc=%u method=%s.%s",               \
                          (void*)obj, f->offset, (void*)(uintptr_t)loaded, frame.dex_pc, \
                          frame.method && frame.method->declaring                       \
                              ? frame.method->declaring->descriptor.c_str() : "?",       \
                          frame.method ? frame.method->name.c_str() : "?");              \
    }                                                                                  \
    SetP(frame, a4, loaded);                                                            \
    break;                                                                             \
  }

#define NESTVM_IPUT_CASE(OPC, NARROW)                                                     \
  case dex::OPC: {                                                                      \
    VField* f = CachedField(method, ins[1]);                                           \
    if (__builtin_expect(f == nullptr, 0)) {                                           \
      f = ResolveFieldSlow(state, method, ins[1]);                                     \
      if (f == nullptr) continue;                                                      \
    }                                                                                  \
    ObjHeader* obj = GetRef(frame, b4);                                                \
    if (__builtin_expect(obj == nullptr, 0)) {                                         \
      ThrowFieldNull(state, f, false);                                                 \
      continue;                                                                        \
    }                                                                                  \
    if (__builtin_expect(reinterpret_cast<uintptr_t>(obj) < 0x10000u, 0)) {            \
      __android_log_print(ANDROID_LOG_ERROR, "NestVmBadRef",                           \
                          "iput bad obj=%p method=%s field=%s pc=%u",                  \
                          (void*)obj,                                                  \
                          frame.method ? frame.method->name.c_str() : "?",              \
                          f ? f->name.c_str() : "?", frame.dex_pc);                     \
      ThrowNullPointerException(state, "iput invalid receiver");                        \
      continue;                                                                        \
    }                                                                                  \
    if (__builtin_expect((f->access_flags & 0x40u) != 0, 0)) {                         \
      if (!ExecuteFieldSlow(state, frame, f, obj, a4, false, Narrow::NARROW)) continue; \
      break;                                                                           \
    }                                                                                  \
    uint8_t* slot_ptr = static_cast<VObject*>(obj)->field_data() + f->offset;           \
    uint64_t wval = NarrowWrite(Narrow::NARROW, GetP(frame, a4));                       \
    if (__builtin_expect(g_mcur_dbg && f->name == "mCurTransaction", 0)) {              \
      __android_log_print(ANDROID_LOG_ERROR, "NestVmMcurDbg",                           \
                          "iput obj=%p off=%u val=%p old=%p pc=%u method=%s.%s",        \
                          (void*)obj, f->offset, (void*)(uintptr_t)wval,                \
                          (void*)(uintptr_t)LoadSlot(slot_ptr), frame.dex_pc,           \
                          frame.method && frame.method->declaring                       \
                              ? frame.method->declaring->descriptor.c_str() : "?",       \
                          frame.method ? frame.method->name.c_str() : "?");              \
    }                                                                                  \
    StoreSlot(slot_ptr, wval);                                                          \
    break;                                                                             \
  }

#define NESTVM_AGET_CASE(OPC, NARROW)                                                     \
  case dex::OPC: {                                                                      \
    uint32_t idx_reg = ins[1] >> 8;                                                    \
    uint32_t arr_reg = ins[1] & 0xffu;                                                 \
    ObjHeader* obj = GetRef(frame, arr_reg);                                           \
    if (__builtin_expect(obj == nullptr, 0)) {                                         \
      ThrowNullPointerException(state, "aget on null array");                          \
      continue;                                                                        \
    }                                                                                  \
    VArray* arr = static_cast<VArray*>(obj);                                           \
    int32_t idx = GetI(frame, idx_reg);                                                \
    if (__builtin_expect(arr->elem_size > 8, 0)) {                                     \
      VClass* kc = obj->klass;                                                         \
      __android_log_print(ANDROID_LOG_ERROR, "NestVmBadArray",                          \
                          "aget op=%d ptr=%p klass=%p desc=%s len=%d es=%u idx=%d "    \
                          "pc=%u method=%s.%s",                                        \
                          static_cast<int>(op), static_cast<void*>(arr),               \
                          static_cast<void*>(kc),                                      \
                          kc != nullptr ? kc->descriptor.c_str() : "(null)",           \
                          arr->length, static_cast<unsigned>(arr->elem_size), idx,     \
                          frame.dex_pc,                                                \
                          frame.method && frame.method->declaring                      \
                              ? frame.method->declaring->descriptor.c_str() : "(?)",   \
                          frame.method ? frame.method->name.c_str() : "(?)");          \
      ThrowArrayIndexOutOfBoundsException(state, idx, arr->length);                    \
      continue;                                                                        \
    }                                                                                  \
    if (__builtin_expect(static_cast<uint32_t>(idx) >=                                 \
                             static_cast<uint32_t>(arr->length), 0)) {                 \
      ThrowArrayIndexOutOfBoundsException(state, idx, arr->length);                    \
      continue;                                                                        \
    }                                                                                  \
    SetP(frame, aa, NarrowRead(Narrow::NARROW, arr->load_raw(idx)));                    \
    break;                                                                             \
  }

#define NESTVM_APUT_CASE(OPC, NARROW)                                                     \
  case dex::OPC: {                                                                      \
    uint32_t idx_reg = ins[1] >> 8;                                                    \
    uint32_t arr_reg = ins[1] & 0xffu;                                                 \
    ObjHeader* obj = GetRef(frame, arr_reg);                                           \
    if (__builtin_expect(obj == nullptr, 0)) {                                         \
      ThrowNullPointerException(state, "aput on null array");                          \
      continue;                                                                        \
    }                                                                                  \
    VArray* arr = static_cast<VArray*>(obj);                                           \
    int32_t idx = GetI(frame, idx_reg);                                                \
    if (__builtin_expect(static_cast<uint32_t>(idx) >=                                 \
                             static_cast<uint32_t>(arr->length), 0)) {                 \
      ThrowArrayIndexOutOfBoundsException(state, idx, arr->length);                    \
      continue;                                                                        \
    }                                                                                  \
    arr->store_raw(idx, NarrowWrite(Narrow::NARROW, GetP(frame, aa)));                  \
    break;                                                                             \
  }

bool ExecuteFrame(VMState& state, Frame& frame) {
  ExecutionContext* context = CurrentExecutionContext();
  std::vector<Frame*>& frame_stack =
      context != nullptr ? context->frame_stack : state.frame_stack.Fallback();
  ObjHeader*& pending_exception =
      context != nullptr ? context->pending_exception
                         : state.pending_exception.Fallback();
  return ExecuteFrameWithSlots(state, context, frame, frame_stack,
                               pending_exception);
}

namespace {
inline __attribute__((always_inline)) bool CancelOrYield(VMState& state) {
  if (__builtin_expect(state.execution_cancel_requested.load(std::memory_order_relaxed) ||
                           state.session_stop_requested.load(std::memory_order_relaxed),
                       0)) {
    // 回边上不抛异步异常：javac 生成的 synchronized/finally 表在
    // monitor-exit 之后到回边之间仍属于 catch-all 覆盖，若在此处抛异常会
    // 让处理器再次执行 monitor-exit（重复释放）形成异常自循环（JVM
    // Thread.stop 的经典缺陷）。回边只返回 false 退出当前帧；需要沿 Java
    // 栈执行 finally 的取消点放在方法调用入口（ThreadDeath）。
    return false;
  }
  if (__builtin_expect(g_stw_requested.load(std::memory_order_relaxed) ||
                           state.session_suspended.load(std::memory_order_relaxed),
                       0)) {
    GuestSafepointPoll();
    if (__builtin_expect(state.execution_cancel_requested.load(std::memory_order_relaxed) ||
                             state.session_stop_requested.load(std::memory_order_relaxed),
                         0)) {
      return false;
    }
  }
  return true;
}
}  // namespace

bool ExecuteFrameWithSlots(VMState& state, ExecutionContext* context,
                           Frame& frame, std::vector<Frame*>& frame_stack,
                           ObjHeader*& pending_exception) {
  const VMethod* method = frame.method;
  const dex::CodeItem* code = method->Code();
  const uint32_t nregs = code->registers_size;
  if (frame.regs.size() < 2u * (nregs + 1u)) frame.regs.resize(2u * (nregs + 1u), 0u);
  const uint16_t* insns = code->insns;
  const uint32_t insns_size = code->insns_size;
  const uint32_t return_slot = nregs;
  frame.regs.payload(return_slot) = 0;

  Value pending_result{};  // invoke/filled-new-array 结果，move-result* 读取
  ObjHeader* delivered = nullptr;  // handler 入口待 move-exception 取走的异常
  bool have_delivered = false;

  // 解释器每条指令都会检查 pending_exception，原实现通过
  // pending_exception / frame_stack 代理每次读 thread_local；在库被
  // dlopen 的场景下动态 TLS resolver 成本很高。进入帧时解析一次槽引用，
  // 帧内直接使用（与 pending_exception 指向同一槽）。

  struct InterpreterDepthGuard {
    ExecutionContext* context;
    explicit InterpreterDepthGuard(ExecutionContext* c) : context(c) {
      if (context == nullptr) return;
      // 热点路径：嵌套 Java 帧只需维护执行线程私有的 nesting，不再每帧做
      // 两次原子 RMW；外层进入/退出时才更新 GC 可见的 interpreter_depth。
      if (context->interpreter_nesting++ == 0) {
        context->interpreter_depth.fetch_add(1, std::memory_order_relaxed);
      }
    }
    ~InterpreterDepthGuard() {
      if (context == nullptr) return;
      if (--context->interpreter_nesting != 0) return;
      const int prev =
          context->interpreter_depth.fetch_sub(1, std::memory_order_release);
      if (__builtin_expect(prev <= 1, 0)) {
        context->interpreter_depth.store(0, std::memory_order_release);
        NotifyGuestSafepointAfterInterpreterExit(context);
      }
    }
  } depth_guard{context};
  // 从 JNI/原生回调重入解释器：本线程重新开始执行 guest 字节码，必须让 GC
  // STW 等待本线程到达安全点；返回 native 时恢复进入前的 blocked 状态。
  // 常规 Java→Java 调用 prev=false，只做一次 relaxed load，避免每个 Java
  // 方法调用都执行原子 exchange/store。
  struct BlockedStateGuard {
    ExecutionContext* context;
    bool prev;
    explicit BlockedStateGuard(ExecutionContext* c) : context(c), prev(false) {
      if (context != nullptr) {
        prev = context->blocked_at_safepoint.load(std::memory_order_relaxed);
        if (__builtin_expect(prev, 0)) {
          context->blocked_at_safepoint.store(false, std::memory_order_release);
          ClearGcRegisters(context);
        }
      }
    }
    ~BlockedStateGuard() {
      if (context != nullptr && __builtin_expect(prev, 0)) {
        SaveGcRegisters(context);
        context->blocked_at_safepoint.store(true, std::memory_order_release);
      }
    }
  } blocked_guard{context};

  frame_stack.push_back(&frame);
  // M4.4：frame_stack 为多 GuestTask 共享的活跃帧集（GC root / 抛点栈快照）。
  // fiber 换出使各 task 的 push/pop 跨 task 交错，pop_back 会误摘他人帧
  // （悬挂指针 -> CaptureThrowBacktrace 解引用 SIGSEGV）：完成时按身份摘除
  // 自己的帧（frame 地址在其 ExecuteFrame 生存期内唯一）。
  const bool sampling_frames =
      context != nullptr &&
      g_guest_stack_sampler_on.load(std::memory_order_relaxed);
  if (sampling_frames) {
    uint32_t sd = context->sample_depth.load(std::memory_order_relaxed);
    if (sd < ExecutionContext::kSampleStackMax) {
      context->sample_methods[sd].store(method, std::memory_order_relaxed);
    }
    context->sample_depth.store(sd + 1, std::memory_order_release);
  }
  struct PopGuard {
    std::vector<Frame*>* stack;
    Frame* self;
    ExecutionContext* context = nullptr;
    bool sampling = false;
    ~PopGuard() {
      if (context != nullptr && sampling) {
        uint32_t sd = context->sample_depth.load(std::memory_order_relaxed);
        if (sd > 0) context->sample_depth.store(sd - 1, std::memory_order_release);
      }
      // 常态 LIFO：本帧就是栈顶，O(1) 摘除；仅协程跨 task 交错时线性查找。
      if (!stack->empty() && stack->back() == self) {
        stack->pop_back();
        return;
      }
      for (auto it = stack->rbegin(); it != stack->rend(); ++it) {
        if (*it == self) {
          stack->erase(std::next(it).base());
          return;
        }
      }
    }
  } guard{&frame_stack, &frame, context, sampling_frames};

  if (void* jit_entry = method->JitEntry()) {
    const JitRunResult jr = JavaJitRun(state, context, frame, jit_entry);
    if (jr == JitRunResult::kReturned) return true;
    if (jr == JitRunResult::kAborted) return false;
    // kBailToInterpreter：frame.dex_pc 已指向需要解释器接手的指令。
    // JIT 内 invoke helper 的成功结果写在 return_slot；若紧随其后的
    // move-result 之前发生 bailout，解释器本地 pending_result 需要从该槽
    // 恢复（普通入口该槽为 0，不改变纯解释路径语义）。
    pending_result.l = static_cast<int64_t>(frame.regs.payload(return_slot));
  }

  for (;;) {
    // 异常停步：当前 frame 查 handler；未命中 unwind 递交 caller
    if (pending_exception != nullptr) {
      // 裸兜底异常升级（docs 12 章 22.10）：堆耗尽归因的裸对象换预分配真
      // OutOfMemoryError——catch(OutOfMemoryError) 可命中（不可改抛点兜底）。
      UpgradeBareOomIfExhausted(state);
      uint32_t handler_pc = 0;
      if (FindCatchBlock(state, frame, frame.dex_pc, &handler_pc)) {
        ObjHeader* ex = pending_exception;
        if (__builtin_expect(g_mcur_dbg && frame.method && frame.method->name == "finishUpdate", 0)) {
          std::string desc = ex->klass != nullptr ? ex->klass->descriptor : "?";
          std::string msg;
          for (VClass* k = ex->klass; k != nullptr && msg.empty(); k = k->super_class) {
            for (auto& f : k->instance_fields) {
              if (f.name == "detailMessage") {
                ObjHeader* m = nullptr;
                std::memcpy(&m, reinterpret_cast<VObject*>(ex)->field_data() + f.offset, sizeof(m));
                if (m != nullptr) msg = static_cast<VString*>(m)->ToModifiedUtf8();
                break;
              }
            }
          }
          __android_log_print(ANDROID_LOG_ERROR, "NestVmMcurDbg", "caught ex=%s: %s at pc=%u",
                              desc.c_str(), msg.c_str(), frame.dex_pc);
        }
        pending_exception = nullptr;
        frame.dex_pc = handler_pc;
        if (handler_pc < insns_size && (insns[handler_pc] & 0xffu) == dex::kMoveException) {
          delivered = ex;
          have_delivered = true;
        }
        // 否则 has_no_move_exception：异常丢弃（对照 FindCatchBlock 语义）
        continue;
      }
      return false;
    }
    if (frame.dex_pc >= insns_size) return true;  // 防御：非法落出

    const uint32_t pc = frame.dex_pc;
    if (__builtin_expect(g_mcur_dbg && frame.method && frame.method->name == "finishUpdate", 0)) {
      __android_log_print(ANDROID_LOG_ERROR, "NestVmMcurDbg", "step pc=%u word=%04x", pc,
                          static_cast<unsigned>(insns[pc]));
    }
    const uint16_t* ins = insns + pc;
    const uint32_t u0 = ins[0];
    const uint8_t op = static_cast<uint8_t>(u0 & 0xffu);
    const uint32_t insn_width =
        op == dex::kNop ? dex::InsnWidth(ins) : dex::kInsnWidthTable[op];
    const uint32_t next_pc = pc + insn_width;
    const uint32_t aa = (u0 >> 8) & 0xffu;
    const uint32_t a4 = (u0 >> 8) & 0xfu;
    const uint32_t b4 = (u0 >> 12) & 0xfu;

    switch (op) {
      // ---- 0x00 nop ----
      case dex::kNop:
        break;

      // ---- move 族 ----
      case dex::kMove:
        SetP(frame, a4, GetP(frame, b4));
        break;
      case dex::kMoveFrom16:
        SetP(frame, aa, GetP(frame, ins[1]));
        break;
      case dex::kMove16:
        SetP(frame, ins[1], GetP(frame, ins[2]));
        break;
      case dex::kMoveWide:
        // wide 值整体落 P(a4)，镜像 P(a4+1) 同步（不再拷源镜像：源镜像可能
        // 是未同步的陈旧半槽——脏 vreg 传播源之一）
        SetWideP(frame, a4, GetP(frame, b4));
        break;
      case dex::kMoveWideFrom16:
        SetWideP(frame, aa, GetP(frame, ins[1]));
        break;
      case dex::kMoveWide16:
        SetWideP(frame, ins[1], GetP(frame, ins[2]));
        break;
      case dex::kMoveObject:
        SetRef(frame, a4, GetRef(frame, b4));
        break;
      case dex::kMoveObjectFrom16:
        SetRef(frame, aa, GetRef(frame, ins[1]));
        break;
      case dex::kMoveObject16:
        SetRef(frame, ins[1], GetRef(frame, ins[2]));
        break;

      // ---- move-result / move-exception ----
      case dex::kMoveResult:
        SetP(frame, aa, static_cast<uint32_t>(pending_result.l));
        break;
      case dex::kMoveResultWide:
        SetWideP(frame, aa, static_cast<uint64_t>(pending_result.l));
        break;
      case dex::kMoveResultObject:
        SetP(frame, aa, static_cast<uint64_t>(pending_result.l));
        break;
      case dex::kMoveException: {
        if (have_delivered) {
          SetRef(frame, aa, delivered);
          delivered = nullptr;
          have_delivered = false;
        } else if (pending_exception != nullptr) {
          SetRef(frame, aa, pending_exception);
          pending_exception = nullptr;
        } else {
          SetRef(frame, aa, nullptr);
        }
        break;
      }

      // ---- return 族 ----
      case dex::kReturnVoid:
        SetP(frame, return_slot, 0);
        return true;
      case dex::kReturn: {
        uint32_t retv = static_cast<uint32_t>(GetI(frame, aa));
        SetP(frame, return_slot, retv);
        return true;
      }
      case dex::kReturnWide:
        SetP(frame, return_slot, GetP(frame, aa));
        return true;
      case dex::kReturnObject:
        SetP(frame, return_slot, GetP(frame, aa));
        return true;

      // ---- const 族 ----
      case dex::kConst4:
        SetI(frame, a4, Sgn4(b4));
        break;
      case dex::kConst16:
        SetI(frame, aa, Sgn16(ins[1]));
        break;
      case dex::kConst:
        SetI(frame, aa, static_cast<int32_t>(ins[1] | (ins[2] << 16)));
        break;
      case dex::kConstHigh16:
        SetI(frame, aa, static_cast<int32_t>(ins[1] << 16));
        break;
      case dex::kConstWide16:
        SetL(frame, aa, Sgn16(ins[1]));
        break;
      case dex::kConstWide32:
        SetL(frame, aa, static_cast<int64_t>(static_cast<int32_t>(ins[1] | (ins[2] << 16))));
        break;
      case dex::kConstWide:
        SetWideP(frame, aa, static_cast<uint64_t>(ins[1]) | (static_cast<uint64_t>(ins[2]) << 16) |
                                (static_cast<uint64_t>(ins[3]) << 32) |
                                (static_cast<uint64_t>(ins[4]) << 48));
        break;
      case dex::kConstWideHigh16:
        SetL(frame, aa, static_cast<int64_t>(static_cast<uint64_t>(ins[1]) << 48));
        break;
      case dex::kConstString: {
        VString* s = CachedString(method, ins[1]);
        if (s == nullptr && state.linker != nullptr && method->DexFile() != nullptr) {
          s = state.linker->ResolveString(method->DexFile(), ins[1]);
        }
        if (s == nullptr) {
          ThrowOOM(state, "const-string resolve failed");
          continue;
        }
        SetRef(frame, aa, reinterpret_cast<ObjHeader*>(s));
        break;
      }
      case dex::kConstStringJumbo: {
        uint32_t idx = ins[1] | (ins[2] << 16);
        VString* s = CachedString(method, idx);
        if (s == nullptr && state.linker != nullptr && method->DexFile() != nullptr) {
          s = state.linker->ResolveString(method->DexFile(), idx);
        }
        if (s == nullptr) {
          ThrowOOM(state, "const-string/jumbo resolve failed");
          continue;
        }
        SetRef(frame, aa, reinterpret_cast<ObjHeader*>(s));
        break;
      }
      case dex::kConstClass: {
        VClass* k = CachedType(method, ins[1]);
        bool kc_cached = (k != nullptr);
        if (k == nullptr && state.linker != nullptr && method->DexFile() != nullptr) {
          k = state.linker->ResolveType(method->DexFile(), ins[1], &state);
        }
#if defined(__ANDROID__)
        if (method->DexFile() != nullptr) {
          std::string kd(method->DexFile()->GetTypeDescriptor(ins[1]));
          if (kd.find("reactnative/k0") != std::string::npos) {
            __android_log_print(ANDROID_LOG_INFO, "NestVmK0Dbg",
                "const-class %s desc=%s cached=%d k=%p kdesc=%s pending=%d",
                method->name.c_str(), kd.c_str(), (int)kc_cached, (void*)k,
                k ? k->descriptor.c_str() : "-", (int)(pending_exception != nullptr));
          }
        }
#endif
        if (k == nullptr) {
          ThrowTypeResolveError(state, method->DexFile(), ins[1]);
          continue;
        }
        // 基元 Class 字面量（如 Integer.TYPE = int.class）：PrimitiveClass 建出来时
        // 没有类镜像槽，引用检查会把它当脏引用清成 null。补挂 java.lang.Class。
        if (k->klass == nullptr && state.linker != nullptr) {
          k->klass = state.linker->FindClass("Ljava/lang/Class;");
        }
        SetRef(frame, aa, reinterpret_cast<ObjHeader*>(k));
        break;
      }

      // ---- monitor（M4.4：重入计数 + owner/等待队列侧表；争用协程挂起）----
      case dex::kMonitorEnter: {
        ObjHeader* obj = GetRef(frame, aa);
        if (obj == nullptr) {
          ThrowNullPointerException(state, "monitor-enter on null");
          continue;
        }
        if (!CheckRef(state, frame, obj, aa, "monitor-enter")) continue;
        MonitorEnterImpl(state, obj);
        if (pending_exception != nullptr) continue;
        break;
      }
      case dex::kMonitorExit: {
        ObjHeader* obj = GetRef(frame, aa);
        if (obj == nullptr) {
          ThrowNullPointerException(state, "monitor-exit on null");
          continue;
        }
        if (!CheckRef(state, frame, obj, aa, "monitor-exit")) continue;
        if (!MonitorExitImpl(state, obj)) continue;
        break;
      }

      // ---- 类型检查 ----
      case dex::kCheckCast: {
        ObjHeader* obj = GetRef(frame, aa);
        if (obj == nullptr) break;  // null 通过
        if (!CheckRef(state, frame, obj, aa, "check-cast")) continue;  // 脏引用防御
        VClass* target = CachedType(method, ins[1]);
        if (target == nullptr && state.linker != nullptr && method->DexFile() != nullptr) {
          target = state.linker->ResolveType(method->DexFile(), ins[1], &state);
        }
        if (target == nullptr) {
          ThrowTypeResolveError(state, method->DexFile(), ins[1]);
          continue;
        }
        // 镜像面（M4.3 约定：klass 槽未挂 class_class 的类镜像——VClass 自身即
        // 对象）：check-cast 对镜像按 java.lang.Class 实例判定（对照 DoCall 虚调用
        // 回落面）。dex 定义类的镜像 klass 槽未由 DefineClass 填充（存量缺口，
        // class_linker 侧后置），java.lang.invoke 家族消费面（Class 参数 check-cast）
        // 在此兜底。
        VClass* obj_klass = obj->klass;
        bool mirror = false;
        if (obj_klass == nullptr && state.linker != nullptr) {
          VClass* class_class = state.linker->FindClass("Ljava/lang/Class;");
          mirror = class_class != nullptr &&
                   (target == class_class || target->descriptor == "Ljava/lang/Object;");
          obj_klass = class_class;
        }
        if (!mirror && (obj_klass == nullptr || !target->IsAssignableFrom(obj_klass))) {
          std::string from = obj_klass != nullptr ? obj_klass->descriptor : "null";
          ThrowClassCastException(state, from, target->descriptor);
          continue;
        }
        break;
      }
      case dex::kInstanceOf: {
        ObjHeader* obj = GetRef(frame, b4);
        if (obj != nullptr && !CheckRef(state, frame, obj, b4, "instance-of")) continue;
        VClass* target = CachedType(method, ins[1]);
        if (target == nullptr && state.linker != nullptr && method->DexFile() != nullptr) {
          target = state.linker->ResolveType(method->DexFile(), ins[1], &state);
        }
        if (target == nullptr) {
          ThrowTypeResolveError(state, method->DexFile(), ins[1]);
          continue;
        }
        bool inst = false;
        VClass* obj_klass = nullptr;
        if (obj != nullptr) {
          obj_klass = obj->klass;
          if (obj_klass == nullptr && state.linker != nullptr) {
            VClass* class_class = state.linker->FindClass("Ljava/lang/Class;");
            inst = class_class != nullptr &&
                   (target == class_class || target->descriptor == "Ljava/lang/Object;");
          } else {
            inst = obj_klass != nullptr && target->IsAssignableFrom(obj_klass);
          }
        }
        SetI(frame, a4, inst ? 1 : 0);
        break;
      }
      case dex::kArrayLength: {
        ObjHeader* obj = GetRef(frame, b4);
        if (obj == nullptr) {
          ThrowNullPointerException(state, "array-length on null");
          continue;
        }
        if (!CheckRef(state, frame, obj, b4, "array-length")) continue;
        SetI(frame, a4, static_cast<VArray*>(obj)->length);
        break;
      }

      // ---- 分配 ----
      case dex::kNewInstance: {
        VClass* k = CachedType(method, ins[1]);
        if (k == nullptr && state.linker != nullptr && method->DexFile() != nullptr) {
          k = state.linker->ResolveType(method->DexFile(), ins[1], &state);
        }
        if (k == nullptr) {
          ThrowTypeResolveError(state, method->DexFile(), ins[1]);
          continue;
        }
        if (k->is_array || k->is_primitive || k->IsInterface() || k->IsAbstract()) {
          state.ThrowNew("Ljava/lang/InstantiationError;", k->descriptor);
          continue;
        }
        if (!EnsureClassInitialized(state, k)) continue;
        VObject* obj = state.linker != nullptr ? state.linker->AllocObject(k) : nullptr;
        if (obj == nullptr) {
          ThrowOOM(state, "new-instance allocation failed");
          continue;
        }
        SetRef(frame, aa, reinterpret_cast<ObjHeader*>(obj));
        break;
      }
      case dex::kNewArray: {
        int32_t length = GetI(frame, b4);
        if (length < 0) {
          state.ThrowNew("Ljava/lang/NegativeArraySizeException;", std::to_string(length));
          continue;
        }
        VClass* k = CachedType(method, ins[1]);
        if (k == nullptr && state.linker != nullptr && method->DexFile() != nullptr) {
          k = state.linker->ResolveType(method->DexFile(), ins[1], &state);
        }
        if (k == nullptr) {
          ThrowTypeResolveError(state, method->DexFile(), ins[1]);
          continue;
        }
        VArray* arr = state.linker != nullptr ? state.linker->AllocArray(k, length) : nullptr;
        if (arr == nullptr) {
          ThrowOOM(state, "new-array allocation failed");
          continue;
        }
        SetRef(frame, a4, reinterpret_cast<ObjHeader*>(arr));
        break;
      }
      case dex::kFilledNewArray:
      case dex::kFilledNewArrayRange: {
        CallSite cs = (op == dex::kFilledNewArray) ? DecodeCallSite35c(ins) : DecodeCallSite3rc(ins);
        int32_t length = cs.count;
        VClass* k = CachedType(method, cs.idx);
        if (k == nullptr && state.linker != nullptr && method->DexFile() != nullptr) {
          k = state.linker->ResolveType(method->DexFile(), cs.idx, &state);
        }
        if (k == nullptr) {
          ThrowTypeResolveError(state, method->DexFile(), cs.idx);
          continue;
        }
        VArray* arr = state.linker != nullptr ? state.linker->AllocArray(k, length) : nullptr;
        if (arr == nullptr) {
          ThrowOOM(state, "filled-new-array allocation failed");
          continue;
        }
        VClass* comp = k->component_type;
        bool ref_comp = comp != nullptr && (comp->descriptor[0] == 'L' || comp->descriptor[0] == '[');
        for (int32_t i = 0; i < length; i++) {
          uint32_t src = WordReg(cs, static_cast<uint32_t>(i));
          if (ref_comp) {
            arr->store_raw(i, static_cast<uint64_t>(
                                   reinterpret_cast<uintptr_t>(GetRef(frame, src))));
          } else {
            arr->store_raw(i, NarrowWrite(Narrow::kWord, GetP(frame, src)));
          }
        }
        pending_result.l = static_cast<int64_t>(reinterpret_cast<uintptr_t>(arr));
        break;
      }
      case dex::kFillArrayData: {
        ObjHeader* obj = GetRef(frame, aa);
        if (obj == nullptr) {
          ThrowNullPointerException(state, "fill-array-data on null");
          continue;
        }
        VArray* arr = static_cast<VArray*>(obj);
        int32_t payload_delta = static_cast<int32_t>(ins[1] | (ins[2] << 16));
        const uint16_t* payload = ins + payload_delta;
        if (payload_delta < 0 || pc + payload_delta >= insns_size ||
            payload[0] != dex::kArrayDataPayload) {
          ThrowIllegalArgumentException(state, "bad fill-array-data payload");
          continue;
        }
        uint32_t elem_width = payload[1];
        uint32_t size = static_cast<uint32_t>(payload[2]) | (static_cast<uint32_t>(payload[3]) << 16);
        if (static_cast<uint32_t>(arr->length) != size) {
          ThrowIllegalArgumentException(state, "fill-array-data length mismatch");
          continue;
        }
        const uint8_t* data = reinterpret_cast<const uint8_t*>(payload + 4);
        VClass* comp = arr->klass != nullptr ? arr->klass->component_type : nullptr;
        for (uint32_t i = 0; i < size; i++) {
          uint64_t raw = 0;
          for (uint32_t b = 0; b < elem_width && b < 8; b++) {
            raw |= static_cast<uint64_t>(data[i * elem_width + b]) << (8 * b);
          }
          uint64_t slot;
          if (comp == nullptr || comp->descriptor[0] == 'L' || comp->descriptor[0] == '[') {
            slot = 0;  // 引用数组不允许 fill-array-data；置 null
          } else {
            switch (comp->primitive_type) {
              case 'Z':
              case 'B':
                slot = NarrowWrite(Narrow::kByte, raw);
                break;
              case 'S':
                slot = NarrowWrite(Narrow::kShort, raw);
                break;
              case 'C':
                slot = NarrowWrite(Narrow::kChar, raw);
                break;
              case 'J':
              case 'D':
                slot = raw;
                break;
              default:  // I / F
                slot = NarrowWrite(Narrow::kWord, raw);
                break;
            }
          }
          arr->store_raw(i, slot);
        }
        break;
      }

      // ---- throw / goto / switch ----
      case dex::kThrow: {
        ObjHeader* ex = GetRef(frame, aa);
        if (ex == nullptr) {
          ThrowNullPointerException(state, "throw null");
          continue;
        }
        if (!CheckRef(state, frame, ex, aa, "throw")) continue;
        state.Throw(ex);
        continue;  // 不前进：catch 按 throw 指令 pc 查找
      }
      case dex::kGoto:
        frame.dex_pc = pc + Sgn8(u0 >> 8);
        if (frame.dex_pc < pc && !CancelOrYield(state)) return false;  // 回边：多 GuestTask 并发推进
        continue;
      case dex::kGoto16:
        frame.dex_pc = pc + Sgn16(ins[1]);
        if (frame.dex_pc < pc && !CancelOrYield(state)) return false;
        continue;
      case dex::kGoto32:
        frame.dex_pc = pc + static_cast<int32_t>(ins[1] | (ins[2] << 16));
        if (frame.dex_pc < pc && !CancelOrYield(state)) return false;
        continue;
      case dex::kPackedSwitch: {
        int32_t delta = static_cast<int32_t>(ins[1] | (ins[2] << 16));
        const uint16_t* payload = ins + delta;
        if (delta < 0 || pc + delta >= insns_size || payload[0] != dex::kPackedSwitchPayload) {
          ThrowIllegalArgumentException(state, "bad packed-switch payload");
          continue;
        }
        uint32_t size = payload[1];
        int32_t first_key = static_cast<int32_t>(payload[2] | (payload[3] << 16));
        int32_t v = GetI(frame, aa);
        if (static_cast<uint32_t>(v - first_key) < size) {
          const uint16_t* target_slot = payload + 4 + 2 * (v - first_key);
          int32_t rel = static_cast<int32_t>(target_slot[0] | (target_slot[1] << 16));
          frame.dex_pc = pc + rel;
          if (frame.dex_pc < pc && !CancelOrYield(state)) return false;
          continue;
        }
        break;  // 未命中走顺序下一条
      }
      case dex::kSparseSwitch: {
        int32_t delta = static_cast<int32_t>(ins[1] | (ins[2] << 16));
        const uint16_t* payload = ins + delta;
        if (delta < 0 || pc + delta >= insns_size || payload[0] != dex::kSparseSwitchPayload) {
          ThrowIllegalArgumentException(state, "bad sparse-switch payload");
          continue;
        }
        uint32_t size = payload[1];
        int32_t v = GetI(frame, aa);
        bool hit = false;
        for (uint32_t i = 0; i < size && !hit; i++) {
          const uint16_t* key_slot = payload + 2 + 2 * i;
          int32_t key = static_cast<int32_t>(key_slot[0] | (key_slot[1] << 16));
          if (key == v) {
            const uint16_t* target_slot = payload + 2 + 2 * size + 2 * i;
            int32_t rel = static_cast<int32_t>(target_slot[0] | (target_slot[1] << 16));
            frame.dex_pc = pc + rel;
            if (frame.dex_pc < pc && !CancelOrYield(state)) return false;
            hit = true;
          }
        }
        if (hit) continue;
        break;  // 未命中走顺序下一条
      }

      // ---- cmp（23x：BB = ins[1]&0xff，CC = ins[1]>>8）----
      case dex::kCmplFloat: {
        float x = GetF(frame, ins[1] & 0xffu), y = GetF(frame, ins[1] >> 8);
        int32_t r = (std::isnan(x) || std::isnan(y)) ? -1 : (x < y ? -1 : (x == y ? 0 : 1));
        SetI(frame, aa, r);
        break;
      }
      case dex::kCmpgFloat: {
        float x = GetF(frame, ins[1] & 0xffu), y = GetF(frame, ins[1] >> 8);
        int32_t r = (std::isnan(x) || std::isnan(y)) ? 1 : (x < y ? -1 : (x == y ? 0 : 1));
        SetI(frame, aa, r);
        break;
      }
      case dex::kCmplDouble: {
        double x = GetD(frame, ins[1] & 0xffu), y = GetD(frame, ins[1] >> 8);
        int32_t r = (std::isnan(x) || std::isnan(y)) ? -1 : (x < y ? -1 : (x == y ? 0 : 1));
        SetI(frame, aa, r);
        break;
      }
      case dex::kCmpgDouble: {
        double x = GetD(frame, ins[1] & 0xffu), y = GetD(frame, ins[1] >> 8);
        int32_t r = (std::isnan(x) || std::isnan(y)) ? 1 : (x < y ? -1 : (x == y ? 0 : 1));
        SetI(frame, aa, r);
        break;
      }
      case dex::kCmpLong: {
        int64_t x = GetL(frame, ins[1] & 0xffu), y = GetL(frame, ins[1] >> 8);
        SetI(frame, aa, x < y ? -1 : (x == y ? 0 : 1));
        break;
      }

      // ---- if ----
      case dex::kIfEq:
      case dex::kIfNe:
      case dex::kIfLt:
      case dex::kIfGe:
      case dex::kIfGt:
      case dex::kIfLe: {
        int32_t x = GetI(frame, a4), y = GetI(frame, b4);
        bool taken = false;
        switch (op) {
          case dex::kIfEq: taken = x == y; break;
          case dex::kIfNe: taken = x != y; break;
          case dex::kIfLt: taken = x < y; break;
          case dex::kIfGe: taken = x >= y; break;
          case dex::kIfGt: taken = x > y; break;
          default: taken = x <= y; break;
        }
        if (taken) {
          frame.dex_pc = pc + Sgn16(ins[1]);
          if (frame.dex_pc < pc && !CancelOrYield(state)) return false;  // 回边：多 GuestTask 并发推进
          continue;
        }
        break;
      }
      case dex::kIfEqz:
      case dex::kIfNez:
      case dex::kIfLtz:
      case dex::kIfGez:
      case dex::kIfGtz:
      case dex::kIfLez: {
        int32_t x = GetI(frame, aa);
        bool taken = false;
        switch (op) {
          case dex::kIfEqz: taken = x == 0; break;
          case dex::kIfNez: taken = x != 0; break;
          case dex::kIfLtz: taken = x < 0; break;
          case dex::kIfGez: taken = x >= 0; break;
          case dex::kIfGtz: taken = x > 0; break;
          default: taken = x <= 0; break;
        }
        if (taken) {
          frame.dex_pc = pc + Sgn16(ins[1]);
          if (frame.dex_pc < pc && !CancelOrYield(state)) return false;  // 回边：多 GuestTask 并发推进
          continue;
        }
        break;
      }

      // ---- aget / aput ----
      NESTVM_AGET_CASE(kAget, kWord)
      NESTVM_AGET_CASE(kAgetWide, kWide)
      NESTVM_AGET_CASE(kAgetObject, kRef)
      NESTVM_AGET_CASE(kAgetBoolean, kBool)
      NESTVM_AGET_CASE(kAgetByte, kByte)
      NESTVM_AGET_CASE(kAgetChar, kChar)
      NESTVM_AGET_CASE(kAgetShort, kShort)
      NESTVM_APUT_CASE(kAput, kWord)
      NESTVM_APUT_CASE(kAputWide, kWide)
      NESTVM_APUT_CASE(kAputBoolean, kBool)
      NESTVM_APUT_CASE(kAputByte, kByte)
      NESTVM_APUT_CASE(kAputChar, kChar)
      NESTVM_APUT_CASE(kAputShort, kShort)
      case dex::kAputObject: {
        uint32_t idx_reg = ins[1] >> 8;
        uint32_t arr_reg = ins[1] & 0xffu;
        ObjHeader* obj = GetRef(frame, arr_reg);
        if (__builtin_expect(obj == nullptr, 0)) {
          ThrowNullPointerException(state, "aput on null array");
          continue;
        }
        VArray* arr = static_cast<VArray*>(obj);
        int32_t idx = GetI(frame, idx_reg);
        if (__builtin_expect(static_cast<uint32_t>(idx) >=
                                 static_cast<uint32_t>(arr->length), 0)) {
          ThrowArrayIndexOutOfBoundsException(state, idx, arr->length);
          continue;
        }
        ObjHeader* val = GetRef(frame, aa);
        if (__builtin_expect(val != nullptr, 0)) {
          if (__builtin_expect(state.heap != nullptr &&
                                   !state.heap->IsHeapPointer(val), 0)) {
            NESTVM_VERBOSE_LOGI("NestVmAputBad",
                               "method=%s.%s pc=%u val=%p heap_live=%zu arr=%p",
                               frame.method && frame.method->declaring
                                   ? frame.method->declaring->descriptor.c_str() : "(?)",
                               frame.method ? frame.method->name.c_str() : "(?)",
                               pc, val,
                               state.heap ? state.heap->bytes_allocated() : 0, arr);
            int bd = 0;
            for (Frame* cf = frame.caller; cf != nullptr && bd < 12; cf = cf->caller, ++bd) {
              NESTVM_VERBOSE_LOGI("NestVmAputBad",
                                 "  caller[%d]=%s.%s pc=%u",
                                 bd,
                                 cf->method && cf->method->declaring
                                     ? cf->method->declaring->descriptor.c_str() : "(?)",
                                 cf->method ? cf->method->name.c_str() : "(?)",
                                 cf->dex_pc);
            }
            state.ThrowNew("Ljava/lang/NullPointerException;",
                           "aput-object with non-heap reference");
            continue;
          }
          VClass* comp = arr->klass != nullptr ? arr->klass->component_type : nullptr;
          if (__builtin_expect(comp != nullptr && val->klass != nullptr &&
                                   !comp->IsAssignableFrom(val->klass), 0)) {
            state.ThrowNew("Ljava/lang/ArrayStoreException;",
                           (val->klass->descriptor + " into " + arr->klass->descriptor));
            continue;
          }
        }
        arr->store_raw(idx, static_cast<uint64_t>(reinterpret_cast<uintptr_t>(val)));
        break;
      }

      // ---- iget / iput ----
      NESTVM_IGET_CASE(kIget, kWord)
      NESTVM_IGET_CASE(kIgetWide, kWide)
      NESTVM_IGET_CASE(kIgetObject, kRef)
      NESTVM_IGET_CASE(kIgetBoolean, kBool)
      NESTVM_IGET_CASE(kIgetByte, kByte)
      NESTVM_IGET_CASE(kIgetChar, kChar)
      NESTVM_IGET_CASE(kIgetShort, kShort)
      NESTVM_IPUT_CASE(kIput, kWord)
      NESTVM_IPUT_CASE(kIputWide, kWide)
      NESTVM_IPUT_CASE(kIputObject, kRef)
      NESTVM_IPUT_CASE(kIputBoolean, kBool)
      NESTVM_IPUT_CASE(kIputByte, kByte)
      NESTVM_IPUT_CASE(kIputChar, kChar)
      NESTVM_IPUT_CASE(kIputShort, kShort)

      // ---- sget / sput ----
      case dex::kSget:
      case dex::kSgetWide:
      case dex::kSgetObject:
      case dex::kSgetBoolean:
      case dex::kSgetByte:
      case dex::kSgetChar:
      case dex::kSgetShort:
      case dex::kSput:
      case dex::kSputWide:
      case dex::kSputObject:
      case dex::kSputBoolean:
      case dex::kSputByte:
      case dex::kSputChar:
      case dex::kSputShort: {
        bool is_get = op >= dex::kSget && op <= dex::kSgetShort;
        VField* f = CachedField(method, ins[1]);
        if (f == nullptr && state.linker != nullptr && method->DexFile() != nullptr) {
          f = state.linker->ResolveField(method->DexFile(), ins[1]);
        }
        if (f == nullptr) {
          state.ThrowNew("Ljava/lang/NoSuchFieldError;", FieldRefStr(method->DexFile(), ins[1]));
          continue;
        }
        if (!EnsureClassInitialized(state, f->declaring)) continue;
        VClass* decl = f->declaring;
        if (decl == nullptr || f->offset >= decl->static_storage.size()) {
          state.ThrowNew("Ljava/lang/NoSuchFieldError;",
                         FieldRefStr(method->DexFile(), ins[1]) + " storage missing");
          continue;
        }
        Value& slot = decl->static_storage[f->offset];
        Narrow n = Narrow::kWord;
        uint8_t kind = is_get ? static_cast<uint8_t>(op - dex::kSget)
                              : static_cast<uint8_t>(op - dex::kSput);
        switch (kind) {
          case 1: n = Narrow::kWide; break;
          case 2: n = Narrow::kRef; break;
          case 3: n = Narrow::kBool; break;
          case 4: n = Narrow::kByte; break;
          case 5: n = Narrow::kChar; break;
          case 6: n = Narrow::kShort; break;
          default: break;
        }
        const bool static_volatile = (f->access_flags & 0x40u) != 0;
        if (is_get) {
          uint64_t raw_bits = static_volatile
                                  ? LoadSlotVolatile(&slot)
                                  : static_cast<uint64_t>(slot.l);
          uint64_t bits = NarrowRead(n, raw_bits);

          if (n == Narrow::kRef) {
            // 静态引用槽读出即校验（脏槽位型诊断直接指向字段）
#if NESTVM_STRICT_REF_CHECK
            ObjHeader* o = reinterpret_cast<ObjHeader*>(static_cast<uintptr_t>(bits));
            if (o != nullptr &&
                (state.heap == nullptr || !state.heap->IsHeapStart(o))) {
              char note[192];
              std::snprintf(note, sizeof(note),
                            "static-slot=%s->%s:%s #%u",
                            decl != nullptr ? decl->descriptor.c_str() : "?",
                            f->name.c_str(), f->type_descriptor.c_str(), f->offset);
              if (!CheckRef(state, frame, o, aa, "sget-object", note)) continue;
            }
#endif
          }
          SetP(frame, aa, bits);
        } else {
          const uint64_t bits = NarrowWrite(n, GetP(frame, aa));
          if (static_volatile) {
            StoreSlotVolatile(&slot, bits);
          } else {
            slot.l = static_cast<int64_t>(bits);
          }
        }
        break;
      }

      // ---- invoke ----
      case dex::kInvokeVirtual:
      case dex::kInvokeSuper:
      case dex::kInvokeDirect:
      case dex::kInvokeStatic:
      case dex::kInvokeInterface:
      case dex::kInvokeVirtualRange:
      case dex::kInvokeSuperRange:
      case dex::kInvokeDirectRange:
      case dex::kInvokeStaticRange:
      case dex::kInvokeInterfaceRange: {
        Value call_result{};
        if (!ExecuteInvokeOpcode(state, context, frame, pc, op, ins, &call_result,
                                 pending_exception)) {
          // 收卷时二次取消（ThreadDeath 已投递过）会让被调用方法静默返回 false
          // 且没有 pending exception；此时本 pc 不能前进，若 `continue` 会在同一
          // invoke 指令上无限空转（线程永远退不出 drain）。直接结束当前帧向上退栈。
          if (pending_exception == nullptr) return false;
          continue;
        }
        pending_result = call_result;
        break;
      }

      // ---- invoke-polymorphic：VarHandle accessor → guard_* 形 / MethodHandle
      //      marker → MemberName 目标派发（最小语义；见 DoPolymorphicCall 注释）----
      case dex::kInvokePolymorphic:
      case dex::kInvokePolymorphicRange: {
        bool is_range = op == dex::kInvokePolymorphicRange;
        CallSite cs = is_range ? DecodeCallSite3rc(ins) : DecodeCallSite35c(ins);
        Value call_result{};
        if (!DoPolymorphicCall(state, frame, cs, ins[3], &call_result)) {
          if (pending_exception == nullptr) return false;
          continue;
        }
        pending_result = call_result;
        break;
      }

      // ---- M2：invoke-custom / const-method-handle / const-method-type ----
      case dex::kInvokeCustom:
      case dex::kInvokeCustomRange:
      case dex::kConstMethodHandle:
      case dex::kConstMethodType:
        ThrowUnsupportedOperationException(state, "M2 opcode not supported");
        continue;

      // ---- unop / 转换 ----
      case dex::kNegInt:
        SetI(frame, a4, static_cast<int32_t>(0u - static_cast<uint32_t>(GetI(frame, b4))));
        break;
      case dex::kNotInt:
        SetI(frame, a4, ~GetI(frame, b4));
        break;
      case dex::kNegLong:
        SetL(frame, a4, static_cast<int64_t>(0ull - static_cast<uint64_t>(GetL(frame, b4))));
        break;
      case dex::kNotLong:
        SetL(frame, a4, ~GetL(frame, b4));
        break;
      case dex::kNegFloat:
        SetF(frame, a4, -GetF(frame, b4));
        break;
      case dex::kNegDouble:
        SetD(frame, a4, -GetD(frame, b4));
        break;
      case dex::kIntToLong:
        SetL(frame, a4, GetI(frame, b4));
        break;
      case dex::kIntToFloat:
        SetF(frame, a4, static_cast<float>(GetI(frame, b4)));
        break;
      case dex::kIntToDouble:
        SetD(frame, a4, static_cast<double>(GetI(frame, b4)));
        break;
      case dex::kLongToInt:
        SetI(frame, a4, static_cast<int32_t>(GetL(frame, b4)));
        break;
      case dex::kLongToFloat:
        SetF(frame, a4, static_cast<float>(GetL(frame, b4)));
        break;
      case dex::kLongToDouble:
        SetD(frame, a4, static_cast<double>(GetL(frame, b4)));
        break;
      case dex::kFloatToInt:
        SetI(frame, a4, NarrowFloatToInt(GetF(frame, b4)));
        break;
      case dex::kFloatToLong:
        SetL(frame, a4, NarrowFloatToLong(GetF(frame, b4)));
        break;
      case dex::kFloatToDouble:
        SetD(frame, a4, static_cast<double>(GetF(frame, b4)));
        break;
      case dex::kDoubleToInt:
        SetI(frame, a4, NarrowDoubleToInt(GetD(frame, b4)));
        break;
      case dex::kDoubleToLong:
        SetL(frame, a4, NarrowDoubleToLong(GetD(frame, b4)));
        break;
      case dex::kDoubleToFloat:
        SetF(frame, a4, static_cast<float>(GetD(frame, b4)));
        break;
      case dex::kIntToByte:
        SetI(frame, a4, Sgn8(GetI(frame, b4)));
        break;
      case dex::kIntToChar:
        SetI(frame, a4, GetI(frame, b4) & 0xffff);
        break;
      case dex::kIntToShort:
        SetI(frame, a4, Sgn16(GetI(frame, b4)));
        break;

      // ---- binop（23x）----
      case dex::kAddInt:
      case dex::kSubInt:
      case dex::kMulInt:
      case dex::kDivInt:
      case dex::kRemInt:
      case dex::kAndInt:
      case dex::kOrInt:
      case dex::kXorInt:
      case dex::kShlInt:
      case dex::kShrInt:
      case dex::kUshrInt: {
        uint32_t bb = ins[1] & 0xffu, cc = ins[1] >> 8;
        int32_t x = GetI(frame, bb), y = GetI(frame, cc), r = 0;
        switch (op) {
          case dex::kAddInt: r = static_cast<int32_t>(static_cast<uint32_t>(x) + static_cast<uint32_t>(y)); break;
          case dex::kSubInt: r = static_cast<int32_t>(static_cast<uint32_t>(x) - static_cast<uint32_t>(y)); break;
          case dex::kMulInt: r = static_cast<int32_t>(static_cast<uint32_t>(x) * static_cast<uint32_t>(y)); break;
          case dex::kDivInt: if (!IntDiv(state, x, y, &r)) continue; break;
          case dex::kRemInt: if (!IntRem(state, x, y, &r)) continue; break;
          case dex::kAndInt: r = x & y; break;
          case dex::kOrInt: r = x | y; break;
          case dex::kXorInt: r = x ^ y; break;
          case dex::kShlInt: r = static_cast<int32_t>(static_cast<uint32_t>(x) << (y & 31)); break;
          case dex::kShrInt: r = x >> (y & 31); break;
          default: r = static_cast<int32_t>(static_cast<uint32_t>(x) >> (y & 31)); break;
        }
        SetI(frame, aa, r);
        break;
      }
      case dex::kAddLong:
      case dex::kSubLong:
      case dex::kMulLong:
      case dex::kDivLong:
      case dex::kRemLong:
      case dex::kAndLong:
      case dex::kOrLong:
      case dex::kXorLong:
      case dex::kShlLong:
      case dex::kShrLong:
      case dex::kUshrLong: {
        uint32_t bb = ins[1] & 0xffu, cc = ins[1] >> 8;
        int64_t x = GetL(frame, bb), y = GetL(frame, cc), r = 0;
        switch (op) {
          case dex::kAddLong: r = static_cast<int64_t>(static_cast<uint64_t>(x) + static_cast<uint64_t>(y)); break;
          case dex::kSubLong: r = static_cast<int64_t>(static_cast<uint64_t>(x) - static_cast<uint64_t>(y)); break;
          case dex::kMulLong: r = static_cast<int64_t>(static_cast<uint64_t>(x) * static_cast<uint64_t>(y)); break;
          case dex::kDivLong: if (!LongDiv(state, x, y, &r)) continue; break;
          case dex::kRemLong: if (!LongRem(state, x, y, &r)) continue; break;
          case dex::kAndLong: r = x & y; break;
          case dex::kOrLong: r = x | y; break;
          case dex::kXorLong: r = x ^ y; break;
          case dex::kShlLong: r = static_cast<int64_t>(static_cast<uint64_t>(x) << (y & 63)); break;
          case dex::kShrLong: r = x >> (y & 63); break;
          default: r = static_cast<int64_t>(static_cast<uint64_t>(x) >> (y & 63)); break;
        }
        SetL(frame, aa, r);
        break;
      }
      case dex::kAddFloat:
      case dex::kSubFloat:
      case dex::kMulFloat:
      case dex::kDivFloat:
      case dex::kRemFloat: {
        uint32_t bb = ins[1] & 0xffu, cc = ins[1] >> 8;
        float x = GetF(frame, bb), y = GetF(frame, cc), r = 0;
        switch (op) {
          case dex::kAddFloat: r = x + y; break;
          case dex::kSubFloat: r = x - y; break;
          case dex::kMulFloat: r = x * y; break;
          case dex::kDivFloat: r = x / y; break;
          default: r = std::fmod(x, y); break;
        }
        SetF(frame, aa, r);
        break;
      }
      case dex::kAddDouble:
      case dex::kSubDouble:
      case dex::kMulDouble:
      case dex::kDivDouble:
      case dex::kRemDouble: {
        uint32_t bb = ins[1] & 0xffu, cc = ins[1] >> 8;
        double x = GetD(frame, bb), y = GetD(frame, cc), r = 0;
        switch (op) {
          case dex::kAddDouble: r = x + y; break;
          case dex::kSubDouble: r = x - y; break;
          case dex::kMulDouble: r = x * y; break;
          case dex::kDivDouble: r = x / y; break;
          default: r = std::fmod(x, y); break;
        }
        SetD(frame, aa, r);
        break;
      }

      // ---- binop/2addr（12x：A=dest/src1，B=src2）----
      case dex::kAddInt2addr:
      case dex::kSubInt2addr:
      case dex::kMulInt2addr:
      case dex::kDivInt2addr:
      case dex::kRemInt2addr:
      case dex::kAndInt2addr:
      case dex::kOrInt2addr:
      case dex::kXorInt2addr:
      case dex::kShlInt2addr:
      case dex::kShrInt2addr:
      case dex::kUshrInt2addr: {
        int32_t x = GetI(frame, a4), y = GetI(frame, b4), r = 0;
        switch (op) {
          case dex::kAddInt2addr: r = static_cast<int32_t>(static_cast<uint32_t>(x) + static_cast<uint32_t>(y)); break;
          case dex::kSubInt2addr: r = static_cast<int32_t>(static_cast<uint32_t>(x) - static_cast<uint32_t>(y)); break;
          case dex::kMulInt2addr: r = static_cast<int32_t>(static_cast<uint32_t>(x) * static_cast<uint32_t>(y)); break;
          case dex::kDivInt2addr: if (!IntDiv(state, x, y, &r)) continue; break;
          case dex::kRemInt2addr: if (!IntRem(state, x, y, &r)) continue; break;
          case dex::kAndInt2addr: r = x & y; break;
          case dex::kOrInt2addr: r = x | y; break;
          case dex::kXorInt2addr: r = x ^ y; break;
          case dex::kShlInt2addr: r = static_cast<int32_t>(static_cast<uint32_t>(x) << (y & 31)); break;
          case dex::kShrInt2addr: r = x >> (y & 31); break;
          default: r = static_cast<int32_t>(static_cast<uint32_t>(x) >> (y & 31)); break;
        }
        SetI(frame, a4, r);
        break;
      }
      case dex::kAddLong2addr:
      case dex::kSubLong2addr:
      case dex::kMulLong2addr:
      case dex::kDivLong2addr:
      case dex::kRemLong2addr:
      case dex::kAndLong2addr:
      case dex::kOrLong2addr:
      case dex::kXorLong2addr:
      case dex::kShlLong2addr:
      case dex::kShrLong2addr:
      case dex::kUshrLong2addr: {
        int64_t x = GetL(frame, a4), y = GetL(frame, b4), r = 0;
        switch (op) {
          case dex::kAddLong2addr: r = static_cast<int64_t>(static_cast<uint64_t>(x) + static_cast<uint64_t>(y)); break;
          case dex::kSubLong2addr: r = static_cast<int64_t>(static_cast<uint64_t>(x) - static_cast<uint64_t>(y)); break;
          case dex::kMulLong2addr: r = static_cast<int64_t>(static_cast<uint64_t>(x) * static_cast<uint64_t>(y)); break;
          case dex::kDivLong2addr: if (!LongDiv(state, x, y, &r)) continue; break;
          case dex::kRemLong2addr: if (!LongRem(state, x, y, &r)) continue; break;
          case dex::kAndLong2addr: r = x & y; break;
          case dex::kOrLong2addr: r = x | y; break;
          case dex::kXorLong2addr: r = x ^ y; break;
          case dex::kShlLong2addr: r = static_cast<int64_t>(static_cast<uint64_t>(x) << (y & 63)); break;
          case dex::kShrLong2addr: r = x >> (y & 63); break;
          default: r = static_cast<int64_t>(static_cast<uint64_t>(x) >> (y & 63)); break;
        }
        SetL(frame, a4, r);
        break;
      }
      case dex::kAddFloat2addr:
      case dex::kSubFloat2addr:
      case dex::kMulFloat2addr:
      case dex::kDivFloat2addr:
      case dex::kRemFloat2addr: {
        float x = GetF(frame, a4), y = GetF(frame, b4), r = 0;
        switch (op) {
          case dex::kAddFloat2addr: r = x + y; break;
          case dex::kSubFloat2addr: r = x - y; break;
          case dex::kMulFloat2addr: r = x * y; break;
          case dex::kDivFloat2addr: r = x / y; break;
          default: r = std::fmod(x, y); break;
        }
        SetF(frame, a4, r);
        break;
      }
      case dex::kAddDouble2addr:
      case dex::kSubDouble2addr:
      case dex::kMulDouble2addr:
      case dex::kDivDouble2addr:
      case dex::kRemDouble2addr: {
        double x = GetD(frame, a4), y = GetD(frame, b4), r = 0;
        switch (op) {
          case dex::kAddDouble2addr: r = x + y; break;
          case dex::kSubDouble2addr: r = x - y; break;
          case dex::kMulDouble2addr: r = x * y; break;
          case dex::kDivDouble2addr: r = x / y; break;
          default: r = std::fmod(x, y); break;
        }
        SetD(frame, a4, r);
        break;
      }

      // ---- binop/lit16（22s）----
      case dex::kAddIntLit16:
      case dex::kRsubInt:
      case dex::kMulIntLit16:
      case dex::kDivIntLit16:
      case dex::kRemIntLit16:
      case dex::kAndIntLit16:
      case dex::kOrIntLit16:
      case dex::kXorIntLit16: {
        int32_t x = GetI(frame, b4), y = Sgn16(ins[1]), r = 0;
        switch (op) {
          case dex::kAddIntLit16: r = static_cast<int32_t>(static_cast<uint32_t>(x) + static_cast<uint32_t>(y)); break;
          case dex::kRsubInt: r = static_cast<int32_t>(static_cast<uint32_t>(y) - static_cast<uint32_t>(x)); break;
          case dex::kMulIntLit16: r = static_cast<int32_t>(static_cast<uint32_t>(x) * static_cast<uint32_t>(y)); break;
          case dex::kDivIntLit16: if (!IntDiv(state, x, y, &r)) continue; break;
          case dex::kRemIntLit16: if (!IntRem(state, x, y, &r)) continue; break;
          case dex::kAndIntLit16: r = x & y; break;
          case dex::kOrIntLit16: r = x | y; break;
          default: r = x ^ y; break;
        }
        SetI(frame, a4, r);
        break;
      }

      // ---- binop/lit8（22b）----
      case dex::kAddIntLit8:
      case dex::kRsubIntLit8:
      case dex::kMulIntLit8:
      case dex::kDivIntLit8:
      case dex::kRemIntLit8:
      case dex::kAndIntLit8:
      case dex::kOrIntLit8:
      case dex::kXorIntLit8:
      case dex::kShlIntLit8:
      case dex::kShrIntLit8:
      case dex::kUshrIntLit8: {
        int32_t x = GetI(frame, ins[1] & 0xffu), y = Sgn8(ins[1] >> 8), r = 0;
        switch (op) {
          case dex::kAddIntLit8: r = static_cast<int32_t>(static_cast<uint32_t>(x) + static_cast<uint32_t>(y)); break;
          case dex::kRsubIntLit8: r = static_cast<int32_t>(static_cast<uint32_t>(y) - static_cast<uint32_t>(x)); break;
          case dex::kMulIntLit8: r = static_cast<int32_t>(static_cast<uint32_t>(x) * static_cast<uint32_t>(y)); break;
          case dex::kDivIntLit8: if (!IntDiv(state, x, y, &r)) continue; break;
          case dex::kRemIntLit8: if (!IntRem(state, x, y, &r)) continue; break;
          case dex::kAndIntLit8: r = x & y; break;
          case dex::kOrIntLit8: r = x | y; break;
          case dex::kXorIntLit8: r = x ^ y; break;
          case dex::kShlIntLit8: r = static_cast<int32_t>(static_cast<uint32_t>(x) << (y & 31)); break;
          case dex::kShrIntLit8: r = x >> (y & 31); break;
          default: r = static_cast<int32_t>(static_cast<uint32_t>(x) >> (y & 31)); break;
        }
        SetI(frame, aa, r);
        break;
      }

      default:
        // 未使用/非法 opcode（0x3E-0x43/0x73/0x79-0x7A/0xE3-0xF9 等）
        ThrowUnsupportedOperationException(state, "illegal opcode");
        continue;
    }
    frame.dex_pc = next_pc;
  }
}


// ============================================================================
// Java DEX JIT（core/java_jit.cc）调用的解释器语义 helper。
// 这些函数只做「单条 DEX 指令」语义，JIT 通过函数指针 blr 调用；失败时把异常
// 挂到当前 ExecutionContext 的 pending_exception，由 JIT bailout 回解释器处理
// catch/unwind（与纯解释执行路径完全同源）。
// ============================================================================

bool JavaJitInvokeOpcode(VMState& state, ExecutionContext* context, Frame& frame,
                         uint32_t pc) {
  if (frame.method == nullptr) return false;
  const dex::CodeItem* code = frame.method->Code();
  if (code == nullptr || pc >= code->insns_size) return false;
  const uint16_t* ins = code->insns + pc;
  const uint32_t op = ins[0] & 0xffu;
  if (!(op >= dex::kInvokeVirtual && op <= dex::kInvokeInterfaceRange)) return false;
  frame.dex_pc = pc;
  Value call_result{};
  ObjHeader*& pending_exception =
      context != nullptr ? context->pending_exception : state.pending_exception.Fallback();
  if (!ExecuteInvokeOpcode(state, context, frame, pc, op, ins, &call_result,
                           pending_exception)) {
    return false;
  }
  // 与 ExecuteFrameWithSlots 的 pending_result 槽同语义：move-result* 从
  // return_slot（frame.regs.payload(registers_size)）读取。
  frame.regs.payload(code->registers_size) = call_result.l;
  return true;
}

bool JavaJitInvokePolymorphicOpcode(VMState& state, ExecutionContext* context,
                                    Frame& frame, uint32_t pc) {
  (void)context;
  if (frame.method == nullptr || frame.method->DexFile() == nullptr) return false;
  const dex::CodeItem* code = frame.method->Code();
  if (code == nullptr || pc >= code->insns_size) return false;
  const uint16_t* ins = code->insns + pc;
  const uint32_t op = ins[0] & 0xffu;
  if (op != dex::kInvokePolymorphic && op != dex::kInvokePolymorphicRange) return false;
  frame.dex_pc = pc;
  const bool is_range = op == dex::kInvokePolymorphicRange;
  CallSite cs = is_range ? DecodeCallSite3rc(ins) : DecodeCallSite35c(ins);
  Value call_result{};
  if (!DoPolymorphicCall(state, frame, cs, ins[3], &call_result)) return false;
  frame.regs.payload(code->registers_size) = call_result.l;
  return true;
}

bool JavaJitStaticFieldOpcode(VMState& state, ExecutionContext* context, Frame& frame,
                              uint32_t pc) {
  (void)context;
  if (frame.method == nullptr || frame.method->DexFile() == nullptr) return false;
  const dex::CodeItem* code = frame.method->Code();
  if (code == nullptr || pc >= code->insns_size) return false;
  const uint16_t* ins = code->insns + pc;
  const uint32_t op = ins[0] & 0xffu;
  const uint32_t aa = (ins[0] >> 8) & 0xffu;
  bool is_get = op >= dex::kSget && op <= dex::kSgetShort;
  if (!is_get && !(op >= dex::kSput && op <= dex::kSputShort)) return false;
  frame.dex_pc = pc;
  VMethod* method = frame.method;
  VField* f = CachedField(method, ins[1]);
  if (f == nullptr && state.linker != nullptr) {
    f = state.linker->ResolveField(method->DexFile(), ins[1]);
  }
  if (f == nullptr) {
    state.ThrowNew("Ljava/lang/NoSuchFieldError;", FieldRefStr(method->DexFile(), ins[1]));
    return false;
  }
  if (!EnsureClassInitialized(state, f->declaring)) return false;
  VClass* decl = f->declaring;
  if (decl == nullptr || f->offset >= decl->static_storage.size()) {
    state.ThrowNew("Ljava/lang/NoSuchFieldError;",
                   FieldRefStr(method->DexFile(), ins[1]) + " storage missing");
    return false;
  }
  Value& slot = decl->static_storage[f->offset];
  Narrow n = Narrow::kWord;
  uint8_t kind = is_get ? static_cast<uint8_t>(op - dex::kSget)
                        : static_cast<uint8_t>(op - dex::kSput);
  switch (kind) {
    case 1: n = Narrow::kWide; break;
    case 2: n = Narrow::kRef; break;
    case 3: n = Narrow::kBool; break;
    case 4: n = Narrow::kByte; break;
    case 5: n = Narrow::kChar; break;
    case 6: n = Narrow::kShort; break;
    default: break;
  }
  const bool static_volatile = (f->access_flags & 0x40u) != 0;
  if (is_get) {
    uint64_t raw_bits = static_volatile ? LoadSlotVolatile(&slot)
                                        : static_cast<uint64_t>(slot.l);
    uint64_t bits = NarrowRead(n, raw_bits);
    if (n == Narrow::kWide) {
      SetWideP(frame, aa, bits);
    } else {
      SetP(frame, aa, bits);
    }
  } else {
    const uint64_t bits = NarrowWrite(n, GetP(frame, aa));
    if (static_volatile) {
      StoreSlotVolatile(&slot, bits);
    } else {
      slot.l = static_cast<int64_t>(bits);
    }
  }
  return true;
}

bool JavaJitConstStringOpcode(VMState& state, Frame& frame, uint32_t pc) {
  if (frame.method == nullptr || frame.method->DexFile() == nullptr) return false;
  const dex::CodeItem* code = frame.method->Code();
  if (code == nullptr || pc >= code->insns_size) return false;
  const uint16_t* ins = code->insns + pc;
  const uint32_t op = ins[0] & 0xffu;
  const uint32_t aa = (ins[0] >> 8) & 0xffu;
  if (op != dex::kConstString && op != dex::kConstStringJumbo) return false;
  frame.dex_pc = pc;
  const uint32_t idx = op == dex::kConstString
                           ? static_cast<uint32_t>(ins[1])
                           : static_cast<uint32_t>(ins[1] | (ins[2] << 16));
  VString* s = CachedString(frame.method, idx);
  if (s == nullptr && state.linker != nullptr) {
    s = state.linker->ResolveString(frame.method->DexFile(), idx);
  }
  if (s == nullptr) {
    ThrowOOM(state, "const-string resolve failed");
    return false;
  }
  SetRef(frame, aa, reinterpret_cast<ObjHeader*>(s));
  return true;
}

bool JavaJitNewInstanceOpcode(VMState& state, Frame& frame, uint32_t pc) {
  if (frame.method == nullptr || frame.method->DexFile() == nullptr) return false;
  const dex::CodeItem* code = frame.method->Code();
  if (code == nullptr || pc >= code->insns_size) return false;
  const uint16_t* ins = code->insns + pc;
  if ((ins[0] & 0xffu) != dex::kNewInstance) return false;
  const uint32_t aa = (ins[0] >> 8) & 0xffu;
  frame.dex_pc = pc;
  VMethod* method = frame.method;
  VClass* k = CachedType(method, ins[1]);
  if (k == nullptr && state.linker != nullptr) {
    k = state.linker->ResolveType(method->DexFile(), ins[1], &state);
  }
  if (k == nullptr) {
    ThrowTypeResolveError(state, method->DexFile(), ins[1]);
    return false;
  }
  if (k->is_array || k->is_primitive || k->IsInterface() || k->IsAbstract()) {
    state.ThrowNew("Ljava/lang/InstantiationError;", k->descriptor);
    return false;
  }
  if (!EnsureClassInitialized(state, k)) return false;
  VObject* obj = state.linker != nullptr ? state.linker->AllocObject(k) : nullptr;
  if (obj == nullptr) {
    ThrowOOM(state, "new-instance allocation failed");
    return false;
  }
  SetRef(frame, aa, reinterpret_cast<ObjHeader*>(obj));
  return true;
}

bool JavaJitNewArrayOpcode(VMState& state, Frame& frame, uint32_t pc) {
  if (frame.method == nullptr || frame.method->DexFile() == nullptr) return false;
  const dex::CodeItem* code = frame.method->Code();
  if (code == nullptr || pc >= code->insns_size) return false;
  const uint16_t* ins = code->insns + pc;
  if ((ins[0] & 0xffu) != dex::kNewArray) return false;
  const uint32_t a4 = (ins[0] >> 8) & 0xfu;
  const uint32_t b4 = (ins[0] >> 12) & 0xfu;
  frame.dex_pc = pc;
  int32_t length = GetI(frame, b4);
  if (length < 0) {
    state.ThrowNew("Ljava/lang/NegativeArraySizeException;", std::to_string(length));
    return false;
  }
  VMethod* method = frame.method;
  VClass* k = CachedType(method, ins[1]);
  if (k == nullptr && state.linker != nullptr) {
    k = state.linker->ResolveType(method->DexFile(), ins[1], &state);
  }
  if (k == nullptr) {
    ThrowTypeResolveError(state, method->DexFile(), ins[1]);
    return false;
  }
  VArray* arr = state.linker != nullptr ? state.linker->AllocArray(k, length) : nullptr;
  if (arr == nullptr) {
    ThrowOOM(state, "new-array allocation failed");
    return false;
  }
  SetRef(frame, a4, reinterpret_cast<ObjHeader*>(arr));
  return true;
}

bool JavaJitFilledNewArrayOpcode(VMState& state, Frame& frame, uint32_t pc) {
  if (frame.method == nullptr || frame.method->DexFile() == nullptr) return false;
  const dex::CodeItem* code = frame.method->Code();
  if (code == nullptr || pc >= code->insns_size) return false;
  const uint16_t* ins = code->insns + pc;
  const uint32_t op = ins[0] & 0xffu;
  if (op != dex::kFilledNewArray && op != dex::kFilledNewArrayRange) return false;
  frame.dex_pc = pc;
  VMethod* method = frame.method;
  CallSite cs = (op == dex::kFilledNewArray) ? DecodeCallSite35c(ins) : DecodeCallSite3rc(ins);
  int32_t length = cs.count;
  VClass* k = CachedType(method, cs.idx);
  if (k == nullptr && state.linker != nullptr) {
    k = state.linker->ResolveType(method->DexFile(), cs.idx, &state);
  }
  if (k == nullptr) {
    ThrowTypeResolveError(state, method->DexFile(), cs.idx);
    return false;
  }
  VArray* arr = state.linker != nullptr ? state.linker->AllocArray(k, length) : nullptr;
  if (arr == nullptr) {
    ThrowOOM(state, "filled-new-array allocation failed");
    return false;
  }
  VClass* comp = k->component_type;
  bool ref_comp = comp != nullptr && (comp->descriptor[0] == 'L' || comp->descriptor[0] == '[');
  for (int32_t i = 0; i < length; i++) {
    uint32_t src = WordReg(cs, static_cast<uint32_t>(i));
    if (ref_comp) {
      arr->store_raw(i, static_cast<uint64_t>(
                             reinterpret_cast<uintptr_t>(GetRef(frame, src))));
    } else {
      arr->store_raw(i, NarrowWrite(Narrow::kWord, GetP(frame, src)));
    }
  }
  frame.regs.payload(code->registers_size) =
      static_cast<uint64_t>(reinterpret_cast<uintptr_t>(arr));
  return true;
}

bool JavaJitCheckCastOpcode(VMState& state, Frame& frame, uint32_t pc) {
  if (frame.method == nullptr || frame.method->DexFile() == nullptr) return false;
  const dex::CodeItem* code = frame.method->Code();
  if (code == nullptr || pc >= code->insns_size) return false;
  const uint16_t* ins = code->insns + pc;
  if ((ins[0] & 0xffu) != dex::kCheckCast) return false;
  const uint32_t aa = (ins[0] >> 8) & 0xffu;
  frame.dex_pc = pc;
  ObjHeader* obj = GetRef(frame, aa);
  if (obj == nullptr) return true;
  if (!CheckRef(state, frame, obj, aa, "check-cast")) return false;
  VMethod* method = frame.method;
  VClass* target = CachedType(method, ins[1]);
  if (target == nullptr && state.linker != nullptr) {
    target = state.linker->ResolveType(method->DexFile(), ins[1], &state);
  }
  if (target == nullptr) {
    ThrowTypeResolveError(state, method->DexFile(), ins[1]);
    return false;
  }
  VClass* obj_klass = obj->klass;
  bool mirror = false;
  if (obj_klass == nullptr && state.linker != nullptr) {
    VClass* class_class = state.linker->FindClass("Ljava/lang/Class;");
    mirror = class_class != nullptr &&
             (target == class_class || target->descriptor == "Ljava/lang/Object;");
    obj_klass = class_class;
  }
  if (!mirror && (obj_klass == nullptr || !target->IsAssignableFrom(obj_klass))) {
    std::string from = obj_klass != nullptr ? obj_klass->descriptor : "null";
    ThrowClassCastException(state, from, target->descriptor);
    return false;
  }
  return true;
}

bool JavaJitInstanceOfOpcode(VMState& state, Frame& frame, uint32_t pc) {
  if (frame.method == nullptr || frame.method->DexFile() == nullptr) return false;
  const dex::CodeItem* code = frame.method->Code();
  if (code == nullptr || pc >= code->insns_size) return false;
  const uint16_t* ins = code->insns + pc;
  if ((ins[0] & 0xffu) != dex::kInstanceOf) return false;
  const uint32_t a4 = (ins[0] >> 8) & 0xfu;
  const uint32_t b4 = (ins[0] >> 12) & 0xfu;
  frame.dex_pc = pc;
  ObjHeader* obj = GetRef(frame, b4);
  if (obj != nullptr && !CheckRef(state, frame, obj, b4, "instance-of")) return false;
  VMethod* method = frame.method;
  VClass* target = CachedType(method, ins[1]);
  if (target == nullptr && state.linker != nullptr) {
    target = state.linker->ResolveType(method->DexFile(), ins[1], &state);
  }
  if (target == nullptr) {
    ThrowTypeResolveError(state, method->DexFile(), ins[1]);
    return false;
  }
  bool inst = false;
  if (obj != nullptr) {
    VClass* obj_klass = obj->klass;
    if (obj_klass == nullptr && state.linker != nullptr) {
      VClass* class_class = state.linker->FindClass("Ljava/lang/Class;");
      inst = class_class != nullptr &&
             (target == class_class || target->descriptor == "Ljava/lang/Object;");
    } else {
      inst = obj_klass != nullptr && target->IsAssignableFrom(obj_klass);
    }
  }
  SetI(frame, a4, inst ? 1 : 0);
  return true;
}

bool JavaJitConstClassOpcode(VMState& state, Frame& frame, uint32_t pc) {
  if (frame.method == nullptr || frame.method->DexFile() == nullptr) return false;
  const dex::CodeItem* code = frame.method->Code();
  if (code == nullptr || pc >= code->insns_size) return false;
  const uint16_t* ins = code->insns + pc;
  if ((ins[0] & 0xffu) != dex::kConstClass) return false;
  const uint32_t aa = (ins[0] >> 8) & 0xffu;
  frame.dex_pc = pc;
  VMethod* method = frame.method;
  VClass* k = CachedType(method, ins[1]);
  if (k == nullptr && state.linker != nullptr) {
    k = state.linker->ResolveType(method->DexFile(), ins[1], &state);
  }
  if (k == nullptr) {
    ThrowTypeResolveError(state, method->DexFile(), ins[1]);
    return false;
  }
  if (k->klass == nullptr && state.linker != nullptr) {
    k->klass = state.linker->FindClass("Ljava/lang/Class;");
  }
  SetRef(frame, aa, reinterpret_cast<ObjHeader*>(k));
  return true;
}

bool JavaJitThrowOpcode(VMState& state, Frame& frame, uint32_t pc) {
  if (frame.method == nullptr) return false;
  const dex::CodeItem* code = frame.method->Code();
  if (code == nullptr || pc >= code->insns_size) return false;
  const uint16_t* ins = code->insns + pc;
  if ((ins[0] & 0xffu) != dex::kThrow) return false;
  const uint32_t aa = (ins[0] >> 8) & 0xffu;
  frame.dex_pc = pc;
  ObjHeader* ex = GetRef(frame, aa);
  if (ex == nullptr) {
    ThrowNullPointerException(state, "throw null");
    return false;
  }
  if (!CheckRef(state, frame, ex, aa, "throw")) return false;
  state.Throw(ex);
  return false;
}

bool JavaJitAputObjectOpcode(VMState& state, Frame& frame, uint32_t pc) {
  if (frame.method == nullptr) return false;
  const dex::CodeItem* code = frame.method->Code();
  if (code == nullptr || pc >= code->insns_size) return false;
  const uint16_t* ins = code->insns + pc;
  if ((ins[0] & 0xffu) != dex::kAputObject) return false;
  const uint32_t aa = (ins[0] >> 8) & 0xffu;
  const uint32_t arr_reg = ins[1] & 0xffu;
  const uint32_t idx_reg = (ins[1] >> 8) & 0xffu;
  frame.dex_pc = pc;
  ObjHeader* obj = GetRef(frame, arr_reg);
  if (obj == nullptr) {
    ThrowNullPointerException(state, "aput on null array");
    return false;
  }
  VArray* arr = static_cast<VArray*>(obj);
  int32_t idx = GetI(frame, idx_reg);
  if (static_cast<uint32_t>(idx) >= static_cast<uint32_t>(arr->length)) {
    ThrowArrayIndexOutOfBoundsException(state, idx, arr->length);
    return false;
  }
  ObjHeader* val = GetRef(frame, aa);
  if (val != nullptr) {
    if (state.heap != nullptr && !state.heap->IsHeapPointer(val)) {
      state.ThrowNew("Ljava/lang/NullPointerException;",
                     "aput-object with non-heap reference");
      return false;
    }
    VClass* comp = arr->klass != nullptr ? arr->klass->component_type : nullptr;
    if (comp != nullptr && val->klass != nullptr && !comp->IsAssignableFrom(val->klass)) {
      state.ThrowNew("Ljava/lang/ArrayStoreException;",
                     (val->klass->descriptor + " into " + arr->klass->descriptor));
      return false;
    }
  }
  arr->store_raw(idx, static_cast<uint64_t>(reinterpret_cast<uintptr_t>(val)));
  return true;
}

bool JavaJitMonitorEnterOpcode(VMState& state, Frame& frame, uint32_t pc) {
  if (frame.method == nullptr) return false;
  const dex::CodeItem* code = frame.method->Code();
  if (code == nullptr || pc >= code->insns_size) return false;
  const uint16_t* ins = code->insns + pc;
  if ((ins[0] & 0xffu) != dex::kMonitorEnter) return false;
  const uint32_t aa = (ins[0] >> 8) & 0xffu;
  frame.dex_pc = pc;
  ObjHeader* obj = GetRef(frame, aa);
  if (obj == nullptr) {
    ThrowNullPointerException(state, "monitor-enter on null");
    return false;
  }
  if (!CheckRef(state, frame, obj, aa, "monitor-enter")) return false;
  MonitorEnterImpl(state, obj);
  return !state.HasPendingException();
}

bool JavaJitMonitorExitOpcode(VMState& state, Frame& frame, uint32_t pc) {
  if (frame.method == nullptr) return false;
  const dex::CodeItem* code = frame.method->Code();
  if (code == nullptr || pc >= code->insns_size) return false;
  const uint16_t* ins = code->insns + pc;
  if ((ins[0] & 0xffu) != dex::kMonitorExit) return false;
  const uint32_t aa = (ins[0] >> 8) & 0xffu;
  frame.dex_pc = pc;
  ObjHeader* obj = GetRef(frame, aa);
  if (obj == nullptr) {
    ThrowNullPointerException(state, "monitor-exit on null");
    return false;
  }
  if (!CheckRef(state, frame, obj, aa, "monitor-exit")) return false;
  return MonitorExitImpl(state, obj);
}

bool JavaJitFillArrayDataOpcode(VMState& state, Frame& frame, uint32_t pc) {
  if (frame.method == nullptr) return false;
  const dex::CodeItem* code = frame.method->Code();
  if (code == nullptr || pc >= code->insns_size) return false;
  const uint16_t* ins = code->insns + pc;
  if ((ins[0] & 0xffu) != dex::kFillArrayData) return false;
  const uint32_t aa = (ins[0] >> 8) & 0xffu;
  frame.dex_pc = pc;
  ObjHeader* obj = GetRef(frame, aa);
  if (obj == nullptr) {
    ThrowNullPointerException(state, "fill-array-data on null");
    return false;
  }
  VArray* arr = static_cast<VArray*>(obj);
  int32_t payload_delta = static_cast<int32_t>(ins[1] | (ins[2] << 16));
  const uint16_t* payload = ins + payload_delta;
  if (payload_delta < 0 || pc + payload_delta >= code->insns_size ||
      payload[0] != dex::kArrayDataPayload) {
    ThrowIllegalArgumentException(state, "bad fill-array-data payload");
    return false;
  }
  uint32_t elem_width = payload[1];
  uint32_t size = static_cast<uint32_t>(payload[2]) | (static_cast<uint32_t>(payload[3]) << 16);
  if (static_cast<uint32_t>(arr->length) != size) {
    ThrowIllegalArgumentException(state, "fill-array-data length mismatch");
    return false;
  }
  const uint8_t* data = reinterpret_cast<const uint8_t*>(payload + 4);
  VClass* comp = arr->klass != nullptr ? arr->klass->component_type : nullptr;
  for (uint32_t i = 0; i < size; i++) {
    uint64_t raw = 0;
    for (uint32_t b = 0; b < elem_width && b < 8; b++) {
      raw |= static_cast<uint64_t>(data[i * elem_width + b]) << (8 * b);
    }
    uint64_t slot;
    if (comp == nullptr || comp->descriptor[0] == 'L' || comp->descriptor[0] == '[') {
      slot = 0;
    } else {
      switch (comp->primitive_type) {
        case 'Z':
        case 'B':
          slot = NarrowWrite(Narrow::kByte, raw);
          break;
        case 'S':
          slot = NarrowWrite(Narrow::kShort, raw);
          break;
        case 'C':
          slot = NarrowWrite(Narrow::kChar, raw);
          break;
        case 'J':
        case 'D':
          slot = raw;
          break;
        default:
          slot = NarrowWrite(Narrow::kWord, raw);
          break;
      }
    }
    arr->store_raw(i, slot);
  }
  return true;
}

bool JavaJitBackedgeCheck(VMState& state, ExecutionContext* context) {
  (void)context;
  if (__builtin_expect(state.execution_cancel_requested.load(std::memory_order_relaxed) ||
                           state.session_stop_requested.load(std::memory_order_relaxed),
                       0)) {
    return false;
  }
  if (__builtin_expect(g_stw_requested.load(std::memory_order_relaxed) ||
                           state.session_suspended.load(std::memory_order_relaxed),
                       0)) {
    GuestSafepointPoll();
    if (__builtin_expect(state.execution_cancel_requested.load(std::memory_order_relaxed) ||
                             state.session_stop_requested.load(std::memory_order_relaxed),
                         0)) {
      return false;
    }
  }
  return true;
}

int32_t JavaJitThrowNull(VMState& state, Frame& frame, int32_t what) {
  (void)frame;
  const char* msg = "null reference";
  switch (what) {
    case 0: msg = "array-length on null"; break;
    case 1: msg = "aget on null array"; break;
    case 2: msg = "aput on null array"; break;
    case 3: msg = "iget on null receiver"; break;
    case 4: msg = "iput on null receiver"; break;
    default: break;
  }
  ThrowNullPointerException(state, msg);
  return 0;
}

int32_t JavaJitThrowBounds(VMState& state, Frame& frame, int32_t idx, int32_t len) {
  (void)frame;
  ThrowArrayIndexOutOfBoundsException(state, idx, len);
  return 0;
}

}  // namespace nestvm::runtime
