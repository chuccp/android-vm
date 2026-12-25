#include "core/builtins.h"
#include <android/log.h>
#include "core/builtins_api/builtins.h"
#include "core/builtins_api/common.h"
#include "core/builtins_api/exceptions.h"
#include "core/builtins_api/reflect.h"
#include "core/builtins_api/string.h"
#include "core/builtins_api/system.h"
#include "core/builtins_api/unsafe.h"
#include "core/builtins_reflect_internal.h"
#include "core/class_linker.h"
#include "core/exception.h"
#include "core/interpreter.h"
#include "core/lib_object_factory.h"

#include <cstdint>
#include <string>
#include <vector>

namespace nestvm::runtime {
using namespace object_access;

Value ClsGetSuperclass(VMState &state, VObject *self, const Value *args,
                       size_t n, bool *ok) {
  (void)state;
  (void)args;
  (void)n;
  (void)ok;
  VClass *k = reinterpret_cast<VClass *>(self);
  Value r{};
  if (k != nullptr && !k->IsInterface() && !k->is_primitive) {
    r.ref = reinterpret_cast<ObjHeader *>(k->super_class);
  }
  return r;
}
Value ClsGetInterfaces(VMState &state, VObject *self, const Value *args,
                       size_t n, bool *ok) {
  (void)args;
  (void)n;
  VClass *k = reinterpret_cast<VClass *>(self);
  VClass *cls_class = state.linker->FindClass("Ljava/lang/Class;");
  VArray *arr = state.linker->AllocArray(
      state.linker->FindArrayClass(cls_class),
      k != nullptr ? static_cast<int32_t>(k->interfaces.size()) : 0);
  if (arr == nullptr) {
    ThrowOOM(state, "getInterfaces");
    *ok = false;
    return Value{};
  }
  if (k != nullptr) {
    for (size_t i = 0; i < k->interfaces.size(); i++) {
      ArrSetRef(arr, static_cast<int32_t>(i),
                reinterpret_cast<ObjHeader *>(k->interfaces[i]));
    }
  }
  Value r{};
  r.ref = arr;
  return r;
}
// Class.getDeclaredClasses() / getClasses()：按 descriptor 前缀枚举成员类
// （同一 ClassLoader 下 "L<outer>$<Simple>;" 且 Simple 不含 '$'）。
static Value ClsCollectMemberClasses(VMState &state, VClass *k, bool public_only) {
  Value r{};
  std::vector<VClass *> out;
  if (k != nullptr && !k->is_array && !k->is_primitive &&
      !k->descriptor.empty() && k->descriptor[0] == 'L' &&
      k->descriptor.back() == ';' && state.linker != nullptr) {
    std::string outer = k->descriptor.substr(1, k->descriptor.size() - 2);
    std::string prefix = "L" + outer + "$";
    std::vector<VClass *> all = state.linker->AllClassesSnapshot();
    for (VClass *c : all) {
      if (c == nullptr || c == k || c->is_array || c->is_primitive) continue;
      const std::string &d = c->descriptor;
      if (d.size() <= prefix.size() + 1 || d.compare(0, prefix.size(), prefix) != 0) continue;
      if (d.back() != ';') continue;
      std::string simple = d.substr(prefix.size(), d.size() - prefix.size() - 1);
      if (simple.empty() || simple.find_first_of("$0123456789") != std::string::npos) continue;
      if (c->class_loader != k->class_loader) continue;
      if (public_only && (c->access_flags & kAccPublic) == 0) continue;
      out.push_back(c);
    }
  }
  VClass *cls_class = state.linker->FindClass("Ljava/lang/Class;");
  VArray *arr = state.linker->AllocArray(state.linker->FindArrayClass(cls_class),
                                         static_cast<int32_t>(out.size()));
  if (arr == nullptr) {
    ThrowOOM(state, "getDeclaredClasses");
    return Value{};
  }
  for (size_t i = 0; i < out.size(); i++) {
    ArrSetRef(arr, static_cast<int32_t>(i), reinterpret_cast<ObjHeader *>(out[i]));
  }
  r.ref = arr;
  return r;
}

Value ClsGetDeclaredClasses(VMState &state, VObject *self, const Value *args,
                            size_t n, bool *ok) {
  (void)args;
  (void)n;
  *ok = true;
  return ClsCollectMemberClasses(state, reinterpret_cast<VClass *>(self), false);
}

Value ClsGetClasses(VMState &state, VObject *self, const Value *args,
                    size_t n, bool *ok) {
  (void)args;
  (void)n;
  *ok = true;
  return ClsCollectMemberClasses(state, reinterpret_cast<VClass *>(self), true);
}

Value ClsIsAssignableFrom(VMState &state, VObject *self, const Value *args,
                          size_t n, bool *ok) {
  (void)state;
  (void)n;
  (void)ok;
  VClass *k = reinterpret_cast<VClass *>(self);
  VClass *other = (n > 0) ? reinterpret_cast<VClass *>(args[0].ref) : nullptr;
  Value r{};
  r.i =
      (k != nullptr && other != nullptr && k->IsAssignableFrom(other)) ? 1 : 0;
  return r;
}
Value ClsIsInstance(VMState &state, VObject *self, const Value *args, size_t n,
                    bool *ok) {
  (void)state;
  (void)n;
  (void)ok;
  VClass *k = reinterpret_cast<VClass *>(self);
  ObjHeader *o = (n > 0) ? args[0].ref : nullptr;
  Value r{};
  r.i = (k != nullptr && o != nullptr && o->klass != nullptr &&
         k->IsAssignableFrom(o->klass))
            ? 1
            : 0;
  return r;
}
Value ClsCast(VMState &state, VObject *self, const Value *args, size_t n,
              bool *ok) {
  VClass *k = reinterpret_cast<VClass *>(self);
  ObjHeader *o = (n > 0) ? args[0].ref : nullptr;
  if (o != nullptr && k != nullptr && o->klass != nullptr &&
      !k->IsAssignableFrom(o->klass)) {
    ThrowClassCastException(state, o->klass->descriptor, k->descriptor);
    *ok = false;
    return Value{};
  }
  Value r{};
  r.ref = o;
  return r;
}
Value ClsAsSubclass(VMState &state, VObject *self, const Value *args, size_t n,
                    bool *ok) {
  (void)ok;
  VClass *k = reinterpret_cast<VClass *>(self);
  VClass *other = (n > 0) ? reinterpret_cast<VClass *>(args[0].ref) : nullptr;
  // AOSP Class.asSubclass: this = 子类 Class，参数 = 目标父类；判断
  // 目标父类是否可从 this 赋值（other.isAssignableFrom(this)）。
  if (other != nullptr && k != nullptr && other->IsAssignableFrom(k)) {
    Value r{};
    r.ref = reinterpret_cast<ObjHeader *>(k);
    return r;
  }
  ThrowClassCastException(state, k != nullptr ? k->descriptor : "null",
                          other != nullptr ? other->descriptor : "java.lang.Object");
  *ok = false;
  return Value{};
}
Value ClsIsInterface(VMState &state, VObject *self, const Value *args, size_t n,
                     bool *ok) {
  (void)state;
  (void)args;
  (void)n;
  (void)ok;
  VClass *k = reinterpret_cast<VClass *>(self);
  Value r{};
  r.i = (k != nullptr && k->IsInterface()) ? 1 : 0;
  return r;
}
Value ClsIsEnum(VMState &state, VObject *self, const Value *args, size_t n,
                bool *ok) {
  (void)state;
  (void)args;
  (void)n;
  (void)ok;
  VClass *k = reinterpret_cast<VClass *>(self);
  Value r{};
  bool is_enum = false;
  if (k != nullptr && k->super_class != nullptr &&
      k->super_class->descriptor == "Ljava/lang/Enum;") {
    is_enum = true;
  }
  r.i = is_enum ? 1 : 0;
  return r;
}
// Class.isAnnotation（ACC_ANNOTATION 0x2000）：Jackson 的注解内省面必需，
// 缺失会让 ObjectMapper 反序列化在注解判定处抛 NoSuchMethodError。
Value ClsIsAnnotation(VMState &state, VObject *self, const Value *args,
                      size_t n, bool *ok) {
  (void)state;
  (void)args;
  (void)n;
  (void)ok;
  VClass *k = reinterpret_cast<VClass *>(self);
  Value r{};
  r.i = (k != nullptr && (k->access_flags & 0x2000u) != 0) ? 1 : 0;
  return r;
}
Value ClsIsArray(VMState &state, VObject *self, const Value *args, size_t n,
                 bool *ok) {
  (void)state;
  (void)args;
  (void)n;
  (void)ok;
  VClass *k = reinterpret_cast<VClass *>(self);
  Value r{};
  r.i = (k != nullptr && k->is_array) ? 1 : 0;
  return r;
}
Value ClsIsPrimitive(VMState &state, VObject *self, const Value *args, size_t n,
                     bool *ok) {
  (void)state;
  (void)args;
  (void)n;
  (void)ok;
  VClass *k = reinterpret_cast<VClass *>(self);
  Value r{};
  r.i = (k != nullptr && k->is_primitive) ? 1 : 0;
  return r;
}

Value ClsIsRecord(VMState &state, VObject *self, const Value *args, size_t n,
                  bool *ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value result{};
  VClass *klass = reinterpret_cast<VClass *>(self);
  result.i = klass != nullptr && (klass->access_flags & 0x10000u) != 0 ? 1 : 0;
  return result;
}
Value ClsGetComponentType(VMState &state, VObject *self, const Value *args,
                          size_t n, bool *ok) {
  (void)state;
  (void)args;
  (void)n;
  (void)ok;
  VClass *k = reinterpret_cast<VClass *>(self);
  Value r{};
  if (k != nullptr && k->is_array) {
    r.ref = reinterpret_cast<ObjHeader *>(k->component_type);
  }
  return r;
}
// Class.getPackage()/getPackageName()：包名 = 二进制名去掉末段（内部类 $ 保留
// 在外层类上）；getPackage 返回 lib java.lang.Package（函数面）。
// Class.getCanonicalName()：AOSP 口径 = 二进制名（'/'→'.'，内部类 $ 保留；
// 数组为 "[...;" 的 canonical 形；原始类型即名本身）。此前误接 getSimpleName
// 会让 Lifecycle 等按 lastIndexOf('.') 截取时越界（begin>length 事故根因）。
Value ClsGetCanonicalName(VMState &state, VObject *self, const Value *args,
                          size_t n, bool *ok) {
  (void)args;
  (void)n;
  VClass *k = reinterpret_cast<VClass *>(self);
  std::string name;
  if (k != nullptr) {
    const std::string &d = k->descriptor;
    if (d.size() >= 2 && d.front() == 'L' && d.back() == ';') {
      name = d.substr(1, d.size() - 2);
    } else if (!d.empty() && d.front() == '[') {
      // 数组：canonical 形 = 元素 canonical + "[]"（基本类型用关键字名）
      int dims = 0;
      while (dims < static_cast<int>(d.size()) && d[dims] == '[')
        dims++;
      std::string elem = d.substr(dims);
      std::string base;
      if (elem.size() >= 2 && elem.front() == 'L' && elem.back() == ';') {
        base = elem.substr(1, elem.size() - 2);
        for (char &c : base) {
          if (c == '/')
            c = '.';
        }
      } else if (!elem.empty()) {
        switch (elem[0]) {
        case 'I':
          base = "int";
          break;
        case 'J':
          base = "long";
          break;
        case 'Z':
          base = "boolean";
          break;
        case 'B':
          base = "byte";
          break;
        case 'S':
          base = "short";
          break;
        case 'C':
          base = "char";
          break;
        case 'F':
          base = "float";
          break;
        case 'D':
          base = "double";
          break;
        case 'V':
          base = "void";
          break;
        default:
          base = elem;
          break;
        }
      }
      name = base;
      for (int i = 0; i < dims; i++)
        name += "[]";
    } else {
      name = d;
    }
    for (char &c : name) {
      if (c == '/')
        c = '.';
    }
  }
  return MakeStr(state, std::u16string(name.begin(), name.end()), ok);
}

Value ClsGetPackageName(VMState &state, VObject *self, const Value *args,
                        size_t n, bool *ok) {
  (void)args;
  (void)n;
  VClass *k = reinterpret_cast<VClass *>(self);
  std::string pkg;
  if (k != nullptr) {
    std::string d = k->descriptor;
    if (!d.empty() && d[0] == 'L' && d.back() == ';')
      d = d.substr(1, d.size() - 2);
    size_t slash = d.rfind('/');
    if (slash != std::string::npos) {
      pkg = d.substr(0, slash);
      for (char &ch : pkg) {
        if (ch == '/')
          ch = '.';
      }
    }
  }
  return MakeStr(state, std::u16string(pkg.begin(), pkg.end()), ok);
}

Value ClsGetPackage(VMState &state, VObject *self, const Value *args, size_t n,
                    bool *ok) {
  Value r{};
  bool name_ok = true;
  Value name = ClsGetPackageName(state, self, args, n, &name_ok);
  if (!name_ok || name.ref == nullptr) {
    if (!state.HasPendingException()) {
      state.ThrowNew("Ljava/lang/InternalError;",
                     "Class.getPackage: package name unavailable");
    }
    *ok = false;
    return r;
  }
  *ok = true;
  if (static_cast<VString *>(name.ref)->length == 0)
    return r; // default package = null
  bool lib_ok = true;
  // lib Package 构造面：(String, Module)（JDK11 形态；module = unnamed module）
  Value cargs[2] = {};
  cargs[0] = name;
  VObject *pkg = NewLibObject(state, "Ljava/lang/Package;",
                              {"Ljava/lang/String;", "Ljava/lang/Module;"},
                              cargs, 2, &lib_ok);
  if (!lib_ok) {
    if (!state.HasPendingException()) {
      state.ThrowNew("Ljava/lang/NoClassDefFoundError;",
                     "Class.getPackage: java.lang.Package unavailable");
    }
    *ok = false;
    return r;
  }
  r.ref = reinterpret_cast<ObjHeader *>(pkg);
  return r;
}

namespace {
const char *PrimitiveKeyword(char c) {
  switch (c) {
  case 'Z': return "boolean";
  case 'B': return "byte";
  case 'S': return "short";
  case 'C': return "char";
  case 'I': return "int";
  case 'J': return "long";
  case 'F': return "float";
  case 'D': return "double";
  case 'V': return "void";
  default: return nullptr;
  }
}
std::string ClassSimpleNameOf(const VClass *k) {
  if (k == nullptr) return "";
  const std::string &d = k->descriptor;
  if (d.size() == 1) {
    const char *kw = PrimitiveKeyword(d[0]);
    return kw != nullptr ? kw : d;
  }
  if (!d.empty() && d[0] == '[') {
    // Java：数组 simpleName = 元素 simpleName + "[]"（多维数组递归展开）
    return ClassSimpleNameOf(k->component_type) + "[]";
  }
  if (d.size() >= 2 && d.front() == 'L' && d.back() == ';') {
    std::string name = d.substr(1, d.size() - 2);
    size_t slash = name.rfind('/');
    if (slash != std::string::npos) name = name.substr(slash + 1);
    size_t dollar = name.rfind('$');
    if (dollar != std::string::npos) name = name.substr(dollar + 1);
    return name;
  }
  return d;
}
}  // namespace

Value ClsGetSimpleName(VMState &state, VObject *self, const Value *args,
                       size_t n, bool *ok) {
  (void)args;
  (void)n;
  VClass *k = reinterpret_cast<VClass *>(self);
  std::string name = ClassSimpleNameOf(k);
  return MakeStr(state, std::u16string(name.begin(), name.end()), ok);
}
// Class.isAnonymousClass/isLocalClass/isMemberClass/isSynthetic（缺口 6：Gson
// 反射面）。前三者按 dex 二进制名约定（与 ClsGetSimpleName 同口径，OpenJDK
// 面依赖 InnerClasses 属性、本 VM Class 名面沿二进制名约定）：
//   尾段 $<纯数字>        -> 匿名类（Outer$1）
//   尾段 $<数字开头非纯数> -> 局部类（Outer$1Inner）
//   尾段 $<非数字开头>    -> 成员类（Outer$Inner）
//   无 $                  -> 三者皆否。
namespace {
enum class InnerNameKind { kTopLevel, kMember, kLocal, kAnonymous };
InnerNameKind ClassInnerNameKind(const VClass *k) {
  if (k == nullptr)
    return InnerNameKind::kTopLevel;
  std::string d = k->descriptor;
  if (d.size() < 3 || d[0] != 'L' || d.back() != ';')
    return InnerNameKind::kTopLevel;
  d = d.substr(1, d.size() - 2);
  size_t slash = d.rfind('/');
  if (slash != std::string::npos)
    d = d.substr(slash + 1);
  size_t dollar = d.rfind('$');
  if (dollar == std::string::npos || dollar + 1 >= d.size()) {
    return InnerNameKind::kTopLevel;
  }
  std::string tail = d.substr(dollar + 1);
  bool first_digit = tail[0] >= '0' && tail[0] <= '9';
  bool all_digits = first_digit;
  for (size_t i = 1; i < tail.size(); i++) {
    if (tail[i] < '0' || tail[i] > '9')
      all_digits = false;
  }
  if (all_digits)
    return InnerNameKind::kAnonymous;
  return first_digit ? InnerNameKind::kLocal : InnerNameKind::kMember;
}
} // namespace
Value ClsIsAnonymousClass(VMState &state, VObject *self, const Value *args,
                          size_t n, bool *ok) {
  (void)state;
  (void)args;
  (void)n;
  (void)ok;
  Value r{};
  r.i = (ClassInnerNameKind(reinterpret_cast<VClass *>(self)) ==
         InnerNameKind::kAnonymous)
            ? 1
            : 0;
  return r;
}
Value ClsIsLocalClass(VMState &state, VObject *self, const Value *args,
                      size_t n, bool *ok) {
  (void)state;
  (void)args;
  (void)n;
  (void)ok;
  Value r{};
  r.i = (ClassInnerNameKind(reinterpret_cast<VClass *>(self)) ==
         InnerNameKind::kLocal)
            ? 1
            : 0;
  return r;
}
Value ClsIsMemberClass(VMState &state, VObject *self, const Value *args,
                       size_t n, bool *ok) {
  (void)state;
  (void)args;
  (void)n;
  (void)ok;
  Value r{};
  r.i = (ClassInnerNameKind(reinterpret_cast<VClass *>(self)) ==
         InnerNameKind::kMember)
            ? 1
            : 0;
  return r;
}
Value ClsIsSynthetic(VMState &state, VObject *self, const Value *args, size_t n,
                     bool *ok) {
  (void)state;
  (void)args;
  (void)n;
  (void)ok;
  VClass *k = reinterpret_cast<VClass *>(self);
  Value r{};
  // ACC_SYNTHETIC（dex class_def access_flags 位；与 Class.isSynthetic Java 面
  // getModifiers()&0x1000 同口径）
  r.i = (k != nullptr && (k->access_flags & 0x1000u) != 0) ? 1 : 0;
  return r;
}
Value ClsGetModifiers(VMState &state, VObject *self, const Value *args,
                      size_t n, bool *ok) {
  (void)state;
  (void)args;
  (void)n;
  (void)ok;
  VClass *k = reinterpret_cast<VClass *>(self);
  uint32_t flags = k != nullptr ? (k->access_flags & 0xffffu) : 0u;
  // ART 语义（jvmti ClassGetModifiers 同口径）：内嵌类的 Java 语言修饰符
  // （STATIC/PRIVATE/PROTECTED…）只存在于 class 级系统注解
  // Ldalvik/annotation/InnerClass; 的 accessFlags——dex class_def 里既没有
  // STATIC，也把 PRIVATE 内嵌类记成 PUBLIC。InnerClass 注解存在时整组替换，
  // 不能按位叠加（叠加会出现 PUBLIC|PRIVATE 非法组合）。缺失该注解时回落
  // class_def 低 16 位。Jackson ClassUtil.isNonStaticInnerClass 依赖 STATIC
  // 位判定（否则静态嵌套类被当作非静态成员类拒绝实例化）。
  if (k != nullptr && k->dex_file != nullptr) {
    std::vector<DexAnnoItem> annos;
    dex::DexFile *dex = nullptr;
    if (LoadClassAnnotations(self, &annos, &dex)) {
      for (const auto &a : annos) {
        if (a.type != "Ldalvik/annotation/InnerClass;")
          continue;
        for (const auto &e : a.elems) {
          if (e.first == "accessFlags" && e.second.k == DexAnnoVal::K::kInt) {
            flags = static_cast<uint32_t>(e.second.i) & 0xffffu;
          }
        }
        break;
      }
    }
  }
  Value r{};
  r.i = static_cast<int32_t>(flags);
  return r;
}
Value ClsGetEnumConstants(VMState &state, VObject *self, const Value *args,
                          size_t n, bool *ok) {
  (void)args;
  (void)n;
  VClass *k = reinterpret_cast<VClass *>(self);
  // AOSP getEnumConstants：非枚举返回 null
  if (k == nullptr || k->super_class == nullptr ||
      k->super_class->descriptor != "Ljava/lang/Enum;") {
    return Value{};
  }
  // ART 语义：getEnumConstantsShared 经 values() 触发枚举类初始化。未初始化
  // 直接读 static_storage 会得到空表，违反枚举类初始化语义。
  {
    Value init_args[1] = {};
    init_args[0].ref = reinterpret_cast<ObjHeader *>(k);
    bool init_ok = true;
    UnsafeEnsureClassInitialized(state, nullptr, init_args, 1, &init_ok);
    if (!init_ok || state.HasPendingException()) {
      *ok = false;
      return Value{};
    }
  }
  std::vector<ObjHeader *> consts;
  for (auto &f : k->static_fields) {
    if (f.type_descriptor == k->descriptor &&
        f.offset < k->static_storage.size()) {
      ObjHeader *o = k->static_storage[f.offset].ref;
      if (o != nullptr)
        consts.push_back(o);
    }
  }
  // AOSP：返回组件为枚举类本身的数组（[L<Enum>;）——运行时数组类决定下游
  // (Enum[])/具体枚举[] checkcast 的数组协变成败，不得退化为
  // [Ljava/lang/Object;。
  VArray *arr = state.linker->AllocArray(state.linker->FindArrayClass(k),
                                         static_cast<int32_t>(consts.size()));
  if (arr == nullptr) {
    ThrowOOM(state, "getEnumConstants");
    *ok = false;
    return Value{};
  }
  for (size_t i = 0; i < consts.size(); i++)
    ArrSetRef(arr, static_cast<int32_t>(i), consts[i]);
  Value r{};
  r.ref = arr;
  return r;
}
Value ClsDesiredAssertionStatus(VMState &state, VObject *self,
                                const Value *args, size_t n, bool *ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  (void)ok;
  Value r{};
  r.i = 0; // Android 默认断言关闭
  return r;
}
static VObject *ForNameCallerClassLoader(VMState &state) {
  // 跳过 Class/反射实现帧，取真正发起 Class.forName 的 guest 方法所在类。
  for (auto it = state.frame_stack.rbegin(); it != state.frame_stack.rend();
       ++it) {
    Frame *f = *it;
    if (f == nullptr || f->method == nullptr || f->method->declaring == nullptr)
      continue;
    VClass *d = f->method->declaring;
    const std::string &desc = d->descriptor;
    if (desc == "Ljava/lang/Class;" ||
        desc.rfind("Ljava/lang/reflect/", 0) == 0 ||
        desc.rfind("Lsun/reflect/", 0) == 0)
      continue;
    return d->class_loader;
  }
  return nullptr;
}

Value ClsForName(VMState &state, VObject *self, const Value *args, size_t n,
                 bool *ok) {
  (void)self;
  std::string dot = (n > 0 && args[0].ref != nullptr) ? Mutf8Arg(args[0]) : "";
  std::string desc = classpath::DotToDescriptor(dot);
  VObject *loader = nullptr;
  if (n > 2) {
    // Class.forName(name, initialize, loader)：显式 loader（可为 null = bootstrap）。
    loader = static_cast<VObject *>(args[2].ref);
  } else {
    // AOSP Class.forName(String)：等价于 Class.forName(name, true,
    // Reflection.getCallerClass().getClassLoader())。不能退化成 bootstrap，
    // 否则应用代码 Class.forName 自己 dex 里的类（多 dex/可选依赖）全部 CNFE。
    loader = ForNameCallerClassLoader(state);
    if (loader == nullptr && state.linker != nullptr &&
        state.linker->loaders().default_app() != nullptr) {
      loader = state.linker->loaders().default_app()->loader_object;
    }
  }
  const bool dbgFor = (dot == "java.lang.String" || dot.find("BundleMetaInfo") != std::string::npos ||
                       dot.find("BundleVersionInfo") != std::string::npos);
  if (dbgFor) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmForDbg",
                        "pre dot=%s desc=%s n=%zu loader=%p pending=%d caller_pending_before=1",
                        dot.c_str(), desc.c_str(), n, (void*)loader,
                        (int)state.HasPendingException());
  }
  VClass *k = state.linker->FindClass(&state, loader, desc);
  if (dbgFor) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmForDbg",
                        "post dot=%s found=%d pending=%d", dot.c_str(), k ? 1 : 0,
                        (int)state.HasPendingException());
  }
  if (dot.find("servertransaction") != std::string::npos) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmDiag", "forName %s -> %s pending=%d", dot.c_str(), k ? "ok" : "null", (int)state.HasPendingException());
  }
  if (k == nullptr) {
    if (!state.HasPendingException()) {
      // 诊断面：查无类名/链上错误随消息带出（被包装异常时可见根因）
      std::string msg = dot;
      if (!state.linker->last_error().empty()) {
        msg += " (linker: " + state.linker->last_error() + ")";
      }
      std::fprintf(stderr, "nestvm: Class.forName not found: %s\n", msg.c_str());
      state.ThrowNew("Ljava/lang/ClassNotFoundException;", msg);
    }
    *ok = false;
    return Value{};
  }
  Value r{};
  r.ref = reinterpret_cast<ObjHeader *>(k);
  return r;
}
Value ClsGetClassLoader(VMState &state, VObject *self, const Value *args,
                        size_t n, bool *ok) {
  (void)args;
  (void)n;
  VClass *k = reinterpret_cast<VClass *>(self);
  Value r{};
  if (k != nullptr && k->class_loader != nullptr) {
    r.ref = k->class_loader;
    *ok = true;
    return r;
  }
  // Classes loaded by the VM boot loader have no explicit ClassLoader object
  // in the registry. Android still exposes a non-null BootClassLoader, so
  // allocate a stable plain ClassLoader stand-in for boot-loaded classes.
  if (state.linker != nullptr) {
    VClass *boot_cls = state.linker->FindClass("Ljava/lang/ClassLoader;");
    if (boot_cls != nullptr) {
      VObject *boot = state.linker->AllocObject(boot_cls);
      if (boot != nullptr) r.ref = reinterpret_cast<ObjHeader *>(boot);
    }
  }
  *ok = true;
  return r;
}
// ---- Class.getPrimitiveClass（Boolean.TYPE 等 <clinit> 语义面）----

} // namespace nestvm::runtime
