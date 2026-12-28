
// UI 桥接协议实现（P1）：序列化/revision 管理/guest View 树快照导出 +
// 缝A draw 命令流收集。docs 09 章 18.3 桥轨形制。
// 通用 framework 桥接形态：HostHandle/PropValue 泛型（View 只是 kind=kView
// 第一类，后续 Context 服务/Window/资源复用同骨架）。
#include "bridge/ui_bridge_protocol.h"
#include "bridge/draw_image_registry.h"

#include "bridge/scene_protocol.h"
#include "common/text_utf.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <functional>
#include <memory>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>



#if defined(__ANDROID__)
#include <android/log.h>
#include <sys/system_properties.h>
#endif

namespace nestvm::bridge {

namespace {
struct ViewNodePool {
  std::vector<ViewNode> nodes;
};
thread_local ViewNodePool g_view_node_pool;
constexpr size_t kViewNodePoolMax = 2048;
}  // namespace

namespace {
void RecycleSnapshotNodes(std::vector<ViewNode>& nodes) {
  if (nodes.empty()) return;
  ViewNodePool& pool = g_view_node_pool;
  for (ViewNode& node : nodes) {
    if (pool.nodes.size() >= kViewNodePoolMax) break;
    node.class_name.clear();
    node.props.clear();
    node.children.clear();
    node.handle = HostHandle{};
    node.node_generation = 1;
    node.guest_view_id = -1;
    node.parent_id = kNoObject;
    node.child_index = 0;
    pool.nodes.push_back(std::move(node));
  }
  nodes.clear();
}
}  // namespace

ViewSnapshot::~ViewSnapshot() { RecycleSnapshotNodes(nodes_); }

ViewSnapshot& ViewSnapshot::operator=(ViewSnapshot&& other) noexcept {
  if (this == &other) return *this;
  // move-assign std::vector 会直接析构旧元素并释放 props，绕过快照析构池；
  // 先显式回收旧节点（保留 vector 容量），否则每帧 last_snap 仍全量 churn。
  RecycleSnapshotNodes(nodes_);
  process_id_ = other.process_id_;
  snapshot_id_ = other.snapshot_id_;
  frame_token_ = other.frame_token_;
  captured_at_nanos_ = other.captured_at_nanos_;
  revision_ = other.revision_;
  nodes_ = std::move(other.nodes_);
  windows_ = std::move(other.windows_);
  damage_ = std::move(other.damage_);
  return *this;
}

ViewNode AcquirePooledViewNode() {
  ViewNodePool& pool = g_view_node_pool;
  if (pool.nodes.empty()) return ViewNode{};
  ViewNode node = std::move(pool.nodes.back());
  pool.nodes.pop_back();
  node.class_name.clear();
  node.props.clear();
  node.children.clear();
  node.handle = HostHandle{};
  node.node_generation = 1;
  node.guest_view_id = -1;
  node.parent_id = kNoObject;
  node.child_index = 0;
  return node;
}

namespace {
using nestvm::common::Utf16ToUtf8;
using nestvm::common::Utf8ToUtf16;

// ---- 线格式读写（小端）----

void PutU8(std::vector<uint8_t>& b, uint8_t v) { b.push_back(v); }
void PutU16(std::vector<uint8_t>& b, uint16_t v) {
  b.push_back(static_cast<uint8_t>(v));
  b.push_back(static_cast<uint8_t>(v >> 8));
}
void PutU32(std::vector<uint8_t>& b, uint32_t v) {
  for (int i = 0; i < 4; i++) b.push_back(static_cast<uint8_t>(v >> (8 * i)));
}
void PutI32(std::vector<uint8_t>& b, int32_t v) { PutU32(b, static_cast<uint32_t>(v)); }
void PutF32(std::vector<uint8_t>& b, float v) {
  uint32_t u = 0;
  std::memcpy(&u, &v, sizeof(u));
  PutU32(b, u);
}
// 字符串线形：u16 字节长 + UTF-16LE（与 Java UTF_16LE 精确互转）。
void PutStr16(std::vector<uint8_t>& b, const std::u16string& s) {
  PutU16(b, static_cast<uint16_t>(s.size() * 2));
  for (char16_t c : s) PutU16(b, static_cast<uint16_t>(c));
}

struct Reader {
  const uint8_t* p;
  size_t n;
  size_t off = 0;
  bool ok = true;
  bool Need(size_t k) {
    if (off + k > n) {
      ok = false;
      return false;
    }
    return true;
  }
  uint8_t U8() {
    if (!Need(1)) return 0;
    return p[off++];
  }
  uint16_t U16() {
    if (!Need(2)) return 0;
    uint16_t v = static_cast<uint16_t>(p[off] | (p[off + 1] << 8));
    off += 2;
    return v;
  }
  uint32_t U32() {
    if (!Need(4)) return 0;
    uint32_t v = static_cast<uint32_t>(p[off]) | (static_cast<uint32_t>(p[off + 1]) << 8) |
                 (static_cast<uint32_t>(p[off + 2]) << 16) |
                 (static_cast<uint32_t>(p[off + 3]) << 24);
    off += 4;
    return v;
  }
  int32_t I32() { return static_cast<int32_t>(U32()); }
  float F32() {
    uint32_t u = U32();
    float f = 0;
    std::memcpy(&f, &u, sizeof(f));
    return f;
  }
  std::u16string Str16() {
    uint16_t bytes = U16();
    std::u16string s;
    if (!Need(bytes)) return s;
    s.reserve(bytes / 2);
    for (uint16_t i = 0; i + 1 < bytes; i += 2) {
      s.push_back(static_cast<char16_t>(p[off + i] | (p[off + i + 1] << 8)));
    }
    off += bytes;
    return s;
  }
};

std::string Str16ToUtf8(Reader& r) {
  std::u16string s = r.Str16();
  return Utf16ToUtf8(reinterpret_cast<const uint16_t*>(s.data()),
                     static_cast<int32_t>(s.size()));
}

void PutProp(std::vector<uint8_t>& b, const Prop& pr) {
  PutU16(b, pr.key);
  PutU8(b, static_cast<uint8_t>(pr.value.type));
  PutU8(b, 0);
  switch (pr.value.type) {
    case PropType::kInt:
    case PropType::kBool:
      PutI32(b, pr.value.i);
      break;
    case PropType::kFloat:
      PutF32(b, pr.value.f);
      break;
    case PropType::kString:
      PutStr16(b, Utf8ToUtf16(pr.value.s));
      break;
    case PropType::kRect:
      for (int i = 0; i < 4; i++) PutI32(b, pr.value.rect[i]);
      break;
    case PropType::kPoint:
      PutI32(b, pr.value.rect[0]);
      PutI32(b, pr.value.rect[1]);
      break;
    case PropType::kHandle:
      PutU32(b, pr.value.handle.object_id);
      PutU8(b, static_cast<uint8_t>(pr.value.handle.kind));
      PutU8(b, 0);
      PutU16(b, 0);
      break;
    case PropType::kBytes: {
      const size_t bytes_size = pr.value.bytes ? pr.value.bytes->size() : 0;
      PutU32(b, static_cast<uint32_t>(bytes_size));
      if (bytes_size > 0) {
        b.insert(b.end(), pr.value.bytes->begin(), pr.value.bytes->end());
      }
      break;
    }
  }
}

Prop GetProp(Reader& r) {
  Prop pr;
  pr.key = r.U16();
  pr.value.type = static_cast<PropType>(r.U8());
  r.U8();
  switch (pr.value.type) {
    case PropType::kInt:
    case PropType::kBool:
      pr.value.i = r.I32();
      break;
    case PropType::kFloat:
      pr.value.f = r.F32();
      break;
    case PropType::kString:
      pr.value.s = Str16ToUtf8(r);
      break;
    case PropType::kRect:
      for (int i = 0; i < 4; i++) pr.value.rect[i] = r.I32();
      break;
    case PropType::kPoint:
      pr.value.rect[0] = r.I32();
      pr.value.rect[1] = r.I32();
      break;
    case PropType::kHandle:
      pr.value.handle.object_id = r.U32();
      pr.value.handle.kind = static_cast<HostObjectKind>(r.U8());
      r.U8();
      r.U16();
      break;
    case PropType::kBytes: {
      uint32_t len = r.U32();
      if (!r.Need(static_cast<size_t>(len))) {
        r.ok = false;
        break;
      }
      auto parsed = std::make_shared<std::vector<uint8_t>>();
      parsed->assign(r.p + r.off, r.p + r.off + len);
      pr.value.bytes = std::move(parsed);
      r.off += len;
      break;
    }
    default:
      r.ok = false;
      break;
  }
  return pr;
}

void PutNodeFull(std::vector<uint8_t>& b, const ViewNode& nd) {
  PutU32(b, nd.handle.object_id);
  PutU8(b, static_cast<uint8_t>(nd.handle.kind));
  PutU8(b, 0);
  PutU16(b, 0);
  PutU32(b, nd.parent_id);
  PutU32(b, nd.child_index);
  PutI32(b, nd.guest_view_id);
  PutStr16(b, Utf8ToUtf16(nd.class_name));
  PutU16(b, static_cast<uint16_t>(nd.props.size()));
  for (const Prop& pr : nd.props) PutProp(b, pr);
}

ViewNode GetNodeFull(Reader& r) {
  ViewNode nd;
  nd.handle.object_id = r.U32();
  nd.handle.kind = static_cast<HostObjectKind>(r.U8());
  r.U8();
  r.U16();
  nd.parent_id = r.U32();
  nd.child_index = r.U32();
  nd.guest_view_id = r.I32();
  nd.class_name = Str16ToUtf8(r);
  uint16_t props = r.U16();
  nd.props.reserve(props);
  for (uint16_t i = 0; i < props && r.ok; i++) nd.props.push_back(GetProp(r));
  return nd;
}

void PutU32ArrayRaw(std::vector<uint8_t>& b, const uint32_t* data, size_t count) {
  if (count == 0 || data == nullptr) return;
  const uint8_t* bytes = reinterpret_cast<const uint8_t*>(data);
  b.insert(b.end(), bytes, bytes + count * sizeof(uint32_t));
}

namespace {
uint64_t DrawImagePayloadHash(const std::vector<uint8_t>& bytes) {
  const uint8_t* p = bytes.data();
  const size_t n = bytes.size();
  uint64_t h = 0x9e3779b97f4a7c15ull ^ (static_cast<uint64_t>(n) * 0xff51afd7ed558ccdull);
  size_t i = 0;
  while (i + 8 <= n) {
    uint64_t w = 0;
    std::memcpy(&w, p + i, 8);
    h ^= w;
    h *= 0xff51afd7ed558ccdull;
    h = (h << 31) | (h >> 33);
    i += 8;
  }
  if (i < n) {
    uint64_t tail = 0;
    std::memcpy(&tail, p + i, n - i);
    h ^= tail;
    h *= 0xc4ceb9fe1a85ec53ull;
  }
  h ^= h >> 33;
  h *= 0xff51afd7ed558ccdull;
  h ^= h >> 29;
  return h;
}
struct DrawImageEntry {
  std::weak_ptr<const nestvm::render::BitmapPayload> pixels;
  const void* pixels_key = nullptr;
  uint32_t token = 0;
  DrawImagePayload payload;
  std::weak_ptr<const std::vector<uint8_t>> owner;
};
std::mutex g_draw_image_mu;
std::unordered_map<const void*, DrawImageEntry> g_draw_images_by_pixels;
std::unordered_map<uint32_t, DrawImageEntry> g_draw_images_by_token;
uint32_t g_next_draw_image_token = 1;

void PruneDrawImagesLocked() {
  for (auto it = g_draw_images_by_token.begin(); it != g_draw_images_by_token.end();) {
    if (it->second.pixels.expired() && it->second.owner.expired()) {
      g_draw_images_by_pixels.erase(it->second.pixels_key);
      it = g_draw_images_by_token.erase(it);
    } else {
      ++it;
    }
  }
}
}  // namespace
}  // namespace

uint32_t RegisterDrawImage(
    const std::shared_ptr<const nestvm::render::BitmapPayload>& pixels,
    int32_t width, int32_t height) {
  if (!pixels || pixels->bytes == nullptr || width <= 0 || height <= 0) return 0;
  if (pixels->width != width || pixels->height != height) return 0;
  const uint64_t count = static_cast<uint64_t>(width) * static_cast<uint64_t>(height);
  if (count > (16ull << 20) ||
      pixels->bytes->size() != 8 + static_cast<size_t>(count) * sizeof(uint32_t)) {
    return 0;
  }
  std::lock_guard<std::mutex> lock(g_draw_image_mu);
  auto existing = g_draw_images_by_pixels.find(pixels.get());
  if (existing != g_draw_images_by_pixels.end()) {
    auto owner = existing->second.pixels.lock();
    if (owner && owner.get() == pixels.get()) {
      return existing->second.token;
    }
  }
  // 载荷字节已经是 [w][h][ARGB] 布局：直接与 ViewSnapshot imagePixels
  // 共用同一只读缓冲，不再为 draw token 再拷一份像素。
  DrawImagePayload info;
  info.hash = DrawImagePayloadHash(*pixels->bytes);
  info.bytes = pixels->bytes;
  const uint32_t token = g_next_draw_image_token++;
  DrawImageEntry entry;
  entry.pixels = pixels;
  entry.pixels_key = pixels.get();
  entry.token = token;
  entry.payload = std::move(info);
  g_draw_images_by_pixels[pixels.get()] = entry;
  g_draw_images_by_token[token] = std::move(entry);
  return token;
}

uint32_t RegisterDrawImageRaw(const uint32_t* pixels, int32_t width, int32_t height) {
  if (pixels == nullptr || width <= 0 || height <= 0) return 0;
  const size_t count = static_cast<size_t>(width) * static_cast<size_t>(height);
  if (count == 0 || count > (16u << 20)) return 0;
  auto bytes = std::make_shared<std::vector<uint8_t>>(8 + count * sizeof(uint32_t));
  std::memcpy(bytes->data(), &width, sizeof(width));
  std::memcpy(bytes->data() + 4, &height, sizeof(height));
  std::memcpy(bytes->data() + 8, pixels, count * sizeof(uint32_t));
  auto payload = std::make_shared<nestvm::render::BitmapPayload>();
  payload->bytes = std::move(bytes);
  payload->width = width;
  payload->height = height;
  return RegisterDrawImage(payload, width, height);
}

DrawImagePayload LookupDrawImagePayload(uint32_t token) {
  if (token == 0) return {};
  std::lock_guard<std::mutex> lock(g_draw_image_mu);
  auto it = g_draw_images_by_token.find(token);
  if (it == g_draw_images_by_token.end()) return {};
  return it->second.payload;
}

void BindDrawImageTokenOwner(
    uint32_t token, const std::shared_ptr<const std::vector<uint8_t>>& owner) {
  if (token == 0 || !owner) return;
  std::lock_guard<std::mutex> lock(g_draw_image_mu);
  auto it = g_draw_images_by_token.find(token);
  if (it != g_draw_images_by_token.end()) it->second.owner = owner;
  auto by_pixels = g_draw_images_by_pixels.find(
      it != g_draw_images_by_token.end() ? it->second.pixels_key : nullptr);
  if (by_pixels != g_draw_images_by_pixels.end()) {
    auto token_it = g_draw_images_by_token.find(token);
    if (token_it != g_draw_images_by_token.end()) {
      by_pixels->second.owner = token_it->second.owner;
    }
  }
}

void PruneExpiredDrawImages() {
  std::lock_guard<std::mutex> lock(g_draw_image_mu);
  PruneDrawImagesLocked();
}

void ResetDrawImageRegistryForTests() {
  std::lock_guard<std::mutex> lock(g_draw_image_mu);
  g_draw_images_by_pixels.clear();
  g_draw_images_by_token.clear();
  g_next_draw_image_token = 1;
}

namespace {

void PutDrawCmd(std::vector<uint8_t>& b, const DrawCommand& c) {
  uint8_t wire_op = static_cast<uint8_t>(c.op);
  uint32_t image_token = 0;
  if ((c.op == DrawOp::kDrawBitmap || c.op == DrawOp::kDrawPathShader) &&
      c.image_bits != nullptr) {
    const int32_t bitmap_w =
        c.op == DrawOp::kDrawPathShader ? static_cast<int32_t>(c.f[0] + 0.5f)
                                        : c.i[0];
    const int32_t bitmap_h =
        c.op == DrawOp::kDrawPathShader ? static_cast<int32_t>(c.f[1] + 0.5f)
                                        : c.i[1];
    image_token = RegisterDrawImage(c.image_bits, bitmap_w, bitmap_h);
    if (image_token != 0 && c.op == DrawOp::kDrawBitmap) {
      wire_op = static_cast<uint8_t>(DrawOp::kDrawImageResource);
    }
  }
  PutU8(b, wire_op);
  PutU8(b, 0);
  PutU16(b, 0);
  for (int i = 0; i < 4; i++) PutF32(b, c.f[i]);
  for (int i = 0; i < 8; i++) {
    if (i == 6 && image_token != 0) {
      PutI32(b, static_cast<int32_t>(image_token));
    } else {
      PutI32(b, c.i[i]);
    }
  }
  PutU32(b, c.color);
  if (c.op == DrawOp::kDrawText) {
    PutStr16(b, c.text);
  } else if (wire_op == static_cast<uint8_t>(DrawOp::kDrawImageResource)) {
    PutU32(b, 0);
  } else if (c.op == DrawOp::kDrawBitmap) {
    if (c.image_bits != nullptr) {
      const uint32_t count = static_cast<uint32_t>(c.image_bits->pixel_count());
      PutU32(b, count);
      PutU32ArrayRaw(b, c.image_bits->pixels(), count);
    } else {
      PutU32(b, static_cast<uint32_t>(c.bits.size()));
      PutU32ArrayRaw(b, c.bits.data(), c.bits.size());
    }
  } else if (c.op == DrawOp::kClipPath || c.op == DrawOp::kFillRectGradient ||
             c.op == DrawOp::kDrawPath ||
             c.op == DrawOp::kDrawPathShader) {
    PutU32(b, static_cast<uint32_t>(c.bits.size()));
    PutU32ArrayRaw(b, c.bits.data(), c.bits.size());
  } else {
    PutU32(b, 0);
  }
}

struct DrawStreamCacheEntry {
  std::vector<DrawCommand> commands;
  std::shared_ptr<const std::vector<uint8_t>> encoded;
};
bool DrawCmdsSame(const DrawCommand& a, const DrawCommand& b) {
  if (a.op != b.op || a.color != b.color || a.text != b.text) return false;
  for (int i = 0; i < 4; ++i) {
    if (a.f[i] != b.f[i]) return false;
  }
  for (int i = 0; i < 8; ++i) {
    if (a.i[i] != b.i[i]) return false;
  }
  if (a.render_node != b.render_node) return false;
  if (a.image_bits != nullptr || b.image_bits != nullptr) {
    if (a.image_bits == b.image_bits) return true;
    if (a.image_bits == nullptr || b.image_bits == nullptr) {
      const nestvm::render::BitmapPayload& payload =
          a.image_bits != nullptr ? *a.image_bits : *b.image_bits;
      const std::vector<uint32_t>& bits =
          a.image_bits != nullptr ? b.bits : a.bits;
      return payload.pixel_count() == bits.size() &&
             (bits.empty() ||
              std::memcmp(payload.pixels(), bits.data(),
                          bits.size() * sizeof(uint32_t)) == 0);
    }
    const nestvm::render::BitmapPayload& x = *a.image_bits;
    const nestvm::render::BitmapPayload& y = *b.image_bits;
    if (x.width != y.width || x.height != y.height ||
        x.pixel_count() != y.pixel_count()) {
      return false;
    }
    return x.pixel_count() == 0 ||
           std::memcmp(x.pixels(), y.pixels(),
                       x.pixel_count() * sizeof(uint32_t)) == 0;
  }
  return a.bits == b.bits;
}
bool DrawCmdListsSame(const std::vector<DrawCommand>& a,
                      const std::vector<DrawCommand>& b) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); ++i) {
    if (!DrawCmdsSame(a[i], b[i])) return false;
  }
  return true;
}
std::mutex g_draw_stream_cache_mu;
std::unordered_map<const void*, DrawStreamCacheEntry> g_draw_stream_cache;

