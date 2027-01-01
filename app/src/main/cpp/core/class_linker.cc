// ClassLinker：Find/Define/Link/Initialize（语义对照 class_linker.cc，docs 03 章 11.x）
#include "core/class_linker.h"
#include "runtime_lib/diag_log.h"
#include "core/thread_runtime.h"

#include <atomic>
#include <mutex>
#include <set>
#include <shared_mutex>

#include "core/execution_context.h"
#include "core/interpreter.h"

namespace {
// FindMiss 降噪：同一描述符只打一次（IpModel 等 5s 轮询曾刷满 logcat），
// 上限 2000 条。
bool FirstFindMiss(const std::string& desc) {
  static std::mutex m;
  static std::set<std::string> seen;
  std::lock_guard<std::mutex> lk(m);
  if (seen.size() > 2000) return false;
  return seen.insert(desc).second;
}
}  // namespace

#include <algorithm>
#include <cstring>

#if defined(__ANDROID__)
#include <android/log.h>
#include <unistd.h>
#include <sys/syscall.h>
#define CLINIT_LOG(...) __android_log_print(ANDROID_LOG_INFO, "NestVmClinitDbg", __VA_ARGS__)
#else
#define CLINIT_LOG(...) \
  do {               \
  } while (0)
#endif

#include <chrono>

#if defined(__ANDROID__) && defined(NESTVM_CLASSLOAD_DIAG)
namespace {
// 启动期类加载耗时采样：只计 FindClass 顶层调用（定义级联/Java 回落递归
// 归并到触发类），超过阈值打一行——定位 onCreate 中“类加载雪崩”的具体类。
// 深度按 GuestTask 归属：多 Carrier 下任务可跨 OS 线程迁移，thread_local 计数
// 会让递增/递减落在不同线程而漂移（顶层判定错乱）。
int& FindClassDepth() {
  static thread_local int fallback = 0;
  nestvm::runtime::ExecutionContext* ctx = nestvm::runtime::CurrentExecutionContext();
  return ctx != nullptr ? ctx->find_class_depth : fallback;
}
struct FindClassTimer {
  const char* desc;
  std::chrono::steady_clock::time_point t0;
  bool top;
  explicit FindClassTimer(const char* d)
      : desc(d), t0(std::chrono::steady_clock::now()), top(FindClassDepth()++ == 0) {}
  ~FindClassTimer() {
    --FindClassDepth();
    if (!top) return;
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                  std::chrono::steady_clock::now() - t0)
                  .count();
    if (ms >= 50) {
      __android_log_print(ANDROID_LOG_INFO, "NestVmClassLoad", "%s %lld ms", desc,
                          static_cast<long long>(ms));
    }
  }
};
}  // namespace
#endif

#include "core/builtins.h"
#include "core/interpreter.h"
#include "dex/leb128.h"

extern "C" void NestVmGuestNativeBlockBegin();
extern "C" void NestVmGuestNativeBlockEnd();

