// Content providers/resolvers, Context storage, files and preferences.

#include "runtime_lib/diag_log.h"
#include "framework/intrinsics/framework_app_common.h"
#include "classpath/loader_registry.h"
#include "core/virtual_invoke.h"
#include "common/text_utf.h"
#include <chrono>
#include <cstdio>
#include <android/log.h>

// 【GMP 多 Carrier】本文件内的会话上下文全局量（PackageManager/ApplicationInfo
// 单例、数据根、外部存储根）已由 thread_local 改为进程级共享：假定同一进程
// 同一时刻只有一个活跃 VM 会话（AppProcessManager 只有单个 active_id_），各
// Carrier 线程读到同一份会话态。读写由 g_ctx_state_mutex 保护（声明见
// framework/intrinsics/framework_api/misc.h）；锁内不调用会回调 VM 的函数。

namespace nestvm::runtime {
using namespace object_access;

// =====================================================================
// ContentResolver CRUD 路由（§31.7 B 档：内建只留钩子；authority →
// provider 实例分发 = AOSP ActivityThread.mProviderMap 等价）。
// 实例注册面：ContentProvider.attachInfo 落点（ProviderInfo.authority
// 分号多值逐键注册，GC 钉住 = ContentService 自身即根等价）。
// 未注册 authority：AOSP ContentResolver 家族口径 IllegalArgumentException
// "Unknown URI <uri>"（acquireProvider 无主抛面）。
// =====================================================================

namespace {
void RegisterProviderInstance(VMState& state, const std::string& authorities, VObject* provider) {
  if (provider == nullptr) return;
  size_t start = 0;
  while (start <= authorities.size()) {
    size_t semi = authorities.find(';', start);
    std::string one =
        authorities.substr(start, semi == std::string::npos ? std::string::npos : semi - start);
    if (!one.empty()) state.guest.services.provider_instances[one] = provider;
    if (semi == std::string::npos) break;
    start = semi + 1;
  }
  if (state.heap != nullptr) state.heap->Pin(provider);
}

// authority 键（MUTF-8；注册/查找同口径——ProviderInfo.authority 经
// VString::ToModifiedUtf8 注册）。
std::string UriAuthKey(const UriParts& p) {
  return p.has_authority ? U16ToMutf8(p.authority_raw) : std::string();
}

// authority（MUTF-8）解析 provider 实例；未注册抛 IAE（AOSP ContentResolver
// 家族口径："Unknown URI <uri>"）。
VObject* ResolveProviderInstance(VMState& state, const std::string& display,
                                 const std::string& auth_utf8, bool* ok) {
  auto it = state.guest.services.provider_instances.find(auth_utf8);
  if (it != state.guest.services.provider_instances.end()) return it->second;
  NESTVM_VERBOSE_LOGI("NestVmCR", "provider miss auth=%s uri=%s", auth_utf8.c_str(),
                      display.c_str());
  state.ThrowNew("Ljava/lang/IllegalArgumentException;", "Unknown URI " + display);
  *ok = false;
  return nullptr;
}

// CRUD 入口公共前置：uri 权威键 + 实例解析（失败挂异常，*ok=false）。
VObject* ResolveForUri(VMState& state, const Value* args, size_t n, bool* ok) {
  if (n < 1 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "uri");
    *ok = false;
    return nullptr;
  }
  VObject* uri = reinterpret_cast<VObject*>(const_cast<ObjHeader*>(args[0].ref));
  UriParts p;
  ParseUriString(UriSelfString(uri), &p);
  return ResolveProviderInstance(state, U16ToMutf8(UriSelfString(uri)), UriAuthKey(p), ok);
}

// ContentResolver.query(Uri,String[],String,String[],String) -> provider.query 同形
}  // namespace
// Public wrappers for lifecycle install: register provider instance + process.
void RegisterContentProviderAuthorities(VMState& state,
                                        const std::string& authorities,
                                        VObject* provider) {
  RegisterProviderInstance(state, authorities, provider);
}

void RegisterContentProviderProcessName(VMState& state,
                                        const std::string& authorities,
                                        const std::string& process_name) {
  if (authorities.empty() || process_name.empty()) return;
  size_t start = 0;
  while (start <= authorities.size()) {
    size_t semi = authorities.find(';', start);
    std::string one = authorities.substr(
        start, semi == std::string::npos ? std::string::npos : semi - start);
    if (!one.empty()) state.guest.services.provider_processes[one] = process_name;
    if (semi == std::string::npos) break;
    start = semi + 1;
  }
}

// ---- android.net.Uri$Builder（内建内嵌类；语义-lite 字段态装配）----
// 五槽字符串态（mScheme/mAuthority/mPath/mQuery/mFragment）；build/toString =
// AOSP 拼装口径（scheme://authority/path?query#fragment）。

Value UBInit(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  if (self->klass->object_size > sizeof(ObjHeader)) {
    std::memset(self->field_data(), 0, self->klass->object_size - sizeof(ObjHeader));
  }
  return Value{};
}

Value UBSetPart(VMState& state, VObject* self, const Value* args, size_t n, bool* ok,
                const char* field) {
  (void)state;
  *ok = true;
  VField* f = FindInstanceField(self->klass, field);
  if (f != nullptr && n >= 1) SetRefField(self, f->offset, args[0].ref);
  return Value{};
}

Value UBScheme(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  return UBSetPart(state, self, args, n, ok, "mScheme");
}
Value UBAuthority(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  return UBSetPart(state, self, args, n, ok, "mAuthority");
}
Value UBEncodedAuthority(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  return UBSetPart(state, self, args, n, ok, "mAuthority");
}
Value UBPath(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  return UBSetPart(state, self, args, n, ok, "mPath");
}
Value UBEncodedPath(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  return UBSetPart(state, self, args, n, ok, "mPath");
}
Value UBQuery(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  return UBSetPart(state, self, args, n, ok, "mQuery");
}
Value UBEncodedQuery(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  return UBSetPart(state, self, args, n, ok, "mQuery");
}
Value UBFragment(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  return UBSetPart(state, self, args, n, ok, "mFragment");
}
Value UBEncodedFragment(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  return UBSetPart(state, self, args, n, ok, "mFragment");
}
Value UBClearQuery(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  VField* f = FindInstanceField(self->klass, "mQuery");
  if (f != nullptr) SetRefField(self, f->offset, nullptr);
  return Value{};
}

Value UBAppendPath(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  if (n >= 1 && args[0].ref != nullptr) {
    VField* f = FindInstanceField(self->klass, "mPath");
    if (f != nullptr) {
      ObjHeader* cur = GetRefField(self, f->offset);
      std::string path = cur != nullptr ? static_cast<VString*>(cur)->ToModifiedUtf8() : "";
      path += "/" + static_cast<VString*>(args[0].ref)->ToModifiedUtf8();
      VString* s = state.linker->AllocString(std::u16string(path.begin(), path.end()));
      SetRefField(self, f->offset, reinterpret_cast<ObjHeader*>(s));
    }
  }
  return Value{};
}

Value UBAppendQueryParameter(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok) {
  (void)state;
  *ok = true;
  if (n >= 2 && args[0].ref != nullptr && args[1].ref != nullptr) {
    VField* f = FindInstanceField(self->klass, "mQuery");
    if (f != nullptr) {
      ObjHeader* cur = GetRefField(self, f->offset);
      std::string q = cur != nullptr ? static_cast<VString*>(cur)->ToModifiedUtf8() : "";
      if (!q.empty()) q += "&";
      q += static_cast<VString*>(args[0].ref)->ToModifiedUtf8();
      q += "=";
      q += static_cast<VString*>(args[1].ref)->ToModifiedUtf8();
      VString* s = state.linker->AllocString(std::u16string(q.begin(), q.end()));
      SetRefField(self, f->offset, reinterpret_cast<ObjHeader*>(s));
    }
  }
  return Value{};
}

std::string UBAssemble(VObject* self) {
  auto get = [&](const char* name) {
    VField* f = FindInstanceField(self->klass, name);
    ObjHeader* v = f != nullptr ? GetRefField(self, f->offset) : nullptr;
    return v != nullptr ? static_cast<VString*>(v)->ToModifiedUtf8() : std::string();
  };
  std::string scheme = get("mScheme");
  std::string auth = get("mAuthority");
  std::string path = get("mPath");
  std::string query = get("mQuery");
  std::string frag = get("mFragment");
  std::string out;
  if (!scheme.empty()) out += scheme + ":";
  if (!auth.empty()) out += "//" + auth;
  out += path;
  if (!query.empty()) out += "?" + query;
  if (!frag.empty()) out += "#" + frag;
  return out;
}

Value UBToString(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  std::string s = UBAssemble(self);
  r.ref = reinterpret_cast<ObjHeader*>(
      state.linker->AllocString(std::u16string(s.begin(), s.end())));
  return r;
}

Value UBBuild(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VClass* uri_cls = state.linker->FindClass("Landroid/net/Uri;");
  if (uri_cls == nullptr) {
    *ok = false;
    return r;
  }
  VObject* uri = state.linker->AllocObject(uri_cls);
  if (uri == nullptr) {
    *ok = false;
    return r;
  }
  std::string s = UBAssemble(self);
  VField* f = FindInstanceField(uri_cls, "mUriString");
  if (f != nullptr) {
    SetRefField(uri, f->offset, reinterpret_cast<ObjHeader*>(
        state.linker->AllocString(std::u16string(s.begin(), s.end()))));
  }
  r.ref = uri;
  return r;
}

