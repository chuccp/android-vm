// jdk.internal.misc.Unsafe 全族 + java.util.concurrent.atomic 原子面。
// 纯移动自 core/builtins.cc（零行为变更；注册/绑定仍在 registrar）。
//
// 【GMP 多 Carrier】本文件内的运行期注册表已由 thread_local 改为进程级共享：
// 假定同一进程同一时刻只有一个活跃 VM 会话（AppProcessManager 只有单个
// active_id_），各 Carrier 线程共用同一份注册表。读写由文件内自有锁保护；
// 锁内不调用会回调 VM/调度器的函数，需要时先取快照再解锁。

#include "core/builtins.h"
#if defined(__ANDROID__)
#include <android/log.h>
#endif
#include "core/session_data.h"
#include "memory/heap.h"

#include <algorithm>
#include <atomic>
#include <mutex>
#include <array>
#include <cerrno>
#include <cstdarg>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <limits>
#include <new>
#include <set>
#include <string>
#include <time.h>
#include <unordered_map>
#include <utility>
#include <vector>

#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/time.h>
#include <unistd.h>

#include <dirent.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <arpa/inet.h>

#include "core/exception.h"

#include "core/class_linker.h"
#include "core/intrinsic.h"
#include "core/interpreter.h"
#include "classpath/loader_registry.h"
#include "apk_resources/session.h"


#include "core/builtins_api/common.h"
#include "core/builtins_api/reflect.h"
#include "core/builtins_api/string.h"
#include "core/builtins_api/builtins.h"
#include "core/builtins_api/unsafe.h"
#include "core/virtual_invoke.h"
#include "core/object_access.h"
#include "core/builtins_reflect_internal.h"
#include <map>
#include <memory>

namespace nestvm::runtime {
using namespace object_access;

// ==== M4.2 runtime.dex 类覆盖的 VM 内建依赖面 =====================
// 零壳适配：jre-excluded/VM 职责类按语义建面（AtomicInteger 的 Unsafe 原子面、
// ThreadLocal 的 Thread.threadLocals/WeakReference 链、Robust 的 ThreadLocal
// instanceof 面）。不识别壳、不伪造业务返回值。

// ---- jdk.internal.misc.Unsafe（int 槽面：8 字节槽 + 低 4 字节 kWord 窄化）----
//
// 静态槽寻址契约（staticFieldBase/Offset 配对）：staticFieldOffset 返回
// kStaticSlotTag | 槽绝对地址 的带标记偏移——偏移自带槽位（kStaticSlotTag
// 高位标记 + static_storage 槽指针），base 可给 declaring Class 亦可为
// null（sun.misc.Unsafe 静态槽直取语义：null base + 带标偏移 = 该静态槽）。
// UnsafeSlot 按标记分流：带标偏移直取槽地址（忽略 base），否则对象槽
// （field_data() 基准）。tag 不与合法对象偏移/用户态指针冲突（对象偏移远
// 小于 2^62；用户态指针最高位区不置 bit 62）。
namespace {
constexpr uint64_t kStaticSlotTag = 0x4000000000000000ull;

void* UnsafeSlot(VMState& state, const Value* args, size_t n, bool* ok) {
  if (n < 2) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "Unsafe slot args");
    *ok = false;
    return nullptr;
  }
  uint64_t off = static_cast<uint64_t>(args[1].l);
  if ((off & kStaticSlotTag) != 0) {
    // 静态槽：偏移自带槽地址（见寻址契约）；base（declaring Class 或
    // null）不参与寻址。
    return reinterpret_cast<void*>(off & ~kStaticSlotTag);
  }
  if (args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "Unsafe target");
    *ok = false;
    return nullptr;
  }
  return static_cast<VObject*>(args[0].ref)->field_data() + off;
}

std::mutex& UnsafeAtomicMu() {
  static std::mutex mu;
  return mu;
}

// ---- ART Class / MethodHandle 元数据布局兼容层 ----------------------------
// HiddenApiBypass 等框架按 ART java.lang.Class 的原始内存布局读取
// iFields/sFields/methods 数组指针，并用 ART MethodHandle::artFieldOrMethod
// 临时令牌 + MethodHandles.reflectAs 回映成员镜像。VM 的 Class 对象实际是
// host VClass*，直接按 ART 偏移做 Unsafe.getLong 会把 VClass 内部 host
// 指针误当 guest 数组（曾触发 new Object[16亿] 巨型分配）。这里在通用
// Unsafe 对象槽读写层提供 ART 兼容 shim：
//   1) 通过 objectFieldOffset(Field) 学习包装类的元数据字段偏移；
//   2) 对 Class 对象的这些偏移返回可控 fake LengthPrefixedArray 内存块
//      （仅存 count + 令牌表，getInt(address) 读取首个 count）；
//   3) 对 MethodHandle 的 artFieldOrMethod 偏移读写改走真实 VM 字段
//      `MethodHandle.vmArtToken`（避免把 guest 引用槽写成非对象指针）；
//   4) MethodHandles.reflectAs intrinsic 用令牌表或 MemberName 解析回真实
//      Field/Method 镜像。
// 仅当目标类具备相应包装结构并且工程代码实际调用了 objectFieldOffset 才启用，
// 普通 Unsafe 热路径只有一次 relaxed atomic 检查，无额外分配。
namespace {
constexpr int64_t kNoArtOffset = -1;
constexpr size_t kArtFieldStride = 16;
constexpr size_t kArtMethodStride = 32;

std::atomic<int64_t> g_art_off_ifields{kNoArtOffset};
std::atomic<int64_t> g_art_off_sfields{kNoArtOffset};
std::atomic<int64_t> g_art_off_methods{kNoArtOffset};
std::atomic<int64_t> g_art_off_mh_art{kNoArtOffset};

enum ArtMetaKind {
  kArtMetaInstanceFields = 0,
  kArtMetaStaticFields = 1,
  kArtMetaMethods = 2,
};

struct FakeArtBlock {
  VClass* declaring = nullptr;
  int kind = 0;
  int count = 0;
  uint8_t* mem = nullptr;
  std::vector<VField*> fields;
  std::vector<VMethod*> methods;
};

std::mutex& ArtMetaMu() {
  static std::mutex mu;
  return mu;
}

std::map<std::pair<VClass*, int>, std::unique_ptr<FakeArtBlock>>& ArtMetaBlocks() {
  static std::map<std::pair<VClass*, int>, std::unique_ptr<FakeArtBlock>> blocks;
  return blocks;
}

std::unordered_map<uintptr_t, VField*>& FakeFieldTokens() {
  static std::unordered_map<uintptr_t, VField*> tokens;
  return tokens;
}

std::unordered_map<uintptr_t, VMethod*>& FakeMethodTokens() {
  static std::unordered_map<uintptr_t, VMethod*> tokens;
  return tokens;
}

bool ArtShimActive() {
  return g_art_off_ifields.load(std::memory_order_relaxed) != kNoArtOffset ||
         g_art_off_sfields.load(std::memory_order_relaxed) != kNoArtOffset ||
         g_art_off_methods.load(std::memory_order_relaxed) != kNoArtOffset ||
         g_art_off_mh_art.load(std::memory_order_relaxed) != kNoArtOffset;
}

VObject* ReadRefField(VObject* obj, const char* name) {
  if (obj == nullptr) return nullptr;
  VField* f = FindInstanceField(obj->klass, name);
  if (f == nullptr) return nullptr;
  ObjHeader* value = nullptr;
  std::memcpy(&value, obj->field_data() + f->offset, sizeof(value));
  return reinterpret_cast<VObject*>(value);
}

bool ReadStringField(VObject* obj, const char* name, std::string* out) {
  VObject* str = ReadRefField(obj, name);
  if (str == nullptr) return false;
  *out = static_cast<VString*>(reinterpret_cast<ObjHeader*>(str))->ToModifiedUtf8();
  return true;
}

bool ReadIntField(VObject* obj, const char* name, int32_t* out) {
  if (obj == nullptr) return false;
  VField* f = FindInstanceField(obj->klass, name);
  if (f == nullptr) return false;
  std::memcpy(out, obj->field_data() + f->offset, sizeof(int32_t));
  return true;
}

VField* FindVFieldByDesc(VClass* decl, const std::string& name, const std::string& desc,
                         bool is_static) {
  for (VClass* k = decl; k != nullptr; k = k->super_class) {
    auto& fields = is_static ? k->static_fields : k->instance_fields;
    for (VField& f : fields) {
      if (f.name == name && f.type_descriptor == desc) return &f;
    }
  }
  return nullptr;
}

bool MethodMatches(VMethod* m, const std::string& name, const std::string& desc) {
  if (m == nullptr || m->name != name) return false;
  std::string sig = "(";
  for (const auto& p : m->param_types) sig += p;
  sig += ")";
  sig += m->return_type;
  return sig == desc;
}

VMethod* FindVMethodByDesc(VClass* decl, const std::string& name, const std::string& desc) {
  for (VClass* k = decl; k != nullptr; k = k->super_class) {
    for (VMethod& m : k->direct_methods) {
      if (MethodMatches(&m, name, desc)) return &m;
    }
    for (VMethod& m : k->virtual_methods) {
      if (MethodMatches(&m, name, desc)) return &m;
    }
  }
  return nullptr;
}

bool ReadHandleMember(VObject* handle, VClass** declaring, std::string* name,
                      std::string* descriptor, int32_t* ref_kind) {
  VObject* mn = ReadRefField(handle, "member");
  if (mn == nullptr) return false;
  VObject* decl_obj = ReadRefField(mn, "declaringClass");
  if (decl_obj == nullptr) return false;
  *declaring = reinterpret_cast<VClass*>(reinterpret_cast<ObjHeader*>(decl_obj));
  if (!ReadStringField(mn, "name", name)) return false;
  if (!ReadStringField(mn, "descriptor", descriptor)) return false;
  if (!ReadIntField(mn, "refKind", ref_kind)) return false;
  return true;
}

bool LooksLikeClassMetaWrapper(VClass* k) {
  if (k == nullptr) return false;
  return FindInstanceField(k, "iFields") != nullptr &&
         FindInstanceField(k, "sFields") != nullptr &&
         FindInstanceField(k, "methods") != nullptr;
}

void LearnArtMetaOffset(VField* f) {
  if (f == nullptr || f->declaring == nullptr) return;
  if (LooksLikeClassMetaWrapper(f->declaring)) {
    if (f->name == "iFields" ||
        (f->name == "fields" && FindInstanceField(f->declaring, "iFields") == nullptr)) {
      int64_t expected = kNoArtOffset;
      g_art_off_ifields.compare_exchange_strong(expected, f->offset);
    } else if (f->name == "sFields") {
      int64_t expected = kNoArtOffset;
      g_art_off_sfields.compare_exchange_strong(expected, f->offset);
    } else if (f->name == "methods") {
      int64_t expected = kNoArtOffset;
      g_art_off_methods.compare_exchange_strong(expected, f->offset);
    }
  }
  if (f->name == "artFieldOrMethod" && FindInstanceField(f->declaring, "type") != nullptr &&
      (FindInstanceField(f->declaring, "handleKind") != nullptr ||
       FindInstanceField(f->declaring, "nominalType") != nullptr)) {
    int64_t expected = kNoArtOffset;
    g_art_off_mh_art.compare_exchange_strong(expected, f->offset);
  }
}

FakeArtBlock* GetOrCreateBlockLocked(VClass* decl, int kind) {
  auto key = std::make_pair(decl, kind);
  auto& blocks = ArtMetaBlocks();
  auto it = blocks.find(key);
  if (it != blocks.end()) return it->second.get();
  auto block = std::make_unique<FakeArtBlock>();
  block->declaring = decl;
  block->kind = kind;
  if (kind == kArtMetaInstanceFields) {
    for (VField& f : decl->instance_fields) block->fields.push_back(&f);
  } else if (kind == kArtMetaStaticFields) {
    for (VField& f : decl->static_fields) block->fields.push_back(&f);
  } else {
    for (VMethod& m : decl->direct_methods) block->methods.push_back(&m);
    for (VMethod& m : decl->virtual_methods) block->methods.push_back(&m);
  }
  const int count = kind == kArtMetaMethods ? static_cast<int>(block->methods.size())
                                            : static_cast<int>(block->fields.size());
  block->count = count;
  FakeArtBlock* raw = block.get();
  blocks.emplace(key, std::move(block));
  if (count == 0) return raw;  // mem == nullptr 表示空数组
  const size_t stride = kind == kArtMetaMethods ? kArtMethodStride : kArtFieldStride;
  const size_t bytes = 64 + stride * static_cast<size_t>(count);
  raw->mem = new uint8_t[bytes]();
  int32_t count32 = count;
  std::memcpy(raw->mem, &count32, sizeof(count32));
  uintptr_t base = reinterpret_cast<uintptr_t>(raw->mem);
  if (kind == kArtMetaMethods) {
    for (size_t i = 0; i < raw->methods.size(); ++i) {
      FakeMethodTokens()[base + i * stride] = raw->methods[i];
    }
  } else {
    for (size_t i = 0; i < raw->fields.size(); ++i) {
      FakeFieldTokens()[base + i * stride] = raw->fields[i];
    }
  }
  return raw;
}

FakeArtBlock* GetArtMetaBlock(VClass* decl, int kind) {
  if (decl == nullptr) return nullptr;
  std::lock_guard<std::mutex> lock(ArtMetaMu());
  FakeArtBlock* block = GetOrCreateBlockLocked(decl, kind);
  if (block == nullptr || block->count == 0) return nullptr;
  return block;
}

uint64_t ArtBlockBase(VClass* decl, int kind) {
  FakeArtBlock* block = GetArtMetaBlock(decl, kind);
  return block != nullptr ? reinterpret_cast<uint64_t>(block->mem) : 0;
}

uint64_t MethodHandlePointerForField(VClass* decl, VField* field) {
  if (decl == nullptr || field == nullptr) return 0;
  const int kind = field->is_static ? kArtMetaStaticFields : kArtMetaInstanceFields;
  std::lock_guard<std::mutex> lock(ArtMetaMu());
  FakeArtBlock* block = GetOrCreateBlockLocked(decl, kind);
  if (block == nullptr || block->mem == nullptr) return 0;
  for (size_t i = 0; i < block->fields.size(); ++i) {
    if (block->fields[i] == field) {
      uintptr_t base = reinterpret_cast<uintptr_t>(block->mem);
      return base + (i + 1) * kArtFieldStride;
    }
  }
  return 0;
}

uint64_t MethodHandlePointerForMethod(VClass* decl, VMethod* method) {
  if (decl == nullptr || method == nullptr) return 0;
  std::lock_guard<std::mutex> lock(ArtMetaMu());
  FakeArtBlock* block = GetOrCreateBlockLocked(decl, kArtMetaMethods);
  if (block == nullptr || block->mem == nullptr) return 0;
  size_t ordinal = 0;
  for (VMethod* m : block->methods) {
    if (m->name.empty() || m->name[0] == '<') {
      if (m == method) return 0;  // 构造器/类初始化器不走 ART 方法数组探测
      continue;
    }
    if (m == method) {
      uintptr_t base = reinterpret_cast<uintptr_t>(block->mem);
      return base + (ordinal + 1) * kArtMethodStride;
    }
    ++ordinal;
  }
  return 0;
}

bool MethodHandlePointerFromMember(VObject* handle, uint64_t* out) {
  VClass* decl = nullptr;
  std::string name;
  std::string desc;
  int32_t ref_kind = 0;
  if (!ReadHandleMember(handle, &decl, &name, &desc, &ref_kind)) return false;
  if (ref_kind >= 1 && ref_kind <= 4) {
    const bool is_static = (ref_kind == 2 || ref_kind == 4);
    VField* field = FindVFieldByDesc(decl, name, desc, is_static);
    if (field == nullptr) return false;
    uint64_t p = MethodHandlePointerForField(decl, field);
    if (p == 0) return false;
    *out = p;
    return true;
  }
  if (ref_kind >= 5 && ref_kind <= 9) {
    VMethod* method = FindVMethodByDesc(decl, name, desc);
    if (method == nullptr) return false;
    uint64_t p = MethodHandlePointerForMethod(decl, method);
    if (p == 0) return false;
    *out = p;
    return true;
  }
  return false;
}

bool IsClassObject(ObjHeader* h) {
  return h != nullptr && h->klass != nullptr && h->klass->descriptor == "Ljava/lang/Class;";
}

bool IsMethodHandleObject(ObjHeader* h) {
  if (h == nullptr || h->klass == nullptr) return false;
  const std::string& d = h->klass->descriptor;
  return d.rfind("Ljava/lang/invoke/MethodHandle", 0) == 0;
}

bool ArtShimRead(VMState& state, const Value* args, size_t n, uint64_t* out, bool* handled) {
  (void)state;
  *handled = false;
  if (n < 2 || args[0].ref == nullptr || !ArtShimActive()) return true;
  ObjHeader* h = args[0].ref;
  const int64_t off = args[1].l;
  if (off >= 0 && off < (1ll << 60)) {
    const int64_t ifields = g_art_off_ifields.load(std::memory_order_relaxed);
    const int64_t sfields = g_art_off_sfields.load(std::memory_order_relaxed);
    const int64_t methods = g_art_off_methods.load(std::memory_order_relaxed);
    const int64_t mh_art = g_art_off_mh_art.load(std::memory_order_relaxed);
    const bool class_match = IsClassObject(h) &&
                             ((ifields != kNoArtOffset && off == ifields) ||
                              (sfields != kNoArtOffset && off == sfields) ||
                              (methods != kNoArtOffset && off == methods));
    if (class_match) {
      VClass* target = reinterpret_cast<VClass*>(h);
      int kind = kArtMetaInstanceFields;
      if (sfields != kNoArtOffset && off == sfields) kind = kArtMetaStaticFields;
      if (methods != kNoArtOffset && off == methods) kind = kArtMetaMethods;
      *out = ArtBlockBase(target, kind);
      *handled = true;
      return true;
    }
    if (mh_art != kNoArtOffset && off == mh_art && IsMethodHandleObject(h)) {
      VObject* handle = reinterpret_cast<VObject*>(h);
      VField* token_field = FindInstanceField(handle->klass, "vmArtToken");
      if (token_field != nullptr) {
        uint64_t token = 0;
        std::memcpy(&token, handle->field_data() + token_field->offset, sizeof(token));
        if (token != 0) {
          *out = token;
          *handled = true;
          return true;
        }
      }
      uint64_t ptr = 0;
      if (MethodHandlePointerFromMember(handle, &ptr)) {
        *out = ptr;
        *handled = true;
        return true;
      }
    }
  }
  return true;
}

bool ArtShimWrite(VMState& state, const Value* args, size_t n, uint64_t value, bool* handled) {
  (void)state;
  *handled = false;
  if (n < 3 || args[0].ref == nullptr || !ArtShimActive()) return true;
  ObjHeader* h = args[0].ref;
  const int64_t off = args[1].l;
  const int64_t mh_art = g_art_off_mh_art.load(std::memory_order_relaxed);
  if (mh_art == kNoArtOffset || off != mh_art || !IsMethodHandleObject(h)) return true;
  VObject* handle = reinterpret_cast<VObject*>(h);
  VField* token_field = FindInstanceField(handle->klass, "vmArtToken");
  if (token_field == nullptr) return true;
  std::memcpy(handle->field_data() + token_field->offset, &value, sizeof(value));
  *handled = true;
  return true;
}

}  // namespace