namespace nestvm::runtime {

thread_local std::string ClassLinker::last_error_;

namespace {

bool SameSignature(const VMethod& a, const VMethod& b) {
  return a.name == b.name && a.return_type == b.return_type && a.param_types == b.param_types;
}

// vtable 链接辅助键：按 (name, proto) 哈希，仅在大虚表时启用，避免 O(v²)。
struct VMethodSigHash {
  size_t operator()(const VMethod* m) const noexcept {
    size_t h = std::hash<std::string_view>{}(m->name);
    auto mix = [&h](size_t v) {
      h ^= v + static_cast<size_t>(0x9e3779b97f4a7c15ull) + (h << 6) + (h >> 2);
    };
    mix(std::hash<std::string_view>{}(m->return_type));
    for (const auto& p : m->param_types) mix(std::hash<std::string_view>{}(p));
    return h;
  }
};
struct VMethodSigEqual {
  bool operator()(const VMethod* a, const VMethod* b) const noexcept {
    return SameSignature(*a, *b);
  }
};

// 接口方法解析闭包（JLS：方法解析含超接口）：invoke-interface 命中
// 超接口声明（如 java.util.Set.iterator() 声明于 Collection——vendored
// overlay 的 Set 只补静态面，抽象面沿 Collection 继承）时，super 链未命中
// 后沿接口向量递归查找（类链各节点的直接接口 + 超接口）。
VMethod* FindInInterfaceClosure(VClass* klass, const VMethod& target) {
  std::vector<VClass*> stack;
  std::vector<VClass*> seen;
  for (VClass* k = klass; k != nullptr; k = k->super_class) {
    for (VClass* iface : k->interfaces) stack.push_back(iface);
  }
  while (!stack.empty()) {
    VClass* cur = stack.back();
    stack.pop_back();
    if (cur == nullptr) continue;
    bool dup = false;
    for (VClass* s : seen)
      if (s == cur) dup = true;
    if (dup) continue;
    seen.push_back(cur);
    for (auto& m : cur->direct_methods) {
      if (!m.IsStatic() && SameSignature(m, target)) return &m;
    }
    for (auto& m : cur->virtual_methods) {
      if (SameSignature(m, target)) return &m;
    }
    for (VClass* iface : cur->interfaces) stack.push_back(iface);
  }
  return nullptr;
}

// 接口字段解析闭包（JLS 5.4.3.2：字段解析含超接口）：sget/iget 命中接口常量
// （如 jackson PrettyPrinter.DEFAULT_SEPARATORS 声明于接口、由实现类
// DefaultPrettyPrinter 继承引用）时，super 链未命中后沿接口向量递归查找
//（类链各节点的直接接口 + 超接口；static/instance 字段均查——接口字段恒
// static，反射面 instance 判定按声明面一并覆盖）。
VField* FindFieldInInterfaceClosure(VClass* klass, const std::string& name,
                                    const std::string& type) {
  std::vector<VClass*> stack;
  std::vector<VClass*> seen;
  for (VClass* k = klass; k != nullptr; k = k->super_class) {
    for (VClass* iface : k->interfaces) stack.push_back(iface);
  }
  while (!stack.empty()) {
    VClass* cur = stack.back();
    stack.pop_back();
    if (cur == nullptr) continue;
    bool dup = false;
    for (VClass* s : seen)
      if (s == cur) dup = true;
    if (dup) continue;
    seen.push_back(cur);
    for (auto& f : cur->static_fields) {
      if (f.name == name && f.type_descriptor == type) return &f;
    }
    for (auto& f : cur->instance_fields) {
      if (f.name == name && f.type_descriptor == type) return &f;
    }
    for (VClass* iface : cur->interfaces) stack.push_back(iface);
  }
  return nullptr;
}

// "Ljava/lang/String;" 形态的参数列表由 proto 展开
void FillProto(dex::DexFile* dex, uint32_t proto_idx, VMethod* m) {
  const dex::ProtoId& proto = dex->GetProto(proto_idx);
  m->return_type = VmString::FromStable(dex->GetTypeDescriptor(proto.return_type_idx));
  uint32_t n = dex->GetProtoParamCount(proto_idx);
  m->param_types.reserve(n);
  for (uint32_t i = 0; i < n; i++) {
    m->param_types.emplace_back(VmString::FromStable(
        dex->GetTypeDescriptor(dex->GetProtoParamTypeIdx(proto_idx, i))));
  }
}

uint32_t FieldSlotSize(const std::string& desc) {
  (void)desc;
  return 8;  // M1：所有字段 8 字节槽
}

}  // namespace

namespace {
std::atomic<uint64_t> g_next_linker_id{1};
}  // namespace

ClassLinker::ClassLinker(mem::Heap* heap, InternTable* intern)
    : heap_(heap),
      intern_(intern),
      instance_id_(g_next_linker_id.fetch_add(1, std::memory_order_relaxed)) {
  // 加固器 DEX 再生成：登记表退役旧 DexFile 时清 DexCache + 退类索引（docs 03 章 10.2）
  loaders_.set_invalidator([this](dex::DexFile* dex) { RetireDexFile(dex); });
}

ClassLinker::~ClassLinker() {
  // VClass 以 placement-new 分配在 guest Heap 的匿名 region 中，Heap::~Heap
  // 只 munmap region，不会调用其中对象的析构函数。VClass 内含 std::string /
  // std::vector（descriptor、方法/字段表等宿主堆分配），若不在销毁前显式
  // 析构，每轮会话都会把这些宿主 malloc 块永久泄漏（实测知乎每轮约 80MB，
  // 同宿主多轮后触发 lowmemorykiller）。此处按指针去重后手动调用析构；
  // 必须在 Heap 仍有效、但已无 guest 线程运行时的 ClassLinker 析构阶段执行。
  std::set<VClass*> seen;
  for (VClass* k : all_classes_) {
    if (k != nullptr && seen.insert(k).second) {
      k->~VClass();
    }
  }
}

std::vector<VClass*> ClassLinker::AllClassesSnapshot() const {
  runtime_lib::VmSharedLock lock(class_mu_);
  return all_classes_;
}

void ClassLinker::AddBootDexFile(dex::DexFile* dex) {
  loaders_.AttachDex(loaders_.boot(), dex);
  GetOrCreateDexCache(dex);
}

void ClassLinker::AddAppDexFile(dex::DexFile* dex) {
  loaders_.AttachDex(loaders_.default_app(), dex);
  GetOrCreateDexCache(dex);
}

void ClassLinker::AddClassOverlayDexFile(
    dex::DexFile* dex, std::vector<std::string> descriptor_prefixes) {
  if (dex == nullptr) return;
  class_overlays_.push_back(ClassOverlay{dex, std::move(descriptor_prefixes)});
  GetOrCreateDexCache(dex);
}

DexCache* ClassLinker::GetOrCreateDexCache(dex::DexFile* dex) {
  // 热点路径（每条 ResolveField/Method/Type/String）走 thread-local 快照，
  // 避免每次都锁 + unordered_map 查找；RetireDexFile 递增 epoch 使其失效。
  struct ThreadDexCache {
    const ClassLinker* linker = nullptr;
    dex::DexFile* dex = nullptr;
    DexCache* cache = nullptr;
    uint64_t epoch = 0;
  };
  static thread_local ThreadDexCache tls;
  const uint64_t epoch = dex_cache_epoch_.load(std::memory_order_acquire);
  if (tls.linker == this && tls.dex == dex && tls.cache != nullptr &&
      tls.epoch == epoch) {
    return tls.cache;
  }
  DexCache* raw = nullptr;
  {
    runtime_lib::VmSharedLock lock(class_mu_);
    auto it = dex_caches_.find(dex);
    if (it != dex_caches_.end()) raw = it->second.get();
  }
  if (raw == nullptr) {
    auto cache = std::make_unique<DexCache>();
    cache->dex = dex;
    cache->types.Init(dex->NumTypeIds());
    cache->methods.Init(dex->NumMethodIds());
    cache->fields.Init(dex->NumFieldIds());
    cache->strings.Init(dex->NumStringIds());
    raw = cache.get();
    runtime_lib::VmSharedMutexUniqueLock lock(class_mu_);
    auto it = dex_caches_.find(dex);
    if (it != dex_caches_.end()) {
      raw = it->second.get();
    } else {
      dex_caches_[dex] = std::move(cache);
    }
  }
  dex->dex_cache = raw;
  tls = {this, dex, raw, epoch};
  return raw;
}

void ClassLinker::RegisterBuiltinClass(VClass* klass) {
  klass->status = ClassStatus::kInitialized;
  runtime_lib::VmSharedMutexUniqueLock lock(class_mu_);
  class_table_[klass->descriptor] = klass;
  all_classes_.push_back(klass);
  if (klass->descriptor == "Ljava/lang/String;") {
    string_class_.store(klass, std::memory_order_release);
  }
}

void ClassLinker::AddPendingBuiltinInterface(std::string owner_desc, std::string iface_desc) {
  pending_builtin_ifaces_.emplace_back(std::move(owner_desc), std::move(iface_desc));
}

void ClassLinker::AttachPendingBuiltinInterfaces(VClass* iface) {
  if (iface == nullptr || pending_builtin_ifaces_.empty()) return;
  runtime_lib::VmSharedMutexUniqueLock lock(class_mu_);
  for (const auto& [owner_desc, iface_desc] : pending_builtin_ifaces_) {
    if (iface_desc != iface->descriptor) continue;
    auto it = class_table_.find(owner_desc);
    if (it == class_table_.end()) continue;
    VClass* owner = it->second;
    if (owner == nullptr) continue;
    if (std::find(owner->interfaces.begin(), owner->interfaces.end(), iface) ==
        owner->interfaces.end()) {
      owner->interfaces.push_back(iface);
    }
  }
}

namespace {

// encoded_value 跳过（dex encoded_value 格式；type=低 5 位、arg=高 3 位）。
// 用于 annotation 元素遍历——除 Signature.value 外的值不解析只跨过。
bool SkipEncodedValue(const uint8_t** pp, const uint8_t* end, uint8_t type, uint8_t arg) {
  const uint8_t* p = *pp;
  switch (type) {
    case 0x00:  // VALUE_BYTE
    case 0x02:  // VALUE_SHORT
    case 0x03:  // VALUE_CHAR
    case 0x04:  // VALUE_INT
    case 0x06:  // VALUE_LONG
    case 0x10:  // VALUE_FLOAT
    case 0x11: {  // VALUE_DOUBLE
      size_t n = static_cast<size_t>(arg) + 1;
      if (p + n > end) return false;
      p += n;
      break;
    }
    case 0x15:  // VALUE_METHOD_TYPE
    case 0x16:  // VALUE_METHOD_HANDLE
    case 0x17:  // VALUE_STRING
    case 0x18:  // VALUE_TYPE
    case 0x19:  // VALUE_FIELD
    case 0x1e:  // VALUE_ENUM?（0x1b=BOOLEAN；0x1e/0x1f 兼容旧位型）
    case 0x1f:
    case 0x20:  // VALUE_FIELD
    case 0x21:  // VALUE_METHOD
    case 0x22: {  // VALUE_ENUM
      uint32_t v = 0;
      if (!dex::ReadUleb128(&p, end, &v)) return false;
      break;
    }
    case 0x1a:  // VALUE_NULL
    case 0x1b:  // VALUE_BOOLEAN（值在 type 高位，无载荷）
      break;
    case 0x1c: {  // VALUE_ARRAY
      uint32_t n = 0;
      if (!dex::ReadUleb128(&p, end, &n)) return false;
      for (uint32_t i = 0; i < n; i++) {
        if (p >= end) return false;
        uint8_t hb = *p++;
        if (!SkipEncodedValue(&p, end, hb & 0x1f, hb >> 5)) return false;
      }
      break;
    }
    case 0x1d: {  // VALUE_ANNOTATION
      uint32_t t = 0, n = 0;
      if (!dex::ReadUleb128(&p, end, &t)) return false;
      if (!dex::ReadUleb128(&p, end, &n)) return false;
      for (uint32_t i = 0; i < n; i++) {
        uint32_t name_idx = 0;
        if (!dex::ReadUleb128(&p, end, &name_idx)) return false;
        if (p >= end) return false;
        uint8_t hb = *p++;
        if (!SkipEncodedValue(&p, end, hb & 0x1f, hb >> 5)) return false;
      }
      break;
    }
    default:
      return false;
  }
  *pp = p;
  return true;
}

}  // namespace

bool ClassLinker::GetClassGenericSignature(VClass* klass, std::string* out) {
  if (klass == nullptr || out == nullptr) return false;
  if (klass->dex_file == nullptr || klass->class_def_idx >= klass->dex_file->NumClassDefs()) {
    return false;
  }
  dex::DexFile* dex = klass->dex_file;
  const dex::ClassDef& cd = dex->GetClassDef(klass->class_def_idx);
  if (cd.annotations_off == 0 || cd.annotations_off >= dex->size()) return false;
  const uint8_t* base = dex->data();
  const uint8_t* end = base + dex->size();

  // annotations_directory_item：4×u32（class_annotations_off/fields_size/
  // annotated_methods_size/annotated_parameters_size）+ 三组 8 字节项。
  const uint8_t* p = base + cd.annotations_off;
  auto rd_u32 = [&](uint32_t* o) {
    if (p + 4 > end) return false;
    std::memcpy(o, p, 4);
    p += 4;
    return true;
  };
  uint32_t class_ann_off = 0, fields_size = 0, methods_size = 0, params_size = 0;
  if (!rd_u32(&class_ann_off) || !rd_u32(&fields_size) || !rd_u32(&methods_size) ||
      !rd_u32(&params_size)) {
    return false;
  }
  p += (static_cast<size_t>(fields_size) + methods_size + params_size) * 8;
  if (p > end || class_ann_off == 0 || class_ann_off >= dex->size()) return false;

  // annotation_set_item：u32 size + u32 offsets[size]
  const uint8_t* as = base + class_ann_off;
  if (as + 4 > end) return false;
  uint32_t asize = 0;
  std::memcpy(&asize, as, 4);
  if (as + 4 + static_cast<size_t>(asize) * 4 > end) return false;

  for (uint32_t i = 0; i < asize; i++) {
    uint32_t aoff = 0;
    std::memcpy(&aoff, as + 4 + 4 * i, 4);
    if (aoff == 0 || aoff >= dex->size()) continue;
    const uint8_t* ai = base + aoff;
    if (ai + 1 > end) continue;
    ai++;  // visibility
    uint32_t type_idx = 0, n = 0;
    if (!dex::ReadUleb128(&ai, end, &type_idx)) continue;
    if (!dex::ReadUleb128(&ai, end, &n)) continue;
    if (dex->GetTypeDescriptor(type_idx) != "Ldalvik/annotation/Signature;") continue;
    for (uint32_t e = 0; e < n; e++) {
      uint32_t name_idx = 0;
      if (!dex::ReadUleb128(&ai, end, &name_idx)) return false;
      if (ai >= end) return false;
      uint8_t hb = *ai++;
      if ((hb & 0x1f) != 0x1c) {  // 非 VALUE_ARRAY 跳过
        if (!SkipEncodedValue(&ai, end, hb & 0x1f, hb >> 5)) return false;
        continue;
      }
      uint32_t parts = 0;
      if (!dex::ReadUleb128(&ai, end, &parts)) return false;
      std::string sig;
      for (uint32_t k = 0; k < parts; k++) {
        if (ai >= end) return false;
        uint8_t st = *ai++;
        if ((st & 0x1f) != 0x17) {  // 非 VALUE_STRING 片段:签名元素退化失败
          return false;
        }
        uint32_t sidx = 0;
        if (!dex::ReadUleb128(&ai, end, &sidx)) return false;
        sig += dex->GetString(sidx);
      }
      if (!sig.empty()) {
        *out = std::move(sig);
        return true;
      }
    }
    return false;
  }
  return false;
}

VClass* ClassLinker::PrimitiveClass(char type) {
  {
    runtime_lib::VmSharedLock lock(class_mu_);
    auto it = primitive_classes_.find(type);
    if (it != primitive_classes_.end()) return it->second;
  }
  // 锁外分配/构造，避免 Heap::Alloc 触发 GC 后回调 AllClassesSnapshot 自锁。
  VClass* k = reinterpret_cast<VClass*>(heap_->Alloc(sizeof(VClass), true));
  if (k == nullptr) return nullptr;
  new (k) VClass();
  k->descriptor = std::string(1, type);
  k->is_primitive = true;
  k->primitive_type = type;
  k->object_size = sizeof(ObjHeader);
  k->status = ClassStatus::kInitialized;
  {
    runtime_lib::VmSharedLock lock(class_mu_);
    auto cls_it = class_table_.find("Ljava/lang/Class;");
    if (cls_it != class_table_.end()) k->klass = cls_it->second;
  }
  {
    runtime_lib::VmSharedMutexUniqueLock lock(class_mu_);
    auto it = primitive_classes_.find(type);
    if (it != primitive_classes_.end()) return it->second;
    primitive_classes_[type] = k;
    all_classes_.push_back(k);
  }
  return k;
}

VClass* ClassLinker::FindArrayClass(VClass* component) {
  std::string desc = "[" + component->descriptor;
  {
    runtime_lib::VmSharedLock lock(class_mu_);
    auto it = array_classes_.find(desc);
    if (it != array_classes_.end()) return it->second;
  }
  // 不在持有 class_mu_ 期间分配：Heap::Alloc 可能触发 GC，而 GC 的
  // AllClassesSnapshot 需要再次拿 class_mu_（自锁死锁）。对齐 DefineClass：
  // 锁外构造完成后在写锁内二次查重发布。
  VClass* k = reinterpret_cast<VClass*>(heap_->Alloc(sizeof(VClass), true));
  if (k == nullptr) return nullptr;
  new (k) VClass();
  k->descriptor = desc;
  k->is_array = true;
  k->component_type = component;
  k->class_loader = component->class_loader;
  k->object_size = sizeof(VArray);
  k->status = ClassStatus::kInitialized;
  {
    runtime_lib::VmSharedLock lock(class_mu_);
    // 数组 super = java.lang.Object（若可用）
    auto obj_it = class_table_.find("Ljava/lang/Object;");
    if (obj_it != class_table_.end()) k->super_class = obj_it->second;
    // 类镜像面：klass 槽挂 class_class（Class.getName/toString/instanceof 面
    // ——镜像即对象,checkcast/接口派发按 java.lang.Class 实例走正常路径）
    auto cls_it = class_table_.find("Ljava/lang/Class;");
    if (cls_it != class_table_.end()) k->klass = cls_it->second;
  }
  {
    runtime_lib::VmSharedMutexUniqueLock lock(class_mu_);
    auto it = array_classes_.find(desc);
    if (it != array_classes_.end()) return it->second;
    array_classes_[desc] = k;
    all_classes_.push_back(k);
  }
  return k;
}

VClass* ClassLinker::FindClass(std::string_view descriptor) {
  return FindClassImpl(nullptr, nullptr, descriptor);
}

VClass* ClassLinker::FindClass(VObject* loader, std::string_view descriptor) {
  return FindClassImpl(nullptr, loader, descriptor);
}

VClass* ClassLinker::FindClass(VMState* state, VObject* loader, std::string_view descriptor) {
  return FindClassImpl(state, loader, descriptor);
}

VClass* ClassLinker::FindBootClass(VMState* state, std::string_view descriptor) {
  return FindBootClassImpl(state, nullptr, descriptor);
}

VClass* ClassLinker::FindBootClassImpl(VMState* state, VObject* loader,
                                       std::string_view descriptor) {
  // 1. ClassTable（含内置类）：透明哈希直接查 string_view，命中路径零分配。
  {
    runtime_lib::VmSharedLock lock(class_mu_);
    auto it = class_table_.find(descriptor);
    if (it != class_table_.end()) return it->second;
  }
  // 2. 基本类型/数组
  if (descriptor.size() == 1) {
    char c = descriptor[0];
    if (strchr("VZBSCIJFD", c) != nullptr) return PrimitiveClass(c);
  }
  if (!descriptor.empty() && descriptor[0] == '[') {
    // 递归找元素类
    VClass* elem = FindBootClassImpl(state, loader, descriptor.substr(1));
    return elem == nullptr ? nullptr : FindArrayClass(elem);
  }
  std::string desc(descriptor);
#if defined(__ANDROID__) && defined(NESTVM_CLASSLOAD_DIAG)
  FindClassTimer find_timer(desc.c_str());
#endif
  // 2.5 Explicit host-app class overlay. The host APK's complete dex is never
  // attached to the boot loader; only descriptors under approved prefixes are
  // visible to the internal Guest app.
  for (const ClassOverlay& overlay : class_overlays_) {
    // The boot classpath owns java.util.regex; the legacy overlay carries an
    // older regex engine without lookaround support.
    if (desc.rfind("Ljava/util/regex/", 0) == 0) continue;
    bool allowed = false;
    for (const std::string& prefix : overlay.prefixes) {
      if (desc.rfind(prefix, 0) == 0) {
        allowed = true;
        break;
      }
    }
    if (!allowed) continue;
    int idx = overlay.dex->FindClassDefIndexByDescriptor(desc);
    if (idx < 0) continue;
    if (VClass* k = DefineClassImpl(state, overlay.dex,
                                    static_cast<uint32_t>(idx), nullptr)) {
      return k;
    }
    if (state != nullptr && state->HasPendingException()) return nullptr;
  }
  // 3. 双亲委派：boot（bootstrap）优先。任意 loader（含壳 DexClassLoader）
  // 解析 java.* / 基础类时必须先查 boot 链，不能落到 guest loadClass 回落
  // （实测壳 loader 对 boot 类抛空消息 NoClassDefFoundError，导致 HashMap
  // 等 boot 类从 app dex 首次解析失败——OkHttp CipherSuite.<clinit> 实锤）。
  if (loaders_.boot() != nullptr) {
    if (VClass* k = FindClassInLoaderChain(loaders_.boot(), desc)) return k;
  }
  // 3.5 借用类：只从启动期 dump 的元数据表构造（不执行期调宿主 JNI）。
  if (bridge_class_resolver_ != nullptr &&
      (desc.rfind("Ljava/", 0) == 0 || desc.rfind("Ljavax/", 0) == 0 ||
       desc.rfind("Landroid/", 0) == 0)) {
    if (VClass* bridged = bridge_class_resolver_(this, state, desc)) {
      return bridged;
    }
    if (state != nullptr && state->HasPendingException()) return nullptr;
  }
  return nullptr;
}

VClass* ClassLinker::FindClassImpl(VMState* state, VObject* loader, std::string_view descriptor) {
  // 数组：元素类必须走完整解析（app dex / loader 回落），不能只查 boot 面。
  if (!descriptor.empty() && descriptor[0] == '[') {
    VClass* elem = FindClassImpl(state, loader, descriptor.substr(1));
    return elem == nullptr ? nullptr : FindArrayClass(elem);
  }
  if (VClass* k = FindBootClassImpl(state, loader, descriptor)) return k;
  if (state != nullptr && state->HasPendingException()) return nullptr;
  std::string desc(descriptor);
#if defined(__ANDROID__) && defined(NESTVM_CLASSLOAD_DIAG)
  FindClassTimer find_timer(desc.c_str());
#endif
  // 顺序：boot -> Java loadClass 回落 -> app dex（调用方指定次序）。
  // 回落失败（ClassNotFoundException 等）不终止查找：清掉挂起异常后继续查
  // app dex —— guest 自己的类只存在于 app 的 6 个 dex 里，若在回落处直接返回
  // 失败，com.* / androidx.* 将永远解析不到。
  const bool jdbg = desc == "Lcom/facebook/react/modules/core/JSTimers;";
  // 4.0 标准 BaseDexClassLoader 家族（PathClassLoader/DexClassLoader）快速路径：
  // 其 Java loadClass 语义就是双亲委派 + 自身 DexPathList 查找；直接沿
  // LoaderState 链查 dex 定义即可，避免每个首次解析的 app 类都先回调 guest
  // Java loadClass 并抛一次 CNFE（多 dex 大应用冷启动热点，异常栈日志开销极大）。
  if (loader != nullptr && loader->klass != nullptr) {
    const std::string& ld = loader->klass->descriptor;
    if (ld == "Ldalvik/system/PathClassLoader;" ||
        ld == "Ldalvik/system/DexClassLoader;" ||
        ld == "Ldalvik/system/BaseDexClassLoader;") {
      if (classpath::LoaderState* direct = loaders_.Lookup(loader)) {
        if (VClass* k = FindClassInLoaderChain(direct, desc)) return k;
        if (state != nullptr && state->HasPendingException()) return nullptr;
      }
    }
  }
  if (loader != nullptr) {
    // 4a. Java loadClass 回落（docs 12 章 22.1）
    VClass* k4a = FindClassViaJavaLoadClass(state, loader, desc);
    if (jdbg) __android_log_print(ANDROID_LOG_INFO, "NestVmJDbg", "4a k=%p pend=%d last=%s", (void*)k4a, state ? (int)state->HasPendingException() : -1, last_error_.c_str());
    if (k4a) return k4a;
    // Java loadClass 是回退探测而非最终结论：其抛出的 CNFE 必须清理后再走
    // app dex 链。state 为空（ResolveType/ResolveMethod 等解析路径）时
    // FindClassViaJavaLoadClass 内部借 CurrentSessionState 执行，异常挂在
    // 同一线程状态上——必须用同一 VMState 清理，否则 CNFE 残留会把随后
    // 成功解析的类调用整体判为异常（DefaultTrackSelector$SpatializerWrapperV32）。
    VMState* eff_state = state != nullptr ? state : CurrentSessionState();
    if (eff_state != nullptr && eff_state->HasPendingException()) eff_state->ClearException();
    if (jdbg) __android_log_print(ANDROID_LOG_INFO, "NestVmJDbg", "cleared? pend=%d", state ? (int)state->HasPendingException() : -1);
  }
  // 4b. app loader 链：最后一级。loader 可以是应用安装的子 ClassLoader
  // （如动态模块 ClassLoader，自身无 dex、parent 指向原 app loader）；此时
  // 必须沿 parent 链找到实际持有 dex 的 LoaderState，否则定义该类时解析
  // super/interface 会落空。FindClassInLoaderChain 只做 dex 定义、不回调
  // Java loadClass，因此不会与 fallback_depth_ 递归保护冲突。
  classpath::LoaderState* app_state =
      loader == nullptr ? loaders_.default_app() : loaders_.Lookup(loader);
  if (app_state != nullptr) {
    if (VClass* k = FindClassInLoaderChain(app_state, desc)) {
      if (jdbg) __android_log_print(ANDROID_LOG_INFO, "NestVmJDbg", "4b hit k=%p desc=%s", (void*)k, k->descriptor.c_str());
      return k;
    }
    if (jdbg) __android_log_print(ANDROID_LOG_INFO, "NestVmJDbg", "4b miss pend=%d", state ? (int)state->HasPendingException() : -1);
    if (state != nullptr && state->HasPendingException()) return nullptr;
  }
  // 类供给的边界（Android 语义 + 体积折中）：
  //   - lib 的目标是"全量 android.jar"，但体积太大放不下，因此 java.* / javax.*
  //     允许经反射借用宿主实现——借的是实现，不改流程语义（VM 流程仍按 AOSP）；
  //   - 其余（android.view/widget/androidx 等）禁止按类回落：Android 里类供给由
  //     单一 ClassLoader 链完成，父类缺失即 NoClassDefFoundError。偷偷换成宿主
  //     实现会造出跨世界继承链（androidx.DrawerLayout(guest) extends
  //     android.view.ViewGroup(host)），在 super.<init> 处炸成 InstantiationException。
  //     这些类由 lib/builtin 显式供给，缺类必须显式失败。
  // 实现借用：lib 不整包搬 android.jar/JDK，放不下的类借宿主实现。
  // 覆盖 java.* / javax.* / android.*（含 android.view.*，这是 REV-1.12 的形态：
  // View 树 owner = 宿主反射）。借的是实现，流程语义仍按 AOSP。
  // 按类回落借用宿主实现已移除：类供给只来自 lib / 内建 / boot+app dex 链 /
  // 显式 class overlay。Android 里类供给由单一 ClassLoader 链完成，父类缺失即
  // NoClassDefFoundError；按名换成宿主实现会造出跨世界继承链
  // （androidx.DrawerLayout(guest) extends android.view.ViewGroup(host)），在
  // super.<init> 处炸成 InstantiationException，且宿主 JNI 在 guest fiber 栈上
  // 不可用（借用一律 host JavaVM unavailable）。
  // 能力面（网络/蓝牙/画布等）如需宿主实现，由该能力自己的 seam 显式调用
  // HostBridgeResolveClass（SetBridgeClassResolver 注册的入口），不经过 FindClass。
  if (loader != nullptr) {
    // 4. Java loadClass 回落（docs 12 章 22.1）
    if (VClass* k = FindClassViaJavaLoadClass(state, loader, desc)) return k;
    if (state != nullptr && state->HasPendingException()) return nullptr;
  }
  last_error_ = "class not found: " + desc;
#if defined(__ANDROID__)
  // 定位 loader 链缺 dex 的诊断（低量）：descriptor 在 default_app_/boot_ 的
  // 可见性 + 请求 loader 的链状态。
  if (FirstFindMiss(desc)) {
    classpath::LoaderState* st = loaders_.Lookup(loader);
    dex::DexFile* tmp = nullptr;
    int in_app = loaders_.FindClassDef(loaders_.default_app(), desc, &tmp);
    int in_boot = loaders_.FindClassDef(loaders_.boot(), desc, &tmp);
    size_t st_classes = 0, app_classes = 0;
    if (st != nullptr) for (dex::DexFile* d : st->dex_files) if (d) st_classes += d->NumClassDefs();
    for (dex::DexFile* d : loaders_.default_app()->dex_files) if (d) app_classes += d->NumClassDefs();
    const bool same_dex0 = st != nullptr && !st->dex_files.empty() &&
        !loaders_.default_app()->dex_files.empty() &&
        st->dex_files[0] == loaders_.default_app()->dex_files[0];
    NESTVM_VERBOSE_LOGI("NestVmFindMiss",
                        "%s loader=%s st=%p parent=%p dexes=%zu same_default=%d same_dex0=%d st_classes=%zu | default_app=%d boot=%d app_classes=%zu",
                        desc.c_str(),
                        loader != nullptr && loader->klass != nullptr
                            ? loader->klass->descriptor.c_str()
                            : "-",
                        static_cast<void*>(st), st != nullptr ? static_cast<void*>(st->parent)
                                                              : nullptr,
                        st != nullptr ? st->dex_files.size() : 0,
                        st == loaders_.default_app() ? 1 : 0, same_dex0 ? 1 : 0, st_classes,
                        in_app, in_boot, app_classes);
  }
#endif
  return nullptr;
}

VClass* ClassLinker::FindClassInLoaderChain(classpath::LoaderState* state,
                                            std::string_view descriptor) {
  std::string desc(descriptor);
  dex::DexFile* dex = nullptr;
  uint32_t idx = 0;
  classpath::LoaderState* owner = nullptr;
  if (!loaders_.FindInChain(state, desc, &dex, &idx, &owner)) return nullptr;
  VClass* k = DefineClassImpl(nullptr, dex, idx,
                              owner != nullptr ? owner->DefiningLoader() : nullptr);
#if defined(__ANDROID__)
  if (k == nullptr) {
    // 定义失败归因（最后一个抛出点）：链命中 dex/class_def 却定义失败，
    // 后续 Java loadClass 回落抛 CNFE 会覆盖 last_error_——在此固化坐标。
    __android_log_print(ANDROID_LOG_INFO, "NestVmDefineFail", "%s (in %s): %s", desc.c_str(),
                        dex != nullptr && owner != nullptr && owner->loader_object != nullptr
                            ? "loader"
                            : "-",
                        last_error_.c_str());
  }
#endif
  return k;
}

VClass* ClassLinker::FindClassViaJavaLoadClass(VMState* state, VObject* loader,
                                               const std::string& desc) {
  // 对照 class_linker.cc:3392-3399（FindClassViaClassLoader）：
  //   链上不认识 → 经解释器调用 Java 侧 loadClass(String)；
  //   broken loader 返回 null → 抛 NPE（Dalvik 兼容）；
  //   返回类 descriptor 不匹配 → NoClassDefFoundError；
  //   race-safe 插入（M1 单线程：查重复用）。
  if (fallback_depth_ > 0) return nullptr;  // 递归保护（loadClass 内再查找不回落）
  if (loader == nullptr || loader->klass == nullptr) return nullptr;

  VMethod probe;
  probe.name = "loadClass";
  probe.param_types = {"Ljava/lang/String;"};
  probe.return_type = "Ljava/lang/Class;";
  VMethod* m = loader->klass->FindInterfaceImpl(&probe);
  if (m == nullptr) {
    last_error_ = "loadClass: no ClassLoader.loadClass on " + loader->klass->descriptor;
    return nullptr;
  }

  // 调用 Java loadClass 必须使用真实会话 VMState：栈上临时 VMState 会让
  // InvokeMethodWithContext 认为线程上下文属于另一个会话而重挂，导致同一
  // OS 线程出现两个 guest 线程上下文（<clinit> owner 身份分裂，自死锁）。
  VMState* st = state != nullptr ? state : CurrentSessionState();
  if (st == nullptr) {
    last_error_ = "loadClass: no active VMState for " + desc;
    return nullptr;
  }

  std::string dot = classpath::DescriptorToDot(desc);
  std::u16string udot = DecodeModifiedUtf8(dot);
  VString* name = AllocString(udot);
  if (name == nullptr) {
    st->ThrowNew("Ljava/lang/OutOfMemoryError;", "loadClass name alloc failed");
    return nullptr;
  }
  Value args[2] = {};
  args[0].ref = loader;
  args[1].ref = name;
  Value result{};
  fallback_depth_++;
  bool ok = InvokeMethod(*st, m, args, 2, &result);
  fallback_depth_--;
  if (!ok) {
    // loadClass 抛异常：传递（state 挂 pending_exception）；降级路径记错误。
    // 归因：把抛出异常的类型+message 并入 last_error（壳 DexClassLoader 内部
    // 失败链只能由此向下追）。
    std::string why;
    if (st->pending_exception != nullptr && st->pending_exception->klass != nullptr) {
      VClass* ek = st->pending_exception->klass;
      why = ek->descriptor;
      for (VClass* c = ek; c != nullptr && why.find(": ") == std::string::npos;
           c = c->super_class) {
        for (auto& f : c->instance_fields) {
          if (f.name != "detailMessage") continue;
          ObjHeader* msg = nullptr;
          std::memcpy(&msg,
                      reinterpret_cast<VObject*>(st->pending_exception.get())->field_data() +
                          f.offset,
                      sizeof(msg));
          if (msg != nullptr && msg->klass != nullptr) {
            why += ": " + static_cast<VString*>(msg)->ToModifiedUtf8();
          }
          break;
        }
      }
    }
    last_error_ = "loadClass: Java loadClass threw for " + dot +
                  (why.empty() ? "" : ": " + why);
#if defined(__ANDROID__)
    if (FirstFindMiss(desc)) {
      classpath::LoaderState* lst = loaders_.Lookup(loader);
      dex::DexFile* tmp = nullptr;
      int in_self = loaders_.FindClassDef(lst, desc, &tmp);
      int in_app = loaders_.FindClassDef(loaders_.default_app(), desc, &tmp);
      int in_boot = loaders_.FindClassDef(loaders_.boot(), desc, &tmp);
      classpath::LoaderState* par = lst != nullptr ? lst->parent : nullptr;
      int in_parent = par != nullptr ? loaders_.FindClassDef(par, desc, &tmp) : -2;
      NESTVM_VERBOSE_LOGI("NestVmFindMiss",
          "%s loader=%s st=%p self=%d dexes=%zu parent=%p parent_self=%d | app=%d boot=%d",
          desc.c_str(),
          loader != nullptr && loader->klass != nullptr ? loader->klass->descriptor.c_str()
                                                        : "-",
          static_cast<void*>(lst), in_self, lst != nullptr ? lst->dex_files.size() : 0,
          static_cast<void*>(par), in_parent, in_app, in_boot);
    }
#endif
    return nullptr;
  }
  VClass* got = reinterpret_cast<VClass*>(result.ref);
  if (got == nullptr) {
    st->ThrowNew("Ljava/lang/NullPointerException;",
                 "ClassLoader.loadClass returned null for " + dot);
    last_error_ = "loadClass: broken loader returned null for " + dot;
    return nullptr;
  }
  // AOSP ClassLoader.loadClass 契约只要求返回 Class 对象，不要求其名字与
  // 请求名一致：自定义 ClassLoader 可以返回替代类（组件工厂/热修复/桩实现）。
  // 此时不要把它登记到被请求描述符的全局类表，避免污染真实定义。
  if (got->descriptor == desc) {
    // race-safe 插入：输掉竞争复用胜者。
    runtime_lib::VmSharedMutexUniqueLock lock(class_mu_);
    auto it = class_table_.find(desc);
    if (it != class_table_.end()) return it->second;
    class_table_[desc] = got;
  }
  AttachPendingBuiltinInterfaces(got);
  return got;
}

VClass* ClassLinker::DefineClass(dex::DexFile* dex, uint32_t class_def_idx) {
  classpath::LoaderState* st = loaders_.GetDexLoader(dex);
  return DefineClassImpl(nullptr, dex, class_def_idx,
                         st != nullptr ? st->loader_object : nullptr);
}

VClass* ClassLinker::DefineClass(dex::DexFile* dex, uint32_t class_def_idx, VObject* loader) {
  return DefineClassImpl(nullptr, dex, class_def_idx, loader);
}

VClass* ClassLinker::DefineClassImpl(VMState* state, dex::DexFile* dex, uint32_t class_def_idx,
                                     VObject* loader) {
  (void)state;
  std::string error;
  const dex::ClassDef& def = dex->GetClassDef(class_def_idx);
  std::string descriptor(dex->GetTypeDescriptor(def.class_idx));
  // 同描述符并发定义：先查重；构造完成后再在写锁内二次查重（输家复用胜者）。
  {
    runtime_lib::VmSharedLock lock(class_mu_);
    auto it = class_table_.find(descriptor);
    if (it != class_table_.end()) return it->second;
  }

  VClass* klass = reinterpret_cast<VClass*>(heap_->Alloc(sizeof(VClass), true));
  if (klass == nullptr) {
    last_error_ = "oom: class " + descriptor;
    return nullptr;
  }
  new (klass) VClass();
  // VClass 永久钉住（Alloc keep_pinned=true）：类不支持卸载，GC 不得回收/
  // 复用 VClass 内存；否则并发 GC 扫掉半成品/内建类后块被对象覆盖，解释器
  // 读 receiver->klass->dispatch_cache 直接 SIGSEGV。
  klass->descriptor = descriptor;
  klass->access_flags = def.access_flags;
  klass->dex_file = dex;
  klass->class_def_idx = class_def_idx;
  klass->class_loader = loader;  // M2：登记 class_loader 元数据
  klass->status = ClassStatus::kIdx;
  // 类镜像面（存量缺口根因修复）：VClass 自身即对象——klass 槽挂 class_class，
  // 镜像可走正常 checkcast/instanceof/toString/接口派发（Class.getName 等）。
  // 此前仅 builtin 类镜像挂载，dex 定义类镜像靠解释器 M4.3 回落兜底
  //（ObjectToString/值语义面仍失败——generics 详情拼接 append(mirror) 挂死面）。
  {
    runtime_lib::VmSharedLock lock(class_mu_);
    auto cls_it = class_table_.find("Ljava/lang/Class;");
    if (cls_it != class_table_.end()) klass->klass = cls_it->second;
  }

  dex::ClassData cdata;
  if (def.class_data_off != 0) {
    if (!dex->GetClassData(class_def_idx, &cdata, &error)) {
      last_error_ = error;
#if defined(__ANDROID__)
      __android_log_print(ANDROID_LOG_INFO, "NestVmDefineFail", "%s class-data: %s",
                          descriptor.c_str(), error.c_str());
#endif
      return nullptr;
    }
  }

  // LoadClass：字段/方法元数据。按 class_data 精确大小预分配，避免
  // vector 几何扩容导致的容量浪费与反复 malloc/realloc。
  klass->static_fields.reserve(cdata.static_fields.size());
  klass->instance_fields.reserve(cdata.instance_fields.size());
  klass->direct_methods.reserve(cdata.direct_methods.size());
  klass->virtual_methods.reserve(cdata.virtual_methods.size());
  for (const auto& f : cdata.static_fields) {
    const dex::FieldId& fid = dex->GetFieldId(f.field_idx);
    VField vf;
    vf.declaring = klass;
    vf.name = VmString::FromStable(dex->GetString(fid.name_idx));
    vf.type_descriptor = VmString::FromStable(dex->GetTypeDescriptor(fid.type_idx));
    vf.access_flags = f.access_flags;
    vf.dex_file = dex;
    vf.field_idx = f.field_idx;
    vf.is_static = true;
    klass->static_fields.push_back(std::move(vf));
  }
  for (const auto& f : cdata.instance_fields) {
    const dex::FieldId& fid = dex->GetFieldId(f.field_idx);
    VField vf;
    vf.declaring = klass;
    vf.name = dex->GetString(fid.name_idx);
    vf.type_descriptor = dex->GetTypeDescriptor(fid.type_idx);
    vf.access_flags = f.access_flags;
    vf.dex_file = dex;
    vf.field_idx = f.field_idx;
    vf.is_static = false;
    klass->instance_fields.push_back(std::move(vf));
  }
  if (descriptor == "Landroid/content/Context;") {
    __android_log_print(ANDROID_LOG_INFO, "NestVmDefineCtx",
                        "DefineClassImpl Context static=%zu instance=%zu", cdata.static_fields.size(), cdata.instance_fields.size());
  }
  GetOrCreateDexCache(dex);
  auto load_method = [&](const dex::EncodedMethod& em, std::vector<VMethod>* out) {
    const dex::MethodId& mid = dex->GetMethodId(em.method_idx);
    VMethod vm;
    vm.declaring = klass;
    vm.name = VmString::FromStable(dex->GetString(mid.name_idx));
    FillProto(dex, mid.proto_idx, &vm);
    vm.access_flags = em.access_flags;
    vm.method_idx = em.method_idx;
    if (em.code_off != 0) {
      if ((em.code_off & 3u) != 0 || (em.code_off & 1u) != 0) {
        last_error_ = "misaligned code_off";
        return false;
      }
      // 懒解码：仅记录 code_off，首次执行/分析时才 GetCodeItem。
      vm.code = reinterpret_cast<const dex::CodeItem*>(
          static_cast<uintptr_t>(em.code_off) | uintptr_t{1});
    }
    out->push_back(std::move(vm));
    return true;
  };
  for (const auto& em : cdata.direct_methods)
    if (!load_method(em, &klass->direct_methods)) return nullptr;
  for (const auto& em : cdata.virtual_methods)
    if (!load_method(em, &klass->virtual_methods)) return nullptr;

  // java.lang.* 标准 native（Float/Double 位转换等）绑 intrinsic：vendored lib 类的
  // native 方法无 JNI 注册，这里按登记表挂 VM 实现（否则 UnsatisfiedLinkError）。
  BindWellKnownNatives(klass);

  klass->status = ClassStatus::kLoaded;

  // LoadSuperAndInterfaces 与 LinkClass 完成之前不发布到 class_table_：
  // 其他线程 FindClass 命中半成品（status=kLoaded / super 未链接 / 字段偏移
  // 未排布）就会触发 CheckClassDefinition 的 "definition incomplete" 或
  // 基于残缺 object_size 布局对象。类层次图无环，构建期不会解析回自身；
  // 并发定义同一类时各自完成后再在写锁内二次查重，输家复用胜者。
  if (def.superclass_idx != 0xffffffffu) {
    const std::string super_desc(dex->GetTypeDescriptor(def.superclass_idx));
    klass->super_class = ResolveType(dex, def.superclass_idx);
    if (klass->super_class == nullptr) {
      std::string nested = last_error_;
      last_error_ = "super not found for " + descriptor + " (super=" + super_desc +
                    (nested.empty() ? "" : ", cause=" + nested) + ")";
#if defined(__ANDROID__)
      __android_log_print(ANDROID_LOG_INFO, "NestVmDefineFail", "%s super=%s cause=%s",
                          descriptor.c_str(), super_desc.c_str(), nested.c_str());
#endif
      return nullptr;
    }
  }
  uint32_t niface = dex->GetInterfaceCount(class_def_idx);
  for (uint32_t i = 0; i < niface; i++) {
    uint32_t iface_idx = dex->GetInterfaceTypeIdx(class_def_idx, i);
    VClass* iface = ResolveType(dex, iface_idx);
    if (iface == nullptr) {
      // 归因：接口解析失败此前静默返回、复用上一次残留 last_error（实证：
      // androidx.fragment.app.Fragment 报成无关的 VectorDrawableCompat）。
      last_error_ = "interface not found: " +
                    std::string(dex->GetTypeDescriptor(iface_idx)) + " for " + descriptor;
#if defined(__ANDROID__)
      __android_log_print(ANDROID_LOG_INFO, "NestVmDefineFail", "%s super=%s cause=%s",
                          descriptor.c_str(), "iface", last_error_.c_str());
#endif
      return nullptr;
    }
    klass->interfaces.push_back(iface);
  }

  if (!LinkClass(klass)) {
#if defined(__ANDROID__)
    __android_log_print(ANDROID_LOG_INFO, "NestVmDefineFail", "%s link: %s",
                        descriptor.c_str(), last_error_.c_str());
#endif
    return nullptr;
  }
  {
    runtime_lib::VmSharedMutexUniqueLock lock(class_mu_);
    auto it = class_table_.find(descriptor);
    if (it != class_table_.end()) return it->second;
    class_table_[descriptor] = klass;
    all_classes_.push_back(klass);
  }
  // P0 翻转：接口类由 runtime.dex 提供——定义即补挂内建 owner 的接口向量
  AttachPendingBuiltinInterfaces(klass);
  // ART 口径：CRC32/BigInteger/AES 等按 intrinsic 执行，仅替换执行载体。
  BindRuntimeDexIntrinsicsForClass(klass);
  return klass;
}

bool ClassLinker::LinkClass(VClass* klass) {
  // 超类必须已完成布局（status >= kResolved 且 object_size 已赋值）：残骸超类
  // 会让本节从 off=0 续排，子类字段与超类字段重叠（堆混型），且子类
  // object_size 建立在残缺布局上。
  if (klass->super_class != nullptr &&
      (klass->super_class->status < ClassStatus::kResolved ||
       klass->super_class->object_size < sizeof(ObjHeader))) {
    last_error_ = "super not linked: " + klass->super_class->descriptor + " for " +
                  klass->descriptor;
    return false;
  }
  // 字段布局：从父类对象尾部续排（docs 03 章 11.3）；reference 优先分组留待后置
  uint32_t off = 0;
  if (klass->super_class != nullptr) {
    uint32_t super_size = klass->super_class->object_size;
    if (super_size >= sizeof(ObjHeader)) off = super_size - static_cast<uint32_t>(sizeof(ObjHeader));
  }
  for (auto& f : klass->instance_fields) {
    f.offset = off;
    off += FieldSlotSize(f.type_descriptor);
  }
  klass->object_size = sizeof(ObjHeader) + off;

  uint32_t slot = 0;
  for (auto& f : klass->static_fields) f.offset = slot++;
  // JLS 2.12 默认值语义：static 字段零初始化。注意 `Value{}` 花括号聚合初始化
  // 只清首成员（4 字节），高 4 字节不确定——必须显式全宽清零。
  Value zero;
  std::memset(&zero, 0, sizeof(zero));
  klass->static_storage.assign(klass->static_fields.size(), zero);

  // vtable：复制父表，同签名覆盖，新方法追加（docs 03 章 11.3）
  klass->vtable.clear();
  if (klass->super_class != nullptr) klass->vtable = klass->super_class->vtable;
  // 预分配最终容量（父表 + 本类虚方法数上限）：避免 push_back 几何扩容
  // 留下 25%~50% 的容量浪费（Zhihu ~1000 个 vtable 合计多占 MB 级）。
  klass->vtable.reserve(klass->vtable.size() + klass->virtual_methods.size());
  // 大虚表用一次性 (name, proto) -> 槽位哈希定位覆盖，避免逐方法线性扫表
  // O(v²)；小表保持线性避免哈希开销倒挂。均保持「同签名覆盖既有槽位、
  // 否则按声明顺序追加」语义。
  if (klass->vtable.size() + klass->virtual_methods.size() > 32) {
    std::unordered_map<const VMethod*, uint32_t, VMethodSigHash, VMethodSigEqual> slots;
    slots.reserve(klass->vtable.size() + klass->virtual_methods.size());
    for (uint32_t i = 0; i < klass->vtable.size(); ++i) slots.emplace(klass->vtable[i], i);
    for (auto& m : klass->virtual_methods) {
      auto it = slots.find(&m);
      if (it != slots.end()) {
        klass->vtable[it->second] = &m;
      } else {
        slots.emplace(&m, static_cast<uint32_t>(klass->vtable.size()));
        klass->vtable.push_back(&m);
      }
    }
  } else {
    for (auto& m : klass->virtual_methods) {
      bool replaced = false;
      for (VMethod*& slot_m : klass->vtable) {
        if (SameSignature(*slot_m, m)) {
          slot_m = &m;
          replaced = true;
          break;
        }
      }
      if (!replaced) klass->vtable.push_back(&m);
    }
  }

  klass->status = ClassStatus::kResolved;
  return true;
}

VClass* ClassLinker::ResolveType(dex::DexFile* dex, uint32_t type_idx, VMState* state) {
  DexCache* cache = GetOrCreateDexCache(dex);
  if (VClass* cached = cache->types.Load(type_idx)) return cached;
  // 借 dex 归属 loader 做委派查找（ART：DexCache 按 ClassLoader 注册）
  classpath::LoaderState* st = loaders_.GetDexLoader(dex);
  VObject* loader = st != nullptr ? st->loader_object : nullptr;
  const std::string type_desc(dex->GetTypeDescriptor(type_idx));
  const bool jdbg = type_desc == "Lcom/facebook/react/modules/core/JSTimers;";
  if (jdbg) __android_log_print(ANDROID_LOG_INFO, "NestVmJDbg", "ResolveType enter dex=%p idx=%u loader=%p st=%p pend=%d", (void*)dex, type_idx, (void*)loader, (void*)st, state ? (int)state->HasPendingException() : -1);
  VClass* k = FindClassImpl(state, loader, type_desc);
  if (jdbg) __android_log_print(ANDROID_LOG_INFO, "NestVmJDbg", "ResolveType out k=%p desc=%s pend=%d last=%s", (void*)k, k ? k->descriptor.c_str() : "-", state ? (int)state->HasPendingException() : -1, last_error_.c_str());
  if (type_desc == "Lcom/netease/cloudmusic/reactnative/k0;") {
    __android_log_print(ANDROID_LOG_INFO, "NestVmK0Dbg",
        "ResolveType k0 -> %p pending=%d last=%s loader=%p", (void*)k,
        state ? (int)state->HasPendingException() : -1, last_error_.c_str(),
        (void*)loader);
  }
  if (k == nullptr) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmPm",
                        "ResolveTypeFail dex=%p desc=%s st=%p loader=%p default_has=%d boot_has=%d last=%s",
                        static_cast<void*>(dex), type_desc.c_str(),
                        static_cast<void*>(st), static_cast<void*>(loader),
                        loaders_.FindClassDef(loaders_.default_app(), type_desc, nullptr),
                        loaders_.FindClassDef(loaders_.boot(), type_desc, nullptr),
                        last_error_.c_str());
  }
  if (k != nullptr) cache->types.Store(type_idx, k);
  return k;
}

