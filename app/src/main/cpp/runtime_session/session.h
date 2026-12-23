#pragma once

#include <cstdint>
#include <string>

#include "apk_resources/session.h"
#include "bridge/bridge.h"
#include "core/class_linker.h"
#include "framework/lifecycle_driver.h"

namespace nestvm::session {

struct SessionRun {
  nestvm::runtime::VMState* state = nullptr;
  nestvm::runtime::ClassLinker* linker = nullptr;
  const nestvm::apk::ManifestInfo* manifest = nullptr;
  nestvm::framework::LifecycleConfig* cfg = nullptr;
  nestvm::framework::LifecycleDriver* driver = nullptr;
  std::string target_apk;
  std::string files_dir;
  nestvm::runtime::VObject* app_loader = nullptr;
  bool driver_ok = false;
  bool keep_alive = false;
  nestvm::bridge::UIBridge* ui = nullptr;
  nestvm::runtime::VObject** activity_slot = nullptr;
  int32_t width = 0;
  int32_t height = 0;
};

using SessionRunner = bool (*)(SessionRun*, std::string*);

void InstallSessionRunner(SessionRunner runner);
bool RunSession(SessionRun* run, std::string* error);

}  // namespace nestvm::session
