#pragma once

#include <string>
#include <vector>

namespace nestvm::jni {

bool ResolveGuestNativeLibraryPath(
    const std::string& requested,
    const std::vector<std::string>& namespace_roots,
    std::string* resolved_path, std::string* error);

}  // namespace nestvm::jni
