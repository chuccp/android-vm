// JNI 全面（M1 最小面 + M2 补全）实现（docs 05 章 15.1-15.15、§28.3；
// 对照 jni_internal.cc/java_vm_ext.cc）
#include "vm_jni/jni_env.h"
#include "core/gc.h"
#include <mutex>

#include <dlfcn.h>
#include <unwind.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <string>
#include <vector>

#include "core/builtins.h"
#include "runtime_lib/diag_log.h"
#include "core/class_linker.h"
#include "core/exception.h"
#include <dlfcn.h>
#include "core/interpreter.h"
#include "memory/heap.h"
#include "core/lib_object_factory.h"
#include "core/thread_runtime.h"
#include "core/scope_state.h"
#include "native_binding/native_manager.h"
#include "vm_jni/reflection.h"

#if defined(__ANDROID__)
#include <android/log.h>
#endif

namespace nestvm::jni { std::string DumpSecneoRing(); }
namespace nestvm::jni {

namespace {
thread_local JNIEnvExt* g_thread_env = nullptr;
thread_local void* g_native_attach_ctx = nullptr;
std::atomic<nestvm::runtime::VMState*> g_session_state{nullptr};
}  // namespace

namespace {

std::string JacksonDiagMessage(nestvm::runtime::ObjHeader* exc) {
  if (exc == nullptr || exc->klass == nullptr) return {};
  using nestvm::runtime::VClass;
  using nestvm::runtime::VField;
  using nestvm::runtime::VObject;
  using nestvm::runtime::VString;
  for (VClass* k = exc->klass; k != nullptr; k = k->super_class) {
    for (auto& f : k->instance_fields) {
      if (f.name != "detailMessage") continue;
      VObject* obj = static_cast<VObject*>(exc);
      nestvm::runtime::ObjHeader* s = nullptr;
      std::memcpy(&s, obj->field_data() + f.offset, sizeof(s));
      if (s == nullptr || s->klass == nullptr || s->klass->descriptor != "Ljava/lang/String;") return {};
      VString* str = reinterpret_cast<VString*>(s);
      std::string out;
      out.reserve(static_cast<size_t>(str->length));
      for (int32_t i = 0; i < str->length; ++i) {
        char16_t c = str->chars()[i];
        out.push_back(c <= 0x7F ? static_cast<char>(c) : '?');
      }
      return out;
    }
  }
  return {};
}

using nestvm::runtime::ClassLinker;
using nestvm::runtime::ClassStatus;
using nestvm::runtime::IsClinitFailed;
using nestvm::runtime::NoteClinitFailure;
using nestvm::runtime::ObjHeader;
using nestvm::runtime::Value;
using nestvm::runtime::VArray;
using nestvm::runtime::VClass;
using nestvm::runtime::VField;
using nestvm::runtime::VMethod;
using nestvm::runtime::VObject;
using nestvm::runtime::VMState;
using nestvm::runtime::VString;

// ---- 句柄 <-> 指针位型（jobject 是不透明句柄，非裸指针）----

inline Handle ToHandle(const void* p) {
  return static_cast<Handle>(reinterpret_cast<uintptr_t>(p));
}

template <typename T>
inline T FromHandle(Handle h) {
  return reinterpret_cast<T>(static_cast<uintptr_t>(h));
}

inline JNIEnvExt* Ext(JNIEnv* env) { return static_cast<JNIEnvExt*>(env); }

// ---- Decode / Encode（docs 15.3/15.4/15.13）----

ObjHeader* DecodeObj(JNIEnvExt* e, jobject ref) {
  if (ref == nullptr) return nullptr;
  Handle h = ToHandle(ref);
  auto invalid = [&]() -> ObjHeader* {
    e->Warn("DecodeJObject: invalid reference");
    if (e->vmstate != nullptr && !e->vmstate->HasPendingException()) {
      e->vmstate->ThrowNew("Ljava/lang/IllegalArgumentException;",
                           "JNI invalid reference");
    }
    return nullptr;
  };
  switch (GetHandleKind(h)) {
    case RefKind::kLocal: {
      ObjHeader* object = e->Locals().Get(h);
      return object != nullptr ? object : invalid();
    }
    case RefKind::kGlobal: {
      ObjHeader* object = e->vm != nullptr ? e->vm->globals.Get(h) : nullptr;
      return object != nullptr ? object : invalid();
    }
    case RefKind::kWeakGlobal:
      return e->vm != nullptr ? e->vm->globals.Get(h) : nullptr;
    default:
      return invalid();
  }
}

jobject EncodeObj(JNIEnvExt* e, ObjHeader* obj) {
  if (obj == nullptr) return nullptr;
  Handle h = e->Locals().Add(obj);
  if (h == kNullHandle) {
    e->Warn("EncodeJObject: local reference table overflow");
    // JNI 耗尽语义（docs 15.12）：返 null 且抛 OutOfMemoryError——调用方按
    // ExceptionCheck 收口，不静默 null 流入后续解引用（SecNeo 回调崩溃形态）。
    if (e->vmstate != nullptr && !e->vmstate->HasPendingException()) {
      e->vmstate->ThrowNew("Ljava/lang/OutOfMemoryError;",
                           "local reference table overflow (capacity " +
                               std::to_string(kMaxLocalRefs) + ")");
    }
    return nullptr;
  }
  return FromHandle<jobject>(h);
}

VClass* DecodeClass(JNIEnvExt* e, jclass clazz) {
  // jclass 句柄指向 java.lang.Class 元对象（本 VM 中即 VClass 本体）
  return reinterpret_cast<VClass*>(DecodeObj(e, clazz));
}

// ---- 通用调用期诊断（-DNESTVM_CALL_DIAGNOSTICS=1 构建）----
// 记录 guest native 经 JNIEnv 发起的类/方法/字段
// 查找与调用，定位 VM 侧语义缺口。
#ifndef NESTVM_CALL_DIAGNOSTICS
#define NESTVM_CALL_DIAGNOSTICS 0
#endif
#if NESTVM_CALL_DIAGNOSTICS
inline std::string DiagObjDesc(JNIEnvExt* e, jobject obj) {
  ObjHeader* h = DecodeObj(e, obj);
  return (h != nullptr && h->klass != nullptr) ? h->klass->descriptor : std::string("<null>");
}
inline std::string DiagObjDesc(ObjHeader* obj) {
  return (obj != nullptr && obj->klass != nullptr)
             ? obj->klass->descriptor
             : std::string("<null>");
}
inline std::string DiagMethodDesc(const VMethod* m) {
  if (m == nullptr) return "<null-method>";
  std::string s = m->declaring != nullptr ? m->declaring->descriptor : "?";
  s += ".";
  s += m->name;
  s += "(";
  for (const auto& p : m->param_types) s += p;
  s += ")";
  s += m->return_type;
  return s;
}
// String 内容缩略（native 字符串常量/解密输入归因）
inline std::string DiagStr(ObjHeader* o, size_t max_len) {
  if (o == nullptr || o->klass == nullptr || o->klass->descriptor != "Ljava/lang/String;") {
    return "?";
  }
  std::string s = reinterpret_cast<VString*>(o)->ToModifiedUtf8();
  if (s.size() > max_len) s = s.substr(0, max_len) + "...";
  return s;
}
inline bool DiagIsStr(ObjHeader* o) {
  return o != nullptr && o->klass != nullptr && o->klass->descriptor == "Ljava/lang/String;";
}
#define NESTVM_JNI_DIAG(fn, detail)                 \
  do {                                             \
    if (NativeDiagActive()) NativeDiagLog(fn, detail); \
  } while (0)
#else
#define NESTVM_JNI_DIAG(fn, detail) ((void)0)
#endif

// ---- 窄化（8 字节元素/字段槽语义，对照 interpreter Narrow）----

enum class Narrow : uint8_t { kWord, kWide, kRef, kBool, kByte, kChar, kShort };

uint64_t NarrowRead(Narrow n, uint64_t slot) {
  switch (n) {
    case Narrow::kWide:
    case Narrow::kRef:
      return slot;
    case Narrow::kBool:
      return (slot & 0xffu) != 0 ? 1u : 0u;
    case Narrow::kByte:
      return static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(slot)));
    case Narrow::kChar:
      return slot & 0xffffu;
    case Narrow::kShort:
      return static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(slot)));
    case Narrow::kWord:
    default:
      return static_cast<uint32_t>(slot);
  }
}

uint64_t NarrowWrite(Narrow n, uint64_t bits) {
  switch (n) {
    case Narrow::kWide:
    case Narrow::kRef:
      return bits;
    case Narrow::kBool:
      return bits & 0xffu;
    case Narrow::kByte:
      return static_cast<uint64_t>(static_cast<int64_t>(static_cast<int8_t>(bits)));
    case Narrow::kChar:
      return bits & 0xffffu;
    case Narrow::kShort:
      return static_cast<uint64_t>(static_cast<int64_t>(static_cast<int16_t>(bits)));
    case Narrow::kWord:
    default:
      return static_cast<uint32_t>(bits);
  }
}

Narrow PrimNarrow(char prim) {
  switch (prim) {
    case 'Z': return Narrow::kBool;
    case 'B': return Narrow::kByte;
    case 'C': return Narrow::kChar;
    case 'S': return Narrow::kShort;
    case 'J':
    case 'D': return Narrow::kWide;
    default: return Narrow::kWord;  // I/F
  }
}

size_t PrimElemSize(char prim) {
  switch (prim) {
    case 'Z':
    case 'B': return 1;
    case 'C':
    case 'S': return 2;
    case 'J':
    case 'D': return 8;
    default: return 4;  // I/F
  }
}

inline uint64_t LoadSlot(const void* p) {
  uint64_t v;
  std::memcpy(&v, p, sizeof(v));
  return v;
}

inline void StoreSlot(void* p, uint64_t v) { std::memcpy(p, &v, sizeof(v)); }

// ---- MUTF-8 -> UTF-8 ----
// NewStringUTF 按 ART NewStringUTFVisitor：modified UTF-8（C0 80 = U+0000）、
// 常规 1-3 字节序列、历史 4 字节 UTF-8（转代理对）；非法序列 -> U+FFFD。
void Mutf8ToChars(const char* bytes, std::u16string* out) {
  const uint8_t* p = reinterpret_cast<const uint8_t*>(bytes);
  size_t i = 0;
  size_t n = std::strlen(bytes);
  while (i < n) {
    uint8_t b = p[i];
    if (b < 0x80) {
      out->push_back(static_cast<char16_t>(b));
      i++;
      continue;
    }
    if (b == 0xC0 && i + 1 < n && p[i + 1] == 0x80) {
      out->push_back(0);  // MUTF-8 内嵌 NUL
      i += 2;
      continue;
    }
    int extra;
    uint32_t cp;
    if ((b & 0xE0) == 0xC0) {
      extra = 1;
      cp = b & 0x1Fu;
    } else if ((b & 0xF0) == 0xE0) {
      extra = 2;
      cp = b & 0x0Fu;
    } else if ((b & 0xF8) == 0xF0) {
      extra = 3;  // 历史 4-byte UTF-8
      cp = b & 0x07u;
    } else {
      out->push_back(0xFFFD);
      i++;
      continue;
    }
    if (i + extra >= n) {  // 截断
      out->push_back(0xFFFD);
      i++;
      continue;
    }
    bool bad = false;
    for (int k = 1; k <= extra; k++) {
      uint8_t c = p[i + k];
      if ((c & 0xC0u) != 0x80u) {
        bad = true;
        break;
      }
      cp = (cp << 6) | (c & 0x3Fu);
    }
    if (bad) {
      out->push_back(0xFFFD);
      i++;
      continue;
    }
    i += extra + 1;
    if (cp >= 0x10000u) {
      cp -= 0x10000u;
      out->push_back(static_cast<char16_t>(0xD800u + (cp >> 10)));
      out->push_back(static_cast<char16_t>(0xDC00u + (cp & 0x3FFu)));
    } else {
      out->push_back(static_cast<char16_t>(cp));
    }
  }
}

// UTF-16 -> MUTF-8（与 VString::ToModifiedUtf8 同语义，供 JNI 字符串转换）
size_t Mutf8EncodedLength(const uint16_t* chars, size_t n) {
  size_t length = 0;
  for (size_t i = 0; i < n; i++) {
    const uint16_t c = chars[i];
    length += (c != 0 && c < 0x80) ? 1 : (c < 0x800 ? 2 : 3);
  }
  return length;
}

char* EncodeMutf8(const uint16_t* chars, size_t n, char* out) {
  char* p = out;
  for (size_t i = 0; i < n; i++) {
    const uint16_t c = chars[i];
    if (c != 0 && c < 0x80) {
      *p++ = static_cast<char>(c);
    } else if (c < 0x800) {
      *p++ = static_cast<char>(0xC0 | (c >> 6));
      *p++ = static_cast<char>(0x80 | (c & 0x3F));
    } else {
      *p++ = static_cast<char>(0xE0 | (c >> 12));
      *p++ = static_cast<char>(0x80 | ((c >> 6) & 0x3F));
      *p++ = static_cast<char>(0x80 | (c & 0x3F));
    }
  }
  return p;
}

void CharsToMutf8(const uint16_t* chars, size_t n, std::string* out) {
  out->resize(Mutf8EncodedLength(chars, n));
  if (!out->empty()) EncodeMutf8(chars, n, out->data());
}

// ---- 类初始化（对照 interpreter EnsureClassInitialized，docs 03 章 12）----

bool EnsureInitialized(JNIEnvExt* e, VClass* klass) {
  if (klass == nullptr) {
    if (e->vmstate != nullptr) e->vmstate->ThrowNew("Ljava/lang/InternalError;", "null class");
    return false;
  }
  if (klass->status == ClassStatus::kInitialized) return true;
  // 进入前已有挂起异常（native 调用 JNI 时留下的 NPE 等）：ART 不会在这种
  // 状态下跑 <clinit>；不能把调用方的旧异常当成该类 <clinit> 失败并误标
  // erroneous（实测 libnesec 探测 GetArrayLength(null) 后接 GetStaticFieldID，
  // 旧 NPE 被记到 NEDialog 头上，随后整个壳 attachBaseContext 失败）。
  if (e->vmstate != nullptr && e->vmstate->HasPendingException()) return false;
  // erroneous 语义（docs 03 章 12）：<clinit> 曾失败 -> 不再重跑（同
  // interpreter EnsureClassInitialized；重跑 = 字面量解密清单原地打转）。
  if (IsClinitFailed(e->vmstate, klass)) {
    if (e->vmstate != nullptr) {
      e->vmstate->ThrowNew("Ljava/lang/NoClassDefFoundError;",
                           klass->descriptor + " (erroneous: <clinit> previously failed)");
    }
    return false;
  }
  if (e->vmstate == nullptr || e->vmstate->linker == nullptr) return true;
  if (e->vmstate->linker->InitializeClass(klass, e->vmstate)) return true;
  if (e->vmstate->HasPendingException()) NoteClinitFailure(e->vmstate, klass);
  e->vmstate->ClearException();
  e->vmstate->ThrowNew("Ljava/lang/ExceptionInInitializerError;",
                       klass->descriptor + " <clinit> failed");
  return false;
}

// ---- ID 查找（签名 "(params)return" 精确匹配，沿继承链）----

std::string MethodSignature(const VMethod& m) {
  std::string s = "(";
  for (const auto& p : m.param_types) s += p;
  s += ")";
  s += m.return_type;
  return s;
}

// 与 JNI 签名串 "(params)return" 做零分配精确比较：GetMethodID/GetFieldID
// 在 native 绑定初始化阶段高频调用，避免每个候选方法都构造临时 std::string。
bool MethodSignatureMatches(const VMethod& m, const char* sig) {
  if (sig == nullptr || sig[0] != '(') return false;
  const char* p = sig + 1;
  const size_t sig_len = std::strlen(sig);
  const char* end = sig + sig_len;
  for (const auto& param : m.param_types) {
    if (p + param.size() > end) return false;
    if (std::memcmp(p, param.data(), param.size()) != 0) return false;
    p += param.size();
  }
  if (p >= end || *p != ')') return false;
  ++p;
  const size_t return_len = static_cast<size_t>(end - p);
  return m.return_type.size() == return_len &&
         std::memcmp(m.return_type.data(), p, return_len) == 0;
}

VMethod* FindMethodInHierarchy(VClass* klass, const char* name, const char* sig,
                                bool want_static, std::vector<VClass*>& visited) {
  if (klass == nullptr) return nullptr;
  if (std::find(visited.begin(), visited.end(), klass) != visited.end()) return nullptr;
  visited.push_back(klass);
  for (std::vector<VMethod>* list : {&klass->direct_methods, &klass->virtual_methods}) {
    for (auto& m : *list) {
      if (m.name == name && m.IsStatic() == want_static &&
          MethodSignatureMatches(m, sig)) {
        return &m;
      }
    }
  }
  // JNI GetMethodID/GetStaticMethodID 与 ART ClassLinker::FindMethod 一致：
  // 沿父类链向上，同时解析接口（含接口继承）声明的抽象/default/static 方法。
  // dex 中实现类不会重复声明接口方法，只查 super_class 会在接口方法上误报
  // NoSuchMethodError（libsgmain.so JNI_OnLoad GetMethodID(List.toArray) 实锤）。
  if (VMethod* m = FindMethodInHierarchy(klass->super_class, name, sig, want_static,
                                          visited)) {
    return m;
  }
  for (VClass* iface : klass->interfaces) {
    if (VMethod* m = FindMethodInHierarchy(iface, name, sig, want_static, visited)) {
      return m;
    }
  }
  return nullptr;
}

VMethod* FindMethod(VClass* klass, const char* name, const char* sig, bool want_static) {
  if (klass == nullptr || name == nullptr || sig == nullptr) return nullptr;
  std::vector<VClass*> visited;
  return FindMethodInHierarchy(klass, name, sig, want_static, visited);
}

VField* FindField(VClass* klass, const char* name, const char* sig, bool want_static) {
  if (klass == nullptr || name == nullptr || sig == nullptr) return nullptr;
  for (VClass* k = klass; k != nullptr; k = k->super_class) {
    for (std::vector<VField>* list : {&k->instance_fields, &k->static_fields}) {
      for (auto& f : *list) {
        if (f.name == name && f.is_static == want_static && f.type_descriptor == sig) {
          return &f;
        }
      }
    }
  }
  return nullptr;
}

// ---- 参数铺陈（jvalue / va_list -> Value；wide 一个 Value 装 64 位）----

void FillArgsVa(JNIEnvExt* e, VMethod* m, va_list ap, Value* out) {
  size_t index = 0;
  for (const auto& p : m->param_types) {
    Value v{};
    switch (p[0]) {
      case 'Z':
      case 'B':
      case 'C':
      case 'S':
      case 'I':
        v.i = va_arg(ap, jint);  // C 变参整型提升
        break;
      case 'J':
        v.l = va_arg(ap, jlong);
        break;
      case 'F': {
        jdouble d = va_arg(ap, jdouble);  // C 变参 float 提升为 double
        jfloat f = static_cast<jfloat>(d);
        uint32_t bits;
        std::memcpy(&bits, &f, sizeof(bits));
        v.i = static_cast<int32_t>(bits);
        break;
      }
      case 'D': {
        jdouble d = va_arg(ap, jdouble);
        uint64_t bits;
        std::memcpy(&bits, &d, sizeof(bits));
        v.l = static_cast<int64_t>(bits);
        break;
      }
      default: {
        jobject raw_arg = va_arg(ap, jobject);
        v.ref = DecodeObj(e, raw_arg);
        if (nestvm::runtime::ThrowProbeAllEnabled() && m != nullptr && m->declaring != nullptr &&
            m->declaring->descriptor == "Lcom/fasterxml/jackson/databind/ObjectMapper;" &&
            m->name == "readTree") {
          __android_log_print(ANDROID_LOG_INFO, "NestVmJackson",
                              "readTree va raw=%p dec=%p cls=%s", (void*)raw_arg, (void*)v.ref,
                              (v.ref && v.ref->klass) ? v.ref->klass->descriptor.c_str() : "null");
        }
        break;
      }
    }
    out[index++] = v;
  }
}

void FillArgsJValue(JNIEnvExt* e, VMethod* m, const jvalue* args, Value* out) {
  size_t index = 0;
  for (const auto& p : m->param_types) {
    Value v{};
    const jvalue& av = args[index];
    switch (p[0]) {
      case 'Z':
        v.i = av.z != 0 ? 1 : 0;
        break;
      case 'B':
        v.i = av.b;
        break;
      case 'C':
        v.i = av.c;
        break;
      case 'S':
        v.i = av.s;
        break;
      case 'I':
        v.i = av.i;
        break;
      case 'J':
        v.l = av.j;
        break;
      case 'F': {
        uint32_t bits;
        std::memcpy(&bits, &av.f, sizeof(bits));
        v.i = static_cast<int32_t>(bits);
        break;
      }
      case 'D': {
        uint64_t bits;
        std::memcpy(&bits, &av.d, sizeof(bits));
        v.l = static_cast<int64_t>(bits);
        break;
      }
      default: {
        jobject raw_arg = av.l;
        v.ref = DecodeObj(e, raw_arg);
        if (nestvm::runtime::ThrowProbeAllEnabled() && m != nullptr && m->declaring != nullptr &&
            m->declaring->descriptor == "Lcom/fasterxml/jackson/databind/ObjectMapper;" &&
            m->name == "readTree") {
          __android_log_print(ANDROID_LOG_INFO, "NestVmJackson",
                              "readTree A raw=%p dec=%p cls=%s", (void*)raw_arg, (void*)v.ref,
                              (v.ref && v.ref->klass) ? v.ref->klass->descriptor.c_str() : "null");
        }
        break;
      }
    }
    out[index++] = v;
  }
}

