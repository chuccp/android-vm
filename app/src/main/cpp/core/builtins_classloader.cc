// ClassLoader/DexFile 双亲委派面 + ClassLoader 资源面（ServiceLoader/URL）。
// 纯移动自 core/builtins.cc（零行为变更；注册/绑定仍在 registrar）。
//
// 【GMP 多 Carrier】内存 dex 的位置名计数器（g_mem_loc / g_dexfile_loc）已由
// thread_local 改为进程级共享 + 原子自增：假定同一进程同一时刻只有一个活跃
// VM 会话（AppProcessManager 只有单个 active_id_），多 Carrier 下位置名不重名
// （原先各线程各自从 1 开始会撞名）；单线程下计数与原实现完全一致。

#include "core/builtins.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <new>
#include <set>
#include <string>
#include <time.h>
#include <unordered_map>
#include <utility>
#include <vector>

#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/time.h>
#include <unistd.h>

#include <dirent.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <arpa/inet.h>

#include <android/log.h>
#include "core/exception.h"

#include "core/class_linker.h"
#include "core/intrinsic.h"
#include "core/interpreter.h"
#include "classpath/loader_registry.h"
#include "apk_resources/session.h"


#include "core/builtins_api/common.h"
#include "core/builtins_api/reflect.h"
#include "core/builtins_api/string.h"
#include "core/builtins_api/builtins.h"
#include "core/builtins_api/unsafe.h"
#include "core/builtins_api/classloader.h"
#include "core/virtual_invoke.h"
#include "core/lib_object_factory.h"
#include "core/process_context.h"

