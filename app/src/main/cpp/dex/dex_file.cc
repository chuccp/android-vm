// DexFile::Impl 主解析器。
// 二进制布局逐项对照 reference/art/libdexfile/dex/：
//   - dex_file_structs.h        StringId/TypeId/ProtoId/FieldId/MethodId/
//                               ClassDef/TypeList/TryItem 布局
//   - standard_dex_file.h:60-93 CodeItem 布局（4 字节对齐）
//   - class_accessor-inl.h      class_data_item ULEB 流（4 计数 + 四段，
//                               field_idx_diff/method_idx_diff 累积）
//   - dex_file.cc:594-642       ReadSignedInt/ReadUnsignedInt/ReadSignedLong/
//                               ReadUnsignedLong（encoded_value 宽度语义）
//   - dex_file.cc:717-797       EncodedArrayValueIterator（encoded_array 解码）
//   - dex_file-inl.h:270-275    GetTryItems：try_item 数组在 insns 后 4 对齐
#include "dex/dex_file.h"

#include <sys/mman.h>

#include <atomic>
#include <cstring>
#include <deque>
#include <mutex>
#include <unordered_map>
#include <utility>
#include <vector>

#include "dex/dex_verify.h"
#include "dex/leb128.h"
#include "dex/mutf8.h"

namespace nestvm::dex {
namespace {

// header_item 字段偏移（standard dex，对照 dex_file_structs.h Header）。
constexpr size_t kOffChecksum = 0x08;       // u4
constexpr size_t kOffFileSize = 0x20;       // u4
constexpr size_t kOffStringIdsSize = 0x38;  // u4
constexpr size_t kOffStringIdsOff = 0x3c;   // u4
constexpr size_t kOffTypeIdsSize = 0x40;    // u4
constexpr size_t kOffTypeIdsOff = 0x44;     // u4
constexpr size_t kOffProtoIdsSize = 0x48;   // u4
constexpr size_t kOffProtoIdsOff = 0x4c;    // u4
constexpr size_t kOffFieldIdsSize = 0x50;   // u4
constexpr size_t kOffFieldIdsOff = 0x54;    // u4
constexpr size_t kOffMethodIdsSize = 0x58;  // u4
constexpr size_t kOffMethodIdsOff = 0x5c;   // u4
constexpr size_t kOffClassDefsSize = 0x60;  // u4
constexpr size_t kOffClassDefsOff = 0x64;   // u4

constexpr uint32_t kNoIndex = 0xffffffffu;

// code_item 头（对照 standard_dex_file.h CodeItem）。
constexpr size_t kCodeItemHeaderSize = 16;  // 4*u2 + 2*u4
constexpr size_t kTryItemSize = 8;          // start_addr u4 + insn_count u2 + handler_off u2

// encoded_value 类型（对照 dex_file.h EncodedArrayValueIterator::ValueType）。
constexpr uint8_t kValueByte = 0x00;
constexpr uint8_t kValueShort = 0x02;
constexpr uint8_t kValueChar = 0x03;
constexpr uint8_t kValueInt = 0x04;
constexpr uint8_t kValueLong = 0x06;
constexpr uint8_t kValueFloat = 0x10;
constexpr uint8_t kValueDouble = 0x11;
constexpr uint8_t kValueString = 0x17;
constexpr uint8_t kValueType = 0x18;
constexpr uint8_t kValueNull = 0x1e;
constexpr uint8_t kValueBoolean = 0x1f;
constexpr uint8_t kValueTypeMask = 0x1f;
constexpr uint8_t kValueArgShift = 5;

uint16_t Rd16(const uint8_t* p) {
  return static_cast<uint16_t>(p[0] | (p[1] << 8));
}

uint32_t Rd32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
         (static_cast<uint32_t>(p[2]) << 16) |
         (static_cast<uint32_t>(p[3]) << 24);
}

bool Fail(std::string* error, const char* msg) {
  if (error != nullptr) {
    *error = msg;
  }
  return false;
}

// offset + length 是否落在 [0, limit) 内（防溢出）。
bool InBounds(uint32_t off, uint64_t length, uint64_t limit) {
  return off <= limit && length <= limit - off;
}

// ---- encoded_value 宽度读取 ----
// 逐条对照 oracle dex_file.cc:594-642：
//   ReadSignedInt/ReadUnsignedInt(zwidth 为零基字节数)：
//   字节流逐字节左移组装，fill_on_right=false 时高位补 0/符号；
//   fill_on_right=true（float/double 位型）时低位补 0。

// 有符号 32 位，字宽 zwidth+1，符号扩展到高位。
int32_t ReadSignedInt(const uint8_t* ptr, int zwidth) {
  int32_t val = 0;
  for (int i = zwidth; i >= 0; --i) {
    val = static_cast<int32_t>((static_cast<uint32_t>(val) >> 8) |
                               (static_cast<uint32_t>(*ptr++) << 24));
  }
  val >>= (3 - zwidth) * 8;
  return val;
}

// 无符号 32 位；fill_on_right=false 高位补 0，true 低位补 0（位型）。
uint32_t ReadUnsignedInt(const uint8_t* ptr, int zwidth, bool fill_on_right) {
  uint32_t val = 0;
  for (int i = zwidth; i >= 0; --i) {
    val = (val >> 8) | (static_cast<uint32_t>(*ptr++) << 24);
  }
  if (!fill_on_right) {
    val >>= (3 - zwidth) * 8;
  }
  return val;
}

// 有符号 64 位，字宽 zwidth+1，符号扩展到高位。
int64_t ReadSignedLong(const uint8_t* ptr, int zwidth) {
  int64_t val = 0;
  for (int i = zwidth; i >= 0; --i) {
    val = static_cast<int64_t>((static_cast<uint64_t>(val) >> 8) |
                               (static_cast<uint64_t>(*ptr++) << 56));
  }
  val >>= (7 - zwidth) * 8;
  return val;
}

// 无符号 64 位；fill_on_right=false 高位补 0，true 低位补 0（位型）。
uint64_t ReadUnsignedLong(const uint8_t* ptr, int zwidth, bool fill_on_right) {
  uint64_t val = 0;
  for (int i = zwidth; i >= 0; --i) {
    val = (val >> 8) | (static_cast<uint64_t>(*ptr++) << 56);
  }
  if (!fill_on_right) {
    val >>= (7 - zwidth) * 8;
  }
  return val;
}

const ProtoId kEmptyProto = {};
const FieldId kEmptyField = {};
const MethodId kEmptyMethod = {};
const ClassDef kEmptyClassDef = {};

}  // namespace

