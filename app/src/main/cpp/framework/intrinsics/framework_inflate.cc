// android.view.LayoutInflater 面（资源布局膨胀）——VM native 缝档。
// Activity.setContentView(int) / Window.setContentView(int) 的落点：
//   resources.arsc 查 layout 文件（apk::ReadResourceFile）
//   -> 编译态 binary XML 事件流（apk::ParseResourceXml）
//   -> guest View 树（内建 widget 类；未知容器/ConstraintLayout 以
//      LinearLayout(vertical) 近似承载，约束属性不解释——桥接出画近似面）
//   -> Activity.mContentView（首帧管线 traversal/present 同径）。
//
// 语义口径（docs 20 章 / §31.7）：字节解析归 session 缝；本 TU 只做
// AXML 事件 -> guest View 属性映射（android:* 常用面）。@string/@color/
// @dimen 经 ResourceSeam.lookup_value 解析（reference 链已由 session 收口）。
// 不解释：style/theme（?attr/...）、drawable 资源、约束/相对布局规则。
#include <chrono>
#include <algorithm>
#include <cmath>
#include "runtime_lib/diag_log.h"
#include "core/exception.h"
#include <cstdio>

#if defined(__ANDROID__)
#include <android/log.h>
#endif
// 每次 inflate 的整树 dump（逐节点 logcat）默认关闭：RecyclerView item 反复
// inflate 时是秒级纯开销；需要复现布局树时以 -DNESTVM_INFLATE_DUMP=1 构建。
#ifndef NESTVM_INFLATE_DUMP
#define NESTVM_INFLATE_DUMP 0
#endif
#include <cstring>
#include <string>
#include <vector>

#include "core/builtins_api/common.h"
#include "core/builtins_api/unsafe.h"
#include "core/class_linker.h"
#include "framework/intrinsics/framework_builtins.h"
#include "hostbridge/display_metrics.h"
#include "framework/intrinsics/framework_api/app.h"
#include "framework/intrinsics/framework_api/view.h"
#include "framework/intrinsics/framework_api/misc.h"
#include "core/interpreter.h"
#include "core/intrinsic.h"
#include "core/vm_types.h"
#include "core/virtual_invoke.h"