namespace nestvm::runtime {
using namespace object_access;

// ---- intrinsic 实现（java/lang/ClassLoader 双亲委派模板 + dalvik.system）----

// ClassLoader.loadClass(String) 虚拟调用辅助（Java 回落 / 双亲委派共用）
namespace {
VClass* CallJavaLoadClass(VMState& state, VObject* target, const std::u16string& name) {
  if (target == nullptr || target->klass == nullptr) return nullptr;
  VMethod probe;
  probe.name = "loadClass";
  probe.param_types = {"Ljava/lang/String;"};
  probe.return_type = "Ljava/lang/Class;";
  VMethod* m = target->klass->FindInterfaceImpl(&probe);
  if (m == nullptr) return nullptr;
  VString* s = state.linker->AllocString(name);
  if (s == nullptr) return nullptr;
  Value args[2] = {};
  args[0].ref = target;
  args[1].ref = s;
  Value r{};
  if (!InvokeMethod(state, m, args, 2, &r)) return nullptr;
  return reinterpret_cast<VClass*>(r.ref);
}

// findClass 核心：自身 DexFile 列表顺序查 ClassDef → DefineClass 绑定 loader
VClass* FindClassOwnDex(VMState& state, VObject* self, const std::string& desc) {
  ClassLinker* linker = state.linker;
  classpath::LoaderState* st = linker->loaders().Lookup(self);
  dex::DexFile* dex = nullptr;
  int idx = linker->loaders().FindClassDef(st, desc, &dex);
  if (idx < 0) return nullptr;
  return linker->DefineClass(dex, static_cast<uint32_t>(idx), self);
}

// java/lang/ClassLoader.<init>(ClassLoader)：建 LoaderState 并绑定 self
}  // namespace

// 稳定的 BootClassLoader 单例对象。绑定到启动 LoaderState：其 loadClass /
// findClass 只解析启动类路径，不参与应用 ClassLoader 双亲链。GC 需要固定根。
VObject* EnsureBootClassLoader(VMState& state) {
  if (state.linker == nullptr) return nullptr;
  classpath::LoaderRegistry& reg = state.linker->loaders();
  classpath::LoaderState* boot_state = reg.boot();
  if (boot_state == nullptr) return nullptr;
  if (boot_state->loader_object != nullptr && boot_state->loader_object->klass != nullptr &&
      boot_state->loader_object->klass->descriptor == "Ljava/lang/BootClassLoader;") {
    return boot_state->loader_object;
  }
  VClass* boot_cls = state.linker->FindClass("Ljava/lang/BootClassLoader;");
  if (boot_cls == nullptr) {
    state.ClearException();
    return nullptr;
  }
  VObject* boot = state.linker->AllocObject(boot_cls);
  if (boot == nullptr) return nullptr;
  reg.BindObject(boot, boot_state);
  if (state.heap != nullptr) state.heap->Pin(boot);
  return boot;
}

Value CLInit(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  classpath::LoaderState* parent = nullptr;
  if (n >= 1 && !IsNullArg(args[0])) {
    parent = state.linker->loaders().LookupOrCreate(static_cast<VObject*>(args[0].ref),
                                                    state.linker->loaders().boot());
  }
  classpath::LoaderState* st = state.linker->loaders().CreateLoader(parent, "");
  state.linker->loaders().BindObject(self, st);
  return Value{};
}

// java/lang/ClassLoader.findClass(String)：自身 dex 查找，未命中抛 CNFE
Value CLFindClass(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  std::string name = n >= 1 ? Mutf8Arg(args[0]) : "";
  std::string desc = classpath::DotToDescriptor(name);
  if (VClass* k = FindClassOwnDex(state, self, desc)) {
    Value r{};
    r.ref = k;
    return r;
  }
  state.ThrowNew("Ljava/lang/ClassNotFoundException;", name);
  *ok = false;
  return Value{};
}

// 双亲委派模板共核：parent.loadClass → 自身 findClass → ClassNotFoundException
static Value CLLoadClassDelegation(VMState& state, VObject* self, const Value* args, size_t n,
                                   bool* ok) {
  std::string name = n >= 1 ? Mutf8Arg(args[0]) : "";
  std::string desc = classpath::DotToDescriptor(name);
  classpath::LoaderRegistry& reg = state.linker->loaders();
  classpath::LoaderState* st = reg.Lookup(self);
  classpath::LoaderState* parent =
      st != nullptr ? (st->parent != nullptr ? st->parent : reg.boot()) : reg.boot();
  // 数组类由 VM 依据元素类合成，不交给 Java loadClass（其入参是点号数组名，
  // 各实现普遍不解析，容易错返回元素类本身）。
  if (!desc.empty() && desc.front() == '[') {
    if (VClass* k = state.linker->FindClass(&state, self, desc)) {
      Value r{};
      r.ref = k;
      return r;
    }
    if (state.HasPendingException()) {
      *ok = false;
      return Value{};
    }
    state.ThrowNew("Ljava/lang/ClassNotFoundException;", name);
    *ok = false;
    return Value{};
  }
  // 1. 双亲委派：父加载器先查。boot 父链直接走启动类路径（等价 AOSP
  // BootClassLoader 只查启动类路径，且避免 Class.forName(null) 回落歧义）；
  // 非 boot 父链经父状态的定义加载器虚拟调用 loadClass（default_app 的
  // loader_object 可能已被替换为应用自定义 ClassLoader，不能拿它当父对象）。
  VObject* parent_obj = parent != nullptr ? parent->DefiningLoader() : nullptr;
  if (parent == reg.boot() || parent_obj == nullptr || parent_obj == self ||
      (parent_obj->klass != nullptr &&
       parent_obj->klass->descriptor == "Ljava/lang/BootClassLoader;")) {
    if (VClass* k = state.linker->FindBootClass(&state, desc)) {
      Value r{};
      r.ref = k;
      return r;
    }
    if (state.HasPendingException()) {
      *ok = false;
      return Value{};
    }
  } else {
    std::u16string udot = DecodeModifiedUtf8(name);
    VClass* k = CallJavaLoadClass(state, parent_obj, udot);
    if (state.HasPendingException()) {
      // 仅吞 ClassNotFoundException（模板语义）；其余异常传递
      ObjHeader* ex = state.pending_exception;
      if (ex != nullptr && ex->klass != nullptr &&
          ex->klass->descriptor == "Ljava/lang/ClassNotFoundException;") {
        state.ClearException();
      } else {
        *ok = false;
        return Value{};
      }
    } else if (k != nullptr) {
      Value r{};
      r.ref = k;
      return r;
    }
  }
#if defined(__ANDROID__)
  if (desc == "Landroid/os/Process;" || desc == "Landroid/internal/os/BinderInternal;") {
    dex::DexFile* tmp_dex = nullptr;
    int boot_idx = state.linker->loaders().FindClassDef(
        state.linker->loaders().boot(), desc, &tmp_dex);
    __android_log_print(ANDROID_LOG_INFO, "NestVmCLDiag",
                        "desc=%s self=%s st=%p parent=%p p_obj=%p boot_dexes=%zu "
                        "boot_idx=%d boot_tbl=%d",
                        desc.c_str(),
                        (self && self->klass) ? self->klass->descriptor.c_str() : "-",
                        (void*)st, st ? (void*)st->parent : nullptr,
                        (parent && parent->loader_object) ? (void*)parent->loader_object : nullptr,
                        state.linker->loaders().boot()->dex_files.size(), boot_idx,
                        state.linker->FindBootClass(&state, "Landroid/os/Process;") ? 1 : 0);
  }
#endif

  // 2. 自身 findClass
  if (VClass* k = FindClassOwnDex(state, self, desc)) {
    Value r{};
    r.ref = k;
    return r;
  }
  // 3. broken 模板终点：ClassNotFoundException
  state.ThrowNew("Ljava/lang/ClassNotFoundException;", name);
  *ok = false;
  return Value{};
}

// java/lang/ClassLoader.loadClass(String, boolean)：protected 双亲委派实现。
// 子类覆写 loadClass(String, boolean) 时 super.loadClass(name, resolve) 落到这里。
Value CLLoadClassWithResolve(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok) {
  return CLLoadClassDelegation(state, self, args, n, ok);
}

// java/lang/ClassLoader.loadClass(String)：AOSP/JVM 语义是
//   public Class<?> loadClass(String name) { return loadClass(name, false); }
// 即虚派发到子类可能覆写的 loadClass(String, boolean)。仅在子类确有覆写时
// 走 Java 虚调用（ModuleAutoInitClassLoader 等动态 ClassLoader 依赖此钩子），
// 否则走内置双亲委派模板的快速路径。
Value CLLoadClass(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  // BootClassLoader.loadClass 语义仅启动类路径（findClass -> Class.forName(null)），
  // 直接走启动类表/启动 dex，避免进入 guest 字节码后又回到应用加载器链。
  if (self != nullptr && self->klass != nullptr &&
      self->klass->descriptor == "Ljava/lang/BootClassLoader;") {
    std::string name = n >= 1 ? Mutf8Arg(args[0]) : "";
    std::string desc = classpath::DotToDescriptor(name);
    if (VClass* k = state.linker->FindBootClass(&state, desc)) {
      Value r{};
      r.ref = k;
      return r;
    }
    if (!state.HasPendingException()) {
      state.ThrowNew("Ljava/lang/ClassNotFoundException;", name);
    }
    *ok = false;
    return Value{};
  }
  if (self != nullptr && self->klass != nullptr) {
    VMethod probe;
    probe.name = "loadClass";
    probe.param_types = {"Ljava/lang/String;", "Z"};
    probe.return_type = "Ljava/lang/Class;";
    VMethod* m = self->klass->FindInterfaceImpl(&probe);
    if (m != nullptr && m->declaring != nullptr &&
        m->declaring->descriptor != "Ljava/lang/ClassLoader;") {
      Value full[3] = {};
      full[0].ref = self;
      full[1] = n >= 1 ? args[0] : Value{};
      full[2].i = 0;  // resolve=false
      Value r{};
      if (!InvokeMethod(state, m, full, 3, &r)) {
        *ok = false;
        return Value{};
      }
      return r;
    }
  }
  return CLLoadClassDelegation(state, self, args, n, ok);
}

// BaseDexClassLoader/PathClassLoader/DexClassLoader 构造器 intrinsic 共核：
// dexPath（':' 分隔，.dex/.apk/.jar）+ optDir + libPath + parent → LoaderState
namespace {
void PopulateDexPathList(VMState& state, VObject* loader, classpath::LoaderState* st);

Value BdlInitCore(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
#if defined(__ANDROID__)
  __android_log_print(ANDROID_LOG_INFO, "NestVmMemDexMap",
                      "BdlInitCore dexPath=%s", Mutf8Arg(args[0]).c_str());
#endif
  ClassLinker* linker = state.linker;
  classpath::LoaderRegistry& reg = linker->loaders();
  std::string dex_path = n >= 1 && !IsNullArg(args[0]) ? Mutf8Arg(args[0]) : "";
  std::string lib_path = n >= 3 && !IsNullArg(args[2]) ? Mutf8Arg(args[2]) : "";
  VObject* parent_obj = (n >= 4 && !IsNullArg(args[3])) ? static_cast<VObject*>(args[3].ref) : nullptr;

  classpath::LoaderState* parent =
      parent_obj != nullptr ? reg.LookupOrCreate(parent_obj, reg.boot()) : reg.boot();
  classpath::LoaderState* st = reg.CreateLoader(parent, lib_path);

  for (const std::string& seg : SplitPathList(dex_path)) {
    std::vector<std::vector<uint8_t>> bytes;
    std::string err;
    if (!ReadDexPathBytes(seg, &bytes, &err)) {
      state.ThrowNew("Ljava/io/IOException;", err.empty() ? seg : err);
      *ok = false;
      return Value{};
    }
    // 资源面（M5 ServiceLoader）：zip 段（.apk/.jar）挂资源查询（META-INF/services 等）
    if (seg.size() > 4 && (seg.compare(seg.size() - 4, 4, ".apk") == 0 ||
                           seg.compare(seg.size() - 4, 4, ".jar") == 0)) {
      st->resource_zips.push_back(seg);
    }
    uint64_t cookie = reg.OpenDexSet(seg, std::move(bytes), &err);
    if (cookie == 0) {
      state.ThrowNew("Ljava/io/IOException;", err.empty() ? seg : err);
      *ok = false;
      return Value{};
    }
    for (dex::DexFile* dex : reg.GetDexFiles(cookie)) reg.AttachDex(st, dex);
  }
  reg.BindObject(self, st);
  PopulateDexPathList(state, self, st);
  return Value{};
}

// optDir 在前（DexClassLoader 4 参）/ libPath 在前（BaseDexClassLoader 4 参）不同序：
// 统一按 BdlInitCore 的 (dexPath, -, libPath, parent) 槽位映射
}  // namespace
namespace {
// java.io.File.path 字段读取（File 的路径保存于 private String path）。
std::string ReadGuestFilePath(ObjHeader* file_obj) {
  if (file_obj == nullptr || file_obj->klass == nullptr) return "";
  VObject* obj = reinterpret_cast<VObject*>(file_obj);
  VField* f = FindInstanceField(obj->klass, "path");
  if (f == nullptr) return "";
  ObjHeader* p = GetRefField(obj, f->offset);
  if (p == nullptr || p->klass == nullptr ||
      p->klass->descriptor != "Ljava/lang/String;") {
    return "";
  }
  return reinterpret_cast<VString*>(p)->ToModifiedUtf8();
}

// nativeLibraryPathElements 元素 → 目录字符串。兼容：
// - DexPathList$Element{File path}（VM 生成的热修复可移动元素）
// - AOSP NativeLibraryElement{File path}
// - File / String 元素
std::string NativeLibElementDir(ObjHeader* elem) {
  if (elem == nullptr || elem->klass == nullptr) return "";
  if (elem->klass->descriptor == "Ljava/lang/String;") {
    return reinterpret_cast<VString*>(elem)->ToModifiedUtf8();
  }
  if (elem->klass->descriptor == "Ljava/io/File;") {
    return ReadGuestFilePath(elem);
  }
  VObject* obj = reinterpret_cast<VObject*>(elem);
  VField* pf = FindInstanceField(obj->klass, "path");
  if (pf != nullptr) {
    ObjHeader* pv = GetRefField(obj, pf->offset);
    if (pv != nullptr && pv->klass != nullptr) {
      if (pv->klass->descriptor == "Ljava/io/File;") return ReadGuestFilePath(pv);
      if (pv->klass->descriptor == "Ljava/lang/String;") {
        return reinterpret_cast<VString*>(pv)->ToModifiedUtf8();
      }
    }
  }
  return "";
}

// List<File>（ArrayList 等）→ 目录列表；直接读 ArrayList.elementData/size，
// 避免在此路径上发起 guest 虚调用（可能处于 ClassLoader 初始化/加载路径）。
void AppendNativeDirList(VObject* list, std::vector<std::string>* out) {
  if (list == nullptr || list->klass == nullptr || out == nullptr) return;
  VField* edf = FindInstanceField(list->klass, "elementData");
  VField* szf = FindInstanceField(list->klass, "size");
  if (edf == nullptr || szf == nullptr) return;
  ObjHeader* data = GetRefField(list, edf->offset);
  if (data == nullptr || data->klass == nullptr) return;
  VArray* arr = reinterpret_cast<VArray*>(data);
  int32_t size = GetIField(list, szf->offset);
  if (size < 0) size = 0;
  if (size > arr->length) size = arr->length;
  for (int32_t i = 0; i < size; ++i) {
    ObjHeader* item = reinterpret_cast<ObjHeader*>(arr->load_raw(i));
    if (item == nullptr || item->klass == nullptr) continue;
    std::string dir;
    if (item->klass->descriptor == "Ljava/io/File;") {
      dir = ReadGuestFilePath(item);
    } else if (item->klass->descriptor == "Ljava/lang/String;") {
      dir = reinterpret_cast<VString*>(item)->ToModifiedUtf8();
    }
    if (!dir.empty()) out->push_back(dir);
  }
}

// 按 AOSP DexPathList 字段顺序收集原生库搜索目录：
// API 26+ findLibrary 先查 nativeLibraryPathElements；旧形态/注入方写
// nativeLibraryDirectories 时再查该 List<File>。
std::vector<std::string> CollectNativeLibraryDirs(VMState& state, VObject* class_loader) {
  std::vector<std::string> dirs;
  if (class_loader == nullptr || class_loader->klass == nullptr ||
      state.linker == nullptr) {
    return dirs;
  }
  VField* plf = FindInstanceField(class_loader->klass, "pathList");
  if (plf == nullptr) return dirs;
  ObjHeader* pl_ref = GetRefField(class_loader, plf->offset);
  if (pl_ref == nullptr || pl_ref->klass == nullptr) return dirs;
  VObject* pl = reinterpret_cast<VObject*>(pl_ref);
  std::set<std::string> seen;
  auto add_dir = [&](const std::string& d) {
    if (d.empty()) return;
    std::string norm = d;
    while (norm.size() > 1 && norm.back() == '/') norm.pop_back();
    if (seen.insert(norm).second) dirs.push_back(norm);
  };
  if (VField* ef = FindInstanceField(pl->klass, "nativeLibraryPathElements")) {
    ObjHeader* arr_ref = GetRefField(pl, ef->offset);
    if (arr_ref != nullptr && arr_ref->klass != nullptr) {
      VArray* arr = reinterpret_cast<VArray*>(arr_ref);
      for (int32_t i = 0; i < arr->length; ++i) {
        ObjHeader* item = reinterpret_cast<ObjHeader*>(arr->load_raw(i));
        add_dir(NativeLibElementDir(item));
      }
    }
  }
  if (VField* df = FindInstanceField(pl->klass, "nativeLibraryDirectories")) {
    ObjHeader* list_ref = GetRefField(pl, df->offset);
    if (list_ref != nullptr && list_ref->klass != nullptr) {
      std::vector<std::string> list_dirs;
      AppendNativeDirList(reinterpret_cast<VObject*>(list_ref), &list_dirs);
      for (const std::string& d : list_dirs) add_dir(d);
    }
  }
  return dirs;
}

std::string ProbeNativeLibraryDir(const std::string& dir, const std::string& libname) {
  if (dir.empty() || libname.empty()) return "";
  std::string host_dir = nestvm::runtime::VmPathToHost(dir);
  if (host_dir.empty() || host_dir.rfind("/.nestvm-denied-host-path", 0) == 0) return "";
  const std::string candidate = host_dir + "/" + libname;
  if (::access(candidate.c_str(), R_OK) != 0) return "";
  return nestvm::runtime::HostPathToGuest(candidate);
}
}  // namespace

void SetDexPathListNativeLibraryPaths(VMState& state, VObject* path_list,
                                      const std::string& lib_path) {
  if (path_list == nullptr || path_list->klass == nullptr || state.linker == nullptr) return;
  ClassLinker* linker = state.linker;
  std::vector<std::string> dirs;
  {
    size_t start = 0;
    while (start <= lib_path.size()) {
      size_t colon = lib_path.find(':', start);
      if (colon == std::string::npos) colon = lib_path.size();
      std::string d = lib_path.substr(start, colon - start);
      if (!d.empty()) dirs.push_back(d);
      if (colon == lib_path.size()) break;
      start = colon + 1;
    }
  }
  VClass* file_cls = linker->FindClass("Ljava/io/File;");
  VClass* elem_cls = linker->FindClass("Ldalvik/system/DexPathList$Element;");
  VClass* obj_cls = linker->FindClass("Ljava/lang/Object;");
  if (file_cls == nullptr || elem_cls == nullptr || obj_cls == nullptr) return;
  VClass* obj_arr_cls = linker->FindArrayClass(obj_cls);
  if (obj_arr_cls == nullptr) return;

  // nativeLibraryDirectories: ArrayList<File>
  VObject* dir_list = nullptr;
  {
    bool ok = true;
    dir_list = NewLibObject(state, "Ljava/util/ArrayList;", {}, nullptr, 0, &ok);
  }
  // nativeLibraryPathElements: Object[]，每个元素形如 DexPathList$Element(File path)
  VArray* elem_arr = linker->AllocArray(obj_arr_cls, static_cast<int32_t>(dirs.size()));
  VField* path_f = FindInstanceField(elem_cls, "path");
  VField* zip_f = FindInstanceField(elem_cls, "zip");
  VField* dex_f = FindInstanceField(elem_cls, "dexFile");
  VField* prim_f = FindInstanceField(elem_cls, "isPrimitive");
  for (size_t i = 0; i < dirs.size(); ++i) {
    VObject* dir_file = nullptr;
    {
      std::u16string u(dirs[i].begin(), dirs[i].end());
      VString* ds = linker->AllocString(u);
      if (ds != nullptr) {
        Value arg{};
        arg.ref = ds;
        bool file_ok = true;
        dir_file = NewLibObject(state, "Ljava/io/File;", {"Ljava/lang/String;"}, &arg, 1,
                                &file_ok);
      }
    }
    if (dir_list != nullptr && dir_file != nullptr) {
      Value add_arg{};
      add_arg.ref = dir_file;
      Value add_ret{};
      InvokeVirtualByName(state, dir_list, "add", {"Ljava/lang/Object;"}, "Z", &add_arg, 1,
                          &add_ret);
    }
    if (elem_arr != nullptr && dir_file != nullptr) {
      VObject* elem = linker->AllocObject(elem_cls);
      if (elem != nullptr) {
        if (path_f != nullptr) SetRefField(elem, path_f->offset, reinterpret_cast<ObjHeader*>(dir_file));
        if (zip_f != nullptr) SetRefField(elem, zip_f->offset, nullptr);
        if (dex_f != nullptr) SetRefField(elem, dex_f->offset, nullptr);
        if (prim_f != nullptr) SetIField(elem, prim_f->offset, 0);
        SetArrRef(elem_arr, static_cast<int32_t>(i), reinterpret_cast<ObjHeader*>(elem));
      }
    }
  }
  if (VField* df = FindInstanceField(path_list->klass, "nativeLibraryDirectories")) {
    SetRefField(path_list, df->offset, reinterpret_cast<ObjHeader*>(dir_list));
  }
  if (VField* ef = FindInstanceField(path_list->klass, "nativeLibraryPathElements")) {
    SetRefField(path_list, ef->offset, reinterpret_cast<ObjHeader*>(elem_arr));
  }
  if (state.heap != nullptr) {
    if (dir_list != nullptr) state.heap->Pin(dir_list);
    if (elem_arr != nullptr) state.heap->Pin(elem_arr);
  }
}

// BaseDexClassLoader.findLibrary(String)：按 AOSP DexPathList.findLibrary 语义，
// 以当前 DexPathList 字段（nativeLibraryPathElements / nativeLibraryDirectories）
// 为准解析 <libname>.so；反射注入的搜索目录即时生效。未命中返回 null。
std::string FindNativeLibraryViaClassLoader(VMState& state, VObject* class_loader,
                                            const std::string& libname) {
  if (libname.empty() || class_loader == nullptr || state.linker == nullptr) return "";
  for (const std::string& dir : CollectNativeLibraryDirs(state, class_loader)) {
    std::string found = ProbeNativeLibraryDir(dir, libname);
    if (!found.empty()) return found;
  }
  // 兼容构造期缓存的 LoaderState 搜索路径（覆盖尚未同步字段的旧加载器）。
  classpath::LoaderState* st = state.linker->loaders().Lookup(class_loader);
  if (st != nullptr && !st->native_library_path.empty()) {
    const std::string& lib_path = st->native_library_path;
    size_t start = 0;
    while (start <= lib_path.size()) {
      size_t colon = lib_path.find(':', start);
      if (colon == std::string::npos) colon = lib_path.size();
      std::string found = ProbeNativeLibraryDir(lib_path.substr(start, colon - start), libname);
      if (!found.empty()) return found;
      if (colon == lib_path.size()) break;
      start = colon + 1;
    }
  }
  // 设备安装布局：Context nativeLibraryDir 也属于可查目录（AOSP 安装时加入
  // DexPathList；此处做等价兜底）。
  return ProbeNativeLibraryDir(nestvm::runtime::GetContextNativeLibDir(), libname);
}

Value BDCLFindLibrary(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  std::string libname = (n >= 1 && !IsNullArg(args[0])) ? Mutf8Arg(args[0]) : "";
  std::string found = FindNativeLibraryViaClassLoader(state, self, libname);
  if (found.empty()) return Value{};
  const std::u16string found_u16(found.begin(), found.end());
  VString* s = state.linker->AllocString(found_u16);
  if (s == nullptr) return Value{};
  Value r{};
  r.ref = s;
  return r;
}

Value BDCLInit(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  // (String dexPath, String optDir, String libPath, ClassLoader parent)
  return BdlInitCore(state, self, args, n, ok);
}

Value PCLInit2(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  // (String dexPath, String libPath, ClassLoader parent) → 重排到 4 槽
  Value full[4] = {};
  full[0] = n >= 1 ? args[0] : Value{};
  full[2] = n >= 2 ? args[1] : Value{};
  full[3] = n >= 3 ? args[2] : Value{};
  return BdlInitCore(state, self, full, 4, ok);
}

Value PCLInit1(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  // (String dexPath, ClassLoader parent)
  Value full[4] = {};
  full[0] = n >= 1 ? args[0] : Value{};
  full[3] = n >= 2 ? args[1] : Value{};
  return BdlInitCore(state, self, full, 4, ok);
}

namespace {
// 内存 dex 位置名计数器（进程级共享 + 原子自增；单线程下与原计数一致）。
std::atomic<uint64_t> g_mem_loc = 0;
std::atomic<uint64_t> g_dexfile_loc = 0;
}  // namespace

namespace {
void MapInMemoryDexRegion(VMState& state, const std::vector<uint8_t>& bytes) {
  NamedMemoryMapper mapper = GetNamedMemoryMapper();
#if defined(__ANDROID__)
  __android_log_print(ANDROID_LOG_INFO, "NestVmMemDexMap",
                      "enter size=%zu mapper=%p", bytes.size(),
                      reinterpret_cast<void*>(mapper));
#endif
  if (mapper == nullptr) return;
  uint64_t guest = mapper(state, "apk@classes.dex", bytes.data(), bytes.size());
#if defined(__ANDROID__)
  __android_log_print(ANDROID_LOG_INFO, "NestVmMemDexMap",
                      "map apk@classes.dex size=%zu guest=0x%llx",
                      bytes.size(), (unsigned long long)guest);
#endif
  (void)guest;
}
}  // namespace

namespace {
// AOSP BaseDexClassLoader 构造语义：this.pathList = new DexPathList(this, ...)，
// DexPathList.dexElements 填充与 LoaderState::dex_files 对应的 Element(DexFile)。
// 动态插件/壳（以及 ART 外部 JNI）会通过 pathList.dexElements 检查或合并 dex。
void PopulateDexPathList(VMState& state, VObject* loader, classpath::LoaderState* st) {
  if (loader == nullptr || st == nullptr || state.linker == nullptr) return;
  ClassLinker* linker = state.linker;
  VClass* pl_cls = linker->FindClass("Ldalvik/system/DexPathList;");
  VClass* elem_cls = linker->FindClass("Ldalvik/system/DexPathList$Element;");
  VClass* dex_cls = linker->FindClass("Ldalvik/system/DexFile;");
  VField* pl_field = FindInstanceField(loader->klass, "pathList");
  if (pl_cls == nullptr || elem_cls == nullptr || dex_cls == nullptr || pl_field == nullptr) {
    return;
  }
  VClass* elem_arr_cls = linker->FindArrayClass(elem_cls);
  if (elem_arr_cls == nullptr) return;
  const size_t n = st->dex_files.size();
  VArray* arr = linker->AllocArray(elem_arr_cls, static_cast<int32_t>(n));
  if (arr == nullptr) return;
  VField* path_f = FindInstanceField(elem_cls, "path");
  VField* dex_f = FindInstanceField(elem_cls, "dexFile");
  VField* zip_f = FindInstanceField(elem_cls, "zip");
  VField* prim_f = FindInstanceField(elem_cls, "isPrimitive");
  for (size_t i = 0; i < n; i++) {
    VObject* elem = linker->AllocObject(elem_cls);
    if (elem == nullptr) continue;
    VObject* dex_obj = linker->AllocObject(dex_cls);
    if (dex_obj != nullptr) {
      if (VField* fn = FindInstanceField(dex_cls, "mFileName")) {
        VString* name = linker->AllocString(u"<memory>");
        if (name != nullptr) {
          SetRefField(dex_obj, fn->offset, reinterpret_cast<ObjHeader*>(name));
        }
      }
      if (dex_f != nullptr) SetRefField(elem, dex_f->offset, reinterpret_cast<ObjHeader*>(dex_obj));
      if (i < st->dex_files.size()) {
        linker->loaders().BindDexFileObject(dex_obj, st->dex_files[i]);
      }
    }
    if (path_f != nullptr) SetRefField(elem, path_f->offset, nullptr);
    if (zip_f != nullptr) SetRefField(elem, zip_f->offset, nullptr);
    if (prim_f != nullptr) SetIField(elem, prim_f->offset, 0);
    SetArrRef(arr, static_cast<int32_t>(i), reinterpret_cast<ObjHeader*>(elem));
  }
  VObject* pl = linker->AllocObject(pl_cls);
  if (pl == nullptr) return;
  if (VField* def_ctx = FindInstanceField(pl_cls, "definingContext")) {
    SetRefField(pl, def_ctx->offset, reinterpret_cast<ObjHeader*>(loader));
  }
  if (VField* de = FindInstanceField(pl_cls, "dexElements")) {
    SetRefField(pl, de->offset, reinterpret_cast<ObjHeader*>(arr));
  }
  SetRefField(loader, pl_field->offset, reinterpret_cast<ObjHeader*>(pl));
  SetDexPathListNativeLibraryPaths(state, pl, st->native_library_path);
  __android_log_print(ANDROID_LOG_INFO, "NestVmSyncDpl", "populate loader=%p cls=%s dexs=%zu", (void*)loader,
                      loader->klass ? loader->klass->descriptor.c_str() : "?", n);
}
}  // namespace

void SyncDexPathListElements(VMState& state, VObject* path_list) {
  if (state.linker == nullptr || path_list == nullptr || path_list->klass == nullptr) return;
  classpath::LoaderRegistry& reg = state.linker->loaders();
  VObject* loader = nullptr;
  if (VField* cf = FindInstanceField(path_list->klass, "definingContext")) {
    loader = reinterpret_cast<VObject*>(GetRefField(path_list, cf->offset));
  }
  classpath::LoaderState* st = loader != nullptr ? reg.Lookup(loader) : nullptr;
  __android_log_print(ANDROID_LOG_INFO, "NestVmSyncDpl", "pathList=%p loader=%p st=%p", (void*)path_list, (void*)loader, (void*)st);
  if (st == nullptr) return;
  VField* ef = FindInstanceField(path_list->klass, "dexElements");
  if (ef == nullptr) return;
  VArray* elems = reinterpret_cast<VArray*>(GetRefField(path_list, ef->offset));
  if (elems == nullptr) return;
  std::vector<dex::DexFile*> dex_files;
  for (int32_t i = 0; i < elems->length; i++) {
    VObject* elem = reinterpret_cast<VObject*>(GetArrRef(elems, i));
    if (elem == nullptr || elem->klass == nullptr) continue;
    VField* df = FindInstanceField(elem->klass, "dexFile");
    if (df == nullptr) continue;
    VObject* dex_obj = reinterpret_cast<VObject*>(GetRefField(elem, df->offset));
    if (dex::DexFile* d = reg.LookupDexFileObject(dex_obj)) dex_files.push_back(d);
  }
  __android_log_print(ANDROID_LOG_INFO, "NestVmSyncDpl", "elements=%d resolved=%zu prev=%zu", elems->length, dex_files.size(), st->dex_files.size());
  if (!dex_files.empty()) st->dex_files = std::move(dex_files);
}

// InMemoryDexClassLoader 构造（ByteBuffer/byte[]/byte[][] → dex 字节）
Value IMCLInit(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  ClassLinker* linker = state.linker;
  classpath::LoaderRegistry& reg = linker->loaders();
  std::vector<std::vector<uint8_t>> bytes;
  std::string err;
  if (n < 1 || !ExtractDexBytes(args[0], &bytes, &err)) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", err);
    *ok = false;
    return Value{};
  }
  for (const auto& blob : bytes) {
    MapInMemoryDexRegion(state, blob);
  }
  VObject* parent_obj = (n >= 2 && !IsNullArg(args[1])) ? static_cast<VObject*>(args[1].ref) : nullptr;
  classpath::LoaderState* parent =
      parent_obj != nullptr ? reg.LookupOrCreate(parent_obj, reg.boot()) : reg.boot();
  classpath::LoaderState* st = reg.CreateLoader(parent, "");
  std::string loc = "<memory:" + std::to_string(++g_mem_loc) + ">";
  uint64_t cookie = reg.OpenDexSet(loc, std::move(bytes), &err);
  if (cookie == 0) {
    state.ThrowNew("Ljava/io/IOException;", err);
    *ok = false;
    return Value{};
  }
  for (dex::DexFile* dex : reg.GetDexFiles(cookie)) reg.AttachDex(st, dex);
  reg.BindObject(self, st);
  PopulateDexPathList(state, self, st);
  return Value{};
}