VString* ClassLinker::ResolveString(dex::DexFile* dex, uint32_t string_idx) {
  DexCache* cache = GetOrCreateDexCache(dex);
  if (VString* cached = cache->strings.Load(string_idx)) return cached;
  const std::string_view mutf8 = dex->GetString(string_idx);
  // DexFile::GetString 已经完成 MUTF-8 -> UTF-8；这里只做 UTF-8 -> UTF-16。
  // 不能把 4 字节补充平面序列继续按 MUTF-8 三字节解码，否则 Emoji 会损坏成
  // 随机 CJK 字符 + NUL。
  std::u16string chars;
  chars.reserve(mutf8.size());
  for (size_t i = 0; i < mutf8.size();) {
    unsigned char c = mutf8[i];
    if (c < 0x80) {
      chars.push_back(c);
      i += 1;
    } else if ((c & 0xE0) == 0xC0) {
      uint32_t cp = (c & 0x1F) << 6;
      if (i + 1 < mutf8.size()) cp |= static_cast<unsigned char>(mutf8[i + 1]) & 0x3F;
      chars.push_back(static_cast<char16_t>(cp));
      i += 2;
    } else if ((c & 0xF0) == 0xE0) {
      uint32_t cp = (c & 0x0F) << 12;
      if (i + 1 < mutf8.size()) cp |= (static_cast<unsigned char>(mutf8[i + 1]) & 0x3F) << 6;
      if (i + 2 < mutf8.size()) cp |= static_cast<unsigned char>(mutf8[i + 2]) & 0x3F;
      chars.push_back(static_cast<char16_t>(cp));
      i += 3;
    } else if ((c & 0xF8) == 0xF0) {
      uint32_t cp = (c & 0x07) << 18;
      if (i + 1 < mutf8.size()) cp |= (static_cast<unsigned char>(mutf8[i + 1]) & 0x3F) << 12;
      if (i + 2 < mutf8.size()) cp |= (static_cast<unsigned char>(mutf8[i + 2]) & 0x3F) << 6;
      if (i + 3 < mutf8.size()) cp |= static_cast<unsigned char>(mutf8[i + 3]) & 0x3F;
      if (cp >= 0x10000 && cp <= 0x10FFFF) {
        cp -= 0x10000;
        chars.push_back(static_cast<char16_t>(0xD800 + (cp >> 10)));
        chars.push_back(static_cast<char16_t>(0xDC00 + (cp & 0x3FF)));
      } else {
        chars.push_back(0xFFFD);
      }
      i += 4;
    } else {
      chars.push_back(0xFFFD);
      i += 1;
    }
  }
  VString* interned = intern_->Lookup(chars);
  if (interned == nullptr) {
    VString* fresh = AllocString(chars);
    if (fresh == nullptr) return nullptr;
    // 竞态：Lookup 与 Intern 之间可能已有其他线程驻留同内容字符串；
    // 必须使用 Intern 返回的规范对象（表内根），否则 DexCache 缓存的是
    // 未入表副本，GC 回收后 const-string 命中缓存得到悬挂指针。
    interned = intern_->Intern(fresh);
  }
  cache->strings.Store(string_idx, interned);
  return interned;
}

