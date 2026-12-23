#include "core/execution_context.h"

#include <cstring>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "core/interpreter.h"

namespace nestvm::runtime {

namespace {

std::mutex g_exec_mu;
// shared_ptr：GC 的 ForEachExecutionContext 在锁外快照指针后会回调扫描帧栈；
// 线程退出时 ReleaseExecutionContext 可能并发发生，若立即析构 ExecutionContext
// 会让 GC 扫描已释放对象（实证 SEGV_ACCERR 在 f->regs）。快照持有 shared_ptr
// 保证回调期间对象存活。
std::unordered_map<void*, std::shared_ptr<ExecutionContext>> g_contexts;
std::unordered_set<ExecutionContext*> g_extra;
// 会话收卷时其他宿主线程（懒挂接的桥接线程）的 TLS 仍可能指向旧 ctx；
// 直接销毁会被后续回调解引用成 UAF。保留旧对象（仅清注册表）直到进程退出。
std::vector<std::shared_ptr<ExecutionContext>> g_retired_contexts;

}  // namespace

thread_local GuestHotTls g_guest_hot_tls = {};
std::atomic<bool> g_guest_stack_sampler_on{false};

ExecutionContext* InstallExecutionContext(ExecutionContext* ctx) {
  ExecutionContext* prev = g_guest_hot_tls.exec_ctx;
  g_guest_hot_tls.exec_ctx = ctx;
  return prev;
}

void RegisterExecutionContext(ExecutionContext* ctx) {
  if (ctx == nullptr) return;
  std::lock_guard<std::mutex> lock(g_exec_mu);
  g_extra.insert(ctx);
}

void UnregisterExecutionContext(ExecutionContext* ctx) {
  if (ctx == nullptr) return;
  std::lock_guard<std::mutex> lock(g_exec_mu);
  g_extra.erase(ctx);
}

ExecutionContext* AcquireExecutionContext(void* owner) {
  if (owner == nullptr) return nullptr;
  std::lock_guard<std::mutex> lock(g_exec_mu);
  auto it = g_contexts.find(owner);
  if (it != g_contexts.end()) return it->second.get();
  auto ctx = std::make_shared<ExecutionContext>();
  ctx->owner = owner;
  ExecutionContext* raw = ctx.get();
  g_contexts.emplace(owner, std::move(ctx));
  return raw;
}

void ForEachExecutionContext(void (*fn)(ExecutionContext*, void*), void* arg) {
  std::vector<std::shared_ptr<ExecutionContext>> keep;
  std::vector<ExecutionContext*> snapshot;
  {
    std::lock_guard<std::mutex> lock(g_exec_mu);
    keep.reserve(g_contexts.size() + g_extra.size());
    snapshot.reserve(g_contexts.size() + g_extra.size());
    for (auto& entry : g_contexts) {
      if (entry.second == nullptr) continue;
      keep.push_back(entry.second);
      snapshot.push_back(entry.second.get());
    }
    for (ExecutionContext* ctx : g_extra) snapshot.push_back(ctx);
  }
  for (ExecutionContext* ctx : snapshot) fn(ctx, arg);
}

void ReleaseExecutionContext(void* owner) {
  if (owner == nullptr) return;
  std::shared_ptr<ExecutionContext> dropped;
  {
    std::lock_guard<std::mutex> lock(g_exec_mu);
    auto it = g_contexts.find(owner);
    if (it == g_contexts.end()) {
      // 兼容传入 ExecutionContext* 的调用点：按值反查。
      for (auto i = g_contexts.begin(); i != g_contexts.end(); ++i) {
        if (i->second.get() == owner) {
          it = i;
          break;
        }
      }
    }
    if (it == g_contexts.end()) return;
    dropped = std::move(it->second);
    g_contexts.erase(it);
  }
  if (g_guest_hot_tls.exec_ctx == dropped.get()) g_guest_hot_tls.exec_ctx = nullptr;
  // 与 ForEachExecutionContext 的锁外快照解耦：若 GC 正持有快照，最后一个
  // shared_ptr 在 GC 回调结束后才析构。
}

size_t LiveExecutionContextCount() {
  std::lock_guard<std::mutex> lock(g_exec_mu);
  return g_contexts.size() + g_extra.size();
}

void ResetExecutionContexts(VMState* state) {
  {
    std::lock_guard<std::mutex> lock(g_exec_mu);
    for (auto it = g_contexts.begin(); it != g_contexts.end();) {
      const bool match = state == nullptr ||
                         (it->second != nullptr && it->second->state == state);
      if (match) {
        if (it->second != nullptr) g_retired_contexts.push_back(std::move(it->second));
        it = g_contexts.erase(it);
      } else {
        ++it;
      }
    }
    for (auto it = g_extra.begin(); it != g_extra.end();) {
      ExecutionContext* ctx = *it;
      const bool match = state == nullptr || (ctx != nullptr && ctx->state == state);
      if (match) it = g_extra.erase(it); else ++it;
    }
  }
  if (state == nullptr || g_guest_hot_tls.exec_ctx == nullptr ||
      g_guest_hot_tls.exec_ctx->state == state) {
    g_guest_hot_tls.exec_ctx = nullptr;
  }
}

#if defined(__aarch64__)
// 裸函数：调用点 x19..x30 仍是调用方 ABI 保留寄存器的当前值（未被本函数
// 序言改写），正好覆盖 C++ 栈保守扫描看不到的寄存器引用。
__attribute__((naked, noinline)) void CaptureCalleeSavedRegisters(uint64_t* out) {
  __asm__ volatile(
      "stp x19, x20, [x0, #0]\n"
      "stp x21, x22, [x0, #16]\n"
      "stp x23, x24, [x0, #32]\n"
      "stp x25, x26, [x0, #48]\n"
      "stp x27, x28, [x0, #64]\n"
      "stp x29, x30, [x0, #80]\n"
      "ret\n");
}
#else
void CaptureCalleeSavedRegisters(uint64_t* out) {
  if (out != nullptr) std::memset(out, 0, 12 * sizeof(uint64_t));
}
#endif

// ---- 线程私有槽代理（interpreter.h）----

}  // namespace nestvm::runtime