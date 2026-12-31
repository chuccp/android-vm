// ClassLinker / InternTable（语义对照 third_party/art/runtime/class_linker.cc）
#pragma once

#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "core/vm_types.h"
#include "memory/heap.h"
#include "runtime_lib/shared_mutex.h"
#include "classpath/loader_registry.h"

namespace nestvm::runtime {

struct VMState;

// 允许用 string_view 直接查 unordered_map<string,...>，避免每次 FindClass 构造临时 string。
struct TransparentStringHash {
  using is_transparent = void;
  size_t operator()(std::string_view s) const noexcept {
    return std::hash<std::string_view>{}(s);
  }
};

// 允许 std::u16string_view 透明查找 uc16 键，Lookup 不再构造临时 u16string。
struct TransparentU16StringHash {
  using is_transparent = void;
  size_t operator()(std::u16string_view s) const noexcept {
    return std::hash<std::u16string_view>{}(s);
  }
};
struct TransparentU16StringEqual {
  using is_transparent = void;
  bool operator()(std::u16string_view a, std::u16string_view b) const noexcept {
    return a == b;
  }
};

// 字符串驻留表
class InternTable {
 public:
  using Table = std::unordered_map<std::u16string, VString*, TransparentU16StringHash,
                                   TransparentU16StringEqual>;
  VString* Intern(VString* str);  // 已存在返回既有，否则登记返回自身
  VString* Lookup(std::u16string_view chars) const;
  const Table& entries() const { return table_; }

 private:
  mutable std::mutex mutex_;
  Table table_;
};

// 每 DexFile 一个的解析缓存（DexCache 等价物；ART 按 ClassLoader 分 DexCache，
// M2 简化为每 DexFile 一个，跨 loader 冲突检测后置）
// 稀疏分页指针表：DexCache 的 type/method/field/string 槽位数是整个 dex 的
// 声明总数（常达数十万到百万），但实际解析到的业务类/字段/字符串只占一小部分。
// 旧实现一次性 dense resize 为 8B/槽（知乎 15 个 dex 常驻 ~19MB）。改为按 256
// 槽（256B）分页按需分配：每页首次写入时才分配，顶层页表仅 8B/页，未触达页
// 不占内存；读取热路径仅多一次页表指针加载。槽位只增不复用，使用 relaxed 读 /
// release 写即可（对象初始化发生在发布前）。
template <typename T>
class DexCacheArray {
 public:
  DexCacheArray() = default;
  ~DexCacheArray() { Clear(); }
  DexCacheArray(const DexCacheArray&) = delete;
  DexCacheArray& operator=(const DexCacheArray&) = delete;

  void Init(uint32_t count) {
    Clear();
    size_ = count;
    const uint32_t pages = (count + kPageSize - 1) >> kShift;
    if (pages != 0) {
      top_ = std::make_unique<std::atomic<Page*>[]>(pages);
      for (uint32_t i = 0; i < pages; ++i) {
        top_[i].store(nullptr, std::memory_order_relaxed);
      }
    }
  }

  uint32_t size() const { return size_; }

  __attribute__((always_inline)) inline T* Load(uint32_t idx) const {
    if (idx >= size_) return nullptr;
    Page* page = top_[idx >> kShift].load(std::memory_order_acquire);
    if (page == nullptr) return nullptr;
    return __atomic_load_n(&page->slots[idx & kMask], __ATOMIC_RELAXED);
  }

  __attribute__((always_inline)) inline void Store(uint32_t idx, T* value) {
    if (idx >= size_ || value == nullptr) return;
    Page* page = PageFor(idx >> kShift);
    if (page == nullptr) return;
    __atomic_store_n(&page->slots[idx & kMask], value, __ATOMIC_RELEASE);
  }

 private:
  static constexpr uint32_t kShift = 3;  // 8 槽/页（64B）：DexCache 实际只解析
                                         // 少数稀疏项，细页把页内空洞再压 ~4MB
  static constexpr uint32_t kPageSize = 1u << kShift;
  static constexpr uint32_t kMask = kPageSize - 1;
  struct Page {
    Page() : slots{} {}
    T* slots[kPageSize];
  };

