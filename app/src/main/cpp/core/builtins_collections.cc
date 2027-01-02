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
  VField* before = nullptr;
  VField* after = nullptr;
};

const NodeShape* NodeShapeFor(VClass* klass) {
  static thread_local NodeShape cache[8];
  static size_t cursor = 0;
  for (auto& entry : cache) {
    if (entry.klass == klass) return &entry;
  }
  VField* hash = object_access::FindInstanceFieldLit(klass, "hash");
  VField* key = object_access::FindInstanceFieldLit(klass, "key");
  VField* value = object_access::FindInstanceFieldLit(klass, "value");
  VField* next = object_access::FindInstanceFieldLit(klass, "next");
  VField* before = object_access::FindInstanceFieldLit(klass, "before");
  VField* after = object_access::FindInstanceFieldLit(klass, "after");
  if (hash == nullptr || key == nullptr || value == nullptr || next == nullptr) return nullptr;
  NodeShape& slot = cache[cursor++ % 8];
  slot.klass = klass;
  slot.hash = hash;
  slot.key = key;
  slot.value = value;
  slot.next = next;
  slot.before = before;
  slot.after = after;
  return &slot;
}

struct MapShape {
  VClass* klass = nullptr;
  VField* table = nullptr;
  VField* head = nullptr;
  VField* tail = nullptr;
  VField* size = nullptr;
  VField* threshold = nullptr;
  VField* loadFactor = nullptr;
};

const MapShape* MapShapeFor(VClass* klass) {
  static thread_local MapShape cache[8];
  static size_t cursor = 0;
  for (auto& entry : cache) {
    if (entry.klass == klass) return &entry;
  }
  VField* table = object_access::FindInstanceFieldLit(klass, "table");
  VField* head = object_access::FindInstanceFieldLit(klass, "head");
  VField* tail = object_access::FindInstanceFieldLit(klass, "tail");
  VField* size = object_access::FindInstanceFieldLit(klass, "size");
  VField* threshold = object_access::FindInstanceFieldLit(klass, "threshold");
  VField* loadFactor = object_access::FindInstanceFieldLit(klass, "loadFactor");
  MapShape& slot = cache[cursor++ % 8];
  slot.klass = klass;
  slot.table = table;
  slot.head = head;
  slot.tail = tail;
  slot.size = size;
  slot.threshold = threshold;
  slot.loadFactor = loadFactor;
  return &slot;
}

struct MapHolderShape {
  VClass* klass = nullptr;
  VField* map = nullptr;
};

const MapHolderShape* MapHolderShapeFor(VClass* klass) {
  static thread_local MapHolderShape cache[16];
  static size_t cursor = 0;
  for (auto& entry : cache) {
    if (entry.klass == klass) return &entry;
  }
  VField* map = object_access::FindInstanceFieldLit(klass, "map");
  MapHolderShape& slot = cache[cursor++ % 16];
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

// HashMap.put 原生快路径（key 哈希/相等保持原语义；扩容走 guest rehash）。
bool HashMapKeyHash(VMState& state, VObject* key, int32_t* out_hash, bool* ok) {
  if (key == nullptr) {
    *out_hash = 0;
    return true;
  }
  int32_t hash = 0;
  VClass* string_klass = CachedStringClass(state);
  if (string_klass != nullptr && key->klass == string_klass) {
    hash = StringJavaHash(reinterpret_cast<VString*>(key));
  } else {
    Value out{};
    Value no_args{};
    std::vector<std::string> params = {};
    if (!CallVirtual(state, key, "hashCode", {}, "I", &no_args, 0, &out)) {
      if (ok != nullptr) *ok = false;
      return false;
    }
    hash = out.i;
  }
  *out_hash = hash ^ static_cast<int32_t>(static_cast<uint32_t>(hash) >> 16);
  return true;
}

bool HashMapKeysEqual(VMState& state, VObject* a, VObject* b, bool* out_equal, bool* ok) {
  if (a == b) {
    *out_equal = true;
    return true;
  }
  if (a == nullptr || b == nullptr) {
    if (a == nullptr) {
      *out_equal = false;
      return true;
    }
    VClass* string_klass = CachedStringClass(state);
    if (string_klass != nullptr && a->klass == string_klass) {
      *out_equal = false;
      return true;
    }
    Value arg{};
    arg.ref = nullptr;
    Value out{};
    std::vector<std::string> params = {"Ljava/lang/Object;"};
    if (!CallVirtual(state, a, "equals", params, "Z", &arg, 1, &out)) {
      if (ok != nullptr) *ok = false;
      return false;
    }
    *out_equal = out.i != 0;
    return true;
  }
  VClass* string_klass = CachedStringClass(state);
  if (string_klass != nullptr && a->klass == string_klass && b->klass == string_klass) {
    *out_equal = StringContentEquals(reinterpret_cast<VString*>(a), reinterpret_cast<VString*>(b));
    return true;
  }
  Value arg{};
  arg.ref = reinterpret_cast<ObjHeader*>(b);
  Value out{};
  std::vector<std::string> params = {"Ljava/lang/Object;"};
  if (!CallVirtual(state, a, "equals", params, "Z", &arg, 1, &out)) {
    if (ok != nullptr) *ok = false;
    return false;
  }
  *out_equal = out.i != 0;
  return true;
}

bool HashMapCallRehash(VMState& state, VObject* self, bool* ok) {
  VMethod* rehash = nullptr;
  for (VClass* k = self->klass; k != nullptr && rehash == nullptr; k = k->super_class) {
    for (VMethod& m : k->direct_methods) {
      if (m.name == "rehash" && m.param_types.empty()) {
        rehash = &m;
        break;
      }
    }
  }
  if (rehash == nullptr) {
    state.ThrowNew("Ljava/lang/InternalError;", "HashMap.rehash missing");
    if (ok != nullptr) *ok = false;
    return false;
  }
  Value arg{};
  arg.ref = reinterpret_cast<ObjHeader*>(self);
  Value out{};
  return InvokeMethod(state, rehash, &arg, 1, &out);
}

inline int32_t HashMapTableSizeFor(int32_t cap) {
  uint32_t n = static_cast<uint32_t>(cap - 1);
  n |= n >> 1;
  n |= n >> 2;
  n |= n >> 4;
  n |= n >> 8;
  n |= n >> 16;
  if (static_cast<int32_t>(n) < 0) return 1;
  if (n >= (1u << 30)) return 1u << 30;
  return static_cast<int32_t>(n + 1);
}

VClass* CachedHashMapNodeArrayClass(VMState& state) {
  static thread_local ClassLinker* cached_linker = nullptr;
  static thread_local VClass* cached_klass = nullptr;
  if (state.linker != cached_linker) {
    cached_linker = state.linker;
    cached_klass = state.linker != nullptr
                       ? state.linker->FindClass("[Ljava/util/HashMap$Node;")
                       : nullptr;
  }
  return cached_klass;
}

// 懒分配 HashMap 的 Node[] 桶表（AOSP/OpenJDK 语义）。threshold 在首次
// 分配前保存初始桶数；分配后改为 length * loadFactor。
bool HashMapEnsureTable(VMState& state, VObject* self, const MapShape* shape, bool* ok) {
  VArray* tab = reinterpret_cast<VArray*>(
      object_access::GetRefField(self, shape->table->offset));
  if (tab != nullptr) return true;
  int32_t cap = object_access::GetIField(self, shape->threshold->offset);
  if (cap < 1) cap = 16;
  VClass* arr_cls = CachedHashMapNodeArrayClass(state);
  if (arr_cls == nullptr || state.linker == nullptr) {
    if (!HashMapCallRehash(state, self, ok)) return false;
    return true;
  }
  tab = state.linker->AllocArray(arr_cls, cap);
  if (tab == nullptr) {
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "HashMap table");
    if (ok != nullptr) *ok = false;
    return false;
  }
  object_access::SetRefField(self, shape->table->offset,
                             reinterpret_cast<ObjHeader*>(tab));
  float load_factor = 0.75f;
  if (shape->loadFactor != nullptr) {
    load_factor = object_access::GetFField(self, shape->loadFactor->offset);
  }
  int32_t threshold = static_cast<int32_t>(static_cast<float>(cap) * load_factor);
  if (threshold < 1) threshold = 1;
  object_access::SetIField(self, shape->threshold->offset, threshold);
  return true;
}

