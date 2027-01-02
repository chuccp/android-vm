#include "nativevm/direct_guest_auto.h"

#include "nativevm/native_runtime.h"
#include "classpath/loader_registry.h"

#include <dlfcn.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#if defined(__ANDROID__)
#include <android/log.h>
#include <sys/system_properties.h>
#if defined(__aarch64__)
#include <asm/hwcap.h>
#include <sys/auxv.h>
#endif
#define AUTO_LOGI(...) ::__android_log_print(ANDROID_LOG_INFO, "NestVmAutoDirect", __VA_ARGS__)
#define AUTO_LOGW(...) ::__android_log_print(ANDROID_LOG_WARN, "NestVmAutoDirect", __VA_ARGS__)
#else
#define AUTO_LOGI(...) ((void)0)
#define AUTO_LOGW(...) ((void)0)
#endif

namespace nestvm::nativevm {
namespace {

bool AutoDirectEnabled() {
#if defined(__ANDROID__)
  static const bool enabled = [] {
    char value[PROP_VALUE_MAX] = {};
    const int length = __system_property_get("debug.nestvm.autodirect", value);
    return length <= 0 || value[0] != '0';
  }();
  return enabled;
#else
  return false;
#endif
}

bool AutoDirectVerbose() {
#if defined(__ANDROID__)
  static const bool verbose = [] {
    char value[PROP_VALUE_MAX] = {};
    return __system_property_get("debug.nestvm.autodirect.verbose", value) > 0 &&
           value[0] == '1';
  }();
  return verbose;
#else
  return false;
#endif
}

bool HostSupportsAtomics() {
#if defined(__ANDROID__) && defined(__aarch64__)
  static const bool supported =
      (::getauxval(AT_HWCAP) & HWCAP_ATOMICS) != 0;
  return supported;
#else
  return false;
#endif
}

// 精确区分 AArch64 独占/原子访存与普通 register-offset load/store：
// LSE 原子操作与 ldrb/strb [xN, xM] 共享 0x38xxxxxx 前缀，必须同时检查
// bits[11:10]==0 且 opc(bits[15:12])<=8，否则会把普通字节访问误判成原子。
bool IsGuestAtomicInstruction(uint32_t word) {
  if ((word & 0x3F000000u) == 0x08000000u) return true;
  if ((word & 0x3F200000u) == 0x38200000u && (word & 0x3C0u) == 0 &&
      ((word >> 12) & 0xFu) <= 8u) {
    return true;
  }
  return false;
}

uint16_t ReadU16(const uint8_t* p) {
  uint16_t v = 0;
  std::memcpy(&v, p, sizeof(v));
  return v;
}
uint32_t ReadU32(const uint8_t* p) {
  uint32_t v = 0;
  std::memcpy(&v, p, sizeof(v));
  return v;
}
uint64_t ReadU64(const uint8_t* p) {
  uint64_t v = 0;
  std::memcpy(&v, p, sizeof(v));
  return v;
}

bool ReadUleb(const uint8_t* data, size_t size, size_t* pos, uint64_t* out) {
  uint64_t result = 0;
  unsigned shift = 0;
  while (*pos < size && shift < 64) {
    const uint8_t byte = data[(*pos)++];
    result |= static_cast<uint64_t>(byte & 0x7Fu) << shift;
    if ((byte & 0x80u) == 0) {
      *out = result;
      return true;
    }
    shift += 7;
  }
  return false;
}

bool ReadSleb(const uint8_t* data, size_t size, size_t* pos, int64_t* out) {
  int64_t result = 0;
  unsigned shift = 0;
  uint8_t byte = 0;
  do {
    if (*pos >= size || shift >= 64) return false;
    byte = data[(*pos)++];
    result |= static_cast<int64_t>(byte & 0x7Fu) << shift;
    shift += 7;
  } while (byte & 0x80u);
  if (shift < 64 && (byte & 0x40u) != 0) {
    result |= static_cast<int64_t>(~0ULL << shift);
  }
  *out = result;
  return true;
}

// 轻量 ELF 文件读取器：只在需要时读 ELF 头/节表/节内容，不把整个库读进内存，
// 避免为 30MB 级库额外制造常驻缓冲。
class ElfReader {
 public:
  struct Section {
    uint32_t name_off = 0;
    uint32_t type = 0;
    uint64_t flags = 0;
    uint64_t addr = 0;
    uint64_t offset = 0;
    uint64_t size = 0;
    uint32_t link = 0;
    uint64_t entsize = 0;
  };
  struct Segment {
    uint32_t flags = 0;
    uint64_t offset = 0;
    uint64_t vaddr = 0;
    uint64_t filesz = 0;
    uint64_t memsz = 0;
  };

  bool Open(const std::string& path) {
    path_ = path;
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) return false;
    const std::streamoff length = file.tellg();
    if (length < 64 || length > (1024ll << 20)) return false;
    file_size_ = static_cast<uint64_t>(length);
    file.seekg(0);
    uint8_t header[64] = {};
    if (!file.read(reinterpret_cast<char*>(header), sizeof(header))) return false;
    if (header[0] != 0x7f || header[1] != 'E' || header[2] != 'L' ||
        header[3] != 'F' || header[4] != 2 || header[5] != 1) {
      return false;
    }
    if (ReadU16(header + 18) != 183) return false;
    const uint64_t phoff = ReadU64(header + 32);
    const uint64_t shoff = ReadU64(header + 40);
    const uint16_t phentsize = ReadU16(header + 54);
    const uint16_t phnum = ReadU16(header + 56);
    const uint16_t shentsize = ReadU16(header + 58);
    const uint16_t shnum = ReadU16(header + 60);
    const uint16_t shstrndx = ReadU16(header + 62);
    if (phentsize < 56 || shentsize < 64) return false;
    if (phnum != 0) {
      if (phoff > file_size_ ||
          static_cast<uint64_t>(phnum) * phentsize > file_size_ - phoff) {
        return false;
      }
      std::vector<uint8_t> ph(static_cast<size_t>(phnum) * phentsize);
      if (!ReadAt(phoff, ph.data(), ph.size())) return false;
      for (uint16_t i = 0; i < phnum; ++i) {
        const uint8_t* p = ph.data() + static_cast<size_t>(i) * phentsize;
        const uint32_t type = ReadU32(p);
        if (type == 1 /* PT_LOAD */) {
          Segment seg;
          seg.flags = ReadU32(p + 4);
          seg.offset = ReadU64(p + 8);
          seg.vaddr = ReadU64(p + 16);
          seg.filesz = ReadU64(p + 32);
          seg.memsz = ReadU64(p + 40);
          segments_.push_back(seg);
        } else if (type == 0x6474e550u /* PT_GNU_EH_FRAME */) {
          gnu_eh_frame_vaddr_ = ReadU64(p + 16);
          gnu_eh_frame_size_ = ReadU64(p + 32);
        } else if (type == 2 /* PT_DYNAMIC */) {
          dynamic_vaddr_ = ReadU64(p + 16);
          dynamic_size_ = ReadU64(p + 32);
        }
      }
    }
    // 部分加固库（运行时自解密/反调试）会故意破坏/加密 section table，
    // 但 program header（PT_LOAD/PT_GNU_EH_FRAME/PT_DYNAMIC）必须保持有效
    // 才能被动态加载器加载。此时不要放弃整个 host ELF，否则会退化为纯 JIT；
    // 后续 .eh_frame 和 PLT 解析会分别走 PT_GNU_EH_FRAME / PT_DYNAMIC 回退。
    bool sections_ok =
        shnum != 0 && shstrndx < shnum && shoff <= file_size_ &&
        static_cast<uint64_t>(shnum) * shentsize <= file_size_ - shoff;
    if (sections_ok) {
      std::vector<uint8_t> sh(static_cast<size_t>(shnum) * shentsize);
      if (!ReadAt(shoff, sh.data(), sh.size())) {
        sections_ok = false;
      } else {
        sections_.resize(shnum);
        for (uint16_t i = 0; i < shnum && sections_ok; ++i) {
          const uint8_t* p = sh.data() + static_cast<size_t>(i) * shentsize;
          Section& s = sections_[i];
          s.name_off = ReadU32(p);
          s.type = ReadU32(p + 4);
          s.flags = ReadU64(p + 8);
          s.addr = ReadU64(p + 16);
          s.offset = ReadU64(p + 24);
          s.size = ReadU64(p + 32);
          s.link = ReadU32(p + 40);
          s.entsize = ReadU64(p + 56);
          if (s.type == 8 /* SHT_NOBITS */) {
            s.offset = 0;
            s.size = 0;
          } else if (s.offset > file_size_ ||
                     s.size > file_size_ - s.offset) {
            sections_ok = false;
          }
        }
      }
      if (sections_ok) {
        std::vector<uint8_t> shstr;
        if (!ReadSection(&sections_[shstrndx], &shstr)) {
          sections_ok = false;
        } else {
          section_names_.reserve(shnum);
          for (const Section& s : sections_) {
            std::string name;
            if (s.name_off < shstr.size()) {
              const char* begin =
                  reinterpret_cast<const char*>(shstr.data() + s.name_off);
              size_t remain = shstr.size() - s.name_off;
              size_t len = 0;
              while (len < remain && begin[len] != '\0') ++len;
              name.assign(begin, len);
            }
            section_names_.push_back(std::move(name));
          }
        }
      }
    }
    if (!sections_ok) {
      sections_.clear();
      section_names_.clear();
    }
    sections_valid_ = sections_ok;
    return true;
  }

  const Section* FindSection(const char* name) const {
    for (size_t i = 0; i < sections_.size(); ++i) {
      if (section_names_[i] == name) return &sections_[i];
    }
    return nullptr;
  }
  int FindSectionIndex(const char* name) const {
    for (size_t i = 0; i < sections_.size(); ++i) {
      if (section_names_[i] == name) return static_cast<int>(i);
    }
    return -1;
  }
  bool ReadAt(uint64_t offset, void* out, size_t size) const {
    if (out == nullptr || size == 0 || offset > file_size_ ||
        size > file_size_ - offset) {
      return false;
    }
    std::ifstream file(path_, std::ios::binary);
    if (!file) return false;
    file.seekg(static_cast<std::streamoff>(offset));
    return static_cast<bool>(
        file.read(reinterpret_cast<char*>(out), static_cast<std::streamsize>(size)));
  }
  bool ReadSection(const Section* section, std::vector<uint8_t>* out) const {
    if (section == nullptr || out == nullptr) return false;
    if (section->size > (128ull << 20)) return false;
    out->resize(static_cast<size_t>(section->size));
    if (section->size == 0) return true;
    return ReadAt(section->offset, out->data(), out->size());
  }
  bool IsExecutableVaddr(uint64_t vaddr) const {
    for (const Segment& seg : segments_) {
      if ((seg.flags & 1u) != 0 && vaddr >= seg.vaddr &&
          vaddr < seg.vaddr + seg.filesz) {
        return true;
      }
    }
    return false;
  }
  // 供跳转表等只读常量校验：必须完整落在非可写 PT_LOAD 段内，避免 guest
  // 运行时改写表项后把直执行导向未验证目标。
  bool IsReadOnlyRange(uint64_t vaddr, uint64_t size) const {
    if (size == 0 || vaddr + size < vaddr) return false;
    for (const Segment& seg : segments_) {
      if (vaddr >= seg.vaddr && vaddr + size <= seg.vaddr + seg.filesz) {
        return (seg.flags & 2u) == 0;
      }
    }
    return false;
  }
  bool VaddrToFile(uint64_t vaddr, uint64_t* file_offset) const {
    for (const Segment& seg : segments_) {
      if (vaddr >= seg.vaddr && vaddr < seg.vaddr + seg.filesz) {
        if (file_offset != nullptr) {
          *file_offset = seg.offset + (vaddr - seg.vaddr);
        }
        return true;
      }
    }
    return false;
  }
  bool ReadVaddr(uint64_t vaddr, size_t size, std::vector<uint8_t>* out) const {
    uint64_t offset = 0;
    if (!VaddrToFile(vaddr, &offset)) return false;
    out->resize(size);
    return ReadAt(offset, out->data(), size);
  }
  uint64_t file_size() const { return file_size_; }
  const std::vector<Section>& sections() const { return sections_; }
  const std::vector<Segment>& segments() const { return segments_; }
  bool sections_valid() const { return sections_valid_; }
  uint64_t gnu_eh_frame_vaddr() const { return gnu_eh_frame_vaddr_; }
  uint64_t gnu_eh_frame_size() const { return gnu_eh_frame_size_; }
  uint64_t dynamic_vaddr() const { return dynamic_vaddr_; }
  uint64_t dynamic_size() const { return dynamic_size_; }

