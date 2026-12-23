#pragma once

#include <string>

namespace nestvm::diagnostics {

void AppendProgress(const std::string& line);
void ClearProgress();
std::string SnapshotProgress();

}  // namespace nestvm::diagnostics