// dalvik/system/DexFile.openDexFileNative：文件/字节 → cookie（不透明 ID）
namespace {
Value OpenDexCommon(VMState& state, std::vector<std::vector<uint8_t>> bytes,
                    const std::string& location, bool* ok) {
  std::string err;
  uint64_t cookie = state.linker->loaders().OpenDexSet(location, std::move(bytes), &err);
  if (cookie == 0) {
    state.ThrowNew("Ljava/io/IOException;", err.empty() ? location : err);
    *ok = false;
    return Value{};
  }
  Value r{};
  r.l = static_cast<int64_t>(cookie);
  return r;
}

}  // namespace
Value DexOpenNative(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  std::string path = n >= 1 ? Mutf8Arg(args[0]) : "";
  std::vector<std::vector<uint8_t>> bytes;
  std::string err;
  if (!ReadDexPathBytes(path, &bytes, &err)) {
    state.ThrowNew("Ljava/io/IOException;", err.empty() ? path : err);
    *ok = false;
    return Value{};
  }
  return OpenDexCommon(state, std::move(bytes), path, ok);
}

Value DexOpenNativeBytes(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  std::vector<std::vector<uint8_t>> bytes;
  std::string err;
  if (n < 1 || !ExtractDexBytes(args[0], &bytes, &err)) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", err);
    *ok = false;
    return Value{};
  }
  for (const auto& blob : bytes) MapInMemoryDexRegion(state, blob);
  return OpenDexCommon(state, std::move(bytes), "<dexfile:" + std::to_string(++g_dexfile_loc) + ">", ok);
}