// 把 views 的 display list 编码为宿主协议字节流；命令未变时复用上一帧编码缓冲。
std::shared_ptr<const std::vector<uint8_t>> EncodeDrawStreamCachedImpl(
    const void* view, const std::vector<DrawCommand>& commands, bool overlay) {
  (void)overlay;
  std::lock_guard<std::mutex> lock(g_draw_stream_cache_mu);
  auto it = g_draw_stream_cache.find(view);
  if (it != g_draw_stream_cache.end() && it->second.encoded != nullptr) {
    if (DrawCmdListsSame(it->second.commands, commands)) {
      return it->second.encoded;
    }
  }
  size_t estimate = 0;
  for (const DrawCommand& c : commands) {
    estimate += 60 + c.text.size() * 2;
    if (c.op == DrawOp::kDrawText) {
      estimate += 2;
    } else if (c.image_bits != nullptr) {
      // 位图命令在 PutDrawCmd 里通常会转成 kDrawImageResource（只写 4 字节
      // token），绝不按像素大小 reserve：否则每帧给编码缓冲白留数 MB。
      estimate += 64;
    } else {
      estimate += c.bits.size() * 4;
    }
  }
  auto mutable_encoded = std::make_shared<std::vector<uint8_t>>();
  mutable_encoded->reserve(estimate);
  for (const DrawCommand& command : commands) PutDrawCmd(*mutable_encoded, command);
  std::shared_ptr<const std::vector<uint8_t>> encoded = std::move(mutable_encoded);
  if (g_draw_stream_cache.size() > 512) g_draw_stream_cache.clear();
  g_draw_stream_cache[view] = DrawStreamCacheEntry{commands, encoded};
  return encoded;
}