// Uri.buildUpon()：mUriString 解析 -> Builder 字段（scheme://auth/path?q#f；
// opaque = scheme:ssp 落 scheme/path 两槽）。
Value UriBuildUpon(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VClass* bk = state.linker->FindClass("Landroid/net/Uri$Builder;");
  if (bk == nullptr) {
    *ok = false;
    return r;
  }
  VObject* b = state.linker->AllocObject(bk);
  if (b == nullptr) {
    *ok = false;
    return r;
  }
  std::string uri;
  if (VField* f = FindInstanceField(self->klass, "mUriString")) {
    ObjHeader* s = GetRefField(self, f->offset);
    if (s != nullptr) uri = static_cast<VString*>(s)->ToModifiedUtf8();
  }
  auto setf = [&](const char* name, const std::string& v) {
    if (v.empty()) return;
    if (VField* f = FindInstanceField(b->klass, name)) {
      SetRefField(b, f->offset,
                  reinterpret_cast<ObjHeader*>(state.linker->AllocString(
                      std::u16string(v.begin(), v.end()))));
    }
  };
  std::string rest = uri;
  size_t hash = rest.find('#');
  if (hash != std::string::npos) {
    setf("mFragment", rest.substr(hash + 1));
    rest = rest.substr(0, hash);
  }
  size_t q = rest.find('?');
  if (q != std::string::npos) {
    setf("mQuery", rest.substr(q + 1));
    rest = rest.substr(0, q);
  }
  size_t colon = rest.find(':');
  if (colon != std::string::npos) {
    setf("mScheme", rest.substr(0, colon));
    std::string ssp = rest.substr(colon + 1);
    if (ssp.rfind("//", 0) == 0) {
      size_t slash = ssp.find('/', 2);
      setf("mAuthority", ssp.substr(2, slash == std::string::npos ? std::string::npos
                                                                  : slash - 2));
      if (slash != std::string::npos) setf("mPath", ssp.substr(slash));
    } else {
      setf("mPath", ssp);
    }
  } else if (!rest.empty()) {
    setf("mPath", rest);
  }
  r.ref = reinterpret_cast<ObjHeader*>(b);
  return r;
}

Value UBBuildUpon(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  // Builder 为内建类：直接 Alloc + 槽拷贝
  VClass* bk = state.linker->FindClass("Landroid/net/Uri$Builder;");
  if (bk == nullptr) {
    *ok = false;
    return r;
  }
  VObject* nb = state.linker->AllocObject(bk);
  if (nb == nullptr) {
    *ok = false;
    return r;
  }
  static const char* kFields[5] = {"mScheme", "mAuthority", "mPath", "mQuery", "mFragment"};
  for (const char* name : kFields) {
    VField* f = FindInstanceField(self->klass, name);
    VField* nf = FindInstanceField(nb->klass, name);
    if (f != nullptr && nf != nullptr) {
      SetRefField(nb, nf->offset, GetRefField(self, f->offset));
    }
  }
  r.ref = nb;
  return r;
}

Value CRQuery(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  Value r{};
  // 未知 authority 的"探测型"查询（华为 referrer/厂商渠道等）返回 null 游标，
  // 不抛 IllegalArgumentException：AOSP 抛面会打断加固 app 的设备信息/账户
  // 初始化链（实测 CloudID -> 华为 referrer 探测在非华为设备上异常上抛，
  // guest 账户请求中止，currentAccount 恒 null）。null = "无数据"。
  bool resolved_ok = true;
  VObject* provider = ResolveForUri(state, args, n, &resolved_ok);
  if (provider == nullptr) {
    if (state.HasPendingException()) state.ClearException();
    *ok = true;
    return r;
  }
  if (!CallVirtual(state, provider, "query",
                   {"Landroid/net/Uri;", "[Ljava/lang/String;", "Ljava/lang/String;",
                    "[Ljava/lang/String;", "Ljava/lang/String;"},
                   "Landroid/database/Cursor;", args, 5, &r)) {
    *ok = false;
  }
  if (n >= 1 && args[0].ref != nullptr) {
    auto uri = UriSelfString(reinterpret_cast<VObject*>(
        const_cast<ObjHeader*>(args[0].ref)));
    NESTVM_VERBOSE_LOGI("NestVmCR", "query uri=%s provider=%s ok=%d out=%p",
                        U16ToMutf8(uri).c_str(), provider->klass->descriptor.c_str(),
                        (int)*ok, (void*)r.ref);
    std::string uri8 = U16ToMutf8(uri);
    if (*ok && r.ref != nullptr &&
        uri8.find("treasurepreferences") != std::string::npos &&
        uri8.find("appground.storage/1/get") != std::string::npos) {
      Value idx{};
      idx.i = 0;
      Value cnt{};
      int res = -999;
      if (CallVirtual(state, reinterpret_cast<VObject*>(r.ref), "getInt", {"I"}, "I",
                      &idx, 1, &cnt)) {
        res = (int)cnt.i;
      }
      NESTVM_VERBOSE_LOGI("NestVmCR", "  cursor cls=%s getInt(0)=%d",
                          reinterpret_cast<VObject*>(r.ref)->klass->descriptor.c_str(), res);
    }
  }
  return r;
}

// 6 号 query 形（+CancellationSignal）：路由至 provider 经典 5 号形（AOSP
// ContentProvider 基类委派同构；信号面后置）。
Value CRQuerySignal(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  if (n < 5) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "query arity");
    *ok = false;
    return Value{};
  }
  return CRQuery(state, self, args, 5, ok);
}

// Bundle queryArgs 形（API 26+）：路由至经典 5 号形（selection 面按 null；
// queryArgs 键面后置）。
Value CRQueryBundle(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  Value classic[5] = {};
  if (n >= 1) classic[0] = args[0];
  if (n >= 2) classic[1] = args[1];
  return CRQuery(state, self, classic, 5, ok);
}

Value CRInsert(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  Value r{};
  VObject* provider = ResolveForUri(state, args, n, ok);
  if (provider == nullptr) {
    // AOSP ContentResolver.insert：无 provider 时返回 null（不抛异常）。
    if (state.HasPendingException()) state.ClearException();
    *ok = true;
    return r;
  }
  if (!*ok) return r;
  Value call[2] = {};
  if (n >= 1) call[0] = args[0];
  if (n >= 2) call[1] = args[1];
  if (!CallVirtual(state, provider, "insert",
                   {"Landroid/net/Uri;", "Landroid/content/ContentValues;"}, "Landroid/net/Uri;",
                   call, 2, &r)) {
    *ok = false;
  }
  return r;
}

// insert(Uri, ContentValues, Bundle)：extras 面后置，路由经典 2 号形。
Value CRInsertExtras(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  return CRInsert(state, self, args, n >= 2 ? 2 : n, ok);
}

Value CRUpdate(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  Value r{};
  r.i = 0;
  VObject* provider = ResolveForUri(state, args, n, ok);
  if (provider == nullptr) {
    // AOSP ContentResolver.update：无 provider 时返回 0。
    if (state.HasPendingException()) state.ClearException();
    *ok = true;
    return r;
  }
  if (!*ok) return r;
  Value call[4] = {};
  if (n >= 1) call[0] = args[0];
  if (n >= 2) call[1] = args[1];
  if (n >= 3) call[2] = args[2];
  if (n >= 4) call[3] = args[3];
  if (!CallVirtual(state, provider, "update",
                   {"Landroid/net/Uri;", "Landroid/content/ContentValues;", "Ljava/lang/String;",
                    "[Ljava/lang/String;"},
                   "I", call, 4, &r)) {
    *ok = false;
  }
  if (n >= 1 && args[0].ref != nullptr) {
    auto uri = UriSelfString(reinterpret_cast<VObject*>(
        const_cast<ObjHeader*>(args[0].ref)));
    NESTVM_VERBOSE_LOGI("NestVmCR", "update uri=%s provider=%s ok=%d ret=%d",
                        U16ToMutf8(uri).c_str(), provider->klass->descriptor.c_str(),
                        (int)*ok, r.i);
    std::string uri8 = U16ToMutf8(uri);
    if (*ok && args[1].ref != nullptr &&
        uri8.find("appground.storage/1/update") != std::string::npos) {
      Value sv{};
      std::string cv8 = "<null>";
      if (CallVirtual(state, reinterpret_cast<VObject*>(args[1].ref), "toString", {},
                      "Ljava/lang/String;", nullptr, 0, &sv) && sv.ref != nullptr) {
        auto* u = reinterpret_cast<VString*>(sv.ref);
        cv8 = u->ToModifiedUtf8();
      }
      NESTVM_VERBOSE_LOGI("NestVmCR", "  values=%s", cv8.c_str());
    }
  }
  return r;
}

// update(Uri, ContentValues, Bundle)：路由经典 4 号形（selection 面按 null）。
Value CRUpdateExtras(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  Value classic[4] = {};
  if (n >= 1) classic[0] = args[0];
  if (n >= 2) classic[1] = args[1];
  return CRUpdate(state, self, classic, 4, ok);
}

Value CRDelete(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  Value r{};
  r.i = 0;
  VObject* provider = ResolveForUri(state, args, n, ok);
  if (provider == nullptr) {
    // AOSP ContentResolver.delete：无 provider 时返回 0。
    if (state.HasPendingException()) state.ClearException();
    *ok = true;
    return r;
  }
  if (!*ok) return r;
  Value call[3] = {};
  if (n >= 1) call[0] = args[0];
  if (n >= 2) call[1] = args[1];
  if (n >= 3) call[2] = args[2];
  if (!CallVirtual(state, provider, "delete",
                   {"Landroid/net/Uri;", "Ljava/lang/String;", "[Ljava/lang/String;"}, "I", call, 3,
                   &r)) {
    *ok = false;
  }
  return r;
}

// delete(Uri, Bundle)：路由经典 3 号形（selection 面按 null）。
Value CRDeleteExtras(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  Value classic[3] = {};
  if (n >= 1) classic[0] = args[0];
  return CRDelete(state, self, classic, 3, ok);
}

Value CRGetType(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  Value r{};
  VObject* provider = ResolveForUri(state, args, n, ok);
  if (provider == nullptr) {
    // AOSP ContentResolver.getType：无 provider 时返回 null。
    if (state.HasPendingException()) state.ClearException();
    *ok = true;
    return r;
  }
  if (!*ok) return r;
  if (!CallVirtual(state, provider, "getType", {"Landroid/net/Uri;"}, "Ljava/lang/String;", args, 1,
                   &r)) {
    *ok = false;
  }
  return r;
}

// bulkInsert：AOSP Transport.bulkInsert 同构——逐条 insert 计成功数。
Value CRBulkInsert(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Value r{};
  if (n < 2 || args[0].ref == nullptr || args[1].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "uri or values");
    *ok = false;
    return r;
  }
  VArray* arr = reinterpret_cast<VArray*>(const_cast<ObjHeader*>(args[1].ref));
  int32_t count = 0;
  for (int32_t i = 0; i < arr->length; i++) {
    Value one[2] = {};
    one[0] = args[0];
    one[1].ref = GetArrRef(arr, i);
    Value out = CRInsert(state, self, one, 2, ok);
    if (!*ok) return Value{};
    if (out.ref != nullptr) count++;
  }
  r.i = count;
  return r;
}

