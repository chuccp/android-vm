#pragma once

#include <string>

#include "core/vm_types.h"

namespace dexvm::diagnostics {

void InstallDeviceExamServices();
std::string RunDeviceExam(const std::string& runtime_dex_path,
                          const std::string& apk_path);
std::string DescribeGuestException(dexvm::runtime::ObjHeader* exception);

}  // namespace dexvm::diagnostics
