#pragma once

#include <algorithm>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <mutex>

namespace nestvm::hostbridge {

// 宿主快照是「整批替换」语义（HostServiceSnapshot.push 一次下发全部
// key=value）：原实现每次 clear 后向 std::map 逐个插入节点，节点+字符串
// 小分配多且常驻碎片大。改为按 key 排序的紧凑 vector 整体替换；读路径
// 用 lower_bound 查 string_view，不复制 key 也不构造临时 map 节点。
inline std::vector<std::pair<std::string, std::string>>& HostValues() {
  static std::vector<std::pair<std::string, std::string>> values;
  return values;
}

inline std::mutex& HostValuesMutex() {
  static std::mutex mutex;
  return mutex;
}

inline void ReplaceHostValues(
    std::vector<std::pair<std::string, std::string>>&& values) {
  std::sort(values.begin(), values.end(),
            [](const auto& a, const auto& b) { return a.first < b.first; });
  std::lock_guard<std::mutex> lock(HostValuesMutex());
  HostValues() = std::move(values);
}

inline void SetHostValue(const std::string& key, const std::string& value) {
  std::lock_guard<std::mutex> lock(HostValuesMutex());
  auto& values = HostValues();
  auto it = std::lower_bound(
      values.begin(), values.end(), key,
      [](const auto& entry, const std::string& k) { return entry.first < k; });
  if (it != values.end() && it->first == key) {
    it->second = value;
  } else {
    values.emplace(it, key, value);
  }
}

inline bool GetHostValue(std::string_view key, std::string* value) {
  std::lock_guard<std::mutex> lock(HostValuesMutex());
  const auto& values = HostValues();
  auto it = std::lower_bound(
      values.begin(), values.end(), key,
      [](const auto& entry, std::string_view k) {
        return std::string_view(entry.first) < k;
      });
  if (it == values.end() || std::string_view(it->first) != key) return false;
  if (value != nullptr) *value = it->second;
  return true;
}

inline void ClearHostValues() {
  std::lock_guard<std::mutex> lock(HostValuesMutex());
  HostValues().clear();
}

}  // namespace nestvm::hostbridge