// JNI Call 参数栈上小数组：绝大多数签名 <=8 槽，避免每次 JNI 调用 heap vector。
struct JniArgPack {
  Value small[8];
  std::vector<Value> heap;
  Value* data = small;
  size_t count = 0;

  void Prepare(size_t n) {
    count = n;
    if (n > 8) {
      heap.resize(n);
      data = heap.data();
    } else {
      data = small;
    }
  }
  void BuildVa(JNIEnvExt* e, VMethod* m, va_list ap) {
    Prepare(m->param_types.size());
    FillArgsVa(e, m, ap, data);
  }
  void BuildJValue(JNIEnvExt* e, VMethod* m, const jvalue* args) {
    Prepare(m->param_types.size());
    FillArgsJValue(e, m, args, data);
  }
};

bool BuildArgsVa(JNIEnvExt* e, VMethod* m, va_list ap, std::vector<Value>* out) {
  out->resize(m->param_types.size());
  if (!out->empty()) FillArgsVa(e, m, ap, out->data());
  return true;
}

bool BuildArgsJValue(JNIEnvExt* e, VMethod* m, const jvalue* args, std::vector<Value>* out) {
  out->resize(m->param_types.size());
  if (!out->empty()) FillArgsJValue(e, m, args, out->data());
  return true;
}

namespace {
struct UnwindLog {
  int n = 0;
  uintptr_t pcs[20];
};
_Unwind_Reason_Code UnwindLogCb(_Unwind_Context* ctx, void* arg) {
  auto* u = static_cast<UnwindLog*>(arg);
  if (u->n < 20) {
    u->pcs[u->n++] = _Unwind_GetIP(ctx);
  }
  return _URC_NO_REASON;
}
}

static bool MyJniTraceOn() {
  static thread_local int cached = -1;
  // dynamic check (cheap enough for diagnostics)
  return NativeCurrentGuestMethod().find("MyJni") != std::string::npos;
}
#define MYJNI_TRACE(fmt, ...) do { if (MyJniTraceOn()) __android_log_print(ANDROID_LOG_INFO, "NestVmMyJni", fmt, ##__VA_ARGS__); } while (0)

// ---- 调用（docs 15.8：validate receiver -> EnsureInitialized -> invoke）----
// do_virtual=false：CallNonvirtual 语义（methodID 本体直调，跳过覆盖实现）。
// native_fn 已登记：走 native trampoline（SetEntryPointFromJni 等价桩）。

static constexpr size_t kSecCallRingCap = 128;
static thread_local std::string* g_jni_call_ring = nullptr;
static thread_local size_t g_jni_call_ring_i = 0;
static void EnsureJniCallRing() {
  if (!g_jni_call_ring) g_jni_call_ring = new std::string[kSecCallRingCap];
}
// 单槽追加上限：tail 追加条件（含 toString/get/intValue 等高频方法名）与记录写入
// 条件（VerboseDiagnostics）不同——记录未写入时 g_jni_call_ring_i 不前进，tail
// 会无限追加到同一个陈旧槽，实测单槽可涨到 1.5MB+（26 个槽合计约 40MB 常驻）。
// 按槽封顶后环总体积恒为 kSecCallRingCap * 上限，诊断形状（记录 + 返回值）不变。
constexpr size_t kSecCallRingSlotMax = 512;
static void AppendJniCallTail(const std::string& tail) {
  if (g_jni_call_ring == nullptr || tail.empty()) return;
  std::string& slot =
      g_jni_call_ring[(g_jni_call_ring_i + kSecCallRingCap - 1) % kSecCallRingCap];
  if (slot.size() >= kSecCallRingSlotMax) return;
  slot.append(tail, 0, kSecCallRingSlotMax - slot.size());
}
static bool SecTraceRingActive() {
  return (NativeCurrentGuestMethodFlags() & kNativeCurrentDoCommand) != 0;
}
static constexpr size_t kSecOpRingCap = 128;
static thread_local std::string* g_jni_op_ring = nullptr;
static thread_local size_t g_jni_op_ring_i = 0;
static bool SecTraceRingActiveForOps() {
  return (NativeCurrentGuestMethodFlags() & kNativeCurrentDoCommand) != 0;
}
static void RecordJniOpSlow(const std::string& op) {
  if (!g_jni_op_ring) g_jni_op_ring = new std::string[kSecOpRingCap];
  g_jni_op_ring[g_jni_op_ring_i++ % kSecOpRingCap] = op;
}
// 安全跟踪环仅在当前 guest native 方法属于 cL/doCommandNative 时记录；
// 用宏先判断标志再求值参数字符串，避免普通 JNI 调用白白拼接诊断文本。
#define RecordJniOp(op) \
  do { \
    if (NativeCurrentGuestMethodFlags() & kNativeCurrentSecurityTrace) { \
      RecordJniOpSlow(op); \
    } \
  } while (0)

bool InvokeJni(JNIEnvExt* e, VMethod* target, jobject receiver, const Value* args,
               size_t argc, Value* result, bool do_virtual) {
  // 返回值卫生（D2 根因面）：进门先全宽清零（Value NSDMI 约定，见 vm_types.h）。
  // CallCore 任何失败/空返回路径不得残留旧值——上一次调用的 result.l 残留
  // 会让 RetObject 把陈旧 ObjHeader* 编码成"新句柄指向错对象"。
  if (result != nullptr) result->l = 0;
  if (target != nullptr) {
    MYJNI_TRACE("invoke %s.%s recv=%p", target->declaring ? target->declaring->descriptor.c_str() : "?", target->name.c_str(), (void*)receiver);
  }
  VMState& st = *e->vmstate;
  if (nestvm::runtime::VerboseDiagnosticsEnabled()) {
    char rb[180];
    if (target == nullptr) {
      std::snprintf(rb, sizeof(rb), "<NULL methodID> recv=%p", reinterpret_cast<void*>(receiver));
      if (nestvm::runtime::ThrowProbeAllEnabled()) {
        __android_log_print(ANDROID_LOG_INFO, "NestVmNativeJni", "InvokeJni NULL methodID recv=%p",
                            reinterpret_cast<void*>(receiver));
      }
    } else {
      std::snprintf(rb, sizeof(rb), "%s.%s recv=%p",
                    target->declaring != nullptr ? target->declaring->descriptor.c_str() : "?",
                    target->name.c_str(), reinterpret_cast<void*>(receiver));
    }
    EnsureJniCallRing();
    g_jni_call_ring[g_jni_call_ring_i++ % kSecCallRingCap] = rb;
  }
  if (target == nullptr) {
    st.ThrowNew("Ljava/lang/NoSuchMethodError;", "null methodID");
    return false;
  }
  if (nestvm::runtime::ThrowProbeAllEnabled() && target->declaring != nullptr &&
      target->declaring->descriptor == "Ljava/lang/String;" && target->name == "intern") {
    ObjHeader* in_recv = receiver != nullptr ? DecodeObj(e, receiver) : nullptr;
    std::string istr;
    if (in_recv != nullptr && in_recv->klass != nullptr && in_recv->klass->descriptor == "Ljava/lang/String;") {
      VString* vs = reinterpret_cast<VString*>(in_recv);
      for (int32_t ci = 0; ci < vs->length && ci < 80; ++ci) {
        char16_t ch = vs->chars()[ci];
        istr.push_back(ch < 128 ? static_cast<char>(ch) : '?');
      }
      __android_log_print(ANDROID_LOG_INFO, "NestVmIntern", "intern recv=%p len=%d \"%s\"",
                          (void*)receiver, vs->length, istr.c_str());
    } else {
      __android_log_print(ANDROID_LOG_INFO, "NestVmIntern", "intern recv=%p obj=%p cls=%s",
                          (void*)receiver, (void*)in_recv,
                          in_recv && in_recv->klass ? in_recv->klass->descriptor.c_str() : "null");
    }
  }
  if (!target->IsStatic()) {
    ObjHeader* recv = DecodeObj(e, receiver);
    if (recv == nullptr) {
#if NESTVM_CALL_DIAGNOSTICS
      static std::atomic<int> null_recv_logs{0};
      if (null_recv_logs.fetch_add(1) < 64) {
        char hb[32];
        std::snprintf(hb, sizeof(hb), "0x%llx",
                      static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(receiver)));
        NativeDiagRecord(std::string("NULL-RECV ") + DiagMethodDesc(target) + " handle=" + hb +
                         " slot=[" + e->Locals().DescribeHandle(ToHandle(receiver)) + "]");
        NativeDiagDumpRing("null receiver");
        __android_log_print(ANDROID_LOG_INFO, "NestVmNativeJni",
                            "InvokeJni null receiver: %s handle=%p diag=%d native=%s slot=[%s]",
                            DiagMethodDesc(target).c_str(),
                            reinterpret_cast<void*>(receiver),
                            NativeDiagDepth(),
                            NativeDiagCurrentNative().c_str(),
                            e->Locals().DescribeHandle(ToHandle(receiver)).c_str());
      }
#endif
      if (nestvm::runtime::ThrowProbeAllEnabled()) {
        __android_log_print(ANDROID_LOG_INFO, "NestVmNativeJni",
                            "InvokeJni null receiver: %s.%s handle=%p from_native=%s",
                            target->declaring != nullptr ? target->declaring->descriptor.c_str() : "?",
                            target->name.c_str(), reinterpret_cast<void*>(receiver),
                            NativeCurrentGuestMethod().c_str());
        if (g_jni_call_ring != nullptr) {
          for (int ri = 0; ri < 12; ++ri) {
            const std::string& rs = g_jni_call_ring[(g_jni_call_ring_i + kSecCallRingCap - 1 - ri) % kSecCallRingCap];
            if (!rs.empty()) {
              __android_log_print(ANDROID_LOG_INFO, "NestVmNativeJni", "  jni_prev[%d] %s", ri, rs.c_str());
            }
          }
        }
        {
          std::string sdump = DumpSecneoRing();
          size_t pos = 0;
          while (pos < sdump.size()) {
            size_t nl = sdump.find('\n', pos);
            if (nl == std::string::npos) nl = sdump.size();
            __android_log_print(ANDROID_LOG_INFO, "NestVmNativeJni", "%s", sdump.substr(pos, nl - pos).c_str());
            pos = nl + 1;
          }
        }
        if (g_jni_op_ring != nullptr) {
          for (int ri = 0; ri < 32; ++ri) {
            const std::string& rs = g_jni_op_ring[(g_jni_op_ring_i + kSecOpRingCap - 1 - ri) % kSecOpRingCap];
            if (!rs.empty()) {
              __android_log_print(ANDROID_LOG_INFO, "NestVmNativeJni", "  jop_prev[%d] %s", ri, rs.c_str());
            }
          }
        }
        UnwindLog ul{};
        _Unwind_Backtrace(UnwindLogCb, &ul);
        for (int ui = 0; ui < ul.n && ui < 15; ++ui) {
          Dl_info di{};
          dladdr(reinterpret_cast<void*>(ul.pcs[ui]), &di);
          __android_log_print(ANDROID_LOG_INFO, "NestVmNativeJni", "  bt%d pc=0x%lx off=0x%lx f=%s s=%s",
                              ui, (unsigned long)ul.pcs[ui],
                              (unsigned long)(di.dli_fbase ? (char*)ul.pcs[ui] - (char*)di.dli_fbase : 0),
                              di.dli_fname ? di.dli_fname : "?",
                              di.dli_sname ? di.dli_sname : "?");
        }
      }
      nestvm::runtime::ThrowNullPointerException(st, "JNI call on null");
      return false;
    }
    if (recv->klass == nullptr) {
      st.ThrowNew("Ljava/lang/InternalError;", "receiver has no class");
      return false;
    }
    // Call<Type>Method：虚派发（direct 直调；对照 DoCall virtual/interface）
    if (do_virtual && !target->IsDirect()) {
      VMethod* impl = nullptr;
      const uint64_t linker_id = st.linker != nullptr ? st.linker->InstanceId() : 0;
      struct JniDispatchEntry {
        uint64_t linker = 0;
        const VClass* rk = nullptr;
        const VMethod* rm = nullptr;
        VMethod* impl = nullptr;
      };
      static thread_local JniDispatchEntry tl_jni_dispatch[256];
      const size_t slot =
          ((reinterpret_cast<uintptr_t>(recv->klass) >> 4) ^
           (reinterpret_cast<uintptr_t>(target) >> 4)) & 255;
      JniDispatchEntry& tle = tl_jni_dispatch[slot];
      if (tle.linker == linker_id && tle.rk == recv->klass && tle.rm == target) {
        impl = tle.impl;
      } else {
        impl = recv->klass->FindInterfaceImpl(target);
        if (impl != nullptr) {
          tle.linker = linker_id;
          tle.rk = recv->klass;
          tle.rm = target;
          tle.impl = impl;
        }
      }
      if (impl == nullptr) {
        st.ThrowNew("Ljava/lang/NoSuchMethodError;", target->name);
        return false;
      }
      target = impl;
    }
    if (target->JniNativeFn() != nullptr) {
      return InvokeNativeTrampoline(e, target, recv, args, argc, result);
    }
    if ((target->access_flags & 0x100u) != 0 && !target->HasCode()) {
      // guest native（.so 内 guest ARM64 实现）由 trampoline 解析并派发；
      // 未登记时 trampoline 自身抛 UnsatisfiedLinkError。
      return InvokeNativeTrampoline(e, target, recv, args, argc, result);
    }
    if (!EnsureInitialized(e, target->declaring)) return false;
    Value full_small[9];
    std::vector<Value> full_heap;
    Value* full = full_small;
    if (argc + 1 > 9) {
      full_heap.resize(argc + 1);
      full = full_heap.data();
    }
    full[0].ref = recv;
    if (argc != 0) std::memcpy(full + 1, args, argc * sizeof(Value));
    const bool log_jackson = nestvm::runtime::ThrowProbeAllEnabled() && target->declaring != nullptr &&
        target->declaring->descriptor.find("fasterxml/jackson/databind/ObjectMapper;") != std::string::npos &&
        (target->name == "readTree" || target->name == "readValue" || target->name == "writeValueAsString");
    if (log_jackson) {
      std::string argstr = "null";
      if (argc > 0 && args[0].ref != nullptr && args[0].ref->klass != nullptr) {
        argstr = args[0].ref->klass->descriptor;
        if (argstr == "Ljava/lang/String;") {
          VString* vs = reinterpret_cast<VString*>(args[0].ref);
          std::string utf;
          for (int32_t ci = 0; ci < vs->length && ci < 160; ++ci) {
            char16_t ch = vs->chars()[ci];
            utf.push_back(ch < 128 ? static_cast<char>(ch) : '?');
          }
          argstr = "String(len=" + std::to_string(vs->length) + ",\"" + utf + "\")";
        }
      }
      std::string sig = "(";
      for (const auto& pt : target->param_types) sig += pt;
      sig += ")" + target->return_type;
      __android_log_print(ANDROID_LOG_INFO, "NestVmJackson", "call %s%s argc=%zu arg0=%s",
                          target->name.c_str(), sig.c_str(), argc, argstr.c_str());
    }
    bool ok = nestvm::runtime::InvokeMethod(st, target, full, argc + 1, result);
    if (ok && result != nullptr &&
        (SecTraceRingActive() || target->name == "getPackageCodePath" ||
         target->name == "getAbsolutePath" || target->name == "getFilesDir" ||
         target->name == "intValue" || target->name == "get" || target->name == "toString" ||
         target->name == "booleanValue" || target->name == "toArray")) {
      std::string tail = " -> ";
      const bool ref_ret = !target->return_type.empty() &&
                           (target->return_type[0] == 'L' || target->return_type[0] == '[');
      if (ref_ret && result->ref != nullptr && result->ref->klass != nullptr) {
        const std::string& d = result->ref->klass->descriptor;
        if (d == "Ljava/lang/String;") {
          std::string v = reinterpret_cast<VString*>(result->ref)->ToModifiedUtf8();
          if (v.size() > 180) v.resize(180);
          tail += "\"" + v + "\"";
        } else {
          tail += d;
        }
      } else if (ref_ret) {
        tail += "null";
      } else {
        tail += "val=" + std::to_string(result->l);
      }
      EnsureJniCallRing();
      AppendJniCallTail(tail);
    }
    if (log_jackson) {
      __android_log_print(ANDROID_LOG_INFO, "NestVmJackson", "ret %s ok=%d res=%p cls=%s pending=%s msg=%s",
                          target->name.c_str(), ok ? 1 : 0, result ? (void*)result->ref : nullptr,
                          (result && result->ref && result->ref->klass) ? result->ref->klass->descriptor.c_str() : "null",
                          st.pending_exception && st.pending_exception->klass ? st.pending_exception->klass->descriptor.c_str() : "none",
                          st.pending_exception ? JacksonDiagMessage(st.pending_exception).c_str() : "");
    }
    return ok;
  }
  if (target->JniNativeFn() != nullptr) {
    return InvokeNativeTrampoline(e, target, nullptr, args, argc, result);
  }
  if ((target->access_flags & 0x100u) != 0 && !target->HasCode()) {
    return InvokeNativeTrampoline(e, target, nullptr, args, argc, result);
  }
  if (!EnsureInitialized(e, target->declaring)) return false;
  return nestvm::runtime::InvokeMethod(st, target, args, argc, result);
}

// ---- 返回值转换（object -> local ref；异常保留在 Guest Thread）----

jobject RetObject(JNIEnvExt* e, const Value& r) {
  jobject h = EncodeObj(e, reinterpret_cast<ObjHeader*>(static_cast<uintptr_t>(r.l)));
  if (nestvm::runtime::ThrowProbeAllEnabled() && r.ref != nullptr && r.ref->klass != nullptr &&
      r.ref->klass->descriptor == "Lcom/fasterxml/jackson/databind/node/ObjectNode;") {
    __android_log_print(ANDROID_LOG_INFO, "NestVmJackson", "RetObject ObjectNode handle=%p live?",
                        (void*)h);
  }
#if NESTVM_CALL_DIAGNOSTICS
  if (NativeDiagActive() && h != nullptr) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "0x%llx",
                  static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(h)));
    NESTVM_JNI_DIAG("RetObject",
                   std::string("handle ") + buf + " cls=" +
                       ((r.ref != nullptr && r.ref->klass != nullptr)
                            ? r.ref->klass->descriptor
                            : std::string("null")));
  }
#endif
  return h;
}
jint RetInt(const Value& r) { return static_cast<jint>(r.l); }
jboolean RetBoolean(const Value& r) { return (r.l & 0xffu) != 0 ? JNI_TRUE : JNI_FALSE; }
jbyte RetByte(const Value& r) { return static_cast<jbyte>(r.l); }
jchar RetChar(const Value& r) { return static_cast<jchar>(r.l & 0xffffu); }
jshort RetShort(const Value& r) { return static_cast<jshort>(r.l); }
jlong RetLong(const Value& r) { return static_cast<jlong>(r.l); }
jfloat RetFloat(const Value& r) {
  uint32_t bits = static_cast<uint32_t>(r.l);
  jfloat out;
  std::memcpy(&out, &bits, sizeof(out));
  return out;
}
jdouble RetDouble(const Value& r) {
  uint64_t bits = static_cast<uint64_t>(r.l);
  jdouble out;
  std::memcpy(&out, &bits, sizeof(out));
  return out;
}

// ---- 对象分配（String 特判 -> AllocEmptyString 语义，docs 15.5/28.3）----

VObject* AllocInstance(JNIEnvExt* e, VClass* klass) {
  if (klass->descriptor == "Ljava/lang/String;") {
    // AllocObject(String) -> AllocEmptyString：直接给空 VString
    VString* s = e->vmstate->linker->AllocString(std::u16string_view());
    return reinterpret_cast<VObject*>(s);
  }
  return e->vmstate->linker->AllocObject(klass);
}

// ---- 字段槽（8 字节槽语义与 core 一致）----

uint8_t* InstanceSlot(JNIEnvExt* e, jobject obj, VField* f) {
  ObjHeader* o = DecodeObj(e, obj);
  if (o == nullptr) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmJniNullField",
                        "obj=null field=%s.%s", f->declaring ? f->declaring->descriptor.c_str() : "?",
                        f->name.c_str());
    nestvm::runtime::ThrowNullPointerException(*e->vmstate, "JNI field access on null");
    return nullptr;
  }
  return static_cast<VObject*>(o)->field_data() + f->offset;
}

Value* StaticSlot(JNIEnvExt* e, VField* f) {
  if (!EnsureInitialized(e, f->declaring)) return nullptr;
  VClass* decl = f->declaring;
  if (decl == nullptr || f->offset >= decl->static_storage.size()) {
    e->vmstate->ThrowNew("Ljava/lang/NoSuchFieldError;", f->name + " static storage missing");
    return nullptr;
  }
  return &decl->static_storage[f->offset];
}