 private:
  std::string path_;
  uint64_t file_size_ = 0;
  uint64_t gnu_eh_frame_vaddr_ = 0;
  uint64_t gnu_eh_frame_size_ = 0;
  uint64_t dynamic_vaddr_ = 0;
  uint64_t dynamic_size_ = 0;
  bool sections_valid_ = false;
  std::vector<Section> sections_;
  std::vector<std::string> section_names_;
  std::vector<Segment> segments_;
};

const std::set<std::string>& PureMemoryImportWhitelist() {
  static const std::set<std::string> names = {
      "memcpy", "memset", "memmove", "memcmp", "strlen", "strnlen",
      "strcmp", "strncmp", "strchr", "strrchr", "memchr"};
  return names;
}


bool HasDefinedFunctionSymbol(const ElfReader& reader, const char* wanted) {
  const int dynsym_idx = reader.FindSectionIndex(".dynsym");
  if (dynsym_idx < 0) return false;
  const ElfReader::Section& dynsym = reader.sections()[dynsym_idx];
  if (dynsym.entsize < 24 || dynsym.link >= reader.sections().size()) {
    return false;
  }
  const ElfReader::Section& dynstr = reader.sections()[dynsym.link];
  std::vector<uint8_t> sym_data;
  std::vector<uint8_t> str_data;
  if (!reader.ReadSection(&dynsym, &sym_data) ||
      !reader.ReadSection(&dynstr, &str_data)) {
    return false;
  }
  struct Elf64Sym {
    uint32_t name;
    uint8_t info;
    uint8_t other;
    uint16_t shndx;
    uint64_t value;
    uint64_t size;
  };
  for (uint64_t off = 0; off + sizeof(Elf64Sym) <= sym_data.size();
       off += dynsym.entsize) {
    Elf64Sym sym{};
    std::memcpy(&sym, sym_data.data() + off, sizeof(sym));
    if (sym.shndx == 0) continue;
    const uint8_t type = sym.info & 0x0Fu;
    if (type != 2u && type != 10u) continue;
    if (sym.name >= str_data.size()) continue;
    const char* s = reinterpret_cast<const char*>(str_data.data() + sym.name);
    const size_t max_len = str_data.size() - sym.name;
    if (std::strncmp(s, wanted, max_len) == 0) return true;
  }
  return false;
}

struct PltImport {
  std::string name;
  uint64_t plt_offset = 0;
  uint64_t got_vaddr = 0;
};

std::vector<PltImport> ParsePltImportsFromSections(const ElfReader& reader) {
  std::vector<PltImport> result;
  const int rela_idx = reader.FindSectionIndex(".rela.plt");
  const int plt_idx = reader.FindSectionIndex(".plt");
  if (rela_idx < 0 || plt_idx < 0) return result;
  const ElfReader::Section& rela = reader.sections()[rela_idx];
  const ElfReader::Section& plt = reader.sections()[plt_idx];
  if (rela.link >= reader.sections().size() || rela.entsize < 24 ||
      plt.size < 32) {
    AUTO_LOGW("parse plt: bad rela/plt section");
    return result;
  }
  const ElfReader::Section& dynsym = reader.sections()[rela.link];
  if (dynsym.link >= reader.sections().size() || dynsym.entsize < 24) {
    AUTO_LOGW("parse plt: bad dynsym section");
    return result;
  }
  const ElfReader::Section& dynstr = reader.sections()[dynsym.link];
  std::vector<uint8_t> rela_data;
  std::vector<uint8_t> dynsym_data;
  std::vector<uint8_t> dynstr_data;
  std::vector<uint8_t> plt_data;
  if (!reader.ReadSection(&rela, &rela_data) ||
      !reader.ReadSection(&dynsym, &dynsym_data) ||
      !reader.ReadSection(&dynstr, &dynstr_data) ||
      !reader.ReadSection(&plt, &plt_data)) {
    AUTO_LOGW("parse plt: section read failed");
    return result;
  }
  auto string_from = [&](const std::vector<uint8_t>& data,
                         uint32_t offset) -> std::string {
    if (offset >= data.size()) return {};
    const char* begin = reinterpret_cast<const char*>(data.data() + offset);
    size_t max_len = std::min<size_t>(data.size() - offset, 256);
    size_t len = 0;
    while (len < max_len && begin[len] != '\0') ++len;
    return std::string(begin, len);
  };
  struct RelocTarget {
    uint64_t got_offset;
    std::string name;
    bool matched = false;
  };
  std::vector<RelocTarget> targets;
  std::unordered_map<uint64_t, size_t> targets_by_got;
  const uint64_t count = rela.size / rela.entsize;
  for (uint64_t i = 0; i < count; ++i) {
    const uint64_t entry = i * rela.entsize;
    if (entry + 24 > rela_data.size()) break;
    const uint64_t got_offset = ReadU64(rela_data.data() + entry);
    const uint64_t sym_index = ReadU64(rela_data.data() + entry + 8) >> 32;
    if (sym_index == 0 || sym_index * dynsym.entsize + 8 > dynsym_data.size()) {
      continue;
    }
    const uint32_t name_index =
        ReadU32(dynsym_data.data() + sym_index * dynsym.entsize);
    std::string name = string_from(dynstr_data, name_index);
    const size_t at = name.find('@');
    if (at != std::string::npos) name.resize(at);
    if (name.empty()) continue;
    // 只改 FUNC 类型导入（STT_FUNC=2 / STT_GNU_IFUNC=10）；数据符号走 GOT
    // 数据重定位，不能当 PLT 入口。
    const uint8_t sym_info =
        dynsym_data[sym_index * dynsym.entsize + 4];
    const uint8_t sym_type = sym_info & 0x0Fu;
    if (sym_type != 2u && sym_type != 10u) continue;
    targets.push_back({got_offset, std::move(name), false});
    targets_by_got[got_offset] = targets.size() - 1;
  }
  // PLT 条目尺寸并不固定：部分 Android lld 产物（例如启用 BTI 的
  // libc++_shared.so）使用 24 字节条目，其余为 16 字节。这里直接扫描
  // 标准 AArch64 PLT 指令序列：
  //   adrp x16, page; ldr x17, [x16, #got]; add x16, x16, #got; br x17
  // 并通过 adrp+ldr 折算出的 GOT 槽地址与 .rela.plt 的 r_offset 精确
  // 对应，完全不依赖头部大小/条目步长/重定位顺序，避免符号错配。
  const size_t plt_size = plt_data.size();
  for (size_t off = 0; off + 16 <= plt_size; off += 4) {
    const uint32_t w0 = ReadU32(plt_data.data() + off);
    if ((w0 & 0x9F00001Fu) != 0x90000010u) continue;  // adrp x16
    const uint32_t w1 = ReadU32(plt_data.data() + off + 4);
    if ((w1 & 0xFFC003FFu) != 0xF9400211u) continue;  // ldr x17,[x16,#imm]
    const uint32_t w2 = ReadU32(plt_data.data() + off + 8);
    if ((w2 & 0xFF8003FFu) != 0x91000210u) continue;  // add x16,x16,#imm
    const uint32_t w3 = ReadU32(plt_data.data() + off + 12);
    if (w3 != 0xD61F0220u) continue;                  // br x17
    const uint32_t immlo = (w0 >> 29) & 3u;
    const uint32_t immhi = (w0 >> 5) & 0x7FFFFu;
    int64_t imm21 = static_cast<int64_t>((immhi << 2) | immlo);
    if (imm21 & (1ll << 20)) imm21 -= (1ll << 21);
    const uint64_t pc_page = (plt.addr + off) & ~0xFFFULL;
    const uint64_t ldr_imm = static_cast<uint64_t>((w1 >> 10) & 0xFFFu) * 8u;
    const uint64_t got_target =
        pc_page + static_cast<uint64_t>(imm21 << 12) + ldr_imm;
    auto found = targets_by_got.find(got_target);
    if (found == targets_by_got.end()) continue;
    RelocTarget& target = targets[found->second];
    if (target.matched) continue;
    target.matched = true;
    result.push_back({target.name, plt.addr + off, got_target});
  }
  return result;
}

// 无有效 section table（加固库故意破坏 / 加密 section headers）时，用
// PT_DYNAMIC + PT_LOAD 还原 PLT 导入：DT_JMPREL/DT_PLTRELSZ 拿 RELA 表，
// DT_SYMTAB/DT_STRTAB 解析符号名，再在可执行段里扫描标准 AArch64 PLT
// 指令序列（adrp x16; ldr x17; add x16; br x17）反查 GOT 槽。完全基于
// program header，不依赖任何 section 名称或头部。
std::vector<PltImport> ParsePltImportsFromDynamic(const ElfReader& reader) {
  std::vector<PltImport> result;
  if (reader.dynamic_vaddr() == 0 || reader.dynamic_size() < 16) return result;
  std::vector<uint8_t> dyn;
  if (!reader.ReadVaddr(reader.dynamic_vaddr(),
                        static_cast<size_t>(std::min<uint64_t>(
                            reader.dynamic_size(), 64u << 10)), &dyn)) {
    return result;
  }
  uint64_t symtab = 0, strtab = 0, strsz = 0, jmprel = 0, pltrelsz = 0;
  uint64_t pltrel = 7;  // DT_RELA
  for (size_t off = 0; off + 16 <= dyn.size(); off += 16) {
    const int64_t tag = static_cast<int64_t>(ReadU64(dyn.data() + off));
    const uint64_t val = ReadU64(dyn.data() + off + 8);
    if (tag == 0) break;
    switch (tag) {
      case 5: strtab = val; break;     // DT_STRTAB
      case 6: symtab = val; break;     // DT_SYMTAB
      case 10: strsz = val; break;     // DT_STRSZ
      case 23: jmprel = val; break;    // DT_JMPREL
      case 2: pltrelsz = val; break;   // DT_PLTRELSZ
      case 20: pltrel = val; break;    // DT_PLTREL
      default: break;
    }
  }
  if (symtab == 0 || strtab == 0 || jmprel == 0 || pltrelsz < 24 ||
      pltrel != 7 || strsz == 0 || strsz > (4ull << 20) ||
      pltrelsz > (4ull << 20)) {
    AUTO_LOGW("parse plt dynamic: missing/unsupported tags");
    return result;
  }
  std::vector<uint8_t> strtab_data;
  std::vector<uint8_t> rela_data;
  if (!reader.ReadVaddr(strtab, static_cast<size_t>(strsz), &strtab_data) ||
      !reader.ReadVaddr(jmprel, static_cast<size_t>(pltrelsz), &rela_data)) {
    AUTO_LOGW("parse plt dynamic: strtab/rela read failed");
    return result;
  }
  auto string_at = [&](uint32_t offset) -> std::string {
    if (offset >= strtab_data.size()) return {};
    const char* begin =
        reinterpret_cast<const char*>(strtab_data.data() + offset);
    size_t max_len =
        std::min<size_t>(strtab_data.size() - offset, 256);
    size_t len = 0;
    while (len < max_len && begin[len] != '\0') ++len;
    return std::string(begin, len);
  };
  struct RelocTarget {
    uint64_t got_offset;
    std::string name;
    bool matched = false;
  };
  std::vector<RelocTarget> targets;
  std::unordered_map<uint64_t, size_t> targets_by_got;
  const uint64_t count = pltrelsz / 24;
  for (uint64_t i = 0; i < count; ++i) {
    const uint64_t entry = i * 24;
    if (entry + 24 > rela_data.size()) break;
    const uint64_t got_offset = ReadU64(rela_data.data() + entry);
    const uint64_t sym_index = ReadU64(rela_data.data() + entry + 8) >> 32;
    if (sym_index == 0 || sym_index > 500000) continue;
    uint64_t sym_off = 0;
    if (!reader.VaddrToFile(symtab + sym_index * 24, &sym_off)) continue;
    uint8_t sym[24] = {};
    if (!reader.ReadAt(sym_off, sym, sizeof(sym))) continue;
    const uint32_t name_index = ReadU32(sym);
    std::string name = string_at(name_index);
    const size_t at = name.find('@');
    if (at != std::string::npos) name.resize(at);
    if (name.empty()) continue;
    const uint8_t sym_type = sym[4] & 0x0Fu;
    if (sym_type != 2u && sym_type != 10u) continue;
    targets.push_back({got_offset, std::move(name), false});
    targets_by_got[got_offset] = targets.size() - 1;
  }
  if (targets.empty()) return result;
  for (const ElfReader::Segment& seg : reader.segments()) {
    if ((seg.flags & 1u) == 0 || seg.filesz < 16 ||
        seg.filesz > (64ull << 20)) {
      continue;
    }
    std::vector<uint8_t> code(static_cast<size_t>(seg.filesz));
    if (!reader.ReadAt(seg.offset, code.data(), code.size())) continue;
    for (size_t off = 0; off + 16 <= code.size(); off += 4) {
      const uint32_t w0 = ReadU32(code.data() + off);
      if ((w0 & 0x9F00001Fu) != 0x90000010u) continue;  // adrp x16
      const uint32_t w1 = ReadU32(code.data() + off + 4);
      if ((w1 & 0xFFC003FFu) != 0xF9400211u) continue;  // ldr x17,[x16,#imm]
      const uint32_t w2 = ReadU32(code.data() + off + 8);
      if ((w2 & 0xFF8003FFu) != 0x91000210u) continue;  // add x16,x16,#imm
      const uint32_t w3 = ReadU32(code.data() + off + 12);
      if (w3 != 0xD61F0220u) continue;                  // br x17
      const uint32_t immlo = (w0 >> 29) & 3u;
      const uint32_t immhi = (w0 >> 5) & 0x7FFFFu;
      int64_t imm21 = static_cast<int64_t>((immhi << 2) | immlo);
      if (imm21 & (1ll << 20)) imm21 -= (1ll << 21);
      const uint64_t pc_vaddr = seg.vaddr + off;
      const uint64_t pc_page = pc_vaddr & ~0xFFFULL;
      const uint64_t ldr_imm = static_cast<uint64_t>((w1 >> 10) & 0xFFFu) * 8u;
      const uint64_t got_target =
          pc_page + static_cast<uint64_t>(imm21 << 12) + ldr_imm;
      auto found = targets_by_got.find(got_target);
      if (found == targets_by_got.end()) continue;
      RelocTarget& target = targets[found->second];
      if (target.matched) continue;
      target.matched = true;
      result.push_back({target.name, pc_vaddr, got_target});
    }
  }
  std::sort(result.begin(), result.end(),
            [](const PltImport& a, const PltImport& b) {
              return a.plt_offset < b.plt_offset;
            });
  return result;
}

std::vector<PltImport> ParsePltImports(const ElfReader& reader) {
  if (reader.sections_valid()) {
    std::vector<PltImport> parsed = ParsePltImportsFromSections(reader);
    if (!parsed.empty()) return parsed;
  }
  return ParsePltImportsFromDynamic(reader);
}

// 解析 .eh_frame：CIE/FDE 指针编码按 DW_EH_PE_* 解码，FDE 给出精确函数
// [start, start+size) 边界。只在模块首次出现热点候选时调用一次。
bool ParseEhFrameFunctions(const ElfReader& reader,
                           std::vector<std::pair<uint32_t, uint32_t>>* out) {
  std::vector<uint8_t> data;
  uint64_t section_vaddr = 0;
  const ElfReader::Section* eh = reader.FindSection(".eh_frame");
  if (eh != nullptr && eh->size != 0 && eh->size <= (64ull << 20)) {
    if (!reader.ReadSection(eh, &data)) return false;
    section_vaddr = eh->addr;
  } else {
    // section table 缺失/损坏时，通过 PT_GNU_EH_FRAME 的 .eh_frame_hdr
    // 读取 eh_frame_ptr，再从该 vaddr 向后扫描 .eh_frame 记录直到终止项。
    if (reader.gnu_eh_frame_vaddr() == 0 || reader.gnu_eh_frame_size() < 4) {
      return false;
    }
    std::vector<uint8_t> hdr;
    if (!reader.ReadVaddr(
            reader.gnu_eh_frame_vaddr(),
            static_cast<size_t>(std::min<uint64_t>(reader.gnu_eh_frame_size(),
                                                  64u << 10)),
            &hdr) ||
        hdr.size() < 4 || hdr[0] != 1) {
      return false;
    }
    auto decode_hdr_ptr = [&](uint8_t enc, size_t field_off,
                              uint64_t* out) -> bool {
      const uint8_t fmt = enc & 0x0Fu;
      const uint8_t app = enc & 0x70u;
      const size_t p = field_off;
      uint64_t uval = 0;
      int64_t sval = 0;
      bool is_signed = false;
      switch (fmt) {
        case 0x00:
        case 0x04:
          if (p + 8 > hdr.size()) return false;
          uval = ReadU64(hdr.data() + p);
          sval = static_cast<int64_t>(uval);
          break;
        case 0x0C:
          if (p + 8 > hdr.size()) return false;
          sval = static_cast<int64_t>(ReadU64(hdr.data() + p));
          uval = static_cast<uint64_t>(sval);
          is_signed = true;
          break;
        case 0x02:
        case 0x0A:
          if (p + 2 > hdr.size()) return false;
          uval = ReadU16(hdr.data() + p);
          sval = fmt == 0x0A ? static_cast<int16_t>(uval)
                             : static_cast<int64_t>(uval);
          is_signed = fmt == 0x0A;
          break;
        case 0x03:
        case 0x0B:
          if (p + 4 > hdr.size()) return false;
          uval = ReadU32(hdr.data() + p);
          sval = fmt == 0x0B ? static_cast<int32_t>(uval)
                             : static_cast<int64_t>(uval);
          is_signed = fmt == 0x0B;
          break;
        default:
          return false;
      }
      if (app == 0x00) {
        *out = is_signed ? static_cast<uint64_t>(sval) : uval;
        return true;
      }
      if (app == 0x10) {
        const int64_t base =
            static_cast<int64_t>(reader.gnu_eh_frame_vaddr() + field_off);
        const int64_t delta =
            is_signed ? sval : static_cast<int64_t>(uval);
        *out = static_cast<uint64_t>(base + delta);
        return true;
      }
      return false;
    };
    uint64_t eh_ptr = 0;
    if (!decode_hdr_ptr(hdr[1], 4, &eh_ptr) || eh_ptr == 0) return false;
    uint64_t seg_end = 0;
    for (const ElfReader::Segment& seg : reader.segments()) {
      const uint64_t vaddr_end = seg.vaddr + seg.filesz;
      if (eh_ptr >= seg.vaddr && eh_ptr < vaddr_end) {
        seg_end = vaddr_end;
        break;
      }
    }
    if (seg_end <= eh_ptr || seg_end - eh_ptr > (64ull << 20)) return false;
    if (!reader.ReadVaddr(eh_ptr, static_cast<size_t>(seg_end - eh_ptr),
                          &data)) {
      return false;
    }
    section_vaddr = eh_ptr;
  }

  auto decode_pointer = [&](uint8_t enc, uint64_t field_off, const uint8_t* d,
                            size_t end, size_t* pos, uint64_t* out) -> bool {
    const uint8_t fmt = enc & 0x0Fu;
    const uint8_t app = enc & 0x70u;
    size_t p = *pos;
    uint64_t uval = 0;
    int64_t sval = 0;
    bool is_signed = false;
    switch (fmt) {
      case 0x00:  // absptr (64-bit target)
      case 0x04:  // udata8
        if (p + 8 > end) return false;
        uval = ReadU64(d + p);
        sval = static_cast<int64_t>(uval);
        p += 8;
        break;
      case 0x0C:  // sdata8
        if (p + 8 > end) return false;
        sval = static_cast<int64_t>(ReadU64(d + p));
        uval = static_cast<uint64_t>(sval);
        is_signed = true;
        p += 8;
        break;
      case 0x02:  // udata2
        if (p + 2 > end) return false;
        uval = ReadU16(d + p);
        sval = static_cast<int64_t>(uval);
        p += 2;
        break;
      case 0x0A:  // sdata2
        if (p + 2 > end) return false;
        sval = static_cast<int16_t>(ReadU16(d + p));
        uval = static_cast<uint64_t>(sval);
        is_signed = true;
        p += 2;
        break;
      case 0x03:  // udata4
        if (p + 4 > end) return false;
        uval = ReadU32(d + p);
        sval = static_cast<int64_t>(uval);
        p += 4;
        break;
      case 0x0B:  // sdata4
        if (p + 4 > end) return false;
        sval = static_cast<int32_t>(ReadU32(d + p));
        uval = static_cast<uint64_t>(sval);
        is_signed = true;
        p += 4;
        break;
      case 0x01:  // uleb128
        if (!ReadUleb(d, end, &p, &uval)) return false;
        sval = static_cast<int64_t>(uval);
        break;
      case 0x09:  // sleb128
        if (!ReadSleb(d, end, &p, &sval)) return false;
        uval = static_cast<uint64_t>(sval);
        is_signed = true;
        break;
      default:
        return false;
    }
    *pos = p;
    if (app == 0x00) {
      *out = is_signed ? static_cast<uint64_t>(sval) : uval;
      return true;
    }
    if (app == 0x10) {  // pcrel: base 是字段所在地址
      const int64_t field_vaddr =
          static_cast<int64_t>(section_vaddr + field_off);
      const int64_t delta = is_signed ? sval : static_cast<int64_t>(uval);
      *out = static_cast<uint64_t>(field_vaddr + delta);
      return true;
    }
    // datarel/textrel 在 .eh_frame 中少见且基址约定依实现而异，保守拒绝。
    return false;
  };

  struct CieInfo {
    uint8_t ptr_enc = 0;
  };
  std::unordered_map<uint64_t, CieInfo> cies;
  size_t pos = 0;
  size_t parsed_fdes = 0;
  while (pos + 4 <= data.size()) {
    const size_t record_start = pos;
    uint32_t len = ReadU32(data.data() + pos);
    pos += 4;
    if (len == 0) break;  // 终止记录
    size_t content_start = pos;
    size_t end = 0;
    if (len == 0xFFFFFFFFu) {
      if (pos + 8 > data.size()) break;
      const uint64_t ext = ReadU64(data.data() + pos);
      pos += 8;
      if (ext == 0 || ext > (64ull << 20)) break;
      content_start = pos;
      if (ext > data.size() - content_start) break;
      end = content_start + static_cast<size_t>(ext);
    } else {
      if (len > data.size() - pos) break;
      end = pos + len;
    }
    if (end - content_start < 4) break;
    const uint32_t id = ReadU32(data.data() + content_start);
    if (id == 0) {
      // CIE
      size_t p = content_start + 4;
      if (p >= end) break;
      const uint8_t version = data[p++];
      if (version != 1 && version != 3 && version != 4) break;
      std::string aug;
      while (p < end && data[p] != '\0') {
        if (aug.size() < 32) aug.push_back(static_cast<char>(data[p]));
        ++p;
      }
      if (p >= end) break;
      ++p;  // NUL
      uint64_t code_align = 0;
      int64_t data_align = 0;
      if (!ReadUleb(data.data(), end, &p, &code_align) ||
          !ReadSleb(data.data(), end, &p, &data_align)) {
        break;
      }
      if (version == 4) {
        if (p + 2 > end) break;
        p += 2;  // address_size, segment_selector_size
      }
      if (version == 1) {
        if (p >= end) break;
        ++p;  // return_address_register byte
      } else {
        uint64_t ret = 0;
        if (!ReadUleb(data.data(), end, &p, &ret)) break;
      }
      CieInfo cie;
      if (!aug.empty() && aug[0] == 'z') {
        uint64_t aug_len = 0;
        if (!ReadUleb(data.data(), end, &p, &aug_len)) break;
        if (aug_len > end - p) break;
        const size_t aug_end = p + static_cast<size_t>(aug_len);
        for (size_t i = 1; i < aug.size(); ++i) {
          const char c = aug[i];
          if (c == 'L') {
            if (p >= aug_end) break;
            ++p;  // LSDA pointer encoding
          } else if (c == 'P') {
            if (p >= aug_end) break;
            const uint8_t penc = data[p++];
            uint64_t ignored = 0;
            if (!decode_pointer(penc, p, data.data(), aug_end, &p,
                                &ignored)) {
              p = aug_end;
              break;
            }
          } else if (c == 'R') {
            if (p >= aug_end) break;
            cie.ptr_enc = data[p++];
          } else if (c == 'S' || c == 'B') {
            // 无附加数据
          } else {
            break;
          }
        }
        p = aug_end;
      } else if (!aug.empty() && aug != "eh") {
        break;
      }
      cies[record_start] = cie;
      pos = end;
      continue;
    }
    // FDE
    const size_t field_off = content_start;
    if (id > field_off || field_off - id > data.size()) {
      pos = end;
      continue;
    }
    const uint64_t cie_off = field_off - id;
    auto cie_it = cies.find(cie_off);
    if (cie_it == cies.end()) {
      pos = end;
      continue;
    }
    const uint8_t ptr_enc = cie_it->second.ptr_enc;
    size_t p = content_start + 4;
    uint64_t pc_begin = 0;
    if (!decode_pointer(ptr_enc, p, data.data(), end, &p, &pc_begin)) {
      pos = end;
      continue;
    }
    const uint8_t range_enc = ptr_enc & 0x0Fu;
    uint64_t pc_range = 0;
    if (!decode_pointer(range_enc, 0, data.data(), end, &p, &pc_range)) {
      pos = end;
      continue;
    }
    if (pc_begin != 0 && pc_range != 0 && pc_range <= 0x7FFFFFFFull &&
        pc_begin <= 0xFFFFFFFFull) {
      out->emplace_back(static_cast<uint32_t>(pc_begin),
                        static_cast<uint32_t>(pc_range));
      ++parsed_fdes;
      if (parsed_fdes > 400000) break;
    }
    pos = end;
  }
  if (out->empty()) return false;
  std::sort(out->begin(), out->end());
  out->erase(std::unique(out->begin(), out->end(),
                         [](const auto& a, const auto& b) {
                           return a.first == b.first;
                         }),
             out->end());
  return true;
}

inline int64_t SignExtend(uint64_t value, unsigned bits) {
  const uint64_t sign = 1ULL << (bits - 1);
  return static_cast<int64_t>((value ^ sign) - sign);
}

// 解码 ADR Xd, label（返回模块内相对地址）。仅支持标准 ADR 编码。
inline bool DecodeAdr(uint32_t pc, uint32_t word, uint32_t* out) {
  if (out == nullptr || (word & 0x9F000000u) != 0x10000000u) return false;
  const uint32_t immlo = (word >> 29) & 3u;
  const uint32_t immhi = (word >> 5) & 0x7FFFFu;
  const int64_t imm = SignExtend((static_cast<uint64_t>(immhi) << 2) | immlo, 21);
  const int64_t target = static_cast<int64_t>(pc) + imm;
  if (target < 0 || target > 0xFFFFFFFFll) return false;
  *out = static_cast<uint32_t>(target);
  return true;
}

// 解码 32 位逻辑立即数（AND/ORR/EOR 立即数使用），用于识别 clang 为
// switch 索引生成的 `and wIdx, wSrc, #mask` 上界。
inline bool DecodeLogicalImm32(uint32_t n, uint32_t immr, uint32_t imms,
                               uint32_t* out) {
  if (out == nullptr || n != 0) return false;
  const uint32_t combined = (~imms) & 0x3Fu;
  int len = 0;
  for (int bit = 5; bit >= 0; --bit) {
    if ((combined >> bit) & 1u) {
      len = bit;
      break;
    }
  }
  if (len < 1) return false;
  const uint32_t esize = 1u << len;
  const uint32_t levels = esize - 1u;
  const uint32_t s = imms & levels;
  const uint32_t r = immr & levels;
  if (s == levels) return false;  // 保留编码（全 1）
  uint64_t welem = (s + 1u >= 32u) ? 0xFFFFFFFFull : ((1ull << (s + 1u)) - 1ull);
  // 在 esize 位宽内循环右移 r 位。
  const uint64_t mask = (esize >= 64u) ? ~0ull : ((1ull << esize) - 1ull);
  if (r != 0) {
    welem = ((welem >> r) | ((welem << (esize - r)) & mask)) & mask;
  }
  uint32_t result = 0;
  for (uint32_t shift = 0; shift < 32u; shift += esize) {
    result |= static_cast<uint32_t>(welem << shift);
  }
  *out = result;
  return true;
}

}  // namespace