namespace nestvm::runtime {
using namespace object_access;
namespace {

constexpr uint8_t kValueReference = 0x01;
constexpr uint8_t kValueAttribute = 0x02;
constexpr uint8_t kValueString = 0x03;
constexpr uint8_t kValueFloat = 0x04;
constexpr uint8_t kValueDimension = 0x05;
constexpr uint8_t kValueFraction = 0x06;
constexpr uint8_t kValueDynamicReference = 0x07;

constexpr int32_t kMatchParent = -1;
constexpr int32_t kWrapContent = -2;

// 常用 framework 属性 id -> 名（编译态 string pool 未留名时的归名面）。
const char* AttrNameById(uint32_t id) {
  switch (id) {
    case 0x01010003: return "name";
    case 0x010100d0: return "id";
    case 0x010100d1: return "tag";
    case 0x010100d4: return "background";
    case 0x010100da: return "focusable";
    case 0x010100db: return "focusableInTouchMode";
    case 0x010100d5: return "padding";
    case 0x010100d6: return "paddingLeft";
    case 0x010103b3: return "paddingLeft";
    case 0x010100d7: return "paddingTop";
    case 0x010100d8: return "paddingRight";
    case 0x010103b4: return "paddingRight";
    case 0x010100d9: return "paddingBottom";
    case 0x010100dc: return "visibility";
    case 0x010100dd: return "fitsSystemWindows";
    case 0x0101031f: return "alpha";
    case 0x010100ea: return "clipChildren";
    case 0x010100eb: return "clipToPadding";
    case 0x010100af: return "gravity";
    case 0x010100c4: return "orientation";
    case 0x01010149: return "stretchColumns";
    case 0x0101014a: return "shrinkColumns";
    case 0x0101014b: return "collapseColumns";
    case 0x010100f2: return "layout";
    case 0x010100f3: return "inflatedId";
    case 0x010100f4: return "layout_width";
    case 0x010100f5: return "layout_height";
    case 0x01010181: return "layout_weight";
    case 0x01010128: return "weightSum";
    case 0x010100f6: return "layout_margin";
    case 0x010100f7: return "layout_marginLeft";
    case 0x010100f8: return "layout_marginTop";
    case 0x010100f9: return "layout_marginRight";
    case 0x010100fa: return "layout_marginBottom";
    case 0x0101053b: return "layout_marginHorizontal";
    case 0x0101053c: return "layout_marginVertical";
    case 0x0101014f: return "text";
    case 0x01010150: return "hint";
    case 0x01010107: return "button";
    case 0x01010095: return "textSize";
    case 0x01010098: return "textColor";
    case 0x0101009a: return "textColorHint";
    case 0x01010097: return "textStyle";
    case 0x01010034: return "textAppearance";
    case 0x010100ab: return "ellipsize";
    case 0x0101033d: return "firstDayOfWeek";
    case 0x0101033e: return "showWeekNumber";
    case 0x01010341: return "shownWeekCount";
    case 0x01010342: return "selectedWeekBackgroundColor";
    case 0x01010343: return "focusedMonthDateColor";
    case 0x01010344: return "unfocusedMonthDateColor";
    case 0x01010347: return "selectedDateVerticalBar";
    case 0x01010348: return "weekDayTextAppearance";
    case 0x01010349: return "dateTextAppearance";
    case 0x01010124: return "textOn";
    case 0x01010125: return "textOff";
    case 0x01010153: return "maxLines";
    case 0x0101013f: return "minWidth";
    case 0x01010140: return "minHeight";
    case 0x01010182: return "layout_toLeftOf";
    case 0x01010183: return "layout_toRightOf";
    case 0x01010184: return "layout_above";
    case 0x01010185: return "layout_below";
    case 0x01010186: return "layout_alignBaseline";
    case 0x01010187: return "layout_alignLeft";
    case 0x01010188: return "layout_alignTop";
    case 0x01010189: return "layout_alignRight";
    case 0x0101018a: return "layout_alignBottom";
    case 0x0101018b: return "layout_alignParentLeft";
    case 0x0101018c: return "layout_alignParentTop";
    case 0x0101018d: return "layout_alignParentRight";
    case 0x0101018e: return "layout_alignParentBottom";
    case 0x0101018f: return "layout_centerInParent";
    case 0x01010190: return "layout_centerHorizontal";
    case 0x010100b3: return "layout_gravity";
    case 0x01010191: return "layout_centerVertical";
    case 0x01010192: return "layout_alignWithParentIfMissing";
    case 0x010103b7: return "layout_toStartOf";
    case 0x010103b8: return "layout_toEndOf";
    case 0x010103b9: return "layout_alignStart";
    case 0x010103ba: return "layout_alignEnd";
    case 0x010103bb: return "layout_alignParentStart";
    case 0x010103bc: return "layout_alignParentEnd";
    case 0x0101015d: return "singleLine";
    case 0x0101015f: return "includeFontPadding";
    case 0x01010217: return "lineSpacingExtra";
    case 0x01010218: return "lineSpacingMultiplier";
    case 0x010104b6: return "letterSpacing";
    case 0x01010533: return "fontWeight";
    case 0x01010585: return "textFontWeight";
    case 0x0101057f: return "lineHeight";
    case 0x01010119: return "src";
    case 0x0101011d: return "scaleType";
    case 0x0101011e: return "adjustViewBounds";
    case 0x0101011f: return "maxWidth";
    case 0x01010120: return "maxHeight";
    case 0x0101038c: return "textAllCaps";
    case 0x010103ac: return "fontFamily";
    case 0x0101046b: return "backgroundTint";
    case 0x01010106: return "checked";
    case 0x01010137: return "progress";
    default: return nullptr;
  }
}

std::string_view AttrName(const apk::XmlResAttr& a) {
  if (!a.name.empty()) return a.name;
  const char* n = AttrNameById(a.res_id);
  return n != nullptr ? std::string_view(n) : std::string_view();
}

std::u16string Utf8ToUtf16(const std::string& s) {
  std::u16string out;
  out.reserve(s.size());
  size_t i = 0;
  while (i < s.size()) {
    uint32_t cp = static_cast<unsigned char>(s[i]);
    if (cp < 0x80) {
      out.push_back(static_cast<char16_t>(cp));
      i += 1;
    } else if ((cp & 0xE0) == 0xC0 && i + 1 < s.size()) {
      cp = ((cp & 0x1F) << 6) | (static_cast<unsigned char>(s[i + 1]) & 0x3F);
      out.push_back(static_cast<char16_t>(cp));
      i += 2;
    } else if ((cp & 0xF0) == 0xE0 && i + 2 < s.size()) {
      cp = ((cp & 0x0F) << 12) | ((static_cast<unsigned char>(s[i + 1]) & 0x3F) << 6) |
           (static_cast<unsigned char>(s[i + 2]) & 0x3F);
      out.push_back(static_cast<char16_t>(cp));
      i += 3;
    } else if ((cp & 0xF8) == 0xF0 && i + 3 < s.size()) {
      cp = ((cp & 0x07) << 18) | ((static_cast<unsigned char>(s[i + 1]) & 0x3F) << 12) |
           ((static_cast<unsigned char>(s[i + 2]) & 0x3F) << 6) |
           (static_cast<unsigned char>(s[i + 3]) & 0x3F);
      cp -= 0x10000;
      out.push_back(static_cast<char16_t>(0xD800 + (cp >> 10)));
      out.push_back(static_cast<char16_t>(0xDC00 + (cp & 0x3FF)));
      i += 4;
    } else {
      i += 1;  // 非法字节跳过（资源串实测无此面）
    }
  }
  return out;
}

// Res_value dimension complex -> px（guest 像素面 1:1；dp/sp 密度近似 1.0，
// 与桥接 540x960 guest 像素窗口径一致）。
float ComplexToFloat(uint32_t data) {
  // AOSP TypedValue.complexToFloat：24 位尾数 × RADIX_MULTS[radix]。
  // 之前忽略 radix（一律 /256），@dimen 引用（0.5dp = 0x40000031，
  // radix=3）被解成 4194304px——tab_divider 等尺寸资源全量放大。
  static constexpr float kRadixMults[4] = {
      1.0f / 256.0f,
      1.0f / (256.0f * 128.0f),
      1.0f / (256.0f * 32768.0f),
      1.0f / (256.0f * 8388608.0f),
  };
  const int32_t mantissa = static_cast<int32_t>(data & 0xFFFFFF00u);
  const int radix = static_cast<int>((data >> 4) & 0x3);
  return static_cast<float>(mantissa) * kRadixMults[radix];
}

float DimensionToPx(uint32_t data) {
  const int unit = static_cast<int>(data & 0xF);
  const float v = ComplexToFloat(data);
  // guest DisplayMetrics 密度跟随宿主 display.*（core/runtime_metrics.h 单一来源；
  // framework_app ResDisplayMetrics 同源），dp/sp 必须折算成 px。
  const float density = GuestDensity();
  const float scaled_density = GuestScaledDensity();
  const float dpi = static_cast<float>(GuestDensityDpi());
  switch (unit) {
    case 1:  // dp
      return v * density;
    case 2:  // sp
      return v * scaled_density;
    case 3:  // pt
      return v * dpi / 72.0f;
    case 4:  // in
      return v * dpi;
    case 5:  // mm
      return v * dpi / 25.4f;
    default:  // px
      return v;
  }
}

bool ParseColorString(const std::string& s, uint32_t* out) {
  if (s.size() < 2 || s[0] != '#') return false;
  uint32_t v = 0;
  for (size_t i = 1; i < s.size(); i++) {
    char c = s[i];
    int d;
    if (c >= '0' && c <= '9') d = c - '0';
    else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
    else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
    else return false;
    v = (v << 4) | static_cast<uint32_t>(d);
  }
  switch (s.size() - 1) {
    case 3: {  // #RGB
      uint32_t r = (v >> 8) & 0xF, g = (v >> 4) & 0xF, b = v & 0xF;
      *out = 0xFF000000u | (r * 0x11 << 16) | (g * 0x11 << 8) | (b * 0x11);
      return true;
    }
    case 4: {  // #ARGB
      uint32_t a = (v >> 12) & 0xF, r = (v >> 8) & 0xF, g = (v >> 4) & 0xF, b = v & 0xF;
      *out = (a * 0x11 << 24) | (r * 0x11 << 16) | (g * 0x11 << 8) | (b * 0x11);
      return true;
    }
    case 6: *out = 0xFF000000u | v; return true;  // #RRGGBB
    case 8: *out = v; return true;                // #AARRGGBB
    default: return false;
  }
}

struct InflateContext {
  VMState& state;
  VObject* activity = nullptr;
  std::string apk_path;
  std::string error;
  // 发起 inflate 的 LayoutInflater（AOSP createView 的 Factory2/Factory 咨询面；
  // app 自定义 Factory 会把 TextView 等标签替换为自家子类（ZHTextView）——
  // 不咨询 = 后面 findViewById 强转 CCE）。
  VObject* inflater = nullptr;
};

int32_t ThemeIdForContext(const InflateContext& ctx) {
  int32_t theme_id = ctx.activity != nullptr ? ContextOwnThemeResId(ctx.activity) : 0;
  if (theme_id == 0) theme_id = GetAppThemeResId();
  return theme_id;
}

const ResourceSeam* Seam() {
  static const ResourceSeam kEmpty{};
  const ResourceSeam* seam = GetResourceSeam();
  return seam != nullptr ? seam : &kEmpty;
}

bool EndsWith(const std::string& s, const char* suffix) {
  size_t n = std::strlen(suffix);
  return s.size() >= n && s.compare(s.size() - n, n, suffix) == 0;
}

// 资源 APK 查找链：AOSP AssetManager 持 base + split 多个 asset path，
// 查资源按 addAssetPath 顺序（base 在前）依次命中。VM 的 LoaderState 把
// base APK 与后续 addDexPath 装入的 split APK 依次记在 resource_zips，
// 因此“主 APK”必须是正序第一个 .apk，而不是最后追加的 split APK。
std::vector<std::string> ResolveApkPaths(ClassLinker* linker, VObject* activity) {
  auto scan = [](classpath::LoaderState* st, std::vector<std::string>* out) {
    if (st == nullptr) return;
    for (const std::string& z : st->resource_zips) {
      if (!EndsWith(z, ".apk")) continue;
      if (std::find(out->begin(), out->end(), z) == out->end()) out->push_back(z);
    }
  };
  std::vector<std::string> out;
  if (activity != nullptr && activity->klass != nullptr && activity->klass->class_loader != nullptr) {
    if (classpath::LoaderState* st = linker->loaders().Lookup(activity->klass->class_loader)) {
      scan(st, &out);
    }
  }
  if (out.empty()) scan(linker->loaders().default_app(), &out);
  return out;
}

std::string ResolveApkPath(ClassLinker* linker, VObject* activity) {
  std::vector<std::string> paths = ResolveApkPaths(linker, activity);
  return paths.empty() ? std::string() : paths.front();
}

// 类型化值解析：reference/dynamic 经资源表链解析；返回终值 (type, data, string)。
struct ResolvedValue {
  uint8_t type = 0;
  uint32_t data = 0;
  std::string string;
};

bool ResolveAttrValue(InflateContext& ctx, const apk::XmlResAttr& attr, ResolvedValue* out) {
  out->type = attr.value_type;
  out->data = attr.value_data;
  out->string = attr.value;
  if (attr.value_type == kValueReference || attr.value_type == kValueDynamicReference) {
    const ResourceSeam* seam = Seam();
    if (seam->lookup_value == nullptr) return false;
    uint8_t t = 0;
    uint32_t d = 0;
    std::string s;
    std::string err;
    std::vector<std::string> chain = ResolveApkPaths(ctx.state.linker, ctx.activity);
    if (chain.empty() && !ctx.apk_path.empty()) chain.push_back(ctx.apk_path);
    bool found = false;
    for (const std::string& apk : chain) {
      if (seam->lookup_value(apk, attr.value_data, &t, &d, &s, &err)) {
        found = true;
        break;
      }
    }
    if (!found) return false;
    out->type = t;
    out->data = d;
    out->string = s;
    return true;
  }
  if (attr.value_type == kValueAttribute) {
    // ?attr/...：按 AOSP TypedArray 语义用当前主题解析到最终值（dimension /
    // color / boolean / string / reference），否则 style 链里的 paddingStart、
    // drawable 等主题属性全部丢失。
    const int32_t theme_id = ThemeIdForContext(ctx);
    if (theme_id == 0) return false;
    std::vector<std::string> chain = ResolveApkPaths(ctx.state.linker, ctx.activity);
    if (chain.empty() && !ctx.apk_path.empty()) chain.push_back(ctx.apk_path);
    for (const std::string& apk : chain) {
      uint8_t t = 0;
      uint32_t d = 0;
      std::string str;
      if (ResolveThemeAttrValue(apk, theme_id, attr.value_data, &t, &d, &str)) {
        out->type = t;
        out->data = d;
        out->string = str;
        return true;
      }
    }
    if (!ctx.apk_path.empty()) {
      uint8_t t = 0;
      uint32_t d = 0;
      std::string str;
      if (ResolveThemeAttrValue(ctx.apk_path, theme_id, attr.value_data, &t, &d, &str)) {
        out->type = t;
        out->data = d;
        out->string = str;
        return true;
      }
    }
    return false;
  }
  return true;
}

// style 资源按 AssetManager 的 APK 链顺序查找（base 优先，再 split）。
const apk::StyleLookup* LookupStyleInChain(InflateContext& ctx, uint32_t style_id,
                                           std::string* err) {
  const ResourceSeam* seam = Seam();
  if (seam == nullptr || seam->lookup_style_cached == nullptr) return nullptr;
  std::vector<std::string> chain = ResolveApkPaths(ctx.state.linker, ctx.activity);
  if (chain.empty() && !ctx.apk_path.empty()) chain.push_back(ctx.apk_path);
  for (const std::string& apk : chain) {
    std::string ignored;
    if (const apk::StyleLookup* style = seam->lookup_style_cached(apk, style_id, &ignored)) {
      return style;
    }
  }
  if (err != nullptr) *err = "style not found";
  return nullptr;
}

uint32_t ResolveStyleAttrId(InflateContext& ctx, const apk::XmlResAttr& attr) {
  if (attr.value_type == kValueReference ||
      attr.value_type == kValueDynamicReference) {
    return attr.value_data;
  }
  if (attr.value_type == kValueAttribute) {
    uint32_t resolved = 0;
    if (ResolveThemeReferenceAttr(ctx.apk_path, ThemeIdForContext(ctx),
                                  attr.value_data, &resolved)) {
      return resolved;
    }
  }
  return 0;
}

void AppendStyleChainAttrs(InflateContext& ctx, uint32_t style_id,
                           std::vector<apk::XmlResAttr>* out) {
  if (style_id == 0 || out == nullptr) return;
  std::vector<const apk::StyleLookup*> levels;
  uint32_t current_style = style_id;
  for (int depth = 0; depth < 32 && current_style != 0; ++depth) {
    std::string ignored;
    const apk::StyleLookup* style = LookupStyleInChain(ctx, current_style, &ignored);
    if (style == nullptr) break;
    levels.push_back(style);
    current_style = style->parent;
  }
  for (auto level = levels.rbegin(); level != levels.rend(); ++level) {
    for (const auto& item : (*level)->items) {
      apk::XmlResAttr attr;
      attr.res_id = item.name;
      attr.value_type = item.type;
      attr.value_data = item.data;
      attr.value = item.string;
      out->push_back(std::move(attr));
    }
  }
}

bool ResolveStringValue(InflateContext& ctx, const apk::XmlResAttr& attr, std::string* out) {
  ResolvedValue v;
  if (!ResolveAttrValue(ctx, attr, &v)) return false;
  if (!v.string.empty()) {
    *out = v.string;
    return true;
  }
  if (v.type == kValueString) {
    *out = attr.value;
    return !out->empty();
  }
  if (!attr.value.empty()) {
    *out = attr.value;  // rawValue 原文
    return true;
  }
  return false;
}

// 约束目标（app:layout_constraintX_toYOf）：@id 引用，或 enum "parent"。
// AOSP ConstraintLayout.LayoutParams.PARENT_ID = -1——必须原样落到 LP 字段：
// 旧实现用 ResolveIntValue + "v >= 0" 过滤，把 parent 当成「未解析」丢弃，
// 子项失去贴父容器边界的约束后被顺序堆叠，内容溢出容器（Dialog 按钮行落在
// 窗口外、点不到）。
bool ResolveConstraintTarget(InflateContext& ctx, const apk::XmlResAttr& attr,
                             int32_t* out) {
  ResolvedValue v;
  if (!ResolveAttrValue(ctx, attr, &v)) return false;
  if (attr.value_type == kValueReference || v.type == kValueReference ||
      v.type == kValueDynamicReference) {
    *out = static_cast<int32_t>(attr.value_data);
    return true;
  }
  switch (v.type) {
    case 0x10:  // TYPE_INT_DEC
    case 0x11:  // TYPE_INT_HEX
    case 0x12:  // TYPE_INT_BOOLEAN
      *out = static_cast<int32_t>(v.data);
      return true;
    default:
      return false;
  }
}

int32_t ResolveIntValue(InflateContext& ctx, const apk::XmlResAttr& attr, int32_t fallback) {
  ResolvedValue v;
  if (!ResolveAttrValue(ctx, attr, &v)) return fallback;
  switch (v.type) {
    case 0x10:  // TYPE_INT_DEC
    case 0x11:  // TYPE_INT_HEX
    case 0x12:  // TYPE_INT_BOOLEAN
    case 0x1c:  // TYPE_INT_COLOR_ARGB8
    case 0x1d:  // TYPE_INT_COLOR_RGB8
    case 0x1e:  // TYPE_INT_COLOR_ARGB4
    case 0x1f:  // TYPE_INT_COLOR_RGB4
      return static_cast<int32_t>(v.data);
    default:
      return fallback;
  }
}

bool ResolveColorValue(InflateContext& ctx, const apk::XmlResAttr& attr, int32_t* out) {
  ResolvedValue v;
  if (!ResolveAttrValue(ctx, attr, &v)) return false;
  switch (v.type) {
    case 0x1c:
    case 0x1d:
    case 0x1e:
    case 0x1f:
    case 0x10:
    case 0x11:
      *out = static_cast<int32_t>(v.data);
      return true;
    case kValueString: {
      uint32_t color = 0;
      if (ParseColorString(v.string, &color)) {
        *out = static_cast<int32_t>(color);
        return true;
      }
      return false;
    }
    default:
      return false;
  }
}

bool ResolveStyleColorAttr(InflateContext& ctx, uint32_t style_res_id,
                           uint32_t color_attr_id, int32_t* out) {
  if (style_res_id == 0 || color_attr_id == 0 || out == nullptr) return false;
  const ResourceSeam* seam = Seam();
  if (seam == nullptr || seam->lookup_style_cached == nullptr) return false;
  uint32_t cur = style_res_id;
  for (int depth = 0; depth < 32 && cur != 0; ++depth) {
    std::string err;
    const apk::StyleLookup* style = LookupStyleInChain(ctx, cur, &err);
    if (style == nullptr) break;
    for (const auto& it : style->items) {
      if (it.name != color_attr_id) continue;
      uint8_t t = it.type;
      uint32_t d = it.data;
      if (t >= 0x1c && t <= 0x1f) {
        *out = static_cast<int32_t>(d);
        return true;
      }
      if ((t == 0x01 || t == 0x07 || t == 0x02) && d != 0) {
        if (t == 0x02) {
          uint8_t tt = 0;
          uint32_t td = 0;
          std::string ts;
          if (ResolveThemeAttrValue(ctx.apk_path, ThemeIdForContext(ctx), d,
                                    &tt, &td, &ts)) {
            t = tt;
            d = td;
            if (t >= 0x1c && t <= 0x1f) {
              *out = static_cast<int32_t>(d);
              return true;
            }
          }
          continue;
        }
        if (seam->lookup_value != nullptr) {
          uint8_t vt = 0;
          uint32_t vd = 0;
          std::string vs;
          std::string verr;
          if (seam->lookup_value(ctx.apk_path, d, &vt, &vd, &vs, &verr) &&
              vt >= 0x1c && vt <= 0x1f) {
            *out = static_cast<int32_t>(vd);
            return true;
          }
        }
      }
      return false;
    }
    cur = style->parent;
  }
  return false;
}

bool ResolveDrawableSolidColorAttr(InflateContext& ctx, uint32_t drawable_res_id,
                                   int32_t* out) {
  if (drawable_res_id == 0 || out == nullptr) return false;
  const ResourceSeam* seam = Seam();
  if (seam == nullptr || seam->open_resource_file == nullptr ||
      seam->parse_xml_events == nullptr) {
    return false;
  }
  std::string entry;
  std::vector<uint8_t> bytes;
  std::string err;
  if (!seam->open_resource_file(ctx.apk_path, drawable_res_id, &entry, &bytes, &err)) {
    return false;
  }
  std::vector<apk::XmlResEvent> events;
  if (!seam->parse_xml_events(bytes, &events, &err)) return false;
  for (const auto& e : events) {
    if (e.type != apk::XmlResEvent::kStartTag || e.name != "solid") continue;
    for (const auto& a : e.attrs) {
      if (a.res_id != 0x010101a5u && a.name != "color") continue;
      if (a.value_type >= 0x1c && a.value_type <= 0x1f) {
        *out = static_cast<int32_t>(a.value_data);
        return true;
      }
      if ((a.value_type == 0x01 || a.value_type == 0x07) &&
          seam->lookup_value != nullptr) {
        uint8_t vt = 0;
        uint32_t vd = 0;
        std::string vs;
        std::string verr;
        if (seam->lookup_value(ctx.apk_path, a.value_data, &vt, &vd, &vs, &verr) &&
            vt >= 0x1c && vt <= 0x1f) {
          *out = static_cast<int32_t>(vd);
          return true;
        }
      }
    }
  }
  return false;
}

bool ResolveFloatValue(InflateContext& ctx, const apk::XmlResAttr& attr, float* out) {
  ResolvedValue v;
  if (!ResolveAttrValue(ctx, attr, &v)) return false;
  switch (v.type) {
    case kValueFloat: {
      float f = 0;
      std::memcpy(&f, &v.data, sizeof(f));
      *out = f;
      return true;
    }
    case 0x10:  // TYPE_INT_DEC
    case 0x11:  // TYPE_INT_HEX
      *out = static_cast<float>(static_cast<int32_t>(v.data));
      return true;
    case kValueDimension:
      *out = DimensionToPx(v.data);
      return true;
    case kValueFraction:
      // AOSP TypedValue.getFraction(base=1)：ConstraintLayout 的
      // layout_constraintWidth/Height_percent 正是这个口径（50% -> 0.5）。
      // 旧实现不认 TYPE_FRACTION，属性解析失败后 LP 字段停在默认值 1.0
      // （=100%），match_constraint 子项被撑成整父高、内容溢出容器。
      *out = ComplexToFloat(v.data);
      return true;
    default:
      return false;
  }
}

bool ResolveDimensionPx(InflateContext& ctx, const apk::XmlResAttr& attr, float* out) {
  ResolvedValue v;
  if (!ResolveAttrValue(ctx, attr, &v)) return false;
  if (v.type == kValueDimension || v.type == kValueFraction) {
    *out = DimensionToPx(v.data);
    return true;
  }
  if (v.type == kValueFloat) {
    float f = 0;
    std::memcpy(&f, &v.data, sizeof(f));
    *out = f;
    return true;
  }
  if (v.type == 0x10 || v.type == 0x11) {
    *out = static_cast<float>(static_cast<int32_t>(v.data));
    return true;
  }
  return false;
}

// 布局参数尺寸语义：-1 match_parent / -2 wrap_content / 数值 px。
// ConstraintLayout 近似面：0dp = 约束匹配 -> 视作 match_parent。
bool ResolveSizeValue(InflateContext& ctx, const apk::XmlResAttr& attr, int32_t* out) {
  ResolvedValue v;
  if (!ResolveAttrValue(ctx, attr, &v)) return false;
  if (v.type == 0x10 || v.type == 0x11) {
    *out = static_cast<int32_t>(v.data);
    return true;
  }
  if (v.type == kValueDimension || v.type == kValueFraction) {
    // 0dp 保持 0：真实 ConstraintLayout 的 0dp = MATCH_CONSTRAINT，由
    // ConstraintLayout 自己按约束求解。只有"未知 tag 近似 LinearLayout"的
    // 容器才把 0dp 折算成 MATCH_PARENT（见调用点 constraint_approx）。
    *out = static_cast<int32_t>(std::lround(DimensionToPx(v.data)));
    return true;
  }
  return false;
}

int32_t ParseGravityString(const std::string& value) {
  int32_t gravity = 0;
  size_t start = 0;
  while (start < value.size()) {
    size_t end = value.find('|', start);
    if (end == std::string::npos) end = value.size();
    std::string item = value.substr(start, end - start);
    while (!item.empty() && item.front() == ' ') item.erase(item.begin());
    while (!item.empty() && item.back() == ' ') item.pop_back();
    if (item == "center") gravity |= 0x11;
    else if (item == "center_horizontal") gravity |= 0x01;
    else if (item == "center_vertical") gravity |= 0x10;
    else if (item == "left") gravity |= 0x03;
    else if (item == "right") gravity |= 0x05;
    else if (item == "start") gravity |= 0x00800003;
    else if (item == "end") gravity |= 0x00800005;
    else if (item == "top") gravity |= 0x30;
    else if (item == "bottom") gravity |= 0x50;
    else if (item == "fill") gravity |= 0x77;
    else if (item == "fill_horizontal") gravity |= 0x07;
    else if (item == "fill_vertical") gravity |= 0x70;
    if (end == value.size()) break;
    start = end + 1;
  }
  return gravity;
}

VField* FindFieldInChain(VClass* klass, const char* name) {
  return klass != nullptr ? FindInstanceField(klass, name) : nullptr;
}

// TabLayout 族判定（material TabLayout 及其子类；tab* XML 属性只允许落到
// 这类视图上——"mode" 等字段名过于通用，不能对任意自定义 View 盲写）。
bool IsTabLayoutClass(VClass* klass) {
  for (VClass* k = klass; k != nullptr; k = k->super_class) {
    if (k->descriptor.find("TabLayout;") != std::string::npos) return true;
  }
  return false;
}

void SetIntFieldByName(VObject* view, const char* name, int32_t value) {
  if (VField* f = FindFieldInChain(view->klass, name)) SetIField(view, f->offset, value);
}

void SetFloatFieldByName(VObject* view, const char* name, float value) {
  if (VField* f = FindFieldInChain(view->klass, name)) SetFField(view, f->offset, value);
}

int32_t IntFieldByName(VObject* view, const char* name) {
  if (VField* f = FindFieldInChain(view->klass, name)) {
    return GetIField(view, f->offset);
  }
  return 0;
}

bool IsViewGroupClass(VClass* klass) {
  VClass* vg = klass;  // descriptor chain 判断不做字符串比较，走字段存在性即可
  (void)vg;
  return FindFieldInChain(klass, "mChildren") != nullptr;
}

// tag -> 内建类 descriptor；未知类 → 空（走 guest 类/通用容器）。
std::string WidgetDescriptorForTag(std::string_view tag, bool* constraint_approx) {
  *constraint_approx = false;
  if (tag == "TextView") return "Landroid/widget/TextView;";
  if (tag == "Button") return "Landroid/widget/Button;";
  if (tag == "ActionMenuView") return "Landroid/widget/ActionMenuView;";
  if (tag == "AnalogClock") return "Landroid/widget/AnalogClock;";
  if (tag == "DigitalClock") return "Landroid/widget/DigitalClock;";
  if (tag == "DialerFilter") return "Landroid/widget/DialerFilter;";
  if (tag == "Gallery") return "Landroid/widget/Gallery;";
  if (tag == "MediaController") return "Landroid/widget/MediaController;";
  if (tag == "QuickContactBadge") return "Landroid/widget/QuickContactBadge;";
  if (tag == "SlidingDrawer") return "Landroid/widget/SlidingDrawer;";
  if (tag == "TabHost") return "Landroid/widget/TabHost;";
  if (tag == "TabWidget") return "Landroid/widget/TabWidget;";
  if (tag == "TwoLineListItem") return "Landroid/widget/TwoLineListItem;";
  if (tag == "ZoomButton") return "Landroid/widget/ZoomButton;";
  if (tag == "ZoomControls") return "Landroid/widget/ZoomControls;";
  if (tag == "EditText") return "Landroid/widget/EditText;";
  if (tag == "Switch") return "Landroid/widget/Switch;";
  if (tag == "ImageView") return "Landroid/widget/ImageView;";
  // ImageButton 走 lib 类（extends ImageView）：guest findViewById 强转
  // ImageButton 不能落回 ImageView 基类（CCE）。
  if (tag == "ImageButton") return "Landroid/widget/ImageButton;";
  if (tag == "ProgressBar") return "Landroid/widget/ProgressBar;";
  if (tag == "SeekBar") return "Landroid/widget/SeekBar;";
  if (tag == "CheckBox") return "Landroid/widget/CheckBox;";
  if (tag == "RadioButton") return "Landroid/widget/RadioButton;";
  if (tag == "RadioGroup") return "Landroid/widget/RadioGroup;";
  if (tag == "ToggleButton") return "Landroid/widget/ToggleButton;";
  if (tag == "ListView") return "Landroid/widget/ListView;";
  if (tag == "ExpandableListView")
    return "Landroid/widget/ExpandableListView;";
  if (tag == "GridView") return "Landroid/widget/GridView;";
  if (tag == "Spinner") return "Landroid/widget/Spinner;";
  if (tag == "RatingBar") return "Landroid/widget/RatingBar;";
  if (tag == "CheckedTextView") return "Landroid/widget/CheckedTextView;";
  if (tag == "Toolbar") return "Landroid/widget/Toolbar;";
  if (tag == "AutoCompleteTextView") return "Landroid/widget/AutoCompleteTextView;";
  if (tag == "MultiAutoCompleteTextView")
    return "Landroid/widget/MultiAutoCompleteTextView;";
  if (tag == "DatePicker") return "Landroid/widget/DatePicker;";
  if (tag == "TimePicker") return "Landroid/widget/TimePicker;";
  if (tag == "SearchView") return "Landroid/widget/SearchView;";
  if (tag == "NumberPicker") return "Landroid/widget/NumberPicker;";
  if (tag == "CalendarView") return "Landroid/widget/CalendarView;";
  if (tag == "GridLayout") return "Landroid/widget/GridLayout;";
  if (tag == "Space") return "Landroid/widget/Space;";
  if (tag == "TextClock") return "Landroid/widget/TextClock;";
  if (tag == "Chronometer") return "Landroid/widget/Chronometer;";
  if (tag == "TextSwitcher") return "Landroid/widget/TextSwitcher;";
  if (tag == "ImageSwitcher") return "Landroid/widget/ImageSwitcher;";
  if (tag == "ViewSwitcher") return "Landroid/widget/ViewSwitcher;";
  if (tag == "ViewAnimator") return "Landroid/widget/ViewAnimator;";
  if (tag == "ViewFlipper") return "Landroid/widget/ViewFlipper;";
  if (tag == "AdapterViewFlipper")
    return "Landroid/widget/AdapterViewFlipper;";
  if (tag == "AdapterViewAnimator")
    return "Landroid/widget/AdapterViewAnimator;";
  if (tag == "StackView") return "Landroid/widget/StackView;";
  if (tag == "WebView" || tag == "android.webkit.WebView")
    return "Landroid/webkit/WebView;";
  if (tag == "VideoView") return "Landroid/widget/VideoView;";
  if (tag == "LinearLayout") return "Landroid/widget/LinearLayout;";
  if (tag == "FrameLayout") return "Landroid/widget/FrameLayout;";
  if (tag == "RelativeLayout") return "Landroid/widget/RelativeLayout;";
  if (tag == "ScrollView") return "Landroid/widget/ScrollView;";
  if (tag == "HorizontalScrollView") return "Landroid/widget/HorizontalScrollView;";
  if (tag == "View") return "Landroid/view/View;";
  if (tag == "ViewStub") return "Landroid/view/ViewStub;";
  if (tag == "ViewGroup") return "Landroid/view/ViewGroup;";
  if (tag == "SurfaceView") return "Landroid/view/SurfaceView;";
  if (tag == "TextureView") return "Landroid/view/TextureView;";
  std::string resolved =
      nestvm::runtime::ResolveHostXmlViewTag(std::string(tag));
  if (!resolved.empty()) return resolved;
  std::string descriptor = "L";
  if (tag.find('.') == std::string_view::npos) {
    descriptor += "android/widget/";
  }
  for (char c : tag) descriptor.push_back(c == '.' ? '/' : c);
  descriptor.push_back(';');
  return descriptor;
}

VClass* FindGuestClass(VMState& state, VObject* activity, const std::string& tag) {
  if (tag.empty()) return nullptr;
  std::string desc;
  if (tag.front() == 'L' && tag.back() == ';') {
    desc = tag;
  } else {
    desc = "L";
    for (char c : tag) desc.push_back(c == '.' ? '/' : c);
    desc.push_back(';');
  }
  VObject* loader =
      activity != nullptr && activity->klass != nullptr ? activity->klass->class_loader : nullptr;
  return state.linker->FindClass(&state, loader, desc);
}

VObject* BuildVmAttributeSet(InflateContext& ctx,
                             const std::vector<apk::XmlResAttr>& attrs);

VObject* NewView(InflateContext& ctx, VClass* klass, VObject* attr_set) {
  if (klass == nullptr) return nullptr;
  VObject* view = ctx.state.linker->AllocObject(klass);
  if (view == nullptr) return nullptr;
  // 构造器选取按 AOSP LayoutInflater 顺序（Context 恒为 activity；
  // AttributeSet 传当前 XML 元素的 VmAttributeSet，供 View 构造器里的
  // obtainStyledAttributes / AppCompat Factory 读取自定义属性）：
  //   (Context, AttributeSet) -> (Context, AttributeSet, int) -> (Context) ->
  //   (Context, AttributeSet, int, int)
  auto try_ctor = [&](const std::vector<std::string>& params) -> bool {
    for (auto& m : klass->direct_methods) {
      if (m.name != "<init>" || m.param_types != params) continue;
      std::vector<Value> full(params.size() + 1);
      full[0].ref = view;
      for (size_t i = 0; i < params.size(); i++) {
        if (params[i] == "Landroid/content/Context;") {
          full[i + 1].ref = ctx.activity;
        } else if (params[i] == "Landroid/util/AttributeSet;") {
          full[i + 1].ref = attr_set;
        } else if (params[i] == "I") {
          full[i + 1].i = 0;
        } else {
          full[i + 1].ref = nullptr;  // 其它引用面
        }
      }
      Value ret{};
      if (!InvokeMethod(ctx.state, &m, full.data(), full.size(), &ret)) {
#if defined(__ANDROID__)
        std::string ex_desc = "?";
        std::string ex_msg;
        if (ctx.state.pending_exception != nullptr &&
            ctx.state.pending_exception->klass != nullptr) {
          ex_desc = ctx.state.pending_exception->klass->descriptor;
          for (VClass* k = ctx.state.pending_exception->klass; k != nullptr;
               k = k->super_class) {
            bool done = false;
            for (auto& f : k->instance_fields) {
              if (f.name != "detailMessage") continue;
              ObjHeader* msg = nullptr;
              std::memcpy(&msg,
                          reinterpret_cast<VObject*>(ctx.state.pending_exception.get())->field_data() +
                              f.offset,
                          sizeof(msg));
              if (msg != nullptr) ex_msg = static_cast<VString*>(msg)->ToModifiedUtf8();
              done = true;
              break;
            }
            if (done) break;
          }
        }
        NESTVM_VERBOSE_LOGI("NestVmInflate", "ctor %s failed: %s: %s",
                            klass->descriptor.c_str(), ex_desc.c_str(), ex_msg.c_str());
        // 抛点 guest 栈（innermost 先）：定位构造器内部失败指令所在方法。
        const auto& bt = ctx.state.last_throw_backtrace.get();
        for (size_t i = 0; i < bt.size() && i < 16; i++) {
          NESTVM_VERBOSE_LOGI("NestVmInflate", "  at %s", bt[i].c_str());
        }
#endif
        ctx.state.ClearException();
        return false;
      }
      return true;
    }
    return false;
  };
  bool ctor_ok_now = false;
  if (try_ctor({"Landroid/content/Context;", "Landroid/util/AttributeSet;"}) ||
      try_ctor({"Landroid/content/Context;", "Landroid/util/AttributeSet;", "I"}) ||
      try_ctor({"Landroid/content/Context;"}) ||
      try_ctor({"Landroid/content/Context;", "Landroid/util/AttributeSet;", "I", "I"})) {
    ctor_ok_now = true;
  }
#if defined(__ANDROID__)
  if (klass->descriptor.find("DrawerLayout") != std::string::npos) {
    NESTVM_VERBOSE_LOGI("NestVmInflate", "DrawerLayout ctor_ok=%d",
                        ctor_ok_now ? 1 : 0);
  }
#endif
  if (ctor_ok_now) return view;
  // 无 Context 构造（ViewGroup 骨架）：View 基类 init 语义补齐。
  if (VClass* view_cls = ctx.state.linker->FindClass("Landroid/view/View;")) {
    for (auto& m : view_cls->direct_methods) {
      if (m.name != "<init>") continue;
      if (m.param_types.size() != 1 || m.param_types[0] != "Landroid/content/Context;") continue;
      Value args[2] = {};
      args[0].ref = view;
      args[1].ref = ctx.activity;
      Value ret{};
      if (!InvokeMethod(ctx.state, &m, args, 2, &ret)) {
        ctx.state.ClearException();
        return nullptr;
      }
      return view;
    }
  }
  return view;
}

struct LayoutOverrides {
  int32_t width = kWrapContent;
  int32_t height = kWrapContent;
  float weight = 0.0f;
  int32_t margin_left = 0;
  int32_t margin_top = 0;
  int32_t margin_right = 0;
  int32_t margin_bottom = 0;
  int32_t visibility = -1;  // -1 = 未指定；0/4/8 = View 常量
  int32_t id = -1;          // <include android:id> 覆盖被包含根 id
  int32_t layout_gravity = 0;
  bool has_layout_gravity = false;
  std::string behavior;     // CoordinatorLayout layout_behavior 类名（点分）
  // ConstraintLayout 约束面：app:layout_constraint* -> LayoutParams 字段。
  std::vector<std::pair<std::string, int32_t>> constraint_ints;
  std::vector<std::pair<std::string, float>> constraint_floats;
  std::string dimension_ratio;
  // RelativeLayout 规则：verb -> anchor id（-1 = 父容器）。
  std::vector<std::pair<int, int>> relative_rules;
  // <include> 合并语义：仅 include 标签上显式出现的 layout_* 覆盖被包含根
  // 自己的 LP，不能把缺省 width/height 等一起覆盖（AOSP 里 <include layout/>
  // 未写尺寸时沿用被包含布局根声明的尺寸）。
  bool has_width = false;
  bool has_height = false;
  bool has_weight = false;
  bool has_margin_left = false;
  bool has_margin_top = false;
  bool has_margin_right = false;
  bool has_margin_bottom = false;
  bool any = false;
};

static void MergeIncludeOverrides(LayoutOverrides& base, const LayoutOverrides& inc) {
  if (inc.has_width) base.width = inc.width;
  if (inc.has_height) base.height = inc.height;
  if (inc.has_weight) base.weight = inc.weight;
  if (inc.has_layout_gravity) {
    base.layout_gravity = inc.layout_gravity;
    base.has_layout_gravity = true;
  }
  if (inc.has_margin_left) base.margin_left = inc.margin_left;
  if (inc.has_margin_top) base.margin_top = inc.margin_top;
  if (inc.has_margin_right) base.margin_right = inc.margin_right;
  if (inc.has_margin_bottom) base.margin_bottom = inc.margin_bottom;
  if (!inc.behavior.empty()) base.behavior = inc.behavior;
  for (const auto& rule : inc.relative_rules) {
    bool replaced = false;
    for (auto& br : base.relative_rules) {
      if (br.first == rule.first) {
        br.second = rule.second;
        replaced = true;
        break;
      }
    }
    if (!replaced) base.relative_rules.push_back(rule);
  }
  for (const auto& ci : inc.constraint_ints) base.constraint_ints.push_back(ci);
  for (const auto& cf : inc.constraint_floats) base.constraint_floats.push_back(cf);
  if (!inc.dimension_ratio.empty()) base.dimension_ratio = inc.dimension_ratio;
}

bool IsRelativeRuleName(std::string_view n, int* verb, bool* parent_rule) {
  *parent_rule = false;
  if (n == "layout_toLeftOf") { *verb = 0; return true; }
  if (n == "layout_toRightOf") { *verb = 1; return true; }
  if (n == "layout_above") { *verb = 2; return true; }
  if (n == "layout_below") { *verb = 3; return true; }
  if (n == "layout_alignBaseline") { *verb = 4; return true; }
  if (n == "layout_alignLeft") { *verb = 5; return true; }
  if (n == "layout_alignTop") { *verb = 6; return true; }
  if (n == "layout_alignRight") { *verb = 7; return true; }
  if (n == "layout_alignBottom") { *verb = 8; return true; }
  if (n == "layout_toStartOf") { *verb = 16; return true; }
  if (n == "layout_toEndOf") { *verb = 17; return true; }
  if (n == "layout_alignStart") { *verb = 18; return true; }
  if (n == "layout_alignEnd") { *verb = 19; return true; }
  if (n == "layout_alignParentLeft") { *verb = 9; *parent_rule = true; return true; }
  if (n == "layout_alignParentTop") { *verb = 10; *parent_rule = true; return true; }
  if (n == "layout_alignParentRight") { *verb = 11; *parent_rule = true; return true; }
  if (n == "layout_alignParentBottom") { *verb = 12; *parent_rule = true; return true; }
  if (n == "layout_centerVertical") { *verb = 13; *parent_rule = true; return true; }
  if (n == "layout_centerHorizontal") { *verb = 14; *parent_rule = true; return true; }
  if (n == "layout_centerInParent") { *verb = 15; *parent_rule = true; return true; }
  if (n == "layout_alignParentStart") { *verb = 20; *parent_rule = true; return true; }
  if (n == "layout_alignParentEnd") { *verb = 21; *parent_rule = true; return true; }
  return false;
}

bool IsRelativeLayoutClass(VClass* klass) {
  for (VClass* k = klass; k != nullptr; k = k->super_class) {
    if (k->descriptor == "Landroid/widget/RelativeLayout;") return true;
  }
  return false;
}

bool ParseRelativeRuleAttr(InflateContext& ctx, const apk::XmlResAttr& attr,
                           std::string_view name, LayoutOverrides* ov) {
  int verb = 0;
  bool parent_rule = false;
  if (!IsRelativeRuleName(name, &verb, &parent_rule)) return false;
  if (parent_rule) {
    int32_t val = ResolveIntValue(ctx, attr, 1);
    if (val != 0) {
      ov->relative_rules.emplace_back(verb, -1);
      ov->any = true;
    }
  } else {
    int32_t anchor = 0;
    if (ResolveConstraintTarget(ctx, attr, &anchor) && anchor != 0) {
      ov->relative_rules.emplace_back(verb, anchor);
      ov->any = true;
    }
  }
  return true;
}

// 约束属性名 -> ConstraintLayout.LayoutParams int 字段（androidx 字段名）。
const char* ConstraintIntField(std::string_view n) {
  if (n == "layout_constraintLeft_toLeftOf") return "leftToLeft";
  if (n == "layout_constraintLeft_toRightOf") return "leftToRight";
  if (n == "layout_constraintRight_toLeftOf") return "rightToLeft";
  if (n == "layout_constraintRight_toRightOf") return "rightToRight";
  if (n == "layout_constraintStart_toStartOf") return "startToStart";
  if (n == "layout_constraintStart_toEndOf") return "startToEnd";
  if (n == "layout_constraintEnd_toStartOf") return "endToStart";
  if (n == "layout_constraintEnd_toEndOf") return "endToEnd";
  if (n == "layout_constraintTop_toTopOf") return "topToTop";
  if (n == "layout_constraintTop_toBottomOf") return "topToBottom";
  if (n == "layout_constraintBottom_toTopOf") return "bottomToTop";
  if (n == "layout_constraintBottom_toBottomOf") return "bottomToBottom";
  if (n == "layout_constraintBaseline_toBaselineOf") return "baselineToBaseline";
  if (n == "layout_constraintWidth_default") return "matchConstraintDefaultWidth";
  if (n == "layout_constraintHeight_default") return "matchConstraintDefaultHeight";
  if (n == "layout_constraintHorizontal_chainStyle") return "horizontalChainStyle";
  if (n == "layout_constraintVertical_chainStyle") return "verticalChainStyle";
  return nullptr;
}

// 约束属性名 -> 尺寸型 int 字段（px）。
const char* ConstraintDimField(std::string_view n) {
  if (n == "layout_constraintWidth_min") return "matchConstraintMinWidth";
  if (n == "layout_constraintWidth_max") return "matchConstraintMaxWidth";
  if (n == "layout_constraintHeight_min") return "matchConstraintMinHeight";
  if (n == "layout_constraintHeight_max") return "matchConstraintMaxHeight";
  if (n == "layout_goneMarginLeft") return "goneLeftMargin";
  if (n == "layout_goneMarginRight") return "goneRightMargin";
  if (n == "layout_goneMarginStart") return "goneStartMargin";
  if (n == "layout_goneMarginEnd") return "goneEndMargin";
  if (n == "layout_goneMarginTop") return "goneTopMargin";
  if (n == "layout_goneMarginBottom") return "goneBottomMargin";
  return nullptr;
}

// 约束属性名 -> float 字段。
const char* ConstraintFloatField(std::string_view n) {
  if (n == "layout_constraintHorizontal_bias") return "horizontalBias";
  if (n == "layout_constraintVertical_bias") return "verticalBias";
  if (n == "layout_constraintHorizontal_weight") return "horizontalWeight";
  if (n == "layout_constraintVertical_weight") return "verticalWeight";
  if (n == "layout_constraintWidth_percent") return "matchConstraintPercentWidth";
  if (n == "layout_constraintHeight_percent") return "matchConstraintPercentHeight";
  return nullptr;
}

// 协变返回覆写查找：generateLayoutParams 家族子类覆写返回更具体的 LP 类型
// （AppBarLayout.LayoutParams 等），与探针的 ViewGroup$LayoutParams 精确签名
// 不等——FindInterfaceImpl 的 SameSignature 要求返回类型全等，故按 name+params
// 沿类链找最具体实现。
VMethod* FindCovariantMethod(VClass* klass, const char* name,
                             const std::vector<std::string>& params) {
  for (VClass* k = klass; k != nullptr; k = k->super_class) {
    for (auto& m : k->virtual_methods)
      if (m.name == name && m.param_types == params) return &m;
    for (auto& m : k->direct_methods)
      if (!m.IsStatic() && m.name == name && m.param_types == params) return &m;
  }
  return nullptr;
}

// CoordinatorLayout 子项 Behavior 接线（app:layout_behavior=@string/类名）。
// AOSP 由 CoordinatorLayout.LayoutParams(AttributeSet) 解析并 setBehavior；
// VM 的 generateLayoutParams(AttributeSet=null) 拿不到属性——这里补上，
// 否则 ScrollingViewBehavior 缺失，滚动内容与 AppBar 重叠（首帧白屏根因）。
void ApplyCoordinatorBehavior(InflateContext& ctx, VObject* lp, const std::string& dotted) {
  if (lp == nullptr || dotted.empty()) return;
  std::string desc = "L";
  desc.reserve(dotted.size() + 2);
  for (char c : dotted) desc.push_back(c == '.' ? '/' : c);
  desc.push_back(';');
  bool cr_ok = true;
  VObject* behavior = NewLibObject(ctx.state, desc.c_str(), {}, nullptr, 0, &cr_ok);
  if (behavior == nullptr) {
    ctx.state.ClearException();
    Value cargs[2] = {};
    cargs[0].ref = ctx.activity;
    cargs[1].ref = nullptr;
    cr_ok = true;
    behavior = NewLibObject(ctx.state, desc.c_str(),
                            {"Landroid/content/Context;", "Landroid/util/AttributeSet;"}, cargs,
                            2, &cr_ok);
  }
#if defined(__ANDROID__)
  if (behavior == nullptr) {
    ctx.state.ClearException();
    NESTVM_VERBOSE_LOGI("NestVmInflate", "behavior ctor failed %s",
                        desc.c_str());
    return;
  }
#endif
  VMethod* set = nullptr;
  for (VClass* k = lp->klass; k != nullptr && set == nullptr; k = k->super_class) {
    for (auto& m : k->virtual_methods) {
      if (m.name == "setBehavior" && m.param_types.size() == 1) {
        set = &m;
        break;
      }
    }
    for (auto& m : k->direct_methods) {
      if (set != nullptr) break;
      if (m.name == "setBehavior" && m.param_types.size() == 1) set = &m;
    }
  }
  if (set == nullptr) {
#if defined(__ANDROID__)
    NESTVM_VERBOSE_LOGI("NestVmInflate", "behavior setter missing %s lp=%s",
                        desc.c_str(), lp->klass != nullptr ? lp->klass->descriptor.c_str() : "?");
#endif
    return;
  }
  Value av[2] = {};
  av[0].ref = lp;
  av[1].ref = behavior;
  Value rv{};
  if (!InvokeMethod(ctx.state, set, av, 2, &rv)) ctx.state.ClearException();
}

// 桥接类（宿主借用面）在类链上带 __hostHandle 槽（runtime_contract 的
// FindHostObjectHandleField 同口径）。
bool IsHostBorrowedClass(VClass* klass) {
  for (VClass* k = klass; k != nullptr; k = k->super_class) {
    for (auto& f : k->instance_fields) {
      if (f.name == "__hostHandle" && f.type_descriptor == "J") return true;
    }
  }
  return false;
}

// 宿主借用的容器：generateLayoutParams(AttributeSet) 是宿主代码。属性集传 null
// 时宿主 LayoutParams(Context, attrs) 只能走主题链——而且那个 Context 是宿主
// Activity（宿主主题没有 layout_width 等 guest 属性），必抛「You must supply a
// layout_width attribute」。这里不再让宿主解析属性：先问容器要一个默认 LP 探出
// 宿主 LP 类，再以引擎已解析的数值构造（(II)[F] 无 Context/AttributeSet 入参），
// 边距用宿主 setMargins 落位。
VObject* MakeNumericLayoutParams(InflateContext& ctx, VObject* parent,
                                 const LayoutOverrides& ov) {
  if (parent == nullptr || parent->klass == nullptr) return nullptr;
  Value tmpl{};
  if (!InvokeVirtualByName(ctx.state, parent, "generateDefaultLayoutParams", {},
                           "Landroid/view/ViewGroup$LayoutParams;", nullptr, 0, &tmpl,
                           {false, VirtualCallFailure::kReturnFalse})) {
    ctx.state.ClearException();
    return nullptr;
  }
  VObject* probe = reinterpret_cast<VObject*>(tmpl.ref);
  if (probe == nullptr || probe->klass == nullptr) return nullptr;
  VClass* lp_cls = probe->klass;
  bool with_weight = ov.weight != 0.0f;
  VMethod* ctor = nullptr;
  if (with_weight) {
    for (auto& m : lp_cls->direct_methods) {
      if (m.name == "<init>" && m.param_types.size() == 3 &&
          m.param_types[0] == "I" && m.param_types[1] == "I" &&
          m.param_types[2] == "F") {
        ctor = &m;
        break;
      }
    }
  }
  if (ctor == nullptr) {
    with_weight = false;
    for (auto& m : lp_cls->direct_methods) {
      if (m.name == "<init>" && m.param_types.size() == 2 &&
          m.param_types[0] == "I" && m.param_types[1] == "I") {
        ctor = &m;
        break;
      }
    }
  }
  if (ctor == nullptr) return nullptr;
  VObject* lp = ctx.state.linker->AllocObject(lp_cls);
  if (lp == nullptr) return nullptr;
  Value cargs[4] = {};
  cargs[0].ref = reinterpret_cast<ObjHeader*>(lp);
  cargs[1].i = ov.width;
  cargs[2].i = ov.height;
  cargs[3].f = ov.weight;
  Value rv{};
  if (!InvokeMethod(ctx.state, ctor, cargs, with_weight ? 4 : 3, &rv)) {
    ctx.state.ClearException();
    return nullptr;
  }
  if (ov.margin_left != 0 || ov.margin_top != 0 || ov.margin_right != 0 ||
      ov.margin_bottom != 0) {
    Value margs[4] = {};
    margs[0].i = ov.margin_left;
    margs[1].i = ov.margin_top;
    margs[2].i = ov.margin_right;
    margs[3].i = ov.margin_bottom;
    Value ignored{};
    if (!InvokeVirtualByName(ctx.state, lp, "setMargins", {"I", "I", "I", "I"}, "V",
                             margs, 4, &ignored,
                             {false, VirtualCallFailure::kReturnFalse})) {
      ctx.state.ClearException();
    }
  }
  return lp;
}

// 把当前 XML 元素的属性打包成 guest VmAttributeSet（按资源 id 携带，不依赖
// 属性名），供 ConstraintLayout 等库的 LayoutParams(Context, AttributeSet)
// 走真正的 obtainStyledAttributes 解析约束/枚举/尺寸。资源名被混淆为空时也能
// 按 styleable attr id 完整还原（通用 AOSP 语义，非单 app 特判）。
VObject* BuildVmAttributeSet(InflateContext& ctx,
                             const std::vector<apk::XmlResAttr>& attrs) {
  VMState& st = ctx.state;
  std::vector<const apk::XmlResAttr*> kept;
  kept.reserve(attrs.size());
  // 同一 attr id 后者覆盖前者（调用方按 appearance -> style -> explicit 排列，
  // 显式 XML 属性优先级最高），匹配 AOSP TypedArray 单值语义。
  for (const auto& a : attrs) {
    if (a.res_id == 0) continue;
    bool replaced = false;
    for (auto& k : kept) {
      if (k->res_id == a.res_id) {
        k = &a;
        replaced = true;
        break;
      }
    }
    if (!replaced) kept.push_back(&a);
  }
  int32_t n = static_cast<int32_t>(kept.size());
  if (n == 0) return nullptr;
  VClass* int_arr = st.linker->FindClass("[I");
  VClass* str_cls = st.linker->FindClass("Ljava/lang/String;");
  VClass* str_arr = str_cls != nullptr ? st.linker->FindArrayClass(str_cls) : nullptr;
  if (int_arr == nullptr || str_arr == nullptr) return nullptr;
  VArray* ids = st.linker->AllocArray(int_arr, n);
  VArray* types = st.linker->AllocArray(int_arr, n);
  VArray* datas = st.linker->AllocArray(int_arr, n);
  VArray* vals = st.linker->AllocArray(str_arr, n);
  if (ids == nullptr || types == nullptr || datas == nullptr || vals == nullptr)
    return nullptr;
  for (int32_t i = 0; i < n; i++) {
    const apk::XmlResAttr& a = *kept[i];
    ids->store_raw(i, a.res_id);
    ResolvedValue v;
    const bool raw_ref = a.value_type == kValueReference ||
                         a.value_type == kValueDynamicReference;
    bool resolved = false;
    if (raw_ref) {
      // AOSP obtainStyledAttributes：@dimen/@string/@color 等取值类引用解析成
      // 最终 typed value（getDimensionPixelSize 等 getter 消费）；@id 这类
      // 目标引用必须保留 TYPE_REFERENCE + 原始资源 id（getResourceId 消费），
      // 否则 ConstraintLayout 约束目标会被解析丢成 0。
      if (ResolveAttrValue(ctx, a, &v)) {
        bool value_ref_ok = v.type == kValueDimension ||
                            v.type == kValueFraction ||
                            v.type == kValueFloat ||
                            (v.type >= 0x1c && v.type <= 0x1f);
        if (v.type == kValueString) {
          // 只有 @string 才解析成字符串；@drawable/@layout 等文件型资源必须
          // 保留 TYPE_REFERENCE + 资源 id（getResourceId/getDrawable 消费）。
          const ResourceSeam* seam = Seam();
          std::vector<std::string> chain =
              ResolveApkPaths(ctx.state.linker, ctx.activity);
          if (chain.empty() && !ctx.apk_path.empty()) chain.push_back(ctx.apk_path);
          for (const std::string& apk : chain) {
            std::string pkg, type, entry, err;
            if (seam != nullptr && seam->lookup_name != nullptr &&
                seam->lookup_name(apk, a.value_data, &pkg, &type, &entry, &err) &&
                type == "string") {
              value_ref_ok = true;
              break;
            }
          }
        }
        if (value_ref_ok) resolved = true;
      }
    } else {
      resolved = ResolveAttrValue(ctx, a, &v);
    }
    uint8_t t = resolved ? v.type : a.value_type;
    uint32_t d = resolved ? v.data : a.value_data;
    int32_t out_type = 0x10;  // TYPE_INT_DEC（默认整数/枚举）
    int32_t out_data = static_cast<int32_t>(d);
    std::string sval;
    if (raw_ref && !resolved) {
      out_type = 0x01;
      out_data = static_cast<int32_t>(a.value_data);
    } else if (t == kValueString) {
      out_type = 0x03;
      sval = !v.string.empty() ? v.string : a.value;
      out_data = 0;
    } else if (t == kValueFloat) {
      float f = 0;
      std::memcpy(&f, &d, sizeof(f));
      out_type = 0x04;
      out_data = static_cast<int32_t>(d);
    } else if (t == kValueFraction) {
      float f = ComplexToFloat(d);
      int32_t bits = 0;
      std::memcpy(&bits, &f, sizeof(bits));
      out_type = 0x04;
      out_data = bits;
    } else if (t == kValueDimension) {
      // AOSP：dimension 以 TYPE_DIMENSION + complex 数据传给 guest，由
      // TypedArray.getDimension/getDimensionPixelSize 按 DisplayMetrics 换算；
      // 提前压成 px 整数会让 getDimension* 的类型判定失败并回落默认值（边距等丢失）。
      out_type = 0x05;
      out_data = static_cast<int32_t>(d);
    } else if (t == 0x1c || t == 0x1d || t == 0x1e || t == 0x1f) {
      out_type = t;
      out_data = static_cast<int32_t>(d);
    } else if (t == kValueAttribute) {
      out_type = 0x00;
      out_data = 0;
    }
    types->store_raw(i, static_cast<uint32_t>(out_type));
    datas->store_raw(i, static_cast<uint32_t>(out_data));
    ObjHeader* so = nullptr;
    if (out_type == 0x03) {
      so = reinterpret_cast<ObjHeader*>(
          st.linker->AllocString(Utf8ToUtf16(sval)));
    }
    vals->store_raw(i, reinterpret_cast<uintptr_t>(so));
  }
  Value cargs[4] = {};
  cargs[0].ref = reinterpret_cast<ObjHeader*>(ids);
  cargs[1].ref = reinterpret_cast<ObjHeader*>(types);
  cargs[2].ref = reinterpret_cast<ObjHeader*>(datas);
  cargs[3].ref = reinterpret_cast<ObjHeader*>(vals);
  bool ok = true;
  VObject* obj = NewLibObject(
      st, "Landroid/util/VmAttributeSet;",
      {"[I", "[I", "[I", "[Ljava/lang/String;"}, cargs, 4, &ok);
  if (!ok || obj == nullptr) {
    st.ClearException();
    return nullptr;
  }
  return obj;
}

void SetChildLayoutParams(InflateContext& ctx, VObject* parent, VObject* view,
                          const LayoutOverrides& ov,
                          const std::vector<apk::XmlResAttr>* raw_attrs = nullptr,
                          VObject* prebuilt_attr_set = nullptr) {
  // AOSP：子 View 的 LayoutParams 由父容器 generateLayoutParams(AttributeSet) 产
  // 生（各 ViewGroup 自有 LP 类型——DrawerLayout/RelativeLayout 等强转依赖）。
  VObject* lp = nullptr;
  // 真实 guest 容器用自己的 generateLayoutParams(AttributeSet) 生成 LP（例如
  // babybus AutoConstraintLayout$AutoLayoutParams 会按 auto_* 设计尺寸/边距缩放
  // 并写入 width/height/margins）。AOSP 语义下 inflater 不应再用原始属性值
  // 覆盖它，否则 auto_* 缩放全部丢失。
  bool lp_from_guest = false;
  // 宿主借用的容器（类上有 __hostHandle 槽）不能用宿主 generateLayoutParams：
  // 属性集为 null 时宿主侧必抛（见 MakeNumericLayoutParams 注记）。
  if (parent != nullptr && !IsHostBorrowedClass(parent->klass)) {
    VMethod* impl = FindCovariantMethod(
        parent->klass, "generateLayoutParams", {"Landroid/util/AttributeSet;"});
    if (impl != nullptr) {
      VObject* attr_set = prebuilt_attr_set;
      if (attr_set == nullptr && raw_attrs != nullptr && !raw_attrs->empty()) {
        attr_set = BuildVmAttributeSet(ctx, *raw_attrs);
      }
      Value av[2] = {};
      av[0].ref = parent;
      av[1].ref = attr_set != nullptr ? reinterpret_cast<ObjHeader*>(attr_set) : nullptr;
      Value rv{};
      std::string ex_desc;
      if (InvokeMethod(ctx.state, impl, av, 2, &rv)) {
        lp = reinterpret_cast<VObject*>(rv.ref);
        if (lp != nullptr && attr_set != nullptr) lp_from_guest = true;
      } else {
#if defined(__ANDROID__)
        if (ctx.state.pending_exception != nullptr &&
            ctx.state.pending_exception->klass != nullptr) {
          ex_desc = ctx.state.pending_exception->klass->descriptor;
          for (VClass* c = ctx.state.pending_exception->klass; c != nullptr && ex_desc.find(": ") == std::string::npos;
               c = c->super_class) {
            for (auto& f : c->instance_fields) {
              if (f.name != "detailMessage") continue;
              ObjHeader* msg = nullptr;
              std::memcpy(&msg,
                          reinterpret_cast<VObject*>(ctx.state.pending_exception.get())->field_data() +
                              f.offset,
                          sizeof(msg));
              if (msg != nullptr) ex_desc += ": " + static_cast<VString*>(msg)->ToModifiedUtf8();
              break;
            }
          }
        }
#endif
        ctx.state.ClearException();
      }
#if defined(__ANDROID__)
      // 失败打点（成功静默——每条 inflate 全量打印曾拖慢启动）。
      if (lp == nullptr) {
        NESTVM_VERBOSE_LOGI("NestVmInflate", "LP parent=%s impl=%s -> null ok=0%s%s",
            parent->klass->descriptor.c_str(),
            impl->declaring != nullptr ? impl->declaring->descriptor.c_str() : "?",
            ex_desc.empty() ? "" : " ex=", ex_desc.c_str());
        if (!ex_desc.empty()) {
          const auto& bt = ctx.state.last_throw_backtrace.get();
          for (size_t i = 0; i < bt.size() && i < 6; i++) {
            NESTVM_VERBOSE_LOGI("NestVmInflate", "  LPex at %s", bt[i].c_str());
          }
        }
      }
#endif
    }
  }
  if (lp == nullptr) lp = MakeNumericLayoutParams(ctx, parent, ov);
  if (lp == nullptr) {
    VClass* lp_cls = ctx.state.linker->FindClass("Landroid/widget/LinearLayout$LayoutParams;");
    if (lp_cls == nullptr) return;
    lp = ctx.state.linker->AllocObject(lp_cls);
  }
  if (lp == nullptr) return;
  if (!lp_from_guest) {
    SetIntFieldByName(lp, "width", ov.width);
    SetIntFieldByName(lp, "height", ov.height);
    SetFloatFieldByName(lp, "weight", ov.weight);
    if (ov.has_layout_gravity) SetIntFieldByName(lp, "gravity", ov.layout_gravity);
  }
  // CoordinatorLayout.LayoutParams.keyline 缺省 -1（AOSP 构造器解析缺省值）；
  // guest LP 构造走 AttributeSet=null，字段停在 0 会触发 layoutChildWithKeyline
  // 而不是默认按 gravity 摆放（AppBar 被摆到垂直居中 y=352 的根因）。
  if (FindFieldInChain(lp->klass, "keyline") != nullptr) {
    SetIntFieldByName(lp, "keyline", -1);
  }
  for (const auto& ci : ov.constraint_ints) {
    SetIntFieldByName(lp, ci.first.c_str(), ci.second);
  }
  for (const auto& cf : ov.constraint_floats) {
    SetFloatFieldByName(lp, cf.first.c_str(), cf.second);
  }
  if (!ov.dimension_ratio.empty()) {
    if (VField* rf = FindFieldInChain(lp->klass, "dimensionRatio")) {
      VString* s = ctx.state.linker->AllocString(
          std::u16string(ov.dimension_ratio.begin(), ov.dimension_ratio.end()));
      SetRefField(lp, rf->offset, reinterpret_cast<ObjHeader*>(s));
    }
  }
  if (!lp_from_guest) {
    SetIntFieldByName(lp, "leftMargin", ov.margin_left);
    SetIntFieldByName(lp, "topMargin", ov.margin_top);
    SetIntFieldByName(lp, "rightMargin", ov.margin_right);
    SetIntFieldByName(lp, "bottomMargin", ov.margin_bottom);
  }
  if (!ov.relative_rules.empty() && parent != nullptr && parent->klass != nullptr &&
      IsRelativeLayoutClass(parent->klass)) {
    for (const auto& rule : ov.relative_rules) {
      Value ra[2] = {};
      ra[0].i = rule.first;
      ra[1].i = rule.second;
      Value ignored{};
      if (!InvokeVirtualByName(ctx.state, lp, "addRule", {"I", "I"}, "V",
                               ra, 2, &ignored,
                               {false, VirtualCallFailure::kReturnFalse})) {
        ctx.state.ClearException();
      }
    }
  }
  if (VField* f = FindFieldInChain(view->klass, "mLayoutParams")) {
    SetRefField(view, f->offset, reinterpret_cast<ObjHeader*>(lp));
    // AOSP View.setLayoutParams -> resolveLayoutParams（inflater 直写字段的
    // 等价补点；ConstraintLayout 只读 resolved* 锚点）。
    ResolveLayoutParamsDirection(ctx.state, reinterpret_cast<ObjHeader*>(lp), 0);
  }
  ApplyCoordinatorBehavior(ctx, lp, ov.behavior);
}

// AOSP LayoutInflater.createView 第一步：Factory2/Factory 咨询。
// 返回非空 View 表示工厂已创建（跳过类解析/构造）；nullptr = 未处理，走默认。
VObject* TryCreateViaFactory(InflateContext& ctx, VObject* parent_view, const std::string& tag,
                             VObject* attr_set) {
  VObject* inflater = ctx.inflater;
  if (inflater == nullptr || inflater->klass == nullptr) return nullptr;
  auto field_ref = [&](const char* name) -> VObject* {
    VField* f = FindFieldInChain(inflater->klass, name);
    if (f == nullptr) return nullptr;
    return reinterpret_cast<VObject*>(GetRefField(inflater, f->offset));
  };
  VObject* factory2 = field_ref("mFactory2");
  VObject* factory = factory2 != nullptr ? factory2 : field_ref("mFactory");
  if (factory == nullptr || factory->klass == nullptr) {
#if defined(__ANDROID__)
    // 一次性归因：inflater 上无 Factory（注册没落点）。
    static bool once = false;
    if (!once) {
      once = true;
      NESTVM_VERBOSE_LOGI("NestVmInflate", "F2 no factory inflater=%s tag=%s",
                          inflater->klass != nullptr ? inflater->klass->descriptor.c_str() : "?",
                          tag.c_str());
    }
#endif
    return nullptr;
  }
  VString* tag_str = ctx.state.linker->AllocString(std::u16string(tag.begin(), tag.end()));
  if (tag_str == nullptr) return nullptr;
  Value av[5] = {};
  size_t argc = 0;
  VMethod* m = nullptr;
  if (factory2 != nullptr) {
    VMethod probe;
    probe.name = "onCreateView";
    probe.param_types = {"Landroid/view/View;", "Ljava/lang/String;",
                         "Landroid/content/Context;", "Landroid/util/AttributeSet;"};
    probe.return_type = "Landroid/view/View;";
    m = factory2->klass->FindInterfaceImpl(&probe);
    if (m != nullptr) {
      av[0].ref = reinterpret_cast<ObjHeader*>(factory2);
      av[1].ref = reinterpret_cast<ObjHeader*>(parent_view);
      av[2].ref = reinterpret_cast<ObjHeader*>(tag_str);
      av[3].ref = reinterpret_cast<ObjHeader*>(ctx.activity);
      av[4].ref = attr_set != nullptr ? reinterpret_cast<ObjHeader*>(attr_set) : nullptr;
      argc = 5;
    }
  }
  if (m == nullptr) {
    VMethod probe;
    probe.name = "onCreateView";
    probe.param_types = {"Ljava/lang/String;", "Landroid/content/Context;",
                         "Landroid/util/AttributeSet;"};
    probe.return_type = "Landroid/view/View;";
    m = factory->klass->FindInterfaceImpl(&probe);
    if (m != nullptr) {
      av[0].ref = reinterpret_cast<ObjHeader*>(factory);
      av[1].ref = reinterpret_cast<ObjHeader*>(tag_str);
      av[2].ref = reinterpret_cast<ObjHeader*>(ctx.activity);
      av[3].ref = attr_set != nullptr ? reinterpret_cast<ObjHeader*>(attr_set) : nullptr;
      argc = 4;
    }
  }
  if (m == nullptr) return nullptr;
  Value rv{};
  bool ok = InvokeMethod(ctx.state, m, av, argc, &rv);
  std::string ex;
  if (!ok) {
    if (ctx.state.pending_exception != nullptr &&
        ctx.state.pending_exception->klass != nullptr) {
      ex = ctx.state.pending_exception->klass->descriptor;
    }
    ctx.state.ClearException();
  }
  VObject* out = ok ? reinterpret_cast<VObject*>(rv.ref) : nullptr;
#if defined(__ANDROID__)
  // 失败打点（成功静默）：工厂抛异常或返回 null 才记录。
  if (!ex.empty()) {
    NESTVM_VERBOSE_LOGI("NestVmInflate",
                        "F2 tag=%s inflater=%s factory2=%s factory=%s -> null ok=0 ex=%s",
                        tag.c_str(),
                        inflater->klass != nullptr ? inflater->klass->descriptor.c_str() : "?",
                        factory2 != nullptr && factory2->klass != nullptr
                            ? factory2->klass->descriptor.c_str()
                            : "-",
                        factory != nullptr && factory->klass != nullptr
                            ? factory->klass->descriptor.c_str()
                            : "-",
                        ex.c_str());
    const auto& bt = ctx.state.last_throw_backtrace.get();
    for (size_t i = 0; i < bt.size() && i < 6; i++) {
      NESTVM_VERBOSE_LOGI("NestVmInflate", "  F2ex at %s", bt[i].c_str());
    }
  }
#endif
  return out;
}

bool AddChild(InflateContext& ctx, VObject* parent, VObject* child) {
  if (parent == nullptr || child == nullptr) return false;
  if (!IsViewGroupClass(parent->klass)) return false;
  Value args[2] = {};
  args[0].ref = child;
  size_t count = 1;
  if (VField* params = FindFieldInChain(child->klass, "mLayoutParams")) {
    args[1].ref = GetRefField(child, params->offset);
    if (args[1].ref != nullptr) count = 2;
  }
  Value ignored{};
  return InvokeVirtualByName(
      ctx.state, parent, "addView",
      count == 2
          ? std::vector<std::string>{"Landroid/view/View;",
                                     "Landroid/view/ViewGroup$LayoutParams;"}
          : std::vector<std::string>{"Landroid/view/View;"},
      "V", args, count, &ignored);
}

// ConstraintLayout 的 mConstraintHelpers 由其 onViewAdded 维护；VM 中该虚
// 回调链未把 helper 收进列表（helpers=0），Barrier 之类 helper 因此不参与
// 求解。这里在 addView 之后直接按 AOSP 语义注册：validateParams 绑定
// LP.widget，置 isHelper，并加入 mConstraintHelpers。
void EnsureConstraintHelperRegistered(InflateContext& ctx, VObject* parent, VObject* child) {
  if (parent == nullptr || child == nullptr || parent->klass == nullptr ||
      child->klass == nullptr) return;
  if (parent->klass->descriptor.find("constraintlayout/widget/ConstraintLayout;") ==
      std::string::npos) return;
  // VM 的虚派发未命中 ConstraintLayout.onViewAdded（其 mChildrenByIds/
  // mConstraintHelpers 均为空），这里按 AOSP onViewAdded 语义补齐：
  // mChildrenByIds.put(id, child) + mDirtyHierarchy=true。
  int32_t cid = -1;
  if (VField* idf = FindFieldInChain(child->klass, "mId")) cid = GetIField(child, idf->offset);
  if (cid != -1) {
    if (VField* mf = FindFieldInChain(parent->klass, "mChildrenByIds")) {
      ObjHeader* map = GetRefField(parent, mf->offset);
      if (map != nullptr) {
        Value av[2] = {};
        av[0].i = cid;
        av[1].ref = reinterpret_cast<ObjHeader*>(child);
        if (!InvokeVirtualByName(ctx.state, reinterpret_cast<VObject*>(map), "put",
                                 {"I", "Ljava/lang/Object;"}, "V", av, 2, nullptr)) {
          ctx.state.ClearException();
        }
      }
    }
  }
  if (VField* df = FindFieldInChain(parent->klass, "mDirtyHierarchy")) {
    SetIField(parent, df->offset, 1);
  }
  const std::string& cd = child->klass->descriptor;
  if (cd.find("constraintlayout/widget/ConstraintHelper;") == std::string::npos &&
      cd.find("constraintlayout/widget/Barrier;") == std::string::npos &&
      cd.find("constraintlayout/widget/Group;") == std::string::npos &&
      cd.find("constraintlayout/widget/Flow;") == std::string::npos) return;
  Value rv{};
  if (!InvokeVirtualByName(ctx.state, child, "validateParams", {}, "V", nullptr, 0, &rv)) {
    ctx.state.ClearException();
  }
  if (VField* lpf = FindFieldInChain(child->klass, "mLayoutParams")) {
    VObject* lp = reinterpret_cast<VObject*>(GetRefField(child, lpf->offset));
    if (lp != nullptr) SetIntFieldByName(lp, "isHelper", 1);
  }
  if (VField* hf = FindFieldInChain(parent->klass, "mConstraintHelpers")) {
    ObjHeader* hlist = GetRefField(parent, hf->offset);
    if (hlist != nullptr) {
      Value av[1] = {};
      av[0].ref = reinterpret_cast<ObjHeader*>(child);
      if (!InvokeVirtualByName(ctx.state, reinterpret_cast<VObject*>(hlist), "add",
                               {"Ljava/lang/Object;"}, "Z", av, 1, nullptr)) {
        ctx.state.ClearException();
      }
    }
  }
}

// parent = attach 父容器（nullptr = 不挂载）；lp_root = 根 View 的
// LayoutParams 生成者（AOSP LayoutInflater: attachToRoot=false 且 root != null
// 时，根仍用 root.generateLayoutParams(attrs) 产 LP；此前直接丢 root 导致
// 根 LP 退化为兜底 LinearLayout.LayoutParams → 强类型父容器 CCE）。
bool InflateLayout(InflateContext& ctx, uint32_t layout_res_id, VObject* parent,
                   VObject* lp_root, VObject** out_root, LayoutOverrides* out_overrides);

// 事件流 -> View 树；parent != nullptr 时挂到 parent 下。
bool InflateEvents(InflateContext& ctx, const std::vector<apk::XmlResEvent>& events,
                   VObject* parent, VObject* lp_root, VObject** out_root,
                   LayoutOverrides* out_overrides) {
  struct Frame {
    VObject* view = nullptr;
    bool container = false;
    bool created = false;
    // 该节点是否因「tag 找不到类」被近似成 LinearLayout（见 WidgetDescriptorForTag）。
    // 子项 0dp 的折算只看父容器是否为近似容器：真实 ConstraintLayout 的 0dp
    // 是 MATCH_CONSTRAINT，必须原样交给 guest solver。
    bool approx = false;
  };
  std::vector<Frame> stack;
  VObject* root = nullptr;
  LayoutOverrides root_ov;

  for (const auto& ev : events) {
    if (ev.type == apk::XmlResEvent::kStartTag) {
      if (ev.name == "merge") {
        // AOSP LayoutInflater：<merge/> 只允许作为「带根容器的 attachToRoot」
        // 的根；不产生节点，子 View 直接挂到当前容器（含 <include> 场景）。
        VObject* container = parent;
        for (auto it = stack.rbegin(); it != stack.rend(); ++it) {
          if (it->view != nullptr) {
            container = it->view;
            break;
          }
        }
        if (container == nullptr) {
          ctx.error = "inflate: <merge /> requires a valid ViewGroup root";
          ctx.state.ThrowNew("Ljava/lang/RuntimeException;",
                             "inflate: <merge /> requires a valid ViewGroup root");
          return false;
        }
        stack.push_back(Frame{container, false, false});
        continue;
      }
      if (ev.name == "include") {
        // <include layout="@layout/x"/>：嵌套布局文件挂到当前容器。
        uint32_t nested = 0;
        LayoutOverrides inc_ov;
        for (const auto& attr : ev.attrs) {
          std::string_view name = AttrName(attr);
          if (name == "layout") {
            ResolvedValue v;
            if (ResolveAttrValue(ctx, attr, &v) &&
                (v.type == kValueReference || v.type == kValueDynamicReference)) {
              nested = attr.value_data;
            } else {
              nested = attr.value_data;  // 直接引用 id
            }
          } else if (ParseRelativeRuleAttr(ctx, attr, name, &inc_ov)) {
          } else if (name == "layout_width") {
            ResolveSizeValue(ctx, attr, &inc_ov.width);
            inc_ov.has_width = true;
            inc_ov.any = true;
          } else if (name == "layout_height") {
            ResolveSizeValue(ctx, attr, &inc_ov.height);
            inc_ov.has_height = true;
            inc_ov.any = true;
          } else if (name == "layout_weight") {
            float w = 0.0f;
            if (ResolveFloatValue(ctx, attr, &w)) {
              inc_ov.weight = w;
              inc_ov.has_weight = true;
              inc_ov.any = true;
            }
          } else if (name == "layout_gravity") {
            inc_ov.layout_gravity = ResolveIntValue(ctx, attr, 0);
            if (inc_ov.layout_gravity == 0 && !attr.value.empty()) {
              inc_ov.layout_gravity = ParseGravityString(attr.value);
            }
            inc_ov.has_layout_gravity = true;
            inc_ov.any = true;
          } else if (name == "id") {
            // AOSP <include android:id> 覆盖被包含布局根的 id（常见于模板根/占位）。
            int32_t id = 0;
            if (attr.value_type == kValueReference ||
                attr.value_type == kValueDynamicReference) {
              id = static_cast<int32_t>(attr.value_data);
            } else {
              id = ResolveIntValue(ctx, attr, 0);
            }
            if (id != 0) inc_ov.id = id;
          } else if (name == "visibility") {
            // <include> 的 visibility 作用于被包含布局根（AOSP inflate 语义）。
            int32_t vis = ResolveIntValue(ctx, attr, 0);
            inc_ov.visibility = vis == 1 ? 4 : vis == 2 ? 8 : 0;
            inc_ov.any = true;
          } else if (name == "layout_marginTop") {
            float px = 0;
            if (ResolveDimensionPx(ctx, attr, &px)) {
              inc_ov.margin_top = static_cast<int32_t>(std::lround(px));
              inc_ov.has_margin_top = true;
              inc_ov.any = true;
            }
          } else if (name == "layout_marginBottom") {
            float px = 0;
            if (ResolveDimensionPx(ctx, attr, &px)) {
              inc_ov.margin_bottom = static_cast<int32_t>(std::lround(px));
              inc_ov.has_margin_bottom = true;
              inc_ov.any = true;
            }
          } else if (name == "layout_marginLeft" || name == "layout_marginStart") {
            float px = 0;
            if (ResolveDimensionPx(ctx, attr, &px)) {
              inc_ov.margin_left = static_cast<int32_t>(std::lround(px));
              inc_ov.has_margin_left = true;
              inc_ov.any = true;
            }
          } else if (name == "layout_marginRight" || name == "layout_marginEnd") {
            float px = 0;
            if (ResolveDimensionPx(ctx, attr, &px)) {
              inc_ov.margin_right = static_cast<int32_t>(std::lround(px));
              inc_ov.has_margin_right = true;
              inc_ov.any = true;
            }
          } else if (name == "layout_margin") {
            float px = 0;
            if (ResolveDimensionPx(ctx, attr, &px)) {
              int32_t m = static_cast<int32_t>(std::lround(px));
              inc_ov.margin_left = inc_ov.margin_top = inc_ov.margin_right = inc_ov.margin_bottom = m;
              inc_ov.has_margin_left = inc_ov.has_margin_top = inc_ov.has_margin_right = inc_ov.has_margin_bottom = true;
              inc_ov.any = true;
            }
          } else if (name == "layout_marginHorizontal") {
            float px = 0;
            if (ResolveDimensionPx(ctx, attr, &px)) {
              int32_t m = static_cast<int32_t>(std::lround(px));
              inc_ov.margin_left = inc_ov.margin_right = m;
              inc_ov.has_margin_left = inc_ov.has_margin_right = true;
              inc_ov.any = true;
            }
          } else if (name == "layout_marginVertical") {
            float px = 0;
            if (ResolveDimensionPx(ctx, attr, &px)) {
              int32_t m = static_cast<int32_t>(std::lround(px));
              inc_ov.margin_top = inc_ov.margin_bottom = m;
              inc_ov.has_margin_top = inc_ov.has_margin_bottom = true;
              inc_ov.any = true;
            }
          } else if (name.rfind("layout_goneMargin", 0) == 0) {
            if (const char* df = ConstraintDimField(name)) {
              float px = 0;
              if (ResolveDimensionPx(ctx, attr, &px)) {
                inc_ov.constraint_ints.emplace_back(
                    df, static_cast<int32_t>(std::lround(px)));
                inc_ov.any = true;
              }
            }
          } else if (name.rfind("layout_constraint", 0) == 0) {
            // AOSP <include> 的 layout_* 覆盖作用于被包含布局根；约束属性同样
            // 必须落根 LP（否则 include 根脱离约束，被摆到父容器原点——底部
            // 面板压到顶部按钮/标题上的根因）。
            if (const char* f = ConstraintIntField(name)) {
              int32_t v = 0;
              if (ResolveConstraintTarget(ctx, attr, &v)) {
                inc_ov.constraint_ints.emplace_back(f, v);
              }
              inc_ov.any = true;
            } else if (const char* df = ConstraintDimField(name)) {
              float px = 0;
              if (ResolveDimensionPx(ctx, attr, &px)) {
                inc_ov.constraint_ints.emplace_back(
                    df, static_cast<int32_t>(std::lround(px)));
                inc_ov.any = true;
              }
            } else if (const char* ff = ConstraintFloatField(name)) {
              float f = 0;
              if (ResolveFloatValue(ctx, attr, &f)) {
                inc_ov.constraint_floats.emplace_back(ff, f);
                inc_ov.any = true;
              }
            } else if (name == "layout_constraintDimensionRatio") {
              std::string s;
              if (ResolveStringValue(ctx, attr, &s)) {
                inc_ov.dimension_ratio = s;
                inc_ov.any = true;
              }
            }
          }
        }
        // <include> 自身占一对 start/end 事件但不产生节点：压空帧配平 end。
        stack.push_back(Frame{nullptr, false, false});
        if (nested == 0) continue;
        VObject* container = parent;
        for (auto it = stack.rbegin(); it != stack.rend(); ++it) {
          if (it->view != nullptr) {
            container = it->view;
            break;
          }
        }
        VObject* nested_root = nullptr;
        LayoutOverrides nested_ov;
        if (!InflateLayout(ctx, nested, container, container, &nested_root, &nested_ov))
          return false;
        // <include> 根为 <merge> 时 InflateLayout 返回的是承载容器本身
        // （merge 子项已直接 AddChild 到 container）；此时不能把 include 的
        // 覆盖参数写回容器，否则会把父容器自己的 LP 覆盖成 merge 的尺寸
        // （知乎登录页 bbd 根被覆盖成 WRAP_CONTENT 的根因）。
        if (nested_root != nullptr && nested_root != container) {
          LayoutOverrides effective = nested_ov;
          if (inc_ov.any) MergeIncludeOverrides(effective, inc_ov);
          SetChildLayoutParams(ctx, container, nested_root, effective, &ev.attrs);
          if (inc_ov.visibility >= 0) {
            SetIntFieldByName(nested_root, "mVisibility", inc_ov.visibility);
          }
          if (inc_ov.id != -1) {
            SetIntFieldByName(nested_root, "mId", inc_ov.id);
          }
          if (root == nullptr && container == parent) root = nested_root;
        }
        continue;
      }

      bool constraint_approx = false;
      VObject* view = nullptr;
      // AOSP LayoutInflater：<view class="..."> 是通用标签，真实类名取自
      // 无命名空间的 class 属性；必须在 Factory2/Factory 与类解析前完成替换，
      // 否则会落成默认容器，后续 findViewById 强转触发 ClassCastException。
      std::string tag_name = ev.name;
      if (tag_name == "view") {
        std::string class_name;
        bool found_class = false;
        for (const auto& attr : ev.attrs) {
          if (AttrName(attr) != "class") continue;
          if (ResolveStringValue(ctx, attr, &class_name) && !class_name.empty()) {
            tag_name = class_name;
            found_class = true;
          }
          break;
        }
        if (!found_class) {
          ctx.error = "inflate: <view> requires a class attribute";
          ctx.state.ThrowNew("Ljava/lang/RuntimeException;", ctx.error.c_str());
          return false;
        }
      }
      // AOSP LayoutInflater：构造器/Factory 的 AttributeSet 同时携带解析后的
      // style/主题链属性与 XML 显式属性（显式属性覆盖 style），供库控件构造器
      // 通过 obtainStyledAttributes 读取自定义属性（如 GridView rowHeight）。
      std::vector<apk::XmlResAttr> ctor_attrs;
      for (const auto& attr : ev.attrs) {
        if (AttrName(attr) != "style") continue;
        uint32_t resolved_style = ResolveStyleAttrId(ctx, attr);
        if (resolved_style != 0) {
          AppendStyleChainAttrs(ctx, resolved_style, &ctor_attrs);
        }
        break;
      }
      ctor_attrs.insert(ctor_attrs.end(), ev.attrs.begin(), ev.attrs.end());
      VObject* view_attr_set = BuildVmAttributeSet(ctx, ctor_attrs);
      {
        VObject* container_for_factory = nullptr;
        if (!stack.empty()) {
          container_for_factory = stack.back().view;
        } else {
          container_for_factory = lp_root != nullptr ? lp_root : parent;
        }
        if (tag_name == "fragment" && ctx.activity != nullptr) {
          // AOSP Activity 的 private factory：<fragment android:name=...>
          // 由 FragmentManager 实例化并挂接生命周期，返回承载其视图的容器。
          std::string fname;
          std::string ftag;
          int32_t fid = 0;
          for (const auto& attr : ev.attrs) {
            std::string_view an = AttrName(attr);
            if (an == "name") {
              ResolveStringValue(ctx, attr, &fname);
            } else if (an == "tag") {
              ResolveStringValue(ctx, attr, &ftag);
            } else if (an == "id") {
              if (attr.value_type == kValueReference ||
                  attr.value_type == kValueDynamicReference) {
                fid = static_cast<int32_t>(attr.value_data);
              } else {
                fid = ResolveIntValue(ctx, attr, 0);
              }
            }
          }
          if (!fname.empty()) {
            VClass* fm_cls = ctx.state.linker->FindClass("Landroid/app/FragmentManager;");
            VMethod* target = nullptr;
            if (fm_cls != nullptr &&
                ctx.state.linker->InitializeClass(fm_cls, &ctx.state)) {
              const std::vector<std::string> params = {
                  "Landroid/app/Activity;", "Ljava/lang/String;", "I",
                  "Ljava/lang/String;", "Landroid/view/LayoutInflater;",
                  "Landroid/view/ViewGroup;", "Landroid/util/AttributeSet;"};
              for (auto& m : fm_cls->direct_methods) {
                if (m.IsStatic() && m.name == "inflateFragment" &&
                    m.param_types == params) {
                  target = &m;
                  break;
                }
              }
            }
            if (target != nullptr) {
              Value av[7] = {};
              av[0].ref = reinterpret_cast<ObjHeader*>(ctx.activity);
              av[1].ref = reinterpret_cast<ObjHeader*>(
                  ctx.state.linker->AllocString(Utf8ToUtf16(fname)));
              av[2].i = fid;
              if (!ftag.empty()) {
                av[3].ref = reinterpret_cast<ObjHeader*>(
                    ctx.state.linker->AllocString(Utf8ToUtf16(ftag)));
              }
              av[4].ref = reinterpret_cast<ObjHeader*>(ctx.inflater);
              av[5].ref = reinterpret_cast<ObjHeader*>(container_for_factory);
              av[6].ref = reinterpret_cast<ObjHeader*>(view_attr_set);
              Value rv{};
              if (InvokeMethod(ctx.state, target, av, 7, &rv) &&
                  !ctx.state.HasPendingException() && rv.ref != nullptr) {
                view = reinterpret_cast<VObject*>(rv.ref);
              } else {
                std::string ex = ctx.state.pending_exception != nullptr &&
                                         ctx.state.pending_exception->klass != nullptr
                                     ? ctx.state.pending_exception->klass->descriptor
                                     : "no-result";
                ctx.state.ClearException();
                NESTVM_VERBOSE_LOGI("NestVmInflate",
                                    "fragment inflate failed name=%s ex=%s",
                                    fname.c_str(), ex.c_str());
              }
            }
          }
        }
        if (view == nullptr) {
          // AOSP createView 顺序：Factory2/Factory 优先（tag 替换面——TextView →
          // ZHTextView 等），工厂未处理再走类解析。
          view = TryCreateViaFactory(ctx, container_for_factory, tag_name, view_attr_set);
        }
      }
      if (view == nullptr) {
        std::string descriptor = WidgetDescriptorForTag(tag_name, &constraint_approx);
        VClass* klass = nullptr;
        if (!descriptor.empty()) {
          klass = ctx.state.linker->FindClass(descriptor);
        } else {
          // AOSP 语义：优先实例化布局 XML 指定的真实类。ConstraintLayout 等
          // 容器只有在类确实不可用时才近似为 LinearLayout——否则 app 侧
          // findViewById 的强转（ConstraintLayout）会 CCE，且约束布局语义
          // 完全丢失（0dp/约束边距）。未知 tag 同样走通用容器承载。
          klass = FindGuestClass(ctx.state, ctx.activity, tag_name);
          if (klass == nullptr) {
            constraint_approx = true;
          }
        }
        if (klass == nullptr) klass = ctx.state.linker->FindClass("Landroid/widget/LinearLayout;");
        view = NewView(ctx, klass, view_attr_set);
      }
      if (view == nullptr) {
        ctx.error = "inflate: cannot instantiate " + tag_name;
        return false;
      }
      if (constraint_approx) SetIntFieldByName(view, "mOrientation", 1);  // VERTICAL

      // ---- 属性映射 ----
      LayoutOverrides ov;
      const bool parent_approx = !stack.empty() && stack.back().approx;
      const bool tab_layout_class = IsTabLayoutClass(view->klass);
      // ConstraintHelper（Barrier/Group 等）：referenced ids、barrierDirection 由
      // 构造器从 TypedArray 读取；VM 的 obtainStyledAttributes 返回空数组，
      // 这里把 XML 值直接落到 guest 字段。mReferenceIds 由 onAttachedToWindow
      // 再次 setIds 解析（此时父容器已挂上，可按子 view id 反查资源名）。
      const bool constraint_helper =
          view->klass != nullptr &&
          (view->klass->descriptor.find("constraintlayout/widget/ConstraintHelper;") != std::string::npos ||
           view->klass->descriptor.find("constraintlayout/widget/Barrier;") != std::string::npos ||
           view->klass->descriptor.find("constraintlayout/widget/Group;") != std::string::npos ||
           view->klass->descriptor.find("constraintlayout/widget/Flow;") != std::string::npos);
      std::vector<apk::XmlResAttr> explicit_attrs = ev.attrs;
      uint32_t style_id = 0;
      for (const auto& attr : explicit_attrs) {
        if (AttrName(attr) == "style") {
          style_id = ResolveStyleAttrId(ctx, attr);
          if (style_id != 0) break;
        }
      }
      std::vector<apk::XmlResAttr> style_attrs;
      AppendStyleChainAttrs(ctx, style_id, &style_attrs);
      // android:textAppearance：按 AOSP 语义展开 TextAppearance 样式链，
      // 仅提取文字属性并置于显式属性之前（显式属性最高优先级）。
      std::vector<apk::XmlResAttr> appearance_attrs;
      auto is_text_appearance_attr = [](std::string_view name) {
        return name == "textSize" || name == "textColor" ||
               name == "textColorHint" || name == "textStyle" ||
               name == "fontFamily" || name == "textAllCaps" ||
               name == "letterSpacing" || name == "textFontWeight" ||
               name == "fontWeight" || name == "lineHeight" ||
               name == "includeFontPadding" || name == "lineSpacingExtra" ||
               name == "lineSpacingMultiplier";
      };
      auto append_text_appearance = [&](const std::vector<apk::XmlResAttr>& source) {
        for (const auto& attr : source) {
          if (AttrName(attr) != "textAppearance") continue;
          if (attr.value_type != kValueReference &&
              attr.value_type != kValueDynamicReference) continue;
          uint32_t appearance_id = attr.value_data;
          if (appearance_id == 0) continue;
          std::vector<const apk::StyleLookup*> levels;
          for (int depth = 0; depth < 32 && appearance_id != 0; ++depth) {
            std::string ignored;
            const apk::StyleLookup* style = LookupStyleInChain(ctx, appearance_id, &ignored);
            if (style == nullptr) break;
            levels.push_back(style);
            appearance_id = style->parent;
          }
          for (auto level = levels.rbegin(); level != levels.rend(); ++level) {
            for (const auto& item : (*level)->items) {
              apk::XmlResAttr a;
              a.res_id = item.name;
              a.value_type = item.type;
              a.value_data = item.data;
              a.value = item.string;
              if (is_text_appearance_attr(AttrName(a))) {
                appearance_attrs.push_back(std::move(a));
              }
            }
          }
        }
      };
      append_text_appearance(explicit_attrs);
      append_text_appearance(style_attrs);
      std::vector<apk::XmlResAttr> attrs;
      attrs.reserve(appearance_attrs.size() + style_attrs.size() + explicit_attrs.size());
      attrs.insert(attrs.end(), appearance_attrs.begin(), appearance_attrs.end());
      attrs.insert(attrs.end(), style_attrs.begin(), style_attrs.end());
      attrs.insert(attrs.end(), explicit_attrs.begin(), explicit_attrs.end());
      // TextView compound drawables（AOSP TextView 构造器解析的属性面；VM 的
      // inflater 传 AttributeSet=null 给构造器，这里按 XML 属性统一落到
      // TextView 的 setCompoundDrawables* / setCompoundDrawablePadding）。
      int32_t cd_start = 0, cd_end = 0, cd_left = 0, cd_right = 0;
      int32_t cd_top = 0, cd_bottom = 0, cd_padding = -1, cd_tint = 0;
      bool cd_has_relative = false;
      for (const auto& a : attrs) {
        std::string_view n = AttrName(a);
        if (n == "drawableStart" || n == "drawableEnd") cd_has_relative = true;
      }
      auto call_compound = [&](const char* method, int32_t a0, int32_t a1,
                               int32_t a2, int32_t a3) {
        Value args[4] = {};
        args[0].i = a0;
        args[1].i = a1;
        args[2].i = a2;
        args[3].i = a3;
        nestvm::runtime::VirtualCallPolicy policy;
        policy.throw_on_null = false;
        policy.missing_method = nestvm::runtime::VirtualCallFailure::kReturnFalse;
        nestvm::runtime::InvokeVirtualByName(
            ctx.state, view, method, {"I", "I", "I", "I"}, "V", args, 4,
            nullptr, policy);
      };
      for (const auto& attr : attrs) {
        std::string_view name = AttrName(attr);
        if (name.empty()) continue;
        if (name == "id") {
          // android:id 的 typed data 即 id 资源 id（TYPE_REFERENCE），不解析链
          // （id 资源无值语义；AOSP View.mID 存资源 id）。
          SetIntFieldByName(view, "mId", static_cast<int32_t>(attr.value_data));
          nestvm::runtime::SyncHostViewId(
              view, static_cast<int32_t>(attr.value_data));
        } else if (name == "tag") {
          // android:tag：AOSP View 构造器把 XML 字符串 tag 落到 mTag；
          // DataBindingUtil.bind(root) 等框架语义依赖 root.getTag() 标签
          // （如 "layout/<binding_name>"）发现 binding layout。
          std::string tag;
          if (ResolveStringValue(ctx, attr, &tag)) {
            VString* tag_str =
                ctx.state.linker->AllocString(Utf8ToUtf16(tag));
            if (tag_str != nullptr) {
              Value arg{};
              arg.ref = reinterpret_cast<ObjHeader*>(tag_str);
              nestvm::runtime::VirtualCallPolicy policy;
              policy.throw_on_null = false;
              policy.missing_method =
                  nestvm::runtime::VirtualCallFailure::kReturnFalse;
              nestvm::runtime::InvokeVirtualByName(
                  ctx.state, view, "setTag", {"Ljava/lang/Object;"}, "V",
                  &arg, 1, nullptr, policy);
            }
          }
        } else if (name == "text") {
          std::string s;
          if (ResolveStringValue(ctx, attr, &s)) {
            // C5：不写 mText 字段，走 guest/桥接的 setText(CharSequence)。
            VString* text = ctx.state.linker->AllocString(Utf8ToUtf16(s));
            if (text != nullptr) {
              Value arg{};
              arg.ref = reinterpret_cast<ObjHeader*>(text);
              nestvm::runtime::VirtualCallPolicy policy;
              policy.throw_on_null = false;
              policy.missing_method =
                  nestvm::runtime::VirtualCallFailure::kReturnFalse;
              nestvm::runtime::InvokeVirtualByName(
                  ctx.state, view, "setText", {"Ljava/lang/CharSequence;"},
                  "V", &arg, 1, nullptr, policy);
            }
          }
        } else if (name == "firstDayOfWeek" || name == "shownWeekCount" ||
                   name == "showWeekNumber") {
          int32_t v = ResolveIntValue(ctx, attr, -1);
          if (v >= 0) {
            const char* field = name == "firstDayOfWeek" ? "mFirstDayOfWeek"
                                : name == "showWeekNumber" ? "mShowWeekNumber"
                                                           : "mShownWeekCount";
            if (FindFieldInChain(view->klass, field) != nullptr) {
              SetIntFieldByName(view, field, v);
            }
          }
        } else if (name == "selectedWeekBackgroundColor" ||
                   name == "focusedMonthDateColor" ||
                   name == "unfocusedMonthDateColor") {
          int32_t color = 0;
          if (ResolveColorValue(ctx, attr, &color)) {
            const char* field = name == "selectedWeekBackgroundColor"
                                    ? "mSelectedWeekBackgroundColor"
                                : name == "focusedMonthDateColor"
                                    ? "mFocusedMonthDateColor"
                                    : "mUnfocusedMonthDateColor";
            if (FindFieldInChain(view->klass, field) != nullptr) {
              SetIntFieldByName(view, field, color);
            }
          }
        } else if (name == "selectedDateVerticalBar") {
          int32_t color = 0;
          bool ok = false;
          if (attr.value_type == kValueReference ||
              attr.value_type == kValueDynamicReference) {
            ok = ResolveDrawableSolidColorAttr(ctx, attr.value_data, &color);
          }
          if (!ok) ok = ResolveColorValue(ctx, attr, &color);
          if (ok && FindFieldInChain(view->klass, "mSelectedDateVerticalBarColor") != nullptr) {
            SetIntFieldByName(view, "mSelectedDateVerticalBarColor", color);
          }
        } else if (name == "weekDayTextAppearance" || name == "dateTextAppearance") {
          uint32_t style_id = ResolveStyleAttrId(ctx, attr);
          int32_t color = 0;
          if (style_id != 0 &&
              ResolveStyleColorAttr(ctx, style_id, 0x01010098u, &color)) {
            const char* field = name == "weekDayTextAppearance" ? "mWeekDayTextColor"
                                                                 : "mDateTextColor";
            if (FindFieldInChain(view->klass, field) != nullptr) {
              SetIntFieldByName(view, field, color);
            }
          }
        } else if (name == "textOn" || name == "textOff") {
          std::string s;
          if (ResolveStringValue(ctx, attr, &s)) {
            VString* text = ctx.state.linker->AllocString(Utf8ToUtf16(s));
            if (text != nullptr) {
              Value arg{};
              arg.ref = reinterpret_cast<ObjHeader*>(text);
              nestvm::runtime::VirtualCallPolicy policy;
              policy.throw_on_null = false;
              policy.missing_method =
                  nestvm::runtime::VirtualCallFailure::kReturnFalse;
              nestvm::runtime::InvokeVirtualByName(
                  ctx.state, view,
                  name == "textOn" ? "setTextOn" : "setTextOff",
                  {"Ljava/lang/CharSequence;"}, "V", &arg, 1, nullptr, policy);
            }
          }
        } else if (name == "textSize") {
          float px = 0;
          if (ResolveDimensionPx(ctx, attr, &px)) {
            // AOSP TextView 构造器读取 textSize 走 TypedArray.getDimensionPixelSize：
            // 14sp@187dpi = 16.36px 会四舍五入成 16px（18sp 21.04 -> 21px），
            // 否则字体度量取整多 1px，小字号 label 高度偏高、后续控件逐段下移。
            int pxInt = static_cast<int>(px + 0.5f);
            if (pxInt == 0 && px > 0.f) pxInt = 1;
            Value args[2];
            args[0].i = 0;  // TypedValue.COMPLEX_UNIT_PX
            args[1].f = static_cast<float>(pxInt);
            nestvm::runtime::VirtualCallPolicy policy;
            policy.throw_on_null = false;
            policy.missing_method =
                nestvm::runtime::VirtualCallFailure::kReturnFalse;
            nestvm::runtime::InvokeVirtualByName(
                ctx.state, view, "setTextSize", {"I", "F"}, "V", args, 2,
                nullptr, policy);
          }
        } else if (name == "textColor") {
          int32_t color = 0;
          nestvm::runtime::VirtualCallPolicy policy;
          policy.throw_on_null = false;
          policy.missing_method =
              nestvm::runtime::VirtualCallFailure::kReturnFalse;
          if (ResolveColorValue(ctx, attr, &color)) {
            Value args[1];
            args[0].i = color;
            nestvm::runtime::InvokeVirtualByName(
                ctx.state, view, "setTextColor", {"I"}, "V", args, 1, nullptr,
                policy);
          } else if (attr.value_type == kValueReference ||
                     attr.value_type == kValueDynamicReference) {
            // AOSP TextView 构造器：textColor 引用走 Resources.getColorStateList，
            // 再 setTextColor(ColorStateList) 按状态取色。selector 无法按单色值
            // 解析（ResolveColorValue 落空）时此前直接忽略 → 文字回落到默认黑，
            // 例如禁用态白字的按钮。
            Value res_out{};
            if (nestvm::runtime::InvokeVirtualByName(
                    ctx.state, view, "getResources", {},
                    "Landroid/content/res/Resources;", nullptr, 0, &res_out,
                    policy) && res_out.ref != nullptr) {
              Value csl_args[1] = {};
              csl_args[0].i = static_cast<int32_t>(attr.value_data);
              Value csl_out{};
              if (nestvm::runtime::InvokeVirtualByName(
                      ctx.state,
                      reinterpret_cast<VObject*>(res_out.ref),
                      "getColorStateList", {"I"},
                      "Landroid/content/res/ColorStateList;", csl_args, 1,
                      &csl_out, policy) && csl_out.ref != nullptr) {
                Value set_arg{};
                set_arg.ref = csl_out.ref;
                nestvm::runtime::InvokeVirtualByName(
                    ctx.state, view, "setTextColor",
                    {"Landroid/content/res/ColorStateList;"}, "V", &set_arg, 1,
                    nullptr, policy);
              }
            }
            ctx.state.ClearException();
          }
        } else if (name == "hint") {
          std::string s;
          const bool rok = ResolveStringValue(ctx, attr, &s);
          if (rok) {
            VString* hint = ctx.state.linker->AllocString(Utf8ToUtf16(s));
            if (hint != nullptr) {
              Value arg{};
              arg.ref = reinterpret_cast<ObjHeader*>(hint);
              nestvm::runtime::VirtualCallPolicy policy;
              policy.throw_on_null = false;
              policy.missing_method =
                  nestvm::runtime::VirtualCallFailure::kReturnFalse;
              nestvm::runtime::InvokeVirtualByName(
                  ctx.state, view, "setHint", {"Ljava/lang/CharSequence;"}, "V",
                  &arg, 1, nullptr, policy);
            }
          }
        } else if (name == "textColorHint") {
          int32_t color = 0;
          if (ResolveColorValue(ctx, attr, &color)) {
            Value arg{};
            arg.i = color;
            nestvm::runtime::VirtualCallPolicy policy;
            policy.throw_on_null = false;
            policy.missing_method =
                nestvm::runtime::VirtualCallFailure::kReturnFalse;
            nestvm::runtime::InvokeVirtualByName(
                ctx.state, view, "setHintTextColor", {"I"}, "V", &arg, 1,
                nullptr, policy);
          }
        } else if (name == "textStyle") {
          int32_t style = static_cast<int32_t>(attr.value_data);
          if (style == 0) style = ResolveIntValue(ctx, attr, 0);
          if (style == 0 && !attr.value.empty()) {
            if (attr.value.find("bold") != std::string::npos) style |= 1;
            if (attr.value.find("italic") != std::string::npos) style |= 2;
          }
          if (style != 0) {
            SetViewTextStyle(ctx.state, view, style);
            nestvm::runtime::SyncHostTextStyle(view, style);
            // AOSP TextView 构造器走 setTypeface(Typeface, style)：guest 画笔
            // 同步粗体/斜体，measureText/折行宽度才能与宿主渲染一致（缺此
            // 步粗体标题测得偏窄 2px，末尾字符被裁）。
            Value style_args[2] = {};
            style_args[0].ref = nullptr;
            style_args[1].i = style;
            nestvm::runtime::VirtualCallPolicy sp;
            sp.throw_on_null = false;
            sp.missing_method = nestvm::runtime::VirtualCallFailure::kReturnFalse;
            nestvm::runtime::InvokeVirtualByName(
                ctx.state, view, "setTypeface",
                {"Landroid/graphics/Typeface;", "I"}, "V", style_args, 2,
                nullptr, sp);
          }
        } else if (name == "fontFamily") {
          std::string family;
          if (ResolveStringValue(ctx, attr, &family)) SetViewFontFamily(ctx.state, view, family);
        } else if (name == "minHeight") {
          float px = 0;
          if (ResolveDimensionPx(ctx, attr, &px)) {
            SetIntFieldByName(view, "mMinimumHeight",
                              static_cast<int32_t>(std::lround(px)));
          }
        } else if (name == "minWidth") {
          float px = 0;
          if (ResolveDimensionPx(ctx, attr, &px)) {
            SetIntFieldByName(view, "mMinimumWidth",
                              static_cast<int32_t>(std::lround(px)));
          }
        } else if (name == "maxLines") {
          int32_t max_lines = ResolveIntValue(ctx, attr, 0);
          if (max_lines > 0) SetIntFieldByName(view, "mMaxLines", max_lines);
        } else if (name == "singleLine") {
          if (ResolveIntValue(ctx, attr, 0) != 0) SetIntFieldByName(view, "mMaxLines", 1);
        } else if (name == "lineSpacingMultiplier") {
          float multiplier = 1.0f;
          if (ResolveFloatValue(ctx, attr, &multiplier)) {
            SetViewLineSpacing(ctx.state, view,
                               GetViewLineSpacingExtra(ctx.state, view), multiplier);
            Value sp_args[2] = {};
            sp_args[0].f = GetViewLineSpacingExtra(ctx.state, view);
            sp_args[1].f = multiplier;
            nestvm::runtime::VirtualCallPolicy sp;
            sp.throw_on_null = false;
            sp.missing_method = nestvm::runtime::VirtualCallFailure::kReturnFalse;
            nestvm::runtime::InvokeVirtualByName(
                ctx.state, view, "setLineSpacing", {"F", "F"}, "V", sp_args, 2,
                nullptr, sp);
          }
        } else if (name == "lineSpacingExtra") {
          float extra = 0.0f;
          if (ResolveDimensionPx(ctx, attr, &extra)) {
            SetViewLineSpacing(ctx.state, view, extra,
                               GetViewLineSpacingMultiplier(ctx.state, view));
            Value sp_args[2] = {};
            sp_args[0].f = extra;
            sp_args[1].f = GetViewLineSpacingMultiplier(ctx.state, view);
            nestvm::runtime::VirtualCallPolicy sp;
            sp.throw_on_null = false;
            sp.missing_method = nestvm::runtime::VirtualCallFailure::kReturnFalse;
            nestvm::runtime::InvokeVirtualByName(
                ctx.state, view, "setLineSpacing", {"F", "F"}, "V", sp_args, 2,
                nullptr, sp);
          }
        } else if (name == "letterSpacing") {
          float spacing = 0.0f;
          if (ResolveFloatValue(ctx, attr, &spacing)) {
            SetViewLetterSpacing(ctx.state, view, spacing);
          }
        } else if (name == "includeFontPadding") {
          bool include = ResolveIntValue(ctx, attr, 1) != 0;
          SetViewIncludeFontPadding(ctx.state, view, include);
          SetIntFieldByName(view, "mIncludeFontPadding", include ? 1 : 0);
        } else if (name == "textFontWeight" || name == "fontWeight") {
          int32_t weight = ResolveIntValue(ctx, attr, 400);
          int32_t style = GetViewTextStyle(ctx.state, view);
          if (weight >= 600) style |= 1;
          else if (weight >= 500) style |= 4;
          if (style != 0) {
            SetViewTextStyle(ctx.state, view, style);
            nestvm::runtime::SyncHostTextStyle(view, style);
            Value style_args[2] = {};
            style_args[0].ref = nullptr;
            style_args[1].i = style;
            nestvm::runtime::VirtualCallPolicy sp;
            sp.throw_on_null = false;
            sp.missing_method = nestvm::runtime::VirtualCallFailure::kReturnFalse;
            nestvm::runtime::InvokeVirtualByName(
                ctx.state, view, "setTypeface",
                {"Landroid/graphics/Typeface;", "I"}, "V", style_args, 2,
                nullptr, sp);
          }
        } else if (name == "textAllCaps") {
          // android:textAllCaps：由反射的 setAllCaps(boolean) 施加到 guest 视图上
          // （放置期在 Text 之后，故会覆盖 Button 的默认 true）。
          int32_t allCaps = ResolveIntValue(ctx, attr, 0) != 0 ? 1 : 0;
          Value args[1];
          args[0].i = allCaps;
          nestvm::runtime::VirtualCallPolicy policy;
          policy.throw_on_null = false;
          policy.missing_method =
              nestvm::runtime::VirtualCallFailure::kReturnFalse;
          nestvm::runtime::InvokeVirtualByName(
              ctx.state, view, "setAllCaps", {"Z"}, "V", args, 1, nullptr,
              policy);
        } else if (name == "backgroundTint") {
          int32_t color = 0;
          if (ResolveColorValue(ctx, attr, &color)) SetViewBackgroundTint(ctx.state, view, color);
        } else if (name == "background") {
          int32_t color = 0;
          if (ResolveColorValue(ctx, attr, &color)) {
            SetIntFieldByName(view, "mBackgroundColor", color);
          } else if (attr.value_type == kValueReference ||
                     attr.value_type == kValueDynamicReference) {
            SetViewBackgroundResource(ctx.state, view,
                                      static_cast<int32_t>(attr.value_data));
            Value arg{};
            arg.i = static_cast<int32_t>(attr.value_data);
            nestvm::runtime::VirtualCallPolicy policy;
            policy.throw_on_null = false;
            policy.missing_method =
                nestvm::runtime::VirtualCallFailure::kReturnFalse;
            nestvm::runtime::InvokeVirtualByName(
                ctx.state, view, "setBackgroundResource", {"I"}, "V", &arg, 1,
                nullptr, policy);
          }
        } else if (name == "tint" || name == "tintColor") {
          int32_t color = 0;
          if (ResolveColorValue(ctx, attr, &color) && color != 0) {
            SetIntFieldByName(view, "mImageTintColor", color);
            Value arg{};
            arg.i = color;
            nestvm::runtime::VirtualCallPolicy policy;
            policy.throw_on_null = false;
            policy.missing_method =
                nestvm::runtime::VirtualCallFailure::kReturnFalse;
            nestvm::runtime::InvokeVirtualByName(
                ctx.state, view, "setColorFilter", {"I"}, "V", &arg, 1, nullptr,
                policy);
          }
        } else if (name == "drawableStart" || name == "drawableLeft" ||
                   name == "drawableEnd" || name == "drawableRight" ||
                   name == "drawableTop" || name == "drawableBottom") {
          if (attr.value_type == kValueReference ||
              attr.value_type == kValueDynamicReference) {
            int32_t rid = static_cast<int32_t>(attr.value_data);
            if (name == "drawableStart") cd_start = rid;
            else if (name == "drawableEnd") cd_end = rid;
            else if (name == "drawableLeft") cd_left = rid;
            else if (name == "drawableRight") cd_right = rid;
            else if (name == "drawableTop") cd_top = rid;
            else if (name == "drawableBottom") cd_bottom = rid;
          }
        } else if (name == "button") {
          // CompoundButton（CheckBox/RadioButton/ToggleButton）android:button
          // 自定义勾选控件 drawable；AOSP 构造器按 attr 调 setButtonDrawable。
          if (attr.value_type == kValueReference ||
              attr.value_type == kValueDynamicReference) {
            int32_t rid = static_cast<int32_t>(attr.value_data);
            Value arg{};
            arg.i = rid;
            nestvm::runtime::VirtualCallPolicy policy;
            policy.throw_on_null = false;
            policy.missing_method =
                nestvm::runtime::VirtualCallFailure::kReturnFalse;
            nestvm::runtime::InvokeVirtualByName(
                ctx.state, view, "setButtonDrawable", {"I"}, "V", &arg, 1,
                nullptr, policy);
            ctx.state.ClearException();
          }
        } else if (name == "drawablePadding") {
          float px = 0;
          if (ResolveDimensionPx(ctx, attr, &px)) {
            cd_padding = static_cast<int32_t>(std::lround(px));
            Value arg{};
            arg.i = cd_padding;
            nestvm::runtime::VirtualCallPolicy policy;
            policy.throw_on_null = false;
            policy.missing_method =
                nestvm::runtime::VirtualCallFailure::kReturnFalse;
            nestvm::runtime::InvokeVirtualByName(
                ctx.state, view, "setCompoundDrawablePadding", {"I"}, "V",
                &arg, 1, nullptr, policy);
          }
        } else if (name == "drawableTint") {
          int32_t color = 0;
          if (ResolveColorValue(ctx, attr, &color)) {
            cd_tint = color;
            Value arg{};
            arg.i = color;
            nestvm::runtime::VirtualCallPolicy policy;
            policy.throw_on_null = false;
            policy.missing_method =
                nestvm::runtime::VirtualCallFailure::kReturnFalse;
            nestvm::runtime::InvokeVirtualByName(
                ctx.state, view, "setCompoundDrawableTintColor", {"I"}, "V",
                &arg, 1, nullptr, policy);
          }
        } else if (name == "src" || name == "srcCompat") {
          // ImageView/AppCompatImageView：XML 资源引用 id 走 setImageResource
          // （AOSP：Resources.getDrawable 装载真实 Drawable 并参与固有尺寸测量；
          // 同时保留资源 id 供宿主按 guest APK 资源表装载）。
          if (attr.value_type == kValueReference ||
              attr.value_type == kValueDynamicReference) {
            int32_t rid = static_cast<int32_t>(attr.value_data);
            SetIntFieldByName(view, "mImageResource", rid);
            Value arg{};
            arg.i = rid;
            nestvm::runtime::VirtualCallPolicy policy;
            policy.throw_on_null = false;
            policy.missing_method =
                nestvm::runtime::VirtualCallFailure::kReturnFalse;
            nestvm::runtime::InvokeVirtualByName(
                ctx.state, view, "setImageResource", {"I"}, "V", &arg, 1,
                nullptr, policy);
          }
        } else if (name == "padding") {
          float px = 0;
          if (ResolveDimensionPx(ctx, attr, &px)) {
            int32_t p = static_cast<int32_t>(std::lround(px));
            SetIntFieldByName(view, "mPaddingLeft", p);
            SetIntFieldByName(view, "mPaddingTop", p);
            SetIntFieldByName(view, "mPaddingRight", p);
            SetIntFieldByName(view, "mPaddingBottom", p);
            nestvm::runtime::SyncHostPadding(view, p, p, p, p);
          }
        } else if (name == "paddingLeft" || name == "paddingStart") {
          float px = 0;
          if (ResolveDimensionPx(ctx, attr, &px)) {
            SetIntFieldByName(view, "mPaddingLeft",
                              static_cast<int32_t>(std::lround(px)));
            nestvm::runtime::SyncHostPadding(
                view, IntFieldByName(view, "mPaddingLeft"),
                IntFieldByName(view, "mPaddingTop"),
                IntFieldByName(view, "mPaddingRight"),
                IntFieldByName(view, "mPaddingBottom"));
          }
        } else if (name == "paddingTop") {
          float px = 0;
          if (ResolveDimensionPx(ctx, attr, &px)) {
            SetIntFieldByName(view, "mPaddingTop",
                              static_cast<int32_t>(std::lround(px)));
            nestvm::runtime::SyncHostPadding(
                view, IntFieldByName(view, "mPaddingLeft"),
                IntFieldByName(view, "mPaddingTop"),
                IntFieldByName(view, "mPaddingRight"),
                IntFieldByName(view, "mPaddingBottom"));
          }
        } else if (name == "paddingRight" || name == "paddingEnd") {
          float px = 0;
          if (ResolveDimensionPx(ctx, attr, &px)) {
            SetIntFieldByName(view, "mPaddingRight",
                              static_cast<int32_t>(std::lround(px)));
            nestvm::runtime::SyncHostPadding(
                view, IntFieldByName(view, "mPaddingLeft"),
                IntFieldByName(view, "mPaddingTop"),
                IntFieldByName(view, "mPaddingRight"),
                IntFieldByName(view, "mPaddingBottom"));
          }
        } else if (name == "paddingBottom") {
          float px = 0;
          if (ResolveDimensionPx(ctx, attr, &px)) {
            SetIntFieldByName(view, "mPaddingBottom",
                              static_cast<int32_t>(std::lround(px)));
            nestvm::runtime::SyncHostPadding(
                view, IntFieldByName(view, "mPaddingLeft"),
                IntFieldByName(view, "mPaddingTop"),
                IntFieldByName(view, "mPaddingRight"),
                IntFieldByName(view, "mPaddingBottom"));
          }
        } else if (name == "scaleType") {
          int32_t st = -1;
          if (attr.value_type == kValueString && !attr.value.empty()) {
            static const char* kScaleNames[] = {
                "matrix", "fitXY", "fitStart", "fitCenter",
                "fitEnd", "center", "centerCrop", "centerInside"};
            for (int si = 0; si < 8; ++si) {
              if (attr.value == kScaleNames[si]) { st = si; break; }
            }
          } else {
            st = ResolveIntValue(ctx, attr, -1);
          }
          if (st >= 0 && st <= 7) {
            Value arg{};
            arg.i = st;
            nestvm::runtime::VirtualCallPolicy policy;
            policy.throw_on_null = false;
            policy.missing_method =
                nestvm::runtime::VirtualCallFailure::kReturnFalse;
            nestvm::runtime::InvokeVirtualByName(
                ctx.state, view, "setScaleTypeOrdinal", {"I"}, "V",
                &arg, 1, nullptr, policy);
          }
        } else if (name == "adjustViewBounds") {
          int32_t av = ResolveIntValue(ctx, attr, -1);
          if (av < 0 && !attr.value.empty()) av = (attr.value == "true") ? 1 : 0;
          Value arg{};
          arg.i = av != 0 ? 1 : 0;
          nestvm::runtime::VirtualCallPolicy policy;
          policy.throw_on_null = false;
          policy.missing_method = nestvm::runtime::VirtualCallFailure::kReturnFalse;
          nestvm::runtime::InvokeVirtualByName(
              ctx.state, view, "setAdjustViewBounds", {"Z"}, "V", &arg, 1,
              nullptr, policy);
        } else if (name == "maxWidth" || name == "maxHeight") {
          float px = 0;
          int32_t value = ResolveIntValue(ctx, attr, -1);
          if (ResolveDimensionPx(ctx, attr, &px)) {
            value = static_cast<int32_t>(std::lround(px));
          }
          if (value >= 0) {
            Value arg{};
            arg.i = value;
            nestvm::runtime::VirtualCallPolicy policy;
            policy.throw_on_null = false;
            policy.missing_method = nestvm::runtime::VirtualCallFailure::kReturnFalse;
            const char* setter = name == "maxWidth" ? "setMaxWidth" : "setMaxHeight";
            nestvm::runtime::InvokeVirtualByName(
                ctx.state, view, setter, {"I"}, "V", &arg, 1, nullptr, policy);
          }
        } else if (name == "gravity") {
          int32_t g = ResolveIntValue(ctx, attr, 0);
          if (g == 0 && !attr.value.empty()) g = ParseGravityString(attr.value);
          SetIntFieldByName(view, "mGravity", g);
          nestvm::runtime::SyncHostGravity(view, g);
        } else if (name == "orientation") {
          int32_t orent = ResolveIntValue(ctx, attr, 1);
          SetIntFieldByName(view, "mOrientation", orent);
        } else if (name == "clipChildren" || name == "clipToPadding") {
          // AOSP ViewGroup 构造器读取 android:clipChildren / clipToPadding，
          // 默认均为 true；关闭后子项可越出父边界绘制（如播放器时间文字、
          // 负偏移底部导航标签）。同步维护 C++ 快照状态与 guest mGroupFlags。
          int32_t cv = ResolveIntValue(ctx, attr, -1);
          if (cv < 0 && !attr.value.empty()) cv = (attr.value == "true") ? 1 : 0;
          const bool clip = cv != 0;
          if (name == "clipChildren") {
            SetViewClipChildren(ctx.state, view, clip);
            if (FindFieldInChain(view->klass, "mGroupFlags") != nullptr) {
              int32_t gf = IntFieldByName(view, "mGroupFlags");
              gf = clip ? (gf | 0x1) : (gf & ~0x1);
              SetIntFieldByName(view, "mGroupFlags", gf);
            }
          } else {
            SetViewClipToPadding(ctx.state, view, clip);
            if (FindFieldInChain(view->klass, "mGroupFlags") != nullptr) {
              int32_t gf = IntFieldByName(view, "mGroupFlags");
              gf = clip ? (gf | 0x2) : (gf & ~0x2);
              SetIntFieldByName(view, "mGroupFlags", gf);
            }
          }
        } else if (name == "fillViewport") {
          // AOSP ScrollView 构造器解析 android:fillViewport：内容不足视口时
          // 把子项高度拉伸到视口高度（weight / 底部对齐区域据此分配整屏空间）。
          SetIntFieldByName(view, "mFillViewport",
                            ResolveIntValue(ctx, attr, 0) != 0 ? 1 : 0);
        } else if (name == "weightSum") {
          float weight_sum = 0.0f;
          if (ResolveFloatValue(ctx, attr, &weight_sum)) {
            SetFloatFieldByName(view, "mWeightSum", weight_sum);
          }
        } else if (name == "focusable" || name == "focusableInTouchMode") {
          int32_t fv = ResolveIntValue(ctx, attr, -1);
          if (fv < 0 && !attr.value.empty()) fv = (attr.value == "true") ? 1 : 0;
          SetIntFieldByName(view,
                            name == "focusable" ? "mFocusable"
                                                : "mFocusableInTouchMode",
                            fv != 0 ? 1 : 0);
        } else if (name == "visibility") {
          // XML 枚举 0/1/2（visible/invisible/gone）-> View 常量 0/4/8
          // （AOSP View 构造器同映射）
          int32_t vis = ResolveIntValue(ctx, attr, 0);
          if (vis == 1) vis = 4;
          else if (vis == 2) vis = 8;
          SetIntFieldByName(view, "mVisibility", vis);
        } else if (name == "fitsSystemWindows") {
          int32_t fv = ResolveIntValue(ctx, attr, -1);
          if (fv < 0 && !attr.value.empty()) fv = (attr.value == "true") ? 1 : 0;
          SetIntFieldByName(view, "mFitsSystemWindows", fv != 0 ? 1 : 0);
        } else if (name == "focusable" || name == "focusableInTouchMode") {
          int32_t fv = ResolveIntValue(ctx, attr, -1);
          if (fv < 0 && !attr.value.empty()) fv = (attr.value == "true") ? 1 : 0;
          SetIntFieldByName(view,
                            name == "focusable" ? "mFocusable"
                                                : "mFocusableInTouchMode",
                            fv != 0 ? 1 : 0);
        } else if (name == "stretchColumns" || name == "shrinkColumns" ||
                   name == "collapseColumns") {
          // AOSP TableLayout 构造器读取 android:stretchColumns / shrinkColumns /
          // collapseColumns（如 "1"、"1,2" 或 "*"）。
          int mask = 0;
          std::string spec = attr.value;
          if (spec.empty() && attr.value_type == kValueReference) {
            ResolvedValue rv;
            if (ResolveAttrValue(ctx, attr, &rv) && rv.type == kValueString) {
              spec = rv.string;
            }
          }
          if (spec == "*") {
            mask = 0x7fffffff;
          } else if (!spec.empty()) {
            size_t pos = 0;
            while (pos <= spec.size()) {
              size_t comma = spec.find(',', pos);
              std::string part = spec.substr(pos, comma == std::string::npos
                                                     ? std::string::npos
                                                     : comma - pos);
              size_t b = part.find_first_not_of(" \t");
              size_t e = part.find_last_not_of(" \t");
              if (b != std::string::npos) {
                int col = std::atoi(part.substr(b, e - b + 1).c_str());
                if (col >= 0 && col < 31) mask |= (1 << col);
              }
              if (comma == std::string::npos) break;
              pos = comma + 1;
            }
          } else {
            int col = ResolveIntValue(ctx, attr, -1);
            if (col >= 0 && col < 31) mask |= (1 << col);
          }
          const char* field = name == "stretchColumns" ? "mStretchColumnMask"
                              : name == "shrinkColumns" ? "mShrinkColumnMask"
                                                        : "mCollapsedColumnMask";
          if (FindFieldInChain(view->klass, field) != nullptr) {
            SetIntFieldByName(view, field, mask);
          }
        } else if (name == "alpha") {
          // AOSP View 构造器读取 android:alpha（float，默认 1.0），并 clamp 到
          // [0,1]。这是视图树的合成属性：不落 mAlpha 时，XML 里 alpha=0 的
          // 引导/动画遮罩层会被当成完全不透明渲染，盖住真实内容。
          float alpha = 1.0f;
          if (ResolveFloatValue(ctx, attr, &alpha)) {
            if (alpha < 0.0f) alpha = 0.0f;
            if (alpha > 1.0f) alpha = 1.0f;
            SetFloatFieldByName(view, "mAlpha", alpha);
          }
        } else if (name == "checked") {
          int32_t checked = ResolveIntValue(ctx, attr, 0);
          SetIntFieldByName(view, "mChecked", checked);
        } else if (name == "progress") {
          int32_t progress = ResolveIntValue(ctx, attr, 0);
          SetIntFieldByName(view, "mProgress", progress);
        } else if (name == "layout" &&
                   FindFieldInChain(view->klass, "mLayoutResource") != nullptr) {
          // ViewStub android:layout is a layout resource id, not a layout
          // parameter. Keep the raw reference so ViewStub.inflate() can hand
          // it back to LayoutInflater exactly as AOSP does.
          if (attr.value_type == kValueReference ||
              attr.value_type == kValueDynamicReference) {
            SetIntFieldByName(view, "mLayoutResource",
                              static_cast<int32_t>(attr.value_data));
          }
        } else if (name == "inflatedId" &&
                   FindFieldInChain(view->klass, "mInflatedId") != nullptr) {
          if (attr.value_type == kValueReference ||
              attr.value_type == kValueDynamicReference) {
            SetIntFieldByName(view, "mInflatedId",
                              static_cast<int32_t>(attr.value_data));
          } else {
            SetIntFieldByName(view, "mInflatedId", ResolveIntValue(ctx, attr, -1));
          }
        } else if (tab_layout_class && (name == "tabPadding" || name == "tabPaddingStart" ||
                                        name == "tabPaddingEnd" || name == "tabPaddingTop" ||
                                        name == "tabPaddingBottom")) {
          // TabLayout 的 tabPadding* 由构造器经 obtainStyledAttributes 读取；
          // VM 的 AttributeSet 面尚未落地（CtxObtainStyledAttributes 返回零值
          // TypedArray），这里把 XML 维度直接落到 TabLayout 字段上（material
          // TabLayout.TabView.onMeasure 读 tabPaddingStart/End——缺省 0 会让
          // 顶部 tab 文字相接，“关注推荐热榜直播北京”挤成一条）。
          float px = 0;
          if (ResolveDimensionPx(ctx, attr, &px)) {
            int32_t pad = static_cast<int32_t>(std::lround(px));
            if (name == "tabPadding" || name == "tabPaddingStart") {
              SetIntFieldByName(view, "tabPaddingStart", pad);
            }
            if (name == "tabPadding" || name == "tabPaddingEnd") {
              SetIntFieldByName(view, "tabPaddingEnd", pad);
            }
            if (name == "tabPadding" || name == "tabPaddingTop") {
              SetIntFieldByName(view, "tabPaddingTop", pad);
            }
            if (name == "tabPadding" || name == "tabPaddingBottom") {
              SetIntFieldByName(view, "tabPaddingBottom", pad);
            }
          }
        } else if (tab_layout_class && name == "tabMinWidth") {
          float px = 0;
          if (ResolveDimensionPx(ctx, attr, &px)) {
            SetIntFieldByName(view, "requestedTabMinWidth", static_cast<int32_t>(std::lround(px)));
          }
        } else if (tab_layout_class && name == "tabMaxWidth") {
          float px = 0;
          if (ResolveDimensionPx(ctx, attr, &px)) {
            SetIntFieldByName(view, "requestedTabMaxWidth", static_cast<int32_t>(std::lround(px)));
          }
        } else if (tab_layout_class && name == "tabMode") {
          SetIntFieldByName(view, "mode", ResolveIntValue(ctx, attr, 1));
        } else if (tab_layout_class && name == "tabGravity") {
          SetIntFieldByName(view, "tabGravity", ResolveIntValue(ctx, attr, 0));
        } else if (tab_layout_class && name == "tabIndicatorFullWidth") {
          SetIntFieldByName(view, "tabIndicatorFullWidth", ResolveIntValue(ctx, attr, 1));
        } else if (constraint_helper && name == "constraint_referenced_ids") {
          std::string refs;
          bool rsv = ResolveStringValue(ctx, attr, &refs);
          if (rsv && !refs.empty()) {
            if (VField* rf = FindFieldInChain(view->klass, "mReferenceIds")) {
              VString* vs = ctx.state.linker->AllocString(Utf8ToUtf16(refs));
              SetRefField(view, rf->offset, reinterpret_cast<ObjHeader*>(vs));
            }
          }
        } else if (constraint_helper && name == "barrierDirection") {
          int32_t dir = ResolveIntValue(ctx, attr, 0);
          SetIntFieldByName(view, "mIndicatedType", dir);
          if (VField* bf = FindFieldInChain(view->klass, "mBarrier")) {
            VObject* bw = reinterpret_cast<VObject*>(GetRefField(view, bf->offset));
            if (bw != nullptr) {
              Value a[1] = {};
              a[0].i = dir;
              nestvm::runtime::VirtualCallPolicy policy;
              policy.throw_on_null = false;
              policy.missing_method = nestvm::runtime::VirtualCallFailure::kReturnFalse;
              nestvm::runtime::InvokeVirtualByName(ctx.state, bw, "E1", {"I"}, "V", a, 1,
                                                  nullptr, policy);
            }
          }
                        } else if (ParseRelativeRuleAttr(ctx, attr, name, &ov)) {
                } else if (name == "layout_width") {
          ResolveSizeValue(ctx, attr, &ov.width);
          // 只有父容器本身是「近似 LinearLayout」时才把 0dp 折算成 MATCH_PARENT；
          // 父容器是真实 ConstraintLayout 时 0dp = MATCH_CONSTRAINT，必须保留。
          if (parent_approx && ov.width == 0) ov.width = kMatchParent;
          ov.any = true;
        } else if (name == "layout_height") {
          ResolveSizeValue(ctx, attr, &ov.height);
          if (parent_approx && ov.height == 0) ov.height = kMatchParent;
          ov.any = true;
        } else if (name == "layout_weight") {
          // AOSP LinearLayout 主轴权重：0dp + weight=1 是"占满剩余空间"，
          // 缺失时 0dp 直接按 EXACTLY(0) 测量（搜索栏宽度 0 根因）。
          float w = 0.0f;
          if (ResolveFloatValue(ctx, attr, &w)) {
            ov.weight = w;
            ov.any = true;
          }
        } else if (name == "layout_gravity") {
          // Gravity 位域（BOTTOM|END 等）：落到 LayoutParams.gravity，供
          // FrameLayout/CoordinatorLayout 等容器摆放（缺失时字段为 -1，
          // 底部导航会被摆到左上）。
          ov.layout_gravity = ResolveIntValue(ctx, attr, 0);
          if (ov.layout_gravity == 0 && !attr.value.empty()) {
            ov.layout_gravity = ParseGravityString(attr.value);
          }
          ov.has_layout_gravity = true;
          if (constraint_approx) ov.any = true;
        } else if (name == "layout_behavior") {
          // CoordinatorLayout Behavior（字符串资源即行为类全名）。
          std::string s;
          if (ResolveStringValue(ctx, attr, &s) && !s.empty()) ov.behavior = s;
        } else if (name.rfind("layout_goneMargin", 0) == 0) {
          if (const char* df = ConstraintDimField(name)) {
            float px = 0;
            if (ResolveDimensionPx(ctx, attr, &px)) {
              ov.constraint_ints.emplace_back(df, static_cast<int32_t>(std::lround(px)));
              ov.any = true;
            }
          }
        } else if (name.rfind("layout_constraint", 0) == 0) {
          // ConstraintLayout 约束：generateLayoutParams(AttributeSet=null) 拿不到
          // 属性，直接把 app:layout_constraint* 落 LP 字段（androidx 字段名）。
          if (const char* f = ConstraintIntField(name)) {
            int32_t v = 0;
            if (ResolveConstraintTarget(ctx, attr, &v)) {
              ov.constraint_ints.emplace_back(f, v);
            }
          } else if (const char* df = ConstraintDimField(name)) {
            float px = 0;
            if (ResolveDimensionPx(ctx, attr, &px)) {
              ov.constraint_ints.emplace_back(df, static_cast<int32_t>(std::lround(px)));
            }
          } else if (const char* ff = ConstraintFloatField(name)) {
            float f = 0;
            if (ResolveFloatValue(ctx, attr, &f)) ov.constraint_floats.emplace_back(ff, f);
          } else if (name == "layout_constraintDimensionRatio") {
            std::string s;
            if (ResolveStringValue(ctx, attr, &s)) ov.dimension_ratio = s;
          }
        } else if (name == "layout_marginTop") {
          float px = 0;
          if (ResolveDimensionPx(ctx, attr, &px)) {
            ov.margin_top = static_cast<int32_t>(std::lround(px));
            ov.any = true;
          }
        } else if (name == "layout_marginBottom") {
          float px = 0;
          if (ResolveDimensionPx(ctx, attr, &px)) {
            ov.margin_bottom = static_cast<int32_t>(std::lround(px));
            ov.any = true;
          }
        } else if (name == "layout_marginLeft" || name == "layout_marginStart") {
          float px = 0;
          if (ResolveDimensionPx(ctx, attr, &px)) {
            ov.margin_left = static_cast<int32_t>(std::lround(px));
            ov.any = true;
          }
        } else if (name == "layout_marginRight" || name == "layout_marginEnd") {
          float px = 0;
          if (ResolveDimensionPx(ctx, attr, &px)) {
            ov.margin_right = static_cast<int32_t>(std::lround(px));
            ov.any = true;
          }
        } else if (name == "layout_marginHorizontal") {
          float px = 0;
          if (ResolveDimensionPx(ctx, attr, &px)) {
            int32_t m = static_cast<int32_t>(std::lround(px));
            ov.margin_left = ov.margin_right = m;
            ov.any = true;
          }
        } else if (name == "layout_marginVertical") {
          float px = 0;
          if (ResolveDimensionPx(ctx, attr, &px)) {
            int32_t m = static_cast<int32_t>(std::lround(px));
            ov.margin_top = ov.margin_bottom = m;
            ov.any = true;
          }
        } else if (name == "layout_margin") {
          float px = 0;
          if (ResolveDimensionPx(ctx, attr, &px)) {
            int32_t m = static_cast<int32_t>(std::lround(px));
            ov.margin_left = ov.margin_top = ov.margin_right = ov.margin_bottom = m;
            ov.any = true;
          }
        }
        // 其余（app:layout_constraint*、style、scaleType…）不解释
      }
      if (cd_start != 0 || cd_end != 0 || cd_left != 0 || cd_right != 0 ||
          cd_top != 0 || cd_bottom != 0) {
        if (cd_has_relative) {
          call_compound("setCompoundDrawablesRelativeWithIntrinsicBounds",
                        cd_start != 0 ? cd_start : cd_left, cd_top,
                        cd_end != 0 ? cd_end : cd_right, cd_bottom);
        } else {
          call_compound("setCompoundDrawablesWithIntrinsicBounds",
                        cd_left, cd_top, cd_right, cd_bottom);
        }
      }
      SetChildLayoutParams(
          ctx, stack.empty() ? (lp_root != nullptr ? lp_root : parent) : stack.back().view, view,
          ov, &attrs, view_attr_set);

      if (stack.empty()) {
        if (parent != nullptr) {
          AddChild(ctx, parent, view);
          EnsureConstraintHelperRegistered(ctx, parent, view);
        }
        root = view;
        root_ov = ov;
      } else {
        AddChild(ctx, stack.back().view, view);
        EnsureConstraintHelperRegistered(ctx, stack.back().view, view);
      }
      stack.push_back(Frame{view, IsViewGroupClass(view->klass), true, constraint_approx});
    } else if (ev.type == apk::XmlResEvent::kEndTag) {
      if (!stack.empty()) {
        Frame finished = stack.back();
        stack.pop_back();
        if (finished.created && finished.view != nullptr) {
          Value out{};
          if (!CallVirtual(ctx.state, finished.view, "onFinishInflate", {},
                           "V", nullptr, 0, &out)) {
            return false;
          }
        }
      }
    } else if (ev.type == apk::XmlResEvent::kEndDocument) {
      break;
    }
  }

  if (out_root != nullptr) *out_root = root;
  if (out_overrides != nullptr) *out_overrides = root_ov;
  return true;
}

// 读 layout 资源文件 + 解析 + 膨胀（root 挂 parent；根 LP 由 lp_root 生成）。
bool InflateLayout(InflateContext& ctx, uint32_t layout_res_id, VObject* parent,
                   VObject* lp_root, VObject** out_root, LayoutOverrides* out_overrides) {
  const ResourceSeam* seam = Seam();
  if (seam->open_resource_file == nullptr || seam->parse_xml_events == nullptr) {
    ctx.error = "inflate: resource seam not installed";
    return false;
  }
  const auto t_inf0 = std::chrono::steady_clock::now();
  std::string entry_path;
  std::vector<uint8_t> bytes;
  std::string err;
  bool opened = false;
  std::vector<std::string> chain = ResolveApkPaths(ctx.state.linker, ctx.activity);
  if (chain.empty() && !ctx.apk_path.empty()) chain.push_back(ctx.apk_path);
  for (const std::string& apk : chain) {
    if (seam->open_resource_file(apk, layout_res_id, &entry_path, &bytes, &err)) {
      opened = true;
      break;
    }
  }
  if (!opened) {
    ctx.error = "inflate: open layout 0x" + [&] {
      char buf[16];
      std::snprintf(buf, sizeof(buf), "%08x", layout_res_id);
      return std::string(buf);
    }() + " failed: " + err;
    return false;
  }
  const auto t_inf1 = std::chrono::steady_clock::now();
  std::vector<apk::XmlResEvent> events;
  if (!seam->parse_xml_events(bytes, &events, &err)) {
    ctx.error = "inflate: parse " + entry_path + " failed: " + err;
    return false;
  }
  const auto t_inf2 = std::chrono::steady_clock::now();
  if (!InflateEvents(ctx, events, parent, lp_root, out_root, out_overrides)) return false;
  const auto t_inf3 = std::chrono::steady_clock::now();
  {
    const long long total_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                                   t_inf3 - t_inf0).count();
    if (total_ms >= 60) {
      auto ms = [](std::chrono::steady_clock::time_point a,
                   std::chrono::steady_clock::time_point b) {
        return (long long)std::chrono::duration_cast<std::chrono::milliseconds>(b - a).count();
      };
      NESTVM_VERBOSE_LOGI("NestVmInflateSlow",
          "res=0x%x total=%lldms open=%lld parse=%lld build=%lld events=%zu bytes=%zu",
          layout_res_id, total_ms, ms(t_inf0, t_inf1), ms(t_inf1, t_inf2),
          ms(t_inf2, t_inf3), events.size(), bytes.size());
    }
  }
  if (out_root != nullptr && *out_root != nullptr) {
    VObject* r0 = *out_root;
    int ch = 0;
    if (VField* cf = FindFieldInChain(r0->klass, "mChildren")) {
      VArray* arr = reinterpret_cast<VArray*>(GetRefField(r0, cf->offset));
      if (arr != nullptr) ch = arr->length;
    }
    int32_t rid = -1;
    if (VField* idf = FindFieldInChain(r0->klass, "mId")) rid = GetIField(r0, idf->offset);
    NESTVM_VERBOSE_LOGI("NestVmInflateRoot",
                        "res=0x%x root=%s id=0x%x children=%d parent=%s",
                        layout_res_id,
                        r0->klass != nullptr ? r0->klass->descriptor.c_str() : "?", rid, ch,
                        parent != nullptr && parent->klass != nullptr
                            ? parent->klass->descriptor.c_str() : "-");
  }
  if (out_root != nullptr && *out_root == nullptr) {
    // <merge/> 根：attach 语义下返回容器本身（AOSP inflate(merge, root, true)）
    if (parent != nullptr) {
      *out_root = parent;
    } else {
      ctx.error = "inflate: " + entry_path + " has no root element";
      return false;
    }
  }
  return true;
}

VObject* ActivityContentView(VObject* activity) {
  if (activity == nullptr) return nullptr;
  // 字段遮蔽语义：guest 子类可声明自己的 mContentView（如 BaseActivity），
  // 框架槽位必须从 Activity 声明类解析。
  for (VClass* k = activity->klass; k != nullptr; k = k->super_class) {
    if (k->descriptor == "Landroid/app/Activity;") {
      for (VClass* d = k; d != nullptr; d = d->super_class) {
        for (VField& field : d->instance_fields) {
          if (field.name == "mContentView") {
            return reinterpret_cast<VObject*>(GetRefField(activity, field.offset));
          }
        }
      }
      return nullptr;
    }
  }
  if (VField* f = FindFieldInChain(activity->klass, "mContentView")) {
    return reinterpret_cast<VObject*>(GetRefField(activity, f->offset));
  }
  return nullptr;
}

void ThrowInflateError(VMState& state, const std::string& message, bool* ok) {
  state.ThrowNew("Ljava/lang/RuntimeException;", message);
  *ok = false;
}

}  // namespace

