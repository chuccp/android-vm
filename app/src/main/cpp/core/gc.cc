// GC 实现：根扫描 + 传递闭包 + 清扫
// 根清单对照 docs 02 章 6.6；解释器帧布局注意：
// Frame::regs 每字节码 vreg = 2 物理 uint32 槽，P(v) = regs[2v] | regs[2v+1]<<32，
// 引用即完整指针 —— 帧扫描按 64 位保守扫描。
//
// 自动 GC（docs 12 章 22.10）下的根面扩展（本轮）：
//   - 多 GuestTask 共享活跃帧集（frame_stack）——挂起 task 的帧随 fiber 冻结
//     在内，收集时全 task 不在运行态（单执行流泵：GC 触发点=分配失败的
//     allocator 入口，即安全点；其余 task 天然挂起）。
//   - 保守 C++ 栈扫描：解释器 pending_result、builtins 中间对象、ThrowNew
//     中转对象等仅存于 C++ 局部的引用（HandleScope 后置）——扫描本线程栈
//     + 挂起 GuestTask fiber 栈/寄存器保存区（经 memory/heap.cc 栈区枚举接缝）。
//   - 保守静态根扫描：仍存在的 nestvm 模块宿主/兼容全局。
//   - 钉住根（Heap::Pin）：预分配 OutOfMemoryError 单例（ART pre-allocated OOM）。
//   - framework 生命周期单例兜底：Looper/Queue 创建时显式 Pin；Looper->queue->
//     消息链经传递闭包一并保活。
//   - Thread.allThreads 静态数组经类静态根覆盖（挂起 task 的 Thread peer 保活）。
// SoftReference 清除语义后置（无 ReferenceProcessor，docs 02 章 6.10）。
#include "core/gc.h"

#include <algorithm>
#include <android/log.h>
#include <fcntl.h>
#include <unistd.h>

#include <pthread.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "core/class_linker.h"
#include "core/execution_context.h"
#include "core/interpreter.h"
#include "core/builtins_api/thread.h"
#include "core/vm_types.h"
#include "memory/heap.h"

#if defined(__ANDROID__)
#include <sys/system_properties.h>
#endif

#if defined(__APPLE__)
#include <mach-o/dyld.h>
#include <mach-o/getsect.h>
#else
#include <link.h>
#endif

// ASan（-fsanitize=address）栈/全局红区与保守扫描不兼容（线性读即 abort）：
// ASan 构建只走精确根（类/InternTable/帧/钉住根）——既有测试语义不变；
// 无 ASan 构建（设备 / 常规宿主测试）启用保守扫描（C++ 局部引用防线）。
#if defined(__has_feature)
#if __has_feature(address_sanitizer)
#define NESTVM_GC_ASAN 1
#endif
#endif
#if defined(__SANITIZE_ADDRESS__)
#define NESTVM_GC_ASAN 1
#endif
#ifndef NESTVM_GC_ASAN
#define NESTVM_GC_ASAN 0
#endif

namespace nestvm::gc {

using runtime::ObjHeader;
using runtime::VArray;
using runtime::VClass;
using runtime::VObject;
using runtime::VString;
using runtime::VMState;

namespace {

uint64_t g_gc_scan_bytes = 0;

// 标记器只在 CollectGarbage 内使用，全程持有 Heap 独占锁（GcExclusiveLock）：
// 一律走 *Locked 接口，不得调用取锁的公共接口（§8.1）。
// 平铺开放寻址指针集合：替代 std::unordered_set 逐节点 new/delete。
// 类数量可达 2 万+，每次 GC 重建 unordered_set 产生数万次小分配；GC 每轮
// 只需一次连续数组分配（键为不卸载的 VClass*）。
struct FlatPointerSet {
  std::vector<void*> slots;
  size_t used = 0;
  static size_t HashPtr(void* p) {
    uintptr_t x = reinterpret_cast<uintptr_t>(p) >> 4;
    x ^= x >> 33;
    x *= 0xff51afd7ed558ccdull;
    x ^= x >> 33;
    return static_cast<size_t>(x);
  }
  void Init(size_t expected) {
    size_t cap = 1024;
    while (cap < expected * 2 + 16) cap <<= 1;
    slots.assign(cap, nullptr);
    used = 0;
  }
  void Insert(void* p) {
    if (p == nullptr || slots.empty()) return;
    const size_t mask = slots.size() - 1;
    size_t i = HashPtr(p) & mask;
    while (slots[i] != nullptr) {
      if (slots[i] == p) return;
      i = (i + 1) & mask;
    }
    slots[i] = p;
    ++used;
  }
  bool Contains(void* p) const {
    if (p == nullptr || slots.empty()) return false;
    const size_t mask = slots.size() - 1;
    size_t i = HashPtr(p) & mask;
    while (slots[i] != nullptr) {
      if (slots[i] == p) return true;
      i = (i + 1) & mask;
    }
    return false;
  }
  size_t size() const { return used; }
};

struct Marker {
  mem::Heap* heap;
  // VClass 对象集合（判别类对象；null klass 兜底）。指向跨轮缓存的 class_set：
  // 类对象不卸载，集合内容仅随 DefineClass 追加，无需每轮拷贝/重建。
  const FlatPointerSet* class_set = nullptr;
  ObjHeader* class_class = nullptr;     // Ljava/lang/Class; 镜像类（O(1) 判别）
  // 标记位直接落在 Heap Region 的 mark_bits 位图上（与 ART mark bitmap
  // 同量级：每槽 O(1) 位读写，无哈希探测、无每轮大数组清零/重建）。
  std::vector<ObjHeader*> worklist;  // 同时保存全部已标对象，传递闭包后即 live 列表
  // 类引用布局缓存：Process 对每个存活对象都要取 klass 的引用字段偏移表，
  // 直接映射缓存避免每个对象重复做 IsHeapStartLockedFast / 标志位检查与
  // vector 间接访问。VClass 不卸载，指针与布局在 GC 期间稳定。
  struct ClassInfo {
    VClass* klass = nullptr;
    const uint32_t* offsets = nullptr;
    uint32_t count = 0;
    uint8_t kind = 0;  // 0=未命中 1=普通对象引用槽 2=引用数组 3=无引用/跳过
  };
  static constexpr size_t kClassCacheSize = 1024;
  ClassInfo class_cache[kClassCacheSize];