DrawCommand GetDrawCmd(Reader& r) {
  DrawCommand c;
  c.op = static_cast<DrawOp>(r.U8());
  r.U8();
  r.U16();
  for (int i = 0; i < 4; i++) c.f[i] = r.F32();
  for (int i = 0; i < 8; i++) c.i[i] = r.I32();
  c.color = r.U32();
  if (c.op == DrawOp::kDrawText) {
    c.text = r.Str16();
  } else if (c.op == DrawOp::kDrawBitmap || c.op == DrawOp::kClipPath ||
             c.op == DrawOp::kFillRectGradient || c.op == DrawOp::kDrawPath ||
             c.op == DrawOp::kDrawPathShader) {
    uint32_t bits_len = r.U32();
    if (!r.Need(static_cast<size_t>(bits_len) * 4)) {
      r.ok = false;
      return c;
    }
    c.bits.resize(bits_len);
    for (uint32_t i = 0; i < bits_len; i++) c.bits[i] = r.U32();
  } else {
    r.U32();
  }
  return c;
}

constexpr uint32_t kMagic = 0x52424955u;  // "UIBR" 小端
constexpr uint16_t kVersion = 1;
constexpr uint8_t kKindFull = 1;
constexpr uint8_t kKindPatch = 2;

std::vector<uint8_t> MakeEnvelope(uint8_t kind, uint32_t revision,
                                  const std::vector<uint8_t>& snapshot_seg,
                                  const std::vector<uint8_t>& draw_seg) {
  std::vector<uint8_t> b;
  b.reserve(24 + snapshot_seg.size() + draw_seg.size());
  PutU32(b, kMagic);
  PutU16(b, kVersion);
  PutU8(b, kind);
  PutU8(b, 0);
  PutU32(b, revision);
  PutU32(b, static_cast<uint32_t>(snapshot_seg.size()));
  PutU32(b, static_cast<uint32_t>(draw_seg.size()));
  b.insert(b.end(), snapshot_seg.begin(), snapshot_seg.end());
  b.insert(b.end(), draw_seg.begin(), draw_seg.end());
  return b;
}

