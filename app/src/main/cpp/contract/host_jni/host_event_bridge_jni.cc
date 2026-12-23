#include "contract/host_jni/host_event_bridge_jni.h"

#include <iterator>
#include <string>

#include "hostbridge/notification_bridge.h"
#include "hostbridge/popup_bridge.h"
#include "hostbridge/sensor_bridge.h"
#include "hostbridge/toast_bridge.h"
#include "hostbridge/ui_host_bridge.h"

namespace nestvm::contract {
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
  nestvm::runtime::SetHostSensorList(std::string(text));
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
  nestvm::runtime::PushHostSensorEvent(
      static_cast<int32_t>(type), buffer, static_cast<int32_t>(length),
      static_cast<int64_t>(timestamp));
}

jbyteArray NativeNotificationTake(JNIEnv* env, jclass) {
  nestvm::runtime::HostNotificationRequest request;
  if (!nestvm::runtime::TakeHostNotificationRequest(&request, 200)) {
    return nullptr;
  }
  return EncodeBytes(
      env, nestvm::runtime::EncodeHostNotificationRequest(request));
}

jbyteArray NativeToastTake(JNIEnv* env, jclass) {
  nestvm::runtime::HostToastRequest request;
  if (!nestvm::runtime::TakeHostToastRequest(&request, 200)) return nullptr;
  return EncodeBytes(env, nestvm::runtime::EncodeHostToastRequest(request));
}

jbyteArray NativeUiTake(JNIEnv* env, jclass) {
  nestvm::runtime::HostUiRequest request;
  if (!nestvm::runtime::TakeHostUiRequest(&request, 200)) return nullptr;
  return EncodeBytes(env, nestvm::runtime::EncodeHostUiRequest(request));
}

void NativeUiApplied(JNIEnv*, jclass, jint kind, jboolean applied) {
  nestvm::runtime::NoteHostUiApplied(
      static_cast<nestvm::runtime::HostUiRequestKind>(kind),
      applied == JNI_TRUE);
}

jbyteArray NativePopupTake(JNIEnv* env, jclass) {
  nestvm::runtime::HostPopupRequest request;
  if (!nestvm::runtime::TakeHostPopupRequest(&request, 200)) return nullptr;
  return EncodeBytes(env, nestvm::runtime::EncodeHostPopupRequest(request));
}

}  // namespace nestvm::contract
