#pragma once

#include "vm_jni/jni_env.h"

namespace nestvm::contract {

jstring NativeVmVersion(JNIEnv* env, jclass);
void NativeSetHostValues(JNIEnv* env, jclass, jstring encoded);

jstring NativeGetRunProgress(JNIEnv* env, jclass);
void NativeClearRunProgress(JNIEnv* env, jclass);

void NativeDispatchTouch(JNIEnv* env, jclass, jint action, jint pointer_count,
                         jlong down_time, jlong event_time, jfloatArray xs,
                         jfloatArray ys, jintArray pointer_ids, jint meta_state,
                         jint source, jint flags);
jintArray NativeTakeOverscroll(JNIEnv* env, jclass);
void NativeDispatchKeyEvent(JNIEnv* env, jclass, jint action, jint key_code,
                            jint repeat_count, jlong down_time, jlong event_time,
                            jint meta_state, jint device_id, jint scan_code,
                            jint source, jint flags);
void NativeDispatchGenericMotion(JNIEnv* env, jclass, jint action, jlong down_time,
                                 jlong event_time, jfloatArray axes, jint meta_state,
                                 jint source, jint flags);
void NativeDispatchWebViewEvent(JNIEnv* env, jclass, jint object_id, jint type,
                                jstring url, jstring extra, jstring extra2,
                                jint progress);
void NativeDispatchImeText(JNIEnv* env, jclass, jint object_id, jstring text,
                           jint selection_start, jint selection_end, jint event_kind);
void NativeDispatchImeAction(JNIEnv* env, jclass, jint object_id, jint action_id);
void NativeRequestUiSnapshot(JNIEnv* env, jclass);
// 宿主 vsync 帧边界信号（frame_time_nanos 取 Choreographer 帧时间）。
void NativeBeginFrame(JNIEnv* env, jclass, jint process_id, jlong frame_time_nanos);

jbyteArray NativePollAppProcessFrames(JNIEnv* env, jclass, jint id);
jbyteArray NativeSessionPollFrames(JNIEnv* env, jclass);
jbyteArray NativeGetStartingWindow(JNIEnv* env, jclass);

void NativeSessionStop(JNIEnv* env, jclass);
jboolean NativeSessionIsRunning(JNIEnv* env, jclass);
void NativeSetGuestWindowSize(JNIEnv* env, jclass, jint width, jint height);
void NativeSetGuestTrace(JNIEnv* env, jclass, jstring patterns);

jstring NativeRunExam(JNIEnv* env, jclass, jstring runtime_dex_path, jstring apk_path);

}  // namespace nestvm::contract