int32_t UnsafeLoadInt(void* slot) {
  uint64_t v = 0;
  std::memcpy(&v, slot, sizeof(v));
  return static_cast<int32_t>(static_cast<uint32_t>(v));
}

void UnsafeStoreInt(void* slot, int32_t v) {
  uint64_t z = static_cast<uint64_t>(static_cast<uint32_t>(v));  // kWord 写：高位清零
  std::memcpy(slot, &z, sizeof(z));
}

// ---- 数组面：JVM 逻辑布局（packed）<-> VM 8 字节元素槽 ----
//
// HotSpot 语义（JDKUtils/IOUtils 等 OpenJDK 源码依赖）：数组偏移 =
// arrayBaseOffset() + index * arrayIndexScale()，且标量访问按【逻辑 packed
// 布局】的字节偏移解释：char[]/short[] 元素 2 字节、int[]/float[] 4 字节、
// long[]/double[]/引用 8 字节、byte[]/boolean[] 1 字节。访问可跨元素
// （如 Unsafe.getLong(char[], base + 2*i) 读 4 个 char）。
//
// 元素按 JVM/ART 原生宽度紧凑排布（boolean/byte=1、char/short=2、
// int/float=4、long/double/reference=8），Unsafe 的 packed 字节视图与
// arr->data() 直接一致。
constexpr int64_t kArrayLogicalBase = static_cast<int64_t>(sizeof(VArray) - sizeof(ObjHeader));

int32_t UnsafeArrayElemSize(const VClass* component) {
  if (component != nullptr && component->is_primitive) {
    switch (component->primitive_type) {
      case 'Z':
      case 'B':
        return 1;
      case 'C':
      case 'S':
        return 2;
      case 'I':
      case 'F':
        return 4;
      case 'J':
      case 'D':
        return 8;
      default:
        break;
    }
  }
  return 8;  // 引用数组：VM 槽即指针宽度
}

struct UnsafeArrayRef {
  VArray* arr = nullptr;
  int32_t elem_size = 8;
  bool valid = false;
};

UnsafeArrayRef UnsafeArrayOf(const Value* args, size_t n) {
  UnsafeArrayRef out;
  if (n < 2 || args[0].ref == nullptr || args[0].ref->klass == nullptr ||
      !args[0].ref->klass->is_array) {
    return out;
  }
  out.arr = reinterpret_cast<VArray*>(args[0].ref);
  out.elem_size = UnsafeArrayElemSize(args[0].ref->klass->component_type);
  out.valid = true;
  return out;
}

bool UnsafeArrayRange(VMState& state, const UnsafeArrayRef& a, int64_t byte_off, size_t width,
                      bool* ok) {
  int64_t bytes = static_cast<int64_t>(a.arr->length) * a.elem_size;
  int64_t relative = byte_off - kArrayLogicalBase;
  if (relative < 0 || relative > bytes ||
      static_cast<int64_t>(width) > bytes - relative) {
    state.ThrowNew("Ljava/lang/IndexOutOfBoundsException;",
                   "Unsafe array access out of bounds");
    *ok = false;
    return false;
  }
  return true;
}

uint64_t UnsafeArrayRead(const UnsafeArrayRef& a, int64_t byte_off, size_t width) {
  const uint8_t* p = a.arr->data() + (byte_off - kArrayLogicalBase);
  uint64_t v = 0;
  std::memcpy(&v, p, width);
  return v;
}

void UnsafeArrayWrite(const UnsafeArrayRef& a, int64_t byte_off, uint64_t v, size_t width) {
  uint8_t* p = a.arr->data() + (byte_off - kArrayLogicalBase);
  std::memcpy(p, &v, width);
}

}  // namespace

bool ResolveMethodHandleMemberForArt(VObject* handle, VField** field, VMethod** method) {
  if (field != nullptr) *field = nullptr;
  if (method != nullptr) *method = nullptr;
  if (handle == nullptr) return false;
  VClass* decl = nullptr;
  std::string name;
  std::string desc;
  int32_t ref_kind = 0;
  if (!ReadHandleMember(handle, &decl, &name, &desc, &ref_kind)) return false;
  if (ref_kind >= 1 && ref_kind <= 4) {
    const bool is_static = (ref_kind == 2 || ref_kind == 4);
    VField* f = FindVFieldByDesc(decl, name, desc, is_static);
    if (f == nullptr) return false;
    if (field != nullptr) *field = f;
    return true;
  }
  if (ref_kind >= 5 && ref_kind <= 9) {
    VMethod* m = FindVMethodByDesc(decl, name, desc);
    if (m == nullptr) return false;
    if (method != nullptr) *method = m;
    return true;
  }
  return false;
}

bool ResolveArtMemberTokenForReflect(uintptr_t token, VField** field, VMethod** method) {
  if (field != nullptr) *field = nullptr;
  if (method != nullptr) *method = nullptr;
  if (token == 0) return false;
  std::lock_guard<std::mutex> lock(ArtMetaMu());
  auto fit = FakeFieldTokens().find(token);
  if (fit != FakeFieldTokens().end()) {
    if (field != nullptr) *field = fit->second;
    return true;
  }
  auto mit = FakeMethodTokens().find(token);
  if (mit != FakeMethodTokens().end()) {
    if (method != nullptr) *method = mit->second;
    return true;
  }
  return false;
}

