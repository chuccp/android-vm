#pragma once

#include <cstdint>
#include <cstring>
#include <string_view>

#include "core/vm_types.h"

namespace dexvm::runtime::object_access {

inline VField* FindInstanceField(VClass* klass, std::string_view name) {
  for (VClass* current = klass; current != nullptr; current = current->super_class) {
    for (VField& field : current->instance_fields) {
      if (field.name == name) return &field;
    }
  }
  return nullptr;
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
  std::memcpy(array->data() + static_cast<size_t>(index) * sizeof(value), &value,
              sizeof(value));
}

}  // namespace dexvm::runtime::object_access