  void InitTables(size_t expected) {
    worklist.clear();
    worklist.reserve(expected + 1024);
  }

  __attribute__((always_inline)) inline void Mark(ObjHeader* obj) {
    if (obj == nullptr) return;
    if (!heap->MarkBitTestAndSetLocked(obj)) return;
    worklist.push_back(obj);
  }

  bool IsClass(const ObjHeader* obj) const {
    // 快速路径：VClass 对象（含 Class 自身）klass 槽均指向 class_class。
    // 普通实例的 klass 不可能是 class_class；仅极少数 klass 尚未挂载的
    // 类对象走 class_set 哈希兜底。
    if (class_class != nullptr && obj->klass == class_class) return true;
    if (obj->klass != nullptr) return false;
    return class_set != nullptr && class_set->Contains(const_cast<ObjHeader*>(obj)) != 0;
  }

  void MarkClass(VClass* k) {
    Mark(reinterpret_cast<ObjHeader*>(k));
    Mark(reinterpret_cast<ObjHeader*>(k->super_class));
    for (VClass* i : k->interfaces) Mark(reinterpret_cast<ObjHeader*>(i));
    Mark(reinterpret_cast<ObjHeader*>(k->component_type));
    // 类加载器（app loader 等：ClassLinker::Loaders 绑定对象，非类静态）
    Mark(reinterpret_cast<ObjHeader*>(k->class_loader));
    // 静态引用字段（按类型判别）
    for (size_t i = 0; i < k->static_fields.size() && i < k->static_storage.size(); i++) {
      const std::string& t = k->static_fields[i].type_descriptor;
      if (t[0] == 'L' || t[0] == '[') {
        Mark(k->static_storage[i].ref);
      }
    }
  }