Value ReflectAsMember(VMState& state, VObject* expected_class, VObject* handle, bool* ok) {
  if (expected_class == nullptr || handle == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "reflectAs null");
    *ok = false;
    return Value{};
  }
  VClass* expected = reinterpret_cast<VClass*>(reinterpret_cast<ObjHeader*>(expected_class));
  VField* field = nullptr;
  VMethod* method = nullptr;
  VField* token_field = FindInstanceField(handle->klass, "vmArtToken");
  if (token_field != nullptr) {
    uint64_t token = 0;
    std::memcpy(&token, handle->field_data() + token_field->offset, sizeof(token));
    if (token != 0) ResolveArtMemberTokenForReflect(static_cast<uintptr_t>(token), &field, &method);
  }
  if (field == nullptr && method == nullptr) {
    ResolveMethodHandleMemberForArt(handle, &field, &method);
  }
  if (field == nullptr && method == nullptr) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "reflectAs: unresolved member");
    *ok = false;
    return Value{};
  }
  const std::string exp = expected != nullptr ? std::string(expected->descriptor) : std::string();
  VObject* mirror = nullptr;
  if (exp == "Ljava/lang/reflect/Field;") {
    if (field == nullptr) {
      state.ThrowNew("Ljava/lang/ClassCastException;", "reflectAs: not a field");
      *ok = false;
      return Value{};
    }
    mirror = MakeFieldMirrorForIntrinsic(state, field);
  } else if (exp == "Ljava/lang/reflect/Executable;" ||
             exp == "Ljava/lang/reflect/Method;" ||
             exp == "Ljava/lang/reflect/Constructor;") {
    if (method == nullptr) {
      state.ThrowNew("Ljava/lang/ClassCastException;", "reflectAs: not an executable");
      *ok = false;
      return Value{};
    }
    mirror = MakeMethodMirror(state, method);
  } else if (exp == "Ljava/lang/reflect/Member;") {
    mirror = field != nullptr ? MakeFieldMirrorForIntrinsic(state, field) : MakeMethodMirror(state, method);
  } else {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "reflectAs: bad expected type");
    *ok = false;
    return Value{};
  }
  if (mirror == nullptr) {
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "reflectAs mirror");
    *ok = false;
    return Value{};
  }
  Value r{};
  r.ref = mirror;
  return r;
}



Value UnsafeGetUnsafe(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self; (void)args; (void)n;
  VClass* k = state.linker->FindClass("Ljdk/internal/misc/Unsafe;");
  if (k == nullptr || k->static_storage.empty()) {
    state.ThrowNew("Ljava/lang/InternalError;", "Unsafe missing");
    *ok = false;
    return Value{};
  }
  if (k->static_storage[0].ref == nullptr) {
    VObject* u = state.linker->AllocObject(k);
    if (u == nullptr) {
      ThrowOOM(state, "Unsafe.getUnsafe");
      *ok = false;
      return Value{};
    }
    k->static_storage[0].ref = u;
  }
  Value r{};
  r.ref = k->static_storage[0].ref;
  return r;
}

Value UnsafeObjectFieldOffset(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok) {
  (void)self;
  if (n < 2 || args[0].ref == nullptr || args[1].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "objectFieldOffset");
    *ok = false;
    return Value{};
  }
  VClass* k = reinterpret_cast<VClass*>(args[0].ref);
  std::string name = Mutf8Arg(args[1]);
  VField* f = FindInstField(k, name.c_str());
  if (f == nullptr) {
    state.ThrowNew("Ljava/lang/InternalError;", "no such field: " + name);
    *ok = false;
    return Value{};
  }
  LearnArtMetaOffset(f);
  Value r{};
  r.l = static_cast<int64_t>(f->offset);
  return r;
}

// objectFieldOffset(Field) 形（java.util.Random.<clinit> seed 偏移面;zonfig
// UUID$Holder -> SecureRandom 链缺口）。语义同 (Class,String) 形:返回实例字段
// 槽偏移,与 UnsafeSlot 寻址契约一致。
Value UnsafeObjectFieldOffsetF(VMState& state, VObject* self, const Value* args, size_t n,
                               bool* ok) {
  (void)self;
  if (n < 1 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "objectFieldOffset(Field)");
    *ok = false;
    return Value{};
  }
  VField* f = MirrorField(static_cast<VObject*>(args[0].ref));
  if (f == nullptr) {
    state.ThrowNew("Ljava/lang/InternalError;", "objectFieldOffset: null field mirror");
    *ok = false;
    return Value{};
  }
  LearnArtMetaOffset(f);
  Value r{};
  r.l = static_cast<int64_t>(f->offset);
  return r;
}

// 通用位读取：数组面按逻辑 packed 偏移（可跨元素）组装；对象/静态槽按 8 字节槽
// 读取（旧语义）。
bool UnsafeReadBits(VMState& state, const Value* args, size_t n, size_t width, uint64_t* out,
                    bool* ok) {
  UnsafeArrayRef a = UnsafeArrayOf(args, n);
  if (a.valid) {
    int64_t off = args[1].l;
    if (!UnsafeArrayRange(state, a, off, width, ok)) return false;
    *out = UnsafeArrayRead(a, off, width);
    return true;
  }
  if (width == 8) {
    bool handled = false;
    ArtShimRead(state, args, n, out, &handled);
    if (handled) return true;
  }
  void* slot = UnsafeSlot(state, args, n, ok);
  if (!*ok) return false;
  *out = 0;
  std::memcpy(out, slot, width);
  std::atomic_thread_fence(std::memory_order_acquire);
  return true;
}

// 窄化写入：非数组保持原 8 字节槽写法（slot_image 已按 NarrowWrite 编码）；
// 数组面写 packed 布局的 width 字节。
bool UnsafeWriteBits(VMState& state, const Value* args, size_t n, uint64_t slot_image,
                     size_t width, bool* ok) {
  UnsafeArrayRef a = UnsafeArrayOf(args, n);
  if (a.valid) {
    int64_t off = args[1].l;
    if (!UnsafeArrayRange(state, a, off, width, ok)) return false;
    UnsafeArrayWrite(a, off, slot_image, width);
    return true;
  }
  if (width == 8) {
    bool handled = false;
    ArtShimWrite(state, args, n, slot_image, &handled);
    if (handled) return true;
  }
  void* slot = UnsafeSlot(state, args, n, ok);
  if (!*ok) return false;
  std::atomic_thread_fence(std::memory_order_release);
  std::memcpy(slot, &slot_image, sizeof(slot_image));
  return true;
}

Value UnsafeGetInt(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  uint64_t v = 0;
  if (!UnsafeReadBits(state, args, n, 4, &v, ok)) return Value{};
  Value r{};
  r.i = static_cast<int32_t>(static_cast<uint32_t>(v));
  return r;
}

Value UnsafePutInt(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  UnsafeWriteBits(state, args, n, static_cast<uint32_t>(args[2].i), 4, ok);
  return Value{};
}

Value UnsafeGetAndAddInt(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  std::lock_guard<std::mutex> lk(UnsafeAtomicMu());
  uint64_t v = 0;
  if (!UnsafeReadBits(state, args, n, 4, &v, ok)) return Value{};
  int32_t old = static_cast<int32_t>(static_cast<uint32_t>(v));
  UnsafeWriteBits(state, args, n, static_cast<uint32_t>(old + args[2].i), 4, ok);
  Value r{};
  r.i = old;
  return r;
}

Value UnsafeGetAndSetInt(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  std::lock_guard<std::mutex> lk(UnsafeAtomicMu());
  uint64_t v = 0;
  if (!UnsafeReadBits(state, args, n, 4, &v, ok)) return Value{};
  int32_t old = static_cast<int32_t>(static_cast<uint32_t>(v));
  UnsafeWriteBits(state, args, n, static_cast<uint32_t>(args[2].i), 4, ok);
  Value r{};
  r.i = old;
  return r;
}

Value UnsafeCompareAndSetInt(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok) {
  (void)self;
  std::lock_guard<std::mutex> lk(UnsafeAtomicMu());
  uint64_t v = 0;
  if (!UnsafeReadBits(state, args, n, 4, &v, ok)) return Value{};
  int32_t old = static_cast<int32_t>(static_cast<uint32_t>(v));
  Value r{};
  if (old == args[2].i) {
    UnsafeWriteBits(state, args, n, static_cast<uint32_t>(args[3].i), 4, ok);
    r.i = 1;
  } else {
    r.i = 0;
  }
  return r;
}

Value UnsafeCompareAndExchangeInt(VMState& state, VObject* self, const Value* args, size_t n,
                                  bool* ok) {
  (void)self;
  std::lock_guard<std::mutex> lk(UnsafeAtomicMu());
  uint64_t v = 0;
  if (!UnsafeReadBits(state, args, n, 4, &v, ok)) return Value{};
  int32_t old = static_cast<int32_t>(static_cast<uint32_t>(v));
  if (old == args[2].i) UnsafeWriteBits(state, args, n, static_cast<uint32_t>(args[3].i), 4, ok);
  Value r{};
  r.i = old;
  return r;
}

// ---- Unsafe long 槽面（java.util.concurrent.atomic.AtomicLong lib 本体的 CAS 承接；
// 单线程 VM：CAS = 比较后交换）----
Value UnsafeGetLong(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  uint64_t v = 0;
  if (!UnsafeReadBits(state, args, n, 8, &v, ok)) return Value{};
  Value r{};
  r.l = static_cast<int64_t>(v);
  return r;
}

Value UnsafePutLong(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  UnsafeWriteBits(state, args, n, static_cast<uint64_t>(args[2].l), 8, ok);
  return Value{};
}

Value UnsafeGetAndAddLong(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  std::lock_guard<std::mutex> lk(UnsafeAtomicMu());
  uint64_t v = 0;
  if (!UnsafeReadBits(state, args, n, 8, &v, ok)) return Value{};
  int64_t old = static_cast<int64_t>(v);
  UnsafeWriteBits(state, args, n, static_cast<uint64_t>(old + args[2].l), 8, ok);
  Value r{};
  r.l = old;
  return r;
}

Value UnsafeGetAndSetLong(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  std::lock_guard<std::mutex> lk(UnsafeAtomicMu());
  uint64_t v = 0;
  if (!UnsafeReadBits(state, args, n, 8, &v, ok)) return Value{};
  int64_t old = static_cast<int64_t>(v);
  UnsafeWriteBits(state, args, n, static_cast<uint64_t>(args[2].l), 8, ok);
  Value r{};
  r.l = old;
  return r;
}

Value UnsafeCompareAndSetLong(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok) {
  (void)self;
  std::lock_guard<std::mutex> lk(UnsafeAtomicMu());
  uint64_t v = 0;
  if (!UnsafeReadBits(state, args, n, 8, &v, ok)) return Value{};
  int64_t old = static_cast<int64_t>(v);
  Value r{};
  if (old == args[2].l) {
    UnsafeWriteBits(state, args, n, static_cast<uint64_t>(args[3].l), 8, ok);
    r.i = 1;
  } else {
    r.i = 0;
  }
  return r;
}

Value UnsafeCompareAndExchangeLong(VMState& state, VObject* self, const Value* args, size_t n,
                                   bool* ok) {
  (void)self;
  std::lock_guard<std::mutex> lk(UnsafeAtomicMu());
  uint64_t v = 0;
  if (!UnsafeReadBits(state, args, n, 8, &v, ok)) return Value{};
  int64_t old = static_cast<int64_t>(v);
  if (old == args[2].l) UnsafeWriteBits(state, args, n, static_cast<uint64_t>(args[3].l), 8, ok);
  Value r{};
  r.l = old;
  return r;
}

// ---- Unsafe 对象槽面（8 字节槽存强引用；GC 按 kWord 扫描，指针全宽）----
// putObjectVolatile/getObjectVolatile/compareAndSetObject/getAndSetObject/
// putOrderedObject 族 + Reference 命名镜像（JBR 25 形状漂移同型）。
// 单线程 VM：volatile/ordered = 普通访问；CAS = 比较后交换（指针同一性）。
namespace {
ObjHeader* UnsafeLoadObject(void* slot) {
  ObjHeader* v = nullptr;
  std::memcpy(&v, slot, sizeof(v));
  std::atomic_thread_fence(std::memory_order_acquire);
  return v;
}

void UnsafeStoreObject(void* slot, ObjHeader* v) {
  std::atomic_thread_fence(std::memory_order_release);
  std::memcpy(slot, &v, sizeof(v));
}

}  // namespace
Value UnsafeGetObject(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  void* slot = UnsafeSlot(state, args, n, ok);
  if (!*ok) return Value{};
  Value r{};
  r.ref = UnsafeLoadObject(slot);
  return r;
}

