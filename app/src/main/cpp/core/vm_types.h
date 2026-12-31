// 对象模型（语义对照 third_party/art/runtime/mirror/）
#pragma once

#include <atomic>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "dex/dex_file.h"

namespace nestvm::runtime {

struct VClass;
struct VMethod;
struct VField;
struct DexCache;
struct VMState;

// ART 兼容对象头：managed object 只包含 8 字节 klass 指针。
// monitor/identity 元数据不得占用实例字段区，否则 native 代码按 ART 的
// 8 字节字段起点直接读取实例字段时会错位到 VM 私有槽。
struct ObjHeader {
  VClass* klass = nullptr;
};

// 普通对象：实例字段区紧随对象头之后（byte 偏移 = sizeof(ObjHeader)+field.offset）
struct VObject : ObjHeader {
  uint8_t* field_data() { return reinterpret_cast<uint8_t*>(this) + sizeof(ObjHeader); }
  const uint8_t* field_data() const {
    return reinterpret_cast<const uint8_t*>(this) + sizeof(ObjHeader);
  }
};

// 数组：元素区紧随 length 之后。元素按 JVM/ART 原生宽度紧凑排布
// （boolean/byte=1、char/short=2、int/float=4、long/double/reference=8），
// elem_size 存在 length 后的对齐填充中，保持 sizeof(VArray) 不变。
struct VArray : ObjHeader {
  int32_t length = 0;
  uint8_t elem_size = 0;  // 0 视为 8（引用数组/未初始化兼容）
  uint8_t* data() { return reinterpret_cast<uint8_t*>(this) + sizeof(VArray); }
  const uint8_t* data() const { return reinterpret_cast<const uint8_t*>(this) + sizeof(VArray); }
  size_t elem_size_bytes() const { return elem_size != 0 ? elem_size : 8; }
  uint8_t* element(int32_t index) {
    return data() + static_cast<size_t>(index) * elem_size_bytes();
  }
  const uint8_t* element(int32_t index) const {
    return data() + static_cast<size_t>(index) * elem_size_bytes();
  }
  uint64_t load_raw(int32_t index) const {
    uint64_t v = 0;
    std::memcpy(&v, element(index), elem_size_bytes());
    return v;
  }
  void store_raw(int32_t index, uint64_t bits) {
    std::memcpy(element(index), &bits, elem_size_bytes());
  }
};
static_assert(sizeof(VArray) == sizeof(ObjHeader) + 8, "VArray header layout");

// String：UTF-16 chars 紧随 length 之后
struct VString : ObjHeader {
  int32_t length = 0;
  uint16_t* chars() { return reinterpret_cast<uint16_t*>(this) + (sizeof(VString) / 2); }
  const uint16_t* chars() const {
    return reinterpret_cast<const uint16_t*>(this) + (sizeof(VString) / 2);
  }
  std::string ToModifiedUtf8() const;
};

// 解码 MUTF-8（DEX class descriptor / 类名等 std::string 外部表示）为 UTF-16。
// 注意：不能把 UTF-8 字节逐个宽化为 UTF-16 code unit（Cyrillic 等非 ASCII
// 类名会变成 mojibake，导致 ClassLoader.loadClass 找不到 dex 中真实类）。
std::u16string DecodeModifiedUtf8(std::string_view bytes);

// 字段值槽（static storage / instance field 统一 8 字节槽）
//
// NSDMI（int64_t l = 0）为【根因修复】：聚合初始化 `Value{}` / `Value r{};`
// 只对首成员做值初始化，联合体尾 4 字节按标准不保证清零——arm64 -O0（debug）
// 代码生成为 `str wzr`（4 字节）+ `ldr x0`（8 字节返回），返回寄存器高 32 位
// 带栈垃圾；深递归下该垃圾稳定为堆指针高半（0xb400007a00000000 形态），
// 经 intrinsic 返回值 -> move-result-object -> check-cast 解引用 SIGSEGV。
// 给宽成员挂 NSDMI 后 `Value{}`/`Value v;` 全 8 字节清零（已对照 NDK clang
// 28 aarch64 -O0/-O2 代码生成验证：str xzr 全宽）。
union Value {
  int64_t l = 0;
  int32_t i;
  float f;
  double d;
  ObjHeader* ref;
};

enum class ClassStatus : uint8_t {
  kNotReady,
  kIdx,
  kLoaded,
  kResolved,
  kVerified,
  kInitializing,
  kInitialized,
};

// 紧凑不可变字符串：8B（48 位指针 + 16 位长度打包）替代原 16B（指针+长度）。
// 构造/赋值把字节驻留进进程级去重字符串池（NUL 结尾，c_str() 可用）；从
// DexFile 稳定 arena 取得的内容可用 FromStable 零拷贝引用（同样 NUL 结尾）。
// 长度 >= 65535 的极端字符串存哨兵值，size() 时回退 strlen（数据始终 NUL 结尾）。
// 这一压缩同时缩小 VMethod(112→80B)、VField(64→48B)、VClass、ParamTypes(24→16B)
// 以及所有 vector<VmString>，对知乎 20 万方法/字段元数据是净数 MB 收益。
class VmString {
 public:
  static constexpr uint32_t kLongLen = 0xFFFFu;
  static constexpr uint64_t kPtrMask = (uint64_t{1} << 48) - 1;

