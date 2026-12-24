#pragma once

#include <android/log.h>
#include <cstdint>
#include <cstring>
#include <string_view>

#include "core/vm_types.h"

namespace nestvm::runtime::object_access {

inline VField* FindInstanceFieldLinear(VClass* klass, std::string_view name) {
  for (VClass* current = klass; current != nullptr; current = current->super_class) {
    for (VField& field : current->instance_fields) {
      if (field.name == name) return &field;
    }
  }
  return nullptr;
}

// 实例字段查找带每线程二路组相联缓存：字段表在类定义完成后不再变化，按
// (VClass*, 字段名 64 位哈希, 长度) 缓存 VField*。快照导出 / 绘制采集 /
// 框架 intrinsic 每帧对每个视图做几十次按名查找，线性扫父类链 + 字符串
// 比较是主要热点之一。直接映射在活跃 (类, 字段) 对数量超过槽数时互相
// 驱逐（视图种类多时每帧都 miss），二路组相联把冲突驱逐显著压低；
// 64 位 FNV（含长度）作为键，命中时只比较整数，不再 memcmp 名字。
inline VField* FindInstanceField(VClass* klass, std::string_view name) {
  if (klass == nullptr) return nullptr;
  struct FieldLookupEntry {
    VClass* klass;
    uint64_t hash;
    VField* field;
    uint32_t len;
  };
  constexpr size_t kSets = 512;  // 2 的幂；每组 2 路（新项在路 0）
  static thread_local FieldLookupEntry cache[kSets * 2] = {};
  uint64_t h = 1469598103934665603ull;
  for (size_t i = 0; i < name.size(); ++i) {
    h ^= static_cast<unsigned char>(name[i]);
    h *= 1099511628211ull;
  }
  const uint32_t len = static_cast<uint32_t>(name.size());
  const size_t set =
      static_cast<size_t>((reinterpret_cast<uintptr_t>(klass) >> 5) ^ (h >> 7) ^ (h >> 17) ^ h) &
      (kSets - 1);
  FieldLookupEntry* way = &cache[set * 2];
  if (way[0].klass == klass && way[0].hash == h && way[0].len == len) {
    return way[0].field;
  }
  if (way[1].klass == klass && way[1].hash == h && way[1].len == len) {
    VField* f = way[1].field;
    way[1] = way[0];
    way[0] = FieldLookupEntry{klass, h, f, len};
    return f;
  }
  VField* f = FindInstanceFieldLinear(klass, name);
  way[1] = way[0];
  way[0] = FieldLookupEntry{klass, h, f, len};
  return f;
}

// 字面量字段名专用缓存：调用点传字符串字面量（静态存储期），命中时仅比较
// (VClass*, 字面量地址) 两个整数即可返回——省去每次调用的 FNV 哈希循环与
// 名字比较。不同调用点的同内容字面量各自占槽，查找结果一致。二路组相联
// 降低多视图类 × 多字段名下的冲突驱逐。
inline VField* FindInstanceFieldLit(VClass* klass, const char* name) {
  if (klass == nullptr || name == nullptr) return nullptr;
  struct LitEntry {
    VClass* klass;
    const char* name_ptr;
    VField* field;
  };
  constexpr size_t kSets = 8192;
  static thread_local LitEntry cache[kSets * 2] = {};
  uintptr_t bits = (reinterpret_cast<uintptr_t>(klass) >> 4) ^
                   (reinterpret_cast<uintptr_t>(name) * 0x9e3779b97f4a7c15ull >> 40);
  bits ^= bits >> 13;
  size_t set = static_cast<size_t>(bits) & (kSets - 1);
  LitEntry* way = &cache[set * 2];
  if (way[0].klass == klass && way[0].name_ptr == name) { return way[0].field; }
  if (way[1].klass == klass && way[1].name_ptr == name) {
    VField* f = way[1].field;
    way[1] = way[0];
    way[0] = LitEntry{klass, name, f};
    return f;
  }
  VField* f = FindInstanceFieldLinear(klass, name);
  way[1] = way[0];
  way[0] = LitEntry{klass, name, f};
  return f;
}

inline VField* FindStaticField(VClass* klass, std::string_view name) {
  for (VClass* current = klass; current != nullptr; current = current->super_class) {
    for (VField& field : current->static_fields) {
      if (field.name == name) return &field;
    }
  }
  return nullptr;
}

inline ObjHeader* GetRefField(VObject* object, uint32_t offset) {
  ObjHeader* value = nullptr;
  std::memcpy(&value, object->field_data() + offset, sizeof(value));
  return value;
}

inline void SetRefField(VObject* object, uint32_t offset, ObjHeader* value) {
  std::memcpy(object->field_data() + offset, &value, sizeof(value));
}

inline int32_t GetIField(VObject* object, uint32_t offset) {
  uint64_t slot = 0;
  std::memcpy(&slot, object->field_data() + offset, sizeof(slot));
  return static_cast<int32_t>(slot);
}

inline void SetIField(VObject* object, uint32_t offset, int32_t value) {
  const uint64_t slot = static_cast<uint64_t>(static_cast<uint32_t>(value));
  std::memcpy(object->field_data() + offset, &slot, sizeof(slot));
}

inline float GetFField(VObject* object, uint32_t offset) {
  uint64_t slot = 0;
  std::memcpy(&slot, object->field_data() + offset, sizeof(slot));
  float value = 0.0f;
  std::memcpy(&value, &slot, sizeof(value));
  return value;
}

inline void SetFField(VObject* object, uint32_t offset, float value) {
  uint64_t slot = 0;
  std::memcpy(&slot, &value, sizeof(value));
  std::memcpy(object->field_data() + offset, &slot, sizeof(slot));
}

inline int64_t GetLField(VObject* object, uint32_t offset) {
  int64_t value = 0;
  std::memcpy(&value, object->field_data() + offset, sizeof(value));
  return value;
}

inline void SetLField(VObject* object, uint32_t offset, int64_t value) {
  std::memcpy(object->field_data() + offset, &value, sizeof(value));
}

inline ObjHeader* GetArrRef(VArray* array, int32_t index) {
  ObjHeader* value = nullptr;
  std::memcpy(&value, array->data() + static_cast<size_t>(index) * sizeof(value),
              sizeof(value));
  return value;
}

inline ObjHeader* GetArrRef(const VArray* array, int32_t index) {
  ObjHeader* value = nullptr;
  std::memcpy(&value, array->data() + static_cast<size_t>(index) * sizeof(value),
              sizeof(value));
  return value;
}

inline void SetArrRef(VArray* array, int32_t index, ObjHeader* value) {
  // 类型安全护栏：引用数组元素是 8 字节引用槽；基元数组必须走 packed
  // store_raw（宽度 elem_size）。若误对基元数组走引用槽写入会越界踩到
  // 相邻对象头（ClassValue/反射注解数组曾因此破坏堆），这里兜底转为
  // 元素宽度写入并报错暴露调用点。
  if (__builtin_expect(array != nullptr && array->klass != nullptr &&
                           array->klass->component_type != nullptr &&
                           array->klass->component_type->is_primitive, 0)) {
    __android_log_print(ANDROID_LOG_ERROR, "NestVmBadSetArrRef",
                        "primitive array=%p cls=%s idx=%d len=%d elem=%u value=%p",
                        array, array->klass->descriptor.c_str(), index,
                        array->length, static_cast<unsigned>(array->elem_size),
                        value);
    array->store_raw(index, static_cast<uint64_t>(reinterpret_cast<uintptr_t>(value)));
    return;
  }
  std::memcpy(array->data() + static_cast<size_t>(index) * sizeof(value), &value,
              sizeof(value));
}

}  // namespace nestvm::runtime::object_access
