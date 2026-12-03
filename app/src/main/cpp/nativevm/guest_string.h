#pragma once

#include <functional>
#include <string>

#include "nativevm/a64_cpu.h"
#include "nativevm/guest_address_space.h"
#include "nativevm/guest_thread.h"

namespace dexvm::nativevm {

using GuestStringSymbolVisitor =
    std::function<void(const std::string&)>;

void VisitGuestStringSymbols(const GuestStringSymbolVisitor& visitor);
bool IsGuestStringSymbol(const std::string& name);
bool HandleGuestStringSymbol(const std::string& name, A64Cpu& cpu,
                             GuestAddressSpace& address_space,
                             GuestThreadManager& threads,
                             GuestThread* current, std::string* error);

}  // namespace dexvm::nativevm
