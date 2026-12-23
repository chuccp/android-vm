#pragma once

#include <map>
#include <mutex>
#include <string>

namespace nestvm::hostbridge {

inline std::map<std::string, std::string>& HostValues() {
  static std::map<std::string, std::string> values;
  return values;
}

inline std::mutex& HostValuesMutex() {
  static std::mutex mutex;
  return mutex;
}

inline void SetHostValue(const std::string& key, const std::string& value) {
  std::lock_guard<std::mutex> lock(HostValuesMutex());
  HostValues()[key] = value;
}

inline bool GetHostValue(const std::string& key, std::string* value) {
  std::lock_guard<std::mutex> lock(HostValuesMutex());
  auto it = HostValues().find(key);
  if (it == HostValues().end()) return false;
  if (value != nullptr) *value = it->second;
  return true;
}

inline void ClearHostValues() {
  std::lock_guard<std::mutex> lock(HostValuesMutex());
  HostValues().clear();
}

}  // namespace nestvm::hostbridge
