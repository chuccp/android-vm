#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "core/interpreter.h"
#include "core/vm_types.h"

namespace nestvm::runtime {

enum class VirtualCallFailure {
  kThrow,
  kReturnFalse,
  kReturnTrue,
};

struct VirtualCallPolicy {
  bool throw_on_null = true;
  VirtualCallFailure missing_method = VirtualCallFailure::kThrow;
  const char* null_message = "call virtual on null";
  const char* missing_message = "";
};

inline bool InvokeVirtualByName(VMState& state, VObject* receiver, const char* name,
                                std::vector<std::string> params,
                                const char* return_type, const Value* args,
                                size_t arg_count, Value* result,
                                VirtualCallPolicy policy = {}) {
  if (receiver == nullptr || receiver->klass == nullptr) {
    if (policy.throw_on_null) {
      state.ThrowNew("Ljava/lang/NullPointerException;", policy.null_message);
    }
    return false;
  }

  // 按名虚调用解析缓存：桥接层每帧按名字调用 guest 方法（measure/layout/
  // draw/getter...），FindInterfaceImpl 要沿类链线性比对方法名/签名，代价
  // 远高于一次查表。这里缓存 (会话代次, 接收者类, 名字+签名) -> 解析结果
  // （含"未找到"负缓存），会话切换或签名超长时自动失效/跳过。
  // 键用文本化签名并在命中时逐字节校验，避免 VClass 地址跨会话复用误命中。
  constexpr size_t kKeyCap = 96;
  char key_buf[kKeyCap];
  size_t key_len = 0;
  auto append_key = [&](const char* part) -> bool {
    const size_t part_len = std::strlen(part);
    if (key_len + part_len + 1 > kKeyCap) return false;
    std::memcpy(key_buf + key_len, part, part_len);
    key_len += part_len;
    key_buf[key_len++] = '\0';
    return true;
  };
  bool key_ok = name != nullptr && return_type != nullptr && append_key(name) &&
                append_key(return_type);
  if (key_ok) {
    for (const std::string& pt : params) {
      if (!append_key(pt.c_str())) {
        key_ok = false;
        break;
      }
    }
  }
  uint64_t key_hash = 1469598103934665603ull;
  for (size_t i = 0; i < key_len; ++i) {
    key_hash ^= static_cast<unsigned char>(key_buf[i]);
    key_hash *= 1099511628211ull;
  }
  struct ResolveCacheEntry {
    uint64_t epoch;
    VClass* klass;
    uint64_t hash;
    VMethod* method;
    uint16_t len;
    char key[kKeyCap];
  };
  constexpr size_t kResolveSlots = 128;
  static thread_local ResolveCacheEntry resolve_cache[kResolveSlots] = {};
  const uint64_t epoch = state.session_generation;
  ResolveCacheEntry* cache_slot = nullptr;
  VMethod* method = nullptr;
  if (key_ok) {
    const size_t idx =
        static_cast<size_t>(((reinterpret_cast<uintptr_t>(receiver->klass) >> 4) ^
                             (key_hash >> 3) ^ (key_hash >> 29)) &
                            (kResolveSlots - 1));
    cache_slot = &resolve_cache[idx];
    if (cache_slot->epoch == epoch && cache_slot->klass == receiver->klass &&
        cache_slot->hash == key_hash && cache_slot->len == key_len &&
        std::memcmp(cache_slot->key, key_buf, key_len) == 0) {
      method = cache_slot->method;
      goto have_method;
    }
  }
  {
    VMethod probe;
    probe.name = name;
    probe.param_types = std::move(params);
    probe.return_type = return_type;
    method = receiver->klass->FindInterfaceImpl(&probe);
  }
  if (cache_slot != nullptr) {
    cache_slot->epoch = epoch;
    cache_slot->klass = receiver->klass;
    cache_slot->hash = key_hash;
    cache_slot->method = method;
    cache_slot->len = static_cast<uint16_t>(key_len);
    std::memcpy(cache_slot->key, key_buf, key_len);
  }
have_method:
  if (method == nullptr) {
    switch (policy.missing_method) {
      case VirtualCallFailure::kThrow:
        state.ThrowNew("Ljava/lang/NoSuchMethodError;",
                       policy.missing_message[0] == '\0' ? name
                                                         : policy.missing_message);
        return false;
      case VirtualCallFailure::kReturnFalse:
        return false;
      case VirtualCallFailure::kReturnTrue:
        return true;
    }
  }

  std::vector<Value> full_args;
  full_args.reserve(arg_count + 1);
  Value self{};
  self.ref = receiver;
  full_args.push_back(self);
  for (size_t i = 0; i < arg_count; ++i) full_args.push_back(args[i]);

  Value call_result{};
  if (!InvokeMethod(state, method, full_args.data(), full_args.size(), &call_result)) {
    return false;
  }
  if (result != nullptr) *result = call_result;
  return true;
}

}  // namespace nestvm::runtime
