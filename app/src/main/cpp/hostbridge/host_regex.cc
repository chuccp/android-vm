#include "hostbridge/host_regex.h"

#include "hostbridge/host_vm.h"

#include <jni.h>

#include <mutex>
#include <string>
#include <unordered_map>
#include <utility>

namespace nestvm::runtime {
namespace {

struct HostRegexApi {
  bool initialized = false;
  bool ready = false;
  jclass pattern_class = nullptr;
  jmethodID pattern_compile = nullptr;
  jmethodID pattern_matcher = nullptr;
  jmethodID matcher_region = nullptr;
  jmethodID matcher_matches = nullptr;
  jmethodID matcher_looking_at = nullptr;
  jmethodID matcher_find = nullptr;
  jmethodID matcher_use_anchoring_bounds = nullptr;
  jmethodID matcher_use_transparent_bounds = nullptr;
  jmethodID matcher_group_count = nullptr;
  jmethodID matcher_group = nullptr;
  jmethodID matcher_start = nullptr;
  jmethodID matcher_end = nullptr;
  jmethodID matcher_replace_first = nullptr;
  jmethodID matcher_replace_all = nullptr;
};

struct PatternKey {
  std::u16string expr;
  jint flags = 0;
  bool operator==(const PatternKey& other) const {
    return flags == other.flags && expr == other.expr;
  }
};

struct PatternKeyHash {
  size_t operator()(const PatternKey& key) const {
    size_t h = 1469598103934665603ull;
    for (char16_t c : key.expr) {
      h ^= static_cast<size_t>(c);
      h *= 1099511628211ull;
    }
    h ^= static_cast<size_t>(static_cast<uint32_t>(key.flags));
    h *= 1099511628211ull;
    return h;
  }
};

struct HostRegexState {
  std::mutex mu;
  HostRegexApi api;
  std::unordered_map<PatternKey, jobject, PatternKeyHash> pattern_cache;
};

HostRegexState& State() {
  static HostRegexState* state = new HostRegexState();
  return *state;
}

constexpr size_t kPatternCacheLimit = 512;
constexpr jint kMaxGroups = 128;

struct HostThreadState {
  bool attached_by_bridge = false;
  ~HostThreadState() {
    if (!attached_by_bridge) return;
    JavaVM* vm = reinterpret_cast<JavaVM*>(HostJavaVM());
    if (vm == nullptr) return;
    vm->functions->DetachCurrentThread(vm);
  }
};

HostThreadState& ThreadState() {
  thread_local HostThreadState state;
  return state;
}

JNIEnv* GetHostEnv() {
  JavaVM* vm = reinterpret_cast<JavaVM*>(HostJavaVM());
  if (vm == nullptr) return nullptr;
  JNIEnv* env = nullptr;
  jint rc = vm->functions->GetEnv(vm, reinterpret_cast<void**>(&env),
                                  JNI_VERSION_1_6);
  if (rc == JNI_OK && env != nullptr) return env;
  if (rc != JNI_EDETACHED) return nullptr;
  if (vm->functions->AttachCurrentThread(vm, &env, nullptr) != JNI_OK ||
      env == nullptr) {
    return nullptr;
  }
  ThreadState().attached_by_bridge = true;
  return env;
}

bool HasException(JNIEnv* env) {
  if (env->functions->ExceptionCheck(env)) {
    env->functions->ExceptionClear(env);
    return true;
  }
  return false;
}

struct LocalFrame {
  JNIEnv* env = nullptr;
  bool pushed = false;
  explicit LocalFrame(JNIEnv* e, jint cap) : env(e) {
    pushed = e != nullptr && e->functions->PushLocalFrame(e, cap) == 0;
  }
  ~LocalFrame() {
    if (pushed && env != nullptr) {
      if (env->functions->ExceptionCheck(env)) env->functions->ExceptionClear(env);
      env->functions->PopLocalFrame(env, nullptr);
    }
  }
};

bool EnsureApiLocked(JNIEnv* env, HostRegexApi** out) {
  HostRegexState& state = State();
  HostRegexApi& api = state.api;
  if (api.initialized) {
    if (!api.ready) return false;
    *out = &api;
    return true;
  }
  api.initialized = true;
  jclass pattern_local = env->functions->FindClass(env, "java/util/regex/Pattern");
  if (pattern_local == nullptr || HasException(env)) return false;
  jclass matcher_local = env->functions->FindClass(env, "java/util/regex/Matcher");
  if (matcher_local == nullptr || HasException(env)) return false;
  api.pattern_class =
      static_cast<jclass>(env->functions->NewGlobalRef(env, pattern_local));
  if (api.pattern_class == nullptr) return false;
  api.pattern_compile = env->functions->GetStaticMethodID(
      env, api.pattern_class, "compile",
      "(Ljava/lang/String;I)Ljava/util/regex/Pattern;");
  if (api.pattern_compile == nullptr || HasException(env)) return false;
  api.pattern_matcher = env->functions->GetMethodID(
      env, api.pattern_class, "matcher",
      "(Ljava/lang/CharSequence;)Ljava/util/regex/Matcher;");
  if (api.pattern_matcher == nullptr || HasException(env)) return false;
  api.matcher_region = env->functions->GetMethodID(
      env, matcher_local, "region", "(II)Ljava/util/regex/Matcher;");
  if (api.matcher_region == nullptr || HasException(env)) return false;
  api.matcher_matches =
      env->functions->GetMethodID(env, matcher_local, "matches", "()Z");
  if (api.matcher_matches == nullptr || HasException(env)) return false;
  api.matcher_looking_at =
      env->functions->GetMethodID(env, matcher_local, "lookingAt", "()Z");
  if (api.matcher_looking_at == nullptr || HasException(env)) return false;
  api.matcher_find =
      env->functions->GetMethodID(env, matcher_local, "find", "()Z");
  if (api.matcher_find == nullptr || HasException(env)) return false;
  api.matcher_use_anchoring_bounds = env->functions->GetMethodID(
      env, matcher_local, "useAnchoringBounds", "(Z)Ljava/util/regex/Matcher;");
  if (api.matcher_use_anchoring_bounds == nullptr || HasException(env)) return false;
  api.matcher_use_transparent_bounds = env->functions->GetMethodID(
      env, matcher_local, "useTransparentBounds", "(Z)Ljava/util/regex/Matcher;");
  if (api.matcher_use_transparent_bounds == nullptr || HasException(env)) return false;
  api.matcher_group_count =
      env->functions->GetMethodID(env, matcher_local, "groupCount", "()I");
  if (api.matcher_group_count == nullptr || HasException(env)) return false;
  api.matcher_group = env->functions->GetMethodID(
      env, matcher_local, "group", "(I)Ljava/lang/String;");
  if (api.matcher_group == nullptr || HasException(env)) return false;
  api.matcher_start =
      env->functions->GetMethodID(env, matcher_local, "start", "(I)I");
  if (api.matcher_start == nullptr || HasException(env)) return false;
  api.matcher_end =
      env->functions->GetMethodID(env, matcher_local, "end", "(I)I");
  if (api.matcher_end == nullptr || HasException(env)) return false;
  api.matcher_replace_first = env->functions->GetMethodID(
      env, matcher_local, "replaceFirst", "(Ljava/lang/String;)Ljava/lang/String;");
  if (api.matcher_replace_first == nullptr || HasException(env)) return false;
  api.matcher_replace_all = env->functions->GetMethodID(
      env, matcher_local, "replaceAll", "(Ljava/lang/String;)Ljava/lang/String;");
  if (api.matcher_replace_all == nullptr || HasException(env)) return false;
  env->functions->DeleteLocalRef(env, pattern_local);
  env->functions->DeleteLocalRef(env, matcher_local);
  api.ready = true;
  *out = &api;
  return true;
}

bool CopyJString(JNIEnv* env, jstring str, std::u16string* out) {
  if (str == nullptr) {
    out->clear();
    return true;
  }
  jsize len = env->functions->GetStringLength(env, str);
  const jchar* chars = env->functions->GetStringChars(env, str, nullptr);
  if (chars == nullptr) return false;
  out->assign(reinterpret_cast<const char16_t*>(chars),
              static_cast<size_t>(len));
  env->functions->ReleaseStringChars(env, str, chars);
  return true;
}

jstring NewJString(JNIEnv* env, const std::u16string& text) {
  return env->functions->NewString(env, reinterpret_cast<const jchar*>(text.data()),
                                  static_cast<jsize>(text.size()));
}

HostRegexApi* ResolveApi(JNIEnv* env) {
  HostRegexState& state = State();
  std::lock_guard<std::mutex> lock(state.mu);
  HostRegexApi* api = nullptr;
  if (!EnsureApiLocked(env, &api)) return nullptr;
  return api;
}

// 查找/编译并缓存宿主 Pattern。返回的 jobject 可以是全局引用或当前 local
// frame 内的局部引用，调用方只能在 frame 内使用。
jobject ResolveHostPattern(JNIEnv* env, HostRegexApi* api,
                           const std::u16string& pattern, jint flags) {
  PatternKey key{pattern, flags};
  {
    HostRegexState& state = State();
    std::lock_guard<std::mutex> lock(state.mu);
    auto it = state.pattern_cache.find(key);
    if (it != state.pattern_cache.end()) return it->second;
  }
  jstring jpattern = NewJString(env, pattern);
  if (jpattern == nullptr || HasException(env)) return nullptr;
  jobject local_pattern = env->functions->CallStaticObjectMethod(
      env, api->pattern_class, api->pattern_compile, jpattern,
      static_cast<jint>(flags));
  if (local_pattern == nullptr || HasException(env)) return nullptr;
  HostRegexState& state = State();
  std::lock_guard<std::mutex> lock(state.mu);
  auto it = state.pattern_cache.find(key);
  if (it != state.pattern_cache.end()) return it->second;
  if (state.pattern_cache.size() < kPatternCacheLimit) {
    jobject global_pattern = env->functions->NewGlobalRef(env, local_pattern);
    if (global_pattern != nullptr) {
      state.pattern_cache.emplace(std::move(key), global_pattern);
      return global_pattern;
    }
  }
  return local_pattern;
}

jobject CreateHostMatcher(JNIEnv* env, HostRegexApi* api, jobject pattern_obj,
                          const std::u16string& input) {
  jstring jinput = NewJString(env, input);
  if (jinput == nullptr || HasException(env)) return nullptr;
  jobject matcher = env->functions->CallObjectMethod(
      env, pattern_obj, api->pattern_matcher, jinput);
  if (matcher == nullptr || HasException(env)) return nullptr;
  return matcher;
}

}  // namespace

bool HostRegexMatch(const std::u16string& pattern, int32_t flags,
                    const std::u16string& input, int32_t mode,
                    int32_t arg0, int32_t arg1,
                    HostRegexMatchResult* out) {
  if (out == nullptr || mode < 0 || mode > 2) return false;
  JNIEnv* env = GetHostEnv();
  if (env == nullptr) return false;
  LocalFrame frame(env, 256);
  if (!frame.pushed) return false;
  HostRegexApi* api = ResolveApi(env);
  if (api == nullptr) return false;
  jobject pattern_obj =
      ResolveHostPattern(env, api, pattern, static_cast<jint>(flags));
  if (pattern_obj == nullptr) return false;
  jobject matcher = CreateHostMatcher(env, api, pattern_obj, input);
  if (matcher == nullptr) return false;

  if (mode == 2) {
    const int32_t find_from = arg0;
    const int32_t limit = arg1;
    if (limit != static_cast<int32_t>(input.size()) || find_from < 0 ||
        find_from > limit) {
      return false;
    }
    jobject region_result = env->functions->CallObjectMethod(
        env, matcher, api->matcher_region, static_cast<jint>(find_from),
        static_cast<jint>(limit));
    if (region_result == nullptr || HasException(env)) return false;
    // 模拟“完整输入上从 findFrom 开始下一次 find”的窗口语义：
    // 锚点仍按完整输入边界，lookaround 可看到 findFrom 之前的字符。
    jobject bounds_result = env->functions->CallObjectMethod(
        env, matcher, api->matcher_use_anchoring_bounds, JNI_FALSE);
    if (bounds_result == nullptr || HasException(env)) return false;
    bounds_result = env->functions->CallObjectMethod(
        env, matcher, api->matcher_use_transparent_bounds, JNI_TRUE);
    if (bounds_result == nullptr || HasException(env)) return false;
  } else {
    jobject region_result = env->functions->CallObjectMethod(
        env, matcher, api->matcher_region, static_cast<jint>(arg0),
        static_cast<jint>(arg1));
    if (region_result == nullptr || HasException(env)) return false;
  }

  jboolean matched = JNI_FALSE;
  if (mode == 0) {
    matched = env->functions->CallBooleanMethod(env, matcher, api->matcher_matches);
  } else if (mode == 1) {
    matched = env->functions->CallBooleanMethod(env, matcher, api->matcher_looking_at);
  } else {
    matched = env->functions->CallBooleanMethod(env, matcher, api->matcher_find);
  }
  if (HasException(env)) return false;

  jint group_count = env->functions->CallIntMethod(env, matcher,
                                                   api->matcher_group_count);
  if (group_count < 0 || HasException(env)) return false;
  if (group_count > kMaxGroups) return false;

  *out = HostRegexMatchResult{};
  out->matched = matched != JNI_FALSE;
  out->group_count = static_cast<int32_t>(group_count);
  if (out->matched) {
    const size_t count = static_cast<size_t>(group_count) + 1;
    out->present.assign(count, 0);
    out->groups.resize(count);
    out->starts.assign(count, -1);
    out->ends.assign(count, -1);
    for (size_t i = 0; i < count; ++i) {
      const jint index = static_cast<jint>(i);
      jint start = env->functions->CallIntMethod(env, matcher, api->matcher_start,
                                                 index);
      if (HasException(env)) return false;
      jint end = env->functions->CallIntMethod(env, matcher, api->matcher_end,
                                               index);
      if (HasException(env)) return false;
      out->starts[i] = static_cast<int32_t>(start);
      out->ends[i] = static_cast<int32_t>(end);
      jobject group = env->functions->CallObjectMethod(env, matcher,
                                                       api->matcher_group, index);
      if (HasException(env)) return false;
      if (group != nullptr) {
        std::u16string text;
        if (!CopyJString(env, static_cast<jstring>(group), &text)) return false;
        out->present[i] = 1;
        out->groups[i] = std::move(text);
        env->functions->DeleteLocalRef(env, group);
      }
    }
  }
  return true;
}

bool HostRegexReplace(const std::u16string& pattern, int32_t flags,
                      const std::u16string& input,
                      const std::u16string& replacement, bool all,
                      std::u16string* out) {
  if (out == nullptr) return false;
  JNIEnv* env = GetHostEnv();
  if (env == nullptr) return false;
  LocalFrame frame(env, 64);
  if (!frame.pushed) return false;
  HostRegexApi* api = ResolveApi(env);
  if (api == nullptr) return false;
  jobject pattern_obj =
      ResolveHostPattern(env, api, pattern, static_cast<jint>(flags));
  if (pattern_obj == nullptr) return false;
  jobject matcher = CreateHostMatcher(env, api, pattern_obj, input);
  if (matcher == nullptr) return false;
  jstring jreplacement = NewJString(env, replacement);
  if (jreplacement == nullptr || HasException(env)) return false;
  jobject result = env->functions->CallObjectMethod(
      env, matcher,
      all ? api->matcher_replace_all : api->matcher_replace_first, jreplacement);
  if (result == nullptr || HasException(env)) return false;
  if (!CopyJString(env, static_cast<jstring>(result), out)) return false;
  return true;
}

}  // namespace nestvm::runtime