  Page* PageFor(uint32_t page_index) {
    std::atomic<Page*>& slot = top_[page_index];
    Page* page = slot.load(std::memory_order_acquire);
    if (page != nullptr) return page;
    Page* fresh = new Page();
    Page* expected = nullptr;
    if (slot.compare_exchange_strong(expected, fresh, std::memory_order_acq_rel,
                                     std::memory_order_acquire)) {
      return fresh;
    }
    delete fresh;
    return expected;
  }

  void Clear() {
    if (top_) {
      const uint32_t pages = (size_ + kPageSize - 1) >> kShift;
      for (uint32_t i = 0; i < pages; ++i) {
        Page* page = top_[i].load(std::memory_order_relaxed);
        if (page != nullptr) top_[i].store(nullptr, std::memory_order_relaxed);
        delete page;
      }
      top_.reset();
    }
    size_ = 0;
  }

  uint32_t size_ = 0;
  std::unique_ptr<std::atomic<Page*>[]> top_;
};

struct DexCache {
  dex::DexFile* dex = nullptr;
  DexCacheArray<VClass> types;
  DexCacheArray<VMethod> methods;
  DexCacheArray<VField> fields;
  DexCacheArray<VString> strings;
};

// 兼容旧调用点的槽位读写辅助（保留原子语义；新代码可直接用 DexCacheArray）。
template <typename T>
__attribute__((always_inline)) inline T* DexCacheLoad(T* const& slot) {
  return __atomic_load_n(&slot, __ATOMIC_RELAXED);
}
template <typename T>
__attribute__((always_inline)) inline void DexCacheStore(T*& slot, T* value) {
  __atomic_store_n(&slot, value, __ATOMIC_RELEASE);
}

class ClassLinker {
 public:
  ClassLinker(mem::Heap* heap, InternTable* intern);
  ~ClassLinker();

  // M1 兼容入口：boot（runtime-libs + 内置类）与 app（默认 loader）DexFile
  void AddBootDexFile(dex::DexFile* dex);
  void AddAppDexFile(dex::DexFile* dex);
  // Host-app class overlay: only descriptors matching an approved prefix are
  // visible to Guest class lookup.
  void AddClassOverlayDexFile(dex::DexFile* dex,
                              std::vector<std::string> descriptor_prefixes);
  // 借用类构造入口：从已 dump 的元数据表构造 VClass（不再执行期调宿主）。
  using BridgeClassResolver =
      VClass* (*)(ClassLinker*, VMState*, const std::string&);
  void SetBridgeClassResolver(BridgeClassResolver resolver) {
    bridge_class_resolver_ = resolver;
  }

  // 桥接类方法补全：方法解析沿 super 链未命中时，按引用把登记在桥接元数据里
  // 的方法补进类表再重试（借用类的方法表可能被首次装载时机或去重规则裁掉）。
  using BridgeMethodRefresher =
      VMethod* (*)(ClassLinker*, VClass*, const VMethod&);
  void SetBridgeMethodRefresher(BridgeMethodRefresher refresher) {
    bridge_method_refresher_ = refresher;
  }

  // 供解释器直接调用：按方法引用补一条借用类方法（含默认实现兜底）。
  VMethod* EnsureBridgeMethod(VClass* klass, const VMethod& target) {
    return bridge_method_refresher_ != nullptr
               ? bridge_method_refresher_(this, klass, target)
               : nullptr;
  }