Value UnsafePutObject(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  void* slot = UnsafeSlot(state, args, n, ok);
  if (!*ok) return Value{};
  UnsafeStoreObject(slot, args[2].ref);
  return Value{};
}

Value UnsafeGetAndSetObject(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  std::lock_guard<std::mutex> lk(UnsafeAtomicMu());
  void* slot = UnsafeSlot(state, args, n, ok);
  if (!*ok) return Value{};
  ObjHeader* old = UnsafeLoadObject(slot);
  UnsafeStoreObject(slot, args[2].ref);
  Value r{};
  r.ref = old;
  return r;
}

Value UnsafeCompareAndSetObject(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok) {
  (void)self;
  std::lock_guard<std::mutex> lk(UnsafeAtomicMu());
  void* slot = UnsafeSlot(state, args, n, ok);
  if (!*ok) return Value{};
  ObjHeader* old = UnsafeLoadObject(slot);
  Value r{};
  if (old == args[2].ref) {
    UnsafeStoreObject(slot, args[3].ref);
    r.i = 1;
  } else {
    r.i = 0;
  }
  return r;
}

Value UnsafeCompareAndExchangeObject(VMState& state, VObject* self, const Value* args, size_t n,
                                     bool* ok) {
  (void)self;
  std::lock_guard<std::mutex> lk(UnsafeAtomicMu());
  void* slot = UnsafeSlot(state, args, n, ok);
  if (!*ok) return Value{};
  ObjHeader* old = UnsafeLoadObject(slot);
  if (old == args[2].ref) UnsafeStoreObject(slot, args[3].ref);
  Value r{};
  r.ref = old;
  return r;
}

// 内存屏障族（单线程 VM：编译器/硬件屏障无消费面，空实现语义即真）。
Value UnsafeFence(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state; (void)self; (void)args; (void)n; (void)ok;
  std::atomic_thread_fence(std::memory_order_seq_cst);
  return Value{};
}

Value UnsafeUnalignedAccess(VMState& state, VObject* self, const Value* args, size_t n,
                            bool* ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  Value result{};
  result.i = 1;
  return result;
}

Value UnsafeUnalignedAccess0(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok) {
  return UnsafeUnalignedAccess(state, self, args, n, ok);
}

// 数组基址/步长（HotSpot 暴露面）：arrayBaseOffset = 元素区相对 field_data()
// 的字节偏移（本 VM 中 VArray::length 复用 ObjHeader 尾填充，
// sizeof(VArray)==sizeof(ObjHeader)，故为 0）；arrayIndexScale = JVM 逻辑
// 元素宽度（B/Z=1、C/S=2、I/F=4、J/D/引用=8）。实际存储仍是 8 字节槽，
// typed 访问器负责 packed 逻辑偏移 -> 槽地址的转换（见 UnsafeArrayRead/Write）。
Value UnsafeArrayBaseOffset(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state; (void)self; (void)args; (void)n; (void)ok;
  Value r{};
  r.i = static_cast<int32_t>(sizeof(VArray) - sizeof(ObjHeader));
  return r;
}

Value UnsafeArrayIndexScale(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state; (void)self; (void)args; (void)n; (void)ok;
  Value r{};
  // 同一 intrinsic 也承载 addressSize()（无参）：地址宽度 8。
  if (n < 1 || args[0].ref == nullptr) {
    r.i = 8;
    return r;
  }
  VClass* k = reinterpret_cast<VClass*>(args[0].ref);  // guest Class 镜像即 VClass*
  r.i = k->is_array ? UnsafeArrayElemSize(k->component_type) : 8;
  return r;
}

// ---- typed 槽面（Z/B/S/C/F/D；I/J/L 已有）。窄化语义与解释器
//      NarrowRead/NarrowWrite（core/interpreter.cc）逐位一致，保证与
//      iget/aput 混用互见同一编码。数组面按 JVM packed 逻辑偏移经
//      UnsafeReadBits/UnsafeWriteBits 转换（见上）。----
Value UnsafeGetBoolean(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  uint64_t v = 0;
  if (!UnsafeReadBits(state, args, n, 1, &v, ok)) return Value{};
  Value r{};
  r.i = (v & 0xffu) != 0 ? 1 : 0;  // Narrow::kBool
  return r;
}

Value UnsafePutBoolean(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  UnsafeWriteBits(state, args, n, static_cast<uint64_t>(args[2].i) & 0xffu, 1, ok);  // kBool
  return Value{};
}

Value UnsafeGetByte(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  uint64_t v = 0;
  if (!UnsafeReadBits(state, args, n, 1, &v, ok)) return Value{};
  Value r{};
  r.i = static_cast<int32_t>(static_cast<int8_t>(v));  // Narrow::kByte
  return r;
}

// ---- 地址形字节面（jdk.internal.misc.Unsafe getByte(long)/putByte(long,byte)）----
// 绝对地址单字节直读直写（java.nio Direct/MappedByteBuffer mmap 数据面的
// 底层缝；与对象槽 kWord 语义无关）。
Value UnsafeGetByteAddress(VMState& state, VObject* self, const Value* args, size_t n,
                           bool* ok) {
  (void)self;
  if (n < 1 || args[0].l == 0) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "getByte(address)");
    *ok = false;
    return Value{};
  }
  Value r{};
  r.i = static_cast<int32_t>(
      *reinterpret_cast<const int8_t*>(static_cast<uintptr_t>(args[0].l)));
  return r;
}

Value UnsafePutByteAddress(VMState& state, VObject* self, const Value* args, size_t n,
                           bool* ok) {
  (void)self;
  if (n < 2 || args[0].l == 0) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "putByte(address)");
    *ok = false;
    return Value{};
  }
  *reinterpret_cast<int8_t*>(static_cast<uintptr_t>(args[0].l)) =
      static_cast<int8_t>(args[1].i);
  return Value{};
}

// ---- 原生内存面（JDK8 sun.misc.Unsafe address 形 / allocateMemory 族）----
// Direct/MappedByteBuffer 与 Netty off-heap 池依赖：绝对地址按宿主指针直读直写
// （与既有 getByte(address) 同型）；未对齐用 memcpy，避免 ARM 对齐异常。
namespace {
bool UnsafeAddressArg(VMState& state, const Value* args, size_t n, uintptr_t* out,
                      const char* what, bool* ok) {
  if (n < 1 || args[0].l == 0) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", what);
    *ok = false;
    return false;
  }
  *out = static_cast<uintptr_t>(static_cast<uint64_t>(args[0].l));
  return true;
}

uint64_t UnsafeLoadAddress(uintptr_t addr, size_t width) {
  uint64_t v = 0;
  std::memcpy(&v, reinterpret_cast<const void*>(addr), width);
  return v;
}

void UnsafeStoreAddress(uintptr_t addr, uint64_t v, size_t width) {
  std::memcpy(reinterpret_cast<void*>(addr), &v, width);
}

// 对象/数组的逻辑 packed 字节视图（copyMemory/setMemory(Object,...) 用）。
bool UnsafeMemoryByteRead(VMState& state, ObjHeader* base, int64_t off, uint8_t* out, bool* ok) {
  if (base == nullptr) {
    *out = *reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(off));
    return true;
  }
  VClass* k = base->klass;
  if (k != nullptr && k->is_array) {
    UnsafeArrayRef a{reinterpret_cast<VArray*>(base),
                     UnsafeArrayElemSize(k->component_type), true};
    int64_t bytes = static_cast<int64_t>(a.arr->length) * a.elem_size;
    int64_t b = off - kArrayLogicalBase;
    if (b < 0 || b >= bytes) {
      state.ThrowNew("Ljava/lang/IndexOutOfBoundsException;", "Unsafe memory access out of bounds");
      *ok = false;
      return false;
    }
    *out = a.arr->data()[b];
    return true;
  }
  *out = static_cast<VObject*>(base)->field_data()[off];
  return true;
}

bool UnsafeMemoryByteWrite(VMState& state, ObjHeader* base, int64_t off, uint8_t value,
                           bool* ok) {
  if (base == nullptr) {
    *reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(off)) = value;
    return true;
  }
  VClass* k = base->klass;
  if (k != nullptr && k->is_array) {
    UnsafeArrayRef a{reinterpret_cast<VArray*>(base),
                     UnsafeArrayElemSize(k->component_type), true};
    int64_t bytes = static_cast<int64_t>(a.arr->length) * a.elem_size;
    int64_t b = off - kArrayLogicalBase;
    if (b < 0 || b >= bytes) {
      state.ThrowNew("Ljava/lang/IndexOutOfBoundsException;", "Unsafe memory access out of bounds");
      *ok = false;
      return false;
    }
    a.arr->data()[b] = value;
    return true;
  }
  static_cast<VObject*>(base)->field_data()[off] = value;
  return true;
}

bool UnsafeObjectRef(const Value& v, ObjHeader** out, VMState& state, bool* ok) {
  *out = v.ref;
  if (*out != nullptr && state.heap != nullptr && !state.heap->IsHeapStart(*out)) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "Unsafe memory base");
    *ok = false;
    return false;
  }
  return true;
}
}  // namespace

Value UnsafeGetShortAddress(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  uintptr_t addr = 0;
  if (!UnsafeAddressArg(state, args, n, &addr, "getShort(address)", ok)) return Value{};
  Value r{};
  r.i = static_cast<int32_t>(static_cast<int16_t>(UnsafeLoadAddress(addr, 2)));
  return r;
}

Value UnsafePutShortAddress(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  uintptr_t addr = 0;
  if (n < 2 || !UnsafeAddressArg(state, args, n, &addr, "putShort(address)", ok)) {
    if (n < 2) {
      state.ThrowNew("Ljava/lang/IllegalArgumentException;", "putShort(address)");
      *ok = false;
    }
    return Value{};
  }
  UnsafeStoreAddress(addr, static_cast<uint16_t>(args[1].i), 2);
  return Value{};
}

Value UnsafeGetCharAddress(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  uintptr_t addr = 0;
  if (!UnsafeAddressArg(state, args, n, &addr, "getChar(address)", ok)) return Value{};
  Value r{};
  r.i = static_cast<int32_t>(UnsafeLoadAddress(addr, 2) & 0xffffu);
  return r;
}

Value UnsafePutCharAddress(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  uintptr_t addr = 0;
  if (n < 2 || !UnsafeAddressArg(state, args, n, &addr, "putChar(address)", ok)) {
    if (n < 2) {
      state.ThrowNew("Ljava/lang/IllegalArgumentException;", "putChar(address)");
      *ok = false;
    }
    return Value{};
  }
  UnsafeStoreAddress(addr, static_cast<uint16_t>(args[1].i), 2);
  return Value{};
}

Value UnsafeGetIntAddress(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  uintptr_t addr = 0;
  if (!UnsafeAddressArg(state, args, n, &addr, "getInt(address)", ok)) return Value{};
  Value r{};
  r.i = static_cast<int32_t>(static_cast<uint32_t>(UnsafeLoadAddress(addr, 4)));
  return r;
}

Value UnsafePutIntAddress(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  uintptr_t addr = 0;
  if (n < 2 || !UnsafeAddressArg(state, args, n, &addr, "putInt(address)", ok)) {
    if (n < 2) {
      state.ThrowNew("Ljava/lang/IllegalArgumentException;", "putInt(address)");
      *ok = false;
    }
    return Value{};
  }
  UnsafeStoreAddress(addr, static_cast<uint32_t>(args[1].i), 4);
  return Value{};
}

Value UnsafeGetLongAddress(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  uintptr_t addr = 0;
  if (!UnsafeAddressArg(state, args, n, &addr, "getLong(address)", ok)) return Value{};
  Value r{};
  r.l = static_cast<int64_t>(UnsafeLoadAddress(addr, 8));
  return r;
}

Value UnsafePutLongAddress(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  uintptr_t addr = 0;
  if (n < 2 || !UnsafeAddressArg(state, args, n, &addr, "putLong(address)", ok)) {
    if (n < 2) {
      state.ThrowNew("Ljava/lang/IllegalArgumentException;", "putLong(address)");
      *ok = false;
    }
    return Value{};
  }
  UnsafeStoreAddress(addr, static_cast<uint64_t>(args[1].l), 8);
  return Value{};
}

Value UnsafeGetFloatAddress(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  uintptr_t addr = 0;
  if (!UnsafeAddressArg(state, args, n, &addr, "getFloat(address)", ok)) return Value{};
  uint32_t bits = static_cast<uint32_t>(UnsafeLoadAddress(addr, 4));
  Value r{};
  std::memcpy(&r.f, &bits, sizeof(bits));
  return r;
}