std::vector<uint8_t> SerializeDraw(const std::vector<DrawCommand>& draw) {
  std::vector<uint8_t> b;
  PutU32(b, static_cast<uint32_t>(draw.size()));
  for (const DrawCommand& c : draw) PutDrawCmd(b, c);
  return b;
}

// ---- 节点属性 diff ----

const Prop* FindProp(const ViewNode& nd, uint16_t key) {
  // props 已按 key 稳定排序（ViewSnapshotBuilder::Build）：二分查找首个匹配。
  size_t lo = 0;
  size_t hi = nd.props.size();
  while (lo < hi) {
    const size_t mid = lo + ((hi - lo) >> 1);
    if (nd.props[mid].key < key) {
      lo = mid + 1;
    } else {
      hi = mid;
    }
  }
  if (lo < nd.props.size() && nd.props[lo].key == key) return &nd.props[lo];
  return nullptr;
}

}  // namespace

// ---- PropValue ----

PropValue PropValue::Int(int32_t v) {
  PropValue p;
  p.type = PropType::kInt;
  p.i = v;
  return p;
}
PropValue PropValue::Float(float v) {
  PropValue p;
  p.type = PropType::kFloat;
  p.f = v;
  return p;
}
PropValue PropValue::Bool(bool v) {
  PropValue p;
  p.type = PropType::kBool;
  p.i = v ? 1 : 0;
  return p;
}
PropValue PropValue::String(std::string v) {
  PropValue p;
  p.type = PropType::kString;
  p.s = std::move(v);
  return p;
}
PropValue PropValue::Rect(int32_t l, int32_t t, int32_t r, int32_t b) {
  PropValue p;
  p.type = PropType::kRect;
  p.rect[0] = l;
  p.rect[1] = t;
  p.rect[2] = r;
  p.rect[3] = b;
  return p;
}
PropValue PropValue::Point(int32_t x, int32_t y) {
  PropValue p;
  p.type = PropType::kPoint;
  p.rect[0] = x;
  p.rect[1] = y;
  return p;
}
PropValue PropValue::Bytes(std::vector<uint8_t> v) {
  PropValue p;
  p.type = PropType::kBytes;
  p.bytes = std::make_shared<const std::vector<uint8_t>>(std::move(v));
  return p;
}