struct DexFile::Impl {
  const uint8_t* data = nullptr;
  uint32_t file_size = 0;  // header.file_size（≤ size）
  uint32_t checksum = 0;

  // id 表（size + offset，指向原始字节）。
  uint32_t string_ids_size = 0;
  uint32_t string_ids_off = 0;
  uint32_t type_ids_size = 0;
  uint32_t type_ids_off = 0;
  uint32_t proto_ids_size = 0;
  uint32_t proto_ids_off = 0;
  uint32_t field_ids_size = 0;
  uint32_t field_ids_off = 0;
  uint32_t method_ids_size = 0;
  uint32_t method_ids_off = 0;
  uint32_t class_defs_size = 0;
  uint32_t class_defs_off = 0;

  // id/class_def 表不再整表拷贝到堆：直接按 dex 头部偏移从只读映射解析。
  // 知乎 18 个 dex 曾因 vector<ProtoId/FieldId/MethodId/ClassDef> 常驻
  // ~26MB（原始 dex 数据本来就已在 mmap 中）。
  // 字符串缓存：4B/string 的 arena 偏移槽（0=未解码）+ 惰性 mmap 的字节
  // arena（每串 [u32 len][bytes]）。旧方案每个已访问字符串各 new 一个
  // std::string 对象+堆缓冲，知乎 18 dex 上对象/缓冲/指针槽合计 ~21MB；
  // 紧凑 arena 只占 ~3.6MB 槽 + ~4MB 实际字节（虚拟保留不耗 PSS）。
  // 非 ASCII 字符串解码缓存：纯 ASCII 字符串（dex 中绝大多数类/方法/字段名）
  // 的 MUTF-8 字节与 UTF-8 完全相同且以 NUL 结尾，GetStringCached 直接返回
  // dex mmap 内的视图，无需偏移槽/arena 拷贝。只有含非 ASCII 字符或转义的
  // 字符串才解码进 arena，并用 idx -> arena 偏移的稀疏 map 记忆。
  mutable std::unordered_map<uint32_t, uint32_t> decoded_string_offsets;
  mutable uint8_t* string_arena = nullptr;
  mutable size_t string_arena_cap = 0;
  mutable size_t string_arena_used = 0;
  mutable std::mutex strings_mutex;

  ~Impl() {
    if (string_arena != nullptr) {
      ::munmap(string_arena, string_arena_cap);
      string_arena = nullptr;
    }
  }

  // descriptor -> class_def 下标（懒建，只存 uint32 class_def_idx 排序数组）。
  // 原 unordered_map<string_view,uint32> 常驻 ~7MB；16B DescriptorEntry
  // (~2MB) 再压到 4B/项（知乎全 dex 约省 1.5MB）。二分查找时按需从 dex
  // mmap 读 descriptor（类解析非逐指令热路径），排序/去重同。
  mutable std::once_flag descriptor_index_once;
  mutable std::vector<uint32_t> descriptor_index;
  // 与 descriptor_index 一一对应的 descriptor 键（视图指向 dex mmap 或只增
  // 不重分配的字符串 arena，DexFile 生命周期内稳定）：二分直接比键，免重解码。
  mutable std::vector<std::string_view> descriptor_keys;

  // code_off -> CodeItem（懒解析）。原先 unordered_map<uint32_t, CodeItem>
  // 每个节点 ~64B（知乎 16.5 万条 ≈ 11.4MB）；改为紧凑值数组（32B/项）+
  // 偏移数组（4B）+ 开放寻址索引（4B 槽），总 ~7.5MB，且 deque 引用稳定。
  mutable std::deque<CodeItem> code_items;
  mutable std::vector<uint32_t> code_item_offs;
  mutable std::vector<uint32_t> code_item_index;  // 0=空，否则 值下标+1
  // Class loading is reached from multiple guest threads; serialize code-item
  // lookup/insert (index table is mutated on insert).
  mutable std::mutex code_items_mutex;

