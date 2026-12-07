#include "runtime_session/guest_session.h"

namespace dexvm::session {
namespace {

GuestSessionRunner g_runner = nullptr;

}  // namespace

void InstallGuestSessionRunner(GuestSessionRunner runner) {
  g_runner = runner;
}

bool RunGuestSession(GuestSessionRun* run, std::string* error) {
  if (g_runner == nullptr) {
    if (error != nullptr) *error = "guest session runner is not installed";
    return false;
  }
  return g_runner(run, error);
}

}  // namespace dexvm::session
