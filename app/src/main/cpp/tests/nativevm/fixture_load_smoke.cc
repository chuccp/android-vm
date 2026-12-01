#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

#include <unistd.h>

#include "nativevm/guest_native_runtime.h"

namespace {

bool ReadFile(const std::string& path, std::vector<uint8_t>* bytes) {
  std::ifstream input(path, std::ios::binary);
  if (!input) return false;
  bytes->assign(std::istreambuf_iterator<char>(input),
                std::istreambuf_iterator<char>());
  return true;
}

bool Check(bool condition, const std::string& message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << "\n";
    return false;
  }
  std::cout << "PASS: " << message << "\n";
  return true;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 3) {
    std::cerr << "usage: fixture_load_smoke <payload.so> <fixture.so>\n";
    return 2;
  }
  std::vector<uint8_t> payload_elf;
  std::vector<uint8_t> fixture_elf;
  if (!ReadFile(argv[1], &payload_elf) || !ReadFile(argv[2], &fixture_elf)) {
    std::cerr << "FAIL: cannot read fixture inputs\n";
    return 2;
  }

  dexvm::nativevm::GuestNativeRuntime runtime;
  dexvm::nativevm::NativeLoadResult payload =
      runtime.Load(payload_elf, "/data/app/lib/arm64/libhardened_payload.so");
  if (!payload.ok) {
    std::cerr << "FAIL: payload load: " << payload.error << "\n";
    return 1;
  }
  bool pass = true;
  pass &= Check(runtime.image() != nullptr && runtime.image()->generation() == 1,
                "first session module generation is 1");
  dexvm::nativevm::NativeLoadResult fixture =
      runtime.Load(fixture_elf, "/data/app/lib/arm64/libhardened_fixture.so",
                   true, true);
  pass &= Check(fixture.ok, fixture.ok ? "fixture loaded by guest ELF loader"
                                       : fixture.error);
  if (!fixture.ok) return 1;
  pass &= Check(runtime.image() != nullptr && runtime.image()->generation() == 2,
                "second module generation advances in-session");
  pass &= Check(!runtime.has_executable_guest_range(),
                "payload+fixture have no executable guest mapping");
  bool module_metadata_ok = true;
  for (const auto& range : runtime.address_space().ranges()) {
    if (range.kind != dexvm::nativevm::GuestMemoryKind::kModuleImage) continue;
    module_metadata_ok &= range.generation != 0 && range.page_size != 0;
  }
  pass &= Check(module_metadata_ok,
                "module ranges carry page size and generation metadata");

  dexvm::nativevm::GuestSymbol mix;
  dexvm::nativevm::GuestSymbol on_load_symbol;
  dexvm::nativevm::GuestSymbol pthread_symbol;
  pass &= Check(runtime.FindExport("hp_mix_7f", &mix),
                "payload export retained in guest module graph");
  pass &= Check(runtime.FindExport("JNI_OnLoad", &on_load_symbol),
                "fixture JNI_OnLoad export retained");
  pass &= Check(runtime.FindExport(
                    "Java_com_coke_vm_HardenedNativeFixture_nativePthreadProbe",
                    &pthread_symbol),
                "fixture direct pthread JNI export retained");
  pass &= Check(on_load_symbol.address > mix.address,
                "fixture and payload occupy distinct guest modules");
  pass &= Check(runtime.CallExport("hp_alive_7f", {}).value == 1,
                "cross-module payload state is live");

  std::string jni_error;
  pass &= Check(runtime.PrepareJniShell(&jni_error),
                jni_error.empty() ? "guest JavaVM/JNIEnv shell prepared" : jni_error);
  dexvm::nativevm::NativeCallResult on_load = runtime.CallJniOnLoad();
  pass &= Check(on_load.ok && on_load.value == 0x00010006,
                on_load.ok ? "JNI_OnLoad returned JNI_VERSION_1_6"
                           : on_load.error);

  dexvm::nativevm::NativeCallResult mixed = runtime.CallExport(
      "Java_com_coke_vm_HardenedNativeFixture_a", {0, 0, 7});
  pass &= Check(mixed.ok && mixed.value == 722178,
                "fixture a(7) executes through guest CPU and payload");
  dexvm::nativevm::NativeCallResult pthread = runtime.CallExport(
      "Java_com_coke_vm_HardenedNativeFixture_nativePthreadProbe",
      {runtime.guest_jni_env(), 0});
  pass &= Check(pthread.ok && pthread.value == 588,
                pthread.ok ? "fixture pthread probe passed (result " +
                                 std::to_string(pthread.value) + ")"
                           : pthread.error);

  dexvm::nativevm::NativeCallResult identity = runtime.CallExport(
      "Java_com_coke_vm_HardenedNativeFixture_c", {0, 0});
  const uint32_t expected_identity =
      1u ^ static_cast<uint32_t>(::getpid());
  if (!identity.ok ||
      (static_cast<uint32_t>(identity.value) != expected_identity &&
       static_cast<uint32_t>(identity.value) != (expected_identity ^ 1u))) {
    std::cerr << "fixture c: ok=" << identity.ok << " value=" << identity.value
              << " expected=" << expected_identity
              << " error=" << identity.error << "\n";
  }
  pass &= Check(identity.ok &&
                    (static_cast<uint32_t>(identity.value) == expected_identity ||
                     static_cast<uint32_t>(identity.value) == (expected_identity ^ 1u)),
                "fixture c() executes dladdr/getpid identity path");

  dexvm::nativevm::GuestNativeRuntime second_session;
  dexvm::nativevm::NativeLoadResult second_payload =
      second_session.Load(payload_elf, "/data/app/lib/arm64/libhardened_payload.so");
  pass &= Check(second_payload.ok && second_session.image() != nullptr &&
                    second_session.image()->generation() == 1,
                "new session restarts module generation at 1");
  return pass ? 0 : 1;
}
