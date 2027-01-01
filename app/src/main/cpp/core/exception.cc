// 异常：VMState::ThrowNew/Throw、常用异常辅助、try/handler 解析（FindCatchBlock）
// 语义对照：
//   - art_method.cc:328-365  FindCatchBlock（typed 顺序 -> catch-all）
//   - dex_file_exception_helpers.cc  CatchHandlerIterator（sleb128 size 解析）
//   - dex_file-inl.h:270-275/554-558  GetTryItems/GetCatchHandlerData 布局
#include "core/exception.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <atomic>
#include <mutex>
#include <unordered_set>

#if defined(__ANDROID__)
#include <android/log.h>
#include <dlfcn.h>
#endif

#include "core/builtins.h"
#include "core/class_linker.h"
#include "runtime_lib/diag_log.h"
#include "core/interpreter.h"
#include "core/execution_context.h"
#include "dex/dex_file.h"
#include "dex/leb128.h"

// 异常诊断探针开关（默认 1 = 编译进二进制，但运行时默认静默）：
// 探针入口统一由运行时开关把门（debug.nestvm.verbose=1 或 EnableThrowProbeAll），
// 未开启时 ProbeThrow 首行直接返回——生产路径零去重锁/字符串/日志开销。
// 保留编译开关以便在不需要该诊断面的构建里彻底剔除。
#ifndef NESTVM_THROW_DIAG
#define NESTVM_THROW_DIAG 1
#endif

