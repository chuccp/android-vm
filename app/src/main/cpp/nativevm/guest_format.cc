#include "nativevm/guest_format.h"

#include <algorithm>
#include <cerrno>
#include <climits>
#include <cctype>
#include <cstdio>
#include <cstdlib>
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

GuestScanOutput ScanGuestString(GuestVarargReader& arguments,
                                const std::string& input,
                                const std::string& format) {
  GuestScanOutput result;
  GuestAddressSpace& space = arguments.address_space();
  size_t ip = 0;
  size_t fp = 0;
  int assigned = 0;
  bool saw_conversion = false;

  auto is_space = [](unsigned char ch) {
    return ch == ' ' || ch == '\t' || ch == '\n' || ch == '\v' ||
           ch == '\f' || ch == '\r';
  };
  auto skip_input_space = [&]() {
    while (ip < input.size() &&
           is_space(static_cast<unsigned char>(input[ip]))) {
      ++ip;
    }
  };
  auto width_limit = [&](int width) {
    const size_t remaining = input.size() - ip;
    if (width < 0) return remaining;
    return std::min(remaining, static_cast<size_t>(width));
  };
  auto read_pointer = [&](uint64_t* pointer) {
    return arguments.ReadU64(pointer) && pointer != nullptr;
  };
  auto write_bytes = [&](uint64_t pointer, const void* data, size_t size) {
    if (size == 0) return true;
    if (!space.Write(static_cast<uintptr_t>(pointer), data, size)) {
      result.error = "nativevm: Guest scanf output fault";
      return false;
    }
    return true;
  };
  auto write_integer = [&](uint64_t pointer, uint64_t value, size_t size) {
    uint8_t bytes[8] = {};
    for (size_t i = 0; i < size && i < sizeof(bytes); ++i) {
      bytes[i] = static_cast<uint8_t>(value >> (8 * i));
    }
    return write_bytes(pointer, bytes, size);
  };

  // Length modifier: 0 none, 1 hh, 2 h, 3 l, 4 ll, 5 j, 6 z, 7 t, 8 L.
  auto integer_size = [](int length) -> size_t {
    switch (length) {
      case 1:
        return 1;
      case 2:
        return 2;
      case 0:
        return 4;
      case 3:
      case 4:
      case 5:
      case 6:
      case 7:
        return 8;
      default:
        return 8;
    }
  };

  while (fp < format.size()) {
    const unsigned char fc = static_cast<unsigned char>(format[fp]);
    if (is_space(fc)) {
      while (fp < format.size() &&
             is_space(static_cast<unsigned char>(format[fp]))) {
        ++fp;
      }
      skip_input_space();
      continue;
    }
    if (fc != '%') {
      if (ip >= input.size() || input[ip] != format[fp]) break;
      ++ip;
      ++fp;
      continue;
    }
    ++fp;
    if (fp >= format.size()) {
      result.error = "nativevm: unterminated Guest scanf format";
      return result;
    }
    if (format[fp] == '%') {
      if (ip >= input.size() || input[ip] != '%') break;
      ++ip;
      ++fp;
      continue;
    }

    bool suppress = false;
    if (format[fp] == '*') {
      suppress = true;
      ++fp;
    }
    int width = -1;
    if (fp < format.size() &&
        std::isdigit(static_cast<unsigned char>(format[fp]))) {
      width = 0;
      while (fp < format.size() &&
             std::isdigit(static_cast<unsigned char>(format[fp]))) {
        if (width < 1000000)
          width = width * 10 + (format[fp] - '0');
        ++fp;
      }
    }
    int length = 0;
    if (fp < format.size()) {
      const char lm = format[fp];
      if (lm == 'h') {
        ++fp;
        if (fp < format.size() && format[fp] == 'h') {
          ++fp;
          length = 1;
        } else {
          length = 2;
        }
      } else if (lm == 'l') {
        ++fp;
        if (fp < format.size() && format[fp] == 'l') {
          ++fp;
          length = 4;
        } else {
          length = 3;
        }
      } else if (lm == 'j') {
        ++fp;
        length = 5;
      } else if (lm == 'z') {
        ++fp;
        length = 6;
      } else if (lm == 't') {
        ++fp;
        length = 7;
      } else if (lm == 'L') {
        ++fp;
        length = 8;
      }
    }
    if (fp >= format.size()) {
      result.error = "nativevm: unterminated Guest scanf format";
      return result;
    }
    const char conv = format[fp++];
    saw_conversion = true;

    if (conv == 'n') {
      if (!suppress) {
        uint64_t pointer = 0;
        if (!read_pointer(&pointer)) {
          result.error = arguments.error();
          return result;
        }
        if (!write_integer(pointer, static_cast<uint64_t>(ip),
                           integer_size(length))) {
          return result;
        }
      }
      continue;
    }

    std::string scanset;
    bool scanset_negated = false;
    if (conv == '[') {
      bool closed = false;
      if (fp < format.size() && format[fp] == '^') {
        scanset_negated = true;
        ++fp;
      }
      bool first = true;
      while (fp < format.size()) {
        char ch = format[fp++];
        if (ch == ']' && !first) {
          closed = true;
          break;
        }
        first = false;
        if (fp + 1 < format.size() && format[fp] == '-' &&
            format[fp + 1] != ']') {
          const unsigned char low = static_cast<unsigned char>(ch);
          const unsigned char high =
              static_cast<unsigned char>(format[fp + 1]);
          fp += 2;
          if (low <= high) {
            for (unsigned int c = low; c <= high; ++c)
              scanset.push_back(static_cast<char>(c));
          } else {
            scanset.push_back(ch);
            scanset.push_back('-');
            scanset.push_back(static_cast<char>(high));
          }
        } else {
          scanset.push_back(ch);
        }
      }
      if (!closed) {
        result.error = "nativevm: unterminated Guest scanf scanset";
        return result;
      }
    } else if (conv != 'c' && conv != 's' && conv != 'd' && conv != 'i' &&
               conv != 'u' && conv != 'o' && conv != 'x' && conv != 'X' &&
               conv != 'p' && conv != 'f' && conv != 'F' && conv != 'e' &&
               conv != 'E' && conv != 'g' && conv != 'G' && conv != 'a' &&
               conv != 'A') {
      result.error = "nativevm: unsupported Guest scanf conversion";
      return result;
    }

    if (conv != 'c' && conv != '[') skip_input_space();
    if (ip >= input.size()) {
      if (assigned == 0) result.result = EOF;
      else result.result = assigned;
      result.ok = true;
      result.consumed = ip;
      return result;
    }

    if (conv == 's') {
      const size_t limit = width_limit(width);
      size_t len = 0;
      while (len < limit && ip + len < input.size() &&
             !is_space(static_cast<unsigned char>(input[ip + len]))) {
        ++len;
      }
      if (len == 0) break;
      if (!suppress) {
        uint64_t pointer = 0;
        if (!read_pointer(&pointer)) {
          result.error = arguments.error();
          return result;
        }
        if (len > kMaxStringLength) {
          result.error = "nativevm: Guest scanf string too large";
          return result;
        }
        if (!write_bytes(pointer, input.data() + ip, len) ||
            !write_bytes(pointer + len, "", 1)) {
          return result;
        }
        ++assigned;
      }
      ip += len;
      continue;
    }

    if (conv == 'c') {
      const size_t count =
          width < 0 ? 1 : std::min<size_t>(static_cast<size_t>(width),
                                           input.size() - ip);
      if (width > 0 && count < static_cast<size_t>(width)) break;
      if (count == 0) break;
      if (!suppress) {
        uint64_t pointer = 0;
        if (!read_pointer(&pointer)) {
          result.error = arguments.error();
          return result;
        }
        if (!write_bytes(pointer, input.data() + ip, count)) return result;
        ++assigned;
      }
      ip += count;
      continue;
    }

    if (conv == '[') {
      const size_t limit = width_limit(width);
      size_t len = 0;
      while (len < limit && ip + len < input.size()) {
        const unsigned char ch = static_cast<unsigned char>(input[ip + len]);
        const bool present =
            scanset.find(static_cast<char>(ch)) != std::string::npos;
        if (present == scanset_negated) break;
        ++len;
      }
      if (len == 0) break;
      if (!suppress) {
        uint64_t pointer = 0;
        if (!read_pointer(&pointer)) {
          result.error = arguments.error();
          return result;
        }
        if (len > kMaxStringLength) {
          result.error = "nativevm: Guest scanf scanset too large";
          return result;
        }
        if (!write_bytes(pointer, input.data() + ip, len) ||
            !write_bytes(pointer + len, "", 1)) {
          return result;
        }
        ++assigned;
      }
      ip += len;
      continue;
    }

    if (conv == 'd' || conv == 'i' || conv == 'u' || conv == 'o' ||
        conv == 'x' || conv == 'X' || conv == 'p') {
      const size_t limit = width_limit(width);
      const std::string token = input.substr(ip, limit);
      int base = 10;
      if (conv == 'i') base = 0;
      else if (conv == 'o') base = 8;
      else if (conv == 'x' || conv == 'X' || conv == 'p') base = 16;
      char *end = nullptr;
      errno = 0;
      unsigned long long value = 0;
      const bool signed_conv = conv == 'd' || conv == 'i';
      if (signed_conv) {
        value = static_cast<unsigned long long>(
            std::strtoll(token.c_str(), &end, base));
      } else {
        value = std::strtoull(token.c_str(), &end, base);
      }
      const size_t used = end != nullptr
                              ? static_cast<size_t>(end - token.c_str())
                              : static_cast<size_t>(0);
      if (used == 0) break;
      if (!suppress) {
        uint64_t pointer = 0;
        if (!read_pointer(&pointer)) {
          result.error = arguments.error();
          return result;
        }
        if (!write_integer(pointer, value,
                           (conv == 'p') ? 8 : integer_size(length))) {
          return result;
        }
        ++assigned;
      }
      ip += used;
      continue;
    }

    // Floating-point conversions: f/F/e/E/g/G/a/A.
    const size_t limit = width_limit(width);
    const std::string token = input.substr(ip, limit);
    char *end = nullptr;
    errno = 0;
    const double value = std::strtod(token.c_str(), &end);
    const size_t used = end != nullptr
                            ? static_cast<size_t>(end - token.c_str())
                            : static_cast<size_t>(0);
    if (used == 0) break;
    if (!suppress) {
      uint64_t pointer = 0;
      if (!read_pointer(&pointer)) {
        result.error = arguments.error();
        return result;
      }
      if (length == 3) {
        uint64_t bits = 0;
        std::memcpy(&bits, &value, sizeof(bits));
        if (!write_integer(pointer, bits, 8)) return result;
      } else if (length == 8) {
        long double extended = static_cast<long double>(value);
        uint8_t bytes[16] = {};
        std::memcpy(bytes, &extended, std::min<size_t>(sizeof(extended), 16));
        if (!write_bytes(pointer, bytes, 16)) return result;
      } else {
        const float narrow = static_cast<float>(value);
        uint32_t bits = 0;
        std::memcpy(&bits, &narrow, sizeof(bits));
        if (!write_integer(pointer, bits, 4)) return result;
      }
      ++assigned;
    }
    ip += used;
  }

  result.result = assigned;
  if (assigned == 0 && saw_conversion && ip >= input.size() &&
      result.error.empty()) {
    // C scanf returns EOF when input ends before the first conversion.
    bool only_matched_literals = true;
    // Best effort: keep 0 for ordinary matching failures.
    (void)only_matched_literals;
  }
  result.ok = true;
  result.consumed = ip;
  return result;
}

}  // namespace dexvm::nativevm