Value HashMapPut(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  if (ok != nullptr) *ok = true;
  if (self == nullptr) return Value{};
  VObject* key = n >= 1 ? reinterpret_cast<VObject*>(args[0].ref) : nullptr;
  ObjHeader* value = n >= 2 ? args[1].ref : nullptr;
  const MapShape* shape = MapShapeFor(self->klass);
  if (shape == nullptr || shape->table == nullptr || shape->size == nullptr ||
      shape->threshold == nullptr || shape->head == nullptr || shape->tail == nullptr) {
    state.ThrowNew("Ljava/lang/InternalError;", "HashMap layout");
    if (ok != nullptr) *ok = false;
    return Value{};
  }
  if (!HashMapEnsureTable(state, self, shape, ok)) return Value{};
  int32_t hash = 0;
  if (!HashMapKeyHash(state, key, &hash, ok)) return Value{};
  VArray* tab = reinterpret_cast<VArray*>(object_access::GetRefField(self, shape->table->offset));
  if (tab == nullptr || tab->length <= 0) {
    state.ThrowNew("Ljava/lang/InternalError;", "HashMap table");
    if (ok != nullptr) *ok = false;
    return Value{};
  }
  ObjHeader* head = object_access::GetArrRef(tab, hash & (tab->length - 1));
  VObject* node = reinterpret_cast<VObject*>(head);
  const NodeShape* node_shape = nullptr;
  while (node != nullptr) {
    if (node_shape == nullptr) node_shape = NodeShapeFor(node->klass);
    if (node_shape == nullptr) {
      state.ThrowNew("Ljava/lang/InternalError;", "HashMap.Node layout");
      if (ok != nullptr) *ok = false;
      return Value{};
    }
    const int32_t node_hash = object_access::GetIField(node, node_shape->hash->offset);
    if (node_hash == hash) {
      VObject* node_key = reinterpret_cast<VObject*>(
          object_access::GetRefField(node, node_shape->key->offset));
      bool equal = false;
      if (!HashMapKeysEqual(state, node_key, key, &equal, ok)) return Value{};
      if (equal) {
        ObjHeader* previous = object_access::GetRefField(node, node_shape->value->offset);
        object_access::SetRefField(node, node_shape->value->offset, value);
        Value r{};
        r.ref = previous;
        return r;
      }
    }
    node = reinterpret_cast<VObject*>(
        object_access::GetRefField(node, node_shape->next->offset));
  }
  int32_t size = object_access::GetIField(self, shape->size->offset);
  const int32_t threshold = object_access::GetIField(self, shape->threshold->offset);
  if (size + 1 > threshold) {
    if (!HashMapCallRehash(state, self, ok)) return Value{};
    tab = reinterpret_cast<VArray*>(object_access::GetRefField(self, shape->table->offset));
    if (tab == nullptr || tab->length <= 0) {
      state.ThrowNew("Ljava/lang/InternalError;", "HashMap table after rehash");
      if (ok != nullptr) *ok = false;
      return Value{};
    }
  }
  VClass* node_cls = tab->klass != nullptr ? tab->klass->component_type : nullptr;
  if (node_cls == nullptr) {
    node_cls = state.linker != nullptr ? state.linker->FindClass("Ljava/util/HashMap$Node;") : nullptr;
  }
  if (node_cls == nullptr) {
    state.ThrowNew("Ljava/lang/InternalError;", "HashMap.Node class");
    if (ok != nullptr) *ok = false;
    return Value{};
  }
  node_shape = NodeShapeFor(node_cls);
  if (node_shape == nullptr || node_shape->before == nullptr || node_shape->after == nullptr) {
    state.ThrowNew("Ljava/lang/InternalError;", "HashMap.Node fields");
    if (ok != nullptr) *ok = false;
    return Value{};
  }
  VObject* fresh = state.linker->AllocObject(node_cls);
  if (fresh == nullptr) {
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "HashMap.Node");
    if (ok != nullptr) *ok = false;
    return Value{};
  }
  const uint32_t index = static_cast<uint32_t>(hash) & static_cast<uint32_t>(tab->length - 1);
  ObjHeader* bucket_head = object_access::GetArrRef(tab, static_cast<int32_t>(index));
  object_access::SetIField(fresh, node_shape->hash->offset, hash);
  object_access::SetRefField(fresh, node_shape->key->offset, reinterpret_cast<ObjHeader*>(key));
  object_access::SetRefField(fresh, node_shape->value->offset, value);
  object_access::SetRefField(fresh, node_shape->next->offset, nullptr);
  if (bucket_head == nullptr) {
    object_access::SetArrRef(tab, static_cast<int32_t>(index),
                             reinterpret_cast<ObjHeader*>(fresh));
  } else {
    // AOSP HashMap.putVal：桶内追加到链尾，保持同桶插入顺序。
    VObject* bucket_node = reinterpret_cast<VObject*>(bucket_head);
    const NodeShape* bucket_shape = nullptr;
    while (true) {
      if (bucket_shape == nullptr) bucket_shape = NodeShapeFor(bucket_node->klass);
      if (bucket_shape == nullptr || bucket_shape->next == nullptr) break;
      ObjHeader* bucket_next = object_access::GetRefField(
          bucket_node, bucket_shape->next->offset);
      if (bucket_next == nullptr) {
        object_access::SetRefField(bucket_node, bucket_shape->next->offset,
                                   reinterpret_cast<ObjHeader*>(fresh));
        break;
      }
      bucket_node = reinterpret_cast<VObject*>(bucket_next);
    }
  }
  // appendOrder
  VObject* tail = reinterpret_cast<VObject*>(
      object_access::GetRefField(self, shape->tail->offset));
  if (tail == nullptr) {
    object_access::SetRefField(self, shape->head->offset, reinterpret_cast<ObjHeader*>(fresh));
    object_access::SetRefField(self, shape->tail->offset, reinterpret_cast<ObjHeader*>(fresh));
  } else {
    object_access::SetRefField(tail, node_shape->after->offset,
                               reinterpret_cast<ObjHeader*>(fresh));
    object_access::SetRefField(fresh, node_shape->before->offset,
                               reinterpret_cast<ObjHeader*>(tail));
    object_access::SetRefField(self, shape->tail->offset, reinterpret_cast<ObjHeader*>(fresh));
  }
  object_access::SetIField(self, shape->size->offset, size + 1);
  return Value{};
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