namespace nestvm::runtime {

std::atomic<bool> g_throw_probe_all{false};

void EnableThrowProbeAll() { g_throw_probe_all.store(true); }
bool ThrowProbeAllEnabled() { return g_throw_probe_all.load(); }

namespace {

// 内存不足时兜底异常对象（保证 pending 一定非空、可安全解引用）
VObject* AllocBareException(VMState& state) {
  if (state.heap != nullptr) {
    void* mem = state.heap->Alloc(sizeof(VObject));
    if (mem != nullptr) {
      VObject* obj = new (mem) VObject();
      obj->klass = nullptr;
      return obj;
    }
  }
  static VObject fallback{};
  fallback.klass = nullptr;
  return &fallback;
}

// 当前抛点所属 GuestTask（frame_stack 为多任务共享活跃帧集；纤维换出使
// back() 可能属于其它任务——owner 必须取调度器当前任务，不能用 back()->owner，
// 否则诊断栈会挂到别人身上（跨任务误归因实锤））。
void* CurrentThrowOwner(VMState& state) {
  ExecutionContext* ctx = CurrentExecutionContext();
  void* owner = ctx != nullptr ? ctx->owner : nullptr;
  if (owner == nullptr && !state.frame_stack.empty() && state.frame_stack.back() != nullptr) {
    owner = state.frame_stack.back()->owner;
  }
  return owner;
}

// 把轻量快照格式化为诊断字符串（只在读取 last_throw_backtrace 时发生）。
std::string FormatThrowFrame(const ThrowFrameSite& site) {
  const VMethod* m = site.method;
  std::string s;
  if (m->declaring != nullptr) {
    s += m->declaring->descriptor;
    s += ".";
  }
  s += m->name;
  s += "(";
  for (const auto& p : m->param_types) s += p;
  s += ")";
  s += m->return_type;
  s += "@";
  char pc[16];
  int n = std::snprintf(pc, sizeof(pc), "%u", site.dex_pc);
  if (n > 0) s.append(pc, static_cast<size_t>(n));
  return s;
}

// 抛出瞬间的 guest 栈快照（fillInStackTrace 语义诊断面；innermost 先）。
// 热路径只保存 (method, dex_pc) 坐标，字符串格式化延迟到实际读取时；
// 上限 32 帧防诊断自身开销失控。
void CaptureThrowBacktrace(VMState& state) {
  ExecutionContext* ctx = CurrentExecutionContext();
  if (ctx != nullptr) {
    ctx->last_throw_site_count = 0;
    ctx->last_throw_backtrace.clear();
    ctx->throw_backtrace_materialized = true;
    if (state.frame_stack.empty()) return;
    void* owner = CurrentThrowOwner(state);
    // 宿主上下文（非 guest task，owner=nullptr）无法区分「合法宿主帧」与
    // 已退役 fiber 残留帧——其 VMethod 可能已随类元数据释放，解引用即 SEGV。
    if (owner == nullptr) return;
    for (auto it = state.frame_stack.rbegin(); it != state.frame_stack.rend(); ++it) {
      if (ctx->last_throw_site_count >= ctx->last_throw_sites.size()) break;
      const Frame* f = *it;
      if (f == nullptr || f->method == nullptr) continue;
      if (f->owner != owner) continue;
      ctx->last_throw_sites[ctx->last_throw_site_count++] = {f->method, f->dex_pc};
    }
    ctx->throw_backtrace_materialized = ctx->last_throw_site_count == 0;
    return;
  }
  // 无 ExecutionContext 的宿主测试/兼容路径：保持旧行为直接生成字符串。
  state.last_throw_backtrace.clear();
  if (state.frame_stack.empty()) return;
  void* owner = CurrentThrowOwner(state);
  if (owner == nullptr) return;
  for (auto it = state.frame_stack.rbegin(); it != state.frame_stack.rend(); ++it) {
    if (state.last_throw_backtrace.size() >= 32) break;
    const Frame* f = *it;
    if (f == nullptr || f->method == nullptr) continue;
    if (f->owner != owner) continue;
    state.last_throw_backtrace.push_back(FormatThrowFrame({f->method, f->dex_pc}));
  }
}

// 去重表上限（仅内存兜底；开启诊断时按 distinct 异常计）。
constexpr size_t kThrowProbeCap = 20000;

// 静默异常探针：app 常把 NoSuchMethod/NoClassDef/IOException 等吞进 try/catch
// 或 onFailure 继续跑，首现即丢失归因。开启后按 descriptor+message 去重打一条
// （含抛点栈），tag=NestVmThrow。
void ProbeThrow(VMState& state, std::string_view desc, std::string_view msg) {
#if defined(__ANDROID__)
  // 运行时把门：未显式开启诊断时直接返回——生产路径零去重锁/字符串/日志开销。
  // 开启后全量记录（按 descriptor+message 去重 + 600 条上限）：不做类型白名单，
  // 任何被应用吞掉的异常面都能归因。
  static const bool throw_probe_prop = [] {
    char value[PROP_VALUE_MAX] = {0};
    return __system_property_get("debug.nestvm.throwprobe", value) > 0 &&
           value[0] == '1';
  }();
  const bool probe_all = g_throw_probe_all.load() || throw_probe_prop ||
                         ::nestvm::runtime::VerboseDiagnosticsEnabled();
  if (!probe_all) return;
  // 抛点指令坐标（method + dex_pc + opcode）：区分 guest athrow 与 VM 指令路径。
  // 按当前任务取 innermost 帧（intrinsic 内抛异常时无新 guest 帧，top 即调用方
  // invoke 指令；跨任务帧不得参与归因）。
  void* owner = CurrentThrowOwner(state);
  const Frame* top = nullptr;
  for (auto it = state.frame_stack.rbegin(); it != state.frame_stack.rend(); ++it) {
    if (*it != nullptr && (*it)->method != nullptr && (*it)->owner == owner) {
      top = *it;
      break;
    }
  }
  if (top == nullptr && !state.frame_stack.empty()) top = state.frame_stack.back();
  const VMethod* top_m = top != nullptr ? top->method : nullptr;
  static std::mutex seen_mutex;
  static std::unordered_set<std::string> seen;
  static bool cap_logged = false;
  // 多线程启动期并发抛异常：诊断去重表必须加锁（原无锁 insert 可能破坏桶链）。
  // 同 descriptor+message 但抛点不同的异常（如多个 Claymore loadFirst 空序列）
  // 要分别留痕，否则后出现的真实根因会被首现的同类异常遮蔽。
  std::string key = std::string(desc) + ":" + std::string(msg);
  if (top != nullptr && top_m != nullptr) {
    key.push_back('@');
    key.append(top_m->declaring != nullptr ? top_m->declaring->descriptor : "?");
    key.push_back('.');
    key.append(top_m->name);
    key.push_back('#');
    key.append(std::to_string(top->dex_pc));
  }
  const auto& backtrace = state.last_throw_backtrace.get();
  {
    std::lock_guard<std::mutex> lock(seen_mutex);
    if (!seen.insert(key).second) return;
    // 上限只做内存兜底：真实 app 冷启动的 distinct 异常数远超几百条，
    // 过小的上限会让后段（弹框/引导等）异常被整体静默——命中上限必须留痕。
    if (seen.size() > kThrowProbeCap) {
      if (!cap_logged) {
        cap_logged = true;
        __android_log_print(ANDROID_LOG_WARN, "NestVmThrow",
                            "probe cap reached (%zu distinct throws); later ones suppressed",
                            kThrowProbeCap);
      }
      return;
    }
  }
  __android_log_print(ANDROID_LOG_INFO, "NestVmThrow", "%s: %.*s", desc.data(),
                      static_cast<int>(msg.size()), msg.data());
  if (top != nullptr && top_m != nullptr && top_m->Code() != nullptr &&
      top->dex_pc < top_m->Code()->insns_size) {
    uint8_t op = static_cast<uint8_t>(top->insns[top->dex_pc] & 0xFF);
    __android_log_print(ANDROID_LOG_INFO, "NestVmThrow", "  top %s.%s pc=%u op=0x%02x",
                        top_m->declaring != nullptr ? top_m->declaring->descriptor.c_str() : "?",
                        top_m->name.c_str(), top->dex_pc, op);
  }
  const size_t bt_limit = 6;
  for (size_t i = 0; i < backtrace.size() && i < bt_limit; i++) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmThrow", "  at %s",
                        backtrace[i].c_str());
  }
#else
  (void)state;
  (void)desc;
  (void)msg;
#endif
}

