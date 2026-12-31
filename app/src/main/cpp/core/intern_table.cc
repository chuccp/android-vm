#include "core/class_linker.h"

namespace nestvm::runtime {

VString* InternTable::Intern(VString* str) {
  if (str == nullptr) return nullptr;
  const std::u16string_view view(reinterpret_cast<const char16_t*>(str->chars()),
                                 static_cast<size_t>(str->length));
  std::lock_guard<std::mutex> lock(mutex_);
  // 透明查找命中时零分配；仅未命中插入时才构造持有的 u16string 键。
  auto it = table_.find(view);
  if (it != table_.end()) return it->second;
  table_.emplace(std::u16string(view), str);
  return str;
}

VString* InternTable::Lookup(std::u16string_view chars) const {
  std::lock_guard<std::mutex> lock(mutex_);
  auto it = table_.find(chars);
  return it == table_.end() ? nullptr : it->second;
}

}  // namespace nestvm::runtime