// ---- 公开面（首帧管线/注册复位）----

// 平台 LayoutInflater 单例（Context 缓存；AOSP ContextImpl.mLayoutInflater 同形）。
// 类 = lib VmLayoutInflater（extend lib LayoutInflater；inflate 委派 VmLayoutHost）。
VObject* AllocPlatformLayoutInflater(VMState& state, VObject* context) {
  auto it = state.guest.activity.layout_inflaters.find(context);
  if (it != state.guest.activity.layout_inflaters.end()) return it->second;
  VClass* klass = state.linker->FindClass("Landroid/view/VmLayoutInflater;");
  if (klass == nullptr) return nullptr;
  if (!state.linker->InitializeClass(klass, &state)) {
    state.ClearException();
    return nullptr;
  }
  VObject* inflater = state.linker->AllocObject(klass);
  if (inflater == nullptr) return nullptr;
  for (auto& m : klass->direct_methods) {
    if (m.name != "<init>") continue;
    if (m.param_types.size() != 1 ||
        m.param_types[0] != "Landroid/content/Context;") {
      continue;
    }
    Value args[2] = {};
    args[0].ref = inflater;
    args[1].ref = context;
    Value ret{};
    if (!InvokeMethod(state, &m, args, 2, &ret)) {
      state.ClearException();
      return nullptr;
    }
    break;
  }
  state.guest.activity.layout_inflaters[context] = inflater;
  if (state.heap != nullptr) state.heap->Pin(inflater);
  return inflater;
}