// static final 写入 EnsureModifiable（docs 15.7）
bool EnsureModifiable(JNIEnvExt* e, VField* f) {
  if (f->is_static && (f->access_flags & 0x10u) != 0) {  // kAccFinal
    e->vmstate->ThrowNew("Ljava/lang/IllegalAccessError;",
                         "Illegal static final field write: " + f->name);
    return false;
  }
  return true;
}

// ---- 数组槽助手（元素按原生宽度紧凑排布）----

VArray* DecodeArray(JNIEnvExt* e, jarray arr, const char* what) {
  ObjHeader* o = DecodeObj(e, arr);
  if (o == nullptr) {
    nestvm::runtime::ThrowNullPointerException(*e->vmstate, std::string(what) + " on null");
    return nullptr;
  }
  return static_cast<VArray*>(o);
}

bool CheckRegion(JNIEnvExt* e, VArray* arr, jsize start, jsize len) {
  if (start < 0 || len < 0 || start > arr->length || len > arr->length - start) {
    nestvm::runtime::ThrowArrayIndexOutOfBoundsException(*e->vmstate, start + len, arr->length);
    return false;
  }
  return true;
}

// 宿主 JNI 临时缓冲（Get<Type>ArrayElements / GetStringChars / GetStringUTFChars）
// 的尾部保护区。guest 原生代码在真实 bionic 上拿到的数组/字符串缓冲位于 ART
// 对象内部，末尾通常有对齐填充；少数代码会按 SIMD 宽度或结构体大小多写几个
// 字节。原先精确 malloc(n)+1，任何越界 1 字节都会踩坏相邻 Scudo chunk 头，
// 导致宿主 FinalizerDaemon/任意线程随机 abort（tombstone 已抓到 X509 chunk
// header corrupted）。这里统一多分配 64B 保护区并填充哨兵，释放时校验并打点，
// 既避免宿主堆被踩坏，又能定位是哪个 JNI 调用越界。
constexpr size_t kHostJniOverrunGuard = 64;
constexpr uint8_t kHostJniGuardByte = 0x5Au;

inline void FillHostJniGuard(void* buffer, size_t used) {
  std::memset(static_cast<uint8_t*>(buffer) + used, kHostJniGuardByte,
              kHostJniOverrunGuard);
}

inline void CheckHostJniGuard(const void* buffer, size_t used, const char* what,
                              size_t logical_len, size_t elem_size) {
  const auto* bytes = static_cast<const uint8_t*>(buffer) + used;
  for (size_t i = 0; i < kHostJniOverrunGuard; ++i) {
    if (bytes[i] != kHostJniGuardByte) {
      __android_log_print(
          ANDROID_LOG_ERROR, "NestVmJniGuard",
          "host buffer overrun what=%s len=%zu elem=%zu first=%zu off=%zu "
          "value=0x%02x method=%s",
          what, logical_len, elem_size, i, used + i, bytes[i],
          NativeCurrentGuestMethod().c_str());
      return;
    }
  }
}

template <typename T, Narrow K>
T* GetArrayElementsT(JNIEnvExt* e, VArray* arr, jboolean* isCopy) {
  (void)e;
  (void)K;
  if (isCopy != nullptr) *isCopy = JNI_TRUE;
  size_t n = static_cast<size_t>(arr->length);
  const size_t alloc_size = n * sizeof(T) + 1;
  T* buf = static_cast<T*>(
      std::malloc(alloc_size + kHostJniOverrunGuard));  // +1：0 长度可判非空
  if (buf == nullptr) return nullptr;
  FillHostJniGuard(buf, alloc_size);
  nestvm::mem::RegisterHostAccessibleRange(
      reinterpret_cast<uintptr_t>(buf), alloc_size);
  if (n != 0) std::memcpy(buf, arr->data(), n * sizeof(T));
  return buf;
}

template <typename T, Narrow K>
void ReleaseArrayElementsT(VArray* arr, T* elems, jint mode) {
  (void)K;
  if (elems == nullptr) return;
  const size_t n = static_cast<size_t>(arr->length);
  const size_t used = n * sizeof(T) + 1;
  if (arr->length > 0) {
    if (mode != JNI_ABORT) {
      std::memcpy(arr->data(), elems, n * sizeof(T));
    }
    if (mode != JNI_COMMIT) {
      CheckHostJniGuard(elems, used, "array-elements", n, sizeof(T));
    }
  }
  if (mode != JNI_COMMIT) {
    nestvm::mem::UnregisterHostAccessibleRange(reinterpret_cast<uintptr_t>(elems));
    std::free(elems);
  }
}

template <typename T, Narrow K>
void GetArrayRegionT(JNIEnvExt* e, VArray* arr, jsize start, jsize len, T* buf) {
  (void)K;
  if (!CheckRegion(e, arr, start, len)) return;
  if (len != 0) {
    std::memcpy(buf, arr->data() + static_cast<size_t>(start) * sizeof(T),
                static_cast<size_t>(len) * sizeof(T));
  }
}

template <typename T, Narrow K>
void SetArrayRegionT(JNIEnvExt* e, VArray* arr, jsize start, jsize len, const T* buf) {
  (void)K;
  if (!CheckRegion(e, arr, start, len)) return;
  if (len != 0) {
    std::memcpy(arr->data() + static_cast<size_t>(start) * sizeof(T), buf,
                static_cast<size_t>(len) * sizeof(T));
  }
}

template <char Prim>
jarray NewPrimArray(JNIEnvExt* e, jsize length) {
  if (length < 0) {
    e->vmstate->ThrowNew("Ljava/lang/NegativeArraySizeException;", std::to_string(length));
    return nullptr;
  }
  ClassLinker* linker = e->vmstate->linker;
  VClass* comp = linker->PrimitiveClass(Prim);
  VClass* ac = (comp != nullptr) ? linker->FindArrayClass(comp) : nullptr;
  VArray* arr = (ac != nullptr) ? linker->AllocArray(ac, length) : nullptr;
  if (arr == nullptr) {
    nestvm::runtime::ThrowOutOfMemoryError(*e->vmstate, "NewArray");
    return nullptr;
  }
  return FromHandle<jarray>(e->Locals().Add(arr));
}

// ---- 异常对象 detailMessage（对照 exception.cc SetDetailMessage）----

void SetDetailMessage(JNIEnvExt* e, ObjHeader* ex, const char* msg) {
  if (ex == nullptr || msg == nullptr || ex->klass == nullptr) return;
  for (VClass* k = ex->klass; k != nullptr; k = k->super_class) {
    for (auto& f : k->instance_fields) {
      if (f.name == "detailMessage") {
        std::u16string chars;
        for (const char* p = msg; *p != 0; p++) {
          chars.push_back(static_cast<char16_t>(static_cast<unsigned char>(*p)));
        }
        VString* s = e->vmstate->linker->AllocString(chars);
        ObjHeader** slot = reinterpret_cast<ObjHeader**>(static_cast<VObject*>(ex)->field_data() +
                                                        f.offset);
        *slot = reinterpret_cast<ObjHeader*>(s);
        return;
      }
    }
  }
}

// =====================================================================
// JNIEnv 函数表实现
// =====================================================================

jint JniGetVersion(JNIEnv*) { return JNI_VERSION_1_6; }

jclass JniDefineClass(JNIEnv* env, const char*, jobject, const jbyte*, jsize) {
  // docs 15.6 / jni_internal.cc:707-710：不支持，log warning + nullptr
  std::fprintf(stderr, "WARNING: JNI DefineClass is not supported\n");
  (void)env;
  return nullptr;
}

jclass JniFindClass(JNIEnv* env, const char* name) {
  MYJNI_TRACE("FindClass %s", name ? name : "null");
  JNIEnvExt* e = Ext(env);
  if (name == nullptr) return nullptr;
  // docs 15.6 / jni_internal.cc:712-729：NormalizeJniClassDescriptor +
  // GetClassLoader 优先级（override -> 当前帧声明类 loader -> system -> boot）
  std::string desc = NormalizeJniClassDescriptor(name);
  VClass* k = e->vmstate->linker->FindClass(GetEffectiveClassLoader(e), desc);
#if defined(__ANDROID__)
  static std::atomic<int> fc_logs{0};
  if (::nestvm::runtime::VerboseDiagnosticsEnabled() &&
      fc_logs.fetch_add(1) < 160) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmFindClassCall", "%s -> %s",
                        name != nullptr ? name : "(null)",
                        k != nullptr ? "ok" : "FAIL");
  }
#endif
  RecordJniOp("FindClass " + desc + (k != nullptr ? " OK" : " FAIL"));
#if NESTVM_CALL_DIAGNOSTICS
  { std::string d = desc; d += k != nullptr ? " ok" : " FAIL"; NESTVM_JNI_DIAG("FindClass", d); }
#endif
  if (k == nullptr) {
    e->vmstate->ThrowNew("Ljava/lang/NoClassDefFoundError;", name);
    return nullptr;
  }
  return FromHandle<jclass>(e->Locals().Add(reinterpret_cast<ObjHeader*>(k)));
}

jclass JniGetSuperclass(JNIEnv* env, jclass clazz) {
  JNIEnvExt* e = Ext(env);
  VClass* k = DecodeClass(e, clazz);
  if (k == nullptr) return nullptr;
  if (k->IsInterface()) return nullptr;  // docs 15.5：interface ? null : super
  if (k->super_class == nullptr) return nullptr;
  return FromHandle<jclass>(e->Locals().Add(reinterpret_cast<ObjHeader*>(k->super_class)));
}

jboolean JniIsAssignableFrom(JNIEnv* env, jclass clazz1, jclass clazz2) {
  JNIEnvExt* e = Ext(env);
  VClass* c1 = DecodeClass(e, clazz1);
  VClass* c2 = DecodeClass(e, clazz2);
  if (c1 == nullptr || c2 == nullptr) return JNI_FALSE;  // jni_internal.cc:782-785
  // ART：java_class1 应可安全转换为 java_class2（jni_internal.cc:780-789）
  return c2->IsAssignableFrom(c1) ? JNI_TRUE : JNI_FALSE;
}

jint JniThrow(JNIEnv* env, jthrowable obj) {
  JNIEnvExt* e = Ext(env);
  ObjHeader* ex = DecodeObj(e, obj);
  RecordJniOp(std::string("Throw ") + (ex && ex->klass ? ex->klass->descriptor : "null"));
  if (ex == nullptr) {
    e->vmstate->ThrowNew("Ljava/lang/NullPointerException;", "throw null");
    return JNI_ERR;
  }
  e->vmstate->Throw(ex);
  return 0;
}

jint JniThrowNew(JNIEnv* env, jclass clazz, const char* msg) {
  JNIEnvExt* e = Ext(env);
  VClass* k = DecodeClass(e, clazz);
  RecordJniOp(std::string("ThrowNew ") + (k ? k->descriptor : "?") + " msg=" + (msg ? msg : "null"));
  if (k == nullptr) {
    e->vmstate->ThrowNew("Ljava/lang/NullPointerException;", "ThrowNew null class");
    return JNI_ERR;
  }
  VObject* ex = e->vmstate->linker->AllocObject(k);
  if (ex == nullptr) {
    nestvm::runtime::ThrowOutOfMemoryError(*e->vmstate, "ThrowNew");
    return JNI_ERR;
  }
  SetDetailMessage(e, ex, msg != nullptr ? msg : "");
#if NESTVM_CALL_DIAGNOSTICS
  if (NativeDiagActive()) {
    Dl_info di{};
    void* ra = __builtin_return_address(0);
    const char* fname = "?";
    unsigned long long foff = 0;
    if (ra != nullptr && dladdr(ra, &di) != 0 && di.dli_fbase != nullptr) {
      if (di.dli_fname != nullptr) fname = di.dli_fname;
      foff = static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(ra) -
                                             reinterpret_cast<uintptr_t>(di.dli_fbase));
    }
    char where[256];
    std::snprintf(where, sizeof(where), " from %s+0x%llx", fname, foff);
    std::string d = k->descriptor + " \"" + (msg != nullptr ? msg : "") + "\"" + where;
    NESTVM_JNI_DIAG("ThrowNew", d);
  }
#endif
  e->vmstate->Throw(ex);
  return 0;
}

jthrowable JniExceptionOccurred(JNIEnv* env) {
  JNIEnvExt* e = Ext(env);
  return FromHandle<jthrowable>(
      e->Locals().Add(e->vmstate->pending_exception));  // null -> kNullHandle
}

jboolean JniExceptionCheck(JNIEnv* env) {
  jboolean r = Ext(env)->vmstate->HasPendingException() ? JNI_TRUE : JNI_FALSE;
  RecordJniOp(std::string("ExceptionCheck=") + (r ? "true" : "false"));
  return r;
}

void JniExceptionDescribe(JNIEnv* env) {
  JNIEnvExt* e = Ext(env);
  ObjHeader* ex = e->vmstate->pending_exception;
  if (ex == nullptr) return;
  const char* cls = (ex->klass != nullptr) ? ex->klass->descriptor.c_str() : "<unknown>";
  // detailMessage
  std::string msg;
  if (ex->klass != nullptr) {
    for (VClass* k = ex->klass; k != nullptr && msg.empty(); k = k->super_class) {
      for (auto& f : k->instance_fields) {
        if (f.name == "detailMessage") {
          ObjHeader* s =
              *reinterpret_cast<ObjHeader**>(static_cast<VObject*>(ex)->field_data() + f.offset);
          if (s != nullptr) msg = static_cast<VString*>(s)->ToModifiedUtf8();
          break;
        }
      }
    }
  }
  std::fprintf(stderr, "Exception: %s: %s\n", cls, msg.c_str());
}

void JniExceptionClear(JNIEnv* env) { Ext(env)->vmstate->ClearException(); }

void JniFatalError(JNIEnv* env, const char* msg) {
  (void)env;
  std::fprintf(stderr, "FATAL ERROR: %s\n", msg != nullptr ? msg : "(null)");
  std::fflush(stderr);
  std::abort();
}

jint JniPushLocalFrame(JNIEnv* env, jint capacity) {
  JNIEnvExt* e = Ext(env);
#if NESTVM_CALL_DIAGNOSTICS
  NESTVM_JNI_DIAG("PushLocalFrame",
                 "cap=" + std::to_string(capacity) + " depth=" +
                     std::to_string(e->Locals().frame_depth()) + " native=" +
                     NativeDiagCurrentNative());
#endif
  // docs 15.12：容量核算（不足返回 JNI_ERR，不入帧）
  if (!e->Locals().EnsureCapacity(capacity)) {
    e->Warn("PushLocalFrame: insufficient local reference capacity");
    return JNI_ERR;
  }
  e->Locals().PushFrame();
  return 0;
}

jobject JniPopLocalFrame(JNIEnv* env, jobject result) {
  JNIEnvExt* e = Ext(env);
#if NESTVM_CALL_DIAGNOSTICS
  NESTVM_JNI_DIAG("PopLocalFrame",
                 "depth=" + std::to_string(e->Locals().frame_depth()) + " native=" +
                     NativeDiagCurrentNative());
#endif
  ObjHeader* survivor = DecodeObj(e, result);  // 解码后随帧释放
  if (!e->Locals().PopFrame()) {
    e->Warn("PopLocalFrame: unbalanced pop");
    return nullptr;
  }
  return EncodeObj(e, survivor);  // survivor 转外层 frame 的 local reference
}

jobject JniNewGlobalRef(JNIEnv* env, jobject obj) {
  JNIEnvExt* e = Ext(env);
  ObjHeader* o = DecodeObj(e, obj);
  if (o == nullptr) return nullptr;
  return FromHandle<jobject>(e->vm->globals.Add(o));
}

void JniDeleteGlobalRef(JNIEnv* env, jobject obj) {
  JNIEnvExt* e = Ext(env);
  if (obj == nullptr) return;
  if (!e->vm->globals.Remove(ToHandle(obj))) e->Warn("DeleteGlobalRef: stale reference");
}

void JniDeleteLocalRef(JNIEnv* env, jobject obj) {
  JNIEnvExt* e = Ext(env);
  if (obj == nullptr) return;
  // docs 15.15：非当前 frame 的 entry no-op + WARNING，不抛异常
  if (!e->Locals().Remove(ToHandle(obj))) e->Warn("DeleteLocalRef: not in current frame");
}

jboolean JniIsSameObject(JNIEnv* env, jobject a, jobject b) {
  JNIEnvExt* e = Ext(env);
  return DecodeObj(e, a) == DecodeObj(e, b) ? JNI_TRUE : JNI_FALSE;
}

jobject JniNewLocalRef(JNIEnv* env, jobject ref) {
  JNIEnvExt* e = Ext(env);
  ObjHeader* o = DecodeObj(e, ref);  // weak -> read barrier/weak clear check（15.15）
  return EncodeObj(e, o);
}

jint JniEnsureLocalCapacity(JNIEnv* env, jint capacity) {
  // docs 15.12：真实容量核算（kMaxLocalRefs 余量）
  JNIEnvExt* e = Ext(env);
  if (!e->Locals().EnsureCapacity(capacity)) {
    e->Warn("EnsureLocalCapacity: insufficient local reference capacity");
    return JNI_ERR;
  }
  return 0;
}

jobject JniAllocObject(JNIEnv* env, jclass clazz) {
  JNIEnvExt* e = Ext(env);
  VClass* k = DecodeClass(e, clazz);
  if (k == nullptr) {
    nestvm::runtime::ThrowNullPointerException(*e->vmstate, "AllocObject null class");
    return nullptr;
  }
  if (!EnsureInitialized(e, k)) return nullptr;
  VObject* obj = AllocInstance(e, k);
  if (obj == nullptr) {
    nestvm::runtime::ThrowOutOfMemoryError(*e->vmstate, "AllocObject");
    return nullptr;
  }
  return EncodeObj(e, obj);
}

