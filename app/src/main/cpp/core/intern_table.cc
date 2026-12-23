#include "core/class_linker.h"

namespace nestvm::runtime {

VString* InternTable::Intern(VString* str) {
  if (str == nullptr) return nullptr;
  std::lock_guard<std::mutex> lock(mutex_);
  std::u16string key(str->chars(), str->chars() + str->length);
  auto it = table_.find(key);
  if (it != table_.end()) return it->second;
  table_.emplace(std::move(key), str);
  return str;
}

VString* InternTable::Lookup(std::u16string_view chars) const {
  std::lock_guard<std::mutex> lock(mutex_);
  auto it = table_.find(std::u16string(chars));
  return it == table_.end() ? nullptr : it->second;
}

}  // namespace nestvm::runtime