// VmLayoutHost.inflate(LayoutInflater, int, ViewGroup, boolean)：资源布局
// 引擎入口（lib VmLayoutInflater 委派；attachToRoot 语义 = AOSP 返回 root）。
Value VmLayoutHostInflate(VMState& state, VObject* self, const Value* args, size_t n,
                          bool* ok) {
  (void)self;
  *ok = true;
  Value r{};
  if (n < 4) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "LayoutInflater.inflate args");
    *ok = false;
    return r;
  }
  VObject* inflater = reinterpret_cast<VObject*>(args[0].ref);
  uint32_t res_id = static_cast<uint32_t>(args[1].i);
  VObject* root = reinterpret_cast<VObject*>(args[2].ref);
  bool attach = args[3].i != 0;
  VObject* context = nullptr;
  if (inflater != nullptr) {
    if (VField* f = FindFieldInChain(inflater->klass, "mContext")) {
      context = reinterpret_cast<VObject*>(GetRefField(inflater, f->offset));
    }
  }
  InflateContext ctx{state, context, ResolveApkPath(state.linker, context), {}, inflater};
  if (ctx.apk_path.empty()) {
    ThrowInflateError(state, "LayoutInflater.inflate: no APK resource path", ok);
    return r;
  }
  VObject* inflated = nullptr;
  LayoutOverrides ov;
  bool inflate_ok = InflateLayout(ctx, res_id, attach ? root : nullptr, root, &inflated, &ov);
  if (inflate_ok && inflated != nullptr) {
    if (ThrowProbeAllEnabled()) {
      int child_count = 0;
      if (VField* cf = FindFieldInChain(inflated->klass, "mChildren")) {
        VArray* arr = reinterpret_cast<VArray*>(GetRefField(inflated, cf->offset));
        if (arr != nullptr) child_count = arr->length;
      }
      __android_log_print(ANDROID_LOG_INFO, "NestVmInflateOk", "res=0x%x attach=%d cls=%s children=%d",
                          res_id, attach ? 1 : 0,
                          inflated->klass != nullptr ? inflated->klass->descriptor.c_str() : "?",
                          child_count);
      int bt_n = 0;
      for (auto it = state.frame_stack.rbegin(); it != state.frame_stack.rend() && bt_n < 8; ++it) {
        if (*it == nullptr || (*it)->method == nullptr) continue;
        const VMethod* fm = (*it)->method;
        __android_log_print(ANDROID_LOG_INFO, "NestVmInflateOk", "  at %s.%s pc=%u",
                            fm->declaring != nullptr ? fm->declaring->descriptor.c_str() : "?",
                            std::string(fm->name).c_str(), (*it)->dex_pc);
        ++bt_n;
      }
    }
  }
  if (!inflate_ok ||
      inflated == nullptr) {
    ThrowInflateError(state, "LayoutInflater.inflate(0x" + [&] {
      char buf[16];
      std::snprintf(buf, sizeof(buf), "%x", res_id);
      return std::string(buf);
    }() + "): " + (ctx.error.empty() ? "inflate failed" : ctx.error), ok);
    return r;
  }
