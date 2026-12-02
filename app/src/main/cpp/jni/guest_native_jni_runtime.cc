#include "jni/guest_native_jni_runtime.h"

#include <cstddef>
#include <cstring>
#include <utility>

#include "core/class_linker.h"
#include "core/vm_types.h"
#include "jni/jni_env.h"

namespace dexvm::jni {
namespace {

using dexvm::runtime::ObjHeader;
using dexvm::runtime::VClass;
using dexvm::runtime::VMethod;

VMethod* FindMethod(VClass* klass, const std::string& name,
                    const std::string& signature, bool want_static) {
  std::string params = "(";
  std::string result;
  size_t close = signature.find(')');
  if (close != std::string::npos) {
    params = signature.substr(0, close + 1);
    result = signature.substr(close + 1);
  }
  for (VClass* current = klass; current != nullptr; current = current->super_class) {
    for (auto* list : {&current->direct_methods, &current->virtual_methods}) {
      for (VMethod& method : *list) {
        if (method.name != name || method.return_type != result ||
            method.IsStatic() != want_static) {
          continue;
        }
        std::string candidate = "(";
        for (const std::string& parameter : method.param_types) candidate += parameter;
        candidate += ")";
        if (candidate == params) return &method;
      }
    }
  }
  return nullptr;
}

}  // namespace

GuestNativeJniRuntime::GuestNativeJniRuntime(
    nativevm::GuestNativeRuntime* runtime, JNIEnvExt* env)
    : runtime_(runtime), env_(env) {}

namespace {

constexpr uint64_t kJavaVmTarget = uint64_t{1} << 63;

}  // namespace

bool GuestNativeJniRuntime::Initialize(std::string* error) {
  if (runtime_ == nullptr || env_ == nullptr) {
    if (error != nullptr) *error = "nativevm: invalid JNI runtime context";
    return false;
  }
  if (!runtime_->PrepareJniShell(error)) return false;
  jni_function_table_ = runtime_->AllocateGuestMemory(
      sizeof(JNINativeInterface), alignof(uint64_t), error);
  if (jni_function_table_ == 0) return false;
  if (!runtime_->address_space().WriteU64(runtime_->guest_jni_env(),
                                          jni_function_table_)) {
    if (error != nullptr) *error = "nativevm: failed to publish JNIEnv table";
    return false;
  }

  for (size_t offset = 4 * sizeof(void *);
       offset < sizeof(JNINativeInterface); offset += sizeof(void *)) {
    if (!InstallFunction(offset, error)) return false;
  }
  if (!runtime_->address_space().ReadU64(runtime_->guest_java_vm(),
                                          &java_vm_table_) ||
      java_vm_table_ == 0) {
    if (error != nullptr) *error = "nativevm: invalid JavaVM function table";
    return false;
  }
  for (size_t offset = 3 * sizeof(void *);
       offset < sizeof(JNIInvokeInterface); offset += sizeof(void *)) {
    if (!InstallJavaVmFunction(offset, error)) return false;
  }
  runtime_->SetExternalFallback(
      [this](uint64_t token, nativevm::A64Cpu& cpu, std::string* dispatch_error) {
        return DispatchJni(token, cpu, dispatch_error);
      });
  return true;
}

bool GuestNativeJniRuntime::InstallFunction(size_t offset, std::string* error) {
  const uint64_t token =
      runtime_->RegisterExternalThunk("jni:" + std::to_string(offset));
  token_targets_[token] = offset;
  if (!runtime_->address_space().WriteU64(jni_function_table_ + offset, token)) {
    if (error != nullptr) *error = "nativevm: failed to install JNI function";
    return false;
  }
  return true;
}

bool GuestNativeJniRuntime::InstallJavaVmFunction(size_t offset,
                                                  std::string* error) {
  const uint64_t token =
      runtime_->RegisterExternalThunk("javavm:" + std::to_string(offset));
  token_targets_[token] = kJavaVmTarget | offset;
  if (!runtime_->address_space().WriteU64(java_vm_table_ + offset, token)) {
    if (error != nullptr) {
      *error = "nativevm: failed to install JavaVM function";
    }
    return false;
  }
  return true;
}

std::string GuestNativeJniRuntime::GuestString(uint64_t address) const {
  if (runtime_ == nullptr || address == 0) return {};
  std::string value;
  while (value.size() <= (1u << 20)) {
    uint8_t byte = 0;
    if (!runtime_->address_space().ReadU8(address + value.size(), &byte)) return {};
    if (byte == 0) break;
    value.push_back(static_cast<char>(byte));
  }
  return value;
}

bool GuestNativeJniRuntime::DispatchJni(uint64_t token, nativevm::A64Cpu& cpu,
                                        std::string* error) {
  auto found = token_targets_.find(token);
  if (found == token_targets_.end()) return false;
  const uint64_t target = found->second;
  if ((target & kJavaVmTarget) != 0) {
    return DispatchJavaVm(static_cast<size_t>(target & ~kJavaVmTarget), cpu,
                          error);
  }
  const size_t offset = static_cast<size_t>(target);
  JNIEnv* host_env = env_;
  switch (offset) {
    case offsetof(JNINativeInterface, GetVersion):
      cpu.SetReturnValue(JNI_VERSION_1_6);
      return true;
    case offsetof(JNINativeInterface, FindClass): {
      const char* name = reinterpret_cast<const char*>(cpu.ReadX(1));
      cpu.SetReturnValue(reinterpret_cast<uint64_t>(
          env_->functions->FindClass(host_env, name)));
      return true;
    }
    case offsetof(JNINativeInterface, ThrowNew):
      cpu.SetReturnValue(static_cast<uint64_t>(env_->functions->ThrowNew(
          host_env, reinterpret_cast<jclass>(cpu.ReadX(1)),
          reinterpret_cast<const char*>(cpu.ReadX(2)))));
      return true;
    case offsetof(JNINativeInterface, ExceptionCheck):
      cpu.SetReturnValue(env_->functions->ExceptionCheck(host_env));
      return true;
    case offsetof(JNINativeInterface, DeleteLocalRef):
      env_->functions->DeleteLocalRef(host_env,
                                      reinterpret_cast<jobject>(cpu.ReadX(1)));
      cpu.SetReturnValue(0);
      return true;
    case offsetof(JNINativeInterface, NewStringUTF):
      cpu.SetReturnValue(reinterpret_cast<uint64_t>(env_->functions->NewStringUTF(
          host_env, reinterpret_cast<const char*>(cpu.ReadX(1)))));
      return true;
    case offsetof(JNINativeInterface, GetArrayLength):
      cpu.SetReturnValue(env_->functions->GetArrayLength(
          host_env, reinterpret_cast<jarray>(cpu.ReadX(1))));
      return true;
    case offsetof(JNINativeInterface, NewByteArray):
      cpu.SetReturnValue(reinterpret_cast<uint64_t>(
          env_->functions->NewByteArray(host_env, static_cast<jsize>(cpu.ReadX(1)))));
      return true;
    case offsetof(JNINativeInterface, GetByteArrayRegion):
      env_->functions->GetByteArrayRegion(
          host_env, reinterpret_cast<jbyteArray>(cpu.ReadX(1)),
          static_cast<jsize>(cpu.ReadX(2)), static_cast<jsize>(cpu.ReadX(3)),
          reinterpret_cast<jbyte*>(cpu.ReadX(4)));
      cpu.SetReturnValue(0);
      return true;
    case offsetof(JNINativeInterface, SetByteArrayRegion):
      env_->functions->SetByteArrayRegion(
          host_env, reinterpret_cast<jbyteArray>(cpu.ReadX(1)),
          static_cast<jsize>(cpu.ReadX(2)), static_cast<jsize>(cpu.ReadX(3)),
          reinterpret_cast<const jbyte*>(cpu.ReadX(4)));
      cpu.SetReturnValue(0);
      return true;
    case offsetof(JNINativeInterface, GetStaticMethodID): {
      const char* name = reinterpret_cast<const char*>(cpu.ReadX(2));
      const char* signature = reinterpret_cast<const char*>(cpu.ReadX(3));
      cpu.SetReturnValue(reinterpret_cast<uint64_t>(env_->functions->GetStaticMethodID(
          host_env, reinterpret_cast<jclass>(cpu.ReadX(1)), name, signature)));
      return true;
    }
    case offsetof(JNINativeInterface, CallStaticVoidMethod):
      CallStaticVoid(cpu);
      return true;
    case offsetof(JNINativeInterface, CallStaticVoidMethodV):
      CallStaticVoidVa(cpu, error);
      return true;
    case offsetof(JNINativeInterface, RegisterNatives):
      cpu.SetReturnValue(RegisterGuestNatives(cpu, error));
      return true;
    case offsetof(JNINativeInterface, GetJavaVM):
      if (!runtime_->address_space().WriteU64(cpu.ReadX(1),
                                               runtime_->guest_java_vm())) {
        if (error != nullptr) *error = "nativevm: GetJavaVM output fault";
        return false;
      }
      cpu.SetReturnValue(0);
      return true;
    default:
      if (error != nullptr) *error = "nativevm: unsupported JNI function slot";
      return false;
  }
}

bool GuestNativeJniRuntime::DispatchJavaVm(size_t offset,
                                            nativevm::A64Cpu& cpu,
                                            std::string* error) {
  switch (offset) {
    case offsetof(JNIInvokeInterface, DestroyJavaVM):
      cpu.SetReturnValue(JNI_OK);
      return true;
    case offsetof(JNIInvokeInterface, AttachCurrentThread):
    case offsetof(JNIInvokeInterface, AttachCurrentThreadAsDaemon): {
      const uint64_t output = cpu.ReadX(1);
      if (output == 0 ||
          !runtime_->address_space().WriteU64(
              output, runtime_->CurrentGuestJniEnv())) {
        if (error != nullptr) *error = "nativevm: AttachCurrentThread fault";
        return false;
      }
      cpu.SetReturnValue(JNI_OK);
      return true;
    }
    case offsetof(JNIInvokeInterface, DetachCurrentThread):
      cpu.SetReturnValue(JNI_OK);
      return true;
    case offsetof(JNIInvokeInterface, GetEnv): {
      const uint64_t output = cpu.ReadX(1);
      if (output == 0 ||
          !runtime_->address_space().WriteU64(
              output, runtime_->CurrentGuestJniEnv())) {
        if (error != nullptr) *error = "nativevm: GetEnv output fault";
        return false;
      }
      cpu.SetReturnValue(JNI_OK);
      return true;
    }
    default:
      if (error != nullptr) *error = "nativevm: unsupported JavaVM function slot";
      return false;
  }
}

int32_t GuestNativeJniRuntime::RegisterGuestNatives(nativevm::A64Cpu& cpu,
                                                    std::string* error) {
  VClass* klass = reinterpret_cast<VClass*>(
      DecodeJObject(env_, reinterpret_cast<jobject>(cpu.ReadX(1))));
  if (klass == nullptr) {
    if (error != nullptr) *error = "nativevm: RegisterNatives null class";
    return JNI_ERR;
  }
  const uint64_t methods = cpu.ReadX(2);
  const int32_t count = static_cast<int32_t>(cpu.ReadX(3));
  for (int32_t index = 0; index < count; ++index) {
    const uint64_t entry = methods + static_cast<uint64_t>(index) * 24;
    uint64_t name_address = 0;
    uint64_t signature_address = 0;
    uint64_t fn_address = 0;
    if (!runtime_->address_space().ReadU64(entry, &name_address) ||
        !runtime_->address_space().ReadU64(entry + 8, &signature_address) ||
        !runtime_->address_space().ReadU64(entry + 16, &fn_address)) {
      if (error != nullptr) *error = "nativevm: RegisterNatives table fault";
      return JNI_ERR;
    }
    const std::string name = GuestString(name_address);
    const std::string signature = GuestString(signature_address);
    VMethod* method = FindMethod(klass, name, signature, true);
    if (method == nullptr) {
      method = FindMethod(klass, name, signature, false);
    }
    if (method == nullptr || fn_address == 0) {
      env_->Warn("RegisterNatives: guest method not found " + name + signature);
      if (error != nullptr) {
        *error = "nativevm: RegisterNatives method not found " + name + signature;
      }
      return JNI_ERR;
    }
    method->guest_native_pc = fn_address;
    method->guest_native_generation = 1;
  }
  return JNI_OK;
}

void GuestNativeJniRuntime::CallStaticVoid(nativevm::A64Cpu& cpu) {
  VMethod* method = reinterpret_cast<VMethod*>(cpu.ReadX(2));
  std::vector<jvalue> arguments;
  if (method != nullptr) {
    arguments.resize(method->param_types.size());
    for (size_t index = 0; index < method->param_types.size(); ++index) {
      const char type = method->param_types[index].empty()
                            ? 'V'
                            : method->param_types[index][0];
      const uint64_t value = cpu.ReadX(static_cast<int>(3 + index));
      switch (type) {
        case 'J':
          arguments[index].j = static_cast<jlong>(value);
          break;
        case 'F': {
          const uint32_t bits = static_cast<uint32_t>(value);
          std::memcpy(&arguments[index].f, &bits, sizeof(bits));
          break;
        }
        case 'D': {
          std::memcpy(&arguments[index].d, &value, sizeof(value));
          break;
        }
        case 'L':
        case '[':
          arguments[index].l = reinterpret_cast<jobject>(value);
          break;
        default:
          arguments[index].i = static_cast<jint>(value);
          break;
      }
    }
  }
  env_->functions->CallStaticVoidMethodA(
      env_, reinterpret_cast<jclass>(cpu.ReadX(1)),
      reinterpret_cast<jmethodID>(cpu.ReadX(2)),
      arguments.empty() ? nullptr : arguments.data());
  cpu.SetReturnValue(0);
}

void GuestNativeJniRuntime::CallStaticVoidVa(nativevm::A64Cpu& cpu,
                                             std::string* error) {
  VMethod* method = reinterpret_cast<VMethod*>(cpu.ReadX(2));
  const uint64_t va = cpu.ReadX(3);
  std::vector<jvalue> arguments;
  if (method != nullptr) {
    arguments.resize(method->param_types.size());
    for (size_t index = 0; index < method->param_types.size(); ++index) {
      uint64_t value = 0;
      if (!runtime_->address_space().ReadU64(va - 0x28 + index * 8, &value)) {
        if (error != nullptr) *error = "nativevm: guest va_list fault";
        cpu.SetReturnValue(0);
        return;
      }
      const char type = method->param_types[index].empty()
                            ? 'V'
                            : method->param_types[index][0];
      switch (type) {
        case 'J':
          arguments[index].j = static_cast<jlong>(value);
          break;
        case 'F': {
          const uint32_t bits = static_cast<uint32_t>(value);
          std::memcpy(&arguments[index].f, &bits, sizeof(bits));
          break;
        }
        case 'D':
          std::memcpy(&arguments[index].d, &value, sizeof(value));
          break;
        case 'L':
        case '[':
          arguments[index].l = reinterpret_cast<jobject>(value);
          break;
        default:
          arguments[index].i = static_cast<jint>(value);
          break;
      }
    }
  }
  env_->functions->CallStaticVoidMethodA(
      env_, reinterpret_cast<jclass>(cpu.ReadX(1)),
      reinterpret_cast<jmethodID>(cpu.ReadX(2)),
      arguments.empty() ? nullptr : arguments.data());
  cpu.SetReturnValue(0);
}

nativevm::NativeLoadResult GuestNativeJniRuntime::Load(
    const std::vector<uint8_t>& elf, const std::string& guest_path) {
  nativevm::NativeLoadResult result;
  if (runtime_ == nullptr) {
    result.error = "nativevm: JNI runtime not initialized";
    return result;
  }
  return runtime_->Load(elf, guest_path, true, true);
}

nativevm::NativeCallResult GuestNativeJniRuntime::CallJniOnLoad() {
  if (runtime_ == nullptr) {
    nativevm::NativeCallResult result;
    result.error = "nativevm: JNI runtime not initialized";
    return result;
  }
  nativevm::GuestSymbol symbol;
  if (!runtime_->FindExport("JNI_OnLoad", &symbol)) {
    nativevm::NativeCallResult result;
    result.ok = true;
    result.value = 0;
    return result;
  }
  return runtime_->CallJniOnLoad();
}

bool GuestNativeJniRuntime::BindDirectSymbol(VMethod* method) {
  if (runtime_ == nullptr || method == nullptr || method->declaring == nullptr) {
    return false;
  }
  std::string class_name = method->declaring->descriptor;
  if (!class_name.empty() && class_name.front() == 'L') class_name.erase(class_name.begin());
  if (!class_name.empty() && class_name.back() == ';') class_name.pop_back();
  std::string symbol = "Java_";
  for (char c : class_name) {
    if (c == '/') {
      symbol.push_back('_');
    } else if (c == '_') {
      symbol += "_1";
    } else if (c == '$') {
      symbol += "_0";
    } else {
      symbol.push_back(c);
    }
  }
  symbol.push_back('_');
  for (char c : method->name) {
    if (c == '_') {
      symbol += "_1";
    } else if (c == '$') {
      symbol += "_0";
    } else {
      symbol.push_back(c);
    }
  }
  nativevm::GuestSymbol guest;
  if (!runtime_->FindExport(symbol, &guest)) return false;
  method->guest_native_pc = guest.address;
  method->guest_native_generation = guest.module.value;
  return true;
}

bool GuestNativeJniRuntime::BindDirectSymbols(VClass* klass) {
  if (klass == nullptr) return false;
  bool bound = false;
  for (auto* list : {&klass->direct_methods, &klass->virtual_methods}) {
    for (VMethod& method : *list) {
      if ((method.access_flags & 0x100u) != 0 && method.guest_native_pc == 0) {
        bound = BindDirectSymbol(&method) || bound;
      }
    }
  }
  return bound;
}

nativevm::NativeCallResult GuestNativeJniRuntime::CallNative(
    VMethod* method, const std::vector<uint64_t>& arguments) {
  if (runtime_ == nullptr || method == nullptr || method->guest_native_pc == 0) {
    nativevm::NativeCallResult result;
    result.error = "nativevm: native method has no guest binding";
    return result;
  }
  return runtime_->CallAddress(method->guest_native_pc, arguments);
}

}  // namespace dexvm::jni