jobject NewObjectCommon(JNIEnvExt* e, jclass clazz, jmethodID methodID,
                        const std::vector<Value>& vargs) {
  VClass* k = DecodeClass(e, clazz);
  if (nestvm::runtime::ThrowProbeAllEnabled()) {
    static std::atomic<int> noc_cnt{0};
    if (noc_cnt.fetch_add(1) < 120) {
      VMethod* cm = DecodeMethodId(methodID);
      __android_log_print(ANDROID_LOG_INFO, "NestVmNewObjDbg",
                          "NewObjectCommon clazz=%p decoded=%s ctor=%s.%s argc=%zu pending=%s msg=%s",
                          (void*)clazz, k ? k->descriptor.c_str() : "NULL",
                          cm && cm->declaring ? cm->declaring->descriptor.c_str() : "?",
                          cm ? cm->name.c_str() : "?", vargs.size(),
                          e->vmstate->pending_exception && e->vmstate->pending_exception->klass
                              ? e->vmstate->pending_exception->klass->descriptor.c_str() : "none",
                          e->vmstate->pending_exception ? JacksonDiagMessage(e->vmstate->pending_exception).c_str() : "");
    }
  }
  if (k == nullptr) {
    nestvm::runtime::ThrowNullPointerException(*e->vmstate, "NewObject null class");
    return nullptr;
  }
  if (!EnsureInitialized(e, k)) return nullptr;
  VMethod* ctor = DecodeMethodId(methodID);
  {
    std::string nd = "NewObject " + k->descriptor + " ctor=" + (ctor ? std::string(ctor->name) : std::string("?")) + " argc=" + std::to_string(vargs.size());
    for (size_t ai = 0; ai < vargs.size() && ai < 4; ++ai) {
      const bool ref_arg = ctor != nullptr && ai < ctor->param_types.size() &&
                           !ctor->param_types[ai].empty() &&
                           (ctor->param_types[ai][0] == 'L' || ctor->param_types[ai][0] == '[');
      if (!ref_arg) {
        nd += " a" + std::to_string(ai) + "=#";
        int32_t iv = 0;
        std::memcpy(&iv, &vargs[ai].l, sizeof(iv));
        nd += std::to_string(iv);
        continue;
      }
      ObjHeader* ao = vargs[ai].ref;
      if (ao && ao->klass) {
        nd += " a" + std::to_string(ai) + "=" + ao->klass->descriptor;
        if (ao->klass->descriptor == "Ljava/lang/String;") {
          std::string sv = reinterpret_cast<VString*>(ao)->ToModifiedUtf8();
          if (sv.size() > 60) sv.resize(60);
          nd += "(\"" + sv + "\")";
        }
      } else {
        nd += " a" + std::to_string(ai) + "=null";
      }
    }
    RecordJniOp(nd);
  }
  // String 构造面：ART 中 <init> 是真实构造器，JNI NewObject 与解释器同语义；
  // 本 VM 的 String 为 VString 布局、<init> 是骨架，直调 InvokeMethod 只会得到
  // 空串（加固 native new String(byte[]) 重建字符串常量的失败根因）。统一由
  // StringFactory 规则生成内容。
  if (ctor != nullptr && k->descriptor == "Ljava/lang/String;" &&
      ctor->declaring != nullptr &&
      ctor->declaring->descriptor == "Ljava/lang/String;") {
    std::string strsig = "(";
    for (const auto& pt : ctor->param_types) strsig += pt;
    strsig += ")V";
    std::string argdesc;
    for (const auto& av : vargs) {
      ObjHeader* ar = av.ref;
      argdesc += (ar && ar->klass ? ar->klass->descriptor : "null");
      argdesc += ",";
    }
    VString* made = nullptr;
    bool made_ok = nestvm::runtime::BuildJniStringCtor(*e->vmstate, ctor, vargs.data(), vargs.size(),
                                            &made);
    if (nestvm::runtime::ThrowProbeAllEnabled()) {
      static std::atomic<int> ncs_cnt{0};
      if (ncs_cnt.fetch_add(1) < 60)
      __android_log_print(ANDROID_LOG_INFO, "NestVmJniNewStr",
                          "new String%s ok=%d args=[%s] pending=%s msg=%s",
                          strsig.c_str(), made_ok ? 1 : 0, argdesc.c_str(),
                          e->vmstate->pending_exception ? e->vmstate->pending_exception->klass->descriptor.c_str() : "none",
                          e->vmstate->pending_exception ? JacksonDiagMessage(e->vmstate->pending_exception).c_str() : "");
      if (made_ok && made != nullptr) {
        std::string utf;
        for (int32_t ci = 0; ci < made->length && ci < 80; ++ci) {
          char16_t ch = made->chars()[ci];
          utf.push_back(ch < 128 ? static_cast<char>(ch) : '?');
        }
        __android_log_print(ANDROID_LOG_INFO, "NestVmJniNewStr", "  str len=%d \"%s\"", made->length, utf.c_str());
      }
    }
    if (!made_ok) {
      return nullptr;  // pending exception
    }
#if NESTVM_CALL_DIAGNOSTICS
    if (NativeDiagActive()) {
      NESTVM_JNI_DIAG("NewObjectString",
                     "value=\"" + DiagStr(reinterpret_cast<ObjHeader*>(made), 64) + "\"");
    }
#endif
    return EncodeObj(e, made);
  }
  VObject* obj = AllocInstance(e, k);  // String -> 空 VString（AllocEmptyString 语义）
  if (obj == nullptr) {
    nestvm::runtime::ThrowOutOfMemoryError(*e->vmstate, "NewObject");
    return nullptr;
  }
#if NESTVM_CALL_DIAGNOSTICS
  NESTVM_JNI_DIAG("NewObject", DiagMethodDesc(ctor));
  // 加固 native 经 new String(byte[]) 重建字符串常量；记录字节内容，
  // 判定空串来自 native 侧常量还是 VM String.<init>([B) 语义缺口。
  if (NativeDiagActive() && ctor != nullptr && ctor->declaring != nullptr &&
      ctor->declaring->descriptor == "Ljava/lang/String;" && ctor->name == "<init>" &&
      !vargs.empty() && vargs[0].ref != nullptr && vargs[0].ref->klass != nullptr &&
      vargs[0].ref->klass->descriptor == "[B") {
    VArray* arr = reinterpret_cast<VArray*>(vargs[0].ref);
    std::string d = "len=" + std::to_string(arr->length) + " [";
    for (int i = 0; i < arr->length && i < 48; i++) {
      char b[4];
      std::snprintf(b, sizeof(b), "%02x", static_cast<unsigned>(arr->data()[i]));
      d += b;
    }
    d += "]";
    NESTVM_JNI_DIAG("NewStringFromBytes", d);
  }
#endif
  if (ctor != nullptr) {
    std::vector<Value> args;
    args.reserve(vargs.size() + 1);
    Value rv{};
    rv.ref = obj;
    args.push_back(rv);
    args.insert(args.end(), vargs.begin(), vargs.end());
    Value dummy{};
    if (ctor->JniNativeFn() != nullptr) {
      if (!InvokeNativeTrampoline(e, ctor, obj, vargs.data(), vargs.size(), &dummy)) return nullptr;
    } else if (!nestvm::runtime::InvokeMethod(*e->vmstate, ctor, args.data(), args.size(), &dummy)) {
      RecordJniOp("NewObject ctor THREW " + std::string(e->vmstate->pending_exception && e->vmstate->pending_exception->klass ? e->vmstate->pending_exception->klass->descriptor : "?"));
      return nullptr;
    }
  }
  {
    std::string nd = "NewObject -> " + k->descriptor;
    for (const auto& f : k->instance_fields) {
      if (f.type_descriptor == "I" && (f.name == "a" || f.name == "code" || f.name == "errorCode")) {
        int32_t fv = 0; std::memcpy(&fv, obj->field_data() + f.offset, sizeof(fv));
        nd += " " + f.name + "=" + std::to_string(fv);
      }
    }
    RecordJniOp(nd);
  }
#if NESTVM_CALL_DIAGNOSTICS
  if (NativeDiagActive() && k->descriptor == "Ljava/lang/String;") {
    NESTVM_JNI_DIAG("NewObjectString", "value=\"" +
                                          DiagStr(reinterpret_cast<ObjHeader*>(obj), 64) + "\"");
  }
#endif
  return EncodeObj(e, obj);
}

jobject JniNewObject(JNIEnv* env, jclass clazz, jmethodID methodID, ...) {
  JNIEnvExt* e = Ext(env);
  VMethod* ctor = DecodeMethodId(methodID);
  std::vector<Value> args;
  if (ctor != nullptr) {
    va_list ap;
    va_start(ap, methodID);
    BuildArgsVa(e, ctor, ap, &args);
    va_end(ap);
  }
  return NewObjectCommon(e, clazz, methodID, args);
}

jobject JniNewObjectV(JNIEnv* env, jclass clazz, jmethodID methodID, va_list args) {
  JNIEnvExt* e = Ext(env);
  VMethod* ctor = DecodeMethodId(methodID);
  std::vector<Value> vargs;
  if (ctor != nullptr) BuildArgsVa(e, ctor, args, &vargs);
  return NewObjectCommon(e, clazz, methodID, vargs);
}

jobject JniNewObjectA(JNIEnv* env, jclass clazz, jmethodID methodID, const jvalue* args) {
  JNIEnvExt* e = Ext(env);
  VMethod* ctor = DecodeMethodId(methodID);
  std::vector<Value> vargs;
  if (ctor != nullptr) BuildArgsJValue(e, ctor, args, &vargs);
  return NewObjectCommon(e, clazz, methodID, vargs);
}

jclass JniGetObjectClass(JNIEnv* env, jobject obj) {
  JNIEnvExt* e = Ext(env);
  ObjHeader* o = DecodeObj(e, obj);
  if (o == nullptr) {
    nestvm::runtime::ThrowNullPointerException(*e->vmstate, "GetObjectClass null");
    return nullptr;
  }
  RecordJniOp("GetObjectClass " + (o->klass ? std::string(o->klass->descriptor) : std::string("?")));
  return FromHandle<jclass>(e->Locals().Add(reinterpret_cast<ObjHeader*>(o->klass)));
}

jboolean JniIsInstanceOf(JNIEnv* env, jobject obj, jclass clazz) {
  JNIEnvExt* e = Ext(env);
  ObjHeader* o = DecodeObj(e, obj);
  if (o == nullptr) return JNI_TRUE;  // docs 15.5
  VClass* k = DecodeClass(e, clazz);
  if (k == nullptr || o->klass == nullptr) return JNI_FALSE;
  return k->IsAssignableFrom(o->klass) ? JNI_TRUE : JNI_FALSE;
}

jmethodID JniGetMethodID(JNIEnv* env, jclass clazz, const char* name, const char* sig) {
  JNIEnvExt* e = Ext(env);
  VClass* k = DecodeClass(e, clazz);
  if (k == nullptr || !EnsureInitialized(e, k)) return nullptr;
  VMethod* m = FindMethod(k, name, sig, /*want_static=*/false);
  if (k->descriptor.find("gmap/glyph") != std::string::npos) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmGlyphField",
                        "GetMethodID %s.%s%s -> %d", k->descriptor.c_str(),
                        name ? name : "?", sig ? sig : "?", m ? 1 : 0);
  }
  RecordJniOp("GetMethodID " + k->descriptor + "." + (name ? name : "?") + (sig ? sig : "?") + (m ? " OK" : " FAIL"));
#if NESTVM_CALL_DIAGNOSTICS
  {
    std::string d = k->descriptor + " " + (name != nullptr ? name : "?") +
                    (sig != nullptr ? sig : "?") + (m != nullptr ? " ok" : " FAIL");
    NESTVM_JNI_DIAG("GetMethodID", d);
  }
#endif
  if (m == nullptr) {
    e->vmstate->ThrowNew("Ljava/lang/NoSuchMethodError;",
                         std::string("No virtual method ") + (name != nullptr ? name : "") +
                             (sig != nullptr ? sig : "") + " in class " + k->descriptor);
    return nullptr;
  }
  return EncodeMethodId(m);
}

jmethodID JniGetStaticMethodID(JNIEnv* env, jclass clazz, const char* name, const char* sig) {
  JNIEnvExt* e = Ext(env);
  VClass* k = DecodeClass(e, clazz);
  if (k == nullptr || !EnsureInitialized(e, k)) return nullptr;
  VMethod* m = FindMethod(k, name, sig, /*want_static=*/true);
  if (k->descriptor.find("gmap/glyph") != std::string::npos) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmGlyphField",
                        "GetStaticMethodID %s.%s%s -> %d", k->descriptor.c_str(),
                        name ? name : "?", sig ? sig : "?", m ? 1 : 0);
  }
#if NESTVM_CALL_DIAGNOSTICS
  {
    std::string d = k->descriptor + " " + (name != nullptr ? name : "?") +
                    (sig != nullptr ? sig : "?") + (m != nullptr ? " ok" : " FAIL");
    NESTVM_JNI_DIAG("GetStaticMethodID", d);
  }
#endif
  if (m == nullptr) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmJniField",
                        "GetStaticMethodID FAIL %s.%s %s caller=%s",
                        k->descriptor.c_str(), name ? name : "?", sig ? sig : "?",
                        NativeCurrentGuestMethod().c_str());
    e->vmstate->ThrowNew("Ljava/lang/NoSuchMethodError;",
                         std::string("No static method ") + (name != nullptr ? name : "") +
                             (sig != nullptr ? sig : "") + " in class " + k->descriptor);
    return nullptr;
  }
  if (k != nullptr && (k->descriptor.find("DexFile") != std::string::npos ||
                       k->descriptor.find("ClassLoader") != std::string::npos)) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmJniField",
                        "GetStaticMethodID OK %s.%s %s caller=%s",
                        k->descriptor.c_str(), name ? name : "?", sig ? sig : "?",
                        NativeCurrentGuestMethod().c_str());
  }
  return EncodeMethodId(m);
}

// ---- Call 族共核 ----
bool CallCore(JNIEnvExt* e, jobject obj, jmethodID methodID, const Value* args,
              size_t argc, Value* result, bool do_virtual) {
  VMethod* m = DecodeMethodId(methodID);
#if NESTVM_CALL_DIAGNOSTICS
  if (NativeDiagActive()) {
    std::string d = DiagMethodDesc(m);
    d += " recv=";
    d += DiagObjDesc(e, obj);
    ObjHeader* ro = DecodeObj(e, obj);
    if (DiagIsStr(ro)) d += " \"" + DiagStr(ro, 64) + "\"";
    // 仅引用型形参可解引用（int/float 形参的联合体低半槽不是指针）。
    for (size_t i = 0; i < argc && i < 2 && m != nullptr &&
                       i < m->param_types.size();
         i++) {
      const std::string& pt = m->param_types[i];
      if ((pt[0] == 'L' || pt[0] == '[') && args[i].ref != nullptr &&
          DiagIsStr(args[i].ref)) {
        d += " arg" + std::to_string(i) + "=\"" + DiagStr(args[i].ref, 64) + "\"";
      }
    }
    NESTVM_JNI_DIAG(do_virtual ? "Call" : "CallNonvirtual", d);
  }
#endif
  bool ok = InvokeJni(e, m, obj, args, argc, result, do_virtual);
  if (ok && m != nullptr && result != nullptr &&
      (SecTraceRingActive() || m->name == "getPackageCodePath" ||
       m->name == "getAbsolutePath" || m->name == "getFilesDir" ||
       m->name == "intValue" || m->name == "get" || m->name == "toString" ||
       m->name == "booleanValue" || m->name == "toArray")) {
    std::string tail = " -> ";
    if (m->return_type == "Ljava/lang/String;") {
      if (result->ref != nullptr && result->ref->klass != nullptr &&
          result->ref->klass->descriptor == "Ljava/lang/String;") {
        std::string v = reinterpret_cast<VString*>(result->ref)->ToModifiedUtf8();
        if (v.size() > 180) v.resize(180);
        tail += "\"" + v + "\"";
      } else {
        tail += "null";
      }
    } else if (m->return_type == "Ljava/io/File;") {
      tail += (result->ref != nullptr && result->ref->klass != nullptr) ? result->ref->klass->descriptor : "null";
    } else {
      tail += "val=" + std::to_string(result->l);
    }
    EnsureJniCallRing();
    AppendJniCallTail(tail);
  }
#if NESTVM_CALL_DIAGNOSTICS
  if (NativeDiagActive()) {
    std::string d = DiagMethodDesc(m);
    const bool ref_ret =
        m != nullptr && !m->return_type.empty() &&
        (m->return_type[0] == 'L' || m->return_type[0] == '[');
    if (!ok) {
      d += " THREW";
    } else if (ref_ret && DiagIsStr(result->ref)) {
      d += " ret=\"" + DiagStr(result->ref, 64) + "\"";
    } else if (ref_ret && result->ref != nullptr && result->ref->klass != nullptr) {
      d += " retcls=" + result->ref->klass->descriptor;
    } else {
      d += " ret=null";
    }
    NESTVM_JNI_DIAG("ret", d);
  }
#endif
  return ok;
}

// Call 族宏（虚派发）：FailRet = 失败（异常挂起）返回值；RetExpr = 成功返回值表达式
#define DEFINE_CALL_FAMILY(Name, RetType, FailRet, RetExpr)                                    \
  RetType JniCall##Name##Method(JNIEnv* env, jobject obj, jmethodID mid, ...) {                \
    JNIEnvExt* e = Ext(env);                                                                   \
    VMethod* m = DecodeMethodId(mid);                                                          \
    JniArgPack args;                                                                           \
    if (m != nullptr) {                                                                        \
      va_list ap;                                                                              \
      va_start(ap, mid);                                                                       \
      args.BuildVa(e, m, ap);                                                                  \
      va_end(ap);                                                                              \
    }                                                                                          \
    Value result{};                                                                            \
    if (!CallCore(e, obj, mid, args.data, args.count, &result, true)) return (FailRet);        \
    return (RetExpr);                                                                          \
  }                                                                                            \
  RetType JniCall##Name##MethodV(JNIEnv* env, jobject obj, jmethodID mid, va_list args) {      \
    JNIEnvExt* e = Ext(env);                                                                   \
    VMethod* m = DecodeMethodId(mid);                                                          \
    JniArgPack pack;                                                                           \
    if (m != nullptr) pack.BuildVa(e, m, args);                                                \
    Value result{};                                                                            \
    if (!CallCore(e, obj, mid, pack.data, pack.count, &result, true)) return (FailRet);        \
    return (RetExpr);                                                                          \
  }                                                                                            \
  RetType JniCall##Name##MethodA(JNIEnv* env, jobject obj, jmethodID mid, const jvalue* args) { \
    JNIEnvExt* e = Ext(env);                                                                   \
    VMethod* m = DecodeMethodId(mid);                                                          \
    JniArgPack pack;                                                                           \
    if (m != nullptr) pack.BuildJValue(e, m, args);                                            \
    Value result{};                                                                            \
    if (!CallCore(e, obj, mid, pack.data, pack.count, &result, true)) return (FailRet);        \
    return (RetExpr);                                                                          \
  }

// CallNonvirtual 族宏（methodID 本体直调，无虚派发）
#define DEFINE_CALL_NONVIRTUAL_FAMILY(Name, RetType, FailRet, RetExpr)                         \
  RetType JniCallNonvirtual##Name##Method(JNIEnv* env, jobject obj, jclass, jmethodID mid,     \
                                          ...) {                                               \
    JNIEnvExt* e = Ext(env);                                                                   \
    VMethod* m = DecodeMethodId(mid);                                                          \
    JniArgPack args;                                                                           \
    if (m != nullptr) {                                                                        \
      va_list ap;                                                                              \
      va_start(ap, mid);                                                                       \
      args.BuildVa(e, m, ap);                                                                  \
      va_end(ap);                                                                              \
    }                                                                                          \
    Value result{};                                                                            \
    if (!CallCore(e, obj, mid, args.data, args.count, &result, false)) return (FailRet);       \
    return (RetExpr);                                                                          \
  }                                                                                            \
  RetType JniCallNonvirtual##Name##MethodV(JNIEnv* env, jobject obj, jclass, jmethodID mid,    \
                                           va_list args) {                                     \
    JNIEnvExt* e = Ext(env);                                                                   \
    VMethod* m = DecodeMethodId(mid);                                                          \
    JniArgPack pack;                                                                           \
    if (m != nullptr) pack.BuildVa(e, m, args);                                                \
    Value result{};                                                                            \
    if (!CallCore(e, obj, mid, pack.data, pack.count, &result, false)) return (FailRet);       \
    return (RetExpr);                                                                          \
  }                                                                                            \
  RetType JniCallNonvirtual##Name##MethodA(JNIEnv* env, jobject obj, jclass, jmethodID mid,    \
                                           const jvalue* args) {                               \
    JNIEnvExt* e = Ext(env);                                                                   \
    VMethod* m = DecodeMethodId(mid);                                                          \
    JniArgPack pack;                                                                           \
    if (m != nullptr) pack.BuildJValue(e, m, args);                                            \
    Value result{};                                                                            \
    if (!CallCore(e, obj, mid, pack.data, pack.count, &result, false)) return (FailRet);       \
    return (RetExpr);                                                                          \
  }

namespace {
void TraceGlyphJniCall(const VMethod* m, bool ok, const Value* result) {
  if (m == nullptr || m->declaring == nullptr) return;
  const std::string& d = m->declaring->descriptor;
  if (d.find("lyph") == std::string::npos && d.find("Glyph") == std::string::npos) return;
  static std::atomic<int> glyph_n{0};
  if (glyph_n.fetch_add(1) >= 60) return;
  const char* rdesc = (result != nullptr && result->ref != nullptr &&
                       result->ref->klass != nullptr)
                          ? result->ref->klass->descriptor.c_str()
                          : "null";
  __android_log_print(ANDROID_LOG_INFO, "NestVmGlyph",
                      "jni %s.%s ok=%d ret=%s", d.c_str(), m->name.c_str(),
                      ok ? 1 : 0, rdesc);
}
}  // namespace

// 静态 Call 族共核（receiver 忽略）
bool CallStaticCore(JNIEnvExt* e, jmethodID methodID, const Value* args,
                    size_t argc, Value* result) {
  VMethod* m = DecodeMethodId(methodID);
#if NESTVM_CALL_DIAGNOSTICS
  if (NativeDiagActive()) {
    std::string d = DiagMethodDesc(m);
    for (size_t i = 0; i < argc && i < 2 && m != nullptr &&
                       i < m->param_types.size();
         i++) {
      const std::string& pt = m->param_types[i];
      if ((pt[0] == 'L' || pt[0] == '[') && args[i].ref != nullptr &&
          DiagIsStr(args[i].ref)) {
        d += " arg" + std::to_string(i) + "=\"" + DiagStr(args[i].ref, 64) + "\"";
      }
    }
    NESTVM_JNI_DIAG("CallStatic", d);
  }
#endif
  bool ok = InvokeJni(e, m, nullptr, args, argc, result, false);
  TraceGlyphJniCall(m, ok, result);
#if NESTVM_CALL_DIAGNOSTICS
  if (NativeDiagActive()) {
    std::string d = DiagMethodDesc(m);
    const bool ref_ret =
        m != nullptr && !m->return_type.empty() &&
        (m->return_type[0] == 'L' || m->return_type[0] == '[');
    if (!ok) {
      d += " THREW";
    } else if (ref_ret && DiagIsStr(result->ref)) {
      d += " ret=\"" + DiagStr(result->ref, 64) + "\"";
    } else if (ref_ret && result->ref != nullptr && result->ref->klass != nullptr) {
      d += " retcls=" + result->ref->klass->descriptor;
    } else {
      d += " ret=null";
    }
    NESTVM_JNI_DIAG("ret", d);
  }
#endif
  return ok;
}

#define DEFINE_CALL_STATIC_FAMILY(Name, RetType, FailRet, RetExpr)                              \
  RetType JniCallStatic##Name##Method(JNIEnv* env, jclass, jmethodID mid, ...) {                \
    JNIEnvExt* e = Ext(env);                                                                    \
    VMethod* m = DecodeMethodId(mid);                                                           \
    JniArgPack args;                                                                            \
    if (m != nullptr) {                                                                         \
      va_list ap;                                                                               \
      va_start(ap, mid);                                                                        \
      args.BuildVa(e, m, ap);                                                                   \
      va_end(ap);                                                                               \
    }                                                                                           \
    Value result{};                                                                             \
    if (!CallStaticCore(e, mid, args.data, args.count, &result)) return (FailRet);              \
    return (RetExpr);                                                                           \
  }                                                                                             \
  RetType JniCallStatic##Name##MethodV(JNIEnv* env, jclass, jmethodID mid, va_list args) {      \
    JNIEnvExt* e = Ext(env);                                                                    \
    VMethod* m = DecodeMethodId(mid);                                                           \
    JniArgPack pack;                                                                            \
    if (m != nullptr) pack.BuildVa(e, m, args);                                                 \
    Value result{};                                                                             \
    if (!CallStaticCore(e, mid, pack.data, pack.count, &result)) return (FailRet);              \
    return (RetExpr);                                                                           \
  }                                                                                             \
  RetType JniCallStatic##Name##MethodA(JNIEnv* env, jclass, jmethodID mid, const jvalue* args) { \
    JNIEnvExt* e = Ext(env);                                                                    \
    VMethod* m = DecodeMethodId(mid);                                                           \
    JniArgPack pack;                                                                            \
    if (m != nullptr) pack.BuildJValue(e, m, args);                                             \
    Value result{};                                                                             \
    if (!CallStaticCore(e, mid, pack.data, pack.count, &result)) return (FailRet);              \
    return (RetExpr);                                                                           \
  }