#if defined(__ANDROID__) && NESTVM_INFLATE_DUMP
  {
    struct Dump {
      static void walk(VObject* v, int depth) {
        if (v == nullptr || depth > 8) return;
        int32_t id = 0;
        if (VField* f = FindFieldInChain(v->klass, "mId")) {
          id = GetIField(v, f->offset);
        }
        NESTVM_VERBOSE_LOGI("NestVmInflate", "%*s%s id=0x%08x", depth * 2,
                            "", v->klass != nullptr ? v->klass->descriptor.c_str() : "?", id);
        if (VField* cf = FindFieldInChain(v->klass, "mChildren")) {
          VArray* arr = reinterpret_cast<VArray*>(GetRefField(v, cf->offset));
          if (arr != nullptr) {
            for (int32_t i = 0; i < arr->length; i++) {
              walk(reinterpret_cast<VObject*>(GetArrRef(arr, i)), depth + 1);
            }
          }
        }
      }
    };
    NESTVM_VERBOSE_LOGI("NestVmInflate", "inflate 0x%08x attach=%d", res_id,
                        attach ? 1 : 0);
    Dump::walk(inflated, 0);
  }
#endif
  if (attach && root != nullptr) {
    r.ref = args[2].ref;  // AOSP attachToRoot=true 返回 root
    return r;
  }
  r.ref = reinterpret_cast<ObjHeader*>(inflated);
  return r;
}