Value UnsafePutFloatAddress(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  uintptr_t addr = 0;
  if (n < 2 || !UnsafeAddressArg(state, args, n, &addr, "putFloat(address)", ok)) {
    if (n < 2) {
      state.ThrowNew("Ljava/lang/IllegalArgumentException;", "putFloat(address)");
      *ok = false;
    }
    return Value{};
  }
  uint32_t bits = 0;
  std::memcpy(&bits, &args[1].f, sizeof(bits));
  UnsafeStoreAddress(addr, bits, 4);
  return Value{};
}

Value UnsafeGetDoubleAddress(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  uintptr_t addr = 0;
  if (!UnsafeAddressArg(state, args, n, &addr, "getDouble(address)", ok)) return Value{};
  uint64_t bits = UnsafeLoadAddress(addr, 8);
  Value r{};
  std::memcpy(&r.d, &bits, sizeof(bits));
  return r;
}

Value UnsafePutDoubleAddress(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  uintptr_t addr = 0;
  if (n < 2 || !UnsafeAddressArg(state, args, n, &addr, "putDouble(address)", ok)) {
    if (n < 2) {
      state.ThrowNew("Ljava/lang/IllegalArgumentException;", "putDouble(address)");
      *ok = false;
    }
    return Value{};
  }
  uint64_t bits = 0;
  std::memcpy(&bits, &args[1].d, sizeof(bits));
  UnsafeStoreAddress(addr, bits, 8);
  return Value{};
}

// Unsafe off-heap 分配（sun.misc.Unsafe / jdk.internal.misc.Unsafe，guest Java
// 侧 DirectByteBuffer、native 桥接常用）在真实 Android 上走 bionic malloc，末
// 尾有 malloc 对齐 padding。这里直接用宿主 malloc 时：
//  1) 精确 malloc(n) 一旦被 guest 多写几个字节就踩坏相邻 Scudo chunk 头，
//     宿主任意线程（FinalizerDaemon/X509 等）随后随机 abort；
//  2) guest 传入不是本分配器的指针（guest native malloc 指针、已释放指针、
//     越界计算值）时，宿主 realloc/free 会直接破坏宿主堆。
// 统一加 16B 头（magic+size）和 64B 哨兵保护区，释放/扩容时校验并拒绝未知指
// 针，既防止宿主堆被踩坏，又能用 NestVmUnsafeGuard 日志定位越界调用点。
namespace {
constexpr uint64_t kUnsafeHostMagic = 0x4E5548414C4C4F43ull;  // "NUHALLOC"
constexpr size_t kUnsafeHostHeaderBytes = 16;
constexpr size_t kUnsafeHostGuardBytes = 64;
constexpr uint8_t kUnsafeHostGuardByte = 0xA5u;

struct UnsafeHostHeader {
  uint64_t magic;
  uint64_t size;
};

inline void UnsafeHostLog(const char* fmt, ...) {
#if defined(__ANDROID__)
  va_list ap;
  va_start(ap, fmt);
  __android_log_vprint(ANDROID_LOG_ERROR, "NestVmUnsafeGuard", fmt, ap);
  va_end(ap);
#else
  (void)fmt;
#endif
}

inline UnsafeHostHeader* UnsafeHostHeaderOf(const void* user) {
  return reinterpret_cast<UnsafeHostHeader*>(
      reinterpret_cast<uint8_t*>(const_cast<void*>(user)) - kUnsafeHostHeaderBytes);
}

void* UnsafeHostAlloc(size_t bytes, size_t* logical_size) {
  const size_t size = bytes == 0 ? 1 : bytes;
  if (size > std::numeric_limits<size_t>::max() - kUnsafeHostHeaderBytes -
                 kUnsafeHostGuardBytes) {
    return nullptr;
  }
  void* base = std::malloc(kUnsafeHostHeaderBytes + size + kUnsafeHostGuardBytes);
  if (base == nullptr) return nullptr;
  auto* header = static_cast<UnsafeHostHeader*>(base);
  header->magic = kUnsafeHostMagic;
  header->size = size;
  uint8_t* user = static_cast<uint8_t*>(base) + kUnsafeHostHeaderBytes;
  std::memset(user + size, kUnsafeHostGuardByte, kUnsafeHostGuardBytes);
  *logical_size = size;
  return user;
}

void UnsafeHostCheckGuard(const void* user, size_t size, const char* what) {
  const auto* tail = static_cast<const uint8_t*>(user) + size;
  for (size_t i = 0; i < kUnsafeHostGuardBytes; ++i) {
    if (tail[i] != kUnsafeHostGuardByte) {
      UnsafeHostLog("host buffer overrun what=%s size=%zu first=%zu value=0x%02x",
                    what, size, i, tail[i]);
      return;
    }
  }
}

bool UnsafeHostValidate(const void* user, const char* what) {
  if (user == nullptr) return false;
  const auto* header = UnsafeHostHeaderOf(user);
  if (header->magic != kUnsafeHostMagic) {
    UnsafeHostLog("reject foreign pointer what=%s ptr=%p", what, user);
    return false;
  }
  return true;
}
}  // namespace

Value UnsafeAllocateMemory(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  if (n < 1 || args[0].l < 0) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "allocateMemory");
    *ok = false;
    return Value{};
  }
  const size_t bytes = static_cast<size_t>(args[0].l);
  size_t alloc_size = 0;
  void* p = UnsafeHostAlloc(bytes, &alloc_size);
  if (p == nullptr) {
    ThrowOOM(state, "Unsafe.allocateMemory");
    *ok = false;
    return Value{};
  }
  nestvm::mem::RegisterHostAccessibleRange(
      reinterpret_cast<uintptr_t>(p), alloc_size, true);
  Value r{};
  r.l = static_cast<int64_t>(reinterpret_cast<uintptr_t>(p));
  return r;
}

Value UnsafeReallocateMemory(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok) {
  (void)self;
  if (n < 2 || args[1].l < 0) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "reallocateMemory");
    *ok = false;
    return Value{};
  }
  const size_t bytes = static_cast<size_t>(args[1].l);
  void* old_ptr = reinterpret_cast<void*>(static_cast<uintptr_t>(args[0].l));
  if (old_ptr == nullptr) {
    size_t alloc_size = 0;
    void* p = UnsafeHostAlloc(bytes, &alloc_size);
    if (p == nullptr) {
      ThrowOOM(state, "Unsafe.reallocateMemory");
      *ok = false;
      return Value{};
    }
    nestvm::mem::RegisterHostAccessibleRange(
        reinterpret_cast<uintptr_t>(p), alloc_size, true);
    Value r{};
    r.l = static_cast<int64_t>(reinterpret_cast<uintptr_t>(p));
    return r;
  }
  if (!UnsafeHostValidate(old_ptr, "reallocateMemory")) {
    ThrowOOM(state, "Unsafe.reallocateMemory invalid pointer");
    *ok = false;
    return Value{};
  }
  UnsafeHostHeader* old_header = UnsafeHostHeaderOf(old_ptr);
  const size_t old_size = static_cast<size_t>(old_header->size);
  UnsafeHostCheckGuard(old_ptr, old_size, "reallocateMemory");
  size_t new_size = 0;
  void* new_ptr = UnsafeHostAlloc(bytes, &new_size);
  if (new_ptr == nullptr) {
    ThrowOOM(state, "Unsafe.reallocateMemory");
    *ok = false;
    return Value{};
  }
  std::memcpy(new_ptr, old_ptr, std::min(old_size, new_size));
  nestvm::mem::UnregisterHostAccessibleRange(reinterpret_cast<uintptr_t>(old_ptr));
  std::free(old_header);
  nestvm::mem::RegisterHostAccessibleRange(
      reinterpret_cast<uintptr_t>(new_ptr), new_size, true);
  Value r{};
  r.l = static_cast<int64_t>(reinterpret_cast<uintptr_t>(new_ptr));
  return r;
}

Value UnsafeFreeMemory(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state; (void)self; (void)ok;
  if (n < 1 || args[0].l == 0) return Value{};
  void* user = reinterpret_cast<void*>(static_cast<uintptr_t>(args[0].l));
  if (!UnsafeHostValidate(user, "freeMemory")) return Value{};
  UnsafeHostHeader* header = UnsafeHostHeaderOf(user);
  const size_t size = static_cast<size_t>(header->size);
  UnsafeHostCheckGuard(user, size, "freeMemory");
  nestvm::mem::UnregisterHostAccessibleRange(reinterpret_cast<uintptr_t>(user));
  std::free(header);
  return Value{};
}

Value UnsafeSetMemoryAddress(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok) {
  (void)self;
  uintptr_t addr = 0;
  if (n < 3 || !UnsafeAddressArg(state, args, n, &addr, "setMemory(address)", ok)) {
    if (n < 3) {
      state.ThrowNew("Ljava/lang/IllegalArgumentException;", "setMemory(address)");
      *ok = false;
    }
    return Value{};
  }
  if (args[1].l > 0) {
    std::memset(reinterpret_cast<void*>(addr), args[2].i, static_cast<size_t>(args[1].l));
  }
  return Value{};
}

Value UnsafeSetMemoryObject(VMState& state, VObject* self, const Value* args, size_t n,
                            bool* ok) {
  (void)self;
  if (n < 4) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "setMemory(Object,...)");
    *ok = false;
    return Value{};
  }
  ObjHeader* base = nullptr;
  if (!UnsafeObjectRef(args[0], &base, state, ok)) return Value{};
  int64_t off = args[1].l;
  int64_t bytes = args[2].l;
  uint8_t value = static_cast<uint8_t>(args[3].i);
  for (int64_t i = 0; i < bytes; ++i) {
    if (!UnsafeMemoryByteWrite(state, base, off + i, value, ok)) return Value{};
  }
  return Value{};
}

Value UnsafeCopyMemoryAddress(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok) {
  (void)self;
  if (n < 3 || args[0].l == 0 || args[1].l == 0) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "copyMemory(address)");
    *ok = false;
    return Value{};
  }
  if (args[2].l > 0) {
    std::memmove(reinterpret_cast<void*>(static_cast<uintptr_t>(args[1].l)),
                 reinterpret_cast<const void*>(static_cast<uintptr_t>(args[0].l)),
                 static_cast<size_t>(args[2].l));
  }
  return Value{};
}

Value UnsafeCopyMemoryObject(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok) {
  (void)self;
  if (n < 5) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "copyMemory(Object,...)");
    *ok = false;
    return Value{};
  }
  ObjHeader* src = nullptr;
  ObjHeader* dst = nullptr;
  if (!UnsafeObjectRef(args[0], &src, state, ok)) return Value{};
  if (!UnsafeObjectRef(args[2], &dst, state, ok)) return Value{};
  int64_t src_off = args[1].l;
  int64_t dst_off = args[3].l;
  int64_t bytes = args[4].l;
  if (bytes < 0) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "copyMemory(Object,...)");
    *ok = false;
    return Value{};
  }
  // memmove 语义：同一基址且目标后移时反向拷贝。
  if (src == dst && dst_off > src_off && dst_off < src_off + bytes) {
    for (int64_t i = bytes - 1; i >= 0; --i) {
      uint8_t v = 0;
      if (!UnsafeMemoryByteRead(state, src, src_off + i, &v, ok)) return Value{};
      if (!UnsafeMemoryByteWrite(state, dst, dst_off + i, v, ok)) return Value{};
    }
  } else {
    for (int64_t i = 0; i < bytes; ++i) {
      uint8_t v = 0;
      if (!UnsafeMemoryByteRead(state, src, src_off + i, &v, ok)) return Value{};
      if (!UnsafeMemoryByteWrite(state, dst, dst_off + i, v, ok)) return Value{};
    }
  }
  return Value{};
}

Value UnsafePutByte(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  UnsafeWriteBits(state, args, n,
                  static_cast<uint64_t>(static_cast<int64_t>(static_cast<int8_t>(args[2].i))),
                  1, ok);  // Narrow::kByte
  return Value{};
}

Value UnsafeGetChar(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  uint64_t v = 0;
  if (!UnsafeReadBits(state, args, n, 2, &v, ok)) return Value{};
  Value r{};
  r.i = static_cast<int32_t>(v & 0xffffu);  // Narrow::kChar
  return r;
}

Value UnsafePutChar(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  UnsafeWriteBits(state, args, n, static_cast<uint64_t>(args[2].i) & 0xffffu, 2, ok);  // kChar
  return Value{};
}

