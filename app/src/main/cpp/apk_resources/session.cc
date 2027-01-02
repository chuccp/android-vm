// APK Session：zip 解析（stored/deflate via zlib）+ binary xml Manifest 最小解析
#include "memory/clean_page_reclaimer.h"
#include "apk_resources/session.h"
#include "hostbridge/host_values.h"
#include "hostbridge/display_metrics.h"
#include "model/view_diag.h"

#include <zlib.h>

#if defined(__ANDROID__)
#include <android/log.h>
#include <sys/system_properties.h>
#endif

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <cstdio>
#include <deque>
#include <thread>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>

namespace nestvm::apk {

using model::ResourceHit;

namespace {

// ---- 最小 zip 读取（EOCD -> central directory -> entry data）----

constexpr uint32_t kZipSigLocal = 0x04034b50;
constexpr uint32_t kZipSigCentral = 0x02014b50;
constexpr uint32_t kZipSigEocd = 0x06054b50;
constexpr uint16_t kMethodStored = 0;
constexpr uint16_t kMethodDeflate = 8;

struct ZipEntry {
  std::string name;
  uint16_t method = 0;
  uint32_t compressed_size = 0;
  uint32_t uncompressed_size = 0;
  uint32_t local_header_off = 0;
};

uint16_t Rd16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }
uint32_t Rd32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0] | (p[1] << 8) | (p[2] << 16) | (p[3] << 24));
}

bool Inflate(const uint8_t* src, size_t src_len, size_t dst_len, std::vector<uint8_t>* out) {
  out->resize(dst_len);
  z_stream zs{};
  zs.next_in = const_cast<Bytef*>(src);
  zs.avail_in = static_cast<uInt>(src_len);
  zs.next_out = out->data();
  zs.avail_out = static_cast<uInt>(dst_len);
  if (inflateInit2(&zs, -MAX_WBITS) != Z_OK) return false;  // raw deflate
  int rc = inflate(&zs, Z_FINISH);
  inflateEnd(&zs);
  return rc == Z_STREAM_END && zs.total_out == dst_len;
}

bool ReadFile(const std::string& path, std::vector<uint8_t>* out, std::string* error) {
  std::ifstream f(path, std::ios::binary);
  if (!f) {
    *error = "cannot open: " + path;
    return false;
  }
  f.seekg(0, std::ios::end);
  out->resize(static_cast<size_t>(f.tellg()));
  f.seekg(0);
  f.read(reinterpret_cast<char*>(out->data()), out->size());
  return true;
}


// ---- binary xml（AndroidManifest.xml）最小解析 ----
// ResChunk 结构：header{type:u16, headerSize:u16, size:u32}；
// string pool (0x0001)、start element (0x0102)。

constexpr uint16_t kResXmlType = 0x0003;
constexpr uint16_t kResStringPoolType = 0x0001;
constexpr uint16_t kResXmlResourceMapType = 0x0180;
constexpr uint16_t kResStartElementType = 0x0102;
constexpr uint16_t kResEndElementType = 0x0103;

// AXML typed value 类型（Res_value dataType；AOSP TypedValue 同值）
constexpr uint8_t kTypeString = 0x03;
constexpr uint8_t kTypeFloat = 0x04;
constexpr uint8_t kTypeIntDec = 0x10;
constexpr uint8_t kTypeIntBoolean = 0x12;

// 元素属性（raw 字符串 + typed value；manifest 值投影原料）
struct XmlAttr {
  std::string key;
  std::string val;  // rawValue 字符串（命中 string pool 时）
  uint8_t vtype = 0;
  uint32_t vdata = 0;
};

// 栈式元素帧：<meta-data> 归父帧、intent-filter 标记父帧（AOSP 同层级语义）。
struct ElemFrame {
  std::string elem;
  std::vector<XmlAttr> attrs;
  std::vector<MetaEntry> metas;  // 子 <meta-data>（application/provider 帧收集）
  std::vector<UsesLibraryEntry> uses_libraries;  // 子 <uses-library>（application 帧收集）
  std::vector<IntentFilterEntry> filters;  // 子 <intent-filter>（activity 帧收集）
  std::vector<std::string> actions;    // intent-filter 帧子 <action>
  std::vector<std::string> categories; // intent-filter 帧子 <category>
  std::vector<IntentFilterData> data;  // intent-filter 帧子 <data>
  bool has_intent_filter = false;
  bool launcher = false;  // intent-filter 内含 LAUNCHER category
};

const XmlAttr* FindAttr(const ElemFrame& f, const char* key) {
  for (const auto& a : f.attrs) {
    if (a.key == key) return &a;
  }
  return nullptr;
}

std::string AttrStr(const ElemFrame& f, const char* key) {
  const XmlAttr* a = FindAttr(f, key);
  return a != nullptr ? a->val : std::string();
}

// 整型属性（TYPE_INT_* 族；AOSP TypedValue.TYPE_FIRST_INT..LAST_INT）
bool AttrInt(const ElemFrame& f, const char* key, int32_t* out) {
  const XmlAttr* a = FindAttr(f, key);
  if (a == nullptr || (a->vtype & 0xF0) != kTypeIntDec) return false;
  *out = static_cast<int32_t>(a->vdata);
  return true;
}

// 引用型属性（TYPE_REFERENCE：@0x7f... 资源 id；theme/icon 等）
bool AttrRef(const ElemFrame& f, const char* key, int32_t* out) {
  const XmlAttr* a = FindAttr(f, key);
  if (a == nullptr || a->vtype != 0x01) return false;
  *out = static_cast<int32_t>(a->vdata);
  return true;
}

// 布尔属性（TYPE_INT_BOOLEAN；缺省回落 def，AOSP getBoolean 同口径）
bool AttrBool(const ElemFrame& f, const char* key, bool def) {
  const XmlAttr* a = FindAttr(f, key);
  if (a == nullptr) return def;
  if (a->vtype == kTypeIntBoolean) return a->vdata != 0;
  return def;
}

// <meta-data> 属性组 -> 投影条目（AOSP PackageParser.parseMetaData 同型：
// android:value 按 typed value 分型；android:resource -> int 资源 id；
// 无 name 或无值/资源 -> 不成条目）。
bool BuildMetaEntry(const std::vector<XmlAttr>& attrs, MetaEntry* out) {
  MetaEntry m;
  const XmlAttr* name = nullptr;
  const XmlAttr* value = nullptr;
  const XmlAttr* resource = nullptr;
  for (const auto& a : attrs) {
    if (a.key == "name") name = &a;
    else if (a.key == "value") value = &a;
    else if (a.key == "resource") resource = &a;
  }
  if (name == nullptr || name->val.empty()) return false;
  m.name = name->val;
  if (value != nullptr) {
    switch (value->vtype) {
      case kTypeString:
        m.type = MetaEntry::Type::kString;
        m.str = value->val;
        break;
      case kTypeIntBoolean:
        m.type = MetaEntry::Type::kBool;
        m.num = value->vdata != 0 ? 1 : 0;
        break;
      case kTypeFloat:
        m.type = MetaEntry::Type::kFloat;
        std::memcpy(&m.f, &value->vdata, sizeof(m.f));
        break;
      default:
        if ((value->vtype & 0xF0) == kTypeIntDec) {
          m.type = MetaEntry::Type::kInt;
          m.num = static_cast<int32_t>(value->vdata);
        } else {
          return false;  // AOSP：其余类型不入 Bundle（warn 后跳过）
        }
        break;
    }
  } else if (resource != nullptr) {
    m.type = MetaEntry::Type::kResource;
    m.num = static_cast<int32_t>(resource->vdata);
  } else {
    return false;
  }
  *out = std::move(m);
  return true;
}

struct StringPool {
  std::vector<std::string> strings;
};

bool ParseStringPool(const uint8_t* p, size_t size, StringPool* pool) {
  if (size < 28) return false;
  uint16_t header_size = Rd16(p + 2);
  if (header_size < 28 || header_size > size) return false;
  uint32_t string_count = Rd32(p + 8);
  uint32_t flags = Rd32(p + 16);
  uint32_t strings_start = Rd32(p + 20);
  bool utf8 = (flags & (1u << 8)) != 0;
  // 大 APK（如飞书 302k 条全局字符串）远超旧 0x10000 上限；只做防溢出的
  // 合理上限，并按 header_size 定位 offsets 数组（ResStringPool_header）。
  if (string_count > 0x400000) return false;
  if (strings_start > size || header_size + 4ull * string_count > size) return false;
  const uint8_t* end = p + size;
  pool->strings.reserve(string_count);
  for (uint32_t i = 0; i < string_count; i++) {
    uint32_t off = Rd32(p + header_size + i * 4);
    uint64_t s_off = static_cast<uint64_t>(strings_start) + off;
    if (s_off >= size) return false;
    const uint8_t* s = p + s_off;
    if (utf8) {
      // u8 charLen（可 2 字节）+ u8 byteLen（可 2 字节）+ bytes + \0
      auto len8 = [&](const uint8_t** q, uint32_t* out_len) -> bool {
        if (*q >= end) return false;
        uint32_t v = **q;
        (*q)++;
        if (v & 0x80) {
          if (*q >= end) return false;
          v = ((v & 0x7F) << 8) | **q;
          (*q)++;
        }
        *out_len = v;
        return true;
      };
      const uint8_t* q = s;
      uint32_t char_len = 0, byte_len = 0;
      if (!len8(&q, &char_len) || !len8(&q, &byte_len)) return false;
      if (q + byte_len > end) return false;
      pool->strings.emplace_back(reinterpret_cast<const char*>(q), byte_len);
    } else {
      // u16 charLen（可 2 字节）+ utf16 + \0
      if (s + 2 > end) return false;
      uint32_t char_len = Rd16(s);
      const uint8_t* q = s + 2;
      if (char_len & 0x8000) {
        if (q + 2 > end) return false;
        char_len = ((char_len & 0x7FFF) << 16) | Rd16(q);
        q += 2;
      }
      if (q + static_cast<uint64_t>(char_len) * 2 > end) return false;
      std::string out;
      out.reserve(char_len * 3);
      for (uint32_t j = 0; j < char_len; j++) {
        uint32_t c = Rd16(q + j * 2);
        if (c >= 0xD800 && c <= 0xDBFF && j + 1 < char_len) {
          uint32_t lo = Rd16(q + (j + 1) * 2);
          if (lo >= 0xDC00 && lo <= 0xDFFF) {
            j++;
            c = 0x10000 + ((c - 0xD800) << 10) + (lo - 0xDC00);
          }
        }
        if (c < 0x80) {
          out.push_back(static_cast<char>(c));
        } else if (c < 0x800) {
          out.push_back(static_cast<char>(0xC0 | (c >> 6)));
          out.push_back(static_cast<char>(0x80 | (c & 0x3F)));
        } else if (c < 0x10000) {
          out.push_back(static_cast<char>(0xE0 | (c >> 12)));
          out.push_back(static_cast<char>(0x80 | ((c >> 6) & 0x3F)));
          out.push_back(static_cast<char>(0x80 | (c & 0x3F)));
        } else {
          out.push_back(static_cast<char>(0xF0 | (c >> 18)));
          out.push_back(static_cast<char>(0x80 | ((c >> 12) & 0x3F)));
          out.push_back(static_cast<char>(0x80 | ((c >> 6) & 0x3F)));
          out.push_back(static_cast<char>(0x80 | (c & 0x3F)));
        }
      }
      pool->strings.push_back(std::move(out));
    }
  }
  return true;
}
}  // namespace

// 资源表字符串池：UTF-8 池直接按偏移表 + arsc 只读 mmap 惰性取字符串（零拷贝，
// 字符串页面由干净页回收器按需归还）；仅 UTF-16 池（类型名等极小集合）在解析时
// 转成 UTF-8 存于 deque<string>。
class ResStringPool {
 public:
  uint32_t size() const { return count_; }
  bool empty() const { return count_ == 0; }
  bool Init(const uint8_t* p, size_t size, const char** error) {
    if (size < 28) {
      if (error != nullptr) *error = "pool too small";
      return false;
    }
    const uint16_t header_size = Rd16(p + 2);
    if (header_size < 28 || header_size > size) {
      if (error != nullptr) *error = "pool bad header";
      return false;
    }
    count_ = Rd32(p + 8);
    const uint32_t flags = Rd32(p + 16);
    strings_start_ = Rd32(p + 20);
    utf8_ = (flags & (1u << 8)) != 0;
    if (count_ > 0x400000) {
      if (error != nullptr) *error = "pool too many strings";
      return false;
    }
    if (strings_start_ > size || header_size + 4ull * count_ > size) {
      if (error != nullptr) *error = "pool offsets out of range";
      return false;
    }
    base_ = p;
    size_ = size;
    header_size_ = header_size;
    if (!utf8_) {
      const uint8_t* end = p + size;
      for (uint32_t i = 0; i < count_; ++i) {
        const uint32_t off = Rd32(p + header_size + i * 4);
        const uint64_t s_off = static_cast<uint64_t>(strings_start_) + off;
        if (s_off >= size) {
          if (error != nullptr) *error = "pool string out of range";
          return false;
        }
        const uint8_t* q = p + s_off;
        if (q + 2 > end) {
          if (error != nullptr) *error = "pool utf16 header out of range";
          return false;
        }
        uint32_t char_len = Rd16(q);
        q += 2;
        if (char_len & 0x8000) {
          if (q + 2 > end) {
            if (error != nullptr) *error = "pool utf16 long header";
            return false;
          }
          char_len = ((char_len & 0x7FFF) << 16) | Rd16(q);
          q += 2;
        }
        if (q + static_cast<uint64_t>(char_len) * 2 > end) {
          if (error != nullptr) *error = "pool utf16 body out of range";
          return false;
        }
        std::string decoded;
        decoded.reserve(static_cast<size_t>(char_len) + 1);
        for (uint32_t j = 0; j < char_len; ++j) {
          uint32_t c = Rd16(q + j * 2);
          if (c < 0x80) {
            decoded.push_back(static_cast<char>(c));
          } else if (c < 0x800) {
            decoded.push_back(static_cast<char>(0xC0 | (c >> 6)));
            decoded.push_back(static_cast<char>(0x80 | (c & 0x3F)));
          } else {
            decoded.push_back(static_cast<char>(0xE0 | (c >> 12)));
            decoded.push_back(static_cast<char>(0x80 | ((c >> 6) & 0x3F)));
            decoded.push_back(static_cast<char>(0x80 | (c & 0x3F)));
          }
        }
        owned_.push_back(std::move(decoded));
      }
      owned_views_.reserve(count_);
      for (const auto& v : owned_) owned_views_.emplace_back(v);
    }
    return true;
  }

  std::string_view operator[](uint32_t idx) const {
    if (idx >= count_) return std::string_view();
    if (!utf8_) return owned_views_[idx];
    const uint32_t off = Rd32(base_ + header_size_ + idx * 4);
    const uint64_t s_off = static_cast<uint64_t>(strings_start_) + off;
    if (s_off >= size_) return std::string_view();
    const uint8_t* end = base_ + size_;
    const uint8_t* q = base_ + s_off;
    auto len8 = [&](uint32_t* out_len) -> bool {
      if (q >= end) return false;
      uint32_t v = *q++;
      if (v & 0x80) {
        if (q >= end) return false;
        v = ((v & 0x7F) << 8) | *q++;
      }
      *out_len = v;
      return true;
    };
    uint32_t char_len = 0, byte_len = 0;
    if (!len8(&char_len) || !len8(&byte_len)) return std::string_view();
    if (q + byte_len > end) return std::string_view();
    return std::string_view(reinterpret_cast<const char*>(q), byte_len);
  }

  // 返回稳定 NUL 结尾的 C 字符串（UTF-8 pool 每条串后自带 0 终止符）。
  const char* CStr(uint32_t idx) const {
    if (idx >= count_) return nullptr;
    if (!utf8_) return owned_[idx].c_str();
    const uint32_t off = Rd32(base_ + header_size_ + idx * 4);
    const uint64_t s_off = static_cast<uint64_t>(strings_start_) + off;
    if (s_off >= size_) return nullptr;
    const uint8_t* end = base_ + size_;
    const uint8_t* q = base_ + s_off;
    auto len8 = [&](uint32_t* out_len) -> bool {
      if (q >= end) return false;
      uint32_t v = *q++;
      if (v & 0x80) {
        if (q >= end) return false;
        v = ((v & 0x7F) << 8) | *q++;
      }
      *out_len = v;
      return true;
    };
    uint32_t char_len = 0, byte_len = 0;
    if (!len8(&char_len) || !len8(&byte_len)) return nullptr;
    if (q + byte_len >= end) return nullptr;
    // AOSP ResStringPool_utf8 每条串尾有 NUL 字节。
    if (q[byte_len] != 0) return nullptr;
    return reinterpret_cast<const char*>(q);
  }

