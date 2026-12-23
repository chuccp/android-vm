#include "core/builtins_api/io.h"

#include <cstring>
#include <new>
#include <vector>

#include <zlib.h>

namespace nestvm::runtime {

// ---- java.util.zip.Inflater native 面（zlib 直通；gzip 响应解码）----
// OkHttp 透明 gzip / GZIPInputStream 依赖；此前 native 槽未绑定，响应体
// 一律卡在 Inflater 调用。guest byte[] 槽宽 8 字节，需显式逐字节搬运。
namespace {

struct InflaterHandle {
  z_stream zs;
  bool inited = false;
  bool finished = false;
  bool needs_dict = false;
  int remaining = 0;
};

InflaterHandle *AsInflater(int64_t h) {
  return reinterpret_cast<InflaterHandle *>(static_cast<intptr_t>(h));
}

bool ReadByteArray(VArray *arr, int32_t off, int32_t len,
                   std::vector<uint8_t> *out) {
  if (arr == nullptr || off < 0 || len < 0 || off > arr->length - len)
    return false;
  out->resize(static_cast<size_t>(len));
  if (len > 0) {
    std::memcpy(out->data(), arr->data() + static_cast<size_t>(off),
                static_cast<size_t>(len));
  }
  return true;
}

void WriteByteArray(const uint8_t *src, VArray *arr, int32_t off, int32_t len) {
  if (len > 0) {
    std::memcpy(arr->data() + static_cast<size_t>(off), src, static_cast<size_t>(len));
  }
}

} // namespace

Value InflaterInit(VMState &state, VObject *self, const Value *args, size_t n,
                   bool *ok) {
  (void)state;
  (void)self;
  (void)n;
  *ok = true;
  bool nowrap = n >= 1 && args[0].i != 0;
  auto *h = new (std::nothrow) InflaterHandle();
  if (h == nullptr)
    return Value{};
  std::memset(&h->zs, 0, sizeof(h->zs));
  if (inflateInit2(&h->zs, nowrap ? -MAX_WBITS : MAX_WBITS) != Z_OK) {
    delete h;
    return Value{};
  }
  h->inited = true;
  Value r{};
  r.l = static_cast<int64_t>(reinterpret_cast<intptr_t>(h));
  return r;
}

Value InflaterInflate(VMState &state, VObject *self, const Value *args,
                      size_t n, bool *ok) {
  (void)state;
  (void)self;
  *ok = true;
  Value r{};
  r.i = -1;
  if (n < 7)
    return r;
  InflaterHandle *h = AsInflater(args[0].l);
  VArray *in = static_cast<VArray *>(args[1].ref);
  int32_t in_off = args[2].i;
  int32_t in_len = args[3].i;
  VArray *out = static_cast<VArray *>(args[4].ref);
  int32_t out_off = args[5].i;
  int32_t out_len = args[6].i;
  if (h == nullptr || !h->inited || out == nullptr)
    return r;
  // 未 setInput 时 guest 传 input==null/len==0：这是合法状态（needsInput），
  // 不是数据格式错误——旧实现直接返回 -1，导致 Inflater 抛 DataFormatException，
  // GZIPInputStream 读头即失败（OkHttp publicsuffix 资源解码中断的根因）。
  //
  // 性能/语义：guest byte[] 是步长 1 的连续存储（ART 同型），直接以 guest
  // 数组内存作为 zlib next_in/next_out，不再每次调用分配并整段拷贝剩余输入。
  // 旧实现每次调用复制整段剩余压缩输入：大 ZIP entry 用 512B 输出缓冲解压时
  // 退化为 O(n^2)（实测 Kwai 资源解压线程持续 100% CPU 数分钟）。
  std::vector<uint8_t> inbuf;
  const uint8_t* in_ptr = nullptr;
  if (in == nullptr) {
    if (in_len != 0 || in_off != 0)
      return r;
  } else if (in->elem_size == 1 && in_off >= 0 && in_len >= 0 &&
             in_off <= in->length - in_len) {
    in_ptr = in->data() + static_cast<size_t>(in_off);
  } else if (!ReadByteArray(in, in_off, in_len, &inbuf)) {
    return r;
  } else {
    in_ptr = inbuf.empty() ? nullptr : inbuf.data();
  }
  std::vector<uint8_t> outbuf;
  uint8_t* out_ptr = nullptr;
  if (out->elem_size == 1 && out_off >= 0 && out_len >= 0 &&
      out_off <= out->length - out_len) {
    out_ptr = out->data() + static_cast<size_t>(out_off);
  } else if (out_len > 0) {
    outbuf.resize(static_cast<size_t>(out_len));
    out_ptr = outbuf.data();
  }
  h->zs.next_in = const_cast<uint8_t*>(in_ptr);
  h->zs.avail_in = static_cast<uInt>(in_len);
  h->zs.next_out = out_ptr;
  h->zs.avail_out = static_cast<uInt>(out_len);
  int rc = inflate(&h->zs, Z_SYNC_FLUSH);
  int made = out_len - static_cast<int>(h->zs.avail_out);
  h->remaining = static_cast<int>(h->zs.avail_in);
  if (made > 0 && out_ptr != out->data() + out_off) {
    WriteByteArray(outbuf.data(), out, out_off, made);
  }
  if (rc == Z_STREAM_END) {
    h->finished = true;
    r.i = made;
    return r;
  }
  if (rc == Z_NEED_DICT) {
    h->needs_dict = true;
    r.i = made;
    return r;
  }
  if (rc == Z_OK || rc == Z_BUF_ERROR) {
    r.i = made;
    return r;
  }
  r.i = rc; // 负值 → guest Inflater 抛 DataFormatException
  return r;
}

Value InflaterSetDictionary(VMState &state, VObject *self, const Value *args,
                            size_t n, bool *ok) {
  (void)state;
  (void)self;
  (void)n;
  *ok = true;
  if (n < 4)
    return Value{};
  InflaterHandle *h = AsInflater(args[0].l);
  VArray *dict = static_cast<VArray *>(args[1].ref);
  std::vector<uint8_t> bytes;
  if (h == nullptr || !h->inited ||
      !ReadByteArray(dict, args[2].i, args[3].i, &bytes)) {
    return Value{};
  }
  if (!bytes.empty()) {
    inflateSetDictionary(&h->zs, bytes.data(), static_cast<uInt>(bytes.size()));
  }
  return Value{};
}

Value InflaterRemaining(VMState &state, VObject *self, const Value *args,
                        size_t n, bool *ok) {
  (void)state;
  (void)self;
  (void)n;
  *ok = true;
  Value r{};
  InflaterHandle *h = n >= 1 ? AsInflater(args[0].l) : nullptr;
  r.i = h != nullptr ? h->remaining : 0;
  return r;
}

Value InflaterNeedsDictionary(VMState &state, VObject *self, const Value *args,
                              size_t n, bool *ok) {
  (void)state;
  (void)self;
  (void)n;
  *ok = true;
  Value r{};
  InflaterHandle *h = n >= 1 ? AsInflater(args[0].l) : nullptr;
  r.i = h != nullptr && h->needs_dict ? 1 : 0;
  return r;
}

Value InflaterFinished(VMState &state, VObject *self, const Value *args,
                       size_t n, bool *ok) {
  (void)state;
  (void)self;
  (void)n;
  *ok = true;
  Value r{};
  InflaterHandle *h = n >= 1 ? AsInflater(args[0].l) : nullptr;
  r.i = h != nullptr && h->finished ? 1 : 0;
  return r;
}

Value InflaterAdler(VMState &state, VObject *self, const Value *args, size_t n,
                    bool *ok) {
  (void)state;
  (void)self;
  (void)n;
  *ok = true;
  Value r{};
  InflaterHandle *h = n >= 1 ? AsInflater(args[0].l) : nullptr;
  r.i = h != nullptr ? static_cast<int32_t>(h->zs.adler) : 0;
  return r;
}

Value InflaterReset(VMState &state, VObject *self, const Value *args, size_t n,
                    bool *ok) {
  (void)state;
  (void)self;
  (void)n;
  *ok = true;
  InflaterHandle *h = n >= 1 ? AsInflater(args[0].l) : nullptr;
  if (h != nullptr && h->inited) {
    inflateReset(&h->zs);
    h->finished = false;
    h->needs_dict = false;
    h->remaining = 0;
  }
  return Value{};
}

Value InflaterEnd(VMState &state, VObject *self, const Value *args, size_t n,
                  bool *ok) {
  (void)state;
  (void)self;
  (void)n;
  *ok = true;
  InflaterHandle *h = n >= 1 ? AsInflater(args[0].l) : nullptr;
  if (h != nullptr) {
    if (h->inited)
      inflateEnd(&h->zs);
    delete h;
  }
  return Value{};
}


// ---- java.util.zip.Deflater native 面（zlib 直通；HTTP 请求体压缩）----
namespace {

struct DeflaterHandle {
  z_stream zs;
  bool inited = false;
  bool finished = false;
  int remaining = 0;
};

DeflaterHandle *AsDeflater(int64_t h) {
  return reinterpret_cast<DeflaterHandle *>(static_cast<intptr_t>(h));
}

} // namespace

Value DeflaterInit(VMState &state, VObject *self, const Value *args, size_t n,
                   bool *ok) {
  (void)state;
  (void)self;
  *ok = true;
  int level = n >= 1 ? args[0].i : -1;
  int strategy = n >= 2 ? args[1].i : 0;
  bool nowrap = n >= 3 && args[2].i != 0;
  if (level < -1 || level > 9) level = -1;
  if (strategy < 0 || strategy > 2) strategy = 0;
  auto *h = new (std::nothrow) DeflaterHandle();
  if (h == nullptr) return Value{};
  std::memset(&h->zs, 0, sizeof(h->zs));
  if (deflateInit2(&h->zs, level, Z_DEFLATED, nowrap ? -MAX_WBITS : MAX_WBITS, 8,
                   strategy) != Z_OK) {
    delete h;
    return Value{};
  }
  h->inited = true;
  Value r{};
  r.l = static_cast<int64_t>(reinterpret_cast<intptr_t>(h));
  return r;
}

Value DeflaterDeflate(VMState &state, VObject *self, const Value *args,
                      size_t n, bool *ok) {
  (void)state;
  (void)self;
  *ok = true;
  Value r{};
  r.i = -1;
  if (n < 9) return r;
  DeflaterHandle *h = AsDeflater(args[0].l);
  VArray *in = static_cast<VArray *>(args[1].ref);
  int32_t in_off = args[2].i;
  int32_t in_len = args[3].i;
  VArray *out = static_cast<VArray *>(args[4].ref);
  int32_t out_off = args[5].i;
  int32_t out_len = args[6].i;
  int flush = args[7].i;
  int params = args[8].i;
  if (h == nullptr || !h->inited || out == nullptr) return r;
  std::vector<uint8_t> inbuf;
  const uint8_t* in_ptr = nullptr;
  if (in == nullptr) {
    if (in_len != 0 || in_off != 0) return r;
  } else if (in->elem_size == 1 && in_off >= 0 && in_len >= 0 &&
             in_off <= in->length - in_len) {
    in_ptr = in->data() + static_cast<size_t>(in_off);
  } else if (!ReadByteArray(in, in_off, in_len, &inbuf)) {
    return r;
  } else {
    in_ptr = inbuf.empty() ? nullptr : inbuf.data();
  }
  if (params != 0) {
    int strategy = (params >> 1) & 3;
    int level = params >> 3;
    deflateParams(&h->zs, level, strategy);
  }
  std::vector<uint8_t> outbuf;
  uint8_t* out_ptr = nullptr;
  if (out->elem_size == 1 && out_off >= 0 && out_len >= 0 &&
      out_off <= out->length - out_len) {
    out_ptr = out->data() + static_cast<size_t>(out_off);
  } else if (out_len > 0) {
    outbuf.resize(static_cast<size_t>(out_len));
    out_ptr = outbuf.data();
  }
  h->zs.next_in = const_cast<uint8_t*>(in_ptr);
  h->zs.avail_in = static_cast<uInt>(in_len);
  h->zs.next_out = out_ptr;
  h->zs.avail_out = static_cast<uInt>(out_len);
  int rc = deflate(&h->zs, flush);
  int made = out_len - static_cast<int>(h->zs.avail_out);
  h->remaining = static_cast<int>(h->zs.avail_in);
  if (made > 0 && out_ptr != out->data() + out_off) {
    WriteByteArray(outbuf.data(), out, out_off, made);
  }
  if (rc == Z_STREAM_END) {
    h->finished = true;
    r.i = made;
    return r;
  }
  if (rc == Z_OK || rc == Z_BUF_ERROR) {
    r.i = made;
    return r;
  }
  r.i = rc; // negative -> guest Deflater throws IllegalStateException
  return r;
}

Value DeflaterSetDictionary(VMState &state, VObject *self, const Value *args,
                            size_t n, bool *ok) {
  (void)state;
  (void)self;
  (void)n;
  *ok = true;
  if (n < 4) return Value{};
  DeflaterHandle *h = AsDeflater(args[0].l);
  VArray *dict = static_cast<VArray *>(args[1].ref);
  std::vector<uint8_t> bytes;
  if (h == nullptr || !h->inited ||
      !ReadByteArray(dict, args[2].i, args[3].i, &bytes)) {
    return Value{};
  }
  if (!bytes.empty()) {
    deflateSetDictionary(&h->zs, bytes.data(), static_cast<uInt>(bytes.size()));
  }
  return Value{};
}

Value DeflaterRemaining(VMState &state, VObject *self, const Value *args,
                        size_t n, bool *ok) {
  (void)state;
  (void)self;
  (void)n;
  *ok = true;
  Value r{};
  DeflaterHandle *h = n >= 1 ? AsDeflater(args[0].l) : nullptr;
  r.i = h != nullptr ? h->remaining : 0;
  return r;
}

Value DeflaterFinished(VMState &state, VObject *self, const Value *args,
                       size_t n, bool *ok) {
  (void)state;
  (void)self;
  (void)n;
  *ok = true;
  Value r{};
  DeflaterHandle *h = n >= 1 ? AsDeflater(args[0].l) : nullptr;
  r.i = h != nullptr && h->finished ? 1 : 0;
  return r;
}

Value DeflaterAdler(VMState &state, VObject *self, const Value *args, size_t n,
                    bool *ok) {
  (void)state;
  (void)self;
  (void)n;
  *ok = true;
  Value r{};
  DeflaterHandle *h = n >= 1 ? AsDeflater(args[0].l) : nullptr;
  r.i = h != nullptr ? static_cast<int32_t>(h->zs.adler) : 0;
  return r;
}

Value DeflaterReset(VMState &state, VObject *self, const Value *args, size_t n,
                    bool *ok) {
  (void)state;
  (void)self;
  (void)n;
  *ok = true;
  DeflaterHandle *h = n >= 1 ? AsDeflater(args[0].l) : nullptr;
  if (h != nullptr && h->inited) {
    deflateReset(&h->zs);
    h->finished = false;
    h->remaining = 0;
  }
  return Value{};
}

Value DeflaterEnd(VMState &state, VObject *self, const Value *args, size_t n,
                  bool *ok) {
  (void)state;
  (void)self;
  (void)n;
  *ok = true;
  DeflaterHandle *h = n >= 1 ? AsDeflater(args[0].l) : nullptr;
  if (h != nullptr) {
    if (h->inited) deflateEnd(&h->zs);
    delete h;
  }
  return Value{};
}

} // namespace nestvm::runtime
