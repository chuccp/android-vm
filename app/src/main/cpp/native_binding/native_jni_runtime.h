#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "nativevm/native_runtime.h"

union jvalue;

namespace nestvm::runtime {
struct ObjHeader;
struct VObject;
struct VClass;
struct VMethod;
struct VArray;
}  // namespace nestvm::runtime

namespace nestvm::jni {

struct JNIEnvExt;

class GuestNativeJniRuntime {
 public:
  GuestNativeJniRuntime(nativevm::NativeRuntime* runtime, JNIEnvExt* env);
  ~GuestNativeJniRuntime() = default;

  bool Initialize(std::string* error);
  nativevm::NativeLoadResult Load(const std::vector<uint8_t>& elf,
                                  const std::string& guest_path,
                                  const std::string* host_image_path = nullptr);
  nativevm::NativeCallResult CallJniOnLoad();
  nativevm::NativeCallResult CallJniOnLoadForModule(uint32_t module_generation);
  bool BindDirectSymbol(runtime::VMethod* method);
  bool BindDirectSymbols(runtime::VClass* klass);
  nativevm::NativeCallResult CallNative(
      runtime::VMethod* method, const std::vector<uint64_t>& arguments);
  nativevm::NativeCallResult CallNative(
      runtime::VMethod* method, const uint64_t* arguments, size_t count);

  nativevm::NativeRuntime* runtime() const { return runtime_; }
  uint64_t guest_java_vm() const {
    return runtime_ != nullptr ? runtime_->guest_java_vm() : 0;
  }
  uint64_t guest_jni_env() const {
    return runtime_ != nullptr ? runtime_->guest_jni_env() : 0;
  }

 private:
  enum class BorrowedStringKind {
    kChars,
    kUtfChars,
    kCriticalChars,
  };

  struct BorrowedString {
    BorrowedStringKind kind = BorrowedStringKind::kChars;
    uint64_t host = 0;
    uint64_t object = 0;
    size_t size = 0;
  };

  struct BorrowedArray {
    uint64_t host = 0;
    uint64_t object = 0;
    size_t size = 0;
    size_t bytes = 0;
    char kind = 0;
    bool critical = false;
  };

  struct BitmapLock {
    runtime::VObject* bitmap = nullptr;
    uint64_t guest_pixels = 0;
    size_t size = 0;
  };

  enum class CallStyle {
    kVirtual,
    kNonvirtual,
    kStatic,
    kNewObject,
  };

  bool DispatchJni(uint64_t token, nativevm::A64Cpu& cpu, std::string* error);
  bool DispatchJavaVm(size_t offset, nativevm::A64Cpu& cpu,
                      std::string* error);
  bool DispatchMethodCall(size_t offset, nativevm::A64Cpu& cpu,
                          std::string* error);
  bool DispatchArrayAccess(size_t offset, nativevm::A64Cpu& cpu,
                           std::string* error);
  bool DispatchPlatformSymbol(const std::string& name, nativevm::A64Cpu& cpu,
                              bool* handled, std::string* error);
  bool ReadMethodArguments(nativevm::A64Cpu& cpu, const runtime::VMethod& method,
                           CallStyle style, uint64_t va_list,
                           std::vector<jvalue>* arguments, std::string* error);
  bool InvokeMethod(CallStyle style, char return_type, uint64_t object,
                    uint64_t clazz, runtime::VMethod* method,
                    const std::vector<jvalue>& arguments,
                    nativevm::A64Cpu& cpu);
  bool InstallFunction(size_t offset, std::string* error);
  bool InstallJavaVmFunction(size_t offset, std::string* error);
  std::string GuestString(uint64_t address) const;
  int32_t RegisterGuestNatives(nativevm::A64Cpu& cpu, std::string* error);

  JNIEnvExt* Env() const;
  nativevm::NativeRuntime* runtime_ = nullptr;
  JNIEnvExt* session_env_ = nullptr;
  uint64_t jni_function_table_ = 0;
  uint64_t java_vm_table_ = 0;
  std::map<uint64_t, uint64_t> token_targets_;
  static thread_local std::map<uint64_t, BorrowedString> borrowed_strings_;
  static thread_local std::map<uint64_t, BorrowedArray> borrowed_arrays_;
  static thread_local std::map<runtime::ObjHeader*, BitmapLock> bitmap_locks_;
};

}  // namespace nestvm::jni