PropValue PropValue::SharedBytes(std::shared_ptr<const std::vector<uint8_t>> v) {
  PropValue p;
  p.type = PropType::kBytes;
  p.bytes = std::move(v);
  return p;
}

bool PropValue::operator==(const PropValue& o) const {
  if (type != o.type) return false;
  switch (type) {
    case PropType::kInt:
    case PropType::kBool:
      return i == o.i;
    case PropType::kFloat:
      return f == o.f;
    case PropType::kString:
      return s == o.s;
    case PropType::kRect:
      return std::memcmp(rect, o.rect, sizeof(rect)) == 0;
    case PropType::kPoint:
      return rect[0] == o.rect[0] && rect[1] == o.rect[1];
    case PropType::kHandle:
      return handle.object_id == o.handle.object_id && handle.kind == o.handle.kind;
    case PropType::kBytes:
      if (bytes == o.bytes) return true;
      if (!bytes || !o.bytes) return false;
      return *bytes == *o.bytes;
  }
  return false;
}

// ---- 序列化 ----


void RebuildChildren(std::vector<ViewNode>& nodes) {
  std::map<uint32_t, size_t> index;
  for (size_t i = 0; i < nodes.size(); i++) {
    index[nodes[i].handle.object_id] = i;
    nodes[i].children.clear();
  }
  for (ViewNode& nd : nodes) {
    auto it = index.find(nd.parent_id);
    if (it != index.end()) nodes[it->second].children.push_back(nd.handle.object_id);
  }
}