VMethod* ClassLinker::ResolveMethod(dex::DexFile* dex, uint32_t method_idx, VMState* state) {
  DexCache* cache = GetOrCreateDexCache(dex);
  if (VMethod* cached = cache->methods.Load(method_idx)) return cached;
  const dex::MethodId& mid = dex->GetMethodId(method_idx);
  VClass* klass = ResolveType(dex, mid.class_idx, state);
  if (klass == nullptr) {
#if defined(__ANDROID__)
    {
      std::string desc(dex->GetTypeDescriptor(mid.class_idx));
      __android_log_print(ANDROID_LOG_WARN, "NestVmMethodMissNullClass",
                          "dex=%p idx=%u type_idx=%u desc=%s err=%s",
                          (void*)dex, method_idx, mid.class_idx, desc.c_str(),
                          last_error_.c_str());
    }
#endif
    return nullptr;
  }

  VMethod target;
  target.name = dex->GetString(mid.name_idx);
  FillProto(dex, mid.proto_idx, &target);

  VMethod* found = nullptr;
  for (VClass* k = klass; k != nullptr && found == nullptr; k = k->super_class) {
    for (auto& m : k->direct_methods)
      if (SameSignature(m, target)) {
        found = &m;
        break;
      }
    if (found == nullptr) {
      for (auto& m : k->virtual_methods)
        if (SameSignature(m, target)) {
          found = &m;
          break;
        }
    }
    if (found == nullptr && k->IsInterface()) {
      for (auto& m : k->virtual_methods)
        if (SameSignature(m, target)) {
          found = &m;
          break;
        }
    }
  }
  // super 链未命中：接口闭包回落（JLS 方法解析含超接口，见
  // FindInInterfaceClosure 注释）
  if (found == nullptr) found = FindInInterfaceClosure(klass, target);
  // 借用类（host-backed）的方法表可能不全：按引用补一条桥接方法再重试，
  // 否则这里会以 NoSuchMethodError 结束，而宿主其实有该方法。
  if (found == nullptr && bridge_method_refresher_ != nullptr) {
    found = bridge_method_refresher_(this, klass, target);
  }
  if (found != nullptr) cache->methods.Store(method_idx, found);
  else {
    last_error_ = "method not found: " + target.name;
#if defined(__ANDROID__)
    {
      std::string names;
      auto append_sig = [&](VMethod& m, char kind) {
        if (names.size() > 1800) return;
        names += kind;
        names += m.name;
        names += "(";
        for (size_t i = 0; i < m.param_types.size(); ++i) {
          if (i) names += ",";
          names += m.param_types[i];
        }
        names += ")";
        names += m.return_type;
        names += ";";
      };
      for (auto& m : klass->direct_methods) append_sig(m, 'D');
      for (auto& m : klass->virtual_methods) append_sig(m, 'V');
      std::string want_sig = target.name + "(";
      for (size_t i = 0; i < target.param_types.size(); ++i) {
        if (i) want_sig += ",";
        want_sig += target.param_types[i];
      }
      want_sig += ")" + target.return_type;
      std::string same_name;
      for (auto& m : klass->direct_methods) {
        if (m.name == target.name) {
          same_name += "D" + m.name + "(";
          for (size_t i = 0; i < m.param_types.size(); ++i) {
            if (i) same_name += ",";
            same_name += m.param_types[i];
          }
          same_name += ")" + m.return_type + ";";
        }
      }
      for (auto& m : klass->virtual_methods) {
        if (m.name == target.name) {
          same_name += "V" + m.name + "(";
          for (size_t i = 0; i < m.param_types.size(); ++i) {
            if (i) same_name += ",";
            same_name += m.param_types[i];
          }
          same_name += ")" + m.return_type + ";";
        }
      }
      __android_log_print(ANDROID_LOG_INFO, "NestVmMethodMiss",
                          "klass=%s status=%d direct=%zu virtual=%zu dex=%p idx=%u loader=%p want=%s same_name=[%s]",
                          klass->descriptor.c_str(), (int)klass->status,
                          klass->direct_methods.size(), klass->virtual_methods.size(),
                          (void*)klass->dex_file, klass->class_def_idx,
                          (void*)klass->class_loader, want_sig.c_str(),
                          same_name.c_str());
    }
#endif
  }
  return found;
}