  static uint64_t Pack(const char* p, uint32_t n) {
    const uint64_t addr = reinterpret_cast<uintptr_t>(p) & kPtrMask;
    const uint64_t len = n >= kLongLen ? kLongLen : n;
    return (len << 48) | addr;
  }
  static VmString FromStable(std::string_view s) {
    VmString out;
    const char* p = s.data() != nullptr ? s.data() : "";
    out.rep_ = Pack(p, static_cast<uint32_t>(s.size()));
    return out;
  }

  VmString() = default;
  VmString(const char* s);
  explicit VmString(std::string_view s);
  VmString(const std::string& s) : VmString(std::string_view(s)) {}
  VmString& operator=(const char* s);
  VmString& operator=(std::string_view s);
  VmString& operator=(const std::string& s) { return *this = std::string_view(s); }

  const char* c_str() const { return data(); }
  const char* data() const {
    const uintptr_t p = static_cast<uintptr_t>(rep_ & kPtrMask);
    return p != 0 ? reinterpret_cast<const char*>(p) : "";
  }
  size_t size() const {
    const uint32_t stored = static_cast<uint32_t>(rep_ >> 48);
    return stored == kLongLen ? std::strlen(data()) : stored;
  }
  size_t length() const { return size(); }
  uint32_t size32() const { return static_cast<uint32_t>(size()); }
  bool empty() const { return rep_ == 0 || (rep_ >> 48) == 0; }
  char operator[](size_t i) const { return data()[i]; }
  char front() const { const size_t n = size(); return n != 0 ? data()[0] : '\0'; }
  char back() const { const size_t n = size(); return n != 0 ? data()[n - 1] : '\0'; }
  const char* begin() const { return data(); }
  const char* end() const { return data() + size(); }
  std::string_view view() const {
    const uint32_t stored = static_cast<uint32_t>(rep_ >> 48);
    const char* p = data();
    return std::string_view(p, stored == kLongLen ? std::strlen(p) : stored);
  }
  operator std::string_view() const { return view(); }
  operator std::string() const { return std::string(view()); }
  std::string str() const { return std::string(view()); }
  std::string substr(size_t pos = 0, size_t n = std::string_view::npos) const {
    return std::string(view().substr(pos, n));
  }
  size_t find(std::string_view needle, size_t pos = 0) const { return view().find(needle, pos); }
  size_t find(char ch, size_t pos = 0) const { return view().find(ch, pos); }
  size_t rfind(std::string_view needle, size_t pos = std::string_view::npos) const {
    return view().rfind(needle, pos);
  }
  size_t rfind(char ch, size_t pos = std::string_view::npos) const {
    return view().rfind(ch, pos);
  }
  int compare(std::string_view other) const { return view().compare(other); }
  bool starts_with(std::string_view prefix) const { return view().starts_with(prefix); }
  bool ends_with(std::string_view suffix) const { return view().ends_with(suffix); }
  bool operator==(VmString o) const {
    const uint64_t a = rep_, b = o.rep_;
    if (a == b) return true;
    if (((a >> 48) != 0 && (a >> 48) != kLongLen) &&
        ((b >> 48) != 0 && (b >> 48) != kLongLen) &&
        (a >> 48) != (b >> 48)) {
      return false;
    }
    return view() == o.view();
  }
  bool operator!=(VmString o) const { return !(*this == o); }
  bool operator==(std::string_view o) const { return view() == o; }
  bool operator!=(std::string_view o) const { return !(*this == o); }
  bool operator==(const char* o) const { return view() == std::string_view(o ? o : ""); }
  bool operator!=(const char* o) const { return !(*this == o); }
  bool operator==(const std::string& o) const { return view() == std::string_view(o); }
  bool operator!=(const std::string& o) const { return !(*this == o); }
  bool operator<(VmString o) const { return view() < o.view(); }

