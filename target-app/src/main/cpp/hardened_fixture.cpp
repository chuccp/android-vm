#include <jni.h>

#include <android/log.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/futex.h>
#include <pthread.h>
#include <sys/prctl.h>
#include <sys/mman.h>
#include <sys/ptrace.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/time.h>
#include <sys/utsname.h>
#include <time.h>
#include <unistd.h>

#include <array>
#include <cctype>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <strings.h>
#include <vector>

extern "C" int hp_mix_7f(int value);
extern "C" int hp_alive_7f();

namespace {

constexpr uint32_t kCookieSeed = 0x6d763263U;
constexpr uint32_t kCookieMask = 0xa5c33c5aU;
constexpr uint32_t kResultBias = 4919U;
constexpr uint8_t kEncryptedText[] = {
    0x2b, 0x79, 0x81, 0x2d, 0x9e, 0x88, 0x32,
    0x56, 0xdf, 0x95, 0x74, 0x1c, 0x00, 0x99,
};

volatile uint32_t g_fixture_cookie = 0;
volatile uint32_t g_fixture_calls = 0;
extern "C" volatile uint32_t g_syscall_stage = 0;

extern "C" void FixtureInitialize() __attribute__((constructor));
extern "C" void FixtureInitialize() {
  g_fixture_cookie = kCookieSeed ^ kCookieMask;
}

bool CookieValid() {
  return g_fixture_cookie == (kCookieSeed ^ kCookieMask);
}

bool TraceDetected() {
  FILE* status = std::fopen("/proc/self/status", "r");
  if (status == nullptr) return false;
  std::array<char, 256> line{};
  bool traced = false;
  while (std::fgets(line.data(), static_cast<int>(line.size()), status)) {
    if (std::strncmp(line.data(), "TracerPid:", 10) == 0) {
      traced = std::strtol(line.data() + 10, nullptr, 10) != 0;
      break;
    }
  }
  std::fclose(status);
  return traced;
}

uint32_t RuntimeKey() {
  return static_cast<uint32_t>(getpid()) ^
      (TraceDetected() ? 1U : 0U);
}

std::array<char, sizeof(kEncryptedText) + 1> DecryptFixtureText() {
  std::array<char, sizeof(kEncryptedText) + 1> output{};
  uint8_t rolling = 0x5d;
  for (size_t index = 0; index < sizeof(kEncryptedText); ++index) {
    output[index] = static_cast<char>(
        kEncryptedText[index] ^ rolling);
    rolling = static_cast<uint8_t>(
        rolling * 33U + 0x17U + index);
  }
  return output;
}

int FormatVa(char* output, size_t capacity, const char* format, ...) {
  va_list arguments;
  va_start(arguments, format);
  const int result = std::vsnprintf(output, capacity, format, arguments);
  va_end(arguments);
  return result;
}

int AllocateAndFormat(char** output, const char* format, ...) {
  va_list arguments;
  va_start(arguments, format);
  const int result = vasprintf(output, format, arguments);
  va_end(arguments);
  return result;
}

}  // namespace

static jbyteArray JNICALL FixtureArray(
    JNIEnv* env, jclass, jbyteArray input) {
  if (input == nullptr) {
    env->ThrowNew(
        env->FindClass("java/lang/NullPointerException"),
        "hardened byte array is null");
    return 0;
  }
  const jsize length = env->GetArrayLength(input);
  std::vector<jbyte> bytes(static_cast<size_t>(length));
  env->GetByteArrayRegion(input, 0, length, bytes.data());
  uint8_t rolling = 0x5d;
  for (jsize index = 0; index < length; ++index) {
    bytes[static_cast<size_t>(index)] ^= static_cast<jbyte>(rolling);
    rolling = static_cast<uint8_t>(
        rolling * 33U + 0x17U + index);
  }
  jbyteArray output = env->NewByteArray(length);
  if (output != nullptr && length > 0) {
    env->SetByteArrayRegion(
        output, 0, length, bytes.data());
  }
  return output;
}

static jint JNICALL FixtureCallback(JNIEnv* env, jclass fixture) {
  const jmethodID callback = env->GetStaticMethodID(
      fixture, "onNativeCallback", "(I)V");
  if (callback == nullptr) return -1;
  env->CallStaticVoidMethod(fixture, callback, 0x4f21);
  return env->ExceptionCheck() ? -2 : 0x4f21;
}