VField* ClassLinker::ResolveField(dex::DexFile* dex, uint32_t field_idx) {
  DexCache* cache = GetOrCreateDexCache(dex);
  if (VField* cached = cache->fields.Load(field_idx)) return cached;
  const dex::FieldId& fid = dex->GetFieldId(field_idx);
  VClass* klass = ResolveType(dex, fid.class_idx);
  if (klass == nullptr) return nullptr;
  std::string name(dex->GetString(fid.name_idx));
  std::string type(dex->GetTypeDescriptor(fid.type_idx));
  VField* found = nullptr;
  for (VClass* k = klass; k != nullptr && found == nullptr; k = k->super_class) {
    for (auto& f : k->static_fields)
      if (f.name == name && f.type_descriptor == type) {
        found = &f;
        break;
      }
    if (found == nullptr) {
      for (auto& f : k->instance_fields)
        if (f.name == name && f.type_descriptor == type) {
          found = &f;
          break;
        }
    }
  }
  // super 链未命中：接口闭包回落（JLS 5.4.3.2 字段解析含超接口，见
  // FindFieldInInterfaceClosure 注释——PrettyPrinter.DEFAULT_SEPARATORS 形）
  if (found == nullptr) found = FindFieldInInterfaceClosure(klass, name, type);
  if (found != nullptr) cache->fields.Store(field_idx, found);
  else {
    std::string chain;
    for (VClass* k = klass; k != nullptr; k = k->super_class) {
      if (!chain.empty()) chain += " -> ";
      chain += k->descriptor;
      chain += "(if=" + std::to_string(k->instance_fields.size()) +
               ",sf=" + std::to_string(k->static_fields.size()) + ")";
    }
    __android_log_print(ANDROID_LOG_INFO, "NestVmFieldMiss", "class=%s name=%s type=%s chain=%s",
                        klass->descriptor.c_str(), name.c_str(), type.c_str(), chain.c_str());
    last_error_ = "field not found: " + name;
  }
  return found;
}