// Throwable.detailMessage 字段查找（沿继承链）
VField* FindDetailMessage(VClass* klass) {
  for (VClass* k = klass; k != nullptr; k = k->super_class) {
    for (auto& f : k->instance_fields) {
      if (f.name == "detailMessage") return &f;
    }
  }
  return nullptr;
}

void SetDetailMessage(VMState& state, ObjHeader* exception, std::string_view msg) {
  if (exception == nullptr || msg.empty() || exception->klass == nullptr) return;
  VField* f = FindDetailMessage(exception->klass);
  if (f == nullptr || state.linker == nullptr) return;
  std::u16string chars;
  chars.reserve(msg.size());
  for (char c : msg) chars.push_back(static_cast<char16_t>(static_cast<unsigned char>(c)));
  VString* s = state.linker->AllocString(chars);
  if (s == nullptr) return;
  VObject* obj = static_cast<VObject*>(exception);
  ObjHeader** slot =
      reinterpret_cast<ObjHeader**>(obj->field_data() + f->offset);
  *slot = reinterpret_cast<ObjHeader*>(s);
}

// 异常对象 detailMessage → UTF-8（诊断面；非 ASCII 字符以 '?' 粗投影）。
// guest 侧 new IOException(msg) 后 athrow 的路径只有拿到消息才能归因。
std::string ExceptionMessage(ObjHeader* exception) {
  if (exception == nullptr || exception->klass == nullptr) return {};
  VField* f = FindDetailMessage(exception->klass);
  if (f == nullptr) return {};
  VObject* obj = static_cast<VObject*>(exception);
  ObjHeader* s = nullptr;
  std::memcpy(&s, obj->field_data() + f->offset, sizeof(s));
  if (s == nullptr || s->klass == nullptr ||
      s->klass->descriptor != "Ljava/lang/String;") {
    return {};
  }
  VString* str = reinterpret_cast<VString*>(s);
  std::string out;
  out.reserve(static_cast<size_t>(str->length));
  for (int32_t i = 0; i < str->length; i++) {
    char16_t c = str->chars()[i];
    out.push_back(c <= 0x7F ? static_cast<char>(c) : '?');
  }
  return out;
}

// try_item 布局：start_addr u4 + insn_count u2 + handler_off u2（8 字节）
struct TryItemRaw {
  uint32_t start_addr;
  uint16_t insn_count;
  uint16_t handler_off;
};