 private:
  const uint8_t* base_ = nullptr;
  size_t size_ = 0;
  uint32_t count_ = 0;
  uint32_t strings_start_ = 0;
  uint16_t header_size_ = 0;
  bool utf8_ = false;
  std::deque<std::string> owned_;
  std::vector<std::string_view> owned_views_;
};

namespace {
// 大 zip（APK）只读视图缓存：ReadZipResources 被 inflate/资产读取按次调用，
// 目标 APK 是 171MB——每次整包 read 会让首帧 traversal 多出数秒。
// 大文件走 mmap（零拷贝：不做 171MB 匿名内存拷贝，缺页按需调入 page cache，
// 只触碰中央目录与命中的 layout/asset 条目）；mmap 不可用时回落整读。
struct ZipEntryInfo {
  uint16_t method = 0;
  uint32_t comp_size = 0;
  uint32_t uncomp_size = 0;
  uint32_t local_off = 0;
};
struct ZipBytes {
  const uint8_t* data = nullptr;
  size_t size = 0;
  int64_t mtime = 0;
  void* map_base = nullptr;
  std::vector<uint8_t> owned;
  mutable std::mutex index_mu;
  mutable std::vector<std::pair<std::string, ZipEntryInfo>> index;
  mutable bool index_ready = false;
  mutable bool index_ok = false;
  mutable std::string index_error;

  ~ZipBytes() {
    if (map_base != nullptr) munmap(map_base, size);
  }
};

// 供既有解析体沿用 size()/data() 形态的最小视口。
struct ZipView {
  const uint8_t* ptr = nullptr;
  size_t len = 0;
  size_t size() const { return len; }
  const uint8_t* data() const { return ptr; }
};

std::mutex g_zip_cache_mu;
std::map<std::string, std::shared_ptr<const ZipBytes>> g_zip_cache;
constexpr size_t kZipCacheMinBytes = 8u * 1024u * 1024u;

std::shared_ptr<const ZipBytes> LoadZipBytes(const std::string& path, std::string* error) {
  struct stat st {};
  if (::stat(path.c_str(), &st) != 0) {
    if (error != nullptr) *error = "stat failed: " + path;
    return nullptr;
  }
  const int64_t mtime = static_cast<int64_t>(st.st_mtime);
  {
    std::lock_guard<std::mutex> lk(g_zip_cache_mu);
    auto it = g_zip_cache.find(path);
    if (it != g_zip_cache.end() && it->second->size == static_cast<size_t>(st.st_size) &&
        it->second->mtime == mtime) {
      return it->second;
    }
  }
  auto zb = std::make_shared<ZipBytes>();
  zb->size = static_cast<size_t>(st.st_size);
  zb->mtime = mtime;
  if (zb->size >= kZipCacheMinBytes) {
    int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd >= 0) {
      void* m = ::mmap(nullptr, zb->size, PROT_READ, MAP_PRIVATE, fd, 0);
      ::close(fd);
      if (m != MAP_FAILED) {
        zb->map_base = m;
        zb->data = static_cast<const uint8_t*>(m);
        // 只读文件视图：登记给干净页回收器（周期 DONTNEED，PSS 回零、访问按
        // 缺页从 page cache 重建）。
        nestvm::memory::RegisterCleanFileRange(m, zb->size);
      }
    }
  }
  if (zb->data == nullptr) {
    if (!ReadFile(path, &zb->owned, error)) return nullptr;
    zb->data = zb->owned.data();
    zb->size = zb->owned.size();
  }
  if (zb->size >= kZipCacheMinBytes) {
    std::lock_guard<std::mutex> lk(g_zip_cache_mu);
    auto it = g_zip_cache.find(path);
    if (it != g_zip_cache.end() && it->second->size == zb->size &&
        it->second->mtime == zb->mtime) {
      return it->second;  // 并发加载竞争：另一线程已装入同一版本
    }
    g_zip_cache[path] = zb;  // 覆盖旧版本（APK 更新后 mtime/size 变化）
    return zb;
  }
  return zb;  // 小 zip 不驻留（按次持有，避免碎片缓存膨胀）
}

void BuildZipIndex(const ZipBytes& zip) {
  zip.index.clear();
  zip.index_ok = false;
  if (zip.size < 22) {
    zip.index_error = "zip too small";
    return;
  }
  size_t eocd = 0;
  bool found = false;
  size_t scan_start = zip.size >= 65557 ? zip.size - 65557 : 0;
  for (size_t i = zip.size - 22 + 1; i-- > scan_start;) {
    if (Rd32(zip.data + i) == kZipSigEocd) {
      eocd = i;
      found = true;
      break;
    }
  }
  if (!found) {
    zip.index_error = "zip EOCD not found";
    return;
  }
  const uint16_t entry_count = Rd16(zip.data + eocd + 10);
  const uint32_t cd_off = Rd32(zip.data + eocd + 16);
  zip.index.reserve(entry_count);
  size_t p = cd_off;
  for (uint16_t i = 0; i < entry_count; i++) {
    if (p + 46 > zip.size || Rd32(zip.data + p) != kZipSigCentral) {
      zip.index.clear();
      zip.index_error = "bad central directory";
      return;
    }
    ZipEntryInfo info;
    info.method = Rd16(zip.data + p + 10);
    info.comp_size = Rd32(zip.data + p + 20);
    info.uncomp_size = Rd32(zip.data + p + 24);
    const uint16_t name_len = Rd16(zip.data + p + 28);
    const uint16_t extra_len = Rd16(zip.data + p + 30);
    const uint16_t comment_len = Rd16(zip.data + p + 32);
    info.local_off = Rd32(zip.data + p + 42);
    if (p + 46 + name_len > zip.size) {
      zip.index.clear();
      zip.index_error = "bad central directory name";
      return;
    }
    std::string entry_name(reinterpret_cast<const char*>(zip.data + p + 46), name_len);
    zip.index.emplace_back(std::move(entry_name), info);
    p += 46 + name_len + extra_len + comment_len;
  }
  std::sort(zip.index.begin(), zip.index.end(),
            [](const auto& a, const auto& b) { return a.first < b.first; });
  zip.index_ok = true;
}

const ZipEntryInfo* FindZipEntry(const ZipBytes& zip, const std::string& name) {
  auto it = std::lower_bound(
      zip.index.begin(), zip.index.end(), name,
      [](const std::pair<std::string, ZipEntryInfo>& entry, const std::string& key) {
        return entry.first < key;
      });
  if (it == zip.index.end() || it->first != name) return nullptr;
  return &it->second;
}
}  // namespace

Session::~Session() {
  // DexFile 以裸指针借用 DexBlob 字节；会话内的 DexFile 必须先于 Session
  // 销毁（RunApkLifecycleImpl 的 owned_dex 声明在 sessions 之后，析构逆序
  // 先释放 DexFile）。这里直接释放解压后的 dex 字节，不能推进进程级静态表，
  // 否则同进程多次启动时每次会话泄漏整包 dex 体积（知乎 18 个 dex ≈ 153MB）。
  dex_blobs_.clear();
}

std::unique_ptr<Session> Session::Open(const std::string& path, std::string* error) {
  // 幂等：启动进程级干净文件页回收线程（debug.nestvm.reclaim_ms，默认 15000ms）。
  static std::once_flag reclaim_once;
  std::call_once(reclaim_once, []() {
    // 15s：dex/APK 只读 mmap 冷页定期归还；过于频繁会让正在运行的热点 dex
    // 页反复缺页（实测 3s 回收在活跃高德下持续触发上百 MB madvise）。
    int interval = 15000;
#if defined(__ANDROID__)
    char prop[PROP_VALUE_MAX] = {};
    if (__system_property_get("debug.nestvm.reclaim_ms", prop) > 0) {
      interval = std::atoi(prop);
    }
#endif
    nestvm::memory::StartCleanPageReclaimer(interval);
  });
  // 大 APK 直接 mmap（与资源抽取共用只读视图），避免把整个 171MB APK 拷贝进堆。
  std::shared_ptr<const ZipBytes> zip = LoadZipBytes(path, error);
  if (!zip || zip->data == nullptr) return nullptr;
  auto s = std::unique_ptr<Session>(new Session());
  s->path_ = path;
  s->backing_zip_ = zip;

  // 单 DEX 文件
  if (zip->size >= 4 && std::memcmp(zip->data, "dex\n", 4) == 0) {
    DexBlob blob;
    blob.name = "classes.dex";
    blob.bytes.assign(zip->data, zip->data + zip->size);
    s->dex_blobs_.push_back(std::move(blob));
    return s;
  }
  // APK（zip）
  if (!s->ParseApk(zip->data, zip->size, error)) return nullptr;
  if (s->dex_blobs_.empty()) {
    *error = "no classes*.dex in: " + path;
    return nullptr;
  }
  return s;
}

std::unique_ptr<Session> Session::OpenArchive(const std::string& path, std::string* error) {
  std::shared_ptr<const ZipBytes> zip = LoadZipBytes(path, error);
  if (!zip || zip->data == nullptr) return nullptr;
  auto s = std::unique_ptr<Session>(new Session());
  s->path_ = path;
  s->backing_zip_ = zip;
  if (zip->size < 4 || std::memcmp(zip->data, "PK\x03\x04", 4) != 0) {
    if (error != nullptr) *error = "not a zip/apk archive: " + path;
    return nullptr;
  }
  if (!s->ParseApk(zip->data, zip->size, error)) return nullptr;
  if (!s->has_manifest()) {
    if (error != nullptr) *error = "no AndroidManifest.xml in: " + path;
    return nullptr;
  }
  return s;
}

// 按名抽取 zip entry（中央目录扫描 + 局部解压；见 session.h 契约）
namespace {
}  // namespace

bool ReadZipResources(const std::string& zip_path, const std::string& name,
                      std::vector<ResourceHit>* out, std::string* error) {
  if (out == nullptr) return false;
  out->clear();
  std::shared_ptr<const ZipBytes> zip_holder = LoadZipBytes(zip_path, error);
  if (!zip_holder) return false;
  {
    const ZipBytes& zip = *zip_holder;
    if (!zip.index_ready) {
      std::lock_guard<std::mutex> lk(zip.index_mu);
      if (!zip.index_ready) {
        BuildZipIndex(zip);
        zip.index_ready = true;
      }
    }
    if (!zip.index_ok) {
      if (error != nullptr) *error = zip.index_error;
      return false;
    }
    const ZipEntryInfo* info = FindZipEntry(zip, name);
    if (info == nullptr) return true;  // 查无此条目：out 为空，非致命
    const size_t lp = info->local_off;
    if (lp + 30 > zip.size || Rd32(zip.data + lp) != kZipSigLocal) {
      if (error != nullptr) *error = "bad local header: " + name;
      return false;
    }
    const uint16_t lname = Rd16(zip.data + lp + 26);
    const uint16_t lextra = Rd16(zip.data + lp + 28);
    const size_t data_off = lp + 30 + lname + lextra;
    if (data_off + info->comp_size > zip.size) {
      if (error != nullptr) *error = "entry data out of range: " + name;
      return false;
    }
    const uint8_t* src = zip.data + data_off;
    ResourceHit hit;
    hit.url = "jar:file:" + zip_path + "!/" + name;
    if (info->method == kMethodStored) {
      hit.bytes.assign(src, src + info->comp_size);
    } else if (info->method == kMethodDeflate) {
      if (!Inflate(src, info->comp_size, info->uncomp_size, &hit.bytes)) {
        if (error != nullptr) *error = "inflate failed: " + name;
        return false;
      }
    } else {
      if (error != nullptr) {
        *error = "unsupported zip method: " + std::to_string(info->method);
      }
      return false;
    }
    out->push_back(std::move(hit));
    return true;
  }
}