std::vector<VObject*> AddedContentViews(VMState& state, VObject* activity) {
  auto it = state.guest.activity.added_content_views.find(activity);
  return it == state.guest.activity.added_content_views.end() ? std::vector<VObject*>() : it->second;
}

// ---- intrinsic 落点 ----

bool ResolveGuestStringResource(VMState& state, VObject* context,
                                int32_t resource_id, std::string* out) {
  if (out == nullptr || resource_id == 0) return false;
  InflateContext ctx{state, context, ResolveApkPath(state.linker, context), {}};
  if (ctx.apk_path.empty()) return false;
  apk::XmlResAttr value;
  value.value_type = kValueReference;
  value.value_data = static_cast<uint32_t>(resource_id);
  return ResolveStringValue(ctx, value, out);
}

// C14：Context/Resources 窄 facade 的尺寸与主题属性解析（同一 guest 资源表）。
namespace {
bool ParseNinePatchPaddingPng(const std::vector<uint8_t>& bytes, int32_t out[4]) {
  if (bytes.size() < 16 || bytes[0] != 0x89 || bytes[1] != 'P' || bytes[2] != 'N' ||
      bytes[3] != 'G') {
    return false;
  }
  size_t pos = 8;
  while (pos + 12 <= bytes.size()) {
    const uint32_t chunk_len = (static_cast<uint32_t>(bytes[pos]) << 24) |
                               (static_cast<uint32_t>(bytes[pos + 1]) << 16) |
                               (static_cast<uint32_t>(bytes[pos + 2]) << 8) |
                               static_cast<uint32_t>(bytes[pos + 3]);
    const uint8_t* type = bytes.data() + pos + 4;
    const size_t data_off = pos + 8;
    if (data_off + chunk_len + 4 > bytes.size()) break;
    if (type[0] == 'n' && type[1] == 'p' && type[2] == 'T' && type[3] == 'c' &&
        chunk_len >= 28) {
      auto rd_be = [&](size_t off) -> int32_t {
        return (static_cast<int32_t>(bytes[data_off + off]) << 24) |
               (static_cast<int32_t>(bytes[data_off + off + 1]) << 16) |
               (static_cast<int32_t>(bytes[data_off + off + 2]) << 8) |
               static_cast<int32_t>(bytes[data_off + off + 3]);
      };
      const int32_t l = rd_be(12), t = rd_be(16), r = rd_be(20), b = rd_be(24);
      if (l >= 0 && t >= 0 && r >= 0 && b >= 0 &&
          l < 4096 && t < 4096 && r < 4096 && b < 4096) {
        out[0] = l; out[1] = t; out[2] = r; out[3] = b;
        return true;
      }
      return false;
    }
    pos = data_off + chunk_len + 4;
  }
  return false;
}

bool LookupDrawablePaddingRes(const std::string& apk, uint32_t res_id,
                              int32_t out[4], int depth) {
  if (res_id == 0 || depth > 5) return false;
  const ResourceSeam* seam = GetResourceSeam();
  if (seam == nullptr || seam->lookup_value == nullptr) return false;
  uint8_t type = 0;
  uint32_t data = 0;
  std::string str;
  std::string err;
  if (!seam->lookup_value(apk, res_id, &type, &data, &str, &err)) return false;
  if (type != 0x03) return false;
  std::vector<uint8_t> bytes;
  std::string entry;
  if (seam->open_resource_file == nullptr ||
      !seam->open_resource_file(apk, res_id, &entry, &bytes, &err)) {
    return false;
  }
  if (entry.size() >= 6 && entry.compare(entry.size() - 6, 6, ".9.png") == 0) {
    return ParseNinePatchPaddingPng(bytes, out);
  }
  if (seam->parse_xml_events == nullptr) return false;
  std::vector<apk::XmlResEvent> events;
  if (!seam->parse_xml_events(bytes, &events, &err)) return false;
  size_t root = events.size();
  for (size_t i = 0; i < events.size(); i++) {
    if (events[i].type == apk::XmlResEvent::kStartTag) { root = i; break; }
  }
  if (root >= events.size()) return false;
  const bool selector = events[root].name == "selector";
  const bool layer = events[root].name == "layer-list";
  if (!selector && !layer) return false;
  // selector：优先取无状态限定项的默认项；layer-list：取首个带 drawable 的子项。
  uint32_t chosen = 0;
  uint32_t fallback = 0;
  int child_depth = 1;
  for (size_t i = root + 1; i < events.size(); i++) {
    if (events[i].type == apk::XmlResEvent::kEndTag) {
      if (--child_depth == 0) break;
      continue;
    }
    if (events[i].type != apk::XmlResEvent::kStartTag) continue;
    ++child_depth;
    if (child_depth != 2) continue;
    bool has_state = false;
    uint32_t ref = 0;
    for (const auto& a : events[i].attrs) {
      if (a.name.rfind("state_", 0) == 0) has_state = true;
      if (a.res_id == 0x01010199 || a.name == "drawable" || a.name == "src") {
        if (a.value_type == 0x01 || a.value_type == 0x07) {
          ref = a.value_data;
        }
      }
    }
    if (ref == 0) continue;
    if (selector && !has_state) { chosen = ref; break; }
    if (fallback == 0) fallback = ref;
  }
  if (chosen == 0) chosen = fallback;
  return chosen != 0 && LookupDrawablePaddingRes(apk, chosen, out, depth + 1);
}
}  // namespace