  // 查找/定义（M2 真实 loader 面，docs 03 章 11.1 / 12 章 22.1）
  VClass* FindClass(std::string_view descriptor);  // = FindClass(nullptr, desc)：boot→app
  VClass* FindClass(VObject* loader, std::string_view descriptor);
  // 带 VMState：Java loadClass 回落的异常可传递到调用方 pending_exception
  VClass* FindClass(VMState* state, VObject* loader, std::string_view descriptor);
  // boot 面解析（ClassTable/基本/数组/overlay/boot dex/borrowed）：不含 app loader
  // 与 Java loadClass 回落。供 ClassLoader.loadClass 双亲委派到 boot 时使用。
  VClass* FindBootClass(VMState* state, std::string_view descriptor);
  VClass* DefineClass(dex::DexFile* dex, uint32_t class_def_idx);
  VClass* DefineClass(dex::DexFile* dex, uint32_t class_def_idx, VObject* loader);
  VClass* FindArrayClass(VClass* component);
  VClass* PrimitiveClass(char type);  // 'V','Z','B','S','C','I','J','F','D'

  // 原生委派链检索（parent 递归→自身 DexFile 列表顺序；无 Java 回落）
  VClass* FindClassInLoaderChain(classpath::LoaderState* state, std::string_view descriptor);

  // 解析（带 DexCache；ResolveType 借 dex 归属 loader 做委派查找）
  VClass* ResolveType(dex::DexFile* dex, uint32_t type_idx, VMState* state = nullptr);
  VMethod* ResolveMethod(dex::DexFile* dex, uint32_t method_idx, VMState* state = nullptr);
  VField* ResolveField(dex::DexFile* dex, uint32_t field_idx);
  VString* ResolveString(dex::DexFile* dex, uint32_t string_idx);

  // 初始化（kInitializing/clinit/重入语义，docs 03 章 11.4）
  bool InitializeClass(VClass* klass, VMState* state = nullptr);

  // 注册内置类（java.lang.Object/String/Class 等由 VM 提供）
  void RegisterBuiltinClass(VClass* klass);

  // 内建类延迟接口解析（P0 双实现消除：CharSequence/Comparable/Serializable 等
  // 接口类改由 runtime.dex 提供，内建注册时接口 VClass 尚不存在）。登记
  // (owner 描述符, 接口描述符)；接口类首次定义时自动补挂到 owner 的 interfaces
  // 向量（IsAssignableFrom/FindInterfaceImpl 按指针判等，需要同一 VClass）。
  void AddPendingBuiltinInterface(std::string owner_desc, std::string iface_desc);

  // 类 Signature 属性（Ldalvik/annotation/Signature; class annotation）解析：
  // 拼接 annotation 的 value 字符串串数组为完整 JVMS 4.7.9.1 签名文本。
  // 成功取到签名返回 true；内建类/无签名属性/解析失败返回 false（调用方按
  // 「无泛型签名」退化语义处理）。只读 walk dex 原始字节，不改 dex/ 模块。
  bool GetClassGenericSignature(VClass* klass, std::string* out);

  // 分配（分配失败路径：GC 后重试，耗尽抛 OOM 由调用方转异常）
  VObject* AllocObject(VClass* klass);
  VArray* AllocArray(VClass* array_class, int32_t length);
  VString* AllocString(std::u16string_view chars);  // 已驻留

  // 加固器 DEX 再生成（docs 03 章 10.2）：旧 DexFile 退役——清 DexCache、
  // 退类索引（class_table_ 条目移除，等待新 DexFile 重新 DefineClass 重建）。
  void RetireDexFile(dex::DexFile* dex);

  mem::Heap* heap() { return heap_; }
  InternTable* intern_table() { return intern_; }
  classpath::LoaderRegistry& loaders() { return loaders_; }
  const std::vector<VClass*>& all_classes() const { return all_classes_; }
  // GC root 快照：持 class_mu_ 共享锁拷贝，避免与并发 DefineClass push_back
  // 触发的 vector 重分配竞争（迭代期间 UAF/脏指针）。
  std::vector<VClass*> AllClassesSnapshot() const;

  // 实例身份（进程内单调递增；用于跨会话失效缓存——同进程重开 app 时
  // ClassLinker 对象地址可能复用，指针相等不足以判定同一 VM 实例）。
  uint64_t InstanceId() const { return instance_id_; }