namespace {
// ResTable：ResTable_header(0x0002) + 全局 string pool + ResTable_package(0x0200)*。
// package：type string pool（类型名，type id = 索引+1+typeIdOffset）、key string
// pool（entry 名）、ResTable_type(0x0201)*（config + offsets[] + entry + Res_value）。
// 文件资源（xml/raw 等）= simple entry + TYPE_STRING -> 全局 pool 的 APK 内路径。

constexpr uint16_t kResTableChunkType = 0x0002;
constexpr uint16_t kResTablePackageChunk = 0x0200;
constexpr uint16_t kResTableTypeChunk = 0x0201;
constexpr uint8_t kTypeRefString = 0x03;  // Res_value TYPE_STRING（文件引用）
constexpr uint32_t kNoEntry = 0xFFFFFFFFu;
constexpr uint16_t kEntryComplex = 0x0001;
// Android 15+ aapt2 压缩 entry：entry 仅 8 字节，布局为
// { key: u16, flags(u8)+dataType(u8): u16, data: u32 }，不再跟随 Res_value。
constexpr uint16_t kEntryCompact = 0x0008;
constexpr uint8_t kTypeFlagSparse = 0x01;
constexpr uint8_t kTypeFlagOffset16 = 0x02;

// 复杂条目（bag/map）的值序项：ResTable_map 的一项。原先 bag 与 style_items
// 各存一份（两个 24B vector 头 = 48B/条目），内容只差一个 name 字段；这里合并
// 成一份 12B 项，条目本体从 80B 压到 24B（资源表实测约 59MB）。
struct ResBagItem {
  uint32_t name = 0;  // ResTable_map.name（style = attr id；数组元素无意义）
  uint32_t data = 0;  // Res_value.data
  uint8_t type = 0;   // Res_value.dataType
};
using ResBag = std::vector<ResBagItem>;

// 资源条目本体：保持 POD、不带 vector；bag 值序放 ResTableData::bags 侧表，
// 仅复杂条目（少数）占用。
struct ResSimpleEntry {
  // simple：Res_value.data / 全局 string pool 索引（is_string 时，原 str_idx
  // 只是冗余副本）；complex：bag 侧表下标 +1（原 bag_index）。
  uint32_t data = 0;
  // ResStringPool 上限 0x400000，key_idx 22 位正好覆盖；其余 flags 打包进
  // 同一 u32，使条目从 12B 压到 8B（~50 万条省 ~2MB，资源表更 cache 友好）。
  // 注意所有成员必须有 =0 初始化：ParseResTypeChunk 里是默认构造局部变量，
  // 漏初始化会让 simple entry 的 complex 位变成随机值。
  uint32_t key_idx : 22 = 0;
  uint32_t vtype : 5 = 0;
  uint32_t defined : 1 = 0;
  uint32_t is_string : 1 = 0;
  uint32_t complex : 1 = 0;
  uint32_t reserved : 2 = 0;
};
static_assert(sizeof(ResSimpleEntry) == 8, "ResSimpleEntry compact layout");
struct ResTypeChunk {
  uint8_t type_id = 0;
  bool default_config = false;
  // 原始 ResTable_config 字节（限定符打分用：density@14、uiMode@29）。
  std::vector<uint8_t> config;
  std::vector<ResSimpleEntry> entries;  // 按 entry index
};
struct ResPkg {
  uint32_t id = 0;
  std::string name;
  ResStringPool type_names;
  ResStringPool key_names;
  std::vector<ResTypeChunk> chunks;
};
struct ResTableData {
  // 持有 APK mmap（stored arsc 直接引用其中字节）或解压后备缓冲（deflate arsc）。
  std::shared_ptr<const ZipBytes> backing_zip;
  std::vector<uint8_t> arsc_owned;
  ResStringPool global_strings;
  std::vector<ResPkg> pkgs;
  std::vector<ResBag> bags;  // 侧表：ResSimpleEntry::data - 1（complex）
  std::vector<uint32_t> bag_parents;  // 与 bags 平行：style parent 资源 id
};

// config = 全零（size 字段外）按默认 config 处理（限定符匹配最小面）
bool IsDefaultConfig(const uint8_t* cfg, size_t avail) {
  if (avail < 4) return true;
  uint32_t size = Rd32(cfg);
  if (size < 4 || size > avail) return true;
  for (uint32_t i = 4; i < size; i++) {
    if (cfg[i] != 0) return false;
  }
  return true;
}

// complex entry（ResTable_map_entry + ResTable_map[]）：bag 值序记录
// （数组元素 = 逐项 (TYPE_STRING, 全局 pool 索引)；Resources.getStringArray 源）。
bool ParseComplexEntry(const uint8_t* e, const uint8_t* end, ResSimpleEntry* out,
                       std::vector<ResBag>* bag_sink,
                       std::vector<uint32_t>* parent_sink) {
  uint16_t entry_size = Rd16(e);
  uint32_t count = Rd32(e + 12);
  if (count > 0x10000) return false;
  out->complex = true;
  const uint32_t parent_id = Rd32(e + 8);  // ResTable_map_entry.parent（style 继承链）
  const uint8_t* m = e + (entry_size >= 16 ? entry_size : 16);
  ResBag items;
  for (uint32_t i = 0; i < count; i++) {
    if (m + 12 > end) break;
    ResBagItem item;
    item.name = Rd32(m + 0);  // ResTable_map.name（style = attr id；+0 起）
    item.type = m[7];
    item.data = Rd32(m + 8);
    items.push_back(item);
    m += 12;
  }
  if (bag_sink != nullptr && (!items.empty() || parent_id != 0)) {
    out->data = static_cast<uint32_t>(bag_sink->size()) + 1;
    bag_sink->push_back(std::move(items));
    if (parent_sink != nullptr) parent_sink->push_back(parent_id);
  }
  return true;
}

// 解析单个 ResTable_entry（含 Res_value 的完整形式，或 compact 8 字节形式）。
bool ParseResEntry(const uint8_t* e, const uint8_t* end, ResSimpleEntry* out,
                   std::vector<ResBag>* bag_sink,
                   std::vector<uint32_t>* parent_sink) {
  if (e + 8 > end) return false;
  uint16_t flags = Rd16(e + 2);
  if ((flags & kEntryCompact) != 0) {
    out->defined = true;
    out->key_idx = Rd16(e);
    out->vtype = e[3];
    out->data = Rd32(e + 4);
    out->is_string = out->vtype == kTypeRefString;
    return true;
  }
  if (e + 12 > end) return false;
  out->defined = true;
  out->key_idx = Rd32(e + 4);
  if ((flags & kEntryComplex) != 0) {
    if (e + 16 > end) return false;
    return ParseComplexEntry(e, end, out, bag_sink, parent_sink);
  }
  if (e + 16 > end) return false;
  out->vtype = e[11];
  out->data = Rd32(e + 12);
  out->is_string = out->vtype == kTypeRefString;
  return true;
}

bool ParseResTypeChunk(const uint8_t* p, size_t size, ResTypeChunk* out,
                         std::vector<ResBag>* bag_sink,
                         std::vector<uint32_t>* parent_sink) {
  if (size < 20) return false;
  out->type_id = p[8];
  uint8_t flags = p[9];
  uint32_t entry_count = Rd32(p + 12);
  uint32_t entries_start = Rd32(p + 16);
  uint16_t header_size = Rd16(p + 2);
  if (entry_count > 0x10000) return false;
  out->default_config = IsDefaultConfig(p + 20, size - 20);
  {
    uint32_t cfg_size = Rd32(p + 20);
    // ResTable_config 实际 ≤84B（AOSP 新版最多 ~88B）；异常/越界尺寸
    // 截到 256B，避免把后续 entry 区当 config 整块拷入常驻内存。
    const uint32_t cfg_copy = cfg_size < 256 ? cfg_size : 256;
    if (cfg_size >= 4 && cfg_copy <= size - 20) {
      out->config.assign(p + 20, p + 20 + cfg_copy);
    }
  }
  const uint8_t* offsets = p + header_size;
  out->entries.resize(entry_count);
  if ((flags & kTypeFlagSparse) != 0) {
    // sparse：(entry index u16, offset/4 u16) 对，按 entry index 排序
    for (uint32_t i = 0; i < entry_count; i++) {
      const uint8_t* pair = offsets + static_cast<size_t>(i) * 4;
      if (pair + 4 > p + size) return false;
      uint16_t idx = Rd16(pair);
      uint32_t off = static_cast<uint32_t>(Rd16(pair + 2)) * 4;
      if (idx >= entry_count) continue;
      const uint8_t* e = p + entries_start + off;
      if (e + 8 > p + size) continue;
      ResSimpleEntry ent;
      if (!ParseResEntry(e, p + size, &ent, bag_sink, parent_sink)) continue;
      out->entries[idx] = ent;
    }
    return true;
  }
  for (uint32_t i = 0; i < entry_count; i++) {
    uint32_t off;
    if ((flags & kTypeFlagOffset16) != 0) {
      const uint8_t* q = offsets + static_cast<size_t>(i) * 2;
      if (q + 2 > p + size) return false;
      uint16_t o16 = Rd16(q);
      if (o16 == 0xFFFF) continue;
      off = static_cast<uint32_t>(o16) * 4;
    } else {
      const uint8_t* q = offsets + static_cast<size_t>(i) * 4;
      if (q + 4 > p + size) return false;
      off = Rd32(q);
      if (off == kNoEntry) continue;
    }
    const uint8_t* e = p + entries_start + off;
    if (e + 8 > p + size) continue;
    ResSimpleEntry ent;
    if (!ParseResEntry(e, p + size, &ent, bag_sink, parent_sink)) continue;
    out->entries[i] = ent;
  }
  return true;
}

bool ParseResTable(const uint8_t* data_ptr, size_t data_size, ResTableData* out,
                   std::string* error) {
  if (data_size < 12 || Rd16(data_ptr) != kResTableChunkType) {
    if (error != nullptr) *error = "not resources.arsc";
    return false;
  }
  size_t p = Rd16(data_ptr + 2);
  bool global_seen = false;
  while (p + 8 <= data_size) {
    uint16_t type = Rd16(data_ptr + p);
    uint32_t size = Rd32(data_ptr + p + 4);
    uint16_t header_size = Rd16(data_ptr + p + 2);
    if (size < 8 || p + size > data_size) break;
    if (type == kResStringPoolType && !global_seen) {
      const char* pool_err = nullptr;
      if (!out->global_strings.Init(data_ptr + p, size, &pool_err)) {
        if (error != nullptr) {
          *error = std::string("arsc: bad global string pool: ") +
                   (pool_err != nullptr ? pool_err : "?");
        }
        return false;
      }
      global_seen = true;
    } else if (type == kResTablePackageChunk) {
      ResPkg pkg;
      pkg.id = Rd32(data_ptr + p + 8);
      // name：u16[128] UTF-16（offset 12，256 字节）
      const uint8_t* np = data_ptr + p + 12;
      for (int i = 0; i < 128; i++) {
        uint16_t c = Rd16(np + i * 2);
        if (c == 0) break;
        if (c < 0x80) {
          pkg.name.push_back(static_cast<char>(c));
        } else if (c < 0x800) {
          pkg.name.push_back(static_cast<char>(0xC0 | (c >> 6)));
          pkg.name.push_back(static_cast<char>(0x80 | (c & 0x3F)));
        } else {
          pkg.name.push_back(static_cast<char>(0xE0 | (c >> 12)));
          pkg.name.push_back(static_cast<char>(0x80 | ((c >> 6) & 0x3F)));
          pkg.name.push_back(static_cast<char>(0x80 | (c & 0x3F)));
        }
      }
      uint32_t type_strings_off = Rd32(data_ptr + p + 268);
      uint32_t key_strings_off = Rd32(data_ptr + p + 276);
      if (type_strings_off < size && key_strings_off < size) {
        const char* pool_err = nullptr;
        if (!pkg.type_names.Init(data_ptr + p + type_strings_off,
                                 size - type_strings_off, &pool_err)) {
          if (error != nullptr) {
            *error = std::string("arsc: bad type string pool: ") +
                     (pool_err != nullptr ? pool_err : "?");
          }
          return false;
        }
        if (!pkg.key_names.Init(data_ptr + p + key_strings_off,
                                size - key_strings_off, &pool_err)) {
          if (error != nullptr) {
            *error = std::string("arsc: bad key string pool: ") +
                     (pool_err != nullptr ? pool_err : "?");
          }
          return false;
        }
      }
      // package 内 ResTable_type 子块
      size_t q = header_size;
      while (q + 8 <= size) {
        uint16_t ctype = Rd16(data_ptr + p + q);
        uint32_t csize = Rd32(data_ptr + p + q + 4);
        if (csize < 8 || q + csize > size) break;
        if (ctype == kResTableTypeChunk) {
          ResTypeChunk chunk;
          if (ParseResTypeChunk(data_ptr + p + q, csize, &chunk, &out->bags,
                               &out->bag_parents)) {
            pkg.chunks.push_back(std::move(chunk));
          }
        }
        q += csize;
      }
      out->pkgs.push_back(std::move(pkg));
    }
    p += size;
  }
  if (!global_seen) {
    if (error != nullptr) *error = "arsc: no global string pool";
    return false;
  }
  return true;
}

// 表缓存（进程内一次解析多查；nil = 解析失败不缓存，错误随调用返回）
const ResTableData* GetResTable(const std::string& apk_path, std::string* error) {
  // 多 guest 线程可并发首次解析同一 APK 的资源表：map 查找/插入必须串行；
  // 解析本身在锁外进行，插入后 unique_ptr 节点地址稳定，返回裸指针安全。
  static std::mutex g_tables_mu;
  static std::map<std::string, std::unique_ptr<ResTableData>> g_tables;
  {
    std::lock_guard<std::mutex> lock(g_tables_mu);
    auto it = g_tables.find(apk_path);
    if (it != g_tables.end()) return it->second.get();
  }
  auto table = std::unique_ptr<ResTableData>(new ResTableData());
  std::shared_ptr<const ZipBytes> zip_holder = LoadZipBytes(apk_path, error);
  if (!zip_holder) return nullptr;
  const uint8_t* arsc_ptr = nullptr;
  size_t arsc_size = 0;
  std::string err;
  {
    const ZipBytes& zip = *zip_holder;
    if (!zip.index_ready) {
      std::lock_guard<std::mutex> lk(zip.index_mu);
      if (!zip.index_ready) {
        BuildZipIndex(zip);
        zip.index_ready = true;
      }
    }
    if (!zip.index_ok) {
      if (error != nullptr) *error = zip.index_error;
      return nullptr;
    }
    const ZipEntryInfo* info = FindZipEntry(zip, "resources.arsc");
    if (info == nullptr) {
      if (error != nullptr) *error = "resources.arsc not found in " + apk_path;
      return nullptr;
    }
    const size_t lp = info->local_off;
    if (lp + 30 > zip.size || Rd32(zip.data + lp) != kZipSigLocal) {
      if (error != nullptr) *error = "bad local header: resources.arsc";
      return nullptr;
    }
    const uint16_t lname = Rd16(zip.data + lp + 26);
    const uint16_t lextra = Rd16(zip.data + lp + 28);
    const size_t data_off = lp + 30 + lname + lextra;
    if (data_off + info->comp_size > zip.size) {
      if (error != nullptr) *error = "resources.arsc out of range";
      return nullptr;
    }
    const uint8_t* src = zip.data + data_off;
    if (info->method == kMethodStored) {
      // 零拷贝：字符串视图直接指向 APK 的只读 mmap（干净文件页可回收）。
      arsc_ptr = src;
      arsc_size = info->comp_size;
      table->backing_zip = zip_holder;
    } else if (info->method == kMethodDeflate) {
      if (!Inflate(src, info->comp_size, info->uncomp_size, &table->arsc_owned)) {
        if (error != nullptr) *error = "resources.arsc inflate failed";
        return nullptr;
      }
      arsc_ptr = table->arsc_owned.data();
      arsc_size = table->arsc_owned.size();
    } else {
      if (error != nullptr) *error = "resources.arsc unsupported zip method";
      return nullptr;
    }
  }
  if (!ParseResTable(arsc_ptr, arsc_size, table.get(), &err)) {
    if (error != nullptr) *error = err;
    return nullptr;
  }
#if defined(__ANDROID__)
  {
    // 资源表体积诊断（每张表一行）：条目本体 sizeof 与侧表 bag 字节，
    // 用来确认条目瘦身（80B -> 24B）确实落到内存上。
    size_t entries = 0;
    size_t chunks = 0;
    for (const auto& pkg : table->pkgs) {
      chunks += pkg.chunks.size();
      for (const auto& chunk : pkg.chunks) entries += chunk.entries.size();
    }
    size_t bag_bytes = 0;
    for (const auto& bag : table->bags) bag_bytes += bag.capacity() * sizeof(ResBagItem);
    __android_log_print(ANDROID_LOG_INFO, "NestVmResTable",
                        "apk=%s chunks=%zu entries=%zu entry_sizeof=%zu entry_kb=%zu bags=%zu bag_kb=%zu",
                        apk_path.c_str(), chunks, entries, sizeof(ResSimpleEntry),
                        (entries * sizeof(ResSimpleEntry)) >> 10, table->bags.size(),
                        bag_bytes >> 10);
  }
#endif
  const ResTableData* raw = table.get();
  std::lock_guard<std::mutex> lock(g_tables_mu);
  auto inserted = g_tables.emplace(apk_path, std::move(table));
  if (!inserted.second) return inserted.first->second.get();
  return raw;
}

// 框架资源（package id 0x01，android:）位于系统 framework-res.apk，
// 不属于任何 guest APK 的资源表；按 AOSP AssetManager 的 framework 资源
// 查找语义回落到系统框架资源表。
const std::string& FrameworkResourcesApkPath() {
  static const std::string path = "/system/framework/framework-res.apk";
  return path;
}

const std::string& ResourceApkPathFor(const std::string& apk_path, uint32_t res_id) {
  return (res_id >> 24) == 0x01 ? FrameworkResourcesApkPath() : apk_path;
}

const ResPkg* FindPkg(const ResTableData& t, uint32_t id, const std::string& name) {
  for (const auto& p : t.pkgs) {
    if (!name.empty()) {
      if (p.name == name) return &p;
    } else if (p.id == id) {
      return &p;
    }
  }
  if (!name.empty()) return nullptr;
  return t.pkgs.empty() ? nullptr : &t.pkgs[0];  // id 未命中回落首包（最小面）
}
}  // namespace


// ---- 解压后 dex 的跨进程磁盘缓存 ----
// 大 APK（如 19 dex ≈170MB）的 classesN.dex 以 deflate 存放，若每次进程冷启动都
// 从 zip 重新 inflate，会固定占用 1s+ 的单核时间。ART 直装不会做这次解压
// （设备上 dex 通常是 stored/映射后的 oat）；这里把 inflate 结果落到 APK 旁的
// .dex_cache 目录，用 APK size/mtime + 每个 entry 原始大小校验版本，命中时直接
// 读回未压缩字节。首次仍正常解压并写入缓存，不改变任何字节语义。
std::string DexCacheDir(const std::string& apk_path) {
  return apk_path + ".dex_cache";
}

bool ReadWholeFile(const std::string& path, std::vector<uint8_t>* out) {
  int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
  if (fd < 0) return false;
  struct stat st {};
  if (::fstat(fd, &st) != 0 || st.st_size <= 0) {
    ::close(fd);
    return false;
  }
  out->resize(static_cast<size_t>(st.st_size));
  size_t done = 0;
  while (done < out->size()) {
    ssize_t n = ::read(fd, out->data() + done, out->size() - done);
    if (n <= 0) {
      ::close(fd);
      out->clear();
      return false;
    }
    done += static_cast<size_t>(n);
  }
  ::close(fd);
  return true;
}

bool WriteWholeFileAtomic(const std::string& path, const uint8_t* data, size_t size) {
  std::string tmp = path + ".tmp." + std::to_string(static_cast<long>(::getpid()));
  int fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
  if (fd < 0) return false;
  size_t done = 0;
  while (done < size) {
    ssize_t n = ::write(fd, data + done, size - done);
    if (n <= 0) {
      ::close(fd);
      ::unlink(tmp.c_str());
      return false;
    }
    done += static_cast<size_t>(n);
  }
  ::close(fd);
  if (::rename(tmp.c_str(), path.c_str()) != 0) {
    ::unlink(tmp.c_str());
    return false;
  }
  return true;
}

