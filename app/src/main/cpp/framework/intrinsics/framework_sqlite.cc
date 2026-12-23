// SQLite host bridge (guest SQLiteDatabase -> host Android SQLiteDatabase).
//
// AOSP 口径：SQLite 引擎、SQL 解析、锁/事务、WAL、类型亲和与错误码都在平台
// 实现；VM 侧只保留 Java API 薄壳。请求经 core/sqlite_worker 队列送到宿主
// nestvm-sqlite 线程（com.nestvm.host.SqliteBridge），宿主线程按 guest 线程
// 分 lane 独占 SQLiteDatabase，保证事务/锁的线程亲和。
#include "core/builtins_api/common.h"
#include "core/builtins_api/builtins.h"
#include "framework/intrinsics/framework_api/misc.h"
#include "framework/intrinsics/framework_api/sqlite.h"
#include "framework/intrinsics/framework_builtins.h"
#include "core/interpreter.h"
#include "core/sqlite_worker.h"
#include "core/vm_types.h"

#include <cstring>
#include <string>
#include <vector>

namespace nestvm::runtime {
using namespace object_access;

namespace {

VClass* SqliteMakeClass(ClassLinker* linker, std::vector<VClass*>* all,
                        const char* descriptor, VClass* super, uint32_t instance_bytes,
                        uint32_t access) {
  if (linker == nullptr || linker->heap() == nullptr) return nullptr;
  void* mem = linker->heap()->Alloc(sizeof(VClass), true);
  if (mem == nullptr) return nullptr;
  VClass* k = new (mem) VClass();
  k->status = ClassStatus::kInitialized;
  k->descriptor = descriptor;
  k->super_class = super;
  k->access_flags = access;
  uint32_t size = static_cast<uint32_t>(sizeof(ObjHeader)) + instance_bytes;
  // 与 builtins.cc MakeClass 同口径：子类实例区不得小于超类，否则继承字段
  // （如 Throwable.stackTrace/suppressed）会写到对象分配边界之外损坏相邻对象。
  if (super != nullptr && super->object_size > size) size = super->object_size;
  k->object_size = size;
  all->push_back(k);
  return k;
}

void SqliteAddIntrinsicMethod(VClass* klass, const char* name,
                              std::vector<std::string> param_types,
                              const char* return_type, uint32_t access, IntrinsicFn fn) {
  VMethod m;
  m.declaring = klass;
  m.name = name;
  m.param_types = std::move(param_types);
  m.return_type = return_type;
  std::string shorty;
  shorty.push_back(return_type[0] == 'L' || return_type[0] == '[' ? 'L' : return_type[0]);
  for (const auto& p : m.param_types) {
    shorty.push_back(p[0] == 'L' || p[0] == '[' ? 'L' : p[0]);
  }
  m.shorty = shorty;
  m.access_flags = access;
  m.code = nullptr;
  m.native_fn = ToIntrinsicSlot(fn);
  klass->direct_methods.push_back(std::move(m));
}

}  // namespace

namespace {

void PutI32(std::string* out, int32_t v) {
  uint32_t u = static_cast<uint32_t>(v);
  out->push_back(static_cast<char>(u & 0xff));
  out->push_back(static_cast<char>((u >> 8) & 0xff));
  out->push_back(static_cast<char>((u >> 16) & 0xff));
  out->push_back(static_cast<char>((u >> 24) & 0xff));
}

void PutI64(std::string* out, int64_t v) {
  uint64_t u = static_cast<uint64_t>(v);
  for (int i = 0; i < 8; ++i) {
    out->push_back(static_cast<char>((u >> (i * 8)) & 0xff));
  }
}

void PutString(std::string* out, bool present, const std::string& value) {
  if (!present) {
    PutI32(out, -1);
    return;
  }
  PutI32(out, static_cast<int32_t>(value.size()));
  out->append(value);
}

std::string ByteArrayArg(const Value& arg) {
  if (arg.ref == nullptr) return {};
  VArray* arr = reinterpret_cast<VArray*>(const_cast<ObjHeader*>(arg.ref));
  std::string out;
  if (arr->length <= 0) return out;
  out.resize(static_cast<size_t>(arr->length));
  if (arr->length > 0) {
    std::memcpy(out.data(), arr->data(), static_cast<size_t>(arr->length));
  }
  return out;
}

Value AllocByteArray(VMState& state, const std::string& bytes, bool* ok) {
  VClass* byte_arr = state.linker != nullptr ? state.linker->FindClass("[B") : nullptr;
  if (byte_arr == nullptr) {
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "SQLite byte array class");
    *ok = false;
    return Value{};
  }
  VArray* arr = state.linker->AllocArray(byte_arr, static_cast<int32_t>(bytes.size()));
  if (arr == nullptr) {
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "SQLite bridge response");
    *ok = false;
    return Value{};
  }
  if (!bytes.empty()) {
    std::memcpy(arr->data(), bytes.data(), bytes.size());
  }
  Value r{};
  r.ref = arr;
  return r;
}

