#pragma once

#include "core/class_linker.h"
#include "memory/heap.h"

namespace dexvm::session {

// Owns the storage primitives for one Guest runtime session. Session
// orchestration keeps the context alive; JNI adapters never own these objects.
class RuntimeContext {
 public:
  RuntimeContext() : linker(&heap, &intern) {}

  RuntimeContext(const RuntimeContext&) = delete;
  RuntimeContext& operator=(const RuntimeContext&) = delete;

  mem::Heap heap;
  runtime::InternTable intern;
  runtime::ClassLinker linker;
};

}  // namespace dexvm::session
