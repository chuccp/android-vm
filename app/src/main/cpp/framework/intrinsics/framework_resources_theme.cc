// Resources, themes, XML/assets and drawable registration.

#include "framework/intrinsics/framework_app_common.h"
#include "apk_resources/session.h"
#include "core/bitmap_pixels.h"
#include "core/lib_object_factory.h"
#include "runtime_lib/diag_log.h"
#include "framework/intrinsics/framework_dialog.h"
#include "hostbridge/host_values.h"
#include "hostbridge/display_metrics.h"
#include "core/exception.h"
#include "core/virtual_invoke.h"
#include <unistd.h>
#include <atomic>
#if defined(__ANDROID__)
#include <android/imagedecoder.h>
#endif

// 【GMP 多 Carrier】本文件内的会话上下文与运行期注册表（Resources/Assets 单例、
// 资源缝函数表、按 APK 的资源表缓存、PMS provider 注册表、主题 resId、drawable
// 侧表）已由 thread_local 改为进程级共享：假定同一进程同一时刻只有一个活跃
// VM 会话（AppProcessManager 只有单个 active_id_），各 Carrier 线程读到同一份
// 注册表。读写由 g_ctx_state_mutex 保护（声明见 framework/intrinsics/framework_api/misc.h），
// drawable 侧表用自有锁 g_drawable_res_mu；锁内不调用会回调 VM/GC 的函数，
// 需要时先取快照再解锁。

namespace nestvm::runtime {
using namespace object_access;

// ---- Resources 面（docs 20 章；首个消费方 = FileProvider meta-data）----
// §31.7 分界：arsc/zip/AXML 字节解析 = VM native 缝（session/），本层只做
// guest 类面 + 事件流摊平（对象字段态 = SBState 同款 GC 安全模式）。
// 消费链（androidx FileProvider 真实字节码）：attachInfo -> getPathStrategy ->
// pm.resolveContentProvider -> info.loadXmlMetaData(pm, key) ->
// pm.getResourcesForApplication(ai).getXml(resId) -> XmlResourceParser
// next/getName/getAttributeValue(null, "name"/"path")。

// 会话上下文/运行期注册表（进程级共享；锁 = g_ctx_state_mutex）。
ResourceSeam g_resource_seam = {};
// drawable 资源登记代号：每次新增/清空登记表递增，用于失效“未登记”负缓存。
std::atomic<uint64_t> g_drawable_res_epoch{1};

// 取值助手：快照后立刻放锁（锁内不得回调 VM/GC）。
namespace {
VObject* CtxResourcesSnapshot() {
  std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
  return g_context_resources;
}
VObject* CtxAppInfoSnapshot() {
  std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
  return g_context_app_info;
}
}  // namespace

// ---- Resources 级 locale 作用域（AOSP：每 Resources 按自己的 Configuration 解析）----
// 资源 config 打分读线程局部 locale（apk::GetThreadResLocale，见 session.h）；
// 取不到 Resources/Configuration/locale 字段时保持外层口径（hostbridge 全局设备
// locale），不改变既有行为。字段读取不触发 VM 分配，GC 安全。
namespace {
bool ExtractResLocale(VObject* resources, apk::ResLocale* out) {
  if (resources == nullptr || resources->klass == nullptr || out == nullptr) return false;
  VField* cf = FindInstanceField(resources->klass, "mConfiguration");
  ObjHeader* cfg = cf != nullptr ? GetRefField(resources, cf->offset) : nullptr;
  if (cfg == nullptr) return false;
  VObject* cfg_obj = reinterpret_cast<VObject*>(cfg);
  VField* lf = cfg_obj->klass != nullptr ? FindInstanceField(cfg_obj->klass, "locale") : nullptr;
  ObjHeader* loc = lf != nullptr ? GetRefField(cfg_obj, lf->offset) : nullptr;
  if (loc == nullptr) return false;
  VObject* loc_obj = reinterpret_cast<VObject*>(loc);
  auto read_str = [&](const char* name, std::string* dst) {
    VField* f = loc_obj->klass != nullptr ? FindInstanceField(loc_obj->klass, name) : nullptr;
    ObjHeader* s = f != nullptr ? GetRefField(loc_obj, f->offset) : nullptr;
    if (s != nullptr) *dst = static_cast<VString*>(s)->ToModifiedUtf8();
  };
  read_str("language", &out->language);
  read_str("script", &out->script);
  read_str("country", &out->country);
  return !out->empty();
}

class ResLocaleScope {
 public:
  explicit ResLocaleScope(VObject* resources) : prev_(nullptr), active_(false) {
    if (!ExtractResLocale(resources, &locale_)) return;
    prev_ = apk::GetThreadResLocale();
    apk::SetThreadResLocale(&locale_);
    active_ = true;
  }
  ~ResLocaleScope() {
    if (active_) apk::SetThreadResLocale(prev_);
  }
  ResLocaleScope(const ResLocaleScope&) = delete;
  ResLocaleScope& operator=(const ResLocaleScope&) = delete;

 private:
  apk::ResLocale locale_;
  const apk::ResLocale* prev_;
  bool active_;
};
}  // namespace

// UTF-8 -> UTF-16（AXML 字符串面保真；非法序列 U+FFFD，同 lifecycle_driver 口径）
namespace {
std::u16string ResToU16(const std::string& s) {
  std::u16string out;
  out.reserve(s.size());
  size_t i = 0;
  while (i < s.size()) {
    uint32_t cp = 0;
    size_t len = 1;
    const unsigned char c = static_cast<unsigned char>(s[i]);
    if (c < 0x80) {
      cp = c;
    } else if ((c & 0xE0) == 0xC0) {
      cp = c & 0x1Fu;
      len = 2;
    } else if ((c & 0xF0) == 0xE0) {
      cp = c & 0x0Fu;
      len = 3;
    } else if ((c & 0xF8) == 0xF0) {
      cp = c & 0x07u;
      len = 4;
    } else {
      out.push_back(0xFFFD);
      i++;
      continue;
    }
    if (i + len > s.size()) {
      out.push_back(0xFFFD);
      break;
    }
    bool bad = false;
    for (size_t k = 1; k < len; k++) {
      const unsigned char cc = static_cast<unsigned char>(s[i + k]);
      if ((cc & 0xC0) != 0x80) {
        bad = true;
        break;
      }
      cp = (cp << 6) | (cc & 0x3Fu);
    }
    if (bad) {
      out.push_back(0xFFFD);
      i++;
      continue;
    }
    if (cp >= 0x10000) {
      cp -= 0x10000;
      out.push_back(static_cast<char16_t>(0xD800 + (cp >> 10)));
      out.push_back(static_cast<char16_t>(0xDC00 + (cp & 0x3FF)));
    } else {
      out.push_back(static_cast<char16_t>(cp));
    }
    i += len;
  }
  return out;
}

VString* ResAllocStr(VMState& state, const std::string& s) {
  return state.linker->AllocString(ResToU16(s));
}

// XmlBlock$Parser 装配：AXML 事件流摊平入对象字段（GC 传递闭包安全）。
// 布局：mTypes[I]@0 mNames[Ljava/lang/String;]@8 mAttrKeys[..]@16 mAttrVals[..]@24
// mSpan[I]@32（每事件 start,count 两槽）mPos[I]@40（下一个事件游标，0 起）。
VObject* MakeXmlParserObject(VMState& state, const std::vector<apk::XmlResEvent>& events) {
  ClassLinker* linker = state.linker;
  VClass* klass = linker->FindClass("Landroid/content/res/XmlBlock$Parser;");
  VClass* str_cls = linker->FindClass("Ljava/lang/String;");
  VClass* int_arr_cls = linker->FindArrayClass(linker->PrimitiveClass('I'));
  VClass* str_arr_cls = str_cls != nullptr ? linker->FindArrayClass(str_cls) : nullptr;
  if (klass == nullptr || int_arr_cls == nullptr || str_arr_cls == nullptr) return nullptr;
  size_t attr_total = 0;
  for (const auto& e : events) attr_total += e.attrs.size();
  VObject* obj = linker->AllocObject(klass);
  VArray* types = linker->AllocArray(int_arr_cls, static_cast<int32_t>(events.size()));
  VArray* names = linker->AllocArray(str_arr_cls, static_cast<int32_t>(events.size()));
  VArray* keys = linker->AllocArray(str_arr_cls, static_cast<int32_t>(attr_total));
  VArray* vals = linker->AllocArray(str_arr_cls, static_cast<int32_t>(attr_total));
  VArray* span = linker->AllocArray(int_arr_cls, static_cast<int32_t>(events.size() * 2));
  VArray* depths = linker->AllocArray(int_arr_cls, static_cast<int32_t>(events.size()));
  VArray* attr_ids = linker->AllocArray(int_arr_cls, static_cast<int32_t>(attr_total));
  VArray* attr_types = linker->AllocArray(int_arr_cls, static_cast<int32_t>(attr_total));
  VArray* attr_datas = linker->AllocArray(int_arr_cls, static_cast<int32_t>(attr_total));
  if (obj == nullptr || types == nullptr || names == nullptr || keys == nullptr ||
      vals == nullptr || span == nullptr || depths == nullptr || attr_ids == nullptr ||
      attr_types == nullptr || attr_datas == nullptr) {
    return nullptr;
  }
  int32_t attr_cursor = 0;
  int32_t depth = 0;
  for (size_t i = 0; i < events.size(); i++) {
    const apk::XmlResEvent& e = events[i];
    types->store_raw(static_cast<int32_t>(i), static_cast<uint32_t>(e.type));
    if (e.type == apk::XmlResEvent::kEndTag && depth > 0) depth--;
    depths->store_raw(static_cast<int32_t>(i), static_cast<uint32_t>(depth));
    if (e.type == apk::XmlResEvent::kStartTag) depth++;
    if (!e.name.empty()) {
      SetArrRef(names, static_cast<int32_t>(i),
                reinterpret_cast<ObjHeader*>(ResAllocStr(state, e.name)));
    }
    span->store_raw(static_cast<int32_t>(i * 2), static_cast<uint32_t>(attr_cursor));
    span->store_raw(static_cast<int32_t>(i * 2 + 1),
                    static_cast<uint32_t>(e.attrs.size()));
    for (const auto& a : e.attrs) {
      SetArrRef(keys, attr_cursor, reinterpret_cast<ObjHeader*>(ResAllocStr(state, a.name)));
      attr_ids->store_raw(attr_cursor, a.res_id);
      attr_types->store_raw(attr_cursor, a.value_type);
      attr_datas->store_raw(attr_cursor, a.value_data);
      std::string value = a.value;
// XML.getAttributeValue forms a string from the typed value
      // when AXML has no raw string (numeric animator attributes commonly do).
      if (value.empty()) {
        if (a.value_type == 0x04) {  // TYPE_FLOAT
          float f = 0.0f;
          std::memcpy(&f, &a.value_data, sizeof(f));
          value = std::to_string(f);
        } else if (a.value_type == 0x10 || a.value_type == 0x11) {  // INT_DEC/HEX
          value = std::to_string(static_cast<int32_t>(a.value_data));
        } else if (a.value_type == 0x12) {  // BOOLEAN
          value = a.value_data != 0 ? "true" : "false";
        } else if (a.value_type != 0) {
          value = std::to_string(a.value_data);
        }
      }
      SetArrRef(vals, attr_cursor, reinterpret_cast<ObjHeader*>(ResAllocStr(state, value)));
      attr_cursor++;
    }
  }
  auto set_ref = [&](const char* name, ObjHeader* value) {
    VField* field = FindInstanceField(klass, name);
    if (field == nullptr) return false;
    SetRefField(obj, field->offset, value);
    return true;
  };
  if (!set_ref("mTypes", reinterpret_cast<ObjHeader*>(types)) ||
      !set_ref("mNames", reinterpret_cast<ObjHeader*>(names)) ||
      !set_ref("mAttrKeys", reinterpret_cast<ObjHeader*>(keys)) ||
      !set_ref("mAttrVals", reinterpret_cast<ObjHeader*>(vals)) ||
      !set_ref("mSpan", reinterpret_cast<ObjHeader*>(span))) {
    return nullptr;
  }
  set_ref("mDepths", reinterpret_cast<ObjHeader*>(depths));
  set_ref("mAttrResIds", reinterpret_cast<ObjHeader*>(attr_ids));
  set_ref("mAttrTypes", reinterpret_cast<ObjHeader*>(attr_types));
  set_ref("mAttrDatas", reinterpret_cast<ObjHeader*>(attr_datas));
  VField* pos = FindInstanceField(klass, "mPos");
  if (pos == nullptr) return nullptr;
  SetIField(obj, pos->offset, 0);
  return obj;
}

// Resources 实例（每 APK 一张表；缓存单例 = AOSP AssetManager 每包单例同型）
}  // namespace
VObject* MakeResourcesObject(VMState& state, const std::string& apk_path,
                             const std::string& package_name) {
  {
    std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
    auto it = g_resources_by_apk.find(apk_path);
    if (it != g_resources_by_apk.end()) return it->second;
  }
  ClassLinker* linker = state.linker;
  VClass* klass = linker->FindClass("Landroid/content/res/Resources;");
  if (klass == nullptr) return nullptr;
  VObject* obj = linker->AllocObject(klass);
  if (obj == nullptr) return nullptr;
  SetRefField(obj, 0, reinterpret_cast<ObjHeader*>(ResAllocStr(state, apk_path)));
  if (!package_name.empty()) {
    SetRefField(obj, 8, reinterpret_cast<ObjHeader*>(ResAllocStr(state, package_name)));
  }
  {
    // 并发登记：他人已登记同 APK 资源表时以其为准（单线程行为不变）。
    std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
    auto it = g_resources_by_apk.find(apk_path);
    if (it != g_resources_by_apk.end()) return it->second;
    g_resources_by_apk[apk_path] = obj;
  }
  if (state.heap != nullptr) state.heap->Pin(obj);  // 缓存根（同 Looper 单例口径）
  return obj;
}

namespace {
std::string ResObjApkPath(VObject* obj) {
  if (obj == nullptr) return "";
  VField* f = FindInstanceField(obj->klass, "mApkPath");
  ObjHeader* s = f != nullptr ? GetRefField(obj, f->offset) : nullptr;
  return s != nullptr ? static_cast<VString*>(s)->ToModifiedUtf8() : "";
}

std::string ResObjPackageName(VObject* obj) {
  if (obj == nullptr) return "";
  VField* f = FindInstanceField(obj->klass, "mPackageName");
  ObjHeader* s = f != nullptr ? GetRefField(obj, f->offset) : nullptr;
  return s != nullptr ? static_cast<VString*>(s)->ToModifiedUtf8() : "";
}

std::string ResObjStringField(VObject* obj, const char* name) {
  if (obj == nullptr) return "";
  VField* f = FindInstanceField(obj->klass, name);
  ObjHeader* s = f != nullptr ? GetRefField(obj, f->offset) : nullptr;
  return s != nullptr ? static_cast<VString*>(s)->ToModifiedUtf8() : "";
}

// Resources.getIdentifier(name, defType, defPackage)：未命中 = 0（AOSP 口径，不抛）
}  // namespace
Value ResGetIdentifier(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)n;
  *ok = true;
  Value r{};
  std::string pkg = Mutf8Arg(args[2]);
  if (pkg.empty()) pkg = ResObjPackageName(self);
  const std::string type = Mutf8Arg(args[1]);
  const std::string name = Mutf8Arg(args[0]);
  // framework 资源不在 guest APK 资源表里：补最小框架语义面（真实 app
  // context 可解析 android:dimen/status_bar_height；宿主把实测值经
  // display seam 推给 guest，见 HostServiceSnapshot）。
  if (pkg == "android" && type == "dimen" && name == "status_bar_height") {
    r.i = static_cast<int32_t>(0x01050303);
    return r;
  }
  if (pkg == "android" && type == "dimen" && name == "navigation_bar_height") {
    r.i = static_cast<int32_t>(0x01050242);
    return r;
  }
  const auto lookup_resource_id = g_resource_seam.lookup_resource_id;
  if (lookup_resource_id == nullptr) return r;
  r.i = lookup_resource_id(ResObjApkPath(self), pkg, type, name);
  return r;
}

// Resources.getResourcePackageName(int)：资源 id 归属包名。单 APK 安装面：
// 0x01 段 = framework（"android"），其余（0x7f 应用资源）= 本 Resources 包名。
Value ResGetResourcePackageName(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok) {
  (void)n;
  *ok = true;
  Value r{};
  uint32_t res_id = static_cast<uint32_t>(args[0].i);
  std::string pkg = (res_id >> 24) == 0x01 ? "android" : ResObjPackageName(self);
  if (pkg.empty()) pkg = "android";
  r.ref = ResAllocStr(state, pkg);
  return r;
}

// Resources.getXml/openXmlResourceParser：resId -> 文件字节 -> 事件流 -> parser。
// 查无 = NotFoundException（AOSP Resources.NotFoundException 语义）。
Value ResOpenXmlParser(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)n;
  *ok = true;
  Value r{};
  ResLocaleScope locale_scope(self);
  int32_t res_id = static_cast<int32_t>(args[0].l);
  std::string apk = ResObjApkPath(self);
  const auto open_resource_file = g_resource_seam.open_resource_file;
  const auto parse_xml_events = g_resource_seam.parse_xml_events;
  if (open_resource_file == nullptr || parse_xml_events == nullptr) {
    state.ThrowNew("Landroid/content/res/Resources$NotFoundException;",
                   "resource seam not installed (resId)");
    *ok = false;
    return r;
  }
  std::string entry;
  std::vector<uint8_t> bytes;
  std::string err;
  if (!open_resource_file(apk, static_cast<uint32_t>(res_id), &entry, &bytes, &err)) {
    state.ThrowNew("Landroid/content/res/Resources$NotFoundException;",
                   err.empty() ? "resource not found" : err);
    *ok = false;
    return r;
  }
  std::vector<apk::XmlResEvent> events;
  if (!parse_xml_events(bytes, &events, &err)) {
    state.ThrowNew("Landroid/content/res/Resources$NotFoundException;",
                   err.empty() ? "bad resource xml" : err);
    *ok = false;
    return r;
  }
  VObject* parser = MakeXmlParserObject(state, events);
  if (parser == nullptr) {
    ThrowOOM(state, "XmlResourceParser");
    *ok = false;
    return r;
  }
  r.ref = parser;
  return r;
}

// Resources.getString/getText：resId -> arsc 字符串值（值面缝）。查无 =
// NotFoundException（AOSP Resources.NotFoundException 语义）。
Value ResGetString(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)n;
  *ok = true;
  Value r{};
  ResLocaleScope locale_scope(self);
  int32_t res_id = static_cast<int32_t>(args[0].l);
  std::string apk = ResObjApkPath(self);
  const auto lookup_string = g_resource_seam.lookup_string;
  if (lookup_string == nullptr) {
    state.ThrowNew("Landroid/content/res/Resources$NotFoundException;",
                   "resource seam not installed (string)");
    *ok = false;
    return r;
  }
  std::string out;
  std::string err;
  if (!lookup_string(apk, static_cast<uint32_t>(res_id), &out, &err)) {
    state.ThrowNew("Landroid/content/res/Resources$NotFoundException;",
                   err.empty() ? "String resource ID not found" : err);
    *ok = false;
    return r;
  }
  r.ref = ResAllocStr(state, out);
  return r;
}

// Resources.getStringArray/getTextArray：resId -> arsc 数组值 -> String[]。
Value ResGetStringArray(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)n;
  *ok = true;
  Value r{};
  ResLocaleScope locale_scope(self);
  int32_t res_id = static_cast<int32_t>(args[0].l);
  std::string apk = ResObjApkPath(self);
  const auto lookup_string_array = g_resource_seam.lookup_string_array;
  if (lookup_string_array == nullptr) {
    state.ThrowNew("Landroid/content/res/Resources$NotFoundException;",
                   "resource seam not installed (string-array)");
    *ok = false;
    return r;
  }
  std::vector<std::string> out;
  std::string err;
  if (!lookup_string_array(apk, static_cast<uint32_t>(res_id), &out, &err)) {
    state.ThrowNew("Landroid/content/res/Resources$NotFoundException;",
                   err.empty() ? "Array resource ID not found" : err);
    *ok = false;
    return r;
  }
  VClass* str_cls = state.linker->FindClass("Ljava/lang/String;");
  VClass* sarr_cls = str_cls != nullptr ? state.linker->FindArrayClass(str_cls) : nullptr;
  VArray* arr =
      sarr_cls != nullptr ? state.linker->AllocArray(sarr_cls, static_cast<int32_t>(out.size()))
                          : nullptr;
  if (arr == nullptr) {
    ThrowOOM(state, "getStringArray");
    *ok = false;
    return r;
  }
  for (size_t i = 0; i < out.size(); i++) {
    SetArrRef(arr, static_cast<int32_t>(i),
              reinterpret_cast<ObjHeader*>(ResAllocStr(state, out[i])));
  }
  r.ref = arr;
  return r;
}

// Resources.getIntArray：resId -> arsc 数组值 -> int[]（引用项解析为终值整型）。
Value ResGetIntArray(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)n;
  *ok = true;
  Value r{};
  ResLocaleScope locale_scope(self);
  int32_t res_id = static_cast<int32_t>(args[0].i);
  std::string apk = ResObjApkPath(self);
  const auto lookup_int_array = g_resource_seam.lookup_int_array;
  if (lookup_int_array == nullptr) {
    state.ThrowNew("Landroid/content/res/Resources$NotFoundException;",
                   "resource seam not installed (int-array)");
    *ok = false;
    return r;
  }
  std::vector<int32_t> out;
  std::string err;
  if (!lookup_int_array(apk, static_cast<uint32_t>(res_id), &out, &err)) {
    state.ThrowNew("Landroid/content/res/Resources$NotFoundException;",
                   err.empty() ? "Int array resource ID not found" : err);
    *ok = false;
    return r;
  }
  VClass* int_cls = state.linker->PrimitiveClass('I');
  VClass* iarr_cls = int_cls != nullptr ? state.linker->FindArrayClass(int_cls) : nullptr;
  VArray* arr =
      iarr_cls != nullptr ? state.linker->AllocArray(iarr_cls, static_cast<int32_t>(out.size()))
                          : nullptr;
  if (arr == nullptr) {
    ThrowOOM(state, "getIntArray");
    *ok = false;
    return r;
  }
  for (size_t i = 0; i < out.size(); i++) {
    arr->store_raw(static_cast<int32_t>(i), static_cast<uint32_t>(out[i]));
  }
  r.ref = arr;
  return r;
}

// ProviderInfo.loadXmlMetaData(pm, name)（AOSP PackageItemInfo 语义）：
// meta-data int 资源 id -> pm.getResourcesForApplication(this.applicationInfo)
// -> Resources.getXml(resId)；无 meta-data/id = null。
Value PILoadXmlMetaData(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)n;
  Value r{};
  VField* md_f = FindInstanceField(self->klass, "metaData");
  ObjHeader* md = md_f != nullptr ? GetRefField(self, md_f->offset) : nullptr;
  if (md == nullptr) {
    *ok = true;
    return r;
  }
  Value k{};
  k.ref = args[1].ref;
  Value iv{};
  if (!CallVirtual(state, reinterpret_cast<VObject*>(md), "getInt", {"Ljava/lang/String;"}, "I",
                   &k, 1, &iv)) {
    *ok = false;
    return r;
  }
  int32_t res_id = static_cast<int32_t>(iv.l);
  if (res_id == 0) {
    *ok = true;
    return r;
  }
  VField* ai_f = FindInstanceField(self->klass, "applicationInfo");
  ObjHeader* ai = ai_f != nullptr ? GetRefField(self, ai_f->offset) : nullptr;
  if (args[0].ref == nullptr || ai == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "loadXmlMetaData: pm/applicationInfo");
    *ok = false;
    return r;
  }
  Value a{};
  a.ref = ai;
  Value rv{};
  if (!CallVirtual(state, reinterpret_cast<VObject*>(args[0].ref), "getResourcesForApplication",
                   {"Landroid/content/pm/ApplicationInfo;"}, "Landroid/content/res/Resources;",
                   &a, 1, &rv)) {
    *ok = false;
    return r;
  }
  if (rv.ref == nullptr) {
    *ok = true;
    return r;
  }
  Value x{};
  x.l = res_id;
  if (!CallVirtual(state, reinterpret_cast<VObject*>(rv.ref), "getXml", {"I"},
                   "Landroid/content/res/XmlResourceParser;", &x, 1, &r)) {
    *ok = false;
    return r;
  }
  return r;
}

// PackageManager.resolveContentProvider(authority, flags)（AOSP PMS 查询面 VM
// 等价：manifest 值投影注册表；flags 最小面忽略 GET_META_DATA 位——ProviderInfo
// 恒带 metaData 全量装配）
Value PMResolveContentProvider(VMState& state, VObject* self, const Value* args, size_t n,
                               bool* ok) {
  (void)state;
  (void)self;
  (void)n;
  *ok = true;
  Value r{};
  {
    std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
    auto it = g_provider_registry.find(Mutf8Arg(args[0]));
    if (it != g_provider_registry.end()) r.ref = it->second;
  }
  return r;
}

// PackageManager.getProviderInfo(ComponentName, flags)（AOSP PMS 查询面 VM
// 等价：manifest 值投影注册表按组件名匹配；flags 最小面同上）。未命中 =
// NameNotFoundException（AOSP ApplicationPackageManager.getProviderInfo 抛面，
// message = ComponentName.flattenToString()）。
Value PMGetProviderInfo(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  (void)n;
  *ok = true;
  Value r{};
  if (n < 1 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "component");
    *ok = false;
    return r;
  }
  VObject* comp = reinterpret_cast<VObject*>(const_cast<ObjHeader*>(args[0].ref));
  std::string pkg = ResObjStringField(comp, "mPackage");
  std::string cls = ResObjStringField(comp, "mClass");
  std::map<std::string, VObject*> registry_snapshot;
  {
    std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
    registry_snapshot = g_provider_registry;
  }
  for (const auto& kv : registry_snapshot) {
    VObject* info = kv.second;
    std::string name = ResObjStringField(info, "name");
    std::string ipkg = ResObjStringField(info, "packageName");
    bool name_ok = name == cls || (!pkg.empty() && name == pkg + "." + cls);
    bool pkg_ok = pkg.empty() || ipkg.empty() || ipkg == pkg;
    if (name_ok && pkg_ok) {
      r.ref = info;
      return r;
    }
  }
  state.ThrowNew("Landroid/content/pm/PackageManager$NameNotFoundException;",
                 pkg + "/" + cls);
  *ok = false;
  return r;
}

namespace {
bool PMPackageInstalled(const std::string& package_name) {
  if (package_name.empty()) return false;
  if (package_name == "android") return true;
  const std::string self = GetContextPackageName();
  if (!self.empty() && self == package_name) return true;
  // 宿主已安装并可桥接的包（例如 Google Play services）由宿主快照声明；
  // guest 内未安装该包，但 PackageManager 可见性按宿主能力补齐。
  std::string hosted;
  return nestvm::hostbridge::GetHostValue("host.package." + package_name, &hosted) &&
         hosted == "1";
}

void PMSetStringField(VMState& state, VObject* obj, const char* name,
                      const std::string& value) {
  if (obj == nullptr || obj->klass == nullptr) return;
  VField* field = FindInstanceField(obj->klass, name);
  if (field == nullptr || field->type_descriptor != "Ljava/lang/String;") return;
  VString* text = ResAllocStr(state, value);
  if (text != nullptr) SetRefField(obj, field->offset, text);
}

void PMSetCharSequenceField(VMState& state, VObject* obj, const char* name,
                            const std::string& value) {
  if (obj == nullptr || obj->klass == nullptr) return;
  VField* field = FindInstanceField(obj->klass, name);
  if (field == nullptr) return;
  if (field->type_descriptor != "Ljava/lang/String;" &&
      field->type_descriptor != "Ljava/lang/CharSequence;") {
    return;
  }
  VString* text = ResAllocStr(state, value);
  if (text != nullptr) SetRefField(obj, field->offset, text);
}

std::string PMExpandComponentName(const std::string& pkg, const std::string& name) {
  if (name.empty()) return {};
  if (name[0] == '.') return pkg + name;
  if (name.find('.') == std::string::npos) return pkg + "." + name;
  return name;
}

void PMSetIntField(VObject* obj, const char* name, int32_t value) {
  if (obj == nullptr || obj->klass == nullptr) return;
  VField* field = FindInstanceField(obj->klass, name);
  if (field == nullptr) return;
  if (field->type_descriptor == "J") {
    int64_t wide = value;
    std::memcpy(obj->field_data() + field->offset, &wide, sizeof(wide));
  } else {
    SetIField(obj, field->offset, value);
  }
}

VObject* PMNewApplicationInfo(VMState& state, const std::string& package_name) {
  if (state.linker == nullptr) return nullptr;
  VClass* cls = state.linker->FindClass("Landroid/content/pm/ApplicationInfo;");
  if (cls == nullptr) return nullptr;
  VObject* info = state.linker->AllocObject(cls);
  if (info == nullptr) return nullptr;

  PMSetStringField(state, info, "packageName", package_name);
  const std::string guest_code_path = "/data/app/" + package_name + "/base.apk";
  PMSetStringField(state, info, "sourceDir", guest_code_path);
  PMSetStringField(state, info, "publicSourceDir", guest_code_path);
  PMSetStringField(state, info, "dataDir", "/data/user/0/" + package_name);
  PMSetStringField(state, info, "primaryCpuAbi", "arm64-v8a");
  PMSetStringField(state, info, "nativeLibraryRootDir",
                   "/data/user/0/" + package_name + "/lib");
  PMSetIntField(info, "targetSdkVersion", 35);
  PMSetIntField(info, "minSdkVersion", 31);
  if (state.manifest != nullptr && state.manifest->package_name == package_name) {
    // AOSP ApplicationInfo.labelRes/nonLocalizedLabel 投影：ApplicationInfo.loadLabel
    // 与 ActivityInfo 无 activity label 时回落应用 label 都依赖这两个字段。
    PMSetIntField(info, "labelRes", state.manifest->application_label_res);
    if (!state.manifest->application_label.empty()) {
      PMSetCharSequenceField(state, info, "nonLocalizedLabel",
                             state.manifest->application_label);
    }
    PMSetIntField(info, "theme", state.manifest->application_theme);
    PMSetIntField(info, "icon", state.manifest->application_icon);
    PMSetIntField(info, "logo", state.manifest->application_logo);
    PMSetIntField(info, "banner", state.manifest->application_banner);
  }
  return info;
}
}  // namespace