namespace hot_internal {
bool HashMapPutRef(VMState& state, ObjHeader* map, ObjHeader* key, ObjHeader* value) {
  if (map == nullptr) return false;
  Value args[2] = {};
  args[0].ref = key;
  args[1].ref = value;
  bool ok = false;
  HashMapPut(state, reinterpret_cast<VObject*>(map), args, 2, &ok);
  return ok && !state.HasPendingException();
}
}  // namespace hot_internal

// ---- java.util.ArrayList 热路径（indexOfRange/indexOf/contains） ----
struct ArrayListShape {
  VClass* klass = nullptr;
  VField* elementData = nullptr;
  VField* size = nullptr;
  VField* modCount = nullptr;
};

const ArrayListShape* ArrayListShapeFor(VClass* klass) {
  static thread_local ArrayListShape cache[4];
  static size_t cursor = 0;
  for (auto& entry : cache) {
    if (entry.klass == klass) return &entry;
  }
  VField* data = object_access::FindInstanceFieldLit(klass, "elementData");
  VField* size = object_access::FindInstanceFieldLit(klass, "size");
  VField* modCount = object_access::FindInstanceFieldLit(klass, "modCount");
  if (data == nullptr || size == nullptr) return nullptr;
  ArrayListShape& slot = cache[cursor++ % 4];
  slot.klass = klass;
  slot.elementData = data;
  slot.size = size;
  slot.modCount = modCount;
  return &slot;
}

// HashMap / LinkedHashMap 构造器 native 快路径：只初始化标量字段，桶表
// 在首次 put 时懒分配（AOSP HashMap 语义）。
bool HashMapInitCommon(VMState& state, VObject* self, int32_t capacity,
                       float load_factor, bool* ok) {
  if (capacity < 0 || load_factor <= 0.0f || load_factor != load_factor) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "HashMap capacity/loadFactor");
    if (ok != nullptr) *ok = false;
    return false;
  }
  const MapShape* shape = MapShapeFor(self->klass);
  if (shape == nullptr || shape->table == nullptr || shape->head == nullptr ||
      shape->tail == nullptr || shape->size == nullptr || shape->threshold == nullptr ||
      shape->loadFactor == nullptr) {
    state.ThrowNew("Ljava/lang/InternalError;", "HashMap layout");
    if (ok != nullptr) *ok = false;
    return false;
  }
  object_access::SetRefField(self, shape->table->offset, nullptr);
  object_access::SetRefField(self, shape->head->offset, nullptr);
  object_access::SetRefField(self, shape->tail->offset, nullptr);
  object_access::SetIField(self, shape->size->offset, 0);
  int32_t initial = HashMapTableSizeFor(capacity < 1 ? 1 : capacity);
  object_access::SetIField(self, shape->threshold->offset, initial);
  object_access::SetFField(self, shape->loadFactor->offset, load_factor);
  return true;
}

Value HashMapInitDefault(VMState& state, VObject* self, const Value*, size_t, bool* ok) {
  HashMapInitCommon(state, self, 16, 0.75f, ok);
  return Value{};
}

Value HashMapInitCapacity(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  int32_t capacity = n >= 1 ? args[0].i : 16;
  HashMapInitCommon(state, self, capacity, 0.75f, ok);
  return Value{};
}

Value HashMapInitCapacityFactor(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  int32_t capacity = n >= 1 ? args[0].i : 16;
  float load_factor = n >= 2 ? args[1].f : 0.75f;
  HashMapInitCommon(state, self, capacity, load_factor, ok);
  return Value{};
}

Value LinkedHashMapInitAccessOrder(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  int32_t capacity = n >= 1 ? args[0].i : 16;
  float load_factor = n >= 2 ? args[1].f : 0.75f;
  HashMapInitCommon(state, self, capacity, load_factor, ok);
  return Value{};
}

// ArrayList 构造器 native 快路径：空数组复用类静态 EMPTY_* 实例，避免逐字符
// 解释执行 super/字段检查；非空容量直接分配 Object[]。
VObject* ArrayListStaticEmptyArray(VMState& state, VClass* klass, const char* field_name) {
  VField* sf = object_access::FindStaticField(klass, field_name);
  if (sf != nullptr && sf->declaring != nullptr &&
      sf->offset < sf->declaring->static_storage.size()) {
    return reinterpret_cast<VObject*>(sf->declaring->static_storage[sf->offset].ref);
  }
  return nullptr;
}

