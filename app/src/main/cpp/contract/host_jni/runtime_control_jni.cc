#include <android/log.h>
#include "core/thread_runtime.h"
#include "contract/host_jni/runtime_control_jni.h"

#include <deque>
#include <cstring>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "framework/input/ui_bridge_input.h"
#include "core/builtins.h"
#include "core/interpreter.h"
#include "diagnostics/progress_log.h"
#include "diagnostics/device_exam/device_exam_api.h"
#include "hostbridge/host_values.h"
#include "runtime_session/app_process_manager.h"
#include "model/app_window.h"
#include "runtime_session/presentation_state.h"
#include "runtime_session/window_runtime.h"
#include "runtime_session/session_state.h"

namespace nestvm::contract {
namespace {

jbyteArray EncodeFrames(JNIEnv* env,
                        std::deque<std::vector<uint8_t>>* frames) {
  size_t total = 4;
  for (const auto& frame : *frames) total += 4 + frame.size();
  jbyteArray array =
      env->functions->NewByteArray(env, static_cast<jsize>(total));
  if (array == nullptr) return nullptr;
  std::vector<uint8_t> blob(total);
  size_t offset = 0;
  auto put_u32 = [&](uint32_t value) {
    blob[offset++] = static_cast<uint8_t>(value);
    blob[offset++] = static_cast<uint8_t>(value >> 8);
    blob[offset++] = static_cast<uint8_t>(value >> 16);
    blob[offset++] = static_cast<uint8_t>(value >> 24);
  };
  put_u32(static_cast<uint32_t>(frames->size()));
  for (const auto& frame : *frames) {
    put_u32(static_cast<uint32_t>(frame.size()));
    std::memcpy(blob.data() + offset, frame.data(), frame.size());
    offset += frame.size();
  }
  env->functions->SetByteArrayRegion(
      env, array, 0, static_cast<jsize>(blob.size()),
      reinterpret_cast<const jbyte*>(blob.data()));
  return array;
}

}  // namespace

jstring NativeVmVersion(JNIEnv* env, jclass) {
  return env->functions->NewStringUTF(env, "nestvm-m1");
}

void NativeSetHostValues(JNIEnv* env, jclass, jstring encoded) {
  if (encoded == nullptr) return;
  const char* text = env->functions->GetStringUTFChars(env, encoded, nullptr);
  if (text == nullptr) return;
  nestvm::hostbridge::ClearHostValues();
  std::string all(text);
  size_t start = 0;
  while (start <= all.size()) {
    size_t newline = all.find('\n', start);
    std::string line =
        all.substr(start, newline == std::string::npos
                                ? std::string::npos
                                : newline - start);
    size_t equals = line.find('=');
    if (equals != std::string::npos) {
      nestvm::hostbridge::SetHostValue(
          line.substr(0, equals), line.substr(equals + 1));
    }
    if (newline == std::string::npos) break;
    start = newline + 1;
  }
  env->functions->ReleaseStringUTFChars(env, encoded, text);
}

jstring NativeGetRunProgress(JNIEnv* env, jclass) {
  std::string snapshot = nestvm::diagnostics::SnapshotProgress();
  return env->functions->NewStringUTF(env, snapshot.c_str());
}

void NativeClearRunProgress(JNIEnv*, jclass) {
  nestvm::diagnostics::ClearProgress();
}

void NativeDispatchTouch(JNIEnv* env, jclass, jint action, jint pointer_count,
                         jlong down_time, jlong event_time, jfloatArray xs,
                         jfloatArray ys, jintArray pointer_ids, jint meta_state,
                         jint source, jint flags) {
  if (pointer_count <= 0 || pointer_count > 16 || xs == nullptr || ys == nullptr ||
      pointer_ids == nullptr) {
    return;
  }
  const int32_t count = pointer_count;
  if (env->functions->GetArrayLength(env, xs) < count ||
      env->functions->GetArrayLength(env, ys) < count ||
      env->functions->GetArrayLength(env, pointer_ids) < count) {
    return;
  }
  nestvm::session::TouchEvent event;
  event.action = action;
  event.pointer_count = count;
  event.down_time = down_time;
  event.event_time = event_time;
  event.meta_state = meta_state;
  event.source = source;
  event.flags = flags;
  env->functions->GetFloatArrayRegion(env, xs, 0, count, event.xs);
  env->functions->GetFloatArrayRegion(env, ys, 0, count, event.ys);
  __android_log_print(ANDROID_LOG_INFO, "NestVmTouchJni", "action=%d x=%.1f y=%.1f", (int)action, event.xs[0], event.ys[0]);
  env->functions->GetIntArrayRegion(env, pointer_ids, 0, count, event.pointer_ids);
  nestvm::session::SessionState& session =
      nestvm::session::CurrentSessionState();
  void* waiter = nullptr;
  {
    std::lock_guard<std::mutex> lock(session.mu);
    if (!session.active) return;
    if (session.touch_events.size() >= 512) session.touch_events.pop_front();
    session.touch_events.push_back(event);
    waiter = session.waiting_task;
  }
  if (waiter != nullptr) {
    nestvm::runtime::VmThreadWakeHandle(waiter);
  }
}

jintArray NativeTakeOverscroll(JNIEnv* env, jclass) {
  uint32_t object_id = 0;
  int32_t x = 0;
  int32_t y = 0;
  if (!nestvm::bridge::TakeGuestOverscroll(&object_id, &x, &y)) return nullptr;
  jint values[3] = {
      static_cast<jint>(object_id), static_cast<jint>(x), static_cast<jint>(y)};
  jintArray result = env->functions->NewIntArray(env, 3);
  if (result != nullptr) {
    env->functions->SetIntArrayRegion(env, result, 0, 3, values);
  }
  return result;
}

void NativeDispatchKeyEvent(JNIEnv*, jclass, jint action, jint key_code,
                            jint repeat_count, jlong down_time, jlong event_time,
                            jint meta_state, jint device_id, jint scan_code,
                            jint source, jint flags) {
  nestvm::session::SessionState& session =
      nestvm::session::CurrentSessionState();
  void* waiter = nullptr;
  {
    std::lock_guard<std::mutex> lock(session.mu);
    if (!session.active) return;
    nestvm::session::GuestKeyEvent event;
    event.action = action;
    event.key_code = key_code;
    event.repeat_count = repeat_count;
    event.down_time = down_time;
    event.event_time = event_time;
    event.meta_state = meta_state;
    event.device_id = device_id;
    event.scan_code = scan_code;
    event.source = source;
    event.flags = flags;
    if (session.key_events.size() >= 256) session.key_events.pop_front();
    session.key_events.push_back(event);
    waiter = session.waiting_task;
  }
  if (waiter != nullptr) {
    nestvm::runtime::VmThreadWakeHandle(waiter);
  }
}

void NativeDispatchGenericMotion(JNIEnv* env, jclass, jint action, jlong down_time,
                                 jlong event_time, jfloatArray axes,
                                 jint meta_state, jint source, jint flags) {
  if (axes == nullptr || env->functions->GetArrayLength(env, axes) < 64) return;
  nestvm::session::SessionState& session =
      nestvm::session::CurrentSessionState();
  void* waiter = nullptr;
  {
    std::lock_guard<std::mutex> lock(session.mu);
    if (!session.active) return;
    nestvm::session::GenericMotionEvent event;
    event.action = action;
    event.down_time = down_time;
    event.event_time = event_time;
    event.meta_state = meta_state;
    event.source = source;
    event.flags = flags;
    env->functions->GetFloatArrayRegion(env, axes, 0, 64, event.axes);
    if (session.generic_motion_events.size() >= 128) {
      session.generic_motion_events.pop_front();
    }
    session.generic_motion_events.push_back(event);
    waiter = session.waiting_task;
  }
  if (waiter != nullptr) {
    nestvm::runtime::VmThreadWakeHandle(waiter);
  }
}

void NativeDispatchWebViewEvent(JNIEnv* env, jclass, jint object_id, jint type,
                                jstring url, jstring extra, jstring extra2,
                                jint progress) {
  if (object_id == 0) return;
  auto read_string = [&](jstring value) -> std::string {
    if (value == nullptr) return {};
    const char* utf = env->functions->GetStringUTFChars(env, value, nullptr);
    if (utf == nullptr) return {};
    std::string out(utf);
    env->functions->ReleaseStringUTFChars(env, value, utf);
    return out;
  };
  nestvm::session::WebViewEvent event;
  event.object_id = static_cast<uint32_t>(object_id);
  event.type = type;
  event.url = read_string(url);
  event.extra = read_string(extra);
  event.extra2 = read_string(extra2);
  event.progress = progress;
  nestvm::session::SessionState& session =
      nestvm::session::CurrentSessionState();
  void* waiter = nullptr;
  {
    std::lock_guard<std::mutex> lock(session.mu);
    if (!session.active) return;
    if (session.webview_events.size() >= 128) {
      session.webview_events.pop_front();
    }
    session.webview_events.push_back(std::move(event));
    waiter = session.waiting_task;
  }
  if (waiter != nullptr) {
    nestvm::runtime::VmThreadWakeHandle(waiter);
  }
}

void NativeDispatchImeText(JNIEnv* env, jclass, jint object_id, jstring text,
                           jint selection_start, jint selection_end,
                           jint event_kind) {
  if (object_id == 0 || text == nullptr) return;
  const char* utf = env->functions->GetStringUTFChars(env, text, nullptr);
  if (utf == nullptr) return;
  std::string value(utf);
  env->functions->ReleaseStringUTFChars(env, text, utf);
  nestvm::session::SessionState& session =
      nestvm::session::CurrentSessionState();
  std::lock_guard<std::mutex> lock(session.mu);
  if (!session.active) return;
  session.pending_text_object = static_cast<uint32_t>(object_id);
  session.pending_text = std::move(value);
  session.pending_text_selection_start = selection_start;
  session.pending_text_selection_end = selection_end;
  session.pending_text_kind = event_kind;
}

void NativeDispatchImeAction(JNIEnv*, jclass, jint object_id, jint action_id) {
  if (object_id == 0) return;
  nestvm::session::SessionState& session =
      nestvm::session::CurrentSessionState();
  std::lock_guard<std::mutex> lock(session.mu);
  if (!session.active) return;
  session.pending_ime_action_object = static_cast<uint32_t>(object_id);
  session.pending_ime_action = action_id;
}

void NativeRequestUiSnapshot(JNIEnv*, jclass) {
  nestvm::session::SessionState& session =
      nestvm::session::CurrentSessionState();
  std::lock_guard<std::mutex> lock(session.mu);
  if (session.active) session.reset_ui_requested = true;
}

jbyteArray NativePollAppProcessFrames(JNIEnv* env, jclass, jint id) {
  auto process = nestvm::session::AppProcessManager::Instance().Find(id);
  if (process == nullptr) return nullptr;
  std::deque<std::vector<uint8_t>> frames;
  {
    std::lock_guard<std::mutex> lock(process->session.mu);
    if (process->session.frames.empty()) return nullptr;
    frames.swap(process->session.frames);
  }
  return EncodeFrames(env, &frames);
}

jbyteArray NativeSessionPollFrames(JNIEnv* env, jclass) {
  nestvm::session::SessionState& session =
      nestvm::session::CurrentSessionState();
  std::deque<std::vector<uint8_t>> frames;
  {
    std::lock_guard<std::mutex> lock(session.mu);
    if (session.frames.empty()) return nullptr;
    frames.swap(session.frames);
  }
  return EncodeFrames(env, &frames);
}

jbyteArray NativeGetStartingWindow(JNIEnv* env, jclass) {
  nestvm::session::StartingWindowState info =
      nestvm::session::SnapshotStartingWindow();
  if (!info.valid) return nullptr;
  // v2: color|gravity|bitmapLen|bitmap|iconKind|iconSize|iconBitmapLen|iconBitmap
  //     |iconBgLen|iconBg|iconFgLen|iconFg
  const size_t total = 32 + info.bitmap.size() + info.icon_bitmap.size() +
                       info.icon_background.size() + info.icon_foreground.size();
  jbyteArray array =
      env->functions->NewByteArray(env, static_cast<jsize>(total));
  if (array == nullptr) return nullptr;
  std::vector<uint8_t> blob(total);
  size_t off = 0;
  auto put_u32 = [&](uint32_t value) {
    blob[off] = static_cast<uint8_t>(value);
    blob[off + 1] = static_cast<uint8_t>(value >> 8);
    blob[off + 2] = static_cast<uint8_t>(value >> 16);
    blob[off + 3] = static_cast<uint8_t>(value >> 24);
    off += 4;
  };
  auto put_bytes = [&](const std::vector<uint8_t>& bytes) {
    put_u32(static_cast<uint32_t>(bytes.size()));
    if (!bytes.empty()) {
      std::memcpy(blob.data() + off, bytes.data(), bytes.size());
      off += bytes.size();
    }
  };
  put_u32(info.color);
  put_u32(static_cast<uint32_t>(info.gravity));
  put_bytes(info.bitmap);
  put_u32(info.icon_kind);
  put_u32(static_cast<uint32_t>(info.icon_size_px));
  put_bytes(info.icon_bitmap);
  put_bytes(info.icon_background);
  put_bytes(info.icon_foreground);
  env->functions->SetByteArrayRegion(
      env, array, 0, static_cast<jsize>(blob.size()),
      reinterpret_cast<const jbyte*>(blob.data()));
  return array;
}

void NativeSessionStop(JNIEnv*, jclass) {
  nestvm::runtime::RequestGuestExecutionCancel();
  nestvm::session::SessionState& session =
      nestvm::session::CurrentSessionState();
  std::lock_guard<std::mutex> lock(session.mu);
  session.stop_requested = true;
}

jboolean NativeSessionIsRunning(JNIEnv*, jclass) {
  nestvm::session::SessionState& session =
      nestvm::session::CurrentSessionState();
  std::lock_guard<std::mutex> lock(session.mu);
  return session.running ? JNI_TRUE : JNI_FALSE;
}

void NativeSetGuestWindowSize(JNIEnv*, jclass, jint width, jint height) {
  int32_t w = nestvm::session::ClampWindowWidth(width);
  int32_t h = nestvm::session::ClampWindowHeight(height);
  nestvm::session::SetAppWindowSize(w, h);
  nestvm::session::SessionState& session =
      nestvm::session::CurrentSessionState();
  std::lock_guard<std::mutex> lock(session.mu);
  if (session.active) {
    session.pending_window_width = w;
    session.pending_window_height = h;
  }
}

void NativeSetGuestTrace(JNIEnv* env, jclass, jstring patterns) {
  std::string csv;
  if (patterns != nullptr) {
    const char* chars = env->functions->GetStringUTFChars(env, patterns, nullptr);
    if (chars != nullptr) {
      csv = chars;
      env->functions->ReleaseStringUTFChars(env, patterns, chars);
    }
  }
  nestvm::runtime::SetGuestMethodTrace(std::move(csv));
}

jstring NativeRunExam(JNIEnv* env, jclass, jstring runtime_dex_path,
                      jstring apk_path) {
  if (runtime_dex_path == nullptr || apk_path == nullptr) {
    return env->functions->NewStringUTF(env, "FAIL null path argument");
  }
  const char* runtime =
      env->functions->GetStringUTFChars(env, runtime_dex_path, nullptr);
  const char* apk =
      env->functions->GetStringUTFChars(env, apk_path, nullptr);
  if (runtime == nullptr || apk == nullptr) {
    if (runtime != nullptr) {
      env->functions->ReleaseStringUTFChars(env, runtime_dex_path, runtime);
    }
    if (apk != nullptr) {
      env->functions->ReleaseStringUTFChars(env, apk_path, apk);
    }
    return env->functions->NewStringUTF(env, "FAIL null path argument");
  }
  std::string report = nestvm::diagnostics::RunDeviceExam(runtime, apk);
  env->functions->ReleaseStringUTFChars(env, runtime_dex_path, runtime);
  env->functions->ReleaseStringUTFChars(env, apk_path, apk);
  return env->functions->NewStringUTF(env, report.c_str());
}

}  // namespace nestvm::contract
