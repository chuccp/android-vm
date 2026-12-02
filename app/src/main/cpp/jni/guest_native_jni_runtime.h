#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "nativevm/guest_native_runtime.h"

namespace dexvm::runtime {
struct VClass;
struct VMethod;
}  // namespace dexvm::runtime

namespace dexvm::jni {

struct JNIEnvExt;

class GuestNativeJniRuntime {
 public:
  GuestNativeJniRuntime(nativevm::GuestNativeRuntime* runtime, JNIEnvExt* env);
  ~GuestNativeJniRuntime() = default;

  bool Initialize(std::string* error);
  nativevm::NativeLoadResult Load(const std::vector<uint8_t>& elf,
                                  const std::string& guest_path);
  nativevm::NativeCallResult CallJniOnLoad();
  bool BindDirectSymbol(runtime::VMethod* method);
  bool BindDirectSymbols(runtime::VClass* klass);
  nativevm::NativeCallResult CallNative(
      runtime::VMethod* method, const std::vector<uint64_t>& arguments);

  uint64_t guest_java_vm() const {
    return runtime_ != nullptr ? runtime_->guest_java_vm() : 0;
  }
  uint64_t guest_jni_env() const {
    return runtime_ != nullptr ? runtime_->guest_jni_env() : 0;
  }

 private:
  bool DispatchJni(uint64_t token, nativevm::A64Cpu& cpu, std::string* error);
  bool DispatchJavaVm(size_t offset, nativevm::A64Cpu& cpu,
                      std::string* error);
  bool InstallFunction(size_t offset, std::string* error);
  bool InstallJavaVmFunction(size_t offset, std::string* error);
  std::string GuestString(uint64_t address) const;
  int32_t RegisterGuestNatives(nativevm::A64Cpu& cpu, std::string* error);
  void CallStaticVoid(nativevm::A64Cpu& cpu);
  void CallStaticVoidVa(nativevm::A64Cpu& cpu, std::string* error);

  nativevm::GuestNativeRuntime* runtime_ = nullptr;
  JNIEnvExt* env_ = nullptr;
  uint64_t jni_function_table_ = 0;
  uint64_t java_vm_table_ = 0;
  std::map<uint64_t, uint64_t> token_targets_;
};

}  // namespace dexvm::jni