namespace {

}  // namespace

void ClassLinker::FinishClinit(VClass* klass, ClassStatus status) {
  NESTVM_VERBOSE_LOGI("NestVmClinitDone", "%s status=%d tid=%d",
                     klass ? klass->descriptor.c_str() : "(null)",
                     klass ? (int)status : -1, (int)syscall(SYS_gettid));
  {
    std::lock_guard<std::mutex> lock(clinit_mutex_);
    klass->status = status;
    clinit_owners_.erase(klass);
    clinit_waiters_.erase(klass);
    clinit_epoch_.fetch_add(1, std::memory_order_release);
  }
  clinit_cv_.notify_all();
}

bool ClassLinker::InitializeClass(VClass* klass, VMState* state) {
  if (klass == nullptr) return false;
  {
    std::lock_guard<std::mutex> lock(clinit_mutex_);
    if (klass->status == ClassStatus::kInitialized) return true;
  }
  // 原生线程（JNI 回调 / guest native 线程）首次触发类初始化时还没有挂接
  // 线程上下文：必须先建立稳定 guest 上下文，否则本次 <clinit> 认领的 owner
  // 是临时 token，<clinit> 内进入解释器时懒挂接出新 ctx，递归 EnsureClassInitialized
  // 会把自己当成别的线程等待而自锁（MessageDigest.<clinit> sput 自死锁实证）。
  if (state != nullptr) EnsureGuestThreadForJava(state);
  void* me = CurrentGuestThreadHandle();
  if (me == nullptr) {
    thread_local char local_token;
    me = &local_token;
  }
  // 按类状态机并发：不同类（无父子/循环依赖）的 <clinit> 可跨 OS 线程并行，
  // 仅对同一类的等待由 clinit_waiters_/clinit_cv_ 串行化。
  return InitializeClassImpl(klass, state, me);
}

