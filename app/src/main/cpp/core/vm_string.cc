#include <utility>
// 进程级去重字符串池：VmString 16B 视图，字符串唯一一份、NUL 结尾。
// 分块 arena 只增长不移动，锁只保护插入路径；解释器读取无需加锁。
#include "core/vm_types.h"

#include <cstring>
#include <mutex>
#include <string_view>
#include <vector>

namespace {

struct StringPool {
  struct Block {
    uint8_t* data;
    size_t cap;
    size_t used;
    explicit Block(size_t n) : data(new uint8_t[n]), cap(n), used(0) {}
    ~Block() { delete[] data; }
  };
  static constexpr uint32_t kEmptySlot = 0xFFFFFFFFu;
  std::mutex mu;
  std::vector<Block*> blocks;
  // 4B token 槽位（原 const char* 8B，知乎 ~2MB→~1MB）：高 8 位 block 下标，
  // 低 24 位 block 内偏移（指向 [uint32 len][bytes][0] 的 bytes 起点）。
  // 单池上限 256 block × 256KB = 64MB，远超当前 ~6MB 字符串总量。
  std::vector<uint32_t> slots;
  size_t count = 0;

  static uint64_t Hash(std::string_view s) {
    uint64_t h = 1469598103934665603ull;
    for (unsigned char c : s) {
      h ^= c;
      h *= 1099511628211ull;
    }
    return h;
  }
  static uint32_t LenOf(const char* p) {
    uint32_t len = 0;
    std::memcpy(&len, p - 4, 4);
    return len;
  }
  const char* Decode(uint32_t token) const {
    if (token == kEmptySlot) return nullptr;
    const Block* b = blocks[token >> 24];
    return reinterpret_cast<const char*>(b->data + (token & 0xFFFFFFu));
  }
  void Rehash(size_t cap) {
    std::vector<uint32_t> next(cap, kEmptySlot);
    for (uint32_t token : slots) {
      const char* p = Decode(token);
      if (p == nullptr) continue;
      uint32_t len = LenOf(p);
      std::string_view sv(p, len);
      size_t mask = cap - 1;
      size_t at = static_cast<size_t>(Hash(sv)) & mask;
      while (next[at] != kEmptySlot) at = (at + 1) & mask;
      next[at] = token;
    }
    slots.swap(next);
  }
  char* Alloc(uint32_t len) {
    const size_t need = 4u + len + 1u;
    if (blocks.empty() || blocks.back()->used + need > blocks.back()->cap) {
      size_t cap = 256u * 1024u;
      if (need > cap) cap = need + 64u;
      // token 只有 8 位 block 下标；超过 64MB 字符串池时改用超大 block 复用
      // 最后一个槽位不可行，这里保守截断为显式失败前保留原行为：扩容 block
      // 仍需索引唯一，故 block 数封顶 256。当前真实负载远低于该上限。
      if (blocks.size() >= 256) return nullptr;
      blocks.push_back(new Block(cap));
    }
    Block* b = blocks.back();
    uint8_t* dst = b->data + b->used;
    b->used += need;
    return reinterpret_cast<char*>(dst);
  }
  const char* Intern(std::string_view s) {
    if (s.empty()) return "";
    const uint32_t len = static_cast<uint32_t>(s.size());
    const uint64_t h = Hash(s);
    std::lock_guard<std::mutex> lock(mu);
    if (slots.empty()) slots.assign(1024, kEmptySlot);
    size_t mask = slots.size() - 1;
    size_t at = static_cast<size_t>(h) & mask;
    while (const char* p = Decode(slots[at])) {
      const uint32_t plen = LenOf(p);
      if (plen == len && std::memcmp(p, s.data(), len) == 0) return p;
      at = (at + 1) & mask;
    }
    if ((count + 1) * 10 >= slots.size() * 7) {
      Rehash(slots.size() * 2);
      mask = slots.size() - 1;
      at = static_cast<size_t>(h) & mask;
      while (slots[at] != kEmptySlot) at = (at + 1) & mask;
    }
    char* raw = Alloc(len);
    if (raw == nullptr) return "";
    std::memcpy(raw, &len, 4);
    char* body = raw + 4;
    if (len != 0) std::memcpy(body, s.data(), len);
    body[len] = 0;
    const Block* b = blocks.back();
    const uint32_t token = (static_cast<uint32_t>(blocks.size() - 1) << 24) |
                           static_cast<uint32_t>(body - reinterpret_cast<char*>(b->data));
    slots[at] = token;
    ++count;
    return body;
  }
};

StringPool& Pool() {
  static StringPool* pool = new StringPool();
  return *pool;
}

}  // namespace

namespace nestvm::runtime {

VmString::VmString(const char* s) {
  const std::string_view sv = s != nullptr ? std::string_view(s) : std::string_view();
  const char* p = Pool().Intern(sv);
  rep_ = Pack(p, static_cast<uint32_t>(p == nullptr ? 0 : sv.size()));
}

VmString::VmString(std::string_view s) {
  const char* p = Pool().Intern(s);
  rep_ = Pack(p, static_cast<uint32_t>(p == nullptr ? 0 : s.size()));
}

VmString& VmString::operator=(const char* s) {
  *this = VmString(s);
  return *this;
}
VmString& VmString::operator=(std::string_view s) {
  *this = VmString(s);
  return *this;
}
}  // namespace nestvm::runtime

