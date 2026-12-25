#include "core/builtins_runtime_hot.h"
#include "core/builtins_runtime_hot_internal.h"
#include "core/builtins.h"
#include "core/class_linker.h"
#include "core/interpreter.h"
#include "core/intrinsic.h"
#include "core/object_access.h"
#include "core/vm_types.h"
#include "core/builtins_api/unsafe.h"

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace nestvm::runtime {
namespace {

using hot_internal::AddSyntheticVirtualMethod;
using hot_internal::BindMethod;
using hot_internal::CachedByteArrayClass;
using hot_internal::IntArrayData;
using hot_internal::ThrowNpe;

// ---- java.util.HashMap / ConcurrentHashMap / HashSet 查找热路径 ----
// 这些容器在 runtime-lib 中是 Java 解释实现（CHM 只是 synchronized 包装
// HashMap），每次 get 都要经过 hashOf/spread/findNode/equal 多层解释调用。
// 这里按原字段布局与语义做等价 native 查找；字符串键走内容哈希/比较快路径，
// 其他键仍通过虚调用执行其 hashCode()/equals()，保持原语义。
struct NodeShape {
  VClass* klass = nullptr;
  VField* hash = nullptr;
  VField* key = nullptr;
  VField* value = nullptr;
  VField* next = nullptr;
};

const NodeShape* NodeShapeFor(VClass* klass) {
  static thread_local NodeShape cache[4];
  static size_t cursor = 0;
  for (auto& entry : cache) {
    if (entry.klass == klass) return &entry;
  }
  VField* hash = object_access::FindInstanceFieldLit(klass, "hash");
  VField* key = object_access::FindInstanceFieldLit(klass, "key");
  VField* value = object_access::FindInstanceFieldLit(klass, "value");
  VField* next = object_access::FindInstanceFieldLit(klass, "next");
  if (hash == nullptr || key == nullptr || value == nullptr || next == nullptr) return nullptr;
  NodeShape& slot = cache[cursor++ % 4];
  slot.klass = klass;
  slot.hash = hash;
  slot.key = key;
  slot.value = value;
  slot.next = next;
  return &slot;
}

struct MapShape {
  VClass* klass = nullptr;
  VField* table = nullptr;
};

const MapShape* MapShapeFor(VClass* klass) {
  static thread_local MapShape cache[8];
  static size_t cursor = 0;
  for (auto& entry : cache) {
    if (entry.klass == klass) return &entry;
  }
  VField* table = object_access::FindInstanceFieldLit(klass, "table");
  MapShape& slot = cache[cursor++ % 8];
  slot.klass = klass;
  slot.table = table;
  return &slot;
}

struct MapHolderShape {
  VClass* klass = nullptr;
  VField* map = nullptr;
};

const MapHolderShape* MapHolderShapeFor(VClass* klass) {
  static thread_local MapHolderShape cache[4];
  static size_t cursor = 0;
  for (auto& entry : cache) {
    if (entry.klass == klass) return &entry;
  }
  VField* map = object_access::FindInstanceFieldLit(klass, "map");
  MapHolderShape& slot = cache[cursor++ % 4];
  slot.klass = klass;
  slot.map = map;
  return &slot;
}

// FindClass 每次要拿类表读锁并做哈希查找；Map 查找每个键都判定 String
// 时缓存当前 ClassLinker 的 String 类指针，避免锁竞争。
VClass* CachedStringClass(VMState& state) {
  static thread_local ClassLinker* cached_linker = nullptr;
  static thread_local VClass* cached_klass = nullptr;
  if (state.linker != cached_linker) {
    cached_linker = state.linker;
    cached_klass = state.linker != nullptr
                       ? state.linker->FindClass("Ljava/lang/String;")
                       : nullptr;
  }
  return cached_klass;
}

inline bool StringContentEquals(VString* a, VString* b) {
  return a->length == b->length &&
         std::memcmp(a->chars(), b->chars(),
                     static_cast<size_t>(a->length) * sizeof(char16_t)) == 0;
}

inline int32_t StringJavaHash(VString* s) {
  uint32_t h = 0;
  const uint16_t* chars = s->chars();
  for (int32_t i = 0; i < s->length; i++) h = h * 31u + chars[i];
  return static_cast<int32_t>(h);
}

enum class MapLookupResult { kNotFound, kFound, kException };

// 在 HashMap 的 table/Node 布局上查找键；返回 node.value（可能为 null）。
// out_found 区分“节点存在但值为 null”和“键不存在”。
MapLookupResult HashMapLookupNode(VMState& state, VObject* map, VObject* key,
                                  ObjHeader** out_value, bool* out_found) {
  *out_value = nullptr;
  *out_found = false;
  const MapShape* shape = MapShapeFor(map->klass);
  if (shape == nullptr || shape->table == nullptr) return MapLookupResult::kNotFound;
  VArray* tab = reinterpret_cast<VArray*>(object_access::GetRefField(map, shape->table->offset));
  if (tab == nullptr || tab->length <= 0) return MapLookupResult::kNotFound;

  int32_t hash = 0;
  if (key != nullptr) {
    VClass* string_klass = CachedStringClass(state);
    if (string_klass != nullptr && key->klass == string_klass) {
      hash = StringJavaHash(reinterpret_cast<VString*>(key));
    } else {
      Value out{};
      Value no_args{};
      if (!CallVirtual(state, key, "hashCode", {}, "I", &no_args, 0, &out)) {
        return MapLookupResult::kException;
      }
      hash = out.i;
    }
  }
  const int32_t spread = hash ^ static_cast<int32_t>(static_cast<uint32_t>(hash) >> 16);
  ObjHeader* head = object_access::GetArrRef(tab, spread & (tab->length - 1));
  const NodeShape* node_shape = nullptr;
  VObject* node = reinterpret_cast<VObject*>(head);
  while (node != nullptr) {
    if (node_shape == nullptr) {
      node_shape = NodeShapeFor(node->klass);
      if (node_shape == nullptr) return MapLookupResult::kNotFound;
    }
    const int32_t node_hash = object_access::GetIField(node, node_shape->hash->offset);
    if (node_hash == spread) {
      VObject* node_key = reinterpret_cast<VObject*>(
          object_access::GetRefField(node, node_shape->key->offset));
      bool equal = false;
      if (node_key == key) {
        equal = true;
      } else if (node_key == nullptr) {
        equal = false;
      } else if (key == nullptr) {
        // 保留对象自定义 equals(null) 的语义（String.equals(null) 恒 false）。
        VClass* string_klass = CachedStringClass(state);
        if (string_klass != nullptr && node_key->klass == string_klass) {
          equal = false;
        } else {
          Value arg{};
          arg.ref = nullptr;
          Value out{};
          std::vector<std::string> params = {"Ljava/lang/Object;"};
          if (!CallVirtual(state, node_key, "equals", params, "Z", &arg, 1, &out)) {
            return MapLookupResult::kException;
          }
          equal = out.i != 0;
        }
      } else {
        VClass* string_klass = CachedStringClass(state);
        if (string_klass != nullptr && node_key->klass == string_klass &&
            key->klass == string_klass) {
          equal = StringContentEquals(reinterpret_cast<VString*>(node_key),
                                      reinterpret_cast<VString*>(key));
        } else {
          Value arg{};
          arg.ref = reinterpret_cast<ObjHeader*>(key);
          Value out{};
          std::vector<std::string> params = {"Ljava/lang/Object;"};
          if (!CallVirtual(state, node_key, "equals", params, "Z", &arg, 1, &out)) {
            return MapLookupResult::kException;
          }
          equal = out.i != 0;
        }
      }
      if (equal) {
        *out_found = true;
        *out_value = object_access::GetRefField(node, node_shape->value->offset);
        return MapLookupResult::kFound;
      }
    }
    node = reinterpret_cast<VObject*>(
        object_access::GetRefField(node, node_shape->next->offset));
  }
  return MapLookupResult::kNotFound;
}

Value HashMapGet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  if (ok != nullptr) *ok = true;
  if (self == nullptr) return Value{};
  VObject* key = (n >= 1) ? reinterpret_cast<VObject*>(args[0].ref) : nullptr;
  ObjHeader* value = nullptr;
  bool found = false;
  const MapLookupResult status = HashMapLookupNode(state, self, key, &value, &found);
  if (status == MapLookupResult::kException) {
    if (ok != nullptr) *ok = false;
    return Value{};
  }
  Value r{};
  r.ref = found ? value : nullptr;
  return r;
}

Value HashMapContainsKey(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  if (ok != nullptr) *ok = true;
  if (self == nullptr) return Value{};
  VObject* key = (n >= 1) ? reinterpret_cast<VObject*>(args[0].ref) : nullptr;
  ObjHeader* value = nullptr;
  bool found = false;
  const MapLookupResult status = HashMapLookupNode(state, self, key, &value, &found);
  if (status == MapLookupResult::kException) {
    if (ok != nullptr) *ok = false;
    return Value{};
  }
  Value r{};
  r.i = found ? 1 : 0;
  return r;
}

Value HashMapGetOrDefault(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  if (ok != nullptr) *ok = true;
  if (self == nullptr) return Value{};
  VObject* key = (n >= 1) ? reinterpret_cast<VObject*>(args[0].ref) : nullptr;
  ObjHeader* value = nullptr;
  bool found = false;
  const MapLookupResult status = HashMapLookupNode(state, self, key, &value, &found);
  if (status == MapLookupResult::kException) {
    if (ok != nullptr) *ok = false;
    return Value{};
  }
  if (found) {
    Value r{};
    r.ref = value;
    return r;
  }
  return n >= 2 ? args[1] : Value{};
}

Value ConcurrentHashMapGet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  if (ok != nullptr) *ok = true;
  if (self == nullptr) return Value{};
  VObject* key = (n >= 1) ? reinterpret_cast<VObject*>(args[0].ref) : nullptr;
  if (key == nullptr) return Value{};
  const MapHolderShape* holder = MapHolderShapeFor(self->klass);
  if (holder == nullptr || holder->map == nullptr) return Value{};
  VObject* inner = reinterpret_cast<VObject*>(
      object_access::GetRefField(self, holder->map->offset));
  if (inner == nullptr) return Value{};
  ObjHeader* value = nullptr;
  bool found = false;
  const MapLookupResult status = HashMapLookupNode(state, inner, key, &value, &found);
  if (status == MapLookupResult::kException) {
    if (ok != nullptr) *ok = false;
    return Value{};
  }
  Value r{};
  r.ref = found ? value : nullptr;
  return r;
}