bool ClassLinker::InitializeClassImpl(VClass* klass, VMState* state, void* me) {

  // JLS 12.4.2：必须先完成父类初始化，再把本类标记为 kInitializing。
  // 若提前认领本类，父类 <clinit> 引用本类/另一个子类时会出现伪循环等待：
  // A 线程持有子类 X 的初始化锁并等父类 S，B 线程持有 S 等 X。
  bool super_done = false;
  for (;;) {
    bool need_super = false;
    {
      std::unique_lock<std::mutex> lock(clinit_mutex_);
      if (klass->status == ClassStatus::kInitialized) return true;
      if (klass->status == ClassStatus::kInitializing) {
        void* owner = nullptr;
        auto own = clinit_owners_.find(klass);
        if (own != clinit_owners_.end()) owner = own->second;
        // 同任务递归进入（clinit 内引用本类）直通（docs 03 章 12 重入语义）。
        if (me == owner) return true;
        // 不同线程：在条件变量上等待初始化完成（释放类初始化互斥锁）。
        const auto wait_start = std::chrono::steady_clock::now();
        clinit_wait_count_.fetch_add(1, std::memory_order_relaxed);
        clinit_waiters_[klass].push_back(me);
        // 等待类初始化完成等价于 ART 的 Object#wait/monitor 阻塞态：本线程在
        // 条件变量上不再执行 Java 代码，但调用方帧仍在栈上（GC 会保守扫描）；
        // 登记为 GC 安全点阻塞，避免 GC STW 为等待 clinit 的线程固定空等 5s，
        // 甚至与持有该类初始化权的线程触发 GC 形成等待超时链。
        NestVmGuestNativeBlockBegin();
        // 等待必须是可取消的：guest 进入收卷后，持有 <clinit> 的线程可能已被
        // 静默中止或直接退出，这里不能无限期阻塞在 condition_variable 上。
        // 用短超时轮询取消标志（对应 ART 线程挂起/中断等待 monitor 的语义），
        // 正常路径下仅多一次谓词检查，不会引入忙等。
        for (;;) {
          if (klass->status != ClassStatus::kInitializing) break;
          if (GuestExecutionCancelled()) break;
          clinit_cv_.wait_for(lock, std::chrono::milliseconds(20),
                              [&] { return klass->status != ClassStatus::kInitializing; });
          const uint64_t stalled_ms = static_cast<uint64_t>(
              std::chrono::duration_cast<std::chrono::milliseconds>(
                  std::chrono::steady_clock::now() - wait_start).count());
          if (stalled_ms > 3000 && stalled_ms % 2000 < 20) {
            void* cur_owner = nullptr;
            auto cur = clinit_owners_.find(klass);
            if (cur != clinit_owners_.end()) cur_owner = cur->second;
            NESTVM_VERBOSE_LOGI("NestVmClinitStuck", "%s waited %llu ms owner=%p me=%p",
                               klass->descriptor.c_str(),
                               (unsigned long long)stalled_ms, cur_owner, me);
          }
        }
        NestVmGuestNativeBlockEnd();
        const bool wait_cancelled = GuestExecutionCancelled() &&
                                    klass->status == ClassStatus::kInitializing;
        const uint64_t waited_ns = static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::steady_clock::now() - wait_start).count());
        clinit_wait_nanos_.fetch_add(waited_ns, std::memory_order_relaxed);
        if (waited_ns > 100ull * 1000 * 1000) {
          NESTVM_VERBOSE_LOGI("NestVmClinitWait", "%s waited %llu ms", klass->descriptor.c_str(),
                             (unsigned long long)(waited_ns / 1000000));
        }

        auto wit = clinit_waiters_.find(klass);
        if (wit != clinit_waiters_.end()) {
          std::vector<void*>& waiters = wit->second;
          for (size_t i = 0; i < waiters.size(); i++) {
            if (waiters[i] == me) {
              waiters.erase(waiters.begin() + static_cast<long>(i));
              break;
            }
          }
          if (waiters.empty()) clinit_waiters_.erase(wit);
        }
        if (wait_cancelled) return false;
        return klass->status == ClassStatus::kInitialized;
      }
      if (super_done) {
        // 认领初始化（状态 + owner 同刻登记）。
        klass->status = ClassStatus::kInitializing;
        clinit_owners_[klass] = me;
        NESTVM_VERBOSE_LOGI("NestVmClinitClaim", "%s owner=%p tid=%d",
                           klass->descriptor.c_str(), me,
                           (int)syscall(SYS_gettid));
        break;
      }
      need_super = true;
    }
    if (need_super) {
      if (klass->super_class != nullptr && !InitializeClass(klass->super_class, state)) {
        std::lock_guard<std::mutex> lock(clinit_mutex_);
        if (klass->status != ClassStatus::kInitialized &&
            klass->status != ClassStatus::kInitializing) {
          klass->status = ClassStatus::kResolved;
        }
        return false;
      }
      super_done = true;
    }
  }

  // static encoded values（docs 03 章 11.4）
  if (klass->dex_file != nullptr && klass->class_def_idx < klass->dex_file->NumClassDefs()) {
    const dex::ClassDef& def = klass->dex_file->GetClassDef(klass->class_def_idx);
    if (def.static_values_off != 0) {
      std::vector<dex::EncodedValue> values;
      std::string error;
      if (!klass->dex_file->GetStaticValues(klass->class_def_idx, &values, &error)) {
        last_error_ = error;
        FinishClinit(klass, ClassStatus::kResolved);
        return false;
      }
      for (size_t i = 0; i < values.size() && i < klass->static_fields.size(); i++) {
        // 防御：static_storage 与 static_fields 失配（内建注册后追加字段/链接
        // 半途失败路径）时按零值扩容，绝不越界写（SEGV@0 事故根因）。
        if (i >= klass->static_storage.size()) {
          Value zero;
          std::memset(&zero, 0, sizeof(zero));
          klass->static_storage.resize(klass->static_fields.size(), zero);
        }
        Value& slot = klass->static_storage[i];
        const dex::EncodedValue& ev = values[i];
        switch (ev.kind) {
          case dex::EncodedValue::Kind::kInt:
          case dex::EncodedValue::Kind::kBoolean:
            slot.l = ev.int_value;
            break;
          case dex::EncodedValue::Kind::kLong:
            slot.l = ev.int_value;
            break;
          case dex::EncodedValue::Kind::kFloat:
            slot.l = static_cast<int64_t>(ev.bits);
            break;
          case dex::EncodedValue::Kind::kDouble:
            slot.l = static_cast<int64_t>(ev.bits);
            break;
          case dex::EncodedValue::Kind::kString:
            slot.ref = reinterpret_cast<ObjHeader*>(ResolveString(klass->dex_file, ev.idx));
            break;
          case dex::EncodedValue::Kind::kType:
            slot.ref = reinterpret_cast<ObjHeader*>(ResolveType(klass->dex_file, ev.idx));
            break;
          case dex::EncodedValue::Kind::kNull:
          case dex::EncodedValue::Kind::kZero:
            slot.l = 0;
            break;
        }
      }
    }
  }

  // <clinit>
  VMethod* clinit = nullptr;
  for (auto& m : klass->direct_methods) {
    if (m.name == "<clinit>") {
      clinit = &m;
      break;
    }
  }
  if (clinit != nullptr && clinit->HasCode() && state != nullptr) {
    const auto clinit_start = std::chrono::steady_clock::now();
    Value result;
    const bool clinit_ok = InvokeMethod(*state, clinit, nullptr, 0, &result);
    const uint64_t clinit_ns = static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now() - clinit_start).count());
    if (clinit_ns > 100ull * 1000 * 1000) {
      NESTVM_VERBOSE_LOGI("NestVmClinitSlow", "%s %llu ms", klass->descriptor.c_str(),
                         (unsigned long long)(clinit_ns / 1000000));
    }
    if (!clinit_ok) {
#if defined(__ANDROID__)
      ObjHeader* pending = state->pending_exception;
      const char* pending_desc =
          (pending != nullptr && pending->klass != nullptr)
              ? pending->klass->descriptor.c_str()
              : "(none)";
      __android_log_print(ANDROID_LOG_ERROR, "NestVmClinitFail",
                          "klass=%s ex=%s cancelled=%d",
                          klass->descriptor.c_str(), pending_desc,
                          GuestExecutionCancelled() ? 1 : 0);
      for (const std::string& frame : state->last_throw_backtrace) {
        __android_log_print(ANDROID_LOG_ERROR, "NestVmClinitFail", "  at %s",
                            frame.c_str());
      }
#endif
      // <clinit> 异常：包装留给调用方（docs 03 章 12），这里记录 erroneous 语义
      FinishClinit(klass, ClassStatus::kResolved);
      return false;
    }
  }

  FinishClinit(klass, ClassStatus::kInitialized);
  return true;
}