// 全 9 返回类型族 + Void（Object/Boolean/Byte/Char/Short/Int/Long/Float/Double/Void）
#define DEFINE_ALL_CALL_FAMILIES(Prefix, Macro)                    \
  Macro(Object, jobject, nullptr, RetObject(e, result))            \
  Macro(Boolean, jboolean, JNI_FALSE, RetBoolean(result))          \
  Macro(Byte, jbyte, 0, RetByte(result))                           \
  Macro(Char, jchar, 0, RetChar(result))                           \
  Macro(Short, jshort, 0, RetShort(result))                        \
  Macro(Int, jint, 0, RetInt(result))                              \
  Macro(Long, jlong, 0, RetLong(result))                           \
  Macro(Float, jfloat, 0, RetFloat(result))                        \
  Macro(Double, jdouble, 0, RetDouble(result))                     \
  Macro(Void, void, (void) 0, (void) result)

DEFINE_ALL_CALL_FAMILIES(Call, DEFINE_CALL_FAMILY)
DEFINE_ALL_CALL_FAMILIES(CallNonvirtual, DEFINE_CALL_NONVIRTUAL_FAMILY)
DEFINE_ALL_CALL_FAMILIES(CallStatic, DEFINE_CALL_STATIC_FAMILY)

// ---- 字段 ----

jfieldID JniGetFieldID(JNIEnv* env, jclass clazz, const char* name, const char* sig) {
  MYJNI_TRACE("GetFieldID %s %s", name ? name : "null", sig ? sig : "null");
  JNIEnvExt* e = Ext(env);
  VClass* k = DecodeClass(e, clazz);
  if (k == nullptr || !EnsureInitialized(e, k)) return nullptr;
  VField* f = FindField(k, name, sig, /*want_static=*/false);
  if (f == nullptr && sig != nullptr) {
    // 部分 native 库省略对象类型签名的结尾 ';'（如 "Ljava/lang/String"）。
    // 精确匹配失败后按补全描述符再试一次，兼容这类实际 APK。
    std::string s(sig);
    if (!s.empty() && s.back() != ';' && (s[0] == 'L' || s[0] == '[')) {
      std::string fixed = s + ";";
      f = FindField(k, name, fixed.c_str(), /*want_static=*/false);
    }
  }
  RecordJniOp("GetFieldID " + k->descriptor + "." + (name ? name : "?") + (sig ? sig : "?") + (f ? " OK" : " FAIL"));
#if NESTVM_CALL_DIAGNOSTICS
  {
    std::string d = k->descriptor + " " + (name != nullptr ? name : "?") +
                    (sig != nullptr ? sig : "?") + (f != nullptr ? " ok" : " FAIL");
    NESTVM_JNI_DIAG("GetFieldID", d);
  }
#endif
  if (f == nullptr) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmJniField",
                        "GetFieldID FAIL %s.%s %s caller=%s", k->descriptor.c_str(),
                        name ? name : "?", sig ? sig : "?", NativeCurrentGuestMethod().c_str());
    e->vmstate->ThrowNew("Ljava/lang/NoSuchFieldError;",
                         std::string(name != nullptr ? name : "") + " " +
                             std::string(sig != nullptr ? sig : ""));
    return nullptr;
  }
  if (name != nullptr && (std::string(name) == "pathList" || std::string(name) == "dexElements" ||
                          std::string(name) == "dexFile" || std::string(name) == "mCookie" ||
                          std::string(name) == "mInternalCookie")) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmJniField", "GetFieldID OK %s.%s %s -> off=%d",
                        k->descriptor.c_str(), name, sig ? sig : "?", f->offset);
  }
  if (k != nullptr && k->descriptor.find("gmap/glyph") != std::string::npos) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmGlyphField",
                        "GetFieldID %s.%s:%s -> %d", k->descriptor.c_str(),
                        name ? name : "?", sig ? sig : "?", f ? 1 : 0);
  }
  return EncodeFieldId(f);
}

// 对象字段（引用 = 完整指针）
jobject JniGetObjectField(JNIEnv* env, jobject obj, jfieldID fid) {
  MYJNI_TRACE("GetObjectField obj=%p fid=%p", (void*)obj, (void*)fid);
  JNIEnvExt* e = Ext(env);
  VField* f = DecodeFieldId(fid);
  uint8_t* slot = (f != nullptr) ? InstanceSlot(e, obj, f) : nullptr;
  if (slot == nullptr) {
#if NESTVM_CALL_DIAGNOSTICS
    NESTVM_JNI_DIAG("GetObjectField-fail",
                   DiagObjDesc(e, obj) + " fieldID=" +
                       (f != nullptr ? f->name : std::string("<invalid>")));
#endif
    return nullptr;
  }
  ObjHeader* value =
      reinterpret_cast<ObjHeader*>(static_cast<uintptr_t>(LoadSlot(slot)));
  if (f != nullptr && (f->name == "pathList" || f->name == "dexElements" ||
                       f->name == "dexFile" || f->name == "mCookie" ||
                       f->name == "mInternalCookie")) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmJniField",
                        "GetObjectField %s.%s -> %p cls=%s", f->declaring ? f->declaring->descriptor.c_str() : "?",
                        f->name.c_str(), (void*)value,
                        value && value->klass ? value->klass->descriptor.c_str() : "null");
  }
  RecordJniOp("GetObjectField " + (f ? std::string(f->name) : std::string("?")) + " -> " + (value && value->klass ? std::string(value->klass->descriptor) : std::string("null")));
#if NESTVM_CALL_DIAGNOSTICS
  NESTVM_JNI_DIAG("GetObjectField",
                 DiagObjDesc(e, obj) + " " +
                     (f != nullptr ? f->name : std::string("?")) + "=" +
                     DiagObjDesc(value));
#endif
  if (f != nullptr && f->declaring != nullptr &&
      (f->declaring->descriptor.find("gmap/glyph") != std::string::npos ||
       (obj != nullptr && DecodeObj(e, obj) != nullptr &&
        DecodeObj(e, obj)->klass != nullptr &&
        DecodeObj(e, obj)->klass->descriptor.find("gmap/glyph") != std::string::npos))) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmGlyphField",
                        "GetObjectField %s.%s -> %p cls=%s", f->declaring->descriptor.c_str(),
                        f->name.c_str(), (void*)value,
                        value && value->klass ? value->klass->descriptor.c_str() : "null");
  }
  jobject field_handle = EncodeObj(e, value);
  if (nestvm::runtime::ThrowProbeAllEnabled() &&
      NativeCurrentGuestMethod().find("cL") != std::string::npos) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmJniField",
                        "GetObjectField self=%s.%s -> %p cls=%s",
                        obj != nullptr && DecodeObj(e, obj) != nullptr && DecodeObj(e, obj)->klass != nullptr
                            ? DecodeObj(e, obj)->klass->descriptor.c_str() : "?",
                        f != nullptr ? f->name.c_str() : "?",
                        (void*)field_handle,
                        value != nullptr && value->klass != nullptr ? value->klass->descriptor.c_str() : "null");
  }
  return field_handle;
}

void JniSetObjectField(JNIEnv* env, jobject obj, jfieldID fid, jobject value) {
  MYJNI_TRACE("SetObjectField obj=%p fid=%p val=%p", (void*)obj, (void*)fid, (void*)value);
  JNIEnvExt* e = Ext(env);
  VField* f = DecodeFieldId(fid);
  uint8_t* slot = (f != nullptr) ? InstanceSlot(e, obj, f) : nullptr;
  if (slot == nullptr) {
#if NESTVM_CALL_DIAGNOSTICS
    NESTVM_JNI_DIAG("SetObjectField-fail",
                   DiagObjDesc(e, obj) + " fieldID=" +
                       (f != nullptr ? f->name : std::string("<invalid>")));
#endif
    return;
  }
  ObjHeader* decoded = DecodeObj(e, value);
  if (f != nullptr && (f->name == "pathList" || f->name == "dexElements" ||
                       f->name == "dexFile" || f->name == "mCookie" ||
                       f->name == "mInternalCookie")) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmJniField",
                        "SetObjectField %s.%s <- %p cls=%s", f->declaring ? f->declaring->descriptor.c_str() : "?",
                        f->name.c_str(), (void*)decoded,
                        decoded && decoded->klass ? decoded->klass->descriptor.c_str() : "null");
  }
#if NESTVM_CALL_DIAGNOSTICS
  NESTVM_JNI_DIAG("SetObjectField",
                 DiagObjDesc(e, obj) + " " +
                     (f != nullptr ? f->name : std::string("?")) + "=" +
                     DiagObjDesc(decoded));
#endif
  StoreSlot(slot, static_cast<uint64_t>(reinterpret_cast<uintptr_t>(decoded)));
  if (f != nullptr && f->declaring != nullptr &&
      f->declaring->descriptor == "Ldalvik/system/DexPathList;" && f->name == "dexElements") {
    SyncDexPathListElements(*e->vmstate, static_cast<VObject*>(DecodeObj(e, obj)));
  }
}

// 窄类型字段（Boolean/Byte/Char/Short：8 字节槽低半位型，与 Narrow 一致）
jboolean JniGetBooleanField(JNIEnv* env, jobject obj, jfieldID fid) {
  JNIEnvExt* e = Ext(env);
  VField* f = DecodeFieldId(fid);
  uint8_t* slot = (f != nullptr) ? InstanceSlot(e, obj, f) : nullptr;
  jboolean r = slot == nullptr ? JNI_FALSE : ((LoadSlot(slot) & 0xffu) != 0 ? JNI_TRUE : JNI_FALSE);
  if (f != nullptr && f->declaring != nullptr &&
      f->declaring->descriptor.find("gmap/glyph") != std::string::npos) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmGlyphField", "GetBooleanField %s.%s -> %d",
                        f->declaring->descriptor.c_str(), f->name.c_str(), (int)r);
  }
  RecordJniOp("GetBooleanField " + (f ? std::string(f->name) : std::string("?")) + " -> " + (r ? "true" : "false"));
  return r;
}
void JniSetBooleanField(JNIEnv* env, jobject obj, jfieldID fid, jboolean v) {
  JNIEnvExt* e = Ext(env);
  VField* f = DecodeFieldId(fid);
  uint8_t* slot = (f != nullptr) ? InstanceSlot(e, obj, f) : nullptr;
  if (slot != nullptr) StoreSlot(slot, NarrowWrite(Narrow::kBool, v));
}
jbyte JniGetByteField(JNIEnv* env, jobject obj, jfieldID fid) {
  JNIEnvExt* e = Ext(env);
  VField* f = DecodeFieldId(fid);
  uint8_t* slot = (f != nullptr) ? InstanceSlot(e, obj, f) : nullptr;
  return slot == nullptr ? 0 : static_cast<jbyte>(NarrowRead(Narrow::kByte, LoadSlot(slot)));
}
void JniSetByteField(JNIEnv* env, jobject obj, jfieldID fid, jbyte v) {
  JNIEnvExt* e = Ext(env);
  VField* f = DecodeFieldId(fid);
  uint8_t* slot = (f != nullptr) ? InstanceSlot(e, obj, f) : nullptr;
  if (slot != nullptr) StoreSlot(slot, NarrowWrite(Narrow::kByte, static_cast<uint8_t>(v)));
}
jchar JniGetCharField(JNIEnv* env, jobject obj, jfieldID fid) {
  JNIEnvExt* e = Ext(env);
  VField* f = DecodeFieldId(fid);
  uint8_t* slot = (f != nullptr) ? InstanceSlot(e, obj, f) : nullptr;
  return slot == nullptr ? 0 : static_cast<jchar>(LoadSlot(slot) & 0xffffu);
}
void JniSetCharField(JNIEnv* env, jobject obj, jfieldID fid, jchar v) {
  JNIEnvExt* e = Ext(env);
  VField* f = DecodeFieldId(fid);
  uint8_t* slot = (f != nullptr) ? InstanceSlot(e, obj, f) : nullptr;
  if (slot != nullptr) StoreSlot(slot, NarrowWrite(Narrow::kChar, v));
}
jshort JniGetShortField(JNIEnv* env, jobject obj, jfieldID fid) {
  JNIEnvExt* e = Ext(env);
  VField* f = DecodeFieldId(fid);
  uint8_t* slot = (f != nullptr) ? InstanceSlot(e, obj, f) : nullptr;
  return slot == nullptr ? 0 : static_cast<jshort>(NarrowRead(Narrow::kShort, LoadSlot(slot)));
}
void JniSetShortField(JNIEnv* env, jobject obj, jfieldID fid, jshort v) {
  JNIEnvExt* e = Ext(env);
  VField* f = DecodeFieldId(fid);
  uint8_t* slot = (f != nullptr) ? InstanceSlot(e, obj, f) : nullptr;
  if (slot != nullptr) StoreSlot(slot, NarrowWrite(Narrow::kShort, static_cast<uint16_t>(v)));
}

// 整/浮点字段（8 字节槽：Int 取低 32，Long/Double 全 64，Float 低 32 位型）
jint JniGetIntField(JNIEnv* env, jobject obj, jfieldID fid) {
  JNIEnvExt* e = Ext(env);
  VField* f = DecodeFieldId(fid);
  uint8_t* slot = (f != nullptr) ? InstanceSlot(e, obj, f) : nullptr;
  jint r = slot == nullptr ? 0 : static_cast<jint>(LoadSlot(slot));
  if (f != nullptr && f->declaring != nullptr &&
      f->declaring->descriptor.find("gmap/glyph") != std::string::npos) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmGlyphField", "GetIntField %s.%s -> %d",
                        f->declaring->descriptor.c_str(), f->name.c_str(), (int)r);
  }
  RecordJniOp("GetIntField " + (f ? std::string(f->name) : std::string("?")) + " -> " + std::to_string(r));
  return r;
}
void JniSetIntField(JNIEnv* env, jobject obj, jfieldID fid, jint v) {
  JNIEnvExt* e = Ext(env);
  VField* f = DecodeFieldId(fid);
  uint8_t* slot = (f != nullptr) ? InstanceSlot(e, obj, f) : nullptr;
  if (slot != nullptr) StoreSlot(slot, static_cast<uint32_t>(v));
}
jlong JniGetLongField(JNIEnv* env, jobject obj, jfieldID fid) {
  JNIEnvExt* e = Ext(env);
  VField* f = DecodeFieldId(fid);
  uint8_t* slot = (f != nullptr) ? InstanceSlot(e, obj, f) : nullptr;
  jlong r = slot == nullptr ? 0 : static_cast<jlong>(LoadSlot(slot));
  RecordJniOp("GetLongField " + (f ? std::string(f->name) : std::string("?")) + " -> " + std::to_string(r));
  return r;
}
void JniSetLongField(JNIEnv* env, jobject obj, jfieldID fid, jlong v) {
  JNIEnvExt* e = Ext(env);
  VField* f = DecodeFieldId(fid);
  uint8_t* slot = (f != nullptr) ? InstanceSlot(e, obj, f) : nullptr;
  if (slot != nullptr) StoreSlot(slot, static_cast<uint64_t>(v));
}
jfloat JniGetFloatField(JNIEnv* env, jobject obj, jfieldID fid) {
  JNIEnvExt* e = Ext(env);
  VField* f = DecodeFieldId(fid);
  uint8_t* slot = (f != nullptr) ? InstanceSlot(e, obj, f) : nullptr;
  if (slot == nullptr) return 0.0f;
  uint32_t bits = static_cast<uint32_t>(LoadSlot(slot));
  jfloat out;
  std::memcpy(&out, &bits, sizeof(out));
  return out;
}
void JniSetFloatField(JNIEnv* env, jobject obj, jfieldID fid, jfloat v) {
  JNIEnvExt* e = Ext(env);
  VField* f = DecodeFieldId(fid);
  uint8_t* slot = (f != nullptr) ? InstanceSlot(e, obj, f) : nullptr;
  if (slot != nullptr) {
    uint32_t bits;
    std::memcpy(&bits, &v, sizeof(bits));
    StoreSlot(slot, bits);
  }
}
jdouble JniGetDoubleField(JNIEnv* env, jobject obj, jfieldID fid) {
  JNIEnvExt* e = Ext(env);
  VField* f = DecodeFieldId(fid);
  uint8_t* slot = (f != nullptr) ? InstanceSlot(e, obj, f) : nullptr;
  if (slot == nullptr) return 0.0;
  uint64_t bits = LoadSlot(slot);
  jdouble out;
  std::memcpy(&out, &bits, sizeof(out));
  return out;
}
void JniSetDoubleField(JNIEnv* env, jobject obj, jfieldID fid, jdouble v) {
  JNIEnvExt* e = Ext(env);
  VField* f = DecodeFieldId(fid);
  uint8_t* slot = (f != nullptr) ? InstanceSlot(e, obj, f) : nullptr;
  if (slot != nullptr) {
    uint64_t bits;
    std::memcpy(&bits, &v, sizeof(bits));
    StoreSlot(slot, bits);
  }
}

// 静态字段
jobject JniGetStaticObjectField(JNIEnv* env, jclass, jfieldID fid) {
  JNIEnvExt* e = Ext(env);
  VField* f = DecodeFieldId(fid);
  Value* slot = (f != nullptr) ? StaticSlot(e, f) : nullptr;
  if (slot == nullptr) return nullptr;
  jobject h = EncodeObj(e, reinterpret_cast<ObjHeader*>(static_cast<uintptr_t>(slot->l)));
  {
    ObjHeader* fv = reinterpret_cast<ObjHeader*>(static_cast<uintptr_t>(slot->l));
    RecordJniOp("GetStaticObjectField " + (f && f->declaring ? f->declaring->descriptor : "?") + "." +
                (f ? f->name : "?") + " -> " + (fv && fv->klass ? fv->klass->descriptor : "null"));
  }
#if NESTVM_CALL_DIAGNOSTICS
  if (NativeDiagActive() && f != nullptr) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "0x%llx",
                  static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(h)));
    std::string d = (f->declaring != nullptr ? f->declaring->descriptor : "?") + "." + f->name +
                    " -> " + buf;
    NESTVM_JNI_DIAG("GetStaticObjectField", d);
  }