std::vector<uint8_t> SerializeFull(const ViewSnapshot& snap,
                                   const std::vector<DrawCommand>& draw) {
  std::vector<uint8_t> seg;
  PutU32(seg, static_cast<uint32_t>(snap.nodes().size()));
  for (const ViewNode& nd : snap.nodes()) PutNodeFull(seg, nd);
  return MakeEnvelope(kKindFull, snap.revision(), seg, SerializeDraw(draw));
}

std::vector<uint8_t> SerializePatch(const ViewPatch& patch,
                                    const std::vector<DrawCommand>& draw) {
  std::vector<uint8_t> seg;
  PutU32(seg, patch.base_revision);
  PutU32(seg, static_cast<uint32_t>(patch.ops.size()));
  for (const NodePatch& op : patch.ops) {
    PutU8(seg, static_cast<uint8_t>(op.op));
    PutU8(seg, 0);
    PutU16(seg, 0);
    PutU32(seg, op.handle.object_id);
    PutU8(seg, static_cast<uint8_t>(op.handle.kind));
    PutU8(seg, 0);
    PutU16(seg, 0);
    PutU32(seg, op.parent_id);
    PutU32(seg, op.child_index);
    PutI32(seg, op.guest_view_id);
    PutStr16(seg, Utf8ToUtf16(op.class_name));
    PutU16(seg, static_cast<uint16_t>(op.props.size()));
    for (const Prop& pr : op.props) PutProp(seg, pr);
  }
  return MakeEnvelope(kKindPatch, patch.revision, seg, SerializeDraw(draw));
}

