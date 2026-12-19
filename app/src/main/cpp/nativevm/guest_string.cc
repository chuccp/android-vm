#include "nativevm/guest_string.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <vector>

#include "nativevm/guest_format.h"
#if defined(__ANDROID__)
#include <android/log.h>
#endif

namespace dexvm::nativevm {
namespace {

constexpr size_t kStringLimit = 1u << 20;

bool ReadString(GuestAddressSpace& address_space, uint64_t address,
                std::string* value, std::string* error) {
  return address != 0 &&
         ReadGuestCString(address_space, address, kStringLimit, value, error);
}

bool WriteString(GuestAddressSpace& address_space, uint64_t address,
                 const char* data, size_t size, std::string* error) {
  if (!address_space.IsWritable(address, size)) {
    if (error != nullptr) *error = "nativevm: Guest string output fault";
    return false;
  }
  address_space.Write(address, data, size);
  return true;
}

void SetGuestErrno(GuestThreadManager& threads, GuestThread* thread,
                   GuestAddressSpace& address_space, int value) {
  if (thread != nullptr) {
    address_space.WriteU32(threads.ErrnoAddress(thread),
                           static_cast<uint32_t>(value));
  }
}

int AsciiLower(int value) {
  return value >= 'A' && value <= 'Z' ? value + ('a' - 'A') : value;
}

template <typename Predicate>
bool HandleCtype(const std::string& name, int value, A64Cpu& cpu,
                 Predicate predicate) {
  if (name.size() < 2) return false;
  cpu.SetReturnValue(predicate(value) ? 1 : 0);
  return true;
}

}  // namespace

void VisitGuestStringSymbols(const GuestStringSymbolVisitor& visitor) {
  const char* symbols[] = {
      "strcpy",      "stpcpy",      "strncpy",    "strcat",
      "strnlen",     "strlcpy",     "strlcat",    "strsep",
      "strtok_r",    "memmem",      "stpncpy",
      "__strcat_chk", "strncat",     "__strncat_chk",
      "__strlcpy_chk",
      "strchr",       "strchrnul",   "strrchr",
      "__strchr_chk", "__strlen_chk", "__strrchr_chk",
      "strstr",      "strcasecmp",  "strncasecmp", "strspn",
      "strcspn",     "strpbrk",     "memccpy",    "mempcpy",
      "memrchr",     "bzero",       "bcopy",      "bcmp",
      "atoi",        "atol",        "atoll",       "strtol",
      "strtoll",     "strtoul",     "strtoull",    "strtoimax",
      "strtoumax",   "abs",
      "labs",        "llabs",       "imaxabs",     "isalnum",
      "isalpha",     "isblank",     "iscntrl",     "isdigit",
      "isgraph",     "islower",     "isprint",     "ispunct",
      "isspace",     "isupper",     "isxdigit",    "tolower",
      "toupper",     "toascii",     "_tolower",
  };
  for (const char* symbol : symbols) visitor(symbol);
}

bool IsGuestStringSymbol(const std::string& name) {
  bool found = false;
  VisitGuestStringSymbols([&](const std::string& candidate) {
    if (!found && candidate == name) found = true;
  });
  return found;
}

bool HandleGuestStringSymbol(const std::string& name, A64Cpu& cpu,
                             GuestAddressSpace& address_space,
                             GuestThreadManager& threads,
                             GuestThread* current, std::string* error) {
  if (name == "__strlen_chk") {
    std::string value;
    const uint64_t limit = std::min<uint64_t>(cpu.ReadX(1), kStringLimit);
    if (!ReadGuestCString(address_space, cpu.ReadX(0), limit, &value,
                          error)) {
      return false;
    }
    cpu.SetReturnValue(value.size());
    return true;
  }
  if (name == "__strchr_chk") {
    const uint64_t address = cpu.ReadX(0);
    const uint64_t limit = cpu.ReadX(2);
    if (limit > kStringLimit || !address_space.IsReadable(address, limit)) {
      if (error != nullptr) *error = "nativevm: __strchr_chk input fault";
      return false;
    }
    const char needle = static_cast<char>(cpu.ReadX(1));
    for (uint64_t index = 0; index < limit; ++index) {
      uint8_t value = 0;
      address_space.ReadU8(address + index, &value);
      if (value == static_cast<uint8_t>(needle)) {
        cpu.SetReturnValue(address + index);
        return true;
      }
      if (value == 0) break;
    }
    cpu.SetReturnValue(0);
    return true;
  }
  if (name == "strcpy" || name == "stpcpy") {
    std::string source;
    if (!ReadString(address_space, cpu.ReadX(1), &source, error)) return false;
    const uint64_t destination = cpu.ReadX(0);
    if (!WriteString(address_space, destination, source.c_str(),
                     source.size() + 1, error)) {
      return false;
    }
    cpu.SetReturnValue(name == "stpcpy" ? destination + source.size()
                                        : destination);
    return true;
  }
  if (name == "strncpy") {
    const uint64_t destination = cpu.ReadX(0);
    const uint64_t count = cpu.ReadX(2);
    {
      char probe[32] = {};
      bool ok = true;
      for (int i = 0; i < 30; ++i) {
        uint8_t ch = 0;
        if (!address_space.ReadU8(cpu.ReadX(1) + i, &ch)) { ok = false; break; }
        probe[i] = static_cast<char>(ch);
        if (!ch) { ok = false; break; }
      }
      if (ok && std::memcmp(probe, "assets/ZH-template/gx_explore", 29) == 0) {
        uint64_t src_len = 0;
        while (src_len < 240) {
          uint8_t ch = 0;
          if (!address_space.ReadU8(cpu.ReadX(1) + src_len, &ch) || !ch) break;
          ++src_len;
        }
        uint64_t base_len = 0;
        while (base_len < 240) {
          uint8_t ch = 0;
          if (!address_space.ReadU8(cpu.ReadX(19) + base_len, &ch) || !ch) break;
          ++base_len;
        }
        std::string x19str;
        for (uint64_t i = 0; i < 100; ++i) {
          uint8_t ch = 0;
          if (!address_space.ReadU8(cpu.ReadX(19) + i, &ch) || !ch) break;
          x19str.push_back(static_cast<char>(ch));
        }
        __android_log_print(ANDROID_LOG_INFO, "DexVmTrunc",
                            "strncpy dst=%llx n=%llu lr=%llx x19=%llx xlen=%llu x23=%llu srclen=%llu x19=[%s]",
                            (unsigned long long)destination, (unsigned long long)count,
                            (unsigned long long)cpu.ReadX(30),
                            (unsigned long long)cpu.ReadX(19),
                            (unsigned long long)base_len,
                            (unsigned long long)cpu.ReadX(23),
                            (unsigned long long)src_len, x19str.c_str());
      }
    }
    // C 语义：n == 0 时不访问 dst/src（dst 可为任意值），直接返回 dst。
    if (count == 0) {
      cpu.SetReturnValue(destination);
      return true;
    }
    if (count > kStringLimit ||
        !address_space.IsWritable(destination, count)) {
      if (error != nullptr) *error = "nativevm: strncpy output fault";
      return false;
    }
    std::vector<char> output(static_cast<size_t>(count), '\0');
    for (size_t index = 0; index < output.size(); ++index) {
      if (!address_space.ReadU8(cpu.ReadX(1) + index,
                                reinterpret_cast<uint8_t*>(&output[index]))) {
        if (error != nullptr) *error = "nativevm: strncpy input fault";
        return false;
      }
      if (output[index] == 0) break;
    }
    address_space.Write(destination, output.data(), output.size());
    cpu.SetReturnValue(destination);
    return true;
  }
  if (name == "strcat" || name == "strncat" ||
      name == "__strcat_chk" || name == "__strncat_chk") {
    std::string destination;
    std::string source;
    if (!ReadString(address_space, cpu.ReadX(0), &destination, error) ||
        !ReadString(address_space, cpu.ReadX(1), &source, error)) {
      return false;
    }
    if (name == "strncat" || name == "__strncat_chk") {
      source.resize(std::min<size_t>(source.size(), cpu.ReadX(2)));
    }
    destination.append(source);
    if ((name == "__strcat_chk" &&
         destination.size() + 1 > cpu.ReadX(2)) ||
        (name == "__strncat_chk" &&
         destination.size() + 1 > cpu.ReadX(3))) {
      if (error != nullptr) {
        *error = "nativevm: __strncat_chk destination overflow";
      }
      return false;
    }
    if (!WriteString(address_space, cpu.ReadX(0), destination.c_str(),
                     destination.size() + 1, error)) {
      return false;
    }
    cpu.SetReturnValue(cpu.ReadX(0));
    return true;
  }
  if (name == "strchr" || name == "strchrnul" || name == "strrchr" || name == "__strrchr_chk") {
    std::string value;
    if (!ReadString(address_space, cpu.ReadX(0), &value, error)) return false;
    const char needle = static_cast<char>(cpu.ReadX(1));
    size_t found = std::string::npos;
    if (name == "strrchr" || name == "__strrchr_chk") {
      if (name == "__strrchr_chk" && cpu.ReadX(2) > 0) {
        const uint64_t limit = std::min<uint64_t>(cpu.ReadX(2), kStringLimit);
        if (value.size() > limit) value.resize(static_cast<size_t>(limit));
      }
      found = value.rfind(needle);
    } else {
      found = value.find(needle);
      if (found == std::string::npos && name == "strchrnul") {
        found = value.size();
      }
    }
    cpu.SetReturnValue(found == std::string::npos
                           ? 0
                           : cpu.ReadX(0) + static_cast<uint64_t>(found));
    return true;
  }
  if (name == "strstr") {
    std::string haystack;
    std::string needle;
    if (!ReadString(address_space, cpu.ReadX(0), &haystack, error) ||
        !ReadString(address_space, cpu.ReadX(1), &needle, error)) {
      return false;
    }
    const size_t found = haystack.find(needle);
    cpu.SetReturnValue(found == std::string::npos
                           ? 0
                           : cpu.ReadX(0) + static_cast<uint64_t>(found));
    return true;
  }
  if (name == "strnlen") {
    const uint64_t address = cpu.ReadX(0);
    uint64_t limit = cpu.ReadX(1);
    if (limit > kStringLimit) {
      if (error != nullptr) *error = "nativevm: strnlen length too large";
      return false;
    }
    uint64_t length = 0;
    while (length < limit) {
      uint8_t byte = 0;
      if (!address_space.ReadU8(address + length, &byte)) {
        if (error != nullptr) *error = "nativevm: strnlen input fault";
        return false;
      }
      if (byte == 0) break;
      ++length;
    }
    cpu.SetReturnValue(length);
    return true;
  }
  if (name == "strlcpy" || name == "__strlcpy_chk") {
    std::string source;
    if (!ReadString(address_space, cpu.ReadX(1), &source, error)) return false;
    const uint64_t destination = cpu.ReadX(0);
    const uint64_t size = cpu.ReadX(2);
    if (size > kStringLimit) {
      if (error != nullptr) *error = "nativevm: strlcpy size too large";
      return false;
    }
    if (size != 0) {
      if (!address_space.IsWritable(destination, size)) {
        if (error != nullptr) *error = "nativevm: strlcpy output fault";
        return false;
      }
      std::vector<char> output(static_cast<size_t>(size), '\0');
      const size_t copy = std::min(
          source.size(), static_cast<size_t>(size) - 1);
      std::copy_n(source.data(), copy, output.data());
      address_space.Write(destination, output.data(), output.size());
    }
    cpu.SetReturnValue(source.size());
    return true;
  }
  if (name == "strlcat") {
    std::string destination;
    std::string source;
    if (!ReadString(address_space, cpu.ReadX(0), &destination, error) ||
        !ReadString(address_space, cpu.ReadX(1), &source, error)) {
      return false;
    }
    const uint64_t size = cpu.ReadX(2);
    if (size > kStringLimit) {
      if (error != nullptr) *error = "nativevm: strlcat size too large";
      return false;
    }
    const size_t dlen =
        std::min<size_t>(destination.size(), static_cast<size_t>(size));
    if (dlen == size) {
      cpu.SetReturnValue(size + source.size());
      return true;
    }
    const size_t available = static_cast<size_t>(size) - dlen - 1;
    std::string output(destination.data(), dlen);
    output.append(source, 0, std::min(available, source.size()));
    output.push_back('\0');
    if (!WriteString(address_space, cpu.ReadX(0), output.data(), output.size(),
                     error)) {
      return false;
    }
    cpu.SetReturnValue(dlen + source.size());
    return true;
  }
  if (name == "stpncpy") {
    const uint64_t destination = cpu.ReadX(0);
    const uint64_t source = cpu.ReadX(1);
    const uint64_t count = cpu.ReadX(2);
    if (count == 0) {
      cpu.SetReturnValue(destination);
      return true;
    }
    if (count > kStringLimit || !address_space.IsWritable(destination, count)) {
      if (error != nullptr) *error = "nativevm: stpncpy output fault";
      return false;
    }
    std::vector<char> output(static_cast<size_t>(count), '\0');
    size_t index = 0;
    bool terminated = false;
    for (; index < count; ++index) {
      uint8_t byte = 0;
      if (!address_space.ReadU8(source + index, &byte)) {
        if (error != nullptr) *error = "nativevm: stpncpy input fault";
        return false;
      }
      output[index] = static_cast<char>(byte);
      if (byte == 0) {
        terminated = true;
        break;
      }
    }
    if (count != 0) {
      address_space.Write(destination, output.data(), output.size());
    }
    cpu.SetReturnValue(terminated ? destination + index : destination + count);
    return true;
  }
  if (name == "strsep") {
    const uint64_t pointer_address = cpu.ReadX(0);
    uint64_t start = 0;
    if (!address_space.ReadU64(pointer_address, &start)) {
      if (error != nullptr) *error = "nativevm: strsep input fault";
      return false;
    }
    if (start == 0) {
      cpu.SetReturnValue(0);
      return true;
    }
    std::string value;
    std::string delimiters;
    if (!ReadString(address_space, start, &value, error) ||
        !ReadString(address_space, cpu.ReadX(1), &delimiters, error)) {
      return false;
    }
    const size_t found = value.find_first_of(delimiters);
    if (found == std::string::npos) {
      if (!address_space.WriteU64(pointer_address, 0)) {
        if (error != nullptr) *error = "nativevm: strsep output fault";
        return false;
      }
    } else {
      const uint8_t zero = 0;
      if (!address_space.Write(start + found, &zero, 1) ||
          !address_space.WriteU64(pointer_address, start + found + 1)) {
        if (error != nullptr) *error = "nativevm: strsep output fault";
        return false;
      }
    }
    cpu.SetReturnValue(start);
    return true;
  }
  if (name == "strtok_r") {
    const uint64_t saveptr_address = cpu.ReadX(2);
    uint64_t position = cpu.ReadX(0);
    if (position == 0 &&
        !address_space.ReadU64(saveptr_address, &position)) {
      if (error != nullptr) *error = "nativevm: strtok_r input fault";
      return false;
    }
    if (position == 0) {
      cpu.SetReturnValue(0);
      return true;
    }
    std::string delimiters;
    if (!ReadString(address_space, cpu.ReadX(1), &delimiters, error)) {
      return false;
    }
    for (;;) {
      uint8_t byte = 0;
      if (!address_space.ReadU8(position, &byte)) {
        if (error != nullptr) *error = "nativevm: strtok_r input fault";
        return false;
      }
      if (byte == 0) {
        address_space.WriteU64(saveptr_address, 0);
        cpu.SetReturnValue(0);
        return true;
      }
      if (delimiters.find(static_cast<char>(byte)) == std::string::npos) {
        break;
      }
      ++position;
    }
    const uint64_t token = position;
    for (;;) {
      uint8_t byte = 0;
      if (!address_space.ReadU8(position, &byte)) {
        if (error != nullptr) *error = "nativevm: strtok_r input fault";
        return false;
      }
      if (byte == 0) {
        address_space.WriteU64(saveptr_address, 0);
        cpu.SetReturnValue(token);
        return true;
      }
      if (delimiters.find(static_cast<char>(byte)) != std::string::npos) {
        const uint8_t zero = 0;
        if (!address_space.Write(position, &zero, 1) ||
            !address_space.WriteU64(saveptr_address, position + 1)) {
          if (error != nullptr) *error = "nativevm: strtok_r output fault";
          return false;
        }
        cpu.SetReturnValue(token);
        return true;
      }
      ++position;
    }
  }
  if (name == "memmem") {
    const uint64_t haystack = cpu.ReadX(0);
    const uint64_t haystack_length = cpu.ReadX(1);
    const uint64_t needle = cpu.ReadX(2);
    const uint64_t needle_length = cpu.ReadX(3);
    if (haystack_length > kStringLimit || needle_length > kStringLimit ||
        !address_space.IsReadable(haystack, haystack_length) ||
        !address_space.IsReadable(needle, needle_length)) {
      if (error != nullptr) *error = "nativevm: memmem input fault";
      return false;
    }
    if (needle_length == 0) {
      cpu.SetReturnValue(haystack);
      return true;
    }
    std::vector<uint8_t> haystack_bytes(static_cast<size_t>(haystack_length));
    std::vector<uint8_t> needle_bytes(static_cast<size_t>(needle_length));
    address_space.Read(haystack, haystack_bytes.data(), haystack_bytes.size());
    address_space.Read(needle, needle_bytes.data(), needle_bytes.size());
    auto found = std::search(haystack_bytes.begin(), haystack_bytes.end(),
                             needle_bytes.begin(), needle_bytes.end());
    cpu.SetReturnValue(
        found == haystack_bytes.end()
            ? 0
            : haystack +
                  static_cast<uint64_t>(found - haystack_bytes.begin()));
    return true;
  }
  if (name == "strcasecmp" || name == "strncasecmp") {
    std::string left;
    std::string right;
    if (!ReadString(address_space, cpu.ReadX(0), &left, error) ||
        !ReadString(address_space, cpu.ReadX(1), &right, error)) {
      return false;
    }
    const size_t limit =
        name == "strncasecmp"
            ? cpu.ReadX(2)
            : std::max(left.size(), right.size()) + 1;
    int result = 0;
    for (size_t index = 0; index < limit; ++index) {
      const int a = index >= left.size()
                        ? 0
                        : AsciiLower(static_cast<unsigned char>(left[index]));
      const int b = index >= right.size()
                        ? 0
                        : AsciiLower(static_cast<unsigned char>(right[index]));
      if (a != b) {
        result = a - b;
        break;
      }
      if (a == 0) break;
    }
    cpu.SetReturnValue(static_cast<uint64_t>(static_cast<int64_t>(result)));
    return true;
  }
  if (name == "strspn" || name == "strcspn" || name == "strpbrk") {
    std::string value;
    std::string accept;
    if (!ReadString(address_space, cpu.ReadX(0), &value, error) ||
        !ReadString(address_space, cpu.ReadX(1), &accept, error)) {
      return false;
    }
    size_t index = 0;
    while (index < value.size()) {
      const bool present = accept.find(value[index]) != std::string::npos;
      if (name == "strspn" ? !present : present) break;
      ++index;
    }
    cpu.SetReturnValue(
        name == "strpbrk"
            ? (index == value.size() ? 0
                                     : cpu.ReadX(0) + static_cast<uint64_t>(index))
            : static_cast<uint64_t>(index));
    return true;
  }
  if (name == "memccpy" || name == "mempcpy") {
    const uint64_t destination = cpu.ReadX(0);
    const uint64_t source = cpu.ReadX(1);
    const uint64_t count = cpu.ReadX(name == "memccpy" ? 3 : 2);
    if (count > kStringLimit ||
        !address_space.IsReadable(source, count) ||
        !address_space.IsWritable(destination, count)) {
      if (error != nullptr) *error = "nativevm: memory copy fault";
      return false;
    }
    std::vector<uint8_t> bytes(static_cast<size_t>(count));
    address_space.Read(source, bytes.data(), bytes.size());
    address_space.Write(destination, bytes.data(), bytes.size());
    uint64_t result = destination + count;
    if (name == "memccpy") {
      const uint8_t needle = static_cast<uint8_t>(cpu.ReadX(2));
      auto found = std::find(bytes.begin(), bytes.end(), needle);
      result = found == bytes.end()
                   ? 0
                   : destination +
                         static_cast<uint64_t>(found - bytes.begin()) + 1;
    }
    cpu.SetReturnValue(result);
    return true;
  }
  if (name == "memrchr") {
    const uint64_t address = cpu.ReadX(0);
    const uint8_t needle = static_cast<uint8_t>(cpu.ReadX(1));
    const uint64_t count = std::min<uint64_t>(cpu.ReadX(2), kStringLimit);
    if (!address_space.IsReadable(address, count)) {
      if (error != nullptr) *error = "nativevm: memrchr input fault";
      return false;
    }
    for (uint64_t index = count; index != 0; --index) {
      uint8_t value = 0;
      address_space.ReadU8(address + index - 1, &value);
      if (value == needle) {
        cpu.SetReturnValue(address + index - 1);
        return true;
      }
    }
    cpu.SetReturnValue(0);
    return true;
  }
  if (name == "bzero" || name == "bcopy" || name == "bcmp") {
    const uint64_t left = cpu.ReadX(0);
    const uint64_t right = cpu.ReadX(1);
    const uint64_t count = cpu.ReadX(2);
    if (count > kStringLimit) {
      cpu.SetReturnValue(name == "bcmp" ? 1 : 0);
      return true;
    }
    if (name == "bzero") {
      if (!address_space.IsWritable(left, count)) return false;
      std::vector<uint8_t> zeros(static_cast<size_t>(count), 0);
      address_space.Write(left, zeros.data(), zeros.size());
      cpu.SetReturnValue(0);
      return true;
    }
    if (!address_space.IsReadable(right, count) ||
        (name == "bcopy" ? !address_space.IsWritable(left, count)
                         : !address_space.IsReadable(left, count))) {
      return false;
    }
    std::vector<uint8_t> bytes(static_cast<size_t>(count));
    address_space.Read(right, bytes.data(), bytes.size());
    if (name == "bcopy") {
      address_space.Write(left, bytes.data(), bytes.size());
      cpu.SetReturnValue(0);
    } else {
      std::vector<uint8_t> other(bytes.size());
      address_space.Read(left, other.data(), other.size());
      cpu.SetReturnValue(bytes == other ? 0 : 1);
    }
    return true;
  }
  if (name == "atoi" || name == "atol" || name == "atoll" ||
      name == "strtol" || name == "strtoll" || name == "strtoul" ||
      name == "strtoull" || name == "strtoimax" || name == "strtoumax") {
    std::string text;
    if (!ReadString(address_space, cpu.ReadX(0), &text, error)) return false;
    char* end = nullptr;
    const int base = (name == "strtol" || name == "strtoll" ||
                      name == "strtoul" || name == "strtoull" ||
                      name == "strtoimax" || name == "strtoumax")
                         ? static_cast<int>(cpu.ReadX(2))
                         : 10;
    uint64_t value = 0;
    errno = 0;
    if (name == "strtoul" || name == "strtoumax") {
      value = name == "strtoul"
                  ? std::strtoul(text.c_str(), &end, base)
                  : std::strtoull(text.c_str(), &end, base);
    } else if (name == "strtoull") {
      value = std::strtoull(text.c_str(), &end, base);
    } else {
      const int64_t signed_value =
          name == "strtoll"
              ? std::strtoll(text.c_str(), &end, base)
              : (name == "strtoimax"
                     ? std::strtoll(text.c_str(), &end, base)
                     : std::strtol(text.c_str(), &end, base));
      value = static_cast<uint64_t>(signed_value);
    }
    if (name == "atoi") value = static_cast<uint32_t>(value);
    if (errno != 0) {
      SetGuestErrno(threads, current, address_space, errno);
    }
    if (name != "atoi" && name != "atol" && name != "atoll" &&
        cpu.ReadX(1) != 0) {
      address_space.WriteU64(
          cpu.ReadX(1),
          cpu.ReadX(0) + static_cast<uint64_t>(end - text.c_str()));
    }
    cpu.SetReturnValue(value);
    return true;
  }
  if (name == "abs" || name == "labs" || name == "llabs" ||
      name == "imaxabs") {
    const int64_t value = static_cast<int64_t>(cpu.ReadX(0));
    cpu.SetReturnValue(static_cast<uint64_t>(value < 0 ? -value : value));
    return true;
  }
  if (name == "isalnum" || name == "isalpha" || name == "isblank" ||
      name == "iscntrl" || name == "isdigit" || name == "isgraph" ||
      name == "islower" || name == "isprint" || name == "ispunct" ||
      name == "isspace" || name == "isupper" || name == "isxdigit") {
    if (name == "isalnum") {
      return HandleCtype(name, static_cast<int>(cpu.ReadX(0)), cpu,
                         [](int value) { return std::isalnum(value) != 0; });
    }
    if (name == "isalpha") {
      return HandleCtype(name, static_cast<int>(cpu.ReadX(0)), cpu,
                         [](int value) { return std::isalpha(value) != 0; });
    }
    if (name == "isblank") {
      return HandleCtype(name, static_cast<int>(cpu.ReadX(0)), cpu,
                         [](int value) { return std::isblank(value) != 0; });
    }
    if (name == "iscntrl") {
      return HandleCtype(name, static_cast<int>(cpu.ReadX(0)), cpu,
                         [](int value) { return std::iscntrl(value) != 0; });
    }
    if (name == "isdigit") {
      return HandleCtype(name, static_cast<int>(cpu.ReadX(0)), cpu,
                         [](int value) { return std::isdigit(value) != 0; });
    }
    if (name == "isgraph") {
      return HandleCtype(name, static_cast<int>(cpu.ReadX(0)), cpu,
                         [](int value) { return std::isgraph(value) != 0; });
    }
    if (name == "islower") {
      return HandleCtype(name, static_cast<int>(cpu.ReadX(0)), cpu,
                         [](int value) { return std::islower(value) != 0; });
    }
    if (name == "isprint") {
      return HandleCtype(name, static_cast<int>(cpu.ReadX(0)), cpu,
                         [](int value) { return std::isprint(value) != 0; });
    }
    if (name == "ispunct") {
      return HandleCtype(name, static_cast<int>(cpu.ReadX(0)), cpu,
                         [](int value) { return std::ispunct(value) != 0; });
    }
    if (name == "isspace") {
      return HandleCtype(name, static_cast<int>(cpu.ReadX(0)), cpu,
                         [](int value) { return std::isspace(value) != 0; });
    }
    if (name == "isupper") {
      return HandleCtype(name, static_cast<int>(cpu.ReadX(0)), cpu,
                         [](int value) { return std::isupper(value) != 0; });
    }
    return HandleCtype(name, static_cast<int>(cpu.ReadX(0)), cpu,
                       [](int value) { return std::isxdigit(value) != 0; });
  }
  if (name == "tolower" || name == "_tolower") {
    cpu.SetReturnValue(
        static_cast<uint64_t>(std::tolower(static_cast<int>(cpu.ReadX(0)))));
    return true;
  }
  if (name == "toupper") {
    cpu.SetReturnValue(
        static_cast<uint64_t>(std::toupper(static_cast<int>(cpu.ReadX(0)))));
    return true;
  }
  if (name == "toascii") {
    cpu.SetReturnValue(cpu.ReadX(0) & 0x7Fu);
    return true;
  }
  if (error != nullptr) *error = "nativevm: unsupported Guest string symbol";
  return false;
}

}  // namespace dexvm::nativevm