Value ConcurrentHashMapContainsKey(VMState& state, VObject* self, const Value* args,
                                   size_t n, bool* ok) {
  if (ok != nullptr) *ok = true;
  if (self == nullptr) return Value{};
  VObject* key = (n >= 1) ? reinterpret_cast<VObject*>(args[0].ref) : nullptr;
  if (key == nullptr) return Value{};
  const MapHolderShape* holder = MapHolderShapeFor(self->klass);
  if (holder == nullptr || holder->map == nullptr) return Value{};
  VObject* inner = reinterpret_cast<VObject*>(
      object_access::GetRefField(self, holder->map->offset));
  if (inner == nullptr) return Value{};
  ObjHeader* value = nullptr;
  bool found = false;
  const MapLookupResult status = HashMapLookupNode(state, inner, key, &value, &found);
  if (status == MapLookupResult::kException) {
    if (ok != nullptr) *ok = false;
    return Value{};
  }
  Value r{};
  r.i = found ? 1 : 0;
  return r;
}

Value ConcurrentHashMapGetOrDefault(VMState& state, VObject* self, const Value* args,
                                    size_t n, bool* ok) {
  if (ok != nullptr) *ok = true;
  if (self == nullptr) return Value{};
  VObject* key = (n >= 1) ? reinterpret_cast<VObject*>(args[0].ref) : nullptr;
  if (key == nullptr) {
    return n >= 2 ? args[1] : Value{};
  }
  const MapHolderShape* holder = MapHolderShapeFor(self->klass);
  if (holder == nullptr || holder->map == nullptr) return n >= 2 ? args[1] : Value{};
  VObject* inner = reinterpret_cast<VObject*>(
      object_access::GetRefField(self, holder->map->offset));
  if (inner == nullptr) return n >= 2 ? args[1] : Value{};
  ObjHeader* value = nullptr;
  bool found = false;
  const MapLookupResult status = HashMapLookupNode(state, inner, key, &value, &found);
  if (status == MapLookupResult::kException) {
    if (ok != nullptr) *ok = false;
    return Value{};
  }
  if (!found || value == nullptr) {
    return n >= 2 ? args[1] : Value{};
  }
  Value r{};
  r.ref = value;
  return r;
}

