#pragma once

#include <cstdint>
#include <string>

#include "nativevm/a64_cpu.h"
#include "nativevm/guest_address_space.h"

namespace dexvm::nativevm {

struct GuestFormatOutput {
  bool ok = false;
  std::string text;
  std::string error;
};

struct GuestScanOutput {
  bool ok = false;
  int result = 0;
  size_t consumed = 0;
  std::string error;
};

class GuestVarargReader {
 public:
  static GuestVarargReader FromRegisters(A64Cpu& cpu,
                                         GuestAddressSpace& address_space,
                                         unsigned first_gp_register);
  static GuestVarargReader FromVaList(A64Cpu& cpu,
                                      GuestAddressSpace& address_space,
                                      uint64_t va_list_address);

  bool ReadU64(uint64_t* value);
  bool ReadDouble(double* value);
  bool ReadLongDouble(long double* value);
  const std::string& error() const { return error_; }
  GuestAddressSpace& address_space() { return address_space_; }

 private:
  GuestVarargReader(A64Cpu& cpu, GuestAddressSpace& address_space);

  bool ReadFromStack(void* output, size_t size, size_t alignment);
  bool Fail(std::string message);

  A64Cpu& cpu_;
  GuestAddressSpace& address_space_;
  bool va_list_source_ = false;
  unsigned gp_cursor_ = 0;
  unsigned fp_cursor_ = 0;
  uint64_t stack_cursor_ = 0;
  uint64_t gp_save_cursor_ = 0;
  uint64_t fp_save_cursor_ = 0;
  int32_t gp_offset_ = 0;
  int32_t fp_offset_ = 0;
  std::string error_;
};

bool ReadGuestCString(GuestAddressSpace& address_space, uint64_t address,
                      size_t limit, std::string* value, std::string* error);

GuestFormatOutput FormatGuestString(GuestVarargReader& arguments,
                                    const std::string& format);

GuestScanOutput ScanGuestString(GuestVarargReader& arguments,
                                const std::string& input,
                                const std::string& format);

}  // namespace dexvm::nativevm