VArray* NewObjectArray(VMState& state, int32_t length) {
  if (state.linker == nullptr || length < 0) return nullptr;
  static thread_local ClassLinker* cached_linker = nullptr;
  static thread_local VClass* cached_klass = nullptr;
  if (state.linker != cached_linker) {
    cached_linker = state.linker;
    cached_klass = state.linker->FindClass("[Ljava/lang/Object;");
  }
  if (cached_klass == nullptr) return nullptr;
  return state.linker->AllocArray(cached_klass, length);
}

bool ArrayListInitCommon(VMState& state, VObject* self, int32_t capacity, bool* ok) {
  const ArrayListShape* shape = ArrayListShapeFor(self->klass);
  if (shape == nullptr) {
    state.ThrowNew("Ljava/lang/InternalError;", "ArrayList layout");
    if (ok != nullptr) *ok = false;
    return false;
  }
  VObject* data = nullptr;
  if (capacity < 0) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "Illegal Capacity");
    if (ok != nullptr) *ok = false;
    return false;
  } else if (capacity == 0) {
    data = ArrayListStaticEmptyArray(state, self->klass, "EMPTY_ELEMENTDATA");
    if (data == nullptr) data = reinterpret_cast<VObject*>(NewObjectArray(state, 0));
  } else {
    data = reinterpret_cast<VObject*>(NewObjectArray(state, capacity));
  }
  if (data == nullptr) {
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "ArrayList elementData");
    if (ok != nullptr) *ok = false;
    return false;
  }
  object_access::SetRefField(self, shape->elementData->offset,
                             reinterpret_cast<ObjHeader*>(data));
  object_access::SetIField(self, shape->size->offset, 0);
  if (shape->modCount != nullptr) object_access::SetIField(self, shape->modCount->offset, 0);
  return true;
}

Value ArrayListInitDefault(VMState& state, VObject* self, const Value*, size_t, bool* ok) {
  const ArrayListShape* shape = ArrayListShapeFor(self->klass);
  if (shape == nullptr) {
    state.ThrowNew("Ljava/lang/InternalError;", "ArrayList layout");
    if (ok != nullptr) *ok = false;
    return Value{};
  }
  VObject* data = ArrayListStaticEmptyArray(state, self->klass,
                                            "DEFAULTCAPACITY_EMPTY_ELEMENTDATA");
  if (data == nullptr) data = ArrayListStaticEmptyArray(state, self->klass, "EMPTY_ELEMENTDATA");
  if (data == nullptr) data = reinterpret_cast<VObject*>(NewObjectArray(state, 0));
  if (data == nullptr) {
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "ArrayList elementData");
    if (ok != nullptr) *ok = false;
    return Value{};
  }
  object_access::SetRefField(self, shape->elementData->offset,
                             reinterpret_cast<ObjHeader*>(data));
  object_access::SetIField(self, shape->size->offset, 0);
  if (shape->modCount != nullptr) object_access::SetIField(self, shape->modCount->offset, 0);
  return Value{};
}

Value ArrayListInitCapacity(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  int32_t capacity = n >= 1 ? args[0].i : 0;
  ArrayListInitCommon(state, self, capacity, ok);
  return Value{};
}

// 与 ArrayList.indexOfRange 同语义：o.equals(es[i])，null 元素用引用比较。
int32_t ArrayListIndexRange(VMState& state, VObject* self, VObject* target,
                            int32_t start, int32_t end, bool* ok) {
  const ArrayListShape* shape = ArrayListShapeFor(self->klass);
  if (shape == nullptr) { *ok = false; return -1; }
  const int32_t size = object_access::GetIField(self, shape->size->offset);
  if (start < 0) start = 0;
  if (end > size) end = size;
  if (start >= end) return -1;
  VArray* es = reinterpret_cast<VArray*>(
      object_access::GetRefField(self, shape->elementData->offset));
  if (es == nullptr) { *ok = false; return -1; }
  VClass* str_cls = CachedStringClass(state);
  for (int32_t i = start; i < end; ++i) {
    VObject* elem = reinterpret_cast<VObject*>(object_access::GetArrRef(es, i));
    bool equal = false;
    if (target == nullptr) {
      equal = elem == nullptr;
    } else if (elem == nullptr) {
      equal = false;
    } else if (str_cls != nullptr && target->klass == str_cls && elem->klass == str_cls) {
      equal = StringContentEquals(reinterpret_cast<VString*>(target),
                                  reinterpret_cast<VString*>(elem));
    } else {
      Value arg{};
      arg.ref = reinterpret_cast<ObjHeader*>(elem);
      Value out{};
      std::vector<std::string> params = {"Ljava/lang/Object;"};
      if (!CallVirtual(state, target, "equals", params, "Z", &arg, 1, &out)) {
        *ok = false;
        return -1;
      }
      equal = out.i != 0;
    }
    if (equal) return i;
  }
  return -1;
}

Value ArrayListIndexOfRange(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  if (n < 3) { *ok = false; return Value{}; }
  VObject* target = reinterpret_cast<VObject*>(args[0].ref);
  Value r{};
  r.i = ArrayListIndexRange(state, self, target, args[1].i, args[2].i, ok);
  return r;
}

Value ArrayListIndexOf(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  if (n < 1) { *ok = false; return Value{}; }
  VObject* target = reinterpret_cast<VObject*>(args[0].ref);
  Value r{};
  r.i = ArrayListIndexRange(state, self, target, 0, 0x7fffffff, ok);
  return r;
}

