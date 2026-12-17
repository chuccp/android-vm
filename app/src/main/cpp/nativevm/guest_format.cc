#include "nativevm/guest_format.h"

#include <algorithm>
#include <cerrno>
#include <climits>
#include <cstdio>
#include <cstring>
#include <limits>
#include <utility>

namespace dexvm::nativevm {
namespace {

constexpr size_t kMaxFormatOutput = 1u << 20;
constexpr size_t kMaxStringLength = 1u << 20;

bool AppendFormatted(const std::string& directive, std::string* output,
                     std::string* error, auto value) {
  const int required = std::snprintf(nullptr, 0, directive.c_str(), value);
  if (required < 0) {
    if (error != nullptr) *error = "nativevm: invalid Guest format directive";
    return false;
  }
  if (output->size() >= kMaxFormatOutput ||
      static_cast<size_t>(required) > kMaxFormatOutput - output->size()) {
    if (error != nullptr) *error = "nativevm: Guest format output too large";
    return false;
  }
  const size_t old_size = output->size();
  output->resize(old_size + static_cast<size_t>(required) + 1);
  std::snprintf(output->data() + old_size,
                output->size() - old_size, directive.c_str(), value);
  output->resize(old_size + static_cast<size_t>(required));
  return true;
}

bool UsesWideInteger(const std::string& length) {
  return length == "l" || length == "ll" || length == "j" || length == "z" ||
         length == "t";
}

bool IsDigit(char value) {
  return value >= '0' && value <= '9';
}

bool ParseDirective(const std::string& format, size_t* position,
                    std::string* directive,
                    std::string* flags, std::string* length,
                    char* conversion, GuestVarargReader* arguments,
                    std::string* error) {
  size_t cursor = *position + 1;
  directive->assign(1, '%');
  flags->clear();
  length->clear();

  while (cursor < format.size() &&
         std::strchr("-+ #0'", format[cursor]) != nullptr) {
    flags->push_back(format[cursor++]);
  }
  directive->append(*flags);

  if (cursor < format.size() && IsDigit(format[cursor])) {
    const size_t width_start = cursor;
    while (cursor < format.size() && IsDigit(format[cursor])) ++cursor;
    if (cursor < format.size() && format[cursor] == '$') {
      if (error != nullptr) {
        *error = "nativevm: positional Guest format arguments are unsupported";
      }
      return false;
    }
    directive->append(format, width_start, cursor - width_start);
  } else if (cursor < format.size() && format[cursor] == '*') {
    ++cursor;
    uint64_t raw_width = 0;
    if (!arguments->ReadU64(&raw_width)) {
      if (error != nullptr) *error = arguments->error();
      return false;
    }
    int64_t width = static_cast<int64_t>(static_cast<int32_t>(raw_width));
    if (width < 0) {
      if (flags->find('-') == std::string::npos) {
        flags->push_back('-');
        directive->insert(1, "-");
      }
      width = width == std::numeric_limits<int32_t>::min()
                  ? static_cast<int64_t>(INT_MAX)
                  : -width;
    }
    directive->append(std::to_string(width));
  }

  if (cursor < format.size() && format[cursor] == '.') {
    ++cursor;
    directive->push_back('.');
    if (cursor < format.size() && IsDigit(format[cursor])) {
      const size_t precision_start = cursor;
      while (cursor < format.size() && IsDigit(format[cursor])) ++cursor;
      if (cursor < format.size() && format[cursor] == '$') {
        if (error != nullptr) {
          *error =
              "nativevm: positional Guest format arguments are unsupported";
        }
        return false;
      }
      directive->append(format, precision_start, cursor - precision_start);
    } else if (cursor < format.size() && format[cursor] == '*') {
      ++cursor;
      uint64_t raw_precision = 0;
      if (!arguments->ReadU64(&raw_precision)) {
        if (error != nullptr) *error = arguments->error();
        return false;
      }
      const int64_t precision =
          static_cast<int64_t>(static_cast<int32_t>(raw_precision));
      if (precision >= 0) directive->append(std::to_string(precision));
      else directive->pop_back();
    } else {
      directive->push_back('0');
    }
  }

  if (cursor < format.size()) {
    if (format[cursor] == 'h' || format[cursor] == 'l') {
      length->push_back(format[cursor]);
      const char modifier = format[cursor++];
      if (cursor < format.size() && format[cursor] == modifier) {
        length->push_back(format[cursor++]);
      }
    } else if (format[cursor] == 'j' || format[cursor] == 'z' ||
               format[cursor] == 't' || format[cursor] == 'L') {
      length->push_back(format[cursor++]);
    }
    directive->append(*length);
  }
  if (cursor >= format.size()) {
    if (error != nullptr) *error = "nativevm: unterminated Guest format";
    return false;
  }
  *conversion = format[cursor++];
  directive->push_back(*conversion);
  *position = cursor;
  return true;
}

}  // namespace

GuestVarargReader::GuestVarargReader(A64Cpu& cpu,
                                     GuestAddressSpace& address_space)
    : cpu_(cpu), address_space_(address_space) {}

GuestVarargReader GuestVarargReader::FromRegisters(
    A64Cpu& cpu, GuestAddressSpace& address_space,
    unsigned first_gp_register) {
  GuestVarargReader reader(cpu, address_space);
  reader.gp_cursor_ = std::min(first_gp_register, 8u);
  reader.stack_cursor_ = cpu.context().sp;
  return reader;
}

GuestVarargReader GuestVarargReader::FromVaList(
    A64Cpu& cpu, GuestAddressSpace& address_space,
    uint64_t va_list_address) {
  GuestVarargReader reader(cpu, address_space);
  reader.va_list_source_ = true;
  uint64_t gp_top = 0;
  uint64_t fp_top = 0;
  uint32_t gp_offset = 0;
  uint32_t fp_offset = 0;
  if (!address_space.ReadU64(va_list_address, &reader.stack_cursor_) ||
      !address_space.ReadU64(va_list_address + 8, &gp_top) ||
      !address_space.ReadU64(va_list_address + 16, &fp_top) ||
      !address_space.ReadU32(va_list_address + 24, &gp_offset) ||
      !address_space.ReadU32(va_list_address + 28, &fp_offset)) {
    reader.Fail("nativevm: Guest va_list memory fault");
    return reader;
  }
  reader.gp_offset_ = static_cast<int32_t>(gp_offset);
  reader.fp_offset_ = static_cast<int32_t>(fp_offset);
  reader.gp_save_cursor_ =
      static_cast<uint64_t>(static_cast<int64_t>(gp_top) + reader.gp_offset_);
  reader.fp_save_cursor_ =
      static_cast<uint64_t>(static_cast<int64_t>(fp_top) + reader.fp_offset_);
  return reader;
}

bool GuestVarargReader::Fail(std::string message) {
  if (error_.empty()) error_ = std::move(message);
  return false;
}

bool GuestVarargReader::ReadFromStack(void* output, size_t size,
                                      size_t alignment) {
  if (alignment > 1) {
    stack_cursor_ =
        (stack_cursor_ + static_cast<uint64_t>(alignment) - 1) &
        ~(static_cast<uint64_t>(alignment) - 1);
  }
  if (!address_space_.Read(stack_cursor_, output, size)) {
    return Fail("nativevm: Guest variadic stack fault");
  }
  stack_cursor_ += size;
  return true;
}

bool GuestVarargReader::ReadU64(uint64_t* value) {
  if (!error_.empty() || value == nullptr) return false;
  if (!va_list_source_) {
    if (gp_cursor_ < 8) {
      *value = cpu_.ReadX(static_cast<int>(gp_cursor_++));
      return true;
    }
    return ReadFromStack(value, sizeof(*value), sizeof(*value));
  }
  if (gp_offset_ < 0) {
    if (!address_space_.ReadU64(gp_save_cursor_, value)) {
      return Fail("nativevm: Guest va_list register fault");
    }
    gp_save_cursor_ += 8;
    gp_offset_ += 8;
    return true;
  }
  return ReadFromStack(value, sizeof(*value), sizeof(*value));
}

bool GuestVarargReader::ReadDouble(double* value) {
  if (!error_.empty() || value == nullptr) return false;
  if (!va_list_source_) {
    if (fp_cursor_ < 8) {
      *value = cpu_.ReadDouble(static_cast<int>(fp_cursor_++));
      return true;
    }
    return ReadFromStack(value, sizeof(*value), sizeof(*value));
  }
  if (fp_offset_ < 0) {
    uint64_t bits = 0;
    if (!address_space_.ReadU64(fp_save_cursor_, &bits)) {
      return Fail("nativevm: Guest va_list FP register fault");
    }
    std::memcpy(value, &bits, sizeof(bits));
    fp_save_cursor_ += 16;
    fp_offset_ += 16;
    return true;
  }
  return ReadFromStack(value, sizeof(*value), sizeof(*value));
}

bool GuestVarargReader::ReadLongDouble(long double* value) {
  if (!error_.empty() || value == nullptr) return false;
  if (sizeof(long double) != 16) {
    return Fail("nativevm: long double formatting is unsupported on this host");
  }
  if (!va_list_source_) {
    if (fp_cursor_ < 8) {
      std::memcpy(value, cpu_.context().vector[fp_cursor_], 16);
      ++fp_cursor_;
      return true;
    }
    return ReadFromStack(value, 16, 16);
  }
  if (fp_offset_ < 0) {
    if (!address_space_.Read(fp_save_cursor_, value, 16)) {
      return Fail("nativevm: Guest va_list long double fault");
    }
    fp_save_cursor_ += 16;
    fp_offset_ += 16;
    return true;
  }
  return ReadFromStack(value, 16, 16);
}

bool ReadGuestCString(GuestAddressSpace& address_space, uint64_t address,
                      size_t limit, std::string* value, std::string* error) {
  if (value == nullptr || address == 0) {
    if (error != nullptr) *error = "nativevm: null Guest string";
    return false;
  }
  auto result = address_space.ReadCString(static_cast<uintptr_t>(address),
                                          limit, value);
  if (result == GuestAddressSpace::CStringReadResult::kOk) return true;
  value->clear();
  if (error != nullptr) {
    *error = result == GuestAddressSpace::CStringReadResult::kFault
                 ? "nativevm: Guest string memory fault"
                 : "nativevm: Guest string exceeds limit";
  }
  return false;
}

GuestFormatOutput FormatGuestString(GuestVarargReader& arguments,
                                    const std::string& format) {
  GuestFormatOutput result;
  size_t position = 0;
  while (position < format.size()) {
    const size_t literal = format.find('%', position);
    if (literal == std::string::npos) {
      result.text.append(format, position, format.size() - position);
      break;
    }
    result.text.append(format, position, literal - position);
    position = literal;
    if (position + 1 >= format.size()) {
      result.error = "nativevm: unterminated Guest format";
      return result;
    }
    if (format[position + 1] == '%') {
      result.text.push_back('%');
      position += 2;
      continue;
    }

    std::string flags;
    std::string length;
    std::string directive;
    char conversion = '\0';
    if (!ParseDirective(format, &position, &directive, &flags, &length,
                        &conversion, &arguments, &result.error)) {
      return result;
    }
    if (result.text.size() > kMaxFormatOutput) {
      result.error = "nativevm: Guest format output too large";
      return result;
    }

    if (conversion == 'n') {
      uint64_t address = 0;
      if (!arguments.ReadU64(&address)) {
        result.error = arguments.error();
        return result;
      }
      const uint64_t count = result.text.size();
      bool written = false;
      if (length == "hh") {
        written = arguments.address_space().WriteU8(
            address, static_cast<uint8_t>(count));
      } else if (length == "h") {
        written = arguments.address_space().WriteU16(
            address, static_cast<uint16_t>(count));
      } else if (length == "l" || length == "ll" || length == "j" ||
                 length == "z" || length == "t") {
        written = arguments.address_space().WriteU64(address, count);
      } else {
        written = arguments.address_space().WriteU32(
            address, static_cast<uint32_t>(count));
      }
      if (!written) {
        result.error = "nativevm: Guest %n output fault";
        return result;
      }
      continue;
    }

    if (std::strchr("diouxX", conversion) != nullptr) {
      uint64_t raw = 0;
      if (!arguments.ReadU64(&raw)) {
        result.error = arguments.error();
        return result;
      }
      const bool signed_value = conversion == 'd' || conversion == 'i';
      if (signed_value) {
        if (UsesWideInteger(length)) {
          if (!AppendFormatted(directive, &result.text, &result.error,
                               static_cast<int64_t>(raw))) {
            return result;
          }
        } else if (!AppendFormatted(
                       directive, &result.text, &result.error,
                       static_cast<int>(static_cast<int32_t>(raw)))) {
          return result;
        }
      } else if (UsesWideInteger(length)) {
        if (!AppendFormatted(directive, &result.text, &result.error, raw)) {
          return result;
        }
      } else if (!AppendFormatted(
                     directive, &result.text, &result.error,
                     static_cast<unsigned>(static_cast<uint32_t>(raw)))) {
        return result;
      }
      continue;
    }
    if (std::strchr("fFeEgGaA", conversion) != nullptr) {
      if (length == "L") {
        long double value = 0;
        if (!arguments.ReadLongDouble(&value)) {
          result.error = arguments.error();
          return result;
        }
        if (!AppendFormatted(directive, &result.text, &result.error, value)) {
          return result;
        }
      } else {
        double value = 0;
        if (!arguments.ReadDouble(&value)) {
          result.error = arguments.error();
          return result;
        }
        if (!AppendFormatted(directive, &result.text, &result.error, value)) {
          return result;
        }
      }
      continue;
    }
    if (conversion == 'c') {
      uint64_t raw = 0;
      if (!arguments.ReadU64(&raw) ||
          !AppendFormatted(directive, &result.text, &result.error,
                           static_cast<int>(raw & 0xFFu))) {
        if (result.error.empty()) result.error = arguments.error();
        return result;
      }
      continue;
    }
    if (conversion == 's') {
      uint64_t address = 0;
      if (!arguments.ReadU64(&address)) {
        result.error = arguments.error();
        return result;
      }
      std::string value = "(null)";
      if (address != 0 &&
          !ReadGuestCString(arguments.address_space(), address,
                            kMaxStringLength, &value, &result.error)) {
        return result;
      }
      if (!AppendFormatted(directive, &result.text, &result.error,
                           value.c_str())) {
        return result;
      }
      continue;
    }
    if (conversion == 'p') {
      uint64_t value = 0;
      if (!arguments.ReadU64(&value) ||
          !AppendFormatted(directive, &result.text, &result.error,
                           reinterpret_cast<void*>(
                               static_cast<uintptr_t>(value)))) {
        if (result.error.empty()) result.error = arguments.error();
        return result;
      }
      continue;
    }
    if (conversion == 'm') {
      if (!AppendFormatted(directive, &result.text, &result.error,
                           std::strerror(errno))) {
        return result;
      }
      continue;
    }

    result.error = "nativevm: unsupported Guest format conversion";
    return result;
  }
  result.ok = true;
  return result;
}

}  // namespace dexvm::nativevm