// PackageManager.getReceiverInfo(ComponentName, flags)（AOSP 公开查询面）：
// Guest 无 PMS 组件表，按已安装/系统包名构造最小 ActivityInfo（receiver 在
// PackageManager 公开形状中同样以 ActivityInfo 返回）。
Value PMGetReceiverInfo(VMState& state, VObject* self, const Value* args, size_t n,
                        bool* ok) {
  (void)self;
  (void)n;
  *ok = true;
  Value r{};
  if (args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "component");
    *ok = false;
    return r;
  }
  VObject* comp = reinterpret_cast<VObject*>(const_cast<ObjHeader*>(args[0].ref));
  std::string pkg = ResObjStringField(comp, "mPackage");
  std::string cls = ResObjStringField(comp, "mClass");
  if (pkg.empty() || cls.empty()) {
    state.ThrowNew("Landroid/content/pm/PackageManager$NameNotFoundException;",
                   pkg + "/" + cls);
    *ok = false;
    return r;
  }
  bool known = PMPackageInstalled(pkg) || pkg == "com.android.settings" ||
               pkg == "com.android.systemui" || pkg == "android";
  if (!known) {
    state.ThrowNew("Landroid/content/pm/PackageManager$NameNotFoundException;",
                   pkg + "/" + cls);
    *ok = false;
    return r;
  }
  if (state.linker == nullptr) {
    *ok = false;
    return r;
  }
  VClass* info_cls = state.linker->FindClass("Landroid/content/pm/ActivityInfo;");
  if (info_cls == nullptr) {
    state.ThrowNew("Ljava/lang/ClassNotFoundException;", "ActivityInfo");
    *ok = false;
    return r;
  }
  VObject* info = state.linker->AllocObject(info_cls);
  if (info == nullptr) {
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "ActivityInfo");
    *ok = false;
    return r;
  }
  PMSetStringField(state, info, "name", cls);
  PMSetStringField(state, info, "packageName", pkg);
  VObject* app_info = PMNewApplicationInfo(state, pkg);
  if (app_info != nullptr) {
    if (VField* app_field = FindInstanceField(info_cls, "applicationInfo")) {
      SetRefField(info, app_field->offset, app_info);
    }
  }
  r.ref = reinterpret_cast<ObjHeader*>(info);
  return r;
}

// PackageManager.getActivityInfo(ComponentName, flags)：按当前 guest
// ManifestInfo 投影 ActivityInfo（含 labelRes/nonLocalizedLabel/theme/
// launchMode/configChanges/applicationInfo），供 ActionBar 默认标题、
// 显式组件查询等 AOSP 公开语义使用。
Value PMGetActivityInfo(VMState& state, VObject* self, const Value* args, size_t n,
                        bool* ok) {
  (void)self;
  (void)n;
  *ok = true;
  Value r{};
  if (args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "component");
    *ok = false;
    return r;
  }
  VObject* comp = reinterpret_cast<VObject*>(const_cast<ObjHeader*>(args[0].ref));
  std::string pkg = ResObjStringField(comp, "mPackage");
  std::string cls = ResObjStringField(comp, "mClass");
  if (pkg.empty() || cls.empty()) {
    pkg = ResObjStringField(comp, "mPackage");
    cls = ResObjStringField(comp, "mClass");
  }
  if (pkg.empty() || cls.empty()) {
    state.ThrowNew("Landroid/content/pm/PackageManager$NameNotFoundException;",
                   pkg + "/" + cls);
    *ok = false;
    return r;
  }
  const std::string full = PMExpandComponentName(pkg, cls);
  const apk::ActivityEntry* found = nullptr;
  if (state.manifest != nullptr && state.manifest->package_name == pkg) {
    for (const auto& ae : state.manifest->activities) {
      const std::string entry_full =
          PMExpandComponentName(pkg, ae.name);
      if (entry_full == full || ae.name == cls) {
        found = &ae;
        break;
      }
    }
  }
  bool known = found != nullptr || PMPackageInstalled(pkg) ||
               pkg == "com.android.settings" || pkg == "com.android.systemui" ||
               pkg == "android";
  if (!known) {
    state.ThrowNew("Landroid/content/pm/PackageManager$NameNotFoundException;",
                   pkg + "/" + cls);
    *ok = false;
    return r;
  }
  if (state.linker == nullptr) {
    *ok = false;
    return r;
  }
  VClass* info_cls = state.linker->FindClass("Landroid/content/pm/ActivityInfo;");
  if (info_cls == nullptr) {
    state.ThrowNew("Ljava/lang/ClassNotFoundException;", "ActivityInfo");
    *ok = false;
    return r;
  }
  VObject* info = state.linker->AllocObject(info_cls);
  if (info == nullptr) {
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "ActivityInfo");
    *ok = false;
    return r;
  }
  PMSetStringField(state, info, "name", full);
  PMSetStringField(state, info, "packageName", pkg);
  if (found != nullptr) {
    const std::string proc =
        found->process_name.empty()
            ? pkg
            : (found->process_name[0] == ':'
                   ? pkg + found->process_name
                   : PMExpandComponentName(pkg, found->process_name));
    PMSetStringField(state, info, "processName", proc);
    PMSetIntField(info, "labelRes", found->label_res);
    if (!found->label.empty()) {
      PMSetCharSequenceField(state, info, "nonLocalizedLabel", found->label);
    }
    PMSetIntField(info, "theme", found->theme);
    PMSetIntField(info, "launchMode", found->launch_mode);
    PMSetIntField(info, "configChanges", found->config_changes);
    if (!found->parent_name.empty()) {
      PMSetStringField(state, info, "parentActivityName",
                       PMExpandComponentName(pkg, found->parent_name));
    }
    if (!found->target_name.empty()) {
      PMSetStringField(state, info, "targetActivity",
                       PMExpandComponentName(pkg, found->target_name));
    }
  } else {
    PMSetStringField(state, info, "processName", pkg);
  }
  VObject* app_info = PMNewApplicationInfo(state, pkg);
  if (app_info != nullptr) {
    if (VField* app_field = FindInstanceField(info_cls, "applicationInfo")) {
      SetRefField(info, app_field->offset, app_info);
    }
  }
  r.ref = reinterpret_cast<ObjHeader*>(info);
  return r;
}


Value PMGetApplicationInfo(VMState& state, VObject* self, const Value* args, size_t n,
                           bool* ok) {
  (void)self;
  *ok = true;
  Value r{};
  if (n < 1 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "packageName");
    *ok = false;
    return r;
  }
  const std::string package_name = Mutf8Arg(args[0]);
  if (!PMPackageInstalled(package_name)) {
    state.ThrowNew("Landroid/content/pm/PackageManager$NameNotFoundException;",
                   package_name);
    *ok = false;
    return r;
  }
  VObject* info = PMNewApplicationInfo(state, package_name);
  if (info == nullptr) {
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "ApplicationInfo");
    *ok = false;
    return r;
  }
  r.ref = reinterpret_cast<ObjHeader*>(info);
  return r;
}

Value PMGetPackageInfo(VMState& state, VObject* self, const Value* args, size_t n,
                       bool* ok) {
  (void)self;
  *ok = true;
  Value r{};
  if (n < 1 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "packageName");
    *ok = false;
    return r;
  }
  const std::string package_name = Mutf8Arg(args[0]);
  if (!PMPackageInstalled(package_name)) {
    state.ThrowNew("Landroid/content/pm/PackageManager$NameNotFoundException;",
                   package_name);
    *ok = false;
    return r;
  }
  if (state.linker == nullptr) {
    *ok = false;
    return r;
  }
  VClass* cls = state.linker->FindClass("Landroid/content/pm/PackageInfo;");
  if (cls == nullptr) {
    state.ThrowNew("Ljava/lang/ClassNotFoundException;", "PackageInfo");
    *ok = false;
    return r;
  }
  VObject* info = state.linker->AllocObject(cls);
  if (info == nullptr) {
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "PackageInfo");
    *ok = false;
    return r;
  }

  PMSetStringField(state, info, "packageName", package_name);
  PMSetStringField(state, info, "versionName", "1.0");
  PMSetIntField(info, "versionCode", 1);
  VObject* app_info = PMNewApplicationInfo(state, package_name);
  if (app_info != nullptr) {
    if (VField* app_field = FindInstanceField(cls, "applicationInfo")) {
      SetRefField(info, app_field->offset, app_info);
    }
  }
  // PackageInfo.signatures（GET_SIGNATURES 语义）：真实 APK 签名块首个证书。
  if (state.linker != nullptr) {
    const std::string apk_path = GetContextApkPath();
    std::vector<uint8_t> cert;
    std::string cert_error;
    if (!apk_path.empty() &&
        nestvm::apk::ReadApkSigningCertificate(apk_path, &cert, &cert_error) &&
        !cert.empty()) {
      VClass* byte_arr_cls = state.linker->FindClass("[B");
      VArray* cert_bytes =
          byte_arr_cls != nullptr
              ? state.linker->AllocArray(byte_arr_cls, static_cast<int32_t>(cert.size()))
              : nullptr;
      if (cert_bytes != nullptr) {
        std::memcpy(cert_bytes->data(), cert.data(), cert.size());
        Value sig_args[1] = {};
        sig_args[0].ref = cert_bytes;
        bool sig_ok = true;
        VObject* sig = NewLibObject(state, "Landroid/content/pm/Signature;", {"[B"},
                                    sig_args, 1, &sig_ok);
        if (sig != nullptr) {
          VClass* sig_cls = state.linker->FindClass("Landroid/content/pm/Signature;");
          VClass* sig_arr_cls =
              sig_cls != nullptr ? state.linker->FindArrayClass(sig_cls) : nullptr;
          VArray* sig_arr =
              sig_arr_cls != nullptr ? state.linker->AllocArray(sig_arr_cls, 1) : nullptr;
          if (sig_arr != nullptr) {
            SetArrRef(sig_arr, 0, reinterpret_cast<ObjHeader*>(sig));
            if (VField* sig_field = FindInstanceField(cls, "signatures")) {
              SetRefField(info, sig_field->offset, reinterpret_cast<ObjHeader*>(sig_arr));
            }
          }
        }
      }
    }
  }
  r.ref = reinterpret_cast<ObjHeader*>(info);
  return r;
}

// API 33+ PackageManager$PackageInfoFlags / ApplicationInfoFlags 重载：
// 语义与 int-flags 版本一致（本 VM 不按 flags 裁剪字段）。
Value PMGetPackageInfoFlags(VMState& state, VObject* self, const Value* args, size_t n,
                            bool* ok) {
  return PMGetPackageInfo(state, self, args, n, ok);
}

Value PMGetApplicationInfoFlags(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok) {
  return PMGetApplicationInfo(state, self, args, n, ok);
}

Value PMGetPackageUidFlags(VMState& state, VObject* self, const Value* args, size_t n,
                           bool* ok) {
  return PMGetPackageUid(state, self, args, n, ok);
}

namespace {
// ApplicationInfo.sourceDir 对外是 guest 虚拟路径（/data/app/<pkg>/base.apk），
// 资源层需要宿主 APK 真实路径。已映射后的宿主 APK 路径不能再次经过
// VmPathToHost（会命中宿主私有目录保护并变成 denied 占位路径）。
std::string ResolveSourceDirApk(const std::string& source_dir) {
  if (source_dir.empty()) return source_dir;
  const std::string host_apk = GetContextApkPath();
  if (!host_apk.empty() && source_dir == host_apk) return source_dir;
  return VmPathToHost(source_dir);
}
}  // namespace

// PackageManager.getResourcesForApplication(ApplicationInfo)：该包资源表
// （Resources(app) 语义：sourceDir 的 APK 资源面）
Value PMGetResourcesForApplication(VMState& state, VObject* self, const Value* args, size_t n,
                                   bool* ok) {
  (void)self;
  (void)n;
  Value r{};
  VObject* ai = reinterpret_cast<VObject*>(args[0].ref);
  if (ai == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "getResourcesForApplication: null info");
    *ok = false;
    return r;
  }
  std::string apk = ResolveSourceDirApk(ResObjStringField(ai, "sourceDir"));
  std::string pkg = ResObjStringField(ai, "packageName");
  if (apk.empty()) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;",
                   "getResourcesForApplication: no sourceDir");
    *ok = false;
    return r;
  }
  VObject* res = MakeResourcesObject(state, apk, pkg);
  if (res == nullptr) {
    ThrowOOM(state, "Resources");
    *ok = false;
    return r;
  }
  r.ref = res;
  *ok = true;
  return r;
}

// PackageManager.getXml(packageName, resid, appInfo)（AOSP 语义）：
// appInfo 非空按其 sourceDir/packageName 定位资源表；为空（FileProvider
// loadXmlMetaData 路径）按当前上下文 ApplicationInfo / packageName 定位，
// 再经 Resources.getXml(resid) 返还 AXML parser。查无返回 null，坏资源按
// Resources.NotFoundException 抛出。
Value PMGetXml(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  (void)n;
  *ok = true;
  Value r{};
  if (args[0].ref == nullptr) return r;
  std::string pkg = Mutf8Arg(args[0]);
  int32_t res_id = static_cast<int32_t>(args[1].l);
  if (res_id == 0) return r;
  std::string apk;
  std::string app_pkg;
  VObject* ai = reinterpret_cast<VObject*>(args[2].ref);
  if (ai != nullptr) {
    apk = ResolveSourceDirApk(ResObjStringField(ai, "sourceDir"));
    app_pkg = ResObjStringField(ai, "packageName");
  }
  if (apk.empty()) {
    VObject* ctx_ai = CtxAppInfoSnapshot();
    if (ctx_ai != nullptr) {
      std::string ctx_pkg = ResObjStringField(ctx_ai, "packageName");
      if (ctx_pkg.empty() || pkg.empty() || ctx_pkg == pkg) {
        apk = ResolveSourceDirApk(ResObjStringField(ctx_ai, "sourceDir"));
        app_pkg = ctx_pkg;
      }
    }
  }
  if (apk.empty()) return r;
  VObject* res = MakeResourcesObject(state, apk, app_pkg.empty() ? pkg : app_pkg);
  if (res == nullptr) {
    ThrowOOM(state, "getXml");
    *ok = false;
    return r;
  }
  Value x{};
  x.l = res_id;
  return ResOpenXmlParser(state, res, &x, 1, ok);
}

// PackageManager.getText(packageName, resid, appInfo)（AOSP 语义）：
// 查无返回 null；资源存在则按字符串资源表取值。
Value PMGetText(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  (void)n;
  *ok = true;
  Value r{};
  std::string pkg = args[0].ref != nullptr ? Mutf8Arg(args[0]) : std::string();
  int32_t res_id = static_cast<int32_t>(args[1].l);
  if (res_id == 0) return r;
  std::string apk;
  std::string app_pkg;
  VObject* ai = reinterpret_cast<VObject*>(args[2].ref);
  if (ai != nullptr) {
    apk = ResolveSourceDirApk(ResObjStringField(ai, "sourceDir"));
    app_pkg = ResObjStringField(ai, "packageName");
  }
  if (apk.empty()) {
    VObject* ctx_ai = CtxAppInfoSnapshot();
    if (ctx_ai != nullptr) {
      std::string ctx_pkg = ResObjStringField(ctx_ai, "packageName");
      if (ctx_pkg.empty() || pkg.empty() || ctx_pkg == pkg) {
        apk = ResolveSourceDirApk(ResObjStringField(ctx_ai, "sourceDir"));
        app_pkg = ctx_pkg;
      }
    }
  }
  if (apk.empty()) return r;
  const auto lookup_string = g_resource_seam.lookup_string;
  if (lookup_string == nullptr) return r;
  std::string out;
  std::string err;
  if (!lookup_string(apk, static_cast<uint32_t>(res_id), &out, &err)) return r;
  VObject* res = MakeResourcesObject(state, apk, app_pkg.empty() ? pkg : app_pkg);
  if (res == nullptr) return r;
  r.ref = ResAllocStr(state, out);
  return r;
}

// Resources.getSystem()：AOSP 系统资源单例。本 VM 不承载独立系统资源包，
// 以 app Resources 承担（display metrics/configuration 语义同源）。取用走
// Context.getResources 同一解析路径（快照缺失时按 ApplicationInfo.sourceDir
// 装配），未装配才抛 IllegalStateException（不能返回 null——DrawerLayout/
// Morph Dimensions 的构造期都直接 getDisplayMetrics）。
namespace {
VObject* CtxResolveResources(VMState& state, bool* ok);
}  // namespace

Value ResGetSystem(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  (void)args;
  (void)n;
  bool resolved = false;
  VObject* res = CtxResolveResources(state, &resolved);
  if (res == nullptr || !resolved) {
    state.ThrowNew("Ljava/lang/IllegalStateException;", "no Resources installed");
    *ok = false;
    return Value{};
  }
  Value r{};
  r.ref = res;
  *ok = true;
  return r;
}

// Resources.getAssets()/Context.getAssets()：资产管理器单例（AOSP 每包一张
// AssetManager）。本 VM 资产读取归 Resources 资源缝；AssetManager 骨架实例恒在，
// lib open() 抛 IOException —— OkHttp PublicSuffixDatabase.readTheListUninterruptibly
// 捕获并降级（"Failed to read public suffix list"），但不接受 null 接收者。
namespace {
}  // namespace

Value ResGetAssets(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  (void)args;
  (void)n;
  VObject* assets = nullptr;
  {
    std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
    assets = g_context_assets;
  }
  if (assets == nullptr) {
    VObject* am =
        NewLibObject(state, "Landroid/content/res/AssetManager;", {}, nullptr, 0, ok);
    if (am == nullptr) return Value{};
    if (state.heap != nullptr) state.heap->Pin(am);
    std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
    if (g_context_assets == nullptr) g_context_assets = am;
    assets = g_context_assets;
  }
  Value r{};
  r.ref = assets;
  *ok = true;
  return r;
}

namespace {
// 定义于本文件后段：未装快照时按 ApplicationInfo.sourceDir 装配 app Resources
// （AOSP ContextImpl.getResources 同构）。
VObject* CtxResolveResources(VMState& state, bool* ok);
}  // namespace

// Context.getResources()：app Resources 单例（AOSP ContextImpl.getResources 委派）
Value CtxGetResources(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  (void)args;
  (void)n;
  bool resolved = false;
  VObject* res = CtxResolveResources(state, &resolved);
  if (!resolved || res == nullptr) {
    if (!state.HasPendingException()) {
      state.ThrowNew("Ljava/lang/IllegalStateException;", "no Resources installed");
    }
    *ok = false;
    return Value{};
  }
  Value r{};
  r.ref = res;
  *ok = true;
  return r;
}

// Context 资源面取用（getResources 同源；未装时按 ApplicationInfo.sourceDir
// 装配——AOSP ContextImpl.mResources 同构，semface/宿主测试装配优先）。
namespace {
VObject* CtxResolveResources(VMState& state, bool* ok) {
  // 成功路径必须把 ok 置真：调用方以 ok=false 判定"未装配"并抛
  // IllegalStateException（曾出现已装配仍报 no Resources installed）。
  VObject* cur = CtxResourcesSnapshot();
  if (cur != nullptr) {
    if (ok != nullptr) *ok = true;
    return cur;
  }
  VObject* app_info = CtxAppInfoSnapshot();
  if (app_info != nullptr) {
    std::string apk = ResolveSourceDirApk(ResObjStringField(app_info, "sourceDir"));
    std::string pkg = ResObjStringField(app_info, "packageName");
    if (!apk.empty()) {
      VObject* res = MakeResourcesObject(state, apk, pkg);
      if (res != nullptr) {
        std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
        if (g_context_resources == nullptr) g_context_resources = res;
        else res = g_context_resources;
        if (ok != nullptr) *ok = true;
        return res;
      }
    }
  }
  // 宿主/生命周期测试未装配 ApplicationInfo 时，Context.getResources() 仍应
  // 返回可用的空壳 Resources（AOSP ContextImpl 永远持有 Resources；不能因
  // 缺少 APK 快照让便携 UI 路径在构造期抛 "no Resources installed"）。
  {
    std::string pkg = app_info != nullptr ? ResObjStringField(app_info, "packageName") : "";
    VObject* res = MakeResourcesObject(state, "", pkg);
    if (res != nullptr) {
      std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
      if (g_context_resources == nullptr) g_context_resources = res;
      else res = g_context_resources;
      if (ok != nullptr) *ok = true;
      return res;
    }
  }
  state.ThrowNew("Ljava/lang/IllegalStateException;", "no Resources installed");
  *ok = false;
  return nullptr;
}

// Context.getMainLooper（AOSP ContextImpl：Looper.getMainLooper 静态委派）
}  // namespace

Value CtxGetMainLooper(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VClass* looper_cls = state.linker->FindClass("Landroid/os/Looper;");
  if (looper_cls == nullptr) return r;
  for (auto& m : looper_cls->direct_methods) {
    if (m.name != "getMainLooper" || !m.IsStatic()) continue;
    Value rv{};
    if (InvokeMethod(state, &m, nullptr, 0, &rv)) r.ref = rv.ref;
    break;
  }
  return r;
}

// Context.getString/getText(int, Object[])：委派 Resources 带参串
Value CtxGetStringArgs(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  Value r{};
  VObject* res = CtxResourcesSnapshot();
  if (res == nullptr || n < 2) return r;
  return ResGetStringArgs(state, res, args, n, ok);
}

// 临时 GC 根：多对象装配期（AllocArray -> InitializeClass/AllocObject/InvokeMethod）
// 中间产物只存在于 C++ 局部指针，主动 GC 会把尚未挂到最终对象上的数组/对象回收，
// 槽位复用后字段指向他类对象（曾表现为 TypedArray.mRsrcs 指向 StringBuilder）。
struct TempPinSet {
  VMState& state;
  std::vector<void*> objs;
  explicit TempPinSet(VMState& s) : state(s) {}
  void add(void* obj) {
    if (obj == nullptr || state.heap == nullptr) return;
    state.heap->Pin(obj);
    objs.push_back(obj);
  }
  ~TempPinSet() {
    if (state.heap == nullptr) return;
    for (void* obj : objs) state.heap->Unpin(obj);
  }
  TempPinSet(const TempPinSet&) = delete;
  TempPinSet& operator=(const TempPinSet&) = delete;
};

// Context.obtainStyledAttributes 族：AOSP = getTheme().obtainStyledAttributes。
// 主题/样式表层（theme -> defStyleAttr -> defStyleRes 解析链）后置；当前最小面 =
// 空值 TypedArray（所有 getter 回落 defValue —— AOSP「主题未声明该属性」同值），
// 结构面齐备（getIndexCount/hasValue/getType/peekValue 全部按零值走）。
Value CtxObtainStyledAttributes(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok) {
  *ok = true;
  Value r{};
  // AOSP ContextImpl.obtainStyledAttributes：set == null 时落 Theme 解析链
  // （getTheme().obtainStyledAttributes(attrs)）；set 非 null = XML 属性集面。
  // 参数形：([I) / (AttributeSet,[I) / (AttributeSet,[I,I,I)；attrs 恒在 index 1
  // （含 set 重载）或 0（纯 [I）。
  // 入参布局由重载决定：([I) 时 attrs 在 0；带 AttributeSet 的重载 attrs 恒在
  // 1，且 args[2]/args[3] 是 int（如 0x7f04xxxx 这类资源 id）。Value 无类型标签，
  // 不能遍历所有参数把 .ref 当指针解引用，否则会把 int 实参当对象指针崩溃。
  size_t attrs_idx = (n >= 2) ? 1 : 0;
  bool set_null = true;
  if (n >= 2 && args[0].ref != nullptr) {
    // 带 AttributeSet 重载：set 为 args[0]，null = 落主题链
    set_null = false;
  }
  if (set_null) {
    bool tok = true;
    Value theme = CtxGetTheme(state, self, nullptr, 0, &tok);
    if (tok && theme.ref != nullptr) {
      Value targs[1] = {};
      targs[0] = args[attrs_idx];
      bool t_ok = true;
      return ThemeObtainStyledSelf(state, reinterpret_cast<VObject*>(theme.ref), targs, 1,
                                   &t_ok);
    }
    *ok = false;
    return r;
  }
  ObjHeader* attrs_ref = nullptr;
  if (attrs_idx < n && args[attrs_idx].ref != nullptr &&
      args[attrs_idx].ref->klass != nullptr &&
      args[attrs_idx].ref->klass->descriptor == "[I") {
    attrs_ref = args[attrs_idx].ref;
  }
  VClass* int_arr = state.linker->FindClass("[I");
  if (int_arr == nullptr) {
    state.ThrowNew("Ljava/lang/InternalError;", "int[] missing");
    *ok = false;
    return r;
  }
  int32_t length = 0;
  if (attrs_ref != nullptr) {
    length = reinterpret_cast<VArray*>(attrs_ref)->length;
  }
  // rsrcs = 请求的 attr id 表（零值 = 未解析）
  TempPinSet pins(state);
  VArray* rsrcs = state.linker->AllocArray(int_arr, length);
  if (rsrcs == nullptr) {
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "obtainStyledAttributes");
    *ok = false;
    return r;
  }
  pins.add(rsrcs);
  VArray* data = state.linker->AllocArray(int_arr, length * 6);
  if (data == nullptr) {
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "obtainStyledAttributes");
    *ok = false;
    return r;
  }
  pins.add(data);
  // AttributeSet 值面：VM 的 VmAttributeSet 按资源 id 携带 XML 属性（含名称被
  // 混淆的 app 属性），按 AOSP obtainStyledAttributes 口径用 styleable 里的
  // attr id 做匹配并填充 TypedArray（ConstraintLayout 等库构造器据此解析约束）。
  std::vector<std::string> vm_attr_strings;
  if (n >= 2 && args[0].ref != nullptr && args[0].ref->klass != nullptr &&
      args[0].ref->klass->descriptor == "Landroid/util/VmAttributeSet;") {
    VObject* set_obj = reinterpret_cast<VObject*>(args[0].ref);
    VArray* set_ids = nullptr;
    VArray* set_types = nullptr;
    VArray* set_datas = nullptr;
    VArray* set_values = nullptr;
    if (VField* f = FindInstanceField(set_obj->klass, "resIds")) {
      set_ids = reinterpret_cast<VArray*>(GetRefField(set_obj, f->offset));
    }
    if (VField* f = FindInstanceField(set_obj->klass, "types")) {
      set_types = reinterpret_cast<VArray*>(GetRefField(set_obj, f->offset));
    }
    if (VField* f = FindInstanceField(set_obj->klass, "datas")) {
      set_datas = reinterpret_cast<VArray*>(GetRefField(set_obj, f->offset));
    }
    if (VField* f = FindInstanceField(set_obj->klass, "values")) {
      set_values = reinterpret_cast<VArray*>(GetRefField(set_obj, f->offset));
    }
    VArray* req = reinterpret_cast<VArray*>(attrs_ref);
    if (req != nullptr && set_ids != nullptr && set_types != nullptr &&
        set_datas != nullptr) {
      int32_t sc = set_ids->length;
      for (int32_t i = 0; i < length; i++) {
        int32_t aid = static_cast<int32_t>(req->load_raw(i));
        if (aid == 0) continue;
        for (int32_t j = 0; j < sc; j++) {
          if (static_cast<int32_t>(set_ids->load_raw(j)) != aid) continue;
          int32_t t = static_cast<int32_t>(set_types->load_raw(j));
          int32_t d = static_cast<int32_t>(set_datas->load_raw(j));
          rsrcs->store_raw(i, static_cast<uint32_t>(aid));
          if (t == 0x03) {  // TYPE_STRING
            std::string sv;
            if (set_values != nullptr && j < set_values->length) {
              ObjHeader* so = nullptr;
              std::memcpy(&so, set_values->data() + static_cast<size_t>(j) * 8,
                          sizeof(so));
              if (so != nullptr) sv = static_cast<VString*>(so)->ToModifiedUtf8();
            }
            vm_attr_strings.push_back(sv);
            d = static_cast<int32_t>(vm_attr_strings.size() - 1);
          }
          data->store_raw(i * 6, static_cast<uint32_t>(t));
          data->store_raw(i * 6 + 1, static_cast<uint32_t>(d));
          if (t == 0x01 || t == 0x07) {
            data->store_raw(i * 6 + 3, static_cast<uint32_t>(d));
          }
          break;
        }
      }
    }
  }
  // AOSP：XmlBlock$Parser 也是 AttributeSet。`Resources.getXml()` 之后经
  // Theme.obtainStyledAttributes(parser, styleable) 取值的调用方（如 window
  // embedding 读 res/xml 规则）按当前 START_TAG 属性资源 id 匹配 styleable id。
  if (n >= 2 && args[0].ref != nullptr && args[0].ref->klass != nullptr &&
      attrs_ref != nullptr) {
    VObject* set_obj = reinterpret_cast<VObject*>(args[0].ref);
    VField* f_span = FindInstanceField(set_obj->klass, "mSpan");
    VField* f_keys = FindInstanceField(set_obj->klass, "mAttrKeys");
    VField* f_vals = FindInstanceField(set_obj->klass, "mAttrVals");
    VField* f_pos = FindInstanceField(set_obj->klass, "mPos");
    if (f_span != nullptr && f_keys != nullptr && f_vals != nullptr &&
        f_pos != nullptr) {
      int32_t pos = GetIField(set_obj, f_pos->offset);
      VArray* span = reinterpret_cast<VArray*>(GetRefField(set_obj, f_span->offset));
      VArray* keys = reinterpret_cast<VArray*>(GetRefField(set_obj, f_keys->offset));
      VArray* vals = reinterpret_cast<VArray*>(GetRefField(set_obj, f_vals->offset));
      VArray* resids = nullptr;
      VArray* attr_types = nullptr;
      VArray* attr_datas = nullptr;
      if (VField* f = FindInstanceField(set_obj->klass, "mAttrResIds")) {
        resids = reinterpret_cast<VArray*>(GetRefField(set_obj, f->offset));
      }
      if (VField* f = FindInstanceField(set_obj->klass, "mAttrTypes")) {
        attr_types = reinterpret_cast<VArray*>(GetRefField(set_obj, f->offset));
      }
      if (VField* f = FindInstanceField(set_obj->klass, "mAttrDatas")) {
        attr_datas = reinterpret_cast<VArray*>(GetRefField(set_obj, f->offset));
      }
      int32_t event_idx = pos - 1;
      if (span != nullptr && keys != nullptr && vals != nullptr && event_idx >= 0 &&
          event_idx * 2 + 1 < span->length) {
        int32_t start = static_cast<int32_t>(span->load_raw(event_idx * 2));
        int32_t count = static_cast<int32_t>(span->load_raw(event_idx * 2 + 1));
        int32_t avail = std::min(keys->length, vals->length) - start;
        if (avail < 0) avail = 0;
        if (count > avail) count = avail;
        auto arr_str = [](VArray* a, int32_t idx) -> std::string {
          if (a == nullptr || idx < 0 || idx >= a->length) return "";
          ObjHeader* so = nullptr;
          std::memcpy(&so, a->data() + static_cast<size_t>(idx) * 8, sizeof(so));
          return so != nullptr ? static_cast<VString*>(so)->ToModifiedUtf8() : "";
        };
        const ResourceSeam* seam = GetResourceSeam();
        std::string res_apk = ResObjApkPath(CtxResourcesSnapshot());
        VArray* req = reinterpret_cast<VArray*>(attrs_ref);
        for (int32_t i = 0; i < length; i++) {
          int32_t aid = static_cast<int32_t>(req->load_raw(i));
          if (aid == 0) continue;
          int32_t found = -1;
          for (int32_t j = start; j < start + count; j++) {
            int32_t rid = resids != nullptr && j < resids->length
                              ? static_cast<int32_t>(resids->load_raw(j))
                              : 0;
            if (rid == aid) {
              found = j;
              break;
            }
            if (rid == 0 && seam != nullptr && seam->lookup_name != nullptr &&
                !res_apk.empty()) {
              std::string pkg;
              std::string type;
              std::string entry;
              std::string err;
              if (seam->lookup_name(res_apk, static_cast<uint32_t>(aid), &pkg, &type,
                                    &entry, &err) &&
                  !entry.empty() && entry == arr_str(keys, j)) {
                found = j;
                break;
              }
            }
          }
          if (found < 0) continue;
          rsrcs->store_raw(i, static_cast<uint32_t>(aid));
          uint8_t t = attr_types != nullptr && found < attr_types->length
                          ? static_cast<uint8_t>(attr_types->load_raw(found))
                          : 0;
          uint32_t d = attr_datas != nullptr && found < attr_datas->length
                           ? attr_datas->load_raw(found)
                           : 0;
          int32_t out_data = 0;
          int32_t value_rsrc = 0;
          if (t == 0x01 || t == 0x07) {
            value_rsrc = static_cast<int32_t>(d);
            // 资源引用（如 android:title="@string/xxx"）：AOSP 在 TypedArray 里
            // 保留 rsrc，同时 getText/getString 需解析到目标字符串。
            // 注意 AOSP 语义：@id/xxx 这类无值条目（Res_value TYPE_NULL）在
            // TypedArray 中保持 TYPE_REFERENCE + 资源 id，供 getResourceId 读取
            // （如 android:id="@+id/menu_item"，菜单项 id 不能丢）。
            const int32_t ref_id = static_cast<int32_t>(d);
            uint8_t rt = 0;
            uint32_t rd = 0;
            std::string rs;
            std::string verr;
            bool resolved = seam != nullptr && seam->lookup_value != nullptr &&
                            !res_apk.empty() &&
                            seam->lookup_value(res_apk, d, &rt, &rd, &rs, &verr);
            // @id/xxx 属于标识符型资源（type=id，arsc 内无实际值，aapt2 常写成
            // boolean false）：AOSP 语义下必须保留 TYPE_REFERENCE + 资源 id，
            // 不能解析成 0/false，否则 getResourceId()（如 android:id）拿不到 id。
            bool is_id_ref = false;
            if (resolved && seam != nullptr && seam->lookup_name != nullptr &&
                !res_apk.empty()) {
              std::string rpkg, rtype, rentry, rerr;
              if (seam->lookup_name(res_apk, ref_id, &rpkg, &rtype, &rentry, &rerr) &&
                  rtype == "id") {
                is_id_ref = true;
              }
            }
            if (is_id_ref || !resolved || rt == 0x00) {
              t = 0x01;
              out_data = ref_id;
            } else {
              t = rt;
              d = rd;
              if (t == 0x03) {
                vm_attr_strings.push_back(rs);
                out_data = static_cast<int32_t>(vm_attr_strings.size() - 1);
              } else if (t == 0x05) {
                // 保留 TYPE_DIMENSION + complex 数据，由 TypedArray
                // getDimension/getDimensionPixelSize 按 DisplayMetrics 换算。
                out_data = static_cast<int32_t>(d);
              } else {
                out_data = static_cast<int32_t>(d);
              }
            }
          } else if (t == 0 || t == 0x03) {  // string (或未类型化的原始字符串)
            std::string sv = arr_str(vals, found);
            vm_attr_strings.push_back(sv);
            t = 0x03;
            out_data = static_cast<int32_t>(vm_attr_strings.size() - 1);
          } else if (t == 0x05) {  // dimension complex：原样保留，getter 按密度换算
            out_data = static_cast<int32_t>(d);
          } else {
            out_data = static_cast<int32_t>(d);
          }
          data->store_raw(i * 6, static_cast<uint32_t>(t));
          data->store_raw(i * 6 + 1, static_cast<uint32_t>(out_data));
          data->store_raw(i * 6 + 3, static_cast<uint32_t>(value_rsrc));
        }
      }
    }
  }
  VClass* ta_cls = state.linker->FindClass("Landroid/content/res/TypedArray;");
  if (ta_cls == nullptr || !CheckClassDefinition(state, ta_cls) ||
      !state.linker->InitializeClass(ta_cls, &state)) {
    state.ClearException();
    state.ThrowNew("Ljava/lang/InternalError;", "TypedArray missing");
    *ok = false;
    return r;
  }
  VObject* ta = state.linker->AllocObject(ta_cls);
  if (ta == nullptr) {
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "TypedArray alloc");
    *ok = false;
    return r;
  }
  pins.add(ta);
  VMethod* ctor = nullptr;
  for (auto& m : ta_cls->direct_methods) {
    if (m.name == "<init>" && m.param_types.size() == 4) {
      ctor = &m;
      break;
    }
  }
  if (ctor == nullptr) {
    state.ThrowNew("Ljava/lang/NoSuchMethodError;", "TypedArray.<init>");
    *ok = false;
    return r;
  }
  Value cargs[5] = {};
  cargs[0].ref = ta;
  {
    std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
    cargs[1].ref = reinterpret_cast<ObjHeader*>(g_context_resources);
  }
  cargs[2].ref = reinterpret_cast<ObjHeader*>(rsrcs);
  cargs[3].ref = reinterpret_cast<ObjHeader*>(data);
  cargs[4].i = length;
  Value ret{};
  if (!InvokeMethod(state, ctor, cargs, 5, &ret)) {
    *ok = false;
    return r;
  }
  if (!vm_attr_strings.empty()) {
    VClass* str_cls = state.linker->FindClass("Ljava/lang/String;");
    VClass* str_arr = str_cls != nullptr ? state.linker->FindArrayClass(str_cls) : nullptr;
    VArray* arr = str_arr != nullptr
                      ? state.linker->AllocArray(str_arr, static_cast<int32_t>(vm_attr_strings.size()))
                      : nullptr;
    pins.add(arr);
    if (arr != nullptr) {
      for (size_t i = 0; i < vm_attr_strings.size(); i++) {
        ObjHeader* sv = reinterpret_cast<ObjHeader*>(state.linker->AllocString(
            ResToU16(vm_attr_strings[i])));
        std::memcpy(arr->data() + i * 8, &sv, sizeof(sv));
      }
      if (VField* f = FindInstanceField(ta_cls, "mStrings")) {
        SetRefField(ta, f->offset, reinterpret_cast<ObjHeader*>(arr));
      }
    }
  }
  r.ref = reinterpret_cast<ObjHeader*>(ta);
  return r;
}