bool Session::ParseApk(const uint8_t* zip, size_t zip_size, std::string* error) {
  // 从尾部找 EOCD（注释最长 64K）
  if (zip_size < 22) {
    *error = "zip too small";
    return false;
  }
  size_t eocd = 0;
  bool found = false;
  size_t scan_start = zip_size >= 65557 ? zip_size - 65557 : 0;
  for (size_t i = zip_size - 22 + 1; i-- > scan_start;) {
    if (Rd32(zip + i) == kZipSigEocd) {
      eocd = i;
      found = true;
      break;
    }
  }
  if (!found) {
    *error = "zip EOCD not found";
    return false;
  }
  uint16_t entry_count = Rd16(zip + eocd + 10);
  uint32_t cd_off = Rd32(zip + eocd + 16);

  std::vector<ZipEntry> entries;
  entries.reserve(entry_count);
  size_t p = cd_off;
  for (uint16_t i = 0; i < entry_count; i++) {
    if (p + 46 > zip_size || Rd32(zip + p) != kZipSigCentral) {
      *error = "bad central directory";
      return false;
    }
    ZipEntry e;
    e.method = Rd16(zip + p + 10);
    e.compressed_size = Rd32(zip + p + 20);
    e.uncompressed_size = Rd32(zip + p + 24);
    uint16_t name_len = Rd16(zip + p + 28);
    uint16_t extra_len = Rd16(zip + p + 30);
    uint16_t comment_len = Rd16(zip + p + 32);
    e.local_header_off = Rd32(zip + p + 42);
    e.name.assign(reinterpret_cast<const char*>(zip + p + 46), name_len);
    entries.push_back(std::move(e));
    p += 46 + name_len + extra_len + comment_len;
  }

  struct DexJob {
    std::string name;
    const uint8_t* src = nullptr;
    size_t compressed_size = 0;
    uint32_t uncompressed_size = 0;
    uint16_t method = 0;
  };
  std::vector<DexJob> jobs;
  for (const auto& e : entries) {
    bool is_dex = e.name == "classes.dex" ||
                  (e.name.rfind("classes", 0) == 0 && e.name.size() > 11 &&
                   e.name[e.name.size() - 4] == '.' &&
                   e.name.compare(e.name.size() - 4, 4, ".dex") == 0);
    bool is_manifest = e.name == "AndroidManifest.xml";
    if (!is_dex && !is_manifest) continue;

    // local header：跳过 name/extra 拿数据
    size_t lp = e.local_header_off;
    if (lp + 30 > zip_size || Rd32(zip + lp) != kZipSigLocal) {
      *error = "bad local header: " + e.name;
      return false;
    }
    uint16_t lname = Rd16(zip + lp + 26);
    uint16_t lextra = Rd16(zip + lp + 28);
    size_t data_off = lp + 30 + lname + lextra;
    if (data_off + e.compressed_size > zip_size) {
      *error = "entry data out of range: " + e.name;
      return false;
    }
    const uint8_t* src = zip + data_off;

    if (is_manifest) {
      std::vector<uint8_t> bytes;
      if (e.method == kMethodStored) {
        bytes.assign(src, src + e.compressed_size);
      } else if (e.method == kMethodDeflate) {
        if (!Inflate(src, e.compressed_size, e.uncompressed_size, &bytes)) {
          *error = "inflate failed: " + e.name;
          return false;
        }
      } else {
        *error = "unsupported zip method: " + std::to_string(e.method);
        return false;
      }
      if (!ParseManifest(bytes, error)) return false;
      has_manifest_ = true;
      continue;
    }
    if (e.method != kMethodStored && e.method != kMethodDeflate) {
      *error = "unsupported zip method: " + std::to_string(e.method);
      return false;
    }
    jobs.push_back(DexJob{e.name, src, e.compressed_size, e.uncompressed_size,
                          e.method});
  }

  // multidex 的各 classesN.dex 互相独立：优先读跨进程未压缩缓存；未命中时
  // 按可用核心并行解压（APK 内 dex 通常是 deflate），并落盘供下次冷启动复用。
  std::vector<std::vector<uint8_t>> results(jobs.size());
  std::vector<DexBlob> blobs(jobs.size());
  for (size_t i = 0; i < jobs.size(); ++i) blobs[i].name = jobs[i].name;
  if (!jobs.empty()) {
    uint64_t total_uncompressed = 0;
    for (const auto& job : jobs) total_uncompressed += job.uncompressed_size;
    bool cache_enabled = !path_.empty() && total_uncompressed >= (512ull << 10);
    struct stat apk_st {};
    const bool apk_stat_ok = cache_enabled && ::stat(path_.c_str(), &apk_st) == 0;
    if (!apk_stat_ok) cache_enabled = false;
    const std::string cache_dir = DexCacheDir(path_);
    std::string cache_meta;
    if (cache_enabled) {
      cache_meta = "v1\t" + std::to_string(static_cast<long long>(apk_st.st_size)) +
                   "\t" + std::to_string(static_cast<long long>(apk_st.st_mtime)) +
                   "\t" + std::to_string(static_cast<long long>(apk_st.st_mtim.tv_nsec)) +
                   "\t" + std::to_string(jobs.size()) + "\n";
      for (const auto& job : jobs) {
        cache_meta += job.name + "\t" + std::to_string(job.uncompressed_size) + "\n";
      }
    }
    // 命中缓存：校验 meta 与全部 dex 文件长度/魔数；任一失败则回退正常解压。
    bool cache_hit = false;
    if (cache_enabled) {
      int mfd = ::open((cache_dir + "/meta.txt").c_str(), O_RDONLY | O_CLOEXEC);
      if (mfd >= 0) {
        std::string got(2048, '\0');
        ssize_t gn = ::read(mfd, &got[0], got.size());
        ::close(mfd);
        if (gn > 0) {
          got.resize(static_cast<size_t>(gn));
          if (got == cache_meta) {
            cache_hit = true;
            for (size_t i = 0; i < jobs.size(); ++i) {
              if (jobs[i].method == kMethodStored) {
                // stored dex：APK mmap 内零拷贝只读视图（无需磁盘缓存副本）。
                blobs[i].mapped_data = jobs[i].src;
                blobs[i].mapped_size = jobs[i].compressed_size;
                blobs[i].mapping = backing_zip_;
                continue;
              }
              // 缓存命中：只读 mmap 磁盘缓存（页可回收、不占私有脏页），
              // 不再整块读进匿名堆（高德 8 个 dex 解压后约 71MB）。
              const std::string bin_path = cache_dir + "/" + std::to_string(i) + ".bin";
              int fd = ::open(bin_path.c_str(), O_RDONLY | O_CLOEXEC);
              if (fd < 0) { cache_hit = false; break; }
              struct stat bst {};
              const bool stat_ok = ::fstat(fd, &bst) == 0;
              const bool size_ok = stat_ok && S_ISREG(bst.st_mode) &&
                                   static_cast<uint64_t>(bst.st_size) == jobs[i].uncompressed_size;
              void* mp = nullptr;
              if (size_ok && bst.st_size >= 4) {
                mp = ::mmap(nullptr, static_cast<size_t>(bst.st_size), PROT_READ,
                            MAP_PRIVATE, fd, 0);
                if (mp == MAP_FAILED) mp = nullptr;
              }
              ::close(fd);
              if (mp == nullptr || std::memcmp(mp, "dex\n", 4) != 0) {
                if (mp != nullptr) ::munmap(mp, static_cast<size_t>(bst.st_size));
                cache_hit = false;
                break;
              }
              const size_t mlen = static_cast<size_t>(bst.st_size);
              blobs[i].mapped_data = static_cast<const uint8_t*>(mp);
              blobs[i].mapped_size = mlen;
              nestvm::memory::RegisterCleanFileRange(mp, mlen);
              blobs[i].mapping = std::shared_ptr<const void>(
                  mp, [mlen](const void* p) {
                    if (p != nullptr) ::munmap(const_cast<void*>(p), mlen);
                  });
            }
            if (!cache_hit) {
              // 任一 dex 校验失败：撤销已建立的映射，回退正常解压。
              for (auto& b : blobs) {
                b.mapping.reset();
                b.mapped_data = nullptr;
                b.mapped_size = 0;
              }
            }
          }
        }
      }
    }
    if (!cache_hit) {
      if (cache_enabled) (void)::mkdir(cache_dir.c_str(), 0700);
      std::atomic<size_t> next{0};
      std::atomic<bool> failed{false};
      std::mutex error_mutex;
      std::string first_error;
      auto worker = [&]() {
        for (;;) {
          const size_t index = next.fetch_add(1, std::memory_order_relaxed);
          if (index >= jobs.size()) return;
          if (failed.load(std::memory_order_relaxed)) return;
          const DexJob& job = jobs[index];
          bool ok = true;
          if (job.method == kMethodStored) {
            blobs[index].mapped_data = job.src;
            blobs[index].mapped_size = job.compressed_size;
            blobs[index].mapping = backing_zip_;
            continue;
          }
          ok = Inflate(job.src, job.compressed_size, job.uncompressed_size,
                       &results[index]);
          if (!ok) {
            std::lock_guard<std::mutex> lock(error_mutex);
            if (first_error.empty()) first_error = "inflate failed: " + job.name;
            failed.store(true, std::memory_order_relaxed);
            return;
          }
          if (cache_enabled) {
            (void)WriteWholeFileAtomic(
                cache_dir + "/" + std::to_string(index) + ".bin",
                results[index].data(), results[index].size());
          }
        }
      };
      unsigned workers = std::min<unsigned>(
          static_cast<unsigned>(jobs.size()),
          std::max(1u, std::thread::hardware_concurrency()));
      std::vector<std::thread> threads;
      threads.reserve(workers > 0 ? workers - 1 : 0);
      for (unsigned i = 1; i < workers; ++i) threads.emplace_back(worker);
      worker();
      for (auto& thread : threads) thread.join();
      if (failed.load()) {
        *error = first_error.empty() ? "inflate failed" : first_error;
        return false;
      }
      if (cache_enabled) {
        // 落盘成功后立即改为只读 mmap 视图并释放解压堆缓冲（首次启动也
        // 不再常驻整份 dex 私有匿名页；与冷启动缓存命中路径同形态）。
        for (size_t i = 0; i < jobs.size(); ++i) {
          if (blobs[i].mapped_data != nullptr) continue;
          if (jobs[i].method == kMethodStored) continue;
          const std::string bin_path = cache_dir + "/" + std::to_string(i) + ".bin";
          int fd = ::open(bin_path.c_str(), O_RDONLY | O_CLOEXEC);
          if (fd < 0) continue;
          struct stat bst {};
          const bool stat_ok = ::fstat(fd, &bst) == 0;
          const bool size_ok = stat_ok && S_ISREG(bst.st_mode) &&
                               static_cast<uint64_t>(bst.st_size) == jobs[i].uncompressed_size &&
                               bst.st_size >= 4;
          void* mp = nullptr;
          if (size_ok) {
            mp = ::mmap(nullptr, static_cast<size_t>(bst.st_size), PROT_READ,
                        MAP_PRIVATE, fd, 0);
            if (mp == MAP_FAILED) mp = nullptr;
          }
          ::close(fd);
          if (mp == nullptr || std::memcmp(mp, "dex\n", 4) != 0) {
            if (mp != nullptr) ::munmap(mp, static_cast<size_t>(bst.st_size));
            continue;
          }
          const size_t mlen = static_cast<size_t>(bst.st_size);
          blobs[i].mapped_data = static_cast<const uint8_t*>(mp);
          blobs[i].mapped_size = mlen;
          blobs[i].mapping = std::shared_ptr<const void>(
              mp, [mlen](const void* p) {
                if (p != nullptr) ::munmap(const_cast<void*>(p), mlen);
              });
          nestvm::memory::RegisterCleanFileRange(mp, mlen);
          results[i].clear();
          results[i].shrink_to_fit();
        }
        (void)WriteWholeFileAtomic(cache_dir + "/meta.txt",
                                   reinterpret_cast<const uint8_t*>(cache_meta.data()),
                                   cache_meta.size());
      }
    }
    for (size_t i = 0; i < jobs.size(); ++i) {
      if (blobs[i].mapped_data == nullptr) blobs[i].bytes = std::move(results[i]);
      dex_blobs_.push_back(std::move(blobs[i]));
    }
  }
  // multidex 顺序：classes.dex、classes2.dex、classes3.dex……classes10.dex
  // （不能按字典序，否则 classes10.dex 会排在 classes2.dex 前面，与 Android
  // 的 DexPathList 顺序语义不一致，并影响重复类首个定义优先级）。
  auto dex_ordinal = [](const std::string& name) -> int {
    const std::string prefix = "classes";
    const std::string suffix = ".dex";
    if (name == "classes.dex") return 1;
    if (name.size() > prefix.size() + suffix.size() &&
        name.compare(0, prefix.size(), prefix) == 0 &&
        name.compare(name.size() - suffix.size(), suffix.size(), suffix) == 0) {
      int n = 0;
      bool ok = true;
      for (size_t i = prefix.size(); i + suffix.size() < name.size(); ++i) {
        char c = name[i];
        if (c < '0' || c > '9') { ok = false; break; }
        if (n > 100000000) { ok = false; break; }
        n = n * 10 + (c - '0');
      }
      if (ok && n > 0) return n;
    }
    return 1000000000;
  };
  std::stable_sort(dex_blobs_.begin(), dex_blobs_.end(),
                   [&](const DexBlob& a, const DexBlob& b) {
                     int oa = dex_ordinal(a.name);
                     int ob = dex_ordinal(b.name);
                     if (oa != ob) return oa < ob;
                     return a.name < b.name;
                   });
  return true;
}