bool ResolveGuestDrawablePadding(VMState& state, VObject* context,
                                 int32_t resource_id, int32_t out[4]) {
  if (out == nullptr || resource_id == 0 || context == nullptr) return false;
  const std::string apk = ResolveApkPath(state.linker, context);
  if (apk.empty()) return false;
  return LookupDrawablePaddingRes(apk, static_cast<uint32_t>(resource_id), out, 0);
}

bool ResolveGuestDimensionResource(VMState& state, VObject* context,
                                   int32_t resource_id, float* out) {
  if (out == nullptr || resource_id == 0) return false;
  InflateContext ctx{state, context, ResolveApkPath(state.linker, context), {}};
  if (ctx.apk_path.empty()) return false;
  apk::XmlResAttr value;
  value.value_type = kValueReference;
  value.value_data = static_cast<uint32_t>(resource_id);
  return ResolveDimensionPx(ctx, value, out);
}

bool ResolveGuestThemeColorAttribute(VMState& state, VObject* context,
                                     uint32_t attr_id, int32_t* out) {
  if (out == nullptr || attr_id == 0) return false;
  InflateContext ctx{state, context, ResolveApkPath(state.linker, context), {}};
  if (ctx.apk_path.empty()) return false;
  int32_t theme_id = ContextOwnThemeResId(context);
  if (theme_id == 0) theme_id = GetAppThemeResId();
  uint32_t color = 0;
  if (!ResolveThemeColorAttr(ctx.apk_path, theme_id, attr_id, &color)) {
    return false;
  }
  *out = static_cast<int32_t>(color);
  return true;
}