// dalvik/system/DexFile.defineClassNative(name, loader, cookie, dexFile)（28.2）
Value DexDefineClassNative(VMState& state, VObject* self, const Value* args, size_t n,
                           bool* ok) {
  (void)self;
  std::string name = n >= 1 ? Mutf8Arg(args[0]) : "";
  VObject* loader = (n >= 2 && !IsNullArg(args[1])) ? static_cast<VObject*>(args[1].ref) : nullptr;
  int64_t cookie = n >= 3 ? args[2].l : 0;
  std::string desc = classpath::DotToDescriptor(name);
  classpath::LoaderRegistry& reg = state.linker->loaders();
  std::vector<dex::DexFile*> dex_files = reg.GetDexFiles(static_cast<uint64_t>(cookie));
  if (dex_files.empty()) {
    state.ThrowNew("Ljava/io/IOException;", "invalid dex cookie");
    *ok = false;
    return Value{};
  }
  for (dex::DexFile* dex : dex_files) {
    int idx = dex->FindClassDefIndexByDescriptor(desc);
    if (idx < 0) continue;
    classpath::LoaderState* st =
        loader != nullptr ? reg.LookupOrCreate(loader, reg.boot()) : reg.boot();
    // RegisterDexFile + InsertDexFileInToClassLoader（dalvik_system_DexFile.cc:501-511）
    reg.AttachDex(st, dex);
    VClass* k = state.linker->DefineClass(dex, static_cast<uint32_t>(idx), loader);
    Value r{};
    r.ref = k;
    return r;
  }
  // ART：找不到 ClassDef 记 log 返回 nullptr（无异常）
  return Value{};
}

// dalvik/system/DexFile.loadClass(name, loader)：loader 自身 dex → defineClass
Value DexLoadClass(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  std::string name = n >= 1 ? Mutf8Arg(args[0]) : "";
  VObject* loader = (n >= 2 && !IsNullArg(args[1])) ? static_cast<VObject*>(args[1].ref) : nullptr;
  std::string desc = classpath::DotToDescriptor(name);
  classpath::LoaderRegistry& reg = state.linker->loaders();
  classpath::LoaderState* st =
      loader != nullptr ? reg.LookupOrCreate(loader, reg.boot()) : reg.boot();
  dex::DexFile* dex = nullptr;
  int idx = reg.FindClassDef(st, desc, &dex);
  if (idx < 0) return Value{};  // ART 语义：未命中返回 null
  VClass* k = state.linker->DefineClass(dex, static_cast<uint32_t>(idx), loader);
  Value r{};
  r.ref = k;
  return r;
}