static jint FixtureDirectBuffer(JNIEnv* env, jclass) {
  unsigned char storage[8] = {1, 2, 3, 4, 5, 6, 7, 8};
  jobject buffer = env->NewDirectByteBuffer(storage, sizeof(storage));
  if (buffer == nullptr) return -1;
  if (env->GetDirectBufferAddress(buffer) != storage) return -2;
  if (env->GetDirectBufferCapacity(buffer) !=
      static_cast<jlong>(sizeof(storage))) {
    return -3;
  }
  jclass buffer_class = env->GetObjectClass(buffer);
  jmethodID put = buffer_class == nullptr
                      ? nullptr
                      : env->GetMethodID(buffer_class, "put",
                                         "(IB)Ljava/nio/ByteBuffer;");
  jmethodID get = buffer_class == nullptr
                      ? nullptr
                      : env->GetMethodID(buffer_class, "get", "(I)B");
  if (put == nullptr || get == nullptr) return -4;
  env->CallObjectMethod(buffer, put, 3, 0x5a);
  if (env->ExceptionCheck() || storage[3] != 0x5a) return -5;
  if (env->CallByteMethod(buffer, get, 3) != 0x5a) return -6;

  jclass byte_buffer =
      env->FindClass("java/nio/ByteBuffer");
  jmethodID allocate =
      byte_buffer == nullptr
          ? nullptr
          : env->GetStaticMethodID(
                byte_buffer, "allocate", "(I)Ljava/nio/ByteBuffer;");
  if (allocate == nullptr) return -7;
  jobject heap =
      env->CallStaticObjectMethod(byte_buffer, allocate, 8);
  if (heap == nullptr ||
      env->GetDirectBufferAddress(heap) != nullptr ||
      env->GetDirectBufferCapacity(heap) != -1) {
    return -8;
  }
  env->DeleteLocalRef(heap);
  env->DeleteLocalRef(buffer);
  return 603;
}

static void JNICALL FixtureThrow(JNIEnv* env, jclass) {
  env->ThrowNew(
      env->FindClass("java/lang/IllegalArgumentException"),
      "hardened-native-failure");
}

static jint JNICALL FixtureIntegrity(JNIEnv*, jclass) {
  if (!CookieValid() || hp_alive_7f() != 1) return -1;
  Dl_info info{};
  if (dladdr(
          reinterpret_cast<void*>(&hp_mix_7f),
          &info) == 0 ||
      info.dli_fname == nullptr) {
    return -2;
  }
  return hp_mix_7f(11);
}

static jint JNICALL FixturePthread(JNIEnv*, jclass) {
  pthread_attr_t attr;
  if (pthread_attr_init(&attr) != 0 ||
      pthread_attr_setstacksize(&attr, 64 * 1024) != 0) {
    return -1;
  }
  size_t stack_size = 0;
  if (pthread_attr_getstacksize(&attr, &stack_size) != 0 ||
      stack_size != 64 * 1024) {
    pthread_attr_destroy(&attr);
    return -2;
  }
  pthread_attr_destroy(&attr);

  const pthread_t self = pthread_self();
  char name[16] = {};
  if (pthread_setname_np(self, "vm-native") != 0) return -9;
  if (pthread_gettid_np(self) <= 0) return -3;
  if (pthread_getname_np(self, name, sizeof(name)) != 0) return -4;
  constexpr char kExpectedName[] = "vm-native";
  for (size_t index = 0; index < sizeof(kExpectedName); ++index) {
    if (name[index] != kExpectedName[index]) {
      return -100 - static_cast<int>(index);
    }
  }

  pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
  if (pthread_mutex_lock(&mutex) != 0 ||
      pthread_mutex_trylock(&mutex) != EBUSY ||
      pthread_mutex_unlock(&mutex) != 0) {
    return -6;
  }

  pthread_spinlock_t spin;
  if (pthread_spin_init(&spin, PTHREAD_PROCESS_PRIVATE) != 0 ||
      pthread_spin_lock(&spin) != 0 ||
      pthread_spin_trylock(&spin) != EBUSY ||
      pthread_spin_unlock(&spin) != 0 ||
      pthread_spin_destroy(&spin) != 0) {
    return -7;
  }

  uint32_t futex_word = 0;
  const int wake_op =
      FUTEX_OP(FUTEX_OP_SET, 1, FUTEX_OP_CMP_EQ, 0);
  if (syscall(__NR_futex, &futex_word, FUTEX_WAKE_OP, 0, 0,
              &futex_word, wake_op) != 0 ||
      futex_word != 1) {
    return -8;
  }
  return 588;
}