  // 解析 string/type/proto/field/method/class_def 表（VerifyDexFile 已校验越界）。
  bool ParseTables(std::string* error);

  // GetString 的缓存实现。
  std::string_view GetStringCached(uint32_t idx) const;

  // TypeList（proto 参数 / 接口列表）。
  uint32_t TypeListCount(uint32_t off) const;
  uint32_t TypeListTypeIdx(uint32_t off, uint32_t i) const;

  // class_data_item 解码（对照 class_accessor-inl.h）。
  bool DecodeClassData(uint32_t off, ClassData* out, std::string* error) const;

  // EncodedArray（static_values_off）解码（对照 EncodedArrayValueIterator）。
  bool DecodeEncodedArray(uint32_t off, std::vector<EncodedValue>* out,
                          std::string* error) const;
  bool DecodeEncodedValue(const uint8_t** pp, const uint8_t* end,
                          EncodedValue* out, std::string* error) const;

  // code_item 解码（对照 standard_dex_file.h CodeItem + dex_file-inl.h GetTryItems）。
  const CodeItem* GetCodeItemCached(uint32_t code_off, std::string* error) const;
  bool DecodeCodeItem(uint32_t code_off, CodeItem* out, std::string* error) const;
};

bool DexFile::Impl::ParseTables(std::string* error) {
  const uint8_t* d = data;

  for (uint32_t i = 0; i < proto_ids_size; ++i) {
    const uint8_t* p = d + proto_ids_off + i * 12;
    const uint32_t shorty_idx = Rd32(p);
    const uint32_t return_type_idx = Rd32(p + 4);
    const uint32_t parameters_off = Rd32(p + 8);
    if (shorty_idx >= string_ids_size || return_type_idx >= type_ids_size ||
        (parameters_off != 0 && !InBounds(parameters_off, 4, file_size))) {
      return Fail(error, "bad proto_id_item");
    }
  }

  for (uint32_t i = 0; i < field_ids_size; ++i) {
    const uint8_t* p = d + field_ids_off + i * 8;
    const uint32_t class_idx = Rd16(p);
    const uint32_t type_idx = Rd16(p + 2);
    const uint32_t name_idx = Rd32(p + 4);
    if (class_idx >= type_ids_size || type_idx >= type_ids_size ||
        name_idx >= string_ids_size) {
      return Fail(error, "bad field_id_item");
    }
  }

  for (uint32_t i = 0; i < method_ids_size; ++i) {
    const uint8_t* p = d + method_ids_off + i * 8;
    const uint32_t class_idx = Rd16(p);
    const uint32_t proto_idx = Rd16(p + 2);
    const uint32_t name_idx = Rd32(p + 4);
    if (class_idx >= type_ids_size || proto_idx >= proto_ids_size ||
        name_idx >= string_ids_size) {
      return Fail(error, "bad method_id_item");
    }
  }

  for (uint32_t i = 0; i < class_defs_size; ++i) {
    const uint8_t* p = d + class_defs_off + i * 32;
    const uint32_t class_idx = Rd32(p);
    const uint32_t superclass_idx = Rd32(p + 8);
    const uint32_t interfaces_off = Rd32(p + 12);
    const uint32_t source_file_idx = Rd32(p + 16);
    const uint32_t class_data_off = Rd32(p + 24);
    const uint32_t static_values_off = Rd32(p + 28);
    if (class_idx >= type_ids_size ||
        (superclass_idx != kNoIndex && superclass_idx >= type_ids_size) ||
        (source_file_idx != kNoIndex && source_file_idx >= string_ids_size)) {
      return Fail(error, "bad class_def_item");
    }
    if (interfaces_off != 0 && !InBounds(interfaces_off, 4, file_size)) {
      return Fail(error, "bad class_def interfaces_off");
    }
    if (class_data_off != 0 && !InBounds(class_data_off, 1, file_size)) {
      return Fail(error, "bad class_def class_data_off");
    }
    if (static_values_off != 0 && !InBounds(static_values_off, 1, file_size)) {
      return Fail(error, "bad class_def static_values_off");
    }
  }

  // 字符串解码缓存：槽位只分配 4B 偏移（value-init 全 0 = 未解码），
  // 首次 GetString 才把解码结果追加进 arena。arena 预留虚拟空间按 dex 文件
  // 大小估算（解码后字节 ≤ 源数据 + 每串 4B 长度头 + 对齐），物理页按写入
  // 触碰分配，未用部分不占 PSS/RSS。
  size_t wanted = static_cast<size_t>(file_size) +
                  static_cast<size_t>(string_ids_size) * 8u + (64u << 10);
  wanted = (wanted + 4095u) & ~size_t{4095};
  int flags = MAP_PRIVATE | MAP_ANONYMOUS;
#if defined(MAP_NORESERVE)
  flags |= MAP_NORESERVE;
#endif
  void* arena = ::mmap(nullptr, wanted, PROT_READ | PROT_WRITE, flags, -1, 0);
  if (arena != MAP_FAILED) {
    string_arena = static_cast<uint8_t*>(arena);
    string_arena_cap = wanted;
  }
  return true;
}