Value UnsafeGetShort(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  uint64_t v = 0;
  if (!UnsafeReadBits(state, args, n, 2, &v, ok)) return Value{};
  Value r{};
  r.i = static_cast<int32_t>(static_cast<int16_t>(v));  // Narrow::kShort
  return r;
}

Value UnsafePutShort(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  UnsafeWriteBits(state, args, n,
                  static_cast<uint64_t>(static_cast<int64_t>(static_cast<int16_t>(args[2].i))),
                  2, ok);  // Narrow::kShort
  return Value{};
}

Value UnsafeGetFloat(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  uint64_t v = 0;
  if (!UnsafeReadBits(state, args, n, 4, &v, ok)) return Value{};
  uint32_t bits = static_cast<uint32_t>(v);  // Narrow::kWord
  Value r{};
  std::memcpy(&r.f, &bits, sizeof(bits));
  return r;
}

Value UnsafePutFloat(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  uint32_t bits = 0;
  std::memcpy(&bits, &args[2].f, sizeof(bits));
  UnsafeWriteBits(state, args, n, bits, 4, ok);  // Narrow::kWord
  return Value{};
}

Value UnsafeGetDouble(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  uint64_t bits = 0;
  if (!UnsafeReadBits(state, args, n, 8, &bits, ok)) return Value{};
  Value r{};
  std::memcpy(&r.d, &bits, sizeof(bits));
  return r;
}

Value UnsafePutDouble(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  uint64_t bits = 0;
  std::memcpy(&bits, &args[2].d, sizeof(bits));
  UnsafeWriteBits(state, args, n, bits, 8, ok);  // Narrow::kWide
  return Value{};
}

// ---- 元数据/分配面（sun.misc.Unsafe legacy 门面转发目标）----
// allocateInstance：绕构造器分配（ART jni_internal.cc AllocObject 同构：
// EnsureInitialized 先行，abstract/interface 抛 InstantiationException，
// heap Alloc 全零对象——构造器字段后置不生效）。
Value UnsafeAllocateInstance(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok) {
  (void)self;
  if (n < 1 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "allocateInstance");
    *ok = false;
    return Value{};
  }
  VClass* k = reinterpret_cast<VClass*>(args[0].ref);
  if (!state.linker->InitializeClass(k, &state)) {
    *ok = false;
    return Value{};
  }
  if (k->is_primitive || k->is_array || k->IsAbstract() || k->IsInterface() ||
      k->descriptor == "Ljava/lang/Class;") {
    state.ThrowNew("Ljava/lang/InstantiationException;", "Can't instantiate " + k->descriptor);
    *ok = false;
    return Value{};
  }
  VObject* obj = state.linker->AllocObject(k);
  if (obj == nullptr) {
    ThrowOOM(state, "allocateInstance");
    *ok = false;
    return Value{};
  }
  Value r{};
  r.ref = obj;
  return r;
}

// staticFieldOffset/Base：静态槽 = static_storage[slot]（Value 8 字节槽），
// 偏移带 kStaticSlotTag 标记（UnsafeSlot 分流契约）——偏移自带槽绝对地址，
// base = declaring Class（staticFieldBase 配对面；寻址不依赖 base）。
Value UnsafeStaticFieldOffset(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok) {
  (void)self;
  if (n < 1 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "staticFieldOffset");
    *ok = false;
    return Value{};
  }
  VField* f = MirrorField(static_cast<VObject*>(args[0].ref));
  if (f == nullptr) {
    state.ThrowNew("Ljava/lang/InternalError;", "staticFieldOffset: null field mirror");
    *ok = false;
    return Value{};
  }
  if (!f->is_static) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "not a static field: " + f->name);
    *ok = false;
    return Value{};
  }
  if (f->declaring == nullptr || f->offset >= f->declaring->static_storage.size()) {
    state.ThrowNew("Ljava/lang/NoSuchFieldError;", "static slot missing: " + f->name);
    *ok = false;
    return Value{};
  }
  uint64_t slot = reinterpret_cast<uint64_t>(&f->declaring->static_storage[f->offset]);
  Value r{};
  r.l = static_cast<int64_t>(kStaticSlotTag | slot);
  return r;
}

Value UnsafeStaticFieldBase(VMState& state, VObject* self, const Value* args, size_t n,
                            bool* ok) {
  (void)self;
  if (n < 1 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "staticFieldBase");
    *ok = false;
    return Value{};
  }
  VField* f = MirrorField(static_cast<VObject*>(args[0].ref));
  if (f == nullptr) {
    state.ThrowNew("Ljava/lang/InternalError;", "staticFieldBase: null field mirror");
    *ok = false;
    return Value{};
  }
  if (!f->is_static) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "not a static field: " + f->name);
    *ok = false;
    return Value{};
  }
  Value r{};
  r.ref = reinterpret_cast<ObjHeader*>(f->declaring);
  return r;
}

Value UnsafeShouldBeInitialized(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok) {
  (void)self;
  if (n < 1 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "shouldBeInitialized");
    *ok = false;
    return Value{};
  }
  VClass* k = reinterpret_cast<VClass*>(args[0].ref);
  Value r{};
  r.i = (k->status != ClassStatus::kInitialized && k->status != ClassStatus::kInitializing) ? 1 : 0;
  return r;
}

Value UnsafeEnsureClassInitialized(VMState& state, VObject* self, const Value* args, size_t n,
                                   bool* ok) {
  (void)self;
  if (n < 1 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "ensureClassInitialized");
    *ok = false;
    return Value{};
  }
  VClass* k = reinterpret_cast<VClass*>(args[0].ref);
  if (!state.linker->InitializeClass(k, &state)) *ok = false;
  return Value{};
}

// throwException：任意 Throwable 直抛（checked 不检查，对齐 OpenJDK 语义）
Value UnsafeThrowException(VMState& state, VObject* self, const Value* args, size_t n,
                           bool* ok) {
  (void)self;
  if (n < 1 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "throwException");
    *ok = false;
    return Value{};
  }
  state.pending_exception = args[0].ref;
  *ok = false;
  return Value{};
}
// ---- java.util.concurrent.atomic 原子面（P0 翻转后为 lib 类的 native 面）----
// VM 的原子类由 runtime-lib Java 定义，核心 load/store/CAS 方法经
// BindWellKnownNatives 覆写到本面。字段仍位于 Guest 对象槽中，但访问采用
// 进程级 C++ 原子操作，供多个 Carrier 并发执行，不再按单线程比较后交换。

// 虚分发一次（泛函面 UnaryOperator/BinaryOperator.apply 再入解释器）
bool CallVirtual(VMState& state, VObject* obj, const char* name, std::vector<std::string> params,
                 const char* ret, const Value* args, size_t n, Value* out) {
  return InvokeVirtualByName(state, obj, name, std::move(params), ret, args, n, out);
}

namespace {
template <typename T>
T AtomicLoadAcquire(T* slot) {
  return __atomic_load_n(slot, __ATOMIC_ACQUIRE);
}

template <typename T>
void AtomicStoreRelease(T* slot, T value) {
  __atomic_store_n(slot, value, __ATOMIC_RELEASE);
}

template <typename T>
T AtomicExchange(T* slot, T value) {
  return __atomic_exchange_n(slot, value, __ATOMIC_SEQ_CST);
}

template <typename T>
bool AtomicCompareExchange(T* slot, T expected, T update, T* observed) {
  *observed = expected;
  return __atomic_compare_exchange_n(
      slot, observed, update, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
}

template <typename T>
T* AtomicFieldSlot(VObject* self) {
  return reinterpret_cast<T*>(self->field_data());
}

uint64_t AtomicRefBits(ObjHeader* value) {
  return static_cast<uint64_t>(reinterpret_cast<uintptr_t>(value));
}

ObjHeader* AtomicRefObject(uint64_t value) {
  return reinterpret_cast<ObjHeader*>(static_cast<uintptr_t>(value));
}
}  // namespace

Value AtomicRefGet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.ref = AtomicRefObject(
      AtomicLoadAcquire(AtomicFieldSlot<uint64_t>(self)));
  return r;
}

Value AtomicRefSet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  AtomicStoreRelease(
      AtomicFieldSlot<uint64_t>(self),
      AtomicRefBits(n >= 1 ? args[0].ref : nullptr));
  return Value{};
}

Value AtomicRefGetAndSet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  Value r{};
  r.ref = AtomicRefObject(AtomicExchange(
      AtomicFieldSlot<uint64_t>(self),
      AtomicRefBits(n >= 1 ? args[0].ref : nullptr)));
  return r;
}

Value AtomicRefCompareAndSet(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok) {
  (void)state;
  *ok = true;
  Value r{};
  const uint64_t expected = AtomicRefBits(n >= 1 ? args[0].ref : nullptr);
  const uint64_t update = AtomicRefBits(n >= 2 ? args[1].ref : nullptr);
  uint64_t observed = expected;
  r.i = AtomicCompareExchange(
      AtomicFieldSlot<uint64_t>(self), expected, update, &observed) ? 1 : 0;
  return r;
}

Value AtomicRefCompareAndExchange(VMState& state, VObject* self, const Value* args, size_t n,
                                  bool* ok) {
  (void)state;
  *ok = true;
  Value r{};
  const uint64_t expected = AtomicRefBits(n >= 1 ? args[0].ref : nullptr);
  const uint64_t update = AtomicRefBits(n >= 2 ? args[1].ref : nullptr);
  uint64_t observed = expected;
  AtomicCompareExchange(
      AtomicFieldSlot<uint64_t>(self), expected, update, &observed);
  r.ref = AtomicRefObject(observed);
  return r;
}

Value AtomicBoolGet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.i = (AtomicLoadAcquire(AtomicFieldSlot<uint64_t>(self)) & 0xffffffffu) != 0 ? 1 : 0;
  return r;
}

Value AtomicBoolSet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  AtomicStoreRelease(
      AtomicFieldSlot<uint64_t>(self),
      static_cast<uint64_t>((n >= 1 && args[0].i != 0) ? 1 : 0));
  return Value{};
}

Value AtomicBoolGetAndSet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  Value r{};
  r.i = (AtomicExchange(
      AtomicFieldSlot<uint64_t>(self),
      static_cast<uint64_t>((n >= 1 && args[0].i != 0) ? 1 : 0)) & 0xffffffffu) != 0 ? 1 : 0;
  return r;
}

Value AtomicBoolCompareAndSet(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok) {
  (void)state;
  *ok = true;
  Value r{};
  const uint64_t expected = static_cast<uint64_t>((n >= 1 && args[0].i != 0) ? 1 : 0);
  const uint64_t update = static_cast<uint64_t>((n >= 2 && args[1].i != 0) ? 1 : 0);
  uint64_t observed = expected;
  r.i = AtomicCompareExchange(
      AtomicFieldSlot<uint64_t>(self), expected, update, &observed) ? 1 : 0;
  return r;
}

Value AtomicBoolCompareAndExchange(VMState& state, VObject* self, const Value* args, size_t n,
                                   bool* ok) {
  (void)state;
  *ok = true;
  Value r{};
  const uint64_t expected = static_cast<uint64_t>((n >= 1 && args[0].i != 0) ? 1 : 0);
  const uint64_t update = static_cast<uint64_t>((n >= 2 && args[1].i != 0) ? 1 : 0);
  uint64_t observed = expected;
  AtomicCompareExchange(AtomicFieldSlot<uint64_t>(self), expected, update, &observed);
  r.i = (observed & 0xffffffffu) != 0 ? 1 : 0;
  return r;
}

Value AtomicIntGet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  Value r{};
  r.i = static_cast<int32_t>(static_cast<uint32_t>(
      AtomicLoadAcquire(AtomicFieldSlot<uint64_t>(self))));
  *ok = true;
  return r;
}

Value AtomicIntSet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  AtomicStoreRelease(
      AtomicFieldSlot<uint64_t>(self),
      static_cast<uint64_t>(n >= 1 ? static_cast<uint32_t>(args[0].i) : 0u));
  *ok = true;
  return Value{};
}

Value AtomicIntGetAndSet(
    VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  Value r{};
  r.i = static_cast<int32_t>(static_cast<uint32_t>(AtomicExchange(
      AtomicFieldSlot<uint64_t>(self),
      static_cast<uint64_t>(n >= 1 ? static_cast<uint32_t>(args[0].i) : 0u))));
  *ok = true;
  return r;
}