struct DirectGuestAutoOptimizer::Impl {
  struct FunctionRange {
    uint32_t start = 0;
    uint32_t size = 0;
  };
  struct ModuleInfo {
    uint64_t base = 0;
    uint64_t mapped_size = 0;
    std::string path;
    std::string short_name;
    std::unordered_map<std::string, uint64_t> plt_imports;
    std::unordered_set<uint64_t> patched_plt_offsets;
    // 导入目标为 guest 模块内函数（只读 GOT 解析得到）的 PLT 入口。
    // 这些 PLT 不动桩，只记录解析目标，后续静态分析可按需把被调函数纳入直执行。
    std::unordered_map<uint64_t, uint64_t> guest_plt_targets;
    ElfReader reader;
    bool reader_valid = false;
    bool module_direct = false;
    // 整模块直执行判定失败（如运行时代码生成/自修改）的模块不允许热点页
    // 局部提升：页内原生代码可能直接跳转到同模块其它尚未映射为可执行的页，
    // 或运行期改写代码。整库保持 JIT 才能保证语义与可执行权限一致。
    bool direct_blocked = false;
    bool funcs_tried = false;
    bool funcs_loaded = false;
    std::vector<FunctionRange> functions;  // 已按 start 升序去重
    std::unordered_set<uint32_t> analyzed_entries;
    std::unordered_set<uint64_t> enabled_pages;
    // 仅在确认整模块可直执行后才写入 PLT；跳过直执行的模块保持原生态
    // PLT/GOT，交给 JIT/解释器按普通外部 token 路径处理。
    std::vector<std::pair<uint64_t, void*>> pending_raw_imports;
    std::vector<std::pair<uint64_t, uint64_t>> pending_compat_imports;
    size_t pending_import_total = 0;
    size_t pending_unresolved_imports = 0;
    std::unordered_map<uint32_t, std::vector<uint8_t>> code_cache;
    size_t reject_logs = 0;
    size_t promoted = 0;