std::string_view DexFile::Impl::GetStringCached(uint32_t idx) const {
  static const std::string kEmpty;
  if (idx >= string_ids_size) {
    return kEmpty;
  }
  const uint32_t off = Rd32(data + string_ids_off + idx * 4);
  if (off >= file_size) return kEmpty;
  const uint8_t* p = data + off;
  const uint8_t* end = data + file_size;
  uint32_t utf16_size = 0;
  if (!ReadUleb128(&p, end, &utf16_size)) return kEmpty;
  // 快速路径：纯 ASCII MUTF-8 就是 dex 数据里的 UTF-8 NUL 结尾字节串，直接
  // 返回 mmap 视图（零拷贝、无需缓存槽）。空串也走此路径。
  {
    const uint8_t* scan = p;
    uint32_t count = 0;
    bool ascii = true;
    while (scan < end && *scan != 0) {
      if (*scan >= 0x80u) {
        ascii = false;
        break;
      }
      ++scan;
      if (++count > utf16_size) {
        ascii = false;
        break;
      }
    }
    if (ascii && count == utf16_size && scan < end && *scan == 0) {
      return std::string_view(reinterpret_cast<const char*>(p), count);
    }
  }
  std::lock_guard<std::mutex> lock(strings_mutex);
  uint32_t slot = 0;
  auto it = decoded_string_offsets.find(idx);
  if (it != decoded_string_offsets.end()) slot = it->second;
  if (slot == 0) {
    std::string out;
    (void)DecodeMutf8(p, static_cast<size_t>(end - p), &out,
                      /*lossy=*/false);
    if (string_arena == nullptr || out.size() > 0x7fffffffu) {
      return kEmpty;  // arena 分配失败时保持可用但不缓存
    }
    const size_t need = (4u + out.size() + 1u + 3u) & ~size_t{3u};
    if (string_arena_used + need > string_arena_cap) {
      return kEmpty;
    }
    uint8_t* dst = string_arena + string_arena_used;
    const uint32_t len = static_cast<uint32_t>(out.size());
    std::memcpy(dst, &len, 4);
    if (len != 0) std::memcpy(dst + 4, out.data(), len);
    dst[4 + len] = 0;
    const uint32_t new_slot = static_cast<uint32_t>(string_arena_used) + 1u;
    string_arena_used += need;
    decoded_string_offsets.emplace(idx, new_slot);
    slot = new_slot;
  }
  const uint8_t* cached = string_arena + (slot - 1u);
  uint32_t len = 0;
  std::memcpy(&len, cached, 4);
  return std::string_view(reinterpret_cast<const char*>(cached + 4), len);
}

uint32_t DexFile::Impl::TypeListCount(uint32_t off) const {
  if (off == 0 || !InBounds(off, 4, file_size)) {
    return 0;
  }
  return Rd32(data + off);
}

uint32_t DexFile::Impl::TypeListTypeIdx(uint32_t off, uint32_t i) const {
  if (off == 0 || !InBounds(off, 4, file_size)) {
    return kNoIndex;
  }
  uint32_t count = Rd32(data + off);
  if (i >= count) {
    return kNoIndex;
  }
  // 64 位算 off + 4 + i*2 + 2，防 u32 回绕。
  uint64_t entry = static_cast<uint64_t>(off) + 4u + static_cast<uint64_t>(i) * 2u;
  if (entry + 2u > file_size) {
    return kNoIndex;
  }
  return Rd16(data + entry);
}

bool DexFile::Impl::DecodeClassData(uint32_t off, ClassData* out,
                                    std::string* error) const {
  const uint8_t* p = data + off;
  const uint8_t* end = data + file_size;
  uint32_t num_static = 0;
  uint32_t num_instance = 0;
  uint32_t num_direct = 0;
  uint32_t num_virtual = 0;
  if (!ReadUleb128(&p, end, &num_static) ||
      !ReadUleb128(&p, end, &num_instance) ||
      !ReadUleb128(&p, end, &num_direct) ||
      !ReadUleb128(&p, end, &num_virtual)) {
    return Fail(error, "truncated class_data_item counts");
  }

  // class_data_item：ULEB 流四段（对照 class_accessor-inl.h VisitFieldsAndMethods）。
  // field_idx_diff/method_idx_diff 为增量，累积为绝对 idx。
  auto read_fields = [&](uint32_t count, std::vector<EncodedField>* dst,
                         const char* what) -> bool {
    uint64_t idx = 0;
    dst->reserve(count);
    for (uint32_t i = 0; i < count; ++i) {
      uint32_t diff = 0;
      uint32_t access_flags = 0;
      if (!ReadUleb128(&p, end, &diff) ||
          !ReadUleb128(&p, end, &access_flags)) {
        if (error != nullptr) {
          *error = std::string("truncated class_data ") + what;
        }
        return false;
      }
      idx += diff;
      if (idx >= field_ids_size) {
        return Fail(error, "class_data field_idx out of range");
      }
      dst->push_back({static_cast<uint32_t>(idx), access_flags});
    }
    return true;
  };
  auto read_methods = [&](uint32_t count, std::vector<EncodedMethod>* dst,
                          const char* what) -> bool {
    uint64_t idx = 0;
    dst->reserve(count);
    for (uint32_t i = 0; i < count; ++i) {
      uint32_t diff = 0;
      uint32_t access_flags = 0;
      uint32_t code_off = 0;
      if (!ReadUleb128(&p, end, &diff) ||
          !ReadUleb128(&p, end, &access_flags) ||
          !ReadUleb128(&p, end, &code_off)) {
        if (error != nullptr) {
          *error = std::string("truncated class_data ") + what;
        }
        return false;
      }
      idx += diff;
      if (idx >= method_ids_size) {
        return Fail(error, "class_data method_idx out of range");
      }
      if (code_off != 0 && !InBounds(code_off, kCodeItemHeaderSize, file_size)) {
        return Fail(error, "class_data code_off out of bounds");
      }
      dst->push_back({static_cast<uint32_t>(idx), access_flags, code_off});
    }
    return true;
  };

  if (!read_fields(num_static, &out->static_fields, "static fields") ||
      !read_fields(num_instance, &out->instance_fields, "instance fields") ||
      !read_methods(num_direct, &out->direct_methods, "direct methods") ||
      !read_methods(num_virtual, &out->virtual_methods, "virtual methods")) {
    return false;
  }
  return true;
}

