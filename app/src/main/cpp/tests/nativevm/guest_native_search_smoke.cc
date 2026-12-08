#include <unistd.h>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "native_binding/guest_native_search.h"

namespace {

bool Check(bool condition, const std::string& message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << "\n";
    return false;
  }
  std::cout << "PASS: " << message << "\n";
  return true;
}

void WriteFile(const std::filesystem::path& path) {
  std::ofstream output(path, std::ios::binary);
  output << "ELF";
}

}  // namespace

int main() {
  char directory_template[] = "/tmp/dexvm-native-search-XXXXXX";
  char* created = ::mkdtemp(directory_template);
  if (created == nullptr) return 2;
  const std::filesystem::path base(created);
  const std::filesystem::path root_a = base / "a";
  const std::filesystem::path root_b = base / "b";
  const std::filesystem::path outside = base / "outside";
  std::filesystem::create_directories(root_a);
  std::filesystem::create_directories(root_b);
  std::filesystem::create_directories(outside);
  WriteFile(outside / "libleak.so");
  WriteFile(root_b / "libtarget.so");

  bool pass = true;
  std::string resolved;
  std::string error;
  pass &= Check(dexvm::jni::ResolveGuestNativeLibraryPath(
                    "libtarget.so", {root_a.string(), root_b.string()},
                    &resolved, &error) &&
                    std::filesystem::equivalent(
                        resolved, root_b / "libtarget.so"),
                "namespace roots resolve a library in configured order");

  error.clear();
  pass &= Check(!dexvm::jni::ResolveGuestNativeLibraryPath(
                    "../outside/libleak.so", {root_a.string()},
                    &resolved, &error) &&
                    error.find("requires a basename") != std::string::npos,
                "namespace lookup rejects parent traversal");

  std::filesystem::create_symlink(outside / "libleak.so",
                                  root_a / "libleak.so");
  error.clear();
  pass &= Check(!dexvm::jni::ResolveGuestNativeLibraryPath(
                    "libleak.so", {root_a.string()}, &resolved, &error) &&
                    error.find("escapes namespace root") != std::string::npos,
                "namespace lookup rejects symlink escapes");

  error.clear();
  pass &= Check(!dexvm::jni::ResolveGuestNativeLibraryPath(
                    "libmissing.so", {root_a.string()},
                    &resolved, &error) &&
                    error.find("not found in namespace roots") !=
                        std::string::npos,
                "namespace lookup reports unresolved libraries");

  std::filesystem::remove_all(base);
  std::cout << (pass ? "GUEST NATIVE SEARCH ALL PASS\n"
                     : "GUEST NATIVE SEARCH FAIL\n");
  return pass ? 0 : 1;
}
