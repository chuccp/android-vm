#pragma once

#include <cstdint>

#include "nativevm/a64_thread_context.h"

namespace nestvm::nativevm {

enum class A64CryptoResult {
  kNotHandled,
  kExecuted,
  kInvalid,
};

A64CryptoResult ExecuteA64CryptoInstruction(A64ThreadContext& context,
                                            uint32_t instruction);

}  // namespace nestvm::nativevm
