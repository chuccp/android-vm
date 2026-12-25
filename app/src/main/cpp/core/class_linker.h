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

// 字符串驻留表
class InternTable {
 public:
  VString* Intern(VString* str);  // 已存在返回既有，否则登记返回自身
  VString* Lookup(std::u16string_view chars) const;
  const std::unordered_map<std::u16string, VString*>& entries() const { return table_; }

 private:
  mutable std::mutex mutex_;
  std::unordered_map<std::u16string, VString*> table_;
};

// 每 DexFile 一个的解析缓存（DexCache 等价物；ART 按 ClassLoader 分 DexCache，
// M2 简化为每 DexFile 一个，跨 loader 冲突检测后置）
struct DexCache {
  dex::DexFile* dex = nullptr;
  std::vector<VClass*> types;
  std::vector<VMethod*> methods;
  std::vector<VField*> fields;
  std::vector<VString*> strings;
};

// 解析缓存槽的并发读写：多 guest 线程可同时 Resolve/解释执行，向量本身在
// 缓存创建时一次性 resize 后不再变更，元素用 acquire/release 原子访问避免
// 非原子指针读写竞争。重复解析只会产生同一/幂等结果，后写覆盖即可。
template <typename T>
__attribute__((always_inline)) inline T* DexCacheLoad(T* const& slot) {
  // 缓存槽只增不复用；ARM64 指针依赖加载保证解引用顺序，普通加载即可
  // 避免每个字段/方法/字符串访问都执行 ldar 屏障。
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
