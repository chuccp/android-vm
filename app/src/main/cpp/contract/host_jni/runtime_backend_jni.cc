#include "contract/host_jni/runtime_backend_jni.h"

#include <string>
#include <vector>

#include "core/font_worker.h"
#include "core/skia_path_worker.h"
#include "core/sqlite_worker.h"
#include "core/tls_bridge.h"

namespace nestvm::contract {

jlong NativeSkiaPathNextRequest(JNIEnv*, jclass) {
  return static_cast<jlong>(nestvm::runtime::HostSkiaPathNextRequest());
}

jbyteArray NativeSkiaPathRequest(JNIEnv* env, jclass, jlong id) {
  std::vector<uint8_t> request =
      nestvm::runtime::HostSkiaPathRequestBytes(static_cast<uint64_t>(id));
  if (request.empty()) return nullptr;
  jbyteArray array =
      env->functions->NewByteArray(env, static_cast<jsize>(request.size()));
  if (array == nullptr) return nullptr;
  env->functions->SetByteArrayRegion(
      env, array, 0, static_cast<jsize>(request.size()),
      reinterpret_cast<const jbyte*>(request.data()));
  return array;
}

void NativeSkiaPathComplete(JNIEnv* env, jclass, jlong id, jbyteArray response) {
  std::vector<uint8_t> bytes;
  if (response != nullptr) {
    const jsize length = env->functions->GetArrayLength(env, response);
    if (length > 0) {
      bytes.resize(static_cast<size_t>(length));
      env->functions->GetByteArrayRegion(
          env, response, 0, length, reinterpret_cast<jbyte*>(bytes.data()));
    }
  }
  nestvm::runtime::HostSkiaPathComplete(static_cast<uint64_t>(id), bytes);
}

jlong NativeFontNextRequest(JNIEnv*, jclass) {
  return static_cast<jlong>(nestvm::runtime::HostFontNextRequest());
}

jint NativeFontOp(JNIEnv*, jclass, jlong id) {
  return nestvm::runtime::HostFontOp(static_cast<uint64_t>(id));
}

jint NativeFontStyle(JNIEnv*, jclass, jlong id) {
  return nestvm::runtime::HostFontStyle(static_cast<uint64_t>(id));
}

jfloat NativeFontSize(JNIEnv*, jclass, jlong id) {
  return nestvm::runtime::HostFontSize(static_cast<uint64_t>(id));
}

jlong NativeFontBase(JNIEnv*, jclass, jlong id) {
  return static_cast<jlong>(
      nestvm::runtime::HostFontBase(static_cast<uint64_t>(id)));
}

jstring NativeFontString(JNIEnv* env, jclass, jlong id) {
  std::string value =
      nestvm::runtime::HostFontString(static_cast<uint64_t>(id));
  return env->functions->NewStringUTF(env, value.c_str());
}

jstring NativeFontText(JNIEnv* env, jclass, jlong id) {
  std::u16string value =
      nestvm::runtime::HostFontText(static_cast<uint64_t>(id));
  return env->functions->NewString(
      env, reinterpret_cast<const jchar*>(value.data()),
      static_cast<jsize>(value.size()));
}

void NativeFontComplete(JNIEnv* env, jclass, jlong id, jlong handle, jfloat width,
                        jintArray metrics, jboolean metrics_ok) {
  int32_t out[5] = {0, 0, 0, 0, 0};
  bool ok = metrics_ok == JNI_TRUE && metrics != nullptr;
  if (ok && env->functions->GetArrayLength(env, metrics) >= 5) {
    jint values[5] = {0, 0, 0, 0, 0};
    env->functions->GetIntArrayRegion(env, metrics, 0, 5, values);
    for (int i = 0; i < 5; ++i) out[i] = values[i];
  } else {
    ok = false;
  }
  nestvm::runtime::HostFontComplete(
      static_cast<uint64_t>(id), handle, width, out, ok);
}

void NativeFontCompleteText(JNIEnv* env, jclass, jlong id, jlong handle,
                            jstring text) {
  std::string value;
  if (text != nullptr) {
    const char* utf = env->functions->GetStringUTFChars(env, text, nullptr);
    if (utf != nullptr) {
      value = utf;
      env->functions->ReleaseStringUTFChars(env, text, utf);
    }
  }
  nestvm::runtime::HostFontCompleteText(static_cast<uint64_t>(id), handle, value);
}

jint NativeFontColor(JNIEnv*, jclass, jlong id) {
  return nestvm::runtime::HostFontColor(static_cast<uint64_t>(id));
}

jint NativeFontAlign(JNIEnv*, jclass, jlong id) {
  return nestvm::runtime::HostFontAlign(static_cast<uint64_t>(id));
}

jfloat NativeFontX(JNIEnv*, jclass, jlong id) {
  return nestvm::runtime::HostFontX(static_cast<uint64_t>(id));
}

jfloat NativeFontY(JNIEnv*, jclass, jlong id) {
  return nestvm::runtime::HostFontY(static_cast<uint64_t>(id));
}

jint NativeFontWidth(JNIEnv*, jclass, jlong id) {
  return nestvm::runtime::HostFontWidth(static_cast<uint64_t>(id));
}

jint NativeFontHeight(JNIEnv*, jclass, jlong id) {
  return nestvm::runtime::HostFontHeight(static_cast<uint64_t>(id));
}

jfloat NativeFontScaleX(JNIEnv*, jclass, jlong id) {
  return nestvm::runtime::HostFontScaleX(static_cast<uint64_t>(id));
}

void NativeFontCompletePixels(JNIEnv* env, jclass, jlong id, jintArray pixels,
                              jint width, jint height) {
  std::vector<uint32_t> out;
  if (pixels != nullptr && width > 0 && height > 0) {
    const jsize len = env->functions->GetArrayLength(env, pixels);
    if (len == static_cast<jsize>(width) * static_cast<jsize>(height)) {
      out.resize(static_cast<size_t>(len));
      env->functions->GetIntArrayRegion(env, pixels, 0, len,
                                        reinterpret_cast<jint*>(out.data()));
    }
  }
  nestvm::runtime::HostFontCompletePixels(
      static_cast<uint64_t>(id), out.empty() ? nullptr : out.data(), width, height);
}


jbyteArray NativeSqliteTake(JNIEnv* env, jclass) {
  std::string encoded;
  if (!nestvm::runtime::TakeHostSqliteRequest(&encoded, 200)) return nullptr;
  jbyteArray array =
      env->functions->NewByteArray(env, static_cast<jsize>(encoded.size()));
  if (array == nullptr) return nullptr;
  env->functions->SetByteArrayRegion(
      env, array, 0, static_cast<jsize>(encoded.size()),
      reinterpret_cast<const jbyte*>(encoded.data()));
  return array;
}

void NativeSqliteComplete(JNIEnv* env, jclass, jlong id, jbyteArray response) {
  std::string bytes;
  if (response != nullptr) {
    const jsize length = env->functions->GetArrayLength(env, response);
    if (length > 0) {
      bytes.resize(static_cast<size_t>(length));
      env->functions->GetByteArrayRegion(
          env, response, 0, length, reinterpret_cast<jbyte*>(bytes.data()));
    }
  }
  nestvm::runtime::CompleteHostSqliteRequest(static_cast<uint64_t>(id), bytes);
}

jbyteArray NativeTlsTake(JNIEnv* env, jclass) {
  nestvm::runtime::TlsSetBridgeAvailable(true);
  nestvm::runtime::TlsRequest request;
  if (!nestvm::runtime::TlsTakeRequest(&request)) return nullptr;
  std::string operation = nestvm::runtime::TlsEncodeRequest(request);
  jbyteArray array =
      env->functions->NewByteArray(env, static_cast<jsize>(operation.size()));
  if (array == nullptr) return nullptr;
  env->functions->SetByteArrayRegion(
      env, array, 0, static_cast<jsize>(operation.size()),
      reinterpret_cast<const jbyte*>(operation.data()));
  return array;
}

void NativeTlsReply(JNIEnv* env, jclass, jlong id, jint status, jlong handle,
                    jbyteArray data) {
  std::string bytes;
  if (data != nullptr) {
    const jsize length = env->functions->GetArrayLength(env, data);
    if (length > 0) {
      bytes.resize(static_cast<size_t>(length));
      env->functions->GetByteArrayRegion(
          env, data, 0, length, reinterpret_cast<jbyte*>(bytes.data()));
    }
  }
  nestvm::runtime::TlsDeliverReply(
      static_cast<int64_t>(id), static_cast<int32_t>(status),
      static_cast<int64_t>(handle), bytes);
}

void NativeTlsReplySlice(JNIEnv* env, jclass, jlong id, jint status,
                         jlong handle, jbyteArray data, jint offset, jint length) {
  std::string bytes;
  if (data != nullptr && length > 0) {
    const jsize array_length = env->functions->GetArrayLength(env, data);
    if (offset >= 0 && offset <= array_length && length <= array_length - offset) {
      bytes.resize(static_cast<size_t>(length));
      env->functions->GetByteArrayRegion(
          env, data, offset, length, reinterpret_cast<jbyte*>(bytes.data()));
    }
  }
  nestvm::runtime::TlsDeliverReply(
      static_cast<int64_t>(id), static_cast<int32_t>(status),
      static_cast<int64_t>(handle), bytes);
}

}  // namespace nestvm::contract