// call(Uri, method, arg, extras)：provider.call(method, arg, extras) 路由。
struct ProviderProcessScope {
  VMState& state;
  bool active = false;
  std::string authority;
  std::string saved_name;
  int32_t saved_pid = 0;
  uint32_t saved_ctx_pid = 0;
  uint32_t saved_ctx_uid = 0;
  std::string saved_override;
  int32_t saved_binder_pid = 0;
  int32_t saved_binder_uid = 0;
  ProviderProcessScope(VMState& s, const std::string& auth)
      : state(s), authority(auth) {
    auto it = state.guest.services.provider_processes.find(auth);
    if (it == state.guest.services.provider_processes.end() || it->second.empty()) return;
    const std::string& proc = it->second;
    const std::string pkg = GetContextPackageName();
    if (!pkg.empty() && proc == pkg) return;
    active = true;
    saved_name = state.guest.services.current_process_name;
    saved_pid = state.guest.services.vm_process_id;
    saved_ctx_pid = GetContextProcessPid();
    saved_ctx_uid = GetContextProcessUid();
    saved_override = GetContextProcessNameOverride();
    saved_binder_pid = state.guest.services.binder_calling_pid_override;
    saved_binder_uid = state.guest.services.binder_calling_uid_override;
    int32_t main_pid = saved_pid != 0 ? saved_pid
                                     : (saved_ctx_pid != 0
                                            ? static_cast<int32_t>(saved_ctx_pid)
                                            : static_cast<int32_t>(::getpid()));
    uint32_t uid = saved_ctx_uid != 0
                       ? saved_ctx_uid
                       : static_cast<uint32_t>(state.guest.services.vm_uid);
    int32_t worker_pid = main_pid + 1;
    state.guest.services.binder_calling_pid_override = main_pid;
    state.guest.services.binder_calling_uid_override = static_cast<int32_t>(uid);
    state.guest.services.current_process_name = proc;
    state.guest.services.vm_process_id = worker_pid;
    SetContextProcessIdentity(static_cast<uint32_t>(worker_pid), uid);
    SetContextProcessNameOverride(proc);
  }
  ~ProviderProcessScope() {
    if (!active) return;
    state.guest.services.current_process_name = saved_name;
    state.guest.services.vm_process_id = saved_pid;
    SetContextProcessIdentity(saved_ctx_pid, saved_ctx_uid);
    SetContextProcessNameOverride(saved_override);
    state.guest.services.binder_calling_pid_override = saved_binder_pid;
    state.guest.services.binder_calling_uid_override = saved_binder_uid;
  }
};

std::string AuthorityFromUri(VMState& state, const Value* args, size_t n) {
  if (n < 1 || args[0].ref == nullptr) return {};
  VObject* uri = reinterpret_cast<VObject*>(const_cast<ObjHeader*>(args[0].ref));
  UriParts p;
  ParseUriString(UriSelfString(uri), &p);
  return UriAuthKey(p);
}

Value CRCallUri(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  Value r{};
  VObject* provider = ResolveForUri(state, args, n, ok);
  if (provider == nullptr) {
    // AOSP ContentResolver.call(Uri,...)：无 provider 时记录警告并返回 null，
    // 不向调用方抛 IllegalArgumentException（厂商桌面角标等探测会走此路）。
    if (state.HasPendingException()) state.ClearException();
    *ok = true;
    return r;
  }
  if (!*ok) return r;
  ProviderProcessScope process_scope(state, AuthorityFromUri(state, args, n));
  Value call[3] = {};
  if (n >= 2) call[0] = args[1];
  if (n >= 3) call[1] = args[2];
  if (n >= 4) call[2] = args[3];
  if (!CallVirtual(state, provider, "call",
                   {"Ljava/lang/String;", "Ljava/lang/String;", "Landroid/os/Bundle;"},
                   "Landroid/os/Bundle;", call, 3, &r)) {
    *ok = false;
  }
  return r;
}

// call(authority, method, arg, extras)：authority 字符串直接解析路由。
Value CRCallAuth(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  Value r{};
  if (n < 1 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "authority");
    *ok = false;
    return r;
  }
  std::string auth = Mutf8Arg(args[0]);
  VObject* provider = ResolveProviderInstance(state, auth, auth, ok);
  if (provider == nullptr) {
    // AOSP ContentResolver.call(String authority,...)：无 provider 返回 null。
    if (state.HasPendingException()) state.ClearException();
    *ok = true;
    return r;
  }
  if (!*ok) return r;
  ProviderProcessScope process_scope(state, auth);
  Value call[3] = {};
  if (n >= 2) call[0] = args[1];
  if (n >= 3) call[1] = args[2];
  if (n >= 4) call[2] = args[3];
  if (!CallVirtual(state, provider, "call",
                   {"Ljava/lang/String;", "Ljava/lang/String;", "Landroid/os/Bundle;"},
                   "Landroid/os/Bundle;", call, 3, &r)) {
    *ok = false;
  }
  return r;
}

// ---- ContentProvider 基类 overload 委派（AOSP 具体形同构）：全形归一经典形 ----

Value CPSelfQuerySignal(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  Value call[5] = {};
  for (size_t i = 0; i < 5 && i < n; i++) call[i] = args[i];
  Value r{};
  if (!CallVirtual(state, self, "query",
                   {"Landroid/net/Uri;", "[Ljava/lang/String;", "Ljava/lang/String;",
                    "[Ljava/lang/String;", "Ljava/lang/String;"},
                   "Landroid/database/Cursor;", call, 5, &r)) {
    *ok = false;
    return r;
  }
  *ok = true;
  return r;
}

Value CPSelfQueryBundle(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  Value call[5] = {};
  if (n >= 1) call[0] = args[0];
  if (n >= 2) call[1] = args[1];
  Value r{};
  if (!CallVirtual(state, self, "query",
                   {"Landroid/net/Uri;", "[Ljava/lang/String;", "Ljava/lang/String;",
                    "[Ljava/lang/String;", "Ljava/lang/String;"},
                   "Landroid/database/Cursor;", call, 5, &r)) {
    *ok = false;
    return r;
  }
  *ok = true;
  return r;
}

Value CPSelfInsertExtras(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  Value call[2] = {};
  if (n >= 1) call[0] = args[0];
  if (n >= 2) call[1] = args[1];
  Value r{};
  if (!CallVirtual(state, self, "insert",
                   {"Landroid/net/Uri;", "Landroid/content/ContentValues;"}, "Landroid/net/Uri;",
                   call, 2, &r)) {
    *ok = false;
    return r;
  }
  *ok = true;
  return r;
}

Value CPSelfUpdateExtras(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  Value call[4] = {};
  if (n >= 1) call[0] = args[0];
  if (n >= 2) call[1] = args[1];
  Value r{};
  if (!CallVirtual(state, self, "update",
                   {"Landroid/net/Uri;", "Landroid/content/ContentValues;", "Ljava/lang/String;",
                    "[Ljava/lang/String;"},
                   "I", call, 4, &r)) {
    *ok = false;
    return r;
  }
  *ok = true;
  return r;
}

Value CPSelfDeleteExtras(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  Value call[3] = {};
  if (n >= 1) call[0] = args[0];
  Value r{};
  if (!CallVirtual(state, self, "delete",
                   {"Landroid/net/Uri;", "Ljava/lang/String;", "[Ljava/lang/String;"}, "I", call, 3,
                   &r)) {
    *ok = false;
    return r;
  }
  *ok = true;
  return r;
}

Value CPSelfCall4(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  Value call[3] = {};
  if (n >= 2) call[0] = args[1];
  if (n >= 3) call[1] = args[2];
  if (n >= 4) call[2] = args[3];
  Value r{};
  if (!CallVirtual(state, self, "call",
                   {"Ljava/lang/String;", "Ljava/lang/String;", "Landroid/os/Bundle;"},
                   "Landroid/os/Bundle;", call, 3, &r)) {
    *ok = false;
    return r;
  }
  *ok = true;
  return r;
}

// ContentResolver 单例（AOSP ContextImpl.mResolver 每 Context 单例；VM 单
// 服务桥口径——同 PM/PackageManager 单例语义）。
Value CtxGetContentResolver(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  if (state.guest.services.content_resolver == nullptr) {
    VClass* k = state.linker->FindClass("Landroid/content/ContentResolver;");
    VObject* cr = k != nullptr ? state.linker->AllocObject(k) : nullptr;
    if (cr == nullptr) {
      state.ThrowNew("Ljava/lang/IllegalStateException;", "ContentResolver unavailable");
      *ok = false;
      return r;
    }
    state.guest.services.content_resolver = cr;
    if (state.heap != nullptr) state.heap->Pin(cr);
  }
  r.ref = state.guest.services.content_resolver;
  return r;
}

// ---- android.content.ContentProvider ----

Value CPAttachInfo(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  if (n >= 1) {
    VField* f = FindInstanceField(self->klass, "mContext");
    if (f != nullptr) SetRefField(self, f->offset, args[0].ref);
  }
  // AOSP ActivityThread.installProvider：实例入 provider map（authority 键，
  // 分号多值逐键）——ContentResolver CRUD 路由的分发源。
  if (n >= 2 && args[1].ref != nullptr) {
    VObject* info = reinterpret_cast<VObject*>(const_cast<ObjHeader*>(args[1].ref));
    VField* auth_f = FindInstanceField(info->klass, "authority");
    if (auth_f != nullptr) {
      ObjHeader* s = GetRefField(info, auth_f->offset);
      if (s != nullptr) {
        RegisterProviderInstance(state, static_cast<VString*>(s)->ToModifiedUtf8(), self);
      }
    }
  }
  return Value{};
}

// AOSP ContentProvider.getContext()（final：返回 attachInfo 挂载的 mContext）
Value CPGetContext(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  if (self != nullptr) {
    VField* f = FindInstanceField(self->klass, "mContext");
    if (f != nullptr) r.ref = GetRefField(self, f->offset);
  }
  return r;
}

