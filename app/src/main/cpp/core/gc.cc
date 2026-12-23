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
#include <unordered_set>
#include <utility>
#include <vector>

#include "core/class_linker.h"
#include "core/execution_context.h"
#include "core/interpreter.h"
#include "core/builtins_api/thread.h"
#include "core/vm_types.h"
#include "memory/heap.h"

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

// 标记器只在 CollectGarbage 内使用，全程持有 Heap 独占锁（GcExclusiveLock）：
// 一律走 *Locked 接口，不得调用取锁的公共接口（§8.1）。
struct Marker {
  mem::Heap* heap;
  std::unordered_set<void*> class_set;  // VClass 对象集合（判别类对象；null klass 兜底）
  ObjHeader* class_class = nullptr;     // Ljava/lang/Class; 镜像类（O(1) 判别）
  // 标记集合使用开放寻址线性探测（与 ART mark bitmap 同量级：每对象 O(1)
  // 位图/槽访问，零逐节点 malloc）。旧实现用 std::unordered_set<void*>：
  // 每轮 GC 为几十万对象逐个分配/释放哈希节点（scudo 热点），启动 26 轮 GC
  // 额外产生数百万次小分配。
  std::vector<void*> mark_slots;
  size_t mark_count = 0;
  std::vector<ObjHeader*> worklist;  // 同时保存全部已标对象，传递闭包后即 live 列表

  static inline size_t HashPtr(const void* p) {
    uint64_t x = reinterpret_cast<uintptr_t>(p) >> 4;
    x *= 0x9E3779B97F4A7C15ull;
    return static_cast<size_t>(x ^ (x >> 32));
  }

  void InitTables(size_t expected) {
    size_t cap = 1024;
    while (cap < expected * 2 + 16) cap <<= 1;
    mark_slots.assign(cap, nullptr);
    mark_count = 0;
    worklist.clear();
    worklist.reserve(expected + 1024);
    class_set.reserve(expected / 16 + 1024);
  }

  void GrowMarkSlots() {
    const size_t cap = mark_slots.size() * 2;
    std::vector<void*> next(cap, nullptr);
    const size_t mask = cap - 1;
    for (void* p : mark_slots) {
      if (p == nullptr) continue;
      size_t i = HashPtr(p) & mask;
      while (next[i] != nullptr) i = (i + 1) & mask;
      next[i] = p;
    }
    mark_slots.swap(next);
  }

  bool MarkSetInsert(void* p) {
    if ((mark_count + 1) * 10 >= mark_slots.size() * 7) GrowMarkSlots();
    const size_t mask = mark_slots.size() - 1;
    size_t i = HashPtr(p) & mask;
    for (;;) {
      void* cur = mark_slots[i];
      if (cur == nullptr) {
        mark_slots[i] = p;
        mark_count++;
        return true;
      }
      if (cur == p) return false;
      i = (i + 1) & mask;
    }
  }

  void Mark(ObjHeader* obj) {
    if (obj == nullptr) return;
    // 廉价位图判别在前：保守栈扫描的绝大多数 word 不是堆对象起点，
    // 避免对每个字做哈希与 alloc_table_ 探测。
    if (!heap->IsHeapStartLockedFast(obj)) return;
    if (!MarkSetInsert(obj)) return;
    worklist.push_back(obj);
  }

