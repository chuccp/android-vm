// 宿主 java.util.regex 桥：把 guest 正则匹配委托给宿主 ART 的
// java.util.regex.Pattern/Matcher，避免在解释器内跑 RE2J 状态机。
// 不保存宿主 Matcher 引用：每次调用按需要临时创建、复制分组/位置后释放，
// 只缓存已编译的宿主 Pattern 全局引用（有界）。
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace nestvm::runtime {

struct HostRegexMatchResult {
  bool matched = false;
  int32_t group_count = 0;
  // 长度均为 group_count + 1；未匹配分组 present=false、文本为空、start/end=-1。
  std::vector<uint8_t> present;
  std::vector<std::u16string> groups;
  std::vector<int32_t> starts;
  std::vector<int32_t> ends;
};

// mode: 0 = matches()，arg0/arg1 = regionStart/regionEnd；
//       1 = lookingAt()，arg0/arg1 = regionStart/regionEnd；
//       2 = find()（仅满输入默认 region），arg0 = findFrom，arg1 = input length。
// 返回 false 表示桥不可用/宿主调用失败，由调用方回退到 RE2J 实现。
bool HostRegexMatch(const std::u16string& pattern, int32_t flags,
                    const std::u16string& input, int32_t mode,
                    int32_t arg0, int32_t arg1,
                    HostRegexMatchResult* out);

// 宿主 Matcher.replaceFirst/replaceAll；返回 false 表示回退 RE2J。
bool HostRegexReplace(const std::u16string& pattern, int32_t flags,
                      const std::u16string& input,
                      const std::u16string& replacement, bool all,
                      std::u16string* out);

}  // namespace nestvm::runtime