 private:
  uint64_t rep_ = 0;
};
static_assert(sizeof(VmString) == 8, "VmString compact packed representation");
inline bool operator==(const char* a, const VmString& b) { return b == a; }
inline bool operator!=(const char* a, const VmString& b) { return b != a; }
inline bool operator==(const std::string& a, const VmString& b) { return b == a; }
inline bool operator!=(const std::string& a, const VmString& b) { return b != a; }
inline bool operator==(std::string_view a, const VmString& b) { return b == a; }
inline bool operator!=(std::string_view a, const VmString& b) { return b != a; }
inline std::string operator+(VmString a, std::string_view b) {
  std::string out(a.view()); out.append(b); return out;
}
inline std::string operator+(std::string_view a, VmString b) {
  std::string out(a); out.append(b.view()); return out;
}
inline std::string operator+(VmString a, const char* b) { return a + std::string_view(b ? b : ""); }
inline std::string operator+(const char* a, VmString b) { return std::string_view(a ? a : "") + b; }
inline std::string operator+(VmString a, const std::string& b) { return a + std::string_view(b); }
inline std::string operator+(const std::string& a, VmString b) { return std::string_view(a) + b; }
inline std::string operator+(VmString a, VmString b) { return a + b.view(); }

struct VField {
  VClass* declaring = nullptr;
  VmString name;
  VmString type_descriptor;  // 如 "I"、"Ljava/lang/String;"
  dex::DexFile* dex_file = nullptr;
  uint32_t access_flags = 0;
  uint32_t offset = 0;  // instance：对象内字节偏移；static：static_storage 槽号
  uint32_t field_idx = 0;
  bool is_static = false;
  // 旧 host-reflection field bridge 字段从未被赋值（始终 null），删除后
  // VField 80B -> 64B；字段访问直接走对象/static 槽。
};

// 紧凑参数描述符列表：24B（与 std::vector 同宽），0/1 个参数内联在对象里，
// 只有 >=2 参数才堆分配。知乎 20 万+ 方法里大量 0/1 参方法，直接消掉十几万
// 次小堆分配及 scudo 头开销。元素 16B VmString；提供 vector-like 接口。
class ParamTypes {
 public:
  ParamTypes();
  ParamTypes(const ParamTypes& other);
  ParamTypes(ParamTypes&& other) noexcept;
  ParamTypes(std::initializer_list<VmString> il);
  explicit ParamTypes(const std::vector<std::string>& v);
  ~ParamTypes();

  ParamTypes& operator=(const ParamTypes& other);
  ParamTypes& operator=(ParamTypes&& other) noexcept;
  ParamTypes& operator=(std::initializer_list<VmString> il);
  ParamTypes& operator=(const std::vector<std::string>& v);
  ParamTypes& operator=(std::vector<std::string>&& v);

  size_t size() const {
    return is_many() ? many().size() : (size_and_flag_ & ~kManyFlag);
  }
  bool empty() const { return size() == 0; }
  const VmString* data() const {
    return is_many() ? many().data() : &storage_.one;
  }
  VmString* data() { return is_many() ? many().data() : &storage_.one; }
  const VmString* begin() const { return data(); }
  const VmString* end() const { return data() + size(); }
  VmString* begin() { return data(); }
  VmString* end() { return data() + size(); }
  const VmString& operator[](size_t i) const { return data()[i]; }
  VmString& operator[](size_t i) { return data()[i]; }

