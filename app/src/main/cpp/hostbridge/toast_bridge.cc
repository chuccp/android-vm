// Host Toast 桥实现（见 hostbridge/toast_bridge.h）。
#include "hostbridge/toast_bridge.h"

#include "hostbridge/host_bridge_codec.h"

namespace nestvm::runtime {
namespace {
hostbridge::BoundedMailbox<HostToastRequest, 128>& Mailbox() {
  static hostbridge::BoundedMailbox<HostToastRequest, 128> mailbox;
  return mailbox;
}

}  // namespace

void PushHostToastRequest(HostToastRequest req) {
  Mailbox().Push(std::move(req));
}

bool TakeHostToastRequest(HostToastRequest* out, int timeout_ms) {
  return Mailbox().Take(out, timeout_ms);
}

std::string EncodeHostToastRequest(const HostToastRequest& req) {
  std::string out;
  out.reserve(32 + req.text.size());
  hostbridge::AppendI32(&out, req.duration);
  hostbridge::AppendString(&out, req.text);
  return out;
}

}  // namespace nestvm::runtime