bool DexFile::Impl::DecodeEncodedValue(const uint8_t** pp, const uint8_t* end,
                                       EncodedValue* out,
                                       std::string* error) const {
  const uint8_t* p = *pp;
  if (p >= end) {
    return Fail(error, "truncated encoded_value");
  }
  uint8_t header = *p++;
  uint8_t type = header & kValueTypeMask;
  int arg = header >> kValueArgShift;  // 零基字节数
  size_t width = static_cast<size_t>(arg) + 1;

  auto need = [&](size_t n) -> bool {
    if (static_cast<size_t>(end - p) < n) {
      return Fail(error, "truncated encoded_value payload");
    }
    return true;
  };

  out->kind = EncodedValue::Kind::kZero;
  out->int_value = 0;
  out->bits = 0;
  out->idx = 0;

  switch (type) {
    case kValueByte: {
      if (width > 1 || !need(width)) return Fail(error, "bad VALUE_BYTE");
      int64_t v = ReadSignedInt(p, arg);
      p += width;
      out->kind = (v == 0) ? EncodedValue::Kind::kZero : EncodedValue::Kind::kInt;
      out->int_value = v;
      break;
    }
    case kValueShort: {
      if (width > 2 || !need(width)) return Fail(error, "bad VALUE_SHORT");
      int64_t v = ReadSignedInt(p, arg);
      p += width;
      out->kind = (v == 0) ? EncodedValue::Kind::kZero : EncodedValue::Kind::kInt;
      out->int_value = v;
      break;
    }
    case kValueChar: {
      if (width > 2 || !need(width)) return Fail(error, "bad VALUE_CHAR");
      int64_t v = ReadUnsignedInt(p, arg, /*fill_on_right=*/false);
      p += width;
      out->kind = (v == 0) ? EncodedValue::Kind::kZero : EncodedValue::Kind::kInt;
      out->int_value = v;
      break;
    }
    case kValueInt: {
      if (width > 4 || !need(width)) return Fail(error, "bad VALUE_INT");
      int64_t v = ReadSignedInt(p, arg);
      p += width;
      out->kind = (v == 0) ? EncodedValue::Kind::kZero : EncodedValue::Kind::kInt;
      out->int_value = v;
      break;
    }
    case kValueLong: {
      if (width > 8 || !need(width)) return Fail(error, "bad VALUE_LONG");
      int64_t v = ReadSignedLong(p, arg);
      p += width;
      out->kind = (v == 0) ? EncodedValue::Kind::kZero : EncodedValue::Kind::kLong;
      out->int_value = v;
      break;
    }
    case kValueFloat: {
      if (width > 4 || !need(width)) return Fail(error, "bad VALUE_FLOAT");
      uint64_t bits = ReadUnsignedInt(p, arg, /*fill_on_right=*/true);
      p += width;
      out->kind = (bits == 0) ? EncodedValue::Kind::kZero : EncodedValue::Kind::kFloat;
      out->bits = bits;
      break;
    }
    case kValueDouble: {
      if (width > 8 || !need(width)) return Fail(error, "bad VALUE_DOUBLE");
      uint64_t bits = ReadUnsignedLong(p, arg, /*fill_on_right=*/true);
      p += width;
      out->kind = (bits == 0) ? EncodedValue::Kind::kZero : EncodedValue::Kind::kDouble;
      out->bits = bits;
      break;
    }
    case kValueString: {
      if (width > 4 || !need(width)) return Fail(error, "bad VALUE_STRING");
      uint32_t idx = ReadUnsignedInt(p, arg, /*fill_on_right=*/false);
      p += width;
      if (idx >= string_ids_size) {
        return Fail(error, "encoded_value string_idx out of range");
      }
      out->kind = EncodedValue::Kind::kString;
      out->idx = idx;
      break;
    }
    case kValueType: {
      if (width > 4 || !need(width)) return Fail(error, "bad VALUE_TYPE");
      uint32_t idx = ReadUnsignedInt(p, arg, /*fill_on_right=*/false);
      p += width;
      if (idx >= type_ids_size) {
        return Fail(error, "encoded_value type_idx out of range");
      }
      out->kind = EncodedValue::Kind::kType;
      out->idx = idx;
      break;
    }
    case kValueNull: {
      // 对照 EncodedArrayValueIterator：kNull/kBoolean 无 payload（width=0）。
      out->kind = EncodedValue::Kind::kNull;
      break;
    }
    case kValueBoolean: {
      out->kind = EncodedValue::Kind::kBoolean;
      out->int_value = (arg != 0) ? 1 : 0;
      break;
    }
    default:
      return Fail(error, "unsupported encoded_value type");
  }
  *pp = p;
  return true;
}