  bool IsClass(const ObjHeader* obj) const {
    // 快速路径：VClass 对象（含 Class 自身）klass 槽均指向 class_class。
    // 普通实例的 klass 不可能是 class_class；仅极少数 klass 尚未挂载的
    // 类对象走 class_set 哈希兜底。
    if (class_class != nullptr && obj->klass == class_class) return true;
    if (obj->klass != nullptr) return false;
    return class_set.count(const_cast<ObjHeader*>(obj)) != 0;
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
    if (IsClass(obj)) {
      MarkClass(reinterpret_cast<VClass*>(obj));
      return;
    }
    VClass* k = obj->klass;
    Mark(reinterpret_cast<ObjHeader*>(k));
    if (k == nullptr) return;
    if (class_set.count(k) == 0) {
      uint64_t w[6] = {0};
      std::memcpy(w, obj, sizeof(w));
      __android_log_print(ANDROID_LOG_ERROR, "NestVmGcBadClass",
                          "obj=%p k=%p obj_size=%zu k_size=%zu kw0=%p kw1=%p "
                          "w0=%p w1=%p w2=%p w3=%p w4=%p w5=%p",
                          obj, k, heap->AllocationSizeLocked(obj),
                          heap->AllocationSizeLocked(k),
                          k ? reinterpret_cast<void*>(*reinterpret_cast<uintptr_t*>(k)) : nullptr,
                          k ? reinterpret_cast<void*>(*reinterpret_cast<uintptr_t*>(reinterpret_cast<uint8_t*>(k) + 8)) : nullptr,
                          reinterpret_cast<void*>(w[0]), reinterpret_cast<void*>(w[1]),
                          reinterpret_cast<void*>(w[2]), reinterpret_cast<void*>(w[3]),
                          reinterpret_cast<void*>(w[4]), reinterpret_cast<void*>(w[5]));
      return;
    }
    if (k->is_array) {
      if (k->component_type != nullptr &&
          (k->component_type->descriptor[0] == 'L' || k->component_type->descriptor[0] == '[')) {
        VArray* arr = reinterpret_cast<VArray*>(obj);
        auto** refs = reinterpret_cast<ObjHeader**>(arr->data());
        for (int32_t i = 0; i < arr->length; i++) Mark(refs[i]);
      }
      return;
    }
    if (k->is_primitive) return;
    // 普通对象：实例引用字段（8 字节槽，按字段类型）——【含继承链全量】。
    // 根因修复（死对象槽）：klass->instance_fields 仅【自家声明字段】
    // （class_linker LinkClass 口径），超类字段必须沿 super_class 链补扫——
    // 此前只扫精确类自家字段，子类实例的全部继承引用槽（juc ThreadPoolExecutor
    // workQueue / ReentrantLock.sync / Reference.referent 等）漏标，其目标被
    // 清扫回收入空闲链而容器对象存活，后续 iget-object 读到悬挂指针
    // （CheckRef "dirty reference"，位型=reclaimed-block 死对象槽形态）。
    // Referent 语义不变：docs 口径「referent 视为强引用（GC 不清扫）」，
    // Reference.referent 随继承链一并强标（与 RefGet/RefClear intrinsic 一致）。
    // 引用槽偏移按类缓存一次：首次标记沿 super_class 链预计算，
    // 后续对象直接按偏移表扫描（对齐 ART 每类引用映射，避免每次
    // 遍历字段表并做字段类型字符串判别）。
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
    uint8_t* base = reinterpret_cast<uint8_t*>(obj);
    for (uint32_t off : k->gc_ref_field_offsets) {
      Mark(*reinterpret_cast<ObjHeader**>(base + off));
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

void LoadReadableVmas() {
  g_readable_vmas.clear();
#if !defined(__APPLE__)
  // 直接 read(2) 读 /proc/self/maps：GC 期间 fd 可能紧张，stdio fopen 失败会
  // 留下空表并让 ScanRangeWords 退回不裁剪的原样扫描（读到 guard/空洞页会
  // SIGSEGV_MAPERR）。失败时保留空表即可，但 ScanRangeWords 必须跳过而不是裸扫。
  int fd = ::open("/proc/self/maps", O_RDONLY | O_CLOEXEC);
  if (fd < 0) return;
  std::string data;
  char buf[8192];
  ssize_t n = 0;
  while ((n = ::read(fd, buf, sizeof(buf))) > 0) data.append(buf, static_cast<size_t>(n));
  ::close(fd);
  size_t pos = 0;
  while (pos < data.size()) {
    size_t eol = data.find('\n', pos);
    if (eol == std::string::npos) eol = data.size();
    unsigned long long lo = 0, hi = 0;
    char perm[8] = {};
    if (std::sscanf(data.c_str() + pos, "%llx-%llx %7s", &lo, &hi, perm) == 3 &&
        perm[0] == 'r') {
      g_readable_vmas.push_back({static_cast<uintptr_t>(lo), static_cast<uintptr_t>(hi)});
    }
    pos = eol + 1;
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
    void* w = *reinterpret_cast<void**>(p);
    if (w != nullptr) m.Mark(reinterpret_cast<ObjHeader*>(w));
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
    if (s < e) ScanWordsIn(reinterpret_cast<const void*>(s), reinterpret_cast<const void*>(e), m);
  }
}

void AddStackRange(void* base, size_t bytes, void* arg) {
  auto* out = static_cast<std::vector<std::pair<void*, size_t>>*>(arg);
  if (base != nullptr && bytes > 0) out->emplace_back(base, bytes);
}

// ---- 静态根扫描（nestvm 模块 .data/.bss 全局；Boehm 静态根同款）----
#if defined(__APPLE__)
void ScanImageStaticRoots(void (*visit)(void*, size_t, void*), void* arg) {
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
    if (p != nullptr && sz > 0) visit(p, sz, arg);
  }
}
#else
int PhdrStaticRoots(dl_phdr_info* info, size_t, void* arg) {
  // 仅 nestvm 模块（设备全局在 libnestvm.so；避免扫 ART/libc 数据面噪声）
  if (info->dlpi_name == nullptr || std::strstr(info->dlpi_name, "nestvm") == nullptr) return 0;
  auto* v = static_cast<std::pair<void (*)(void*, size_t, void*), void*>*>(arg);
  for (int i = 0; i < info->dlpi_phnum; i++) {
    const ElfW(Phdr)& ph = info->dlpi_phdr[i];
    if (ph.p_type == PT_LOAD && (ph.p_flags & PF_W) != 0 && ph.p_memsz > 0) {
      v->first(reinterpret_cast<void*>(info->dlpi_addr + ph.p_vaddr), ph.p_memsz, v->second);
    }
  }
  return 0;
}
void ScanImageStaticRoots(void (*visit)(void*, size_t, void*), void* arg) {
  std::pair<void (*)(void*, size_t, void*), void*> p{visit, arg};
  dl_iterate_phdr(PhdrStaticRoots, &p);
}
#endif

void VisitAsRange(void* base, size_t bytes, void* arg) {
  auto* out = static_cast<std::vector<std::pair<void*, size_t>>*>(arg);
  if (base != nullptr && bytes > 0) out->emplace_back(base, bytes);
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
  size_t used_before = heap->bytes_allocated_locked();

  Marker m{heap, {}, nullptr, {}, 0, {}};
  {
    const size_t live = heap->live_count_locked();
    m.InitTables(live + m.class_set.size());
  }

  // 类对象集合（用于判别 VClass）。先取快照：并发 DefineClass 的
  // all_classes_.push_back 可能重分配底层数组。
  std::vector<VClass*> all_classes_snapshot = state.linker->AllClassesSnapshot();
  m.class_set.reserve(all_classes_snapshot.size() * 2 + 16);
  for (VClass* k : all_classes_snapshot) {
    m.class_set.insert(k);
    if (k != nullptr && k->descriptor == "Ljava/lang/Class;") {
      m.class_class = reinterpret_cast<ObjHeader*>(k);
    }
  }

  // 根：全部类（含其静态引用 + class_loader）
  for (VClass* k : all_classes_snapshot) m.MarkClass(k);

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

#if !NESTVM_GC_ASAN
  // 可读 VMA 表重建（本轮保守扫描裁剪；见 LoadReadableVmas 注释）
  LoadReadableVmas();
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

  // 根：保守静态根扫描（仍存在的纯宿主/兼容全局；Guest 侧表由
  // GuestVmState 拥有，池对象在回收入池时显式 Pin）。
  {
    std::vector<std::pair<void*, size_t>> statics;
    ScanImageStaticRoots(&VisitAsRange, &statics);
    for (auto& [b, n] : statics) ScanRangeWords(b, n, m);
  }
#endif  // !NESTVM_GC_ASAN

  // 根：framework 生命周期单例兜底——Looper 实例全量保活。Looper/Queue 在
  // 创建时显式 Pin；queue 到在队消息链经传递闭包一并保活。
  {
    VClass* looper_cls = nullptr;
    for (VClass* k : all_classes_snapshot) {
      if (k->descriptor == "Landroid/os/Looper;") {
        looper_cls = k;
        break;
      }
    }
    if (looper_cls != nullptr) {
      struct LooperScan {
        Marker* m;
        VClass* klass;
      } ls{&m, looper_cls};
      heap->ForEachAllocatedLocked(
          [](void* obj, void* arg) {
            auto* s = static_cast<LooperScan*>(arg);
            ObjHeader* o = reinterpret_cast<ObjHeader*>(obj);
            if (o->klass == s->klass) s->m->Mark(o);  // 仅比对 klass 指针，不解引用深字段
          },
          &ls);
    }
  }

  // 传递闭包（按下标遍历：Process 新 Mark 的对象追加到 worklist 尾部；
  // 结束后 worklist 本身即全部存活对象列表，无需再复制）
  for (size_t i = 0; i < m.worklist.size(); ++i) {
    m.Process(m.worklist[i]);
  }

  // 清扫
  std::vector<void*> live;
  live.reserve(m.worklist.size());
  for (ObjHeader* p : m.worklist) live.push_back(p);
  heap->SweepLocked(live);

  // 持独占锁期间 used_ 只减不增（嵌套分配直接失败、其他线程阻塞在 mu_），
  // 差额即本轮回收字节；仍加下溢护栏，避免观测值被污染。
  size_t used_after = heap->bytes_allocated_locked();
  size_t freed = used_before > used_after ? used_before - used_after : 0;
  const uint64_t elapsed_us = static_cast<uint64_t>(
      std::chrono::duration_cast<std::chrono::microseconds>(
          std::chrono::steady_clock::now() - gc_started).count());
  heap->NoteGcRunLocked(freed, elapsed_us);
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