// Context.obtainStyledAttributes(int resid, int[] attrs)：AOSP ContextImpl 口径
// = getTheme().obtainStyledAttributes(resid, attrs, 0, 0)。不可复用
// CtxObtainStyledAttributes：后者首参按引用解，int 实参会被当成指针解引用。
Value CtxObtainStyledAttrsRes(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok) {
  *ok = true;
  Value r{};
  if (n < 2 || args[1].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "attrs == null");
    *ok = false;
    return r;
  }
  bool tok = true;
  Value theme = CtxGetTheme(state, self, nullptr, 0, &tok);
  if (!tok || theme.ref == nullptr) {
    state.ThrowNew("Ljava/lang/IllegalStateException;", "context has no theme");
    *ok = false;
    return r;
  }
  return ThemeObtainStyled28(state, reinterpret_cast<VObject*>(theme.ref), args, n, ok);
}

// ---- 资源主题面（Resources$Theme / Activity.getTheme）----
// 主题解析链：style 资源 -> parent 链上溯（LookupResourceStyle），attr id 命中
// 取 Res_value；TYPE_ATTRIBUTE 一跳再解析；TYPE_REFERENCE 经 lookup_value 收口。
// 产物 = lib TypedArray（mRsrcs/mData/mStrings 布局，getter 走真实值面）。

namespace {

std::string ThemeApkPath(VObject* theme) {
  VObject* res = reinterpret_cast<VObject*>(GetRefField(theme, 0));
  if (res == nullptr) return "";
  VField* f = FindInstanceField(res->klass, "mApkPath");
  ObjHeader* s = f != nullptr ? GetRefField(res, f->offset) : nullptr;
  return s != nullptr ? static_cast<VString*>(s)->ToModifiedUtf8() : "";
}

// AOSP ResTable 主题属性解析带引用深度/环路保护（reference loop），
// 避免 ?attr 自引用或互引用导致宿主栈溢出。深度上限对齐框架常见 32 层。
constexpr int kMaxThemeAttrResolveDepth = 32;
struct ThemeResolveStackGuard {
  std::vector<uint32_t>* stack;
  ~ThemeResolveStackGuard() { stack->pop_back(); }
};

bool ResolveThemeItemRec(const std::string& apk, std::vector<uint32_t>* chain,
                         uint32_t attr_id, uint8_t* out_type, uint32_t* out_data,
                         uint32_t* out_rsrc, std::string* out_string, int depth,
                         std::vector<uint32_t>* attr_stack) {
  const ResourceSeam* seam = GetResourceSeam();
  if (seam == nullptr || seam->lookup_style == nullptr) return false;
  if (depth >= kMaxThemeAttrResolveDepth) return false;
  for (uint32_t active : *attr_stack) {
    if (active == attr_id) return false;
  }
  attr_stack->push_back(attr_id);
  ThemeResolveStackGuard stack_guard{attr_stack};
  // attr -> 首个命中（近者优先：chain 从派生到基类）
  for (uint32_t style_id : *chain) {
    uint32_t cur = style_id;
    for (int depth = 0; depth < 32 && cur != 0; depth++) {
      std::string err;
      const apk::StyleLookup* style = nullptr;
      if (seam->lookup_style_cached != nullptr) {
        style = seam->lookup_style_cached(apk, cur, &err);
      } else {
        static thread_local apk::StyleLookup fallback;
        uint32_t p = 0;
        fallback.items.clear();
        if (seam->lookup_style != nullptr &&
            seam->lookup_style(apk, cur, &p, &fallback.items, &err)) {
          fallback.parent = p;
          style = &fallback;
        }
      }
      if (style == nullptr) break;
      const uint32_t parent = style->parent;
      for (const auto& it : style->items) {
        if (it.name != attr_id) continue;
        uint8_t t = it.type;
        uint32_t d = it.data;
        if (out_rsrc != nullptr) *out_rsrc = 0;
        if (t == 0x01 || t == 0x07) {  // reference：记 rsrc，解析终值
          if (out_rsrc != nullptr) *out_rsrc = d;
          uint8_t rt = 0;
          uint32_t rd = 0;
          std::string rs;
          std::string verr;
          bool vok = seam->lookup_value != nullptr &&
                     seam->lookup_value(apk, d, &rt, &rd, &rs, &verr);
          if (vok) {
            t = rt;
            d = rd;
            if (out_string != nullptr) *out_string = rs;
          }
        } else if (t == 0x02) {  // ?attr 主题引用（一跳）
          uint8_t rt = 0;
          uint32_t rd = 0;
          uint32_t rr = 0;
          std::string rs;
          if (ResolveThemeItemRec(apk, chain, d, &rt, &rd, &rr, &rs,
                                  depth + 1, attr_stack)) {
            t = rt;
            d = rd;
            if (out_rsrc != nullptr && rr != 0) *out_rsrc = rr;
            if (out_string != nullptr) *out_string = rs;
          }
        } else if (t == 0x03 && out_string != nullptr) {  // TYPE_STRING
          out_string->assign(it.string.data(), it.string.size());
        }
        *out_type = t;
        *out_data = d;
        return true;
      }
      cur = parent;
    }
  }
  return false;
}

bool ResolveThemeItem(const std::string& apk, std::vector<uint32_t>* chain,
                      uint32_t attr_id, uint8_t* out_type, uint32_t* out_data,
                      uint32_t* out_rsrc, std::string* out_string) {
  std::vector<uint32_t> attr_stack;
  return ResolveThemeItemRec(apk, chain, attr_id, out_type, out_data, out_rsrc,
                             out_string, 0, &attr_stack);
}

// 主题对象懒建（Activity.getTheme / Context.getTheme 落点）
VObject* MakeThemeFor(VMState& state, VObject* resources, int32_t theme_res_id) {
  VClass* theme_cls = state.linker->FindClass("Landroid/content/res/Resources$Theme;");
  if (theme_cls == nullptr || !CheckClassDefinition(state, theme_cls) ||
      !state.linker->InitializeClass(theme_cls, &state)) {
    state.ClearException();
    return nullptr;
  }
  VObject* theme = state.linker->AllocObject(theme_cls);
  if (theme == nullptr) return nullptr;
  SetRefField(theme, 0, reinterpret_cast<ObjHeader*>(resources));
  VField* id_f = FindInstanceField(theme_cls, "mThemeResId");
  if (id_f != nullptr) SetIField(theme, id_f->offset, theme_res_id);
  return theme;
}

// TypedArray 装配（attrs -> 解析值；getBoolean/getInt/getString 真实可用）
VObject* BuildTypedArray(VMState& state, VObject* resources, const std::string& apk,
                         const std::vector<uint32_t>& chain, ObjHeader* attrs_ref) {
  VArray* attrs = reinterpret_cast<VArray*>(attrs_ref);
  int32_t length = attrs != nullptr ? attrs->length : 0;
  VClass* int_arr = state.linker->FindClass("[I");
  VClass* ta_cls = state.linker->FindClass("Landroid/content/res/TypedArray;");
  if (int_arr == nullptr || ta_cls == nullptr || !CheckClassDefinition(state, ta_cls) ||
      !state.linker->InitializeClass(ta_cls, &state)) {
    state.ClearException();
    return nullptr;
  }
  VArray* rsrcs = state.linker->AllocArray(int_arr, length);
  if (rsrcs == nullptr) return nullptr;
  TempPinSet pins(state);
  pins.add(rsrcs);
  VArray* data = state.linker->AllocArray(int_arr, length * 6);
  if (data == nullptr) return nullptr;
  pins.add(data);
  std::vector<std::string> strings;
  int32_t resolved = 0;
  auto set_i = [&](VArray* a, int32_t idx, int32_t v) {
    a->store_raw(idx, static_cast<uint32_t>(v));
  };
  for (int32_t i = 0; i < length; i++) {
    int32_t attr_id = static_cast<int32_t>(attrs->load_raw(i));
    uint8_t type = 0;
    uint32_t value = 0;
    uint32_t rsrc = 0;
    std::string str;
    if (!ResolveThemeItem(apk, const_cast<std::vector<uint32_t>*>(&chain),
                          static_cast<uint32_t>(attr_id), &type, &value, &rsrc, &str)) {
      // 未声明：rsrcs 留 0 + data 留 TYPE_NULL（getter 回落 defValue）。
      // AOSP TypedArray.mRsrcs[i] 只在属性确有取值时非 0，getIndexCount()
      // 统计的正是这些下标。旧实现先无条件写 attr_id 再 continue，于是
      // obtainStyledAttributes(null, styleable) 也报满表下标——像
      // ConstraintLayout.LayoutParams 那种「读到某属性即改写另一字段」的
      // 构造函数会在属性缺省时误触发：命中 layout_constraintHeight_percent
      // 一项就把 matchConstraintDefaultHeight 改成 PERCENT、percent 停在默认
      // 1.0，match_constraint 子项被撑成整父高，后面的兄弟被挤出容器。
      continue;
    }
    resolved++;
    set_i(rsrcs, i, rsrc != 0 ? static_cast<int32_t>(rsrc) : attr_id);
    // AOSP TypedArray 每项第 4 槽（STYLE_RESOURCE_ID）保存该属性值引用的资源 id；
    // getResourceId 必须读它（值已被解析成终值时不能靠 type==REFERENCE 判断）。
    set_i(data, i * 6 + 3, static_cast<int32_t>(rsrc));
    if (type == 0x03) {  // TYPE_STRING：data = mStrings 下标
      strings.push_back(str);
      set_i(data, i * 6, static_cast<int32_t>(type));
      set_i(data, i * 6 + 1, static_cast<int32_t>(strings.size() - 1));
    } else {
      set_i(data, i * 6, static_cast<int32_t>(type));
      set_i(data, i * 6 + 1, static_cast<int32_t>(value));
    }
  }
  if (nestvm::runtime::VerboseDiagnosticsEnabled()) {
    NESTVM_VERBOSE_LOGI("NestVmTheme",
                        "obtainStyledAttributes len=%d resolved=%d", length, resolved);
  }
  VObject* ta = state.linker->AllocObject(ta_cls);
  if (ta == nullptr) return nullptr;
  pins.add(ta);
  VMethod* ctor = nullptr;
  for (auto& m : ta_cls->direct_methods) {
    if (m.name == "<init>" && m.param_types.size() == 4) {
      ctor = &m;
      break;
    }
  }
  if (ctor == nullptr) return nullptr;
  Value cargs[5] = {};
  cargs[0].ref = ta;
  cargs[1].ref = reinterpret_cast<ObjHeader*>(resources);
  cargs[2].ref = reinterpret_cast<ObjHeader*>(rsrcs);
  cargs[3].ref = reinterpret_cast<ObjHeader*>(data);
  cargs[4].i = length;
  Value ret{};
  if (!InvokeMethod(state, ctor, cargs, 5, &ret)) return nullptr;
  if (!strings.empty()) {
    VClass* str_cls = state.linker->FindClass("Ljava/lang/String;");
    VClass* str_arr = str_cls != nullptr ? state.linker->FindArrayClass(str_cls) : nullptr;
    VArray* arr = str_arr != nullptr
                      ? state.linker->AllocArray(str_arr, static_cast<int32_t>(strings.size()))
                      : nullptr;
    pins.add(arr);
    if (arr != nullptr) {
      for (size_t i = 0; i < strings.size(); i++) {
        ObjHeader* s = reinterpret_cast<ObjHeader*>(state.linker->AllocString(
            ResToU16(strings[i])));
        std::memcpy(arr->data() + i * 8, &s, sizeof(s));
      }
      if (VField* f = FindInstanceField(ta_cls, "mStrings")) {
        SetRefField(ta, f->offset, reinterpret_cast<ObjHeader*>(arr));
      }
    }
  }
  return ta;
}

std::vector<uint32_t> ThemeChain(int32_t theme_res_id) {
  // AOSP Resources.Theme 从系统默认主题起步，再在其上 applyStyle 应用
  // manifest/Activity 主题。没有父级的自定义主题（例如只声明一两个属性的
  // 薄样式）仍会继承 DeviceDefault 的窗口背景、色板与控件 textAppearance；
  // 不能把主题链断在自身，否则全部属性回落到硬编码缺省值。
  constexpr uint32_t kDefaultSystemTheme = 0x0103013fu;  // Theme.DeviceDefault.Light.DarkActionBar
  std::vector<uint32_t> chain;
  if (theme_res_id != 0) chain.push_back(static_cast<uint32_t>(theme_res_id));
  if (chain.empty() || chain.back() != kDefaultSystemTheme) {
    chain.push_back(kDefaultSystemTheme);
  }
  return chain;
}

}  // namespace

void SetAppThemeResId(int32_t res_id) {
  std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
  g_app_theme_res_id = res_id;
}
int32_t GetAppThemeResId() {
  std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
  return g_app_theme_res_id;
}

namespace {

bool IsAxmlBytes(const std::vector<uint8_t>& b) {
  return b.size() > 8 && b[0] == 0x03 && b[1] == 0x00 && b[2] == 0x08;
}

bool LoadRawBitmapResource(const std::string& apk, uint32_t res_id,
                           std::vector<uint8_t>* out) {
  if (res_id == 0 || out == nullptr) return false;
  const ResourceSeam* seam = GetResourceSeam();
  if (seam == nullptr || seam->open_resource_file == nullptr) return false;
  std::string entry;
  std::vector<uint8_t> bytes;
  std::string err;
  if (!seam->open_resource_file(apk, res_id, &entry, &bytes, &err) || bytes.empty()) {
    return false;
  }
  if (IsAxmlBytes(bytes)) return false;
  *out = std::move(bytes);
  return !out->empty();
}

// Android 12+ SplashScreen 图标资源解析：
// - 位图资源：直接作为单层图标；
// - <adaptive-icon>：读取 <background>/<foreground> 的 android:drawable，
//   拆成两张位图交宿主按系统 AdaptiveIconDrawable 掩码合成（同一 AOSP 口径）。
bool ResolveStartingIconResource(const std::string& apk, uint32_t res_id,
                                 StartingWindowTheme* out) {
  if (res_id == 0 || out == nullptr) return false;
  const ResourceSeam* seam = GetResourceSeam();
  if (seam == nullptr || seam->open_resource_file == nullptr) return false;
  std::string entry;
  std::vector<uint8_t> bytes;
  std::string err;
  if (!seam->open_resource_file(apk, res_id, &entry, &bytes, &err) || bytes.empty()) {
    return false;
  }
  if (!IsAxmlBytes(bytes)) {
    out->icon_kind = 1;
    out->icon_bitmap = std::move(bytes);
    return true;
  }
  if (seam->parse_xml_events == nullptr) return false;
  std::vector<apk::XmlResEvent> events;
  if (!seam->parse_xml_events(bytes, &events, &err)) return false;
  bool adaptive = false;
  std::vector<uint8_t> bg;
  std::vector<uint8_t> fg;
  for (const auto& e : events) {
    if (e.type != apk::XmlResEvent::kStartTag) continue;
    if (!adaptive) {
      if (e.name == "adaptive-icon") adaptive = true;
      continue;
    }
    if (e.name != "background" && e.name != "foreground") continue;
    uint32_t layer_res = 0;
    for (const auto& a : e.attrs) {
      if (a.res_id != 0x01010199u) continue;  // android:drawable
      if (a.value_type == 0x01 || a.value_type == 0x07) {
        layer_res = a.value_data;
      } else if (a.value_data != 0) {
        layer_res = a.value_data;
      }
    }
    if (layer_res == 0) continue;
    std::vector<uint8_t> layer;
    if (!LoadRawBitmapResource(apk, layer_res, &layer)) continue;
    if (e.name == "background") {
      bg = std::move(layer);
    } else {
      fg = std::move(layer);
    }
  }
  if (adaptive && !fg.empty()) {
    out->icon_kind = 2;
    out->icon_background = std::move(bg);
    out->icon_foreground = std::move(fg);
    return true;
  }
  return false;
}

}  // namespace

// AOSP starting window 语义：Android 12+ SplashScreen 以 160dp 应用图标 +
// windowSplashScreenBackground 为首帧前预览层；同时兼容旧主题 windowBackground
// 的 layer-list 颜色/位图兜底。主题选择 = activity theme 优先、application theme
// 兜底（AOSP ActivityInfo.getThemeResource()）。纯 VM 侧解析，宿主只做显示。
bool ResolveStartingWindowTheme(const std::string& apk, int32_t theme_res_id,
                                int32_t app_icon_res, StartingWindowTheme* out) {
  if (out == nullptr) return false;
  StartingWindowTheme info;
  const ResourceSeam* seam = GetResourceSeam();
  if (seam == nullptr || seam->lookup_style == nullptr) return false;
  std::vector<uint32_t> chain = ThemeChain(theme_res_id);
  if (chain.empty()) return false;

  // 1. windowBackground：颜色 / layer-list 位图（旧形态 + 背景色来源）
  {
    uint8_t type = 0;
    uint32_t data = 0;
    uint32_t rsrc = 0;
    std::string str;
    if (ResolveThemeItem(apk, &chain, 0x01010054 /*android:windowBackground*/, &type, &data,
                         &rsrc, &str)) {
      if (type >= 0x1c && type <= 0x1f) {
        info.color = data;
      } else {
        uint32_t res = rsrc;
        if (res == 0 && (type == 0x01 || type == 0x07)) res = data;
        std::string entry;
        std::vector<uint8_t> bytes;
        std::string err;
        if (res != 0 && seam->open_resource_file != nullptr &&
            seam->open_resource_file(apk, res, &entry, &bytes, &err) && !bytes.empty()) {
          if (!IsAxmlBytes(bytes)) {
            // windowBackground 为整张位图：AOSP 启动窗取该 drawable 的单一
            // 不透明底色（宿主按位图平均色计算），不是固定白色。
            info.bitmap = std::move(bytes);
            info.color = 0;
          } else if (seam->parse_xml_events != nullptr) {
            bool explicit_color = false;
            std::vector<apk::XmlResEvent> events;
            if (seam->parse_xml_events(bytes, &events, &err)) {
              for (const auto& e : events) {
                if (e.type != apk::XmlResEvent::kStartTag) continue;
                for (const auto& a : e.attrs) {
                  if (a.res_id == 0x010100af) {  // android:gravity
                    info.gravity = static_cast<int32_t>(a.value_data);
                    continue;
                  }
                  uint32_t ref = a.value_data;
                  bool is_ref = a.value_type == 0x01 || a.value_type == 0x07;
                  if (a.res_id == 0x01010199 && is_ref) {  // item android:drawable
                    uint8_t vt = 0;
                    uint32_t vd = 0;
                    std::string vs;
                    if (seam->lookup_value != nullptr &&
                        seam->lookup_value(apk, ref, &vt, &vd, &vs, &err) &&
                        vt >= 0x1c && vt <= 0x1f) {
                      info.color = vd;
                      explicit_color = true;
                    } else {
                      std::vector<uint8_t> b2;
                      if (seam->open_resource_file != nullptr &&
                          seam->open_resource_file(apk, ref, &entry, &b2, &err) &&
                          !b2.empty() && !IsAxmlBytes(b2) && info.bitmap.empty()) {
                        // layer-list 可能含多层位图：启动窗底色取首层（铺底
                        // 的全屏背景层），后续 logo/标语层不能覆盖它。
                        info.bitmap = std::move(b2);
                      }
                    }
                  } else if (a.res_id == 0x01010119 && is_ref) {  // bitmap src
                    std::vector<uint8_t> b2;
                    if (seam->open_resource_file != nullptr &&
                        seam->open_resource_file(apk, ref, &entry, &b2, &err) &&
                        !b2.empty() && !IsAxmlBytes(b2) && info.bitmap.empty()) {
                      info.bitmap = std::move(b2);
                    }
                  }
                }
              }
            }
            if (!explicit_color && !info.bitmap.empty()) {
              // 无显式纯色：标记 0 交宿主从底层位图提取平均底色（与系统
              // Android 12+ 从 windowBackground drawable 取启动底色的口径一致）。
              info.color = 0;
            }
          }
        }
      }
    }
  }

  // 2. Android 12+ SplashScreen 背景色（优先于 windowBackground）
  {
    uint8_t type = 0;
    uint32_t data = 0;
    uint32_t rsrc = 0;
    std::string str;
    if (ResolveThemeItem(apk, &chain, 0x0101062c /*windowSplashScreenBackground*/, &type,
                         &data, &rsrc, &str)) {
      uint32_t splash_color = 0;
      if (type >= 0x1c && type <= 0x1f) {
        splash_color = data;
      } else if (rsrc != 0 && seam->lookup_value != nullptr) {
        uint8_t vt = 0;
        uint32_t vd = 0;
        std::string vs;
        std::string err;
        if (seam->lookup_value(apk, rsrc, &vt, &vd, &vs, &err) && vt >= 0x1c && vt <= 0x1f) {
          splash_color = vd;
        }
      }
      // 透明（framework 基类默认 @color/transparent）视为未设置，保留
      // windowBackground 解析出的背景色（AOSP 启动窗口不显示透明底）。
      if ((splash_color & 0xFF000000u) != 0) info.color = splash_color;
    }
  }

  // 3. Android 12+ SplashScreen 图标：windowSplashScreenAnimatedIcon 优先，
  //    缺省回落到 <application android:icon>。
  {
    uint32_t icon_res = 0;
    uint8_t type = 0;
    uint32_t data = 0;
    uint32_t rsrc = 0;
    std::string str;
    if (ResolveThemeItem(apk, &chain, 0x0101062d /*windowSplashScreenAnimatedIcon*/, &type,
                         &data, &rsrc, &str)) {
      if (rsrc != 0) {
        icon_res = rsrc;
      } else if ((type == 0x01 || type == 0x07) && data != 0) {
        icon_res = data;
      }
    }
    if (icon_res == 0 && app_icon_res != 0) {
      icon_res = static_cast<uint32_t>(app_icon_res);
    }
    bool icon_ok = ResolveStartingIconResource(apk, icon_res, &info);
    if (!icon_ok && app_icon_res != 0 &&
        icon_res != static_cast<uint32_t>(app_icon_res)) {
      icon_ok = ResolveStartingIconResource(apk, static_cast<uint32_t>(app_icon_res), &info);
    }
    if (icon_ok) {
      info.icon_size_px = static_cast<int32_t>(std::lround(160.0f * GuestDensity()));
    }
  }

  *out = std::move(info);
  return true;
}

// 首帧后 Activity 窗口背景：AOSP 由 DecorView 按主题 android:windowBackground
// 绘制，位于内容树之后。返回颜色或 guest APK drawable 资源 id（宿主用真实
// ResourceTable 装载 layer-list/bitmap，保持 bitmap density/gravity/inset 语义）。
bool ResolveWindowBackgroundTheme(const std::string& apk, int32_t theme_res_id,
                                  uint32_t* out_color, int32_t* out_resource_id) {
  if (out_color != nullptr) *out_color = 0;
  if (out_resource_id != nullptr) *out_resource_id = 0;
  const ResourceSeam* seam = GetResourceSeam();
  if (seam == nullptr || seam->lookup_style == nullptr) return false;
  std::vector<uint32_t> chain = ThemeChain(theme_res_id);
  if (chain.empty()) return false;
  uint8_t type = 0;
  uint32_t data = 0;
  uint32_t rsrc = 0;
  std::string str;
  if (!ResolveThemeItem(apk, &chain, 0x01010054 /*android:windowBackground*/, &type,
                        &data, &rsrc, &str)) {
    return false;
  }
  if (type >= 0x1c && type <= 0x1f) {
    if (out_color != nullptr) *out_color = data;
    return true;
  }
  uint32_t res = rsrc;
  if (res == 0 && (type == 0x01 || type == 0x07)) res = data;
  if (res == 0) return false;
  if (seam->lookup_value != nullptr) {
    uint8_t vt = 0;
    uint32_t vd = 0;
    std::string vs;
    std::string err;
    if (seam->lookup_value(apk, res, &vt, &vd, &vs, &err) &&
        vt >= 0x1c && vt <= 0x1f) {
      if (out_color != nullptr) *out_color = vd;
      return true;
    }
  }
  if (out_resource_id != nullptr) *out_resource_id = static_cast<int32_t>(res);
  return true;
}

