#include <functional>
#include "runtime_lib/diag_log.h"
#include "memory/clean_page_reclaimer.h"
#include "nativevm/elf_image.h"
#if defined(__ANDROID__)
#include <android/log.h>
#endif

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cstring>
#include <limits>
#include <string_view>

namespace nestvm::nativevm {
namespace {

constexpr uint16_t kEtDyn = 3;
constexpr uint16_t kEmAarch64 = 183;
constexpr uint32_t kPtLoad = 1;
constexpr uint32_t kPtDynamic = 2;
constexpr uint32_t kPtTls = 7;
constexpr uint32_t kShtDynsym = 11;
constexpr uint32_t kShtGnuVerdef = 0x6ffffffd;
constexpr uint32_t kShtGnuVerneed = 0x6ffffffe;
constexpr uint32_t kShtGnuVersym = 0x6fffffff;

constexpr int64_t kDtNull = 0;
constexpr int64_t kDtNeeded = 1;
constexpr int64_t kDtHash = 4;
constexpr int64_t kDtGnuHash = 0x6ffffef5;
constexpr int64_t kDtStrtab = 5;
constexpr int64_t kDtVersym = 0x6ffffff0;
constexpr int64_t kDtVerdef = 0x6ffffffc;
constexpr int64_t kDtVerdefnum = 0x6ffffffd;
constexpr int64_t kDtVerneed = 0x6ffffffe;
constexpr int64_t kDtVerneednum = 0x6fffffff;
constexpr int64_t kDtSymtab = 6;
constexpr int64_t kDtStrsz = 10;
constexpr int64_t kDtSyment = 11;
constexpr int64_t kDtSoname = 14;
constexpr int64_t kDtRela = 7;
constexpr int64_t kDtRelaSz = 8;
constexpr int64_t kDtRelaEnt = 9;
constexpr int64_t kDtPltRel = 20;
constexpr int64_t kDtJmpRel = 23;
constexpr int64_t kDtPltRelSz = 2;
constexpr int64_t kDtInit = 12;
constexpr int64_t kDtFini = 13;
constexpr int64_t kDtInitArray = 25;
constexpr int64_t kDtFiniArray = 26;
constexpr int64_t kDtInitArraySz = 27;
constexpr int64_t kDtFiniArraySz = 28;
constexpr int64_t kDtRelrSz = 35;
constexpr int64_t kDtRelr = 36;
constexpr int64_t kDtRelrEnt = 37;
constexpr int64_t kDtAndroidRelr = 0x6fffe000;
constexpr int64_t kDtAndroidRelrSz = 0x6fffe001;
constexpr int64_t kDtAndroidRelrEnt = 0x6fffe003;
constexpr int64_t kDtAndroidRel = 0x6000000f;
constexpr int64_t kDtAndroidRelSz = 0x60000010;
constexpr int64_t kDtAndroidRela = 0x60000011;
constexpr int64_t kDtAndroidRelaSz = 0x60000012;

constexpr uint32_t kRAarch64Abs64 = 257;
constexpr uint32_t kRAarch64GlobDat = 1025;
constexpr uint32_t kRAarch64JumpSlot = 1026;
constexpr uint32_t kRAarch64Relative = 1027;
constexpr uint32_t kRAarch64TlsDtprel = 1028;
constexpr uint32_t kRAarch64TlsDtpmod = 1029;
constexpr uint32_t kRAarch64TlsTprel = 1030;
constexpr uint32_t kRAarch64TlsDesc = 1031;
constexpr uint32_t kRAarch64Irelative = 1032;
constexpr uint8_t kSttGnuIfunc = 10;

struct ProgramHeader {
  uint32_t type = 0;
  uint32_t flags = 0;
  uint64_t offset = 0;
  uint64_t vaddr = 0;
  uint64_t paddr = 0;
  uint64_t filesz = 0;
  uint64_t memsz = 0;
  uint64_t align = 0;
};

struct SectionHeader {
  uint32_t type = 0;
  uint64_t addr = 0;
  uint64_t offset = 0;
  uint64_t size = 0;
  uint32_t link = 0;
  uint64_t entsize = 0;
};

struct DynamicEntry {
  int64_t tag = 0;
  uint64_t value = 0;
};

struct SymbolEntry {
  uint32_t name_offset = 0;
  uint8_t info = 0;
  uint16_t section_index = 0;
  uint64_t value = 0;
  uint64_t size = 0;
};

struct VersionDefinition {
  uint16_t version = 0;
  uint16_t flags = 0;
  uint16_t index = 0;
  uint16_t count = 0;
  uint32_t hash = 0;
  uint32_t aux = 0;
  uint32_t next = 0;
};

struct VersionAux {
  uint32_t name = 0;
  uint32_t next = 0;
};

struct VersionNeed {
  uint16_t version = 0;
  uint16_t count = 0;
  uint32_t file = 0;
  uint32_t aux = 0;
  uint32_t next = 0;
};

struct VersionNeedAux {
  uint32_t hash = 0;
  uint16_t flags = 0;
  uint16_t other = 0;
  uint32_t name = 0;
  uint32_t next = 0;
};

template <typename T>
bool ReadObject(const std::vector<uint8_t> &data, size_t offset, T *out) {
  if (out == nullptr || offset > data.size() ||
      sizeof(T) > data.size() - offset) {
    return false;
  }
  std::memcpy(out, data.data() + offset, sizeof(T));
  return true;
}

uint64_t AlignDown(uint64_t value, uint64_t alignment) {
  return value & ~(alignment - 1);
}

uint64_t AlignUp(uint64_t value, uint64_t alignment) {
  const uint64_t mask = alignment - 1;
  if (value > std::numeric_limits<uint64_t>::max() - mask)
    return 0;
  return (value + mask) & ~mask;
}

bool IsPowerOfTwo(uint64_t value) {
  return value != 0 && (value & (value - 1)) == 0;
}

std::string ReadCString(const std::vector<uint8_t> &data, size_t start,
                        size_t limit) {
  if (start >= limit || limit > data.size())
    return {};
  size_t end = start;
  while (end < limit && data[end] != 0)
    ++end;
  return std::string(reinterpret_cast<const char *>(data.data() + start),
                     end - start);
}

struct ParsedElf {
  uint64_t image_min = std::numeric_limits<uint64_t>::max();
  uint64_t image_max = 0;
  uint64_t image_align = 0x1000;
  std::vector<ProgramHeader> programs;
  std::vector<SectionHeader> sections;
  size_t dynamic_file_offset = 0;
  GuestTlsSegment tls_segment;
};

bool VaddrToFileOffset(const ParsedElf &parsed,
                       const std::vector<uint8_t> &data, uint64_t address,
                       uint64_t size, uint64_t *file_offset) {
  if (file_offset == nullptr) return false;
  for (const ProgramHeader &header : parsed.programs) {
    if (header.type != kPtLoad || address < header.vaddr ||
        address - header.vaddr > header.filesz ||
        size > header.filesz - (address - header.vaddr)) {
      continue;
    }
    const uint64_t relative = address - header.vaddr;
    if (header.offset > data.size() ||
        relative > data.size() - header.offset ||
        size > data.size() - header.offset - relative) {
      return false;
    }
    *file_offset = header.offset + relative;
    return true;
  }
  return false;
}

ParsedElf ParseHeaders(const std::vector<uint8_t> &data, std::string *error) {
  ParsedElf parsed;
  if (data.size() < 64 ||
      std::memcmp(data.data(),
                  "\x7f"
                  "ELF",
                  4) != 0 ||
      data[4] != 2 || data[5] != 1 || data[6] != 1) {
    if (error != nullptr)
      *error = "nativevm: invalid ELF64 identity";
    return {};
  }
  uint16_t type = 0;
  uint16_t machine = 0;
  uint64_t program_offset = 0;
  uint64_t section_offset = 0;
  uint16_t program_entry_size = 0;
  uint16_t program_count = 0;
  uint16_t section_entry_size = 0;
  uint16_t section_count = 0;
  std::memcpy(&type, data.data() + 16, sizeof(type));
  std::memcpy(&machine, data.data() + 18, sizeof(machine));
  std::memcpy(&program_offset, data.data() + 32, sizeof(program_offset));
  std::memcpy(&section_offset, data.data() + 40, sizeof(section_offset));
  std::memcpy(&program_entry_size, data.data() + 54,
              sizeof(program_entry_size));
  std::memcpy(&program_count, data.data() + 56, sizeof(program_count));
  std::memcpy(&section_entry_size, data.data() + 58,
              sizeof(section_entry_size));
  std::memcpy(&section_count, data.data() + 60, sizeof(section_count));
  if (type != kEtDyn || machine != kEmAarch64) {
    if (error != nullptr)
      *error = "nativevm: ELF is not AArch64 ET_DYN";
    return {};
  }
  if (program_entry_size < 56 || program_offset > data.size() ||
      static_cast<uint64_t>(program_count) * program_entry_size >
          data.size() - program_offset) {
    if (error != nullptr)
      *error = "nativevm: invalid program header table";
    return {};
  }
  for (uint16_t i = 0; i < program_count; ++i) {
    const size_t offset = static_cast<size_t>(program_offset) +
                          static_cast<size_t>(i) * program_entry_size;
    ProgramHeader header;
    std::memcpy(&header.type, data.data() + offset, sizeof(header.type));
    std::memcpy(&header.flags, data.data() + offset + 4, sizeof(header.flags));
    std::memcpy(&header.offset, data.data() + offset + 8,
                sizeof(header.offset));
    std::memcpy(&header.vaddr, data.data() + offset + 16, sizeof(header.vaddr));
    std::memcpy(&header.paddr, data.data() + offset + 24, sizeof(header.paddr));
    std::memcpy(&header.filesz, data.data() + offset + 32,
                sizeof(header.filesz));
    std::memcpy(&header.memsz, data.data() + offset + 40, sizeof(header.memsz));
    std::memcpy(&header.align, data.data() + offset + 48, sizeof(header.align));
    if (header.type == kPtDynamic)
      parsed.dynamic_file_offset = header.offset;
    if (header.type == kPtTls) {
      if (header.filesz > header.memsz ||
          !IsPowerOfTwo(header.align == 0 ? 1 : header.align)) {
        if (error != nullptr)
          *error = "nativevm: invalid PT_TLS";
        return {};
      }
      parsed.tls_segment =
          GuestTlsSegment{header.vaddr, header.filesz, header.memsz,
                          header.align == 0 ? 1 : header.align};
    }
    if (header.type == kPtLoad) {
      if (header.filesz > header.memsz || header.offset > data.size() ||
          header.filesz > data.size() - header.offset ||
          header.vaddr > std::numeric_limits<uint64_t>::max() - header.memsz) {
        if (error != nullptr)
          *error = "nativevm: invalid PT_LOAD";
        return {};
      }
      if (!IsPowerOfTwo(header.align)) {
        if (error != nullptr)
          *error = "nativevm: invalid segment alignment";
        return {};
      }
      parsed.image_min = std::min(parsed.image_min, header.vaddr);
      parsed.image_max =
          std::max(parsed.image_max, header.vaddr + header.memsz);
      parsed.image_align = std::max(parsed.image_align, header.align);
    }
    parsed.programs.push_back(header);
  }
  if (parsed.image_min == std::numeric_limits<uint64_t>::max() ||
      parsed.image_max <= parsed.image_min) {
    if (error != nullptr)
      *error = "nativevm: ELF has no loadable image";
    return {};
  }
  if (section_offset != 0 && section_entry_size >= 64 && section_count != 0) {
    if (section_offset > data.size() ||
        static_cast<uint64_t>(section_count) * section_entry_size >
            data.size() - section_offset) {
      if (error != nullptr)
        *error = "nativevm: invalid section header table";
      return {};
    }
    for (uint16_t i = 0; i < section_count; ++i) {
      const size_t offset = static_cast<size_t>(section_offset) +
                            static_cast<size_t>(i) * section_entry_size;
      SectionHeader header;
      std::memcpy(&header.type, data.data() + offset + 4, sizeof(header.type));
      std::memcpy(&header.addr, data.data() + offset + 16, sizeof(header.addr));
      std::memcpy(&header.offset, data.data() + offset + 24,
                  sizeof(header.offset));
      std::memcpy(&header.size, data.data() + offset + 32, sizeof(header.size));
      std::memcpy(&header.link, data.data() + offset + 40, sizeof(header.link));
      std::memcpy(&header.entsize, data.data() + offset + 56,
                  sizeof(header.entsize));
      parsed.sections.push_back(header);
    }
  }
  // 只有"可用"的 SHT_DYNSYM（offset/size 在文件内、entsize 合法、link 指向
  // 可读字符串表）才阻止 PT_DYNAMIC 回落。Android 的 ELF loader 按程序头 +
  // PT_DYNAMIC 装载；加固/去节头产物的 section header 常是伪值（如 all-ones），
  // 若只看 type/link 会被伪 SHT_DYNSYM 骗过，进而报 missing .dynsym/.dynstr。
  auto section_readable = [&](const SectionHeader &section) {
    return section.offset <= data.size() &&
           section.size <= data.size() - section.offset;
  };
  bool has_dynamic_symbols = false;
  for (const SectionHeader &section : parsed.sections) {
    if (section.type == kShtDynsym && section.entsize >= 24 &&
        section_readable(section) && section.link < parsed.sections.size() &&
        section_readable(parsed.sections[section.link])) {
      has_dynamic_symbols = true;
      break;
    }
  }
  if (!has_dynamic_symbols && parsed.dynamic_file_offset != 0 &&
      parsed.dynamic_file_offset + 16 <= data.size()) {
    uint64_t strings_address = 0;
    uint64_t strings_size = 0;
    uint64_t symbols_address = 0;
    uint64_t symbol_entry_size = 24;
    uint64_t hash_address = 0;
    uint64_t gnu_hash_address = 0;
    uint64_t versym_address = 0;
    uint64_t verdef_address = 0;
    uint64_t verdef_count = 0;
    uint64_t verneed_address = 0;
    uint64_t verneed_count = 0;
    for (uint64_t offset = parsed.dynamic_file_offset;
         offset + 16 <= data.size(); offset += 16) {
      DynamicEntry entry;
      std::memcpy(&entry.tag, data.data() + static_cast<size_t>(offset),
                  sizeof(entry.tag));
      std::memcpy(&entry.value, data.data() + static_cast<size_t>(offset) + 8,
                  sizeof(entry.value));
      if (entry.tag == kDtNull) break;
      if (entry.tag == kDtStrtab) strings_address = entry.value;
      if (entry.tag == kDtStrsz) strings_size = entry.value;
      if (entry.tag == kDtSymtab) symbols_address = entry.value;
      if (entry.tag == kDtSyment) symbol_entry_size = entry.value;
      if (entry.tag == kDtHash) hash_address = entry.value;
      if (entry.tag == kDtGnuHash) gnu_hash_address = entry.value;
      if (entry.tag == kDtVersym) versym_address = entry.value;
      if (entry.tag == kDtVerdef) verdef_address = entry.value;
      if (entry.tag == kDtVerdefnum) verdef_count = entry.value;
      if (entry.tag == kDtVerneed) verneed_address = entry.value;
      if (entry.tag == kDtVerneednum) verneed_count = entry.value;
    }
    uint64_t strings_offset = 0;
    uint64_t symbols_offset = 0;
    uint64_t hash_offset = 0;
    uint64_t symbol_count = 0;
    if (hash_address != 0) {
      uint32_t hash_words[2] = {};
      if (VaddrToFileOffset(parsed, data, hash_address, sizeof(hash_words),
                            &hash_offset) &&
          ReadObject(data, static_cast<size_t>(hash_offset), &hash_words)) {
        symbol_count = hash_words[1];
      }
    } else if (gnu_hash_address != 0) {
      uint32_t gnu_header[4] = {};
      if (VaddrToFileOffset(parsed, data, gnu_hash_address,
                            sizeof(gnu_header), &hash_offset) &&
          ReadObject(data, static_cast<size_t>(hash_offset), &gnu_header) &&
          gnu_header[0] != 0 && gnu_header[2] != 0 &&
          gnu_header[0] <= (1u << 20) && gnu_header[2] <= (1u << 20)) {
        const uint64_t buckets_offset =
            hash_offset + sizeof(gnu_header) +
            static_cast<uint64_t>(gnu_header[2]) * sizeof(uint64_t);
        uint32_t maximum_bucket = 0;
        bool buckets_valid = true;
        for (uint32_t index = 0; index < gnu_header[0]; ++index) {
          uint32_t bucket = 0;
          if (!ReadObject(data,
                          static_cast<size_t>(buckets_offset +
                                              static_cast<uint64_t>(index) * 4),
                          &bucket)) {
            buckets_valid = false;
            break;
          }
          maximum_bucket = std::max(maximum_bucket, bucket);
        }
        if (buckets_valid) {
          symbol_count = std::max<uint64_t>(maximum_bucket, gnu_header[1]);
          if (maximum_bucket >= gnu_header[1]) {
            uint32_t chain_index = maximum_bucket - gnu_header[1];
            for (;;) {
              uint32_t chain = 0;
              const uint64_t chain_offset =
                  buckets_offset +
                  static_cast<uint64_t>(gnu_header[0]) * 4 +
                  static_cast<uint64_t>(chain_index) * 4;
              if (!ReadObject(data, static_cast<size_t>(chain_offset), &chain)) {
                symbol_count = 0;
                break;
              }
              ++symbol_count;
              if ((chain & 1u) != 0 || symbol_count > (1u << 24)) break;
              ++chain_index;
            }
          }
        }
      }
    }
    const bool dynamic_table_valid =
        strings_address != 0 && strings_size != 0 && symbols_address != 0 &&
        symbol_entry_size >= 24 && symbol_entry_size <= 1024 &&
        symbol_count != 0 && symbol_count <= (1u << 24) &&
        symbol_count <= std::numeric_limits<uint64_t>::max() /
                            symbol_entry_size &&
        VaddrToFileOffset(parsed, data, strings_address, strings_size,
                          &strings_offset) &&
        VaddrToFileOffset(parsed, data, symbols_address,
                          symbol_count * symbol_entry_size, &symbols_offset);
    if (dynamic_table_valid) {
      SectionHeader strings;
      strings.addr = strings_address;
      strings.offset = strings_offset;
      strings.size = strings_size;
      parsed.sections.push_back(strings);
      const uint32_t strings_index =
          static_cast<uint32_t>(parsed.sections.size() - 1);
      SectionHeader symbols;
      symbols.type = kShtDynsym;
      symbols.addr = symbols_address;
      symbols.offset = symbols_offset;
      symbols.size = symbol_count * symbol_entry_size;
      symbols.link = strings_index;
      symbols.entsize = symbol_entry_size;
      parsed.sections.push_back(symbols);
      const uint32_t symbols_index =
          static_cast<uint32_t>(parsed.sections.size() - 1);
      // PT_DYNAMIC 里的 GNU 符号版本信息（DT_VERSYM / DT_VERDEF /
      // DT_VERNEED）同样合成节视图，供后续版本化符号解析使用。
      auto vaddr_remaining = [&](uint64_t address, uint64_t *out_offset,
                                 uint64_t *out_size) {
        for (const ProgramHeader &header : parsed.programs) {
          if (header.type != kPtLoad || address < header.vaddr ||
              address - header.vaddr >= header.filesz) {
            continue;
          }
          const uint64_t relative = address - header.vaddr;
          if (header.offset > data.size() ||
              relative > data.size() - header.offset ||
              header.filesz - relative > data.size() - header.offset - relative) {
            return false;
          }
          *out_offset = header.offset + relative;
          *out_size = header.filesz - relative;
          return true;
        }
        return false;
      };
      if (versym_address != 0) {
        uint64_t versym_offset = 0;
        if (VaddrToFileOffset(parsed, data, versym_address,
                              symbol_count * sizeof(uint16_t),
                              &versym_offset)) {
          SectionHeader versym;
          versym.type = kShtGnuVersym;
          versym.offset = versym_offset;
          versym.size = symbol_count * sizeof(uint16_t);
          versym.link = static_cast<uint32_t>(symbols_index);
          parsed.sections.push_back(versym);
        }
      }
      if (verdef_address != 0 && verdef_count != 0) {
        uint64_t verdef_offset = 0, verdef_size = 0;
        if (vaddr_remaining(verdef_address, &verdef_offset, &verdef_size)) {
          SectionHeader verdef;
          verdef.type = kShtGnuVerdef;
          verdef.offset = verdef_offset;
          verdef.size = std::min<uint64_t>(verdef_size, 4u << 20);
          verdef.link = strings_index;
          parsed.sections.push_back(verdef);
        }
      }
      if (verneed_address != 0 && verneed_count != 0) {
        uint64_t verneed_offset = 0, verneed_size = 0;
        if (vaddr_remaining(verneed_address, &verneed_offset, &verneed_size)) {
          SectionHeader verneed;
          verneed.type = kShtGnuVerneed;
          verneed.offset = verneed_offset;
          verneed.size = std::min<uint64_t>(verneed_size, 4u << 20);
          verneed.link = strings_index;
          parsed.sections.push_back(verneed);
        }
      }
    }
  }
  return parsed;
}

} // namespace

bool ElfImage::ReadDependencies(const std::vector<uint8_t> &bytes,
                                std::vector<std::string> *dependencies,
                                std::string *error) {
  if (dependencies == nullptr) {
    if (error != nullptr) *error = "nativevm: null dependency output";
    return false;
  }
  dependencies->clear();
  ParsedElf parsed = ParseHeaders(bytes, error);
  if (parsed.image_max == 0 || parsed.dynamic_file_offset == 0) return false;
  const SectionHeader *dynamic_strings = nullptr;
  for (const SectionHeader &section : parsed.sections) {
    if (section.type != kShtDynsym || section.link >= parsed.sections.size()) {
      continue;
    }
    dynamic_strings = &parsed.sections[section.link];
    break;
  }
  if (dynamic_strings == nullptr) {
    if (error != nullptr) *error = "nativevm: ELF has no dynamic string table";
    return false;
  }
  for (uint64_t offset = parsed.dynamic_file_offset;
       offset + 16 <= bytes.size(); offset += 16) {
    DynamicEntry entry{};
    std::memcpy(&entry.tag, bytes.data() + static_cast<size_t>(offset),
                sizeof(entry.tag));
    std::memcpy(&entry.value, bytes.data() + static_cast<size_t>(offset) + 8,
                sizeof(entry.value));
    if (entry.tag == kDtNull) return true;
    if (entry.tag != kDtNeeded) continue;
    std::string needed = ReadCString(
        bytes, static_cast<size_t>(dynamic_strings->offset + entry.value),
        static_cast<size_t>(dynamic_strings->offset + dynamic_strings->size));
    if (needed.empty()) {
      if (error != nullptr) *error = "nativevm: empty DT_NEEDED entry";
      return false;
    }
    dependencies->push_back(std::move(needed));
  }
  if (error != nullptr) *error = "nativevm: unterminated dynamic table";
  return false;
}

const std::map<std::string, std::string>& ElfImage::versioned_symbols() const {
  if (!versioned_symbols_ready_) {
    versioned_symbols_.clear();
    size_t pos = 0;
    while (pos < versioned_symbols_blob_.size()) {
      const unsigned char kind =
          static_cast<unsigned char>(versioned_symbols_blob_[pos++]);
      const size_t sep = versioned_symbols_blob_.find('\x1f', pos);
      if (sep == std::string::npos) break;
      const size_t end = versioned_symbols_blob_.find('\x1e', sep + 1);
      if (end == std::string::npos) break;
      std::string name = versioned_symbols_blob_.substr(pos, sep - pos);
      std::string version =
          versioned_symbols_blob_.substr(sep + 1, end - sep - 1);
      std::string key = std::move(name);
      key += kind == 1 ? "@" : "@@";
      key += version;
      versioned_symbols_[std::move(key)] = std::move(version);
      pos = end + 1;
    }
    versioned_symbols_ready_ = true;
  }
  return versioned_symbols_;
}

std::unique_ptr<ElfImage>
ElfImage::Load(GuestAddressSpace &address_space,
               const std::vector<uint8_t> &bytes, const std::string &guest_path,
               const std::map<std::string, uint64_t, std::less<>> &external_symbols,
               uint32_t generation, std::string *error,
               const std::set<std::string> &external_ifunc_symbols,
               TlsOffsetAllocator tls_offset_allocator,
               bool allow_unresolved_symbols,
               const std::string *host_image_path) {
  ExternalSymbolResolver resolver =
      [&external_symbols, &external_ifunc_symbols](
          std::string_view name, uint64_t *address, bool *is_ifunc) {
        auto it = external_symbols.find(name);
        if (it == external_symbols.end()) return false;
        *address = it->second;
        if (is_ifunc != nullptr) {
          *is_ifunc =
              !external_ifunc_symbols.empty() &&
              external_ifunc_symbols.find(std::string(name)) !=
                  external_ifunc_symbols.end();
        }
        return true;
      };
  return LoadWithResolver(address_space, bytes, guest_path,
                          std::move(resolver), generation, error,
                          std::move(tls_offset_allocator),
                          allow_unresolved_symbols, host_image_path);
}

std::unique_ptr<ElfImage>
ElfImage::LoadWithResolver(GuestAddressSpace &address_space,
                           const std::vector<uint8_t> &bytes,
                           const std::string &guest_path,
                           ExternalSymbolResolver resolver,
                           uint32_t generation, std::string *error,
                           TlsOffsetAllocator tls_offset_allocator,
                           bool allow_unresolved_symbols,
                           const std::string *host_image_path) {
  if (generation == 0) {
    if (error != nullptr)
      *error = "nativevm: module generation is zero";
    return nullptr;
  }
  ParsedElf parsed = ParseHeaders(bytes, error);
  if (parsed.image_max == 0)
    return nullptr;
  const uint64_t page_size = static_cast<uint64_t>(::sysconf(_SC_PAGESIZE));
  const uint64_t alignment = std::max<uint64_t>(
      page_size, std::max<uint64_t>(0x1000, parsed.image_align));
  const uint64_t image_start = AlignDown(parsed.image_min, alignment);
  const uint64_t image_end = AlignUp(parsed.image_max, alignment);
  if (image_end <= image_start ||
      image_end - image_start > std::numeric_limits<size_t>::max()) {
    if (error != nullptr)
      *error = "nativevm: invalid image span";
    return nullptr;
  }
  void *mapping = address_space.Reserve(
      static_cast<size_t>(image_end - image_start), PROT_READ | PROT_WRITE,
      guest_path, error, GuestMemoryKind::kModuleImage, generation,
      static_cast<size_t>(page_size));
  if (mapping == nullptr)
    return nullptr;

  auto image = std::unique_ptr<ElfImage>(new ElfImage());
  image->guest_path_ = guest_path;
  image->base_ = reinterpret_cast<uintptr_t>(mapping);
  image->load_bias_ = image->base_ - static_cast<uintptr_t>(image_start);
  image->mapped_size_ = static_cast<size_t>(image_end - image_start);
  image->generation_ = generation;
  if (parsed.tls_segment.memsz != 0) {
    if (!tls_offset_allocator) {
      if (error != nullptr)
        *error = "nativevm: missing TLS offset allocator";
      return nullptr;
    }
    image->tls_segment_ = parsed.tls_segment;
    image->tls_offset_ = tls_offset_allocator(parsed.tls_segment.memsz,
                                              parsed.tls_segment.align);
    if (image->tls_offset_ == 0) {
      if (error != nullptr)
        *error = "nativevm: Guest TLS space exhausted";
      return nullptr;
    }
  }

  // 延迟文件映射：guest 库镜像的 PT_LOAD 文件部分优先直接 MAP_PRIVATE 到宿主
  // 真实 ELF 文件上。旧实现把整库（包括绝大多数从未被解释/JIT 读取的代码页）
  // 用 Write 整段拷进匿名 RW 区，smaps 里每个大库都是整份 Pss_Dirty：例如
  // 多个大型原生库单库镜像可达 9~33MB。
  // 改成文件映射后只有真正读到的页才缺页常驻，且未写页是干净可回收的文件页；
  // 重定位/初始化写入走内核写时 COW。任何条件不满足的段保持原有拷贝语义。
  int lazy_fd = -1;
  if (host_image_path != nullptr && !host_image_path->empty()) {
    lazy_fd = ::open(host_image_path->c_str(), O_RDONLY | O_CLOEXEC);
    if (lazy_fd >= 0) {
      struct stat st {};
      if (::fstat(lazy_fd, &st) != 0 || st.st_size < 0 ||
          static_cast<uint64_t>(st.st_size) !=
              static_cast<uint64_t>(bytes.size())) {
        ::close(lazy_fd);
        lazy_fd = -1;
      }
    }
  }
  struct LazyRange {
    uintptr_t begin = 0;
    uintptr_t end = 0;
  };
  std::vector<LazyRange> lazy_ranges;
  size_t lazy_bytes = 0;
  for (const ProgramHeader &header : parsed.programs) {
    image->program_headers_.push_back(GuestProgramHeader{
        header.type, header.flags, header.offset, header.vaddr, header.paddr,
        header.filesz, header.memsz, header.align});
    if (header.type != kPtLoad)
      continue;
    uintptr_t target = image->load_bias_ + static_cast<uintptr_t>(header.vaddr);
    bool lazily_mapped = false;
    if (header.filesz != 0 && lazy_fd >= 0 &&
        header.offset % page_size == 0 && target % page_size == 0 &&
        header.offset <= bytes.size() &&
        header.filesz <= bytes.size() - header.offset) {
      const uint64_t map_len = AlignUp(static_cast<uint64_t>(header.filesz),
                                       page_size);
      const uintptr_t span_end = image->base_ + image->mapped_size_;
      bool overlap = false;
      for (const LazyRange &range : lazy_ranges) {
        if (target < range.end && range.begin < target + map_len) overlap = true;
      }
      if (!overlap && target >= image->base_ &&
          target <= span_end && map_len <= span_end - target) {
        void *got = ::mmap(reinterpret_cast<void *>(target),
                           static_cast<size_t>(map_len),
                           PROT_READ | PROT_WRITE,
                           MAP_PRIVATE | MAP_FIXED, lazy_fd,
                           static_cast<off_t>(header.offset));
        if (got == reinterpret_cast<void *>(target)) {
          // 关掉文件映射的预读/fault-around：默认 16 页 fault-around + 文件
          // readahead 会把稀疏访问放大成整库常驻（实测不关时 32MB 的
          // 单个大库会全部缺页进来）。MADV_RANDOM 后只有真正被读的页常驻。
          ::madvise(reinterpret_cast<void *>(target),
                    static_cast<size_t>(map_len), MADV_RANDOM);
          lazily_mapped = true;
          lazy_ranges.push_back(
              LazyRange{target, target + static_cast<uintptr_t>(map_len)});
          lazy_bytes += static_cast<size_t>(map_len);
          // Linux 只在文件 EOF 处把页内剩余字节清零；PT_LOAD 的 filesz 可以结束
          // 在页中间且后面还有文件内容（节头等），文件映射会把这些字节带进来，
          // 而旧 memcpy 语义里 filesz 之后到页尾是 0。这里显式清零页内尾巴，
          // 与 ELF 装载语义一致（只触碰这一个尾页）。
          const uint64_t tail = map_len - header.filesz;
          if (tail != 0) {
            std::memset(reinterpret_cast<void *>(target + header.filesz), 0,
                        static_cast<size_t>(tail));
          }
          // 登记为空闲可回收镜像段：guest 静默期由维护 STW 内核对 smaps 后
          // 把仍与磁盘一致的干净页 MADV_DONTNEED（每段至多保留清零尾页 1 页）。
          nestvm::memory::RegisterReclaimableModuleImage(
              reinterpret_cast<const void *>(target),
              static_cast<size_t>(map_len), host_image_path->c_str(),
              static_cast<long long>(header.offset), tail != 0);
        }
      }
    }
    if (header.filesz != 0 && !lazily_mapped &&
        !address_space.Write(target, bytes.data() + header.offset,
                             static_cast<size_t>(header.filesz))) {
      if (error != nullptr)
        *error = "nativevm: failed to copy PT_LOAD";
      return nullptr;
    }
  }
  if (lazy_fd >= 0) ::close(lazy_fd);
#if defined(__ANDROID__)
  if (lazy_bytes >= (4u << 20)) {
    __android_log_print(
        ANDROID_LOG_INFO, "NestVmModuleLazy",
        "guest=%s lazy_mb=%.1f image_mb=%.1f segs=%zu base=0x%llx", guest_path.c_str(),
        static_cast<double>(lazy_bytes) / 1048576.0,
        static_cast<double>(image->mapped_size_) / 1048576.0,
        lazy_ranges.size(), static_cast<unsigned long long>(image->base()));
  }
#endif
#if defined(__ANDROID__)
  __android_log_print(ANDROID_LOG_INFO, "NestVmModuleMap",
                      "guest=%s base=0x%llx image_mb=%.2f", guest_path.c_str(),
                      static_cast<unsigned long long>(image->base()),
                      static_cast<double>(image->mapped_size_) / 1048576.0);
#endif

#if defined(__ANDROID__)
  if (guest_path.find("libnesec") != std::string::npos) {
    uint64_t probe = 0;
    address_space.Read(image->base() + 0xc65d0, &probe, 8);
    __android_log_print(ANDROID_LOG_INFO, "NestVmModule",
                        "probe0 @map=0x%llx", (unsigned long long)probe);
  }
#endif
  std::vector<SymbolEntry> symbols;
  bool dynsym_found = false;
  size_t dynstr_offset = 0;
  size_t dynstr_size = 0;
  for (const SectionHeader &section : parsed.sections) {
    if (section.type != kShtDynsym || section.entsize < 24 ||
        section.offset > bytes.size() ||
        section.size > bytes.size() - section.offset ||
        section.link >= parsed.sections.size()) {
      continue;
    }
    const SectionHeader &string_section = parsed.sections[section.link];
    if (string_section.offset > bytes.size() ||
        string_section.size > bytes.size() - string_section.offset) {
      break;
    }
    dynsym_found = true;
    dynstr_offset = static_cast<size_t>(string_section.offset);
    dynstr_size = static_cast<size_t>(string_section.size);
    const size_t count = static_cast<size_t>(section.size / section.entsize);
    for (size_t i = 0; i < count; ++i) {
      const size_t offset =
          static_cast<size_t>(section.offset) + i * section.entsize;
      SymbolEntry symbol;
      std::memcpy(&symbol.name_offset, bytes.data() + offset,
                  sizeof(symbol.name_offset));
      std::memcpy(&symbol.info, bytes.data() + offset + 4, sizeof(symbol.info));
      std::memcpy(&symbol.section_index, bytes.data() + offset + 6,
                  sizeof(symbol.section_index));
      std::memcpy(&symbol.value, bytes.data() + offset + 8,
                  sizeof(symbol.value));
      std::memcpy(&symbol.size, bytes.data() + offset + 16,
                  sizeof(symbol.size));
      symbols.push_back(symbol);
    }
    auto resolve_symbol_name = [&](uint32_t name_offset) {
      const size_t string_start = static_cast<size_t>(string_section.offset);
      return ReadCString(
          bytes, string_start + name_offset,
          static_cast<size_t>(string_section.offset + string_section.size));
    };
    image->dynsym_addr_ = section.addr;
    image->dynsym_size_ = section.size;
    image->dynsym_entsize_ = section.entsize;
    image->dynstr_addr_ = string_section.addr;
    image->dynstr_size_ = string_section.size;
    image->symbols_.reserve(symbols.size());
    for (size_t i = 0; i < symbols.size(); ++i) {
      std::string name = resolve_symbol_name(symbols[i].name_offset);
      if (name.empty() || symbols[i].section_index == 0 ||
          symbols[i].value == 0)
        continue;
      GuestSymbol guest_symbol;
      guest_symbol.module = GuestModuleId{image->generation_};
      guest_symbol.address =
          image->load_bias_ + static_cast<uintptr_t>(symbols[i].value);
      guest_symbol.size = symbols[i].size;
      guest_symbol.is_ifunc = (symbols[i].info & 0xFu) == kSttGnuIfunc;
      image->symbols_.emplace(std::move(name), std::move(guest_symbol));
    }
    break;
  }
  if (symbols.empty() || !dynsym_found) {
    if (error != nullptr)
      *error = "nativevm: missing .dynsym/.dynstr";
    return nullptr;
  }

  auto symbol_name_view = [&](uint32_t symbol_index) -> std::string_view {
    if (symbol_index >= symbols.size() || dynstr_size == 0 ||
        symbols[symbol_index].name_offset >= dynstr_size) {
      return {};
    }
    const size_t start =
        dynstr_offset + static_cast<size_t>(symbols[symbol_index].name_offset);
    const size_t limit = dynstr_offset + dynstr_size;
    if (start >= bytes.size() || limit > bytes.size() || start >= limit) {
      return {};
    }
    const char* begin = reinterpret_cast<const char*>(bytes.data() + start);
    const size_t max_length = limit - start;
    const void* nul = std::memchr(begin, '\0', max_length);
    const size_t length =
        nul == nullptr ? max_length
                       : static_cast<size_t>(static_cast<const char*>(nul) -
                                             begin);
    return std::string_view(begin, length);
  };

  std::map<uint16_t, std::string> version_names;
  for (const SectionHeader &section : parsed.sections) {
    if (section.type != kShtGnuVerdef && section.type != kShtGnuVerneed) {
      continue;
    }
    if (section.link >= parsed.sections.size())
      continue;
    const SectionHeader &strings = parsed.sections[section.link];
    if (strings.offset > bytes.size() ||
        strings.size > bytes.size() - strings.offset ||
        section.offset > bytes.size() ||
        section.size > bytes.size() - section.offset) {
      continue;
    }
    uint64_t relative = 0;
    for (size_t count = 0; count < 4096 && relative + 16 <= section.size;
         ++count) {
      const size_t entry = static_cast<size_t>(section.offset + relative);
      if (section.type == kShtGnuVerdef) {
        VersionDefinition definition;
        std::memcpy(&definition, bytes.data() + entry, sizeof(definition));
        if (definition.version != 1 || definition.aux == 0 ||
            definition.aux + sizeof(VersionAux) > section.size) {
          break;
        }
        VersionAux aux;
        std::memcpy(&aux, bytes.data() + entry + definition.aux, sizeof(aux));
        version_names[definition.index] =
            ReadCString(bytes, static_cast<size_t>(strings.offset) + aux.name,
                        static_cast<size_t>(strings.offset + strings.size));
        if (definition.next == 0)
          break;
        relative += definition.next;
      } else {
        VersionNeed need;
        std::memcpy(&need, bytes.data() + entry, sizeof(need));
        if (need.version != 1 || need.aux == 0 ||
            need.aux + sizeof(VersionNeedAux) > section.size) {
          break;
        }
        uint32_t aux_relative = need.aux;
        for (uint16_t aux_index = 0;
             aux_index < need.count && aux_relative + 16 <= section.size;
             ++aux_index) {
          VersionNeedAux aux;
          std::memcpy(&aux, bytes.data() + entry + aux_relative, sizeof(aux));
          version_names[aux.other & 0x7fffu] =
              ReadCString(bytes, static_cast<size_t>(strings.offset) + aux.name,
                          static_cast<size_t>(strings.offset + strings.size));
          if (aux.next == 0)
            break;
          aux_relative += aux.next;
        }
        if (need.next == 0)
          break;
        relative += need.next;
      }
    }
  }
  const SectionHeader *version_symbols = nullptr;
  for (const SectionHeader &section : parsed.sections) {
    if (section.type == kShtGnuVersym) {
      version_symbols = &section;
      break;
    }
  }
  auto symbol_version = [&](uint32_t symbol_index)
      -> std::pair<std::string_view, bool> {
    if (version_symbols == nullptr ||
        symbol_index >= version_symbols->size / sizeof(uint16_t) ||
        version_symbols->offset + symbol_index * sizeof(uint16_t) + 2 >
            bytes.size()) {
      return {};
    }
    uint16_t value = 0;
    std::memcpy(&value,
                bytes.data() + version_symbols->offset +
                    symbol_index * sizeof(uint16_t),
                sizeof(value));
    auto name = version_names.find(value & 0x7fffu);
    return {name == version_names.end() ? std::string_view()
                                        : std::string_view(name->second),
            (value & 0x8000u) != 0};
  };
  for (uint32_t index = 0; index < symbols.size(); ++index) {
    const auto [version, hidden] = symbol_version(index);
    if (version.empty())
      continue;
    const std::string_view name_view = symbol_name_view(index);
    if (!name_view.empty()) {
      image->versioned_symbols_blob_.push_back(hidden ? 1 : 2);
      image->versioned_symbols_blob_.append(name_view);
      image->versioned_symbols_blob_.push_back('\x1f');
      image->versioned_symbols_blob_.append(version);
      image->versioned_symbols_blob_.push_back('\x1e');
    }
    auto symbol = image->symbols_.find(name_view);
    if (symbol == image->symbols_.end())
      continue;
    GuestSymbol aliased = symbol->second;
    std::string alias_name(name_view);
    alias_name += hidden ? "@" : "@@";
    alias_name += version;
    image->symbols_.emplace(std::move(alias_name), std::move(aliased));
  }

  uint64_t rela = 0;
  uint64_t rela_size = 0;
  uint64_t rela_entry_size = 24;
  uint64_t jmprel = 0;
  uint64_t jmprel_size = 0;
  uint64_t plt_rel = kDtRela;
  uint64_t relr = 0;
  uint64_t relr_size = 0;
  uint64_t relr_entry_size = 8;
  uint64_t android_rel = 0;
  uint64_t android_rel_size = 0;
  uint64_t android_rela = 0;
  uint64_t android_rela_size = 0;
  uint64_t init = 0;
  uint64_t init_array = 0;
  uint64_t init_array_size = 0;
  uint64_t fini_array = 0;
  uint64_t fini_array_size = 0;
  uint64_t fini = 0;
  for (uint64_t offset = parsed.dynamic_file_offset;
       offset + 16 <= bytes.size(); offset += 16) {
    DynamicEntry entry;
    std::memcpy(&entry.tag, bytes.data() + static_cast<size_t>(offset),
                sizeof(entry.tag));
    std::memcpy(&entry.value, bytes.data() + static_cast<size_t>(offset) + 8,
                sizeof(entry.value));
    if (entry.tag == kDtNull)
      break;
    switch (entry.tag) {
    case kDtNeeded: {
      // DT_NEEDED values are dynstr offsets. Resolve through the first dynstr.
      for (const SectionHeader &section : parsed.sections) {
        if (section.type != kShtDynsym ||
            section.link >= parsed.sections.size())
          continue;
        const SectionHeader &strings = parsed.sections[section.link];
        std::string needed = ReadCString(
            bytes, static_cast<size_t>(strings.offset + entry.value),
            static_cast<size_t>(strings.offset + strings.size));
        if (!needed.empty())
          image->needed_.push_back(std::move(needed));
        break;
      }
      break;
    }
    case kDtSoname: {
      for (const SectionHeader &section : parsed.sections) {
        if (section.type != kShtDynsym ||
            section.link >= parsed.sections.size()) {
          continue;
        }
        const SectionHeader &strings = parsed.sections[section.link];
        image->soname_ = ReadCString(
            bytes, static_cast<size_t>(strings.offset + entry.value),
            static_cast<size_t>(strings.offset + strings.size));
        break;
      }
      break;
    }
    case kDtRela:
      rela = entry.value;
      break;
    case kDtRelaSz:
      rela_size = entry.value;
      break;
    case kDtRelaEnt:
      rela_entry_size = entry.value;
      break;
    case kDtPltRel:
      plt_rel = entry.value;
      break;
    case kDtJmpRel:
      jmprel = entry.value;
      break;
    case kDtPltRelSz:
      jmprel_size = entry.value;
      break;
    case kDtInit:
      init = entry.value;
      break;
    case kDtInitArray:
      init_array = entry.value;
      break;
    case kDtInitArraySz:
      init_array_size = entry.value;
      break;
    case kDtFiniArray:
      fini_array = entry.value;
      break;
    case kDtFiniArraySz:
      fini_array_size = entry.value;
      break;
    case kDtFini:
      fini = entry.value;
      break;
    case kDtRelr:
    case kDtAndroidRelr:
      relr = entry.value;
      break;
    case kDtRelrSz:
    case kDtAndroidRelrSz:
      relr_size = entry.value;
      break;
    case kDtRelrEnt:
    case kDtAndroidRelrEnt:
      relr_entry_size = entry.value;
      break;
    case kDtAndroidRel:
      android_rel = entry.value;
      break;
    case kDtAndroidRelSz:
      android_rel_size = entry.value;
      break;
    case kDtAndroidRela:
      android_rela = entry.value;
      break;
    case kDtAndroidRelaSz:
      android_rela_size = entry.value;
      break;
    default:
      break;
    }
  }
  if (parsed.dynamic_file_offset == 0 ||
      parsed.dynamic_file_offset >= bytes.size()) {
    if (error != nullptr)
      *error = "nativevm: missing PT_DYNAMIC";
    return nullptr;
  }
  if (rela_entry_size != 24 || plt_rel != kDtRela) {
    if (error != nullptr)
      *error = "nativevm: only ELF RELA relocations are supported";
    return nullptr;
  }

  std::string versioned_lookup_scratch;
  auto apply_one_relocation = [&](uint64_t relocation_offset, uint64_t info,
                                  int64_t addend, bool implicit_addend) {
    const uintptr_t target = image->load_bias_ + relocation_offset;
    if (implicit_addend) {
      uint64_t current = 0;
      if (!address_space.ReadU64(target, &current)) {
        if (error != nullptr)
          *error = "nativevm: relocation target read fault";
        return false;
      }
      addend = static_cast<int64_t>(current);
    }
    const uint32_t type = static_cast<uint32_t>(info & 0xffffffffu);
    const uint32_t symbol_index = static_cast<uint32_t>(info >> 32);
    uint64_t value = 0;
    if (type == kRAarch64Relative) {
      value = image->load_bias_ + static_cast<uint64_t>(addend);
    } else if (type == kRAarch64Irelative) {
      image->ifunc_relocations_.push_back(GuestIfuncRelocation{
          target, image->load_bias_ + static_cast<uint64_t>(addend)});
      return true;
    } else if (type == kRAarch64TlsDtpmod || type == kRAarch64TlsDtprel ||
               type == kRAarch64TlsTprel) {
      if (image->tls_segment_.memsz == 0 || symbol_index >= symbols.size()) {
        if (error != nullptr)
          *error = "nativevm: invalid TLS relocation";
        return false;
      }
      if (type == kRAarch64TlsDtpmod) {
        value = image->generation_;
      } else {
        const uint64_t symbol_offset =
            symbol_index == 0
                ? 0
                : static_cast<uint64_t>(
                      static_cast<int64_t>(symbols[symbol_index].value) -
                      static_cast<int64_t>(image->tls_segment_.vaddr));
        value = (type == kRAarch64TlsTprel ? image->tls_offset_ : 0) +
                symbol_offset + static_cast<uint64_t>(addend);
      }
    } else if (type == kRAarch64TlsDesc) {
      if (image->tls_segment_.memsz == 0) {
        if (error != nullptr)
          *error = "nativevm: invalid TLSDESC relocation";
        return false;
      }
      uint64_t symbol_offset = static_cast<uint64_t>(addend);
      if (symbol_index != 0) {
        if (symbol_index >= symbols.size()) {
          if (error != nullptr)
            *error = "nativevm: invalid TLSDESC symbol";
          return false;
        }
        symbol_offset += static_cast<uint64_t>(
            static_cast<int64_t>(symbols[symbol_index].value) -
            static_cast<int64_t>(image->tls_segment_.vaddr));
      }
      image->tlsdesc_relocations_.push_back(
          GuestTlsdescRelocation{target, image->generation_, symbol_offset});
      return true;
    } else if (type == kRAarch64Abs64 || type == kRAarch64GlobDat ||
               type == kRAarch64JumpSlot) {
      if (symbol_index >= symbols.size()) {
        if (error != nullptr) {
          *error = "nativevm: relocation symbol out of range";
        }
        return false;
      }
      const std::string_view name = symbol_name_view(symbol_index);
      const bool symbol_is_ifunc =
          (symbols[symbol_index].info & 0xFu) == kSttGnuIfunc;
      const auto [version, hidden] = symbol_version(symbol_index);
      auto defined = image->symbols_.find(name);
      if (defined != image->symbols_.end()) {
        if (symbol_is_ifunc) {
          image->ifunc_relocations_.push_back(GuestIfuncRelocation{
              target, defined->second.address + static_cast<uint64_t>(addend)});
          return true;
        }
        value = defined->second.address + static_cast<uint64_t>(addend);
      } else {
        uint64_t resolved_address = 0;
        bool resolved_ifunc = false;
        bool found = false;
        if (!version.empty() && resolver) {
          versioned_lookup_scratch.assign(name);
          versioned_lookup_scratch += hidden ? "@" : "@@";
          versioned_lookup_scratch += version;
          found = resolver(versioned_lookup_scratch, &resolved_address,
                           &resolved_ifunc);
        }
        if (!found && resolver) {
          found = resolver(name, &resolved_address, &resolved_ifunc);
        }
        if (!found) {
          const bool weak_undefined =
              ((symbols[symbol_index].info >> 4) & 0xFu) == 2 &&
              symbols[symbol_index].section_index == 0;
          if (!weak_undefined) {
            if (allow_unresolved_symbols && !symbol_is_ifunc) {
              image->pending_relocations_.push_back(PendingRelocation{
                  target, std::string(name), std::string(version), addend,
                  hidden});
              value = 0;
              if (!address_space.WriteU64(target, value)) {
                if (error != nullptr) {
                  *error = "nativevm: relocation target outside image";
                }
                return false;
              }
              return true;
            }
            if (error != nullptr)
              *error = "nativevm: unresolved symbol " + std::string(name);
            return false;
          }
          value = static_cast<uint64_t>(addend);
        } else {
          if (symbol_is_ifunc || resolved_ifunc) {
            image->ifunc_relocations_.push_back(GuestIfuncRelocation{
                target, resolved_address + static_cast<uint64_t>(addend)});
            image->external_symbol_count_++;
            return true;
          }
          value = resolved_address + static_cast<uint64_t>(addend);
          image->external_symbol_count_++;
        }
      }
    } else {
      if (error != nullptr) {
        *error =
            "nativevm: unsupported relocation type " + std::to_string(type);
      }
      return false;
    }
    if (!address_space.WriteU64(target, value)) {
      if (error != nullptr)
        *error = "nativevm: relocation target outside image";
      return false;
    }
    return true;
  };

  auto apply_relocations = [&](uint64_t table, uint64_t table_size) -> bool {
    if (table == 0 || table_size == 0)
      return true;
    if (table_size % 24 != 0) {
      if (error != nullptr)
        *error = "nativevm: invalid RELA size";
      return false;
    }
    for (uint64_t offset = 0; offset < table_size; offset += 24) {
      uint64_t relocation_offset = 0;
      uint64_t info = 0;
      int64_t addend = 0;
      const uintptr_t source =
          image->load_bias_ + static_cast<uintptr_t>(table + offset);
      if (!address_space.ReadU64(source, &relocation_offset) ||
          !address_space.ReadU64(source + 8, &info) ||
          !address_space.ReadU64(source + 16,
                                 reinterpret_cast<uint64_t *>(&addend)) ||
          !apply_one_relocation(relocation_offset, info, addend, false)) {
        if (error != nullptr && error->empty()) {
          *error = "nativevm: RELA outside image";
        }
        return false;
      }
    }
    return true;
  };

  auto apply_android_packed = [&](uint64_t table, uint64_t table_size,
                                  bool has_addends) -> bool {
    if (table == 0 || table_size == 0)
      return true;
    const uintptr_t data = image->load_bias_ + static_cast<uintptr_t>(table);
    uint64_t cursor = 0;
    uint32_t magic = 0;
    if (table_size >= sizeof(magic) && address_space.ReadU32(data, &magic) &&
        magic == 0x32535041u) { // "APS2"
      cursor = sizeof(magic);
    }
    auto pop_sleb = [&](int64_t *output) {
      uint64_t value = 0;
      unsigned shift = 0;
      uint8_t byte = 0;
      do {
        if (cursor >= table_size ||
            !address_space.ReadU8(data + cursor, &byte) || shift >= 64) {
          return false;
        }
        ++cursor;
        value |= static_cast<uint64_t>(byte & 0x7Fu) << shift;
        shift += 7;
      } while ((byte & 0x80u) != 0);
      if (shift < 64 && (byte & 0x40u) != 0) {
        value |= ~uint64_t{0} << shift;
      }
      *output = static_cast<int64_t>(value);
      return true;
    };
    auto pop_size = [&](uint64_t *output) {
      int64_t value = 0;
      if (!pop_sleb(&value) || value < 0)
        return false;
      *output = static_cast<uint64_t>(value);
      return true;
    };
    uint64_t relocation_count = 0;
    uint64_t relocation_offset = 0;
    if (!pop_size(&relocation_count) || !pop_size(&relocation_offset)) {
      if (error != nullptr)
        *error = "nativevm: truncated packed relocation";
      return false;
    }
    constexpr uint64_t kGroupedByInfo = 1;
    constexpr uint64_t kGroupedByOffsetDelta = 2;
    constexpr uint64_t kGroupedByAddend = 4;
    constexpr uint64_t kHasAddend = 8;
    uint64_t processed = 0;
    int64_t addend = 0;
    while (processed < relocation_count) {
      uint64_t group_size = 0;
      uint64_t group_flags = 0;
      if (!pop_size(&group_size) || !pop_size(&group_flags) ||
          group_size == 0 || group_size > relocation_count - processed) {
        if (error != nullptr)
          *error = "nativevm: invalid packed group";
        return false;
      }
      int64_t grouped_offset_delta = 0;
      uint64_t info = 0;
      if ((group_flags & kGroupedByOffsetDelta) != 0 &&
          !pop_sleb(&grouped_offset_delta)) {
        return false;
      }
      if ((group_flags & kGroupedByInfo) != 0 && !pop_size(&info)) {
        return false;
      }
      const bool has = (group_flags & kHasAddend) != 0;
      const bool grouped_addend = (group_flags & kGroupedByAddend) != 0;
      if (has_addends) {
        if (!has) {
          addend = 0;
        } else if (grouped_addend) {
          int64_t delta = 0;
          if (!pop_sleb(&delta))
            return false;
          addend += delta;
        }
      }
      for (uint64_t index = 0; index < group_size; ++index) {
        if ((group_flags & kGroupedByOffsetDelta) != 0) {
          relocation_offset = static_cast<uint64_t>(
              static_cast<int64_t>(relocation_offset) + grouped_offset_delta);
        } else {
          int64_t delta = 0;
          if (!pop_sleb(&delta))
            return false;
          relocation_offset = static_cast<uint64_t>(
              static_cast<int64_t>(relocation_offset) + delta);
        }
        if ((group_flags & kGroupedByInfo) == 0 && !pop_size(&info)) {
          return false;
        }
        if (has_addends && has && !grouped_addend) {
          int64_t delta = 0;
          if (!pop_sleb(&delta))
            return false;
          addend += delta;
        }
        if (!apply_one_relocation(relocation_offset, info, addend,
                                  !has_addends)) {
          return false;
        }
      }
      processed += group_size;
    }
    return true;
  };

  auto apply_relr = [&]() -> bool {
    if (relr == 0 || relr_size == 0)
      return true;
    if (relr_entry_size != sizeof(uint64_t) ||
        relr_size % sizeof(uint64_t) != 0) {
      if (error != nullptr)
        *error = "nativevm: invalid RELR table";
      return false;
    }
    uint64_t next_offset = 0;
    const uintptr_t table = image->load_bias_ + static_cast<uintptr_t>(relr);
    for (uint64_t relative = 0; relative < relr_size;
         relative += sizeof(uint64_t)) {
      uint64_t entry = 0;
      if (!address_space.ReadU64(table + relative, &entry)) {
        if (error != nullptr)
          *error = "nativevm: RELR outside image";
        return false;
      }
      if ((entry & 1u) == 0) {
        next_offset = entry;
        uint64_t value = 0;
        const uintptr_t target = image->load_bias_ + next_offset;
        if (!address_space.ReadU64(target, &value) ||
            !address_space.WriteU64(target, value + image->load_bias_)) {
          if (error != nullptr) {
            *error = "nativevm: invalid RELR target";
          }
          return false;
        }
        next_offset += sizeof(uint64_t);
        continue;
      }
      // RELR bitmap：bit 0 为标记位，bit 1..63 依次对应 next_offset
      // 起的连续 63 个字；处理后游标前进 63 个字。
      for (unsigned bit = 1; bit < 64; ++bit) {
        if ((entry & (uint64_t{1} << bit)) == 0)
          continue;
        uint64_t value = 0;
        const uintptr_t target = image->load_bias_ + next_offset +
                                 static_cast<uintptr_t>(bit - 1) *
                                     sizeof(uint64_t);
        if (!address_space.ReadU64(target, &value) ||
            !address_space.WriteU64(target, value + image->load_bias_)) {
          if (error != nullptr) {
            *error = "nativevm: invalid RELR bitmap target";
          }
          return false;
        }
      }
      next_offset += 63 * sizeof(uint64_t);
    }
    return true;
  };

  if (!apply_relocations(rela, rela_size) ||
      !apply_relocations(jmprel, jmprel_size) ||
      !apply_android_packed(android_rela, android_rela_size, true) ||
      !apply_android_packed(android_rel, android_rel_size, false) ||
      !apply_relr()) {
    return nullptr;
  }

#if defined(__ANDROID__)
  NESTVM_VERBOSE_LOGI("NestVmElf",
                      "%s init=0x%llx init_array=0x%llx init_array_size=%llu",
                      guest_path.c_str(), static_cast<unsigned long long>(init),
                      static_cast<unsigned long long>(init_array),
                      static_cast<unsigned long long>(init_array_size));
#endif
  if (init != 0) {
    image->initializers_.push_back(image->load_bias_ + init);
  }
  if (init_array != 0 && init_array_size != 0) {
    if (init_array_size % 8 != 0) {
      if (error != nullptr)
        *error = "nativevm: invalid init_array size";
      return nullptr;
    }
    for (uint64_t offset = 0; offset < init_array_size; offset += 8) {
      uint64_t address = 0;
      if (!address_space.ReadU64(
              image->load_bias_ + static_cast<uintptr_t>(init_array + offset),
              &address)) {
        if (error != nullptr)
          *error = "nativevm: init_array outside image";
        return nullptr;
      }
      if (address != 0)
        image->initializers_.push_back(address);
    }
  }
  if (fini_array_size != 0) {
    if (fini_array == 0 || fini_array_size % 8 != 0) {
      if (error != nullptr)
        *error = "nativevm: invalid fini_array size";
      return nullptr;
    }
    for (uint64_t offset = 0; offset < fini_array_size; offset += 8) {
      uint64_t address = 0;
      if (!address_space.ReadU64(image->load_bias_ +
                                     static_cast<uintptr_t>(fini_array +
                                                            fini_array_size -
                                                            8 - offset),
                                 &address)) {
        if (error != nullptr)
          *error = "nativevm: fini_array outside image";
        return nullptr;
      }
      if (address != 0)
        image->finalizers_.push_back(address);
    }
  }
  if (fini != 0) {
    const uint64_t address = image->load_bias_ + fini;
    if (address != 0)
      image->finalizers_.push_back(address);
  }
  std::string visible_error;
  if (!image->ApplyVisibleProtections(address_space, &visible_error)) {
    if (error != nullptr) *error = visible_error;
    return nullptr;
  }
  return image;
}

bool ElfImage::ResolvePendingRelocations(
    GuestAddressSpace &address_space,
    const std::map<std::string, uint64_t, std::less<>> &external_symbols,
    std::string *error) {
  for (const PendingRelocation &relocation : pending_relocations_) {
    uint64_t symbol = 0;
    auto resolved = external_symbols.find(relocation.symbol);
    if (!relocation.version.empty()) {
      resolved = external_symbols.find(
          relocation.symbol +
          (relocation.hidden_version ? "@" : "@@") + relocation.version);
    }
    if (resolved == external_symbols.end()) {
      resolved = external_symbols.find(relocation.symbol);
    }
    if (resolved == external_symbols.end()) {
      if (error != nullptr) {
        *error = "nativevm: unresolved cyclic dependency symbol " +
                 relocation.symbol;
      }
      return false;
    }
    symbol = resolved->second;
    const uint64_t value =
        symbol + static_cast<uint64_t>(relocation.addend);
    if (!address_space.WriteU64(relocation.target, value)) {
      if (error != nullptr) {
        *error = "nativevm: pending relocation target outside image";
      }
      return false;
    }
  }
  pending_relocations_.clear();
  return true;
}

bool ElfImage::has_symbol(const std::string &name) const {
  return symbols_.find(name) != symbols_.end();
}

GuestSymbol ElfImage::FindSymbol(const std::string &name) const {
  auto it = symbols_.find(name);
  if (it == symbols_.end())
    return {};
  return it->second;
}

bool ElfImage::RefreshSymbolsFromMemory(GuestAddressSpace& address_space) {
  if (dynsym_addr_ == 0 || dynsym_size_ == 0 || dynsym_entsize_ < 24 ||
      dynstr_addr_ == 0 || dynstr_size_ == 0) {
    return false;
  }
  std::vector<uint8_t> strtab(static_cast<size_t>(dynstr_size_));
  if (!address_space.Read(load_bias_ + static_cast<uintptr_t>(dynstr_addr_),
                          strtab.data(), strtab.size())) {
    return false;
  }
  const size_t count = static_cast<size_t>(dynsym_size_ / dynsym_entsize_);
  GuestSymbolMap refreshed;
  refreshed.reserve(count);
  std::vector<uint8_t> raw(static_cast<size_t>(dynsym_entsize_));
  for (size_t i = 0; i < count; ++i) {
    const uintptr_t entry = load_bias_ +
        static_cast<uintptr_t>(dynsym_addr_ + i * dynsym_entsize_);
    if (!address_space.Read(entry, raw.data(), raw.size())) continue;
    SymbolEntry sym{};
    std::memcpy(&sym.name_offset, raw.data(), sizeof(sym.name_offset));
    std::memcpy(&sym.info, raw.data() + 4, sizeof(sym.info));
    std::memcpy(&sym.section_index, raw.data() + 6, sizeof(sym.section_index));
    std::memcpy(&sym.value, raw.data() + 8, sizeof(sym.value));
    std::memcpy(&sym.size, raw.data() + 16, sizeof(sym.size));
    if (sym.section_index == 0 || sym.value == 0 ||
        sym.name_offset >= strtab.size()) {
      continue;
    }
    size_t end = sym.name_offset;
    while (end < strtab.size() && strtab[end] != '\0') ++end;
    if (end == sym.name_offset) continue;
    std::string name(reinterpret_cast<const char*>(strtab.data() + sym.name_offset),
                     end - sym.name_offset);
    GuestSymbol guest_symbol;
    guest_symbol.module = GuestModuleId{generation_};
    guest_symbol.address = load_bias_ + static_cast<uintptr_t>(sym.value);
    guest_symbol.size = sym.size;
    guest_symbol.is_ifunc = (sym.info & 0xFu) == kSttGnuIfunc;
    refreshed.emplace(std::move(name), std::move(guest_symbol));
  }
  if (refreshed.empty()) return false;
  symbols_ = std::move(refreshed);
  return true;
}

bool ElfImage::ApplyExecutablePages(uintptr_t begin, uintptr_t end,
                                    GuestAddressSpace& address_space,
                                    std::string* error) const {
  const uint64_t page_size = static_cast<uint64_t>(::sysconf(_SC_PAGESIZE));
  if (page_size == 0 || (page_size & (page_size - 1)) != 0) {
    if (error != nullptr) *error = "nativevm: invalid host page size";
    return false;
  }
  if (end <= begin) {
    if (error != nullptr) *error = "nativevm: empty executable page range";
    return false;
  }
  const uintptr_t page_begin =
      static_cast<uintptr_t>(AlignDown(begin, page_size));
  const uintptr_t page_end =
      static_cast<uintptr_t>(AlignUp(end, page_size));
  // 连续的未快照纯可执行页合并成一段一次快照；大库 .text 段通常整段合并，
  // 只需一次 memfd/mmap 和一次 VMA 表更新，避免逐页 O(页数 × VMA 数) 拷贝。
  uintptr_t run_begin = 0;
  uintptr_t run_end = 0;
  auto flush_run = [&]() -> bool {
    if (run_begin == run_end) return true;
    if (!address_space.SnapshotExecutableRange(
            run_begin, static_cast<size_t>(run_end - run_begin), error)) {
      return false;
    }
    run_begin = 0;
    run_end = 0;
    return true;
  };
  for (uintptr_t page = page_begin; page < page_end; page += page_size) {
    bool in_exec = false;
    bool in_write = false;
    for (const GuestProgramHeader& header : program_headers_) {
      if (header.type != kPtLoad || header.memsz == 0) continue;
      const uintptr_t header_begin = static_cast<uintptr_t>(AlignDown(
          load_bias_ + header.vaddr, page_size));
      const uintptr_t header_end = static_cast<uintptr_t>(AlignUp(
          load_bias_ + header.vaddr + header.memsz, page_size));
      if (page < header_begin || page >= header_end) continue;
      if ((header.flags & 1u) != 0) in_exec = true;
      if ((header.flags & 2u) != 0) in_write = true;
    }
    if (!in_exec || in_write) {
      if (error != nullptr) {
        *error = "nativevm: direct page is not a pure executable PT_LOAD page";
      }
      return false;
    }
    if (address_space.IsExecutable(page) &&
        !address_space.IsVisibleOnlyRange(page, page_size)) {
      if (!flush_run()) return false;
      continue;
    }
    if (run_end == page) {
      run_end = page + page_size;
    } else {
      if (!flush_run()) return false;
      run_begin = page;
      run_end = page + page_size;
    }
  }
  return flush_run();
}

bool ElfImage::ApplyVisibleProtections(GuestAddressSpace& address_space,
                                       std::string* error) const {
  const uint64_t page_size = static_cast<uint64_t>(::sysconf(_SC_PAGESIZE));
  if (page_size == 0 || (page_size & (page_size - 1)) != 0) {
    if (error != nullptr) *error = "nativevm: invalid host page size";
    return false;
  }
  const uintptr_t span_begin = base_;
  const uintptr_t span_end = base_ + mapped_size_;
  uintptr_t run_begin = 0;
  int run_prot = -1;
  auto flush = [&]() -> bool {
    if (run_begin == 0 || run_prot < 0) return true;
    const uintptr_t run_end = run_begin + page_size;
    (void)run_end;
    return true;
  };
  (void)flush;
  struct VisiblePage {
    uintptr_t address = 0;
    int protection = 0;
    uint64_t file_offset = 0;
    bool file_backed = true;
  };
  std::vector<VisiblePage> pages;
  pages.reserve(mapped_size_ / page_size);
  for (uintptr_t page = span_begin; page < span_end; page += page_size) {
    int prot = 0;
    uint64_t file_offset = 0;
    bool file_backed = false;
    for (const GuestProgramHeader& header : program_headers_) {
      if (header.type != kPtLoad || header.memsz == 0) continue;
      const uintptr_t begin = static_cast<uintptr_t>(AlignDown(
          load_bias_ + header.vaddr, page_size));
      const uintptr_t end = static_cast<uintptr_t>(AlignUp(
          load_bias_ + header.vaddr + header.memsz, page_size));
      if (page < begin || page >= end) continue;
      if ((header.flags & 4u) != 0) prot |= PROT_READ;
      if ((header.flags & 2u) != 0) prot |= PROT_WRITE;
      if ((header.flags & 1u) != 0) prot |= PROT_EXEC;
      // 内核只把 PT_LOAD 的 p_filesz 内有文件页的页算作文件映射；
      // p_filesz 之外直到 p_memsz 的页是匿名 BSS（/proc/self/maps 中为
      // [anon:.bss]、文件偏移 0）。不能继续沿用文件偏移，否则运行时解密到
      // BSS 并执行时会暴露成带可疑偏移的模块文件映射。
      const uintptr_t file_end = static_cast<uintptr_t>(AlignUp(
          load_bias_ + header.vaddr + header.filesz, page_size));
      const uint64_t page_delta = (header.vaddr & (page_size - 1));
      const uint64_t candidate =
          (header.offset >= page_delta ? header.offset - page_delta : 0) +
          (page - begin);
      if (page < file_end) {
        file_backed = true;
        if (file_offset == 0) file_offset = candidate;
      } else if (!file_backed) {
        file_offset = 0;
      }
    }
    if (!prot) {
      prot = PROT_NONE;
      file_offset = 0;
      file_backed = false;
    }
    if ((prot & (PROT_WRITE | PROT_EXEC)) == (PROT_WRITE | PROT_EXEC)) {
      prot &= ~PROT_EXEC;
    }
    pages.push_back(VisiblePage{page, prot, file_offset, file_backed});
  }
  size_t index = 0;
  while (index < pages.size()) {
    size_t run = index + 1;
    while (run < pages.size() &&
           pages[run].address == pages[run - 1].address + page_size &&
           pages[run].protection == pages[index].protection &&
           pages[run].file_backed == pages[index].file_backed &&
           (pages[index].protection == PROT_NONE ||
            !pages[index].file_backed ||
            pages[run].file_offset ==
                pages[run - 1].file_offset + page_size)) {
      ++run;
    }
    const uintptr_t begin = pages[index].address;
    const size_t length = (run - index) * static_cast<size_t>(page_size);
    if (pages[index].file_backed) {
      if (!address_space.ProtectVisible(begin, length,
                                        pages[index].protection, error,
                                        pages[index].file_offset)) {
        return false;
      }
    } else if (pages[index].protection != PROT_NONE) {
      if (!address_space.ProtectVisible(begin, length,
                                        pages[index].protection, error, 0,
                                        "[anon:.bss]", false)) {
        return false;
      }
    } else {
      if (!address_space.ProtectVisible(begin, length, PROT_NONE, error, 0,
                                        nullptr, false)) {
        return false;
      }
    }
    index = run;
  }
  return true;
}

bool ElfImage::ApplyFinalProtections(GuestAddressSpace& address_space,
                                     std::string* error) const {
  const uint64_t page_size = static_cast<uint64_t>(::sysconf(_SC_PAGESIZE));
  if (page_size == 0 || (page_size & (page_size - 1)) != 0) {
    if (error != nullptr) *error = "nativevm: invalid host page size";
    return false;
  }
  struct PageRange {
    uintptr_t begin;
    uintptr_t end;
    int prot;
  };
  std::vector<PageRange> pages;
  for (const GuestProgramHeader& header : program_headers_) {
    if (header.type != kPtLoad || header.memsz == 0) continue;
    const uintptr_t begin = static_cast<uintptr_t>(AlignDown(
        load_bias_ + header.vaddr, page_size));
    const uintptr_t end = static_cast<uintptr_t>(AlignUp(
        load_bias_ + header.vaddr + header.memsz, page_size));
    int prot = PROT_READ;
    if ((header.flags & 2u) != 0) prot |= PROT_WRITE;
    if ((header.flags & 1u) != 0) prot |= PROT_EXEC;
    if ((prot & PROT_WRITE) != 0 && (prot & PROT_EXEC) != 0) {
      if (error != nullptr) {
        *error = "nativevm: direct exec rejects writable+executable segment";
      }
      return false;
    }
    // 合并相邻/重叠页：同一 host 页可能被多个 PT_LOAD 覆盖（例如页边界
    // 对齐导致相邻段共享一页），权限取并集，任何一页 W+X 都拒绝。
    for (uintptr_t page = begin; page < end; page += page_size) {
      bool merged = false;
      for (PageRange& existing : pages) {
        if (existing.begin == page && existing.end == page + page_size) {
          existing.prot |= prot;
          merged = true;
          break;
        }
      }
      if (!merged) pages.push_back(PageRange{page, page + page_size, prot});
    }
  }
  if (pages.empty()) {
    if (error != nullptr) *error = "nativevm: ELF has no loadable pages";
    return false;
  }
  std::sort(pages.begin(), pages.end(),
            [](const PageRange& a, const PageRange& b) {
              return a.begin < b.begin;
            });
  for (const PageRange& page : pages) {
    if ((page.prot & PROT_WRITE) != 0 && (page.prot & PROT_EXEC) != 0) {
      if (error != nullptr) {
        *error = "nativevm: direct exec page is writable+executable";
      }
      return false;
    }
  }
  size_t index = 0;
  while (index < pages.size()) {
    size_t run = index + 1;
    while (run < pages.size() && pages[run].begin == pages[run - 1].end &&
           pages[run].prot == pages[index].prot) {
      ++run;
    }
    const uintptr_t begin = pages[index].begin;
    const size_t length = pages[run - 1].end - begin;
    const int prot = pages[index].prot;
    if (address_space.Protect(begin, length, prot, error)) {
      index = run;
      continue;
    }
    if ((prot & PROT_EXEC) == 0) return false;
    // Android SELinux 常拒绝把 app 数据目录里 MAP_PRIVATE 文件映射
    // mprotect 成可执行（execmod）。代码页已由加载器完成重定位/初始化写入，
    // 这里把该段复制到同地址匿名页再设权限（appdomain 的 JIT execmem
    // 允许匿名可执行页），既绕过 execmod，也保留当前已修补的字节。
    std::vector<uint8_t> code_copy(length);
    if (!address_space.Read(begin, code_copy.data(), length)) {
      if (error != nullptr) *error = "nativevm: cannot snapshot exec pages";
      return false;
    }
    void* remapped = ::mmap(reinterpret_cast<void*>(begin), length,
                            PROT_READ | PROT_WRITE,
                            MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
    if (remapped != reinterpret_cast<void*>(begin)) {
      if (error != nullptr) *error = "nativevm: anonymous exec remap failed";
      return false;
    }
    std::memcpy(remapped, code_copy.data(), length);
    if (!address_space.Protect(begin, length, prot, error)) return false;
    index = run;
  }
  return true;
}

} // namespace nestvm::nativevm