Value ArrayListAdd(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  if (ok != nullptr) *ok = true;
  if (self == nullptr || n < 1) return Value{};
  const ArrayListShape* shape = ArrayListShapeFor(self->klass);
  if (shape == nullptr) {
    state.ThrowNew("Ljava/lang/InternalError;", "ArrayList layout");
    if (ok != nullptr) *ok = false;
    return Value{};
  }
  int32_t s = object_access::GetIField(self, shape->size->offset);
  VArray* es = reinterpret_cast<VArray*>(
      object_access::GetRefField(self, shape->elementData->offset));
  if (es == nullptr) {
    state.ThrowNew("Ljava/lang/InternalError;", "ArrayList.elementData null");
    if (ok != nullptr) *ok = false;
    return Value{};
  }
  if (s == es->length) {
    VMethod* grow = nullptr;
    for (VClass* k = self->klass; k != nullptr && grow == nullptr; k = k->super_class) {
      for (VMethod& m : k->direct_methods) {
        if (m.name == "grow" && m.param_types.empty()) {
          grow = &m;
          break;
        }
      }
    }
    if (grow == nullptr) {
      state.ThrowNew("Ljava/lang/InternalError;", "ArrayList.grow missing");
      if (ok != nullptr) *ok = false;
      return Value{};
    }
    Value self_arg{};
    self_arg.ref = reinterpret_cast<ObjHeader*>(self);
    Value ignored{};
    if (!InvokeMethod(state, grow, &self_arg, 1, &ignored)) {
      if (ok != nullptr) *ok = false;
      return Value{};
    }
    es = reinterpret_cast<VArray*>(
        object_access::GetRefField(self, shape->elementData->offset));
    if (es == nullptr || s >= es->length) {
      state.ThrowNew("Ljava/lang/InternalError;", "ArrayList.grow failed");
      if (ok != nullptr) *ok = false;
      return Value{};
    }
  }
  if (shape->modCount != nullptr) {
    const int32_t mc = object_access::GetIField(self, shape->modCount->offset);
    object_access::SetIField(self, shape->modCount->offset, mc + 1);
  }
  object_access::SetArrRef(es, s, args[0].ref);
  object_access::SetIField(self, shape->size->offset, s + 1);
  Value r{};
  r.i = 1;
  return r;
}

Value ArrayListContains(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  if (n < 1) { *ok = false; return Value{}; }
  VObject* target = reinterpret_cast<VObject*>(args[0].ref);
  Value r{};
  r.i = ArrayListIndexRange(state, self, target, 0, 0x7fffffff, ok) >= 0 ? 1 : 0;
  return r;
}


// ---- ArrayList 标量访问（size/isEmpty/get）----
Value ArrayListSize(VMState&, VObject* self, const Value*, size_t, bool* ok) {
  if (ok != nullptr) *ok = true;
  if (self == nullptr) return Value{};
  const ArrayListShape* shape = ArrayListShapeFor(self->klass);
  if (shape == nullptr) {
    if (ok != nullptr) *ok = false;
    return Value{};
  }
  Value r{};
  r.i = object_access::GetIField(self, shape->size->offset);
  return r;
}

Value ArrayListIsEmpty(VMState& state, VObject* self, const Value* a, size_t n, bool* ok) {
  Value r = ArrayListSize(state, self, a, n, ok);
  if (ok != nullptr && !*ok) return r;
  r.i = r.i == 0 ? 1 : 0;
  return r;
}

Value ArrayListGet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  if (ok != nullptr) *ok = true;
  if (self == nullptr || n < 1) {
    if (ok != nullptr) *ok = false;
    return Value{};
  }
  const ArrayListShape* shape = ArrayListShapeFor(self->klass);
  if (shape == nullptr) {
    if (ok != nullptr) *ok = false;
    return Value{};
  }
  const int32_t size = object_access::GetIField(self, shape->size->offset);
  const int32_t idx = args[0].i;
  if (idx < 0 || idx >= size) {
    state.ThrowNew("Ljava/lang/IndexOutOfBoundsException;",
                   "Index " + std::to_string(idx) + " out of bounds for length " +
                       std::to_string(size));
    if (ok != nullptr) *ok = false;
    return Value{};
  }
  VArray* es = reinterpret_cast<VArray*>(
      object_access::GetRefField(self, shape->elementData->offset));
  Value r{};
  if (es == nullptr) {
    // 对齐原实现：elementData 必然存在；异常时按 AIOOBE 处理。
    state.ThrowNew("Ljava/lang/ArrayIndexOutOfBoundsException;",
                   "Index " + std::to_string(idx) + " out of bounds for length " +
                       std::to_string(size));
    if (ok != nullptr) *ok = false;
    return Value{};
  }
  r.ref = object_access::GetArrRef(es, idx);
  return r;
}

// ---- HashMap 标量访问（size/isEmpty/节点 entry 访问）----
Value HashMapSize(VMState&, VObject* self, const Value*, size_t, bool* ok) {
  if (ok != nullptr) *ok = true;
  if (self == nullptr) return Value{};
  const MapShape* shape = MapShapeFor(self->klass);
  if (shape == nullptr || shape->size == nullptr) {
    if (ok != nullptr) *ok = false;
    return Value{};
  }
  Value r{};
  r.i = object_access::GetIField(self, shape->size->offset);
  return r;
}

Value HashMapIsEmpty(VMState& state, VObject* self, const Value* a, size_t n, bool* ok) {
  Value r = HashMapSize(state, self, a, n, ok);
  if (ok != nullptr && !*ok) return r;
  r.i = r.i == 0 ? 1 : 0;
  return r;
}

// HashMap 的非静态内部视图（KeySetView/ValuesView/EntrySetView）持有 this$0
// 指向外层 HashMap；与 HashSet / ConcurrentHashMap 的 map 字段区分。
struct HashMapViewShape {
  VClass* klass = nullptr;
  VField* outer = nullptr;
};
VField* HashMapViewOuterField(VClass* klass) {
  static thread_local HashMapViewShape cache[8];
  static size_t cursor = 0;
  if (klass == nullptr) return nullptr;
  for (auto& e : cache) {
    if (e.klass == klass) return e.outer;
  }
  VField* outer = object_access::FindInstanceFieldLit(klass, "this$0");
  if (outer == nullptr) return nullptr;
  HashMapViewShape& slot = cache[cursor++ % 8];
  slot.klass = klass;
  slot.outer = outer;
  return outer;
}

VObject* HashMapOfView(VObject* view) {
  if (view == nullptr || view->klass == nullptr) return nullptr;
  VField* outer = HashMapViewOuterField(view->klass);
  if (outer == nullptr) return nullptr;
  return reinterpret_cast<VObject*>(object_access::GetRefField(view, outer->offset));
}

Value HashMapViewSize(VMState&, VObject* self, const Value*, size_t, bool* ok) {
  if (ok != nullptr) *ok = true;
  if (self == nullptr) return Value{};
  VObject* map = HashMapOfView(self);
  if (map == nullptr) {
    if (ok != nullptr) *ok = false;
    return Value{};
  }
  const MapShape* shape = MapShapeFor(map->klass);
  if (shape == nullptr || shape->size == nullptr) {
    if (ok != nullptr) *ok = false;
    return Value{};
  }
  Value r{};
  r.i = object_access::GetIField(map, shape->size->offset);
  return r;
}