bool ResolveThemeColorAttr(const std::string& apk, int32_t theme_res_id,
                           uint32_t attr_id, uint32_t* out_color);

bool ResolveColorListDefaultColor(const std::string& apk, int32_t theme_res_id,
                                  uint32_t res_id, uint32_t* out_color) {
  const ResourceSeam* seam = GetResourceSeam();
  if (seam == nullptr || seam->open_resource_file == nullptr ||
      seam->parse_xml_events == nullptr || out_color == nullptr) {
    return false;
  }
  std::string entry;
  std::vector<uint8_t> bytes;
  std::string err;
  if (!seam->open_resource_file(apk, res_id, &entry, &bytes, &err)) return false;
  std::vector<apk::XmlResEvent> events;
  if (!seam->parse_xml_events(bytes, &events, &err)) return false;
  bool is_color_list = false;
  for (const auto& e : events) {
    if (e.type == apk::XmlResEvent::kStartTag && e.name == "selector") {
      is_color_list = true;
      break;
    }
  }
  if (!is_color_list) return false;
  bool have_fallback = false;
  uint32_t fallback_color = 0;
  for (const auto& e : events) {
    if (e.type != apk::XmlResEvent::kStartTag || e.name != "item") continue;
    bool has_color = false;
    bool has_state = false;
    uint32_t color = 0;
    for (const auto& a : e.attrs) {
      if (a.res_id == 0x010101a5u) {  // android:color
        has_color = true;
        uint8_t t = a.value_type;
        uint32_t d = a.value_data;
        if (t == 0x02) {  // ?attr/... 主题属性引用
          uint32_t theme_color = 0;
          if (ResolveThemeColorAttr(apk, theme_res_id, d, &theme_color)) {
            t = 0x1c;
            d = theme_color;
          }
        } else if (t == 0x01 || t == 0x07) {
          uint8_t rt = 0;
          uint32_t rd = 0;
          std::string rs, verr;
          if (seam->lookup_value != nullptr &&
              seam->lookup_value(apk, d, &rt, &rd, &rs, &verr)) {
            t = rt;
            d = rd;
          }
        }
        if (t >= 0x1c && t <= 0x1f) color = d;
      } else if (a.res_id == 0) {
        continue;
      } else {
        // 任一状态限定（即使值为 false，如 state_enabled=false）都说明该
        // item 不是默认项；默认项应是无状态属性的兜底条目。
        has_state = true;
      }
    }
    if (!has_color) continue;
    if (!has_state) {
      *out_color = color;
      return true;
    }
    if (!have_fallback) {
      have_fallback = true;
      fallback_color = color;
    }
  }
  if (have_fallback) {
    *out_color = fallback_color;
    return true;
  }
  return false;
}

// 解析“主题 defStyleAttr 样式链 -> textAppearance 样式链 -> textColor”。
// 对齐 AOSP TextView/Button 的默认 textAppearance（如 Widget.TextView 的
// textAppearanceSmall -> ?textColorTertiary）。
bool ResolveThemeStyleColorAttr(const std::string& apk, int32_t theme_res_id,
                                uint32_t def_style_attr, uint32_t text_appearance_attr,
                                uint32_t color_attr, uint32_t* out_color) {
  if (out_color == nullptr) return false;
  const ResourceSeam* seam = GetResourceSeam();
  if (seam == nullptr || seam->lookup_style_cached == nullptr) return false;
  std::vector<uint32_t> chain = ThemeChain(theme_res_id);
  auto find_style_item = [&](uint32_t style_id, uint32_t attr_id, uint8_t* t, uint32_t* d) {
    uint32_t cur = style_id;
    for (int depth = 0; depth < 32 && cur != 0; ++depth) {
      std::string err;
      const apk::StyleLookup* style = seam->lookup_style_cached(apk, cur, &err);
      if (style == nullptr) break;
      for (const auto& it : style->items) {
        if (it.name != attr_id) continue;
        *t = it.type;
        *d = it.data;
        return true;
      }
      cur = style->parent;
    }
    return false;
  };
  auto resolve_theme_ref_style = [&](uint32_t attr_id, uint32_t* out_style) {
    uint8_t t = 0;
    uint32_t d = 0;
    uint32_t r = 0;
    std::string s;
    if (!ResolveThemeItem(apk, &chain, attr_id, &t, &d, &r, &s)) return false;
    if ((t == 0x01 || t == 0x07 || t == 0x02) && d != 0) {
      *out_style = r != 0 ? r : d;
      return true;
    }
    if (r != 0) {
      *out_style = r;
      return true;
    }
    return false;
  };
  uint32_t base_style = 0;
  if (!resolve_theme_ref_style(def_style_attr, &base_style) || base_style == 0) return false;
  uint8_t ap_type = 0;
  uint32_t ap_data = 0;
  if (!find_style_item(base_style, text_appearance_attr, &ap_type, &ap_data)) return false;
  uint32_t appearance_style = 0;
  if (ap_type == 0x01 || ap_type == 0x07) {
    appearance_style = ap_data;
  } else if (ap_type == 0x02) {
    uint8_t t = 0;
    uint32_t d = 0;
    uint32_t r = 0;
    std::string s;
    if (!ResolveThemeItem(apk, &chain, ap_data, &t, &d, &r, &s)) return false;
    appearance_style = r != 0 ? r : d;
  }
  if (appearance_style == 0) return false;
  uint8_t ct = 0;
  uint32_t cd = 0;
  if (!find_style_item(appearance_style, color_attr, &ct, &cd)) return false;
  if (ct >= 0x1c && ct <= 0x1f) {
    *out_color = cd;
    return true;
  }
  if (ct == 0x02) {
    return ResolveThemeColorAttr(apk, theme_res_id, cd, out_color);
  }
  if (ct == 0x01 || ct == 0x07) {
    uint8_t vt = 0;
    uint32_t vd = 0;
    std::string vs, verr;
    if (seam->lookup_value != nullptr &&
        seam->lookup_value(apk, cd, &vt, &vd, &vs, &verr)) {
      if (vt >= 0x1c && vt <= 0x1f) {
        *out_color = vd;
        return true;
      }
    }
    return ResolveColorListDefaultColor(apk, theme_res_id, cd, out_color);
  }
  return false;
}

bool ResolveThemeColorAttr(const std::string& apk, int32_t theme_res_id,
                           uint32_t attr_id, uint32_t* out_color) {
  if (out_color == nullptr) return false;
  // 资源表在进程内不可变：按 (apk, theme, attr) 缓存解析结果，避免每帧
  // 快照重复走 style 链/资源表查询（冷解析在快照中曾达数十 ms）。
  struct ThemeColorCacheEntry {
    std::string apk;
    int32_t theme;
    uint32_t attr;
    bool ok;
    uint32_t color;
  };
  static thread_local ThemeColorCacheEntry tc_cache[64] = {};
  static thread_local uint32_t tc_next = 0;
  for (const auto& e : tc_cache) {
    if (e.theme == theme_res_id && e.attr == attr_id && e.apk == apk) {
      if (e.ok && out_color != nullptr) *out_color = e.color;
      return e.ok;
    }
  }
  std::vector<uint32_t> chain = ThemeChain(theme_res_id);
  uint8_t type = 0;
  uint32_t data = 0;
  uint32_t rsrc = 0;
  std::string value;
  if (!ResolveThemeItem(apk, &chain, attr_id, &type, &data, &rsrc, &value)) return false;
  const ResourceSeam* seam = GetResourceSeam();
  if (seam != nullptr && seam->lookup_value != nullptr && rsrc != 0) {
    uint8_t resolved_type = 0;
    uint32_t resolved_data = 0;
    std::string resolved_value;
    std::string error;
    if (seam->lookup_value(apk, rsrc, &resolved_type, &resolved_data, &resolved_value,
                           &error)) {
      type = resolved_type;
      data = resolved_data;
    }
  }
  if (!(type >= 0x1c && type <= 0x1f) && rsrc != 0) {
    // 主题颜色可能是 res/color/<selector>.xml（ColorStateList），
    // 例如深色 Material 的 textColorPrimary；取默认可绘制态颜色。
    uint32_t default_color = 0;
    if (ResolveColorListDefaultColor(apk, theme_res_id, rsrc, &default_color)) {
      type = 0x1c;
      data = default_color;
    }
  }
  const bool ok = (type >= 0x1c && type <= 0x1f);
  if (ok) *out_color = data;
  {
    ThemeColorCacheEntry& slot = tc_cache[tc_next++ & 63u];
    slot.apk = apk;
    slot.theme = theme_res_id;
    slot.attr = attr_id;
    slot.ok = ok;
    slot.color = ok ? data : 0;
  }
  return ok;
}

bool ResolveThemeReferenceAttr(const std::string& apk, int32_t theme_res_id,
                               uint32_t attr_id, uint32_t* out_res_id) {
  if (out_res_id == nullptr) return false;
  std::vector<uint32_t> chain = ThemeChain(theme_res_id);
  uint8_t type = 0;
  uint32_t data = 0;
  uint32_t rsrc = 0;
  std::string value;
  if (!ResolveThemeItem(apk, &chain, attr_id, &type, &data, &rsrc, &value)) return false;
  if ((type == 0x01 || type == 0x07) && data != 0) {
    *out_res_id = data;
    return true;
  }
  if (rsrc != 0) {
    *out_res_id = rsrc;
    return true;
  }
  return false;
}

bool ResolveThemeAttrValue(const std::string& apk, int32_t theme_res_id,
                           uint32_t attr_id, uint8_t* out_type,
                           uint32_t* out_data, std::string* out_string) {
  if (out_type == nullptr || out_data == nullptr) return false;
  std::vector<uint32_t> chain = ThemeChain(theme_res_id);
  uint32_t rsrc = 0;
  std::string value;
  if (!ResolveThemeItem(apk, &chain, attr_id, out_type, out_data, &rsrc, &value)) {
    return false;
  }
  if (out_string != nullptr) *out_string = value;
  return true;
}

bool ResolveThemeBoolAttr(const std::string& apk, int32_t theme_res_id,
                          uint32_t attr_id, bool* out_value) {
  if (out_value == nullptr) return false;
  std::vector<uint32_t> chain = ThemeChain(theme_res_id);
  uint8_t type = 0;
  uint32_t data = 0;
  uint32_t rsrc = 0;
  std::string value;
  if (!ResolveThemeItem(apk, &chain, attr_id, &type, &data, &rsrc, &value)) return false;
  if (type != 0x12 && type != 0x10 && type != 0x11) return false;  // boolean / int
  *out_value = data != 0;
  return true;
}

// 解析“主题的 defStyleAttr 样式链 -> textAppearance 样式链 -> bool 属性”。
// 用于 Button 等控件按真实主题样式决定 textAllCaps，而不是写死某个值。
bool ResolveThemeStyleBoolAttr(const std::string& apk, int32_t theme_res_id,
                               uint32_t def_style_attr, uint32_t text_appearance_attr,
                               uint32_t bool_attr, bool* out_value) {
  if (out_value == nullptr) return false;
  const ResourceSeam* seam = GetResourceSeam();
  if (seam == nullptr || seam->lookup_style_cached == nullptr) return false;
  std::vector<uint32_t> chain = ThemeChain(theme_res_id);
  auto style_lookup = [&](uint32_t style_id) -> const apk::StyleLookup* {
    std::string err;
    return seam->lookup_style_cached(apk, style_id, &err);
  };
  auto find_style_item = [&](uint32_t style_id, uint32_t attr_id, uint8_t* t, uint32_t* d) {
    uint32_t cur = style_id;
    for (int depth = 0; depth < 32 && cur != 0; ++depth) {
      const apk::StyleLookup* style = style_lookup(cur);
      if (style == nullptr) break;
      for (const auto& it : style->items) {
        if (it.name != attr_id) continue;
        *t = it.type;
        *d = it.data;
        return true;
      }
      cur = style->parent;
    }
    return false;
  };
  auto resolve_theme_ref_style = [&](uint32_t attr_id, uint32_t* out_style) {
    uint8_t t = 0;
    uint32_t d = 0;
    uint32_t r = 0;
    std::string s;
    if (!ResolveThemeItem(apk, &chain, attr_id, &t, &d, &r, &s)) return false;
    if ((t == 0x01 || t == 0x07 || t == 0x02) && d != 0) {
      *out_style = r != 0 ? r : d;
      return true;
    }
    if (r != 0) {
      *out_style = r;
      return true;
    }
    return false;
  };
  uint32_t button_style = 0;
  if (!resolve_theme_ref_style(def_style_attr, &button_style) || button_style == 0) {
    return false;
  }
  uint8_t ap_type = 0;
  uint32_t ap_data = 0;
  if (!find_style_item(button_style, text_appearance_attr, &ap_type, &ap_data)) return false;
  uint32_t appearance_style = 0;
  if (ap_type == 0x01 || ap_type == 0x07) {
    appearance_style = ap_data;
  } else if (ap_type == 0x02) {
    uint8_t t = 0;
    uint32_t d = 0;
    uint32_t r = 0;
    std::string s;
    if (!ResolveThemeItem(apk, &chain, ap_data, &t, &d, &r, &s)) return false;
    appearance_style = (r != 0 ? r : d);
  }
  if (appearance_style == 0) return false;
  uint8_t bt = 0;
  uint32_t bd = 0;
  if (!find_style_item(appearance_style, bool_attr, &bt, &bd)) return false;
  if (bt == 0x12 || bt == 0x10 || bt == 0x11) {
    *out_value = bd != 0;
    return true;
  }
  if (bt == 0x01 || bt == 0x07) {
    std::string err;
    uint8_t vt = 0;
    uint32_t vd = 0;
    std::string vs;
    if (seam->lookup_value != nullptr &&
        seam->lookup_value(apk, bd, &vt, &vd, &vs, &err) &&
        (vt == 0x12 || vt == 0x10 || vt == 0x11)) {
      *out_value = vd != 0;
      return true;
    }
    return false;
  }
  if (bt == 0x02) {
    uint8_t vt = 0;
    uint32_t vd = 0;
    uint32_t vr = 0;
    std::string vs;
    if (ResolveThemeItem(apk, &chain, bd, &vt, &vd, &vr, &vs) &&
        (vt == 0x12 || vt == 0x10 || vt == 0x11)) {
      *out_value = vd != 0;
      return true;
    }
  }
  return false;
}

// 解析“主题 defStyleAttr 样式链 -> 资源属性”（如 Button/ToggleButton 的
// background=@drawable/...）。style item 直接给出资源引用，或经 ?attr 间接引用。
bool ResolveThemeStyleResourceAttr(const std::string& apk, int32_t theme_res_id,
                                   uint32_t def_style_attr, uint32_t attr_id,
                                   uint32_t* out_res_id) {
  if (out_res_id == nullptr || def_style_attr == 0 || attr_id == 0) return false;
  const ResourceSeam* seam = GetResourceSeam();
  if (seam == nullptr || seam->lookup_style_cached == nullptr) return false;
  std::vector<uint32_t> chain = ThemeChain(theme_res_id);
  auto find_style_item = [&](uint32_t style_id, uint32_t attr, uint8_t* t, uint32_t* d) {
    uint32_t cur = style_id;
    for (int depth = 0; depth < 32 && cur != 0; ++depth) {
      std::string err;
      const apk::StyleLookup* style = seam->lookup_style_cached(apk, cur, &err);
      if (style == nullptr) break;
      for (const auto& it : style->items) {
        if (it.name != attr) continue;
        *t = it.type;
        *d = it.data;
        return true;
      }
      cur = style->parent;
    }
    return false;
  };
  auto resolve_theme_ref = [&](uint32_t attr, uint32_t* out_ref) {
    uint8_t t = 0;
    uint32_t d = 0;
    uint32_t r = 0;
    std::string s;
    if (!ResolveThemeItem(apk, &chain, attr, &t, &d, &r, &s)) return false;
    if ((t == 0x01 || t == 0x07) && d != 0) {
      *out_ref = d;
      return true;
    }
    if (r != 0) {
      *out_ref = r;
      return true;
    }
    return false;
  };
  uint32_t base_style = 0;
  if (!resolve_theme_ref(def_style_attr, &base_style) || base_style == 0) return false;
  uint8_t t = 0;
  uint32_t d = 0;
  if (!find_style_item(base_style, attr_id, &t, &d) || d == 0) return false;
  if (t == 0x01 || t == 0x07) {
    *out_res_id = d;
    return true;
  }
  if (t == 0x02) {
    return resolve_theme_ref(d, out_res_id);
  }
  return false;
}

// 包装 Context 主题面（AOSP ContextThemeWrapper）：mThemeResId 字段优先于
// app 主题（wrapContext 的 defStyle 语义）；字段不存在回落 app 主题。
int32_t ContextOwnThemeResId(VObject* self) {
  if (self != nullptr) {
    if (VField* f = FindInstanceField(self->klass, "mThemeResId")) {
      int32_t id = GetIField(self, f->offset);
      if (id != 0) return id;
    }
  }
  std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
  return g_app_theme_res_id;
}

Value ContextThemeWrapperInitRes(VMState& state, VObject* self, const Value* args, size_t n,
                                 bool* ok) {
  *ok = true;
  if (n >= 1) {
    VField* base_f = FindInstanceField(self->klass, "mBase");
    if (base_f != nullptr) SetRefField(self, base_f->offset, args[0].ref);
  }
  if (n >= 2) {
    if (VField* f = FindInstanceField(self->klass, "mThemeResId")) {
      SetIField(self, f->offset, args[1].i);
    }
  }
  (void)state;
  return Value{};
}

Value ContextThemeWrapperInitTheme(VMState& state, VObject* self, const Value* args, size_t n,
                                   bool* ok) {
  *ok = true;
  if (n >= 1) {
    VField* base_f = FindInstanceField(self->klass, "mBase");
    if (base_f != nullptr) SetRefField(self, base_f->offset, args[0].ref);
  }
  (void)state;
  return Value{};
}

Value ContextThemeWrapperSetTheme(VMState& state, VObject* self, const Value* args, size_t n,
                                  bool* ok) {
  (void)state;
  *ok = true;
  if (n >= 1) {
    if (VField* f = FindInstanceField(self->klass, "mThemeResId")) {
      SetIField(self, f->offset, args[0].i);
    }
  }
  return Value{};
}

// Activity.getTheme()/Context.getTheme()：mTheme 懒建（app 主题 = manifest
// application/activity theme；未声明 = 0 = 全缺省）
Value CtxGetTheme(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VField* th_f = FindInstanceField(self->klass, "mTheme");
  VObject* theme = th_f != nullptr ? reinterpret_cast<VObject*>(GetRefField(self, th_f->offset))
                                   : nullptr;
  if (theme != nullptr) {
    r.ref = reinterpret_cast<ObjHeader*>(theme);
    return r;
  }
  VObject* res = CtxResourcesSnapshot();
  theme = MakeThemeFor(state, res, ContextOwnThemeResId(self));
  if (theme == nullptr) {
    *ok = false;
    return r;
  }
  if (th_f == nullptr) {
    // 类未预留 mTheme 槽：侧表（Activity 侧后续补槽前兼容）
    theme = state.guest.view.context_themes[self] = theme;
  } else {
    SetRefField(self, th_f->offset, reinterpret_cast<ObjHeader*>(theme));
  }
  r.ref = reinterpret_cast<ObjHeader*>(theme);
  return r;
}

Value ActSetTheme(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  if (n < 1) return Value{};
  // AOSP Activity.setTheme(int)：只更新当前 Activity 的 mThemeResId 并丢弃
  // 已缓存的 mTheme，下一次 getTheme() 按新主题重建；不得污染全局应用主题。
  bool applied = false;
  if (self != nullptr && self->klass != nullptr) {
    if (VField* tf = FindInstanceField(self->klass, "mThemeResId")) {
      SetIField(self, tf->offset, static_cast<int32_t>(args[0].i));
      applied = true;
    }
    if (VField* mf = FindInstanceField(self->klass, "mTheme")) {
      SetRefField(self, mf->offset, nullptr);
    }
  }
  if (!applied) {
    std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
    g_app_theme_res_id = args[0].i;
  }
  return Value{};
}

Value ThemeSetTo(VMState& state, VObject* state_src, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  if (n >= 1 && args[0].ref != nullptr) {
    VObject* src = reinterpret_cast<VObject*>(const_cast<ObjHeader*>(args[0].ref));
    SetRefField(state_src, 0, GetRefField(src, 0));
    VField* f = FindInstanceField(src->klass, "mThemeResId");
    if (f != nullptr) {
      VField* df = FindInstanceField(state_src->klass, "mThemeResId");
      if (df != nullptr) SetIField(state_src, df->offset, GetIField(src, f->offset));
    }
  }
  return Value{};
}

Value ThemeApplyStyle(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  if (n >= 1) {
    VField* f = FindInstanceField(self->klass, "mThemeResId");
    if (f != nullptr) SetIField(self, f->offset, args[0].i);
  }
  return Value{};
}

Value ThemeObtainStyledSelf(VMState& state, VObject* self, const Value* args, size_t n,
                            bool* ok) {
  *ok = true;
  Value r{};
  if (n < 1 || args[0].ref == nullptr) return r;
  VField* f = FindInstanceField(self->klass, "mThemeResId");
  int32_t theme_id = f != nullptr ? GetIField(self, f->offset) : 0;
  std::string apk = ThemeApkPath(self);
  VObject* res = reinterpret_cast<VObject*>(GetRefField(self, 0));
  VObject* ta = BuildTypedArray(state, res, apk, ThemeChain(theme_id), args[0].ref);
  if (ta == nullptr) {
    *ok = false;
    return r;
  }
  r.ref = reinterpret_cast<ObjHeader*>(ta);
  return r;
}

// Theme.obtainStyledAttributes(int resid, int[] attrs[, int defStyleAttr, int defStyleRes])
Value ThemeObtainStyled28(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Value r{};
  if (n < 2 || args[1].ref == nullptr) return r;
  std::string apk = ThemeApkPath(self);
  VObject* res = reinterpret_cast<VObject*>(GetRefField(self, 0));
  VField* f = FindInstanceField(self->klass, "mThemeResId");
  int32_t theme_id = f != nullptr ? GetIField(self, f->offset) : 0;
  std::vector<uint32_t> chain = ThemeChain(theme_id);
  if (args[0].i != 0) {
    chain.insert(chain.begin(), static_cast<uint32_t>(args[0].i));
  }
  VObject* ta = BuildTypedArray(state, res, apk, chain, args[1].ref);
  if (ta == nullptr) {
    *ok = false;
    return r;
  }
  r.ref = reinterpret_cast<ObjHeader*>(ta);
  return r;
}

// Theme.obtainStyledAttributes(AttributeSet, int[]...)：XML 属性集面后置——
// 空值 TypedArray（与 Context 同口径，getter 走 defValue）。
Value ThemeObtainStyledSet(VMState& state, VObject* self, const Value* args, size_t n,
                           bool* ok) {
  (void)self;
  *ok = true;
  Value r{};
  // 两个重载 (AttributeSet,[I) / (AttributeSet,[I,I,I) 的 attrs 都在 args[1]；
  // 其余参数是 int（资源 id），不能当指针解引用。
  ObjHeader* attrs_ref = nullptr;
  if (n >= 2 && args[1].ref != nullptr && args[1].ref->klass != nullptr &&
      args[1].ref->klass->descriptor == "[I") {
    attrs_ref = args[1].ref;
  }
  if (attrs_ref == nullptr) return r;
  // 复用 Context 空值口径（attrs 数组即参数）
  return CtxObtainStyledAttributes(state, self, args, n, ok);
}

Value ThemeResolveAttribute(VMState& state, VObject* self, const Value* args, size_t n,
                            bool* ok) {
  (void)state;
  *ok = true;
  Value r{};
  if (n < 2 || args[1].ref == nullptr) return r;
  VField* f = FindInstanceField(self->klass, "mThemeResId");
  int32_t theme_id = f != nullptr ? GetIField(self, f->offset) : 0;
  std::string apk = ThemeApkPath(self);
  uint8_t type = 0;
  uint32_t data = 0;
  uint32_t rsrc = 0;
  std::string str;
  std::vector<uint32_t> chain = ThemeChain(theme_id);
  if (!ResolveThemeItem(apk, &chain, static_cast<uint32_t>(args[0].i), &type, &data, &rsrc,
                        &str)) {
    return r;  // false = 未解析（AOSP 同）
  }
  // TypedValue 字段：type@0, data@8（lib TypedValue 布局）
  VObject* tv = reinterpret_cast<VObject*>(const_cast<ObjHeader*>(args[1].ref));
  VField* tf = FindInstanceField(tv->klass, "type");
  VField* df = FindInstanceField(tv->klass, "data");
  if (tf != nullptr) SetIField(tv, tf->offset, type);
  if (df != nullptr) SetIField(tv, df->offset, static_cast<int32_t>(data));
  VField* rf = FindInstanceField(tv->klass, "resourceId");
  if (rf != nullptr) SetIField(tv, rf->offset, static_cast<int32_t>(rsrc));
  r.i = 1;
  return r;
}

// ---- Resources 值面批（AOSP Resources 常用 getter 组）----
namespace {
// themed 资源解析：reference 链 + dimension complex 数值换算
bool LookupDimPx(const std::string& apk, uint32_t res_id, float* out, std::string* err) {
  const ResourceSeam* seam = GetResourceSeam();
  if (seam == nullptr || seam->lookup_value == nullptr) return false;
  uint8_t t = 0;
  uint32_t d = 0;
  std::string s;
  if (!seam->lookup_value(apk, res_id, &t, &d, &s, err)) return false;
  auto complex_to_float = [](uint32_t data) {
    // AOSP TypedValue.complexToFloat：24 位尾数 × RADIX_MULTS[radix]
    // （radix 3 = 0.5dp 的 0x40000031 形态；忽略 radix 会放大 2^23 倍）。
    static constexpr float kRadixMults[4] = {
        1.0f / 256.0f,
        1.0f / (256.0f * 128.0f),
        1.0f / (256.0f * 32768.0f),
        1.0f / (256.0f * 8388608.0f),
    };
    const int32_t mantissa = static_cast<int32_t>(data & 0xFFFFFF00u);
    const int radix = static_cast<int>((data >> 4) & 0x3);
    return static_cast<float>(mantissa) * kRadixMults[radix];
  };
  switch (t) {
    case 0x05: {  // TYPE_DIMENSION
      const int unit = static_cast<int>(d & 0xF);
      const float v = complex_to_float(d);
      // 与 ResDisplayMetrics 同源（guest 密度跟随宿主 display.*）。
      const float density = GuestDensity();
      const float scaled_density = GuestScaledDensity();
      const float dpi = static_cast<float>(GuestDensityDpi());
      switch (unit) {
        case 1: *out = v * density; break;         // dp
        case 2: *out = v * scaled_density; break;  // sp
        case 3: *out = v * dpi / 72.0f; break;     // pt
        case 4: *out = v * dpi; break;             // in
        case 5: *out = v * dpi / 25.4f; break;     // mm
        default: *out = v; break;                  // px
      }
      return true;
    }
    case 0x06:  // TYPE_FRACTION（以 100% = 1.0 口径近似，base 由调用方乘）
      *out = complex_to_float(d);
      return true;
    case 0x04: {  // TYPE_FLOAT
      float f = 0;
      std::memcpy(&f, &d, sizeof(f));
      *out = f;
      return true;
    }
    case 0x10:
    case 0x11:
      *out = static_cast<float>(static_cast<int32_t>(d));
      return true;
    default:
      return false;
  }
}

bool LookupColorValue(const std::string& apk, uint32_t res_id, int32_t* out, std::string* err) {
  const ResourceSeam* seam = GetResourceSeam();
  if (seam == nullptr || seam->lookup_value == nullptr) return false;
  uint8_t t = 0;
  uint32_t d = 0;
  std::string s;
  if (!seam->lookup_value(apk, res_id, &t, &d, &s, err)) return false;
  switch (t) {
    case 0x1c:
    case 0x1d:
    case 0x1e:
    case 0x1f:
    case 0x10:
    case 0x11:
      *out = static_cast<int32_t>(d);
      return true;
    case 0x03: {
      // "#RRGGBB" 字符串色值
      if (s.size() >= 2 && s[0] == '#') {
        char* end = nullptr;
        unsigned long v = std::strtoul(s.c_str() + 1, &end, 16);
        if (s.size() == 7) v |= 0xFF000000ul;
        *out = static_cast<int32_t>(v);
        return true;
      }
      return false;
    }
    default:
      return false;
  }
}

std::string ResApkPath(VObject* res) {
  if (res == nullptr) return "";
  VField* f = FindInstanceField(res->klass, "mApkPath");
  ObjHeader* s = f != nullptr ? GetRefField(res, f->offset) : nullptr;
  return s != nullptr ? static_cast<VString*>(s)->ToModifiedUtf8() : "";
}

// DisplayMetrics 单例（guest 窗口与宿主视口 1:1；密度跟随宿主 display.*）
VObject* ResDisplayMetrics(VMState& state, VObject* res) {
  VField* f = FindInstanceField(res->klass, "mDisplayMetrics");
  VObject* dm = nullptr;
  if (f != nullptr) {
    dm = reinterpret_cast<VObject*>(GetRefField(res, f->offset));
  }
  if (dm == nullptr) {
    bool dm_ok = true;
    dm = NewLibObject(state, "Landroid/util/DisplayMetrics;", {}, nullptr, 0, &dm_ok);
    if (dm == nullptr) dm = state.guest.services.display_metrics_fallback;
    if (dm == nullptr) return nullptr;
    state.guest.services.display_metrics_fallback = dm;
  }
  auto seti = [&](const char* n, int32_t v) {
    if (VField* ff = FindInstanceField(dm->klass, n)) SetIField(dm, ff->offset, v);
  };
  auto setf = [&](const char* n, float v) {
    if (VField* ff = FindInstanceField(dm->klass, n)) SetFField(dm, ff->offset, v);
  };
  seti("widthPixels", GuestWindowWidth());
  seti("heightPixels", GuestWindowHeight());
  setf("density", GuestDensity());
  seti("densityDpi", GuestDensityDpi());
  setf("scaledDensity", GuestScaledDensity());
  setf("xdpi", GuestXdpi());
  setf("ydpi", GuestYdpi());
  if (f != nullptr) SetRefField(res, f->offset, reinterpret_cast<ObjHeader*>(dm));
  return dm;
}
}  // namespace