bool DexFile::Impl::DecodeEncodedArray(uint32_t off,
                                       std::vector<EncodedValue>* out,
                                       std::string* error) const {
  const uint8_t* p = data + off;
  const uint8_t* end = data + file_size;
  uint32_t size = 0;
  if (!ReadUleb128(&p, end, &size)) {
    return Fail(error, "truncated encoded_array size");
  }
  out->reserve(size);
  for (uint32_t i = 0; i < size; ++i) {
    EncodedValue v;
    if (!DecodeEncodedValue(&p, end, &v, error)) {
      return false;
    }
    out->push_back(v);
  }
  return true;
}

bool DexFile::Impl::DecodeCodeItem(uint32_t code_off, CodeItem* out,
                                   std::string* error) const {
  // CodeItem 4 字节对齐（standard_dex_file.h: kAlignment = 4）。
  if ((code_off & 3) != 0) {
    return Fail(error, "unaligned code_off");
  }
  if (!InBounds(code_off, kCodeItemHeaderSize, file_size)) {
    return Fail(error, "code_item out of bounds");
  }
  const uint8_t* p = data + code_off;
  out->registers_size = Rd16(p);
  out->ins_size = Rd16(p + 2);
  out->outs_size = Rd16(p + 4);
  out->tries_size = Rd16(p + 6);
  const uint32_t debug_info_off = Rd32(p + 8);
  out->insns_size = Rd32(p + 12);
  if (debug_info_off != 0 && debug_info_off >= file_size) {
    return Fail(error, "debug_info_off out of bounds");
  }
  uint64_t insns_bytes = static_cast<uint64_t>(out->insns_size) * 2u;
  if (!InBounds(code_off + kCodeItemHeaderSize, insns_bytes, file_size)) {
    return Fail(error, "code_item insns out of bounds");
  }
  out->insns = reinterpret_cast<const uint16_t*>(data + code_off + kCodeItemHeaderSize);

  if (out->tries_size == 0) {
    out->tries_off = 0;
    return true;
  }
  // tries_size > 0：try_item 数组紧随 insns 之后按 4 字节对齐
  // （对照 dex_file-inl.h GetTryItems = RoundUp(insns_end, 4)）。
  uint64_t insns_end = static_cast<uint64_t>(code_off) + kCodeItemHeaderSize + insns_bytes;
  uint64_t tries_start = (insns_end + 3u) & ~static_cast<uint64_t>(3u);
  uint64_t tries_bytes = static_cast<uint64_t>(out->tries_size) * kTryItemSize;
  if (!InBounds(static_cast<uint32_t>(tries_start), tries_bytes, file_size)) {
    return Fail(error, "code_item try_items out of bounds");
  }
  out->tries_off = static_cast<uint32_t>(tries_start);
  return true;
}

const CodeItem* DexFile::Impl::GetCodeItemCached(uint32_t code_off,
                                                std::string* error) const {
  auto find_index = [this](uint32_t off) -> uint32_t {
    if (code_item_index.empty()) return 0;
    const uint32_t mask = static_cast<uint32_t>(code_item_index.size() - 1);
    uint32_t h = off * 2654435761u;
    h ^= h >> 16;
    uint32_t pos = h & mask;
    for (;;) {
      const uint32_t entry = code_item_index[pos];
      if (entry == 0) return 0;
      if (code_item_offs[entry - 1] == off) return entry;
      pos = (pos + 1) & mask;
    }
  };
  {
    std::lock_guard<std::mutex> lock(code_items_mutex);
    const uint32_t entry = find_index(code_off);
    if (entry != 0) return &code_items[entry - 1];
  }
  CodeItem item;
  if (!DecodeCodeItem(code_off, &item, error)) {
    return nullptr;
  }
  std::lock_guard<std::mutex> lock(code_items_mutex);
  const uint32_t existing = find_index(code_off);
  if (existing != 0) return &code_items[existing - 1];
  if (code_item_index.empty() ||
      (code_item_offs.size() + 1) * 10 >= code_item_index.size() * 7) {
    size_t new_cap = code_item_index.empty() ? 256 : code_item_index.size() * 2;
    std::vector<uint32_t> index(new_cap, 0);
    const uint32_t mask = static_cast<uint32_t>(new_cap - 1);
    for (size_t i = 0; i < code_item_offs.size(); ++i) {
      uint32_t h = code_item_offs[i] * 2654435761u;
      h ^= h >> 16;
      uint32_t pos = h & mask;
      while (index[pos] != 0) pos = (pos + 1) & mask;
      index[pos] = static_cast<uint32_t>(i) + 1;
    }
    code_item_index.swap(index);
  }
  const uint32_t idx = static_cast<uint32_t>(code_item_offs.size());
  code_items.push_back(item);
  code_item_offs.push_back(code_off);
  const uint32_t mask = static_cast<uint32_t>(code_item_index.size() - 1);
  uint32_t h = code_off * 2654435761u;
  h ^= h >> 16;
  uint32_t pos = h & mask;
  while (code_item_index[pos] != 0) pos = (pos + 1) & mask;
  code_item_index[pos] = idx + 1;
  return &code_items[idx];
}