bool ParseEnvelope(const std::vector<uint8_t>& bytes, ViewSnapshot* full,
                   ViewPatch* patch, std::vector<DrawCommand>* draw,
                   uint32_t* revision, bool* is_patch) {
  Reader r{bytes.data(), bytes.size()};
  if (r.U32() != kMagic) return false;
  if (r.U16() != kVersion) return false;
  uint8_t kind = r.U8();
  r.U8();
  uint32_t rev = r.U32();
  uint32_t snap_bytes = r.U32();
  uint32_t draw_bytes = r.U32();
  if (!r.ok) return false;
  if (r.off + snap_bytes + draw_bytes != bytes.size()) return false;
  if (revision != nullptr) *revision = rev;
  bool is_p = kind == kKindPatch;
  if (is_patch != nullptr) *is_patch = is_p;

  Reader sr{r.p + r.off, snap_bytes};
  if (kind == kKindFull) {
    ViewSnapshotBuilder builder;
    builder.revision = rev;
    uint32_t count = sr.U32();
    if (!sr.ok) return false;
    builder.nodes.reserve(count);
    for (uint32_t i = 0; i < count && sr.ok; i++) builder.nodes.push_back(GetNodeFull(sr));
    if (!sr.ok) return false;
    RebuildChildren(builder.nodes);
    if (full != nullptr) *full = builder.Build();
  } else if (kind == kKindPatch) {
    ViewPatch local;
    ViewPatch* target = patch != nullptr ? patch : &local;
    target->revision = rev;
    target->ops.clear();
    target->base_revision = sr.U32();
    uint32_t count = sr.U32();
    if (!sr.ok) return false;
    for (uint32_t i = 0; i < count && sr.ok; i++) {
      NodePatch op;
      op.op = static_cast<PatchOpKind>(sr.U8());
      sr.U8();
      sr.U16();
      op.handle.object_id = sr.U32();
      op.handle.kind = static_cast<HostObjectKind>(sr.U8());
      sr.U8();
      sr.U16();
      op.parent_id = sr.U32();
      op.child_index = sr.U32();
      op.guest_view_id = sr.I32();
      op.class_name = Str16ToUtf8(sr);
      uint16_t props = sr.U16();
      for (uint16_t k = 0; k < props && sr.ok; k++) op.props.push_back(GetProp(sr));
      if (!sr.ok) return false;
      target->ops.push_back(std::move(op));
    }
    if (!sr.ok) return false;
  } else {
    return false;
  }

  if (draw != nullptr) {
    *draw = ParseDrawSegment(r.p + r.off + snap_bytes, draw_bytes);
    // ParseDrawSegment 遇坏数据返回空——与"0 命令"无法区分，这里再校验一遍。
    Reader dr{r.p + r.off + snap_bytes, draw_bytes};
    uint32_t count = dr.U32();
    for (uint32_t i = 0; i < count && dr.ok; i++) GetDrawCmd(dr);
    if (!dr.ok) return false;
  }
  return true;
}

std::vector<DrawCommand> ParseDrawSegment(const uint8_t* data, uint32_t len) {
  std::vector<DrawCommand> out;
  Reader r{data, len};
  uint32_t count = r.U32();
  if (!r.ok) return out;
  out.reserve(count);
  for (uint32_t i = 0; i < count && r.ok; i++) out.push_back(GetDrawCmd(r));
  if (!r.ok) out.clear();
  return out;
}

bool ApplyPatch(const ViewSnapshot& base, const ViewPatch& patch, ViewSnapshot* out) {
  if (out == nullptr) return false;
  if (patch.base_revision != 0 && patch.base_revision != base.revision()) return false;
  std::map<uint32_t, ViewNode> nodes;
  std::map<uint32_t, size_t> order;  // 保留基线先根序
  size_t seq = 0;
  for (const ViewNode& nd : base.nodes()) {
    nodes[nd.handle.object_id] = nd;
    order[nd.handle.object_id] = seq++;
  }
  for (const NodePatch& op : patch.ops) {
    switch (op.op) {
      case PatchOpKind::kAdd: {
        ViewNode nd;
        nd.handle = op.handle;
        nd.guest_view_id = op.guest_view_id;
        nd.class_name = op.class_name;
        nd.parent_id = op.parent_id;
        nd.child_index = op.child_index;
        nd.props = op.props;
        nodes[nd.handle.object_id] = nd;
        order[nd.handle.object_id] = seq++;
        break;
      }
      case PatchOpKind::kRemove: {
        nodes.erase(op.handle.object_id);
        order.erase(op.handle.object_id);
        break;
      }
      case PatchOpKind::kUpdate: {
        auto it = nodes.find(op.handle.object_id);
        if (it == nodes.end()) return false;
        for (const Prop& pr : op.props) {
          bool replaced = false;
          for (Prop& have : it->second.props) {
            if (have.key == pr.key) {
              have = pr;
              replaced = true;
              break;
            }
          }
          if (!replaced) it->second.props.push_back(pr);
        }
        if (op.guest_view_id != -1) it->second.guest_view_id = op.guest_view_id;
        break;
      }
    }
  }
  // 重建先根展开序（父在子前；同父按 child_index）。
  ViewSnapshotBuilder builder(base);
  builder.revision = patch.revision;
  builder.nodes.clear();
  std::map<uint32_t, std::vector<uint32_t>> kids;
  std::vector<uint32_t> roots;
  for (auto& [id, nd] : nodes) {
    if (nodes.count(nd.parent_id) != 0) {
      kids[nd.parent_id].push_back(id);
    } else {
      roots.push_back(id);
    }
    nd.children.clear();
  }
  for (auto& [pid, list] : kids) {
    std::sort(list.begin(), list.end(), [&](uint32_t a, uint32_t b) {
      if (nodes[a].child_index != nodes[b].child_index) {
        return nodes[a].child_index < nodes[b].child_index;
      }
      return order[a] < order[b];
    });
    nodes[pid].children = list;
  }
  std::function<void(uint32_t)> emit = [&](uint32_t id) {
    builder.nodes.push_back(nodes[id]);
    for (uint32_t c : nodes[id].children) emit(c);
  };
  std::sort(roots.begin(), roots.end(), [&](uint32_t a, uint32_t b) {
    return order[a] < order[b];
  });
  for (uint32_t id : roots) emit(id);
  *out = builder.Build();
  return true;
}

