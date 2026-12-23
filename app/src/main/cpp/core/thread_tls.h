#pragma once
// 每 OS 线程的热 TLS 状态集合。
//
// libnestvm 以 dlopen 方式加载，每次访问 thread_local 都会经过动态 TLS
// resolver（bl + addend）。解释器每个 Java 方法调用要读若干个线程局部量
// （当前 ExecutionContext、挂接句柄、调用深度、取消投递标记等），逐个访问
// 会被 resolver 主导。这里把它们合并进单一 POD，热路径入口解析一次引用后
// 按固定偏移直接读取字段。
#include <cstdint>

namespace nestvm::runtime {

struct ExecutionContext;
struct VMState;

struct GuestHotTls {
  ExecutionContext* exec_ctx;
  void* current_ctx;  // VmThreadContext*
  void* lazy_attach_ctx;
  VMState* guest_state;
  VMState* host_state;
  int guest_call_depth;
  int cancellation_delivered;
};

extern thread_local GuestHotTls g_guest_hot_tls;

inline GuestHotTls& GuestHot() { return g_guest_hot_tls; }

}  // namespace nestvm::runtime