  void reserve(size_t n);
  void clear();
  template <typename... Args>
  VmString& emplace_back(Args&&... args) {
    if (is_many()) {
      VmString& out = many().emplace_back(std::forward<Args>(args)...);
      size_and_flag_ = kManyFlag | static_cast<uint32_t>(many().size());
      return out;
    }
    if ((size_and_flag_ & ~kManyFlag) == 0) {
      storage_.one = VmString(std::forward<Args>(args)...);
      size_and_flag_ = 1;
      return storage_.one;
    }
    PromoteToMany(2);
    VmString& out = many().emplace_back(std::forward<Args>(args)...);
    size_and_flag_ = kManyFlag | static_cast<uint32_t>(many().size());
    return out;
  }
  void push_back(const VmString& value) { emplace_back(value); }
  void push_back(VmString&& value) { emplace_back(std::move(value)); }

 private:
  static constexpr uint32_t kManyFlag = 0x80000000u;
  union Storage {
    VmString one;
    std::vector<VmString>* many;
    Storage() : one() {}
    ~Storage() {}
  };
  bool is_many() const { return (size_and_flag_ & kManyFlag) != 0; }
  std::vector<VmString>& many() { return *storage_.many; }
  const std::vector<VmString>& many() const { return *storage_.many; }
  void PromoteToMany(size_t reserve_count);
  void CopyFrom(const ParamTypes& other);
  void MoveFrom(ParamTypes&& other) noexcept;
  void ResetEmpty();

  Storage storage_;
  uint32_t size_and_flag_ = 0;
};
static_assert(sizeof(ParamTypes) == 16, "ParamTypes compact: 8B inline VmString + count");

inline bool operator==(const ParamTypes& a, const ParamTypes& b) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); ++i) {
    if (a[i] != b[i]) return false;
  }
  return true;
}
inline bool operator!=(const ParamTypes& a, const ParamTypes& b) { return !(a == b); }
inline bool operator==(const ParamTypes& a, const std::vector<std::string>& b) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); ++i) {
    if (!(a[i] == b[i])) return false;
  }
  return true;
}
inline bool operator==(const std::vector<std::string>& a, const ParamTypes& b) { return b == a; }
inline bool operator!=(const ParamTypes& a, const std::vector<std::string>& b) { return !(a == b); }
inline bool operator!=(const std::vector<std::string>& a, const ParamTypes& b) { return !(b == a); }

// 只有极少数方法需要 native/JNI/bridge 入口与 Guest Native VM 绑定信息。
// 以前这些字段直接内联在 VMethod 里（5 个指针 + 64 位 PC + generation，
// 加上对齐共占 48B），但知乎 20 万+ 个已加载方法中绝大多数只有 dex code，
// 为了 8MB+ 常驻元数据专门拆成按需分配的侧表：VMethod 本体缩到 112B。
struct VMethodNativeData {
  void* native_fn = nullptr;  // Intrinsic（core/intrinsic.h）或未派发前为空
  void* jni_native_fn = nullptr;  // RegisterNatives 原始 JNI 函数（经 trampoline 派发）
  void* bridge_fn = nullptr;  // Host reflection bridge dispatcher
  void* bridge_context = nullptr;  // Stable host bridge method metadata
  uint64_t guest_native_pc = 0;  // Guest Native VM 入口（0 = 未绑定）
  uint32_t guest_native_generation = 0;
  // Java DEX JIT 入口（core/java_jit.cc；nullptr = 未编译）。仅热方法才会
  // 分配这份侧表并写入，普通方法不增加 VMethod 本体大小。
  void* jit_entry = nullptr;
};

struct VMethod {
  VClass* declaring = nullptr;
  VmString name;
  ParamTypes param_types;
  VmString return_type;            // descriptor
  // 懒解码：未执行过的方法把 dex code_off 以 (off|1) 暂存在 code 字段
  // （code_off 至少 4 字节对齐，低 2 位为 0），首次 Code() 时才从 DexFile
  // 解码并缓存 CodeItem，避免类链接时把全部未执行方法的 CodeItem 都装进
  // 常驻 deque（知乎实测 CodeItem 常驻 ~4MB）。0 = abstract/native。
  mutable const dex::CodeItem* code = nullptr;
  // 两个 u32 紧邻放在指针区前；dex_file 改由 declaring->dex_file 派生，
  // 结构从 72B 降到 64B（scudo 64B size-class，每方法再省 16B）。
  uint32_t access_flags = 0;
  uint32_t method_idx = 0;
  VMethodNativeData* native_data = nullptr;