Value AtomicIntCompareAndSet(
    VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  const uint64_t expected =
      static_cast<uint64_t>(n >= 1 ? static_cast<uint32_t>(args[0].i) : 0u);
  const uint64_t update =
      static_cast<uint64_t>(n >= 2 ? static_cast<uint32_t>(args[1].i) : 0u);
  uint64_t observed = expected;
  Value r{};
  r.i = AtomicCompareExchange(
      AtomicFieldSlot<uint64_t>(self), expected, update, &observed) ? 1 : 0;
  *ok = true;
  return r;
}

Value AtomicIntCompareAndExchange(
    VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  const uint64_t expected =
      static_cast<uint64_t>(n >= 1 ? static_cast<uint32_t>(args[0].i) : 0u);
  const uint64_t update =
      static_cast<uint64_t>(n >= 2 ? static_cast<uint32_t>(args[1].i) : 0u);
  uint64_t observed = expected;
  AtomicCompareExchange(AtomicFieldSlot<uint64_t>(self), expected, update, &observed);
  Value r{};
  r.i = static_cast<int32_t>(static_cast<uint32_t>(observed));
  *ok = true;
  return r;
}

Value AtomicLongGet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  Value r{};
  r.l = static_cast<int64_t>(
      AtomicLoadAcquire(AtomicFieldSlot<uint64_t>(self)));
  *ok = true;
  return r;
}

Value AtomicLongSet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  AtomicStoreRelease(
      AtomicFieldSlot<uint64_t>(self),
      n >= 1 ? static_cast<uint64_t>(args[0].l) : 0u);
  *ok = true;
  return Value{};
}

Value AtomicLongGetAndSet(
    VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  Value r{};
  r.l = static_cast<int64_t>(AtomicExchange(
      AtomicFieldSlot<uint64_t>(self),
      n >= 1 ? static_cast<uint64_t>(args[0].l) : 0u));
  *ok = true;
  return r;
}

Value AtomicLongCompareAndSet(
    VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  const uint64_t expected = n >= 1 ? static_cast<uint64_t>(args[0].l) : 0;
  const uint64_t update = n >= 2 ? static_cast<uint64_t>(args[1].l) : 0;
  uint64_t observed = expected;
  Value r{};
  r.i = AtomicCompareExchange(
      AtomicFieldSlot<uint64_t>(self), expected, update, &observed) ? 1 : 0;
  *ok = true;
  return r;
}

Value AtomicLongCompareAndExchange(
    VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  const uint64_t expected = n >= 1 ? static_cast<uint64_t>(args[0].l) : 0;
  const uint64_t update = n >= 2 ? static_cast<uint64_t>(args[1].l) : 0;
  uint64_t observed = expected;
  AtomicCompareExchange(
      AtomicFieldSlot<uint64_t>(self), expected, update, &observed);
  Value r{};
  r.l = static_cast<int64_t>(observed);
  *ok = true;
  return r;
}

namespace {
// AtomicReferenceArray（RxJava 基类面；array 字段 @0 = [Ljava/lang/Object;）
VArray* AtomicArrData(VObject* self) {
  VArray* a = nullptr;
  std::memcpy(&a, self->field_data(), sizeof(a));
  return a;
}

int32_t AtomicArrIndex(
    VMState& state, VArray* array, const Value* args, size_t n, bool* ok) {
  if (array == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "atomic array");
    *ok = false;
    return -1;
  }
  const int32_t index = n >= 1 ? args[0].i : 0;
  if (index < 0 || index >= array->length) {
    state.ThrowNew(
        "Ljava/lang/ArrayIndexOutOfBoundsException;", std::to_string(index));
    *ok = false;
    return -1;
  }
  return index;
}

uint64_t* AtomicArrSlot(VArray* array, int32_t index) {
  return reinterpret_cast<uint64_t*>(
      array->data() + static_cast<size_t>(index) * sizeof(uint64_t));
}

}  // namespace
Value AtomicArrGet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  VArray* array = AtomicArrData(self);
  const int32_t index = AtomicArrIndex(state, array, args, n, ok);
  if (index < 0) return Value{};
  *ok = true;
  Value r{};
  r.ref = AtomicRefObject(
      AtomicLoadAcquire(AtomicArrSlot(array, index)));
  return r;
}

Value AtomicArrSet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  VArray* array = AtomicArrData(self);
  const int32_t index = AtomicArrIndex(state, array, args, n, ok);
  if (index < 0) return Value{};
  AtomicStoreRelease(
      AtomicArrSlot(array, index),
      AtomicRefBits(n >= 2 ? args[1].ref : nullptr));
  *ok = true;
  return Value{};
}

Value AtomicArrGetAndSet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  VArray* array = AtomicArrData(self);
  const int32_t index = AtomicArrIndex(state, array, args, n, ok);
  if (index < 0) return Value{};
  *ok = true;
  Value r{};
  r.ref = AtomicRefObject(AtomicExchange(
      AtomicArrSlot(array, index),
      AtomicRefBits(n >= 2 ? args[1].ref : nullptr)));
  return r;
}

Value AtomicArrCompareAndSet(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok) {
  VArray* array = AtomicArrData(self);
  const int32_t index = AtomicArrIndex(state, array, args, n, ok);
  if (index < 0) return Value{};
  const uint64_t expected = AtomicRefBits(n >= 2 ? args[1].ref : nullptr);
  const uint64_t update = AtomicRefBits(n >= 3 ? args[2].ref : nullptr);
  uint64_t observed = expected;
  *ok = true;
  Value r{};
  r.i = AtomicCompareExchange(
      AtomicArrSlot(array, index), expected, update, &observed) ? 1 : 0;
  return r;
}

Value AtomicArrCompareAndExchange(VMState& state, VObject* self, const Value* args, size_t n,
                                  bool* ok) {
  VArray* array = AtomicArrData(self);
  const int32_t index = AtomicArrIndex(state, array, args, n, ok);
  if (index < 0) return Value{};
  const uint64_t expected = AtomicRefBits(n >= 2 ? args[1].ref : nullptr);
  const uint64_t update = AtomicRefBits(n >= 3 ? args[2].ref : nullptr);
  uint64_t observed = expected;
  AtomicCompareExchange(
      AtomicArrSlot(array, index), expected, update, &observed);
  *ok = true;
  Value r{};
  r.ref = AtomicRefObject(observed);
  return r;
}

// ---- java.util.concurrent.atomic.*FieldUpdater（lib native 面，AOSP 同形）----
// vendored 三类的 native 方法面由 VM 承接：newUpdater 解析目标字段槽偏移
// （超类链回溯；static/volatile/类型校验按 Android 语义），updater 实例 ->
// 偏移经侧表（klass 校验防 GC 后地址复用，同 monitor 侧表口径）。
// get/set/CAS/自增等按 8 字节槽直访（int 走 kWord 窄化，同 Unsafe 面）。
namespace {
struct FieldUpdaterRec {
  VClass* klass = nullptr;  // updater 实例类（地址复用校验）
  uint32_t offset = 0;      // 目标字段槽偏移（field_data() 基准）
};
// updater 侧表（进程级共享；锁 = g_field_updaters_mu）：多 Carrier 下各线程
// 共用同一份登记。只增不删（无 erase）——unordered_map rehash 不失效元素
// 引用，故解锁后返回的记录指针仍有效。
struct FieldUpdaterSessionState {
  std::mutex mu;
  std::unordered_map<VObject*, FieldUpdaterRec> updaters;
};
inline FieldUpdaterSessionState& FieldUpdaterState() {
  return SessionData<FieldUpdaterSessionState>();
}
#define g_field_updaters_mu (FieldUpdaterState().mu)
#define g_field_updaters (FieldUpdaterState().updaters)

FieldUpdaterRec* FindFieldUpdater(VObject* self) {
  if (self == nullptr) return nullptr;
  std::lock_guard<std::mutex> lk(g_field_updaters_mu);
  auto it = g_field_updaters.find(self);
  if (it == g_field_updaters.end() || it->second.klass != self->klass) return nullptr;
  return &it->second;
}

FieldUpdaterRec* RequireFieldUpdater(VMState& state, VObject* self, bool* ok) {
  FieldUpdaterRec* rec = FindFieldUpdater(self);
  if (rec == nullptr) {
    state.ThrowNew("Ljava/lang/IllegalStateException;", "field updater not initialized");
    *ok = false;
  }
  return rec;
}

// newUpdater 公共面：tclass + fieldName（want_desc 非空 = 字段类型校验）。
VObject* NewFieldUpdater(VMState& state, const char* updater_desc, VClass* tclass,
                         const char* want_desc, VObject* name_obj, bool* ok) {
  if (tclass == nullptr || name_obj == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "newUpdater args");
    *ok = false;
    return nullptr;
  }
  std::string field_name =
      static_cast<VString*>(static_cast<ObjHeader*>(name_obj))->ToModifiedUtf8();
  VField* f = FindInstField(tclass, field_name.c_str());
  if (f == nullptr) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "No such field: " + field_name);
    *ok = false;
    return nullptr;
  }
  if (f->is_static) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "Cannot be static: " + field_name);
    *ok = false;
    return nullptr;
  }
  if ((f->access_flags & 0x40u) == 0) {  // ACC_VOLATILE
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "Must be volatile type: " + field_name);
    *ok = false;
    return nullptr;
  }
  if (want_desc != nullptr && f->type_descriptor != want_desc) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "Field type mismatch: " + field_name);
    *ok = false;
    return nullptr;
  }
  VClass* uk = state.linker->FindClass(updater_desc);
  if (uk == nullptr) {
    state.ThrowNew("Ljava/lang/InternalError;", "updater class missing");
    *ok = false;
    return nullptr;
  }
  VObject* u = state.linker->AllocObject(uk);
  if (u == nullptr) {
    ThrowOOM(state, "field updater");
    *ok = false;
    return nullptr;
  }
  FieldUpdaterRec rec;
  rec.klass = uk;
  rec.offset = f->offset;
  {
    std::lock_guard<std::mutex> lk(g_field_updaters_mu);
    g_field_updaters[u] = rec;
  }
  *ok = true;
  return u;
}

VObject* UpdaterTarget(VMState& state, const Value* args, size_t n, bool* ok) {
  if (n < 1 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "updater target");
    *ok = false;
    return nullptr;
  }
  return static_cast<VObject*>(args[0].ref);
}

void* UpdaterSlot(VObject* obj, FieldUpdaterRec* rec) {
  return obj->field_data() + rec->offset;
}

uint64_t UpdaterLoadSlot(void* slot) {
  return __atomic_load_n(reinterpret_cast<uint64_t*>(slot), __ATOMIC_ACQUIRE);
}
void UpdaterStoreSlot(void* slot, uint64_t v) {
  __atomic_store_n(reinterpret_cast<uint64_t*>(slot), v, __ATOMIC_RELEASE);
}
bool UpdaterCompareExchangeSlot(void* slot, uint64_t expected, uint64_t update,
                                uint64_t* observed) {
  *observed = expected;
  return __atomic_compare_exchange_n(reinterpret_cast<uint64_t*>(slot), observed, update, false,
                                     __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
}
ObjHeader* UpdaterLoadRef(void* slot) {
  return reinterpret_cast<ObjHeader*>(static_cast<uintptr_t>(UpdaterLoadSlot(slot)));
}
void UpdaterStoreRef(void* slot, ObjHeader* v) {
  UpdaterStoreSlot(slot, static_cast<uint64_t>(reinterpret_cast<uintptr_t>(v)));
}
int64_t UpdaterLoadLong(void* slot) { return static_cast<int64_t>(UpdaterLoadSlot(slot)); }
void UpdaterStoreLong(void* slot, int64_t v) {
  UpdaterStoreSlot(slot, static_cast<uint64_t>(v));
}
int32_t UpdaterLoadInt(void* slot) {
  return static_cast<int32_t>(static_cast<uint32_t>(UpdaterLoadSlot(slot)));
}
void UpdaterStoreInt(void* slot, int32_t v) {
  UpdaterStoreSlot(slot, static_cast<uint64_t>(static_cast<uint32_t>(v)));
}
bool UpdaterCompareExchangeInt(void* slot, int32_t expected, int32_t update,
                               int32_t* observed) {
  uint64_t obs = static_cast<uint64_t>(static_cast<uint32_t>(expected));
  bool matched = UpdaterCompareExchangeSlot(
      slot, static_cast<uint64_t>(static_cast<uint32_t>(expected)),
      static_cast<uint64_t>(static_cast<uint32_t>(update)), &obs);
  *observed = static_cast<int32_t>(static_cast<uint32_t>(obs));
  return matched;
}
}  // namespace