bool Session::ParseManifest(const std::vector<uint8_t>& axml, std::string* error) {
  if (axml.size() < 8 || Rd16(axml.data()) != kResXmlType) {
    *error = "manifest: not binary xml";
    return false;
  }
  StringPool pool;
  bool pool_seen = false;
  std::vector<ElemFrame> stack;  // 元素栈（<meta-data>/intent-filter 归父帧）

  size_t p = Rd16(axml.data() + 2);  // 跳过 XML 头
  while (p + 8 <= axml.size()) {
    uint16_t type = Rd16(axml.data() + p);
    uint32_t size = Rd32(axml.data() + p + 4);
    if (size < 8 || p + size > axml.size()) break;

    if (type == kResStringPoolType && !pool_seen) {
      if (!ParseStringPool(axml.data() + p, size, &pool)) {
        *error = "manifest: bad string pool";
        return false;
      }
      pool_seen = true;
    } else if (type == kResStartElementType && pool_seen) {
      // start element：header(8) + lineNumber/comment(8) + ns/name(8)
      // + attributeStart/Size/count(8) + id/class/style(6)
      const uint8_t* se = axml.data() + p;
      if (size < 36 || stack.size() >= 64) {
        p += size;
        continue;
      }
      uint32_t name_idx = Rd32(se + 20);
      uint16_t attr_start = Rd16(se + 24);
      uint16_t attr_size = Rd16(se + 26);
      uint16_t attr_count = Rd16(se + 28);
      ElemFrame frame;
      frame.elem = name_idx < pool.strings.size() ? pool.strings[name_idx] : "";
      frame.attrs.reserve(attr_count);
      for (uint16_t a = 0; a < attr_count; a++) {
        const uint8_t* ap = se + 16 + attr_start + static_cast<size_t>(a) * attr_size;
        if (ap + 20 > se + size) break;
        uint32_t aname = Rd32(ap + 4);
        uint32_t raw = Rd32(ap + 8);
        uint8_t vtype = ap[15];
        uint32_t vdata = Rd32(ap + 16);
        XmlAttr attr;
        attr.key = aname < pool.strings.size() ? pool.strings[aname] : "";
        if (raw != 0xFFFFFFFFu && raw < pool.strings.size()) attr.val = pool.strings[raw];
        if (attr.val.empty() && vtype == kTypeString && vdata < pool.strings.size()) {
          attr.val = pool.strings[vdata];  // 无 rawValue 时回落 typed string
        }
        attr.vtype = vtype;
        attr.vdata = vdata;
        frame.attrs.push_back(std::move(attr));
      }
      stack.push_back(std::move(frame));
    } else if (type == kResEndElementType && pool_seen) {
      if (stack.empty()) {
        p += size;
        continue;
      }
      ElemFrame f = std::move(stack.back());
      stack.pop_back();
      if (f.elem == "manifest") {
        AttrInt(f, "versionCode", &manifest_.version_code);
        manifest_.version_name = AttrStr(f, "versionName");
        std::string pkg = AttrStr(f, "package");
        if (!pkg.empty()) manifest_.package_name = pkg;
      } else if (f.elem == "uses-sdk") {
        AttrInt(f, "minSdkVersion", &manifest_.min_sdk);
        AttrInt(f, "targetSdkVersion", &manifest_.target_sdk);
      } else if (f.elem == "uses-permission" ||
                 f.elem == "uses-permission-sdk-23" ||
                 f.elem == "uses-permission-sdk-m") {
        const std::string permission = AttrStr(f, "name");
        if (!permission.empty() &&
            std::find(manifest_.requested_permissions.begin(),
                      manifest_.requested_permissions.end(),
                      permission) ==
                manifest_.requested_permissions.end()) {
          manifest_.requested_permissions.push_back(permission);
          RequestedPermissionEntry entry;
          entry.name = permission;
          entry.sdk_23 = f.elem == "uses-permission-sdk-23";
          AttrInt(f, "maxSdkVersion", &entry.max_sdk);
          manifest_.requested_permission_entries.push_back(std::move(entry));
        }
      } else if (f.elem == "permission") {
        PermissionEntry permission;
        permission.name = AttrStr(f, "name");
        if (!permission.name.empty()) {
          int32_t level = 0;
          if (AttrInt(f, "protectionLevel", &level)) {
            const uint32_t base = static_cast<uint32_t>(level) & 0xf;
            if (base == 0) {
              permission.protection_level = "normal";
            } else if (base == 1) {
              permission.protection_level = "dangerous";
            } else if (base == 2) {
              permission.protection_level = "signature";
            } else if (base == 3) {
              permission.protection_level = "signatureOrSystem";
            } else if (base == 4) {
              permission.protection_level = "internal";
            } else {
              permission.protection_level = std::to_string(level);
            }
          } else {
            permission.protection_level = AttrStr(f, "protectionLevel");
          }
          permission.permission_group = AttrStr(f, "permissionGroup");
          manifest_.permissions.push_back(std::move(permission));
        }
      } else if (f.elem == "application") {
        manifest_.application_class = AttrStr(f, "name");
        manifest_.application_app_component_factory = AttrStr(f, "appComponentFactory");
        manifest_.application_meta_data = std::move(f.metas);
        manifest_.debuggable = AttrBool(f, "debuggable", false);
        manifest_.large_heap = AttrBool(f, "largeHeap", false);
        manifest_.has_code = AttrBool(f, "hasCode", true);
        AttrRef(f, "theme", &manifest_.application_theme);
        AttrRef(f, "label", &manifest_.application_label_res);
        manifest_.application_label = AttrStr(f, "label");
        AttrRef(f, "icon", &manifest_.application_icon);
        AttrRef(f, "roundIcon", &manifest_.application_round_icon);
        AttrRef(f, "logo", &manifest_.application_logo);
        AttrRef(f, "banner", &manifest_.application_banner);
        AttrRef(f, "description", &manifest_.application_description_res);
        manifest_.application_description = AttrStr(f, "description");
        manifest_.application_process_name = AttrStr(f, "process");
        manifest_.application_enabled = AttrBool(f, "enabled", true);
        manifest_.uses_libraries = std::move(f.uses_libraries);
      } else if (f.elem == "uses-library") {
        // 归父 <application> 帧；AOSP required 缺省 true。
        if (!stack.empty() && stack.back().elem == "application") {
          UsesLibraryEntry lib;
          lib.name = AttrStr(f, "name");
          lib.required = AttrBool(f, "required", true);
          if (!lib.name.empty()) stack.back().uses_libraries.push_back(std::move(lib));
        }
      } else if (f.elem == "provider") {
        // 仅收集 <application> 下的真实组件声明；<queries> 内也允许
        // <provider android:authorities=...>（包可见性查询声明），AOSP 不会
        // 把它注册成 ContentProvider（实测网易云 <queries> 的 devfp.oaid.*
        // 被误当组件导致启动链在 provider.create 失败）。
        if (stack.empty() || stack.back().elem != "application") {
          p += size;
          continue;
        }
        ProviderEntry e;
        e.name = AttrStr(f, "name");
        if (!e.name.empty()) {
          e.authorities = AttrStr(f, "authorities");
          AttrInt(f, "initOrder", &e.init_order);
          e.process_name = AttrStr(f, "process");
          e.permission = AttrStr(f, "permission");
          e.read_permission = AttrStr(f, "readPermission");
          e.write_permission = AttrStr(f, "writePermission");
          // AOSP PackageParser：read/writePermission 缺省回落 android:permission
          if (e.read_permission.empty()) e.read_permission = e.permission;
          if (e.write_permission.empty()) e.write_permission = e.permission;
          // exported：显式投影；缺省 = 含 intent-filter（AOSP 组件默认语义）
          e.exported = AttrBool(f, "exported", f.has_intent_filter);
          e.enabled = AttrBool(f, "enabled", true);
          e.multiprocess = AttrBool(f, "multiprocess", false);
          // android:grantUriPermissions（0x0101001b）：FileProvider.attachInfo
          // 消费面（false -> SecurityException）；缺省 false（AOSP 同口径）
          e.grant_uri_permissions = AttrBool(f, "grantUriPermissions", false);
          e.meta_data = std::move(f.metas);
          manifest_.providers.push_back(std::move(e));
        }
      } else if (f.elem == "service") {
        ServiceEntry e;
        e.name = AttrStr(f, "name");
        if (!e.name.empty()) {
          e.process_name = AttrStr(f, "process");
          e.permission = AttrStr(f, "permission");
          e.exported = AttrBool(f, "exported", f.has_intent_filter);
          e.enabled = AttrBool(f, "enabled", true);
          e.meta_data = std::move(f.metas);
          e.intent_filters = std::move(f.filters);
          manifest_.services.push_back(std::move(e));
        }
      } else if (f.elem == "activity" || f.elem == "activity-alias") {
        // 注：<activity> 的结束事件只走本分支（此前另有同名 else-if 只记
        // launcher_activity，导致 activities 永远收不到 <activity>、
        // getActivityInfo 注册表为空——androidx NavUtils 查不到自家 Activity，
        // MainActivity.onCreate 抛 NameNotFoundException 包装的 IAE）。
        ActivityEntry e;
        e.name = AttrStr(f, "name");
        if (e.name.empty() && f.elem == "activity-alias") e.name = AttrStr(f, "name");
        if (!e.name.empty()) {
          e.process_name = AttrStr(f, "process");
          e.parent_name = AttrStr(f, "parentActivityName");
          e.target_name = AttrStr(f, "targetActivity");
          e.exported = AttrBool(f, "exported", f.has_intent_filter);
          e.enabled = AttrBool(f, "enabled", true);
          AttrRef(f, "theme", &e.theme);
          AttrInt(f, "launchMode", &e.launch_mode);
          AttrInt(f, "configChanges", &e.config_changes);
          AttrRef(f, "label", &e.label_res);
          e.label = AttrStr(f, "label");
          e.meta_data = std::move(f.metas);
          e.intent_filters = std::move(f.filters);
          manifest_.activities.push_back(std::move(e));
        }
      } else if (f.elem == "meta-data") {
        // 归父帧（application -> ApplicationInfo.metaData；provider ->
        // ProviderInfo.metaData；service -> ServiceInfo.metaData；
        // activity -> ActivityInfo.metaData）
        if (!stack.empty() && (stack.back().elem == "application" ||
                               stack.back().elem == "provider" ||
                               stack.back().elem == "service" ||
                               stack.back().elem == "activity" ||
                               stack.back().elem == "activity-alias")) {
          MetaEntry m;
          if (BuildMetaEntry(f.attrs, &m)) stack.back().metas.push_back(std::move(m));
        }
      } else if (f.elem == "intent-filter") {
        if (!stack.empty()) {
          stack.back().has_intent_filter = true;
          IntentFilterEntry flt;
          flt.actions = std::move(f.actions);
          flt.categories = std::move(f.categories);
          flt.data = std::move(f.data);
          AttrInt(f, "priority", &flt.priority);
          for (auto it = stack.rbegin(); it != stack.rend(); ++it) {
            if (it->elem == "activity" || it->elem == "activity-alias" ||
                it->elem == "service" || it->elem == "provider") {
              it->filters.push_back(std::move(flt));
              break;
            }
          }
        }
      } else if (f.elem == "category") {
        const std::string cname = AttrStr(f, "name");
        if (!stack.empty() && stack.back().elem == "intent-filter" && !cname.empty()) {
          stack.back().categories.push_back(cname);
        }
        if (cname == "android.intent.category.LAUNCHER") {
          for (auto it = stack.rbegin(); it != stack.rend(); ++it) {
            if (it->elem == "activity") {
              it->launcher = true;
              break;
            }
          }
        }
      } else if (f.elem == "action") {
        const std::string aname = AttrStr(f, "name");
        if (!stack.empty() && stack.back().elem == "intent-filter" && !aname.empty()) {
          stack.back().actions.push_back(aname);
        }
      } else if (f.elem == "data") {
        if (!stack.empty() && stack.back().elem == "intent-filter") {
          IntentFilterData d;
          d.scheme = AttrStr(f, "scheme");
          d.host = AttrStr(f, "host");
          d.port = AttrStr(f, "port");
          d.path = AttrStr(f, "path");
          d.path_prefix = AttrStr(f, "pathPrefix");
          d.path_pattern = AttrStr(f, "pathPattern");
          d.mime_type = AttrStr(f, "mimeType");
          if (!d.scheme.empty() || !d.host.empty() || !d.port.empty() ||
              !d.path.empty() || !d.path_prefix.empty() || !d.path_pattern.empty() ||
              !d.mime_type.empty()) {
            stack.back().data.push_back(std::move(d));
          }
        }
      }
    }
    p += size;
  }
  {
    // AOSP 启动入口语义：android:enabled=false 的 activity 不可被 launcher
    // 解析；真实 LAUNCHER 入口优先于 activity-alias，alias 需解析到
    // targetActivity。LeakCanary 的 DisplayLeakActivity（enabled=false）等
    // 调试组件不能抢占入口。
    auto has_main_category = [](const ActivityEntry &a, const char *category) {
      for (const auto &flt : a.intent_filters) {
        bool main = false;
        bool match = false;
        for (const auto &act : flt.actions) {
          if (act == "android.intent.action.MAIN") main = true;
        }
        for (const auto &cat : flt.categories) {
          if (cat == category) match = true;
        }
        if (main && match) return true;
      }
      return false;
    };
    auto pick_launcher = [&](bool require_enabled, bool alias,
                             const char *category) -> std::string {
      for (const auto &a : manifest_.activities) {
        if (require_enabled && !a.enabled) continue;
        if (alias != !a.target_name.empty()) continue;
        if (!has_main_category(a, category)) continue;
        return alias ? a.target_name : a.name;
      }
      return {};
    };
    manifest_.launcher_activity.clear();
    manifest_.launcher_category.clear();
    const char *kLauncherCategories[] = {
        "android.intent.category.LAUNCHER",
        "android.intent.category.LEANBACK_LAUNCHER",
    };
    for (const char *category : kLauncherCategories) {
      for (bool alias : {false, true}) {
        std::string picked = pick_launcher(true, alias, category);
        if (!picked.empty()) {
          manifest_.launcher_activity = picked;
          manifest_.launcher_category = category;
          break;
        }
      }
      if (!manifest_.launcher_activity.empty()) break;
    }
    if (manifest_.launcher_activity.empty()) {
      // 兼容极端 APK：无显式 enabled 入口时退回旧行为（任一入口声明）。
      for (const char *category : kLauncherCategories) {
        std::string picked = pick_launcher(false, false, category);
        if (picked.empty()) picked = pick_launcher(false, true, category);
        if (!picked.empty()) {
          manifest_.launcher_activity = picked;
          manifest_.launcher_category = category;
          break;
        }
      }
    }
  }
  return true;
}

// binary xml -> 事件流（XmlResourceParser 最小面；同 manifest AXML 语法）
bool ParseResourceXml(const std::vector<uint8_t>& axml, std::vector<XmlResEvent>* out,
                      std::string* error) {
  if (out == nullptr) return false;
  out->clear();
  if (axml.size() < 8 || Rd16(axml.data()) != kResXmlType) {
    if (error != nullptr) *error = "resource xml: not binary xml";
    return false;
  }
  StringPool pool;
  bool pool_seen = false;
  // AXML resource map（chunk 0x0180）：attribute 名 string pool 索引 -> 资源 id
  // （android:text=0x0101014f 等）。LayoutInflater 面按 id 归名（aapt 编译态）。
  std::vector<uint32_t> res_map;
  size_t p = Rd16(axml.data() + 2);
  while (p + 8 <= axml.size()) {
    uint16_t type = Rd16(axml.data() + p);
    uint32_t size = Rd32(axml.data() + p + 4);
    if (size < 8 || p + size > axml.size()) break;
    if (type == kResStringPoolType && !pool_seen) {
      if (!ParseStringPool(axml.data() + p, size, &pool)) {
        if (error != nullptr) *error = "resource xml: bad string pool";
        return false;
      }
      pool_seen = true;
    } else if (type == kResXmlResourceMapType) {
      uint32_t count = (size - 8) / 4;
      res_map.reserve(count);
      for (uint32_t i = 0; i < count; i++) res_map.push_back(Rd32(axml.data() + p + 8 + i * 4));
    } else if (type == kResStartElementType && pool_seen) {
      const uint8_t* se = axml.data() + p;
      if (size < 36) {
        p += size;
        continue;
      }
      XmlResEvent ev;
      ev.type = XmlResEvent::kStartTag;
      uint32_t name_idx = Rd32(se + 20);
      uint16_t attr_start = Rd16(se + 24);
      uint16_t attr_size = Rd16(se + 26);
      uint16_t attr_count = Rd16(se + 28);
      if (name_idx < pool.strings.size()) ev.name = pool.strings[name_idx];
      ev.attrs.reserve(attr_count);
      for (uint16_t a = 0; a < attr_count; a++) {
        const uint8_t* ap = se + 16 + attr_start + static_cast<size_t>(a) * attr_size;
        if (ap + 20 > se + size) break;
        XmlResAttr attr;
        uint32_t ans = Rd32(ap + 0);
        uint32_t aname = Rd32(ap + 4);
        uint32_t raw = Rd32(ap + 8);
        uint8_t vtype = ap[15];
        uint32_t vdata = Rd32(ap + 16);
        if (ans < pool.strings.size()) attr.ns = pool.strings[ans];
        if (aname < pool.strings.size()) attr.name = pool.strings[aname];
        if (aname < res_map.size()) attr.res_id = res_map[aname];
        if (raw != 0xFFFFFFFFu && raw < pool.strings.size()) attr.value = pool.strings[raw];
        if (attr.value.empty() && vtype == kTypeString && vdata < pool.strings.size()) {
          attr.value = pool.strings[vdata];
        }
        attr.value_type = vtype;
        attr.value_data = vdata;
        ev.attrs.push_back(std::move(attr));
      }
      out->push_back(std::move(ev));
    } else if (type == kResEndElementType && pool_seen) {
      XmlResEvent ev;
      ev.type = XmlResEvent::kEndTag;
      const uint8_t* ee = axml.data() + p;
      if (size >= 24) {
        uint32_t name_idx = Rd32(ee + 20);
        if (name_idx < pool.strings.size()) ev.name = pool.strings[name_idx];
      }
      out->push_back(std::move(ev));
    }
    p += size;
  }
  XmlResEvent end;
  end.type = XmlResEvent::kEndDocument;
  out->push_back(std::move(end));
  return true;
}

