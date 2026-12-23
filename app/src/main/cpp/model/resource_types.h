#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace nestvm::model {

// A resource entry extracted from a zip/apk. The URL is the canonical
// ClassLoader.getResources() URL form; bytes are owned by the caller.
struct ResourceHit {
  std::string url;
  std::vector<uint8_t> bytes;
};

}  // namespace nestvm::model