Value HashSetContains(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  if (ok != nullptr) *ok = true;
  if (self == nullptr) return Value{};
  VObject* key = (n >= 1) ? reinterpret_cast<VObject*>(args[0].ref) : nullptr;
  const MapHolderShape* holder = MapHolderShapeFor(self->klass);
  if (holder == nullptr || holder->map == nullptr) return Value{};
  VObject* inner = reinterpret_cast<VObject*>(
      object_access::GetRefField(self, holder->map->offset));
  if (inner == nullptr) return Value{};
  ObjHeader* value = nullptr;
  bool found = false;
  const MapLookupResult status = HashMapLookupNode(state, inner, key, &value, &found);
  if (status == MapLookupResult::kException) {
    if (ok != nullptr) *ok = false;
    return Value{};
  }
  Value r{};
  r.i = found ? 1 : 0;
  return r;
}


// ---- java.util.concurrent.CopyOnWriteArrayList size/isEmpty ----
// size()/isEmpty() 在遍历/观察者派发中每帧被频繁调用，原先要经过
// getArray()/size() 两层解释方法；直接读取 volatile array 字段长度。
struct CowShape {
  VClass* klass = nullptr;
  VField* array = nullptr;
};

const CowShape* CowShapeFor(VClass* klass) {
  static thread_local CowShape cache[4];
  static size_t cursor = 0;
  for (auto& entry : cache) {
    if (entry.klass == klass) return &entry;
  }
  VField* array = object_access::FindInstanceFieldLit(klass, "array");
  if (array == nullptr) return nullptr;
  CowShape& slot = cache[cursor++ % 4];
  slot.klass = klass;
  slot.array = array;
  return &slot;
}