Value ResGetDisplayMetrics(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.ref = reinterpret_cast<ObjHeader*>(ResDisplayMetrics(state, self));
  if (r.ref == nullptr) *ok = false;
  return r;
}

// Resources.updateConfiguration(Configuration, DisplayMetrics)：AOSP 将新配置
// 合并进当前 Resources 配置并同步 DisplayMetrics。AppCompat 依赖该状态在
// onConfigurationChanged 后让 getConfiguration().uiMode 收敛，否则无限递归。
static std::string GuestCfgLocaleField(VMState& state, VObject* cfg, const char* field) {
  if (cfg == nullptr) return "";
  VField* lf = FindInstanceField(cfg->klass, "locale");
  VObject* loc = lf != nullptr
      ? reinterpret_cast<VObject*>(GetRefField(cfg, lf->offset)) : nullptr;
  if (loc == nullptr) return "";
  VField* ff = FindInstanceField(loc->klass, field);
  ObjHeader* str = ff != nullptr ? GetRefField(loc, ff->offset) : nullptr;
  return str != nullptr ? static_cast<VString*>(str)->ToModifiedUtf8() : "";
}
void SetGuestResourceLocale(const std::string& language, const std::string& script,
                            const std::string& country) {
  if (language.empty()) return;
  // 设备 locale 由宿主快照在拉起前写入（AppTaskManager -> HostServiceSnapshot.push）。
  // AOSP 语义：Resources 的 Configuration 不改进程默认 locale（改默认走
  // Locale.setDefault，guest Locale 已按 override 口径处理）。此前这里无条件覆写，
  // 任意 Resources 构造/updateConfiguration 都会把设备 locale 顶掉，未绑定
  // Resources 的查找面（layout inflate 等）与 Locale.getDefault() 跟着单个
  // Resources 的配置漂移。改为仅在设备值缺失时补写。
  auto set_if_absent = [](const char* key, const std::string& value) {
    std::string existing;
    if (nestvm::hostbridge::GetHostValue(key, &existing) && !existing.empty()) return;
    nestvm::hostbridge::SetHostValue(key, value);
  };
  set_if_absent("locale.language", language);
  set_if_absent("locale.country", country);
  set_if_absent("locale.script", script);
  std::string tag = language;
  if (!script.empty()) {
    tag.push_back('-');
    tag += script;
  }
  if (!country.empty()) {
    tag.push_back('-');
    tag += country;
  }
  set_if_absent("locale.tag", tag);
}

void NotifyGuestLocaleFromConfiguration(VMState& state, VObject* cfg) {
  const std::string language = GuestCfgLocaleField(state, cfg, "language");
  const std::string script = GuestCfgLocaleField(state, cfg, "script");
  const std::string country = GuestCfgLocaleField(state, cfg, "country");
  SetGuestResourceLocale(language, script, country);
  // 高德等应用通过 Resources.updateConfiguration / createConfigurationContext
  // 设置自己的语言；记录非设备 locale 作为应用偏好，供仍停留在设备 locale 的
  // Resources（启动早期构造的应用级单例）解析时使用（对齐直装中文界面）。
  nestvm::apk::NotePreferredResLocale(language, script, country);
}

Value ResUpdateConfiguration(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok) {
  *ok = true;
  if (n >= 1 && args[0].ref != nullptr) {
    VObject* src_cfg = reinterpret_cast<VObject*>(args[0].ref);
    NotifyGuestLocaleFromConfiguration(state, src_cfg);
  }
  if (n >= 1 && args[0].ref != nullptr) {
    bool cfg_ok = true;
    Value existing = ResGetConfiguration(state, self, nullptr, 0, &cfg_ok);
    if (!cfg_ok || existing.ref == nullptr) {
      *ok = false;
      return Value{};
    }
    VObject* dst = reinterpret_cast<VObject*>(existing.ref);
    VObject* src = reinterpret_cast<VObject*>(args[0].ref);
    VMethod* set_to = nullptr;
    auto match_set_to = [](VMethod& m) {
      return m.name == "setTo" && m.param_types.size() == 1 &&
             m.param_types[0] == "Landroid/content/res/Configuration;";
    };
    for (auto& m : dst->klass->virtual_methods) {
      if (match_set_to(m)) { set_to = &m; break; }
    }
    if (set_to == nullptr) {
      for (auto& m : dst->klass->direct_methods) {
        if (match_set_to(m)) { set_to = &m; break; }
      }
    }
    if (set_to != nullptr) {
      Value cargs[2] = {};
      cargs[0].ref = dst;
      cargs[1].ref = src;
      Value ignored{};
      if (!InvokeMethod(state, set_to, cargs, 2, &ignored)) {
        *ok = false;
        return Value{};
      }
    }
  }
  if (n >= 2 && args[1].ref != nullptr) {
    if (VObject* dm = ResDisplayMetrics(state, self)) {
      VObject* src_dm = reinterpret_cast<VObject*>(args[1].ref);
      static const char* kIntFields[] = {"widthPixels", "heightPixels", "densityDpi"};
      for (const char* name : kIntFields) {
        VField* sf = FindInstanceField(src_dm->klass, name);
        VField* df = FindInstanceField(dm->klass, name);
        if (sf != nullptr && df != nullptr) SetIField(dm, df->offset, GetIField(src_dm, sf->offset));
      }
      static const char* kFloatFields[] = {"density", "scaledDensity", "xdpi", "ydpi"};
      for (const char* name : kFloatFields) {
        VField* sf = FindInstanceField(src_dm->klass, name);
        VField* df = FindInstanceField(dm->klass, name);
        if (sf != nullptr && df != nullptr)
          SetFField(dm, df->offset, GetFField(src_dm, sf->offset));
      }
    }
  }
  return Value{};
}

VObject* UpdateGuestWindowConfiguration(VMState& state, int32_t width, int32_t height) {
  VObject* res = CtxResourcesSnapshot();
  if (res == nullptr || width <= 0 || height <= 0) return nullptr;
  if (VObject* dm = ResDisplayMetrics(state, res)) {
    if (VField* f = FindInstanceField(dm->klass, "widthPixels")) {
      SetIField(dm, f->offset, width);
    }
    if (VField* f = FindInstanceField(dm->klass, "heightPixels")) {
      SetIField(dm, f->offset, height);
    }
  }
  bool cfg_ok = true;
  Value cfg_value = ResGetConfiguration(state, res, nullptr, 0, &cfg_ok);
  if (!cfg_ok || cfg_value.ref == nullptr) {
    state.ClearException();
    return nullptr;
  }
  VObject* cfg = reinterpret_cast<VObject*>(cfg_value.ref);
  auto set_i = [&](const char* name, int32_t value) {
    if (VField* f = FindInstanceField(cfg->klass, name)) SetIField(cfg, f->offset, value);
  };
  auto set_f = [&](const char* name, float value) {
    if (VField* f = FindInstanceField(cfg->klass, name)) SetFField(cfg, f->offset, value);
  };
  set_i("orientation", width >= height ? 2 : 1);
  const float density = GuestDensity();
  const int32_t dp_width = static_cast<int32_t>(width / density);
  const int32_t dp_height = static_cast<int32_t>(height / density);
  set_i("screenWidthDp", dp_width);
  set_i("screenHeightDp", dp_height);
  set_i("smallestScreenWidthDp", dp_width < dp_height ? dp_width : dp_height);
  set_i("densityDpi", GuestDensityDpi());
  set_f("density", density);
  int32_t seq = 0;
  if (VField* f = FindInstanceField(cfg->klass, "seq")) seq = GetIField(cfg, f->offset);
  set_i("seq", seq + 1);
  return cfg;
}

Value ResGetDimensionPx(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  Value r{};
  ResLocaleScope locale_scope(self);
  if (n < 1) return r;
  const uint32_t res_id = static_cast<uint32_t>(args[0].i);
  if (res_id == 0x01050303u) {
    const int32_t host_value = HostMetricInt("framework.dimen.status_bar_height", 0);
    r.i = host_value > 0 ? host_value : (n >= 2 ? args[1].i : 0);
    return r;
  }
  if (res_id == 0x01050242u) {
    const int32_t host_value = HostMetricInt("framework.dimen.navigation_bar_height", 0);
    r.i = host_value > 0 ? host_value : (n >= 2 ? args[1].i : 0);
    return r;
  }
  float px = 0;
  std::string err;
  if (LookupDimPx(ResApkPath(self), res_id, &px, &err)) {
    r.i = static_cast<int32_t>(std::lround(px));
  } else {
    r.i = n >= 2 ? args[1].i : 0;
  }
  return r;
}

Value ResGetDimension(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  Value r{};
  ResLocaleScope locale_scope(self);
  if (n < 1) return r;
  const uint32_t res_id = static_cast<uint32_t>(args[0].i);
  if (res_id == 0x01050303u) {
    const int32_t host_value = HostMetricInt("framework.dimen.status_bar_height", 0);
    r.f = host_value > 0 ? static_cast<float>(host_value)
                         : (n >= 2 ? args[1].f : 0.0f);
    return r;
  }
  if (res_id == 0x01050242u) {
    const int32_t host_value = HostMetricInt("framework.dimen.navigation_bar_height", 0);
    r.f = host_value > 0 ? static_cast<float>(host_value)
                         : (n >= 2 ? args[1].f : 0.0f);
    return r;
  }
  float px = 0;
  std::string err;
  if (LookupDimPx(ResApkPath(self), res_id, &px, &err)) {
    r.f = px;
  } else {
    r.f = n >= 2 ? args[1].f : 0.0f;
  }
  return r;
}

namespace {
Value TryLoadColorStateListXml(VMState& state, const std::string& apk, uint32_t res_id);
}  // namespace

Value ResGetColorStateList(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Value r{};
  ResLocaleScope locale_scope(self);
  if (n < 1) return r;
  int32_t color = 0;
  std::string err;
  if (!LookupColorValue(ResApkPath(self), static_cast<uint32_t>(args[0].i), &color, &err)) {
    // 单色查无：再按 res/color/*.xml <selector> 解析（旧实现直接返回 null，
    // 导致 selector 文本色 / 图标着色表整批丢失）。
    Value xml = TryLoadColorStateListXml(state, ResApkPath(self),
                                         static_cast<uint32_t>(args[0].i));
    if (xml.ref != nullptr) return xml;
    return r;  // 查无：null（AOSP theme-less 且非 color = 抛 NotFound；桥接面取容忍）
  }
  // lib ColorStateList 无 (I) 构造器：走公开工厂 valueOf(int)（单色态表）。
  VClass* csl_cls = state.linker != nullptr
                        ? state.linker->FindClass("Landroid/content/res/ColorStateList;")
                        : nullptr;
  VMethod* value_of = csl_cls != nullptr
                          ? FindStaticM(csl_cls, "valueOf", {"I"},
                                        "Landroid/content/res/ColorStateList;")
                          : nullptr;
  if (value_of != nullptr) {
    Value cargs[1] = {};
    cargs[0].i = color;
    Value out{};
    if (InvokeMethod(state, value_of, cargs, 1, &out)) {
      r.ref = out.ref;
    } else {
      state.ClearException();  // 颜色值面容忍：缺省回落 null
    }
  }
  return r;
}

// 字符串格式化（String.format 最小面：UTF-8 资源串 + %s/%d/%1$s 等顺序/定位替换）
std::u16string FormatArgs(VMState& state, const std::string& fmt, ObjHeader* args_arr) {
  VArray* arr = reinterpret_cast<VArray*>(args_arr);
  auto arg_at = [&](int32_t idx) -> ObjHeader* {
    if (arr == nullptr || idx < 0 || idx >= arr->length) return nullptr;
    ObjHeader* v = nullptr;
    std::memcpy(&v, arr->data() + static_cast<size_t>(idx) * 8, sizeof(v));
    return v;
  };
  std::u16string out;
  int32_t argi = 0;
  auto next_arg = [&]() -> ObjHeader* { return arg_at(argi++); };
  auto append_arg = [&](ObjHeader* a) {
    if (a == nullptr) return;
    if (a->klass != nullptr && a->klass->descriptor == "Ljava/lang/String;") {
      VString* vs = static_cast<VString*>(a);
      for (int32_t k = 0; k < vs->length; k++) {
        out.push_back(static_cast<char16_t>(vs->chars()[k]));
      }
      return;
    }
    Value recv{};
    recv.ref = a;
    VMethod probe;
    probe.name = "toString";
    probe.return_type = "Ljava/lang/String;";
    if (a->klass != nullptr) {
      if (VMethod* m = a->klass->FindInterfaceImpl(&probe)) {
        Value rv{};
        if (InvokeMethod(state, m, &recv, 1, &rv) && rv.ref != nullptr) {
          VString* rs = static_cast<VString*>(rv.ref);
          for (int32_t k = 0; k < rs->length; k++) {
            out.push_back(static_cast<char16_t>(rs->chars()[k]));
          }
        }
      }
    }
  };
  std::u16string ufmt = ResToU16(fmt);
  size_t i = 0;
  while (i < ufmt.size()) {
    char16_t ch = ufmt[i];
    if (ch != u'%' || i + 1 >= ufmt.size()) {
      out.push_back(ch);
      i++;
      continue;
    }
    size_t j = i + 1;
    if (ufmt[j] == u'%') {
      out.push_back(u'%');
      i = j + 1;
      continue;
    }
    int32_t explicit_idx = -1;
    size_t k = j;
    while (k < ufmt.size() && ufmt[k] >= u'0' && ufmt[k] <= u'9') k++;
    if (k > j && k < ufmt.size() && ufmt[k] == u'$') {
      int32_t v = 0;
      for (size_t q = j; q < k; q++) v = v * 10 + (ufmt[q] - u'0');
      explicit_idx = v - 1;
      j = k + 1;
    }
    while (j < ufmt.size()) {
      char16_t c = ufmt[j];
      if ((c >= u'0' && c <= u'9') || c == u'#' || c == u'+' || c == u'-' ||
          c == u' ' || c == u'0' || c == u',' || c == u'(' || c == u'.' ||
          c == u'<' || c == u'$') {
        j++;
        continue;
      }
      break;
    }
    if (j >= ufmt.size()) {
      out.push_back(u'%');
      i++;
      continue;
    }
    char16_t conv = ufmt[j];
    ObjHeader* a = explicit_idx >= 0 ? arg_at(explicit_idx) : next_arg();
    if (conv == u's' || conv == u'S' || conv == u'd' || conv == u'D' ||
        conv == u'f' || conv == u'F' || conv == u'x' || conv == u'X' ||
        conv == u'o' || conv == u'e' || conv == u'E' || conv == u'g' ||
        conv == u'G' || conv == u'b' || conv == u'B' || conv == u'c' ||
        conv == u'C' || conv == u'h' || conv == u'H') {
      append_arg(a);
      i = j + 1;
      continue;
    }
    out.push_back(u'%');
    i++;
  }
  return out;
}
// Resources.getText/getString(int, Object[])：资源串 + %s/%d 顺序替换
Value ResGetStringArgs(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Value r{};
  ResLocaleScope locale_scope(self);
  if (n < 2) return r;
  const ResourceSeam* seam = GetResourceSeam();
  std::string text;
  std::string err;
  if (seam == nullptr || seam->lookup_string == nullptr ||
      !seam->lookup_string(ResApkPath(self), static_cast<uint32_t>(args[0].i), &text, &err)) {
    return r;
  }
  std::u16string formatted = FormatArgs(state, text, args[1].ref);
  r.ref = reinterpret_cast<ObjHeader*>(state.linker->AllocString(formatted));
  return r;
}

Value ResGetQuantityString(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  Value r{};
  ResLocaleScope locale_scope(self);
  if (n < 2) return r;
  const ResourceSeam* seam = GetResourceSeam();
  std::string text;
  std::string err;
  if (seam == nullptr || seam->lookup_string == nullptr ||
      !seam->lookup_string(ResApkPath(self), static_cast<uint32_t>(args[0].i), &text, &err)) {
    return r;
  }
  // 数量型：无 plural 表，按 %d 替换 quantity（AOSP 单复数由 arsc plurals 决定）
  ObjHeader* arr = n >= 3 ? args[2].ref : nullptr;
  size_t pos = text.find("%d");
  if (pos != std::string::npos) {
    text = text.substr(0, pos) + std::to_string(args[1].i) + text.substr(pos + 2);
  }
  std::u16string formatted = FormatArgs(*&state, text, arr);
  r.ref = reinterpret_cast<ObjHeader*>(state.linker->AllocString(formatted));
  return r;
}

Value ResGetInteger(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  Value r{};
  ResLocaleScope locale_scope(self);
  if (n < 1) return r;
  const ResourceSeam* seam = GetResourceSeam();
  uint8_t t = 0;
  uint32_t d = 0;
  std::string s;
  std::string err;
  if (seam != nullptr && seam->lookup_value != nullptr &&
      seam->lookup_value(ResApkPath(self), static_cast<uint32_t>(args[0].i), &t, &d, &s, &err)) {
    r.i = static_cast<int32_t>(d);
  } else {
    r.i = n >= 2 ? args[1].i : 0;  // getInteger(id, defValue) 缺省面
  }
  return r;
}

Value ResGetBoolean(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  Value r{};
  ResLocaleScope locale_scope(self);
  if (n < 1) return r;
  const ResourceSeam* seam = GetResourceSeam();
  uint8_t t = 0;
  uint32_t d = 0;
  std::string s;
  std::string err;
  if (seam != nullptr && seam->lookup_value != nullptr &&
      seam->lookup_value(ResApkPath(self), static_cast<uint32_t>(args[0].i), &t, &d, &s, &err)) {
    r.i = d != 0 ? 1 : 0;
  } else {
    r.i = n >= 2 ? args[1].i : 0;
  }
  return r;
}

// android.content.res.VmAssets.open(String)：lib AssetManager.open 的 VM 钩子
// （资产缝：assets/<name> 从 APK zip 读原始字节，stored/deflate 同源）。
// 未命中返回 null —— lib 侧转 IOException（AOSP FileNotFoundException 同族）。
Value VmAssetsOpen(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  Value r{};
  if (n < 1 || args[0].ref == nullptr) return r;
  const ResourceSeam* seam = GetResourceSeam();
  std::string apk = ResApkPath(CtxResourcesSnapshot());
  if (seam == nullptr || seam->open_asset_file == nullptr || apk.empty()) return r;
  std::string name = Mutf8Arg(args[0]);
  std::vector<uint8_t> bytes;
  std::string err;
  if (!seam->open_asset_file(apk, name, &bytes, &err)) {
#if defined(__ANDROID__)
    // 诊断（临时）：资产未命中清单（Tab 配置等动态资产名归因）。
    NESTVM_VERBOSE_LOGI("NestVmAsset", "miss %s", name.c_str());
#endif
    return r;
  }
#if defined(__ANDROID__)
  NESTVM_VERBOSE_LOGI("NestVmAsset", "open %s (%zu bytes)", name.c_str(),
                      bytes.size());
#endif
  VClass* byte_arr = state.linker->FindClass("[B");
  if (byte_arr == nullptr) return r;
  VArray* arr = state.linker->AllocArray(byte_arr, static_cast<int32_t>(bytes.size()));
  if (arr == nullptr) {
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "VmAssets.open");
    *ok = false;
    return r;
  }
  if (!bytes.empty()) std::memcpy(arr->data(), bytes.data(), bytes.size());
  r.ref = arr;
  return r;
}

// android.content.res.VmAssets.openInApk(String apkPath, String name)：
// split APK / 外部 APK 的 assets/<name> 原始字节（AssetManager.addAssetPath 后
// 的资产查找源；与 base APK 的 VmAssets.open 同口径）。
Value VmAssetsOpenInApk(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  Value r{};
  if (n < 2 || args[0].ref == nullptr || args[1].ref == nullptr) return r;
  const ResourceSeam* seam = GetResourceSeam();
  if (seam == nullptr || seam->open_asset_file == nullptr) return r;
  std::string apk = Mutf8Arg(args[0]);
  std::string name = Mutf8Arg(args[1]);
  if (apk.empty() || name.empty()) return r;
  // 宿主 APK 路径（GetContextApkPath）直通；guest 虚拟路径映射到宿主目录。
  std::string host_apk = apk;
  FILE* probe = std::fopen(host_apk.c_str(), "rb");
  if (probe != nullptr) {
    std::fclose(probe);
  } else {
    std::string mapped = VmPathToHost(apk);
    if (!mapped.empty()) host_apk = mapped;
  }
  std::vector<uint8_t> bytes;
  std::string err;
  if (!seam->open_asset_file(host_apk, name, &bytes, &err)) return r;
  VClass* byte_arr = state.linker->FindClass("[B");
  if (byte_arr == nullptr) return r;
  VArray* arr = state.linker->AllocArray(byte_arr, static_cast<int32_t>(bytes.size()));
  if (arr == nullptr) {
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "VmAssets.openInApk");
    *ok = false;
    return r;
  }
  if (!bytes.empty()) std::memcpy(arr->data(), bytes.data(), bytes.size());
  r.ref = arr;
  return r;
}

namespace {
Value MakeStringArrayValue(VMState& state, const std::vector<std::string>& items) {
  Value r{};
  VClass* str_cls = state.linker->FindClass("Ljava/lang/String;");
  VClass* arr_cls = str_cls != nullptr ? state.linker->FindArrayClass(str_cls) : nullptr;
  VArray* arr = arr_cls != nullptr
                    ? state.linker->AllocArray(arr_cls, static_cast<int32_t>(items.size()))
                    : nullptr;
  if (arr == nullptr) return r;
  for (size_t i = 0; i < items.size(); i++) {
    SetArrRef(arr, static_cast<int32_t>(i),
              reinterpret_cast<ObjHeader*>(ResAllocStr(state, items[i])));
  }
  r.ref = arr;
  return r;
}
}  // namespace

// android.content.res.VmAssets.list(String)：base APK 的 assets/<path>/ 子项
// （AssetManager.list 语义；与 AOSP 一致返回直接子文件名/目录名数组）。
Value VmAssetsList(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  Value r{};
  if (n < 1 || args[0].ref == nullptr) return r;
  const ResourceSeam* seam = GetResourceSeam();
  std::string apk = ResApkPath(CtxResourcesSnapshot());
  if (seam == nullptr || seam->list_asset_dir == nullptr || apk.empty()) return r;
  std::string path = Mutf8Arg(args[0]);
  std::vector<std::string> names;
  std::string err;
  if (!seam->list_asset_dir(apk, path, &names, &err)) return r;
  return MakeStringArrayValue(state, names);
}

// android.content.res.VmAssets.listInApk(String apkPath, String path)：split /
// 外部 APK 的资产目录列表（AssetManager.addAssetPath 后查找源）。
Value VmAssetsListInApk(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  Value r{};
  if (n < 2 || args[0].ref == nullptr || args[1].ref == nullptr) return r;
  const ResourceSeam* seam = GetResourceSeam();
  if (seam == nullptr || seam->list_asset_dir == nullptr) return r;
  std::string apk = Mutf8Arg(args[0]);
  std::string path = Mutf8Arg(args[1]);
  if (apk.empty()) return r;
  std::string host_apk = apk;
  FILE* probe = std::fopen(host_apk.c_str(), "rb");
  if (probe != nullptr) {
    std::fclose(probe);
  } else {
    std::string mapped = VmPathToHost(apk);
    if (!mapped.empty()) host_apk = mapped;
  }
  std::vector<std::string> names;
  std::string err;
  if (!seam->list_asset_dir(host_apk, path, &names, &err)) return r;
  return MakeStringArrayValue(state, names);
}

// android.content.res.VmAssets.openFd(String)：assets/<name> 的 APK fd 与
// entry 数据区间 [start, start+length)（AssetManager.openFd 语义源；返回 null
// 表示查无/压缩 entry，Java 侧转 FileNotFoundException）。
Value VmAssetsOpenFd(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  Value r{};
  if (n < 1 || args[0].ref == nullptr) return r;
  const ResourceSeam* seam = GetResourceSeam();
  std::string apk = ResApkPath(CtxResourcesSnapshot());
  if (seam == nullptr || seam->open_asset_fd == nullptr || apk.empty()) return r;
  std::string name = Mutf8Arg(args[0]);
  int fd = -1;
  long long start = 0;
  long long length = 0;
  std::string err;
  if (!seam->open_asset_fd(apk, name, &fd, &start, &length, &err)) return r;
  VClass* long_cls = state.linker->FindClass("[J");
  VArray* arr = long_cls != nullptr ? state.linker->AllocArray(long_cls, 3) : nullptr;
  if (arr == nullptr) {
    if (fd >= 0) ::close(fd);
    return r;
  }
  arr->store_raw(0, static_cast<uint64_t>(static_cast<int64_t>(fd)));
  arr->store_raw(1, static_cast<uint64_t>(start));
  arr->store_raw(2, static_cast<uint64_t>(length));
  r.ref = arr;
  return r;
}

// android.content.res.VmAssets.openXmlResourceParser(String apkPath, String entry)：
// AssetManager.openXmlResourceParser 语义源。按 APK 内 zip entry（res/...）
// 读取二进制 XML，解析为事件流并装配 XmlBlock$Parser；查无/解析失败返回 null。
Value VmAssetsOpenXmlResourceParser(VMState& state, VObject* self, const Value* args, size_t n,
                                    bool* ok) {
  (void)self;
  *ok = true;
  Value r{};
  if (n < 2 || args[1].ref == nullptr) return r;
  const ResourceSeam* seam = GetResourceSeam();
  if (seam == nullptr || seam->read_apk_entry_file == nullptr ||
      seam->parse_xml_events == nullptr) {
    return r;
  }
  std::string entry = Mutf8Arg(args[1]);
  if (entry.empty()) return r;
  std::string apk;
  if (args[0].ref != nullptr) apk = Mutf8Arg(args[0]);
  if (apk.empty()) apk = ResApkPath(CtxResourcesSnapshot());
  if (apk.empty()) apk = GetContextApkPath();
  if (apk.empty()) return r;
  std::string host_apk = apk;
  FILE* probe = std::fopen(host_apk.c_str(), "rb");
  if (probe != nullptr) {
    std::fclose(probe);
  } else {
    std::string mapped = VmPathToHost(apk);
    if (!mapped.empty()) host_apk = mapped;
  }
  std::vector<uint8_t> bytes;
  std::string err;
  bool found = seam->read_apk_entry_file(host_apk, entry, &bytes, &err);
  if (!found && entry.rfind("res/", 0) != 0) {
    found = seam->read_apk_entry_file(host_apk, "res/" + entry, &bytes, &err);
  }
  if (!found) return r;
  std::vector<apk::XmlResEvent> events;
  if (!seam->parse_xml_events(bytes, &events, &err)) return r;
  VObject* parser = MakeXmlParserObject(state, events);
  if (parser == nullptr) return r;
  r.ref = parser;
  return r;
}

// android.content.res.VmResources.openRawFd(Resources, int)：resId 对应 APK zip
// entry 的 fd 与数据区间 [start, start+length)（Resources.openRawResourceFd 语义源；
// 返回 null 表示查无 / 非 stored entry，Java 侧转 NotFoundException）。
Value VmResOpenRawFd(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  Value r{};
  if (n < 2 || args[0].ref == nullptr) return r;
  const ResourceSeam* seam = GetResourceSeam();
  std::string apk = ResApkPath(reinterpret_cast<VObject*>(args[0].ref));
  if (seam == nullptr || seam->open_resource_fd == nullptr || apk.empty()) return r;
  int fd = -1;
  long long start = 0;
  long long length = 0;
  std::string err;
  if (!seam->open_resource_fd(apk, static_cast<uint32_t>(args[1].i), &fd, &start, &length,
                              &err)) {
    return r;
  }
  VClass* long_cls = state.linker->FindClass("[J");
  VArray* arr = long_cls != nullptr ? state.linker->AllocArray(long_cls, 3) : nullptr;
  if (arr == nullptr) {
    if (fd >= 0) ::close(fd);
    return r;
  }
  arr->store_raw(0, static_cast<uint64_t>(static_cast<int64_t>(fd)));
  arr->store_raw(1, static_cast<uint64_t>(start));
  arr->store_raw(2, static_cast<uint64_t>(length));
  r.ref = arr;
  return r;
}

// android.content.res.Resources.openRawResourceFd(int[, TypedValue])：
// 通用 AOSP 语义 —— 经 VmResources.openRawFd 得到 (fd, startOffset, length) 后由
// guest 侧 VmResourceFdHelper 装配 AssetFileDescriptor；查无/非 stored entry 时
// 抛 Resources.NotFoundException。
Value ResOpenRawResourceFd(VMState& state, VObject* self, const Value* args, size_t n,
                           bool* ok) {
  *ok = true;
  Value r{};
  ResLocaleScope locale_scope(self);

  if (n < 1) {
    state.ThrowNew("Landroid/content/res/Resources$NotFoundException;", "Resource ID #0x0");
    *ok = false;
    return r;
  }
  VClass* klass = state.linker->FindClass("Landroid/content/res/VmResourceFdHelper;");
  if (klass == nullptr || !CheckClassDefinition(state, klass) ||
      !state.linker->InitializeClass(klass, &state)) {
    if (!state.HasPendingException()) {
      state.ThrowNew("Ljava/lang/NoClassDefFoundError;",
                     "Landroid/content/res/VmResourceFdHelper;");
    }
    *ok = false;
    return r;
  }
  const std::vector<std::string> params = {"Landroid/content/res/Resources;", "I"};
  for (auto& m : klass->direct_methods) {
    if (m.name != "open" || m.param_types != params) continue;
    Value cargs[2] = {};
    cargs[0].ref = self;
    cargs[1] = args[0];
    Value out{};
    if (!InvokeMethod(state, &m, cargs, 2, &out) || state.HasPendingException()) {
      *ok = false;
      return r;
    }
    r.ref = out.ref;
    return r;
  }
  state.ThrowNew("Ljava/lang/NoSuchMethodError;",
                 "Landroid/content/res/VmResourceFdHelper;.open(Landroid/content/res/Resources;I)"
                 "Landroid/content/res/AssetFileDescriptor;");
  *ok = false;
  return r;
}

