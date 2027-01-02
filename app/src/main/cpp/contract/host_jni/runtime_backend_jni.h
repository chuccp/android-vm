#pragma once

#include "vm_jni/jni_env.h"

namespace nestvm::contract {

jlong NativeSkiaPathNextRequest(JNIEnv* env, jclass);
jbyteArray NativeSkiaPathRequest(JNIEnv* env, jclass, jlong id);
void NativeSkiaPathComplete(JNIEnv* env, jclass, jlong id, jbyteArray response);

jlong NativeFontNextRequest(JNIEnv* env, jclass);
jint NativeFontOp(JNIEnv* env, jclass, jlong id);
jint NativeFontStyle(JNIEnv* env, jclass, jlong id);
jfloat NativeFontSize(JNIEnv* env, jclass, jlong id);
jlong NativeFontBase(JNIEnv* env, jclass, jlong id);
jstring NativeFontString(JNIEnv* env, jclass, jlong id);
jstring NativeFontText(JNIEnv* env, jclass, jlong id);
void NativeFontComplete(JNIEnv* env, jclass, jlong id, jlong handle, jfloat width,
                        jintArray metrics, jboolean metrics_ok);
void NativeFontCompleteText(JNIEnv* env, jclass, jlong id, jlong handle,
                            jstring text);
jint NativeFontColor(JNIEnv* env, jclass, jlong id);
jint NativeFontAlign(JNIEnv* env, jclass, jlong id);
jfloat NativeFontX(JNIEnv* env, jclass, jlong id);
jfloat NativeFontY(JNIEnv* env, jclass, jlong id);
jint NativeFontWidth(JNIEnv* env, jclass, jlong id);
jint NativeFontHeight(JNIEnv* env, jclass, jlong id);
jfloat NativeFontScaleX(JNIEnv* env, jclass, jlong id);
void NativeFontCompletePixels(JNIEnv* env, jclass, jlong id, jintArray pixels,
                              jint width, jint height);

jbyteArray NativeSqliteTake(JNIEnv* env, jclass);
void NativeSqliteComplete(JNIEnv* env, jclass, jlong id, jbyteArray response);

jbyteArray NativeTlsTake(JNIEnv* env, jclass);
void NativeTlsReply(JNIEnv* env, jclass, jlong id, jint status, jlong handle,
                    jbyteArray data);
void NativeTlsReplySlice(JNIEnv* env, jclass, jlong id, jint status, jlong handle,
                         jbyteArray data, jint offset, jint length);

}  // namespace nestvm::contract
