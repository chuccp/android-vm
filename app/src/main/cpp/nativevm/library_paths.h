#pragma once

#include <string>

namespace nestvm::nativevm {

bool IsPlatformLibraryDependency(const std::string &name);
bool PathMatchesLibrary(const std::string &candidate, const std::string &name);

} // namespace nestvm::nativevm