// dalvik/system/DexFile.getClassNameList(cookie)：multidex 去重 dot 名（28.2）
Value DexGetClassNameList(VMState& state, VObject* self, const Value* args, size_t n,
                          bool* ok) {
  (void)self;
  int64_t cookie = n >= 1 ? args[0].l : 0;
  std::set<std::string> dots;  // set = multidex 去重 + 字典序（对照 ART 实现）
  for (dex::DexFile* dex : state.linker->loaders().GetDexFiles(static_cast<uint64_t>(cookie))) {
    for (uint32_t i = 0; i < dex->NumClassDefs(); i++) {
      const dex::ClassDef& def = dex->GetClassDef(i);
      dots.insert(classpath::DescriptorToDot(dex->GetTypeDescriptor(def.class_idx)));
    }
  }
  ClassLinker* linker = state.linker;
  VClass* string = linker->FindClass("Ljava/lang/String;");
  VClass* arr_class = string != nullptr ? linker->FindArrayClass(string) : nullptr;
  if (arr_class == nullptr) {
    state.ThrowNew("Ljava/lang/InternalError;", "no String[] class");
    *ok = false;
    return Value{};
  }
  VArray* arr = linker->AllocArray(arr_class, static_cast<int32_t>(dots.size()));
  if (arr == nullptr) {
    ThrowOOM(state, "getClassNameList");
    *ok = false;
    return Value{};
  }
  int32_t i = 0;
  for (const std::string& dot : dots) {
    std::u16string u(dot.begin(), dot.end());
    VString* s = linker->AllocString(u);
    uint64_t slot = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(s));
    std::memcpy(arr->data() + i * 8, &slot, sizeof(slot));
    i++;
  }
  Value r{};
  r.ref = arr;
  return r;
}

// Android 14+ 公开 DexFile.getClassNameList(Object)：JNI 兼容入口。
Value DexGetClassNameListObject(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok) {
  (void)self;
  (void)n;
  int64_t cookie = 0;
  if (n >= 1 && args[0].ref != nullptr) {
    VClass* dex_cls = state.linker->FindClass("Ldalvik/system/DexFile;");
    VField* cookie_field = dex_cls != nullptr ? FindInstanceField(dex_cls, "mCookie") : nullptr;
    if (cookie_field != nullptr) {
      cookie = GetLField(static_cast<VObject*>(args[0].ref), cookie_field->offset);
    }
  }
  Value arg{};
  arg.l = cookie;
  return DexGetClassNameList(state, nullptr, &arg, 1, ok);
}

// dalvik/system/DexFile.closeDexFile(cookie)：清缓存；未注册才移除；全删净 true
Value DexCloseDexFile(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  int64_t cookie = n >= 1 ? args[0].l : 0;
  bool all = state.linker->loaders().CloseCookie(static_cast<uint64_t>(cookie));
  Value r{};
  r.i = all ? 1 : 0;
  return r;
}

// 静态便捷入口：openDexFile(String) / loadDex(String,String,int)（28.2）
Value DexOpenDexFile(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  return DexOpenNative(state, self, args, n, ok);
}

Value DexLoadDex(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  return DexOpenNative(state, self, args, n, ok);
}
// ==== M5：ClassLoader 资源面（META-INF/services 资源；ServiceLoader 本体由
// runtime.dex 提供——P0 翻转后 lib ServiceLoader 的 LazyClassPathLookupIterator
// 资源读取面经 BindWellKnownNatives 绑 native（parse）走本节抽取语义）====

namespace {
// 配置文件行解析（ServiceLoader.parse 语义）：'#' 截断注释、跳过空行、
// 首个空白前的 token 为类名、同名去重保首现、文件间顺序保留。
void ParseServiceConfig(const std::vector<uint8_t>& bytes, std::vector<std::string>* names) {
  size_t i = 0;
  while (i < bytes.size()) {
    size_t eol = i;
    while (eol < bytes.size() && bytes[eol] != '\n') eol++;
    std::string line(reinterpret_cast<const char*>(bytes.data() + i), eol - i);
    i = eol + 1;
    size_t hash = line.find('#');
    if (hash != std::string::npos) line.resize(hash);
    size_t b = line.find_first_not_of(" \t\r");
    if (b == std::string::npos) continue;
    size_t e = line.find_first_of(" \t\r", b);
    std::string name = line.substr(b, e == std::string::npos ? std::string::npos : e - b);
    if (name.empty()) continue;
    if (std::find(names->begin(), names->end(), name) == names->end()) {
      names->push_back(std::move(name));
    }
  }
}

// 资源聚合（ClassLoader.getResources 语义；session IO 构建下走 zip entry 抽取，
// 否则恒空——boot runtime.dex 无资源语义一致）
void SLCollectResources(const std::string& name, classpath::LoaderState* st,
                        std::vector<classpath::ResourceHit>* out) {
#ifdef NESTVM_SESSION_IO
  classpath::GetLoaderResources(st, name, out);
#else
  (void)name;
  (void)st;
  (void)out;
#endif
}

// P0 翻转：ServiceLoader/$LazyIterator 内建 intrinsic 实现删除（load/iterator/
// findFirst/stream/LazyIterator 面）——由 runtime.dex lib ServiceLoader（JDK9
// 形态）承接；URL 骨架/CompoundEnumeration intrinsic 同删（类定义在 lib）。
// ---- ClassLoader.getResource(s) 面（URL 骨架 / Enumeration）----

// 资源链查询（loader 对象 → LoaderState 链；parent 先）
void CLCollectResources(VMState& state, VObject* self, const std::string& name,
                        std::vector<classpath::ResourceHit>* out) {
  classpath::LoaderState* st = self != nullptr
                                 ? state.linker->loaders().Lookup(self)
                                 : state.linker->loaders().boot();
  if (st == nullptr) st = state.linker->loaders().boot();
  SLCollectResources(name, st, out);
}

// ---- lib URL 字段面（P0 翻转：java.net.URL 由 runtime.dex 提供）----
// 布局契约（OpenJDK java.net.URL）：protocol/host/authority/file/ref 为 String、
// port/hashCode 为 int（8 字节槽低 4 字节）；按名沿继承链写入（不走 <init>——
// handler 查找面后置）。spec 约定："proto:rest" → protocol="proto"、file="rest"
// （toExternalForm native 面按 protocol+":"+file[+#ref] 还原，round-trip 精确）。

VField* FindFieldInChain(VClass* k, const char* name, const char* type) {
  for (VClass* c = k; c != nullptr; c = c->super_class) {
    for (auto& f : c->instance_fields) {
      if (f.name == name && f.type_descriptor == type) return &f;
    }
  }
  return nullptr;
}

void SetURLRefField(VObject* u, const char* name, ObjHeader* v) {
  if (u == nullptr || u->klass == nullptr) return;
  if (VField* f = FindFieldInChain(u->klass, name, "Ljava/lang/String;")) {
    ObjHeader** slot = reinterpret_cast<ObjHeader**>(u->field_data() + f->offset);
    *slot = v;
  }
}

void SetURLIntField(VObject* u, const char* name, int32_t v) {
  if (u == nullptr || u->klass == nullptr) return;
  if (VField* f = FindFieldInChain(u->klass, name, "I")) {
    uint64_t slot = static_cast<uint64_t>(static_cast<uint32_t>(v));
    std::memcpy(u->field_data() + f->offset, &slot, sizeof(slot));
  }
}

std::string GetURLStrField(VObject* u, const char* name) {
  if (u == nullptr || u->klass == nullptr) return "";
  if (VField* f = FindFieldInChain(u->klass, name, "Ljava/lang/String;")) {
    ObjHeader* v = nullptr;
    std::memcpy(&v, u->field_data() + f->offset, sizeof(v));
    if (v == nullptr) return "";
    return static_cast<VString*>(v)->ToModifiedUtf8();
  }
  return "";
}

// URL 实例 → spec 还原：
// - MakeURL 构造（ClassLoader.getResource）：protocol + ":" + file[+#ref]，
//   authority/path/query 为空；
// - 常规 URL 构造（URL(URL,String,Handler) → URLStreamHandler.parseURL）：
//   protocol + ":" + "//" + authority + path + "?query" + "#ref"。
// OkHttp HttpUrl.get(URL) 取 URL.toString()（即本函数）再解析 host/authority，
// 必须还原 authority，不能只拼 file（path）——否则 host 会变成首段 path。
std::string URLSpecFromFields(VObject* u) {
  std::string protocol = GetURLStrField(u, "protocol");
  std::string authority = GetURLStrField(u, "authority");
  std::string path = GetURLStrField(u, "path");
  std::string query = GetURLStrField(u, "query");
  std::string file = GetURLStrField(u, "file");
  std::string spec = protocol;
  if (!spec.empty() || file.empty()) spec += ":";
  if (!authority.empty()) {
    spec += "//";
    spec += authority;
    spec += path;
    if (!query.empty()) {
      spec += "?";
      spec += query;
    }
  } else if (!path.empty() || !query.empty()) {
    spec += path;
    if (!query.empty()) {
      spec += "?";
      spec += query;
    }
  } else {
    spec += file;
  }
  std::string ref = GetURLStrField(u, "ref");
  if (!ref.empty()) {
    spec += "#";
    spec += ref;
  }
  return spec;
}

// hit → java.net.URL 实例（lib 字段布局；spec = hit.url）
}  // namespace
Value MakeURL(VMState& state, const classpath::ResourceHit& hit, bool* ok) {
  VClass* url_cls = state.linker->FindClass("Ljava/net/URL;");
  VObject* u = url_cls != nullptr ? state.linker->AllocObject(url_cls) : nullptr;
  if (u == nullptr) {
    state.ThrowNew("Ljava/lang/InternalError;", "URL alloc failed");
    *ok = false;
    return Value{};
  }
  // "proto:rest" 拆分（round-trip 由 URLToExternalForm native 面保证）
  std::string proto;
  std::string rest;
  size_t colon = hit.url.find(':');
  if (colon == std::string::npos) {
    rest = hit.url;
  } else {
    proto = hit.url.substr(0, colon);
    rest = hit.url.substr(colon + 1);
  }
  auto make_str = [&](const std::string& s) -> ObjHeader* {
    std::u16string u16;
    AppendUtf16(&u16, s.c_str());
    Value sv = MakeStr(state, u16, ok);
    return *ok ? sv.ref : nullptr;
  };
  ObjHeader* proto_s = make_str(proto);
  if (!*ok) return Value{};
  ObjHeader* rest_s = make_str(rest);
  if (!*ok) return Value{};
  ObjHeader* host_s = make_str("");
  if (!*ok) return Value{};
  SetURLRefField(u, "protocol", proto_s);
  SetURLRefField(u, "file", rest_s);
  SetURLRefField(u, "host", host_s);
  SetURLIntField(u, "port", -1);
  Value r{};
  r.ref = u;
  return r;
}