// HashMap$Node / HashMap$EntryImpl getKey/getValue
Value MapEntryField(VMState&, VObject* self, bool key, bool* ok) {
  if (ok != nullptr) *ok = true;
  if (self == nullptr || self->klass == nullptr) return Value{};
  const std::string& desc = self->klass->descriptor;
  VObject* node = self;
  if (desc == "Ljava/util/HashMap$EntryImpl;") {
    struct EntryShape { VClass* k; VField* node; };
    static thread_local EntryShape cache[4];
    static size_t cur = 0;
    VField* nf = nullptr;
    for (auto& e : cache) {
      if (e.k == self->klass) { nf = e.node; break; }
    }
    if (nf == nullptr) {
      nf = object_access::FindInstanceFieldLit(self->klass, "node");
      if (nf == nullptr) { if (ok) *ok = false; return Value{}; }
      cache[cur++ % 4] = EntryShape{self->klass, nf};
    }
    node = reinterpret_cast<VObject*>(object_access::GetRefField(self, nf->offset));
    if (node == nullptr) return Value{};
  }
  const NodeShape* ns = NodeShapeFor(node->klass);
  if (ns == nullptr) { if (ok) *ok = false; return Value{}; }
  VField* f = key ? ns->key : ns->value;
  Value r{};
  r.ref = f != nullptr ? object_access::GetRefField(node, f->offset) : nullptr;
  return r;
}

Value MapEntryGetKey(VMState& state, VObject* self, const Value*, size_t, bool* ok) {
  return MapEntryField(state, self, true, ok);
}
Value MapEntryGetValue(VMState& state, VObject* self, const Value*, size_t, bool* ok) {
  return MapEntryField(state, self, false, ok);
}

// ---- ArrayList$Itr / HashMap 匿名迭代器 / Collections$UnmodifiableCollection ----
struct ArrayListItrShape {
  VClass* klass = nullptr;
  VField* outer = nullptr;
  VField* cursor = nullptr;
  VField* last_ret = nullptr;
  VField* expected_mod = nullptr;
};

const ArrayListItrShape* ArrayListItrShapeFor(VClass* klass) {
  static thread_local ArrayListItrShape cache[4];
  static size_t cursor = 0;
  for (auto& e : cache) if (e.klass == klass) return &e;
  VField* outer = object_access::FindInstanceFieldLit(klass, "this$0");
  VField* cur = object_access::FindInstanceFieldLit(klass, "cursor");
  VField* last = object_access::FindInstanceFieldLit(klass, "lastRet");
  VField* mod = object_access::FindInstanceFieldLit(klass, "expectedModCount");
  if (outer == nullptr || cur == nullptr || last == nullptr || mod == nullptr) return nullptr;
  ArrayListItrShape& slot = cache[cursor++ % 4];
  slot = ArrayListItrShape{klass, outer, cur, last, mod};
  return &slot;
}

int32_t ArrayListItrHasNextValue(VObject* self, bool* ok) {
  if (self == nullptr || self->klass == nullptr) { if (ok) *ok = false; return 0; }
  const ArrayListItrShape* is = ArrayListItrShapeFor(self->klass);
  if (is == nullptr) { if (ok) *ok = false; return 0; }
  VObject* outer = reinterpret_cast<VObject*>(object_access::GetRefField(self, is->outer->offset));
  if (outer == nullptr || outer->klass == nullptr) { if (ok) *ok = false; return 0; }
  const ArrayListShape* as = ArrayListShapeFor(outer->klass);
  if (as == nullptr) { if (ok) *ok = false; return 0; }
  const int32_t size = object_access::GetIField(outer, as->size->offset);
  const int32_t cur = object_access::GetIField(self, is->cursor->offset);
  return cur != size ? 1 : 0;
}

Value ArrayListItrHasNext(VMState&, VObject* self, const Value*, size_t, bool* ok) {
  Value r{};
  r.i = ArrayListItrHasNextValue(self, ok);
  return r;
}

Value ArrayListItrNext(VMState& state, VObject* self, const Value*, size_t, bool* ok) {
  if (ok != nullptr) *ok = true;
  if (self == nullptr || self->klass == nullptr) { if (ok) *ok = false; return Value{}; }
  const ArrayListItrShape* is = ArrayListItrShapeFor(self->klass);
  if (is == nullptr) { if (ok) *ok = false; return Value{}; }
  VObject* outer = reinterpret_cast<VObject*>(object_access::GetRefField(self, is->outer->offset));
  if (outer == nullptr || outer->klass == nullptr) { if (ok) *ok = false; return Value{}; }
  const ArrayListShape* as = ArrayListShapeFor(outer->klass);
  if (as == nullptr) { if (ok) *ok = false; return Value{}; }
  if (as->modCount != nullptr) {
    const int32_t mc = object_access::GetIField(outer, as->modCount->offset);
    const int32_t emc = object_access::GetIField(self, is->expected_mod->offset);
    if (mc != emc) {
      state.ThrowNew("Ljava/util/ConcurrentModificationException;", "");
      if (ok) *ok = false;
      return Value{};
    }
  }
  const int32_t size = object_access::GetIField(outer, as->size->offset);
  const int32_t i = object_access::GetIField(self, is->cursor->offset);
  if (i >= size) {
    state.ThrowNew("Ljava/util/NoSuchElementException;", "");
    if (ok) *ok = false;
    return Value{};
  }
  VArray* es = reinterpret_cast<VArray*>(
      object_access::GetRefField(outer, as->elementData->offset));
  if (es == nullptr || i < 0 || i >= es->length) {
    state.ThrowNew("Ljava/util/ConcurrentModificationException;", "");
    if (ok) *ok = false;
    return Value{};
  }
  object_access::SetIField(self, is->cursor->offset, i + 1);
  object_access::SetIField(self, is->last_ret->offset, i);
  Value r{};
  r.ref = object_access::GetArrRef(es, i);
  return r;
}

struct HashMapIterShape {
  VClass* klass = nullptr;
  VField* next = nullptr;
  VField* last = nullptr;
  VField* view = nullptr;
};