// Guest path -> host path（与 guest 文件系统同一映射；:memory: 原样保留）。
std::string ResolveSqliteHostPath(const std::string& guest_path) {
  if (guest_path == ":memory:") return guest_path;
  return VmPathToHost(guest_path);
}

}  // namespace

Value VmHostSqliteOpen(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  std::string guest_path = (n >= 1 && args[0].ref != nullptr) ? Mutf8Arg(args[0]) : "";
  if (guest_path.empty()) {
    state.ThrowNew("Landroid/database/sqlite/SQLiteException;",
                   "openDatabase: empty path");
    *ok = false;
    return Value{};
  }
  int32_t flags = n >= 2 ? args[1].i : 0;
  int32_t busy_ms = n >= 3 ? args[2].i : 2500;
  int32_t wal = (n >= 4 && args[3].i != 0) ? 1 : 0;
  std::string host_path = ResolveSqliteHostPath(guest_path);
  std::string payload;
  PutString(&payload, true, guest_path);
  PutString(&payload, true, host_path);
  PutI32(&payload, flags);
  PutI32(&payload, busy_ms);
  PutI32(&payload, wal);
  std::string response;
  if (!RequestHostSqlite(kSqliteOpOpen, payload, &response, 30000)) {
    state.ThrowNew("Landroid/database/sqlite/SQLiteException;",
                   "SQLite host bridge unavailable");
    *ok = false;
    return Value{};
  }
  return AllocByteArray(state, response, ok);
}

Value VmHostSqliteRequest(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  int32_t op = n >= 1 ? args[0].i : 0;
  (void)n;
  std::string payload = (n >= 3 && args[2].ref != nullptr)
                            ? ByteArrayArg(args[2])
                            : std::string();
  std::string response;
  if (!RequestHostSqlite(op, payload, &response, 60000)) {
    state.ThrowNew("Landroid/database/sqlite/SQLiteException;",
                   "SQLite host bridge timeout");
    *ok = false;
    return Value{};
  }
  return AllocByteArray(state, response, ok);
}

Value VmHostSqliteDeleteDatabase(VMState& state, VObject* self, const Value* args, size_t n,
                                 bool* ok) {
  (void)self;
  *ok = true;
  std::string guest_path = (n >= 1 && args[0].ref != nullptr) ? Mutf8Arg(args[0]) : "";
  if (guest_path.empty()) {
    state.ThrowNew("Landroid/database/sqlite/SQLiteException;",
                   "deleteDatabase: empty path");
    *ok = false;
    return Value{};
  }
  std::string payload;
  PutString(&payload, true, ResolveSqliteHostPath(guest_path));
  std::string response;
  if (!RequestHostSqlite(kSqliteOpDeleteDatabase, payload, &response, 30000)) {
    state.ThrowNew("Landroid/database/sqlite/SQLiteException;",
                   "SQLite host bridge unavailable");
    *ok = false;
    return Value{};
  }
  return AllocByteArray(state, response, ok);
}

