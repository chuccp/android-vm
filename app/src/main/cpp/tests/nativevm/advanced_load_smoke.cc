#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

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
  if (argc != 6) return 2;
  std::vector<uint8_t> provider;
  std::vector<uint8_t> elf;
  std::vector<uint8_t> unloadable;
  std::vector<uint8_t> cycle_a;
  std::vector<uint8_t> cycle_b;
  if (!ReadFile(argv[1], &provider) || !ReadFile(argv[2], &elf) ||
      !ReadFile(argv[3], &unloadable) || !ReadFile(argv[4], &cycle_a) ||
      !ReadFile(argv[5], &cycle_b)) {
    return 2;
  }
  using namespace dexvm::nativevm;
  GuestNativeRuntime runtime;
  char process_root_template[] = "/tmp/dexvm-advanced-root-XXXXXX";
  char* process_root = ::mkdtemp(process_root_template);
  if (process_root == nullptr) return 1;
  runtime.SetProcessIdentity("com.dexvm.host", process_root, 10001, 10000,
                             20001);
  std::string error;
  bool pass = Check(A64BlockCacheEnabled(),
                    "Guest native sessions enable the decoded block cache");
  SetA64BlockCacheEnabled(false);
  NativeLoadResult provider_loaded = runtime.Load(
      provider, "/data/app/lib/arm64/libhardened_ifunc_provider.so");
  pass &= Check(provider_loaded.ok,
                provider_loaded.ok ? "IFUNC provider Guest module loaded"
                                   : provider_loaded.error);
  if (!provider_loaded.ok) return 1;
  NativeLoadResult loaded = runtime.Load(
      elf, "/data/app/lib/arm64/libhardened_advanced.so");
  pass &= Check(loaded.ok, loaded.ok ? "advanced Guest module loaded"
                                     : loaded.error);
  if (!loaded.ok) return 1;
  const size_t base_module_count = runtime.loaded_module_count();
  pass &= Check(!runtime.image()->ifunc_relocations().empty(),
                "ELF IFUNC relocations retained for Guest resolver execution");
  pass &= Check(runtime.PrepareJniShell(&error),
                error.empty() ? "advanced JNI shell ready" : error);
  const uint64_t directory_path =
      runtime.AllocateGuestMemory(32, 16, &error);
  runtime.address_space().Write(directory_path, "/tmp", 5);
  NativeCallResult directory = runtime.CallExport(
      "AdvancedDirectoryProbe", {directory_path});
  pass &= Check(directory.ok && directory.value == 602,
                "Guest opendir/readdir/closedir enumerate /tmp");
  const uint64_t unload_flag =
      runtime.AllocateGuestMemory(16, 16, &error);
  NativeCallResult set_unload_target = runtime.CallExport(
      "AdvancedSetUnloadTarget", {unload_flag});
  pass &= Check(set_unload_target.ok,
                "advanced Guest unload-target hook installed");
  NativeCallResult call = runtime.CallExport(
      "Java_com_coke_vm_HardenedNativeFixture_nativeAdvancedProbe",
      {runtime.guest_jni_env(), 0});
  if (!call.ok || call.value != 590) {
    std::cerr << "advanced probe: ok=" << call.ok << " value=" << call.value
              << " error=" << call.error << "\n";
  }
  pass &= Check(call.ok && call.value == 590,
                "packed RELR and IFUNC target probe returns 590");
  NativeCallResult finalizer_before =
      runtime.CallExport("GuestModuleFinalizerCount", {});
  pass &= Check(finalizer_before.ok && finalizer_before.value == 0,
                "Guest module destructor has not run before dlclose");
  std::string dynamic_load_error;
  runtime.SetGuestLibraryLoader([&](const std::string& path) {
    if (path.find("libhardened_android_packed.so") != std::string::npos) {
      NativeLoadResult result = runtime.Load(
          unloadable, "/data/app/lib/arm64/libhardened_android_packed.so");
      dynamic_load_error = result.error;
      return result;
    }
    NativeLoadResult missing;
    missing.error = "nativevm: unknown test Guest library " + path;
    return missing;
  });
  uint64_t dlopen_token = 0;
  uint64_t dlclose_token = 0;
  if (!runtime.FindExternalSymbol("dlopen", &dlopen_token) ||
      !runtime.FindExternalSymbol("dlclose", &dlclose_token)) {
    return 1;
  }
  const uint64_t arena = runtime.AllocateGuestMemory(0x1000, 16, &error);
  if (arena == 0) return 1;
  const uint64_t path_address = arena + 0x100;
  const uint64_t handle_address = arena + 0x200;
  const std::string packed_name = "libhardened_android_packed.so";
  runtime.address_space().Write(path_address, packed_name.c_str(),
                                packed_name.size() + 1);
  const uint64_t open_program = arena + 0x400;
  const uint64_t close_program = arena + 0x500;
  auto mov_wide = [](std::vector<uint32_t>* code, int reg, uint64_t value) {
    code->push_back(0xD2800000u |
                    (static_cast<uint32_t>(value & 0xFFFFu) << 5) |
                    static_cast<uint32_t>(reg));
    for (int shift = 16; shift <= 48; shift += 16) {
      code->push_back(0xF2800000u |
                      (static_cast<uint32_t>(shift / 16) << 21) |
                      (static_cast<uint32_t>((value >> shift) & 0xFFFFu) << 5) |
                      static_cast<uint32_t>(reg));
    }
  };
  std::vector<uint32_t> open_code;
  open_code.push_back(0x910003D3u);
  mov_wide(&open_code, 16, dlopen_token);
  mov_wide(&open_code, 0, path_address);
  open_code.push_back(0xD2800041u);  // mov x1, #2
  open_code.push_back(0xD63F0200u);
  mov_wide(&open_code, 16, handle_address);
  open_code.push_back(0xF9000200u);
  open_code.push_back(0x9100027Eu);
  open_code.push_back(0xD65F03C0u);
  std::vector<uint32_t> close_code;
  close_code.push_back(0x910003D3u);
  mov_wide(&close_code, 16, dlclose_token);
  mov_wide(&close_code, 17, handle_address);
  close_code.push_back(0xF9400220u);
  close_code.push_back(0xD63F0200u);
  close_code.push_back(0x9100027Eu);
  close_code.push_back(0xD65F03C0u);
  runtime.address_space().Write(open_program, open_code.data(),
                                open_code.size() * sizeof(uint32_t));
  runtime.address_space().Write(close_program, close_code.data(),
                                close_code.size() * sizeof(uint32_t));
  NativeCallResult opened = runtime.CallAddress(open_program, {});
  uint64_t handle = 0;
  runtime.address_space().ReadU64(handle_address, &handle);
  pass &= Check(opened.ok && handle != 0 &&
                    runtime.loaded_module_count() == base_module_count + 1,
                "Guest dlopen loads a module through the Guest ELF loader");
  if (!opened.ok || handle == 0 ||
      runtime.loaded_module_count() != base_module_count + 1) {
    std::cerr << "dlopen: ok=" << opened.ok << " value=" << opened.value
              << " handle=" << handle
              << " modules=" << runtime.loaded_module_count()
              << " load_error=" << dynamic_load_error << "\n";
  }
  NativeCallResult closed = runtime.CallAddress(close_program, {});
  pass &= Check(closed.ok && closed.value == 0 &&
                    runtime.loaded_module_count() == base_module_count,
                "Guest dlclose unmaps an unreferenced Guest module");
  NativeCallResult finalizer_after =
      runtime.CallExport("GuestModuleFinalizerCount", {});
  pass &= Check(finalizer_after.ok && finalizer_after.value == 2,
                "Guest dlclose runs fini_array and __cxa_atexit destructors");

  GuestNativeRuntime scope_runtime;
  scope_runtime.SetGuestLibraryResolver(
      [&](const std::string& name, std::vector<uint8_t>* bytes,
          std::string* load_error) {
        if (name == "libhardened_advanced.so") {
          *bytes = elf;
          return true;
        }
        if (name == "libhardened_ifunc_provider.so") {
          *bytes = provider;
          return true;
        }
        if (load_error != nullptr) {
          *load_error = "unexpected scoped dependency " + name;
        }
        return false;
      });
  scope_runtime.PrepareJniShell(&error);
  uint64_t scoped_dlopen_token = 0;
  uint64_t scoped_dlsym_token = 0;
  scope_runtime.FindExternalSymbol("dlopen", &scoped_dlopen_token);
  scope_runtime.FindExternalSymbol("dlsym", &scoped_dlsym_token);
  const uint64_t scope_arena =
      scope_runtime.AllocateGuestMemory(0x1000, 16, &error);
  const uint64_t scoped_path = scope_arena + 0x100;
  const uint64_t scoped_symbol_name = scope_arena + 0x180;
  const uint64_t scoped_symbol_result = scope_arena + 0x220;
  const std::string scoped_library = "libhardened_advanced.so";
  const std::string scoped_symbol = "ExternalIfuncImplementation";
  scope_runtime.address_space().Write(scoped_path, scoped_library.c_str(),
                                      scoped_library.size() + 1);
  scope_runtime.address_space().Write(scoped_symbol_name,
                                      scoped_symbol.c_str(),
                                      scoped_symbol.size() + 1);
  std::vector<uint32_t> scoped_code;
  scoped_code.push_back(0xAA1E03F3u);  // mov x19, x30
  mov_wide(&scoped_code, 16, scoped_dlopen_token);
  mov_wide(&scoped_code, 0, scoped_path);
  scoped_code.push_back(0xD2800041u);  // mov x1, RTLD_NOW
  scoped_code.push_back(0xD63F0200u);  // blr x16
  scoped_code.push_back(0xAA0003E9u);  // mov x9, x0
  mov_wide(&scoped_code, 16, scoped_dlsym_token);
  scoped_code.push_back(0xAA0903E0u);  // mov x0, x9
  mov_wide(&scoped_code, 1, scoped_symbol_name);
  scoped_code.push_back(0xD63F0200u);  // blr x16
  mov_wide(&scoped_code, 9, scoped_symbol_result);
  scoped_code.push_back(0xF9000120u);  // str x0, [x9]
  scoped_code.push_back(0xAA1303FEu);  // mov x30, x19
  scoped_code.push_back(0xD65F03C0u);
  const uint64_t scoped_program = scope_arena + 0x400;
  scope_runtime.address_space().Write(
      scoped_program, scoped_code.data(),
      scoped_code.size() * sizeof(uint32_t));
  NativeCallResult scoped_call = scope_runtime.CallAddress(scoped_program, {});
  uint64_t scoped_symbol_address = 0;
  scope_runtime.address_space().ReadU64(scoped_symbol_result,
                                        &scoped_symbol_address);
  GuestSymbol provider_symbol;
  const bool provider_symbol_found =
      scope_runtime.FindExport(scoped_symbol, &provider_symbol);
  const bool scoped_symbol_ok =
      scoped_call.ok && provider_symbol_found &&
      scoped_symbol_address == provider_symbol.address;
  if (!scoped_symbol_ok) {
    std::cerr << "scoped dlsym: call_ok=" << scoped_call.ok
              << " value=" << scoped_call.value
              << " symbol=0x" << std::hex << scoped_symbol_address
              << " expected=0x" << provider_symbol.address << std::dec
              << " error=" << scoped_call.error << "\n";
  }
  pass &= Check(scoped_symbol_ok,
                "dlsym(handle) searches the dlopen dependency closure");

  const uint64_t global_symbol_result = scope_arena + 0x228;
  std::vector<uint32_t> global_code;
  global_code.push_back(0xAA1E03F3u);  // mov x19, x30
  mov_wide(&global_code, 16, scoped_dlopen_token);
  mov_wide(&global_code, 0, scoped_path);
  mov_wide(&global_code, 1, 0x102);  // RTLD_NOW | RTLD_GLOBAL
  global_code.push_back(0xD63F0200u);
  mov_wide(&global_code, 16, scoped_dlsym_token);
  mov_wide(&global_code, 0, 0);
  mov_wide(&global_code, 1, scoped_symbol_name);
  global_code.push_back(0xD63F0200u);
  mov_wide(&global_code, 9, global_symbol_result);
  global_code.push_back(0xF9000120u);
  global_code.push_back(0xAA1303FEu);  // mov x30, x19
  global_code.push_back(0xD65F03C0u);
  const uint64_t global_program = scope_arena + 0x600;
  scope_runtime.address_space().Write(
      global_program, global_code.data(),
      global_code.size() * sizeof(uint32_t));
  NativeCallResult global_call =
      scope_runtime.CallAddress(global_program, {});
  uint64_t global_symbol_address = 0;
  scope_runtime.address_space().ReadU64(global_symbol_result,
                                        &global_symbol_address);
  pass &= Check(global_call.ok &&
                    global_symbol_address == provider_symbol.address,
                "RTLD_GLOBAL publishes the dependency closure to default dlsym");
  std::string unload_error;
  pass &= Check(runtime.UnloadGuestModule(loaded.module_base, &unload_error),
                unload_error.empty()
                    ? "Guest module unloaded through public runtime API"
                    : unload_error);
  uint32_t unload_seen = 0;
  pass &= Check(runtime.address_space().ReadU32(unload_flag, &unload_seen) &&
                    unload_seen == 1,
                "Guest JNI_OnUnload executes before module unmap");

  GuestNativeRuntime dependency_runtime;
  std::vector<std::string> resolved_dependencies;
  NativeLoadResult dependency_loaded = dependency_runtime.LoadWithDependencies(
      elf, "/data/app/lib/arm64/libhardened_advanced.so",
      [&](const std::string& name, std::vector<uint8_t>* bytes,
          std::string* load_error) {
        resolved_dependencies.push_back(name);
        if (name == "libhardened_ifunc_provider.so") {
          *bytes = provider;
          return true;
        }
        if (load_error != nullptr) {
          *load_error = "test resolver has no Guest copy";
        }
        return false;
      });
  const bool dependency_list_ok =
      std::find(dependency_loaded.dependencies.begin(),
                dependency_loaded.dependencies.end(),
                "libhardened_ifunc_provider.so") !=
          dependency_loaded.dependencies.end() &&
      std::find(dependency_loaded.dependencies.begin(),
                dependency_loaded.dependencies.end(), "libc.so") !=
          dependency_loaded.dependencies.end() &&
      std::find(resolved_dependencies.begin(), resolved_dependencies.end(),
                "libc.so") == resolved_dependencies.end();
  GuestSymbol advanced_directory;
  pass &= Check(dependency_loaded.ok &&
                    dependency_runtime.loaded_module_count() == 2 &&
                    dependency_list_ok &&
                    dependency_runtime.FindExport("AdvancedDirectoryProbe",
                                                  &advanced_directory) &&
                    advanced_directory.address != 0,
                dependency_loaded.ok
                    ? "DT_NEEDED graph recursively loads the IFUNC provider"
                    : dependency_loaded.error);

  GuestNativeRuntime missing_runtime;
  NativeLoadResult missing_dependency =
      missing_runtime.LoadWithDependencies(
          elf, "/data/app/lib/arm64/libhardened_advanced.so",
          [](const std::string&, std::vector<uint8_t>*, std::string* load_error) {
            if (load_error != nullptr) *load_error = "not present";
            return false;
          });
  pass &= Check(
      !missing_dependency.ok &&
          missing_dependency.error.find(
              "missing DT_NEEDED libhardened_ifunc_provider.so") !=
              std::string::npos &&
          missing_dependency.error.find("libhardened_advanced.so") !=
              std::string::npos &&
          missing_dependency.error.find("not present") != std::string::npos,
      "missing DT_NEEDED reports the dependency and parent module");

  GuestNativeRuntime soname_runtime;
  NativeLoadResult renamed_provider = soname_runtime.Load(
      provider, "/data/local/tmp/renamed-ifunc-provider.so");
  const bool provider_soname_ok =
      renamed_provider.ok &&
      soname_runtime.image()->soname() ==
          "libhardened_ifunc_provider.so";
  bool provider_resolved_again = false;
  NativeLoadResult soname_loaded = soname_runtime.LoadWithDependencies(
      elf, "/data/local/tmp/tests/libhardened_advanced.so",
      [&](const std::string& name, std::vector<uint8_t>* bytes,
          std::string* load_error) {
        if (name == "libhardened_ifunc_provider.so") {
          provider_resolved_again = true;
          *bytes = provider;
          return true;
        }
        if (load_error != nullptr) *load_error = "unexpected dependency";
        return false;
      });
  pass &= Check(provider_soname_ok && soname_loaded.ok &&
                    !provider_resolved_again &&
                    soname_runtime.loaded_module_count() == 2,
                "DT_SONAME deduplicates a dependency loaded under a new path");

  GuestNativeRuntime cycle_runtime;
  NativeLoadResult cycle_loaded = cycle_runtime.LoadWithDependencies(
      cycle_a, "libcycle_a.so",
      [&](const std::string& name, std::vector<uint8_t>* bytes,
          std::string* load_error) {
        if (name == "libcycle_b.so") {
          *bytes = cycle_b;
          return true;
        }
        if (load_error != nullptr) {
          *load_error = "unexpected cycle dependency " + name;
        }
        return false;
      });
  NativeCallResult cycle_call =
      cycle_runtime.CallExport("CycleAThroughB", {5});
  pass &= Check(cycle_loaded.ok && cycle_call.ok && cycle_call.value == 9 &&
                    cycle_runtime.loaded_module_count() == 2,
                cycle_loaded.ok
                    ? "mutually dependent Guest modules resolve deferred relocations"
                    : cycle_loaded.error);
  std::cout << (pass ? "ADVANCED LOAD ALL PASS\n" : "ADVANCED LOAD FAIL\n");
  return pass ? 0 : 1;
}