TryItemRaw ReadTryItem(const uint8_t* p) {
  TryItemRaw t;
  std::memcpy(&t, p, sizeof(t));
  return t;
}

const uint8_t* Align4(const uint8_t* p) {
  uintptr_t a = reinterpret_cast<uintptr_t>(p);
  return reinterpret_cast<const uint8_t*>((a + 3u) & ~static_cast<uintptr_t>(3u));
}

}  // namespace

void MaterializeThrowBacktrace(ExecutionContext& ctx) {
  if (ctx.throw_backtrace_materialized) return;
  ctx.throw_backtrace_materialized = true;
  ctx.last_throw_backtrace.clear();
  ctx.last_throw_backtrace.reserve(ctx.last_throw_site_count);
  for (size_t i = 0; i < ctx.last_throw_site_count; ++i) {
    const ThrowFrameSite& site = ctx.last_throw_sites[i];
    if (site.method == nullptr) continue;
    ctx.last_throw_backtrace.push_back(FormatThrowFrame(site));
  }
  ctx.last_throw_site_count = 0;
}

// ---- VMState ----

void VMState::Throw(ObjHeader* exception) {
  CaptureThrowBacktrace(*this);
#if NESTVM_THROW_DIAG
  if (exception != nullptr && exception->klass != nullptr) {
    ProbeThrow(*this, exception->klass->descriptor, ExceptionMessage(exception));
  }
#endif
  pending_exception = exception;
}

void VMState::ThrowNew(std::string_view descriptor, std::string_view msg) {
#if defined(__ANDROID__)
  if ((nestvm::runtime::VerboseDiagnosticsEnabled() &&
       descriptor.find("NoSuchMethodError") != std::string_view::npos) ||
      descriptor.find("NoSuchFieldError") != std::string_view::npos) {
    void* pc = __builtin_return_address(0);
    Dl_info info{};
    size_t off = 0;
    if (dladdr(pc, &info) != 0 && info.dli_fbase != nullptr) {
      off = static_cast<size_t>(reinterpret_cast<char*>(pc) -
                                reinterpret_cast<char*>(info.dli_fbase));
    }
    __android_log_print(ANDROID_LOG_ERROR, "NestVmThrowCaller",
                        "nosuch desc=%.*s pc=%p off=0x%zx msg=%.*s",
                        static_cast<int>(descriptor.size()), descriptor.data(), pc, off,
                        static_cast<int>(msg.size()), msg.data());
  }
#endif
  CaptureThrowBacktrace(*this);
#if defined(__ANDROID__)
  if (nestvm::runtime::VerboseDiagnosticsEnabled() &&
      (descriptor.find("NullPointerException") != std::string_view::npos ||
      descriptor.find("ExceptionInInitializerError") != std::string_view::npos ||
      descriptor.find("NoClassDefFoundError") != std::string_view::npos)) {
    static int coro_throw_n = 0;
    bool in_coro = false;
    for (const Frame* f : frame_stack) {
      if (f != nullptr && f->method != nullptr && f->method->declaring != nullptr &&
          f->method->declaring->descriptor.find("kotlinx/coroutines") != std::string::npos) {
        in_coro = true;
        break;
      }
    }
    if (in_coro && coro_throw_n < 8) {
      coro_throw_n++;
      char tag[256];
      snprintf(tag, sizeof(tag), "corothrow:%.*s:%.80s",
               static_cast<int>(descriptor.size()), descriptor.data(),
               msg.empty() ? "" : std::string(msg).c_str());
      extern void DumpJavaStackForDiag(const char* tag);
      DumpJavaStackForDiag(tag);
    }
  }
#endif
#if NESTVM_THROW_DIAG
  ProbeThrow(*this, descriptor, msg);
#endif
  ObjHeader* ex = nullptr;
  if (linker != nullptr) {
    VClass* klass = linker->FindClass(descriptor);
    if (klass != nullptr) {
      ex = reinterpret_cast<ObjHeader*>(linker->AllocObject(klass));
      SetDetailMessage(*this, ex, msg);
    }
  }
  if (ex == nullptr) {
    // 类缺失/分配失败：挂裸对象兜底（保证 pending 非空且可安全解引用）
    ex = reinterpret_cast<ObjHeader*>(AllocBareException(*this));
    SetDetailMessage(*this, ex, msg);
  }
  pending_exception = ex;
}