// =====================================================================
// M4.3 android.os 消息循环子系统（docs 04 章 14.10 Guest main Looper、
// 10 章 19.1 Process State；AOSP Looper/Handler/MessageQueue/Message/
// HandlerThread 公开语义由 runtime-lib Java 持有）。C++ 只保留线程身份绑定、
// 时钟和会话泵步进；HandlerThread 的 Looper 建立、阻塞派发和终止均在 Java。
// =====================================================================

// ---- android.content.Context 设备保护存储面 ----
// AOSP createDeviceProtectedStorageContext 返回存储 API 落 DE 区的 Context；
// VM 存储面单一（无 CE/DE 分区），返回等价 Context（this）——语义等价不伪造。
Value CtxDeviceProtectedContext(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  if (self != nullptr) {
    Value arg{};
    arg.ref = reinterpret_cast<ObjHeader*>(self);
    bool created = false;
    VObject* wrapped = NewLibObject(
        state, "Landroid/content/VmDeviceProtectedContext;",
        {"Landroid/content/Context;"}, &arg, 1, &created);
    if (created && wrapped != nullptr) {
      r.ref = reinterpret_cast<ObjHeader*>(wrapped);
      return r;
    }
  }
  r.ref = self;
  return r;
}

Value CtxIsDeviceProtected(VMState& state, VObject* self, const Value* args, size_t n,
                           bool* ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.i = 0;
  return r;
}

// AOSP moveSharedPreferencesFrom：SP 名字键全局单存储面（lib SharedPreferencesImpl
// per-name 单例）——跨 Context 迁移为空操作，恒等完成（true）。
Value CtxMoveSharedPreferencesFrom(VMState& state, VObject* self, const Value* args, size_t n,
                                   bool* ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.i = 1;
  return r;
}

// AOSP moveDatabaseFrom 同口径（VM 单存储面：数据库名键全局唯一，跨 Context
// 迁移为空操作，恒等完成 true）。
Value CtxMoveDatabaseFrom(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.i = 1;
  return r;
}

// ---- android.content.Context 服务桥（§31.7 B 档）：系统服务单例 ----
// AOSP：所有 Context 的 getPackageManager() 返回同一系统 PM；getApplicationInfo()
// 返回本 app 身份。VM 口径 = 全局单例（设备考 semface 装配后落点；宿主测试
// 自设）。ContextImpl 等子类可另有更具体实现（虚分发优先）。
// 会话上下文单例（进程级共享；锁 = g_ctx_state_mutex）。

Value CtxGetPackageManager(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  (void)args;
  (void)n;
  VObject* pm = nullptr;
  {
    std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
    pm = g_context_pm;
  }
  if (pm == nullptr && state.linker != nullptr) {
    // app 态（无 exam 装配）：按 lib 的 concrete PackageManager 懒建进程级单例。
    // 实证：直跑线在 Context.getPackageManager() 处抛 IllegalStateException
    // "no PackageManager installed"，整条线与直装不一致地中断。
    VClass* pm_class = state.linker->FindClass("Landroid/content/pm/PackageManager;");
    if (pm_class != nullptr) {
      VObject* created = state.linker->AllocObject(pm_class);
      if (created != nullptr) {
        std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
        if (g_context_pm == nullptr) g_context_pm = created;
        pm = g_context_pm;
        if (state.heap != nullptr && g_context_pm != nullptr) {
          state.heap->Pin(g_context_pm);
        }
      }
    }
  }
  if (pm == nullptr) {
    state.ThrowNew("Ljava/lang/IllegalStateException;", "no PackageManager installed");
    *ok = false;
    return Value{};
  }
  Value r{};
  r.ref = pm;
  *ok = true;
  return r;
}

namespace {
VField* FindInfoField(VObject* info, const char* name) {
  if (info == nullptr || info->klass == nullptr) return nullptr;
  for (VClass* k = info->klass; k != nullptr; k = k->super_class) {
    for (VField& f : k->instance_fields) {
      if (f.name == name) return &f;
    }
  }
  return nullptr;
}

void SetAppInfoString(VMState& state, VObject* info, const char* name,
                      const std::string& value) {
  if (value.empty() || state.linker == nullptr) return;
  VField* f = FindInfoField(info, name);
  if (f == nullptr || f->type_descriptor != "Ljava/lang/String;") return;
  VString* text = state.linker->AllocString(std::u16string(value.begin(), value.end()));
  if (text != nullptr) {
    SetRefField(info, f->offset, reinterpret_cast<ObjHeader*>(text));
  }
}

std::string GetAppInfoString(VObject* info, const char* name) {
  VField* f = FindInfoField(info, name);
  if (f == nullptr || f->type_descriptor != "Ljava/lang/String;") return std::string();
  ObjHeader* value = nullptr;
  std::memcpy(&value, info->field_data() + f->offset, sizeof(value));
  if (value == nullptr) return std::string();
  return static_cast<VString*>(value)->ToModifiedUtf8();
}
}  // namespace

Value CtxGetApplicationInfo(VMState& state, VObject* self, const Value* args, size_t n,
                            bool* ok) {
  (void)self;
  (void)args;
  (void)n;
  VObject* app_info = nullptr;
  {
    std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
    app_info = g_context_app_info;
  }
  if (app_info == nullptr && state.linker != nullptr) {
    // app 态：同样懒建 ApplicationInfo（packageName 取当前 guest 进程名）。
    VClass* info_class = state.linker->FindClass("Landroid/content/pm/ApplicationInfo;");
    if (info_class != nullptr) {
      VObject* created = state.linker->AllocObject(info_class);
      if (created != nullptr) {
        const std::string name = state.guest.services.current_process_name;
        SetAppInfoString(state, created, "packageName", name);
        // AOSP：已安装应用的 ApplicationInfo 路径身份必须完整；缺失时
        // Context.getPackageCodePath()/getPackageResourcePath() 会得到 null，
        // native 层按空路径打开 APK 直接失败（SecurityGuard 126 即由此触发）。
        const std::string code_path = name.empty() ? std::string()
                                                   : "/data/app/" + name + "/base.apk";
        SetAppInfoString(state, created, "sourceDir", code_path);
        SetAppInfoString(state, created, "publicSourceDir", code_path);
        const std::string data_dir = name.empty() ? std::string()
                                                  : "/data/user/0/" + name;
        SetAppInfoString(state, created, "dataDir", data_dir);
        SetAppInfoString(state, created, "processName", name);
        SetAppInfoString(state, created, "primaryCpuAbi", "arm64-v8a");
        SetAppInfoString(state, created, "nativeLibraryRootDir",
                         data_dir + "/lib");
        // AOSP LoadedApk/ContextImpl：Context.getApplicationInfo() 返回已安装
        // 应用的 ApplicationInfo，<uses-sdk> 与 <application> 标志位必须来自
        // 当前 APK manifest。此前这些 int 字段保持 0，会让 ACCS 等库按
        // targetSdkVersion < 26 走 legacy bindService 分支（不 startService），
        // 在一次性 onServiceConnected 内 unbind 后直接触发 onDestroy
        // → Process.killProcess(self) 结束整个 guest 会话。
        if (state.manifest != nullptr) {
          const nestvm::apk::ManifestInfo& mi = *state.manifest;
          auto set_int = [&](const char* field_name, int32_t value) {
            VField* f = FindInfoField(created, field_name);
            if (f == nullptr) return;
            if (f->type_descriptor == "I") {
              std::memcpy(created->field_data() + f->offset, &value, sizeof(value));
            } else if (f->type_descriptor == "Z") {
              uint8_t b = value ? 1 : 0;
              std::memcpy(created->field_data() + f->offset, &b, sizeof(b));
            }
          };
          set_int("targetSdkVersion", mi.target_sdk > 0 ? mi.target_sdk : 35);
          set_int("minSdkVersion", mi.min_sdk > 0 ? mi.min_sdk : 23);
          uint32_t flags = 0;
          if (mi.has_code) flags |= 0x4;
          if (mi.debuggable) flags |= 0x2;
          if (mi.large_heap) flags |= 0x1000000;
          set_int("flags", static_cast<int32_t>(flags));
          set_int("theme", mi.application_theme);
          set_int("uid", state.guest.services.vm_process_id != 0
                             ? state.guest.services.vm_process_id
                             : 10001);
        }
        std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
        if (g_context_app_info == nullptr) g_context_app_info = created;
        app_info = g_context_app_info;
      }
    }
  }
  if (app_info == nullptr) {
    state.ThrowNew("Ljava/lang/IllegalStateException;", "no ApplicationInfo installed");
    *ok = false;
    return Value{};
  }
  Value r{};
  r.ref = app_info;
  *ok = true;
  return r;
}

// ---- android.content.Context 文件/存储面（AOSP ContextImpl 语义；B 档方法面）----
// 数据根 = app data dir（SetContextDataDir 落点；设备考语境 = 宿主 app files
// 目录投影，真实路径自洽、可读写）。路径口径（AOSP ContextImpl）：
//   getDataDir()               = <root>
//   getFilesDir()              = <root>/files
//   getCacheDir()              = <root>/cache
//   getCodeCacheDir()          = <root>/code_cache
//   getNoBackupFilesDir()      = <root>/no_backup
//   getDir(name, mode)         = <root>/app_<name>
//   getDatabasePath(name)      = <root>/databases/<name>（绝对名直用）
//   getSharedPreferencesPath() = <root>/shared_prefs/<name>.xml
// 目录创建语义（AOSP ensurePrivateDirExists）：取用即建（含缺失父目录）；
// File 产出 = java.io.File 构造经 lib（<init>(String)，失败回落直写 path 字段，
// 同 runtime_contract semface 先例）。


Value CtxGetPackageCodePath(VMState& state, VObject* self, const Value* args, size_t n,
                            bool* ok) {
  (void)self;
  (void)args;
  (void)n;
  VObject* app = GetContextApplicationInfo();
  std::string pkg = app != nullptr ? GetAppInfoString(app, "packageName") : std::string();
  if (pkg.empty()) pkg = ContextPackageName();
  if (pkg.empty()) pkg = state.guest.services.current_process_name;
  std::string source = app != nullptr ? GetAppInfoString(app, "sourceDir") : std::string();
  // AOSP ContextImpl.getPackageCodePath() 返回 ApplicationInfo.sourceDir。
  // sourceDir 必须是 guest 虚拟路径（/data/app/<pkg>/base.apk）；若历史装配
  // 写入了宿主私有路径，则按包名规范化回 guest 路径。
  std::string result;
  const std::string guest_code = pkg.empty() ? std::string()
                                             : "/data/app/" + pkg + "/base.apk";
  if (!source.empty() && source.rfind("/data/app/", 0) == 0) {
    result = source;
  } else {
    result = guest_code;
  }
  if (result.empty()) {
    state.ThrowNew("Ljava/lang/IllegalStateException;", "no package code path");
    *ok = false;
    return Value{};
  }
  Value r{};
  VString* text = state.linker != nullptr
                      ? state.linker->AllocString(std::u16string(result.begin(), result.end()))
                      : nullptr;
  if (text == nullptr) {
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "packageCodePath");
    *ok = false;
    return r;
  }
  r.ref = reinterpret_cast<ObjHeader*>(text);
  *ok = true;
  return r;
}

