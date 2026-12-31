#include "diagnostics/device_exam/device_exam_api.h"
#include "native_binding/native_jni_runtime.h"

#include <sys/mman.h>

#include <cstddef>
#include <atomic>
#if defined(__ANDROID__)
#include <android/log.h>
#endif
#include <cstdio>
#include <cstring>
#include <limits>
#include <utility>

#include "runtime_lib/diag_log.h"
#include "core/class_linker.h"
#include "core/vm_types.h"
#include "vm_jni/jni_env.h"
#include "native_binding/native_manager.h"

namespace nestvm::jni {
namespace {

using nestvm::runtime::ObjHeader;
using nestvm::runtime::VClass;
using nestvm::runtime::VMethod;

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

runtime::VField* FindInstanceField(VClass* klass, const std::string& name) {
  for (VClass* current = klass; current != nullptr;
       current = current->super_class) {
    for (auto& field : current->instance_fields) {
      if (field.name == name) return &field;
    }
  }
  return nullptr;
}

template <typename T>
bool ReadObjectField(runtime::VObject* object, const std::string& name,
                     T* value) {
  if (object == nullptr || object->klass == nullptr || value == nullptr) {
    return false;
  }
  auto* field = FindInstanceField(object->klass, name);
  if (field == nullptr) return false;
  std::memcpy(value, object->field_data() + field->offset, sizeof(*value));
  return true;
}

struct GuestAndroidBitmapInfo {
  uint32_t width;
  uint32_t height;
  uint32_t stride;
  int32_t format;
  uint32_t flags;
};

static_assert(sizeof(GuestAndroidBitmapInfo) == 20);

}  // namespace

GuestNativeJniRuntime::GuestNativeJniRuntime(
    nativevm::NativeRuntime* runtime, JNIEnvExt* env)
    : runtime_(runtime), session_env_(env) {}

JNIEnvExt* GuestNativeJniRuntime::Env() const {
  // 线程专属 JNIEnv 一旦在这里建立就绑定到该 OS 线程：所有 JNI 调用的
  // local ref 都落在同一张线程表中。此前 g_thread_env 为空时回落到会话
  // env，首次 Java 回调的 JniLifecycleEnter 又新建 env 并改写 g_thread_env，
  // 导致 native 线程在调用前后缓存的 local ref 全部失效（libsgmainso worker
  // 线程 readFromSPUnified 后 GetStringUTFChars 报 JNI invalid reference）。
  JNIEnvExt* current = CurrentThreadJNIEnv();
  if (current != nullptr) return current;
  runtime::VMState* state = session_env_ != nullptr ? session_env_->vmstate : nullptr;
  JNIEnvExt* env = EnsureCurrentThreadJNIEnv(state);
  if (env != nullptr) return env;
  return session_env_;
}

thread_local std::map<uint64_t, GuestNativeJniRuntime::BorrowedString>
    GuestNativeJniRuntime::borrowed_strings_;
thread_local std::map<uint64_t, GuestNativeJniRuntime::BorrowedArray>
    GuestNativeJniRuntime::borrowed_arrays_;
thread_local std::map<runtime::ObjHeader*, GuestNativeJniRuntime::BitmapLock>
    GuestNativeJniRuntime::bitmap_locks_;

namespace {

constexpr uint64_t kJavaVmTarget = uint64_t{1} << 63;

}  // namespace

bool GuestNativeJniRuntime::Initialize(std::string* error) {
  if (runtime_ == nullptr || Env() == nullptr) {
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
  // JNIEnv/JavaVM 函数表槽位改写为 guest 可执行桥接 stub（token 在 stub
  // 字面量里，尾跳宿主 compat bridge）。JIT 走 stub 时在宿主 bridge 地址
  // 被 A64Cpu 主循环拦截分派；直执行代码则原生执行 stub 进入同一桥接，
  // 因而两种执行模式都不会跳到 fake token 地址（NX）。
  {
    std::vector<uint64_t> tokens;
    std::vector<uint64_t> targets;
    tokens.reserve(token_targets_.size());
    targets.reserve(token_targets_.size());
    for (const auto& item : token_targets_) {
      tokens.push_back(item.first);
      targets.push_back(item.second);
    }
    std::vector<uint64_t> stubs;
    std::string stub_error;
    const bool stubs_ok =
        runtime_->EnsureExternalGuestStubs(tokens, &stubs, &stub_error);
    if (!stubs_ok) {
#if defined(__ANDROID__)
      __android_log_print(ANDROID_LOG_WARN, "NestVmJniStub",
                          "jni stub generation failed: %s",
                          stub_error.c_str());
#endif
    }
    constexpr uint64_t kJavaVmTargetBit = uint64_t{1} << 63;
    for (size_t i = 0; i < tokens.size(); ++i) {
      const uint64_t slot_value =
          (stubs_ok && i < stubs.size() && stubs[i] != 0) ? stubs[i] : tokens[i];
      const uint64_t target = targets[i];
      const uint64_t address =
          (target & kJavaVmTargetBit) != 0
              ? java_vm_table_ + (target & ~kJavaVmTargetBit)
              : jni_function_table_ + target;
      if (!runtime_->address_space().WriteU64(address, slot_value)) {
        if (error != nullptr) *error = "nativevm: failed to publish JNI stub";
        return false;
      }
    }
  }
  runtime_->SetExternalFallback(
      [this](uint64_t token, nativevm::A64Cpu& cpu, std::string* dispatch_error) {
        std::string name;
        bool handled = false;
        if (runtime_->ExternalNameForToken(token, &name)) {
          const bool success =
              DispatchPlatformSymbol(name, cpu, &handled, dispatch_error);
          if (handled) return success;
        }
        return DispatchJni(token, cpu, dispatch_error);
      });
  return true;
}

bool GuestNativeJniRuntime::InstallFunction(size_t offset, std::string* error) {
  (void)error;
  const uint64_t token =
      runtime_->RegisterExternalThunk("jni:" + std::to_string(offset));
  token_targets_[token] = offset;
  return true;
}

bool GuestNativeJniRuntime::InstallJavaVmFunction(size_t offset,
                                                  std::string* error) {
  (void)error;
  const uint64_t token =
      runtime_->RegisterExternalThunk("javavm:" + std::to_string(offset));
  token_targets_[token] = kJavaVmTarget | offset;
  return true;
}

bool GuestNativeJniRuntime::DispatchArrayAccess(size_t offset,
                                                 nativevm::A64Cpu& cpu,
                                                 std::string* error) {
  struct TypeSlot {
    char kind;
    size_t element_size;
    size_t get;
    size_t release;
  };
  static const TypeSlot types[] = {
      {'Z', sizeof(jboolean), offsetof(JNINativeInterface, GetBooleanArrayElements),
       offsetof(JNINativeInterface, ReleaseBooleanArrayElements)},
      {'B', sizeof(jbyte), offsetof(JNINativeInterface, GetByteArrayElements),
       offsetof(JNINativeInterface, ReleaseByteArrayElements)},
      {'C', sizeof(jchar), offsetof(JNINativeInterface, GetCharArrayElements),
       offsetof(JNINativeInterface, ReleaseCharArrayElements)},
      {'S', sizeof(jshort), offsetof(JNINativeInterface, GetShortArrayElements),
       offsetof(JNINativeInterface, ReleaseShortArrayElements)},
      {'I', sizeof(jint), offsetof(JNINativeInterface, GetIntArrayElements),
       offsetof(JNINativeInterface, ReleaseIntArrayElements)},
      {'J', sizeof(jlong), offsetof(JNINativeInterface, GetLongArrayElements),
       offsetof(JNINativeInterface, ReleaseLongArrayElements)},
      {'F', sizeof(jfloat), offsetof(JNINativeInterface, GetFloatArrayElements),
       offsetof(JNINativeInterface, ReleaseFloatArrayElements)},
      {'D', sizeof(jdouble), offsetof(JNINativeInterface, GetDoubleArrayElements),
       offsetof(JNINativeInterface, ReleaseDoubleArrayElements)},
  };
  auto get_elements = [&](char kind, jarray array) -> void* {
    auto* table = Env()->functions;
    auto is_copy = reinterpret_cast<jboolean*>(cpu.ReadX(2));
    switch (kind) {
      case 'Z':
        return table->GetBooleanArrayElements(
            Env(), reinterpret_cast<jbooleanArray>(array), is_copy);
      case 'B':
        return table->GetByteArrayElements(
            Env(), reinterpret_cast<jbyteArray>(array), is_copy);
      case 'C':
        return table->GetCharArrayElements(
            Env(), reinterpret_cast<jcharArray>(array), is_copy);
      case 'S':
        return table->GetShortArrayElements(
            Env(), reinterpret_cast<jshortArray>(array), is_copy);
      case 'I':
        return table->GetIntArrayElements(
            Env(), reinterpret_cast<jintArray>(array), is_copy);
      case 'J':
        return table->GetLongArrayElements(
            Env(), reinterpret_cast<jlongArray>(array), is_copy);
      case 'F':
        return table->GetFloatArrayElements(
            Env(), reinterpret_cast<jfloatArray>(array), is_copy);
      case 'D':
        return table->GetDoubleArrayElements(
            Env(), reinterpret_cast<jdoubleArray>(array), is_copy);
      default:
        return nullptr;
    }
  };
  auto release_elements = [&](char kind, jarray array, void* elements,
                              jint mode) {
    auto* table = Env()->functions;
    switch (kind) {
      case 'Z':
        table->ReleaseBooleanArrayElements(
            Env(), reinterpret_cast<jbooleanArray>(array),
            reinterpret_cast<jboolean*>(elements), mode);
        break;
      case 'B':
        table->ReleaseByteArrayElements(
            Env(), reinterpret_cast<jbyteArray>(array),
            reinterpret_cast<jbyte*>(elements), mode);
        break;
      case 'C':
        table->ReleaseCharArrayElements(
            Env(), reinterpret_cast<jcharArray>(array),
            reinterpret_cast<jchar*>(elements), mode);
        break;
      case 'S':
        table->ReleaseShortArrayElements(
            Env(), reinterpret_cast<jshortArray>(array),
            reinterpret_cast<jshort*>(elements), mode);
        break;
      case 'I':
        table->ReleaseIntArrayElements(
            Env(), reinterpret_cast<jintArray>(array),
            reinterpret_cast<jint*>(elements), mode);
        break;
      case 'J':
        table->ReleaseLongArrayElements(
            Env(), reinterpret_cast<jlongArray>(array),
            reinterpret_cast<jlong*>(elements), mode);
        break;
      case 'F':
        table->ReleaseFloatArrayElements(
            Env(), reinterpret_cast<jfloatArray>(array),
            reinterpret_cast<jfloat*>(elements), mode);
        break;
      case 'D':
        table->ReleaseDoubleArrayElements(
            Env(), reinterpret_cast<jdoubleArray>(array),
            reinterpret_cast<jdouble*>(elements), mode);
        break;
    }
  };

  for (const TypeSlot& type : types) {
    if (offset == type.get) {
      const jarray array = reinterpret_cast<jarray>(cpu.ReadX(1));
      void* host = get_elements(type.kind, array);
      if (host == nullptr) {
        cpu.SetReturnValue(0);
        return true;
      }
      const size_t bytes =
          static_cast<size_t>(
              Env()->functions->GetArrayLength(Env(), array)) *
          type.element_size;
      const size_t allocation_size = bytes == 0 ? 1 : bytes;
      const uint64_t guest_address =
          runtime_->AllocateGuestMemory(allocation_size, 8, error);
      if (guest_address == 0) {
        release_elements(type.kind, array, host, JNI_ABORT);
        cpu.SetReturnValue(0);
        return true;
      }
      if (bytes != 0 &&
          !runtime_->address_space().Write(guest_address, host, bytes)) {
        release_elements(type.kind, array, host, JNI_ABORT);
        runtime_->ReleaseGuestMemory(guest_address);
        cpu.SetReturnValue(0);
        return true;
      }
      borrowed_arrays_[guest_address] =
          BorrowedArray{reinterpret_cast<uint64_t>(host), cpu.ReadX(1),
                        allocation_size, bytes, type.kind, false};
      cpu.SetReturnValue(guest_address);
      return true;
    }
    if (offset == type.release) {
      auto borrowed = borrowed_arrays_.find(cpu.ReadX(2));
      if (borrowed == borrowed_arrays_.end() ||
          borrowed->second.critical || borrowed->second.kind != type.kind) {
        cpu.SetReturnValue(0);
        return true;
      }
      const jint mode = static_cast<jint>(cpu.ReadX(3));
      if (mode != JNI_ABORT && borrowed->second.bytes != 0) {
        runtime_->address_space().Read(
            cpu.ReadX(2), reinterpret_cast<void*>(borrowed->second.host),
            borrowed->second.bytes);
      }
      release_elements(type.kind,
                       reinterpret_cast<jarray>(borrowed->second.object),
                       reinterpret_cast<void*>(borrowed->second.host), mode);
      if (mode != JNI_COMMIT) {
        runtime_->ReleaseGuestMemory(cpu.ReadX(2));
        borrowed_arrays_.erase(borrowed);
      }
      cpu.SetReturnValue(0);
      return true;
    }
  }

  if (offset == offsetof(JNINativeInterface, GetPrimitiveArrayCritical)) {
    const jarray array = reinterpret_cast<jarray>(cpu.ReadX(1));
    jboolean is_copy = JNI_FALSE;
    const uint64_t is_copy_address = cpu.ReadX(2);
    void* host = Env()->functions->GetPrimitiveArrayCritical(
        Env(), array, is_copy_address != 0 ? &is_copy : nullptr);
    if (host == nullptr) {
      cpu.SetReturnValue(0);
      return true;
    }
    if (is_copy_address != 0) {
      runtime_->address_space().WriteU8(
          is_copy_address, static_cast<uint8_t>(is_copy != JNI_FALSE ? 1 : 0));
    }
    char kind = 0;
    auto* object = reinterpret_cast<runtime::VArray*>(
        DecodeJObject(Env(), reinterpret_cast<jobject>(array)));
    if (object != nullptr && object->klass != nullptr &&
        object->klass->descriptor.size() > 1) {
      kind = object->klass->descriptor[1];
    }
    size_t element_size = 0;
    for (const TypeSlot& type : types) {
      if (type.kind == kind) element_size = type.element_size;
    }
    if (element_size == 0) {
      Env()->functions->ReleasePrimitiveArrayCritical(Env(), array, host,
                                                     JNI_ABORT);
      if (error != nullptr) *error = "nativevm: unknown primitive array type";
      return false;
    }
    const size_t bytes =
        static_cast<size_t>(Env()->functions->GetArrayLength(Env(), array)) *
        element_size;
    const size_t allocation_size = bytes == 0 ? 1 : bytes;
    const uint64_t guest_address =
        runtime_->AllocateGuestMemory(allocation_size, 8, error);
    if (guest_address == 0) {
      Env()->functions->ReleasePrimitiveArrayCritical(Env(), array, host,
                                                     JNI_ABORT);
      cpu.SetReturnValue(0);
      return true;
    }
    runtime_->address_space().Write(guest_address, host, bytes);
    borrowed_arrays_[guest_address] =
        BorrowedArray{reinterpret_cast<uint64_t>(host), cpu.ReadX(1),
                      allocation_size, bytes, kind, true};
    cpu.SetReturnValue(guest_address);
    return true;
  }
  if (offset == offsetof(JNINativeInterface, ReleasePrimitiveArrayCritical)) {
    auto borrowed = borrowed_arrays_.find(cpu.ReadX(2));
    if (borrowed == borrowed_arrays_.end() || !borrowed->second.critical) {
      cpu.SetReturnValue(0);
      return true;
    }
    const jint mode = static_cast<jint>(cpu.ReadX(3));
    // ART 的 GetPrimitiveArrayCritical 直接返回数组数据指针（isCopy=false），
    // 临界区内对返回地址的写入立即落在真实数组上；Release 的 mode（包括
    // JNI_ABORT）都不丢弃这些写入。宿主桥接里返回的是 guest 内存副本，
    // 因此必须无条件同步回宿主数组，否则 native 以 JNI_ABORT 释放时
    // （libzstd 的 compressStream/flushEndStream 即如此）输出会全部丢失。
    if (borrowed->second.bytes != 0) {
      runtime_->address_space().Read(
          cpu.ReadX(2), reinterpret_cast<void*>(borrowed->second.host),
          borrowed->second.bytes);
    }
    Env()->functions->ReleasePrimitiveArrayCritical(
        Env(), reinterpret_cast<jarray>(borrowed->second.object),
        reinterpret_cast<void*>(borrowed->second.host), mode);
    if (mode != JNI_COMMIT) {
      runtime_->ReleaseGuestMemory(cpu.ReadX(2));
      borrowed_arrays_.erase(borrowed);
    }
    cpu.SetReturnValue(0);
    return true;
  }
  return false;
}

bool GuestNativeJniRuntime::DispatchPlatformSymbol(
    const std::string& name, nativevm::A64Cpu& cpu, bool* handled,
    std::string* error) {
  if (handled == nullptr) return false;
  *handled = false;
  if (name != "AndroidBitmap_getInfo" &&
      name != "AndroidBitmap_lockPixels" &&
      name != "AndroidBitmap_unlockPixels") {
    return true;
  }
  *handled = true;
  constexpr int32_t kSuccess = 0;
  constexpr int32_t kBadParameter = -1;
  constexpr int32_t kAllocationFailed = -3;
  auto finish = [&](int32_t result) {
    cpu.SetReturnValue(static_cast<uint64_t>(static_cast<int64_t>(result)));
    return true;
  };
  ObjHeader* decoded = DecodeJObject(
      Env(), reinterpret_cast<jobject>(cpu.ReadX(1)));
  auto* bitmap = reinterpret_cast<runtime::VObject*>(decoded);
  if (bitmap == nullptr || bitmap->klass == nullptr) {
    return finish(kBadParameter);
  }
  int32_t width = 0;
  int32_t height = 0;
  bool recycled = false;
  bool has_alpha = true;
  int64_t pixel_pointer = 0;
  int32_t pixel_capacity = 0;
  if (!ReadObjectField(bitmap, "mWidth", &width) ||
      !ReadObjectField(bitmap, "mHeight", &height) ||
      !ReadObjectField(bitmap, "mRecycled", &recycled) ||
      !ReadObjectField(bitmap, "mHasAlpha", &has_alpha) ||
      !ReadObjectField(bitmap, "mPixels", &pixel_pointer) ||
      !ReadObjectField(bitmap, "mPixelCount", &pixel_capacity) ||
      width < 0 || height < 0 || recycled || pixel_pointer == 0) {
    return finish(kBadParameter);
  }
  int32_t* pixels = reinterpret_cast<int32_t*>(
      static_cast<uintptr_t>(static_cast<uint64_t>(pixel_pointer)));
  const size_t pixel_count = static_cast<size_t>(width) * height;
  if (pixel_count > static_cast<size_t>(pixel_capacity) ||
      pixel_count > std::numeric_limits<size_t>::max() / sizeof(uint32_t)) {
    return finish(kBadParameter);
  }
  const size_t bytes = pixel_count * sizeof(uint32_t);
  GuestAndroidBitmapInfo info{};
  info.width = static_cast<uint32_t>(width);
  info.height = static_cast<uint32_t>(height);
  info.stride = static_cast<uint32_t>(width * sizeof(uint32_t));
  info.format = 1;  // ANDROID_BITMAP_FORMAT_RGBA_8888
  info.flags = has_alpha ? 0u : 1u;
  if (name == "AndroidBitmap_getInfo") {
    const uint64_t info_address = cpu.ReadX(2);
    if (info_address == 0 ||
        !runtime_->address_space().Write(info_address, &info, sizeof(info))) {
      return finish(kBadParameter);
    }
    return finish(kSuccess);
  }
  if (name == "AndroidBitmap_lockPixels") {
    const uint64_t address_output = cpu.ReadX(2);
    if (address_output == 0 || bitmap_locks_.find(decoded) != bitmap_locks_.end()) {
      return finish(kBadParameter);
    }
    const size_t allocation_size = bytes == 0 ? 1 : bytes;
    const uint64_t guest_pixels =
        runtime_->AllocateGuestMemory(allocation_size, 16, error);
    if (guest_pixels == 0) return finish(kAllocationFailed);
    std::vector<uint32_t> packed_pixels(pixel_count);
    if (bytes != 0) {
      std::memcpy(packed_pixels.data(), pixels, bytes);
      // 像素内存为 little-endian ARGB（字节序 B,G,R,A）；NDK
      // ANDROID_BITMAP_FORMAT_RGBA_8888 的字节序为 R,G,B,A。
      for (uint32_t& pixel : packed_pixels) {
        pixel = (pixel & 0xFF00FF00u) |
                ((pixel & 0x00FF0000u) >> 16) |
                ((pixel & 0x000000FFu) << 16);
      }
    }
    if ((bytes != 0 && !runtime_->address_space().Write(
                           guest_pixels, packed_pixels.data(), bytes)) ||
        !runtime_->address_space().WriteU64(address_output, guest_pixels)) {
      runtime_->ReleaseGuestMemory(guest_pixels);
      return finish(kAllocationFailed);
    }
    bitmap_locks_[decoded] = BitmapLock{bitmap, guest_pixels, allocation_size};
    return finish(kSuccess);
  }
  auto lock = bitmap_locks_.find(decoded);
  if (lock == bitmap_locks_.end()) return finish(kBadParameter);
  std::vector<uint32_t> packed_pixels(pixel_count);
  if (bytes != 0 &&
      !runtime_->address_space().Read(lock->second.guest_pixels,
                                      packed_pixels.data(), bytes)) {
    return finish(kBadParameter);
  }
  if (bytes != 0) {
    int64_t current_pointer = 0;
    int32_t current_capacity = 0;
    if (!ReadObjectField(lock->second.bitmap, "mPixels", &current_pointer) ||
        !ReadObjectField(lock->second.bitmap, "mPixelCount", &current_capacity) ||
        current_pointer == 0 || pixel_count > static_cast<size_t>(current_capacity)) {
      runtime_->ReleaseGuestMemory(lock->second.guest_pixels);
      bitmap_locks_.erase(lock);
      return finish(kBadParameter);
    }
    int32_t* pixels = reinterpret_cast<int32_t*>(
        static_cast<uintptr_t>(static_cast<uint64_t>(current_pointer)));
    for (size_t i = 0; i < pixel_count; ++i) {
      uint32_t pixel = packed_pixels[i];
      pixel = (pixel & 0xFF00FF00u) |
              ((pixel & 0x00FF0000u) >> 16) |
              ((pixel & 0x000000FFu) << 16);
      pixels[i] = static_cast<int32_t>(pixel);
    }
  }
  runtime_->ReleaseGuestMemory(lock->second.guest_pixels);
  bitmap_locks_.erase(lock);
  return finish(kSuccess);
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
#if defined(__ANDROID__)
  const uint32_t cur_flags = NativeCurrentGuestMethodFlags();
  const bool sec_cmd = (cur_flags & kNativeCurrentDoCommand) != 0;
  const bool sg_onload = (cur_flags & kNativeCurrentSgOnLoad) != 0;
  const bool sec_verbose = nestvm::runtime::VerboseDiagnosticsEnabled();
  struct OnLoadCallTrace {
    bool active;
    size_t offset;
    nativevm::A64Cpu& cpu;
    JNIEnv* env;
    ~OnLoadCallTrace() {
      if (!active) return;
      __android_log_print(ANDROID_LOG_INFO, "NestVmJniOnLoadCall",
                          "off=0x%zx ret=0x%llx exc=%d", offset,
                          static_cast<unsigned long long>(cpu.ReadX(0)),
                          static_cast<int>(env->functions->ExceptionCheck(env)));
    }
  } trace{sec_verbose && (cur_flags & kNativeCurrentOnLoad) != 0,
          offset, cpu, Env()};
  (void)trace;
  if (sec_verbose && (sec_cmd || sg_onload)) {
    char extra[384];
    extra[0] = '\0';
    if (offset == offsetof(JNINativeInterface, FindClass) ||
        offset == offsetof(JNINativeInterface, NewStringUTF)) {
      const std::string str = GuestString(cpu.ReadX(1));
      std::snprintf(extra, sizeof(extra), " str=%.160s", str.c_str());
    } else if (offset == offsetof(JNINativeInterface, GetMethodID) ||
               offset == offsetof(JNINativeInterface, GetStaticMethodID) ||
               offset == offsetof(JNINativeInterface, GetFieldID) ||
               offset == offsetof(JNINativeInterface, GetStaticFieldID)) {
      const uint64_t name_arg = offset == offsetof(JNINativeInterface, GetStaticMethodID) ? 2 : 2;
      const uint64_t sig_arg = 3;
      const std::string name = GuestString(cpu.ReadX(name_arg));
      const std::string sig = GuestString(cpu.ReadX(sig_arg));
      std::snprintf(extra, sizeof(extra), " name=%.80s sig=%.120s",
                    name.c_str(), sig.c_str());
    }
    const std::string cur_method =
        sg_onload ? NativeCurrentGuestMethod() : std::string();
    __android_log_print(ANDROID_LOG_INFO,
                        sg_onload ? "NestVmSecOnLoad" : "NestVmSecJniCall",
                        "off=%zu a1=%llx a2=%llx a3=%llx a4=%llx%s%s",
                        offset,
                        static_cast<unsigned long long>(cpu.ReadX(1)),
                        static_cast<unsigned long long>(cpu.ReadX(2)),
                        static_cast<unsigned long long>(cpu.ReadX(3)),
                        static_cast<unsigned long long>(cpu.ReadX(4)), extra,
                        sg_onload ? (" cur=" + cur_method).c_str() : "");
  }
#endif
  std::string call_error;
  if (DispatchMethodCall(offset, cpu, &call_error)) {
    if (sec_verbose && sec_cmd &&
        (offset == offsetof(JNINativeInterface, CallStaticBooleanMethod) ||
         offset == offsetof(JNINativeInterface, CallStaticIntMethod) ||
         offset == offsetof(JNINativeInterface, CallIntMethod) ||
         offset == offsetof(JNINativeInterface, CallObjectMethod) ||
         offset == offsetof(JNINativeInterface, NewObject))) {
      __android_log_print(ANDROID_LOG_INFO, "NestVmSecJniRet", "off=%zu ret=%llx",
                          offset, static_cast<unsigned long long>(cpu.ReadX(0)));
    }
    return true;
  }
  if (!call_error.empty()) {
    if (error != nullptr) *error = std::move(call_error);
    return false;
  }
  std::string array_error;
  if (DispatchArrayAccess(offset, cpu, &array_error)) return true;
  if (!array_error.empty()) {
    if (error != nullptr) *error = std::move(array_error);
    return false;
  }
  JNIEnv* host_env = Env();
#define COPY_STRING_TO_GUEST(host_address, bytes, kind_value, object_value)    \
  [&]() -> uint64_t {                                                        \
    const uint64_t allocation_size = (bytes) == 0 ? 1 : (bytes);              \
    const uint64_t guest_address =                                            \
        runtime_->AllocateGuestMemory(allocation_size, 8, error);             \
    if (guest_address == 0) return 0;                                         \
    if ((bytes) != 0 &&                                                       \
        !runtime_->address_space().Write(guest_address,                       \
                                          reinterpret_cast<const void*>(       \
                                              host_address),                  \
                                          (bytes))) {                          \
      runtime_->ReleaseGuestMemory(guest_address);                            \
      return 0;                                                               \
    }                                                                         \
    borrowed_strings_[guest_address] =                                        \
        BorrowedString{kind_value, reinterpret_cast<uint64_t>(host_address),  \
                       (object_value), allocation_size};                      \
    return guest_address;                                                     \
  }()
#define JNI_GET_FIELD_INT(name, receiver)                                     \
  case offsetof(JNINativeInterface, name):                                    \
    cpu.SetReturnValue(static_cast<uint64_t>(Env()->functions->name(           \
        host_env, reinterpret_cast<receiver>(cpu.ReadX(1)),                   \
        reinterpret_cast<jfieldID>(cpu.ReadX(2)))));                          \
    return true
#define JNI_SET_FIELD(name, receiver)                                         \
  case offsetof(JNINativeInterface, name):                                    \
    Env()->functions->name(host_env,                                           \
                          reinterpret_cast<receiver>(cpu.ReadX(1)),            \
                          reinterpret_cast<jfieldID>(cpu.ReadX(2)),            \
                          cpu.ReadX(3));                                       \
    cpu.SetReturnValue(0);                                                     \
    return true
#define JNI_GET_REGION(name, array_type, element_type)                        \
  case offsetof(JNINativeInterface, name):                                    \
    Env()->functions->name(                                                    \
        host_env, reinterpret_cast<array_type>(cpu.ReadX(1)),                 \
        static_cast<jsize>(cpu.ReadX(2)), static_cast<jsize>(cpu.ReadX(3)),   \
        reinterpret_cast<element_type>(cpu.ReadX(4)));                        \
    cpu.SetReturnValue(0);                                                     \
    return true
#define JNI_SET_REGION(name, array_type, element_type)                        \
  case offsetof(JNINativeInterface, name):                                    \
    Env()->functions->name(                                                    \
        host_env, reinterpret_cast<array_type>(cpu.ReadX(1)),                 \
        static_cast<jsize>(cpu.ReadX(2)), static_cast<jsize>(cpu.ReadX(3)),   \
        reinterpret_cast<element_type>(cpu.ReadX(4)));                        \
    cpu.SetReturnValue(0);                                                     \
    return true
  switch (offset) {
    case offsetof(JNINativeInterface, GetVersion):
      cpu.SetReturnValue(JNI_VERSION_1_6);
      return true;
    case offsetof(JNINativeInterface, DefineClass): {
      // guest 字符串指针不可直接当 host const char* 用（可能跨映射页，
      // 末尾字节被截断）；统一按 address_space 读取为 NUL 结尾拷贝。
      const std::string dc_name = GuestString(cpu.ReadX(1));
      cpu.SetReturnValue(reinterpret_cast<uint64_t>(
          Env()->functions->DefineClass(
              host_env, dc_name.c_str(),
              reinterpret_cast<jobject>(cpu.ReadX(2)),
              reinterpret_cast<const jbyte*>(cpu.ReadX(3)),
              static_cast<jsize>(cpu.ReadX(4)))));
      return true;
    }
    case offsetof(JNINativeInterface, FindClass): {
      const std::string gc_name = GuestString(cpu.ReadX(1));
      const char* name = gc_name.c_str();
      jclass found = Env()->functions->FindClass(host_env, name);
#if defined(__ANDROID__)
      if (found == nullptr) {
        NESTVM_DEBUG_LOGI("NestVmFindClass",
                            "miss %s", GuestString(cpu.ReadX(1)).c_str());
      }
#endif
      cpu.SetReturnValue(reinterpret_cast<uint64_t>(found));
      return true;
    }
    case offsetof(JNINativeInterface, FromReflectedMethod):
      cpu.SetReturnValue(reinterpret_cast<uint64_t>(
          Env()->functions->FromReflectedMethod(
              host_env, reinterpret_cast<jobject>(cpu.ReadX(1)))));
      return true;
    case offsetof(JNINativeInterface, FromReflectedField):
      cpu.SetReturnValue(reinterpret_cast<uint64_t>(
          Env()->functions->FromReflectedField(
              host_env, reinterpret_cast<jobject>(cpu.ReadX(1)))));
      return true;
    case offsetof(JNINativeInterface, ToReflectedMethod):
      cpu.SetReturnValue(reinterpret_cast<uint64_t>(
          Env()->functions->ToReflectedMethod(
              host_env, reinterpret_cast<jclass>(cpu.ReadX(1)),
              reinterpret_cast<jmethodID>(cpu.ReadX(2)),
              static_cast<jboolean>(cpu.ReadX(3)))));
      return true;
    case offsetof(JNINativeInterface, GetSuperclass):
      cpu.SetReturnValue(reinterpret_cast<uint64_t>(
          Env()->functions->GetSuperclass(
              host_env, reinterpret_cast<jclass>(cpu.ReadX(1)))));
      return true;
    case offsetof(JNINativeInterface, IsAssignableFrom):
      cpu.SetReturnValue(Env()->functions->IsAssignableFrom(
          host_env, reinterpret_cast<jclass>(cpu.ReadX(1)),
          reinterpret_cast<jclass>(cpu.ReadX(2))));
      return true;
    case offsetof(JNINativeInterface, ToReflectedField):
      cpu.SetReturnValue(reinterpret_cast<uint64_t>(
          Env()->functions->ToReflectedField(
              host_env, reinterpret_cast<jclass>(cpu.ReadX(1)),
              reinterpret_cast<jfieldID>(cpu.ReadX(2)),
              static_cast<jboolean>(cpu.ReadX(3)))));
      return true;
    case offsetof(JNINativeInterface, Throw):
      cpu.SetReturnValue(Env()->functions->Throw(
          host_env, reinterpret_cast<jthrowable>(cpu.ReadX(1))));
      return true;
    case offsetof(JNINativeInterface, ThrowNew): {
      const std::string tn_msg = GuestString(cpu.ReadX(2));
      cpu.SetReturnValue(static_cast<uint64_t>(Env()->functions->ThrowNew(
          host_env, reinterpret_cast<jclass>(cpu.ReadX(1)), tn_msg.c_str())));
      return true;
    }
    case offsetof(JNINativeInterface, ExceptionCheck): {
      const jboolean has = Env()->functions->ExceptionCheck(host_env);
      if (has) {
        static std::atomic<int> exc_logs{0};
        if (exc_logs.fetch_add(1) < 120) {
          const char* cls = "?";
          if (Env()->vmstate && Env()->vmstate->pending_exception &&
              Env()->vmstate->pending_exception->klass) {
            cls = Env()->vmstate->pending_exception->klass->descriptor.c_str();
          }
          const std::string desc = Env()->vmstate && Env()->vmstate->pending_exception
              ? nestvm::diagnostics::DescribeGuestException(Env()->vmstate->pending_exception.get())
              : std::string();
          __android_log_print(ANDROID_LOG_INFO, "NestVmJniExc",
                              "tid=%d exc=%s msg=%.220s", (int)::gettid(), cls, desc.c_str());
        }
      }
      cpu.SetReturnValue(has);
      return true;
    }
    case offsetof(JNINativeInterface, ExceptionOccurred):
      cpu.SetReturnValue(reinterpret_cast<uint64_t>(
          Env()->functions->ExceptionOccurred(host_env)));
      return true;
    case offsetof(JNINativeInterface, ExceptionDescribe):
      Env()->functions->ExceptionDescribe(host_env);
      cpu.SetReturnValue(0);
      return true;
    case offsetof(JNINativeInterface, ExceptionClear):
      Env()->functions->ExceptionClear(host_env);
      cpu.SetReturnValue(0);
      return true;
    case offsetof(JNINativeInterface, FatalError):
      if (error != nullptr) *error = "nativevm: Guest JNI FatalError";
      return false;
    case offsetof(JNINativeInterface, PushLocalFrame):
      cpu.SetReturnValue(Env()->functions->PushLocalFrame(
          host_env, static_cast<jint>(cpu.ReadX(1))));
      return true;
    case offsetof(JNINativeInterface, PopLocalFrame):
      cpu.SetReturnValue(reinterpret_cast<uint64_t>(
          Env()->functions->PopLocalFrame(
              host_env, reinterpret_cast<jobject>(cpu.ReadX(1)))));
      return true;
    case offsetof(JNINativeInterface, NewGlobalRef):
      cpu.SetReturnValue(reinterpret_cast<uint64_t>(
          Env()->functions->NewGlobalRef(
              host_env, reinterpret_cast<jobject>(cpu.ReadX(1)))));
      return true;
    case offsetof(JNINativeInterface, DeleteGlobalRef):
      Env()->functions->DeleteGlobalRef(
          host_env, reinterpret_cast<jobject>(cpu.ReadX(1)));
      cpu.SetReturnValue(0);
      return true;
    case offsetof(JNINativeInterface, DeleteLocalRef):
      Env()->functions->DeleteLocalRef(host_env,
                                      reinterpret_cast<jobject>(cpu.ReadX(1)));
      cpu.SetReturnValue(0);
      return true;
    case offsetof(JNINativeInterface, IsSameObject):
      cpu.SetReturnValue(Env()->functions->IsSameObject(
          host_env, reinterpret_cast<jobject>(cpu.ReadX(1)),
          reinterpret_cast<jobject>(cpu.ReadX(2))));
      return true;
    case offsetof(JNINativeInterface, NewLocalRef):
      cpu.SetReturnValue(reinterpret_cast<uint64_t>(
          Env()->functions->NewLocalRef(
              host_env, reinterpret_cast<jobject>(cpu.ReadX(1)))));
      return true;
    case offsetof(JNINativeInterface, EnsureLocalCapacity):
      cpu.SetReturnValue(Env()->functions->EnsureLocalCapacity(
          host_env, static_cast<jint>(cpu.ReadX(1))));
      return true;
    case offsetof(JNINativeInterface, AllocObject):
      cpu.SetReturnValue(reinterpret_cast<uint64_t>(
          Env()->functions->AllocObject(
              host_env, reinterpret_cast<jclass>(cpu.ReadX(1)))));
      return true;
    case offsetof(JNINativeInterface, GetObjectClass):
      cpu.SetReturnValue(reinterpret_cast<uint64_t>(
          Env()->functions->GetObjectClass(
              host_env, reinterpret_cast<jobject>(cpu.ReadX(1)))));
      return true;
    case offsetof(JNINativeInterface, IsInstanceOf):
      cpu.SetReturnValue(Env()->functions->IsInstanceOf(
          host_env, reinterpret_cast<jobject>(cpu.ReadX(1)),
          reinterpret_cast<jclass>(cpu.ReadX(2))));
      return true;
    case offsetof(JNINativeInterface, GetMethodID): {
      const std::string gm_name = GuestString(cpu.ReadX(2));
      const std::string gm_sig = GuestString(cpu.ReadX(3));
      cpu.SetReturnValue(reinterpret_cast<uint64_t>(
          Env()->functions->GetMethodID(
              host_env, reinterpret_cast<jclass>(cpu.ReadX(1)),
              gm_name.c_str(), gm_sig.c_str())));
      return true;
    }
    case offsetof(JNINativeInterface, GetFieldID): {
      const std::string gf_name = GuestString(cpu.ReadX(2));
      const std::string gf_sig = GuestString(cpu.ReadX(3));
      cpu.SetReturnValue(reinterpret_cast<uint64_t>(
          Env()->functions->GetFieldID(
              host_env, reinterpret_cast<jclass>(cpu.ReadX(1)),
              gf_name.c_str(), gf_sig.c_str())));
      return true;
    }
    case offsetof(JNINativeInterface, GetStaticFieldID): {
      const std::string gsf_name = GuestString(cpu.ReadX(2));
      const std::string gsf_sig = GuestString(cpu.ReadX(3));
      cpu.SetReturnValue(reinterpret_cast<uint64_t>(
          Env()->functions->GetStaticFieldID(
              host_env, reinterpret_cast<jclass>(cpu.ReadX(1)),
              gsf_name.c_str(), gsf_sig.c_str())));
      return true;
    }
    case offsetof(JNINativeInterface, GetObjectField):
      cpu.SetReturnValue(reinterpret_cast<uint64_t>(
          Env()->functions->GetObjectField(
              host_env, reinterpret_cast<jobject>(cpu.ReadX(1)),
              reinterpret_cast<jfieldID>(cpu.ReadX(2)))));
      return true;
    JNI_GET_FIELD_INT(GetBooleanField, jobject);
    JNI_GET_FIELD_INT(GetByteField, jobject);
    JNI_GET_FIELD_INT(GetCharField, jobject);
    JNI_GET_FIELD_INT(GetShortField, jobject);
    JNI_GET_FIELD_INT(GetIntField, jobject);
    JNI_GET_FIELD_INT(GetLongField, jobject);
    case offsetof(JNINativeInterface, GetFloatField):
      cpu.SetFloatReturn(Env()->functions->GetFloatField(
          host_env, reinterpret_cast<jobject>(cpu.ReadX(1)),
          reinterpret_cast<jfieldID>(cpu.ReadX(2))));
      return true;
    case offsetof(JNINativeInterface, GetDoubleField):
      cpu.SetDoubleReturn(Env()->functions->GetDoubleField(
          host_env, reinterpret_cast<jobject>(cpu.ReadX(1)),
          reinterpret_cast<jfieldID>(cpu.ReadX(2))));
      return true;
    case offsetof(JNINativeInterface, SetObjectField):
      Env()->functions->SetObjectField(
          host_env, reinterpret_cast<jobject>(cpu.ReadX(1)),
          reinterpret_cast<jfieldID>(cpu.ReadX(2)),
          reinterpret_cast<jobject>(cpu.ReadX(3)));
      cpu.SetReturnValue(0);
      return true;
    JNI_SET_FIELD(SetBooleanField, jobject);
    JNI_SET_FIELD(SetByteField, jobject);
    JNI_SET_FIELD(SetCharField, jobject);
    JNI_SET_FIELD(SetShortField, jobject);
    JNI_SET_FIELD(SetIntField, jobject);
    JNI_SET_FIELD(SetLongField, jobject);
    case offsetof(JNINativeInterface, SetFloatField): {
      Env()->functions->SetFloatField(
          host_env, reinterpret_cast<jobject>(cpu.ReadX(1)),
          reinterpret_cast<jfieldID>(cpu.ReadX(2)), cpu.ReadFloat(0));
      cpu.SetReturnValue(0);
      return true;
    }
    case offsetof(JNINativeInterface, SetDoubleField): {
      Env()->functions->SetDoubleField(
          host_env, reinterpret_cast<jobject>(cpu.ReadX(1)),
          reinterpret_cast<jfieldID>(cpu.ReadX(2)), cpu.ReadDouble(0));
      cpu.SetReturnValue(0);
      return true;
    }
    case offsetof(JNINativeInterface, GetStaticObjectField):
      cpu.SetReturnValue(reinterpret_cast<uint64_t>(
          Env()->functions->GetStaticObjectField(
              host_env, reinterpret_cast<jclass>(cpu.ReadX(1)),
              reinterpret_cast<jfieldID>(cpu.ReadX(2)))));
      return true;
    JNI_GET_FIELD_INT(GetStaticBooleanField, jclass);
    JNI_GET_FIELD_INT(GetStaticByteField, jclass);
    JNI_GET_FIELD_INT(GetStaticCharField, jclass);
    JNI_GET_FIELD_INT(GetStaticShortField, jclass);
    JNI_GET_FIELD_INT(GetStaticIntField, jclass);
    JNI_GET_FIELD_INT(GetStaticLongField, jclass);
    case offsetof(JNINativeInterface, GetStaticFloatField):
      cpu.SetFloatReturn(Env()->functions->GetStaticFloatField(
          host_env, reinterpret_cast<jclass>(cpu.ReadX(1)),
          reinterpret_cast<jfieldID>(cpu.ReadX(2))));
      return true;
    case offsetof(JNINativeInterface, GetStaticDoubleField):
      cpu.SetDoubleReturn(Env()->functions->GetStaticDoubleField(
          host_env, reinterpret_cast<jclass>(cpu.ReadX(1)),
          reinterpret_cast<jfieldID>(cpu.ReadX(2))));
      return true;
    case offsetof(JNINativeInterface, SetStaticObjectField):
      Env()->functions->SetStaticObjectField(
          host_env, reinterpret_cast<jclass>(cpu.ReadX(1)),
          reinterpret_cast<jfieldID>(cpu.ReadX(2)),
          reinterpret_cast<jobject>(cpu.ReadX(3)));
      cpu.SetReturnValue(0);
      return true;
    JNI_SET_FIELD(SetStaticBooleanField, jclass);
    JNI_SET_FIELD(SetStaticByteField, jclass);
    JNI_SET_FIELD(SetStaticCharField, jclass);
    JNI_SET_FIELD(SetStaticShortField, jclass);
    JNI_SET_FIELD(SetStaticIntField, jclass);
    JNI_SET_FIELD(SetStaticLongField, jclass);
    case offsetof(JNINativeInterface, SetStaticFloatField): {
      Env()->functions->SetStaticFloatField(
          host_env, reinterpret_cast<jclass>(cpu.ReadX(1)),
          reinterpret_cast<jfieldID>(cpu.ReadX(2)), cpu.ReadFloat(0));
      cpu.SetReturnValue(0);
      return true;
    }
    case offsetof(JNINativeInterface, SetStaticDoubleField): {
      Env()->functions->SetStaticDoubleField(
          host_env, reinterpret_cast<jclass>(cpu.ReadX(1)),
          reinterpret_cast<jfieldID>(cpu.ReadX(2)), cpu.ReadDouble(0));
      cpu.SetReturnValue(0);
      return true;
    }
    case offsetof(JNINativeInterface, NewString):
      cpu.SetReturnValue(reinterpret_cast<uint64_t>(
          Env()->functions->NewString(
              host_env, reinterpret_cast<const jchar*>(cpu.ReadX(1)),
              static_cast<jsize>(cpu.ReadX(2)))));
      return true;
    case offsetof(JNINativeInterface, GetStringLength):
      cpu.SetReturnValue(Env()->functions->GetStringLength(
          host_env, reinterpret_cast<jstring>(cpu.ReadX(1))));
      return true;
    case offsetof(JNINativeInterface, GetStringChars): {
      const jstring string =
          reinterpret_cast<jstring>(cpu.ReadX(1));
      const jchar* host_chars =
          Env()->functions->GetStringChars(
              host_env, string, reinterpret_cast<jboolean*>(cpu.ReadX(2)));
      if (host_chars == nullptr) {
        cpu.SetReturnValue(0);
        return true;
      }
      const size_t bytes =
          static_cast<size_t>(Env()->functions->GetStringLength(host_env, string)) *
          sizeof(jchar);
      cpu.SetReturnValue(COPY_STRING_TO_GUEST(
          host_chars, bytes, BorrowedStringKind::kChars, cpu.ReadX(1)));
      return true;
    }
    case offsetof(JNINativeInterface, ReleaseStringChars): {
      auto borrowed = borrowed_strings_.find(cpu.ReadX(2));
      if (borrowed != borrowed_strings_.end() &&
          borrowed->second.kind == BorrowedStringKind::kChars) {
        Env()->functions->ReleaseStringChars(
            host_env, reinterpret_cast<jstring>(borrowed->second.object),
            reinterpret_cast<const jchar*>(borrowed->second.host));
        runtime_->ReleaseGuestMemory(cpu.ReadX(2));
        borrowed_strings_.erase(borrowed);
      }
      cpu.SetReturnValue(0);
      return true;
    }
    case offsetof(JNINativeInterface, NewStringUTF): {
      const std::string ns_utf = GuestString(cpu.ReadX(1));
      cpu.SetReturnValue(reinterpret_cast<uint64_t>(
          Env()->functions->NewStringUTF(host_env, ns_utf.c_str())));
      return true;
    }
    case offsetof(JNINativeInterface, GetStringUTFLength):
      cpu.SetReturnValue(Env()->functions->GetStringUTFLength(
          host_env, reinterpret_cast<jstring>(cpu.ReadX(1))));
      return true;
    case offsetof(JNINativeInterface, GetStringUTFChars): {
      const jstring string =
          reinterpret_cast<jstring>(cpu.ReadX(1));
      const char* host_chars =
          Env()->functions->GetStringUTFChars(
              host_env, string, reinterpret_cast<jboolean*>(cpu.ReadX(2)));
      if (host_chars == nullptr) {
        cpu.SetReturnValue(0);
        return true;
      }
      cpu.SetReturnValue(COPY_STRING_TO_GUEST(
          host_chars, std::strlen(host_chars) + 1,
          BorrowedStringKind::kUtfChars, cpu.ReadX(1)));
      return true;
    }
    case offsetof(JNINativeInterface, ReleaseStringUTFChars): {
      auto borrowed = borrowed_strings_.find(cpu.ReadX(2));
      if (borrowed != borrowed_strings_.end() &&
          borrowed->second.kind == BorrowedStringKind::kUtfChars) {
        Env()->functions->ReleaseStringUTFChars(
            host_env, reinterpret_cast<jstring>(borrowed->second.object),
            reinterpret_cast<const char*>(borrowed->second.host));
        runtime_->ReleaseGuestMemory(cpu.ReadX(2));
        borrowed_strings_.erase(borrowed);
      }
      cpu.SetReturnValue(0);
      return true;
    }
    case offsetof(JNINativeInterface, GetStringRegion):
      Env()->functions->GetStringRegion(
          host_env, reinterpret_cast<jstring>(cpu.ReadX(1)),
          static_cast<jsize>(cpu.ReadX(2)), static_cast<jsize>(cpu.ReadX(3)),
          reinterpret_cast<jchar*>(cpu.ReadX(4)));
      cpu.SetReturnValue(0);
      return true;
    case offsetof(JNINativeInterface, GetStringUTFRegion):
      Env()->functions->GetStringUTFRegion(
          host_env, reinterpret_cast<jstring>(cpu.ReadX(1)),
          static_cast<jsize>(cpu.ReadX(2)), static_cast<jsize>(cpu.ReadX(3)),
          reinterpret_cast<char*>(cpu.ReadX(4)));
      cpu.SetReturnValue(0);
      return true;
    case offsetof(JNINativeInterface, GetArrayLength):
      cpu.SetReturnValue(Env()->functions->GetArrayLength(
          host_env, reinterpret_cast<jarray>(cpu.ReadX(1))));
      return true;
    case offsetof(JNINativeInterface, NewByteArray):
      cpu.SetReturnValue(reinterpret_cast<uint64_t>(
          Env()->functions->NewByteArray(host_env, static_cast<jsize>(cpu.ReadX(1)))));
      return true;
    case offsetof(JNINativeInterface, NewObjectArray):
      cpu.SetReturnValue(reinterpret_cast<uint64_t>(
          Env()->functions->NewObjectArray(
              host_env, static_cast<jsize>(cpu.ReadX(1)),
              reinterpret_cast<jclass>(cpu.ReadX(2)),
              reinterpret_cast<jobject>(cpu.ReadX(3)))));
      return true;
    case offsetof(JNINativeInterface, GetObjectArrayElement):
      cpu.SetReturnValue(reinterpret_cast<uint64_t>(
          Env()->functions->GetObjectArrayElement(
              host_env, reinterpret_cast<jobjectArray>(cpu.ReadX(1)),
              static_cast<jsize>(cpu.ReadX(2)))));
      return true;
    case offsetof(JNINativeInterface, SetObjectArrayElement):
      Env()->functions->SetObjectArrayElement(
          host_env, reinterpret_cast<jobjectArray>(cpu.ReadX(1)),
          static_cast<jsize>(cpu.ReadX(2)),
          reinterpret_cast<jobject>(cpu.ReadX(3)));
      cpu.SetReturnValue(0);
      return true;
    case offsetof(JNINativeInterface, NewBooleanArray):
      cpu.SetReturnValue(reinterpret_cast<uint64_t>(
          Env()->functions->NewBooleanArray(
              host_env, static_cast<jsize>(cpu.ReadX(1)))));
      return true;
    case offsetof(JNINativeInterface, NewCharArray):
      cpu.SetReturnValue(reinterpret_cast<uint64_t>(
          Env()->functions->NewCharArray(
              host_env, static_cast<jsize>(cpu.ReadX(1)))));
      return true;
    case offsetof(JNINativeInterface, NewShortArray):
      cpu.SetReturnValue(reinterpret_cast<uint64_t>(
          Env()->functions->NewShortArray(
              host_env, static_cast<jsize>(cpu.ReadX(1)))));
      return true;
    case offsetof(JNINativeInterface, NewIntArray):
      cpu.SetReturnValue(reinterpret_cast<uint64_t>(
          Env()->functions->NewIntArray(
              host_env, static_cast<jsize>(cpu.ReadX(1)))));
      return true;
    case offsetof(JNINativeInterface, NewLongArray):
      cpu.SetReturnValue(reinterpret_cast<uint64_t>(
          Env()->functions->NewLongArray(
              host_env, static_cast<jsize>(cpu.ReadX(1)))));
      return true;
    case offsetof(JNINativeInterface, NewFloatArray):
      cpu.SetReturnValue(reinterpret_cast<uint64_t>(
          Env()->functions->NewFloatArray(
              host_env, static_cast<jsize>(cpu.ReadX(1)))));
      return true;
    case offsetof(JNINativeInterface, NewDoubleArray):
      cpu.SetReturnValue(reinterpret_cast<uint64_t>(
          Env()->functions->NewDoubleArray(
              host_env, static_cast<jsize>(cpu.ReadX(1)))));
      return true;
    JNI_GET_REGION(GetBooleanArrayRegion, jbooleanArray, jboolean*);
    JNI_GET_REGION(GetCharArrayRegion, jcharArray, jchar*);
    JNI_GET_REGION(GetShortArrayRegion, jshortArray, jshort*);
    JNI_GET_REGION(GetIntArrayRegion, jintArray, jint*);
    JNI_GET_REGION(GetLongArrayRegion, jlongArray, jlong*);
    JNI_GET_REGION(GetFloatArrayRegion, jfloatArray, jfloat*);
    JNI_GET_REGION(GetDoubleArrayRegion, jdoubleArray, jdouble*);
    JNI_SET_REGION(SetBooleanArrayRegion, jbooleanArray,
                   const jboolean*);
    JNI_SET_REGION(SetCharArrayRegion, jcharArray, const jchar*);
    JNI_SET_REGION(SetShortArrayRegion, jshortArray, const jshort*);
    JNI_SET_REGION(SetIntArrayRegion, jintArray, const jint*);
    JNI_SET_REGION(SetLongArrayRegion, jlongArray, const jlong*);
    JNI_SET_REGION(SetFloatArrayRegion, jfloatArray, const jfloat*);
    JNI_SET_REGION(SetDoubleArrayRegion, jdoubleArray, const jdouble*);
    case offsetof(JNINativeInterface, GetStringCritical): {
      const jstring string =
          reinterpret_cast<jstring>(cpu.ReadX(1));
      const jchar* host_chars =
          Env()->functions->GetStringCritical(
              host_env, string, reinterpret_cast<jboolean*>(cpu.ReadX(2)));
      if (host_chars == nullptr) {
        cpu.SetReturnValue(0);
        return true;
      }
      const size_t bytes =
          static_cast<size_t>(Env()->functions->GetStringLength(host_env, string)) *
          sizeof(jchar);
      cpu.SetReturnValue(COPY_STRING_TO_GUEST(
          host_chars, bytes, BorrowedStringKind::kCriticalChars, cpu.ReadX(1)));
      return true;
    }
    case offsetof(JNINativeInterface, ReleaseStringCritical): {
      auto borrowed = borrowed_strings_.find(cpu.ReadX(2));
      if (borrowed != borrowed_strings_.end() &&
          borrowed->second.kind == BorrowedStringKind::kCriticalChars) {
        Env()->functions->ReleaseStringCritical(
            host_env, reinterpret_cast<jstring>(borrowed->second.object),
            reinterpret_cast<const jchar*>(borrowed->second.host));
        runtime_->ReleaseGuestMemory(cpu.ReadX(2));
        borrowed_strings_.erase(borrowed);
      }
      cpu.SetReturnValue(0);
      return true;
    }
    case offsetof(JNINativeInterface, NewWeakGlobalRef):
      cpu.SetReturnValue(reinterpret_cast<uint64_t>(
          Env()->functions->NewWeakGlobalRef(
              host_env, reinterpret_cast<jobject>(cpu.ReadX(1)))));
      return true;
    case offsetof(JNINativeInterface, DeleteWeakGlobalRef):
      Env()->functions->DeleteWeakGlobalRef(
          host_env, reinterpret_cast<jweak>(cpu.ReadX(1)));
      cpu.SetReturnValue(0);
      return true;
    case offsetof(JNINativeInterface, NewDirectByteBuffer):
      cpu.SetReturnValue(reinterpret_cast<uint64_t>(
          Env()->functions->NewDirectByteBuffer(
              host_env, reinterpret_cast<void*>(cpu.ReadX(1)),
              static_cast<jlong>(cpu.ReadX(2)))));
      return true;
    case offsetof(JNINativeInterface, GetDirectBufferAddress):
      cpu.SetReturnValue(reinterpret_cast<uint64_t>(
          Env()->functions->GetDirectBufferAddress(
              host_env, reinterpret_cast<jobject>(cpu.ReadX(1)))));
      return true;
    case offsetof(JNINativeInterface, GetDirectBufferCapacity):
      cpu.SetReturnValue(static_cast<uint64_t>(
          Env()->functions->GetDirectBufferCapacity(
              host_env, reinterpret_cast<jobject>(cpu.ReadX(1)))));
      return true;
    case offsetof(JNINativeInterface, GetObjectRefType):
      cpu.SetReturnValue(static_cast<uint64_t>(
          Env()->functions->GetObjectRefType(
              host_env, reinterpret_cast<jobject>(cpu.ReadX(1)))));
      return true;
    case offsetof(JNINativeInterface, GetByteArrayRegion):
      Env()->functions->GetByteArrayRegion(
          host_env, reinterpret_cast<jbyteArray>(cpu.ReadX(1)),
          static_cast<jsize>(cpu.ReadX(2)), static_cast<jsize>(cpu.ReadX(3)),
          reinterpret_cast<jbyte*>(cpu.ReadX(4)));
      cpu.SetReturnValue(0);
      return true;
    case offsetof(JNINativeInterface, SetByteArrayRegion):
      Env()->functions->SetByteArrayRegion(
          host_env, reinterpret_cast<jbyteArray>(cpu.ReadX(1)),
          static_cast<jsize>(cpu.ReadX(2)), static_cast<jsize>(cpu.ReadX(3)),
          reinterpret_cast<const jbyte*>(cpu.ReadX(4)));
      cpu.SetReturnValue(0);
      return true;
    case offsetof(JNINativeInterface, GetStaticMethodID): {
      const std::string gsm_name = GuestString(cpu.ReadX(2));
      const std::string gsm_sig = GuestString(cpu.ReadX(3));
      cpu.SetReturnValue(reinterpret_cast<uint64_t>(Env()->functions->GetStaticMethodID(
          host_env, reinterpret_cast<jclass>(cpu.ReadX(1)),
          gsm_name.c_str(), gsm_sig.c_str())));
      return true;
    }
    case offsetof(JNINativeInterface, RegisterNatives):
      cpu.SetReturnValue(RegisterGuestNatives(cpu, error));
      return true;
    case offsetof(JNINativeInterface, UnregisterNatives):
      cpu.SetReturnValue(Env()->functions->UnregisterNatives(
          host_env, reinterpret_cast<jclass>(cpu.ReadX(1))));
      return true;
    case offsetof(JNINativeInterface, MonitorEnter):
      cpu.SetReturnValue(Env()->functions->MonitorEnter(
          host_env, reinterpret_cast<jobject>(cpu.ReadX(1))));
      return true;
    case offsetof(JNINativeInterface, MonitorExit):
      cpu.SetReturnValue(Env()->functions->MonitorExit(
          host_env, reinterpret_cast<jobject>(cpu.ReadX(1))));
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
#undef COPY_STRING_TO_GUEST
#undef JNI_GET_FIELD_INT
#undef JNI_GET_REGION
#undef JNI_SET_FIELD
#undef JNI_SET_REGION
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
              output, runtime_->AttachCurrentGuestThread())) {
        if (error != nullptr) *error = "nativevm: AttachCurrentThread fault";
        return false;
      }
      cpu.SetReturnValue(JNI_OK);
      return true;
    }
    case offsetof(JNIInvokeInterface, DetachCurrentThread):
      cpu.SetReturnValue(runtime_->DetachCurrentGuestThread());
      return true;
    case offsetof(JNIInvokeInterface, GetEnv): {
      const uint64_t output = cpu.ReadX(1);
      if (output == 0) {
        if (error != nullptr) *error = "nativevm: GetEnv output fault";
        return false;
      }
      const bool attached = runtime_->CurrentGuestThreadAttached();
      NESTVM_VERBOSE_LOGI("NestVmJniGetEnv",
                          "attached=%d env=0x%llx ver=0x%x", attached ? 1 : 0,
                          static_cast<unsigned long long>(
                              runtime_->CurrentGuestJniEnv()),
                          static_cast<unsigned>(cpu.ReadX(2)));
      if (!attached) {
        cpu.SetReturnValue(JNI_EDETACHED);
        return true;
      }
      if (!runtime_->address_space().WriteU64(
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

bool GuestNativeJniRuntime::ReadMethodArguments(
    nativevm::A64Cpu& cpu, const VMethod& method, CallStyle style,
    uint64_t va_list, std::vector<jvalue>* arguments, std::string* error) {
  arguments->assign(method.param_types.size(), jvalue{});
  uint64_t stack = cpu.ReadX(31);
  int gp_index = style == CallStyle::kNonvirtual ? 4 : 3;
  int fp_index = 0;
  uint64_t gr_top = 0;
  uint64_t vr_top = 0;
  int32_t gr_offs = 0;
  int32_t vr_offs = 0;
  if (va_list != 0) {
    if (!runtime_->address_space().ReadU64(va_list, &stack) ||
        !runtime_->address_space().ReadU64(va_list + 8, &gr_top) ||
        !runtime_->address_space().ReadU64(va_list + 16, &vr_top) ||
        !runtime_->address_space().ReadU32(
            va_list + 24, reinterpret_cast<uint32_t*>(&gr_offs)) ||
        !runtime_->address_space().ReadU32(
            va_list + 28, reinterpret_cast<uint32_t*>(&vr_offs))) {
      if (error != nullptr) *error = "nativevm: Guest va_list fault";
      return false;
    }
  }

  auto next_gp = [&](uint64_t* value) {
    if (va_list != 0) {
      if (gr_offs >= 0) {
        if (!runtime_->address_space().ReadU64(stack, value)) return false;
        stack += 8;
      } else {
        if (!runtime_->address_space().ReadU64(
                gr_top + static_cast<uint64_t>(gr_offs), value)) {
          return false;
        }
        gr_offs += 8;
      }
      return true;
    }
    if (gp_index < 8) {
      *value = cpu.ReadX(gp_index++);
      return true;
    }
    if (!runtime_->address_space().ReadU64(stack, value)) return false;
    stack += 8;
    return true;
  };
  auto next_fp = [&](uint64_t* value) {
    if (va_list != 0) {
      if (vr_offs >= 0) {
        if (!runtime_->address_space().ReadU64(stack, value)) return false;
        stack += 8;
      } else {
        if (!runtime_->address_space().ReadU64(
                vr_top + static_cast<uint64_t>(vr_offs), value)) {
          return false;
        }
        vr_offs += 16;
      }
      return true;
    }
    if (fp_index < 8) {
      std::memcpy(value, cpu.context().vector[fp_index], sizeof(*value));
      ++fp_index;
      return true;
    }
    if (!runtime_->address_space().ReadU64(stack, value)) return false;
    stack += 8;
    return true;
  };

  for (size_t index = 0; index < method.param_types.size(); ++index) {
    const std::string& type = method.param_types[index];
    const char kind = type.empty() ? 'V' : type[0];
    uint64_t raw = 0;
    if (kind == 'F' || kind == 'D') {
      if (!next_fp(&raw)) {
        if (error != nullptr) *error = "nativevm: Guest JNI argument fault";
        return false;
      }
      if (kind == 'F') {
        double promoted = 0.0;
        std::memcpy(&promoted, &raw, sizeof(promoted));
        (*arguments)[index].f = static_cast<jfloat>(promoted);
      } else {
        std::memcpy(&(*arguments)[index].d, &raw, sizeof(raw));
      }
    } else {
      if (!next_gp(&raw)) {
        if (error != nullptr) *error = "nativevm: Guest JNI argument fault";
        return false;
      }
      switch (kind) {
        case 'J':
          (*arguments)[index].j = static_cast<jlong>(raw);
          break;
        case 'L':
        case '[':
          (*arguments)[index].l = reinterpret_cast<jobject>(raw);
          break;
        default:
          (*arguments)[index].i = static_cast<jint>(raw);
          break;
      }
    }
  }
  return true;
}

bool GuestNativeJniRuntime::InvokeMethod(
    CallStyle style, char return_type, uint64_t object, uint64_t clazz,
    VMethod* method, const std::vector<jvalue>& arguments,
    nativevm::A64Cpu& cpu) {
  const jvalue* values = arguments.empty() ? nullptr : arguments.data();
  auto* table = Env()->functions;
  const nativevm::A64ThreadContext saved_context = cpu.context();
  const auto restore_context = [&] { cpu.context() = saved_context; };
  auto set_integer = [&](auto value) {
    restore_context();
    cpu.SetReturnValue(static_cast<uint64_t>(value));
    return true;
  };
  auto set_object = [&](jobject value) {
    restore_context();
    cpu.SetReturnValue(reinterpret_cast<uint64_t>(value));
    return true;
  };
  auto set_float = [&](jfloat value) {
    restore_context();
    cpu.SetFloatReturn(value);
    return true;
  };
  auto set_double = [&](jdouble value) {
    restore_context();
    cpu.SetDoubleReturn(value);
    return true;
  };
  const jclass klass = reinterpret_cast<jclass>(clazz);
  const jobject receiver = reinterpret_cast<jobject>(object);
  const jmethodID method_id = reinterpret_cast<jmethodID>(method);

  switch (style) {
    case CallStyle::kNewObject:
      // JNI NewObject 的 x1 是 jclass，x2 是 jmethodID；object 参数承载 jclass。
      return set_object(table->NewObjectA(
          Env(), reinterpret_cast<jclass>(object), method_id, values));
    case CallStyle::kVirtual:
      switch (return_type) {
        case 'L':
          return set_object(table->CallObjectMethodA(
              Env(), receiver, method_id, values));
        case 'Z':
          return set_integer(table->CallBooleanMethodA(
              Env(), receiver, method_id, values));
        case 'B':
          return set_integer(
              table->CallByteMethodA(Env(), receiver, method_id, values));
        case 'C':
          return set_integer(
              table->CallCharMethodA(Env(), receiver, method_id, values));
        case 'S':
          return set_integer(
              table->CallShortMethodA(Env(), receiver, method_id, values));
        case 'I':
          return set_integer(
              table->CallIntMethodA(Env(), receiver, method_id, values));
        case 'J':
          return set_integer(
              table->CallLongMethodA(Env(), receiver, method_id, values));
        case 'F':
          return set_float(
              table->CallFloatMethodA(Env(), receiver, method_id, values));
        case 'D':
          return set_double(
              table->CallDoubleMethodA(Env(), receiver, method_id, values));
        default:
          table->CallVoidMethodA(Env(), receiver, method_id, values);
          restore_context();
          cpu.SetReturnValue(0);
          return true;
      }
    case CallStyle::kNonvirtual:
      switch (return_type) {
        case 'L':
          return set_object(table->CallNonvirtualObjectMethodA(
              Env(), receiver, klass, method_id, values));
        case 'Z':
          return set_integer(table->CallNonvirtualBooleanMethodA(
              Env(), receiver, klass, method_id, values));
        case 'B':
          return set_integer(table->CallNonvirtualByteMethodA(
              Env(), receiver, klass, method_id, values));
        case 'C':
          return set_integer(table->CallNonvirtualCharMethodA(
              Env(), receiver, klass, method_id, values));
        case 'S':
          return set_integer(table->CallNonvirtualShortMethodA(
              Env(), receiver, klass, method_id, values));
        case 'I':
          return set_integer(table->CallNonvirtualIntMethodA(
              Env(), receiver, klass, method_id, values));
        case 'J':
          return set_integer(table->CallNonvirtualLongMethodA(
              Env(), receiver, klass, method_id, values));
        case 'F':
          return set_float(table->CallNonvirtualFloatMethodA(
              Env(), receiver, klass, method_id, values));
        case 'D':
          return set_double(table->CallNonvirtualDoubleMethodA(
              Env(), receiver, klass, method_id, values));
        default:
          table->CallNonvirtualVoidMethodA(Env(), receiver, klass, method_id,
                                          values);
          restore_context();
          cpu.SetReturnValue(0);
          return true;
      }
    case CallStyle::kStatic:
      switch (return_type) {
        case 'L':
          return set_object(
              table->CallStaticObjectMethodA(Env(), klass, method_id, values));
        case 'Z':
          return set_integer(table->CallStaticBooleanMethodA(
              Env(), klass, method_id, values));
        case 'B':
          return set_integer(
              table->CallStaticByteMethodA(Env(), klass, method_id, values));
        case 'C':
          return set_integer(
              table->CallStaticCharMethodA(Env(), klass, method_id, values));
        case 'S':
          return set_integer(
              table->CallStaticShortMethodA(Env(), klass, method_id, values));
        case 'I':
          return set_integer(
              table->CallStaticIntMethodA(Env(), klass, method_id, values));
        case 'J':
          return set_integer(
              table->CallStaticLongMethodA(Env(), klass, method_id, values));
        case 'F':
          return set_float(
              table->CallStaticFloatMethodA(Env(), klass, method_id, values));
        case 'D':
          return set_double(
              table->CallStaticDoubleMethodA(Env(), klass, method_id, values));
        default:
          table->CallStaticVoidMethodA(Env(), klass, method_id, values);
          restore_context();
          cpu.SetReturnValue(0);
          return true;
      }
  }
  return false;
}

bool GuestNativeJniRuntime::DispatchMethodCall(size_t offset,
                                                nativevm::A64Cpu& cpu,
                                                std::string* error) {
  struct Slot {
    size_t varargs;
    size_t va;
    size_t array;
    CallStyle style;
    char return_type;
  };
  static const Slot slots[] = {
      {offsetof(JNINativeInterface, NewObject),
       offsetof(JNINativeInterface, NewObjectV),
       offsetof(JNINativeInterface, NewObjectA), CallStyle::kNewObject, 'L'},
      {offsetof(JNINativeInterface, CallObjectMethod),
       offsetof(JNINativeInterface, CallObjectMethodV),
       offsetof(JNINativeInterface, CallObjectMethodA), CallStyle::kVirtual,
       'L'},
      {offsetof(JNINativeInterface, CallBooleanMethod),
       offsetof(JNINativeInterface, CallBooleanMethodV),
       offsetof(JNINativeInterface, CallBooleanMethodA), CallStyle::kVirtual,
       'Z'},
      {offsetof(JNINativeInterface, CallByteMethod),
       offsetof(JNINativeInterface, CallByteMethodV),
       offsetof(JNINativeInterface, CallByteMethodA), CallStyle::kVirtual,
       'B'},
      {offsetof(JNINativeInterface, CallCharMethod),
       offsetof(JNINativeInterface, CallCharMethodV),
       offsetof(JNINativeInterface, CallCharMethodA), CallStyle::kVirtual,
       'C'},
      {offsetof(JNINativeInterface, CallShortMethod),
       offsetof(JNINativeInterface, CallShortMethodV),
       offsetof(JNINativeInterface, CallShortMethodA), CallStyle::kVirtual,
       'S'},
      {offsetof(JNINativeInterface, CallIntMethod),
       offsetof(JNINativeInterface, CallIntMethodV),
       offsetof(JNINativeInterface, CallIntMethodA), CallStyle::kVirtual, 'I'},
      {offsetof(JNINativeInterface, CallLongMethod),
       offsetof(JNINativeInterface, CallLongMethodV),
       offsetof(JNINativeInterface, CallLongMethodA), CallStyle::kVirtual,
       'J'},
      {offsetof(JNINativeInterface, CallFloatMethod),
       offsetof(JNINativeInterface, CallFloatMethodV),
       offsetof(JNINativeInterface, CallFloatMethodA), CallStyle::kVirtual,
       'F'},
      {offsetof(JNINativeInterface, CallDoubleMethod),
       offsetof(JNINativeInterface, CallDoubleMethodV),
       offsetof(JNINativeInterface, CallDoubleMethodA), CallStyle::kVirtual,
       'D'},
      {offsetof(JNINativeInterface, CallVoidMethod),
       offsetof(JNINativeInterface, CallVoidMethodV),
       offsetof(JNINativeInterface, CallVoidMethodA), CallStyle::kVirtual,
       'V'},
      {offsetof(JNINativeInterface, CallNonvirtualObjectMethod),
       offsetof(JNINativeInterface, CallNonvirtualObjectMethodV),
       offsetof(JNINativeInterface, CallNonvirtualObjectMethodA),
       CallStyle::kNonvirtual, 'L'},
      {offsetof(JNINativeInterface, CallNonvirtualBooleanMethod),
       offsetof(JNINativeInterface, CallNonvirtualBooleanMethodV),
       offsetof(JNINativeInterface, CallNonvirtualBooleanMethodA),
       CallStyle::kNonvirtual, 'Z'},
      {offsetof(JNINativeInterface, CallNonvirtualByteMethod),
       offsetof(JNINativeInterface, CallNonvirtualByteMethodV),
       offsetof(JNINativeInterface, CallNonvirtualByteMethodA),
       CallStyle::kNonvirtual, 'B'},
      {offsetof(JNINativeInterface, CallNonvirtualCharMethod),
       offsetof(JNINativeInterface, CallNonvirtualCharMethodV),
       offsetof(JNINativeInterface, CallNonvirtualCharMethodA),
       CallStyle::kNonvirtual, 'C'},
      {offsetof(JNINativeInterface, CallNonvirtualShortMethod),
       offsetof(JNINativeInterface, CallNonvirtualShortMethodV),
       offsetof(JNINativeInterface, CallNonvirtualShortMethodA),
       CallStyle::kNonvirtual, 'S'},
      {offsetof(JNINativeInterface, CallNonvirtualIntMethod),
       offsetof(JNINativeInterface, CallNonvirtualIntMethodV),
       offsetof(JNINativeInterface, CallNonvirtualIntMethodA),
       CallStyle::kNonvirtual, 'I'},
      {offsetof(JNINativeInterface, CallNonvirtualLongMethod),
       offsetof(JNINativeInterface, CallNonvirtualLongMethodV),
       offsetof(JNINativeInterface, CallNonvirtualLongMethodA),
       CallStyle::kNonvirtual, 'J'},
      {offsetof(JNINativeInterface, CallNonvirtualFloatMethod),
       offsetof(JNINativeInterface, CallNonvirtualFloatMethodV),
       offsetof(JNINativeInterface, CallNonvirtualFloatMethodA),
       CallStyle::kNonvirtual, 'F'},
      {offsetof(JNINativeInterface, CallNonvirtualDoubleMethod),
       offsetof(JNINativeInterface, CallNonvirtualDoubleMethodV),
       offsetof(JNINativeInterface, CallNonvirtualDoubleMethodA),
       CallStyle::kNonvirtual, 'D'},
      {offsetof(JNINativeInterface, CallNonvirtualVoidMethod),
       offsetof(JNINativeInterface, CallNonvirtualVoidMethodV),
       offsetof(JNINativeInterface, CallNonvirtualVoidMethodA),
       CallStyle::kNonvirtual, 'V'},
      {offsetof(JNINativeInterface, CallStaticObjectMethod),
       offsetof(JNINativeInterface, CallStaticObjectMethodV),
       offsetof(JNINativeInterface, CallStaticObjectMethodA),
       CallStyle::kStatic, 'L'},
      {offsetof(JNINativeInterface, CallStaticBooleanMethod),
       offsetof(JNINativeInterface, CallStaticBooleanMethodV),
       offsetof(JNINativeInterface, CallStaticBooleanMethodA),
       CallStyle::kStatic, 'Z'},
      {offsetof(JNINativeInterface, CallStaticByteMethod),
       offsetof(JNINativeInterface, CallStaticByteMethodV),
       offsetof(JNINativeInterface, CallStaticByteMethodA),
       CallStyle::kStatic, 'B'},
      {offsetof(JNINativeInterface, CallStaticCharMethod),
       offsetof(JNINativeInterface, CallStaticCharMethodV),
       offsetof(JNINativeInterface, CallStaticCharMethodA),
       CallStyle::kStatic, 'C'},
      {offsetof(JNINativeInterface, CallStaticShortMethod),
       offsetof(JNINativeInterface, CallStaticShortMethodV),
       offsetof(JNINativeInterface, CallStaticShortMethodA),
       CallStyle::kStatic, 'S'},
      {offsetof(JNINativeInterface, CallStaticIntMethod),
       offsetof(JNINativeInterface, CallStaticIntMethodV),
       offsetof(JNINativeInterface, CallStaticIntMethodA),
       CallStyle::kStatic, 'I'},
      {offsetof(JNINativeInterface, CallStaticLongMethod),
       offsetof(JNINativeInterface, CallStaticLongMethodV),
       offsetof(JNINativeInterface, CallStaticLongMethodA),
       CallStyle::kStatic, 'J'},
      {offsetof(JNINativeInterface, CallStaticFloatMethod),
       offsetof(JNINativeInterface, CallStaticFloatMethodV),
       offsetof(JNINativeInterface, CallStaticFloatMethodA),
       CallStyle::kStatic, 'F'},
      {offsetof(JNINativeInterface, CallStaticDoubleMethod),
       offsetof(JNINativeInterface, CallStaticDoubleMethodV),
       offsetof(JNINativeInterface, CallStaticDoubleMethodA),
       CallStyle::kStatic, 'D'},
      {offsetof(JNINativeInterface, CallStaticVoidMethod),
       offsetof(JNINativeInterface, CallStaticVoidMethodV),
       offsetof(JNINativeInterface, CallStaticVoidMethodA),
       CallStyle::kStatic, 'V'},
  };

  for (const Slot& slot : slots) {
    if (offset != slot.varargs && offset != slot.va &&
        offset != slot.array) {
      continue;
    }
    const int method_register =
        slot.style == CallStyle::kNonvirtual ? 3 : 2;
    VMethod* method = reinterpret_cast<VMethod*>(
        cpu.ReadX(method_register));
    if (method == nullptr) {
      if (error != nullptr) *error = "nativevm: null JNI method ID";
      return false;
    }
    std::vector<jvalue> arguments;
    if (offset == slot.array) {
      arguments.resize(method->param_types.size(), jvalue{});
      const uint64_t address =
          cpu.ReadX(slot.style == CallStyle::kNonvirtual ? 4 : 3);
      for (size_t index = 0; index < arguments.size(); ++index) {
        uint64_t raw = 0;
        if (!runtime_->address_space().ReadU64(
                address + index * sizeof(jvalue), &raw)) {
          if (error != nullptr) *error = "nativevm: Guest jvalue array fault";
          return false;
        }
        arguments[index].j = static_cast<jlong>(raw);
      }
    } else {
      const uint64_t va_list =
          offset == slot.va
              ? cpu.ReadX(slot.style == CallStyle::kNonvirtual ? 4 : 3)
              : 0;
      if (!ReadMethodArguments(cpu, *method, slot.style, va_list, &arguments,
                               error)) {
        return false;
      }
    }
    const bool gok = InvokeMethod(
        slot.style, slot.return_type,
        slot.style == CallStyle::kStatic ? 0 : cpu.ReadX(1),
        slot.style == CallStyle::kStatic ? cpu.ReadX(1)
                                          : cpu.ReadX(2),
        method, arguments, cpu);
    return gok;
  }
  return false;
}

int32_t GuestNativeJniRuntime::RegisterGuestNatives(nativevm::A64Cpu& cpu,
                                                    std::string* error) {
  VClass* klass = reinterpret_cast<VClass*>(
      DecodeJObject(Env(), reinterpret_cast<jobject>(cpu.ReadX(1))));
  NESTVM_DEBUG_LOGI("NestVmRegNative",
                      "entry classarg=0x%llx klass=%p count=%d methods=0x%llx desc=%s",
                      static_cast<unsigned long long>(cpu.ReadX(1)),
                      static_cast<void*>(klass),
                      static_cast<int>(cpu.ReadX(3)),
                      static_cast<unsigned long long>(cpu.ReadX(2)),
                      klass != nullptr ? klass->descriptor.c_str() : "?");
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
      Env()->Warn("RegisterNatives: guest method not found " + name + signature);
      if (error != nullptr) {
        *error = "nativevm: RegisterNatives method not found " + name + signature;
      }
      return JNI_ERR;
    }
    method->SetGuestNativePc(fn_address);
    method->SetGuestNativeGeneration(1);
    if (klass->descriptor.find("LocusModule") != std::string::npos ||
        klass->descriptor.find("BadgeModule") != std::string::npos ||
        name.find("nativeCreate") != std::string::npos) {
      NESTVM_DEBUG_LOGI("NestVmRegNative",
                          "klass=%p desc=%s name=%s sig=%s method=%p fn=0x%llx",
                          static_cast<void*>(klass), klass->descriptor.c_str(),
                          name.c_str(), signature.c_str(),
                          static_cast<void*>(method),
                          static_cast<unsigned long long>(fn_address));
    }
  }
  if (klass->descriptor.find("LocusModule") != std::string::npos ||
      klass->descriptor.find("BadgeModule") != std::string::npos) {
    NESTVM_DEBUG_LOGI("NestVmRegNative",
                        "done klass=%p desc=%s count=%d", static_cast<void*>(klass),
                        klass->descriptor.c_str(), count);
  }
  return JNI_OK;
}

nativevm::NativeLoadResult GuestNativeJniRuntime::Load(
    const std::vector<uint8_t>& elf, const std::string& guest_path,
    const std::string* host_image_path) {
  nativevm::NativeLoadResult result;
  if (runtime_ == nullptr) {
    result.error = "nativevm: JNI runtime not initialized";
    return result;
  }
  return runtime_->Load(elf, guest_path, true, false, false, host_image_path);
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

nativevm::NativeCallResult GuestNativeJniRuntime::CallJniOnLoadForModule(
    uint32_t module_generation) {
  if (runtime_ == nullptr) {
    nativevm::NativeCallResult result;
    result.error = "nativevm: JNI runtime not initialized";
    return result;
  }
  return runtime_->CallJniOnLoadForModule(module_generation);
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
      symbol += "_00024";
    } else {
      symbol.push_back(c);
    }
  }
  symbol.push_back('_');
  for (char c : method->name) {
    if (c == '_') {
      symbol += "_1";
    } else if (c == '$') {
      symbol += "_00024";
    } else {
      symbol.push_back(c);
    }
  }
  nativevm::GuestSymbol guest;
  if (runtime_->FindExport(symbol, &guest)) {
    method->SetGuestNativePc(guest.address);
    method->SetGuestNativeGeneration(guest.module.value);
    return true;
  }
  // JNI 规范：短名未命中时按参数签名查找长名（重载函数）。
  // 例如 Java_com_zhihu_android_logback_LogbackNative_memoryMapBufferedWriterWrite__JI。
  auto mangle_type = [](std::string_view type) {
    std::string out;
    out.reserve(type.size() + 4);
    for (char c : type) {
      switch (c) {
        case '/':
          out.push_back('_');
          break;
        case '_':
          out += "_1";
          break;
        case '$':
          out += "_00024";
          break;
        case ';':
          out += "_2";
          break;
        case '[':
          out += "_3";
          break;
        default:
          out.push_back(c);
          break;
      }
    }
    return out;
  };
  std::string long_symbol = symbol + "__";
  for (const auto& type : method->param_types) {
    long_symbol += mangle_type(type);
  }
  if (!runtime_->FindExport(long_symbol, &guest)) return false;
  method->SetGuestNativePc(guest.address);
  method->SetGuestNativeGeneration(guest.module.value);
  return true;
}

bool GuestNativeJniRuntime::BindDirectSymbols(VClass* klass) {
  if (klass == nullptr) return false;
  bool bound = false;
  for (auto* list : {&klass->direct_methods, &klass->virtual_methods}) {
    for (VMethod& method : *list) {
      if ((method.access_flags & 0x100u) != 0 && method.GuestNativePc() == 0) {
        bound = BindDirectSymbol(&method) || bound;
      }
    }
  }
  return bound;
}

nativevm::NativeCallResult GuestNativeJniRuntime::CallNative(
    VMethod* method, const std::vector<uint64_t>& arguments) {
  return CallNative(method, arguments.data(), arguments.size());
}

nativevm::NativeCallResult GuestNativeJniRuntime::CallNative(
    VMethod* method, const uint64_t* arguments, size_t count) {
  if (runtime_ == nullptr || method == nullptr || method->GuestNativePc() == 0) {
    nativevm::NativeCallResult result;
    result.error = "nativevm: native method has no guest binding";
    return result;
  }
  // JNI/AAarch64 ABI：env/self 与整数/引用参数走 GP 寄存器 x0..x7，F/D 参数
  // 走 FP 寄存器 v0..v7（原始位型）；溢出参数按声明顺序写入 8 字节栈槽。
  // 不能把所有参数扁平塞进 GP 寄存器——像 Style.nConstruct 这类几十个参数的
  // JNI 方法会把浮点参数/this 读成垃圾指针并在 native 内崩溃。
  constexpr uint32_t kAccCriticalNativeFlag = 0x80000u;
  const bool critical_native = (method->access_flags & kAccCriticalNativeFlag) != 0;
  uint64_t gp_regs[8] = {};
  size_t gp_count = 0;
  uint64_t fp_regs[8] = {};
  size_t fp_count = 0;
  std::vector<uint64_t> stack_slots;
  stack_slots.reserve(count);
  auto push_gp = [&](uint64_t bits) {
    if (gp_count < 8) {
      gp_regs[gp_count++] = bits;
    } else {
      stack_slots.push_back(bits);
    }
  };
  auto push_fp = [&](uint64_t bits) {
    if (fp_count < 8) {
      fp_regs[fp_count++] = bits;
    } else {
      stack_slots.push_back(bits);
    }
  };
  size_t argument_index = 0;
  if (!critical_native) {
    if (argument_index < count) push_gp(arguments[argument_index++]);  // JNIEnv*
    if (argument_index < count) push_gp(arguments[argument_index++]);  // jobject/jclass
  }
  for (const std::string& type : method->param_types) {
    if (argument_index >= count) break;
    const uint64_t value = arguments[argument_index++];
    if (!type.empty() && type[0] == 'F') {
      push_fp(value & 0xffffffffULL);
    } else if (!type.empty() && type[0] == 'D') {
      push_fp(value);
    } else {
      push_gp(value);
    }
  }
  return runtime_->CallInternalAbi(
      method->GuestNativePc(), gp_regs, gp_count, fp_regs, fp_count,
      stack_slots.empty() ? nullptr : stack_slots.data(), stack_slots.size());
}

}  // namespace nestvm::jni