Value ResOpenRawResource(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Value r{};
  ResLocaleScope locale_scope(self);
  if (n < 1) return r;
  const ResourceSeam* seam = GetResourceSeam();
  std::string entry_path;
  std::vector<uint8_t> bytes;
  std::string err;
  VClass* byte_arr = state.linker->FindClass("[B");
  if (seam == nullptr || seam->open_resource_file == nullptr || byte_arr == nullptr) {
    *ok = false;
    return r;
  }
  if (!seam->open_resource_file(ResApkPath(self), static_cast<uint32_t>(args[0].i), &entry_path,
                                &bytes, &err)) {
    state.ThrowNew("Landroid/content/res/Resources$NotFoundException;", err);
    *ok = false;
    return r;
  }
  VArray* arr = state.linker->AllocArray(byte_arr, static_cast<int32_t>(bytes.size()));
  if (arr == nullptr) {
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "openRawResource");
    *ok = false;
    return r;
  }
  if (!bytes.empty()) std::memcpy(arr->data(), bytes.data(), bytes.size());
  bool lib_ok = true;
  Value cargs[1] = {};
  cargs[0].ref = reinterpret_cast<ObjHeader*>(arr);
  VObject* stream = NewLibObject(state, "Ljava/io/ByteArrayInputStream;", {"[B"}, cargs, 1,
                                 &lib_ok);
  if (!lib_ok) {
    state.ClearException();
    *ok = false;
    return r;
  }
  // AOSP Resources.openRawResource 经 AssetManager.openNonAsset 返回
  // AssetManager.AssetInputStream（公开类型契约，应用侧会直接强转或做
  // instanceof 判断以决定流的所有权/关闭策略）；不能暴露裸 ByteArrayInputStream。
  bool wrap_ok = true;
  Value wargs[1] = {};
  wargs[0].ref = reinterpret_cast<ObjHeader*>(stream);
  VObject* asset_stream = NewLibObject(
      state, "Landroid/content/res/AssetManager$AssetInputStream;",
      {"Ljava/io/InputStream;"}, wargs, 1, &wrap_ok);
  if (!wrap_ok) {
    state.ClearException();
    *ok = false;
    return r;
  }
  r.ref = reinterpret_cast<ObjHeader*>(asset_stream);
  return r;
}

Value ResResourceName(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Value r{};
  if (n < 1) return r;
  const ResourceSeam* seam = GetResourceSeam();
  if (seam == nullptr || seam->lookup_name == nullptr) return r;
  std::string pkg, type, entry, err;
  if (!seam->lookup_name(ResApkPath(self), static_cast<uint32_t>(args[0].i), &pkg, &type,
                         &entry, &err)) {
    state.ThrowNew("Landroid/content/res/Resources$NotFoundException;", err);
    *ok = false;
    return r;
  }
  std::string out = pkg + ":" + type + "/" + entry;
  r.ref = reinterpret_cast<ObjHeader*>(
      state.linker->AllocString(std::u16string(out.begin(), out.end())));
  return r;
}

Value ResResourceEntryName(VMState& state, VObject* self, const Value* args, size_t n,
                           bool* ok) {
  *ok = true;
  Value r{};
  if (n < 1) return r;
  const ResourceSeam* seam = GetResourceSeam();
  if (seam == nullptr || seam->lookup_name == nullptr) return r;
  std::string pkg, type, entry, err;
  if (!seam->lookup_name(ResApkPath(self), static_cast<uint32_t>(args[0].i), &pkg, &type,
                         &entry, &err)) {
    state.ThrowNew("Landroid/content/res/Resources$NotFoundException;", err);
    *ok = false;
    return r;
  }
  r.ref = reinterpret_cast<ObjHeader*>(
      state.linker->AllocString(std::u16string(entry.begin(), entry.end())));
  return r;
}

Value ResResourceTypeName(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Value r{};
  if (n < 1) return r;
  const ResourceSeam* seam = GetResourceSeam();
  if (seam == nullptr || seam->lookup_name == nullptr) return r;
  std::string pkg, type, entry, err;
  if (!seam->lookup_name(ResApkPath(self), static_cast<uint32_t>(args[0].i), &pkg, &type,
                         &entry, &err)) {
    state.ThrowNew("Landroid/content/res/Resources$NotFoundException;", err);
    *ok = false;
    return r;
  }
  r.ref = reinterpret_cast<ObjHeader*>(
      state.linker->AllocString(std::u16string(type.begin(), type.end())));
  return r;
}

// Resources.getValue(int id, TypedValue outValue, boolean resolveRefs)：arsc
// 终值填 TypedValue（AppCompatDrawableManager 等消费面）。
Value ResGetValue(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Value r{};
  ResLocaleScope locale_scope(self);
  if (n < 2 || args[1].ref == nullptr) return r;
  std::string apk;
  VField* pf = FindInstanceField(self->klass, "mApkPath");
  ObjHeader* ps = pf != nullptr ? GetRefField(self, pf->offset) : nullptr;
  if (ps != nullptr) apk = static_cast<VString*>(ps)->ToModifiedUtf8();
  const ResourceSeam* seam = GetResourceSeam();
  uint8_t type = 0;
  uint32_t data = 0;
  std::string str;
  std::string err;
  bool found = seam != nullptr && seam->lookup_value != nullptr &&
               seam->lookup_value(apk, static_cast<uint32_t>(args[0].i), &type, &data, &str,
                                  &err);
  VObject* tv = reinterpret_cast<VObject*>(const_cast<ObjHeader*>(args[1].ref));
  if (!found) {
    r.i = 0;  // AOSP：查无 = false（outValue 不变）
    return r;
  }
  if (VField* f = FindInstanceField(tv->klass, "type")) SetIField(tv, f->offset, type);
  if (VField* f = FindInstanceField(tv->klass, "data")) {
    SetIField(tv, f->offset, static_cast<int32_t>(data));
  }
  // AOSP：Resources.getValue 填充 resourceId（真实资源 id），供需要按 id 做主题替换
  // 的调用方（例如颜色/ColorStateList 解析）回查；此前缺失导致解析成占位色。
  if (VField* f = FindInstanceField(tv->klass, "resourceId")) {
    SetIField(tv, f->offset, static_cast<int32_t>(args[0].i));
  }
  if (type == 0x03) {
    if (VField* f = FindInstanceField(tv->klass, "assetCookie")) {
      SetIField(tv, f->offset, 1);
    }
    if (VField* f = FindInstanceField(tv->klass, "string")) {
      SetRefField(tv, f->offset,
                  reinterpret_cast<ObjHeader*>(state.linker->AllocString(
                      std::u16string(str.begin(), str.end()))));
    }
  }
  r.i = 1;
  return r;
}

// VectorDrawableCompat.mutate 覆写：桥接占位 drawable 的 state 对象已登记
// resId；mutate 会深度复制 state，克隆后反查丢失（底部导航图标即此路径）。
// mutate 返回 self（占位无可变像素状态），保持 state 身份稳定。
Value VectorDrawableMutateSelf(VMState& state, VObject* self, const Value* args, size_t n,
                               bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.ref = self;
  return r;
}

// ---- Drawable 资源登记（桥接快照按 ImageView.mDrawable 反查 resId）----
namespace {
// 进程级共享侧表 + 进程级锁（此前 thread_local 锁在多 Carrier 下形同虚设）。

void RegisterDrawableOne(VMState& state, ObjHeader* o, uint32_t res_id) {
  if (o == nullptr) return;
  const uint32_t identity = state.heap != nullptr ? state.heap->ObjectIdentity(o) : 0;
  std::lock_guard<std::mutex> lk(g_drawable_res_mu);
  auto it = g_drawable_res.find(o);
  if (it != g_drawable_res.end() && it->second.identity == identity) return;
  // 弱侧表：不再 Pin Drawable/State。旧实现把每个历史 Drawable 及其 State
  // 永久设为 GC 根，State 强引用 Bitmap，导致位图像素（native malloc）随长跑
  // 无限增长；这里仅记录 (resId, ObjectIdentity)，对象死亡或地址复用后自然失效。
  g_drawable_res[o] = FrameworkSession::DrawableResEntry{res_id, identity};
  g_drawable_res_epoch.fetch_add(1, std::memory_order_release);
}

void RegisterDrawableRefs(VMState& state, ObjHeader* o, uint32_t res_id, int depth) {
  RegisterDrawableOne(state, o, res_id);
  if (o == nullptr || o->klass == nullptr || depth >= 1) return;
  VObject* v = reinterpret_cast<VObject*>(o);
  uint8_t* data = v->field_data();
  for (auto& f : o->klass->instance_fields) {
    if (f.type_descriptor.empty() || f.type_descriptor[0] != 'L') continue;
    ObjHeader* r = nullptr;
    std::memcpy(&r, data + f.offset, sizeof(r));
    if (r != nullptr) RegisterDrawableOne(state, r, res_id);
  }
}
}  // namespace

void RegisterGuestDrawableResource(VMState& state, VObject* drawable, uint32_t res_id,
                                   bool include_state_refs) {
  if (drawable == nullptr || res_id == 0) return;
  if (include_state_refs) {
    RegisterDrawableRefs(state, reinterpret_cast<ObjHeader*>(drawable), res_id, 0);
  } else {
    RegisterDrawableOne(state, reinterpret_cast<ObjHeader*>(drawable), res_id);
  }
}

namespace {
// 线程局部世代戳访问集合：对象图遍历（Drawable/持有者解析等）visited 集。
// 固定开放寻址表，调用开始时递增世代戳即可复用——零堆分配、零清理，
// 替代原先每次调用构造 std::set（每个节点一次红黑树节点分配）。
constexpr size_t kGraphWalkSlots = 2048;
constexpr size_t kGraphWalkMask = kGraphWalkSlots - 1;
thread_local ObjHeader* tls_graph_walk_keys[kGraphWalkSlots];
thread_local uint32_t tls_graph_walk_stamps[kGraphWalkSlots];
thread_local uint32_t tls_graph_walk_generation = 0;

uint32_t BeginGraphWalk() {
  if (++tls_graph_walk_generation == 0) {
    std::memset(tls_graph_walk_stamps, 0, sizeof(tls_graph_walk_stamps));
    tls_graph_walk_generation = 1;
  }
  return tls_graph_walk_generation;
}

// 返回 true = 本次遍历已访问过；false = 首次插入。
inline bool GraphWalkVisited(ObjHeader* o, uint32_t generation) {
  uintptr_t bits = reinterpret_cast<uintptr_t>(o);
  size_t idx = static_cast<size_t>((bits >> 4) * 0x9e3779b97f4a7c15ull >> 51) & kGraphWalkMask;
  for (size_t probe = 0; probe < 32; ++probe) {
    const size_t at = (idx + probe) & kGraphWalkMask;
    if (tls_graph_walk_stamps[at] != generation) {
      tls_graph_walk_stamps[at] = generation;
      tls_graph_walk_keys[at] = o;
      return false;
    }
    if (tls_graph_walk_keys[at] == o) return true;
  }
  return true;  // 极端探测溢出按已访问处理（遍历本身有 512 节点上限）
}

// 引用字段偏移表（每类一次性预计算）：语义与逐字段扫描一致——沿
// super_class 链收集实例字段中类型为对象/对象数组的字段，跳过
// Drawable.mCallback（回指 View，会把整棵 View 树拉进搜索）。
// 偏移为相对对象首地址。注意 instance_fields 只含本类声明字段，
// 必须像 GC 一样沿继承链补齐：Fresco Drawable 包装器（RootDrawable →
// ForwardingDrawable → ScaleTypeDrawable → BitmapDrawable）的实际子
// Drawable 都声明在父类字段里。
const std::vector<uint32_t>* GraphRefFieldOffsets(VClass* klass) {
  if (klass == nullptr) return nullptr;
  if (!klass->graph_ref_offsets_ready.load(std::memory_order_acquire)) {
    static std::mutex build_mu;
    std::lock_guard<std::mutex> lk(build_mu);
    if (!klass->graph_ref_offsets_ready.load(std::memory_order_relaxed)) {
      auto& offs = klass->graph_ref_field_offsets;
      offs.clear();
      for (VClass* c = klass; c != nullptr; c = c->super_class) {
        for (const VField& f : c->instance_fields) {
          if (f.is_static || f.name == "mCallback") continue;
          if (f.type_descriptor.empty()) continue;
          const char t = f.type_descriptor[0];
          if (t == '[') {
            if (f.type_descriptor.size() < 2 ||
                (f.type_descriptor[1] != 'L' && f.type_descriptor[1] != '[')) {
              continue;
            }
          } else if (t != 'L') {
            continue;
          }
          offs.push_back(static_cast<uint32_t>(sizeof(ObjHeader) + f.offset));
        }
      }
      klass->graph_ref_offsets_ready.store(true, std::memory_order_release);
    }
  }
  return &klass->graph_ref_field_offsets;
}

// 通用对象图子引用收集：实例字段中的对象、对象数组，以及数组自身的元素。
// 跳过 Drawable.mCallback（回指 View，会把整棵 View 树拉进搜索）。
void CollectGuestObjectRefs(ObjHeader* o, std::vector<ObjHeader*>* out) {
  if (o == nullptr || o->klass == nullptr) return;
  const std::string& desc = o->klass->descriptor;
  if (o->klass->is_array) {
    if (desc.size() < 2 || (desc[1] != 'L' && desc[1] != '[')) return;
    VArray* arr = reinterpret_cast<VArray*>(o);
    int n = std::min<int>(arr->length, 512);
    for (int i = 0; i < n; ++i) {
      uint64_t raw = arr->load_raw(i);
      ObjHeader* r = nullptr;
      std::memcpy(&r, &raw, sizeof(r));
      if (r != nullptr) out->push_back(r);
    }
    return;
  }
  const std::vector<uint32_t>* offs = GraphRefFieldOffsets(o->klass);
  if (offs == nullptr) return;
  const uint8_t* base = reinterpret_cast<const uint8_t*>(o);
  for (uint32_t off : *offs) {
    ObjHeader* r = nullptr;
    std::memcpy(&r, base + off, sizeof(r));
    if (r != nullptr) out->push_back(r);
  }
}

bool IsBitmapDrawableClass(VClass* k) {
  for (VClass* p = k; p != nullptr; p = p->super_class) {
    if (p->descriptor == "Landroid/graphics/drawable/BitmapDrawable;") return true;
  }
  return false;
}

bool IsDrawableGraphNodeClass(VClass* k) {
  if (k == nullptr) return false;
  if (k->is_array) {
    // Drawable[] / Drawable[][]（Android ContainerState 与 Fresco 层数组均为此形态），
    // 以及 LayerDrawable$ChildDrawable[] 等 drawable 包内数组。
    const std::string& d = k->descriptor;
    return d.find("Drawable") != std::string::npos;
  }
  for (VClass* p = k; p != nullptr; p = p->super_class) {
    if (p->descriptor == "Landroid/graphics/drawable/Drawable;" ||
        p->descriptor == "Landroid/graphics/drawable/Drawable$ConstantState;") {
      return true;
    }
  }
  // 状态持有类（LayerDrawable$LayerState、Fresco *State 等）：位于 drawable
  // 包或类名带 Drawable$ 的内部类，允许作为图节点继续下钻到真正的 Drawable。
  const std::string& d = k->descriptor;
  return d.find("/drawable/") != std::string::npos ||
         d.find("Drawable$") != std::string::npos;
}

bool BitmapHasContent(VObject* bmp, int* pixels_out) {
  if (bmp == nullptr || bmp->klass == nullptr) return false;
  int w = 0, h = 0;
  if (VField* f = FindInstanceFieldLit(bmp->klass, "mWidth")) w = GetIField(bmp, f->offset);
  if (VField* f = FindInstanceFieldLit(bmp->klass, "mHeight")) h = GetIField(bmp, f->offset);
  if (w <= 0 || h <= 0) return false;
  if (VField* f = FindInstanceFieldLit(bmp->klass, "mEncodedBytes")) {
    ObjHeader* enc = GetRefField(bmp, f->offset);
    if (enc != nullptr) {
      VArray* arr = reinterpret_cast<VArray*>(enc);
      if (arr->length > 0) {
        if (pixels_out != nullptr) *pixels_out = w * h;
        return true;
      }
    }
  }
  if (nestvm::runtime::bitmap_pixels::Data(bmp) != nullptr &&
      nestvm::runtime::bitmap_pixels::Capacity(bmp) > 0) {
    if (pixels_out != nullptr) *pixels_out = w * h;
    return true;
  }
  return false;
}
}  // namespace

uint32_t ResolveGuestDrawableResource(VObject* drawable) {
  if (drawable == nullptr) return 0;
  ObjHeader* root = reinterpret_cast<ObjHeader*>(drawable);
  // 负缓存：多数背景/图片 Drawable 从未登记资源 id，旧路径每帧都做一次
  // 图遍历 + 锁 + 队列分配。登记表变化时 epoch 递增自动失效；同 epoch 内
  // 指针复用得到的仍是“未登记 = 0”，结论不变。
  struct NegativeCacheEntry {
    ObjHeader* root = nullptr;
    uint64_t epoch = 0;
  };
  static thread_local NegativeCacheEntry negative_cache[256];
  constexpr size_t kNegativeCacheMask = 1023;
  const size_t neg_slot = (reinterpret_cast<uintptr_t>(root) >> 4) & kNegativeCacheMask;
  const uint64_t epoch = g_drawable_res_epoch.load(std::memory_order_acquire);
  if (negative_cache[neg_slot].root == root &&
      negative_cache[neg_slot].epoch == epoch) {
    return 0;
  }
  FrameworkSession& session = FrameworkCurrentSession();
  VMState* cur = scope::CurrentVMState();
  mem::Heap* heap = cur != nullptr ? cur->heap : nullptr;
  std::lock_guard<std::mutex> lk(session.drawable_res_mu);
  auto& table = session.drawable_res;
  auto live_res_id = [&](ObjHeader* key, uint32_t* out_id) -> bool {
    auto it = table.find(key);
    if (it == table.end()) return false;
    if (heap != nullptr && it->second.identity != 0) {
      const uint32_t id_now = heap->ObjectIdentity(key);
      if (id_now != it->second.identity) {
        table.erase(it);  // 地址已被新对象复用：旧登记失效
        return false;
      }
    }
    *out_id = it->second.res_id;
    return true;
  };
  uint32_t root_res = 0;
  if (live_res_id(root, &root_res)) return root_res;
  // 定期剪除已回收对象的表项，避免侧表本身随历史 Drawable 无限增长。
  const uint64_t lookup_seq = session.drawable_res_lookups.fetch_add(1, std::memory_order_relaxed) + 1;
  if (heap != nullptr && table.size() > 1024 && (lookup_seq & 255u) == 0) {
    for (auto it = table.begin(); it != table.end();) {
      if (!heap->IsHeapStart(it->first)) {
        it = table.erase(it);
      } else {
        ++it;
      }
    }
    g_drawable_res_epoch.fetch_add(1, std::memory_order_release);
  }
  const uint32_t generation = BeginGraphWalk();
  GraphWalkVisited(root, generation);
  std::vector<ObjHeader*> queue;
  queue.reserve(16);
  queue.push_back(root);
  size_t level_begin = 0;
  size_t level_end = 1;
  for (int depth = 0; depth < 8 && level_begin < level_end; depth++) {
    for (size_t qi = level_begin; qi < level_end; ++qi) {
      ObjHeader* o = queue[qi];
      uint32_t found_res = 0;
      if (live_res_id(o, &found_res)) return found_res;
      if (queue.size() > 512) return 0;
      CollectGuestObjectRefs(o, &queue);
    }
    // 新入队的节点去重（原语义：visited 超过 512 个节点即放弃）。
    // 资源登记只发生在 Drawable / ConstantState / Drawable[] 节点上（见
    // RegisterDrawableRefs）：只沿 Drawable 对象图下钻，避免把 Controller /
    // Context / 整棵 View 树等非绘制对象拉进 BFS（与
    // FindGuestBitmapDrawableInGraph 同口径）。否则一旦登记表 epoch 变化
    // 负缓存失效，滚动加载图片期间每帧会做多次数百节点的反射式遍历。
    size_t write = level_end;
    for (size_t i = level_end; i < queue.size(); ++i) {
      ObjHeader* cand = queue[i];
      if (cand == nullptr || cand->klass == nullptr ||
          !IsDrawableGraphNodeClass(cand->klass)) {
        continue;
      }
      // AOSP 语义：资源 id 属于 Drawable 自身；代码里 new LayerDrawable/组合容器
      // 的 resId 为 0，不能从子树 drawable（已登记 resId）反推为容器整份资源，
      // 否则宿主会用子资源（如底部图标）覆盖整份容器规格。只沿 ConstantState/
      // 状态类下钻，不把嵌套子 Drawable 当作容器的资源身份。
      if (cand != root) {
        bool is_drawable_instance = false;
        for (VClass* p = cand->klass; p != nullptr; p = p->super_class) {
          if (p->descriptor == "Landroid/graphics/drawable/Drawable;") {
            is_drawable_instance = true;
            break;
          }
        }
        if (is_drawable_instance) continue;
      }
      if (GraphWalkVisited(cand, generation)) continue;
      queue[write++] = cand;
      if (write > 512) return 0;
    }
    queue.resize(write);
    level_begin = level_end;
    level_end = queue.size();
  }
  negative_cache[neg_slot] = NegativeCacheEntry{root, epoch};
  return 0;
}

// 通用 Drawable 持有者解析：在 drawable 对象图（含 Drawable[]/LayerDrawable/
// Fresco hierarchy 等容器）中寻找当前有像素/编码数据的 BitmapDrawable。
// 多候选时取像素面积最大者（占位小图 vs 实际大图）。
VObject* FindGuestBitmapDrawableInGraph(VObject* root) {
  if (root == nullptr) return nullptr;
  // 快路径：root 本身就是持有像素的 BitmapDrawable（ImageView 的绝大多数
  // 情形），无需分配队列做对象图遍历。BitmapDrawable 不含嵌套 Drawable，
  // 不存在面积更大的子候选，与下方 BFS 结论一致。
  if (root->klass != nullptr && !root->klass->is_array &&
      IsBitmapDrawableClass(root->klass)) {
    if (VField* bf = FindInstanceFieldLit(root->klass, "mBitmap")) {
      ObjHeader* bh = GetRefField(root, bf->offset);
      int area = 0;
      if (bh != nullptr &&
          BitmapHasContent(reinterpret_cast<VObject*>(bh), &area)) {
        return root;
      }
    }
  }
  const uint32_t generation = BeginGraphWalk();
  ObjHeader* root_header = reinterpret_cast<ObjHeader*>(root);
  GraphWalkVisited(root_header, generation);
  std::vector<ObjHeader*> queue;
  queue.reserve(16);
  queue.push_back(root_header);
  VObject* best = nullptr;
  int best_area = -1;
  int visited = 0;
  size_t level_begin = 0;
  size_t level_end = 1;
  for (int depth = 0; depth < 12 && level_begin < level_end; ++depth) {
    for (size_t qi = level_begin; qi < level_end; ++qi) {
      ObjHeader* o = queue[qi];
      if (o == nullptr) continue;
      if (++visited > 512) return best;
      if (o->klass != nullptr && !o->klass->is_array && IsBitmapDrawableClass(o->klass)) {
        VObject* v = reinterpret_cast<VObject*>(o);
        if (VField* bf = FindInstanceFieldLit(o->klass, "mBitmap")) {
          ObjHeader* bh = GetRefField(v, bf->offset);
          if (bh != nullptr) {
            int area = 0;
            if (BitmapHasContent(reinterpret_cast<VObject*>(bh), &area) &&
                area > best_area) {
              best_area = area;
              best = v;
            }
          }
        }
      }
      CollectGuestObjectRefs(o, &queue);
    }
    size_t write = level_end;
    for (size_t i = level_end; i < queue.size(); ++i) {
      ObjHeader* cand = queue[i];
      if (GraphWalkVisited(cand, generation)) continue;
      // 只沿 Drawable 对象图（Drawable / Drawable[] / ConstantState）下钻，
      // 避免 RootDrawable 的 overlay/callback 反向把 DraweeController 与
      // 整棵 View 树拉进 BFS。实际绘制的 BitmapDrawable 必在 Drawable 图内。
      if (cand == nullptr || cand->klass == nullptr ||
          !IsDrawableGraphNodeClass(cand->klass)) {
        continue;
      }
      // AOSP 语义：资源 id 属于 Drawable 自身；代码里 new LayerDrawable/组合容器
      // 的 resId 为 0，不能从子树 drawable（已登记 resId）反推为容器整份资源，
      // 否则宿主会用子资源（如底部图标）覆盖整份容器规格。只沿 ConstantState/
      // 状态类下钻，不把嵌套子 Drawable 当作容器的资源身份。
      if (cand != root) {
        bool is_drawable_instance = false;
        for (VClass* p = cand->klass; p != nullptr; p = p->super_class) {
          if (p->descriptor == "Landroid/graphics/drawable/Drawable;") {
            is_drawable_instance = true;
            break;
          }
        }
        if (is_drawable_instance) continue;
      }
      queue[write++] = cand;
      if (write > 512) break;
    }
    queue.resize(write);
    level_begin = level_end;
    level_end = queue.size();
  }
  return best;
}

// 返回 Drawable 图内实际有像素的 guest Bitmap。与 FindGuestBitmapDrawableInGraph
// 相比同时覆盖两类 Fresco 实际绘制节点：
//  1) 自定义 Drawable 直接把 Bitmap 存在自身字段中（如 Fresco RawBitmapDrawable
//     的 Bitmap 字段，并非 android.graphics.drawable.BitmapDrawable.mBitmap）；
//  2) android.graphics.drawable.BitmapDrawable 的标准 mBitmap 字段。
// 这样不需要依赖具体混淆后的类名/字段名。
VObject* FindGuestBitmapInGraph(VObject* root) {
  if (root == nullptr) return nullptr;
  auto bitmap_area = [](ObjHeader* ref) -> int {
    if (ref == nullptr || ref->klass == nullptr) return 0;
    VObject* bmp = reinterpret_cast<VObject*>(ref);
    int area = 0;
    return BitmapHasContent(bmp, &area) ? area : 0;
  };
  auto direct_bitmap_of = [&](ObjHeader* o) -> VObject* {
    if (o == nullptr || o->klass == nullptr || o->klass->is_array) return nullptr;
    VObject* best_bmp = nullptr;
    int best_area = 0;
    // Fresco/Glide 等自定义 Drawable 常把 Bitmap 存在任意命名字段（O/bitmap/...）。
    for (VClass* k = o->klass; k != nullptr; k = k->super_class) {
      for (const VField& f : k->instance_fields) {
        if (f.is_static || f.type_descriptor != "Landroid/graphics/Bitmap;") continue;
        ObjHeader* ref = GetRefField(reinterpret_cast<VObject*>(o), f.offset);
        int area = bitmap_area(ref);
        if (area > best_area) {
          best_area = area;
          best_bmp = reinterpret_cast<VObject*>(ref);
        }
      }
    }
    if (best_bmp != nullptr) return best_bmp;
    if (IsBitmapDrawableClass(o->klass)) {
      if (VField* bf = FindInstanceFieldLit(o->klass, "mBitmap")) {
        ObjHeader* ref = GetRefField(reinterpret_cast<VObject*>(o), bf->offset);
        if (bitmap_area(ref) > 0) return reinterpret_cast<VObject*>(ref);
      }
    }
    return nullptr;
  };
  const uint32_t generation = BeginGraphWalk();
  ObjHeader* root_header = reinterpret_cast<ObjHeader*>(root);
  GraphWalkVisited(root_header, generation);
  std::vector<ObjHeader*> queue;
  queue.reserve(16);
  queue.push_back(root_header);
  VObject* best = nullptr;
  int best_area = -1;
  int visited = 0;
  size_t level_begin = 0;
  size_t level_end = 1;
  for (int depth = 0; depth < 12 && level_begin < level_end; ++depth) {
    for (size_t qi = level_begin; qi < level_end; ++qi) {
      ObjHeader* o = queue[qi];
      if (o == nullptr) continue;
      if (++visited > 512) return best;
      VObject* bmp = direct_bitmap_of(o);
      if (bmp != nullptr) {
        int area = bitmap_area(reinterpret_cast<ObjHeader*>(bmp));
        if (area > best_area) {
          best_area = area;
          best = bmp;
        }
      }
      CollectGuestObjectRefs(o, &queue);
    }
    size_t write = level_end;
    for (size_t i = level_end; i < queue.size(); ++i) {
      ObjHeader* cand = queue[i];
      if (GraphWalkVisited(cand, generation)) continue;
      if (cand == nullptr || cand->klass == nullptr ||
          !IsDrawableGraphNodeClass(cand->klass)) {
        continue;
      }
      // AOSP 语义：资源 id 属于 Drawable 自身；代码里 new LayerDrawable/组合容器
      // 的 resId 为 0，不能从子树 drawable（已登记 resId）反推为容器整份资源，
      // 否则宿主会用子资源（如底部图标）覆盖整份容器规格。只沿 ConstantState/
      // 状态类下钻，不把嵌套子 Drawable 当作容器的资源身份。
      if (cand != root) {
        bool is_drawable_instance = false;
        for (VClass* p = cand->klass; p != nullptr; p = p->super_class) {
          if (p->descriptor == "Landroid/graphics/drawable/Drawable;") {
            is_drawable_instance = true;
            break;
          }
        }
        if (is_drawable_instance) continue;
      }
      queue[write++] = cand;
      if (write > 512) break;
    }
    queue.resize(write);
    level_begin = level_end;
    level_end = queue.size();
  }
  static std::atomic<int> dbg_deep_calls{0};
  if (root->klass != nullptr &&
      root->klass->descriptor == "Lcom/facebook/drawee/generic/c;" &&
      (queue.size() > 8 || best != nullptr) &&
      dbg_deep_calls.fetch_add(1) < 24) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmImgWalk",
                        "deep root=%p nodes=%zu visited=%d best=%p", root, queue.size(),
                        visited, best);
    for (ObjHeader* o : queue) {
      __android_log_print(ANDROID_LOG_INFO, "NestVmImgWalk", "  n cls=%s",
                          o && o->klass ? o->klass->descriptor.c_str() : "null");
      if (o != nullptr && o->klass != nullptr && !o->klass->is_array) {
        for (VClass* k = o->klass; k != nullptr; k = k->super_class) {
          for (const VField& f : k->instance_fields) {
            if (f.is_static || f.type_descriptor != "Landroid/graphics/Bitmap;") continue;
            ObjHeader* ref = GetRefField(reinterpret_cast<VObject*>(o), f.offset);
            int area = 0;
            bool has = ref && BitmapHasContent(reinterpret_cast<VObject*>(ref), &area);
            __android_log_print(ANDROID_LOG_INFO, "NestVmImgWalk",
                                "    bmp %s.%s ref=%p has=%d area=%d", k->descriptor.c_str(),
                                f.name.c_str(), ref, (int)has, area);
          }
        }
      }
    }
  }
  return best;
}

void ResetGuestDrawableResources() {
  std::lock_guard<std::mutex> lk(g_drawable_res_mu);
  g_drawable_res.clear();
  g_drawable_res_epoch.fetch_add(1, std::memory_order_release);
}

// Resources.getDrawable(int)：资源为颜色值 -> ColorDrawable（真颜色可绘制）；
// 其它类型（文件位图/XML drawable）桥接图元面后置 -> null（AOSP 无资源同形）。