static jint JNICALL FixtureSyscall(JNIEnv*, jclass) {
  g_syscall_stage = 1;
  const size_t page_size = static_cast<size_t>(getpagesize());
  if (page_size < 4096 || (page_size & (page_size - 1)) != 0) return -1;
  g_syscall_stage = 2;
  void* mapping = mmap(nullptr, page_size, PROT_READ | PROT_WRITE,
                       MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (mapping == MAP_FAILED ||
      (reinterpret_cast<uintptr_t>(mapping) & (page_size - 1)) != 0) {
    return -2;
  }
  *static_cast<uint32_t*>(mapping) = 0x5a17u;
  if (mprotect(mapping, page_size, PROT_READ) != 0 ||
      munmap(mapping, page_size) != 0) {
    return -3;
  }

  const char* shared_path = "/tmp/nestvm-shared-mmap.tmp";
  if (access("/data/user/0/com.nestvm.host/cache", F_OK) == 0) {
    shared_path =
        "/data/user/0/com.nestvm.host/cache/nestvm-shared-mmap.tmp";
  }
  const int shared_fd = open(shared_path, O_RDWR | O_CREAT | O_TRUNC, 0600);
  if (shared_fd < 0) return -9;
  const uint8_t seed = 'a';
  if (write(shared_fd, &seed, 1) != 1) return -10;
  void* shared_mapping = mmap(nullptr, page_size, PROT_READ | PROT_WRITE,
                              MAP_SHARED, shared_fd, 0);
  if (shared_mapping == MAP_FAILED) return -11;
  *static_cast<uint8_t*>(shared_mapping) = 's';
  if (msync(shared_mapping, page_size, MS_SYNC) != 0 ||
      munmap(shared_mapping, page_size) != 0 ||
      lseek(shared_fd, 0, SEEK_SET) != 0) {
    return -12;
  }
  uint8_t shared_read = 0;
  if (read(shared_fd, &shared_read, 1) != 1 || shared_read != 's') return -13;
  close(shared_fd);
  unlink(shared_path);

  g_syscall_stage = 3;
  int pipe_fds[2] = {-1, -1};
  if (pipe(pipe_fds) != 0) return -4;
  const uint8_t byte = 0x7c;
  uint8_t read_back = 0;
  if (write(pipe_fds[1], &byte, 1) != 1 ||
      read(pipe_fds[0], &read_back, 1) != 1 || read_back != byte) {
    return -5;
  }
  close(pipe_fds[0]);
  close(pipe_fds[1]);

  g_syscall_stage = 4;
  uint8_t random_bytes[8] = {};
  struct timespec now {};
  if (syscall(__NR_getrandom, random_bytes, sizeof(random_bytes), 0) !=
          static_cast<ssize_t>(sizeof(random_bytes)) ||
      clock_gettime(CLOCK_REALTIME, &now) != 0 || now.tv_sec <= 0) {
    return -6;
  }

  g_syscall_stage = 5;
  void* library = dlopen("libhardened_payload.so", RTLD_NOW);
  if (library == nullptr) return -7;
  g_syscall_stage = 6;
  using Mix = int (*)(int);
  auto mix = reinterpret_cast<Mix>(dlsym(library, "hp_mix_7f"));
  if (mix == nullptr || mix(11) != 204) return -8;
  g_syscall_stage = 7;
  dlclose(library);
  g_syscall_stage = 8;
  return 589;
}

extern "C" JNIEXPORT jint JNICALL
Java_com_coke_vm_HardenedNativeFixture_nativePthreadProbe(
    JNIEnv* env, jclass fixture) {
  return FixturePthread(env, fixture);
}

extern "C" JNIEXPORT jint JNICALL
Java_com_coke_vm_HardenedNativeFixture_nativeSyscallProbe(
    JNIEnv* env, jclass fixture) {
  return FixtureSyscall(env, fixture);
}

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(
    JavaVM* vm, void* reserved) {
  if (!CookieValid() || reserved != nullptr || vm == nullptr) {
    return JNI_ERR;
  }
  JNIEnv* env = nullptr;
  if (vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK ||
      env == nullptr) {
    return JNI_ERR;
  }
  Dl_info info{};
  if (dladdr(reinterpret_cast<void*>(&JNI_OnLoad), &info) == 0 ||
      info.dli_fname == nullptr) {
    return JNI_ERR;
  }
  if (TraceDetected()) {
    __android_log_print(
        ANDROID_LOG_WARN, "HardenedFixture",
        "debugger-like tracer detected; compatibility path enabled");
  }
  return JNI_VERSION_1_6;
}

extern "C" JNIEXPORT jint JNICALL
Java_com_coke_vm_HardenedNativeFixture_a(
    JNIEnv*, jclass, jint value) {
  if (!CookieValid()) return -1;
  g_fixture_calls = g_fixture_calls + 1U;
  const uint32_t mixed =
      static_cast<uint32_t>(value) ^ 0x5a5aU;
  return static_cast<jint>(
      mixed * 31U + kResultBias +
      static_cast<uint32_t>(hp_mix_7f(value)));
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_coke_vm_HardenedNativeFixture_b(
    JNIEnv* env, jclass) {
  if (!CookieValid()) return nullptr;
  g_fixture_calls = g_fixture_calls + 1U;
  const auto decrypted = DecryptFixtureText();
  return env->NewStringUTF(decrypted.data());
}

extern "C" JNIEXPORT jint JNICALL
Java_com_coke_vm_HardenedNativeFixture_c(
    JNIEnv*, jclass) {
  if (!CookieValid()) return -1;
  Dl_info info{};
  const bool resolved =
      dladdr(
          reinterpret_cast<void*>(
              &Java_com_coke_vm_HardenedNativeFixture_a),
          &info) != 0 &&
      info.dli_fname != nullptr;
  return resolved
      ? static_cast<jint>(g_fixture_calls ^ RuntimeKey())
      : -2;
}

extern "C" JNIEXPORT jint JNICALL
Java_com_coke_vm_HardenedNativeFixture_nativeJniBehaviorProbe(
    JNIEnv* env, jclass) {
  jclass fixture = env->FindClass("com/coke/vm/HardenedNativeFixture");
  if (fixture == nullptr) return -1;
  jmethodID value_method = env->GetStaticMethodID(
      fixture, "jniBehaviorValue", "()I");
  if (value_method == nullptr) return -2;
  if (env->CallStaticIntMethodA(fixture, value_method, nullptr) != 594) {
    return -3;
  }

  jintArray array = env->NewIntArray(2);
  jint source[2] = {17, 25};
  jint observed[2] = {};
  if (array == nullptr) return -4;
  env->SetIntArrayRegion(array, 0, 2, source);
  env->GetIntArrayRegion(array, 0, 2, observed);
  if (observed[0] != 17 || observed[1] != 25) return -5;

  jstring text = env->NewStringUTF("guest-jni");
  if (text == nullptr) return -6;
  const char* chars = env->GetStringUTFChars(text, nullptr);
  if (chars == nullptr) return -7;
  const bool text_ok =
      env->GetStringUTFLength(text) == 9 &&
      chars[0] == 'g' && chars[8] == 'i';
  env->ReleaseStringUTFChars(text, chars);
  return text_ok ? 594 : -8;
}

extern "C" JNIEXPORT jint JNICALL
Java_com_coke_vm_HardenedNativeFixture_nativeFormatProbe(
    JNIEnv*, jclass) {
  char direct[64] = {};
  const int direct_length =
      std::snprintf(direct, sizeof(direct), "fmt:%d:%s:%08x", -7, "guest", 42);
  if (direct_length != 21) return -1;
  if (std::strcmp(direct, "fmt:-7:guest:0000002a") != 0) {
    __android_log_print(ANDROID_LOG_ERROR, "HardenedFormat",
                        "direct len=%d text=%s", direct_length, direct);
    return -2;
  }

  char variadic[64] = {};
  const int variadic_length =
      FormatVa(variadic, sizeof(variadic), "va:%s:%d:%.1f", "ok", 9, 1.5);
  if (variadic_length != 11) return -3;
  if (std::strcmp(variadic, "va:ok:9:1.5") != 0) return -4;

  char* allocated = nullptr;
  const int allocated_length =
      AllocateAndFormat(&allocated, "alloc:%d:%s", 17, "guest");
  const bool allocated_ok =
      allocated_length == 14 && allocated != nullptr &&
      std::strcmp(allocated, "alloc:17:guest") == 0;
  std::free(allocated);
  if (!allocated_ok) return -5;

  __android_log_print(ANDROID_LOG_INFO, "HardenedFormat", "%s", direct);
  return 596;
}

extern "C" JNIEXPORT jint JNICALL
Java_com_coke_vm_HardenedNativeFixture_nativeMathProbe(
    JNIEnv*, jclass) {
  volatile double value = 2.0;
  volatile float value_f = 0.5f;
  if (std::fabs(std::pow(value, 10.0) - 1024.0) > 1e-12) return -1;
  if (std::fabs(std::sin(value) - 0.9092974268256817) > 1e-12) return -2;
  if (std::fmax(value, -value) != 2.0) return -3;
  if (std::fabs(std::sinf(value_f) - 0.47942555f) > 1e-6f) return -4;
  if (std::fmaf(value_f, 3.0f, 1.0f) != 2.5f) return -5;
  return 597;
}

extern "C" JNIEXPORT jint JNICALL
Java_com_coke_vm_HardenedNativeFixture_nativeSystemProbe(
    JNIEnv*, jclass) {
  struct utsname identity = {};
  if (uname(&identity) != 0) return -1;
  if (std::strcmp(identity.sysname, "Linux") != 0 ||
      std::strcmp(identity.machine, "aarch64") != 0) {
    return -2;
  }

  struct timeval current = {};
  if (gettimeofday(&current, nullptr) != 0 || current.tv_sec <= 0) {
    return -3;
  }

  struct timespec delay = {};
  delay.tv_nsec = 1000000;
  if (nanosleep(&delay, nullptr) != 0) return -4;
  if (prctl(PR_GET_DUMPABLE) != 1) return -5;

  errno = 0;
  if (ptrace(PTRACE_TRACEME, 0, nullptr, nullptr) != -1 ||
      errno != EPERM) {
    return -6;
  }
  return 598;
}

extern "C" JNIEXPORT jint JNICALL
Java_com_coke_vm_HardenedNativeFixture_nativeLibcProbe(
    JNIEnv*, jclass) {
  using Copy = char* (*)(char*, const char*);
  using Append = char* (*)(char*, const char*);
  using FindString = char* (*)(char*, const char*);
  using CompareIgnoreCase = int (*)(const char*, const char*);
  using ConvertLong = unsigned long (*)(const char*, char**, int);
  using IsAlphaNumeric = int (*)(int);
  using ToLower = int (*)(int);

  volatile Copy copy = &strcpy;
  volatile Append append = &strcat;
  volatile FindString find_string = &strstr;
  volatile CompareIgnoreCase compare_ignore_case = &strcasecmp;
  volatile ConvertLong convert_long = &strtoul;
  volatile IsAlphaNumeric is_alpha_numeric = &isalnum;
  volatile ToLower to_lower = &tolower;

  char value[64] = {};
  if (copy(value, "Abc:123") != value) return -1;
  if (append(value, ":x") != value) return -2;
  if (std::strcmp(value, "Abc:123:x") != 0) return -3;
  if (std::strchr(value, ':') != value + 3) return -4;
  if (find_string(value, "123") != value + 4) return -5;
  if (compare_ignore_case(value, "abc:123:x") != 0) return -6;
  if (std::atoi("42") != 42) return -7;
  char* end = nullptr;
  if (convert_long("ff", &end, 16) != 255 || end == nullptr ||
      *end != '\0') {
    return -8;
  }
  if (is_alpha_numeric('A') == 0 || to_lower('A') != 'a') return -9;
  return 599;
}

extern "C" JNIEXPORT jint JNICALL
Java_com_coke_vm_HardenedNativeFixture_nativeSocketProbe(
    JNIEnv*, jclass) {
  int pair[2] = {-1, -1};
  if (socketpair(AF_UNIX, SOCK_STREAM, 0, pair) != 0) return -1;
  const char outgoing[] = "ping";
  char incoming[5] = {};
  if (write(pair[0], outgoing, 4) != 4) return -2;
  if (read(pair[1], incoming, 4) != 4) return -3;
  if (std::memcmp(incoming, outgoing, 4) != 0) return -4;
  if (shutdown(pair[0], SHUT_WR) != 0) return -5;
  close(pair[0]);
  close(pair[1]);
  return 600;
}

extern "C" JNIEXPORT jint JNICALL
Java_com_coke_vm_HardenedNativeFixture_nativeEnvProbe(
    JNIEnv*, jclass) {
  if (setenv("NESTSPACE_VM_ENV", "guest", 1) != 0) return -1;
  const char* value = getenv("NESTSPACE_VM_ENV");
  if (value == nullptr || std::strcmp(value, "guest") != 0) return -2;
  if (setenv("NESTSPACE_VM_ENV", "ignored", 0) != 0) return -3;
  value = getenv("NESTSPACE_VM_ENV");
  if (value == nullptr || std::strcmp(value, "guest") != 0) return -4;
  if (setenv("NESTSPACE_VM_ENV", "updated", 1) != 0) return -5;
  value = getenv("NESTSPACE_VM_ENV");
  if (value == nullptr || std::strcmp(value, "updated") != 0) return -6;
  if (unsetenv("NESTSPACE_VM_ENV") != 0) return -7;
  if (getenv("NESTSPACE_VM_ENV") != nullptr) return -8;
  return 601;
}

const JNINativeMethod kFixtureMethods[] = {
    {const_cast<char*>("a"), const_cast<char*>("(I)I"),
     reinterpret_cast<void*>(&Java_com_coke_vm_HardenedNativeFixture_a)},
    {const_cast<char*>("b"), const_cast<char*>("()Ljava/lang/String;"),
     reinterpret_cast<void*>(&Java_com_coke_vm_HardenedNativeFixture_b)},
    {const_cast<char*>("c"), const_cast<char*>("()I"),
     reinterpret_cast<void*>(&Java_com_coke_vm_HardenedNativeFixture_c)},
    {const_cast<char*>("d"), const_cast<char*>("([B)[B"),
     reinterpret_cast<void*>(&FixtureArray)},
    {const_cast<char*>("e"), const_cast<char*>("()V"),
     reinterpret_cast<void*>(&FixtureThrow)},
    {const_cast<char*>("f"), const_cast<char*>("()I"),
     reinterpret_cast<void*>(&FixtureIntegrity)},
    {const_cast<char*>("g"), const_cast<char*>("()I"),
     reinterpret_cast<void*>(&FixtureCallback)},
    {const_cast<char*>("nativeJniBehaviorProbe"),
     const_cast<char*>("()I"),
     reinterpret_cast<void*>(
         &Java_com_coke_vm_HardenedNativeFixture_nativeJniBehaviorProbe)},
    {const_cast<char*>("nativeFormatProbe"),
     const_cast<char*>("()I"),
     reinterpret_cast<void*>(
         &Java_com_coke_vm_HardenedNativeFixture_nativeFormatProbe)},
    {const_cast<char*>("nativeMathProbe"),
     const_cast<char*>("()I"),
     reinterpret_cast<void*>(
         &Java_com_coke_vm_HardenedNativeFixture_nativeMathProbe)},
    {const_cast<char*>("nativeSystemProbe"),
     const_cast<char*>("()I"),
     reinterpret_cast<void*>(
         &Java_com_coke_vm_HardenedNativeFixture_nativeSystemProbe)},
    {const_cast<char*>("nativeLibcProbe"),
     const_cast<char*>("()I"),
     reinterpret_cast<void*>(
         &Java_com_coke_vm_HardenedNativeFixture_nativeLibcProbe)},
    {const_cast<char*>("nativeSocketProbe"),
     const_cast<char*>("()I"),
     reinterpret_cast<void*>(
         &Java_com_coke_vm_HardenedNativeFixture_nativeSocketProbe)},
    {const_cast<char*>("nativeEnvProbe"),
     const_cast<char*>("()I"),
     reinterpret_cast<void*>(
         &Java_com_coke_vm_HardenedNativeFixture_nativeEnvProbe)},
    {const_cast<char*>("nativeDirectBufferProbe"),
     const_cast<char*>("()I"),
     reinterpret_cast<void*>(&FixtureDirectBuffer)},
};

extern "C" JNIEXPORT void JNICALL
Java_com_coke_vm_HardenedNativeFixture_register(
    JNIEnv* env, jclass) {
  jclass fixture = env->FindClass(
      "com/coke/vm/HardenedNativeFixture");
  if (fixture == nullptr) return;
  env->RegisterNatives(
      fixture, kFixtureMethods,
      static_cast<jint>(
          sizeof(kFixtureMethods) / sizeof(kFixtureMethods[0])));
  env->DeleteLocalRef(fixture);
}