  // 错误信息
  const std::string& last_error() const { return last_error_; }
  VClass* StringClass() const { return string_class_.load(std::memory_order_acquire); }
  // 类初始化等待观测（通用指标；为 0 表示无跨线程 <clinit> 串行等待）。
  uint64_t clinit_wait_count() const {
    return clinit_wait_count_.load(std::memory_order_relaxed);
  }
  uint64_t clinit_wait_nanos() const {
    return clinit_wait_nanos_.load(std::memory_order_relaxed);
  }

 private:
  VClass* FindClassImpl(VMState* state, VObject* loader, std::string_view descriptor);
  VClass* FindBootClassImpl(VMState* state, VObject* loader, std::string_view descriptor);
  // docs 12 章 22.1 / class_linker.cc:3392-3399：链上不认识时回落 Java loadClass
  VClass* FindClassViaJavaLoadClass(VMState* state, VObject* loader, const std::string& desc);
  VClass* DefineClassImpl(VMState* state, dex::DexFile* dex, uint32_t class_def_idx,
                          VObject* loader);
  VClass* LoadClass(dex::DexFile* dex, uint32_t class_def_idx);
  bool LinkClass(VClass* klass);
  DexCache* GetOrCreateDexCache(dex::DexFile* dex);
  bool EnsureResolved(VClass* klass);
  // 接口类定义后补挂内建 owner 的 interfaces（AddPendingBuiltinInterface 登记项）
  void AttachPendingBuiltinInterfaces(VClass* iface);
  // <clinit> 收尾：清 owner + 唤醒跨任务等待者（JLS 12.4.2 观测闸）
  void FinishClinit(VClass* klass, ClassStatus status);

  mem::Heap* heap_;
  InternTable* intern_;
  uint64_t instance_id_ = 0;
  static thread_local std::string last_error_;
  std::atomic<VClass*> string_class_{nullptr};
  classpath::LoaderRegistry loaders_;
  int fallback_depth_ = 0;  // Java loadClass 回落递归保护

  std::unordered_map<dex::DexFile*, std::unique_ptr<DexCache>> dex_caches_;
  std::unordered_map<std::string, VClass*, TransparentStringHash,
                     std::equal_to<>>
      class_table_;  // descriptor -> class
  std::unordered_map<std::string, VClass*, TransparentStringHash,
                     std::equal_to<>>
      array_classes_;  // "[X" -> class
  std::unordered_map<char, VClass*> primitive_classes_;
  // 保护 class_table_/array_classes_/primitive_classes_/all_classes_ 与
  // dex_caches_ 容器的并发读写（临界区只做容器操作，不递归调用解释器）。
  std::atomic<uint64_t> clinit_wait_count_{0};
  std::atomic<uint64_t> clinit_wait_nanos_{0};
  mutable runtime_lib::VmSharedMutex class_mu_;
  std::atomic<uint64_t> dex_cache_epoch_{1};
  std::vector<VClass*> all_classes_;  // root 扫描用
  // (owner 描述符, 接口描述符)：内建 String/StringBuilder 等的接口向量延迟补挂
  std::vector<std::pair<std::string, std::string>> pending_builtin_ifaces_;
  // <clinit> 跨任务观测闸（JLS 12.4.2，docs 03 章 12）：owner 任务句柄 +
  // 跨任务等待者表。单 carrier 单 OS 线程（coroutine 14.4 M1）：仅逻辑交错，
  // 无数据竞争。半初始化静态面不可观察（VarHandle$AccessMode 查表失败根因）。
  std::unordered_map<VClass*, void*> clinit_owners_;
  std::unordered_map<VClass*, std::vector<void*>> clinit_waiters_;
  std::mutex clinit_mutex_;
  std::condition_variable clinit_cv_;
  std::atomic<uint64_t> clinit_epoch_{0};
  bool InitializeClassImpl(VClass* klass, VMState* state, void* me);

  struct ClassOverlay {
    dex::DexFile* dex = nullptr;
    std::vector<std::string> prefixes;
  };
  std::vector<ClassOverlay> class_overlays_;
  BridgeClassResolver bridge_class_resolver_ = nullptr;
  BridgeMethodRefresher bridge_method_refresher_ = nullptr;
};

}  // namespace nestvm::runtime
