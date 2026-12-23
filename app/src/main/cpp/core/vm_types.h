// 对象模型（语义对照 third_party/art/runtime/mirror/）
#pragma once

#include <atomic>
#include <cstdint>
#include <cstring>
#include <string>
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

struct VField {
  VClass* declaring = nullptr;
  std::string name;
  std::string type_descriptor;  // 如 "I"、"Ljava/lang/String;"
  uint32_t access_flags = 0;
  uint32_t offset = 0;  // instance：对象内字节偏移；static：static_storage 槽号
  dex::DexFile* dex_file = nullptr;
  uint32_t field_idx = 0;
  bool is_static = false;
  // Host-reflection field access. Guest fields leave this null and use their
  // normal object/static slot.
  bool (*bridge_fn)(VMState& state, VObject* receiver, VField* field,
                    bool is_get, Value* value, bool* ok) = nullptr;
  void* bridge_context = nullptr;
};

struct VMethod {
  VClass* declaring = nullptr;
  std::string name;
  std::string shorty;                 // 如 "VII"（首字符为返回类型）
  std::vector<std::string> param_types;
  std::string return_type;            // descriptor
  uint32_t access_flags = 0;
  const dex::CodeItem* code = nullptr;  // nullptr = abstract/native
  dex::DexFile* dex_file = nullptr;
  // 所属 DexFile 的解析缓存快照（ClassLinker 定义方法时绑定；解释器热路径
  // 借此直接命中 field/method/type/string 缓存，避免每条指令都调用 Resolve*）。
  DexCache* dex_cache = nullptr;
  uint32_t method_idx = 0;
  void* native_fn = nullptr;  // Intrinsic（core/intrinsic.h）或未派发前为空
  void* jni_native_fn = nullptr;  // RegisterNatives 原始 JNI 函数（经 trampoline 派发）
  void* bridge_fn = nullptr;  // Host reflection bridge dispatcher
  void* bridge_context = nullptr;  // Stable host bridge method metadata
  uint64_t guest_native_pc = 0;  // Guest Native VM 入口（0 = 未绑定）
  uint32_t guest_native_generation = 0;

  bool HasCode() const { return code != nullptr; }
  // 可执行实现面：dex code / intrinsic / JNI native 三者之一。
  // 接口方法解析（FindImplDeep）必须按此判定——内建 intrinsic（View.isEnabled
  // 等）code 为空，但确实是继承来的实现；只看 HasCode 会误选接口抽象声明，
  // 运行期抛 AbstractMethodError。
  bool HasImplementation() const {
    return code != nullptr || native_fn != nullptr || jni_native_fn != nullptr ||
           bridge_fn != nullptr || guest_native_pc != 0;
  }
  // 热路径每次 invoke 都调用：头文件内联，避免跨 TU 调用开销。
  bool IsStatic() const { return (access_flags & 0x8) != 0; }
  bool IsDirect() const;  // static/private/constructor
};

struct VClass : ObjHeader {
  std::string descriptor;  // "Lfoo/Bar;"、"[I"、"I"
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
  // 满则清空重建。
  std::vector<std::pair<const VMethod*, VMethod*>> dispatch_cache;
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

}  // namespace nestvm::runtime