const HashMapIterShape* HashMapIterShapeFor(VClass* klass) {
  static thread_local HashMapIterShape cache[8];
  static size_t cursor = 0;
  for (auto& e : cache) if (e.klass == klass) return &e;
  VField* next = object_access::FindInstanceFieldLit(klass, "next");
  VField* last = object_access::FindInstanceFieldLit(klass, "last");
  VField* view = object_access::FindInstanceFieldLit(klass, "this$1");
  if (next == nullptr || last == nullptr || view == nullptr) return nullptr;
  HashMapIterShape& slot = cache[cursor++ % 8];
  slot = HashMapIterShape{klass, next, last, view};
  return &slot;
}

enum class MapIterKind { kEntry, kKey, kValue, kUnknown };

MapIterKind HashMapIterKindFor(const std::string& desc) {
  if (desc == "Ljava/util/HashMap$EntrySetView$1;") return MapIterKind::kEntry;
  if (desc == "Ljava/util/HashMap$KeySetView$1;") return MapIterKind::kKey;
  if (desc == "Ljava/util/HashMap$ValuesView$1;") return MapIterKind::kValue;
  return MapIterKind::kUnknown;
}

Value HashMapIterHasNext(VMState&, VObject* self, const Value*, size_t, bool* ok) {
  if (ok != nullptr) *ok = true;
  if (self == nullptr || self->klass == nullptr) { if (ok) *ok = false; return Value{}; }
  const HashMapIterShape* is = HashMapIterShapeFor(self->klass);
  if (is == nullptr) { if (ok) *ok = false; return Value{}; }
  VObject* next = reinterpret_cast<VObject*>(
      object_access::GetRefField(self, is->next->offset));
  Value r{};
  r.i = next != nullptr ? 1 : 0;
  return r;
}

VClass* HashMapEntryImplClass(VMState& state) {
  static thread_local ClassLinker* cached_linker = nullptr;
  static thread_local VClass* cached = nullptr;
  if (state.linker != cached_linker) {
    cached_linker = state.linker;
    cached = state.linker != nullptr ? state.linker->FindClass("Ljava/util/HashMap$EntryImpl;")
                                     : nullptr;
  }
  return cached;
}

struct EntryImplShape2 {
  VClass* klass = nullptr;
  VField* owner = nullptr;
  VField* node = nullptr;
};
const EntryImplShape2* EntryImplShape2For(VClass* klass) {
  static thread_local EntryImplShape2 cache[2];
  static size_t cur = 0;
  for (auto& e : cache) if (e.klass == klass) return &e;
  VField* owner = object_access::FindInstanceFieldLit(klass, "owner");
  VField* node = object_access::FindInstanceFieldLit(klass, "node");
  if (owner == nullptr || node == nullptr) return nullptr;
  EntryImplShape2& slot = cache[cur++ % 2];
  slot = EntryImplShape2{klass, owner, node};
  return &slot;
}

Value HashMapIterNext(VMState& state, VObject* self, const Value*, size_t, bool* ok) {
  if (ok != nullptr) *ok = true;
  if (self == nullptr || self->klass == nullptr) { if (ok) *ok = false; return Value{}; }
  const HashMapIterShape* is = HashMapIterShapeFor(self->klass);
  if (is == nullptr) { if (ok) *ok = false; return Value{}; }
  VObject* next = reinterpret_cast<VObject*>(
      object_access::GetRefField(self, is->next->offset));
  if (next == nullptr) {
    state.ThrowNew("Ljava/util/NoSuchElementException;", "");
    if (ok) *ok = false;
    return Value{};
  }
  const MapIterKind kind = HashMapIterKindFor(self->klass->descriptor);
  const NodeShape* ns = NodeShapeFor(next->klass);
  if (ns == nullptr) { if (ok) *ok = false; return Value{}; }
  VObject* view = reinterpret_cast<VObject*>(
      object_access::GetRefField(self, is->view->offset));
  VObject* map = HashMapOfView(view);
  object_access::SetRefField(self, is->last->offset, reinterpret_cast<ObjHeader*>(next));
  object_access::SetRefField(self, is->next->offset,
                             ns->after != nullptr
                                 ? object_access::GetRefField(next, ns->after->offset)
                                 : nullptr);
  if (kind == MapIterKind::kKey || kind == MapIterKind::kValue) {
    VField* f = kind == MapIterKind::kKey ? ns->key : ns->value;
    Value r{};
    r.ref = f != nullptr ? object_access::GetRefField(next, f->offset) : nullptr;
    return r;
  }
  // Entry 迭代器：等价 new HashMap$EntryImpl(map, last)
  VClass* entry_cls = HashMapEntryImplClass(state);
  if (entry_cls == nullptr) { if (ok) *ok = false; return Value{}; }
  const EntryImplShape2* es = EntryImplShape2For(entry_cls);
  if (es == nullptr) { if (ok) *ok = false; return Value{}; }
  VObject* fresh = state.linker->AllocObject(entry_cls);
  if (fresh == nullptr) {
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "HashMap$EntryImpl");
    if (ok) *ok = false;
    return Value{};
  }
  object_access::SetRefField(fresh, es->owner->offset, reinterpret_cast<ObjHeader*>(map));
  object_access::SetRefField(fresh, es->node->offset, reinterpret_cast<ObjHeader*>(next));
  Value r{};
  r.ref = reinterpret_cast<ObjHeader*>(fresh);
  return r;
}

Value UnmodifiableCollectionSize(VMState& state, VObject* self, const Value*, size_t, bool* ok) {
  if (ok != nullptr) *ok = true;
  if (self == nullptr || self->klass == nullptr) { if (ok) *ok = false; return Value{}; }
  VField* cf = object_access::FindInstanceFieldLit(self->klass, "c");
  if (cf == nullptr) { if (ok) *ok = false; return Value{}; }
  VObject* c = reinterpret_cast<VObject*>(object_access::GetRefField(self, cf->offset));
  if (c == nullptr || c->klass == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "c == null");
    if (ok) *ok = false;
    return Value{};
  }
  if (c->klass->descriptor == "Ljava/util/ArrayList;") {
    return ArrayListSize(state, c, nullptr, 0, ok);
  }
  Value out{};
  if (!CallVirtual(state, c, "size", {}, "I", nullptr, 0, &out)) {
    if (ok) *ok = false;
    return Value{};
  }
  return out;
}

Value UnmodifiableCollectionIsEmpty(VMState& state, VObject* self, const Value* a, size_t n,
                                    bool* ok) {
  Value r = UnmodifiableCollectionSize(state, self, a, n, ok);
  if (ok != nullptr && !*ok) return r;
  r.i = r.i == 0 ? 1 : 0;
  return r;
}