    const FunctionRange* FindByStart(uint32_t offset) const {
      auto it = std::upper_bound(
          functions.begin(), functions.end(), offset,
          [](uint32_t v, const FunctionRange& f) { return v < f.start; });
      if (it != functions.end() && it->start == offset) return &*it;
      return nullptr;
    }
    const FunctionRange* FindContaining(uint32_t offset) const {
      auto it = std::upper_bound(
          functions.begin(), functions.end(), offset,
          [](uint32_t v, const FunctionRange& f) { return v < f.start; });
      if (it == functions.begin()) return nullptr;
      --it;
      if (offset >= it->start && offset < it->start + it->size) return &*it;
      return nullptr;
    }
  };

  struct PromoteBudget {
    std::set<uint64_t> page_offsets;  // 绝对 guest 虚拟地址页
    int functions = 0;
    int instructions = 0;
  };

  explicit Impl(NativeRuntime* runtime_in) : runtime(runtime_in) {}

  bool ModuleBounds(uint64_t base, uint64_t* mapped_size) const {
    if (runtime == nullptr || mapped_size == nullptr) return false;
    std::lock_guard<ForkSafeRecursiveMutex> lock(runtime->module_mutex_);
    for (const auto& module : runtime->modules_) {
      if (module != nullptr && module->base() == base) {
        *mapped_size = module->mapped_size();
        return true;
      }
    }
    return false;
  }

  static bool ModuleDirectEnabled() {
#if defined(__ANDROID__)
    static const bool enabled = [] {
      char value[PROP_VALUE_MAX] = {};
      if (__system_property_get("debug.nestvm.moduledirect", value) > 0) {
        return value[0] != '0';
      }
      return true;
    }();
    return enabled;
#else
    return false;
#endif
  }

  static const char* ModuleDirectForbiddenInstruction(uint32_t w) {
    if ((w & 0xFFE0001Fu) == 0xD4000001u) return "svc";
    if ((w & 0xFFE0001Fu) == 0xD4000003u) return "smc";
    if ((w & 0xFFE0001Fu) == 0xD4400000u) return "hlt";
    if ((w & 0xFFFFFFE0u) == 0xD51BD040u) return "msr-tpidr";
    if ((w & 0xFFFFFFE0u) == 0xD53BD060u) return "mrs-tpidrro";
    return nullptr;
  }

  bool ReplaceModuleDataTokens(ModuleInfo& module, size_t* replaced,
                               std::string* error) {
    if (replaced != nullptr) *replaced = 0;
    std::vector<uint64_t> patch_addrs;
    std::vector<uint64_t> patch_tokens;
    std::vector<uint64_t> patch_code_targets;
    std::vector<uint64_t> patch_code_addrs;
    const uint64_t mod_end = module.base + module.mapped_size;
    const std::vector<GuestRange> ranges =
        runtime->address_space().SnapshotRanges();
    constexpr size_t kChunk = 64 * 1024;
    std::vector<uint8_t> buffer(kChunk);
    for (const GuestRange& range : ranges) {
      if (range.end <= module.base || range.begin >= mod_end) continue;
      if ((range.protection & PROT_READ) == 0) continue;
      // 只扫描数据/只读段：代码页里偶然出现的 8 字节字面量不能被当作指针改写。
      if ((range.protection & PROT_EXEC) != 0) continue;
      uint64_t begin = std::max<uint64_t>(range.begin, module.base);
      uint64_t end = std::min<uint64_t>(range.end, mod_end);
      begin = (begin + 7u) & ~uint64_t{7};
      for (uint64_t cursor = begin; cursor + 8 <= end;) {
        size_t want = static_cast<size_t>(
            std::min<uint64_t>(kChunk, end - cursor));
        if (!runtime->ReadGuestRange(cursor, buffer.data(), want)) break;
        for (size_t off = 0; off + 8 <= want; off += 8) {
          uint64_t value = 0;
          std::memcpy(&value, buffer.data() + off, sizeof(value));
          if (IsExternalThunkAddress(value) &&
              runtime->IsKnownExternalToken(value)) {
            patch_addrs.push_back(cursor + off);
            patch_tokens.push_back(value);
          } else if (runtime->IsNonDirectGuestCodePointer(value)) {
            patch_code_addrs.push_back(cursor + off);
            patch_code_targets.push_back(value);
          }
        }
        cursor += want;
      }
    }
    if (patch_addrs.empty() && patch_code_addrs.empty()) return true;
    std::vector<uint64_t> stubs;
    std::string stub_error;
    if (!patch_tokens.empty() &&
        !runtime->EnsureExternalGuestStubs(patch_tokens, &stubs, &stub_error)) {
      if (error != nullptr) *error = "external stub: " + stub_error;
      return false;
    }
    size_t ok = 0;
    size_t failed = 0;
    for (size_t i = 0; i < patch_addrs.size(); ++i) {
      const uint64_t stub = i < stubs.size() ? stubs[i] : 0;
      if (stub == 0 || !runtime->WriteGuestU64(patch_addrs[i], stub)) {
        ++failed;
      } else {
        ++ok;
      }
    }
    for (size_t i = 0; i < patch_code_addrs.size(); ++i) {
      const uint64_t stub =
          runtime->EnsureDirectGuestCallStub(patch_code_targets[i]);
      if (stub == 0 || !runtime->WriteGuestU64(patch_code_addrs[i], stub)) {
        ++failed;
      } else {
        ++ok;
      }
    }
    if (replaced != nullptr) *replaced = ok;
    if (failed != 0) {
      if (error != nullptr) {
        *error = "token/callable patch failed=" + std::to_string(failed);
      }
      return false;
    }
    return true;
  }

