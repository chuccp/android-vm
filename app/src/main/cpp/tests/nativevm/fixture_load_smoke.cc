#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

#include <cstdlib>
#include <unistd.h>

#include "nativevm/native_runtime.h"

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

void AppendMovWide(std::vector<uint32_t>* code, int reg, uint64_t value) {
  code->push_back(0xD2800000u | (static_cast<uint32_t>(value & 0xFFFFu) << 5) |
                  static_cast<uint32_t>(reg));
  for (int shift = 16; shift <= 48; shift += 16) {
    code->push_back(0xF2800000u |
                    (static_cast<uint32_t>(shift / 16) << 21) |
                    (static_cast<uint32_t>((value >> shift) & 0xFFFFu) << 5) |
                    static_cast<uint32_t>(reg));
  }
}

void AppendMovSmall(std::vector<uint32_t>* code, int reg, uint32_t value) {
  code->push_back(0xD2800000u |
                  (static_cast<uint32_t>(value & 0xFFFFu) << 5) |
                  static_cast<uint32_t>(reg));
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

  nestvm::nativevm::NativeRuntime runtime;
  char process_root_template[] = "/tmp/nestvm-fixture-root-XXXXXX";
  char* process_root = ::mkdtemp(process_root_template);
  if (process_root == nullptr) return 1;
  runtime.SetProcessIdentity("com.nestvm.host", process_root, 10001, 10000,
                             20001);
  nestvm::nativevm::NativeLoadResult payload =
      runtime.Load(payload_elf, "/data/app/lib/arm64/libhardened_payload.so");
  if (!payload.ok) {
    std::cerr << "FAIL: payload load: " << payload.error << "\n";
    return 1;
  }
  bool pass = true;
  pass &= Check(runtime.image() != nullptr && runtime.image()->generation() == 1,
                "first session module generation is 1");
  nestvm::nativevm::NativeLoadResult fixture =
      runtime.Load(fixture_elf, "/data/app/lib/arm64/libhardened_fixture.so",
                   true, true);
  pass &= Check(fixture.ok, fixture.ok ? "fixture loaded by guest ELF loader"
                                       : fixture.error);
  if (!fixture.ok) return 1;
  const auto& versioned = runtime.image()->versioned_symbols();
  bool libc_version_found = false;
  for (const auto& [name, version] : versioned) {
    if (name.rfind("__cxa_finalize@", 0) == 0 && version == "LIBC") {
      libc_version_found = true;
      break;
    }
  }
  pass &= Check(libc_version_found,
                "ELF version tables retain imported LIBC symbol versions");
  pass &= Check(runtime.image() != nullptr && runtime.image()->generation() == 2,
                "second module generation advances in-session");
  pass &= Check(!runtime.has_executable_guest_range(),
                "payload+fixture have no executable guest mapping");
  bool module_metadata_ok = true;
  for (const auto& range : runtime.address_space().ranges()) {
    if (range.kind != nestvm::nativevm::GuestMemoryKind::kModuleImage) continue;
    module_metadata_ok &= range.generation != 0 && range.page_size != 0;
  }
  pass &= Check(module_metadata_ok,
                "module ranges carry page size and generation metadata");

  nestvm::nativevm::GuestSymbol mix;
  nestvm::nativevm::GuestSymbol on_load_symbol;
  nestvm::nativevm::GuestSymbol pthread_symbol;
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
  nestvm::nativevm::NativeCallResult on_load = runtime.CallJniOnLoad();
  pass &= Check(on_load.ok && on_load.value == 0x00010006,
                on_load.ok ? "JNI_OnLoad returned JNI_VERSION_1_6"
                           : on_load.error);

  nestvm::nativevm::NativeCallResult mixed = runtime.CallExport(
      "Java_com_coke_vm_HardenedNativeFixture_a", {0, 0, 7});
  pass &= Check(mixed.ok && mixed.value == 722178,
                "fixture a(7) executes through guest CPU and payload");

  uint64_t dlopen_token = 0;
  uint64_t dlsym_token = 0;
  const uint64_t dl_arena = runtime.AllocateGuestMemory(0x1000, 16, &jni_error);
  const std::string payload_path =
      "/data/app/lib/arm64/libhardened_payload.so";
  const std::string symbol_name = "hp_mix_7f";
  if (dl_arena == 0 ||
      !runtime.FindExternalSymbol("dlopen", &dlopen_token) ||
      !runtime.FindExternalSymbol("dlsym", &dlsym_token)) {
    return 1;
  }
  const uint64_t path_address = dl_arena + 0x100;
  const uint64_t symbol_address = dl_arena + 0x180;
  const uint64_t handle_out = dl_arena + 0x200;
  const uint64_t function_out = dl_arena + 0x208;
  const uint64_t dl_program = dl_arena + 0x400;
  std::vector<uint32_t> dl_code;
  dl_code.push_back(0x910003D3u);  // mov x19, x30
  AppendMovWide(&dl_code, 16, dlopen_token);
  AppendMovWide(&dl_code, 0, path_address);
  AppendMovSmall(&dl_code, 1, 2);  // RTLD_NOW
  dl_code.push_back(0xD63F0200u);  // blr x16
  dl_code.push_back(0xAA0003F4u);  // mov x20, x0
  AppendMovWide(&dl_code, 16, handle_out);
  dl_code.push_back(0xF9000214u);  // str x20, [x16]
  AppendMovWide(&dl_code, 16, dlsym_token);
  dl_code.push_back(0xAA1403E0u);  // mov x0, x20
  AppendMovWide(&dl_code, 1, symbol_address);
  dl_code.push_back(0xD63F0200u);  // blr x16
  dl_code.push_back(0xAA0003F5u);  // mov x21, x0
  AppendMovWide(&dl_code, 16, function_out);
  dl_code.push_back(0xF9000215u);  // str x21, [x16]
  dl_code.push_back(0xAA1503F0u);  // mov x16, x21
  AppendMovSmall(&dl_code, 0, 11);
  dl_code.push_back(0xD63F0200u);  // blr x16
  dl_code.push_back(0x9100027Eu);  // mov x30, x19
  dl_code.push_back(0xD65F03C0u);  // ret
  pass &= Check(
      runtime.address_space().Write(path_address, payload_path.c_str(),
                                    payload_path.size() + 1) &&
          runtime.address_space().Write(symbol_address, symbol_name.c_str(),
                                        symbol_name.size() + 1) &&
          runtime.address_space().Write(dl_program, dl_code.data(),
                                        dl_code.size() * sizeof(uint32_t)),
      "Guest dlopen/dlsym program prepared");
  nestvm::nativevm::NativeCallResult dl_result =
      runtime.CallAddress(dl_program, {});
  uint64_t dl_handle = 0;
  uint64_t dl_function = 0;
  runtime.address_space().ReadU64(handle_out, &dl_handle);
  runtime.address_space().ReadU64(function_out, &dl_function);
  pass &= Check(dl_result.ok && dl_result.value == 204 && dl_handle != 0 &&
                    dl_function == mix.address,
                "Guest dlopen/dlsym resolves the loaded Guest module without host loader");
  uint64_t dl_iterate_token = 0;
  if (!runtime.FindExternalSymbol("dl_iterate_phdr", &dl_iterate_token)) {
    return 1;
  }
  const uint64_t iterate_program = dl_arena + 0x600;
  const uint64_t iterate_callback = dl_arena + 0x700;
  const uint64_t iterate_count = dl_arena + 0x280;
  std::vector<uint32_t> callback_code = {
      0xB9401803u,  // ldr w3, [x0, #24] dlpi_phnum
      0xF9400044u,  // ldr x4, [x2]
      0x91000484u,  // add x4, x4, #1
      0xF9000044u,  // str x4, [x2]
      0x52800000u,  // mov w0, #0
      0xD65F03C0u,  // ret
  };
  std::vector<uint32_t> iterate_code;
  iterate_code.push_back(0x910003D3u);  // mov x19, x30
  AppendMovWide(&iterate_code, 16, dl_iterate_token);
  AppendMovWide(&iterate_code, 0, iterate_callback);
  AppendMovWide(&iterate_code, 1, iterate_count);
  iterate_code.push_back(0xD63F0200u);  // blr x16
  iterate_code.push_back(0x9100027Eu);  // mov x30, x19
  iterate_code.push_back(0xD65F03C0u);  // ret
  pass &= Check(runtime.address_space().Write(
                    iterate_program, iterate_code.data(),
                    iterate_code.size() * sizeof(uint32_t)) &&
                    runtime.address_space().Write(
                        iterate_callback, callback_code.data(),
                        callback_code.size() * sizeof(uint32_t)) &&
                    runtime.address_space().WriteU64(iterate_count, 0),
                "Guest dl_iterate_phdr program prepared");
  nestvm::nativevm::NativeCallResult iterate =
      runtime.CallAddress(iterate_program, {});
  uint64_t iterate_observed = 0;
  runtime.address_space().ReadU64(iterate_count, &iterate_observed);
  pass &= Check(iterate.ok && iterate.value == 2 &&
                    iterate_observed == 2,
                "Guest dl_iterate_phdr exposes both Guest modules");
  nestvm::nativevm::NativeCallResult pthread = runtime.CallExport(
      "Java_com_coke_vm_HardenedNativeFixture_nativePthreadProbe",
      {runtime.guest_jni_env(), 0});
  pass &= Check(pthread.ok && pthread.value == 588,
                pthread.ok ? "fixture pthread probe passed (result " +
                                 std::to_string(pthread.value) + ")"
                           : pthread.error);
  nestvm::nativevm::NativeCallResult syscall = runtime.CallExport(
      "Java_com_coke_vm_HardenedNativeFixture_nativeSyscallProbe",
      {runtime.guest_jni_env(), 0});
  if (!syscall.ok || syscall.value != 589) {
    nestvm::nativevm::GuestSymbol stage_symbol;
    if (runtime.FindExport("g_syscall_stage", &stage_symbol)) {
      uint32_t stage = 0;
      runtime.address_space().ReadU32(stage_symbol.address, &stage);
      std::cerr << "syscall probe stage=" << stage << "\n";
    }
  }
  pass &= Check(syscall.ok && syscall.value == 589,
                syscall.ok ? "fixture syscall probe passed (result " +
                                 std::to_string(syscall.value) + ")"
                           : syscall.error);
  nestvm::nativevm::NativeCallResult format = runtime.CallExport(
      "Java_com_coke_vm_HardenedNativeFixture_nativeFormatProbe",
      {runtime.guest_jni_env(), 0});
  pass &= Check(format.ok && format.value == 596,
                format.ok ? "fixture printf/varargs probe passed (result " +
                                std::to_string(format.value) + ")"
                          : format.error);
  nestvm::nativevm::NativeCallResult math = runtime.CallExport(
      "Java_com_coke_vm_HardenedNativeFixture_nativeMathProbe",
      {runtime.guest_jni_env(), 0});
  pass &= Check(math.ok && math.value == 597,
                math.ok ? "fixture libm probe passed (result " +
                              std::to_string(math.value) + ")"
                        : math.error);
  nestvm::nativevm::NativeCallResult system = runtime.CallExport(
      "Java_com_coke_vm_HardenedNativeFixture_nativeSystemProbe",
      {runtime.guest_jni_env(), 0});
  pass &= Check(system.ok && system.value == 598,
                system.ok ? "fixture system observation probe passed (result " +
                                std::to_string(system.value) + ")"
                          : system.error);
  nestvm::nativevm::NativeCallResult libc = runtime.CallExport(
      "Java_com_coke_vm_HardenedNativeFixture_nativeLibcProbe",
      {runtime.guest_jni_env(), 0});
  pass &= Check(libc.ok && libc.value == 599,
                libc.ok ? "fixture string/ctype probe passed (result " +
                              std::to_string(libc.value) + ")"
                        : libc.error);
  nestvm::nativevm::NativeCallResult socket = runtime.CallExport(
      "Java_com_coke_vm_HardenedNativeFixture_nativeSocketProbe",
      {runtime.guest_jni_env(), 0});
  pass &= Check(socket.ok && socket.value == 600,
                socket.ok ? "fixture native socket probe passed (result " +
                                std::to_string(socket.value) + ")"
                          : socket.error);
  nestvm::nativevm::NativeCallResult environment = runtime.CallExport(
      "Java_com_coke_vm_HardenedNativeFixture_nativeEnvProbe",
      {runtime.guest_jni_env(), 0});
  pass &= Check(environment.ok && environment.value == 601,
                environment.ok ? "fixture environment probe passed (result " +
                                      std::to_string(environment.value) + ")"
                                : environment.error);

  nestvm::nativevm::NativeCallResult identity = runtime.CallExport(
      "Java_com_coke_vm_HardenedNativeFixture_c", {0, 0});
  const uint32_t expected_identity =
      1u ^ 10001u;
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

  nestvm::nativevm::NativeRuntime second_session;
  nestvm::nativevm::NativeLoadResult second_payload =
      second_session.Load(payload_elf, "/data/app/lib/arm64/libhardened_payload.so");
  pass &= Check(second_payload.ok && second_session.image() != nullptr &&
                    second_session.image()->generation() == 1,
                "new session restarts module generation at 1");
  return pass ? 0 : 1;
}
