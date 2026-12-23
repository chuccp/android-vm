#include "hostbridge/ui_host_bridge.h"

#include "hostbridge/host_bridge_codec.h"

#include <array>
#include <atomic>

namespace nestvm::runtime {
namespace {

hostbridge::BoundedMailbox<HostUiRequest, 128>& Mailbox() {
  static hostbridge::BoundedMailbox<HostUiRequest, 128> mailbox;
  return mailbox;
}

std::array<std::atomic<int32_t>, 16>& AppliedCounts() {
  static std::array<std::atomic<int32_t>, 16> counts{};
  return counts;
}

}  // namespace

void PushHostUiRequest(HostUiRequest request) {
  Mailbox().Push(std::move(request));
}

bool TakeHostUiRequest(HostUiRequest* request, int timeout_ms) {
  return Mailbox().Take(request, timeout_ms);
}

std::string EncodeHostUiRequest(const HostUiRequest& request) {
  std::string encoded;
  hostbridge::AppendI32(&encoded, static_cast<int32_t>(request.kind));
  hostbridge::AppendI32(&encoded, request.first);
  hostbridge::AppendI32(&encoded, request.second);
  return encoded;
}

void NoteHostUiApplied(HostUiRequestKind kind, bool success) {
  (void)success;
  const size_t index = static_cast<size_t>(kind);
  if (index < AppliedCounts().size()) AppliedCounts()[index].fetch_add(1);
}

int32_t HostUiAppliedCount(HostUiRequestKind kind) {
  const size_t index = static_cast<size_t>(kind);
  return index < AppliedCounts().size() ? AppliedCounts()[index].load() : 0;
}

}  // namespace nestvm::runtime
