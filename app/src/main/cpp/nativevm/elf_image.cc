#include "nativevm/elf_image.h"

#include <sys/mman.h>
#include <unistd.h>

#include <algorithm>
#include <cstring>
#include <limits>

namespace dexvm::nativevm {
namespace {

constexpr uint16_t kEtDyn = 3;
constexpr uint16_t kEmAarch64 = 183;
constexpr uint32_t kPtLoad = 1;
constexpr uint32_t kPtDynamic = 2;
constexpr uint32_t kShtDynsym = 11;

constexpr int64_t kDtNull = 0;
constexpr int64_t kDtNeeded = 1;
constexpr int64_t kDtRela = 7;
constexpr int64_t kDtRelaSz = 8;
constexpr int64_t kDtRelaEnt = 9;
constexpr int64_t kDtPltRel = 20;
constexpr int64_t kDtJmpRel = 23;
constexpr int64_t kDtPltRelSz = 2;
constexpr int64_t kDtInitArray = 25;
constexpr int64_t kDtInitArraySz = 27;

constexpr uint32_t kRAarch64Abs64 = 257;
constexpr uint32_t kRAarch64GlobDat = 1025;
constexpr uint32_t kRAarch64JumpSlot = 1026;
constexpr uint32_t kRAarch64Relative = 1027;

struct ProgramHeader {
  uint32_t type = 0;
  uint32_t flags = 0;
  uint64_t offset = 0;
  uint64_t vaddr = 0;
  uint64_t filesz = 0;
  uint64_t memsz = 0;
  uint64_t align = 0;
};

struct SectionHeader {
  uint32_t type = 0;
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

template <typename T>
bool ReadObject(const std::vector<uint8_t>& data, size_t offset, T* out) {
  if (out == nullptr || offset > data.size() || sizeof(T) > data.size() - offset) {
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
  if (value > std::numeric_limits<uint64_t>::max() - mask) return 0;
  return (value + mask) & ~mask;
}

bool IsPowerOfTwo(uint64_t value) {
  return value != 0 && (value & (value - 1)) == 0;
}

std::string ReadCString(const std::vector<uint8_t>& data, size_t start, size_t limit) {
  if (start >= limit || limit > data.size()) return {};
  size_t end = start;
  while (end < limit && data[end] != 0) ++end;
  return std::string(reinterpret_cast<const char*>(data.data() + start), end - start);
}

struct ParsedElf {
  uint64_t image_min = std::numeric_limits<uint64_t>::max();
  uint64_t image_max = 0;
  uint64_t image_align = 0x1000;
  std::vector<ProgramHeader> programs;
  std::vector<SectionHeader> sections;
  size_t dynamic_file_offset = 0;
};

ParsedElf ParseHeaders(const std::vector<uint8_t>& data, std::string* error) {
  ParsedElf parsed;
  if (data.size() < 64 || std::memcmp(data.data(), "\x7f" "ELF", 4) != 0 ||
      data[4] != 2 || data[5] != 1 || data[6] != 1) {
    if (error != nullptr) *error = "nativevm: invalid ELF64 identity";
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
  std::memcpy(&program_entry_size, data.data() + 54, sizeof(program_entry_size));
  std::memcpy(&program_count, data.data() + 56, sizeof(program_count));
  std::memcpy(&section_entry_size, data.data() + 58, sizeof(section_entry_size));
  std::memcpy(&section_count, data.data() + 60, sizeof(section_count));
  if (type != kEtDyn || machine != kEmAarch64) {
    if (error != nullptr) *error = "nativevm: ELF is not AArch64 ET_DYN";
    return {};
  }
  if (program_entry_size < 56 ||
      program_offset > data.size() ||
      static_cast<uint64_t>(program_count) * program_entry_size >
          data.size() - program_offset) {
    if (error != nullptr) *error = "nativevm: invalid program header table";
    return {};
  }
  for (uint16_t i = 0; i < program_count; ++i) {
    const size_t offset = static_cast<size_t>(program_offset) +
                          static_cast<size_t>(i) * program_entry_size;
    ProgramHeader header;
    std::memcpy(&header.type, data.data() + offset, sizeof(header.type));
    std::memcpy(&header.flags, data.data() + offset + 4, sizeof(header.flags));
    std::memcpy(&header.offset, data.data() + offset + 8, sizeof(header.offset));
    std::memcpy(&header.vaddr, data.data() + offset + 16, sizeof(header.vaddr));
    std::memcpy(&header.filesz, data.data() + offset + 32, sizeof(header.filesz));
    std::memcpy(&header.memsz, data.data() + offset + 40, sizeof(header.memsz));
    std::memcpy(&header.align, data.data() + offset + 48, sizeof(header.align));
    if (header.type == kPtDynamic) parsed.dynamic_file_offset = header.offset;
    if (header.type == kPtLoad) {
      if (header.filesz > header.memsz || header.offset > data.size() ||
          header.filesz > data.size() - header.offset ||
          header.vaddr > std::numeric_limits<uint64_t>::max() - header.memsz) {
        if (error != nullptr) *error = "nativevm: invalid PT_LOAD";
        return {};
      }
      if (!IsPowerOfTwo(header.align)) {
        if (error != nullptr) *error = "nativevm: invalid segment alignment";
        return {};
      }
      parsed.image_min = std::min(parsed.image_min, header.vaddr);
      parsed.image_max = std::max(parsed.image_max, header.vaddr + header.memsz);
      parsed.image_align = std::max(parsed.image_align, header.align);
    }
    parsed.programs.push_back(header);
  }
  if (parsed.image_min == std::numeric_limits<uint64_t>::max() || parsed.image_max <= parsed.image_min) {
    if (error != nullptr) *error = "nativevm: ELF has no loadable image";
    return {};
  }
  if (section_offset != 0 && section_entry_size >= 64 && section_count != 0) {
    if (section_offset > data.size() ||
        static_cast<uint64_t>(section_count) * section_entry_size >
            data.size() - section_offset) {
      if (error != nullptr) *error = "nativevm: invalid section header table";
      return {};
    }
    for (uint16_t i = 0; i < section_count; ++i) {
      const size_t offset = static_cast<size_t>(section_offset) +
                            static_cast<size_t>(i) * section_entry_size;
      SectionHeader header;
      std::memcpy(&header.type, data.data() + offset + 4, sizeof(header.type));
      std::memcpy(&header.offset, data.data() + offset + 24, sizeof(header.offset));
      std::memcpy(&header.size, data.data() + offset + 32, sizeof(header.size));
      std::memcpy(&header.link, data.data() + offset + 40, sizeof(header.link));
      std::memcpy(&header.entsize, data.data() + offset + 56, sizeof(header.entsize));
      parsed.sections.push_back(header);
    }
  }
  return parsed;
}

}  // namespace

std::unique_ptr<ElfImage> ElfImage::Load(
    GuestAddressSpace& address_space,
    const std::vector<uint8_t>& bytes,
    const std::string& guest_path,
    const std::map<std::string, uint64_t>& external_symbols,
    uint32_t generation,
    std::string* error) {
  if (generation == 0) {
    if (error != nullptr) *error = "nativevm: module generation is zero";
    return nullptr;
  }
  ParsedElf parsed = ParseHeaders(bytes, error);
  if (parsed.image_max == 0) return nullptr;
  const uint64_t page_size = static_cast<uint64_t>(::sysconf(_SC_PAGESIZE));
  const uint64_t alignment =
      std::max<uint64_t>(page_size, std::max<uint64_t>(0x1000, parsed.image_align));
  const uint64_t image_start = AlignDown(parsed.image_min, alignment);
  const uint64_t image_end = AlignUp(parsed.image_max, alignment);
  if (image_end <= image_start ||
      image_end - image_start > std::numeric_limits<size_t>::max()) {
    if (error != nullptr) *error = "nativevm: invalid image span";
    return nullptr;
  }
  void* mapping = address_space.Reserve(
      static_cast<size_t>(image_end - image_start), PROT_READ | PROT_WRITE,
      guest_path, error, GuestMemoryKind::kModuleImage, generation,
      static_cast<size_t>(page_size));
  if (mapping == nullptr) return nullptr;

  auto image = std::unique_ptr<ElfImage>(new ElfImage());
  image->guest_path_ = guest_path;
  image->base_ = reinterpret_cast<uintptr_t>(mapping);
  image->load_bias_ = image->base_ - static_cast<uintptr_t>(image_start);
  image->mapped_size_ = static_cast<size_t>(image_end - image_start);
  image->generation_ = generation;

  for (const ProgramHeader& header : parsed.programs) {
    if (header.type != kPtLoad) continue;
    uintptr_t target = image->load_bias_ + static_cast<uintptr_t>(header.vaddr);
    if (header.filesz != 0 &&
        !address_space.Write(target, bytes.data() + header.offset,
                             static_cast<size_t>(header.filesz))) {
      if (error != nullptr) *error = "nativevm: failed to copy PT_LOAD";
      return nullptr;
    }
  }

  std::vector<SymbolEntry> symbols;
  bool dynsym_found = false;
  for (const SectionHeader& section : parsed.sections) {
    if (section.type != kShtDynsym || section.entsize < 24 ||
        section.offset > bytes.size() || section.size > bytes.size() - section.offset ||
        section.link >= parsed.sections.size()) {
      continue;
    }
    const SectionHeader& string_section = parsed.sections[section.link];
    if (string_section.offset > bytes.size() ||
        string_section.size > bytes.size() - string_section.offset) {
      break;
    }
    dynsym_found = true;
    const size_t count = static_cast<size_t>(section.size / section.entsize);
    for (size_t i = 0; i < count; ++i) {
      const size_t offset = static_cast<size_t>(section.offset) + i * section.entsize;
      SymbolEntry symbol;
      std::memcpy(&symbol.name_offset, bytes.data() + offset, sizeof(symbol.name_offset));
      std::memcpy(&symbol.info, bytes.data() + offset + 4, sizeof(symbol.info));
      std::memcpy(&symbol.section_index, bytes.data() + offset + 6,
                  sizeof(symbol.section_index));
      std::memcpy(&symbol.value, bytes.data() + offset + 8, sizeof(symbol.value));
      std::memcpy(&symbol.size, bytes.data() + offset + 16, sizeof(symbol.size));
      symbols.push_back(symbol);
    }
    auto resolve_symbol_name = [&](uint32_t name_offset) {
      const size_t string_start = static_cast<size_t>(string_section.offset);
      return ReadCString(bytes, string_start + name_offset,
                         static_cast<size_t>(string_section.offset + string_section.size));
    };
    for (size_t i = 0; i < symbols.size(); ++i) {
      std::string name = resolve_symbol_name(symbols[i].name_offset);
      if (name.empty() || symbols[i].section_index == 0 || symbols[i].value == 0) continue;
      GuestSymbol guest_symbol;
      guest_symbol.module = GuestModuleId{image->generation_};
      guest_symbol.address =
          image->load_bias_ + static_cast<uintptr_t>(symbols[i].value);
      guest_symbol.size = symbols[i].size;
      guest_symbol.name = std::move(name);
      image->symbols_[guest_symbol.name] = std::move(guest_symbol);
    }
    break;
  }
  if (symbols.empty() || !dynsym_found) {
    if (error != nullptr) *error = "nativevm: missing .dynsym/.dynstr";
    return nullptr;
  }

  auto symbol_name = [&](uint32_t symbol_index) {
    if (symbol_index >= symbols.size()) return std::string();
    const size_t string_start = 0;
    (void)string_start;
    for (const SectionHeader& section : parsed.sections) {
      if (section.type != kShtDynsym || section.link >= parsed.sections.size()) continue;
      const SectionHeader& strings = parsed.sections[section.link];
      return ReadCString(bytes, static_cast<size_t>(strings.offset) + symbols[symbol_index].name_offset,
                         static_cast<size_t>(strings.offset + strings.size));
    }
    return std::string();
  };

  uint64_t rela = 0;
  uint64_t rela_size = 0;
  uint64_t rela_entry_size = 24;
  uint64_t jmprel = 0;
  uint64_t jmprel_size = 0;
  uint64_t plt_rel = kDtRela;
  uint64_t init_array = 0;
  uint64_t init_array_size = 0;
  for (uint64_t offset = parsed.dynamic_file_offset;
       offset + 16 <= bytes.size();
       offset += 16) {
    DynamicEntry entry;
    std::memcpy(&entry.tag, bytes.data() + static_cast<size_t>(offset), sizeof(entry.tag));
    std::memcpy(&entry.value, bytes.data() + static_cast<size_t>(offset) + 8,
                sizeof(entry.value));
    if (entry.tag == kDtNull) break;
    switch (entry.tag) {
      case kDtNeeded: {
        // DT_NEEDED values are dynstr offsets. Resolve through the first dynstr.
        for (const SectionHeader& section : parsed.sections) {
          if (section.type != kShtDynsym || section.link >= parsed.sections.size()) continue;
          const SectionHeader& strings = parsed.sections[section.link];
          std::string needed = ReadCString(
              bytes, static_cast<size_t>(strings.offset + entry.value),
              static_cast<size_t>(strings.offset + strings.size));
          if (!needed.empty()) image->needed_.push_back(std::move(needed));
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
      case kDtInitArray:
        init_array = entry.value;
        break;
      case kDtInitArraySz:
        init_array_size = entry.value;
        break;
      default:
        break;
    }
  }
  if (parsed.dynamic_file_offset == 0 ||
      parsed.dynamic_file_offset >= bytes.size()) {
    if (error != nullptr) *error = "nativevm: missing PT_DYNAMIC";
    return nullptr;
  }
  if (rela_entry_size != 24 || plt_rel != kDtRela) {
    if (error != nullptr) *error = "nativevm: only ELF RELA relocations are supported";
    return nullptr;
  }

  auto apply_relocations = [&](uint64_t table, uint64_t table_size) -> bool {
    if (table == 0 || table_size == 0) return true;
    if (table_size % 24 != 0) {
      if (error != nullptr) *error = "nativevm: invalid RELA size";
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
          !address_space.ReadU64(source + 16, reinterpret_cast<uint64_t*>(&addend))) {
        if (error != nullptr) *error = "nativevm: RELA outside image";
        return false;
      }
      const uint32_t type = static_cast<uint32_t>(info & 0xffffffffu);
      const uint32_t symbol_index = static_cast<uint32_t>(info >> 32);
      uint64_t value = 0;
      if (type == kRAarch64Relative) {
        value = image->load_bias_ + static_cast<uint64_t>(addend);
      } else if (type == kRAarch64Abs64 || type == kRAarch64GlobDat ||
                 type == kRAarch64JumpSlot) {
        if (symbol_index >= symbols.size()) {
          if (error != nullptr) *error = "nativevm: relocation symbol out of range";
          return false;
        }
        std::string name = symbol_name(symbol_index);
        auto defined = image->symbols_.find(name);
        if (defined != image->symbols_.end()) {
          value = defined->second.address + static_cast<uint64_t>(addend);
        } else {
          auto external = external_symbols.find(name);
          if (external == external_symbols.end()) {
            if (error != nullptr) *error = "nativevm: unresolved symbol " + name;
            return false;
          }
          value = external->second + static_cast<uint64_t>(addend);
          image->external_symbol_count_++;
        }
      } else {
        if (error != nullptr) {
          *error = "nativevm: unsupported relocation type " + std::to_string(type);
        }
        return false;
      }
      const uintptr_t target = image->load_bias_ + relocation_offset;
      if (!address_space.WriteU64(target, value)) {
        if (error != nullptr) *error = "nativevm: relocation target outside image";
        return false;
      }
    }
    return true;
  };

  if (!apply_relocations(rela, rela_size) ||
      !apply_relocations(jmprel, jmprel_size)) {
    return nullptr;
  }

  if (init_array != 0 && init_array_size != 0) {
    if (init_array_size % 8 != 0) {
      if (error != nullptr) *error = "nativevm: invalid init_array size";
      return nullptr;
    }
    for (uint64_t offset = 0; offset < init_array_size; offset += 8) {
      uint64_t address = 0;
      if (!address_space.ReadU64(
              image->load_bias_ + static_cast<uintptr_t>(init_array + offset),
              &address)) {
        if (error != nullptr) *error = "nativevm: init_array outside image";
        return nullptr;
      }
      if (address != 0) image->initializers_.push_back(address);
    }
  }
  return image;
}

bool ElfImage::has_symbol(const std::string& name) const {
  return symbols_.find(name) != symbols_.end();
}

GuestSymbol ElfImage::FindSymbol(const std::string& name) const {
  auto it = symbols_.find(name);
  if (it == symbols_.end()) return {};
  return it->second;
}

}  // namespace dexvm::nativevm
