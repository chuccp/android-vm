// Host 通知桥实现（见 hostbridge/notification_bridge.h）。
#include "hostbridge/notification_bridge.h"

#include "hostbridge/host_bridge_codec.h"

namespace nestvm::runtime {
namespace {
hostbridge::BoundedMailbox<HostNotificationRequest, 128>& Mailbox() {
  static hostbridge::BoundedMailbox<HostNotificationRequest, 128> mailbox;
  return mailbox;
}

}  // namespace

void PushHostNotificationRequest(HostNotificationRequest req) {
  Mailbox().Push(std::move(req));
}

bool TakeHostNotificationRequest(HostNotificationRequest* out, int timeout_ms) {
  return Mailbox().Take(out, timeout_ms);
}

std::string EncodeHostNotificationRequest(const HostNotificationRequest& req) {
  std::string out;
  out.reserve(128 + req.title.size() + req.text.size());
  hostbridge::AppendI32(&out, req.kind);
  hostbridge::AppendI64(&out, req.notify_id);
  hostbridge::AppendI32(&out, req.flags);
  hostbridge::AppendI32(&out, req.priority);
  hostbridge::AppendI32(&out, req.importance);
  hostbridge::AppendString(&out, req.tag);
  hostbridge::AppendString(&out, req.channel);
  hostbridge::AppendString(&out, req.channel_name);
  hostbridge::AppendString(&out, req.title);
  hostbridge::AppendString(&out, req.text);
  return out;
}

}  // namespace nestvm::runtime