// ClassLoader.getParent()（lib ServiceLoader ModuleServicesLookupIterator 的
// 双亲走链面）：LoaderState.parent → loader 对象（boot 之上 null）
Value CLGetParent(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args;
  (void)n;
  classpath::LoaderState* st =
      self != nullptr ? state.linker->loaders().Lookup(self) : nullptr;
  classpath::LoaderState* p = st != nullptr ? st->parent : nullptr;
  if (p != nullptr && p->loader_object == nullptr && state.linker != nullptr) {
    (void)EnsureBootClassLoader(state);
  }
  // 父对象取父状态的“定义加载器”而不是可被 ContextImpl 替换的 loader_object：
  // 应用自定义 ClassLoader（AppComponentFactory.instantiateClassLoader 返回）
  // 的父是基础 PathClassLoader；default_app.loader_object 被同步成自定义加载器
  // 时若直接返回它会造成 getParent() 自指，ServiceLoader 等按父链遍历会死循环。
  VObject* parent_obj = p != nullptr ? p->DefiningLoader() : nullptr;
  Value r{};
  r.ref = parent_obj;
  *ok = true;
  return r;
}

// ClassLoader.getSystemClassLoader()（lib ServiceLoader.load 的 cl==null 回落）：
// M1 模型的 default app loader 对象
Value CLGetSystemClassLoader(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok) {
  (void)self;
  (void)args;
  (void)n;
  classpath::LoaderState* st = state.linker->loaders().default_app();
  Value r{};
  // 系统 ClassLoader 是应用基础 PathClassLoader（定义 dex 的加载器），不是
  // 应用通过 AppComponentFactory 安装的自定义子加载器。
  r.ref = st != nullptr ? st->DefiningLoader() : nullptr;
  *ok = true;
  return r;
}

Value CLGetResource(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)n;
  std::string name = Mutf8Arg(args[0]);
  std::vector<classpath::ResourceHit> hits;
  CLCollectResources(state, self, name, &hits);
  if (hits.empty()) return Value{};  // null
  return MakeURL(state, hits[0], ok);
}

// 实例虚调用辅助（本节早于 CallVirtual 定义处，独立小面）
bool InvokeVirtualNamed(VMState& state, VObject* obj, const char* name,
                        std::vector<std::string> params, const char* ret, const Value* args,
                        size_t n, Value* out) {
  VirtualCallPolicy policy;
  policy.null_message = "invoke on null";
  return InvokeVirtualByName(state, obj, name, std::move(params), ret, args, n,
                             out, policy);
}

Value CLGetResources(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)n;
  std::string name = Mutf8Arg(args[0]);
  std::vector<classpath::ResourceHit> hits;
  CLCollectResources(state, self, name, &hits);
  // 返回 lib Enumeration<URL>：java.util.Vector 聚合 + elements()（java.util 语义；
  // 原 sun.misc.CompoundEnumeration 内建已删，聚合面由 lib Collection 承接）
  VClass* vec_cls = state.linker->FindClass("Ljava/util/Vector;");
  if (vec_cls == nullptr || !state.linker->InitializeClass(vec_cls, &state)) {
    state.ThrowNew("Ljava/lang/InternalError;", "Vector unavailable for getResources");
    *ok = false;
    return Value{};
  }
  VObject* vec = state.linker->AllocObject(vec_cls);
  if (vec == nullptr) {
    ThrowOOM(state, "getResources");
    *ok = false;
    return Value{};
  }
  Value ignored{};
  if (!InvokeVirtualNamed(state, vec, "<init>", {}, "V", nullptr, 0, &ignored)) {
    *ok = false;
    return Value{};
  }
  for (size_t i = 0; i < hits.size(); i++) {
    Value u = MakeURL(state, hits[i], ok);
    if (!*ok) return Value{};
    Value arg{};
    arg.ref = u.ref;
    if (!InvokeVirtualNamed(state, vec, "addElement", {"Ljava/lang/Object;"}, "V", &arg, 1,
                            &ignored)) {
      *ok = false;
      return Value{};
    }
  }
  Value en{};
  if (!InvokeVirtualNamed(state, vec, "elements", {}, "Ljava/util/Enumeration;", nullptr, 0, &en)) {
    *ok = false;
    return Value{};
  }
  *ok = true;
  return en;
}

// Read bytes backing a resource URL without relying on java.net.URL.handler
// (MakeURL builds URL from fields only; AOSP URL.openConnection would dispatch
// through a protocol handler that the lib runtime does not instantiate).
bool ReadResourceURLBytes(VMState& state, VObject* url, std::vector<uint8_t>* out) {
  (void)state;
  if (url == nullptr) return false;
  const std::string spec = URLSpecFromFields(url);
  const std::string kJar = "jar:file:";
  if (spec.rfind(kJar, 0) == 0) {
    std::string rest = spec.substr(kJar.size());
    const size_t bang = rest.rfind("!/");
    if (bang == std::string::npos) return false;
    const std::string zip = rest.substr(0, bang);
    const std::string entry = rest.substr(bang + 2);
    std::string host_zip = zip;
    struct stat zst {};
    if (::stat(host_zip.c_str(), &zst) != 0) {
      host_zip = nestvm::runtime::VmPathToHost(zip);
    }
    std::vector<classpath::ResourceHit> hits;
    std::string err;
    if (!apk::ReadZipResources(host_zip, entry, &hits, &err) || hits.empty()) return false;
    *out = std::move(hits.front().bytes);
    return true;
  }
  const std::string kFile = "file:";
  if (spec.rfind(kFile, 0) == 0) {
    std::string path = spec.substr(kFile.size());
    if (path.rfind("//", 0) == 0) path = path.substr(2);
    if (path.empty()) return false;
    std::string host_path = path;
    struct stat fst {};
    if (::stat(host_path.c_str(), &fst) != 0) {
      host_path = nestvm::runtime::VmPathToHost(path);
    }
    std::ifstream f(host_path, std::ios::binary);
    if (!f) return false;
    out->assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    return true;
  }
  return false;
}

Value MakeResourceInputStream(VMState& state, const std::vector<uint8_t>& bytes, bool* ok) {
  Value r{};
  VClass* byte_arr = state.linker->FindClass("[B");
  if (byte_arr == nullptr) {
    state.ThrowNew("Ljava/lang/InternalError;", "byte[] unavailable for resource stream");
    *ok = false;
    return r;
  }
  VArray* arr = state.linker->AllocArray(byte_arr, static_cast<int32_t>(bytes.size()));
  if (arr == nullptr) {
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "resource stream");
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
    state.ThrowNew("Ljava/io/IOException;", "resource stream open failed");
    *ok = false;
    return r;
  }
  r.ref = reinterpret_cast<ObjHeader*>(stream);
  return r;
}

// getResourceAsStream / getSystemResource(s) 系（Android ClassLoader 语义：
// getResource 取 URL 后 openStream；System 形经 getSystemClassLoader 委派）。
Value CLGetResourceAsStream(VMState& state, VObject* self, const Value* args, size_t n,
                            bool* ok) {
  (void)n;
  Value url{};
  if (!InvokeVirtualNamed(state, self, "getResource", {"Ljava/lang/String;"},
                          "Ljava/net/URL;", args, 1, &url)) {
    *ok = false;
    return Value{};
  }
  if (url.ref == nullptr) {
    *ok = true;
    return Value{};  // null
  }
  std::vector<uint8_t> bytes;
  if (ReadResourceURLBytes(state, static_cast<VObject*>(url.ref), &bytes)) {
    *ok = true;
    return MakeResourceInputStream(state, bytes, ok);
  }
  Value stream{};
  if (!InvokeVirtualNamed(state, static_cast<VObject*>(url.ref), "openStream", {},
                          "Ljava/io/InputStream;", nullptr, 0, &stream)) {
    *ok = false;
    return Value{};
  }
  *ok = true;
  return stream;
}

// ---- java.lang.Class.getResource / getResourceAsStream ----
// AOSP 语义：以 '/' 开头按绝对资源名交给该类的 ClassLoader；否则相对类所在包
// （二进制名最后一个 '/' 之前）解析。无该资源返回 null；getResourceAsStream
// 在拿到 URL 后 openStream()（资源不存在时不抛异常，直接 null）。
static std::string ClassRelativeResourceName(VClass* k, const std::string& raw) {
  if (raw.empty()) return raw;
  if (raw[0] == '/') return raw.substr(1);
  std::string desc = k != nullptr ? k->descriptor : "";
  if (desc.size() >= 2 && desc[0] == 'L' && desc.back() == ';') {
    std::string internal = desc.substr(1, desc.size() - 2);
    size_t slash = internal.rfind('/');
    if (slash != std::string::npos && slash > 0) {
      return internal.substr(0, slash + 1) + raw;
    }
  }
  return raw;
}

Value ClassGetResource(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)n;
  VClass* k = reinterpret_cast<VClass*>(self);
  std::string name = ClassRelativeResourceName(k, Mutf8Arg(args[0]));
  if (k != nullptr && k->class_loader != nullptr) {
    std::u16string u16;
    AppendUtf16(&u16, name.c_str());
    Value nameArg = MakeStr(state, u16, ok);
    if (!*ok) return Value{};
    Value out{};
    if (!InvokeVirtualNamed(state, static_cast<VObject*>(k->class_loader), "getResource",
                            {"Ljava/lang/String;"}, "Ljava/net/URL;", &nameArg, 1, &out)) {
      *ok = false;
      return Value{};
    }
    *ok = true;
    return out;
  }
  std::vector<classpath::ResourceHit> hits;
  CLCollectResources(state, nullptr, name, &hits);
  if (hits.empty()) {
    *ok = true;
    return Value{};  // null
  }
  return MakeURL(state, hits[0], ok);
}

