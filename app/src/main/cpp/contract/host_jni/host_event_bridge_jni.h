#pragma once

#include "guest_jni/jni_env.h"

namespace dexvm::contract {

void NativeSensorSetList(JNIEnv* env, jclass, jstring encoded);
void NativeSensorPush(JNIEnv* env, jclass, jint type, jfloatArray values,
                      jlong timestamp);
jbyteArray NativeNotificationTake(JNIEnv* env, jclass);
jbyteArray NativeToastTake(JNIEnv* env, jclass);
jbyteArray NativeUiTake(JNIEnv* env, jclass);
void NativeUiApplied(JNIEnv* env, jclass, jint kind, jboolean applied);
jbyteArray NativePopupTake(JNIEnv* env, jclass);

}  // namespace dexvm::contract
