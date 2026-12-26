// 运行库 Java 热路径 native intrinsic（纯语义等价实现；仅替换执行载体）。
// ART 同样对 CRC32/BigInteger/AES 等做 intrinsic/优化编译；解释执行下这些
// 逐元素循环占据启动与 TLS 握手的 CPU 大头。
// 各领域实现拆分在 builtins_crypto/regex/character/buffers/stream/collections/arrays/codec.cc，
// 本文件仅负责按类描述符分发注册。

#include "core/builtins_runtime_hot.h"
#include "core/vm_types.h"

#include <string>

namespace nestvm::runtime {

void BindRuntimeDexIntrinsicsForClass(VClass* klass) {
  if (klass == nullptr || klass->dex_file == nullptr) return;
  const std::string& desc = klass->descriptor;
  if (BindRuntimeCryptoIntrinsics(klass, desc)) return;
  if (BindRuntimeCharacterIntrinsics(klass, desc)) return;
  if (BindRuntimeBufferIntrinsics(klass, desc)) return;
  if (BindRuntimeStreamIntrinsics(klass, desc)) return;
  if (BindRuntimeCollectionIntrinsics(klass, desc)) return;
  if (BindRuntimeArrayIntrinsics(klass, desc)) return;
  if (BindRuntimeCodecIntrinsics(klass, desc)) return;
  if (BindRuntimeStringUtf16Intrinsics(klass, desc)) return;
  if (BindRuntimeNumberIntrinsics(klass, desc)) return;
  if (BindRuntimeThreadIntrinsics(klass, desc)) return;
  if (BindRuntimePrefsIntrinsics(klass, desc)) return;
  if (BindRuntimeJsonIntrinsics(klass, desc)) return;
  if (BindRuntimeInvokeIntrinsics(klass, desc)) return;
}

}  // namespace nestvm::runtime