  void Process(ObjHeader* obj) {
    if (obj == nullptr) return;
    VClass* k = obj->klass;
    // 所有类对象已在根阶段 MarkClass 标记并扫描其静态引用/父类/接口/loader，
    // worklist 中的 VClass 无需再次处理（省去每个类一次重复 MarkClass）。
    if (__builtin_expect(class_class != nullptr && k == class_class, 0)) return;
    if (__builtin_expect(k == nullptr, 0)) {
      if (class_set != nullptr && class_set->Contains(obj) != 0) return;  // 早期无 class_class 的类对象
      return;
    }
    const size_t cache_idx =
        ((reinterpret_cast<uintptr_t>(k) >> 4) * 2654435761u >> 12) & (kClassCacheSize - 1);
    ClassInfo& ci = class_cache[cache_idx];
    if (__builtin_expect(ci.klass != k, 0)) {
      // 冷路径：校验 klass 形态（伪 VClass 指针防护）并准备/读取布局。
      const bool klass_ok = class_class != nullptr && heap->IsHeapStartLockedFast(k) &&
                            k->klass == class_class;
      if (__builtin_expect(!klass_ok, 0) &&
          (class_set == nullptr || class_set->Contains(k) == 0)) {
        uint64_t w[6] = {0};
        std::memcpy(w, obj, sizeof(w));
        __android_log_print(ANDROID_LOG_ERROR, "NestVmGcBadClass",
                            "obj=%p k=%p obj_size=%zu k_size=%zu kw0=%p kw1=%p "
                            "w0=%p w1=%p w2=%p w3=%p w4=%p w5=%p",
                            obj, k, heap->AllocationSizeLocked(obj),
                            heap->AllocationSizeLocked(k),
                            k ? reinterpret_cast<void*>(*reinterpret_cast<uintptr_t*>(k)) : nullptr,
                            k ? reinterpret_cast<void*>(*reinterpret_cast<uintptr_t*>(
                                    reinterpret_cast<uint8_t*>(k) + 8)) : nullptr,
                            reinterpret_cast<void*>(w[0]), reinterpret_cast<void*>(w[1]),
                            reinterpret_cast<void*>(w[2]), reinterpret_cast<void*>(w[3]),
                            reinterpret_cast<void*>(w[4]), reinterpret_cast<void*>(w[5]));
        return;
      }
      ci.klass = k;
      ci.offsets = nullptr;
      ci.count = 0;
      if (k->is_array) {
        ci.kind = (k->component_type != nullptr &&
                   (k->component_type->descriptor[0] == 'L' ||
                    k->component_type->descriptor[0] == '['))
                      ? 2
                      : 3;
      } else if (k->is_primitive) {
        ci.kind = 3;
      } else {
        if (!k->gc_ref_offsets_ready) {
          k->gc_ref_offsets_ready = true;
          k->gc_ref_field_offsets.clear();
          for (VClass* c = k; c != nullptr; c = c->super_class) {
            for (auto& f : c->instance_fields) {
              if (f.is_static) continue;
              const std::string& t = f.type_descriptor;
              if (!t.empty() && (t[0] == 'L' || t[0] == '[')) {
                k->gc_ref_field_offsets.push_back(
                    static_cast<uint32_t>(sizeof(ObjHeader) + f.offset));
              }
            }
          }
        }
        ci.offsets = k->gc_ref_field_offsets.data();
        ci.count = static_cast<uint32_t>(k->gc_ref_field_offsets.size());
        ci.kind = ci.count != 0 ? 1 : 3;
      }
    }
    if (ci.kind == 3) return;
    if (ci.kind == 2) {
      VArray* arr = reinterpret_cast<VArray*>(obj);
      auto** refs = reinterpret_cast<ObjHeader**>(arr->data());
      for (int32_t i = 0; i < arr->length; i++) Mark(refs[i]);
      return;
    }
    uint8_t* base = reinterpret_cast<uint8_t*>(obj);
    const uint32_t* offsets = ci.offsets;
    const uint32_t n = ci.count;
    for (uint32_t i = 0; i < n; ++i) {
      Mark(*reinterpret_cast<ObjHeader**>(base + offsets[i]));
    }
  }
};

// 外部根提供者（桥接层登记表；见 gc.h）。Marker 定义之后才能做 thunk。
// 多提供者互不覆盖（点击登记表 / Dialog 窗口登记表各自注册）。
// VM 级注册表（§7.3）：不再是 thread_local —— GC owner 必须枚举全部 Carrier
// 安装的外部根访问器；只看本线程那一份会漏标其他 M 持有的桥接引用。
std::mutex g_external_root_mu;
struct ExternalRootEntry {
  ExternalRootVisitorFn fn = nullptr;
  void* ctx = nullptr;
  void* heap = nullptr;  // nullptr = 旧单会话/测试口径（参与任意堆 GC）
};
std::vector<ExternalRootEntry> g_external_root_visitors;
// 全局 GC 串行锁：STW 标志/屏障是进程级，多会话堆共存时同一时刻只允许一个
// CollectGarbage 走 Mark/Sweep；另一会话的 GC 请求排队等待。
std::mutex g_gc_serial_mu;

void MarkExternalRoot(void* mark_ctx, void* obj) {
  static_cast<Marker*>(mark_ctx)->Mark(reinterpret_cast<ObjHeader*>(obj));
}

// ---- 保守栈扫描（ASan 构建关闭：红区不兼容，见上方宏）----
#if !NESTVM_GC_ASAN

struct StackBounds {
  uintptr_t base = 0;  // 低地址（含）
  uintptr_t top = 0;   // 高地址（不含）
};

// 本线程宿主栈界（macOS pthread_get_stackaddr_np；bionic/Linux pthread_getattr_np）
StackBounds HostStackBounds() {
  StackBounds b;
#if defined(__APPLE__)
  void* top = pthread_get_stackaddr_np(pthread_self());
  size_t sz = pthread_get_stacksize_np(pthread_self());
  if (top == nullptr || sz == 0) return b;
  b.top = reinterpret_cast<uintptr_t>(top);
  b.base = b.top - sz;
#else
  pthread_attr_t attr;
  if (pthread_getattr_np(pthread_self(), &attr) != 0) return b;
  void* base = nullptr;
  size_t sz = 0;
  if (pthread_attr_getstack(&attr, &base, &sz) == 0 && base != nullptr && sz > 0) {
    b.base = reinterpret_cast<uintptr_t>(base);
    b.top = b.base + sz;
  }
  pthread_attr_destroy(&attr);
#endif
  return b;
}

// 可读 VMA 表（保守扫描裁剪，Linux/Android）：区间提供方给出的范围可能跨
// 非可读页——bionic pthread_attr_getstack 的 stackaddr 落在前置 guard 页
// （PROT_NONE，实证：SEGV_ACCERR @ guard 页基址，fp 形参槽 base=guard、
// bytes=栈尺寸）；16KB 对齐库的可写 PT_LOAD 也跨 "page size compat" ---p 洞。
// 保守扫描只读可读 VMA（对照 Boehm data-segment clipping / ART stack walk
// 不触 guard 页）——语义修复，非信号兜底。macOS pthread_getstack 口径不含
// guard 页（宿主既有测试行为不变：vma 表为空 = 不裁剪）。
struct ReadableVma {
  uintptr_t lo;
  uintptr_t hi;
};
thread_local std::vector<ReadableVma> g_readable_vmas;
// /proc/self/maps 文本缓冲跨轮复用（clear 保留 capacity），避免每轮 GC
// 重新分配 ~64KB 临时串；内容仍每轮重读重建，不缓存区间表（防陈旧映射）。
thread_local std::string g_maps_text;

void LoadReadableVmas() {
  g_readable_vmas.clear();
#if !defined(__APPLE__)
  // 直接 read(2) 读 /proc/self/maps：GC 期间 fd 可能紧张，stdio fopen 失败会
  // 留下空表并让 ScanRangeWords 退回不裁剪的原样扫描（读到 guard/空洞页会
  // SIGSEGV_MAPERR）。失败时保留空表即可，但 ScanRangeWords 必须跳过而不是裸扫。
  int fd = ::open("/proc/self/maps", O_RDONLY | O_CLOEXEC);
  if (fd < 0) return;
  g_maps_text.clear();
  if (g_maps_text.capacity() < 64 * 1024) g_maps_text.reserve(64 * 1024);
  char buf[16384];
  ssize_t n = 0;
  while ((n = ::read(fd, buf, sizeof(buf))) > 0) {
    g_maps_text.append(buf, static_cast<size_t>(n));
  }
  ::close(fd);
  // 手写十六进制解析：/proc/self/maps 每行 "lo-hi perms ..."。
  // 之前每行 sscanf+find 在 TCG 模拟下 ~35-40ms/GC，这里避免格式化解析与二次扫描。
  auto hex_digit = [](char c) -> unsigned {
    return static_cast<unsigned>(c <= '9' ? c - '0' : (c | 0x20) - 'a' + 10);
  };
  const char* p = g_maps_text.c_str();
  const char* end = p + g_maps_text.size();
  while (p < end) {
    uintptr_t lo = 0, hi = 0;
    while (p < end && *p != '-') lo = (lo << 4) | hex_digit(*p++);
    if (p < end) ++p;
    while (p < end && *p != ' ') hi = (hi << 4) | hex_digit(*p++);
    while (p < end && *p == ' ') ++p;
    if (p < end && *p == 'r' && hi > lo) g_readable_vmas.push_back({lo, hi});
    while (p < end && *p != '\n') ++p;
    if (p < end) ++p;
  }
#endif
}

// 当前精确 SP（aarch64）；保守扫描从函数帧最底部开始，确保序言保存的
// callee-saved 寄存器（可能位于局部变量 &marker 以下）也被覆盖。
uintptr_t CurrentStackPointerForScan() {
#if defined(__aarch64__)
  uintptr_t sp = 0;
  __asm__ volatile("mov %0, sp" : "=r"(sp));
  return sp;
#else
  volatile char anchor = 0;
  return reinterpret_cast<uintptr_t>(&anchor);
#endif
}

void ScanWordsIn(const void* base, const void* end_ptr, Marker& m) {
  uintptr_t p = (reinterpret_cast<uintptr_t>(base) + 7u) & ~static_cast<uintptr_t>(7u);
  uintptr_t end = reinterpret_cast<uintptr_t>(end_ptr);
  for (; p + sizeof(void*) <= end; p += sizeof(void*)) {
    const uintptr_t w = *reinterpret_cast<const uintptr_t*>(p);
    if (w == 0 || (w & 15u) != 0) continue;
    if (!m.heap->MaybeHeapAddressLocked(w)) continue;
    m.Mark(reinterpret_cast<ObjHeader*>(w));
  }
}

void ScanRangeWords(const void* base, size_t bytes, Marker& m) {
  // 8 字节对齐保守扫描：命中堆起点即标记（假阳性=多保活，无害）。
  // 可读 VMA 裁剪（见 LoadReadableVmas）：非可读页跳过（不读、不崩）。
  uintptr_t lo = reinterpret_cast<uintptr_t>(base);
  uintptr_t hi = lo + bytes;
  if (g_readable_vmas.empty()) {
#if defined(__APPLE__)
    ScanWordsIn(base, reinterpret_cast<const void*>(hi), m);
#endif
    // Android/Linux：ms 表不可用时宁可少扫（漏标风险）也不跨 guard/空洞页裸读。
    return;
  }
  for (const ReadableVma& v : g_readable_vmas) {
    if (v.hi <= lo || v.lo >= hi) continue;
    uintptr_t s = v.lo > lo ? v.lo : lo;
    uintptr_t e = v.hi < hi ? v.hi : hi;
    if (s < e) {
      g_gc_scan_bytes += static_cast<uint64_t>(e - s);
      ScanWordsIn(reinterpret_cast<const void*>(s), reinterpret_cast<const void*>(e), m);
    }
  }
}

void AddStackRange(void* base, size_t bytes, void* arg) {
  auto* out = static_cast<std::vector<std::pair<void*, size_t>>*>(arg);
  if (base != nullptr && bytes > 0) out->emplace_back(base, bytes);
}

// ---- 静态根扫描（nestvm 模块 .data/.bss 全局；Boehm 静态根同款）----
// 模块静态段区间在进程生命周期内不变：一次性枚举并缓存区间，每轮只按缓存
// 区间扫描，省掉每轮 dl_iterate_phdr 遍历全部已加载模块的开销。
#if defined(__APPLE__)
void ScanImageStaticRoots(void (*visit)(void*, size_t, void*), void* arg) {
  static std::vector<std::pair<void*, size_t>> ranges;
  static std::once_flag once;
  std::call_once(once, [] {
    // 宿主测试：全 TU 链进主可执行；设备（bionic）走 dl_iterate 路径。
    // 64 位进程：按 mach_header_64 取段（getsectiondata 仅 64 位签名可用）。
    const mach_header* hdr = _dyld_get_image_header(0);
    if (hdr == nullptr || hdr->magic != MH_MAGIC_64) return;
    const mach_header_64* hdr64 = reinterpret_cast<const mach_header_64*>(hdr);
    unsigned long sz = 0;
    const char* sects[][2] = {{"__DATA", "__data"},
                              {"__DATA", "__bss"},
                              {"__DATA", "__common"},
                              {"__DATA_CONST", "__data"}};
    for (auto& s : sects) {
      uint8_t* p = getsectiondata(hdr64, s[0], s[1], &sz);
      if (p != nullptr && sz > 0) ranges.emplace_back(p, static_cast<size_t>(sz));
    }
  });
  for (const auto& [b, n] : ranges) visit(b, n, arg);
}
#else
int PhdrStaticRoots(dl_phdr_info* info, size_t, void* arg) {
  // 仅 nestvm 模块（设备全局在 libnestvm.so；避免扫 ART/libc 数据面噪声）
  if (info->dlpi_name == nullptr || std::strstr(info->dlpi_name, "nestvm") == nullptr) return 0;
  auto* out = static_cast<std::vector<std::pair<void*, size_t>>*>(arg);
  for (int i = 0; i < info->dlpi_phnum; i++) {
    const ElfW(Phdr)& ph = info->dlpi_phdr[i];
    if (ph.p_type == PT_LOAD && (ph.p_flags & PF_W) != 0 && ph.p_memsz > 0) {
      out->emplace_back(reinterpret_cast<void*>(info->dlpi_addr + ph.p_vaddr),
                        static_cast<size_t>(ph.p_memsz));
    }
  }
  return 0;
}
void ScanImageStaticRoots(void (*visit)(void*, size_t, void*), void* arg) {
  static std::vector<std::pair<void*, size_t>> ranges;
  static std::once_flag once;
  std::call_once(once, [] { dl_iterate_phdr(PhdrStaticRoots, &ranges); });
  for (const auto& [b, n] : ranges) visit(b, n, arg);
}
#endif

// 保守静态根扫描回调上下文：直接按缓存区间扫描，省去每轮临时 vector。
struct StaticRootScanCtx {
  Marker* m;
};
void ScanStaticRootsRange(void* base, size_t bytes, void* arg) {
  if (base == nullptr || bytes == 0) return;
  auto* ctx = static_cast<StaticRootScanCtx*>(arg);
  ScanRangeWords(base, bytes, *ctx->m);
}

#endif  // !NESTVM_GC_ASAN

// 重入护栏：GC 过程中的分配失败不再触发新一轮（22.10「等待在跑 GC」的
// 单流同步落法——无并发收集者，防递归）。
// VM 级（§7.3）：标志挂在 VMState.gc_in_progress —— 多 Carrier 下「已有 GC
// owner」必须让后来者立刻返回，不能各线程各看各的 thread_local。Safepoint/
// epoch 与 owner 选举落地后（§9.4）由选举接管，本标志是其最小前身。
std::mutex g_gc_done_mu;
std::condition_variable g_gc_done_cv;
std::mutex g_state_root_mu;
std::vector<StateRootVisitorFn> g_state_root_visitors;

struct GcInProgressGuard {
  std::atomic<bool>& flag;
  explicit GcInProgressGuard(std::atomic<bool>& f) : flag(f) { flag.store(true); }
  ~GcInProgressGuard() {
    {
      std::lock_guard<std::mutex> lk(g_gc_done_mu);
      flag.store(false, std::memory_order_release);
    }
    g_gc_done_cv.notify_all();
  }
};

void MarkGuestVmStateRoots(void* ctx, ExternalMarkFn mark, void* mark_ctx) {
  auto* state = static_cast<runtime::VMState*>(ctx);
  if (state == nullptr) return;
  auto* guest = &state->guest;
  for (const auto& [view, entry] : guest->view.click_entries) {
    (void)view;
    if (entry.listener != nullptr) mark(mark_ctx, entry.listener);
    if (entry.long_listener != nullptr) mark(mark_ctx, entry.long_listener);
    for (ObjHeader* watcher : entry.text_watchers) {
      if (watcher != nullptr) mark(mark_ctx, watcher);
    }
  }
  for (const runtime::PopupRef& popup : guest->view.popup_refs) {
    if (popup.popup != nullptr) mark(mark_ctx, popup.popup);
    if (popup.anchor != nullptr) mark(mark_ctx, popup.anchor);
  }
  if (guest->services.input_method_manager != nullptr) {
    mark(mark_ctx, guest->services.input_method_manager);
  }
  for (const auto& [op_id, op] : guest->services.deferred_service_ops) {
    (void)op_id;
    if (op.context != nullptr) mark(mark_ctx, op.context);
    if (op.intent != nullptr) mark(mark_ctx, op.intent);
    if (op.connection != nullptr) mark(mark_ctx, op.connection);
    if (op.component_name != nullptr) mark(mark_ctx, op.component_name);
  }
  for (const auto& [descriptor, service] : guest->services.service_records) {
    (void)descriptor;
    if (service.instance != nullptr) mark(mark_ctx, service.instance);
    if (service.foreground_notification != nullptr) {
      mark(mark_ctx, service.foreground_notification);
    }
    if (service.last_bind_intent != nullptr) mark(mark_ctx, service.last_bind_intent);
    if (service.last_binder != nullptr) mark(mark_ctx, service.last_binder);
    for (const runtime::GuestServiceBinding& binding : service.bindings) {
      if (binding.connection != nullptr) mark(mark_ctx, binding.connection);
      if (binding.binder != nullptr) mark(mark_ctx, binding.binder);
      if (binding.intent != nullptr) mark(mark_ctx, binding.intent);
    }
  }
  std::vector<StateRootVisitorFn> state_visitors;
  {
    std::lock_guard<std::mutex> lk(g_state_root_mu);
    state_visitors = g_state_root_visitors;
  }
  for (StateRootVisitorFn fn : state_visitors) {
    if (fn != nullptr) fn(*state, mark, mark_ctx);
  }
}

}  // namespace

// 进程级 GC 串行锁访问器：维护型 STW（builtins_thread.cc 的
// RunWithMaintenanceStw）需要与 CollectGarbage 共用同一把锁，避免两套 STW
// 交叉解除对方的 safepoint 屏障。g_gc_serial_mu 在匿名命名空间内，只能经此
// 导出。
std::mutex& GcSerialMutex() { return g_gc_serial_mu; }

void GcAttach(VMState& state) {
  if (state.heap == nullptr) return;
  // 清理同一 Heap 地址可能残留的旧会话 visitor（栈上 Heap 地址复用安全），
  // 不清其他常驻 AppProcess 的 visitor。
  {
    std::lock_guard<std::mutex> lk(g_external_root_mu);
    g_external_root_visitors.erase(
        std::remove_if(g_external_root_visitors.begin(), g_external_root_visitors.end(),
                       [&](const ExternalRootEntry& e) { return e.heap == state.heap; }),
        g_external_root_visitors.end());
  }
  AddExternalRootVisitorForHeap(state.heap, &MarkGuestVmStateRoots, &state);
  state.heap->SetGcTrigger(
      [](void* ctx) {
        CollectGarbage(*static_cast<VMState*>(ctx));
      },
      &state);
}

void GcDetach(VMState& state) {
  if (state.heap == nullptr) return;
  state.heap->SetGcTrigger(nullptr, nullptr);
  std::lock_guard<std::mutex> lk(g_external_root_mu);
  g_external_root_visitors.erase(
      std::remove_if(g_external_root_visitors.begin(), g_external_root_visitors.end(),
                     [&](const ExternalRootEntry& e) { return e.heap == state.heap; }),
      g_external_root_visitors.end());
}

namespace {
std::mutex g_stw_mu;
bool (*g_begin_stw)() = nullptr;
void (*g_end_stw)() = nullptr;
}  // namespace

void SetGcStwHooks(bool (*begin)(), void (*end)()) {
  std::lock_guard<std::mutex> lk(g_stw_mu);
  g_begin_stw = begin;
  g_end_stw = end;
}

void SetExternalRootVisitor(ExternalRootVisitorFn fn, void* ctx) {
  std::lock_guard<std::mutex> lk(g_external_root_mu);
  g_external_root_visitors.clear();
  if (fn != nullptr) g_external_root_visitors.push_back(ExternalRootEntry{fn, ctx, nullptr});
}

void ResetExternalRootVisitors() {
  std::lock_guard<std::mutex> lk(g_external_root_mu);
  g_external_root_visitors.clear();
}

void AddExternalRootVisitor(ExternalRootVisitorFn fn, void* ctx) {
  if (fn == nullptr) return;
  std::lock_guard<std::mutex> lk(g_external_root_mu);
  for (const auto& entry : g_external_root_visitors) {
    if (entry.heap == nullptr && entry.fn == fn && entry.ctx == ctx) return;
  }
  g_external_root_visitors.push_back(ExternalRootEntry{fn, ctx, nullptr});
}

void AddExternalRootVisitorForHeap(void* heap, ExternalRootVisitorFn fn, void* ctx) {
  if (fn == nullptr || heap == nullptr) return;
  std::lock_guard<std::mutex> lk(g_external_root_mu);
  for (const auto& entry : g_external_root_visitors) {
    if (entry.heap == heap && entry.fn == fn && entry.ctx == ctx) return;
  }
  g_external_root_visitors.push_back(ExternalRootEntry{fn, ctx, heap});
}

void RemoveExternalRootVisitorForHeap(void* heap, ExternalRootVisitorFn fn, void* ctx) {
  std::lock_guard<std::mutex> lk(g_external_root_mu);
  g_external_root_visitors.erase(
      std::remove_if(g_external_root_visitors.begin(), g_external_root_visitors.end(),
                     [&](const ExternalRootEntry& e) {
                       return e.heap == heap && e.fn == fn && e.ctx == ctx;
                     }),
      g_external_root_visitors.end());
}

void RemoveExternalRootVisitor(ExternalRootVisitorFn fn, void* ctx) {
  std::lock_guard<std::mutex> lk(g_external_root_mu);
  g_external_root_visitors.erase(
      std::remove_if(g_external_root_visitors.begin(), g_external_root_visitors.end(),
                     [&](const ExternalRootEntry& e) {
                       return e.heap == nullptr && e.fn == fn && e.ctx == ctx;
                     }),
      g_external_root_visitors.end());
}

namespace {
// 类对象不卸载（键为不卸载的 VClass*）：类快照、class_set 与 Class 镜像
// 跨轮缓存，仅当快照内容变化（DefineClass 追加类）或换 VMState/linker 时
// 重建，省去每轮复制全部类指针与重建数万槽位开放寻址表。GC 由
// g_gc_serial_mu 串行执行，访问缓存无需额外加锁。
struct ClassRootCache {
  const void* linker = nullptr;
  std::vector<VClass*> snapshot;
  FlatPointerSet class_set;
  ObjHeader* class_class = nullptr;
};
ClassRootCache g_class_root_cache;
}  // namespace

size_t CollectGarbage(VMState& state) {
  mem::Heap* heap = state.heap;
  if (heap == nullptr || state.linker == nullptr) return 0;
  const auto gc_started = std::chrono::steady_clock::now();
  // 当前(GC owner)线程的 callee-saved 寄存器快照：保守栈扫描看不到寄存器里的
  // 引用，而 CollectGarbage 的序言也可能把调用方寄存器保存到 &marker 以下。
  uint64_t self_saved_regs[runtime::ExecutionContext::kGcSavedRegWords] = {};
  runtime::CaptureCalleeSavedRegisters(self_saved_regs);
  // 已有 GC owner 在跑：并发请求不启动第二个 owner（§14.3），等待本轮 GC
  // 结束后返回 0，让分配失败重试链复用这轮 GC 的回收结果（ART
  // AllocateInternalWithGc 的 WaitForGC 语义）。等待期间标记
  // blocked_at_safepoint，避免 owner 的 STW 屏障反过来等本线程。
  bool expected = false;
  if (!state.gc_in_progress.compare_exchange_strong(expected, true)) {
    runtime::ExecutionContext* ec = runtime::CurrentExecutionContext();
    bool prev_blocked = false;
    if (ec != nullptr) {
      runtime::SaveGcRegisters(ec);
      runtime::RecordCurrentGuestStackTopForGc();
      prev_blocked = ec->blocked_at_safepoint.exchange(true, std::memory_order_acq_rel);
    }
    {
      std::unique_lock<std::mutex> lk(g_gc_done_mu);
      g_gc_done_cv.wait(lk, [&state] {
        return !state.gc_in_progress.load(std::memory_order_acquire);
      });
    }
    if (ec != nullptr) {
      ec->blocked_at_safepoint.store(prev_blocked, std::memory_order_release);
      if (!prev_blocked) runtime::ClearGcRegisters(ec);
    }
    return 0;
  }
  GcInProgressGuard gc_guard(state.gc_in_progress);  // 早退路径也复位
  // 多会话：不同 VMState 的堆可同时存活；进程级 STW 标志/屏障要求 GC 串行。
  std::lock_guard<std::mutex> gc_serial(g_gc_serial_mu);
  // 全局 STW 屏障（§9.4）：多 Carrier 下先让全部 P 到达同一 epoch 并选举 owner。
  bool (*begin_stw)() = nullptr;
  void (*end_stw)() = nullptr;
  {
    std::lock_guard<std::mutex> lk(g_stw_mu);
    begin_stw = g_begin_stw;
    end_stw = g_end_stw;
  }
  if (begin_stw != nullptr && !begin_stw()) return 0;  // 已有 owner：按 epoch 合并
  struct StwEndGuard {
    void (*fn)();
    ~StwEndGuard() {
      if (fn != nullptr) fn();
    }
  } stw_end{end_stw};
  // GC owner 持 Heap 独占锁全程（§8.1）：标记与清扫期只走 *Locked 接口。
  // 分配路径触发 GC 前已释放 mu_；本线程持锁期间再进公共 API 会被 DEBUG 断言
  // 识别为自锁，嵌套分配直接返回 nullptr。
  mem::Heap::GcExclusiveLock gc_lock(*heap);
  const auto t_after_lock = std::chrono::steady_clock::now();
  size_t used_before = heap->bytes_allocated_locked();

  Marker m{heap, nullptr, nullptr, {}};
  heap->ClearMarkBitsLocked();
  const size_t live_before_gc = heap->live_count_locked();

  // 类对象集合（用于判别 VClass）。先取快照：并发 DefineClass 的
  // all_classes_.push_back 可能重分配底层数组。快照与缓存完全一致时
  // 直接复用缓存的 class_set/Class 镜像（结果等价于每轮重建）。
  std::vector<VClass*> all_classes_snapshot = state.linker->AllClassesSnapshot();
  ClassRootCache& class_cache = g_class_root_cache;
  if (class_cache.linker != state.linker || class_cache.snapshot != all_classes_snapshot) {
    class_cache.linker = state.linker;
    class_cache.snapshot = all_classes_snapshot;
    class_cache.class_set.Init(all_classes_snapshot.size() + 64);
    class_cache.class_class = nullptr;
    for (VClass* k : all_classes_snapshot) {
      class_cache.class_set.Insert(k);
      if (k != nullptr && k->descriptor == "Ljava/lang/Class;") {
        class_cache.class_class = reinterpret_cast<ObjHeader*>(k);
      }
    }
  }
  m.class_set = &class_cache.class_set;
  m.class_class = class_cache.class_class;

  const auto gct0 = std::chrono::steady_clock::now();
  // 类快照就绪后再预留 worklist 容量：此时 class_set 已含全部类对象，
  // 预留 = 上次存活数 + 本轮类对象数 + 余量，避免标记期 vector 扩容拷贝。
  m.InitTables(live_before_gc + m.class_set->size() + 4096);

  // 根：全部类（含其静态引用 + class_loader）
  for (VClass* k : all_classes_snapshot) m.MarkClass(k);
  const auto gct_classes = std::chrono::steady_clock::now();

  // 根：驻留字符串
  for (auto& [key, str] : state.intern->entries()) {
    m.Mark(reinterpret_cast<ObjHeader*>(str));
  }

  // 根：pending exception（当前上下文 + 宿主后备槽；其余任务上下文见下方枚举）
  m.Mark(state.pending_exception);
  m.Mark(state.pending_exception.Fallback());

  // 根：钉住根（预分配 OOM 单例等；传递闭包含其 klass/detailMessage）
  for (void* p : heap->PinnedLocked()) m.Mark(reinterpret_cast<ObjHeader*>(p));

  // 根：外部登记表（桥接层 View 点击 listener 等；非 guest 堆内引用）
  {
    std::lock_guard<std::mutex> lk(g_external_root_mu);
    for (const auto& entry : g_external_root_visitors) {
      if (entry.heap != nullptr && entry.heap != heap) continue;
      entry.fn(entry.ctx, &MarkExternalRoot, &m);
    }
  }

  const auto gct_after_class_roots = std::chrono::steady_clock::now();
  // 根：解释器帧（保守扫描 64 位槽对）。多 Carrier 下帧集按 GuestTask 分槽
  // （docs §7.1/§7.2）：必须枚举 VM 级注册表的全部存活任务上下文 + 宿主后备槽，
  // 只看当前上下文会漏掉 safepoint 上挂起 task 的整条帧链（fiber 冻结）。
  {
    struct FrameScan {
      Marker* m;
      mem::Heap* heap;
      VMState* state = nullptr;
      void Scan(const std::vector<runtime::Frame*>& stack) const {
        for (runtime::Frame* f : stack) {
          if (f == nullptr) continue;
          for (size_t i = 0; i + 1 < f->regs.size(); i += 2) {
            uintptr_t v = static_cast<uintptr_t>(f->regs[i]) |
                          (static_cast<uintptr_t>(f->regs[i + 1]) << 32);
            m->Mark(reinterpret_cast<ObjHeader*>(v));
          }
        }
      }
    } fs{&m, heap, &state};
    fs.Scan(state.frame_stack.get());
    fs.Scan(state.frame_stack.Fallback());
    runtime::ForEachExecutionContext(
        [](runtime::ExecutionContext* ctx, void* arg) {
          const FrameScan* scan = static_cast<const FrameScan*>(arg);
          if (ctx == nullptr || ctx->state != scan->state) return;
          scan->Scan(ctx->frame_stack);
          scan->m->Mark(ctx->pending_exception);
          const uint32_t n = ctx->gc_saved_reg_count.load(std::memory_order_acquire);
          const uint32_t limit = static_cast<uint32_t>(runtime::ExecutionContext::kGcSavedRegWords);
          for (uint32_t i = 0; i < n && i < limit; ++i) {
            scan->m->Mark(reinterpret_cast<ObjHeader*>(ctx->gc_saved_regs[i]));
          }
        },
        &fs);
  }

  const auto gct_frames = std::chrono::steady_clock::now();
#if !NESTVM_GC_ASAN
  // 可读 VMA 表重建（本轮保守扫描裁剪；见 LoadReadableVmas 注释）
  LoadReadableVmas();
  const auto gct_vma_ready = std::chrono::steady_clock::now();
  g_gc_scan_bytes = 0;
  // 根：保守 C++ 栈扫描（builtins/解释器/异常中转的局部引用防线）。
  // 本上下文：&marker 向上至栈顶（栈向下增长，调用方帧全在其上）；
  // 在 fiber 上时宿主栈整体补扫（调度器/RunGuestMain 帧冻结在宿主栈）；
  // 挂起 GuestTask 的 fiber 栈 + ucontext 保存区经栈区枚举接缝全量扫描。
  {
    char marker = 0;  // 取址=当前 SP 近似（本帧在栈上恒有存储）
    const void* sp = &marker;
    StackBounds host = HostStackBounds();
    uintptr_t sp_addr = reinterpret_cast<uintptr_t>(sp);
    std::vector<std::pair<void*, size_t>> ranges;
    mem::VisitGlobalStackRanges(&AddStackRange, &ranges);
    bool on_fiber = false;
    for (auto& [b, n] : ranges) {
      uintptr_t lo = reinterpret_cast<uintptr_t>(b);
      if (sp_addr >= lo && sp_addr < lo + n) on_fiber = true;
    }
    if (host.top > host.base) {
      if (on_fiber) {
        // 宿主栈全量（调度面冻结帧；低于当前 SP 的残区仅过度保活，无害）
        ScanRangeWords(reinterpret_cast<const void*>(host.base), host.top - host.base, m);
      } else if (sp_addr >= host.base && sp_addr < host.top) {
        uintptr_t scan_lo = sp_addr;
        const uintptr_t real_sp = CurrentStackPointerForScan();
        if (real_sp < scan_lo && real_sp >= host.base) scan_lo = real_sp;
        ScanRangeWords(reinterpret_cast<const void*>(scan_lo), host.top - scan_lo, m);
      }
    }
    for (auto& [b, n] : ranges) ScanRangeWords(b, n, m);
    // 本(GC owner)线程 callee-saved 寄存器快照（保守栈扫描不可见部分）。
    ScanWordsIn(self_saved_regs, self_saved_regs + runtime::ExecutionContext::kGcSavedRegWords, m);
  }

  const auto gct_stacks = std::chrono::steady_clock::now();
  const uint64_t stack_scan_bytes = g_gc_scan_bytes;
  // 根：保守静态根扫描（仍存在的纯宿主/兼容全局；Guest 侧表由
  // GuestVmState 拥有，池对象在回收入池时显式 Pin）。
  {
    StaticRootScanCtx statics{&m};
    ScanImageStaticRoots(&ScanStaticRootsRange, &statics);
  }
#endif  // !NESTVM_GC_ASAN
  const auto gct_statics = std::chrono::steady_clock::now();

  // Looper/MessageQueue 在 AllocLooper 创建时显式 Pin（见 framework_os.cc），
  // 已由上面的钉住根统一标记；不再每轮全堆扫描 40 万对象只为找 Looper。

  const auto gct_roots_done = std::chrono::steady_clock::now();
  // 传递闭包（按下标遍历：Process 新 Mark 的对象追加到 worklist 尾部；
  // 结束后 worklist 本身即全部存活对象列表，无需再复制）
  for (size_t i = 0; i < m.worklist.size(); ++i) {
    m.Process(m.worklist[i]);
  }

  const auto t_after_mark = std::chrono::steady_clock::now();
#if defined(__ANDROID__)
  {
    char hv[PROP_VALUE_MAX] = {};
    if (__system_property_get("debug.nestvm.gchist", hv) > 0 && hv[0] == '1') {
      std::unordered_map<VClass*, uint32_t> counts;
      counts.reserve(512);
      for (ObjHeader* o : m.worklist) {
        if (o == nullptr) continue;
        counts[o->klass]++;
      }
      std::vector<std::pair<uint32_t, VClass*>> top;
      top.reserve(counts.size());
      for (auto& kv : counts) top.push_back({kv.second, kv.first});
      std::sort(top.begin(), top.end(),
                [](const auto& a, const auto& b) { return a.first > b.first; });
      std::string hist;
      for (size_t i = 0; i < top.size() && i < 18; ++i) {
        VClass* k = top[i].second;
        char buf[192];
        std::snprintf(buf, sizeof(buf), " %s=%u",
                      k != nullptr ? k->descriptor.c_str() : "?",
                      static_cast<unsigned>(top[i].first));
        hist += buf;
      }
      auto us = [](auto a, auto b) {
        return (long long)std::chrono::duration_cast<std::chrono::microseconds>(b - a).count();
      };
      __android_log_print(ANDROID_LOG_INFO, "NestVmGcHist",
                          "live=%zu classes=%zu cls=%lld roots=%lld frames=%lld vma=%lld stacks=%lld "
                          "stacks_kb=%llu statics=%lld rest=%lld process=%lld%s",
                          m.worklist.size(), counts.size(),
                          us(gct0, gct_classes), us(gct_classes, gct_after_class_roots),
                          us(gct_after_class_roots, gct_frames), us(gct_frames, gct_vma_ready),
                          us(gct_vma_ready, gct_stacks),
                          static_cast<unsigned long long>(stack_scan_bytes >> 10),
                          us(gct_stacks, gct_statics), us(gct_statics, gct_roots_done),
                          us(gct_roots_done, t_after_mark), hist.c_str());
    }
  }
#endif
  // 先释放未被标记的 Bitmap 等堆外原生资源，再清扫 Guest 堆槽位。
  heap->SweepExternalResourcesLocked();
  // 清扫
  heap->SweepLocked();
  const auto t_after_sweep = std::chrono::steady_clock::now();

  // 持独占锁期间 used_ 只减不增（嵌套分配直接失败、其他线程阻塞在 mu_），
  // 差额即本轮回收字节；仍加下溢护栏，避免观测值被污染。
  size_t used_after = heap->bytes_allocated_locked();
  size_t freed = used_before > used_after ? used_before - used_after : 0;
  const uint64_t elapsed_us = static_cast<uint64_t>(
      std::chrono::duration_cast<std::chrono::microseconds>(
          std::chrono::steady_clock::now() - gc_started).count());
  heap->NoteGcRunLocked(freed, elapsed_us);
  {
    auto us = [](auto a, auto b) {
      return (long long)std::chrono::duration_cast<std::chrono::microseconds>(b - a).count();
    };
    __android_log_print(ANDROID_LOG_INFO, "NestVmGcTime",
                        "total_us=%lld lock_us=%lld mark_us=%lld sweep_us=%lld live=%zu used_before=%zu used_after=%zu freed=%zu",
                        (long long)elapsed_us, us(gc_started, t_after_lock),
                        us(t_after_lock, t_after_mark), us(t_after_mark, t_after_sweep),
                        m.worklist.size(), used_before, used_after, freed);
  }
  return freed;
}

void AddStateRootVisitor(StateRootVisitorFn fn) {
  if (fn == nullptr) return;
  std::lock_guard<std::mutex> lk(g_state_root_mu);
  if (std::find(g_state_root_visitors.begin(), g_state_root_visitors.end(), fn) ==
      g_state_root_visitors.end()) {
    g_state_root_visitors.push_back(fn);
  }
}

void RemoveStateRootVisitor(StateRootVisitorFn fn) {
  std::lock_guard<std::mutex> lk(g_state_root_mu);
  g_state_root_visitors.erase(
      std::remove(g_state_root_visitors.begin(), g_state_root_visitors.end(), fn),
      g_state_root_visitors.end());
}

}  // namespace nestvm::gc