#endif
  return h;
}
void JniSetStaticObjectField(JNIEnv* env, jclass, jfieldID fid, jobject value) {
  MYJNI_TRACE("SetStaticObjectField fid=%p val=%p", (void*)fid, (void*)value);
  JNIEnvExt* e = Ext(env);
  VField* f = DecodeFieldId(fid);
  if (f == nullptr) return;
  Value* slot = StaticSlot(e, f);
  if (slot == nullptr || !EnsureModifiable(e, f)) return;
  slot->ref = DecodeObj(e, value);
}
jboolean JniGetStaticBooleanField(JNIEnv* env, jclass, jfieldID fid) {
  JNIEnvExt* e = Ext(env);
  VField* f = DecodeFieldId(fid);
  Value* slot = (f != nullptr) ? StaticSlot(e, f) : nullptr;
  return slot == nullptr ? JNI_FALSE : ((slot->l & 0xffu) != 0 ? JNI_TRUE : JNI_FALSE);
}
void JniSetStaticBooleanField(JNIEnv* env, jclass, jfieldID fid, jboolean v) {
  JNIEnvExt* e = Ext(env);
  VField* f = DecodeFieldId(fid);
  if (f == nullptr) return;
  Value* slot = StaticSlot(e, f);
  if (slot == nullptr || !EnsureModifiable(e, f)) return;
  slot->l = (v != 0) ? 1 : 0;
}
jbyte JniGetStaticByteField(JNIEnv* env, jclass, jfieldID fid) {
  JNIEnvExt* e = Ext(env);
  VField* f = DecodeFieldId(fid);
  Value* slot = (f != nullptr) ? StaticSlot(e, f) : nullptr;
  return slot == nullptr ? 0 : static_cast<jbyte>(slot->l);
}
void JniSetStaticByteField(JNIEnv* env, jclass, jfieldID fid, jbyte v) {
  JNIEnvExt* e = Ext(env);
  VField* f = DecodeFieldId(fid);
  if (f == nullptr) return;
  Value* slot = StaticSlot(e, f);
  if (slot == nullptr || !EnsureModifiable(e, f)) return;
  slot->l = v;
}
jchar JniGetStaticCharField(JNIEnv* env, jclass, jfieldID fid) {
  JNIEnvExt* e = Ext(env);
  VField* f = DecodeFieldId(fid);
  Value* slot = (f != nullptr) ? StaticSlot(e, f) : nullptr;
  return slot == nullptr ? 0 : static_cast<jchar>(slot->l & 0xffffu);
}
void JniSetStaticCharField(JNIEnv* env, jclass, jfieldID fid, jchar v) {
  JNIEnvExt* e = Ext(env);
  VField* f = DecodeFieldId(fid);
  if (f == nullptr) return;
  Value* slot = StaticSlot(e, f);
  if (slot == nullptr || !EnsureModifiable(e, f)) return;
  slot->l = v;
}
jshort JniGetStaticShortField(JNIEnv* env, jclass, jfieldID fid) {
  JNIEnvExt* e = Ext(env);
  VField* f = DecodeFieldId(fid);
  Value* slot = (f != nullptr) ? StaticSlot(e, f) : nullptr;
  return slot == nullptr ? 0 : static_cast<jshort>(slot->l);
}
void JniSetStaticShortField(JNIEnv* env, jclass, jfieldID fid, jshort v) {
  JNIEnvExt* e = Ext(env);
  VField* f = DecodeFieldId(fid);
  if (f == nullptr) return;
  Value* slot = StaticSlot(e, f);
  if (slot == nullptr || !EnsureModifiable(e, f)) return;
  slot->l = v;
}
jint JniGetStaticIntField(JNIEnv* env, jclass, jfieldID fid) {
  JNIEnvExt* e = Ext(env);
  VField* f = DecodeFieldId(fid);
  Value* slot = (f != nullptr) ? StaticSlot(e, f) : nullptr;
  return slot == nullptr ? 0 : static_cast<jint>(slot->l);
}
void JniSetStaticIntField(JNIEnv* env, jclass, jfieldID fid, jint v) {
  JNIEnvExt* e = Ext(env);
  VField* f = DecodeFieldId(fid);
  if (f == nullptr) return;
  Value* slot = StaticSlot(e, f);
  if (slot == nullptr || !EnsureModifiable(e, f)) return;
  slot->l = static_cast<uint32_t>(v);
}
jlong JniGetStaticLongField(JNIEnv* env, jclass, jfieldID fid) {
  JNIEnvExt* e = Ext(env);
  VField* f = DecodeFieldId(fid);
  Value* slot = (f != nullptr) ? StaticSlot(e, f) : nullptr;
  return slot == nullptr ? 0 : slot->l;
}
void JniSetStaticLongField(JNIEnv* env, jclass, jfieldID fid, jlong v) {
  JNIEnvExt* e = Ext(env);
  VField* f = DecodeFieldId(fid);
  if (f == nullptr) return;
  Value* slot = StaticSlot(e, f);
  if (slot == nullptr || !EnsureModifiable(e, f)) return;
  slot->l = v;
}
jfloat JniGetStaticFloatField(JNIEnv* env, jclass, jfieldID fid) {
  JNIEnvExt* e = Ext(env);
  VField* f = DecodeFieldId(fid);
  Value* slot = (f != nullptr) ? StaticSlot(e, f) : nullptr;
  if (slot == nullptr) return 0.0f;
  uint32_t bits = static_cast<uint32_t>(slot->l);
  jfloat out;
  std::memcpy(&out, &bits, sizeof(out));
  return out;
}
void JniSetStaticFloatField(JNIEnv* env, jclass, jfieldID fid, jfloat v) {
  JNIEnvExt* e = Ext(env);
  VField* f = DecodeFieldId(fid);
  if (f == nullptr) return;
  Value* slot = StaticSlot(e, f);
  if (slot == nullptr || !EnsureModifiable(e, f)) return;
  uint32_t bits;
  std::memcpy(&bits, &v, sizeof(bits));
  slot->l = static_cast<int64_t>(bits);
}
jdouble JniGetStaticDoubleField(JNIEnv* env, jclass, jfieldID fid) {
  JNIEnvExt* e = Ext(env);
  VField* f = DecodeFieldId(fid);
  Value* slot = (f != nullptr) ? StaticSlot(e, f) : nullptr;
  if (slot == nullptr) return 0.0;
  uint64_t bits = static_cast<uint64_t>(slot->l);
  jdouble out;
  std::memcpy(&out, &bits, sizeof(out));
  return out;
}
void JniSetStaticDoubleField(JNIEnv* env, jclass, jfieldID fid, jdouble v) {
  JNIEnvExt* e = Ext(env);
  VField* f = DecodeFieldId(fid);
  if (f == nullptr) return;
  Value* slot = StaticSlot(e, f);
  if (slot == nullptr || !EnsureModifiable(e, f)) return;
  uint64_t bits;
  std::memcpy(&bits, &v, sizeof(bits));
  slot->l = static_cast<int64_t>(bits);
}

jfieldID JniGetStaticFieldID(JNIEnv* env, jclass clazz, const char* name, const char* sig) {
  MYJNI_TRACE("GetStaticFieldID %s %s", name ? name : "null", sig ? sig : "null");
  JNIEnvExt* e = Ext(env);
  VClass* k = DecodeClass(e, clazz);
  if (k == nullptr || !EnsureInitialized(e, k)) return nullptr;
  VField* f = FindField(k, name, sig, /*want_static=*/true);
  if (f == nullptr && sig != nullptr) {
    std::string s(sig);
    if (!s.empty() && s.back() != ';' && (s[0] == 'L' || s[0] == '[')) {
      std::string fixed = s + ";";
      f = FindField(k, name, fixed.c_str(), /*want_static=*/true);
    }
  }
  RecordJniOp("GetStaticFieldID " + k->descriptor + "." + (name ? name : "?") + (sig ? sig : "?") + (f ? " OK" : " FAIL"));
#if NESTVM_CALL_DIAGNOSTICS
  {
    std::string d = k->descriptor + " " + (name != nullptr ? name : "?") +
                    (sig != nullptr ? sig : "?") + (f != nullptr ? " ok" : " FAIL");
    NESTVM_JNI_DIAG("GetStaticFieldID", d);
  }
#endif
  if (f == nullptr) {
    std::string diag;
    for (auto& sf : k->static_fields) {
      if (sf.name == (name ? name : "")) {
        diag += "[match name st=" + std::to_string(sf.is_static ? 1 : 0) + " type=" + sf.type_descriptor + "]";
      }
    }
    __android_log_print(ANDROID_LOG_INFO, "NestVmJniField",
                        "GetStaticFieldID FAIL %s.%s %s caller=%s nstatic=%zu %s",
                        k->descriptor.c_str(), name ? name : "?", sig ? sig : "?",
                        NativeCurrentGuestMethod().c_str(), k->static_fields.size(), diag.c_str());
    e->vmstate->ThrowNew("Ljava/lang/NoSuchFieldError;",
                         std::string(name != nullptr ? name : "") + " " +
                             std::string(sig != nullptr ? sig : ""));
    return nullptr;
  }
  return EncodeFieldId(f);
}

// ---- 字符串 ----

static bool DebugJniStringsActive() {
  return nestvm::runtime::ThrowProbeAllEnabled() &&
         NativeCurrentGuestMethod().find("bangcle/andjni/JniLib;.cL") != std::string::npos;
}

jstring JniNewStringUTF(JNIEnv* env, const char* bytes) {
  JNIEnvExt* e = Ext(env);
  RecordJniOp(std::string("NewStringUTF \"") + std::string(bytes ? bytes : "null", bytes ? std::min<size_t>(std::strlen(bytes), 80) : 4) + "\"");
  if (bytes == nullptr) {
    if (DebugJniStringsActive()) {
      __android_log_print(ANDROID_LOG_INFO, "NestVmJniStrC", "NewStringUTF native=%s bytes=NULL", NativeCurrentGuestMethod().c_str());
    }
    return nullptr;
  }
  std::u16string chars;
  Mutf8ToChars(bytes, &chars);
  if (DebugJniStringsActive()) {
    static std::atomic<int> nsc_cnt{0};
    if (nsc_cnt.fetch_add(1) < 300) {
      __android_log_print(ANDROID_LOG_INFO, "NestVmJniStrC", "NewStringUTF native=%s len=%zu first=%.120s",
                          NativeCurrentGuestMethod().c_str(), std::strlen(bytes), bytes);
    }
  }
  if (nestvm::runtime::ThrowProbeAllEnabled()) {
    static std::atomic<int> ns_cnt{0};
    if (ns_cnt.fetch_add(1) < 40) {
      __android_log_print(ANDROID_LOG_INFO, "NestVmJniStr", "NewStringUTF native=%s bytes=%p len=%zu first=%.40s",
                          NativeCurrentGuestMethod().c_str(), bytes, bytes ? std::strlen(bytes) : 0, bytes ? bytes : "null");
    }
  }
#if NESTVM_CALL_DIAGNOSTICS
  {
    std::string d = "\"" + std::string(bytes).substr(0, 64) + "\" len=" +
                    std::to_string(std::strlen(bytes));
    NESTVM_JNI_DIAG("NewStringUTF", d);
  }
#endif
  VString* s = e->vmstate->linker->AllocString(chars);
  if (s == nullptr) {
    if (DebugJniStringsActive()) {
      __android_log_print(ANDROID_LOG_INFO, "NestVmJniStrC", "NewStringUTF AllocString FAILED len=%zu", chars.size());
    }
    nestvm::runtime::ThrowOutOfMemoryError(*e->vmstate, "NewStringUTF");
    return nullptr;
  }
  jstring h = FromHandle<jstring>(e->Locals().Add(s));
  if (DebugJniStringsActive()) {
    static std::atomic<int> nsc_cnt2{0};
    if (nsc_cnt2.fetch_add(1) < 300) {
      __android_log_print(ANDROID_LOG_INFO, "NestVmJniStrC", "  -> %p", h);
    }
  }
  if (nestvm::runtime::ThrowProbeAllEnabled()) {
    static std::atomic<int> ns_cnt2{0};
    if (ns_cnt2.fetch_add(1) < 40) {
      __android_log_print(ANDROID_LOG_INFO, "NestVmJniStr", "  NewStringUTF -> %p chars=%zu", h, chars.size());
    }
  }
  return h;
}

jstring JniNewString(JNIEnv* env, const jchar* unicode, jsize len) {
  JNIEnvExt* e = Ext(env);
  if (unicode == nullptr && len != 0) return nullptr;
  if (len < 0) len = 0;
  if (DebugJniStringsActive()) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmJniStr", "NewString unicode=%p len=%d", unicode, len);
  }
  std::u16string chars(reinterpret_cast<const char16_t*>(unicode),
                       static_cast<size_t>(len));
  VString* s = e->vmstate->linker->AllocString(chars);
  if (s == nullptr) {
    nestvm::runtime::ThrowOutOfMemoryError(*e->vmstate, "NewString");
    return nullptr;
  }
  jstring h = FromHandle<jstring>(e->Locals().Add(s));
  if (DebugJniStringsActive()) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmJniStr", "  NewString -> %p len=%d", h, len);
  }
  return h;
}

VString* DecodeString(JNIEnvExt* e, jstring str) {
  ObjHeader* o = DecodeObj(e, str);
  if (o == nullptr) {
    nestvm::runtime::ThrowNullPointerException(*e->vmstate, "String op on null");
    return nullptr;
  }
  return static_cast<VString*>(o);
}

jsize JniGetStringLength(JNIEnv* env, jstring str) {
  VString* s = DecodeString(Ext(env), str);
  jsize r = s == nullptr ? 0 : s->length;
  RecordJniOp("GetStringLength " + std::to_string(r));
  return r;
}

const jchar* JniGetStringChars(JNIEnv* env, jstring str, jboolean* isCopy) {
  VString* s = DecodeString(Ext(env), str);
  if (DebugJniStringsActive()) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmJniStr", "GetStringChars str=%p s=%p len=%d", str, (void*)s, s ? s->length : -1);
  }
  if (s == nullptr) return nullptr;
  if (isCopy != nullptr) *isCopy = JNI_TRUE;
  size_t n = static_cast<size_t>(s->length);
  const size_t alloc_size = (n + 1) * sizeof(jchar);
  jchar* buf = static_cast<jchar*>(
      std::malloc(alloc_size + kHostJniOverrunGuard));
  if (buf == nullptr) return nullptr;
  FillHostJniGuard(buf, alloc_size);
  nestvm::mem::RegisterHostAccessibleRange(
      reinterpret_cast<uintptr_t>(buf), alloc_size);
  std::memcpy(buf, s->chars(), n * sizeof(jchar));
  buf[n] = 0;
  return buf;
}

void JniReleaseStringChars(JNIEnv* env, jstring str, const jchar* chars) {
  if (chars == nullptr) return;
  VString* s = DecodeString(Ext(env), str);
  const size_t n = s != nullptr ? static_cast<size_t>(s->length) : 0;
  CheckHostJniGuard(chars, (n + 1) * sizeof(jchar), "string-chars", n,
                    sizeof(jchar));
  nestvm::mem::UnregisterHostAccessibleRange(
      reinterpret_cast<uintptr_t>(chars));
  std::free(const_cast<jchar*>(chars));
}

jsize JniGetStringUTFLength(JNIEnv* env, jstring str) {
  VString* s = DecodeString(Ext(env), str);
  return s == nullptr
             ? 0
             : static_cast<jsize>(
                   Mutf8EncodedLength(s->chars(), static_cast<size_t>(s->length)));
}

const char* JniGetStringUTFChars(JNIEnv* env, jstring str, jboolean* isCopy) {
  VString* s = DecodeString(Ext(env), str);
  RecordJniOp("GetStringUTFChars str=" + std::to_string(reinterpret_cast<uintptr_t>(str)));
  if (DebugJniStringsActive()) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmJniStr", "GetStringUTFChars str=%p s=%p", str, (void*)s);
  }
  if (s == nullptr) return nullptr;
  if (s->length < 0 || s->length > 10000000) {
    __android_log_print(ANDROID_LOG_ERROR, "NestVmJniBadStr",
                        "handle=%p obj=%p klass=%p len=%d native=%s",
                        str, (void*)s, (void*)s->klass, s->length,
                        NativeCurrentGuestMethod().c_str());
    char* empty = static_cast<char*>(std::malloc(1));
    if (empty != nullptr) {
      empty[0] = '\0';
      nestvm::mem::RegisterHostAccessibleRange(
          reinterpret_cast<uintptr_t>(empty), 1);
    }
    if (isCopy != nullptr) *isCopy = JNI_TRUE;
    return empty;
  }
  if (isCopy != nullptr) *isCopy = JNI_TRUE;
  const size_t len = static_cast<size_t>(s->length);
  const size_t utf8_size = Mutf8EncodedLength(s->chars(), len);
  char* buf = static_cast<char*>(
      std::malloc(utf8_size + 1 + kHostJniOverrunGuard));
  if (buf == nullptr) return nullptr;
  FillHostJniGuard(buf, utf8_size + 1);
  nestvm::mem::RegisterHostAccessibleRange(
      reinterpret_cast<uintptr_t>(buf), utf8_size + 1);
  char* end = EncodeMutf8(s->chars(), len, buf);
  *end = '\0';
  if (SecTraceRingActiveForOps()) {
    std::string sv(buf, static_cast<size_t>(end - buf));
    if (sv.size() > 100) sv.resize(100);
    RecordJniOp("  utf8=\"" + sv + "\"");
  }
#if NESTVM_CALL_DIAGNOSTICS
  if (NativeDiagActive()) {
    std::string d = "\"" + std::string(buf, end - buf).substr(0, 64) +
                    "\" len=" + std::to_string(utf8_size);
    NESTVM_JNI_DIAG("GetStringUTFChars", d);
  }
#endif
  return buf;
}

void JniReleaseStringUTFChars(JNIEnv* env, jstring str, const char* chars) {
  if (chars == nullptr) return;
  VString* s = DecodeString(Ext(env), str);
  size_t used = 1;
  if (s != nullptr && s->length >= 0 && s->length <= 10000000) {
    used = Mutf8EncodedLength(s->chars(), static_cast<size_t>(s->length)) + 1;
  }
  CheckHostJniGuard(chars, used, "string-utf8",
                    s != nullptr ? static_cast<size_t>(s->length) : 0, 1);
  nestvm::mem::UnregisterHostAccessibleRange(
      reinterpret_cast<uintptr_t>(chars));
  std::free(const_cast<char*>(chars));
}

// 字符串区域（jni_internal.cc:2216-2262）：越界抛 StringIndexOutOfBoundsException
bool CheckStringRegion(JNIEnvExt* e, VString* s, jsize start, jsize len) {
  if (start < 0 || len < 0 || start > s->length || len > s->length - start) {
    e->vmstate->ThrowNew("Ljava/lang/StringIndexOutOfBoundsException;",
                         "start=" + std::to_string(start) + ", length=" + std::to_string(len) +
                             ", string length=" + std::to_string(s->length));
    return false;
  }
  return true;
}

void JniGetStringRegion(JNIEnv* env, jstring str, jsize start, jsize len, jchar* buf) {
  JNIEnvExt* e = Ext(env);
  VString* s = DecodeString(e, str);
  if (s == nullptr || buf == nullptr) return;
  if (!CheckStringRegion(e, s, start, len)) return;
  std::memcpy(buf, s->chars() + start, static_cast<size_t>(len) * sizeof(jchar));
}

void JniGetStringUTFRegion(JNIEnv* env, jstring str, jsize start, jsize len, char* buf) {
  JNIEnvExt* e = Ext(env);
  VString* s = DecodeString(e, str);
  if (s == nullptr) return;
  if (!CheckStringRegion(e, s, start, len)) return;
  if (len == 0 && buf == nullptr) return;  // jni_internal.cc:2246-2248
  if (buf == nullptr) return;
  char* end = EncodeMutf8(s->chars() + start, static_cast<size_t>(len), buf);
  *end = '\0';  // ART：NUL 终止（jni_internal.cc:2255）
}

// ---- 数组 ----

jsize JniGetArrayLength(JNIEnv* env, jarray array) {
  VArray* a = DecodeArray(Ext(env), array, "GetArrayLength");
  jsize r = a == nullptr ? 0 : a->length;
  RecordJniOp("GetArrayLength " + std::to_string(r));
  return r;
}

jobjectArray JniNewObjectArray(JNIEnv* env, jsize length, jclass elementClass,
                               jobject initialElement) {
  JNIEnvExt* e = Ext(env);
  if (length < 0) {
    e->vmstate->ThrowNew("Ljava/lang/NegativeArraySizeException;", std::to_string(length));
    return nullptr;
  }
  VClass* comp = DecodeClass(e, elementClass);
  ClassLinker* linker = e->vmstate->linker;
  VClass* ac = (comp != nullptr) ? linker->FindArrayClass(comp) : nullptr;
  VArray* arr = (ac != nullptr) ? linker->AllocArray(ac, length) : nullptr;
  if (arr == nullptr) {
    nestvm::runtime::ThrowOutOfMemoryError(*e->vmstate, "NewObjectArray");
    return nullptr;
  }
  ObjHeader* init = DecodeObj(e, initialElement);
  for (jsize i = 0; i < length; i++) {
    StoreSlot(arr->data() + static_cast<size_t>(i) * 8,
              static_cast<uint64_t>(reinterpret_cast<uintptr_t>(init)));
  }
  return FromHandle<jobjectArray>(e->Locals().Add(arr));
}

jobject JniGetObjectArrayElement(JNIEnv* env, jobjectArray array, jsize index) {
  JNIEnvExt* e = Ext(env);
  VArray* arr = DecodeArray(e, array, "GetObjectArrayElement");
  if (arr == nullptr) return nullptr;
  if (index < 0 || index >= arr->length) {
    nestvm::runtime::ThrowArrayIndexOutOfBoundsException(*e->vmstate, index, arr->length);
    return nullptr;
  }
  ObjHeader* elem = reinterpret_cast<ObjHeader*>(static_cast<uintptr_t>(LoadSlot(arr->data() + index * 8)));
  jobject eh = EncodeObj(e, elem);
  RecordJniOp("GetObjectArrayElement idx=" + std::to_string(index) + " -> " +
              (elem && elem->klass ? elem->klass->descriptor : "null"));
  return eh;
}

void JniSetObjectArrayElement(JNIEnv* env, jobjectArray array, jsize index, jobject value) {
  JNIEnvExt* e = Ext(env);
  VArray* arr = DecodeArray(e, array, "SetObjectArrayElement");
  if (arr == nullptr) return;
  if (index < 0 || index >= arr->length) {
    nestvm::runtime::ThrowArrayIndexOutOfBoundsException(*e->vmstate, index, arr->length);
    return;
  }
  ObjHeader* val = DecodeObj(e, value);
  if (val != nullptr && arr->klass != nullptr && arr->klass->component_type != nullptr &&
      val->klass != nullptr &&
      !arr->klass->component_type->IsAssignableFrom(val->klass)) {
    e->vmstate->ThrowNew("Ljava/lang/ArrayStoreException;",
                         val->klass->descriptor + " into " + arr->klass->descriptor);
    return;
  }
  StoreSlot(arr->data() + index * 8, static_cast<uint64_t>(reinterpret_cast<uintptr_t>(val)));
  RecordJniOp("SetObjectArrayElement idx=" + std::to_string(index) + " <- " +
              (val && val->klass ? val->klass->descriptor : "null"));
}