// mkdir -p（逐段创建；已有目录视为成功）
namespace {
bool EnsureDirPath(const std::string& path) {
  if (path.empty()) return false;
  std::string cur;
  size_t pos = 0;
  while (pos <= path.size()) {
    size_t next = path.find('/', pos);
    if (next == std::string::npos) next = path.size();
    if (next > 0) {
      cur.assign(path, 0, next);
      if (::mkdir(cur.c_str(), 0700) != 0 && errno != EEXIST) {
        struct stat st;
        if (::stat(cur.c_str(), &st) != 0 || !S_ISDIR(st.st_mode)) return false;
      }
    }
    if (next == path.size()) break;
    pos = next + 1;
  }
  struct stat st;
  return ::stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

// java.io.File 产出（构造经 lib：guest <init>(String)；失败回落直写 path 字段）
VObject* CtxMakeFile(VMState& state, const std::string& path, bool* ok) {
  VClass* file_cls = state.linker->FindClass("Ljava/io/File;");
  if (file_cls == nullptr || !CheckClassDefinition(state, file_cls) ||
      !state.linker->InitializeClass(file_cls, &state)) {
    if (!state.HasPendingException()) {
      state.ThrowNew("Ljava/lang/NoClassDefFoundError;", "Ljava/io/File;");
    }
    *ok = false;
    return nullptr;
  }
  VObject* file = state.linker->AllocObject(file_cls);
  if (file == nullptr) {
    ThrowOOM(state, "Context file face");
    *ok = false;
    return nullptr;
  }
  std::u16string u(path.begin(), path.end());
  ObjHeader* pstr = reinterpret_cast<ObjHeader*>(state.linker->AllocString(u));
  for (auto& m : file_cls->direct_methods) {
    if (m.name == "<init>" && m.param_types.size() == 1 &&
        m.param_types[0] == "Ljava/lang/String;") {
      Value args[2] = {};
      args[0].ref = file;
      args[1].ref = pstr;
      Value ret{};
      if (InvokeMethod(state, &m, args, 2, &ret) && !state.HasPendingException()) {
        *ok = true;
        return file;
      }
      state.ClearException();
      break;
    }
  }
  for (const auto& f : file_cls->instance_fields) {
    if (f.name == "path") {
      SetRefField(file, f.offset, pstr);
      *ok = true;
      return file;
    }
  }
  state.ThrowNew("Ljava/lang/InternalError;", "java.io.File path field missing");
  *ok = false;
  return nullptr;
}

// 存储目录取用（AOSP ensurePrivateDirExists：取用即建；失败 IllegalStateException）
Value CtxDirFace(VMState& state, const std::string& rel, bool create, bool* ok) {
  const std::string package = ContextPackageName();
  std::string path = "/data/user/0/" + package;
  if (!rel.empty()) {
    if (!path.empty() && path.back() != '/') path += '/';
    path += rel;
  }
  if (create && !EnsureDirPath(VmPathToHost(path))) {
    state.ThrowNew("Ljava/lang/IllegalStateException;", "cannot create dir " + path);
    *ok = false;
    return Value{};
  }
  Value r{};
  r.ref = CtxMakeFile(state, path, ok);
  return r;
}

// ---- Context 外部存储面（AOSP ContextImpl.getExternal*Dirs + Environment
// buildExternalStorageAppDirs 同构）：基 = <ext-root>/Android/data/<pkg>/{files,
// cache}、<ext-root>/Android/media/<pkg>；files 带 type 子目录。建目录
// best-effort（AOSP ensurePrivateExternalDirsExist：失败仅记日志不抛——
// FileProvider paths 装配只取路径不写入）。----
}  // namespace

// mBase 链包名 std::string 形（CtxGetPackageName 同链）
namespace {
std::string CtxGetPackageNameString(VObject* self) {
  VObject* c = self;
  while (c != nullptr) {
    VField* name_f = FindInstanceField(c->klass, "mPackageName");
    if (name_f != nullptr) {
      ObjHeader* s = GetRefField(c, name_f->offset);
      if (s != nullptr) return static_cast<VString*>(s)->ToModifiedUtf8();
    }
    VField* base_f = FindInstanceField(c->klass, "mBase");
    c = base_f != nullptr ? reinterpret_cast<VObject*>(GetRefField(c, base_f->offset)) : nullptr;
  }
  return ContextPackageName();
}

// pkg = mBase 链包名（虚拟身份）；AOSP buildExternalStorageAppDirs 路径形
VObject* CtxExternalDirFace(VMState& state, VObject* self, const std::string& kind,
                            const std::string& type, bool* ok) {
  std::string root = CtxExternalRoot();
  if (!root.empty() && root.back() == '/') root.pop_back();
  std::string pkg = CtxGetPackageNameString(self);
  std::string path;
  if (kind == "media") {
    path = root + "/Android/media/" + pkg;
  } else {
    path = root + "/Android/data/" + pkg + "/" + kind;
    if (!type.empty()) {
      // AOSP buildExternalStorageAppFilesDirs：type 作为相对子路径拼到 files/
      // 下（应用常传 "Cache/xxx/Music3" 这类多级 type），不是单段目录名。
      if (type.find('\0') != std::string::npos) {
        state.ThrowNew("Ljava/lang/IllegalArgumentException;", "bad external dir type");
        *ok = false;
        return nullptr;
      }
      path += "/" + type;
    }
  }
  EnsureDirPath(VmPathToHost(path));  // best-effort（AOSP：失败仅日志）
  return CtxMakeFile(state, path, ok);
}

}  // namespace
Value CtxGetExternalFilesDir(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok) {
  std::string type = n > 0 ? Mutf8Arg(args[0]) : "";
  Value r{};
  r.ref = CtxExternalDirFace(state, self, "files", type, ok);
  return r;
}

Value CtxGetExternalCacheDir(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok) {
  (void)args;
  (void)n;
  Value r{};
  r.ref = CtxExternalDirFace(state, self, "cache", "", ok);
  return r;
}

namespace {
Value CtxGetExternalMediaDir(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok) {
  (void)args;
  (void)n;
  Value r{};
  r.ref = CtxExternalDirFace(state, self, "media", "", ok);
  return r;
}

// File[] 单元素装配（AOSP getExternal*Dirs：单存储面投影一档，多卷后置）
Value CtxDirArray(VMState& state, ObjHeader* dir, bool* ok) {
  VClass* file_cls = state.linker->FindClass("Ljava/io/File;");
  VClass* arr_cls = file_cls != nullptr ? state.linker->FindArrayClass(file_cls) : nullptr;
  VArray* arr = arr_cls != nullptr ? state.linker->AllocArray(arr_cls, 1) : nullptr;
  if (arr == nullptr) {
    ThrowOOM(state, "getExternal*Dirs");
    *ok = false;
    return Value{};
  }
  SetArrRef(arr, 0, dir);
  Value r{};
  r.ref = arr;
  return r;
}

}  // namespace
Value CtxGetExternalFilesDirs(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok) {
  Value dir = CtxGetExternalFilesDir(state, self, args, n, ok);
  if (!*ok) return Value{};
  return CtxDirArray(state, dir.ref, ok);
}

Value CtxGetExternalCacheDirs(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok) {
  (void)args;
  (void)n;
  Value dir = CtxGetExternalCacheDir(state, self, nullptr, 0, ok);
  if (!*ok) return Value{};
  return CtxDirArray(state, dir.ref, ok);
}

Value CtxGetExternalMediaDirs(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok) {
  (void)args;
  (void)n;
  Value dir = CtxGetExternalMediaDir(state, self, nullptr, 0, ok);
  if (!*ok) return Value{};
  return CtxDirArray(state, dir.ref, ok);
}

// AOSP makeFilename：名内路径分隔符非法（IllegalArgumentException）
namespace {
bool CtxSimpleName(VMState& state, const std::string& name, const char* what) {
  if (!name.empty() && name.find('/') == std::string::npos) return true;
  state.ThrowNew("Ljava/lang/IllegalArgumentException;",
                 std::string("Bad ") + what + ": " + name);
  return false;
}

}  // namespace
Value CtxGetDataDir(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self; (void)args; (void)n;
  return CtxDirFace(state, "", true, ok);
}

Value CtxGetFilesDir(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self; (void)args; (void)n;
  return CtxDirFace(state, "files", true, ok);
}

// Context.getFileStreamPath(name)：AOSP ContextImpl 语义，返回 <filesDir>/<name>
// 的 File（files 目录取用即建）；拒绝空名以及以 '/' 开头的绝对路径。
Value CtxGetFileStreamPath(VMState& state, VObject* self, const Value* args, size_t n,
                           bool* ok) {
  (void)self;
  *ok = true;
  std::string name = n >= 1 ? Mutf8Arg(args[0]) : std::string();
  if (name.empty() || name[0] == '/') {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "invalid file name");
    *ok = false;
    return Value{};
  }
  const std::string dir = "/data/user/0/" + ContextPackageName() + "/files";
  if (!EnsureDirPath(VmPathToHost(dir))) {
    state.ThrowNew("Ljava/lang/IllegalStateException;", "cannot create dir " + dir);
    *ok = false;
    return Value{};
  }
  Value r{};
  r.ref = CtxMakeFile(state, dir + "/" + name, ok);
  return r;
}

