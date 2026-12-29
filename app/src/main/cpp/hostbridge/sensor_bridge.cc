// Host 传感器桥实现：互斥队列 + 描述表（见 hostbridge/sensor_bridge.h）。
#include "hostbridge/sensor_bridge.h"

#include <deque>
#include <mutex>

#if defined(__ANDROID__)
#include <sys/system_properties.h>
#endif

namespace nestvm::runtime {
namespace {

constexpr size_t kMaxQueuedEvents = 512;  // 宿主采样率高于 guest 泵速时丢最旧

struct SensorBridgeState {
  std::mutex mu;
  std::deque<HostSensorEvent> events;
  std::string list_encoded;
};

SensorBridgeState& State() {
  static SensorBridgeState state;
  return state;
}

bool HostSensorsDisabled() {
#if defined(__ANDROID__)
  static const bool disabled = [] {
    char value[PROP_VALUE_MAX] = {};
    return __system_property_get("debug.nestvm.nosensor", value) > 0 &&
           value[0] == '1';
  }();
  return disabled;
#else
  return false;
#endif
}

}  // namespace

void SetHostSensorList(const std::string& encoded) {
  SensorBridgeState& s = State();
  std::lock_guard<std::mutex> lock(s.mu);
  s.list_encoded = HostSensorsDisabled() ? std::string() : encoded;
}

std::string GetHostSensorList() {
  SensorBridgeState& s = State();
  std::lock_guard<std::mutex> lock(s.mu);
  return s.list_encoded;
}

void PushHostSensorEvent(int32_t type, const float* values, int32_t count, int64_t timestamp) {
  if (HostSensorsDisabled()) return;
  HostSensorEvent ev;
  ev.type = type;
  ev.timestamp = timestamp;
  if (values != nullptr && count > 0) {
    if (count > static_cast<int32_t>(sizeof(ev.values) / sizeof(ev.values[0]))) {
      count = static_cast<int32_t>(sizeof(ev.values) / sizeof(ev.values[0]));
    }
    ev.count = count;
    for (int32_t i = 0; i < count; i++) ev.values[i] = values[i];
  }
  SensorBridgeState& s = State();
  std::lock_guard<std::mutex> lock(s.mu);
  if (s.events.size() >= kMaxQueuedEvents) s.events.pop_front();
  s.events.push_back(ev);
}

bool PollHostSensorEvent(HostSensorEvent* out) {
  if (HostSensorsDisabled() || out == nullptr) return false;
  SensorBridgeState& s = State();
  std::lock_guard<std::mutex> lock(s.mu);
  if (s.events.empty()) return false;
  *out = s.events.front();
  s.events.pop_front();
  return true;
}

}  // namespace nestvm::runtime