Value VmHostSqliteAvailable(VMState& state, VObject* self, const Value* args, size_t n,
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

void RegisterSqliteBuiltins(ClassLinker* linker, std::vector<VClass*>& all, VClass* object,
                            uint32_t pub, uint32_t stat) {
  if (linker == nullptr || object == nullptr) return;
  VClass* vm_sqlite = SqliteMakeClass(linker, &all, "Landroid/database/sqlite/VmHostSqlite;",
                                      object, 0, pub | kAccFinal);
  if (vm_sqlite == nullptr) return;
  SqliteAddIntrinsicMethod(vm_sqlite, "open", {"Ljava/lang/String;", "I", "I", "Z"}, "[B",
                           stat, VmHostSqliteOpen);
  SqliteAddIntrinsicMethod(vm_sqlite, "request", {"I", "J", "[B"}, "[B", stat,
                           VmHostSqliteRequest);
  SqliteAddIntrinsicMethod(vm_sqlite, "deleteDatabase", {"Ljava/lang/String;"}, "[B", stat,
                           VmHostSqliteDeleteDatabase);
  SqliteAddIntrinsicMethod(vm_sqlite, "available", {}, "Z", stat, VmHostSqliteAvailable);
}

namespace {

VMethod* FindDirectStatic(VClass* klass, const char* name,
                          const std::vector<std::string>& params,
                          const char* ret) {
  if (klass == nullptr) return nullptr;
  for (VMethod& m : klass->direct_methods) {
    if (m.name == name && m.param_types == params && m.return_type == ret && m.IsStatic()) {
      return &m;
    }
  }
  return nullptr;
}

}  // namespace

Value CtxOpenOrCreateDatabase(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok) {
  *ok = true;
  std::string name = (n >= 1 && args[0].ref != nullptr) ? Mutf8Arg(args[0]) : "";
  if (name.empty()) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "empty database name");
    *ok = false;
    return Value{};
  }
  std::string path;
  if (name == ":memory:" || name[0] == '/') {
    path = name;
  } else {
    if (name.find('/') != std::string::npos) {
      state.ThrowNew("Ljava/lang/IllegalArgumentException;", "invalid database name");
      *ok = false;
      return Value{};
    }
    path = "/data/user/0/" + GetContextPackageName() + "/databases/" + name;
  }
  VClass* db_cls = state.linker != nullptr
                       ? state.linker->FindClass("Landroid/database/sqlite/SQLiteDatabase;")
                       : nullptr;
  VMethod* target = FindDirectStatic(
      db_cls, "openOrCreateDatabase",
      {"Ljava/lang/String;", "Landroid/database/sqlite/SQLiteDatabase$CursorFactory;",
       "Landroid/database/DatabaseErrorHandler;"},
      "Landroid/database/sqlite/SQLiteDatabase;");
  if (target == nullptr) {
    state.ThrowNew("Ljava/lang/NoSuchMethodError;",
                   "Landroid/database/sqlite/SQLiteDatabase;.openOrCreateDatabase");
    *ok = false;
    return Value{};
  }
  std::u16string wide(path.begin(), path.end());
  VString* path_str = state.linker->AllocString(wide);
  if (path_str == nullptr) {
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "database path");
    *ok = false;
    return Value{};
  }
  Value call_args[3] = {};
  call_args[0].ref = reinterpret_cast<ObjHeader*>(path_str);
  call_args[1] = (n >= 3) ? args[2] : Value{};  // CursorFactory
  call_args[2] = (n >= 4) ? args[3] : Value{};  // DatabaseErrorHandler
  Value result{};
  if (!InvokeMethod(state, target, call_args, 3, &result)) {
    *ok = false;
    return Value{};
  }
  return result;
}

}  // namespace nestvm::runtime