// Context.openFileOutput(name, mode)：<filesDir>/<name> FileOutputStream
// （AOSP ContextImpl.openFileOutput；MODE_APPEND=0x8000 映射 append 构造）。
Value CtxOpenFileOutput(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Value r{};
  if (n < 2) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "openFileOutput args");
    *ok = false;
    return r;
  }
  std::string name = Mutf8Arg(args[0]);
  int32_t mode = args[1].i;
  if (!CtxSimpleName(state, name, "file name")) {
    *ok = false;
    return r;
  }
  bool dir_ok = true;
  Value dirv = CtxDirFace(state, "files", true, &dir_ok);
  if (!dir_ok || dirv.ref == nullptr) {
    *ok = false;
    return r;
  }
  VObject* dir_obj = reinterpret_cast<VObject*>(dirv.ref);
  VField* pf = FindInstanceField(dir_obj->klass, "path");
  ObjHeader* ps = pf != nullptr ? GetRefField(dir_obj, pf->offset) : nullptr;
  std::string dir = ps != nullptr ? static_cast<VString*>(ps)->ToModifiedUtf8() : "";
  std::string path = dir.empty() ? name : dir + "/" + name;
  bool append = (mode & 0x8000) != 0;  // MODE_APPEND
  bool lib_ok = true;
  Value sarg{};
  sarg.ref = reinterpret_cast<ObjHeader*>(state.linker->AllocString(std::u16string(
      path.begin(), path.end())));
  if (append) {
    Value cargs[2] = {};
    cargs[0] = sarg;
    cargs[1].i = 1;
    VObject* fos = NewLibObject(state, "Ljava/io/FileOutputStream;",
                                {"Ljava/lang/String;", "Z"}, cargs, 2, &lib_ok);
    r.ref = reinterpret_cast<ObjHeader*>(fos);
  } else {
    VObject* fos = NewLibObject(state, "Ljava/io/FileOutputStream;", {"Ljava/lang/String;"},
                                &sarg, 1, &lib_ok);
    r.ref = reinterpret_cast<ObjHeader*>(fos);
  }
  if (!lib_ok) {
    state.ClearException();
    state.ThrowNew("Ljava/io/FileNotFoundException;", path);
    *ok = false;
    return r;
  }
  return r;
}

// Context.openFileInput(name)：<filesDir>/<name> FileInputStream（缺文件
// 抛 FileNotFoundException——AOSP openFileInput 语义）。
Value CtxOpenFileInput(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Value r{};
  if (n < 1) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "openFileInput args");
    *ok = false;
    return r;
  }
  std::string name = Mutf8Arg(args[0]);
  if (!CtxSimpleName(state, name, "file name")) {
    *ok = false;
    return r;
  }
  bool dir_ok = true;
  Value dirv = CtxDirFace(state, "files", true, &dir_ok);
  if (!dir_ok || dirv.ref == nullptr) {
    *ok = false;
    return r;
  }
  VObject* dir_obj = reinterpret_cast<VObject*>(dirv.ref);
  VField* pf = FindInstanceField(dir_obj->klass, "path");
  ObjHeader* ps = pf != nullptr ? GetRefField(dir_obj, pf->offset) : nullptr;
  std::string dir = ps != nullptr ? static_cast<VString*>(ps)->ToModifiedUtf8() : "";
  std::string path = dir + "/" + name;
  bool lib_ok = true;
  Value sarg{};
  sarg.ref = reinterpret_cast<ObjHeader*>(
      state.linker->AllocString(std::u16string(path.begin(), path.end())));
  VObject* fis = NewLibObject(state, "Ljava/io/FileInputStream;", {"Ljava/lang/String;"}, &sarg,
                              1, &lib_ok);
  if (!lib_ok) {
    state.ClearException();
    state.ThrowNew("Ljava/io/FileNotFoundException;", path);
    *ok = false;
    return r;
  }
  r.ref = reinterpret_cast<ObjHeader*>(fis);
  return r;
}

Value CtxGetCacheDir(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self; (void)args; (void)n;
  return CtxDirFace(state, "cache", true, ok);
}

Value CtxGetCodeCacheDir(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self; (void)args; (void)n;
  return CtxDirFace(state, "code_cache", true, ok);
}

Value CtxGetNoBackupFilesDir(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self; (void)args; (void)n;
  return CtxDirFace(state, "no_backup", true, ok);
}

// AOSP getDir(name, mode)：<root>/app_<name> 取用即建（mode 忽略 = MODE_PRIVATE）
Value CtxGetDir(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  std::string name = n >= 1 ? Mutf8Arg(args[0]) : std::string();
  if (!CtxSimpleName(state, name, "directory name")) {
    *ok = false;
    return Value{};
  }
  return CtxDirFace(state, "app_" + name, true, ok);
}

// AOSP getDatabasePath(name)：相对名落 <root>/databases/（databases 目录取用即建）；
// 绝对名按 AOSP 拆父目录 + basename（保证 basename 无目录穿越，直用原路径）。
Value CtxGetDatabasePath(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  std::string name = n >= 1 ? Mutf8Arg(args[0]) : std::string();
  if (name.empty()) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "empty database name");
    *ok = false;
    return Value{};
  }
  if (name[0] == '/') {
    Value r{};
    r.ref = CtxMakeFile(state, name, ok);
    return r;
  }
  if (!CtxSimpleName(state, name, "database name")) {
    *ok = false;
    return Value{};
  }
  const std::string db_dir = "/data/user/0/" + ContextPackageName() + "/databases";
  if (!EnsureDirPath(VmPathToHost(db_dir))) {
    state.ThrowNew("Ljava/lang/IllegalStateException;",
                   "cannot create dir " + db_dir);
    *ok = false;
    return Value{};
  }
  Value r{};
  r.ref = CtxMakeFile(state, db_dir + "/" + name, ok);
  return r;
}

// 数据库目录项（getDatabaseNames/databaseList 共用口径）：缺失目录 = 空集。
namespace {
std::vector<std::string> CtxDatabaseEntries() {
  std::vector<std::string> names;
  std::string dir = CtxDataRoot() + "/databases";
  DIR* d = ::opendir(dir.c_str());
  if (d == nullptr) return names;
  while (struct dirent* e = ::readdir(d)) {
    std::string nm = e->d_name;
    if (nm == "." || nm == "..") continue;
    names.push_back(nm);
  }
  ::closedir(d);
  return names;
}

// getDatabaseNames()：数据库目录项名集（String[]）。
}  // namespace
Value CtxGetDatabaseNames(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self; (void)args; (void)n;
  std::vector<std::string> names = CtxDatabaseEntries();
  VClass* str_cls = state.linker->FindClass("Ljava/lang/String;");
  VClass* sarr_cls = str_cls != nullptr ? state.linker->FindArrayClass(str_cls) : nullptr;
  VArray* arr = sarr_cls != nullptr
                    ? state.linker->AllocArray(sarr_cls, static_cast<int32_t>(names.size()))
                    : nullptr;
  if (arr == nullptr) {
    ThrowOOM(state, "getDatabaseNames");
    *ok = false;
    return Value{};
  }
  for (size_t i = 0; i < names.size(); i++) {
    std::u16string u(names[i].begin(), names[i].end());
    SetArrRef(arr, static_cast<int32_t>(i),
              reinterpret_cast<ObjHeader*>(state.linker->AllocString(u)));
  }
  Value r{};
  r.ref = arr;
  *ok = true;
  return r;
}

// deleteDatabase(name)：AOSP 口径（主文件删除即成，缺失即真）；伴随日志
// （-journal/-wal/-shm/-mj，SQLiteDatabase.deleteDatabase 语义）一并清除。
Value CtxDeleteDatabase(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  std::string name = n >= 1 ? Mutf8Arg(args[0]) : std::string();
  if (name.empty()) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "empty database name");
    *ok = false;
    return Value{};
  }
  std::string path;
  if (name[0] == '/') {
    path = name;
  } else {
    if (!CtxSimpleName(state, name, "database name")) {
      *ok = false;
      return Value{};
    }
    path = CtxDataRoot() + "/databases/" + name;
  }
  static const char* kCompanions[] = {"", "-journal", "-wal", "-shm", "-mj"};
  for (const char* suffix : kCompanions) {
    ::unlink((path + suffix).c_str());
  }
  struct stat st;
  Value r{};
  r.i = (::stat(path.c_str(), &st) != 0) ? 1 : 0;
  *ok = true;
  return r;
}

// AOSP getSharedPreferencesPath(name)：<root>/shared_prefs/<name>.xml
// （preferences 目录取用即建，AOSP getPreferencesDir 口径）。
Value CtxGetSharedPreferencesPath(VMState& state, VObject* self, const Value* args, size_t n,
                                 bool* ok) {
  (void)self;
  std::string name = n >= 1 ? Mutf8Arg(args[0]) : std::string();
  if (!CtxSimpleName(state, name, "preferences name")) {
    *ok = false;
    return Value{};
  }
  const std::string sp_dir = "/data/user/0/" + ContextPackageName() + "/shared_prefs";
  if (!EnsureDirPath(VmPathToHost(sp_dir))) {
    state.ThrowNew("Ljava/lang/IllegalStateException;",
                   "cannot create dir " + sp_dir);
    *ok = false;
    return Value{};
  }
  Value r{};
  r.ref = CtxMakeFile(state, sp_dir + "/" + name + ".xml", ok);
  return r;
}

// ---- android.content.Context.getSharedPreferences（lib 缝，§31.7 B 档）----
// SP 面整体在 lib（runtime-libs android.content.SharedPreferences*，随
// runtime.dex 打包；纯 Java 零 native 面/零布局需求）。本钩子仅转调 lib
// SharedPreferencesImpl.getInstance(name)（per-name 单例内存 Map；mode 忽略
// =MODE_PRIVATE 语义），除此之外无内建面。
namespace {
VMethod* SpFindStatic(VClass* k, const char* name, std::vector<std::string> params,
                      const char* ret) {
  if (k == nullptr) return nullptr;
  for (VClass* c = k; c != nullptr; c = c->super_class) {
    for (auto& m : c->direct_methods) {
      if (m.IsStatic() && m.name == name && m.return_type == ret && m.param_types == params) {
        return &m;
      }
    }
    for (auto& m : c->virtual_methods) {
      if (m.IsStatic() && m.name == name && m.return_type == ret && m.param_types == params) {
        return &m;
      }
    }
  }
  return nullptr;
}

}  // namespace
Value CtxGetSharedPreferences(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok) {
  (void)self;
  VClass* impl = state.linker->FindClass("Landroid/content/SharedPreferencesImpl;");
  if (impl == nullptr || !CheckClassDefinition(state, impl) ||
      !state.linker->InitializeClass(impl, &state)) {
    if (!state.HasPendingException()) {
      state.ThrowNew("Ljava/lang/NoClassDefFoundError;",
                     "Landroid/content/SharedPreferencesImpl;");
    }
    *ok = false;
    return Value{};
  }
  VMethod* get = SpFindStatic(impl, "getInstance", {"Ljava/lang/String;"},
                              "Landroid/content/SharedPreferences;");
  if (get == nullptr) {
    state.ThrowNew("Ljava/lang/NoSuchMethodError;",
                   "Landroid/content/SharedPreferencesImpl;.getInstance(Ljava/lang/String;)");
    *ok = false;
    return Value{};
  }
  Value arg{};
  if (n >= 1) arg = args[0];  // guest String 透传（lib 侧 null -> ""）
  Value r{};
  if (!InvokeMethod(state, get, &arg, 1, &r)) {
    *ok = false;
    return Value{};
  }
  *ok = true;
  return r;
}