  VMethod() = default;
  VMethod(const VMethod& other);
  VMethod(VMethod&& other) noexcept;
  VMethod& operator=(const VMethod& other);
  VMethod& operator=(VMethod&& other) noexcept;
  ~VMethod();

  VMethodNativeData* EnsureNativeData() {
    if (native_data == nullptr) native_data = new VMethodNativeData();
    return native_data;
  }
  void* NativeFn() const { return native_data ? native_data->native_fn : nullptr; }
  void SetNativeFn(void* fn) {
    if (fn == nullptr && native_data == nullptr) return;
    EnsureNativeData()->native_fn = fn;
  }
  void* JniNativeFn() const { return native_data ? native_data->jni_native_fn : nullptr; }
  void SetJniNativeFn(void* fn) {
    if (fn == nullptr && native_data == nullptr) return;
    EnsureNativeData()->jni_native_fn = fn;
  }
  void* BridgeFn() const { return native_data ? native_data->bridge_fn : nullptr; }
  void SetBridgeFn(void* fn) {
    if (fn == nullptr && native_data == nullptr) return;
    EnsureNativeData()->bridge_fn = fn;
  }
  void* BridgeContext() const { return native_data ? native_data->bridge_context : nullptr; }
  void SetBridgeContext(void* ctx) {
    if (ctx == nullptr && native_data == nullptr) return;
    EnsureNativeData()->bridge_context = ctx;
  }
  uint64_t GuestNativePc() const { return native_data ? native_data->guest_native_pc : 0; }
  void SetGuestNativePc(uint64_t pc) {
    if (pc == 0 && native_data == nullptr) return;
    EnsureNativeData()->guest_native_pc = pc;
  }
  uint32_t GuestNativeGeneration() const {
    return native_data ? native_data->guest_native_generation : 0;
  }
  void* JitEntry() const {
    VMethodNativeData* d = native_data;
    return d != nullptr ? __atomic_load_n(&d->jit_entry, __ATOMIC_ACQUIRE) : nullptr;
  }
  void SetJitEntry(void* entry) {
    if (entry == nullptr && native_data == nullptr) return;
    __atomic_store_n(&EnsureNativeData()->jit_entry, entry, __ATOMIC_RELEASE);
  }
  void SetGuestNativeGeneration(uint32_t generation) {
    if (generation == 0 && native_data == nullptr) return;
    EnsureNativeData()->guest_native_generation = generation;
  }

  dex::DexFile* DexFile() const;
  const dex::CodeItem* Code() const;
  bool HasCode() const { return Code() != nullptr; }
  // 可执行实现面：dex code / intrinsic / JNI native 三者之一。
  // 接口方法解析（FindImplDeep）必须按此判定——内建 intrinsic（View.isEnabled
  // 等）code 为空，但确实是继承来的实现；只看 HasCode 会误选接口抽象声明，
  // 运行期抛 AbstractMethodError。
  bool HasImplementation() const {
    return Code() != nullptr ||
           (native_data != nullptr &&
            (native_data->native_fn != nullptr ||
             native_data->jni_native_fn != nullptr ||
             native_data->bridge_fn != nullptr ||
             native_data->guest_native_pc != 0));
  }
  // 热路径每次 invoke 都调用：头文件内联，避免跨 TU 调用开销。
  bool IsStatic() const { return (access_flags & 0x8) != 0; }
  bool IsDirect() const;  // static/private/constructor
};

struct VClass : ObjHeader {
  VmString descriptor;  // "Lfoo/Bar;"、"[I"、"I"
  uint32_t access_flags = 0;
  VClass* super_class = nullptr;
  std::vector<VClass*> interfaces;

  dex::DexFile* dex_file = nullptr;  // 定义所在（内置类为 nullptr）
  uint32_t class_def_idx = 0;
  VObject* class_loader = nullptr;  // M1：nullptr=boot，非空=app（M2 换真实 ClassLoader）