namespace nestvm::runtime {

ParamTypes::ParamTypes() : storage_(), size_and_flag_(0) {}

ParamTypes::ParamTypes(const ParamTypes& other) : storage_(), size_and_flag_(0) {
  CopyFrom(other);
}

ParamTypes::ParamTypes(ParamTypes&& other) noexcept : storage_(), size_and_flag_(0) {
  MoveFrom(std::move(other));
}

ParamTypes::ParamTypes(std::initializer_list<VmString> il) : storage_(), size_and_flag_(0) {
  *this = il;
}

ParamTypes::ParamTypes(const std::vector<std::string>& v) : storage_(), size_and_flag_(0) {
  *this = v;
}

ParamTypes::~ParamTypes() {
  if (is_many()) delete storage_.many;
}

void ParamTypes::ResetEmpty() {
  if (is_many()) {
    delete storage_.many;
    new (static_cast<void*>(&storage_.one)) VmString();
  } else {
    storage_.one = VmString();
  }
  size_and_flag_ = 0;
}

void ParamTypes::PromoteToMany(size_t reserve_count) {
  VmString saved = storage_.one;
  auto* vec = new std::vector<VmString>();
  vec->reserve(reserve_count);
  if ((size_and_flag_ & ~kManyFlag) != 0) vec->push_back(saved);
  new (static_cast<void*>(&storage_.many)) std::vector<VmString>*(vec);
  size_and_flag_ = kManyFlag | static_cast<uint32_t>(vec->size());
}

void ParamTypes::CopyFrom(const ParamTypes& other) {
  if (other.is_many()) {
    auto* vec = new std::vector<VmString>(other.many());
    new (static_cast<void*>(&storage_.many)) std::vector<VmString>*(vec);
    size_and_flag_ = kManyFlag | static_cast<uint32_t>(vec->size());
  } else {
    uint32_t count = other.size_and_flag_ & ~kManyFlag;
    new (static_cast<void*>(&storage_.one)) VmString(count ? other.storage_.one : VmString());
    size_and_flag_ = count;
  }
}

void ParamTypes::MoveFrom(ParamTypes&& other) noexcept {
  if (other.is_many()) {
    auto* vec = other.storage_.many;
    new (static_cast<void*>(&storage_.many)) std::vector<VmString>*(vec);
    size_and_flag_ = other.size_and_flag_;
    new (static_cast<void*>(&other.storage_.one)) VmString();
    other.size_and_flag_ = 0;
  } else {
    uint32_t count = other.size_and_flag_ & ~kManyFlag;
    new (static_cast<void*>(&storage_.one)) VmString(count ? other.storage_.one : VmString());
    size_and_flag_ = count;
    other.size_and_flag_ = 0;
  }
}

ParamTypes& ParamTypes::operator=(const ParamTypes& other) {
  if (this == &other) return *this;
  if (is_many()) {
    if (other.is_many()) {
      many() = other.many();
      size_and_flag_ = kManyFlag | static_cast<uint32_t>(many().size());
    } else {
      ResetEmpty();
      uint32_t count = other.size_and_flag_ & ~kManyFlag;
      storage_.one = count ? other.storage_.one : VmString();
      size_and_flag_ = count;
    }
    return *this;
  }
  if (other.is_many()) {
    // 先 copy 出堆 vector 再销毁内联成员，避免别名/异常安全。
    auto* vec = new std::vector<VmString>(other.many());
    ResetEmpty();
    new (static_cast<void*>(&storage_.many)) std::vector<VmString>*(vec);
    size_and_flag_ = kManyFlag | static_cast<uint32_t>(vec->size());
  } else {
    uint32_t count = other.size_and_flag_ & ~kManyFlag;
    storage_.one = count ? other.storage_.one : VmString();
    size_and_flag_ = count;
  }
  return *this;
}

ParamTypes& ParamTypes::operator=(ParamTypes&& other) noexcept {
  if (this == &other) return *this;
  if (is_many()) delete storage_.many;
  new (static_cast<void*>(&storage_.one)) VmString();
  size_and_flag_ = 0;
  MoveFrom(std::move(other));
  return *this;
}

void ParamTypes::clear() { ResetEmpty(); }

ParamTypes& ParamTypes::operator=(std::initializer_list<VmString> il) {
  clear();
  reserve(il.size());
  for (const VmString& item : il) emplace_back(item);
  return *this;
}

ParamTypes& ParamTypes::operator=(const std::vector<std::string>& v) {
  clear();
  reserve(v.size());
  for (const std::string& item : v) emplace_back(item);
  return *this;
}

ParamTypes& ParamTypes::operator=(std::vector<std::string>&& v) {
  clear();
  reserve(v.size());
  for (const std::string& item : v) emplace_back(item);
  return *this;
}

void ParamTypes::reserve(size_t n) {
  if (n <= 1) return;
  if (is_many()) {
    many().reserve(n);
  } else {
    PromoteToMany(n);
  }
}

}  // namespace nestvm::runtime