namespace {
// ICU likely subtags 子集（与 runtime-lib java.util.Locale.likelyScript 同口径）：
// APK 的 ResTable_config 通常不带 localeScript（aapt2 只写 language/country），
// 需要由 language+country 推出隐式文字（zh-rHK/zh-rTW → Hant，其余 zh → Hans），
// 否则 zh-Hans 请求会把 zh-rHK 当同分候选命中（实机现象：繁简混排）。
std::string LikelyScriptFor(const std::string& language, const std::string& country) {
  if (language == "zh") {
    return (country == "TW" || country == "HK" || country == "MO") ? "Hant" : "Hans";
  }
  if (language == "sr" || language == "bs" || language == "mn" || language == "kk" ||
      language == "tg") {
    return "Cyrl";
  }
  if (language == "az" || language == "uz" || language == "ms") return "Latn";
  if (language == "pa") return country == "PK" ? "Arab" : "Guru";
  if (language == "sd") return country == "PK" ? "Arab" : "Deva";
  if (language == "ku" || language == "ug") return "Arab";
  if (language == "yi") return "Hebr";
  return "";
}

std::string NormalizeScript(std::string script) {
  if (script.size() == 4) {
    for (size_t i = 0; i < script.size(); i++) {
      char c = script[i];
      if (i == 0) {
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
      } else if (c >= 'A' && c <= 'Z') {
        c = static_cast<char>(c - 'A' + 'a');
      }
      script[i] = c;
    }
  }
  return script;
}

std::mutex g_pref_locale_mu;
bool g_has_pref_locale = false;
ResLocale g_pref_locale;

bool LocaleSameAsDevice(const std::string& language, const std::string& country) {
  std::string device_language;
  std::string device_country;
  nestvm::hostbridge::GetHostValue("locale.language", &device_language);
  nestvm::hostbridge::GetHostValue("locale.country", &device_country);
  return !device_language.empty() && language == device_language && country == device_country;
}

struct EffectiveResLocale {
  std::string language;
  std::string script;
  std::string country;
};

EffectiveResLocale ResolveLookupLocaleInternal() {
  EffectiveResLocale eff;
  std::string device_language;
  std::string device_country;
  nestvm::hostbridge::GetHostValue("locale.language", &device_language);
  nestvm::hostbridge::GetHostValue("locale.country", &device_country);
  if (const ResLocale* loc = GetThreadResLocale()) {
    eff.language = loc->language;
    eff.script = loc->script;
    eff.country = loc->country;
  } else {
    eff.language = device_language;
    eff.country = device_country;
    nestvm::hostbridge::GetHostValue("locale.script", &eff.script);
  }
  // Resources 配置还停在设备 locale（常见于启动早期构造的应用级 Resources）时，
  // 改用应用自选 locale（高德 Locale.setDefault(zh-Hans) / updateConfiguration）：
  // 直装下这些 Resources 按应用语言出字，不能因为 VM 里配置没被改写就漏成英文。
  ResLocale pref;
  {
    std::lock_guard<std::mutex> lock(g_pref_locale_mu);
    if (g_has_pref_locale) pref = g_pref_locale;
  }
  if (!pref.language.empty()) {
    const bool same_as_device =
        eff.language == device_language && eff.country == device_country;
    const bool pref_same_device =
        pref.language == device_language && pref.country == device_country;
    if ((eff.language.empty() || same_as_device) && !pref_same_device) {
      eff.language = pref.language;
      eff.script = pref.script;
      eff.country = pref.country;
    }
  }
  eff.script = NormalizeScript(eff.script);
  if (eff.script.empty()) eff.script = LikelyScriptFor(eff.language, eff.country);
  return eff;
}
}  // namespace

void SetPreferredResLocale(const std::string& language, const std::string& script,
                           const std::string& country) {
  const bool clear = language.empty() || LocaleSameAsDevice(language, country);
  ResLocale v;
  if (!clear) {
    v.language = language;
    v.script = NormalizeScript(script);
    if (v.script.empty()) v.script = LikelyScriptFor(language, country);
    v.country = country;
  }
  std::lock_guard<std::mutex> lock(g_pref_locale_mu);
  if (clear) {
    g_has_pref_locale = false;
    g_pref_locale = ResLocale{};
    return;
  }
  g_pref_locale = std::move(v);
  g_has_pref_locale = true;
}

bool GetPreferredResLocale(ResLocale* out) {
  if (out == nullptr) return false;
  std::lock_guard<std::mutex> lock(g_pref_locale_mu);
  if (!g_has_pref_locale) return false;
  *out = g_pref_locale;
  return true;
}

void NotePreferredResLocale(const std::string& language, const std::string& script,
                            const std::string& country) {
  if (language.empty() || LocaleSameAsDevice(language, country)) return;
  SetPreferredResLocale(language, script, country);
}

namespace {
// 设备 config 打分（Android ResTable::getEntry 的最小实现）：默认 config 最优；
// 非夜间限定符（uiMode 高半字节 != NIGHT_YES）优先；density 越接近设备越优
// （模拟器 ~xxhdpi）。此前"默认优先、余取首个"会命中 night 变体（开屏白字消失）。
// ---- 临时诊断：资源查找生效 locale 与命中 config（debug.nestvm.resdiag=1 开）----
// 用途：定位"同一界面多种语言"到底来自哪条解析路径（Resources 级 locale 作用域
// vs hostbridge 全局设备 locale）与命中哪个 config。默认关，验证后移除。
bool ResDiagEnabled() {
  static const bool enabled = []() {
#if defined(__ANDROID__)
    char buf[8] = {0};
    return __system_property_get("debug.nestvm.resdiag", buf) > 0 && buf[0] == '1';
#else
    return false;
#endif
  }();
  return enabled;
}

void ReadChunkLocale(const ResTypeChunk& chunk, std::string* language, std::string* country,
                     std::string* script) {
  language->clear();
  country->clear();
  script->clear();
  if (chunk.config.size() <= 12) return;
  auto unpack = [](uint8_t a, uint8_t b, std::string* out) {
    if (a == 0 && b == 0) return false;
    if ((a & 0x80) != 0 || (b & 0x80) != 0) return false;
    out->assign(1, static_cast<char>(a));
    out->push_back(static_cast<char>(b));
    return true;
  };
  unpack(chunk.config[8], chunk.config[9], language);
  unpack(chunk.config[10], chunk.config[11], country);
  if (chunk.config.size() >= 40) {
    size_t n = 0;
    while (n < 4 && chunk.config[36 + n] != 0) n++;
    script->assign(reinterpret_cast<const char*>(chunk.config.data() + 36), n);
  }
  *script = NormalizeScript(*script);
  if (script->empty() && !language->empty()) {
    *script = LikelyScriptFor(*language, *country);
  }
}

void ResDiag(const char* kind, uint32_t res_id, const ResTypeChunk* hit, int score) {
  if (!ResDiagEnabled()) return;
  const EffectiveResLocale eff = ResolveLookupLocaleInternal();
  const char* src = GetThreadResLocale() ? "tls" : "global";
  std::string hit_lang;
  std::string hit_country;
  std::string hit_script;
  bool is_default = false;
  if (hit != nullptr) {
    is_default = hit->default_config;
    ReadChunkLocale(*hit, &hit_lang, &hit_country, &hit_script);
  }
  static std::mutex diag_mu;
  static std::string last_tuple;
  static int count = 0;
  const std::string tuple =
      std::string(src) + "|" + eff.language + "|" + eff.script + "|" + eff.country;
  bool transition = false;
  int n = 0;
  {
    std::lock_guard<std::mutex> lock(diag_mu);
    transition = tuple != last_tuple;
    if (transition) last_tuple = tuple;
    n = count++;
  }
  if (n >= 150 && !transition) return;
#if defined(__ANDROID__)
  __android_log_print(ANDROID_LOG_INFO, "NestVmResDiag",
                      "%s res=0x%08x src=%s eff=%s-%s-%s hit=%s-%s-%s default=%d score=%d%s",
                      kind, res_id, src, eff.language.c_str(), eff.script.c_str(),
                      eff.country.c_str(), hit_lang.c_str(), hit_script.c_str(),
                      hit_country.c_str(), is_default ? 1 : 0, score,
                      transition ? " TRANSITION" : "");
#else
  (void)kind;
  (void)res_id;
  (void)score;
#endif
}

bool ResChunkMatchesDevice(const ResTypeChunk& chunk) {
  if (chunk.default_config || chunk.config.size() <= 30) return true;
  // Android 资源匹配中 UI_MODE_TYPE 属于硬限定符：手机/平板不会命中
  // watch、car、tv 等专属资源目录，缺失时由调用方回落到默认主题/资源。
  // 这里 guest 设备形态固定为普通触屏设备（NORMAL/UNDEFINED）。
  const uint8_t ui_mode = chunk.config[29];
  const uint8_t ui_mode_type = ui_mode & 0x0f;
  return ui_mode_type == 0 || ui_mode_type == 1;
}

int ResChunkScore(const ResTypeChunk& chunk) {
  if (chunk.default_config) return 0;
  int score = 16;
  const EffectiveResLocale eff = ResolveLookupLocaleInternal();
  if (chunk.config.size() > 12) {
    std::string chunk_language;
    std::string chunk_country;
    std::string chunk_script;
    ReadChunkLocale(chunk, &chunk_language, &chunk_country, &chunk_script);
    if (!chunk_language.empty() && chunk_language == eff.language) {
      // AOSP locale 匹配：地区限定资源只有在地区也兼容时才优于默认资源。
      // 例如设备 en-US 时 values-en-XA（伪 locale/其他地区）不应压过默认
      // values；否则界面会错误套用其他地区或伪 locale 文案。
      const bool country_conflict =
          !chunk_country.empty() && !eff.country.empty() &&
          chunk_country != eff.country;
      if (country_conflict) {
        score += 40;
      } else {
        score -= 100;
        // 文字（script）匹配：APK 的 config 一般没有 localeScript，按
        // language+country 推隐式 script（zh-rHK → Hant，zh-rCN/zh → Hans）。
        // 语言相同但繁简不同（请求 zh-Hans、候选项 zh-rHK）不能算命中——
        // 要让默认 config（简体）胜出。
        if (!eff.script.empty() && !chunk_script.empty()) {
          if (eff.script == chunk_script) {
            score -= 30;
          } else {
            score += 120;
          }
        }
        if (!chunk_country.empty() && chunk_country == eff.country) {
          score -= 20;
        }
      }
    }
  }
  if (chunk.config.size() > 30) {
    uint8_t ui_mode = chunk.config[29];
    if ((ui_mode & 0x30) == 0x20) score += 40;  // UI_MODE_NIGHT_YES
  }
  if (chunk.config.size() > 16) {
    uint16_t density =
        static_cast<uint16_t>(chunk.config[14] | (chunk.config[15] << 8));
    if (density == 0xFFFE) {
      // ANYDPI（anydpi-v26 adaptive-icon 等）：不绑定具体密度、按设备 SDK
      // 命中，优先于默认密度兜底位图。
      score -= 64;
    } else if (density != 0 && density != 0xFFFD) {
      // 资源密度桶跟随 guest densityDpi（宿主 display.densityDpi；缺省 320）。
      const int target_density = nestvm::runtime::GuestDensityDpi();
      int diff = density > target_density ? density - target_density
                                          : target_density - density;
      score += diff / 40;
    }
  }
  return score;
}
}  // namespace

bool ReadResourceFile(const std::string& apk_path, uint32_t res_id, std::string* entry_path,
                      std::vector<uint8_t>* bytes, std::string* error) {
  if (bytes == nullptr) return false;
  bytes->clear();
  const std::string& res_apk = ResourceApkPathFor(apk_path, res_id);
  const ResTableData* table = GetResTable(res_apk, error);
  if (table == nullptr) return false;
  uint32_t pkg_id = res_id >> 24;
  uint32_t type_id = (res_id >> 16) & 0xFF;
  uint32_t entry_idx = res_id & 0xFFFF;
  const ResPkg* pkg = FindPkg(*table, pkg_id, "");
  if (pkg == nullptr) {
    if (error != nullptr) *error = "resId: package not found";
    return false;
  }
  // config 限定符匹配：按设备 config 打分取最优（默认 config 最优；非夜间
  // 优先；density 最近）
  const ResSimpleEntry* hit = nullptr;
  const ResTypeChunk* hit_chunk = nullptr;
  int hit_score = 1 << 30;
  for (const auto& chunk : pkg->chunks) {
    if (chunk.type_id != type_id || entry_idx >= chunk.entries.size()) continue;
    const ResSimpleEntry& e = chunk.entries[entry_idx];
    if (!e.defined) continue;
    if (!ResChunkMatchesDevice(chunk)) continue;
    int score = ResChunkScore(chunk);
    if (score < hit_score) {
      hit_score = score;
      hit = &e;
      hit_chunk = &chunk;
    }
  }
  ResDiag("file", res_id, hit_chunk, hit_score);
  if (hit == nullptr || !hit->is_string || hit->data >= table->global_strings.size()) {
    if (error != nullptr) *error = "resId: no file value";
    return false;
  }
  std::string path(table->global_strings[hit->data]);
  if (entry_path != nullptr) *entry_path = path;
#if NESTVM_VIEW_DIAG
  if (nestvm::runtime::ViewDiagBump("res:file") <= 40) {
    int density = 0;
    if (hit_chunk != nullptr && hit_chunk->config.size() > 15) {
      density = static_cast<int>(hit_chunk->config[14] |
                                 (hit_chunk->config[15] << 8));
    }
    NESTVM_VIEW_LOG("res resId=0x%x density=%d score=%d default=%d path=%s", res_id,
                   density, hit_score,
                   (hit_chunk != nullptr && hit_chunk->default_config) ? 1 : 0, path.c_str());
  }
#endif
  std::vector<ResourceHit> hits;
  std::string err;
  if (!ReadZipResources(res_apk, path, &hits, &err) || hits.empty()) {
    if (error != nullptr) *error = "resource file read failed: " + path + ": " + err;
    return false;
  }
  *bytes = std::move(hits[0].bytes);
  return true;
}

bool LookupResourceDensity(const std::string& apk_path, uint32_t res_id,
                           int32_t* out_density, std::string* error) {
  if (out_density == nullptr) return false;
  *out_density = 0;
  const std::string& res_apk = ResourceApkPathFor(apk_path, res_id);
  const ResTableData* table = GetResTable(res_apk, error);
  if (table == nullptr) return false;
  uint32_t pkg_id = res_id >> 24;
  uint32_t type_id = (res_id >> 16) & 0xFF;
  uint32_t entry_idx = res_id & 0xFFFF;
  const ResPkg* pkg = FindPkg(*table, pkg_id, "");
  if (pkg == nullptr) {
    if (error != nullptr) *error = "resId: package not found";
    return false;
  }
  const ResTypeChunk* hit_chunk = nullptr;
  int hit_score = 1 << 30;
  for (const auto& chunk : pkg->chunks) {
    if (chunk.type_id != type_id || entry_idx >= chunk.entries.size()) continue;
    const ResSimpleEntry& e = chunk.entries[entry_idx];
    if (!e.defined) continue;
    if (!ResChunkMatchesDevice(chunk)) continue;
    int score = ResChunkScore(chunk);
    if (score < hit_score) {
      hit_score = score;
      hit_chunk = &chunk;
    }
  }
  if (hit_chunk == nullptr) {
    if (error != nullptr) *error = "resId: no config entry";
    return false;
  }
  int32_t density = 0;
  if (hit_chunk->config.size() > 15) {
    density = static_cast<int32_t>(hit_chunk->config[14] |
                                   (hit_chunk->config[15] << 8));
  }
  *out_density = density;
  return true;
}

// 资产缝：assets/<name> 条目读取（AssetManager.open 语义源；APK zip 内
// stored/deflate 均走 ReadZipResources）。Tabbar_Feed.json 等主 Tab 配置、
// appconfig、证书等资产都经此路径；查无 = false（非致命，调用方转 IOException）。
bool ReadApkEntryFile(const std::string& apk_path, const std::string& entry_name,
                      std::vector<uint8_t>* bytes, std::string* error) {
  if (bytes == nullptr) return false;
  bytes->clear();
  if (apk_path.empty() || entry_name.empty()) return false;
  std::vector<ResourceHit> hits;
  std::string err;
  if (!ReadZipResources(apk_path, entry_name, &hits, &err) || hits.empty()) {
    if (error != nullptr) {
      *error = err.empty() ? ("apk entry not found: " + entry_name) : err;
    }
    return false;
  }
  *bytes = std::move(hits[0].bytes);
  return true;
}

bool ReadAssetFile(const std::string& apk_path, const std::string& name,
                   std::vector<uint8_t>* bytes, std::string* error) {
  if (bytes == nullptr) return false;
  bytes->clear();
  std::vector<ResourceHit> hits;
  std::string err;
  if (!ReadZipResources(apk_path, "assets/" + name, &hits, &err) || hits.empty()) {
    if (error != nullptr) {
      *error = err.empty() ? ("asset not found: " + name) : err;
    }
    return false;
  }
  *bytes = std::move(hits[0].bytes);
  return true;
}