  std::vector<VField> static_fields;
  std::vector<VField> instance_fields;
  std::vector<VMethod> direct_methods;
  std::vector<VMethod> virtual_methods;
  std::vector<VMethod*> vtable;

  std::vector<Value> static_storage;

  uint32_t object_size = 0;  // 实例字节数（含对象头）
  ClassStatus status = ClassStatus::kNotReady;

  // 数组/基本类型
  bool is_array = false;
  bool is_primitive = false;
  char primitive_type = 0;  // 'V','Z','B','S','C','I','J','F','D'
  VClass* component_type = nullptr;

  bool IsInterface() const { return (access_flags & 0x200) != 0; }
  bool IsAbstract() const { return (access_flags & 0x400) != 0; }

  // vtable 派发：virtual method index -> 实现
  VMethod* GetVTableEntry(uint32_t vtable_idx) const;
  // interface 派发：沿继承链线性查找实现（IMT 后置）
  VMethod* FindInterfaceImpl(VMethod* interface_method) const;
  // 虚调用派发缓存（ART vtable/IMT 等价最小面）：resolved method -> 实现。
  // 首次调用走 FindInterfaceImpl 线性签名查找，之后 O(1)/小表线性命中；
  // 多 Carrier 并发访问，interpreter.cc 按类地址条带加锁。上限 64 项，
  // 满后按 dispatch_cache_next 轮转覆盖最旧项（不再整表清空，避免该类
  // 所有调用点周期性重新走一遍线性解析）。
  std::vector<std::pair<VMethod*, VMethod*>> dispatch_cache;
  uint32_t dispatch_cache_next = 0;  // 轮转覆盖下标（仅条带锁内读写）
  // GC 实例引用槽缓存（首次标记时沿 super_class 链预计算，避免每对象
  // 重复遍历字段表 + 逐字段字符串类型判别）。
  std::vector<uint32_t> gc_ref_field_offsets;
  bool gc_ref_offsets_ready = false;
  // 对象图遍历（Drawable/Drawable 持有者解析等）用的引用字段偏移表：
  // 与本类 instance_fields 中"对象/对象数组"字段一致但跳过 Drawable.mCallback
  // （回指 View，会把整棵 View 树拉进搜索）。首次使用一次性预计算，
  // 之后每个被访问对象只按偏移读引用槽，不再逐字段做名称/类型字符串比较。
  std::vector<uint32_t> graph_ref_field_offsets;
  std::atomic<bool> graph_ref_offsets_ready{false};
  bool IsAssignableFrom(VClass* other) const;  // this <- other 可赋值
  // 调试/完整性哨兵：判别伪 VClass 指针（对象字段误当类指针）。
  static constexpr uint64_t kMagic = 0x56434c4153534d41ull;  // "VCLASSMA"
  uint64_t vclass_magic = kMagic;
};

// VClass 定义之后才能解引用 declaring->dex_file；方法所属 dex 始终就是其声明类
// 定义所在的 dex（Proxy/合成方法声明类 dex_file=nullptr，语义一致）。
inline dex::DexFile* VMethod::DexFile() const {
  return declaring != nullptr ? declaring->dex_file : nullptr;
}

inline const dex::CodeItem* VMethod::Code() const {
  const uintptr_t raw = __atomic_load_n(
      reinterpret_cast<const uintptr_t*>(&code), __ATOMIC_ACQUIRE);
  if ((raw & 1u) == 0) return reinterpret_cast<const dex::CodeItem*>(raw);
  const uint32_t code_off = static_cast<uint32_t>(raw & ~uintptr_t{1});
  dex::DexFile* dex = DexFile();
  if (dex == nullptr) return nullptr;
  const dex::CodeItem* item = dex->GetCodeItem(code_off, nullptr);
  __atomic_store_n(reinterpret_cast<uintptr_t*>(&code),
                   reinterpret_cast<uintptr_t>(item), __ATOMIC_RELEASE);
  return item;
}

static_assert(sizeof(VMethod) == 64, "VMethod compact 64B layout");


}  // namespace nestvm::runtime
