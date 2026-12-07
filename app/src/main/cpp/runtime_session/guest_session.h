#pragma once

#include <cstdint>
#include <string>

#include "apk_resources/session.h"
#include "bridge/bridge.h"
#include "core/class_linker.h"
#include "framework/lifecycle_driver.h"

namespace dexvm::session {

struct GuestSessionRun {
  dexvm::runtime::VMState* state = nullptr;
  dexvm::runtime::ClassLinker* linker = nullptr;
  const dexvm::apk::ManifestInfo* manifest = nullptr;
  dexvm::framework::LifecycleConfig* cfg = nullptr;
  dexvm::framework::LifecycleDriver* driver = nullptr;
  std::string target_apk;
  std::string files_dir;
  dexvm::runtime::VObject* app_loader = nullptr;
  bool driver_ok = false;
  bool keep_alive = false;
  dexvm::bridge::UIBridge* ui = nullptr;
  dexvm::runtime::VObject** activity_slot = nullptr;
  int32_t width = 0;
  int32_t height = 0;
};

using GuestSessionRunner = bool (*)(GuestSessionRun*, std::string*);

void InstallGuestSessionRunner(GuestSessionRunner runner);
bool RunGuestSession(GuestSessionRun* run, std::string* error);

}  // namespace dexvm::session
