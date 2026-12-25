#pragma once

#include "core/vm_types.h"

#include <string>

namespace nestvm::runtime {

// 运行库 Java 热路径 intrinsic 按领域拆分注册（避免单文件持续膨胀）。
bool BindRuntimeCryptoIntrinsics(VClass* klass, const std::string& desc);
bool BindRuntimeRegexIntrinsics(VClass* klass, const std::string& desc);
bool BindRuntimeCharacterIntrinsics(VClass* klass, const std::string& desc);
bool BindRuntimeBufferIntrinsics(VClass* klass, const std::string& desc);
bool BindRuntimeStreamIntrinsics(VClass* klass, const std::string& desc);
bool BindRuntimeCollectionIntrinsics(VClass* klass, const std::string& desc);
bool BindRuntimeArrayIntrinsics(VClass* klass, const std::string& desc);
bool BindRuntimeCodecIntrinsics(VClass* klass, const std::string& desc);

}  // namespace nestvm::runtime