// assets/<name> 的零拷贝只读视图（AssetManager.open + AAsset 语义源）。
// stored entry 的字节在 APK 内连续，直接指向 LoadZipBytes 的只读映射；deflate
// 与其它压缩方式返回 false，调用方回落 ReadAssetFile（整条目解压进堆）。
bool OpenAssetView(const std::string& apk_path, const std::string& name, AssetView* out,
                   std::string* error) {
  if (out == nullptr) return false;
  *out = AssetView{};
  std::shared_ptr<const ZipBytes> zip_holder = LoadZipBytes(apk_path, error);
  if (!zip_holder) return false;
  const ZipView zip{zip_holder->data, zip_holder->size};
  if (zip.size() < 22) {
    if (error != nullptr) *error = "zip too small";
    return false;
  }
  size_t eocd = 0;
  bool found = false;
  const size_t scan_start = zip.size() >= 65557 ? zip.size() - 65557 : 0;
  for (size_t i = zip.size() - 22 + 1; i-- > scan_start;) {
    if (Rd32(zip.data() + i) == kZipSigEocd) {
      eocd = i;
      found = true;
      break;
    }
  }
  if (!found) {
    if (error != nullptr) *error = "zip EOCD not found";
    return false;
  }
  const uint16_t entry_count = Rd16(zip.data() + eocd + 10);
  const uint32_t cd_off = Rd32(zip.data() + eocd + 16);
  const std::string entry_name = "assets/" + name;
  size_t p = cd_off;
  for (uint16_t i = 0; i < entry_count; i++) {
    if (p + 46 > zip.size() || Rd32(zip.data() + p) != kZipSigCentral) {
      if (error != nullptr) *error = "bad central directory";
      return false;
    }
    const uint16_t method = Rd16(zip.data() + p + 10);
    const uint32_t compressed_size = Rd32(zip.data() + p + 20);
    const uint16_t name_len = Rd16(zip.data() + p + 28);
    const uint16_t extra_len = Rd16(zip.data() + p + 30);
    const uint16_t comment_len = Rd16(zip.data() + p + 32);
    const uint32_t local_off = Rd32(zip.data() + p + 42);
    const bool name_match =
        name_len == entry_name.size() &&
        std::string(reinterpret_cast<const char*>(zip.data() + p + 46), name_len) ==
            entry_name;
    p += 46 + name_len + extra_len + comment_len;
    if (!name_match) continue;
    if (method != kMethodStored) {
      if (error != nullptr) *error = "asset not stored: " + entry_name;
      return false;
    }
    const size_t lp = local_off;
    if (lp + 30 > zip.size() || Rd32(zip.data() + lp) != kZipSigLocal) {
      if (error != nullptr) *error = "bad local header: " + entry_name;
      return false;
    }
    const uint16_t lname = Rd16(zip.data() + lp + 26);
    const uint16_t lextra = Rd16(zip.data() + lp + 28);
    const size_t data_off = lp + 30 + lname + lextra;
    if (data_off + compressed_size > zip.size()) {
      if (error != nullptr) *error = "entry data out of range: " + entry_name;
      return false;
    }
    out->holder = zip_holder;
    out->data = zip.data() + data_off;
    out->size = compressed_size;
    return true;
  }
  if (error != nullptr) *error = "asset not found: " + name;
  return false;
}

// AOSP AssetManager.list(path)：列出 APK zip 中 assets/<path>/ 下的直接子项
// （文件与子目录名，去重、不含更深层级）。APK 里资产路径固定以 "assets/" 为根；
// path 为空 = assets 根。目录不存在/无子项时 out 为空（AssetManager 侧返回空数组）。
bool ListAssetDir(const std::string& apk_path, const std::string& path,
                  std::vector<std::string>* out, std::string* error) {
  if (out == nullptr) return false;
  out->clear();
  std::shared_ptr<const ZipBytes> zip_holder = LoadZipBytes(apk_path, error);
  if (!zip_holder) return false;
  const ZipView zip{zip_holder->data, zip_holder->size};
  if (zip.size() < 22) {
    if (error != nullptr) *error = "zip too small";
    return false;
  }
  size_t eocd = 0;
  bool found = false;
  size_t scan_start = zip.size() >= 65557 ? zip.size() - 65557 : 0;
  for (size_t i = zip.size() - 22 + 1; i-- > scan_start;) {
    if (Rd32(zip.data() + i) == kZipSigEocd) {
      eocd = i;
      found = true;
      break;
    }
  }
  if (!found) {
    if (error != nullptr) *error = "zip EOCD not found";
    return false;
  }
  uint16_t entry_count = Rd16(zip.data() + eocd + 10);
  uint32_t cd_off = Rd32(zip.data() + eocd + 16);
  std::string rel = path;
  while (!rel.empty() && rel.front() == '/') rel.erase(0, 1);
  while (!rel.empty() && rel.back() == '/') rel.pop_back();
  std::string prefix = "assets/";
  if (!rel.empty()) prefix += rel + "/";
  size_t p = cd_off;
  for (uint16_t i = 0; i < entry_count; i++) {
    if (p + 46 > zip.size() || Rd32(zip.data() + p) != kZipSigCentral) {
      if (error != nullptr) *error = "bad central directory";
      return false;
    }
    uint16_t name_len = Rd16(zip.data() + p + 28);
    uint16_t extra_len = Rd16(zip.data() + p + 30);
    uint16_t comment_len = Rd16(zip.data() + p + 32);
    if (p + 46 + name_len > zip.size()) {
      if (error != nullptr) *error = "bad central directory name";
      return false;
    }
    std::string entry_name(reinterpret_cast<const char*>(zip.data() + p + 46), name_len);
    p += 46 + name_len + extra_len + comment_len;
    if (entry_name.size() <= prefix.size() ||
        entry_name.compare(0, prefix.size(), prefix) != 0) {
      continue;
    }
    std::string rest = entry_name.substr(prefix.size());
    size_t slash = rest.find('/');
    std::string child = slash == std::string::npos ? rest : rest.substr(0, slash);
    if (child.empty() || child == "." || child == "..") continue;
    if (std::find(out->begin(), out->end(), child) == out->end()) {
      out->push_back(std::move(child));
    }
  }
  return true;
}

namespace {
bool OpenZipEntryFd(const std::string& apk_path, const std::string& entry_name, int* fd,
                    long long* start_offset, long long* length, std::string* error) {
  if (fd == nullptr || start_offset == nullptr || length == nullptr) return false;
  auto LocalRd16 = [](const uint8_t* p) {
    return static_cast<uint16_t>(p[0] | (p[1] << 8));
  };
  auto LocalRd32 = [](const uint8_t* p) {
    return static_cast<uint32_t>(p[0] | (p[1] << 8) | (p[2] << 16) | (p[3] << 24));
  };
  constexpr uint32_t kEocdSig = 0x06054b50;
  constexpr uint32_t kCentralSig = 0x02014b50;
  constexpr uint32_t kLocalSig = 0x04034b50;
  *fd = -1;
  FILE* f = std::fopen(apk_path.c_str(), "rb");
  if (f == nullptr) {
    if (error != nullptr) *error = "cannot open apk: " + apk_path;
    return false;
  }
  auto fail = [&](const std::string& msg) {
    std::fclose(f);
    if (error != nullptr) *error = msg;
    return false;
  };
  std::fseek(f, 0, SEEK_END);
  long fsize = std::ftell(f);
  if (fsize < 22) return fail("apk too small");
  size_t tail = static_cast<size_t>(fsize) >= 65557 ? 65557 : static_cast<size_t>(fsize);
  std::fseek(f, fsize - static_cast<long>(tail), SEEK_SET);
  std::vector<uint8_t> buf(tail);
  if (std::fread(buf.data(), 1, tail, f) != tail) return fail("tail read failed");
  size_t eocd = std::string::npos;
  for (size_t i = tail - 22 + 1; i-- > 0;) {
    if (LocalRd32(buf.data() + i) == kEocdSig) {
      eocd = i;
      break;
    }
  }
  if (eocd == std::string::npos) return fail("zip EOCD not found");
  uint16_t entry_count = LocalRd16(buf.data() + eocd + 10);
  uint32_t cd_off = LocalRd32(buf.data() + eocd + 16);
  std::vector<uint8_t> cd;
  // central directory 一般远小于文件；按需读整个 cd 区（到 EOCD 或末尾）。
  std::fseek(f, static_cast<long>(cd_off), SEEK_SET);
  long cd_size = std::ftell(f) >= 0 ? (fsize - static_cast<long>(cd_off)) : 0;
  if (cd_size <= 0 || cd_size > 64 * 1024 * 1024) return fail("bad central directory offset");
  cd.resize(static_cast<size_t>(cd_size));
  if (std::fread(&cd[0], 1, cd.size(), f) != cd.size()) return fail("central directory read failed");
  size_t p = 0;
  for (uint16_t i = 0; i < entry_count; i++) {
    if (p + 46 > cd.size() || LocalRd32(cd.data() + p) != kCentralSig) {
      return fail("bad central directory");
    }
    uint16_t method = LocalRd16(cd.data() + p + 10);
    uint32_t compressed_size = LocalRd32(cd.data() + p + 20);
    uint32_t uncompressed_size = LocalRd32(cd.data() + p + 24);
    uint16_t name_len = LocalRd16(cd.data() + p + 28);
    uint16_t extra_len = LocalRd16(cd.data() + p + 30);
    uint16_t comment_len = LocalRd16(cd.data() + p + 32);
    uint32_t local_off = LocalRd32(cd.data() + p + 42);
    if (p + 46 + name_len > cd.size()) return fail("bad central directory name");
    std::string ename(reinterpret_cast<const char*>(cd.data() + p + 46), name_len);
    p += 46 + name_len + extra_len + comment_len;
    if (ename != entry_name) continue;
    if (method != 0) return fail("asset is compressed: " + entry_name);
    uint8_t lh[30];
    std::fseek(f, static_cast<long>(local_off), SEEK_SET);
    if (std::fread(lh, 1, 30, f) != 30) return fail("local header read failed");
    if (LocalRd32(lh) != kLocalSig) return fail("bad local header");
    uint16_t lname = LocalRd16(lh + 26);
    uint16_t lextra = LocalRd16(lh + 28);
    long long data_off = static_cast<long long>(local_off) + 30 + lname + lextra;
    if (data_off + compressed_size > fsize) return fail("entry data out of range");
    std::fclose(f);
    int hostfd = ::open(apk_path.c_str(), O_RDONLY);
#ifdef O_CLOEXEC
    if (hostfd >= 0) ::fcntl(hostfd, F_SETFD, FD_CLOEXEC);
#endif
    if (hostfd < 0) {
      if (error != nullptr) *error = "open apk fd failed";
      return false;
    }
    *fd = hostfd;
    *start_offset = data_off;
    *length = compressed_size != 0 ? compressed_size : uncompressed_size;
    return true;
  }
  return fail("entry not found: " + entry_name);
}
}  // namespace

bool OpenAssetFd(const std::string& apk_path, const std::string& name, int* fd,
                 long long* start_offset, long long* length, std::string* error) {
  std::string rel = name;
  while (!rel.empty() && rel.front() == '/') rel.erase(0, 1);
  return OpenZipEntryFd(apk_path, "assets/" + rel, fd, start_offset, length, error);
}

bool OpenResourceFd(const std::string& apk_path, uint32_t res_id, int* fd,
                    long long* start_offset, long long* length, std::string* error) {
  std::string entry;
  std::vector<uint8_t> bytes;
  std::string err;
  if (!ReadResourceFile(apk_path, res_id, &entry, &bytes, &err)) {
    if (error != nullptr) *error = err;
    return false;
  }
  if (entry.empty()) {
    if (error != nullptr) *error = "empty resource entry path";
    return false;
  }
  return OpenZipEntryFd(apk_path, entry, fd, start_offset, length, error);
}

bool ReadApkSigningCertificate(const std::string& apk_path, std::vector<uint8_t>* cert,
                               std::string* error) {
  if (cert == nullptr) return false;
  cert->clear();
  auto fail = [&](const std::string& msg) {
    if (error != nullptr) *error = msg;
    return false;
  };
  FILE* f = std::fopen(apk_path.c_str(), "rb");
  if (f == nullptr) return fail("cannot open apk: " + apk_path);
  std::fseek(f, 0, SEEK_END);
  long fsize = std::ftell(f);
  if (fsize < 64) {
    std::fclose(f);
    return fail("apk too small");
  }
  size_t tail = fsize >= 65557 ? 65557 : static_cast<size_t>(fsize);
  std::fseek(f, fsize - static_cast<long>(tail), SEEK_SET);
  std::vector<uint8_t> buf(tail);
  if (std::fread(buf.data(), 1, tail, f) != tail) {
    std::fclose(f);
    return fail("tail read failed");
  }
  size_t eocd = std::string::npos;
  for (size_t i = tail - 22 + 1; i-- > 0;) {
    if (Rd32(buf.data() + i) == kZipSigEocd) {
      eocd = i;
      break;
    }
  }
  if (eocd == std::string::npos) {
    std::fclose(f);
    return fail("EOCD not found");
  }
  uint32_t cd_off = Rd32(buf.data() + eocd + 16);
  if (cd_off < 24) {
    std::fclose(f);
    return fail("no signing block");
  }
  uint8_t trailer[24];
  std::fseek(f, static_cast<long>(cd_off) - 24, SEEK_SET);
  if (std::fread(trailer, 1, 24, f) != 24) {
    std::fclose(f);
    return fail("signing trailer read failed");
  }
  if (std::memcmp(trailer + 8, "APK Sig Block 42", 16) != 0) {
    std::fclose(f);
    return fail("no APK signing block");
  }
  uint64_t size_value = 0;
  std::memcpy(&size_value, trailer, 8);
  if (size_value < 24 || size_value > 64u * 1024u * 1024u) {
    std::fclose(f);
    return fail("bad signing block size");
  }
  uint64_t start = cd_off - (size_value + 8);
  std::vector<uint8_t> blk(static_cast<size_t>(size_value) + 8);
  std::fseek(f, static_cast<long>(start), SEEK_SET);
  if (std::fread(blk.data(), 1, blk.size(), f) != blk.size()) {
    std::fclose(f);
    return fail("signing block read failed");
  }
  std::fclose(f);
  size_t off = 8;
  size_t end = blk.size() - 24;
  while (off + 12 <= end) {
    uint64_t pair_len = 0;
    std::memcpy(&pair_len, blk.data() + off, 8);
    if (pair_len < 4 || off + 8 + pair_len > end) break;
    uint32_t id = Rd32(blk.data() + off + 8);
    if (id == 0x7109871a || id == 0xf05368c0 || id == 0x1b93ad61) {
      const uint8_t* v = blk.data() + off + 12;
      size_t vlen = static_cast<size_t>(pair_len) - 4;
      auto u32 = [&](size_t o) -> uint32_t {
        uint32_t x = 0;
        if (o + 4 <= vlen) std::memcpy(&x, v + o, 4);
        return x;
      };
      if (vlen < 12) return fail("bad signer block");
      size_t sd_len = u32(8);
      const uint8_t* sd = v + 12;
      if (12 + sd_len > vlen) return fail("bad signer signed_data");
      uint32_t dig_len = 0;
      std::memcpy(&dig_len, sd, 4);
      size_t certs_off = 4 + dig_len;
      if (certs_off + 4 > sd_len) return fail("bad certificates offset");
      uint32_t certs_len = 0;
      std::memcpy(&certs_len, sd + certs_off, 4);
      size_t c_off = certs_off + 4;
      size_t certs_end = c_off + certs_len;
      if (certs_end > sd_len) return fail("bad certificates region");
      if (c_off + 4 <= certs_end) {
        uint32_t clen = 0;
        std::memcpy(&clen, sd + c_off, 4);
        if (c_off + 4 + clen <= certs_end && clen > 0) {
          cert->assign(sd + c_off + 4, sd + c_off + 4 + clen);
          return true;
        }
      }
      return fail("no certificate in signer");
    }
    off += 8 + static_cast<size_t>(pair_len);
  }
  return fail("no v2/v3 signer found");
}