  // 整模块直执行：匹配 .eh_frame 且可执行段全为纯 RX、函数体内无 svc/smc/
  // brk/hlt/tpidr 写入等危险指令的普通 guest 原生库，把所有可执行页原子快照
  // 为 RX 并登记全部 FDE 函数入口/PLT stub。无 .eh_frame 的加固/混淆库
  // （运行时解密、自定义字节码分派）自然留在 JIT，不针对库名特判。
  bool TryEnableModuleDirect(uint64_t module_base, ModuleInfo& module) {
    if (module.module_direct) return true;
    if (!ModuleDirectEnabled()) return false;
    if (!module.reader_valid) return false;
    if (!EnsureFunctions(module)) {
      AUTO_LOGI("module %s moduledirect=skip reason=no-eh_frame",
                module.short_name.c_str());
      return false;
    }
    // 运行时自生成代码的库会自带缓存刷新助手（__clear_cache /
    // __aarch64_sync_cache_range）并依赖可执行 mmap/mprotect：它们把机器码写进
    // mmap 后直接跳转，这段代码不在模块 FDE/PLT 重写范围内，且按 guest TLS
    // 语义运行。整库直执行会读到宿主 TLS 并跳到无效地址（实测 SIGBUS），
    // 因此这类库统一留在 JIT（由 VM 完整模拟）。
    // 只按运行时行为特征（缓存刷新助手 + 可执行映射）判定，不按库名。
    {
      bool has_mmap = false, has_mprotect = false, has_cache_flush = false;
      bool has_memfd = false;
      for (const PltImport& item : ParsePltImports(module.reader)) {
        if (item.name == "mmap" || item.name == "mmap64") has_mmap = true;
        else if (item.name == "mprotect") has_mprotect = true;
        else if (item.name == "memfd_create") has_memfd = true;
        else if (item.name == "__clear_cache" ||
                 item.name == "__aarch64_sync_cache_range") {
          has_cache_flush = true;
        }
      }
      if (!has_cache_flush &&
          (HasDefinedFunctionSymbol(module.reader, "__clear_cache") ||
           HasDefinedFunctionSymbol(module.reader,
                                    "__aarch64_sync_cache_range"))) {
        has_cache_flush = true;
      }
      if (has_mmap && has_mprotect && (has_cache_flush || has_memfd)) {
        AUTO_LOGI("module %s moduledirect=skip reason=runtime-codegen",
                  module.short_name.c_str());
        module.direct_blocked = true;
        return false;
      }
    }
    bool saw_exec = false;
    std::vector<std::pair<uint64_t, uint64_t>> exec_segments;
    for (const ElfReader::Segment& seg : module.reader.segments()) {
      if ((seg.flags & 1u) == 0) continue;
      saw_exec = true;
      if ((seg.flags & 2u) != 0) {
        AUTO_LOGI("module %s moduledirect=skip reason=W+X",
                  module.short_name.c_str());
        module.direct_blocked = true;
        return false;
      }
      if (seg.memsz == 0) continue;
      if (seg.vaddr + seg.memsz > module.mapped_size) {
        AUTO_LOGI("module %s moduledirect=skip reason=segment-bounds",
                  module.short_name.c_str());
        return false;
      }
      exec_segments.emplace_back(seg.vaddr, seg.vaddr + seg.memsz);
    }
    if (!saw_exec) return false;
    // 扫描每个 FDE 函数范围，防止把未模拟特权/系统指令带进直执行。
    // guest 模块镜像始终映射在宿主地址空间内且整段可读，直接按 4 字节扫描，
    // 避免每个小函数一次 ReadGuestRange 的锁/查表/拷贝开销（十万函数级大库
    // 以前逐函数拷贝耗时数秒）。
    const auto t_scan_begin = std::chrono::steady_clock::now();
    size_t scanned_functions = 0;
    size_t scanned_words = 0;
    // 加固库的无效/反调试死代码里常见 svc / smc / hlt（例如安全 SDK 的
    // 混淆函数：整个库只有 1 条 hlt 也足以让整库退回 JIT）。这些指令在
    // 正常路径上不可达（JIT 也没有注册 svc handler），但若直接执行到会触发
    // 宿主内核系统调用或非法指令。快照前把它们就地替换为安全等价的单条
    // 指令：svc/smc -> movn x0,#37 (-ENOSYS)，hlt -> nop。仅改写 FDE 函数
    // 范围内的指令槽，不改代码段中的字面量池之外的数据段；tpidr 语义相关
    // 指令仍保持跳过。
    std::vector<std::pair<uint32_t, uint32_t>> code_patches;
    constexpr uint32_t kPatchEnosys = 0x928004A0u;  // movn x0, #37 => -ENOSYS
    constexpr uint32_t kPatchNop = 0xD503201Fu;
    const uint8_t* module_mem =
        reinterpret_cast<const uint8_t*>(module.base);
    for (const FunctionRange& fn : module.functions) {
      uint64_t seg_end = 0;
      for (const auto& seg : exec_segments) {
        if (fn.start >= seg.first && fn.start < seg.second) {
          seg_end = seg.second;
          break;
        }
      }
      if (seg_end == 0) continue;
      const uint64_t fn_limit =
          std::min<uint64_t>(static_cast<uint64_t>(fn.start) + fn.size,
                             seg_end);
      if (fn_limit <= fn.start) continue;
      ++scanned_functions;
      const uint32_t fn_bytes =
          static_cast<uint32_t>((fn_limit - fn.start) & ~uint64_t{3});
      scanned_words += fn_bytes / 4u;
      const uint8_t* fn_code = module_mem + fn.start;
      for (uint32_t off = 0; off + 4u <= fn_bytes; off += 4u) {
        uint32_t word = 0;
        std::memcpy(&word, fn_code + off, sizeof(word));
        const char* forbidden = ModuleDirectForbiddenInstruction(word);
        if (forbidden != nullptr) {
          uint32_t replacement = 0;
          if (std::strcmp(forbidden, "hlt") == 0) {
            replacement = kPatchNop;
          } else if (std::strcmp(forbidden, "svc") == 0 ||
                     std::strcmp(forbidden, "smc") == 0) {
            replacement = kPatchEnosys;
          } else {
            AUTO_LOGI("module %s moduledirect=skip reason=forbidden:%s fn=0x%x off=0x%x word=0x%08x",
                      module.short_name.c_str(), forbidden, fn.start,
                      fn.start + off, word);
            return false;
          }
          code_patches.emplace_back(fn.start + off, replacement);
        }
      }
    }
    const auto t_scan_end = std::chrono::steady_clock::now();
    const long long scan_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        t_scan_end - t_scan_begin).count();
    if (scanned_functions == 0) {
      AUTO_LOGI("module %s moduledirect=skip reason=no-exec-functions",
                module.short_name.c_str());
      return false;
    }
    if (!code_patches.empty()) {
      const uint64_t host_page = static_cast<uint64_t>(::sysconf(_SC_PAGESIZE));
      std::vector<uint64_t> patch_pages;
      for (const auto& patch : code_patches) {
        const uint64_t page =
            (module_base + patch.first) & ~(host_page - 1);
        if (std::find(patch_pages.begin(), patch_pages.end(), page) ==
            patch_pages.end()) {
          patch_pages.push_back(page);
        }
      }
      bool protect_ok = true;
      std::string protect_error;
      for (uint64_t page : patch_pages) {
        if (!runtime->address_space().Protect(
                page, static_cast<size_t>(host_page),
                PROT_READ | PROT_WRITE, &protect_error)) {
          protect_ok = false;
          break;
        }
      }
      bool patch_ok = protect_ok;
      if (patch_ok) {
        for (const auto& patch : code_patches) {
          if (!runtime->address_space().WriteU32(module_base + patch.first,
                                                 patch.second)) {
            AUTO_LOGW("module %s sanitize patch write failed off=0x%llx word=0x%08x",
                      module.short_name.c_str(),
                      static_cast<unsigned long long>(patch.first), patch.second);
            patch_ok = false;
            break;
          }
        }
      } else {
        AUTO_LOGW("module %s sanitize protect failed: %s",
                  module.short_name.c_str(), protect_error.c_str());
      }
      for (uint64_t page : patch_pages) {
        std::string restore_error;
        runtime->address_space().Protect(
            page, static_cast<size_t>(host_page),
            PROT_READ | PROT_EXEC, &restore_error);
      }
      if (!patch_ok) {
        // 代码页受保护/自解密模块无法完成整模块净化，后续也不做函数级
        // 热提升：逐页快照会在运行时改写代码或校验页内容时产生不一致。
        module.direct_blocked = true;
        AUTO_LOGW("module %s moduledirect=skip reason=sanitize-write-failed",
                  module.short_name.c_str());
        return false;
      }
#if defined(__aarch64__)
      for (const auto& seg : exec_segments) {
        __builtin___clear_cache(
            reinterpret_cast<char*>(module_base + seg.first),
            reinterpret_cast<char*>(module_base + seg.second));
      }
#endif
    }
    // 只有在通过上面的可直执行性检查后才改写 PLT：若模块最终留在
    // JIT（例如含 hlt 的运行时解密库），它必须继续使用原始 guest PLT，
    // 否则会跳到仅直执行可用的宿主 stub 地址，JIT 取指会越界崩溃。
    const auto t_import_begin = std::chrono::steady_clock::now();
    // 先校验 raw 目标（非空且在本模块范围内），再动 PLT；compat 导入桥接
    // 失败时模块必须保持原始 guest PLT，不能被前面 raw import 改写残留。
    bool raw_precheck_ok = true;
    for (const auto& raw_item : module.pending_raw_imports) {
      if (raw_item.second == nullptr ||
          raw_item.first < module_base ||
          raw_item.first + 16 > module_base + module.mapped_size) {
        raw_precheck_ok = false;
        break;
      }
    }
    if (!raw_precheck_ok) {
      AUTO_LOGW("module %s raw imports precheck failed during direct enable",
                module.short_name.c_str());
      return false;
    }
    std::string compat_error;
    bool compat_ok =
        module.pending_compat_imports.empty() ||
        runtime->EnableDirectGuestExternalImports(
            module.pending_compat_imports, &compat_error);
    if (!compat_ok) {
      AUTO_LOGW("module %s compat imports failed during direct enable: %s",
                module.short_name.c_str(), compat_error.c_str());
      return false;
    }
    std::string raw_error;
    bool raw_ok = module.pending_raw_imports.empty() ||
                  runtime->EnableDirectGuestImports(module.pending_raw_imports,
                                                    &raw_error);
    if (!raw_ok) {
      AUTO_LOGW("module %s raw imports failed during direct enable: %s",
                module.short_name.c_str(), raw_error.c_str());
      return false;
    }
    for (const auto& raw_item : module.pending_raw_imports) {
      module.patched_plt_offsets.insert(raw_item.first - module_base);
    }
    for (const auto& compat_item : module.pending_compat_imports) {
      module.patched_plt_offsets.insert(compat_item.first - module_base);
    }
    const size_t patched_imports = module.patched_plt_offsets.size();
    const size_t raw_imports = module.pending_raw_imports.size();
    const size_t compat_imports = module.pending_compat_imports.size();
    module.pending_raw_imports.clear();
    module.pending_compat_imports.clear();
    module.pending_raw_imports.shrink_to_fit();
    module.pending_compat_imports.shrink_to_fit();
    // 直执行 PLT 调用到 JIT-only 模块（例如无 .eh_frame 的加固库）时，
    // 在该模块直执行快照前把对应 PLT 改为 guest-call 桥接，进入 JIT 嵌套
    // 调用。目标已整模块直执行的跨库调用保留原生 PLT 分支。
    size_t bridged_plts = 0;
    for (const auto& plt_item : module.guest_plt_targets) {
      const uint64_t target = plt_item.second;
      const bool same_module =
          target >= module_base && target < module_base + module.mapped_size;
      bool target_direct = same_module;
      if (!same_module) {
        for (const auto& kv : modules) {
          if (target >= kv.second.base &&
              target < kv.second.base + kv.second.mapped_size) {
            target_direct = kv.second.module_direct;
            break;
          }
        }
      }
      if (target_direct) continue;
      std::string call_error;
      if (runtime->EnableDirectGuestCallImport(
              module_base + plt_item.first, target, &call_error)) {
        ++bridged_plts;
      } else {
        AUTO_LOGW("module %s guest plt bridge failed off=0x%llx: %s",
                  module.short_name.c_str(),
                  static_cast<unsigned long long>(plt_item.first),
                  call_error.c_str());
        return false;
      }
    }
    const auto t_import_end = std::chrono::steady_clock::now();
    size_t replaced_tokens = 0;
    std::string token_error;
    if (!ReplaceModuleDataTokens(module, &replaced_tokens, &token_error)) {
      AUTO_LOGW("module %s moduledirect=skip reason=token-rewrite:%s",
                module.short_name.c_str(), token_error.c_str());
      return false;
    }
    std::vector<uint64_t> entries;
    entries.reserve(module.functions.size() + 64);
    for (const FunctionRange& fn : module.functions) {
      bool in_exec = false;
      for (const auto& seg : exec_segments) {
        if (fn.start >= seg.first && fn.start < seg.second) {
          in_exec = true;
          break;
        }
      }
      if (in_exec) entries.push_back(module_base + fn.start);
    }
    for (const auto& plt_item : module.guest_plt_targets) {
      entries.push_back(module_base + plt_item.first);
    }
    const auto t_token_end = std::chrono::steady_clock::now();
    std::string enable_error;
    if (!runtime->EnableDirectGuestModule(module_base, entries,
                                          &enable_error)) {
      AUTO_LOGW("module %s moduledirect=skip reason=enable:%s",
                module.short_name.c_str(), enable_error.c_str());
      return false;
    }
    const auto t_enable_end = std::chrono::steady_clock::now();
    const long long import_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        t_import_end - t_import_begin).count();
    const long long token_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        t_token_end - t_import_end).count();
    const long long enable_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        t_enable_end - t_token_end).count();
    module.module_direct = true;
    for (const auto& seg : exec_segments) {
      for (uint64_t page = (module_base + seg.first) & ~uint64_t{4095};
           page < module_base + seg.second; page += 4096) {
        module.enabled_pages.insert(page);
        enabled_pages.insert(page);
      }
    }
    AUTO_LOGI("module %s moduledirect=on functions=%zu scanned=%s bytes=%s entries=%zu bridged_plt=%zu tokens=%zu sanitized=%zu patched_imports=%zu/%zu raw=%zu compat=%zu guest_plt=%zu unresolved=%zu ms={scan:%lld,import:%lld,token:%lld,enable:%lld}",
              module.short_name.c_str(), module.functions.size(),
              std::to_string(scanned_functions).c_str(),
              std::to_string(scanned_words * 4).c_str(), entries.size(),
              bridged_plts, replaced_tokens, code_patches.size(),
              patched_imports, module.pending_import_total, raw_imports,
              compat_imports, module.guest_plt_targets.size(),
              module.pending_unresolved_imports, scan_ms, import_ms, token_ms,
              enable_ms);
    return true;
  }

  void HandleModuleRegistered(uint64_t module_base, const std::string& host_path) {
    uint64_t mapped_size = 0;
    if (!ModuleBounds(module_base, &mapped_size) || mapped_size == 0) return;
    std::lock_guard<ForkSafeRecursiveMutex> lock(mutex);
    if (modules.find(module_base) != modules.end()) return;
    ModuleInfo info;
    info.base = module_base;
    info.mapped_size = mapped_size;
    info.path = host_path;
    const size_t slash = host_path.find_last_of('/');
    info.short_name = slash == std::string::npos ? host_path
                                                  : host_path.substr(slash + 1);
    std::vector<PltImport> imports;
    if (!host_path.empty()) {
      std::string open_path = host_path;
      bool opened = info.reader.Open(open_path);
      if (!opened) {
        const std::string resolved = nestvm::classpath::ResolveHostPath(host_path);
        if (resolved != host_path) {
          open_path = resolved;
          opened = info.reader.Open(open_path);
        }
      }
      if (opened) {
        info.reader_valid = true;
        imports = ParsePltImports(info.reader);
      }
    }
    if (!info.reader_valid) {
      AUTO_LOGI("module %s moduledirect=skip reason=no-host-elf path=%s",
                info.short_name.c_str(), host_path.c_str());
    }
    std::vector<std::pair<uint64_t, void*>> raw_batch;
    std::vector<std::pair<uint64_t, uint64_t>> compat_batch;
    std::unordered_map<uint64_t, uint64_t> guest_targets;
    size_t unresolved_imports = 0;
    const auto& pure_memory = PureMemoryImportWhitelist();
    for (const PltImport& item : imports) {
      if (item.plt_offset >= mapped_size) continue;
      // 纯内存/字符串函数直接落宿主 libc（无 TLS/堆/状态语义，最快路径）。
      if (pure_memory.find(item.name) != pure_memory.end()) {
        void* host_target = ::dlsym(RTLD_DEFAULT, item.name.c_str());
        if (host_target != nullptr) {
          raw_batch.emplace_back(module_base + item.plt_offset, host_target);
          info.plt_imports[item.name] = item.plt_offset;
          continue;
        }
      }
      // 其余已注册的 bionic/libm/liblog/JNI/GL/pthread 导入走统一 compat
      // 桥接，复用 NativeRuntime::HandleExternal 的完整兼容实现。
      uint64_t token = 0;
      if (runtime != nullptr &&
          runtime->ResolveDirectGuestImportToken(item.name, &token)) {
        compat_batch.emplace_back(module_base + item.plt_offset, token);
        info.plt_imports[item.name] = item.plt_offset;
        continue;
      }
      // 目标不是宿主兼容符号：读取 loader 已填好的 GOT 槽，如果它落在任何
      // 已加载 guest 模块的地址范围内，就是 guest 导出/模块内函数。记录目标
      // 地址后，热点函数分析可跨模块递归验证，把整条原生调用链直执行。
      uint64_t got_value = 0;
      if (runtime != nullptr && item.got_vaddr != 0 &&
          runtime->ReadGuestU64(module_base + item.got_vaddr, &got_value) &&
          (got_value & 3u) == 0) {
        bool in_guest_module =
            got_value >= module_base &&
            got_value < module_base + mapped_size;
        if (!in_guest_module) {
          for (const auto& kv : modules) {
            if (got_value >= kv.second.base &&
                got_value < kv.second.base + kv.second.mapped_size) {
              in_guest_module = true;
              break;
            }
          }
        }
        if (in_guest_module) {
          guest_targets[item.plt_offset] = got_value;
          continue;
        }
      }
      ++unresolved_imports;
    }
    info.guest_plt_targets = std::move(guest_targets);
    info.pending_import_total = imports.size();
    info.pending_unresolved_imports = unresolved_imports;
    info.pending_raw_imports = std::move(raw_batch);
    info.pending_compat_imports = std::move(compat_batch);
    ModuleInfo& inserted = modules.emplace(module_base, std::move(info)).first->second;
    module_count.store(modules.size(), std::memory_order_release);
    if (!(ModuleDirectEnabled() && TryEnableModuleDirect(module_base, inserted))) {
      // 保持 JIT/运行时解密的模块：未改动任何 PLT，记录其可执行范围，
      // 后续直执行代码通过函数指针调用这里时改写成 guest-call stub。
      runtime->NoteNonDirectGuestModule(module_base);
      if (!inserted.guest_plt_targets.empty()) {
        AUTO_LOGI("module %s base=0x%llx jit-only imports=%zu guest_plt=%zu unresolved=%zu",
                  inserted.short_name.c_str(),
                  static_cast<unsigned long long>(module_base), imports.size(),
                  inserted.guest_plt_targets.size(), unresolved_imports);
      }
    }
  }

  void HandleModuleUnloaded(uint64_t module_base) {
    std::lock_guard<ForkSafeRecursiveMutex> lock(mutex);
    auto it = modules.find(module_base);
    if (it != modules.end()) {
      const uint64_t end = module_base + it->second.mapped_size;
      for (auto page = enabled_pages.begin(); page != enabled_pages.end();) {
        if (*page >= module_base && *page < end) {
          page = enabled_pages.erase(page);
        } else {
          ++page;
        }
      }
    }
    modules.erase(module_base);
    module_count.store(modules.size(), std::memory_order_release);
  }

  bool EnsureFunctions(ModuleInfo& module) {
    if (module.funcs_loaded) return true;
    if (module.funcs_tried) return false;
    module.funcs_tried = true;
    if (!module.reader_valid) return false;
    std::vector<std::pair<uint32_t, uint32_t>> ranges;
    if (!ParseEhFrameFunctions(module.reader, &ranges)) {
      return false;
    }
    module.functions.reserve(ranges.size());
    for (const auto& item : ranges) {
      if (item.second == 0) continue;
      if (static_cast<uint64_t>(item.first) + item.second > module.mapped_size) {
        continue;
      }
      module.functions.push_back({item.first, item.second});
    }
    if (module.functions.empty()) return false;
    module.funcs_loaded = true;
    AUTO_LOGI("module %s eh_frame functions=%zu", module.short_name.c_str(),
              module.functions.size());
    return true;
  }

  bool ReadCodeWord(ModuleInfo& module, uint32_t pc, uint32_t* out) {
    if (out == nullptr) return false;
    const uint32_t page = pc & ~0xFFFu;
    auto it = module.code_cache.find(page);
    if (it == module.code_cache.end()) {
      std::vector<uint8_t> data;
      if (!module.reader.ReadVaddr(page, 4096u, &data)) {
        std::vector<uint8_t> small;
        if (!module.reader.ReadVaddr(pc, 4u, &small) || small.size() < 4u) {
          return false;
        }
        *out = ReadU32(small.data());
        return true;
      }
      if (module.code_cache.size() >= 8) module.code_cache.clear();
      it = module.code_cache.emplace(page, std::move(data)).first;
    }
    const uint32_t off = pc - page;
    if (off + 4u > it->second.size()) return false;
    *out = ReadU32(it->second.data() + off);
    return true;
  }

  // 读取 guest 运行时映射内存（优先）或 ELF 文件镜像，供跳转表常量校验。
  bool ReadGuestBytes(ModuleInfo& module, uint32_t offset, uint8_t* out,
                      size_t size) {
    if (out == nullptr || size == 0) return false;
    if (runtime != nullptr) {
      uint64_t cur = module.base + offset;
      uint8_t* dst = out;
      size_t remaining = size;
      bool ok = true;
      while (remaining > 0) {
        const uint64_t aligned = cur & ~7ull;
        uint64_t v = 0;
        if (!runtime->ReadGuestU64(aligned, &v)) {
          ok = false;
          break;
        }
        const size_t in_word = static_cast<size_t>(cur - aligned);
        const size_t take = std::min(remaining, 8u - in_word);
        std::memcpy(dst, reinterpret_cast<const uint8_t*>(&v) + in_word, take);
        dst += take;
        cur += take;
        remaining -= take;
      }
      if (ok) return true;
    }
    std::vector<uint8_t> data;
    if (!module.reader.ReadVaddr(offset, size, &data) || data.size() < size) {
      return false;
    }
    std::memcpy(out, data.data(), size);
    return true;
  }

  // 判断一条指令是否明确不写 NZCV（用于 cmp 与条件越界分支之间允许被
  // 调度穿插的 load/store/地址计算指令；不确定的一律返回 false）。
  static bool DoesNotClobberFlags(uint32_t w) {
    if ((w & 0x9F000000u) == 0x10000000u) return true;  // ADR/ADRP
    if (w == 0xD503201Fu) return true;                   // NOP
    // LDR/STR (unsigned offset / unscaled immediate)
    if ((w & 0x3B000000u) == 0x39000000u ||
        (w & 0x3B000000u) == 0x38000000u) {
      return true;
    }
    // LDP/STP（通用寄存器）
    if ((w & 0x3A000000u) == 0x28000000u && (w & 0x04000000u) == 0) {
      return true;
    }
    // MOVZ/MOVN/MOVK（32/64 位 opc=10/00/11）
    const uint32_t mov_mask = 0x9F800000u;
    const uint32_t mov_base = w & mov_mask;
    if (mov_base == 0x12800000u || mov_base == 0x92800000u ||
        mov_base == 0x52800000u || mov_base == 0xD2800000u ||
        mov_base == 0x72800000u || mov_base == 0xF2800000u) {
      return true;
    }
    return false;
  }

  // 在 ldr 指令之前寻找 switch 索引寄存器的静态上界：clang 常见形式为
  //   and wIdx, wSrc, #(2^n-1)   或   ubfx wIdx, wSrc, #0, #n
  // 或
  //   cmp wIdx, #N ; b.hi/b.hs default   （越界分支跳过 switch）
  bool FindSwitchIndexBound(ModuleInfo& module, uint32_t anchor_pc,
                            uint32_t index_reg, uint32_t* bound) {
    if (bound == nullptr || index_reg >= 31u) return false;
    for (uint32_t back = 4; back <= 192u; back += 4) {
      if (anchor_pc < back) break;
      const uint32_t pc = anchor_pc - back;
      uint32_t w = 0;
      if (!ReadCodeWord(module, pc, &w)) break;
      // AND (immediate, 32-bit): 0x12000000
      if ((w & 0x7F800000u) == 0x12000000u && (w & 31u) == index_reg) {
        const uint32_t n = (w >> 22) & 1u;
        const uint32_t immr = (w >> 16) & 0x3Fu;
        const uint32_t imms = (w >> 10) & 0x3Fu;
        uint32_t val = 0;
        if (DecodeLogicalImm32(n, immr, imms, &val) && val > 0 && val <= 95u &&
            (val & (val + 1u)) == 0) {
          *bound = val;
          return true;
        }
      }
      // UBFX Wd, Wn, #immr, #width（UBFM 32-bit 编码 0x53000000）
      if ((w & 0x7F800000u) == 0x53000000u && (w & 31u) == index_reg) {
        const uint32_t immr = (w >> 16) & 0x3Fu;
        const uint32_t imms = (w >> 10) & 0x3Fu;
        if (imms >= immr && imms < 31u) {
          const uint32_t width = imms - immr + 1u;
          if (width <= 6u + 1u) {
            *bound = (1u << width) - 1u;
            return true;
          }
        }
      }
      // CMP Windex/Xindex, #imm（SUBS WZR/XZR, index, #imm）后接
      // b.hi / b.hs 跳过 switch；32 位与 64 位编码都支持。
      if (((w & 0x7F800000u) == 0x71000000u ||
           (w & 0xFF800000u) == 0xF1000000u) &&
          (w & 31u) == 31u && ((w >> 5) & 31u) == index_reg) {
        const uint32_t imm12 = (w >> 10) & 0xFFFu;
        const uint32_t shift = (w >> 22) & 1u;
        const uint32_t val = imm12 << (shift ? 12u : 0u);
        if (val <= 95u) {
          // cmp 与条件跳转之间允许编译器穿插 1~3 条不写 NZCV 的指令
          // （例如先把上一个结果 store 掉），逐条检查后再看条件分支。
          for (uint32_t delta = 4; delta <= 16u; delta += 4) {
            uint32_t w2 = 0;
            if (!ReadCodeWord(module, pc + delta, &w2)) break;
            if ((w2 & 0xFF000010u) == 0x54000000u) {
              const int64_t branch_off =
                  SignExtend((w2 >> 5) & 0x7FFFFu, 19) << 2;
              const uint32_t cond = w2 & 0xFu;
              // 越界分支向前跳过 switch 主体时，落入表的分支条件：
              //   b.hi -> index <= val；b.hs -> index < val。
              if (branch_off > 0 && cond == 8u) {
                *bound = val;
                return true;
              }
              if (branch_off > 0 && cond == 2u && val > 0) {
                *bound = val - 1u;
                return true;
              }
              break;
            }
            if (!DoesNotClobberFlags(w2)) break;
          }
        }
      }
    }
    return false;
  }

  // 通用识别 clang/LLVM 为 C/C++ switch 生成的有界跳转表：
  //   adr  xTable, table        （可在更早的基本块中）
  //   ...
  //   adr  xBase, label_base
  //   ldrb wOff, [xTable, xIndex]   （或 ldrh）
  //   add  xTarget, xBase, wOff, lsl #2
  //   br   xTarget
  // 仅当索引有静态上界、表项完整位于只读段、且枚举出的全部目标都落在
  // 本模块可执行段内时才接受；目标指令随后仍由 CFG 工作队列逐条校验。
  bool TryDecodeSwitchJumpTable(ModuleInfo& module, uint32_t br_pc,
                                uint32_t br_word,
                                std::vector<uint32_t>* targets) {
    if (targets == nullptr || (br_word & 0xFFFFFC1Fu) != 0xD61F0000u) {
      return false;
    }
    const uint32_t reg = (br_word >> 5) & 31u;
    if (reg == 31u || br_pc < 12u) return false;
    uint32_t w_add = 0;
    uint32_t w_ldr = 0;
    uint32_t w_adr = 0;
    if (!ReadCodeWord(module, br_pc - 4u, &w_add) ||
        !ReadCodeWord(module, br_pc - 8u, &w_ldr) ||
        !ReadCodeWord(module, br_pc - 12u, &w_adr)) {
      return false;
    }
    // ADD Xd, Xn, Xm, LSL #2
    if ((w_add & 0xFF000000u) != 0x8B000000u) return false;
    if (((w_add >> 22) & 3u) != 0u || ((w_add >> 21) & 1u) != 0u ||
        ((w_add >> 10) & 0x3Fu) != 2u) {
      return false;
    }
    if ((w_add & 31u) != reg) return false;
    const uint32_t add_rn = (w_add >> 5) & 31u;
    const uint32_t add_rm = (w_add >> 16) & 31u;
    // LDRB/LDRH (register) with option=011 (LSL), S=0
    const uint32_t size_code = w_ldr >> 30;
    if (size_code > 1u) return false;
    if ((w_ldr & 0xFFA00000u) != ((size_code << 30) | 0x38200000u)) {
      return false;
    }
    if ((w_ldr & 0x0000EC00u) != 0x00006800u) return false;
    if ((w_ldr & 31u) != add_rm) return false;
    const uint32_t table_reg = (w_ldr >> 5) & 31u;
    const uint32_t index_reg = (w_ldr >> 16) & 31u;
    if (table_reg == 31u || index_reg == 31u) return false;
    // ADR Xbase, label
    uint32_t label_base = 0;
    if ((w_adr & 31u) != add_rn ||
        !DecodeAdr(br_pc - 12u, w_adr, &label_base)) {
      return false;
    }
    if (!module.reader.IsExecutableVaddr(label_base)) return false;
    // 向前找最近的 ADR xTable, table_addr（clang 常在函数序言中一次性取表基址）。
    uint32_t table_addr = 0;
    bool found_table = false;
    for (uint32_t back = 16; back <= 512u && br_pc >= back; back += 4) {
      uint32_t w = 0;
      if (!ReadCodeWord(module, br_pc - back, &w)) break;
      uint32_t tgt = 0;
      if ((w & 31u) == table_reg &&
          DecodeAdr(br_pc - back, w, &tgt)) {
        table_addr = tgt;
        found_table = true;
        break;
      }
    }
    if (!found_table) return false;
    uint32_t bound = 0;
    if (!FindSwitchIndexBound(module, br_pc - 8u, index_reg, &bound)) {
      return false;
    }
    const uint32_t count = bound + 1u;
    if (count == 0 || count > 96u) return false;
    const uint32_t entry_size = (size_code == 0u) ? 1u : 2u;
    const uint64_t bytes = static_cast<uint64_t>(count) * entry_size;
    if (static_cast<uint64_t>(table_addr) + bytes > module.mapped_size) {
      return false;
    }
    if (!module.reader.IsReadOnlyRange(table_addr, bytes)) return false;
    std::vector<uint8_t> data(static_cast<size_t>(bytes), 0);
    if (!ReadGuestBytes(module, table_addr, data.data(), data.size())) {
      return false;
    }
    std::vector<uint32_t> result;
    result.reserve(count);
    for (uint32_t i = 0; i < count; ++i) {
      const uint32_t off =
          (entry_size == 1u) ? data[i]
                             : (static_cast<uint32_t>(data[i * 2u]) |
                                (static_cast<uint32_t>(data[i * 2u + 1u]) << 8));
      const uint64_t target =
          static_cast<uint64_t>(label_base) + static_cast<uint64_t>(off) * 4u;
      if (target >= module.mapped_size || (target & 3u) != 0 ||
          !module.reader.IsExecutableVaddr(target)) {
        return false;
      }
      result.push_back(static_cast<uint32_t>(target));
    }
    *targets = std::move(result);
    return true;
  }

  // 通用 AArch64 安全扫描：从任意 guest 代码地址出发做 CFG 可达分析。
  // 不再要求目标落在 .eh_frame FDE 内：编译器冷块/outlined helper/无 FDE 的
  // 本地函数只要全部可达指令安全、分支目标仍在可执行段内即可直执行。
  // 直接分支(cold 片段/尾跳)在同一单元内继续分析并保留 LR 保存状态；
  // 调用(bl)按新入口独立验证（fresh LR），支持跨模块 guest PLT 目标。
  bool AnalyzeEntry(ModuleInfo& module, uint32_t entry, PromoteBudget* budget,
                    std::unordered_map<uint64_t, uint8_t>* memo,
                    std::string* reason) {
    const uint64_t memo_key = module.base + entry;
    auto memo_it = memo->find(memo_key);
    if (memo_it != memo->end()) {
      if (memo_it->second == 1u || memo_it->second == 2u) return true;
      return false;
    }
    if (budget->functions >= 192) {
      *reason = "function-closure-too-large";
      return false;
    }
    if ((entry & 3u) != 0 || entry >= module.mapped_size ||
        !module.reader.IsExecutableVaddr(entry)) {
      *reason = "bad-entry";
      return false;
    }
    ++budget->functions;
    (*memo)[memo_key] = 1u;
    auto add_code_page = [&](uint32_t pc) -> bool {
      const uint64_t page = module.base + (pc & ~0xFFFu);
      budget->page_offsets.insert(page);
      if (budget->page_offsets.size() > 64) {
        *reason = "too-many-pages";
        return false;
      }
      return true;
    };
    struct Node {
      uint32_t pc;
      bool lr_saved;
    };
    std::vector<Node> work;
    std::unordered_set<uint64_t> seen;
    work.push_back({entry, false});
    int local_insns = 0;
    while (!work.empty()) {
      Node node = work.back();
      work.pop_back();
      const uint64_t key = (static_cast<uint64_t>(node.pc) << 1) |
                           (node.lr_saved ? 1u : 0u);
      if (!seen.insert(key).second) continue;
      if (!module.reader.IsExecutableVaddr(node.pc)) {
        *reason = "pc-outside-executable";
        return false;
      }
      if (!add_code_page(node.pc)) return false;
      if (++local_insns > 16384 || ++budget->instructions > 100000) {
        *reason = "instruction-budget";
        return false;
      }
      uint32_t word = 0;
      if (!ReadCodeWord(module, node.pc, &word)) {
        *reason = "code-read-failed";
        return false;
      }
      // 异常/系统调用/断点类指令一律禁止。
      if ((word & 0xFF000000u) == 0xD4000000u) {
        *reason = "trap-or-syscall";
        return false;
      }
      // 系统寄存器/提示类：只允许读 TPIDR_EL0、NOP、PAUTH 序言尾声、BTI。
      if ((word & 0xFF000000u) == 0xD5000000u) {
        const bool mrs_tpidr = (word & 0xFFFFFFE0u) == 0xD53BD040u;
        // NZCV 读写直接作用于宿主活动标志位：与 trampoline 保存/恢复
        // guest NZCV 的约定一致。OpenSSL bn_add_words 等进位链用
        // mrs/msr nzcv 在 adcs 之间显式搬运标志位，允许直执行可让
        // 大整数/加密热点函数脱离 JIT。
        const bool nzcv_access =
            (word & 0xFFFFFFE0u) == 0xD53B4200u ||  // mrs Xt, nzcv
            (word & 0xFFFFFFE0u) == 0xD51B4200u;    // msr nzcv, Xt
        const bool pac_hint =
            word == 0xD503201Fu ||  // nop
            word == 0xD503203Fu ||  // yield
            word == 0xD503205Fu ||  // wfe
            word == 0xD503207Fu ||  // wfi
            word == 0xD503209Fu ||  // sev
            word == 0xD50320BFu ||  // sevl
            word == 0xD503233Fu ||  // paciasp
            word == 0xD50323BFu ||  // autiasp
            word == 0xD503237Fu ||  // pacibsp
            word == 0xD50323FFu ||  // autibsp
            (word & 0xFFFFFC1Fu) == 0xD503241Fu;  // bti
        const bool barrier = (word & 0xFFFFF09Fu) == 0xD503309Fu;
        const bool clrex = (word & 0xFFFFF0FFu) == 0xD503305Fu;
        if (!mrs_tpidr && !nzcv_access && !pac_hint && !barrier && !clrex) {
          *reason = "unsupported-system-instruction";
          return false;
        }
      }
      // 独占/原子操作：同进程内 guest 内存即真实宿主 VA，LDXR/STXR、LDAR/
      // STLR 以及 LSE 原子指令在宿主硬件上原生执行语义正确；LSE/cas 仅在
      // 宿主 HWCAP 声明支持时启用，避免非法指令。
      if (IsGuestAtomicInstruction(word) && !HostSupportsAtomics()) {
        *reason = "exclusive-or-atomic-unsupported";
        return false;
      }
      // 无条件下转移寄存器组 0xD6/0xD7（BR/BLR/RET/ERET 以及 PAUTH
      // 的 BRAA/BLRAA/RETAA 等变体）：只允许标准 RET X30；其余控制流
      // 目标不可静态确定（或认证返回需要额外 LR 状态约束），统一拒绝，
      // 避免未校验目标被原生跳转进入。
      if ((word & 0xFF000000u) == 0xD6000000u ||
          (word & 0xFF000000u) == 0xD7000000u) {
        if ((word & 0xFFFFFC1Fu) == 0xD65F0000u &&
            ((word >> 5) & 0x1Fu) == 30u) {
          continue;
        }
        if ((word & 0xFFFFFC1Fu) == 0xD65F0000u) {
          *reason = "ret-non-lr";
          return false;
        }
        if ((word & 0xFFFFFC1Fu) == 0xD61F0000u) {
          std::vector<uint32_t> switch_targets;
          if (TryDecodeSwitchJumpTable(module, node.pc, word,
                                       &switch_targets)) {
            for (uint32_t target : switch_targets) {
              if (!module.reader.IsExecutableVaddr(target)) {
                *reason = "switch-target-outside-executable";
                return false;
              }
              work.push_back({target, node.lr_saved});
            }
            continue;
          }
          if (AutoDirectVerbose()) {
            AUTO_LOGI("indirect-branch pc=%s+0x%x word=0x%08x",
                      module.short_name.c_str(), node.pc, word);
          }
        }
        *reason = "indirect-branch";
        return false;
      }
      bool store_lr = false;
      bool load_lr = false;
      // 通用寄存器 LDP/STP（bit26=0，排除 SIMD）。
      if ((word & 0x3A000000u) == 0x28000000u &&
          (word & 0x04000000u) == 0) {
        const bool load = (word & 0x00400000u) != 0;
        const int rt = static_cast<int>(word & 0x1Fu);
        const int rt2 = static_cast<int>((word >> 10) & 0x1Fu);
        if (!load && (rt == 30 || rt2 == 30)) store_lr = true;
        if (load && (rt == 30 || rt2 == 30)) load_lr = true;
      } else if (((word & 0x3B000000u) == 0x38000000u ||
                  (word & 0x3B000000u) == 0x39000000u) &&
                 (word & 0x04000000u) == 0) {
        const bool load = (word & 0x00400000u) != 0;
        const int rt = static_cast<int>(word & 0x1Fu);
        if (!load && rt == 30) store_lr = true;
        if (load && rt == 30) load_lr = true;
      }
      if (store_lr) node.lr_saved = true;
      if (load_lr && !node.lr_saved) {
        *reason = "lr-load-before-save";
        return false;
      }
      bool is_b = false;
      bool is_bl = false;
      bool is_cond = false;
      bool is_cbz = false;
      bool is_tbz = false;
      int64_t imm = 0;
      if ((word & 0x7C000000u) == 0x14000000u) {
        is_b = true;
        is_bl = (word & 0x80000000u) != 0;
        imm = SignExtend(word & 0x03FFFFFFu, 26) << 2;
      } else if ((word & 0xFF000010u) == 0x54000000u) {
        is_cond = true;
        imm = SignExtend((word >> 5) & 0x7FFFFu, 19) << 2;
      } else if ((word & 0x7E000000u) == 0x34000000u) {
        is_cbz = true;
        imm = SignExtend((word >> 5) & 0x7FFFFu, 19) << 2;
      } else if ((word & 0x7E000000u) == 0x36000000u) {
        is_tbz = true;
        imm = SignExtend((word >> 5) & 0x3FFFu, 14) << 2;
      }
      const uint32_t next_pc = node.pc + 4u;
      auto analyze_call_target = [&](uint64_t target,
                                     ModuleInfo** out_module) -> bool {
        ModuleInfo* tm = nullptr;
        for (auto& kv : modules) {
          ModuleInfo& candidate = kv.second;
          if (target >= candidate.base &&
              target < candidate.base + candidate.mapped_size) {
            tm = &candidate;
            break;
          }
        }
        if (tm == nullptr) {
          *reason = "call-target-not-in-guest-module";
          return false;
        }
        const uint64_t in_module = target - tm->base;
        if (in_module > 0xFFFFFFFFull) {
          *reason = "call-target-out-of-range";
          return false;
        }
        if (out_module != nullptr) *out_module = tm;
        return AnalyzeEntry(*tm, static_cast<uint32_t>(in_module), budget,
                            memo, reason);
      };
      if (is_b || is_bl) {
        const int64_t target64 = static_cast<int64_t>(node.pc) + imm;
        if (target64 < 0 || target64 > 0xFFFFFFFFll) {
          *reason = "branch-out-of-range";
          return false;
        }
        const uint32_t target = static_cast<uint32_t>(target64);
        if (is_bl) {
          if (module.patched_plt_offsets.find(target) !=
              module.patched_plt_offsets.end()) {
            work.push_back({next_pc, node.lr_saved});
          } else {
            auto guest_plt = module.guest_plt_targets.find(target);
            if (guest_plt != module.guest_plt_targets.end()) {
              if (!add_code_page(target)) return false;
              if (!analyze_call_target(guest_plt->second, nullptr)) {
                return false;
              }
              work.push_back({next_pc, node.lr_saved});
            } else if (module.reader.IsExecutableVaddr(target)) {
              if (!AnalyzeEntry(module, target, budget, memo, reason)) {
                return false;
              }
              work.push_back({next_pc, node.lr_saved});
            } else {
              *reason = "external-branch-or-call";
              return false;
            }
          }
        } else {
          // b 无链接直接跳转：可能是编译器冷块/outlined 区域或尾调用。
          if (module.patched_plt_offsets.find(target) !=
              module.patched_plt_offsets.end()) {
            // 尾调用进 host compat stub，返回地址由 guest x30 保持，无顺序回边。
          } else {
            auto guest_plt = module.guest_plt_targets.find(target);
            if (guest_plt != module.guest_plt_targets.end()) {
              if (!add_code_page(target)) return false;
              if (!analyze_call_target(guest_plt->second, nullptr)) {
                return false;
              }
            } else if (module.reader.IsExecutableVaddr(target)) {
              // 同模块内部跳转（冷块/循环/尾跳）：保持当前 LR 保存状态继续分析。
              work.push_back({target, node.lr_saved});
            } else {
              *reason = "external-branch-or-call";
              return false;
            }
          }
        }
      } else if (is_cond || is_cbz || is_tbz) {
        const int64_t target64 = static_cast<int64_t>(node.pc) + imm;
        if (target64 < 0 || target64 > 0xFFFFFFFFll) {
          *reason = "cond-branch-out-of-range";
          return false;
        }
        const uint32_t target = static_cast<uint32_t>(target64);
        if (!module.reader.IsExecutableVaddr(target)) {
          *reason = "cond-branch-target-outside-executable";
          return false;
        }
        work.push_back({target, node.lr_saved});
        work.push_back({next_pc, node.lr_saved});
      } else {
        work.push_back({next_pc, node.lr_saved});
      }
      (void)next_pc;
    }
    (*memo)[memo_key] = 2u;
    return true;
  }

  void AnalyzeHot() {
    // 锁序固定为 module_mutex_ -> mutex：模块加载路径已持有 module_mutex_
    // 时回调 OnModuleRegistered，若分析线程反向先占 mutex 再去
    // EnableDirectGuestPage/EnableDirectGuestAddresses 拿 module_mutex_，
    // 会与加载线程形成 ABBA 死锁。这里先按相同顺序拿 module_mutex_。
    std::unique_lock<ForkSafeRecursiveMutex> module_lock;
    if (runtime != nullptr) {
      module_lock = std::unique_lock<ForkSafeRecursiveMutex>(
          runtime->module_mutex_);
    }
    std::unique_lock<ForkSafeRecursiveMutex> lock(mutex, std::try_to_lock);
    if (!lock.owns_lock()) return;
    if (modules.empty()) return;
    struct Candidate {
      uint64_t pc;
      uint32_t count;
    };
    std::vector<Candidate> candidates;
    candidates.reserve(64);
    for (auto& slot : hot_slots) {
      const uint32_t count = slot.count.exchange(0, std::memory_order_relaxed);
      if (count == 0) continue;
      const uint64_t pc = slot.pc.load(std::memory_order_relaxed);
      if (pc != 0) candidates.push_back({pc, count});
    }
    if (candidates.empty()) return;
    std::sort(candidates.begin(), candidates.end(),
              [](const Candidate& a, const Candidate& b) {
                return a.count > b.count;
              });
    const size_t limit = std::min<size_t>(candidates.size(), 64);
    int analyzed_this_batch = 0;
    int promoted_this_batch = 0;
    std::vector<uint64_t> batch_entries;
    for (size_t i = 0; i < limit; ++i) {
      if (analyzed_this_batch >= 8) break;
      const uint64_t pc = candidates[i].pc;
      ModuleInfo* pc_module = nullptr;
      for (auto& kv : modules) {
        ModuleInfo& m = kv.second;
        if (pc >= m.base && pc < m.base + m.mapped_size) {
          pc_module = &m;
          break;
        }
      }
      if (pc_module == nullptr) continue;
      if (pc_module->module_direct || pc_module->direct_blocked) continue;
      const uint32_t pc_offset = static_cast<uint32_t>(pc - pc_module->base);
      if (!EnsureFunctions(*pc_module)) continue;
      ModuleInfo* promote_module = pc_module;
      const FunctionRange* fn = pc_module->FindContaining(pc_offset);
      uint64_t via_plt_addr = 0;
      if (fn == nullptr) {
        // 热点采样落在 guest PLT stub 上：原 PLT 不参与 FDE，但 GOT 解析
        // 记录指向真实 guest 函数。直接尝试提升该被调函数，并把 PLT stub
        // 一起登记为直执行入口，后续所有经过该 PLT 的调用都绕过 JIT。
        auto guest_plt = pc_module->guest_plt_targets.find(pc_offset);
        if (guest_plt == pc_module->guest_plt_targets.end()) continue;
        const uint64_t target = guest_plt->second;
        ModuleInfo* target_module = nullptr;
        for (auto& kv : modules) {
          ModuleInfo& m = kv.second;
          if (target >= m.base && target < m.base + m.mapped_size) {
            target_module = &m;
            break;
          }
        }
        if (target_module == nullptr) continue;
        if (target_module->direct_blocked) continue;
        const uint64_t target_off = target - target_module->base;
        if (target_off > 0xFFFFFFFFull) continue;
        if (!EnsureFunctions(*target_module)) continue;
        const FunctionRange* target_fn =
            target_module->FindContaining(static_cast<uint32_t>(target_off));
        if (target_fn == nullptr) continue;
        promote_module = target_module;
        fn = target_fn;
        via_plt_addr = pc;
      }
      // 过小的叶子/工具函数留在 JIT 链式执行里更快：JIT 块之间可以直接
      // 链式跳转，而进入直执行入口要走一次完整跳板+C++ 分派，调用越频繁
      // 反而越慢（实测一个 3 指令的堆栈检查辅助函数被提升后产生了数亿次
      // 跳板往返）。这里统一按函数体大小过滤，不针对具体模块或函数。
      if (fn->size < 128) {
        ++reject_reasons["too-small"];
        continue;
      }
      if (promote_module->analyzed_entries.size() >= 4096) continue;
      if (promote_module->analyzed_entries.find(fn->start) !=
          promote_module->analyzed_entries.end()) {
        continue;
      }
      ++analyzed_this_batch;
      promote_module->analyzed_entries.insert(fn->start);
      PromoteBudget budget;
      std::unordered_map<uint64_t, uint8_t> memo;
      std::string reason;
      if (!AnalyzeEntry(*promote_module, fn->start, &budget, &memo,
                        &reason)) {
        ++reject_reasons[reason];
        if (promote_module->reject_logs < 16) {
          ++promote_module->reject_logs;
          if (AutoDirectVerbose()) {
            AUTO_LOGI("reject func=%s+0x%x size=0x%x samples=%u reason=%s",
                      promote_module->short_name.c_str(), fn->start, fn->size,
                      candidates[i].count, reason.c_str());
          }
        }
        continue;
      }
      if (via_plt_addr != 0) {
        budget.page_offsets.insert(via_plt_addr & ~0xFFFull);
        if (budget.page_offsets.size() > 64) continue;
      }
      if (runtime == nullptr) continue;
      bool ok = true;
      for (uint64_t page_addr : budget.page_offsets) {
        if (enabled_pages.count(page_addr) != 0) continue;
        std::string error;
        if (!runtime->EnableDirectGuestPage(page_addr, &error)) {
          AUTO_LOGW("promote page failed %s+0x%llx: %s",
                    promote_module->short_name.c_str(),
                    static_cast<unsigned long long>(page_addr),
                    error.c_str());
          ok = false;
          break;
        }
        enabled_pages.insert(page_addr);
      }
      if (!ok) continue;
      // 把本次验证通过的所有函数入口（含跨模块被调函数）都登记为直执行
      // 入口；同时把指向这些函数的 guest PLT stub 一并登记，这样其它
      // JIT/解释执行的调用点经过 PLT 时也能直接进入原生实现。
      std::vector<uint64_t> new_entries;
      new_entries.reserve(memo.size() + 16);
      new_entries.push_back(promote_module->base + fn->start);
      if (via_plt_addr != 0) new_entries.push_back(via_plt_addr);
      for (const auto& item : memo) {
        if (item.second == 2u) new_entries.push_back(item.first);
      }
      std::unordered_set<uint64_t> validated(new_entries.begin(),
                                             new_entries.end());
      for (auto& mod_kv : modules) {
        ModuleInfo& callee_module = mod_kv.second;
        for (const auto& plt_item : callee_module.guest_plt_targets) {
          if (validated.find(plt_item.second) == validated.end()) continue;
          const uint64_t plt_addr = callee_module.base + plt_item.first;
          const uint64_t plt_page = plt_addr & ~0xFFFull;
          if (enabled_pages.count(plt_page) == 0) {
            std::string page_error;
            if (runtime->EnableDirectGuestPage(plt_addr, &page_error)) {
              enabled_pages.insert(plt_page);
            }
          }
          new_entries.push_back(plt_addr);
        }
      }
      std::sort(new_entries.begin(), new_entries.end());
      new_entries.erase(std::unique(new_entries.begin(), new_entries.end()),
                        new_entries.end());
      // 同一批分析的所有入口合并后只发布一次不可变直执行入口表，
      // 避免每提升一个函数就复制整张入口表并常驻旧快照（内存优化）。
      batch_entries.insert(batch_entries.end(), new_entries.begin(),
                           new_entries.end());
      ++promote_module->promoted;
      ++promoted_this_batch;
      if (AutoDirectVerbose()) {
        AUTO_LOGI("promote func %s+0x%x size=0x%x samples=%u funcs=%d insns=%d pages=%zu entries=%zu promoted=%zu%s",
                  promote_module->short_name.c_str(), fn->start, fn->size,
                  candidates[i].count, budget.functions, budget.instructions,
                  budget.page_offsets.size(), new_entries.size(),
                  promote_module->promoted,
                  via_plt_addr != 0 ? " via_plt=1" : "");
      }
    }
    if (!batch_entries.empty() && runtime != nullptr) {
      std::sort(batch_entries.begin(), batch_entries.end());
      batch_entries.erase(
          std::unique(batch_entries.begin(), batch_entries.end()),
          batch_entries.end());
      std::string error;
      if (!runtime->EnableDirectGuestAddresses(batch_entries, &error)) {
        AUTO_LOGW("promote batch entries failed count=%zu: %s",
                  batch_entries.size(), error.c_str());
      }
    }
    if (promoted_this_batch > 0) {
      // 周期性摘要保持每次只打印一行，详细逐函数日志由 verbose 开关控制，
      // 避免热点线程在 logd 上阻塞或刷爆日志。
      static std::atomic<uint64_t> summary_count{0};
      if (AutoDirectVerbose() ||
          (summary_count.fetch_add(1, std::memory_order_relaxed) & 15u) == 0) {
        std::string top_reasons;
        std::vector<std::pair<uint32_t, std::string>> sorted_reasons;
        for (const auto& kv : reject_reasons) {
          sorted_reasons.emplace_back(kv.second, kv.first);
        }
        std::sort(sorted_reasons.begin(), sorted_reasons.end(),
                  [](const auto& a, const auto& b) { return a.first > b.first; });
        for (size_t r = 0; r < sorted_reasons.size() && r < 5; ++r) {
          if (r != 0) top_reasons += ",";
          top_reasons += sorted_reasons[r].second + "=" +
                         std::to_string(sorted_reasons[r].first);
        }
        AUTO_LOGI("hot batch promoted=%d total_samples=%llu entries=%zu rejects[%s]",
                  promoted_this_batch,
                  static_cast<unsigned long long>(
                      hot_samples.load(std::memory_order_relaxed)),
                  runtime != nullptr ? runtime->DirectGuestFunctionCount() : 0,
                  top_reasons.c_str());
      }
    }
  }

  void StartAnalyzer() {
    std::lock_guard<std::mutex> lifecycle_lock(analyzer_lifecycle_mu);
    if (analyzer_thread.joinable()) return;
    analyzer_stop.store(false, std::memory_order_relaxed);
    analyzer_thread = std::thread([this]() {
      while (!analyzer_stop.load(std::memory_order_relaxed)) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        if (analyzer_stop.load(std::memory_order_relaxed)) break;
        if (module_count.load(std::memory_order_acquire) != 0) AnalyzeHot();
      }
    });
  }

  ~Impl() {
    analyzer_stop.store(true, std::memory_order_relaxed);
    if (analyzer_thread.joinable()) analyzer_thread.join();
  }

  NativeRuntime* runtime = nullptr;
  ForkSafeRecursiveMutex mutex;
  std::unordered_map<uint64_t, ModuleInfo> modules;
  std::unordered_set<uint64_t> enabled_pages;
  std::atomic<size_t> module_count{0};
  std::map<std::string, uint32_t> reject_reasons;
  std::atomic<uint64_t> hot_samples{0};
  std::atomic<bool> analyzer_stop{false};
  std::mutex analyzer_lifecycle_mu;
  std::thread analyzer_thread;
  struct HotSlot {
    std::atomic<uint64_t> pc{0};
    std::atomic<uint32_t> count{0};
  };
  std::array<HotSlot, 16384> hot_slots;
};