namespace {
float ShapeDimensionToPx(uint32_t data) {
  const int unit = static_cast<int>(data & 0xF);
  const int radix = static_cast<int>((data >> 4) & 0x3);
  const int32_t mantissa = static_cast<int32_t>(data) >> 8;
  // AOSP Res_value TypedValue.complexToFloat: 24 位尾数 + 2 位 radix。
  float v = static_cast<float>(mantissa);
  switch (radix) {
    case 0: break;  // 23p0
    case 1: v /= 128.0f; break;       // 16p7
    case 2: v /= 32768.0f; break;     // 8p15
    case 3: v /= 8388608.0f; break;   // 0p23
  }
  const float density = GuestDensity();
  const float scaled_density = GuestScaledDensity();
  const float dpi = static_cast<float>(GuestDensityDpi());
  switch (unit) {
    case 1: return v * density;
    case 2: return v * scaled_density;
    case 3: return v * dpi / 72.0f;
    case 4: return v * dpi;
    case 5: return v * dpi / 25.4f;
    default: return v;
  }
}

bool ShapeParseColorString(const std::string& s, uint32_t* out) {
  if (s.size() < 2 || s[0] != '#') return false;
  uint32_t v = 0;
  size_t n = s.size() - 1;
  for (size_t i = 1; i < s.size(); i++) {
    char c = s[i];
    int d;
    if (c >= '0' && c <= '9') d = c - '0';
    else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
    else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
    else return false;
    v = (v << 4) | static_cast<uint32_t>(d);
  }
  if (n == 3) {
    uint32_t r = (v >> 8) & 0xF, g = (v >> 4) & 0xF, b = v & 0xF;
    v = 0xFF000000u | (r << 20) | (r << 16) | (g << 12) | (g << 8) | (b << 4) | b;
  } else if (n == 4) {
    uint32_t a = (v >> 12) & 0xF, r = (v >> 8) & 0xF, g = (v >> 4) & 0xF, b = v & 0xF;
    v = (a << 28) | (a << 24) | (r << 20) | (r << 16) | (g << 12) | (g << 8) | (b << 4) | b;
  } else if (n == 6) {
    v |= 0xFF000000u;
  }
  *out = v;
  return true;
}

// 二进制 XML 的资源编译态属性名常为空（framework attr 只在 res_id），
// 这里按公开 framework 属性 id 补齐归名（AOSP 语义，不绑定具体应用）。
const char* ShapeAttrName(const apk::XmlResAttr& a) {
  if (!a.name.empty()) return a.name.c_str();
  switch (a.res_id) {
    case 0x010101a5: return "color";
    case 0x010101a8: return "radius";
    case 0x010101a7: return "topLeftRadius";
    case 0x010101a6: return "topRightRadius";
    case 0x010101a9: return "bottomLeftRadius";
    case 0x010101aa: return "bottomRightRadius";
    case 0x01010159: return "width";
    case 0x0101015a: return "dashWidth";
    case 0x0101015b: return "dashGap";
    case 0x010100a7: return "state_pressed";
    case 0x0101009c: return "shape";
    case 0x010101a0: return "startColor";
    case 0x010101a1: return "endColor";
    case 0x010101a2: return "centerColor";
    case 0x010101a3: return "type";
    case 0x0101019f: return "angle";
    default: return "";
  }
}

bool ShapeResolveAttr(const std::string& apk, const apk::XmlResAttr& a, uint8_t* type,
                      uint32_t* data, std::string* str, int depth = 0) {
  const ResourceSeam* seam = GetResourceSeam();
  if (seam == nullptr || seam->lookup_value == nullptr || depth > 4) return false;
  uint8_t t = a.value_type;
  uint32_t d = a.value_data;
  std::string s = a.value;
  std::string err;
  if (t == 0x01 || t == 0x07) {
    if (!seam->lookup_value(apk, d, &t, &d, &s, &err)) return false;
  }
  *type = t;
  *data = d;
  if (str != nullptr) *str = s;
  return true;
}

bool ShapeAttrColor(const std::string& apk, const apk::XmlResAttr& a, int32_t* out) {
  uint8_t t = 0;
  uint32_t d = 0;
  std::string s;
  if (!ShapeResolveAttr(apk, a, &t, &d, &s)) return false;
  switch (t) {
    case 0x1c: case 0x1d: case 0x1e: case 0x1f: case 0x10: case 0x11:
      *out = static_cast<int32_t>(d);
      return true;
    case 0x03: {
      uint32_t c = 0;
      if (ShapeParseColorString(s, &c)) {
        *out = static_cast<int32_t>(c);
        return true;
      }
      return false;
    }
    default:
      return false;
  }
}

// res/color/*.xml <selector>：AOSP ColorStateList.createFromXml 语义
// （<item android:state_selected="true" android:color="@color/x|#AARRGGBB"/>，
// 顺序匹配；负值状态 = 该状态必须不存在）。返回 null Value 表示未命中。
Value TryLoadColorStateListXml(VMState& state, const std::string& apk, uint32_t res_id) {
  Value none{};
  const ResourceSeam* seam = GetResourceSeam();
  if (seam == nullptr || seam->open_resource_file == nullptr ||
      seam->parse_xml_events == nullptr)
    return none;
  if (state.linker == nullptr) return none;
  std::string entry, err;
  std::vector<uint8_t> bytes;
  if (!seam->open_resource_file(apk, res_id, &entry, &bytes, &err)) return none;
  std::vector<apk::XmlResEvent> events;
  if (!seam->parse_xml_events(bytes, &events, &err)) return none;
  bool is_selector = false;
  for (const auto& e : events) {
    if (e.type == apk::XmlResEvent::kStartTag) {
      is_selector = e.name == "selector";
      break;
    }
  }
  if (!is_selector) return none;
  std::vector<std::vector<int32_t>> specs;
  std::vector<int32_t> colors;
  for (const auto& e : events) {
    if (e.type != apk::XmlResEvent::kStartTag || e.name != "item") continue;
    std::vector<int32_t> spec;
    int32_t color = 0;
    bool has_color = false;
    for (const auto& a : e.attrs) {
      if (a.res_id == 0x010101a5u) {  // android:color
        if (ShapeAttrColor(apk, a, &color)) has_color = true;
        continue;
      }
      if (a.res_id == 0x01010199u || a.res_id == 0x010100d0u) continue;  // drawable / id
      if (a.res_id == 0) continue;
      bool value = false;
      if (a.value_type == 0x12 || a.value_type == 0x10 || a.value_type == 0x11) {
        value = a.value_data != 0;
      } else if (a.value_type == 0x03) {
        value = a.value == "true" || a.value == "-1";
      } else {
        continue;
      }
      spec.push_back(value ? static_cast<int32_t>(a.res_id)
                           : -static_cast<int32_t>(a.res_id));
    }
    if (!has_color) continue;
    specs.push_back(std::move(spec));
    colors.push_back(color);
  }
  if (colors.empty()) return none;
  VClass* int_arr = state.linker->FindClass("[I");
  VClass* int2_arr = state.linker->FindClass("[[I");
  VClass* csl_cls = state.linker->FindClass("Landroid/content/res/ColorStateList;");
  if (int_arr == nullptr || int2_arr == nullptr || csl_cls == nullptr) return none;
  if (!CheckClassDefinition(state, csl_cls) ||
      !state.linker->InitializeClass(csl_cls, &state)) {
    state.ClearException();
    return none;
  }
  const int32_t count = static_cast<int32_t>(colors.size());
  VArray* state_arr = state.linker->AllocArray(int2_arr, count);
  VArray* color_arr = state.linker->AllocArray(int_arr, count);
  if (state_arr == nullptr || color_arr == nullptr) return none;
  for (int32_t i = 0; i < count; i++) {
    const auto& spec = specs[static_cast<size_t>(i)];
    VArray* row = state.linker->AllocArray(int_arr, static_cast<int32_t>(spec.size()));
    if (row == nullptr) return none;
    for (size_t j = 0; j < spec.size(); j++) {
      row->store_raw(static_cast<int32_t>(j),
                     static_cast<uint64_t>(static_cast<uint32_t>(spec[j])));
    }
    state_arr->store_raw(i, reinterpret_cast<uint64_t>(reinterpret_cast<uintptr_t>(row)));
    color_arr->store_raw(i, static_cast<uint64_t>(static_cast<uint32_t>(colors[static_cast<size_t>(i)])));
  }
  VObject* csl = state.linker->AllocObject(csl_cls);
  if (csl == nullptr) return none;
  for (auto& m : csl_cls->direct_methods) {
    if (m.name != "<init>" || m.param_types.size() != 2 ||
        m.param_types[0] != "[[I" || m.param_types[1] != "[I") continue;
    Value cargs[3] = {};
    cargs[0].ref = csl;
    cargs[1].ref = reinterpret_cast<ObjHeader*>(state_arr);
    cargs[2].ref = reinterpret_cast<ObjHeader*>(color_arr);
    Value out{};
    if (InvokeMethod(state, &m, cargs, 3, &out)) {
      Value r{};
      r.ref = csl;
      return r;
    }
    state.ClearException();
    return none;
  }
  return none;
}

bool ShapeAttrDim(const std::string& apk, const apk::XmlResAttr& a, float* out) {
  uint8_t t = 0;
  uint32_t d = 0;
  std::string s;
  if (!ShapeResolveAttr(apk, a, &t, &d, &s)) return false;
  if (t == 0x05 || t == 0x06) {
    *out = ShapeDimensionToPx(d);
    return true;
  }
  if (t == 0x04) {
    float f = 0;
    std::memcpy(&f, &d, sizeof(f));
    *out = f;
    return true;
  }
  if (t == 0x10 || t == 0x11) {
    *out = static_cast<float>(static_cast<int32_t>(d));
    return true;
  }
  return false;
}

bool ShapeAttrBoolInt(const std::string& apk, const apk::XmlResAttr& a, int32_t* out) {
  uint8_t t = 0;
  uint32_t d = 0;
  std::string s;
  if (!ShapeResolveAttr(apk, a, &t, &d, &s)) return false;
  if (t == 0x10 || t == 0x11 || t == 0x12) {
    *out = static_cast<int32_t>(d);
    return true;
  }
  return false;
}

// 查找 XML 开始标签对应的闭合标签下标（end 为闭标签本身；缺失时返回 events.size）。
size_t XmlElementEndIndex(const std::vector<apk::XmlResEvent>& events, size_t start) {
  int depth = 0;
  for (size_t i = start; i < events.size(); ++i) {
    if (events[i].type == apk::XmlResEvent::kStartTag) {
      depth++;
    } else if (events[i].type == apk::XmlResEvent::kEndTag) {
      depth--;
      if (depth <= 0) return i;
    }
  }
  return events.size();
}

// 从 XML 事件切片 [root_idx, end_idx) 构建 <shape> -> GradientDrawable。
// register_res_id != 0 时登记资源 id（供宿主按真实资源表装载/快照投影），
// layer-list 内嵌 shape 传 0 避免子层误用父资源身份。
Value BuildShapeDrawableFromEvents(VMState& state, const std::string& apk,
                                   const std::vector<apk::XmlResEvent>& events,
                                   size_t root_idx, size_t end_idx,
                                   uint32_t register_res_id) {
  Value r{};
  if (root_idx >= events.size() ||
      events[root_idx].type != apk::XmlResEvent::kStartTag ||
      events[root_idx].name != "shape") {
    return r;
  }
  float root_w = 0, root_h = 0;
  for (const auto& a : events[root_idx].attrs) {
    if (std::strcmp(ShapeAttrName(a), "width") == 0) {
      if (!ShapeAttrDim(apk, a, &root_w)) root_w = 0;
    } else if (std::strcmp(ShapeAttrName(a), "height") == 0) {
      if (!ShapeAttrDim(apk, a, &root_h)) root_h = 0;
    }
  }

  VClass* gd_cls = state.linker->FindClass("Landroid/graphics/drawable/GradientDrawable;");
  if (gd_cls == nullptr || !CheckClassDefinition(state, gd_cls) ||
      !state.linker->InitializeClass(gd_cls, &state)) {
    state.ClearException();
    return r;
  }
  VObject* gd = state.linker->AllocObject(gd_cls);
  if (gd == nullptr) return r;
  bool ctor_ok = false;
  for (auto& m : gd_cls->direct_methods) {
    if (m.name != "<init>" || !m.param_types.empty()) continue;
    Value ca[1] = {};
    ca[0].ref = gd;
    Value rr{};
    ctor_ok = InvokeMethod(state, &m, ca, 1, &rr);
    break;
  }
  if (!ctor_ok) {
    state.ClearException();
    return r;
  }
  auto call_i = [&](const char* name, int32_t v) {
    Value a[1] = {};
    a[0].i = v;
    VirtualCallPolicy policy;
    policy.throw_on_null = false;
    policy.missing_method = VirtualCallFailure::kReturnFalse;
    InvokeVirtualByName(state, gd, name, {"I"}, "V", a, 1, nullptr, policy);
  };
  auto call_f = [&](const char* name, float v) {
    Value a[1] = {};
    std::memcpy(&a[0].f, &v, sizeof(float));
    VirtualCallPolicy policy;
    policy.throw_on_null = false;
    policy.missing_method = VirtualCallFailure::kReturnFalse;
    InvokeVirtualByName(state, gd, name, {"F"}, "V", a, 1, nullptr, policy);
  };

  bool has_solid = false;
  int32_t solid_color = 0;
  bool has_radius = false;
  float radius = 0;
  bool has_corner_top_left = false, has_corner_top_right = false;
  bool has_corner_bottom_left = false, has_corner_bottom_right = false;
  float corner_tl = 0, corner_tr = 0, corner_bl = 0, corner_br = 0;
  bool has_stroke_w = false, has_stroke_c = false;
  int32_t stroke_w = 0, stroke_c = 0;
  float dash_w = 0, dash_g = 0;
  bool has_dash_w = false, has_dash_g = false;
  int32_t shape_type = 0;
  bool has_shape_type = false;
  int32_t gradient_type = 0;
  bool has_gradient_type = false;
  int32_t start_color = 0, end_color = 0, center_color = 0;
  bool has_start = false, has_end = false, has_center = false;
  int32_t gradient_angle = 0;
  bool has_angle = false;

  for (size_t ei = root_idx; ei < end_idx && ei < events.size(); ++ei) {
    const auto& e = events[ei];
    if (e.type != apk::XmlResEvent::kStartTag) continue;
    if (e.name == "shape") {
      for (const auto& a : e.attrs) {
        if (std::strcmp(ShapeAttrName(a), "shape") == 0) {
          if (ShapeAttrBoolInt(apk, a, &shape_type)) has_shape_type = true;
        }
      }
    } else if (e.name == "solid") {
      for (const auto& a : e.attrs) {
        if (std::strcmp(ShapeAttrName(a), "color") == 0) {
          if (ShapeAttrColor(apk, a, &solid_color)) has_solid = true;
        }
      }
    } else if (e.name == "corners") {
      for (const auto& a : e.attrs) {
        float v = 0;
        if (std::strcmp(ShapeAttrName(a), "radius") == 0) {
          if (ShapeAttrDim(apk, a, &v)) { radius = v; has_radius = true; }
        } else if (std::strcmp(ShapeAttrName(a), "topLeftRadius") == 0) {
          if (ShapeAttrDim(apk, a, &v)) { corner_tl = v; has_corner_top_left = true; }
        } else if (std::strcmp(ShapeAttrName(a), "topRightRadius") == 0) {
          if (ShapeAttrDim(apk, a, &v)) { corner_tr = v; has_corner_top_right = true; }
        } else if (std::strcmp(ShapeAttrName(a), "bottomLeftRadius") == 0) {
          if (ShapeAttrDim(apk, a, &v)) { corner_bl = v; has_corner_bottom_left = true; }
        } else if (std::strcmp(ShapeAttrName(a), "bottomRightRadius") == 0) {
          if (ShapeAttrDim(apk, a, &v)) { corner_br = v; has_corner_bottom_right = true; }
        }
      }
    } else if (e.name == "stroke") {
      for (const auto& a : e.attrs) {
        float v = 0;
        if (std::strcmp(ShapeAttrName(a), "width") == 0) {
          if (ShapeAttrDim(apk, a, &v)) { stroke_w = static_cast<int32_t>(v + 0.5f); has_stroke_w = true; }
        } else if (std::strcmp(ShapeAttrName(a), "color") == 0) {
          if (ShapeAttrColor(apk, a, &stroke_c)) has_stroke_c = true;
        } else if (std::strcmp(ShapeAttrName(a), "dashWidth") == 0) {
          if (ShapeAttrDim(apk, a, &v)) { dash_w = v; has_dash_w = true; }
        } else if (std::strcmp(ShapeAttrName(a), "dashGap") == 0) {
          if (ShapeAttrDim(apk, a, &v)) { dash_g = v; has_dash_g = true; }
        }
      }
    } else if (e.name == "gradient") {
      for (const auto& a : e.attrs) {
        int32_t iv = 0;
        if (std::strcmp(ShapeAttrName(a), "type") == 0) {
          if (ShapeAttrBoolInt(apk, a, &iv)) { gradient_type = iv; has_gradient_type = true; }
        } else if (std::strcmp(ShapeAttrName(a), "startColor") == 0) {
          if (ShapeAttrColor(apk, a, &start_color)) has_start = true;
        } else if (std::strcmp(ShapeAttrName(a), "endColor") == 0) {
          if (ShapeAttrColor(apk, a, &end_color)) has_end = true;
        } else if (std::strcmp(ShapeAttrName(a), "centerColor") == 0) {
          if (ShapeAttrColor(apk, a, &center_color)) has_center = true;
        } else if (std::strcmp(ShapeAttrName(a), "angle") == 0) {
          uint8_t at = 0;
          uint32_t ad = 0;
          std::string as;
          if (ShapeResolveAttr(apk, a, &at, &ad, &as)) {
            if (at == 0x10 || at == 0x11 || at == 0x12) {
              gradient_angle = static_cast<int32_t>(ad);
              has_angle = true;
            } else if (at == 0x04) {
              float af = 0;
              std::memcpy(&af, &ad, sizeof(af));
              gradient_angle = static_cast<int32_t>(af);
              has_angle = true;
            }
          }
        }
      }
    }
  }

  if (has_shape_type) call_i("setShape", shape_type);
  if (has_solid) {
    call_i("setColor", solid_color);
  } else if (has_start || has_end || has_center) {
    int n = 2;
    int a0 = has_start ? start_color : (has_end ? end_color : 0);
    int a1 = has_end ? end_color : a0;
    int32_t argb[3];
    if (has_center) {
      argb[0] = a0; argb[1] = center_color; argb[2] = a1; n = 3;
    } else {
      argb[0] = a0; argb[1] = a1;
    }
    VClass* int_arr = state.linker->FindClass("[I");
    if (int_arr != nullptr) {
      VArray* colors = state.linker->AllocArray(int_arr, n);
      if (colors != nullptr) {
        for (int i = 0; i < n; ++i) {
          colors->store_raw(i, static_cast<uint32_t>(argb[i]));
        }
        Value ca[1] = {};
        ca[0].ref = reinterpret_cast<ObjHeader*>(colors);
        VirtualCallPolicy policy;
        policy.throw_on_null = false;
        policy.missing_method = VirtualCallFailure::kReturnFalse;
        InvokeVirtualByName(state, gd, "setColors", {"[I"}, "V", ca, 1,
                            nullptr, policy);
      }
    }
    if (has_angle) {
      int angle = gradient_angle % 360;
      if (angle < 0) angle += 360;
      // AOSP GradientDrawable.Orientation 枚举序：
      // TOP_BOTTOM(0), TR_BL(1), RIGHT_LEFT(2), BR_TL(3),
      // BOTTOM_TOP(4), BL_TR(5), LEFT_RIGHT(6), TL_BR(7)
      static const int kOrientationByAngle[8] = {6, 5, 4, 3, 2, 1, 0, 7};
      int step = ((angle + 22) / 45) % 8;
      call_i("setOrientationIndex", kOrientationByAngle[step]);
    }
    if (has_gradient_type) call_i("setGradientType", gradient_type);
  }
  if (has_radius) {
    call_f("setCornerRadius", radius);
  } else if (has_corner_top_left || has_corner_top_right || has_corner_bottom_left ||
             has_corner_bottom_right) {
    // 分角圆角：GradientDrawable.setCornerRadii(float[]) 按 AOSP 顺序。
    VClass* fa_cls = state.linker->FindClass("[F");
    if (fa_cls != nullptr) {
      VArray* radii = state.linker->AllocArray(fa_cls, 8);
      if (radii != nullptr) {
        float vals[8] = {corner_tl, corner_tl, corner_tr, corner_tr,
                         corner_br, corner_br, corner_bl, corner_bl};
        float* dst = reinterpret_cast<float*>(radii->data());
        for (int i = 0; i < 8; i++) dst[i] = vals[i];
        Value a[1] = {};
        a[0].ref = reinterpret_cast<ObjHeader*>(radii);
        VirtualCallPolicy policy;
        policy.throw_on_null = false;
        policy.missing_method = VirtualCallFailure::kReturnFalse;
        InvokeVirtualByName(state, gd, "setCornerRadii", {"[F"}, "V", a, 1, nullptr, policy);
      }
    }
  }
  if (has_stroke_w || has_stroke_c) {
    int w = has_stroke_w ? stroke_w : 0;
    int c = has_stroke_c ? stroke_c : 0;
    if (has_dash_w || has_dash_g) {
      Value a[4] = {};
      a[0].i = w;
      a[1].i = c;
      float dw = has_dash_w ? dash_w : 0;
      float dg = has_dash_g ? dash_g : 0;
      std::memcpy(&a[2].f, &dw, sizeof(float));
      std::memcpy(&a[3].f, &dg, sizeof(float));
      VirtualCallPolicy policy;
      policy.throw_on_null = false;
      policy.missing_method = VirtualCallFailure::kReturnFalse;
      InvokeVirtualByName(state, gd, "setStroke", {"I", "I", "F", "F"}, "V", a, 4, nullptr, policy);
    } else {
      Value a[2] = {};
      a[0].i = w;
      a[1].i = c;
      VirtualCallPolicy policy;
      policy.throw_on_null = false;
      policy.missing_method = VirtualCallFailure::kReturnFalse;
      InvokeVirtualByName(state, gd, "setStroke", {"I", "I"}, "V", a, 2, nullptr, policy);
    }
  }
  if (root_w > 0 && root_h > 0) {
    VirtualCallPolicy policy;
    policy.throw_on_null = false;
    policy.missing_method = VirtualCallFailure::kReturnFalse;
    Value ia[2] = {};
    ia[0].i = static_cast<int32_t>(std::lround(root_w));
    ia[1].i = static_cast<int32_t>(std::lround(root_h));
    InvokeVirtualByName(state, gd, "setIntrinsicSize", {"I", "I"}, "V", ia, 2, nullptr,
                        policy);
  }
  r.ref = reinterpret_cast<ObjHeader*>(gd);
  if (register_res_id != 0) {
    RegisterGuestDrawableResource(state, gd, register_res_id, false);
  }
  return r;
}

Value TryLoadShapeDrawable(VMState& state, const std::string& apk, uint32_t res_id) {
  Value r{};
  const ResourceSeam* seam = GetResourceSeam();
  if (seam == nullptr || seam->open_resource_file == nullptr ||
      seam->parse_xml_events == nullptr)
    return r;
  std::string entry;
  std::string err;
  std::vector<uint8_t> bytes;
  if (!seam->open_resource_file(apk, res_id, &entry, &bytes, &err)) return r;
  std::vector<apk::XmlResEvent> events;
  if (!seam->parse_xml_events(bytes, &events, &err)) return r;
  size_t root_idx = events.size();
  for (size_t i = 0; i < events.size(); ++i) {
    if (events[i].type == apk::XmlResEvent::kStartTag) {
      root_idx = i;
      break;
    }
  }
  if (root_idx >= events.size() || events[root_idx].name != "shape") return r;
  return BuildShapeDrawableFromEvents(state, apk, events, root_idx,
                                      XmlElementEndIndex(events, root_idx), res_id);
}

// Resources.getDrawable 对 XML <vector> 的通用装载：读取 android:width/height
// 换算像素并设置到 VectorDrawable 的固有尺寸；实际矢量绘制由桥接按 resId 交宿主。
Value TryLoadVectorDrawableIntrinsic(VMState& state, const std::string& apk, uint32_t res_id) {
  Value r{};
  const ResourceSeam* seam = GetResourceSeam();
  if (seam == nullptr || seam->open_resource_file == nullptr ||
      seam->parse_xml_events == nullptr)
    return r;
  std::string entry;
  std::string err;
  std::vector<uint8_t> bytes;
  if (!seam->open_resource_file(apk, res_id, &entry, &bytes, &err)) return r;
  std::vector<apk::XmlResEvent> events;
  if (!seam->parse_xml_events(bytes, &events, &err)) return r;
  const apk::XmlResEvent* root = nullptr;
  for (const auto& e : events) {
    if (e.type == apk::XmlResEvent::kStartTag) {
      root = &e;
      break;
    }
  }
  if (root == nullptr) return r;
  const bool is_vector = root->name == "vector";
  float w = 0, h = 0;
  for (const auto& a : root->attrs) {
    if (a.name == "width") {
      if (!ShapeAttrDim(apk, a, &w)) w = 0;
    } else if (a.name == "height") {
      if (!ShapeAttrDim(apk, a, &h)) h = 0;
    }
  }
  if (is_vector && (w <= 0 || h <= 0)) {
    // 缺省按 viewport 换算为 dp（24dp 标准图标口径）
    for (const auto& a : root->attrs) {
      float v = 0;
      if (a.name == "viewportWidth" && ShapeAttrDim(apk, a, &v)) w = v * GuestDensity();
      if (a.name == "viewportHeight" && ShapeAttrDim(apk, a, &v)) h = v * GuestDensity();
    }
  }
  if (w <= 0 || h <= 0) return r;
  VClass* vd_cls = state.linker->FindClass("Landroid/graphics/drawable/VectorDrawable;");
  if (vd_cls == nullptr || !CheckClassDefinition(state, vd_cls) ||
      !state.linker->InitializeClass(vd_cls, &state)) {
    state.ClearException();
    return r;
  }
  VObject* obj = state.linker->AllocObject(vd_cls);
  if (obj == nullptr) return r;
  bool ctor_ok = false;
  for (auto& m : vd_cls->direct_methods) {
    if (m.name != "<init>" || !m.param_types.empty()) continue;
    Value ca[1] = {};
    ca[0].ref = obj;
    Value rr{};
    ctor_ok = InvokeMethod(state, &m, ca, 1, &rr);
    if (!ctor_ok) state.ClearException();
    break;
  }
  if (!ctor_ok) return r;
  VirtualCallPolicy policy;
  policy.throw_on_null = false;
  policy.missing_method = VirtualCallFailure::kReturnFalse;
  Value ia[2] = {};
  ia[0].i = static_cast<int32_t>(std::lround(w));
  ia[1].i = static_cast<int32_t>(std::lround(h));
  InvokeVirtualByName(state, obj, "setIntrinsicSize", {"I", "I"}, "V", ia, 2, nullptr, policy);
  r.ref = reinterpret_cast<ObjHeader*>(obj);
  RegisterGuestDrawableResource(state, obj, res_id, true);
  return r;
}
}  // namespace

