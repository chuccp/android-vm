#include "contract/host_jni/host_event_bridge_jni.h"

#include <iterator>
#include <string>

#include "core/notification_bridge.h"
#include "core/popup_bridge.h"
#include "core/sensor_bridge.h"
#include "core/toast_bridge.h"
#include "core/ui_host_bridge.h"

namespace dexvm::contract {
namespace {

jbyteArray EncodeBytes(JNIEnv* env, const std::string& bytes) {
  jbyteArray array =
      env->functions->NewByteArray(env, static_cast<jsize>(bytes.size()));
  if (array != nullptr) {
    env->functions->SetByteArrayRegion(
        env, array, 0, static_cast<jsize>(bytes.size()),
        reinterpret_cast<const jbyte*>(bytes.data()));
  }
  return array;
}

}  // namespace

void NativeSensorSetList(JNIEnv* env, jclass, jstring encoded) {
  if (encoded == nullptr) return;
  const char* text = env->functions->GetStringUTFChars(env, encoded, nullptr);
  if (text == nullptr) return;
  dexvm::runtime::SetHostSensorList(std::string(text));
  env->functions->ReleaseStringUTFChars(env, encoded, text);
}

void NativeSensorPush(JNIEnv* env, jclass, jint type, jfloatArray values,
                      jlong timestamp) {
  float buffer[16] = {};
  jsize length = 0;
  if (values != nullptr) {
    length = env->functions->GetArrayLength(env, values);
    if (length > static_cast<jsize>(std::size(buffer))) {
      length = static_cast<jsize>(std::size(buffer));
    }
    if (length > 0) {
      env->functions->GetFloatArrayRegion(env, values, 0, length, buffer);
    }
  }
  dexvm::runtime::PushHostSensorEvent(
      static_cast<int32_t>(type), buffer, static_cast<int32_t>(length),
      static_cast<int64_t>(timestamp));
}

jbyteArray NativeNotificationTake(JNIEnv* env, jclass) {
  dexvm::runtime::HostNotificationRequest request;
  if (!dexvm::runtime::TakeHostNotificationRequest(&request, 200)) {
    return nullptr;
  }
  return EncodeBytes(
      env, dexvm::runtime::EncodeHostNotificationRequest(request));
}

jbyteArray NativeToastTake(JNIEnv* env, jclass) {
  dexvm::runtime::HostToastRequest request;
  if (!dexvm::runtime::TakeHostToastRequest(&request, 200)) return nullptr;
  return EncodeBytes(env, dexvm::runtime::EncodeHostToastRequest(request));
}

jbyteArray NativeUiTake(JNIEnv* env, jclass) {
  dexvm::runtime::HostUiRequest request;
  if (!dexvm::runtime::TakeHostUiRequest(&request, 200)) return nullptr;
  return EncodeBytes(env, dexvm::runtime::EncodeHostUiRequest(request));
}

void NativeUiApplied(JNIEnv*, jclass, jint kind, jboolean applied) {
  dexvm::runtime::NoteHostUiApplied(
      static_cast<dexvm::runtime::HostUiRequestKind>(kind),
      applied == JNI_TRUE);
}

jbyteArray NativePopupTake(JNIEnv* env, jclass) {
  dexvm::runtime::HostPopupRequest request;
  if (!dexvm::runtime::TakeHostPopupRequest(&request, 200)) return nullptr;
  return EncodeBytes(env, dexvm::runtime::EncodeHostPopupRequest(request));
}

}  // namespace dexvm::contract
