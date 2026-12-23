#pragma once

#include <cstdint>
#include <string>

namespace nestvm::runtime {

enum class HostUiRequestKind : int32_t {
  kInsetsShow = 1,
  kInsetsHide = 2,
  kInsetsAppearance = 3,
  kImeShow = 4,
  kImeHide = 5,
  kStatusBarColor = 6,
  kSystemUiVisibility = 7,
  kWindowFlags = 8,
};

struct HostUiRequest {
  HostUiRequestKind kind = HostUiRequestKind::kInsetsShow;
  int32_t first = 0;
  int32_t second = 0;
};

void PushHostUiRequest(HostUiRequest request);
bool TakeHostUiRequest(HostUiRequest* request, int timeout_ms);
std::string EncodeHostUiRequest(const HostUiRequest& request);
void NoteHostUiApplied(HostUiRequestKind kind, bool success);
int32_t HostUiAppliedCount(HostUiRequestKind kind);

}  // namespace nestvm::runtime
