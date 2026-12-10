#pragma once

#include <cstdint>
#include <string>

namespace dexvm::runtime {

// Guest side: ask the host worker to construct a host-only View and execute
// its probe method. The guest VM never receives the View object itself.
bool RequestHostViewProbe(const std::string& class_name, std::string* result,
                          int timeout_ms = 3000);

// Host worker side (called through NativeBridge JNI).
uint64_t HostClassNextRequest();
std::string HostClassRequestName(uint64_t id);
void HostClassComplete(uint64_t id, const std::string& result);

}  // namespace dexvm::runtime
