#pragma once

#include <functional>
#include <string>

#include "nativevm/a64_cpu.h"

namespace dexvm::nativevm {

using GuestMathSymbolVisitor =
    std::function<void(const std::string&)>;

void VisitGuestMathSymbols(const GuestMathSymbolVisitor& visitor);
bool IsGuestMathSymbol(const std::string& name);
bool HandleGuestMathSymbol(const std::string& name, A64Cpu& cpu,
                           std::string* error);

}  // namespace dexvm::nativevm