// ---- DexFile 公共接口 ----

// static
std::unique_ptr<DexFile> DexFile::Open(const uint8_t* data, size_t size,
                                       std::string* error) {
  if (!VerifyDexFile(data, size, error)) {
    return nullptr;
  }
  auto dex = std::unique_ptr<DexFile>(new DexFile());
  dex->data_ = data;
  dex->size_ = size;
  dex->impl_ = std::make_unique<Impl>();
  Impl* impl = dex->impl_.get();
  impl->data = data;
  impl->file_size = Rd32(data + kOffFileSize);
  impl->checksum = Rd32(data + kOffChecksum);
  impl->string_ids_size = Rd32(data + kOffStringIdsSize);
  impl->string_ids_off = Rd32(data + kOffStringIdsOff);
  impl->type_ids_size = Rd32(data + kOffTypeIdsSize);
  impl->type_ids_off = Rd32(data + kOffTypeIdsOff);
  impl->proto_ids_size = Rd32(data + kOffProtoIdsSize);
  impl->proto_ids_off = Rd32(data + kOffProtoIdsOff);
  impl->field_ids_size = Rd32(data + kOffFieldIdsSize);
  impl->field_ids_off = Rd32(data + kOffFieldIdsOff);
  impl->method_ids_size = Rd32(data + kOffMethodIdsSize);
  impl->method_ids_off = Rd32(data + kOffMethodIdsOff);
  impl->class_defs_size = Rd32(data + kOffClassDefsSize);
  impl->class_defs_off = Rd32(data + kOffClassDefsOff);
  if (!impl->ParseTables(error)) {
    return nullptr;
  }
  return dex;
}

DexFile::~DexFile() = default;

uint32_t DexFile::checksum() const {
  return impl_->checksum;
}

std::string_view DexFile::GetString(uint32_t idx) const {
  return impl_->GetStringCached(idx);
}

std::string_view DexFile::GetTypeDescriptor(uint32_t idx) const {
  if (idx >= impl_->type_ids_size) {
    return {};
  }
  uint32_t string_idx = Rd32(impl_->data + impl_->type_ids_off + idx * 4);
  return impl_->GetStringCached(string_idx);
}

uint32_t DexFile::NumStringIds() const {
  return impl_->string_ids_size;
}

uint32_t DexFile::NumTypeIds() const {
  return impl_->type_ids_size;
}

uint32_t DexFile::NumFieldIds() const {
  return impl_->field_ids_size;
}

uint32_t DexFile::NumMethodIds() const {
  return impl_->method_ids_size;
}

ProtoId DexFile::GetProto(uint32_t idx) const {
  if (idx >= impl_->proto_ids_size) {
    return kEmptyProto;
  }
  const uint8_t* p = impl_->data + impl_->proto_ids_off + idx * 12;
  ProtoId out;
  out.shorty_idx = Rd32(p);
  out.return_type_idx = Rd32(p + 4);
  out.parameters_off = Rd32(p + 8);
  return out;
}

FieldId DexFile::GetFieldId(uint32_t idx) const {
  if (idx >= impl_->field_ids_size) {
    return kEmptyField;
  }
  const uint8_t* p = impl_->data + impl_->field_ids_off + idx * 8;
  FieldId out;
  out.class_idx = Rd16(p);
  out.type_idx = Rd16(p + 2);
  out.name_idx = Rd32(p + 4);
  return out;
}

MethodId DexFile::GetMethodId(uint32_t idx) const {
  if (idx >= impl_->method_ids_size) {
    return kEmptyMethod;
  }
  const uint8_t* p = impl_->data + impl_->method_ids_off + idx * 8;
  MethodId out;
  out.class_idx = Rd16(p);
  out.proto_idx = Rd16(p + 2);
  out.name_idx = Rd32(p + 4);
  return out;
}

uint32_t DexFile::GetProtoParamCount(uint32_t proto_idx) const {
  if (proto_idx >= impl_->proto_ids_size) {
    return 0;
  }
  const uint8_t* p = impl_->data + impl_->proto_ids_off + proto_idx * 12;
  return impl_->TypeListCount(Rd32(p + 8));
}

