#pragma once

#include "core/builtins_api/common.h"

namespace nestvm::runtime {

// javax.net.ssl.VmTls（tls_bridge.cc；宿主真 TLS 栈接缝）
Value TlsNativeOpen(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value TlsNativeWrite(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value TlsNativeRead(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value TlsNativeClose(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value TlsNativeTrustAnchors(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);

}  // namespace nestvm::runtime
