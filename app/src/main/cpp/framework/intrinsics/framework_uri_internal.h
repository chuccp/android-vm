#pragma once

#include <string>

#include "core/vm_types.h"

namespace nestvm::runtime {

struct UriParts {
  bool has_scheme = false;
  std::u16string scheme;
  bool has_fragment = false;
  std::u16string fragment;
  bool hierarchical = true;
  std::u16string ssp_raw;
  bool has_authority = false;
  std::u16string authority_raw;
  bool has_path = false;
  std::u16string path_raw;
  bool has_query = false;
  std::u16string query_raw;
};

std::u16string UriSelfString(VObject* uri);
std::string U16ToMutf8(const std::u16string& value);
void ParseUriString(const std::u16string& value, UriParts* out);

}  // namespace nestvm::runtime