// -- newUpdater（三类静态面）--
Value UpdaterRefNew(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  VClass* tclass = n >= 1 ? reinterpret_cast<VClass*>(args[0].ref) : nullptr;
  VClass* vclass = n >= 2 ? reinterpret_cast<VClass*>(args[1].ref) : nullptr;
  VObject* name = n >= 3 ? static_cast<VObject*>(args[2].ref) : nullptr;
  Value r{};
  r.ref = NewFieldUpdater(state, "Ljava/util/concurrent/atomic/AtomicReferenceFieldUpdater;",
                          tclass, vclass != nullptr ? vclass->descriptor.c_str() : nullptr, name,
                          ok);
  return r;
}
Value UpdaterIntNew(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  VClass* tclass = n >= 1 ? reinterpret_cast<VClass*>(args[0].ref) : nullptr;
  VObject* name = n >= 2 ? static_cast<VObject*>(args[1].ref) : nullptr;
  Value r{};
  r.ref = NewFieldUpdater(state, "Ljava/util/concurrent/atomic/AtomicIntegerFieldUpdater;",
                          tclass, "I", name, ok);
  return r;
}
Value UpdaterLongNew(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  VClass* tclass = n >= 1 ? reinterpret_cast<VClass*>(args[0].ref) : nullptr;
  VObject* name = n >= 2 ? static_cast<VObject*>(args[1].ref) : nullptr;
  Value r{};
  r.ref = NewFieldUpdater(state, "Ljava/util/concurrent/atomic/AtomicLongFieldUpdater;",
                          tclass, "J", name, ok);
  return r;
}

// -- AtomicReferenceFieldUpdater 实例面 --
Value UpdaterRefGet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  FieldUpdaterRec* rec = RequireFieldUpdater(state, self, ok);
  if (rec == nullptr) return Value{};
  VObject* obj = UpdaterTarget(state, args, n, ok);
  if (obj == nullptr) return Value{};
  Value r{};
  r.ref = UpdaterLoadRef(UpdaterSlot(obj, rec));
  *ok = true;
  return r;
}
Value UpdaterRefSet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  FieldUpdaterRec* rec = RequireFieldUpdater(state, self, ok);
  if (rec == nullptr) return Value{};
  VObject* obj = UpdaterTarget(state, args, n, ok);
  if (obj == nullptr) return Value{};
  UpdaterStoreRef(UpdaterSlot(obj, rec), n >= 2 ? args[1].ref : nullptr);
  *ok = true;
  return Value{};
}
Value UpdaterRefCompareAndSet(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok) {
  FieldUpdaterRec* rec = RequireFieldUpdater(state, self, ok);
  if (rec == nullptr) return Value{};
  VObject* obj = UpdaterTarget(state, args, n, ok);
  if (obj == nullptr) return Value{};
  uint64_t observed = 0;
  bool matched = UpdaterCompareExchangeSlot(
      UpdaterSlot(obj, rec), static_cast<uint64_t>(reinterpret_cast<uintptr_t>(
                                 n >= 2 ? args[1].ref : nullptr)),
      static_cast<uint64_t>(reinterpret_cast<uintptr_t>(n >= 3 ? args[2].ref : nullptr)),
      &observed);
  Value r{};
  r.i = matched ? 1 : 0;
  *ok = true;
  return r;
}

// -- AtomicIntegerFieldUpdater 实例面 --
Value UpdaterIntGet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  FieldUpdaterRec* rec = RequireFieldUpdater(state, self, ok);
  if (rec == nullptr) return Value{};
  VObject* obj = UpdaterTarget(state, args, n, ok);
  if (obj == nullptr) return Value{};
  Value r{};
  r.i = UpdaterLoadInt(UpdaterSlot(obj, rec));
  *ok = true;
  return r;
}
Value UpdaterIntSet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  FieldUpdaterRec* rec = RequireFieldUpdater(state, self, ok);
  if (rec == nullptr) return Value{};
  VObject* obj = UpdaterTarget(state, args, n, ok);
  if (obj == nullptr) return Value{};
  UpdaterStoreInt(UpdaterSlot(obj, rec), n >= 2 ? args[1].i : 0);
  *ok = true;
  return Value{};
}
Value UpdaterIntCompareAndSet(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok) {
  FieldUpdaterRec* rec = RequireFieldUpdater(state, self, ok);
  if (rec == nullptr) return Value{};
  VObject* obj = UpdaterTarget(state, args, n, ok);
  if (obj == nullptr) return Value{};
  int32_t observed = 0;
  bool matched = UpdaterCompareExchangeInt(
      UpdaterSlot(obj, rec), n >= 2 ? args[1].i : 0, n >= 3 ? args[2].i : 0, &observed);
  Value r{};
  r.i = matched ? 1 : 0;
  *ok = true;
  return r;
}
Value UpdaterIntGetAndAdd(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  std::lock_guard<std::mutex> lk(UnsafeAtomicMu());
  FieldUpdaterRec* rec = RequireFieldUpdater(state, self, ok);
  if (rec == nullptr) return Value{};
  VObject* obj = UpdaterTarget(state, args, n, ok);
  if (obj == nullptr) return Value{};
  void* slot = UpdaterSlot(obj, rec);
  int32_t old = UpdaterLoadInt(slot);
  int32_t delta = n >= 2 ? args[1].i : 0;
  UpdaterStoreInt(slot, old + delta);
  Value r{};
  r.i = old;
  *ok = true;
  return r;
}
Value UpdaterIntAddAndGet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  std::lock_guard<std::mutex> lk(UnsafeAtomicMu());
  FieldUpdaterRec* rec = RequireFieldUpdater(state, self, ok);
  if (rec == nullptr) return Value{};
  VObject* obj = UpdaterTarget(state, args, n, ok);
  if (obj == nullptr) return Value{};
  void* slot = UpdaterSlot(obj, rec);
  int32_t next = UpdaterLoadInt(slot) + (n >= 2 ? args[1].i : 0);
  UpdaterStoreInt(slot, next);
  Value r{};
  r.i = next;
  *ok = true;
  return r;
}

// -- AtomicLongFieldUpdater 实例面 --
namespace {
Value UpdaterIntAdjust(VMState& state, VObject* self, const Value* args, size_t n, int32_t delta,
                       bool return_new, bool* ok) {
  std::lock_guard<std::mutex> lk(UnsafeAtomicMu());
  FieldUpdaterRec* rec = RequireFieldUpdater(state, self, ok);
  if (rec == nullptr) return Value{};
  VObject* obj = UpdaterTarget(state, args, n, ok);
  if (obj == nullptr) return Value{};
  void* slot = UpdaterSlot(obj, rec);
  int32_t old = UpdaterLoadInt(slot);
  UpdaterStoreInt(slot, old + delta);
#if defined(__ANDROID__)
  if (delta == -1) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmSemDbg", "intAdjust -1 old=%d new=%d", old,
                        old + delta);
  }
#endif
  Value r{};
  r.i = return_new ? old + delta : old;
  *ok = true;
  return r;
}
Value UpdaterLongAdjust(VMState& state, VObject* self, const Value* args, size_t n, int64_t delta,
                        bool return_new, bool* ok) {
  std::lock_guard<std::mutex> lk(UnsafeAtomicMu());
  FieldUpdaterRec* rec = RequireFieldUpdater(state, self, ok);
  if (rec == nullptr) return Value{};
  VObject* obj = UpdaterTarget(state, args, n, ok);
  if (obj == nullptr) return Value{};
  void* slot = UpdaterSlot(obj, rec);
  int64_t old = UpdaterLoadLong(slot);
  UpdaterStoreLong(slot, old + delta);
  Value r{};
  r.l = return_new ? old + delta : old;
  *ok = true;
  return r;
}
}  // namespace
Value UpdaterIntGetAndIncrement(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok) {
  return UpdaterIntAdjust(state, self, args, n, 1, false, ok);
}
Value UpdaterIntIncrementAndGet(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok) {
  return UpdaterIntAdjust(state, self, args, n, 1, true, ok);
}
Value UpdaterIntGetAndDecrement(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok) {
  return UpdaterIntAdjust(state, self, args, n, -1, false, ok);
}
Value UpdaterIntDecrementAndGet(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok) {
  return UpdaterIntAdjust(state, self, args, n, -1, true, ok);
}
Value UpdaterLongGetAndIncrement(VMState& state, VObject* self, const Value* args, size_t n,
                                 bool* ok) {
  return UpdaterLongAdjust(state, self, args, n, 1, false, ok);
}
Value UpdaterLongIncrementAndGet(VMState& state, VObject* self, const Value* args, size_t n,
                                 bool* ok) {
  return UpdaterLongAdjust(state, self, args, n, 1, true, ok);
}
Value UpdaterLongGetAndDecrement(VMState& state, VObject* self, const Value* args, size_t n,
                                 bool* ok) {
  return UpdaterLongAdjust(state, self, args, n, -1, false, ok);
}
Value UpdaterLongDecrementAndGet(VMState& state, VObject* self, const Value* args, size_t n,
                                 bool* ok) {
  return UpdaterLongAdjust(state, self, args, n, -1, true, ok);
}

Value UpdaterLongGet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  FieldUpdaterRec* rec = RequireFieldUpdater(state, self, ok);
  if (rec == nullptr) return Value{};
  VObject* obj = UpdaterTarget(state, args, n, ok);
  if (obj == nullptr) return Value{};
  Value r{};
  r.l = UpdaterLoadLong(UpdaterSlot(obj, rec));
  *ok = true;
  return r;
}
Value UpdaterLongSet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  FieldUpdaterRec* rec = RequireFieldUpdater(state, self, ok);
  if (rec == nullptr) return Value{};
  VObject* obj = UpdaterTarget(state, args, n, ok);
  if (obj == nullptr) return Value{};
  UpdaterStoreLong(UpdaterSlot(obj, rec), n >= 2 ? args[1].l : 0);
  *ok = true;
  return Value{};
}
Value UpdaterLongCompareAndSet(VMState& state, VObject* self, const Value* args, size_t n,
                               bool* ok) {
  FieldUpdaterRec* rec = RequireFieldUpdater(state, self, ok);
  if (rec == nullptr) return Value{};
  VObject* obj = UpdaterTarget(state, args, n, ok);
  if (obj == nullptr) return Value{};
  uint64_t observed = 0;
  bool matched = UpdaterCompareExchangeSlot(
      UpdaterSlot(obj, rec), static_cast<uint64_t>(n >= 2 ? args[1].l : 0),
      static_cast<uint64_t>(n >= 3 ? args[2].l : 0), &observed);
  Value r{};
  r.i = matched ? 1 : 0;
  *ok = true;
  return r;
}
Value UpdaterLongGetAndAdd(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  std::lock_guard<std::mutex> lk(UnsafeAtomicMu());
  FieldUpdaterRec* rec = RequireFieldUpdater(state, self, ok);
  if (rec == nullptr) return Value{};
  VObject* obj = UpdaterTarget(state, args, n, ok);
  if (obj == nullptr) return Value{};
  void* slot = UpdaterSlot(obj, rec);
  int64_t old = UpdaterLoadLong(slot);
  int64_t delta = n >= 2 ? args[1].l : 0;
  UpdaterStoreLong(slot, old + delta);
  Value r{};
  r.l = old;
  *ok = true;
  return r;
}
Value UpdaterLongAddAndGet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  std::lock_guard<std::mutex> lk(UnsafeAtomicMu());
  FieldUpdaterRec* rec = RequireFieldUpdater(state, self, ok);
  if (rec == nullptr) return Value{};
  VObject* obj = UpdaterTarget(state, args, n, ok);
  if (obj == nullptr) return Value{};
  void* slot = UpdaterSlot(obj, rec);
  int64_t next = UpdaterLoadLong(slot) + (n >= 2 ? args[1].l : 0);
  UpdaterStoreLong(slot, next);
  Value r{};
  r.l = next;
  *ok = true;
  return r;
}

// jdk.internal.misc.Unsafe.isBigEndian（java.nio.ByteOrder <clinit> 消费；
// 宿主字节序如实探测，同 StringUTF16IsBigEndian 口径）
Value UnsafeIsBigEndian(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  Value r{};
  const uint16_t probe = 1;
  r.i = *reinterpret_cast<const uint8_t*>(&probe) == 0 ? 1 : 0;
  *ok = true;
  return r;
}

void ResetFieldUpdaterSessionCache() {
  std::lock_guard<std::mutex> lk(g_field_updaters_mu);
  g_field_updaters.clear();
}


}  // namespace nestvm::runtime