// ---- revision 管理 ----

ViewPatch DiffSnapshots(const ViewSnapshot& base, const ViewSnapshot& next) {
  ViewPatch patch;
  patch.base_revision = base.revision();
  patch.revision = next.revision();
  std::map<uint32_t, const ViewNode*> old_nodes;
  for (const ViewNode& nd : base.nodes()) old_nodes[nd.handle.object_id] = &nd;
  std::map<uint32_t, bool> seen;
  for (const ViewNode& nd : next.nodes()) {
    seen[nd.handle.object_id] = true;
    auto it = old_nodes.find(nd.handle.object_id);
    if (it == old_nodes.end()) {
      NodePatch op;
      op.op = PatchOpKind::kAdd;
      op.handle = nd.handle;
      op.guest_view_id = nd.guest_view_id;
      op.class_name = nd.class_name;
      op.parent_id = nd.parent_id;
      op.child_index = nd.child_index;
      op.props = nd.props;
      patch.ops.push_back(std::move(op));
      continue;
    }
    const ViewNode& old = *it->second;
    // 结构位移（换父）：退化为 Remove + Add（P1 口径）。
    if (old.parent_id != nd.parent_id) {
      NodePatch rm;
      rm.op = PatchOpKind::kRemove;
      rm.handle = nd.handle;
      rm.parent_id = old.parent_id;
      rm.child_index = old.child_index;
      patch.ops.push_back(rm);
      NodePatch op;
      op.op = PatchOpKind::kAdd;
      op.handle = nd.handle;
      op.guest_view_id = nd.guest_view_id;
      op.class_name = nd.class_name;
      op.parent_id = nd.parent_id;
      op.child_index = nd.child_index;
      op.props = nd.props;
      patch.ops.push_back(std::move(op));
      continue;
    }
    NodePatch up;
    up.op = PatchOpKind::kUpdate;
    up.handle = nd.handle;
    for (const Prop& pr : nd.props) {
      const Prop* old_pr = FindProp(old, pr.key);
      if (old_pr == nullptr || !(old_pr->value == pr.value)) up.props.push_back(pr);
    }
    // guest_view_id 变更随 Update 行（-1 = 未变更；ApplyPatch 同口径）。
    if (old.guest_view_id != nd.guest_view_id) {
      up.guest_view_id = nd.guest_view_id;
    }
    if (!up.props.empty() || up.guest_view_id != -1) patch.ops.push_back(std::move(up));
  }
  for (const ViewNode& nd : base.nodes()) {
    if (seen.count(nd.handle.object_id) == 0) {
      NodePatch rm;
      rm.op = PatchOpKind::kRemove;
      rm.handle = nd.handle;
      rm.parent_id = nd.parent_id;
      rm.child_index = nd.child_index;
      patch.ops.push_back(rm);
    }
  }
  return patch;
}

std::vector<uint8_t> ViewTreeMirror::Submit(const ViewSnapshot& next,
                                            const std::vector<DrawCommand>& draw) {
  revision_++;
  ViewSnapshotBuilder builder(next);
  builder.revision = revision_;
  ViewSnapshot snap = builder.Build();
  std::vector<uint8_t> env;
  if (!has_baseline_) {
    has_baseline_ = true;
    last_ = snap;
    return SerializeFull(snap, draw);
  }
  ViewPatch patch = DiffSnapshots(last_, snap);
  if (patch.ops.size() >= snap.nodes().size()) {
    last_ = snap;
    return SerializeFull(snap, draw);
  }
  last_ = snap;
  return SerializePatch(patch, draw);
}

void ViewTreeMirror::Reset() {
  last_ = ViewSnapshot{};
  has_baseline_ = false;
  revision_ = 0;
}

// ---- viewId 映射 ----

std::map<int32_t, uint32_t> BuildViewIdMap(const ViewSnapshot& snap) {
  std::map<int32_t, uint32_t> m;
  for (const ViewNode& nd : snap.nodes()) {
    if (nd.guest_view_id != -1) m.emplace(nd.guest_view_id, nd.handle.object_id);
  }
  return m;
}

const ViewNode* FindByGuestId(const ViewSnapshot& snap, int32_t guest_view_id) {
  for (const ViewNode& nd : snap.nodes()) {
    if (nd.guest_view_id == guest_view_id) return &nd;
  }
  return nullptr;
}

// ---- 全局面 ----

ProtocolDrawSink& GlobalProtocolSink() {
  static thread_local ProtocolDrawSink sink;
  return sink;
}

ViewTreeMirror& GlobalViewTreeMirror() {
  static thread_local ViewTreeMirror mirror;
  return mirror;
}

void ResetUiBridgeProtocol() {
  GlobalProtocolSink().Clear();
  GlobalViewTreeMirror().Reset();
  ResetSceneFrameCache();
}


std::shared_ptr<const std::vector<uint8_t>> EncodeDrawStreamCached(
    const void* view, const std::vector<DrawCommand>& commands, bool overlay) {
  return EncodeDrawStreamCachedImpl(view, commands, overlay);
}

}  // namespace nestvm::bridge
