// Host 弹层桥实现（见 hostbridge/popup_bridge.h）。
#include "hostbridge/popup_bridge.h"

#include "hostbridge/host_bridge_codec.h"

namespace nestvm::runtime {
namespace {
hostbridge::BoundedMailbox<HostPopupRequest, 64>& Mailbox() {
  static hostbridge::BoundedMailbox<HostPopupRequest, 64> mailbox;
  return mailbox;
}

}  // namespace

void PushHostPopupRequest(HostPopupRequest req) {
  Mailbox().Push(std::move(req));
}

bool TakeHostPopupRequest(HostPopupRequest* out, int timeout_ms) {
  return Mailbox().Take(out, timeout_ms);
}

std::string EncodeHostPopupRequest(const HostPopupRequest& req) {
  std::string out;
  out.reserve(24 + req.titles.size());
  hostbridge::AppendI32(&out, req.kind);
  hostbridge::AppendI32(&out, req.anchor_view_id);
  hostbridge::AppendI32(&out, static_cast<int32_t>(req.token));
  hostbridge::AppendString(&out, req.titles);
  return out;
}

}  // namespace nestvm::runtime
