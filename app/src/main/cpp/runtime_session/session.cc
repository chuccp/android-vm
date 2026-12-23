#include "runtime_session/session.h"

namespace nestvm::session {
namespace {

SessionRunner g_runner = nullptr;

}  // namespace

void InstallSessionRunner(SessionRunner runner) {
  g_runner = runner;
}

bool RunSession(SessionRun* run, std::string* error) {
  if (g_runner == nullptr) {
    if (error != nullptr) *error = "guest session runner is not installed";
    return false;
  }
  return g_runner(run, error);
}

}  // namespace nestvm::session
