#pragma once

#include <string>
#include <utility>
#include <vector>

#include "core/builtins_api/common.h"

namespace nestvm::dex {
class DexFile;
}

namespace nestvm::runtime {

struct DexAnnoVal {
  enum class K {
    kInt,
    kFloat,
    kDouble,
    kString,
    kType,
    kField,
    kMethod,
    kEnum,
    kNull,
    kArray,
    kAnno
  };
  K k = K::kNull;
  int64_t i = 0;
  uint32_t idx = 0;
  std::vector<DexAnnoVal> arr;
  std::string anno_type;
  std::vector<std::pair<std::string, DexAnnoVal>> anno_elems;
};

struct DexAnnoItem {
  uint8_t visibility = 0;
  std::string type;
  std::vector<std::pair<std::string, DexAnnoVal>> elems;
};

std::string MethodSigStr(const VMethod *method);
bool BoxValue(VMState &state, char type, const Value &input,
              ObjHeader **output);
VObject *MakeMethodMirror(VMState &state, VMethod *method);
VObject *MakeFieldMirrorForIntrinsic(VMState &state, VField *field);
bool LoadClassAnnotations(VObject *self, std::vector<DexAnnoItem> *annotations,
                          dex::DexFile **dex_out);

} // namespace nestvm::runtime