Value ClassGetResourceAsStream(VMState& state, VObject* self, const Value* args, size_t n,
                               bool* ok) {
  Value url = ClassGetResource(state, self, args, n, ok);
  if (!*ok) return Value{};
  if (url.ref == nullptr) {
    *ok = true;
    return Value{};  // 资源不存在 -> null
  }
  std::vector<uint8_t> bytes;
  if (ReadResourceURLBytes(state, static_cast<VObject*>(url.ref), &bytes)) {
    *ok = true;
    return MakeResourceInputStream(state, bytes, ok);
  }
  Value stream{};
  if (!InvokeVirtualNamed(state, static_cast<VObject*>(url.ref), "openStream", {},
                          "Ljava/io/InputStream;", nullptr, 0, &stream)) {
    *ok = false;
    return Value{};
  }
  *ok = true;
  return stream;
}

Value CLGetSystemResource(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  (void)n;
  Value loader = CLGetSystemClassLoader(state, nullptr, nullptr, 0, ok);
  if (!*ok || loader.ref == nullptr) {
    *ok = true;
    return Value{};  // 无系统 loader：null
  }
  Value url{};
  if (!InvokeVirtualNamed(state, static_cast<VObject*>(loader.ref), "getResource",
                          {"Ljava/lang/String;"}, "Ljava/net/URL;", args, 1, &url)) {
    *ok = false;
    return Value{};
  }
  *ok = true;
  return url;
}

Value CLGetSystemResources(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  (void)n;
  VClass* cl = state.linker->FindClass("Ljava/lang/ClassLoader;");
  VMethod* m =
      cl != nullptr ? FindStaticM(cl, "getSystemClassLoader", {}, "Ljava/lang/ClassLoader;") : nullptr;
  Value loader{};
  if (m == nullptr || !InvokeMethod(state, m, nullptr, 0, &loader) || loader.ref == nullptr) {
    *ok = false;
    return Value{};
  }
  Value res{};
  if (!InvokeVirtualNamed(state, static_cast<VObject*>(loader.ref), "getResources",
                          {"Ljava/lang/String;"}, "Ljava/util/Enumeration;", args, 1, &res)) {
    *ok = false;
    return Value{};
  }
  *ok = true;
  return res;
}

Value CLGetSystemResourceAsStream(VMState& state, VObject* self, const Value* args, size_t n,
                                  bool* ok) {
  (void)self;
  (void)n;
  Value url = CLGetSystemResource(state, nullptr, args, n, ok);
  if (!*ok) return Value{};
  if (url.ref == nullptr) {
    *ok = true;
    return Value{};
  }
  Value stream{};
  if (!InvokeVirtualNamed(state, static_cast<VObject*>(url.ref), "openStream", {},
                          "Ljava/io/InputStream;", nullptr, 0, &stream)) {
    *ok = false;
    return Value{};
  }
  *ok = true;
  return stream;
}

// ---- P0 翻转接缝：lib 类最小 native 面（BindWellKnownNatives 覆写表落点）----

// lib java.net.URL.toExternalForm()（handler 查找面后置；MakeURL 字段约定的逆）：
// protocol+":"+file[+#ref]。String concat（fail(URL) 消息）经 toString→本面。
Value URLToExternalForm(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args;
  (void)n;
  std::string spec = URLSpecFromFields(self);
  std::u16string u;
  AppendUtf16(&u, spec.c_str());
  return MakeStr(state, u, ok);
}
// java.lang.invoke 后置；VALUE 静态槽保持 null，CAS 方法整体覆写）
Value NoopClinit(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  return Value{};
}

// java.io.ObjectStreamClass.hasStaticInitializer(Class)：类自身是否声明了 <clinit>
// （OpenJDK ObjectStreamClass 序列化描述符语义；ART 由 libcore 提供该 native）。
// 此前缺失导致调用点 UnsatisfiedLinkError（androidx FragmentStateAdapter 子布局
// 失败）。Class 镜像即 VClass 自身（同 ClassGetName 约定）。
Value ObjectStreamClassHasStaticInitializer(VMState& state, VObject* self,
                                            const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)self;
  bool has = false;
  if (n >= 1 && args[0].ref != nullptr) {
    VClass* k = reinterpret_cast<VClass*>(args[0].ref);
    for (const auto& m : k->direct_methods) {
      if (m.name == "<clinit>") {
        has = true;
        break;
      }
    }
  }
  if (ok != nullptr) *ok = true;
  Value r{};
  r.i = has ? 1 : 0;
  return r;
}

// lib ServiceLoader$ModuleServicesLookupIterator.iteratorFor(ClassLoader)：
// 无 JPMS 服务目录（jdk.internal.module.ServicesCatalog 未入 VM）——classpath
// 语义恒空（模块注册面不参与，provider 全部走 LazyClassPathLookupIterator）。
Value SLModuleIteratorFor(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  (void)args;
  (void)n;
  VClass* cs = state.linker->FindClass("Ljava/util/Collections;");
  if (cs == nullptr || !state.linker->InitializeClass(cs, &state)) {
    state.ThrowNew("Ljava/lang/InternalError;", "Collections unavailable");
    *ok = false;
    return Value{};
  }
  VMethod* empty = FindStaticM(cs, "emptyList", {}, "Ljava/util/List;");
  if (empty == nullptr) {
    state.ThrowNew("Ljava/lang/NoSuchMethodError;", "Collections.emptyList");
    *ok = false;
    return Value{};
  }
  Value lst{};
  if (!InvokeMethod(state, empty, nullptr, 0, &lst)) return Value{};
  Value r{};
  if (!InvokeVirtualNamed(state, static_cast<VObject*>(lst.ref), "iterator", {},
                          "Ljava/util/Iterator;", nullptr, 0, &r)) {
    return Value{};
  }
  *ok = true;
  return r;
}

// lib ServiceLoader$LazyClassPathLookupIterator.parse(URL)：资源读取面
// （Q2 IO 接缝）——URL spec（jar:file:<zip>!/<entry>）→ session zip 抽取 →
// ServiceLoader.parse 行语义（ParseServiceConfig）→ ArrayList<String>.iterator()。
// stream 解码链（sun.nio.cs.UTF_8/InputStreamReader）不入 VM，读面在此收口。
Value SLParseConfig(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  if (n < 1 || IsNullArg(args[0])) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "parse url == null");
    *ok = false;
    return Value{};
  }
  std::string spec = URLSpecFromFields(static_cast<VObject*>(args[0].ref));
  std::vector<uint8_t> bytes;
  bool have = false;
#ifdef NESTVM_SESSION_IO
  // "jar:file:<zip>!/<entry>" → zip + entry（ResourceHit.url 生成约定的逆）
  const std::string kPrefix = "jar:file:";
  if (spec.rfind(kPrefix, 0) == 0) {
    std::string rest = spec.substr(kPrefix.size());
    size_t bang = rest.rfind("!/");
    if (bang != std::string::npos) {
      std::string zip = rest.substr(0, bang);
      std::string entry = rest.substr(bang + 2);
      std::vector<classpath::ResourceHit> hits;
      std::string err;
      if (apk::ReadZipResources(zip, entry, &hits, &err)) {
        for (const auto& h : hits) {
          if (h.url == spec) {
            bytes = h.bytes;
            have = true;
            break;
          }
        }
        if (!have && !hits.empty()) {
          bytes = hits.front().bytes;
          have = true;
        }
      }
    }
  }
#else
  (void)spec;
#endif
  if (!have && spec.rfind("jar:file:", 0) != 0) {
    // 非 session zip 方案（如应用自定义 URLStreamHandler 注册的 apk: 资源 URL）：
    // 遵循 AOSP/JDK 语义，通过 URL 自带 handler 的 openStream() 读取配置内容。
    VObject* url = static_cast<VObject*>(args[0].ref);
    Value stream{};
    if (!InvokeVirtualNamed(state, url, "openStream", {}, "Ljava/io/InputStream;", nullptr, 0,
                            &stream)) {
      *ok = false;
      return Value{};
    }
    if (stream.ref != nullptr) {
      Value data{};
      if (!InvokeVirtualNamed(state, static_cast<VObject*>(stream.ref), "readAllBytes", {}, "[B",
                              nullptr, 0, &data)) {
        *ok = false;
        return Value{};
      }
      if (data.ref != nullptr) {
        auto* arr = reinterpret_cast<VArray*>(data.ref);
        if (arr->length > 0) bytes.assign(arr->data(), arr->data() + arr->length);
        have = true;
      }
    }
  }
  if (!have) {
    // JDK fail() 形态：Error accessing configuration file
    state.ThrowNew("Ljava/util/ServiceConfigurationError;",
                   "Error accessing configuration file: " + spec);
    *ok = false;
    return Value{};
  }
  std::vector<std::string> names;
  ParseServiceConfig(bytes, &names);
  // parseLine 语义：跨配置文件去重门（LazyClassPathLookupIterator.providerNames
  // 字段 Set）——首现保留（lib parse 行为；文件内去重 ParseServiceConfig 已做）
  VField* pn_f = self != nullptr ? FindInstField(self->klass, "providerNames") : nullptr;
  VObject* seen =
      pn_f != nullptr ? reinterpret_cast<VObject*>(
                            *reinterpret_cast<ObjHeader**>(self->field_data() + pn_f->offset))
                      : nullptr;
  if (seen != nullptr) {
    std::vector<std::string> fresh;
    for (const std::string& name : names) {
      std::u16string u;
      AppendUtf16(&u, name.c_str());
      Value sv = MakeStr(state, u, ok);
      if (!*ok) return Value{};
      Value arg{};
      arg.ref = sv.ref;
      Value added{};
      if (!InvokeVirtualNamed(state, seen, "add", {"Ljava/lang/Object;"}, "Z", &arg, 1, &added)) {
        return Value{};
      }
      if (added.i != 0) fresh.push_back(name);
    }
    names = std::move(fresh);
  }
  VClass* al = state.linker->FindClass("Ljava/util/ArrayList;");
  if (al == nullptr || !state.linker->InitializeClass(al, &state)) {
    state.ThrowNew("Ljava/lang/InternalError;", "ArrayList unavailable");
    *ok = false;
    return Value{};
  }
  VObject* list = state.linker->AllocObject(al);
  if (list == nullptr) {
    ThrowOOM(state, "parse names");
    *ok = false;
    return Value{};
  }
  Value ignored{};
  if (!InvokeVirtualNamed(state, list, "<init>", {}, "V", nullptr, 0, &ignored)) {
    *ok = false;
    return Value{};
  }
  for (const std::string& name : names) {
    std::u16string u;
    AppendUtf16(&u, name.c_str());
    Value sv = MakeStr(state, u, ok);
    if (!*ok) return Value{};
    Value arg{};
    arg.ref = sv.ref;
    if (!InvokeVirtualNamed(state, list, "add", {"Ljava/lang/Object;"}, "Z", &arg, 1, &ignored)) {
      *ok = false;
      return Value{};
    }
  }
  Value r{};
  if (!InvokeVirtualNamed(state, list, "iterator", {}, "Ljava/util/Iterator;", nullptr, 0, &r)) {
    return Value{};
  }
  *ok = true;
  return r;
}

