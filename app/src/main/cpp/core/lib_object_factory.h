#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "core/vm_types.h"

namespace nestvm::runtime {

struct VMState;

// Instantiates a boot-classpath/lib class through its matching <init>.
VObject* NewLibObject(VMState& state, const char* descriptor,
                      std::vector<std::string> params, const Value* args,
                      size_t arg_count, bool* ok);

// Creates the lib java.nio.DirectByteBuffer view used by FileChannel.map,
// ByteBuffer.allocateDirect and JNI NewDirectByteBuffer. Ownership of the
// backing memory remains with the caller/runtime; this only creates the Java
// object and initializes Buffer.address/capacity.
VObject* NewDirectByteBufferObject(VMState& state, int64_t address,
                                   int32_t capacity, bool* ok);

}  // namespace nestvm::runtime