// ---- 常用异常辅助 ----

void ThrowNullPointerException(VMState& state, std::string_view msg) {
  state.ThrowNew("Ljava/lang/NullPointerException;", msg);
}

void ThrowIllegalArgumentException(VMState& state, std::string_view msg) {
  state.ThrowNew("Ljava/lang/IllegalArgumentException;", msg);
}

void ThrowArrayIndexOutOfBoundsException(VMState& state, int32_t index, int32_t length) {
  std::string msg = "index=" + std::to_string(index) + ", length=" + std::to_string(length);
  state.ThrowNew("Ljava/lang/ArrayIndexOutOfBoundsException;", msg);
}

void ThrowClassCastException(VMState& state, std::string_view from_desc, std::string_view to_desc) {
  std::string msg = std::string(from_desc) + " cannot be cast to " + std::string(to_desc);
#if defined(__ANDROID__)
  static int cce_dbg_count = 0;
  if (to_desc.find("Comparable") != std::string_view::npos && cce_dbg_count < 4) {
    cce_dbg_count++;
    __android_log_print(ANDROID_LOG_WARN, "NestVmCCE", "cast fail #%d %s", cce_dbg_count,
                        msg.c_str());
    extern void DumpJavaStackForDiag(const char* tag);
    DumpJavaStackForDiag("cce");
  }
#endif
  state.ThrowNew("Ljava/lang/ClassCastException;", msg);
}

void ThrowOutOfMemoryError(VMState& state, std::string_view msg) {
  state.ThrowNew("Ljava/lang/OutOfMemoryError;", msg);
}

void ThrowArithmeticException(VMState& state, std::string_view msg) {
#if defined(__ANDROID__)
  if (msg == "divide by zero") {
    int index = 0;
    for (auto it = state.frame_stack.rbegin();
         it != state.frame_stack.rend() && index < 20; ++it) {
      const Frame* f = *it;
      if (f == nullptr || f->method == nullptr) continue;
      const VMethod* m = f->method;
      __android_log_print(ANDROID_LOG_INFO, "NestVmDiv0",
                          "#%d %s.%s pc=%u owner=%p", index++,
                          m->declaring != nullptr
                              ? m->declaring->descriptor.c_str() : "?",
                          m->name.c_str(), f->dex_pc, f->owner);
    }
  }
#endif
  state.ThrowNew("Ljava/lang/ArithmeticException;", msg);
}

void ThrowUnsupportedOperationException(VMState& state, std::string_view msg) {
  state.ThrowNew("Ljava/lang/UnsupportedOperationException;", msg);
}

void ThrowSecurityException(VMState& state, std::string_view msg) {
  state.ThrowNew("Ljava/lang/SecurityException;", msg);
}

// ---- FindCatchBlock ----

