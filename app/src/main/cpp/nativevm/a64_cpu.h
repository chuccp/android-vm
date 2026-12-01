#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "nativevm/guest_address_space.h"

namespace dexvm::nativevm {

struct A64CallResult {
  bool ok = false;
  uint64_t value = 0;
  uint64_t steps = 0;
  uint64_t first_pc = 0;
  uint64_t last_pc = 0;
  std::string error;
};

class A64Cpu {
 public:
  using ExternalCall =
      std::function<bool(uint64_t token, A64Cpu& cpu, std::string* error)>;

  A64Cpu(GuestAddressSpace& address_space, ExternalCall external_call);

  bool SetStack(uintptr_t stack_base, size_t stack_size, std::string* error);
  A64CallResult Call(uint64_t guest_pc, const std::vector<uint64_t>& arguments,
                     uint64_t max_steps = 1000000);

  uint64_t ReadX(int index) const;
  void SetReturnValue(uint64_t value) { WriteX(0, value); }

 private:
  bool Step(std::string* error);
  bool HandleExternal(uint64_t token, std::string* error);

  uint64_t ReadZ(int index) const;
  uint64_t ReadSp() const;
  void WriteX(int index, uint64_t value);
  void WriteW(int index, uint32_t value);
  void WriteZ(int index, uint64_t value, bool width64);
  void WriteSp(uint64_t value);
  void SetNzcv(bool negative, bool zero, bool carry, bool overflow);
  bool ConditionHolds(uint32_t condition) const;

  GuestAddressSpace& address_space_;
  ExternalCall external_call_;
  uint64_t x_[31] = {};
  uint64_t sp_ = 0;
  uint64_t pc_ = 0;
  uint32_t nzcv_ = 0;
  uint64_t thread_pointer_ = 0;
  uint64_t stack_top_ = 0;
  uint8_t vector_[32][16] = {};
};

}  // namespace dexvm::nativevm
