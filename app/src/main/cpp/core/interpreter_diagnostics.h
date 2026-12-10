#pragma once

#include <string>

namespace dexvm::runtime {

bool GuestTraceEnabled();
bool GuestTraceMatches(const std::string &descriptor);

} // namespace dexvm::runtime
