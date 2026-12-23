#pragma once

#include <atomic>
#include <string>

namespace nestvm::runtime {

extern std::atomic<bool> g_guest_trace_on;
inline bool GuestTraceEnabled() {
  return g_guest_trace_on.load(std::memory_order_relaxed);
}
bool GuestTraceMatches(const std::string &descriptor);

} // namespace nestvm::runtime