uint32_t DexFile::GetProtoParamTypeIdx(uint32_t proto_idx, uint32_t i) const {
  if (proto_idx >= impl_->proto_ids_size) {
    return kNoIndex;
  }
  const uint8_t* p = impl_->data + impl_->proto_ids_off + proto_idx * 12;
  return impl_->TypeListTypeIdx(Rd32(p + 8), i);
}

uint32_t DexFile::NumClassDefs() const {
  return impl_->class_defs_size;
}

ClassDef DexFile::GetClassDef(uint32_t i) const {
  if (i >= impl_->class_defs_size) {
    return kEmptyClassDef;
  }
  const uint8_t* p = impl_->data + impl_->class_defs_off + i * 32;
  ClassDef out;
  out.class_idx = Rd32(p);
  out.access_flags = Rd32(p + 4);
  out.superclass_idx = Rd32(p + 8);
  out.interfaces_off = Rd32(p + 12);
  out.source_file_idx = Rd32(p + 16);
  out.annotations_off = Rd32(p + 20);
  out.class_data_off = Rd32(p + 24);
  out.static_values_off = Rd32(p + 28);
  return out;
}

int DexFile::FindClassDefIndexByDescriptor(std::string_view descriptor) const {
  Impl* impl = impl_.get();
  std::call_once(impl->descriptor_index_once, [this, impl]() {
    auto descriptor_of = [this](uint32_t class_def_idx) {
      return GetTypeDescriptor(GetClassDef(class_def_idx).class_idx);
    };
    auto& index = impl->descriptor_index;
    index.resize(impl->class_defs_size);
    for (uint32_t i = 0; i < impl->class_defs_size; ++i) index[i] = i;
    std::sort(index.begin(), index.end(), [&](uint32_t a, uint32_t b) {
      const std::string_view av = descriptor_of(a);
      const std::string_view bv = descriptor_of(b);
      if (av != bv) return av < bv;
      return a < b;
    });
    // 重复 descriptor 取最小 class_def_idx（与 ART 首个定义优先一致）。
    size_t out = 0;
    for (size_t i = 0; i < index.size(); ++i) {
      if (out != 0 && descriptor_of(index[out - 1]) == descriptor_of(index[i])) {
        continue;
      }
      index[out++] = index[i];
    }
    index.resize(out);
    // 去重后按同一顺序固化 descriptor 键，后续二分无需再走 GetClassDef/
    // GetTypeDescriptor 解码；GetStringCached 的视图在 DexFile 生命周期内稳定。
    auto& keys = impl->descriptor_keys;
    keys.resize(out);
    for (size_t i = 0; i < out; ++i) keys[i] = descriptor_of(index[i]);
  });
  const auto& vec = impl->descriptor_index;
  const auto& keys = impl->descriptor_keys;
  size_t lo = 0, hi = keys.size();
  while (lo < hi) {
    const size_t mid = lo + (hi - lo) / 2;
    if (keys[mid] < descriptor) {
      lo = mid + 1;
    } else {
      hi = mid;
    }
  }
  if (lo == keys.size() || keys[lo] != descriptor) {
    return -1;
  }
  return static_cast<int>(vec[lo]);
}

uint32_t DexFile::GetInterfaceCount(uint32_t class_def_idx) const {
  if (class_def_idx >= impl_->class_defs_size) {
    return 0;
  }
  return impl_->TypeListCount(GetClassDef(class_def_idx).interfaces_off);
}

uint32_t DexFile::GetInterfaceTypeIdx(uint32_t class_def_idx, uint32_t i) const {
  if (class_def_idx >= impl_->class_defs_size) {
    return kNoIndex;
  }
  return impl_->TypeListTypeIdx(GetClassDef(class_def_idx).interfaces_off, i);
}

bool DexFile::GetClassData(uint32_t class_def_idx, ClassData* out,
                           std::string* error) const {
  if (out == nullptr) {
    return Fail(error, "null ClassData out");
  }
  *out = ClassData();
  if (class_def_idx >= impl_->class_defs_size) {
    return Fail(error, "class_def idx out of range");
  }
  uint32_t off = GetClassDef(class_def_idx).class_data_off;
  if (off == 0) {
    return true;  // 无 class_data
  }
  return impl_->DecodeClassData(off, out, error);
}

bool DexFile::GetStaticValues(uint32_t class_def_idx,
                              std::vector<EncodedValue>* out,
                              std::string* error) const {
  if (out == nullptr) {
    return Fail(error, "null EncodedValue out");
  }
  out->clear();
  if (class_def_idx >= impl_->class_defs_size) {
    return Fail(error, "class_def idx out of range");
  }
  uint32_t off = GetClassDef(class_def_idx).static_values_off;
  if (off == 0) {
    return true;  // 无静态值
  }
  return impl_->DecodeEncodedArray(off, out, error);
}

const CodeItem* DexFile::GetCodeItem(uint32_t code_off,
                                     std::string* error) const {
  if (code_off == 0) {
    return nullptr;  // abstract/native：无 code_item，不算错误
  }
  return impl_->GetCodeItemCached(code_off, error);
}

}  // namespace nestvm::dex
