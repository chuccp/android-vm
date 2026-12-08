#include "native_binding/guest_native_search.h"

#include <filesystem>
#include <system_error>

namespace dexvm::jni {
namespace {

bool IsWithinRoot(const std::filesystem::path& root,
                  const std::filesystem::path& candidate) {
  auto root_it = root.begin();
  auto candidate_it = candidate.begin();
  for (; root_it != root.end(); ++root_it, ++candidate_it) {
    if (candidate_it == candidate.end() || *root_it != *candidate_it) {
      return false;
    }
  }
  return true;
}

}  // namespace

bool ResolveGuestNativeLibraryPath(
    const std::string& requested,
    const std::vector<std::string>& namespace_roots,
    std::string* resolved_path, std::string* error) {
  if (resolved_path == nullptr) {
    if (error != nullptr) *error = "Guest native path output is null";
    return false;
  }
  resolved_path->clear();
  if (requested.empty()) {
    if (error != nullptr) *error = "Guest native library path is empty";
    return false;
  }
  const std::filesystem::path requested_path(requested);
  if (requested_path.has_parent_path() && requested_path.is_absolute()) {
    std::error_code status_error;
    if (!std::filesystem::is_regular_file(requested_path, status_error)) {
      if (error != nullptr) {
        *error = "Guest native library does not exist: " + requested;
      }
      return false;
    }
    std::error_code canonical_error;
    *resolved_path =
        std::filesystem::canonical(requested_path, canonical_error).string();
    if (canonical_error) {
      if (error != nullptr) {
        *error = "Guest native path canonicalization failed: " + requested;
      }
      return false;
    }
    return true;
  }
  if (requested_path.has_parent_path()) {
    if (error != nullptr) {
      *error = "Guest native namespace lookup requires a basename: " + requested;
    }
    return false;
  }
  for (const std::string& root_string : namespace_roots) {
    if (root_string.empty()) continue;
    const std::filesystem::path root(root_string);
    std::error_code root_error;
    const std::filesystem::path canonical_root =
        std::filesystem::canonical(root, root_error);
    if (root_error) continue;
    const std::filesystem::path candidate = root / requested_path;
    std::error_code candidate_error;
    if (!std::filesystem::is_regular_file(candidate, candidate_error)) {
      continue;
    }
    const std::filesystem::path canonical_candidate =
        std::filesystem::canonical(candidate, candidate_error);
    if (candidate_error) continue;
    if (!IsWithinRoot(canonical_root, canonical_candidate)) {
      if (error != nullptr) {
        *error = "Guest native path escapes namespace root: " + requested;
      }
      return false;
    }
    *resolved_path = canonical_candidate.string();
    return true;
  }
  if (error != nullptr) {
    *error = "Guest native library not found in namespace roots: " + requested;
  }
  return false;
}

}  // namespace dexvm::jni