Value CowSize(VMState& state, VObject* self, const Value*, size_t, bool* ok) {
  if (ok != nullptr) *ok = true;
  if (self == nullptr) return Value{};
  const CowShape* shape = CowShapeFor(self->klass);
  VArray* arr = (shape != nullptr && shape->array != nullptr)
                    ? reinterpret_cast<VArray*>(
                          object_access::GetRefField(self, shape->array->offset))
                    : nullptr;
  if (arr == nullptr) {
    ThrowNpe(state, "array == null");
    if (ok != nullptr) *ok = false;
    return Value{};
  }
  Value r{};
  r.i = arr->length;
  return r;
}

Value CowIsEmpty(VMState& state, VObject* self, const Value*, size_t, bool* ok) {
  Value r = CowSize(state, self, nullptr, 0, ok);
  if (ok != nullptr && !*ok) return r;
  r.i = r.i == 0 ? 1 : 0;
  return r;
}

}  // namespace

bool BindRuntimeCollectionIntrinsics(VClass* klass, const std::string& desc) {
  if (desc == "Ljava/util/HashMap;") {
    BindMethod(klass, "get", {"Ljava/lang/Object;"}, "Ljava/lang/Object;", HashMapGet);
    BindMethod(klass, "containsKey", {"Ljava/lang/Object;"}, "Z", HashMapContainsKey);
    BindMethod(klass, "getOrDefault", {"Ljava/lang/Object;", "Ljava/lang/Object;"},
               "Ljava/lang/Object;", HashMapGetOrDefault);
    return true;
  }
  if (desc == "Ljava/util/concurrent/ConcurrentHashMap;") {
    BindMethod(klass, "get", {"Ljava/lang/Object;"}, "Ljava/lang/Object;", ConcurrentHashMapGet);
    BindMethod(klass, "containsKey", {"Ljava/lang/Object;"}, "Z", ConcurrentHashMapContainsKey);
    BindMethod(klass, "getOrDefault", {"Ljava/lang/Object;", "Ljava/lang/Object;"},
               "Ljava/lang/Object;", ConcurrentHashMapGetOrDefault);
    return true;
  }
  if (desc == "Ljava/util/HashSet;") {
    BindMethod(klass, "contains", {"Ljava/lang/Object;"}, "Z", HashSetContains);
    return true;
  }
  if (desc == "Ljava/util/concurrent/CopyOnWriteArrayList;") {
    BindMethod(klass, "size", {}, "I", CowSize);
    BindMethod(klass, "isEmpty", {}, "Z", CowIsEmpty);
    return true;
  }
  return false;
}
}  // namespace nestvm::runtime