// ---- android.content.VmPrefsStore：SharedPreferencesImpl 落盘钩子 ----
// 持久化到 <ctxDataRoot>/shared_prefs/<name>.xml（AOSP 路径与 XML 格式同源），
// 采用临时文件 + rename 原子替换，让 guest 账户/配置跨会话可靠持久化，
// 并可与外部标准 SharedPreferences XML 互操作。
namespace {
std::string PrefsStorePath(const std::string& name) {
  return CtxDataRoot() + "/shared_prefs/" + name + ".xml";
}
}  // namespace

namespace {
// AOSP 不校验 prefs 名（空名合法）；VM 仅拒绝路径分隔符防越界写。
bool PrefsNameSafe(const std::string& name) {
  return name.find('/') == std::string::npos && name.find('\0') == std::string::npos;
}
}  // namespace

Value VmPrefsRead(VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Value r{};
  if (n < 1) return r;
  std::string name = Mutf8Arg(args[0]);
  if (!PrefsNameSafe(name)) {
    *ok = false;
    return r;
  }
  std::ifstream in(PrefsStorePath(name), std::ios::binary);
  if (!in) return r;
  std::string data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  // v2 线格式直接保存 UTF-8 文本；按 UTF-8 解码为 UTF-16（同时兼容旧 ASCII/v1）。
  std::u16string u = nestvm::common::Utf8ToUtf16(data);
  r.ref = reinterpret_cast<ObjHeader*>(state.linker->AllocString(u));
  return r;
}

Value VmPrefsWrite(VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
  *ok = true;
  if (n < 2 || args[0].ref == nullptr) return Value{};
  std::string name = Mutf8Arg(args[0]);
  if (!PrefsNameSafe(name)) {
    *ok = false;
    return Value{};
  }
  EnsureDirPath(CtxDataRoot() + "/shared_prefs");
  std::string data = Mutf8Arg(args[1]);
  const std::string path = PrefsStorePath(name);
  const std::string tmp = path + ".tmp";
  bool ok_write = false;
  {
    std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
    if (out) {
      out.write(data.data(), static_cast<std::streamsize>(data.size()));
      out.flush();
      ok_write = out.good();
    }
  }
  if (ok_write) {
    if (std::rename(tmp.c_str(), path.c_str()) != 0) {
      std::remove(tmp.c_str());
      ok_write = false;
    }
  } else {
    std::remove(tmp.c_str());
  }
  NESTVM_VERBOSE_LOGI("NestVmPrefsWr", "%s bytes=%zu ok=%d", name.c_str(), data.size(),
                      ok_write ? 1 : 0);
  if (name == "toolbox" || data.find("recommendTools") != std::string::npos) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmPrefsWr", "%s bytes=%zu ok=%d head=%.120s",
                        name.c_str(), data.size(), ok_write ? 1 : 0, data.c_str());
  }
  return Value{};
}

// SharedPreferences 大字段（CUSTOMCONFIG 等单行数百 KB~MB JSON）转义还原：
// 纯 C++ UTF-16 单遍扫描，避免解释执行 Java 逐转义循环造成数百 ms 冷启动停顿。
Value VmPrefsDecodeV2(VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Value r{};
  if (n < 1 || args[0].ref == nullptr) return r;
  const VString* src = static_cast<const VString*>(args[0].ref);
  const int32_t len = src->length;
  const uint16_t* in = src->chars();
  int32_t first = -1;
  for (int32_t i = 0; i < len; ++i) {
    if (in[i] == u'\\') {
      first = i;
      break;
    }
  }
  if (first < 0) {
    r.ref = reinterpret_cast<ObjHeader*>(const_cast<VString*>(src));
    return r;
  }
  std::u16string out;
  out.reserve(static_cast<size_t>(len));
  int32_t i = 0;
  while (i < len) {
    const uint16_t ch = in[i];
    if (ch != u'\\') {
      const int32_t run = i + 1;
      int32_t next = run;
      while (next < len && in[next] != u'\\') ++next;
      out.append(reinterpret_cast<const char16_t*>(in + i), static_cast<size_t>(next - i));
      i = next;
      continue;
    }
    if (i + 1 < len) {
      const uint16_t nxt = in[i + 1];
      if (nxt == u't') out.push_back(u'\t');
      else if (nxt == u'n') out.push_back(u'\n');
      else if (nxt == u'r') out.push_back(u'\r');
      else out.push_back(nxt);
      i += 2;
    } else {
      out.push_back(u'\\');
      ++i;
    }
  }
  VString* result = state.linker->AllocString(std::u16string_view(out));
  r.ref = reinterpret_cast<ObjHeader*>(result);
  return r;
}

namespace {
inline int PrefsHexDigit(uint16_t c) {
  if (c >= u'0' && c <= u'9') return c - u'0';
  if (c >= u'a' && c <= u'f') return c - u'a' + 10;
  if (c >= u'A' && c <= u'F') return c - u'A' + 10;
  return 0;
}
}  // namespace

Value VmPrefsDecodeV1(VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Value r{};
  if (n < 1 || args[0].ref == nullptr) return r;
  const VString* s = static_cast<const VString*>(args[0].ref);
  const int32_t count = s->length / 4;
  const uint16_t* src = s->chars();
  std::u16string out;
  out.resize(static_cast<size_t>(count));
  for (int32_t i = 0; i < count; ++i) {
    const uint16_t* p = src + i * 4;
    out[static_cast<size_t>(i)] = static_cast<char16_t>(
        (PrefsHexDigit(p[0]) << 12) | (PrefsHexDigit(p[1]) << 8) |
        (PrefsHexDigit(p[2]) << 4) | PrefsHexDigit(p[3]));
  }
  if (state.linker != nullptr) {
    VString* created = state.linker->AllocString(std::u16string_view(out));
    r.ref = reinterpret_cast<ObjHeader*>(created);
  }
  return r;
}

Value VmPrefsEncodeV2(VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Value r{};
  if (n < 1 || args[0].ref == nullptr) {
    r.ref = reinterpret_cast<ObjHeader*>(state.linker->AllocString(u""));
    return r;
  }
  const VString* src = static_cast<const VString*>(args[0].ref);
  const int32_t len = src->length;
  const uint16_t* in = src->chars();
  bool needs_escape = false;
  for (int32_t i = 0; i < len; ++i) {
    const uint16_t ch = in[i];
    if (ch == u'\\' || ch == u'\t' || ch == u'\n' || ch == u'\r' || ch == u',') {
      needs_escape = true;
      break;
    }
  }
  if (!needs_escape) {
    r.ref = reinterpret_cast<ObjHeader*>(const_cast<VString*>(src));
    return r;
  }
  std::u16string out;
  out.reserve(static_cast<size_t>(len) + 16);
  for (int32_t i = 0; i < len; ++i) {
    const uint16_t ch = in[i];
    switch (ch) {
      case u'\\':
        out.push_back(u'\\');
        out.push_back(u'\\');
        break;
      case u'\t':
        out.push_back(u'\\');
        out.push_back(u't');
        break;
      case u'\n':
        out.push_back(u'\\');
        out.push_back(u'n');
        break;
      case u'\r':
        out.push_back(u'\\');
        out.push_back(u'r');
        break;
      case u',':
        out.push_back(u'\\');
        out.push_back(u',');
        break;
      default:
        out.push_back(static_cast<char16_t>(ch));
        break;
    }
  }
  VString* result = state.linker->AllocString(std::u16string_view(out));
  r.ref = reinterpret_cast<ObjHeader*>(result);
  return r;
}

namespace {
std::u16string ResU8ToU16Ascii(const std::string& s) {
  std::u16string out;
  out.reserve(s.size());
  for (unsigned char c : s) out.push_back(static_cast<char16_t>(c));
  return out;
}

bool InvokeStaticGuestMethod(VMState& state, const char* desc, const char* name,
                             std::vector<std::string> params, const Value* args, size_t n,
                             Value* out) {
  VClass* klass = state.linker->FindClass(desc);
  if (klass == nullptr || !CheckClassDefinition(state, klass) ||
      !state.linker->InitializeClass(klass, &state)) {
    if (!state.HasPendingException()) state.ThrowNew("Ljava/lang/NoClassDefFoundError;", desc);
    return false;
  }
  for (auto& m : klass->direct_methods) {
    if (m.name != name || m.param_types != params) continue;
    if (!InvokeMethod(state, &m, args, n, out) || state.HasPendingException()) return false;
    return true;
  }
  state.ThrowNew("Ljava/lang/NoSuchMethodError;", std::string(desc) + "." + name);
  return false;
}
}  // namespace