bool ResolveGuestThemeBoolAttribute(VMState& state, VObject* context,
                                   uint32_t attr_id, bool* out) {
  if (out == nullptr || attr_id == 0) return false;
  InflateContext ctx{state, context, ResolveApkPath(state.linker, context), {}};
  if (ctx.apk_path.empty()) return false;
  int32_t theme_id = ContextOwnThemeResId(context);
  if (theme_id == 0) theme_id = GetAppThemeResId();
  return ResolveThemeBoolAttr(ctx.apk_path, theme_id, attr_id, out);
}

bool ResolveGuestThemeStyleBoolAttribute(VMState& state, VObject* context,
                                         uint32_t def_style_attr,
                                         uint32_t text_appearance_attr,
                                         uint32_t bool_attr, bool* out) {
  if (out == nullptr || def_style_attr == 0 || bool_attr == 0) return false;
  InflateContext ctx{state, context, ResolveApkPath(state.linker, context), {}};
  if (ctx.apk_path.empty()) return false;
  int32_t theme_id = ContextOwnThemeResId(context);
  if (theme_id == 0) theme_id = GetAppThemeResId();
  return ResolveThemeStyleBoolAttr(ctx.apk_path, theme_id, def_style_attr,
                                   text_appearance_attr, bool_attr, out);
}

bool ResolveGuestThemeStyleColorAttribute(VMState& state, VObject* context,
                                          uint32_t def_style_attr,
                                          uint32_t text_appearance_attr,
                                          uint32_t color_attr, int32_t* out) {
  if (out == nullptr || def_style_attr == 0 || color_attr == 0) return false;
  InflateContext ctx{state, context, ResolveApkPath(state.linker, context), {}};
  if (ctx.apk_path.empty()) return false;
  int32_t theme_id = ContextOwnThemeResId(context);
  if (theme_id == 0) theme_id = GetAppThemeResId();
  uint32_t color = 0;
  if (!ResolveThemeStyleColorAttr(ctx.apk_path, theme_id, def_style_attr,
                                  text_appearance_attr, color_attr, &color)) {
    return false;
  }
  *out = static_cast<int32_t>(color);
  return true;
}

bool ResolveGuestThemeStyleResourceAttribute(VMState& state, VObject* context,
                                             uint32_t def_style_attr,
                                             uint32_t attr_id, int32_t* out) {
  if (out == nullptr || def_style_attr == 0 || attr_id == 0) return false;
  InflateContext ctx{state, context, ResolveApkPath(state.linker, context), {}};
  if (ctx.apk_path.empty()) return false;
  int32_t theme_id = ContextOwnThemeResId(context);
  if (theme_id == 0) theme_id = GetAppThemeResId();
  uint32_t res_id = 0;
  if (!ResolveThemeStyleResourceAttr(ctx.apk_path, theme_id, def_style_attr, attr_id,
                                     &res_id)) {
    return false;
  }
  *out = static_cast<int32_t>(res_id);
  return true;
}

// Activity.setContentView(int)：资源布局 -> guest View 树 -> mContentView。
Value ActSetContentViewInt(VMState& state, VObject* self, const Value* args, size_t n,
                           bool* ok) {
  *ok = true;
  if (n < 1) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "setContentView(layoutRes) missing id");
    *ok = false;
    return Value{};
  }
  InflateContext ctx{state, self, ResolveApkPath(state.linker, self), {}};
  if (ctx.apk_path.empty()) {
    ThrowInflateError(state, "setContentView(" + std::to_string(args[0].i) +
                                 "): no APK resource path for guest activity", ok);
    return Value{};
  }
  VObject* root = nullptr;
  LayoutOverrides ov;
  if (!InflateLayout(ctx, static_cast<uint32_t>(args[0].i), nullptr, nullptr, &root, &ov) ||
      root == nullptr) {
    ThrowInflateError(state, "setContentView(0x" + [&] {
      char buf[16];
      std::snprintf(buf, sizeof(buf), "%x", args[0].i);
      return std::string(buf);
    }() + "): " + (ctx.error.empty() ? "inflate failed" : ctx.error), ok);
    return Value{};
  }
  {
    int ch = 0;
    if (VField* cf = FindFieldInChain(root->klass, "mChildren")) {
      VArray* arr = reinterpret_cast<VArray*>(GetRefField(root, cf->offset));
      if (arr != nullptr) ch = arr->length;
    }
    int32_t rid = -1;
    if (VField* idf = FindFieldInChain(root->klass, "mId")) rid = GetIField(root, idf->offset);
    __android_log_print(ANDROID_LOG_INFO, "NestVmActContent",
                        "setContentView(0x%x) root=%s id=0x%x children=%d",
                        static_cast<uint32_t>(args[0].i),
                        root->klass != nullptr ? root->klass->descriptor.c_str() : "?", rid, ch);
  }
  // 语义落点：Activity.setContentView(View)（mContentView 字段缝）
  Value vargs[1] = {};
  vargs[0].ref = root;
  bool vok = true;
  ActSetContentView(state, self, vargs, 1, &vok);
  if (!vok) {
    *ok = false;
    return Value{};
  }
  return Value{};
}

// Window.setContentView(int)（Dialog/无 owner 窗口）：资源布局 -> guest View
// 树；上下文取窗口自身 mContext（Dialog 构造时传入的 Context/theme）。
VObject* InflateWindowContentView(VMState& state, VObject* window, uint32_t res_id,
                                  bool* ok) {
  bool local = true;
  if (ok == nullptr) ok = &local;
  *ok = true;
  VObject* context = nullptr;
  if (window != nullptr && window->klass != nullptr) {
    if (VField* f = FindInstanceField(window->klass, "mContext")) {
      context = reinterpret_cast<VObject*>(GetRefField(window, f->offset));
    }
  }
  InflateContext ctx{state, context, ResolveApkPath(state.linker, context), {}};
  if (ctx.apk_path.empty()) {
    ThrowInflateError(state, "Window.setContentView(" + std::to_string(res_id) +
                                 "): no APK resource path", ok);
    return nullptr;
  }
  VObject* root = nullptr;
  LayoutOverrides ov;
  if (!InflateLayout(ctx, res_id, nullptr, nullptr, &root, &ov) || root == nullptr) {
    ThrowInflateError(state, "Window.setContentView(0x" + [&] {
      char buf[16];
      std::snprintf(buf, sizeof(buf), "%x", res_id);
      return std::string(buf);
    }() + "): " + (ctx.error.empty() ? "inflate failed" : ctx.error), ok);
    return nullptr;
  }
  return root;
}

// Activity.findViewById(int)：内容 View 树按 mId 查（AOSP getDecorView 子树同径）。
Value ActFindViewById(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Value r{};
  if (n < 1) return r;
  VObject* content = ActivityContentView(self);
  if (content == nullptr) return r;  // 尚未 setContentView = null（AOSP 语义）
  return ViewFindViewById(state, content, args, 1, ok);
}

// Activity.addContentView(View, LayoutParams)：追加到内容根容器（decor content
// parent 等价；无内容根时作为内容根）。
Value ActAddContentView(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  if (n < 1 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "addContentView view == null");
    *ok = false;
    return Value{};
  }
  VObject* view = reinterpret_cast<VObject*>(args[0].ref);
  if (n >= 2 && args[1].ref != nullptr) {
    if (VField* f = FindFieldInChain(view->klass, "mLayoutParams")) {
      SetRefField(view, f->offset, args[1].ref);
    }
  }
  VObject* content = ActivityContentView(self);
  if (content == nullptr) {
    Value vargs[1] = {};
    vargs[0].ref = args[0].ref;
    return ActSetContentView(state, self, vargs, 1, ok);
  }
  InflateContext add_ctx{state, self, {}, {}};
  if (!AddChild(add_ctx, content, view)) {
    // 内容根非 ViewGroup：AOSP 中 addContentView 落 decor 内容区，这里保持
    // 语义可观测（不静默丢失）——登记为失败诊断。
    state.ThrowNew("Ljava/lang/IllegalStateException;",
                   "addContentView: content view is not a ViewGroup");
    *ok = false;
    return Value{};
  }
  // 覆盖层面：首帧管线 traversal 后按窗口原点重新 measure/layout（decor
  // content parent 叠放语义；见 AddedContentViews）。
  state.guest.activity.added_content_views[self].push_back(view);
  return Value{};
}

}  // namespace nestvm::runtime