VObject* ClassLinker::AllocObject(VClass* klass) {
  // 未完成链接（status=kLoaded / 布局缺失 object_size）的类不得实例化：
  // ART 对 ERRONEOUS 类抛 NoClassDefFoundError；此处无 VMState，返回 nullptr
  // 由调用方按分配失败处理（NewView 等已判空）。残骸类曾以 object_size=0
  // 进入 Heap::Alloc → bump 到 region 末端写越界（SIGSEGV 实证）。
  if (klass == nullptr) return nullptr;
  if (klass->object_size < sizeof(ObjHeader) || klass->status == ClassStatus::kLoaded) {
    last_error_ = "alloc on unlinked class: " + klass->descriptor;
    return nullptr;
  }
  void* mem = heap_->Alloc(klass->object_size);
  if (mem == nullptr) return nullptr;
  VObject* obj = new (mem) VObject();
  // Java 语义：字段零初始化由 Heap::AllocRaw 在分配点完成（空闲链复用/arena
  // bump/新 region 三条路径都 memset 整块）。各 <init> intrinsic 不得再清
  // 整实例区——dex 允许在 invoke-direct super 之前写字段（合成 this$0），
  // 超级构造器整块清零会冲掉它。
  obj->klass = klass;
  return obj;
}

VArray* ClassLinker::AllocArray(VClass* array_class, int32_t length) {
  if (length < 0) return nullptr;
  uint8_t elem = 8;
  if (array_class != nullptr && array_class->descriptor.size() >= 2) {
    switch (array_class->descriptor[1]) {
      case 'Z':
      case 'B':
        elem = 1;
        break;
      case 'C':
      case 'S':
        elem = 2;
        break;
      case 'I':
      case 'F':
        elem = 4;
        break;
      default:  // J / D / [ / L
        elem = 8;
        break;
    }
  }
  size_t size = sizeof(VArray) + static_cast<size_t>(length) * elem;
  void* mem = heap_->Alloc(size);
  if (mem == nullptr) return nullptr;
  VArray* arr = new (mem) VArray();
  arr->klass = array_class;
  arr->length = length;
  arr->elem_size = elem;
  return arr;
}

VString* ClassLinker::AllocString(std::u16string_view chars) {
  size_t size = sizeof(VString) + chars.size() * sizeof(uint16_t);
  void* mem = heap_->Alloc(size);
  if (mem == nullptr) return nullptr;
  VString* str = new (mem) VString();
  str->klass = nullptr;  // 由 VM 内置 String 类填充（见 builtins）
  {
    runtime_lib::VmSharedLock lock(class_mu_);
    auto it = class_table_.find("Ljava/lang/String;");
    if (it != class_table_.end()) str->klass = it->second;
  }
  str->length = static_cast<int32_t>(chars.size());
  std::memcpy(str->chars(), chars.data(), chars.size() * sizeof(uint16_t));
  return str;
}

void ClassLinker::RetireDexFile(dex::DexFile* dex) {
  // docs 03 章 10.2：加固器再生成/close 路径退役旧 DexFile——
  // 清 DexCache、退类索引（class_table_ 条目移除，等新 DexFile 重建 DefineClass）。
  if (dex == nullptr) return;
  {
    runtime_lib::VmSharedMutexUniqueLock lock(class_mu_);
    size_t matched = 0;
    std::string sample;
    dex_caches_.erase(dex);
    dex->dex_cache = nullptr;
    for (VClass* k : all_classes_) {
      if (k->dex_file != dex) continue;
      matched++;
#if defined(__ANDROID__)
      if (matched <= 4) {
        if (!sample.empty()) sample += ",";
        sample += k->descriptor;
      }
#endif
      auto it = class_table_.find(k->descriptor);
      if (it != class_table_.end() && it->second == k) class_table_.erase(it);
      // DexCache 即将随旧 DexFile 一起销毁：清掉方法上的快路径指针，避免悬空。
      k->status = ClassStatus::kNotReady;
    }
#if defined(__ANDROID__)
    __android_log_print(ANDROID_LOG_INFO, "NestVmRetireDex",
                        "dex=%p classes=%zu sample=%s", (void*)dex, matched,
                        sample.c_str());
#endif
  }
  dex_cache_epoch_.fetch_add(1, std::memory_order_release);
}

}  // namespace nestvm::runtime