DirectGuestAutoOptimizer::DirectGuestAutoOptimizer(NativeRuntime* runtime)
    : impl_(std::make_unique<Impl>(runtime)) {}

DirectGuestAutoOptimizer::~DirectGuestAutoOptimizer() = default;

void DirectGuestAutoOptimizer::OnModuleRegistered(
    uint64_t module_base, const std::string& host_path) {
  if (!AutoDirectEnabled() || impl_ == nullptr) return;
  impl_->HandleModuleRegistered(module_base, host_path);
  impl_->StartAnalyzer();
}

void DirectGuestAutoOptimizer::OnModuleUnloaded(uint64_t module_base) {
  if (impl_ != nullptr) impl_->HandleModuleUnloaded(module_base);
}

void DirectGuestAutoOptimizer::ResetMutexesAfterForkChild() {
  if (impl_ != nullptr) impl_->mutex.ResetAfterForkChild();
}

void DirectGuestAutoOptimizer::HotPcThunk(void* ctx, uint64_t pc) {
  if (ctx != nullptr) {
    static_cast<DirectGuestAutoOptimizer*>(ctx)->OnHotPc(pc);
  }
}

void DirectGuestAutoOptimizer::OnHotPc(uint64_t pc) {
  if (impl_ == nullptr) return;
  if (impl_->module_count.load(std::memory_order_acquire) == 0) return;
  const uint32_t slot_index =
      static_cast<uint32_t>(((pc >> 2) * 2654435761u) >> 20) & 16383u;
  auto& slot = impl_->hot_slots[slot_index];
  const uint64_t prev_pc = slot.pc.load(std::memory_order_relaxed);
  if (prev_pc != pc) {
    slot.pc.store(pc, std::memory_order_relaxed);
    slot.count.store(1, std::memory_order_relaxed);
  } else {
    slot.count.fetch_add(1, std::memory_order_relaxed);
  }
  // 热点计数留在快路径内联完成；扫描/CFG 分析/页补丁由后台低频线程执行，
  // 避免 guest 线程执行到第 2048 次采样时被拉去做全文槽扫描与页 mprotect。
  impl_->hot_samples.fetch_add(1, std::memory_order_relaxed);
}

}  // namespace nestvm::nativevm