// AOSP ContentResolver.openAssetFileDescriptor(Uri, String)：
// file:// URI 由 VM 文件缝打开 ParcelFileDescriptor 并包装 AssetFileDescriptor；
// content:// provider 面按需扩展（当前未知 scheme 按 AOSP 抛 FileNotFoundException）。
Value CROpenAssetFileDescriptor(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok) {
  (void)self;
  *ok = true;
  Value r{};
  if (n < 1 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "uri");
    *ok = false;
    return r;
  }
  VObject* uri = reinterpret_cast<VObject*>(const_cast<ObjHeader*>(args[0].ref));
  std::u16string uri16 = UriSelfString(uri);
  UriParts parts;
  ParseUriString(uri16, &parts);
  std::string scheme = parts.has_scheme ? U16ToMutf8(parts.scheme) : std::string();
  if (scheme == "content") {
    // Guest 无 content provider 授权链路：访问 content:// 等同 Android 上
    // 未授予 provider 权限的 SecurityException（公开语义失败面）。
    state.ThrowNew("Ljava/lang/SecurityException;",
                   "Permission Denial: opening provider " + U16ToMutf8(uri16));
    *ok = false;
    return r;
  }
  if (scheme != "file") {
    state.ThrowNew("Ljava/io/FileNotFoundException;",
                   "Unsupported URI: " + U16ToMutf8(uri16));
    *ok = false;
    return r;
  }
  std::string path = parts.has_path ? U16ToMutf8(parts.path_raw) : std::string();
  std::string mode = "r";
  if (n >= 2 && args[1].ref != nullptr) {
    std::string requested = Mutf8Arg(args[1]);
    if (!requested.empty()) mode = requested;
  }
  Value cargs[2] = {};
  cargs[0].ref = state.linker->AllocString(ResU8ToU16Ascii(path));
  cargs[1].ref = state.linker->AllocString(ResU8ToU16Ascii(mode));
  Value out{};
  if (!InvokeStaticGuestMethod(state, "Landroid/content/res/VmAssetFileHelper;", "openFile",
                               {"Ljava/lang/String;", "Ljava/lang/String;"}, cargs, 2, &out)) {
    *ok = false;
    return r;
  }
  r.ref = out.ref;
  return r;
}

// AOSP ContentResolver.openFileDescriptor(Uri, String[, CancellationSignal])：
// file:// URI 打开真实 ParcelFileDescriptor；content:// 暂无 provider fd 面按 AOSP 抛 FNF。
Value CROpenFileDescriptor(VMState& state, VObject* self, const Value* args, size_t n,
                           bool* ok) {
  (void)self;
  *ok = true;
  Value r{};
  if (n < 1 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "uri");
    *ok = false;
    return r;
  }
  VObject* uri = reinterpret_cast<VObject*>(const_cast<ObjHeader*>(args[0].ref));
  std::u16string uri16 = UriSelfString(uri);
  UriParts parts;
  ParseUriString(uri16, &parts);
  std::string scheme = parts.has_scheme ? U16ToMutf8(parts.scheme) : std::string();
  if (scheme == "content") {
    // Guest 无 content provider 授权链路：访问 content:// 等同 Android 上
    // 未授予 provider 权限的 SecurityException（公开语义失败面）。
    state.ThrowNew("Ljava/lang/SecurityException;",
                   "Permission Denial: opening provider " + U16ToMutf8(uri16));
    *ok = false;
    return r;
  }
  if (scheme != "file") {
    state.ThrowNew("Ljava/io/FileNotFoundException;",
                   "Unsupported URI: " + U16ToMutf8(uri16));
    *ok = false;
    return r;
  }
  std::string path = parts.has_path ? U16ToMutf8(parts.path_raw) : std::string();
  std::string mode = "r";
  if (n >= 2 && args[1].ref != nullptr) {
    std::string requested = Mutf8Arg(args[1]);
    if (!requested.empty()) mode = requested;
  }
  Value cargs[2] = {};
  cargs[0].ref = state.linker->AllocString(ResU8ToU16Ascii(path));
  cargs[1].ref = state.linker->AllocString(ResU8ToU16Ascii(mode));
  Value out{};
  if (!InvokeStaticGuestMethod(state, "Landroid/content/res/VmAssetFileHelper;", "openFd",
                               {"Ljava/lang/String;", "Ljava/lang/String;"}, cargs, 2, &out)) {
    *ok = false;
    return r;
  }
  r.ref = out.ref;
  return r;
}


// android.resource:// URI 解析（AOSP ContentResolver/Resources 资源流语义）：
// 资源名/id -> 当前 guest APK 资源表，读出字节返回 ByteArrayInputStream。
Value CROpenInputStream(VMState& state, VObject* self, const Value* args, size_t n,
                        bool* ok) {
  (void)self;
  *ok = true;
  Value r{};
  if (n < 1 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "uri");
    *ok = false;
    return r;
  }
  VObject* uri = reinterpret_cast<VObject*>(const_cast<ObjHeader*>(args[0].ref));
  std::u16string uri16 = UriSelfString(uri);
  UriParts parts;
  ParseUriString(uri16, &parts);
  std::string scheme = parts.has_scheme ? U16ToMutf8(parts.scheme) : std::string();
  std::string path = parts.has_path ? U16ToMutf8(parts.path_raw) : std::string();
  if (scheme == "android.resource") {
    std::string apk;
    if (state.linker != nullptr) {
      auto scan = [](classpath::LoaderState* loader) -> std::string {
        if (loader == nullptr) return {};
        for (const std::string& z : loader->resource_zips) {
          if (z.size() >= 4 && z.compare(z.size() - 4, 4, ".apk") == 0) return z;
        }
        return {};
      };
      apk = scan(state.linker->loaders().default_app());
    }
    const ResourceSeam* seam = GetResourceSeam();
    if (apk.empty() || seam == nullptr || seam->open_resource_file == nullptr ||
        seam->lookup_resource_id == nullptr) {
      state.ThrowNew("Ljava/io/FileNotFoundException;",
                     "Unsupported URI: " + U16ToMutf8(uri16));
      *ok = false;
      return r;
    }
    std::string pkg = parts.has_authority ? U16ToMutf8(parts.authority_raw) : std::string();
    if (pkg.empty() && state.manifest != nullptr) pkg = state.manifest->package_name;
    while (!path.empty() && path.front() == '/') path.erase(path.begin());
    std::string type, entry;
    size_t slash = path.find('/');
    if (slash != std::string::npos) {
      type = path.substr(0, slash);
      entry = path.substr(slash + 1);
    } else {
      entry = path;
    }
    uint32_t res_id = 0;
    bool numeric = !entry.empty();
    for (char c : entry) {
      if (c < '0' || c > '9') { numeric = false; break; }
    }
    if (numeric) {
      res_id = static_cast<uint32_t>(std::strtoul(entry.c_str(), nullptr, 10));
    } else if (!type.empty() && !entry.empty()) {
      res_id = static_cast<uint32_t>(
          seam->lookup_resource_id(apk, pkg, type, entry));
    }
    std::string entry_path, err;
    std::vector<uint8_t> bytes;
    if (res_id != 0) {
      seam->open_resource_file(apk, res_id, &entry_path, &bytes, &err);
    }
    if (res_id == 0 || bytes.empty() || state.linker == nullptr) {
      state.ThrowNew("Ljava/io/FileNotFoundException;",
                     "Unsupported URI: " + U16ToMutf8(uri16));
      *ok = false;
      return r;
    }
    VClass* arr_cls = state.linker->FindClass("[B");
    if (arr_cls == nullptr) {
      state.ThrowNew("Ljava/io/FileNotFoundException;", "byte array class missing");
      *ok = false;
      return r;
    }
    VArray* barr = state.linker->AllocArray(arr_cls, static_cast<int32_t>(bytes.size()));
    if (barr == nullptr) {
      state.ThrowNew("Ljava/lang/OutOfMemoryError;", "resource stream");
      *ok = false;
      return r;
    }
    std::memcpy(barr->data(), bytes.data(), bytes.size());
    VClass* bais_cls = state.linker->FindClass("Ljava/io/ByteArrayInputStream;");
    if (bais_cls == nullptr || !CheckClassDefinition(state, bais_cls) ||
        !state.linker->InitializeClass(bais_cls, &state)) {
      state.ThrowNew("Ljava/io/FileNotFoundException;", "ByteArrayInputStream missing");
      *ok = false;
      return r;
    }
    VObject* bais = state.linker->AllocObject(bais_cls);
    if (bais == nullptr) {
      state.ThrowNew("Ljava/lang/OutOfMemoryError;", "resource stream");
      *ok = false;
      return r;
    }
    for (auto& m : bais_cls->direct_methods) {
      if (m.name != "<init>" || m.param_types.size() != 1 ||
          m.param_types[0] != "[B") continue;
      Value ca[2] = {};
      ca[0].ref = reinterpret_cast<ObjHeader*>(bais);
      ca[1].ref = reinterpret_cast<ObjHeader*>(barr);
      Value out{};
      if (!InvokeMethod(state, &m, ca, 2, &out) || state.HasPendingException()) {
        *ok = false;
        return r;
      }
      r.ref = reinterpret_cast<ObjHeader*>(bais);
      return r;
    }
    state.ThrowNew("Ljava/io/FileNotFoundException;", "ByteArrayInputStream ctor missing");
    *ok = false;
    return r;
  }
  if (scheme == "file") {
    std::string mode = "r";
    Value cargs[2] = {};
    cargs[0].ref = state.linker->AllocString(ResU8ToU16Ascii(path));
    cargs[1].ref = state.linker->AllocString(ResU8ToU16Ascii(mode));
    Value out{};
    if (!InvokeStaticGuestMethod(state, "Landroid/content/res/VmAssetFileHelper;", "openFile",
                                 {"Ljava/lang/String;", "Ljava/lang/String;"}, cargs, 2, &out)) {
      *ok = false;
      return r;
    }
    if (out.ref != nullptr) {
      Value stream{};
      VirtualCallPolicy policy;
      policy.throw_on_null = false;
      policy.missing_method = VirtualCallFailure::kReturnFalse;
      if (!InvokeVirtualByName(state,
                               reinterpret_cast<VObject*>(out.ref),
                               "createInputStream", {}, "Ljava/io/FileInputStream;",
                               nullptr, 0, &stream, policy) ||
          stream.ref == nullptr) {
        state.ThrowNew("Ljava/io/FileNotFoundException;",
                       "Unsupported URI: " + U16ToMutf8(uri16));
        *ok = false;
        return r;
      }
      r.ref = stream.ref;
      return r;
    }
  }
  state.ThrowNew("Ljava/io/FileNotFoundException;",
                 "Unsupported URI: " + U16ToMutf8(uri16));
  *ok = false;
  return r;
}

void ResetFrameworkContentSessionCaches() {
  std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
  g_context_pm = nullptr;
  g_context_app_info = nullptr;
}


}  // namespace nestvm::runtime