namespace {
// java.io.File.path（runtime-lib File 的 guest 路径槽）
std::string GuestFilePath(VObject* file) {
  if (file == nullptr || file->klass == nullptr) return "";
  VField* f = FindInstanceField(file->klass, "path");
  if (f == nullptr) return "";
  auto* s = reinterpret_cast<VString*>(GetRefField(file, f->offset));
  return s != nullptr ? s->ToModifiedUtf8() : "";
}

VObject* NewGuestDexFile(VMState& state) {
  VClass* cls = state.linker->FindClass("Ldalvik/system/DexFile;");
  if (cls == nullptr || !state.linker->InitializeClass(cls, &state)) return nullptr;
  return state.linker->AllocObject(cls);
}

// AOSP DexPathList.makeDexElements(List<File>, File, List<IOException>, ClassLoader)：
// 为每个文件建 Element(File path, DexFile dexFile, File zip) 并把其中 dex 挂到
// 目标 loader 状态（VM 的类查找走 LoaderState；等价 ART 中 Element 进入 dexElements
// 后 defineClass 从 DexFile 解析）。没有 dex 的普通目录项保留为仅资源 Element。
Value MakeDexElementsCommon(VMState& state, const Value* args, size_t n, bool* ok) {
  *ok = true;
  VObject* list_obj = (n >= 1 && !IsNullArg(args[0])) ? reinterpret_cast<VObject*>(args[0].ref) : nullptr;
  VObject* loader_obj = (n >= 4 && !IsNullArg(args[3])) ? reinterpret_cast<VObject*>(args[3].ref) : nullptr;
  classpath::LoaderRegistry& reg = state.linker->loaders();
  classpath::LoaderState* st = loader_obj != nullptr ? reg.Lookup(loader_obj) : nullptr;
  if (st == nullptr) st = reg.default_app();
  VClass* elem_cls = state.linker->FindClass("Ldalvik/system/DexPathList$Element;");
  if (elem_cls == nullptr) { *ok = false; return Value{}; }
  VClass* elem_arr_cls = state.linker->FindArrayClass(elem_cls);
  if (elem_arr_cls == nullptr) { *ok = false; return Value{}; }
  __android_log_print(ANDROID_LOG_INFO, "NestVmDpl",
                      "makeDexElements n=%zu loader=%p st=%p elem=%s arr=%s",
                      n, loader_obj, st, elem_cls->descriptor.c_str(),
                      elem_arr_cls->descriptor.c_str());
  if (loader_obj != nullptr) {
    VField* plf = FindInstanceField(loader_obj->klass, "pathList");
    VObject* pl = plf ? reinterpret_cast<VObject*>(GetRefField(loader_obj, plf->offset)) : nullptr;
    if (pl != nullptr) {
      VField* def = FindInstanceField(pl->klass, "dexElements");
      VArray* de = def ? reinterpret_cast<VArray*>(GetRefField(pl, def->offset)) : nullptr;
      if (de != nullptr) {
        __android_log_print(ANDROID_LOG_INFO, "NestVmDpl", "before dexElements arrklass=%s len=%d",
                            de->klass ? de->klass->descriptor.c_str() : "?", de->length);
        for (int32_t j = 0; j < de->length; j++) {
          VObject* e = reinterpret_cast<VObject*>(GetArrRef(de, j));
          __android_log_print(ANDROID_LOG_INFO, "NestVmDpl", "  [%d] obj=%p klass=%s", j, e,
                              e && e->klass ? e->klass->descriptor.c_str() : "null");
        }
      } else {
        __android_log_print(ANDROID_LOG_INFO, "NestVmDpl", "before dexElements null");
      }
    }
  }
  std::vector<VObject*> elems;
  if (list_obj != nullptr) {
    Value sz{};
    if (!InvokeVirtualNamed(state, list_obj, "size", {}, "I", nullptr, 0, &sz)) {
      *ok = false;
      return Value{};
    }
    int count = sz.i;
    for (int i = 0; i < count; i++) {
      Value idx{};
      idx.i = i;
      Value item{};
      if (!InvokeVirtualNamed(state, list_obj, "get", {"I"}, "Ljava/lang/Object;", &idx, 1,
                              &item)) {
        *ok = false;
        return Value{};
      }
      VObject* file = reinterpret_cast<VObject*>(item.ref);
      if (file == nullptr) continue;
      VObject* elem = state.linker->AllocObject(elem_cls);
      if (elem == nullptr) { *ok = false; return Value{}; }
      std::string guest_path = GuestFilePath(file);
      if (!guest_path.empty()) {
        std::vector<std::vector<uint8_t>> bytes;
        std::string err;
        if (ReadDexPathBytes(guest_path, &bytes, &err) && !bytes.empty()) {
          uint64_t cookie = reg.OpenDexSet(guest_path, std::move(bytes), &err);
          if (cookie != 0) {
            for (dex::DexFile* dex : reg.GetDexFiles(cookie)) reg.AttachDex(st, dex);
          }
          if (guest_path.size() > 4 &&
              (guest_path.compare(guest_path.size() - 4, 4, ".apk") == 0 ||
               guest_path.compare(guest_path.size() - 4, 4, ".jar") == 0)) {
            bool seen = false;
            for (const std::string& z : st->resource_zips) {
              if (z == guest_path) { seen = true; break; }
            }
            if (!seen) st->resource_zips.push_back(guest_path);
          }
        }
      }
      VObject* dex_file = NewGuestDexFile(state);
      VField* path_f = FindInstanceField(elem_cls, "path");
      if (path_f != nullptr) {
        SetRefField(elem, path_f->offset, reinterpret_cast<ObjHeader*>(file));
      }
      VField* dex_f = FindInstanceField(elem_cls, "dexFile");
      if (dex_f != nullptr) {
        SetRefField(elem, dex_f->offset, reinterpret_cast<ObjHeader*>(dex_file));
      }
      VField* zip_f = FindInstanceField(elem_cls, "zip");
      if (zip_f != nullptr) {
        SetRefField(elem, zip_f->offset, reinterpret_cast<ObjHeader*>(file));
      }
      VField* prim_f = FindInstanceField(elem_cls, "isPrimitive");
      if (prim_f != nullptr) SetIField(elem, prim_f->offset, 0);
      elems.push_back(elem);
    }
  }
  VArray* arr = state.linker->AllocArray(elem_arr_cls, static_cast<int32_t>(elems.size()));
  if (arr == nullptr) { *ok = false; return Value{}; }
  for (size_t i = 0; i < elems.size(); i++) {
    SetArrRef(arr, i, reinterpret_cast<ObjHeader*>(elems[i]));
  }
  Value r{};
  r.ref = arr;
  return r;
}
}  // namespace

Value DexPathListMakeDexElements(VMState& state, VObject* self, const Value* args, size_t n,
                                 bool* ok) {
  (void)self;
  return MakeDexElementsCommon(state, args, n, ok);
}

// AOSP DexPathList.makePathElements：native library 路径元素投影。
// VM 的 native 库解析走 LoaderState::native_library_path，这里返回等长空数组
// 供反射注入流程完成 append；目录列表本身由 nativeLibraryDirectories 保存。
Value DexPathListMakePathElements(VMState& state, VObject* self, const Value* args, size_t n,
                                  bool* ok) {
  (void)self; (void)args; (void)n;
  *ok = true;
  VClass* obj_cls = state.linker->FindClass("Ljava/lang/Object;");
  VClass* arr_cls = obj_cls != nullptr ? state.linker->FindArrayClass(obj_cls) : nullptr;
  if (arr_cls == nullptr) { *ok = false; return Value{}; }
  VArray* arr = state.linker->AllocArray(arr_cls, 0);
  if (arr == nullptr) { *ok = false; return Value{}; }
  Value r{};
  r.ref = arr;
  return r;
}

// AOSP DexPathList.optimizedPathFor(File in, File optimizedDirectory)：反射兜底
// 用的 dexopt 输出路径（旧版 SDK 路径判定 File.exists()）。
Value DexPathListOptimizedPathFor(VMState& state, VObject* self, const Value* args, size_t n,
                                  bool* ok) {
  (void)self;
  *ok = true;
  std::string in_path = (n >= 1 && !IsNullArg(args[0]))
                             ? GuestFilePath(reinterpret_cast<VObject*>(args[0].ref))
                             : "";
  std::string out_path = (n >= 2 && !IsNullArg(args[1]))
                             ? GuestFilePath(reinterpret_cast<VObject*>(args[1].ref))
                             : "";
  std::string result = "";
  if (!out_path.empty()) {
    size_t slash = in_path.find_last_of('/');
    std::string name = slash == std::string::npos ? in_path : in_path.substr(slash + 1);
    result = out_path + "/" + name + ".dex";
  }
  std::u16string u(result.begin(), result.end());
  VString* s = state.linker->AllocString(u);
  if (s == nullptr) { *ok = false; return Value{}; }
  Value r{};
  r.ref = s;
  return r;
}

}  // namespace nestvm::runtime