int32_t LookupResourceId(const std::string& apk_path, const std::string& package_name,
                         const std::string& type, const std::string& entry_name) {
  std::string err;
  // AOSP Resources.getIdentifier / AssetManager 的资源名语法：
  // 可带前导 '@'（"@ic_gps_focus"）、可选 "pkg:" 前缀、可选 "type/" 前缀。
  // 应用里大量用 @drawable 名字或 "pkg:type/entry" 形式查询，必须与
  // aapt2 资源表里的裸 entry 名对齐后再查表，否则返回 0。
  std::string lookup_pkg = package_name;
  std::string lookup_type = type;
  std::string lookup_name = entry_name;
  while (!lookup_name.empty() && lookup_name[0] == '@') lookup_name.erase(0, 1);
  const size_t colon = lookup_name.find(':');
  if (colon != std::string::npos) {
    if (lookup_pkg.empty()) lookup_pkg = lookup_name.substr(0, colon);
    lookup_name = lookup_name.substr(colon + 1);
  }
  const size_t slash = lookup_name.find('/');
  if (slash != std::string::npos) {
    std::string explicit_type = lookup_name.substr(0, slash);
    if (!explicit_type.empty()) lookup_type = explicit_type;
    lookup_name = lookup_name.substr(slash + 1);
  }
  if (lookup_name.empty()) return 0;
  const std::string& res_apk =
      lookup_pkg == "android" ? FrameworkResourcesApkPath() : apk_path;
  const ResTableData* table = GetResTable(res_apk, &err);
  if (table == nullptr) return 0;
  const ResPkg* pkg = FindPkg(*table, 0, lookup_pkg);
  if (pkg == nullptr) return 0;
  uint32_t type_id = 0;
  for (size_t i = 0; i < pkg->type_names.size(); i++) {
    if (pkg->type_names[i] == lookup_type) {
      type_id = static_cast<uint32_t>(i) + 1;
      break;
    }
  }
  if (type_id == 0) return 0;
  for (const auto& chunk : pkg->chunks) {
    if (chunk.type_id != type_id) continue;
    for (size_t i = 0; i < chunk.entries.size(); i++) {
      const ResSimpleEntry& e = chunk.entries[i];
      if (!e.defined || e.key_idx >= pkg->key_names.size()) continue;
      if (pkg->key_names[e.key_idx] == lookup_name) {
        return static_cast<int32_t>((pkg->id << 24) | (type_id << 16) |
                                    static_cast<uint32_t>(i));
      }
    }
  }
  return 0;
}

namespace {
// config 匹配条目查找（ReadResourceFile 同口径：按设备 config 打分取最优）
const ResSimpleEntry* FindResEntryFor(const ResTableData& table, uint32_t pkg_id,
                                      uint32_t type_id, uint32_t entry_idx) {
  const ResPkg* pkg = FindPkg(table, pkg_id, "");
  if (pkg == nullptr) return nullptr;
  const ResSimpleEntry* hit = nullptr;
  const ResTypeChunk* hit_chunk = nullptr;
  int hit_score = 1 << 30;
  for (const auto& chunk : pkg->chunks) {
    if (chunk.type_id != type_id || entry_idx >= chunk.entries.size()) continue;
    const ResSimpleEntry& e = chunk.entries[entry_idx];
    if (!e.defined) continue;
    if (!ResChunkMatchesDevice(chunk)) continue;
    int score = ResChunkScore(chunk);
    if (score < hit_score) {
      hit_score = score;
      hit = &e;
      hit_chunk = &chunk;
    }
  }
  ResDiag("entry", (pkg_id << 24) | (type_id << 16) | entry_idx, hit_chunk, hit_score);
  return hit;
}

// 条目的 bag 值序（数组元素 / style 项）；非 complex 条目返回空 bag。
const ResBag& BagOf(const ResTableData& table, const ResSimpleEntry& e) {
  static const ResBag kEmpty;
  if (!e.complex || e.data == 0 || e.data > table.bags.size()) return kEmpty;
  return table.bags[e.data - 1];
}
}  // namespace

namespace {
// 与 Android TypedValue.coerceToString 对齐：Resources.getText/getString 对
// 标量型资源也做字符串化（aapt2 会把纯数字 string 条目压缩成整型值）。
bool CoerceScalarResourceString(const ResSimpleEntry& hit, std::string* out) {
  char buf[64];
  switch (hit.vtype) {
    case 0x04: {  // TYPE_FLOAT
      float f = 0.0f;
      uint32_t bits = hit.data;
      std::memcpy(&f, &bits, sizeof(f));
      std::snprintf(buf, sizeof(buf), "%.8g", static_cast<double>(f));
      *out = buf;
      return true;
    }
    case 0x10:  // TYPE_INT_DEC
      *out = std::to_string(static_cast<int32_t>(hit.data));
      return true;
    case 0x11:  // TYPE_INT_HEX
      std::snprintf(buf, sizeof(buf), "0x%x", hit.data);
      *out = buf;
      return true;
    case 0x12:  // TYPE_INT_BOOLEAN
      *out = hit.data != 0 ? "true" : "false";
      return true;
    case 0x1c:  // TYPE_INT_COLOR_RGB8
    case 0x1d:  // TYPE_INT_COLOR_ARGB8
    case 0x1e:  // TYPE_INT_COLOR_RGB4
    case 0x1f:  // TYPE_INT_COLOR_ARGB4
      std::snprintf(buf, sizeof(buf), "#%08x", hit.data);
      *out = buf;
      return true;
    default:
      return false;
  }
}
}  // namespace

bool LookupResourceString(const std::string& apk_path, uint32_t res_id, std::string* out,
                          std::string* error) {
  if (out == nullptr) return false;
  out->clear();
  // 资源别名（Res_value TYPE_REFERENCE）需沿引用链解析到最终字符串；
  // 典型如 @string/e -> @string/atp，aapt2 资源表里只保留 reference。
  uint32_t current = res_id;
  for (int depth = 0; depth < 16; ++depth) {
    const std::string& res_apk = ResourceApkPathFor(apk_path, current);
    const ResTableData* table = GetResTable(res_apk, error);
    if (table == nullptr) return false;
    const ResSimpleEntry* hit =
        FindResEntryFor(*table, current >> 24, (current >> 16) & 0xFF, current & 0xFFFF);
    if (hit == nullptr) {
      if (error != nullptr) {
        char buf[96];
        std::snprintf(buf, sizeof(buf), "resId: no string value (0x%08x not found)",
                      current);
        *error = buf;
      }
      return false;
    }
    // TYPE_REFERENCE (0x01)：同样作用于 framework（0x01 包）资源。
    if (hit->vtype == 0x01 && hit->data != 0 && hit->data != current) {
      current = hit->data;
      continue;
    }
    if (hit->is_string && hit->data < table->global_strings.size()) {
      *out = table->global_strings[hit->data];
      return true;
    }
    if (CoerceScalarResourceString(*hit, out)) return true;
    if (error != nullptr) {
      char buf[128];
      std::snprintf(buf, sizeof(buf),
                    "resId: no string value (0x%08x vtype=0x%02x is_string=%d)",
                    current, hit->vtype, hit->is_string ? 1 : 0);
      *error = buf;
    }
    return false;
  }
  if (error != nullptr) *error = "resId: string reference cycle";
  return false;
}

bool LookupResourceStringArray(const std::string& apk_path, uint32_t res_id,
                               std::vector<std::string>* out, std::string* error) {
  if (out == nullptr) return false;
  out->clear();
  const std::string& res_apk = ResourceApkPathFor(apk_path, res_id);
  const ResTableData* table = GetResTable(res_apk, error);
  if (table == nullptr) return false;
  const ResSimpleEntry* hit =
      FindResEntryFor(*table, res_id >> 24, (res_id >> 16) & 0xFF, res_id & 0xFFFF);
  if (hit == nullptr || !hit->complex) {
    if (error != nullptr) *error = "resId: no array value";
    return false;
  }
  for (const ResBagItem& v : BagOf(*table, *hit)) {
    if (v.type == kTypeRefString && v.data < table->global_strings.size()) {
      out->emplace_back(table->global_strings[v.data]);
    } else {
      out->push_back(std::string());  // 非串元素最小面 = 空串占位
    }
  }
  return true;
}

bool LookupResourceIntArray(const std::string& apk_path, uint32_t res_id,
                            std::vector<int32_t>* out, std::string* error) {
  if (out == nullptr) return false;
  out->clear();
  const std::string res_apk = ResourceApkPathFor(apk_path, res_id);
  const ResTableData* table = GetResTable(res_apk, error);
  if (table == nullptr) return false;
  const ResSimpleEntry* hit =
      FindResEntryFor(*table, res_id >> 24, (res_id >> 16) & 0xFF, res_id & 0xFFFF);
  if (hit == nullptr || !hit->complex) {
    if (error != nullptr) *error = "resId: no int array value";
    return false;
  }
  for (const ResBagItem& v : BagOf(*table, *hit)) {
    uint8_t type = v.type;
    uint32_t data = v.data;
    int32_t value = 0;
    bool resolved = false;
    for (int hop = 0; hop < 16; ++hop) {
      if ((type & 0xF0) == kTypeIntDec) {  // TYPE_INT_DEC/HEX/BOOLEAN/COLOR 族
        value = static_cast<int32_t>(data);
        resolved = true;
        break;
      }
      if (type == 0x01 || type == 0x02) {  // TYPE_REFERENCE / TYPE_ATTRIBUTE
        const ResTableData* ref_table =
            GetResTable(ResourceApkPathFor(res_apk, data), nullptr);
        if (ref_table == nullptr) break;
        const ResSimpleEntry* ref = FindResEntryFor(*ref_table, data >> 24,
                                                    (data >> 16) & 0xFF, data & 0xFFFF);
        if (ref == nullptr || ref->complex || ref->is_string) break;
        type = ref->vtype;
        data = ref->data;
        continue;
      }
      // 非整型元素（如 color/dimension）按 TypedArray 强转口径回落 data。
      value = static_cast<int32_t>(data);
      resolved = true;
      break;
    }
    out->push_back(resolved ? value : 0);
  }
  return true;
}

bool LookupResourceName(const std::string& apk_path, uint32_t res_id, std::string* package,
                        std::string* type, std::string* entry, std::string* error) {
  const std::string& res_apk = ResourceApkPathFor(apk_path, res_id);
  const ResTableData* table = GetResTable(res_apk, error);
  if (table == nullptr) return false;
  const uint32_t pkg_id = res_id >> 24;
  const uint32_t type_id = (res_id >> 16) & 0xFF;
  const uint32_t entry_idx = res_id & 0xFFFF;
  const ResPkg* pkg = FindPkg(*table, pkg_id, "");
  if (pkg == nullptr) {
    if (error != nullptr) *error = "resId: package not found";
    return false;
  }
  if (package != nullptr) *package = pkg->name;
  if (type != nullptr) {
    *type = type_id >= 1 && type_id <= pkg->type_names.size() ? pkg->type_names[type_id - 1]
                                                              : std::string();
  }
  for (const auto& chunk : pkg->chunks) {
    if (chunk.type_id != type_id || entry_idx >= chunk.entries.size()) continue;
    const ResSimpleEntry& e = chunk.entries[entry_idx];
    if (!e.defined || e.key_idx >= pkg->key_names.size()) continue;
    if (entry != nullptr) *entry = pkg->key_names[e.key_idx];
    return true;
  }
  if (error != nullptr) *error = "resId: entry not found";
  return false;
}

const StyleLookup* LookupResourceStyleCached(const std::string& apk_path, uint32_t style_res_id,
                                             std::string* error) {
  const std::string& res_apk = ResourceApkPathFor(apk_path, style_res_id);
  const ResTableData* table = GetResTable(res_apk, error);
  if (table == nullptr) return nullptr;
  struct Key {
    const ResTableData* table;
    uint32_t res_id;
    bool operator<(const Key& o) const {
      return table < o.table || (table == o.table && res_id < o.res_id);
    }
  };
  static std::mutex g_style_cache_mu;
  static std::map<Key, std::unique_ptr<StyleLookup>> g_style_cache;
  const Key key{table, style_res_id};
  {
    std::lock_guard<std::mutex> lock(g_style_cache_mu);
    auto it = g_style_cache.find(key);
    if (it != g_style_cache.end()) return it->second.get();
  }
  const ResSimpleEntry* hit =
      FindResEntryFor(*table, style_res_id >> 24, (style_res_id >> 16) & 0xFF,
                      style_res_id & 0xFFFF);
  if (hit == nullptr || !hit->complex) {
    if (error != nullptr) *error = "style: not a style resource";
    return nullptr;
  }
  auto parsed = std::unique_ptr<StyleLookup>(new StyleLookup());
  uint32_t parent_id = 0;
  if (hit->data != 0 && hit->data <= table->bag_parents.size()) {
    parent_id = table->bag_parents[hit->data - 1];
  }
  const ResBag& bag = BagOf(*table, *hit);
  parsed->items.reserve(bag.size());
  for (const ResBagItem& item : bag) {
    StyleItem si;
    si.name = item.name;
    si.type = item.type;
    si.data = item.data;
    if (si.type == kTypeRefString && si.data < table->global_strings.size()) {
      si.string = table->global_strings[si.data];
    }
    if (si.name == 0x01010000 && parent_id == 0) parent_id = si.data;
    parsed->items.push_back(std::move(si));
  }
  parsed->parent = parent_id;
  const StyleLookup* raw = parsed.get();
  std::lock_guard<std::mutex> lock(g_style_cache_mu);
  auto& slot = g_style_cache[key];
  if (!slot) slot = std::move(parsed);
  return slot.get();
}

bool LookupResourceStyle(const std::string& apk_path, uint32_t style_res_id, uint32_t* parent,
                         std::vector<StyleItem>* items, std::string* error) {
  if (items == nullptr) return false;
  items->clear();
  if (parent != nullptr) *parent = 0;
  const StyleLookup* cached = LookupResourceStyleCached(apk_path, style_res_id, error);
  if (cached == nullptr) return false;
  *items = cached->items;
  if (parent != nullptr) *parent = cached->parent;
  return true;
}
bool LookupResourceValue(const std::string& apk_path, uint32_t res_id, uint8_t* out_type,
                         uint32_t* out_data, std::string* out_string, std::string* error) {
  uint32_t cur = res_id;
  for (int depth = 0; depth < 16; depth++) {
    // 宿主下发的 framework 运行时配置覆盖（RRO overlay 生效值）：只读基础
    // framework-res.apk 时某些配置值与直装实际值不同，按资源 id 以宿主值为准。
    if ((cur >> 24) == 0x01) {
      std::string override_value;
      if (nestvm::hostbridge::GetHostValue("framework.res." + std::to_string(cur),
                                            &override_value) &&
          !override_value.empty()) {
        unsigned int ot = 0, od = 0;
        if (std::sscanf(override_value.c_str(), "%x:%x", &ot, &od) == 2) {
          if (out_type != nullptr) *out_type = static_cast<uint8_t>(ot);
          if (out_data != nullptr) *out_data = static_cast<uint32_t>(od);
          if (out_string != nullptr) out_string->clear();
          return true;
        }
      }
    }
    const std::string& res_apk = ResourceApkPathFor(apk_path, cur);
    const ResTableData* table = GetResTable(res_apk, error);
    if (table == nullptr) return false;
    const ResSimpleEntry* hit =
        FindResEntryFor(*table, cur >> 24, (cur >> 16) & 0xFF, cur & 0xFFFF);
    if (hit == nullptr) {
      if (error != nullptr) *error = "resId: not found";
      return false;
    }
    if (hit->complex) {
      if (error != nullptr) *error = "resId: bag value unsupported";
      return false;
    }
    uint8_t t = hit->vtype;
    uint32_t d = hit->data;
    // reference / dynamic reference：链式解析到终值（AOSP Res_value 同口径）
    if (t == 0x01 || t == 0x07) {
      cur = d;
      continue;
    }
    if (t == 0x02) {  // theme attribute（?attr/…）：无主题面，不伪造
      if (error != nullptr) *error = "resId: theme attribute unsupported";
      return false;
    }
    if (out_type != nullptr) *out_type = t;
    if (out_data != nullptr) *out_data = d;
    if (out_string != nullptr) {
      out_string->clear();
      if (t == kTypeString && d < table->global_strings.size()) {
        *out_string = table->global_strings[d];
      }
    }
    return true;
  }
  if (error != nullptr) *error = "resId: reference chain too deep";
  return false;
}

}  // namespace nestvm::apk