Value UnmodifiableIteratorHasNext(VMState& state, VObject* self, const Value*, size_t, bool* ok) {
  if (ok != nullptr) *ok = true;
  if (self == nullptr || self->klass == nullptr) { if (ok) *ok = false; return Value{}; }
  VField* ifield = object_access::FindInstanceFieldLit(self->klass, "i");
  if (ifield == nullptr) { if (ok) *ok = false; return Value{}; }
  VObject* inner = reinterpret_cast<VObject*>(object_access::GetRefField(self, ifield->offset));
  if (inner == nullptr || inner->klass == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "i == null");
    if (ok) *ok = false;
    return Value{};
  }
  if (inner->klass->descriptor == "Ljava/util/ArrayList$Itr;") {
    Value r{};
    r.i = ArrayListItrHasNextValue(inner, ok);
    return r;
  }
  Value out{};
  if (!CallVirtual(state, inner, "hasNext", {}, "Z", nullptr, 0, &out)) {
    if (ok) *ok = false;
    return Value{};
  }
  return out;
}

Value UnmodifiableIteratorNext(VMState& state, VObject* self, const Value*, size_t, bool* ok) {
  if (ok != nullptr) *ok = true;
  if (self == nullptr || self->klass == nullptr) { if (ok) *ok = false; return Value{}; }
  VField* ifield = object_access::FindInstanceFieldLit(self->klass, "i");
  if (ifield == nullptr) { if (ok) *ok = false; return Value{}; }
  VObject* inner = reinterpret_cast<VObject*>(object_access::GetRefField(self, ifield->offset));
  if (inner == nullptr || inner->klass == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "i == null");
    if (ok) *ok = false;
    return Value{};
  }
  if (inner->klass->descriptor == "Ljava/util/ArrayList$Itr;") {
    return ArrayListItrNext(state, inner, nullptr, 0, ok);
  }
  Value out{};
  if (!CallVirtual(state, inner, "next", {}, "Ljava/lang/Object;", nullptr, 0, &out)) {
    if (ok) *ok = false;
    return Value{};
  }
  return out;
}

bool BindRuntimeCollectionIntrinsics(VClass* klass, const std::string& desc) {
  if (desc == "Ljava/util/HashMap;" || desc == "Ljava/util/LinkedHashMap;") {
    if (desc == "Ljava/util/HashMap;") {
      BindMethod(klass, "<init>", {}, "V", HashMapInitDefault);
      BindMethod(klass, "<init>", {"I"}, "V", HashMapInitCapacity);
    }
    BindMethod(klass, "<init>", {"I", "F"}, "V", HashMapInitCapacityFactor);
    BindMethod(klass, "<init>", {"I", "F", "Z"}, "V", LinkedHashMapInitAccessOrder);
  }
  if (desc == "Ljava/util/LinkedHashMap;") {
    BindMethod(klass, "<init>", {}, "V", HashMapInitDefault);
    BindMethod(klass, "<init>", {"I"}, "V", HashMapInitCapacity);
    return true;
  }
  if (desc == "Ljava/util/HashMap;") {
    BindMethod(klass, "get", {"Ljava/lang/Object;"}, "Ljava/lang/Object;", HashMapGet);
    BindMethod(klass, "containsKey", {"Ljava/lang/Object;"}, "Z", HashMapContainsKey);
    BindMethod(klass, "getOrDefault", {"Ljava/lang/Object;", "Ljava/lang/Object;"},
               "Ljava/lang/Object;", HashMapGetOrDefault);
    BindMethod(klass, "put", {"Ljava/lang/Object;", "Ljava/lang/Object;"},
               "Ljava/lang/Object;", HashMapPut);
    BindMethod(klass, "size", {}, "I", HashMapSize);
    BindMethod(klass, "isEmpty", {}, "Z", HashMapIsEmpty);
    return true;
  }
  if (desc == "Ljava/util/HashMap$EntrySetView;" ||
      desc == "Ljava/util/HashMap$KeySetView;" ||
      desc == "Ljava/util/HashMap$ValuesView;") {
    BindMethod(klass, "size", {}, "I", HashMapViewSize);
    return true;
  }
  if (desc == "Ljava/util/HashMap$EntryImpl;" ||
      desc == "Ljava/util/HashMap$Node;") {
    BindMethod(klass, "getKey", {}, "Ljava/lang/Object;", MapEntryGetKey);
    BindMethod(klass, "getValue", {}, "Ljava/lang/Object;", MapEntryGetValue);
    return true;
  }
  if (desc == "Ljava/util/Collections$UnmodifiableCollection;") {
    BindMethod(klass, "size", {}, "I", UnmodifiableCollectionSize);
    BindMethod(klass, "isEmpty", {}, "Z", UnmodifiableCollectionIsEmpty);
    return true;
  }
  if (desc == "Ljava/util/Collections$UnmodifiableCollection$1;") {
    BindMethod(klass, "hasNext", {}, "Z", UnmodifiableIteratorHasNext);
    BindMethod(klass, "next", {}, "Ljava/lang/Object;", UnmodifiableIteratorNext);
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
  if (desc == "Ljava/util/ArrayList;") {
    BindMethod(klass, "<init>", {}, "V", ArrayListInitDefault);
    BindMethod(klass, "<init>", {"I"}, "V", ArrayListInitCapacity);
    BindMethod(klass, "indexOfRange", {"Ljava/lang/Object;", "I", "I"}, "I",
               ArrayListIndexOfRange);
    BindMethod(klass, "indexOf", {"Ljava/lang/Object;"}, "I", ArrayListIndexOf);
    BindMethod(klass, "contains", {"Ljava/lang/Object;"}, "Z", ArrayListContains);
    BindMethod(klass, "add", {"Ljava/lang/Object;"}, "Z", ArrayListAdd);
    BindMethod(klass, "size", {}, "I", ArrayListSize);
    BindMethod(klass, "isEmpty", {}, "Z", ArrayListIsEmpty);
    BindMethod(klass, "get", {"I"}, "Ljava/lang/Object;", ArrayListGet);
    return true;
  }
  if (desc == "Ljava/util/ArrayList$Itr;") {
    BindMethod(klass, "hasNext", {}, "Z", ArrayListItrHasNext);
    BindMethod(klass, "next", {}, "Ljava/lang/Object;", ArrayListItrNext);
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
