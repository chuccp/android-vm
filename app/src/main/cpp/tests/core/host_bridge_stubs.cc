// Host-test link stubs for seams that are implemented by Android-only host
// bridge code in production. JNI smoke tests never exercise UI, platform
// services, or guest-carrier UI callbacks; these definitions only satisfy the
// host test executable's linker.

#include <cstdint>
#include <string>

#include "framework/input/ui_bridge_input.h"
#include "framework/intrinsics/framework_builtins.h"
#include "core/host_view_seams.h"

namespace nestvm::runtime {

Value HostIdentityPackageName(VMState&, VObject*, const Value*, size_t,
                              bool* ok) {
  if (ok != nullptr) *ok = false;
  return Value{};
}

Value HostServicesWindowManager(VMState&, VObject*, const Value*, size_t,
                                bool* ok) {
  if (ok != nullptr) *ok = false;
  return Value{};
}

Value HostServicesAudioManager(VMState&, VObject*, const Value*, size_t,
                               bool* ok) {
  if (ok != nullptr) *ok = false;
  return Value{};
}

void SyncHostViewId(VObject*, int32_t) {}
void SyncHostViewMeasure(VObject*, int32_t, int32_t) {}
void SyncHostText(VObject*, const std::string&) {}
void SyncHostTextColor(VObject*, int32_t) {}
void SyncHostTextSize(VObject*, float) {}
void SyncHostTextStyle(VObject*, int32_t) {}
void SyncHostGravity(VObject*, int32_t) {}
void SyncHostPadding(VObject*, int32_t, int32_t, int32_t, int32_t) {}
std::string ResolveHostXmlViewTag(const std::string&) { return {}; }

bool HostBridgeCreateView(const std::string&, int64_t* handle,
                          std::string* error) {
  if (handle != nullptr) *handle = 0;
  if (error != nullptr) *error = "host bridge stubs in JNI tests";
  return false;
}

bool HostBridgeSetText(int64_t, const std::string&, std::string*) {
  return false;
}

bool HostBridgeGetText(int64_t, std::string* value, std::string* error) {
  if (value != nullptr) value->clear();
  if (error != nullptr) *error = "host bridge stubs in JNI tests";
  return false;
}

void HostBridgeReleaseView(int64_t) {}

}  // namespace nestvm::runtime

namespace nestvm::bridge {

void* FindExternalNativeWindow(uint32_t) { return nullptr; }

uint32_t GuestStableObjectId(nestvm::runtime::VMState&,
                             nestvm::runtime::VObject*) {
  return 0;
}

}  // namespace nestvm::bridge