bool FindCatchBlock(VMState& state, const Frame& frame, uint32_t dex_pc, uint32_t* handler_pc) {
  ObjHeader* exception = state.pending_exception;
  const VMethod* method = frame.method;
  const dex::CodeItem* code = (method != nullptr) ? method->Code() : nullptr;
  if (code == nullptr || exception == nullptr || code->tries_size == 0) return false;

  // try_item 数组位置（对照 GetTryItems = RoundUp(insns_end, 4)）：
  // dex_file 非空时优先用 tries_off（dex_file.cc：文件绝对偏移）；
  // 无 dex 的合成 CodeItem 回退 canonical 布局（insns 末尾 4 对齐）。
  const uint8_t* try_base = nullptr;
  if (method->DexFile() != nullptr && code->tries_off != 0) {
    try_base = method->DexFile()->data() + code->tries_off;
  } else {
    try_base = Align4(reinterpret_cast<const uint8_t*>(code->insns) +
                      static_cast<size_t>(code->insns_size) * 2u);
  }
  // encoded_catch_handler_list 起点 = try_item 数组末尾 4 对齐
  const uint8_t* handlers_base =
      Align4(try_base + static_cast<size_t>(code->tries_size) * 8u);

  // 找覆盖 dex_pc 的 try_item（tries 按 start_addr 升序，重叠时取最内层=最后一个命中）
  bool found = false;
  TryItemRaw try_item{};
  for (uint32_t i = 0; i < code->tries_size; i++) {
    TryItemRaw t = ReadTryItem(try_base + static_cast<size_t>(i) * 8u);
    if (t.start_addr <= dex_pc && dex_pc < t.start_addr + t.insn_count) {
      try_item = t;
      found = true;
    }
  }
  if (!found) {
#if defined(__ANDROID__)
    if (method->declaring != nullptr && method->name == "<clinit>" &&
        method->declaring->descriptor.find("DtcLoader") != std::string::npos) {
      __android_log_print(ANDROID_LOG_INFO, "NestVmCatchDbg", "pc=%u tries=%u NOT_FOUND", dex_pc, code->tries_size);
    }
#endif
    return false;
  }

  // encoded_catch_handler 解析（dex_file_exception_helpers.cc Init/Next）：
  //   sleb128 size（负 = 存在 catch-all，size 取反为 typed 数）
  //   (uleb128 type_idx, uleb128 addr) * typed 数
  //   可选 uleb128 catch_all_addr
  const uint8_t* p = handlers_base + try_item.handler_off;
  const uint8_t* end = p + 65536;  // 防御性上界（handler 体积极小）
  int32_t size = 0;
  if (!dex::ReadSleb128(&p, end, &size)) return false;
  bool catch_all = size <= 0;
  uint32_t typed_count = catch_all ? static_cast<uint32_t>(-size) : static_cast<uint32_t>(size);

  VClass* exception_klass = exception->klass;
  for (uint32_t i = 0; i < typed_count; i++) {
    uint32_t type_idx = 0;
    uint32_t addr = 0;
    if (!dex::ReadUleb128(&p, end, &type_idx) || !dex::ReadUleb128(&p, end, &addr)) return false;
    VClass* catch_klass = nullptr;
    if (method->DexFile() != nullptr && state.linker != nullptr) {
      catch_klass = state.linker->ResolveType(method->DexFile(), type_idx);
    }
    if (catch_klass == nullptr) {
      // 对照 FindCatchBlock：未解析的异常类跳过（解析期异常忽略、原异常保留）
      state.pending_exception = exception;
      continue;
    }
    if (exception_klass != nullptr && catch_klass->IsAssignableFrom(exception_klass)) {
#if defined(__ANDROID__)
      if (method->declaring != nullptr && method->name == "<clinit>" &&
          method->declaring->descriptor.find("DtcLoader") != std::string::npos) {
        __android_log_print(ANDROID_LOG_INFO, "NestVmCatchDbg",
                            "pc=%u try=[%u,%u) MATCH addr=%u exc=%s catch=%s",
                            dex_pc, try_item.start_addr,
                            try_item.start_addr + try_item.insn_count, addr,
                            exception_klass->descriptor.c_str(),
                            catch_klass->descriptor.c_str());
      }
#endif
      state.pending_exception = exception;
      *handler_pc = addr;
      return true;
    }
    state.pending_exception = exception;
  }
  if (catch_all) {
    uint32_t addr = 0;
    if (!dex::ReadUleb128(&p, end, &addr)) return false;
    state.pending_exception = exception;
    *handler_pc = addr;
    return true;
  }
#if defined(__ANDROID__)
  if (method->declaring != nullptr && method->name == "<clinit>" &&
      method->declaring->descriptor.find("DtcLoader") != std::string::npos) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmCatchDbg",
                        "pc=%u try=[%u,%u) hoff=%u size=%d typed=%u no_match exc=%s",
                        dex_pc, try_item.start_addr,
                        try_item.start_addr + try_item.insn_count,
                        try_item.handler_off, size, typed_count,
                        exception_klass != nullptr ? exception_klass->descriptor.c_str() : "null");
  }
#endif
  state.pending_exception = exception;
  return false;
}

}  // namespace nestvm::runtime