// 位图文件资源（PNG/JPEG/WebP/GIF）：返回 BitmapDrawable（Bitmap 带原始编码
// 字节与头尺寸），保证 Resources.getDrawable/getBackground/src 与媒体加载链
// 拿到非空 Drawable 与正确固有尺寸；像素由快照投影给宿主解码。
bool CreateBitmapDrawableFromResource(VMState& state, VObject* resources_obj,
                                      const std::string& apk, uint32_t res_id, Value* out) {
  const ResourceSeam* seam = GetResourceSeam();
  if (seam == nullptr || seam->open_resource_file == nullptr) return false;
  std::string entry;
  std::string err;
  std::vector<uint8_t> bytes;
  if (!seam->open_resource_file(apk, res_id, &entry, &bytes, &err)) return false;
  if (bytes.size() < 16) return false;
  const uint8_t* b = bytes.data();
  const bool png = b[0] == 0x89 && b[1] == 'P' && b[2] == 'N' && b[3] == 'G';
  const bool jpg = b[0] == 0xff && b[1] == 0xd8;
  const bool gif = b[0] == 'G' && b[1] == 'I' && b[2] == 'F';
  const bool webp = bytes.size() >= 12 && b[0] == 'R' && b[1] == 'I' && b[2] == 'F' &&
                    b[3] == 'F' && b[8] == 'W' && b[9] == 'E' && b[10] == 'B' &&
                    b[11] == 'P';
  if (!png && !jpg && !gif && !webp) return false;
  int32_t width = 0, height = 0;
  int decoder_rc = -999;
#if defined(__ANDROID__)
  AImageDecoder* decoder = nullptr;
  decoder_rc = AImageDecoder_createFromBuffer(bytes.data(), bytes.size(), &decoder);
  if (decoder_rc == 0 && decoder != nullptr) {
    if (const AImageDecoderHeaderInfo* header = AImageDecoder_getHeaderInfo(decoder)) {
      width = AImageDecoderHeaderInfo_getWidth(header);
      height = AImageDecoderHeaderInfo_getHeight(header);
    }
    AImageDecoder_delete(decoder);
  }
#endif
  if (png && width <= 0 && bytes.size() >= 24) {
    width = (static_cast<int32_t>(b[16]) << 24) | (static_cast<int32_t>(b[17]) << 16) |
            (static_cast<int32_t>(b[18]) << 8) | b[19];
    height = (static_cast<int32_t>(b[20]) << 24) | (static_cast<int32_t>(b[21]) << 16) |
             (static_cast<int32_t>(b[22]) << 8) | b[23];
  }
  // WebP container（VP8X/VP8/VP8L）standalone 头解析：某些平台 AImageDecoder
  // 对含扩展块（alpha/ICC）的 VP8X 返回失败，但 BitmapDrawable 只需编码字节与
  // 固有尺寸（像素由宿主投影解码），按容器规范直接读出画布尺寸即可。
  if (webp && (width <= 0 || height <= 0)) {
    auto rd16 = [&](size_t off) -> int32_t {
      if (off + 2 > bytes.size()) return 0;
      return static_cast<int32_t>(b[off]) | (static_cast<int32_t>(b[off + 1]) << 8);
    };
    auto rd24 = [&](size_t off) -> int32_t {
      if (off + 3 > bytes.size()) return 0;
      return static_cast<int32_t>(b[off]) | (static_cast<int32_t>(b[off + 1]) << 8) |
             (static_cast<int32_t>(b[off + 2]) << 16);
    };
    size_t off = 12;
    while (off + 8 <= bytes.size()) {
      const uint8_t* cc = b + off;
      uint32_t csz = static_cast<uint32_t>(b[off + 4]) |
                     (static_cast<uint32_t>(b[off + 5]) << 8) |
                     (static_cast<uint32_t>(b[off + 6]) << 16) |
                     (static_cast<uint32_t>(b[off + 7]) << 24);
      const size_t payload = off + 8;
      const size_t avail = payload <= bytes.size() ? bytes.size() - payload : 0;
      if (cc[0] == 'V' && cc[1] == 'P' && cc[2] == '8' && cc[3] == 'X') {
        if (avail >= 10) {
          width = 1 + (rd24(payload + 4));
          height = 1 + (rd24(payload + 7));
        }
        break;
      }
      if (cc[0] == 'V' && cc[1] == 'P' && cc[2] == '8' && cc[3] == ' ') {
        if (avail >= 10) {
          width = rd16(payload + 6) & 0x3FFF;
          height = rd16(payload + 8) & 0x3FFF;
        }
        break;
      }
      if (cc[0] == 'V' && cc[1] == 'P' && cc[2] == '8' && cc[3] == 'L') {
        if (avail >= 5 && b[payload] == 0x2F) {
          const uint32_t bits = static_cast<uint32_t>(b[payload + 1]) |
                                (static_cast<uint32_t>(b[payload + 2]) << 8) |
                                (static_cast<uint32_t>(b[payload + 3]) << 16) |
                                (static_cast<uint32_t>(b[payload + 4]) << 24);
          width = static_cast<int32_t>((bits & 0x3FFF) + 1);
          height = static_cast<int32_t>(((bits >> 14) & 0x3FFF) + 1);
        }
        break;
      }
      const size_t next = payload + csz + (csz & 1u);
      if (next <= off || next > bytes.size()) break;
      off = next;
    }
  }
  if (width <= 0 || height <= 0) {
    static std::atomic<int> s_drawable_fail_logs{0};
    if (s_drawable_fail_logs.fetch_add(1) < 20) {
      __android_log_print(ANDROID_LOG_WARN, "NestVmRes",
                          "bitmap drawable header fail res=0x%x entry=%s size=%zu rc=%d",
                          res_id, entry.c_str(), bytes.size(), decoder_rc);
    }
    return false;
  }
  VClass* bmp_cls = state.linker->FindClass("Landroid/graphics/Bitmap;");
  if (bmp_cls == nullptr || !CheckClassDefinition(state, bmp_cls) ||
      !state.linker->InitializeClass(bmp_cls, &state)) {
    state.ClearException();
    return false;
  }
  VObject* bmp = state.linker->AllocObject(bmp_cls);
  if (bmp == nullptr) return false;
  if (VField* f = FindInstanceField(bmp_cls, "mWidth")) SetIField(bmp, f->offset, width);
  if (VField* f = FindInstanceField(bmp_cls, "mHeight")) SetIField(bmp, f->offset, height);
  {
    // AOSP BitmapFactory.decodeResource 语义：位图源密度来自命中的资源
    // 密度桶（如 drawable-xxhdpi-v4 → 480dpi），BitmapDrawable 再按目标
    // 显示密度缩放 intrinsic 尺寸（wrap_content ImageView 不可直接用原始 px）。
    int32_t src_density = 160;
    int32_t res_density = 0;
    bool have_res_density = seam->lookup_resource_density != nullptr &&
                            seam->lookup_resource_density(apk, res_id, &res_density, nullptr);
    if (have_res_density) {
      if (res_density == 0xFFFD || res_density == 0xFFFE) {
        src_density = 0;  // NODPI/ANYDPI：不做密度缩放
      } else if (res_density > 0) {
        src_density = res_density;
      }
    } else {
      // 资源表查询不可用时才退回路径后缀（混淆包路径通常无密度限定符）。
      auto has = [&entry](const char* tag) {
        return entry.find(tag) != std::string::npos;
      };
      if (has("-nodpi")) {
        src_density = 0;
      } else if (has("-anydpi")) {
        src_density = 0;
      } else if (has("-xxxhdpi")) {
        src_density = 640;
      } else if (has("-xxhdpi")) {
        src_density = 480;
      } else if (has("-xhdpi")) {
        src_density = 320;
      } else if (has("-hdpi")) {
        src_density = 240;
      } else if (has("-ldpi")) {
        src_density = 120;
      } else if (has("-mdpi")) {
        src_density = 160;
      }
    }
    if (VField* f = FindInstanceField(bmp_cls, "mDensity")) {
      SetIField(bmp, f->offset, src_density);
    }
  }
  if (VField* f = FindInstanceField(bmp_cls, "mEncodedBytes")) {
    VClass* ba = state.linker->FindClass("[B");
    VArray* arr = ba != nullptr
                      ? state.linker->AllocArray(ba, static_cast<int32_t>(bytes.size()))
                      : nullptr;
    if (arr == nullptr) return false;
    std::memcpy(arr->data(), bytes.data(), bytes.size());
    SetRefField(bmp, f->offset, reinterpret_cast<ObjHeader*>(arr));
  }
  VClass* bd_cls = state.linker->FindClass("Landroid/graphics/drawable/BitmapDrawable;");
  if (bd_cls == nullptr || !CheckClassDefinition(state, bd_cls) ||
      !state.linker->InitializeClass(bd_cls, &state)) {
    state.ClearException();
    return false;
  }
  VObject* bd = state.linker->AllocObject(bd_cls);
  if (bd == nullptr) return false;
  bool ctor_ok = false;
  for (auto& m : bd_cls->direct_methods) {
    if (m.name != "<init>") continue;
    if (m.param_types.size() == 2 &&
        m.param_types[0] == "Landroid/content/res/Resources;" &&
        m.param_types[1] == "Landroid/graphics/Bitmap;") {
      Value ca[3] = {};
      ca[0].ref = bd;
      ca[1].ref = resources_obj;
      ca[2].ref = bmp;
      Value rr{};
      ctor_ok = InvokeMethod(state, &m, ca, 3, &rr);
      break;
    }
  }
  if (!ctor_ok) {
    for (auto& m : bd_cls->direct_methods) {
      if (m.name != "<init>") continue;
      if (m.param_types.size() == 1 &&
          m.param_types[0] == "Landroid/graphics/Bitmap;") {
        Value ca[2] = {};
        ca[0].ref = bd;
        ca[1].ref = bmp;
        Value rr{};
        ctor_ok = InvokeMethod(state, &m, ca, 2, &rr);
        break;
      }
    }
  }
  if (!ctor_ok) {
    static std::atomic<int> s_drawable_ctor_logs{0};
    if (s_drawable_ctor_logs.fetch_add(1) < 10) {
      __android_log_print(ANDROID_LOG_WARN, "NestVmRes",
                          "bitmap drawable ctor fail res=0x%x entry=%s", res_id,
                          entry.c_str());
    }
    state.ClearException();
    return false;
  }
  // .9.png：解析 PNG npTc 九宫格块中的内容内距，写入 BitmapDrawable，
  // 供 TextView/EditText 量测与 View 背景内距语义使用（AOSP NinePatchDrawable
  // getPadding 同源数据）。padding 字段在块内为 4 个 32 位大端值：
  // left / top / right / bottom。
  if (entry.size() >= 6 &&
      entry.compare(entry.size() - 6, 6, ".9.png") == 0) {
    size_t pos = 8;  // PNG signature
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
        const int32_t pl = rd_be(12), pt = rd_be(16), pr = rd_be(20), pb = rd_be(24);
        if (pl >= 0 && pt >= 0 && pr >= 0 && pb >= 0 &&
            pl < 4096 && pt < 4096 && pr < 4096 && pb < 4096) {
          if (VField* f = FindInstanceField(bd_cls, "mNinePatchPaddingLeft"))
            SetIField(bd, f->offset, pl);
          if (VField* f = FindInstanceField(bd_cls, "mNinePatchPaddingTop"))
            SetIField(bd, f->offset, pt);
          if (VField* f = FindInstanceField(bd_cls, "mNinePatchPaddingRight"))
            SetIField(bd, f->offset, pr);
          if (VField* f = FindInstanceField(bd_cls, "mNinePatchPaddingBottom"))
            SetIField(bd, f->offset, pb);
        }
        break;
      }
      pos = data_off + chunk_len + 4;
    }
  }
  RegisterGuestDrawableResource(state, bd, res_id, true);
  out->ref = reinterpret_cast<ObjHeader*>(bd);
  return true;
}


// ---- XML <layer-list> -> guest LayerDrawable（AOSP LayerDrawable.createFromXml 语义）----
// 用于 ProgressBar/SeekBar 等系统控件的多图层 drawable（background/secondaryProgress/progress），
// 让应用可按 layer id 读取/替换子层，避免把整份 XML 误当成 VectorDrawableCompat 强转失败。
Value MakeColorDrawableForRes(VMState& state, uint32_t res_id, int32_t color,
                              bool register_res) {
  Value r{};
  if (state.linker == nullptr) return r;
  VClass* cd_cls = state.linker->FindClass("Landroid/graphics/drawable/ColorDrawable;");
  if (cd_cls == nullptr || !CheckClassDefinition(state, cd_cls) ||
      !state.linker->InitializeClass(cd_cls, &state)) {
    state.ClearException();
    return r;
  }
  VObject* cd = state.linker->AllocObject(cd_cls);
  if (cd == nullptr) return r;
  for (auto& m : cd_cls->direct_methods) {
    if (m.name != "<init>" || m.param_types.size() != 1 || m.param_types[0] != "I") continue;
    Value cargs[2] = {};
    cargs[0].ref = cd;
    cargs[1].i = color;
    Value ret{};
    if (InvokeMethod(state, &m, cargs, 2, &ret)) {
      r.ref = reinterpret_cast<ObjHeader*>(cd);
      if (register_res && res_id != 0) {
        RegisterGuestDrawableResource(state, cd, res_id, false);
      }
    } else {
      state.ClearException();
    }
    break;
  }
  return r;
}

Value BuildDrawableElement(VMState& state, VObject* res_self, const std::string& apk,
                           const std::vector<apk::XmlResEvent>& events,
                           size_t begin, size_t end, uint32_t res_id, int depth);

Value LoadDrawableResource(VMState& state, VObject* res_self, const std::string& apk,
                           uint32_t res_id, int depth);

Value TryLoadLayerDrawable(VMState& state, VObject* res_self, const std::string& apk,
                           uint32_t res_id, int depth);

Value BuildLayerDrawableFromEvents(VMState& state, VObject* res_self, const std::string& apk,
                                   const std::vector<apk::XmlResEvent>& events,
                                   size_t begin, size_t end, uint32_t res_id, int depth) {
  Value none{};
  if (depth > 4 || begin >= events.size() || begin >= end ||
      events[begin].type != apk::XmlResEvent::kStartTag ||
      events[begin].name != "layer-list") {
    return none;
  }
  if (state.linker == nullptr) return none;
  std::vector<ObjHeader*> layers;
  std::vector<int32_t> ids;
  for (size_t i = begin + 1; i < end && i < events.size();) {
    if (events[i].type != apk::XmlResEvent::kStartTag) {
      ++i;
      continue;
    }
    size_t child_end = XmlElementEndIndex(events, i);
    if (events[i].name != "item") {
      i = child_end < end ? child_end + 1 : end;
      continue;
    }
    int32_t item_id = 0;
    uint32_t drawable_res = 0;
    bool has_drawable_attr = false;
    int32_t drawable_color = 0;
    bool has_drawable_color = false;
    for (const auto& a : events[i].attrs) {
      if (a.res_id == 0x010100d0u) {  // android:id
        if (a.value_type == 0x01 || a.value_type == 0x07) {
          item_id = static_cast<int32_t>(a.value_data);
        }
      } else if (a.res_id == 0x01010199u) {  // android:drawable
        has_drawable_attr = true;
        if (a.value_type == 0x01 || a.value_type == 0x07) {
          drawable_res = a.value_data;
        } else if (ShapeAttrColor(apk, a, &drawable_color)) {
          has_drawable_color = true;
        }
      }
    }
    Value layer{};
    if (has_drawable_attr) {
      if (drawable_res != 0) {
        layer = LoadDrawableResource(state, res_self, apk, drawable_res, depth + 1);
      } else if (has_drawable_color) {
        layer = MakeColorDrawableForRes(state, 0, drawable_color, false);
      }
    }
    if (layer.ref == nullptr) {
      // 内嵌 drawable 元素：<shape> / 嵌套 <layer-list> / <scale> 等包装标签。
      for (size_t j = i + 1; j < child_end && j < events.size();) {
        if (events[j].type != apk::XmlResEvent::kStartTag) {
          ++j;
          continue;
        }
        size_t gend = XmlElementEndIndex(events, j);
        layer = BuildDrawableElement(state, res_self, apk, events, j,
                                     gend < child_end ? gend + 1 : child_end, 0,
                                     depth + 1);
        if (layer.ref != nullptr) break;
        j = gend < child_end ? gend + 1 : child_end;
      }
    }
    layers.push_back(reinterpret_cast<ObjHeader*>(layer.ref));
    ids.push_back(item_id);
    i = child_end < end ? child_end + 1 : end;
  }
  if (layers.empty()) return none;

  VClass* drawable_cls = state.linker->FindClass("Landroid/graphics/drawable/Drawable;");
  VClass* drawable_arr_cls =
      state.linker->FindClass("[Landroid/graphics/drawable/Drawable;");
  if (drawable_cls == nullptr || drawable_arr_cls == nullptr) {
    state.ClearException();
    return none;
  }
  VArray* arr = state.linker->AllocArray(drawable_arr_cls, static_cast<int32_t>(layers.size()));
  if (arr == nullptr) return none;
  for (size_t i = 0; i < layers.size(); ++i) {
    arr->store_raw(static_cast<int32_t>(i),
                   reinterpret_cast<uint64_t>(reinterpret_cast<uintptr_t>(layers[i])));
  }
  VClass* ld_cls = state.linker->FindClass("Landroid/graphics/drawable/LayerDrawable;");
  if (ld_cls == nullptr || !CheckClassDefinition(state, ld_cls) ||
      !state.linker->InitializeClass(ld_cls, &state)) {
    state.ClearException();
    return none;
  }
  VObject* ld = state.linker->AllocObject(ld_cls);
  if (ld == nullptr) return none;
  bool ctor_ok = false;
  for (auto& m : ld_cls->direct_methods) {
    if (m.name != "<init>" || m.param_types.size() != 1 ||
        m.param_types[0] != "[Landroid/graphics/drawable/Drawable;") {
      continue;
    }
    Value ca[3] = {};
    ca[0].ref = ld;
    ca[1].ref = reinterpret_cast<ObjHeader*>(arr);
    Value ret{};
    ctor_ok = InvokeMethod(state, &m, ca, 2, &ret);
    if (!ctor_ok) state.ClearException();
    break;
  }
  if (!ctor_ok) return none;
  for (size_t i = 0; i < ids.size(); ++i) {
    if (ids[i] == 0) continue;
    Value ia[2] = {};
    ia[0].i = static_cast<int32_t>(i);
    ia[1].i = ids[i];
    VirtualCallPolicy policy;
    policy.throw_on_null = false;
    policy.missing_method = VirtualCallFailure::kReturnFalse;
    InvokeVirtualByName(state, ld, "setId", {"I", "I"}, "V", ia, 2, nullptr, policy);
  }
  Value out{};
  out.ref = reinterpret_cast<ObjHeader*>(ld);
  if (res_id != 0) {
    RegisterGuestDrawableResource(state, ld, res_id, false);
  }
  return out;
}

Value BuildDrawableElement(VMState& state, VObject* res_self, const std::string& apk,
                           const std::vector<apk::XmlResEvent>& events,
                           size_t begin, size_t end, uint32_t res_id, int depth) {
  Value none{};
  if (begin >= events.size() || events[begin].type != apk::XmlResEvent::kStartTag) {
    return none;
  }
  const std::string& tag = events[begin].name;
  if (tag == "shape") {
    return BuildShapeDrawableFromEvents(state, apk, events, begin, end, res_id);
  }
  if (tag == "layer-list") {
    return BuildLayerDrawableFromEvents(state, res_self, apk, events, begin, end, res_id,
                                        depth);
  }
  if (tag == "color") {
    int32_t color = 0;
    for (const auto& a : events[begin].attrs) {
      if (a.res_id == 0x010101a5u || std::strcmp(ShapeAttrName(a), "color") == 0) {
        if (ShapeAttrColor(apk, a, &color)) {
          return MakeColorDrawableForRes(state, res_id, color, res_id != 0);
        }
      }
    }
    return none;
  }
  if (tag == "vector") {
    if (res_id != 0) return TryLoadVectorDrawableIntrinsic(state, apk, res_id);
    return none;
  }
  // <scale>/<inset>/<rotate>/<clip>/<ripple>/<selector> 等包装层：取第一个内嵌
  // drawable 子元素（例如 SeekBar layer 的 <scale><shape>，scaleWidth=100% 时
  // 缩放恒等，直接保留内层 drawable 的形状/颜色状态）。
  if (tag == "scale" || tag == "inset" || tag == "rotate" || tag == "clip" ||
      tag == "ripple" || tag == "selector" || tag == "level-list" ||
      tag == "transition" || tag == "animated-selector" || tag == "item") {
    for (size_t j = begin + 1; j < end && j < events.size();) {
      if (events[j].type != apk::XmlResEvent::kStartTag) {
        ++j;
        continue;
      }
      size_t gend = XmlElementEndIndex(events, j);
      Value inner = BuildDrawableElement(state, res_self, apk, events, j,
                                         gend < end ? gend + 1 : end, 0, depth + 1);
      if (inner.ref != nullptr) return inner;
      j = gend < end ? gend + 1 : end;
    }
  }
  return none;
}

Value LoadDrawableResource(VMState& state, VObject* res_self, const std::string& apk,
                           uint32_t res_id, int depth) {
  Value none{};
  if (res_id == 0 || depth > 5) return none;
  const ResourceSeam* seam = GetResourceSeam();
  if (seam == nullptr || seam->lookup_value == nullptr) return none;
  uint8_t type = 0;
  uint32_t data = 0;
  std::string str;
  std::string err;
  if (!seam->lookup_value(apk, res_id, &type, &data, &str, &err)) return none;
  const bool is_color = type == 0x1c || type == 0x1d || type == 0x1e || type == 0x1f ||
                        type == 0x10 || type == 0x11;
  if (is_color) {
    return MakeColorDrawableForRes(state, res_id, static_cast<int32_t>(data), true);
  }
  const bool xml = type == 0x03 && str.size() >= 4 &&
                   str.compare(str.size() - 4, 4, ".xml") == 0;
  if (xml) {
    Value shape = TryLoadShapeDrawable(state, apk, res_id);
    if (shape.ref != nullptr) return shape;
    Value layer = TryLoadLayerDrawable(state, res_self, apk, res_id, depth + 1);
    if (layer.ref != nullptr) return layer;
    Value vector = TryLoadVectorDrawableIntrinsic(state, apk, res_id);
    if (vector.ref != nullptr) return vector;
    return none;
  }
  if (type == 0x03 && res_self != nullptr) {
    Value raster{};
    if (CreateBitmapDrawableFromResource(state, res_self, apk, res_id, &raster)) {
      return raster;
    }
  }
  return none;
}

Value TryLoadLayerDrawable(VMState& state, VObject* res_self, const std::string& apk,
                           uint32_t res_id, int depth) {
  Value none{};
  const ResourceSeam* seam = GetResourceSeam();
  if (seam == nullptr || seam->open_resource_file == nullptr ||
      seam->parse_xml_events == nullptr) {
    return none;
  }
  std::string entry;
  std::string err;
  std::vector<uint8_t> bytes;
  if (!seam->open_resource_file(apk, res_id, &entry, &bytes, &err)) return none;
  std::vector<apk::XmlResEvent> events;
  if (!seam->parse_xml_events(bytes, &events, &err)) return none;
  size_t root_idx = events.size();
  for (size_t i = 0; i < events.size(); ++i) {
    if (events[i].type == apk::XmlResEvent::kStartTag) {
      root_idx = i;
      break;
    }
  }
  if (root_idx >= events.size() || events[root_idx].name != "layer-list") return none;
  return BuildLayerDrawableFromEvents(state, res_self, apk, events, root_idx,
                                      XmlElementEndIndex(events, root_idx), res_id, depth);
}

Value ResGetDrawable(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Value r{};
  ResLocaleScope locale_scope(self);
  if (n < 1) return r;
  std::string apk;
  VField* pf = FindInstanceField(self->klass, "mApkPath");
  ObjHeader* ps = pf != nullptr ? GetRefField(self, pf->offset) : nullptr;
  if (ps != nullptr) apk = static_cast<VString*>(ps)->ToModifiedUtf8();
  const ResourceSeam* seam = GetResourceSeam();
  uint8_t type = 0;
  uint32_t data = 0;
  std::string str;
  std::string err;
  if (seam == nullptr || seam->lookup_value == nullptr ||
      !seam->lookup_value(apk, static_cast<uint32_t>(args[0].i), &type, &data, &str, &err)) {
    return r;
  }
  bool is_color = type == 0x1c || type == 0x1d || type == 0x1e || type == 0x1f ||
                  type == 0x10 || type == 0x11;
  if (!is_color) {
    // XML drawable（vector/layer-list 等文件资源）：返回 VectorDrawableCompat
    // 实例（AOSP 路径 = Resources 装载 XML drawable —— 类型面等价；像素绘制归
    // 桥接，本层不消费）。类名按 androidx 混淆/非混淆两形探测（单一实现仍为
    // 该库自身类，非 VM 伪造）。
    bool xml = type == 0x03 && str.size() >= 4 &&
               str.compare(str.size() - 4, 4, ".xml") == 0;
    if (!xml) {
      if (type == 0x03) {
        Value raster{};
        if (CreateBitmapDrawableFromResource(state, self, apk,
                                             static_cast<uint32_t>(args[0].i), &raster)) {
          return raster;
        }
        static std::atomic<int> s_raster_miss_logs{0};
        if (s_raster_miss_logs.fetch_add(1) < 30) {
          __android_log_print(ANDROID_LOG_WARN, "NestVmRes",
                              "getDrawable raster miss id=0x%x path=%s",
                              static_cast<uint32_t>(args[0].i), str.c_str());
        }
      }
      return r;
    }
    Value shape = TryLoadShapeDrawable(state, apk, static_cast<uint32_t>(args[0].i));
    if (shape.ref != nullptr) return shape;
    Value layer = TryLoadLayerDrawable(state, self, apk,
                                       static_cast<uint32_t>(args[0].i), 0);
    if (layer.ref != nullptr) return layer;
    Value vector = TryLoadVectorDrawableIntrinsic(state, apk, static_cast<uint32_t>(args[0].i));
    if (vector.ref != nullptr) return vector;
    for (const char* desc : {"Landroidx/vectordrawable/graphics/drawable/VectorDrawableCompat;",
                             "Landroidx/vectordrawable/a/a/i;"}) {
      VClass* vd = state.linker->FindClass(desc);
      if (vd == nullptr) continue;
      if (!CheckClassDefinition(state, vd) || !state.linker->InitializeClass(vd, &state)) {
        state.ClearException();
        continue;
      }
      // mutate() 不得复制 state（否则 drawable→resId 侧表在克隆后失效）。
      for (auto& m : vd->virtual_methods) {
        if (m.name == "mutate" && m.param_types.empty()) {
          m.SetNativeFn(ToIntrinsicSlot(VectorDrawableMutateSelf));
        }
      }
      VObject* obj = state.linker->AllocObject(vd);
      if (obj == nullptr) continue;
      bool ctor_ok = false;
      for (auto& m : vd->direct_methods) {
        if (m.name != "<init>" || !m.param_types.empty()) continue;  // 无参构造
        Value cargs[1] = {};
        cargs[0].ref = obj;
        Value ret{};
        ctor_ok = InvokeMethod(state, &m, cargs, 1, &ret);
        if (!ctor_ok) state.ClearException();
        break;
      }
      if (ctor_ok) {
        r.ref = reinterpret_cast<ObjHeader*>(obj);
        // 占位 drawable 本身没有 XML 内容；登记 resId 供桥接快照转交宿主
        // 用 guest APK 真实资源表装载（图标等 XML drawable 出画通路）。
        // 连状态对象一起登记：调用方常 getConstantState().newDrawable() 克隆。
        RegisterGuestDrawableResource(state, obj, static_cast<uint32_t>(args[0].i), true);
        return r;
      }
    }
    return r;
  }
  VClass* cd_cls = state.linker->FindClass("Landroid/graphics/drawable/ColorDrawable;");
  if (cd_cls == nullptr || !CheckClassDefinition(state, cd_cls) ||
      !state.linker->InitializeClass(cd_cls, &state)) {
    state.ClearException();
    return r;
  }
  VObject* cd = state.linker->AllocObject(cd_cls);
  if (cd == nullptr) return r;
  for (auto& m : cd_cls->direct_methods) {
    if (m.name != "<init>" || m.param_types.size() != 1 || m.param_types[0] != "I") continue;
    Value cargs[2] = {};
    cargs[0].ref = cd;
    cargs[1].i = static_cast<int32_t>(data);
    Value ret{};
    if (InvokeMethod(state, &m, cargs, 2, &ret)) {
      r.ref = reinterpret_cast<ObjHeader*>(cd);
      RegisterGuestDrawableResource(state, cd, static_cast<uint32_t>(args[0].i), false);
    }
    break;
  }
  return r;
}

// Resources.newTheme()：AOSP 新建空主题（绑定本 Resources；ContextThemeWrapper
// 包装链消费——随后 setTo/applyStyle 注入主题资源）。
Value ResNewTheme(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.ref = reinterpret_cast<ObjHeader*>(MakeThemeFor(state, self, 0));
  if (r.ref == nullptr) *ok = false;
  return r;
}

Value ResGetResourcesSelf(VMState& state, VObject* self, const Value* args, size_t n,
                          bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.ref = GetRefField(self, 0);
  return r;
}

// 资源 color 解析（arsc 终值：color/int 位型）；失败 = NotFound 语义。
namespace {
bool ResolveColorRes(const std::string& apk_path, uint32_t res_id, int32_t* out,
                     std::string* err) {
  // 未解析/缺省值（0）：按透明色处理，避免主题属性缺失时 crash UI 线程。
  if (res_id == 0) {
    if (out != nullptr) *out = 0;
    return true;
  }
  const ResourceSeam* seam = GetResourceSeam();
  if (seam == nullptr || seam->lookup_value == nullptr) return false;
  uint8_t t = 0;
  uint32_t d = 0;
  std::string s;
  if (!seam->lookup_value(apk_path, res_id, &t, &d, &s, err)) return false;
  switch (t) {
    case 0x1c:
    case 0x1d:
    case 0x1e:
    case 0x1f:
    case 0x10:
    case 0x11:
      *out = static_cast<int32_t>(d);
      return true;
    default:
      return false;
  }
}
}  // namespace

// Context.getColor(int resId)：AOSP ContextImpl.getColor -> Resources.getColor。
Value CtxGetColor(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  Value r{};
  if (n < 1) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "getColor: missing id");
    *ok = false;
    return r;
  }
  VObject* res = CtxResourcesSnapshot();
  std::string apk;
  if (res != nullptr) {
    VField* f = FindInstanceField(res->klass, "mApkPath");
    ObjHeader* s = f != nullptr ? GetRefField(res, f->offset) : nullptr;
    if (s != nullptr) apk = static_cast<VString*>(s)->ToModifiedUtf8();
  }
  int32_t color = 0;
  std::string err;
  if (!ResolveColorRes(apk, static_cast<uint32_t>(args[0].i), &color, &err)) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmDiag",
                        "ResGetColor FAIL apk=%s res=0x%08x err=%s",
                        apk.c_str(), (unsigned)args[0].i, err.c_str());
    state.ThrowNew("Landroid/content/res/Resources$NotFoundException;", "getColor: " + err);
    *ok = false;
    return r;
  }
  r.i = color;
  return r;
}

// Resources.getColor(int)：资源表单例自身 mApkPath 解析（AppCompat 消费面）。
Value ResGetColor(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Value r{};
  if (n < 1) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "getColor: missing id");
    *ok = false;
    return r;
  }
  std::string apk;
  if (self != nullptr) {
    VField* f = FindInstanceField(self->klass, "mApkPath");
    ObjHeader* s = f != nullptr ? GetRefField(self, f->offset) : nullptr;
    if (s != nullptr) apk = static_cast<VString*>(s)->ToModifiedUtf8();
  }
  int32_t color = 0;
  std::string err;
  if (!ResolveColorRes(apk, static_cast<uint32_t>(args[0].i), &color, &err)) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmDiag",
                        "Res.getColor FAIL apk=%s res=0x%08x err=%s",
                        apk.c_str(), (unsigned)args[0].i, err.c_str());
    state.ThrowNew("Landroid/content/res/Resources$NotFoundException;", "getColor: " + err);
    *ok = false;
    return r;
  }
  r.i = color;
  return r;
}

Value CtxGetString(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  (void)n;
  VObject* res = CtxResolveResources(state, ok);
  if (res == nullptr) return Value{};
  Value r{};
  if (!CallVirtual(state, res, "getString", {"I"}, "Ljava/lang/String;", args, 1, &r)) {
    *ok = false;
  }
  return r;
}

Value CtxGetText(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  (void)n;
  VObject* res = CtxResolveResources(state, ok);
  if (res == nullptr) return Value{};
  Value r{};
  if (!CallVirtual(state, res, "getString", {"I"}, "Ljava/lang/String;", args, 1, &r)) {
    *ok = false;
  }
  return r;
}

Value CtxGetStringArray(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  (void)n;
  VObject* res = CtxResolveResources(state, ok);
  if (res == nullptr) return Value{};
  Value r{};
  if (!CallVirtual(state, res, "getStringArray", {"I"}, "[Ljava/lang/String;", args, 1, &r)) {
    *ok = false;
  }
  return r;
}

Value CtxGetTextArray(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  (void)n;
  VObject* res = CtxResolveResources(state, ok);
  if (res == nullptr) return Value{};
  Value r{};
  if (!CallVirtual(state, res, "getStringArray", {"I"}, "[Ljava/lang/String;", args, 1, &r)) {
    *ok = false;
  }
  return r;
}

// 会话收尾：资源/资产/提供者/可绘制侧表均缓存了当前 Heap 的原始 VObject*；
// 下一次打开 app 时 Heap 与 linker 都是新对象（栈地址还可能复用），必须全部清掉。
void ResetFrameworkResourcesSessionCaches() {
  {
    std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
    g_context_resources = nullptr;
    g_context_assets = nullptr;
    g_resources_by_apk.clear();
    g_provider_registry.clear();
  }
  {
    std::lock_guard<std::mutex> lock(g_drawable_res_mu);
    g_drawable_res.clear();
    g_drawable_res_epoch.fetch_add(1, std::memory_order_release);
  }
}


}  // namespace nestvm::runtime
