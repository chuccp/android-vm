#pragma once

#include <string>

namespace dexvm::diagnostics {

void AppendProgress(const std::string& line);
void ClearProgress();
std::string SnapshotProgress();

}  // namespace dexvm::diagnostics