#define DEFINE_ARRAY_FAMILY(Type, Name, Prim, NarrowKind)                                     \
  Type##Array JniNew##Name##Array(JNIEnv* env, jsize length) {                                 \
    NESTVM_JNI_DIAG("New" #Name "Array", std::to_string(length));                               \
    return (Type##Array) NewPrimArray<Prim>(Ext(env), length);                                 \
  }                                                                                           \
  Type* JniGet##Name##ArrayElements(JNIEnv* env, Type##Array array, jboolean* isCopy) {        \
    JNIEnvExt* e = Ext(env);                                                                  \
    VArray* a = DecodeArray(e, array, "Get" #Name "ArrayElements");                           \
    NESTVM_JNI_DIAG("Get" #Name "ArrayElements", a == nullptr ? "<null>" : std::to_string(a->length)); \
    return a == nullptr ? nullptr : GetArrayElementsT<Type, NarrowKind>(e, a, isCopy);         \
  }                                                                                           \
  void JniRelease##Name##ArrayElements(JNIEnv* env, Type##Array array, Type* elems, jint mode) { \
    JNIEnvExt* e = Ext(env);                                                                  \
    VArray* a = DecodeArray(e, array, "Release" #Name "ArrayElements");                        \
    if (a != nullptr) ReleaseArrayElementsT<Type, NarrowKind>(a, elems, mode);                 \
    else std::free(elems);                                                                    \
  }                                                                                           \
  void JniGet##Name##ArrayRegion(JNIEnv* env, Type##Array array, jsize start, jsize len,       \
                                 Type* buf) {                                                 \
    JNIEnvExt* e = Ext(env);                                                                  \
    VArray* a = DecodeArray(e, array, "Get" #Name "ArrayRegion");                             \
    NESTVM_JNI_DIAG("Get" #Name "ArrayRegion",                                                  \
                   "start=" + std::to_string(start) + " len=" + std::to_string(len));          \
    if (a != nullptr) GetArrayRegionT<Type, NarrowKind>(e, a, start, len, buf);                \
  }                                                                                           \
  void JniSet##Name##ArrayRegion(JNIEnv* env, Type##Array array, jsize start, jsize len,       \
                                 const Type* buf) {                                           \
    JNIEnvExt* e = Ext(env);                                                                  \
    VArray* a = DecodeArray(e, array, "Set" #Name "ArrayRegion");                             \
    NESTVM_JNI_DIAG("Set" #Name "ArrayRegion",                                                  \
                   "start=" + std::to_string(start) + " len=" + std::to_string(len));          \
    if (a != nullptr) SetArrayRegionT<Type, NarrowKind>(e, a, start, len, buf);                \
  }

DEFINE_ARRAY_FAMILY(jboolean, Boolean, 'Z', Narrow::kBool)
DEFINE_ARRAY_FAMILY(jbyte, Byte, 'B', Narrow::kByte)
DEFINE_ARRAY_FAMILY(jchar, Char, 'C', Narrow::kChar)
DEFINE_ARRAY_FAMILY(jshort, Short, 'S', Narrow::kShort)
DEFINE_ARRAY_FAMILY(jint, Int, 'I', Narrow::kWord)
DEFINE_ARRAY_FAMILY(jlong, Long, 'J', Narrow::kWide)
DEFINE_ARRAY_FAMILY(jfloat, Float, 'F', Narrow::kWord)
DEFINE_ARRAY_FAMILY(jdouble, Double, 'D', Narrow::kWide)

// ---- Critical（docs 15.9/15.11 恒 pin；jni_internal.cc:2501-2560）----
// VM 数组为 8 字节元素槽：恒返回按元素宽度打包的 pin 视图（is_copy=JNI_FALSE、
// 无复制回退语义上的"pin"），Release 时同步修改（mode 语义同 Release<Type>ArrayElements）。

void* JniGetPrimitiveArrayCritical(JNIEnv* env, jarray array, jboolean* isCopy) {
  JNIEnvExt* e = Ext(env);
  VArray* a = DecodeArray(e, array, "GetPrimitiveArrayCritical");
  if (a == nullptr) return nullptr;
  VClass* ac = a->klass;
  if (ac == nullptr || !ac->is_array || ac->component_type == nullptr ||
      !ac->component_type->is_primitive) {
    e->Warn("GetPrimitiveArrayCritical: expected primitive array");
    return nullptr;
  }
  if (isCopy != nullptr) *isCopy = JNI_FALSE;  // 恒 pin
  for (auto& pin : e->critical_pins) {
    if (pin.array == a && pin.packed != nullptr) {
      pin.refs++;
      return pin.packed;
    }
  }
  const char prim = ac->component_type->primitive_type;
  const size_t n = static_cast<size_t>(a->length);
  CriticalPin pin;
  pin.array = a;
  pin.packed = a->data();
  pin.length = n;
  pin.primitive = prim;
  pin.refs = 1;
  pin.direct = true;
  e->critical_pins.push_back(pin);
  return a->data();
}

void JniReleasePrimitiveArrayCritical(JNIEnv* env, jarray array, void* carray, jint mode) {
  JNIEnvExt* e = Ext(env);
  VArray* a = DecodeArray(e, array, "ReleasePrimitiveArrayCritical");
  if (a == nullptr) return;
  for (size_t pi = 0; pi < e->critical_pins.size(); pi++) {
    CriticalPin& pin = e->critical_pins[pi];
    if (pin.array != a || pin.packed == nullptr) continue;
    if (carray != nullptr && carray != pin.packed) {
      e->Warn("ReleasePrimitiveArrayCritical: unexpected pointer");
      return;
    }
    if (mode != JNI_COMMIT) {
      if (pin.refs > 0) pin.refs--;
      if (pin.refs == 0) {
        if (!pin.direct) std::free(pin.packed);
        e->critical_pins.erase(e->critical_pins.begin() + static_cast<long>(pi));
      }
    }
    return;
  }
  e->Warn("ReleasePrimitiveArrayCritical: no matching pin");
}

const jchar* JniGetStringCritical(JNIEnv* env, jstring str, jboolean* isCopy) {
  JNIEnvExt* e = Ext(env);
  VString* s = DecodeString(e, str);
  if (s == nullptr) return nullptr;
  // 恒 pin：非移动堆 + chars 内联对象（docs 15.9 "恒返回 backing pointer"）
  if (isCopy != nullptr) *isCopy = JNI_FALSE;
  return s->chars();
}

void JniReleaseStringCritical(JNIEnv* env, jstring str, const jchar* chars) {
  JNIEnvExt* e = Ext(env);
  VString* s = DecodeString(e, str);
  if (s == nullptr) return;
  if (chars != s->chars()) e->Warn("ReleaseStringCritical: unexpected pointer");
}

// ---- Monitor（与解释器 monitor-enter/exit 一致，M1 重入计数）----

jint JniMonitorEnter(JNIEnv* env, jobject obj) {
  JNIEnvExt* e = Ext(env);
  ObjHeader* o = DecodeObj(e, obj);
  if (o == nullptr) {
    nestvm::runtime::ThrowNullPointerException(*e->vmstate, "monitor-enter on null");
    return JNI_ERR;
  }
  nestvm::runtime::MonitorEnterImpl(*e->vmstate, o);
  return 0;
}

jint JniMonitorExit(JNIEnv* env, jobject obj) {
  JNIEnvExt* e = Ext(env);
  ObjHeader* o = DecodeObj(e, obj);
  if (o == nullptr) {
    nestvm::runtime::ThrowNullPointerException(*e->vmstate, "monitor-exit on null");
    return JNI_ERR;
  }
  return nestvm::runtime::MonitorExitImpl(*e->vmstate, o) ? 0 : JNI_ERR;
}

// ---- RegisterNatives / UnregisterNatives（native_manager.cc 实现）----

jint JniRegisterNatives(JNIEnv* env, jclass clazz, const JNINativeMethod* methods,
                        jint nMethods) {
  JNIEnvExt* e = Ext(env);
  VClass* k = DecodeClass(e, clazz);
  return RegisterNativesImpl(e, k, methods, nMethods);
}

jint JniUnregisterNatives(JNIEnv* env, jclass clazz) {
  JNIEnvExt* e = Ext(env);
  return UnregisterNativesImpl(e, DecodeClass(e, clazz));
}

// ---- VM ----

jint JniGetJavaVM(JNIEnv* env, JavaVM** vm) {
  if (vm != nullptr) *vm = Ext(env)->vm;
  return JNI_OK;
}

jobjectRefType JniGetObjectRefType(JNIEnv* env, jobject obj) {
  JNIEnvExt* e = Ext(env);
  if (obj == nullptr) return JNIInvalidRefType;
  Handle h = ToHandle(obj);
  switch (GetHandleKind(h)) {
    case RefKind::kLocal:
      return e->Locals().Contains(h) ? JNILocalRefType : JNIInvalidRefType;
    case RefKind::kGlobal: {
      RefKind k = e->vm->globals.Classify(h);
      return k == RefKind::kGlobal ? JNIGlobalRefType : JNIInvalidRefType;
    }
    case RefKind::kWeakGlobal: {
      // 清除后的 weak 仍是 weak-global entry（docs 15.15）
      RefKind k = e->vm->globals.Classify(h);
      return k == RefKind::kWeakGlobal ? JNIWeakGlobalRefType : JNIInvalidRefType;
    }
    default:
      return JNIInvalidRefType;
  }
}

jobject JniNewWeakGlobalRef(JNIEnv* env, jobject obj) {
  JNIEnvExt* e = Ext(env);
  ObjHeader* o = DecodeObj(e, obj);
  if (o == nullptr) return nullptr;
  return FromHandle<jobject>(e->vm->globals.AddWeak(o));
}

void JniDeleteWeakGlobalRef(JNIEnv* env, jobject ref) {
  JNIEnvExt* e = Ext(env);
  if (ref == nullptr) return;
  if (!e->vm->globals.Remove(ToHandle(ref))) e->Warn("DeleteWeakGlobalRef: stale reference");
}

// ---- Direct buffer（docs 15.9 / §28.3）----

bool DirectBufferFields(JNIEnvExt* env, jobject buffer, uint64_t* address,
                        int32_t* capacity) {
  if (env == nullptr || env->vmstate == nullptr || buffer == nullptr) {
    return false;
  }
  ObjHeader* obj = DecodeObj(env, buffer);
  if (obj == nullptr || obj->klass == nullptr) return false;
  VClass* buffer_class = env->vmstate->linker->FindClass("Ljava/nio/Buffer;");
  if (buffer_class == nullptr || !buffer_class->IsAssignableFrom(obj->klass))
    return false;
  VField* address_field = FindField(obj->klass, "address", "J", false);
  VField* capacity_field = FindField(obj->klass, "capacity", "I", false);
  if (address_field == nullptr || capacity_field == nullptr) return false;
  const uint8_t* data = static_cast<VObject*>(obj)->field_data();
  uint64_t effective_address =
      static_cast<uint64_t>(LoadSlot(data + address_field->offset));
  if (effective_address == 0) return false;
  if (address != nullptr) {
    *address = effective_address;
  }
  if (capacity != nullptr) {
    *capacity = static_cast<int32_t>(
        LoadSlot(data + capacity_field->offset));
  }
  return true;
}

jobject JniNewDirectByteBuffer(JNIEnv* env, void* address, jlong capacity) {
  JNIEnvExt* e = Ext(env);
  if (e->vmstate == nullptr) {
    e->Warn("NewDirectByteBuffer: no Guest VM state");
    return nullptr;
  }
  if (capacity < 0 || capacity > INT32_MAX) return nullptr;
  bool ok = true;
  VObject* buffer = nestvm::runtime::NewDirectByteBufferObject(
      *e->vmstate, static_cast<int64_t>(reinterpret_cast<uintptr_t>(address)),
      static_cast<int32_t>(capacity), &ok);
  return ok ? EncodeObj(e, buffer) : nullptr;
}

void* JniGetDirectBufferAddress(JNIEnv* env, jobject buffer) {
  uint64_t address = 0;
  return DirectBufferFields(Ext(env), buffer, &address, nullptr)
             ? reinterpret_cast<void*>(static_cast<uintptr_t>(address))
             : nullptr;
}

jlong JniGetDirectBufferCapacity(JNIEnv* env, jobject buffer) {
  int32_t capacity = 0;
  return DirectBufferFields(Ext(env), buffer, nullptr, &capacity)
             ? static_cast<jlong>(capacity)
             : -1;
}

// ---- JavaVM 函数表（M1 简化：单 VM / 主 Env）----

jint JniDestroyJavaVM(JavaVM*) { return JNI_OK; }

jint JniAttachCurrentThread(JavaVM* vm, JNIEnv** p_env, void*) {
  JavaVMExt* v = static_cast<JavaVMExt*>(vm);
  if (v == nullptr) return JNI_ERR;
  JNIEnvExt* existing = CurrentThreadJNIEnv();
  if (existing == nullptr) {
    // 该 JavaVM 属于哪个 VMState 会话（多 AppProcess：不能取全局最后初始化的会话）。
    VMState* state = v->vmstate != nullptr ? v->vmstate
                                           : g_session_state.load(std::memory_order_acquire);
    void* ctx = runtime::GuestThreadAttachCurrentLazy(state);
    if (ctx != nullptr) g_native_attach_ctx = ctx;
    existing = CurrentThreadJNIEnv();
  }
  if (existing == nullptr) return JNI_ERR;
  if (p_env != nullptr) *p_env = existing;
  return JNI_OK;
}

jint JniDetachCurrentThread(JavaVM* vm) {
  (void)vm;
  if (void* ctx = g_native_attach_ctx) {
    g_native_attach_ctx = nullptr;
    runtime::GuestThreadDetachCurrentLazy(ctx);
    return JNI_OK;
  }
  JNIEnvExt* env = CurrentThreadJNIEnv();
  if (env != nullptr && env->vm != nullptr) {
    if (env->heap_owned) {
      env->vm->Detach(env);
      if (g_thread_env == env) g_thread_env = nullptr;
      delete env;
    } else {
      if (g_thread_env == env) g_thread_env = nullptr;
    }
  }
  return JNI_OK;
}

jint JniGetEnv(JavaVM* vm, void** p_env, jint version) {
  JavaVMExt* v = static_cast<JavaVMExt*>(vm);
  if (v == nullptr) return JNI_ERR;
  if (version > JNI_VERSION_1_8) return JNI_EVERSION;
  JNIEnvExt* env = CurrentThreadJNIEnv();
  if (env == nullptr || env->vm != v) return JNI_EDETACHED;
  if (p_env != nullptr) *p_env = env;
  return JNI_OK;
}

jint JniAttachCurrentThreadAsDaemon(JavaVM* vm, JNIEnv** p_env, void* thr_args) {
  return JniAttachCurrentThread(vm, p_env, thr_args);
}

// ---- 函数表（C++20 指定初始化：与真实 jni.h 槽位顺序一致）----

const JNINativeInterface kJniTable = {
    .reserved0 = nullptr,
    .reserved1 = nullptr,
    .reserved2 = nullptr,
    .reserved3 = nullptr,
    .GetVersion = JniGetVersion,
    .DefineClass = JniDefineClass,
    .FindClass = JniFindClass,
    .FromReflectedMethod = JniFromReflectedMethod,
    .FromReflectedField = JniFromReflectedField,
    .ToReflectedMethod = JniToReflectedMethod,
    .GetSuperclass = JniGetSuperclass,
    .IsAssignableFrom = JniIsAssignableFrom,
    .ToReflectedField = JniToReflectedField,
    .Throw = JniThrow,
    .ThrowNew = JniThrowNew,
    .ExceptionOccurred = JniExceptionOccurred,
    .ExceptionDescribe = JniExceptionDescribe,
    .ExceptionClear = JniExceptionClear,
    .FatalError = JniFatalError,
    .PushLocalFrame = JniPushLocalFrame,
    .PopLocalFrame = JniPopLocalFrame,
    .NewGlobalRef = JniNewGlobalRef,
    .DeleteGlobalRef = JniDeleteGlobalRef,
    .DeleteLocalRef = JniDeleteLocalRef,
    .IsSameObject = JniIsSameObject,
    .NewLocalRef = JniNewLocalRef,
    .EnsureLocalCapacity = JniEnsureLocalCapacity,
    .AllocObject = JniAllocObject,
    .NewObject = JniNewObject,
    .NewObjectV = JniNewObjectV,
    .NewObjectA = JniNewObjectA,
    .GetObjectClass = JniGetObjectClass,
    .IsInstanceOf = JniIsInstanceOf,
    .GetMethodID = JniGetMethodID,
    .CallObjectMethod = JniCallObjectMethod,
    .CallObjectMethodV = JniCallObjectMethodV,
    .CallObjectMethodA = JniCallObjectMethodA,
    .CallBooleanMethod = JniCallBooleanMethod,
    .CallBooleanMethodV = JniCallBooleanMethodV,
    .CallBooleanMethodA = JniCallBooleanMethodA,
    .CallByteMethod = JniCallByteMethod,
    .CallByteMethodV = JniCallByteMethodV,
    .CallByteMethodA = JniCallByteMethodA,
    .CallCharMethod = JniCallCharMethod,
    .CallCharMethodV = JniCallCharMethodV,
    .CallCharMethodA = JniCallCharMethodA,
    .CallShortMethod = JniCallShortMethod,
    .CallShortMethodV = JniCallShortMethodV,
    .CallShortMethodA = JniCallShortMethodA,
    .CallIntMethod = JniCallIntMethod,
    .CallIntMethodV = JniCallIntMethodV,
    .CallIntMethodA = JniCallIntMethodA,
    .CallLongMethod = JniCallLongMethod,
    .CallLongMethodV = JniCallLongMethodV,
    .CallLongMethodA = JniCallLongMethodA,
    .CallFloatMethod = JniCallFloatMethod,
    .CallFloatMethodV = JniCallFloatMethodV,
    .CallFloatMethodA = JniCallFloatMethodA,
    .CallDoubleMethod = JniCallDoubleMethod,
    .CallDoubleMethodV = JniCallDoubleMethodV,
    .CallDoubleMethodA = JniCallDoubleMethodA,
    .CallVoidMethod = JniCallVoidMethod,
    .CallVoidMethodV = JniCallVoidMethodV,
    .CallVoidMethodA = JniCallVoidMethodA,
    .CallNonvirtualObjectMethod = JniCallNonvirtualObjectMethod,
    .CallNonvirtualObjectMethodV = JniCallNonvirtualObjectMethodV,
    .CallNonvirtualObjectMethodA = JniCallNonvirtualObjectMethodA,
    .CallNonvirtualBooleanMethod = JniCallNonvirtualBooleanMethod,
    .CallNonvirtualBooleanMethodV = JniCallNonvirtualBooleanMethodV,
    .CallNonvirtualBooleanMethodA = JniCallNonvirtualBooleanMethodA,
    .CallNonvirtualByteMethod = JniCallNonvirtualByteMethod,
    .CallNonvirtualByteMethodV = JniCallNonvirtualByteMethodV,
    .CallNonvirtualByteMethodA = JniCallNonvirtualByteMethodA,
    .CallNonvirtualCharMethod = JniCallNonvirtualCharMethod,
    .CallNonvirtualCharMethodV = JniCallNonvirtualCharMethodV,
    .CallNonvirtualCharMethodA = JniCallNonvirtualCharMethodA,
    .CallNonvirtualShortMethod = JniCallNonvirtualShortMethod,
    .CallNonvirtualShortMethodV = JniCallNonvirtualShortMethodV,
    .CallNonvirtualShortMethodA = JniCallNonvirtualShortMethodA,
    .CallNonvirtualIntMethod = JniCallNonvirtualIntMethod,
    .CallNonvirtualIntMethodV = JniCallNonvirtualIntMethodV,
    .CallNonvirtualIntMethodA = JniCallNonvirtualIntMethodA,
    .CallNonvirtualLongMethod = JniCallNonvirtualLongMethod,
    .CallNonvirtualLongMethodV = JniCallNonvirtualLongMethodV,
    .CallNonvirtualLongMethodA = JniCallNonvirtualLongMethodA,
    .CallNonvirtualFloatMethod = JniCallNonvirtualFloatMethod,
    .CallNonvirtualFloatMethodV = JniCallNonvirtualFloatMethodV,
    .CallNonvirtualFloatMethodA = JniCallNonvirtualFloatMethodA,
    .CallNonvirtualDoubleMethod = JniCallNonvirtualDoubleMethod,
    .CallNonvirtualDoubleMethodV = JniCallNonvirtualDoubleMethodV,
    .CallNonvirtualDoubleMethodA = JniCallNonvirtualDoubleMethodA,
    .CallNonvirtualVoidMethod = JniCallNonvirtualVoidMethod,
    .CallNonvirtualVoidMethodV = JniCallNonvirtualVoidMethodV,
    .CallNonvirtualVoidMethodA = JniCallNonvirtualVoidMethodA,
    .GetFieldID = JniGetFieldID,
    .GetObjectField = JniGetObjectField,
    .GetBooleanField = JniGetBooleanField,
    .GetByteField = JniGetByteField,
    .GetCharField = JniGetCharField,
    .GetShortField = JniGetShortField,
    .GetIntField = JniGetIntField,
    .GetLongField = JniGetLongField,
    .GetFloatField = JniGetFloatField,
    .GetDoubleField = JniGetDoubleField,
    .SetObjectField = JniSetObjectField,
    .SetBooleanField = JniSetBooleanField,
    .SetByteField = JniSetByteField,
    .SetCharField = JniSetCharField,
    .SetShortField = JniSetShortField,
    .SetIntField = JniSetIntField,
    .SetLongField = JniSetLongField,
    .SetFloatField = JniSetFloatField,
    .SetDoubleField = JniSetDoubleField,
    .GetStaticMethodID = JniGetStaticMethodID,
    .CallStaticObjectMethod = JniCallStaticObjectMethod,
    .CallStaticObjectMethodV = JniCallStaticObjectMethodV,
    .CallStaticObjectMethodA = JniCallStaticObjectMethodA,
    .CallStaticBooleanMethod = JniCallStaticBooleanMethod,
    .CallStaticBooleanMethodV = JniCallStaticBooleanMethodV,
    .CallStaticBooleanMethodA = JniCallStaticBooleanMethodA,
    .CallStaticByteMethod = JniCallStaticByteMethod,
    .CallStaticByteMethodV = JniCallStaticByteMethodV,
    .CallStaticByteMethodA = JniCallStaticByteMethodA,
    .CallStaticCharMethod = JniCallStaticCharMethod,
    .CallStaticCharMethodV = JniCallStaticCharMethodV,
    .CallStaticCharMethodA = JniCallStaticCharMethodA,
    .CallStaticShortMethod = JniCallStaticShortMethod,
    .CallStaticShortMethodV = JniCallStaticShortMethodV,
    .CallStaticShortMethodA = JniCallStaticShortMethodA,
    .CallStaticIntMethod = JniCallStaticIntMethod,
    .CallStaticIntMethodV = JniCallStaticIntMethodV,
    .CallStaticIntMethodA = JniCallStaticIntMethodA,
    .CallStaticLongMethod = JniCallStaticLongMethod,
    .CallStaticLongMethodV = JniCallStaticLongMethodV,
    .CallStaticLongMethodA = JniCallStaticLongMethodA,
    .CallStaticFloatMethod = JniCallStaticFloatMethod,
    .CallStaticFloatMethodV = JniCallStaticFloatMethodV,
    .CallStaticFloatMethodA = JniCallStaticFloatMethodA,
    .CallStaticDoubleMethod = JniCallStaticDoubleMethod,
    .CallStaticDoubleMethodV = JniCallStaticDoubleMethodV,
    .CallStaticDoubleMethodA = JniCallStaticDoubleMethodA,
    .CallStaticVoidMethod = JniCallStaticVoidMethod,
    .CallStaticVoidMethodV = JniCallStaticVoidMethodV,
    .CallStaticVoidMethodA = JniCallStaticVoidMethodA,
    .GetStaticFieldID = JniGetStaticFieldID,
    .GetStaticObjectField = JniGetStaticObjectField,
    .GetStaticBooleanField = JniGetStaticBooleanField,
    .GetStaticByteField = JniGetStaticByteField,
    .GetStaticCharField = JniGetStaticCharField,
    .GetStaticShortField = JniGetStaticShortField,
    .GetStaticIntField = JniGetStaticIntField,
    .GetStaticLongField = JniGetStaticLongField,
    .GetStaticFloatField = JniGetStaticFloatField,
    .GetStaticDoubleField = JniGetStaticDoubleField,
    .SetStaticObjectField = JniSetStaticObjectField,
    .SetStaticBooleanField = JniSetStaticBooleanField,
    .SetStaticByteField = JniSetStaticByteField,
    .SetStaticCharField = JniSetStaticCharField,
    .SetStaticShortField = JniSetStaticShortField,
    .SetStaticIntField = JniSetStaticIntField,
    .SetStaticLongField = JniSetStaticLongField,
    .SetStaticFloatField = JniSetStaticFloatField,
    .SetStaticDoubleField = JniSetStaticDoubleField,
    .NewString = JniNewString,
    .GetStringLength = JniGetStringLength,
    .GetStringChars = JniGetStringChars,
    .ReleaseStringChars = JniReleaseStringChars,
    .NewStringUTF = JniNewStringUTF,
    .GetStringUTFLength = JniGetStringUTFLength,
    .GetStringUTFChars = JniGetStringUTFChars,
    .ReleaseStringUTFChars = JniReleaseStringUTFChars,
    .GetArrayLength = JniGetArrayLength,
    .NewObjectArray = JniNewObjectArray,
    .GetObjectArrayElement = JniGetObjectArrayElement,
    .SetObjectArrayElement = JniSetObjectArrayElement,
    .NewBooleanArray = JniNewBooleanArray,
    .NewByteArray = JniNewByteArray,
    .NewCharArray = JniNewCharArray,
    .NewShortArray = JniNewShortArray,
    .NewIntArray = JniNewIntArray,
    .NewLongArray = JniNewLongArray,
    .NewFloatArray = JniNewFloatArray,
    .NewDoubleArray = JniNewDoubleArray,
    .GetBooleanArrayElements = JniGetBooleanArrayElements,
    .GetByteArrayElements = JniGetByteArrayElements,
    .GetCharArrayElements = JniGetCharArrayElements,
    .GetShortArrayElements = JniGetShortArrayElements,
    .GetIntArrayElements = JniGetIntArrayElements,
    .GetLongArrayElements = JniGetLongArrayElements,
    .GetFloatArrayElements = JniGetFloatArrayElements,
    .GetDoubleArrayElements = JniGetDoubleArrayElements,
    .ReleaseBooleanArrayElements = JniReleaseBooleanArrayElements,
    .ReleaseByteArrayElements = JniReleaseByteArrayElements,
    .ReleaseCharArrayElements = JniReleaseCharArrayElements,
    .ReleaseShortArrayElements = JniReleaseShortArrayElements,
    .ReleaseIntArrayElements = JniReleaseIntArrayElements,
    .ReleaseLongArrayElements = JniReleaseLongArrayElements,
    .ReleaseFloatArrayElements = JniReleaseFloatArrayElements,
    .ReleaseDoubleArrayElements = JniReleaseDoubleArrayElements,
    .GetBooleanArrayRegion = JniGetBooleanArrayRegion,
    .GetByteArrayRegion = JniGetByteArrayRegion,
    .GetCharArrayRegion = JniGetCharArrayRegion,
    .GetShortArrayRegion = JniGetShortArrayRegion,
    .GetIntArrayRegion = JniGetIntArrayRegion,
    .GetLongArrayRegion = JniGetLongArrayRegion,
    .GetFloatArrayRegion = JniGetFloatArrayRegion,
    .GetDoubleArrayRegion = JniGetDoubleArrayRegion,
    .SetBooleanArrayRegion = JniSetBooleanArrayRegion,
    .SetByteArrayRegion = JniSetByteArrayRegion,
    .SetCharArrayRegion = JniSetCharArrayRegion,
    .SetShortArrayRegion = JniSetShortArrayRegion,
    .SetIntArrayRegion = JniSetIntArrayRegion,
    .SetLongArrayRegion = JniSetLongArrayRegion,
    .SetFloatArrayRegion = JniSetFloatArrayRegion,
    .SetDoubleArrayRegion = JniSetDoubleArrayRegion,
    .RegisterNatives = JniRegisterNatives,
    .UnregisterNatives = JniUnregisterNatives,
    .MonitorEnter = JniMonitorEnter,
    .MonitorExit = JniMonitorExit,
    .GetJavaVM = JniGetJavaVM,
    .GetStringRegion = JniGetStringRegion,
    .GetStringUTFRegion = JniGetStringUTFRegion,
    .GetPrimitiveArrayCritical = JniGetPrimitiveArrayCritical,
    .ReleasePrimitiveArrayCritical = JniReleasePrimitiveArrayCritical,
    .GetStringCritical = JniGetStringCritical,
    .ReleaseStringCritical = JniReleaseStringCritical,
    .NewWeakGlobalRef = JniNewWeakGlobalRef,
    .DeleteWeakGlobalRef = JniDeleteWeakGlobalRef,
    .ExceptionCheck = JniExceptionCheck,
    .NewDirectByteBuffer = JniNewDirectByteBuffer,
    .GetDirectBufferAddress = JniGetDirectBufferAddress,
    .GetDirectBufferCapacity = JniGetDirectBufferCapacity,
    .GetObjectRefType = JniGetObjectRefType,
};

const JNIInvokeInterface kVmTable = {
    .reserved0 = nullptr,
    .reserved1 = nullptr,
    .reserved2 = nullptr,
    .DestroyJavaVM = JniDestroyJavaVM,
    .AttachCurrentThread = JniAttachCurrentThread,
    .DetachCurrentThread = JniDetachCurrentThread,
    .GetEnv = JniGetEnv,
    .AttachCurrentThreadAsDaemon = JniAttachCurrentThreadAsDaemon,
};

}  // namespace

std::string DumpJniCallRing() {
  std::string out;
  if (g_jni_call_ring == nullptr) return out;
  for (int i = 0; i < static_cast<int>(kSecCallRingCap); ++i) {
    const std::string& rs =
        g_jni_call_ring[(g_jni_call_ring_i + kSecCallRingCap - 1 - i) % kSecCallRingCap];
    if (!rs.empty()) { out += rs; out += '\n'; }
  }
  return out;
}

std::string DumpJniOpRing() {
  std::string out;
  if (g_jni_op_ring == nullptr) return out;
  for (int i = 0; i < static_cast<int>(kSecOpRingCap); ++i) {
    const std::string& rs =
        g_jni_op_ring[(g_jni_op_ring_i + kSecOpRingCap - 1 - i) % kSecOpRingCap];
    if (!rs.empty()) { out += rs; out += '\n'; }
  }
  return out;
}

// =====================================================================
// JNIEnvExt / JavaVMExt + 编解码 + 公共辅助
// =====================================================================

void JNIEnvExt::Warn(const std::string& msg) {
  warning_sink += msg;
  warning_sink += '\n';
  std::fprintf(stderr, "JNI WARNING: %s\n", msg.c_str());  // ART：日志 + dump 栈
}

void JavaVMExt::Attach(JNIEnvExt* env) {
  env->vm = this;
  std::lock_guard<std::mutex> lock(attached_mu);
  attached.push_back(env);
}

void JavaVMExt::Detach(JNIEnvExt* env) {
  std::lock_guard<std::mutex> lock(attached_mu);
  for (auto it = attached.begin(); it != attached.end(); ++it) {
    if (*it == env) {
      attached.erase(it);
      return;
    }
  }
}

void InitJavaVMExt(JavaVMExt* vm) { vm->functions = &kVmTable; }

namespace {
std::atomic<JNIEnvExt*> g_session_env{nullptr};
}  // namespace

JNIEnvExt* CurrentThreadJNIEnv() { return g_thread_env; }

JNIEnvExt* CurrentJNIEnv() {
  if (g_thread_env != nullptr) return g_thread_env;
  if (VMState* state = runtime::scope::CurrentVMState()) {
    if (JNIEnvExt* env = FindEnvForState(state)) return env;
  }
  return g_session_env.load(std::memory_order_acquire);
}

namespace {

JNIEnvExt* EnsureThreadEnvForCurrent(bool is_main, void* state_v) {
  JNIEnvExt* env = g_thread_env;
  if (env != nullptr) return env;
  VMState* state = static_cast<VMState*>(state_v);
  if (state == nullptr) state = runtime::scope::CurrentVMState();
  if (state == nullptr) state = g_session_state.load(std::memory_order_acquire);
  JavaVMExt* vm = nullptr;
  JNIEnvExt* session = nullptr;
  if (state != nullptr) {
    session = FindEnvForState(state);
  } else {
    session = g_session_env.load(std::memory_order_acquire);
  }
  if (is_main && session != nullptr && session->heap_owned == false) {
    env = session;
    vm = env->vm;
  }
  if (env == nullptr) {
    // 从本会话 env 取 vm（无会话 env 时无法建立派发上下文）。
    vm = session != nullptr ? session->vm : nullptr;
    if (vm == nullptr) return nullptr;
    env = new JNIEnvExt();
    env->functions = &kJniTable;
    env->vmstate = state;
    env->heap_owned = true;
    vm->Attach(env);  // 同时写 env->vm
  }
  g_thread_env = env;
  return env;
}
void* JniLifecycleEnter(uint32_t /*java_tid*/, uint64_t java_peer,
                        const char* name, bool is_main, void* state_v,
                        bool* ok) {
  JNIEnvExt* env = EnsureThreadEnvForCurrent(is_main, state_v);
  if (env == nullptr) {
    if (ok != nullptr) *ok = false;
    return nullptr;
  }
  NativeManager* natives = env->vm != nullptr ? &env->vm->natives : nullptr;
  if (natives != nullptr && natives->NativeRuntimeActive()) {
    std::string error;
    if (!natives->AttachJavaThread(java_peer, is_main,
                                   name != nullptr ? name : "", &error)) {
      std::fprintf(stderr, "JNI thread attach failed: %s\n", error.c_str());
      if (ok != nullptr) *ok = false;
      return nullptr;
    }
  }
  if (ok != nullptr) *ok = true;
  return env;
}

void JniLifecycleBindPeer(void* token, uint64_t java_peer) {
  JNIEnvExt* env = static_cast<JNIEnvExt*>(token);
  NativeManager* natives =
      env != nullptr && env->vm != nullptr ? &env->vm->natives : nullptr;
  if (natives != nullptr && natives->NativeRuntimeActive()) {
    natives->BindJavaThreadPeer(java_peer);
  }
}

void JniLifecycleLeave(void* token) {
  JNIEnvExt* env = static_cast<JNIEnvExt*>(token);
  NativeManager* natives =
      env != nullptr && env->vm != nullptr ? &env->vm->natives : nullptr;
  if (natives != nullptr && natives->NativeRuntimeActive()) {
    natives->DetachJavaThread();
  }
  if (env == nullptr) return;
  if (g_thread_env == env) g_thread_env = nullptr;
  if (env->heap_owned) {
    if (env->vm != nullptr) env->vm->Detach(env);
    delete env;
  }
}

const runtime::VmThreadLifecycleHooks kJniLifecycleHooks = {
    &JniLifecycleEnter,
    &JniLifecycleBindPeer,
    &JniLifecycleLeave,
};
}  // namespace

JNIEnvExt* EnsureCurrentThreadJNIEnv(VMState* state) {
  return EnsureThreadEnvForCurrent(false, state);
}

void ClearSessionEnvSlot(VMState* state, JNIEnvExt* env) {
  if (state != nullptr && g_session_state.load(std::memory_order_acquire) == state) {
    g_session_state.store(nullptr, std::memory_order_release);
  }
  if (env != nullptr && g_session_env.load(std::memory_order_acquire) == env) {
    g_session_env.store(nullptr, std::memory_order_release);
  }
}

namespace {
void VisitJniStrongRootsForGc(runtime::VMState& state, gc::ExternalMarkFn mark,
                              void* mark_ctx);
}  // namespace

void InitJNIEnvExt(JNIEnvExt* env, JavaVMExt* vm, VMState* state) {
  static std::once_flag jni_gc_visitor_once;
  std::call_once(jni_gc_visitor_once,
                 [] { gc::AddStateRootVisitor(&VisitJniStrongRootsForGc); });
  env->functions = &kJniTable;
  env->vmstate = state;
  env->heap_owned = false;
  env->vm = vm;
  g_session_env.store(env, std::memory_order_release);
  g_session_state.store(state, std::memory_order_release);
  g_thread_env = env;  // 初始化线程（main/宿主测试线程）直接可用
  if (vm != nullptr) {
    vm->vmstate = state;
    vm->Attach(env);
    if (env->vm != vm) env->vm = vm;
    runtime::SetVmThreadLifecycleHooks(&kJniLifecycleHooks);
  }
  RegisterEnvForState(state, env);  // 解释器 VMState -> JNIEnvExt 映射
  if (state != nullptr) {
    state->native_method_dispatch =
        static_cast<runtime::NativeMethodDispatch>(&InvokeNativeTrampoline);
  }
}

LocalRefTable& JNIEnvExt::Locals() {
  // 每个 Java OS 线程拥有自己的 JNIEnvExt（含 local ref 表），无需按 task 分槽。
  return locals;
}

void VisitJniStrongRoots(void (*visit)(void* ctx, void* obj), void* ctx) {
  if (visit == nullptr) return;
  JNIEnvExt* session = g_session_env.load(std::memory_order_acquire);
  JavaVMExt* vm = session != nullptr ? session->vm : nullptr;
  if (vm == nullptr) return;
  vm->globals.VisitStrong([&](runtime::ObjHeader* obj) { visit(ctx, obj); });
  std::vector<JNIEnvExt*> envs;
  {
    std::lock_guard<std::mutex> lk(vm->attached_mu);
    envs = vm->attached;
  }
  for (JNIEnvExt* env : envs) {
    if (env == nullptr) continue;
    env->locals.VisitStrong([&](runtime::ObjHeader* obj) { visit(ctx, obj); });
    for (const CriticalPin& pin : env->critical_pins) {
      if (pin.array != nullptr) visit(ctx, pin.array);
    }
  }
}

void VisitJniStrongRootsForState(VMState* state,
                                 void (*visit)(void* ctx, void* obj), void* ctx) {
  if (visit == nullptr) return;
  JNIEnvExt* session = state != nullptr ? FindEnvForState(state)
                                        : g_session_env.load(std::memory_order_acquire);
  JavaVMExt* vm = session != nullptr ? session->vm : nullptr;
  if (vm == nullptr) return;
  vm->globals.VisitStrong([&](runtime::ObjHeader* obj) { visit(ctx, obj); });
  std::vector<JNIEnvExt*> envs;
  {
    std::lock_guard<std::mutex> lk(vm->attached_mu);
    envs = vm->attached;
  }
  for (JNIEnvExt* env : envs) {
    if (env == nullptr) continue;
    env->locals.VisitStrong([&](runtime::ObjHeader* obj) { visit(ctx, obj); });
    for (const CriticalPin& pin : env->critical_pins) {
      if (pin.array != nullptr) visit(ctx, pin.array);
    }
  }
}

namespace {
void VisitJniStrongRootsForGc(runtime::VMState& state, gc::ExternalMarkFn mark,
                              void* mark_ctx) {
  VisitJniStrongRootsForState(&state, mark, mark_ctx);
}
}  // namespace

void ReleaseTaskLocalRefs(void* /*task*/) {
  // per-thread env 随线程 detach 释放（ReleaseThreadEnv）。
}

jobject EncodeJObject(JNIEnvExt* env, ObjHeader* obj) { return EncodeObj(env, obj); }

ObjHeader* DecodeJObject(JNIEnvExt* env, jobject ref) { return DecodeObj(env, ref); }

// method/field ID = VMethod*/VField* 的不透明编码（EncodeArtMethod/EncodeArtField 等价物）
jmethodID EncodeMethodId(VMethod* m) { return reinterpret_cast<jmethodID>(m); }

VMethod* DecodeMethodId(jmethodID id) { return reinterpret_cast<VMethod*>(id); }

jfieldID EncodeFieldId(VField* f) { return reinterpret_cast<jfieldID>(f); }

VField* DecodeFieldId(jfieldID id) { return reinterpret_cast<VField*>(id); }

// FindClass loader 优先级（jni_internal.cc:393-420 GetClassLoader）
VObject* GetEffectiveClassLoader(JNIEnvExt* e) {
  // 1. nativeLoad/Runtime.nativeLoad 的 ClassLoader override（JNI_OnLoad 期间）
  if (e->class_loader != nullptr) return e->class_loader;
  // 2. 当前帧方法声明类的 loader
  if (e->vmstate != nullptr && !e->vmstate->frame_stack.empty()) {
    const nestvm::runtime::Frame* f = e->vmstate->frame_stack.back();
    if (f != nullptr && f->method != nullptr && f->method->declaring != nullptr) {
      return f->method->declaring->class_loader;
    }
  }
  // 3. system loader（M2 无）-> 4. boot（nullptr）
  return nullptr;
}

// NormalizeJniClassDescriptor（docs 15.6）：dot -> slash；数组/基本类型直通
std::string NormalizeJniClassDescriptor(const char* name) {
  std::string desc;
  if (name == nullptr) return desc;
  if (name[0] == '[' || name[0] == 'L') {
    desc = name;
  } else if (std::strchr("VZBSCIJFD", name[0]) != nullptr && name[1] == 0) {
    desc = name;
  } else {
    desc.reserve(std::strlen(name) + 2);
    for (const char* p = name; *p != 0; p++) desc.push_back(*p == '.' ? '/' : *p);
    if (desc == "int") desc = "I";
    else if (desc == "long") desc = "J";
    else if (desc == "float") desc = "F";
    else if (desc == "double") desc = "D";
    else if (desc == "boolean") desc = "Z";
    else if (desc == "byte") desc = "B";
    else if (desc == "short") desc = "S";
    else if (desc == "char") desc = "C";
    else if (desc == "void") desc = "V";
    else desc = "L" + desc + ";";
  }
  return desc;
}

NativeCallScope::NativeCallScope(JNIEnvExt* env, jint capacity)
    : table_(&env->Locals()) {
  (void)capacity;
  table_->PushFrame();
#if NESTVM_CALL_DIAGNOSTICS
  if (NativeDiagActive()) {
    NESTVM_JNI_DIAG("scope+", "depth=" + std::to_string(table_->frame_depth()) +
                                 " native=" + NativeDiagCurrentNative());
  }
#endif
}

NativeCallScope::~NativeCallScope() {
#if NESTVM_CALL_DIAGNOSTICS
  size_t before = table_->frame_depth();
#endif
  table_->PopFrame();
#if NESTVM_CALL_DIAGNOSTICS
  if (NativeDiagActive()) {
    NESTVM_JNI_DIAG("scope-", "depth " + std::to_string(before) + "->" +
                                 std::to_string(table_->frame_depth()) + " native=" +
                                 NativeDiagCurrentNative());
  }
#endif
}

}  // namespace nestvm::jni
