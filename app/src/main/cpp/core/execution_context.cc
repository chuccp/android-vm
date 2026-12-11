#include "core/execution_context.h"

#include <memory>
#include <mutex>
#include <unordered_map>
#include <utility>
#include <vector>

#include "core/interpreter.h"

namespace dexvm::runtime {

namespace {

std::mutex g_exec_mu;
std::unordered_map<void*, std::unique_ptr<ExecutionContext>> g_contexts;
thread_local ExecutionContext* g_current_ctx = nullptr;

}  // namespace

ExecutionContext* CurrentExecutionContext() { return g_current_ctx; }

ExecutionContext* InstallExecutionContext(ExecutionContext* ctx) {
  ExecutionContext* prev = g_current_ctx;
  g_current_ctx = ctx;
  return prev;
}

ExecutionContext* AcquireExecutionContext(void* task) {
  if (task == nullptr) return nullptr;
  std::lock_guard<std::mutex> lock(g_exec_mu);
  auto it = g_contexts.find(task);
  if (it != g_contexts.end()) return it->second.get();
  auto ctx = std::make_unique<ExecutionContext>();
  ctx->task = task;
  ExecutionContext* raw = ctx.get();
  g_contexts.emplace(task, std::move(ctx));
  return raw;
}

void ForEachExecutionContext(void (*fn)(ExecutionContext*, void*), void* arg) {
  std::vector<ExecutionContext*> snapshot;
  {
    std::lock_guard<std::mutex> lock(g_exec_mu);
    snapshot.reserve(g_contexts.size());
    for (auto& entry : g_contexts) snapshot.push_back(entry.second.get());
  }
  // 锁外回调：回调里再注册/注销不得自锁
  for (ExecutionContext* ctx : snapshot) fn(ctx, arg);
}

void ReleaseExecutionContext(void* task) {
  if (task == nullptr) return;
  ExecutionContext* dropped = nullptr;
  {
    std::lock_guard<std::mutex> lock(g_exec_mu);
    auto it = g_contexts.find(task);
    if (it == g_contexts.end()) return;
    dropped = it->second.get();
    g_contexts.erase(it);
  }
  // 仍在某个 Carrier 上安装着（运行中注销）时必须先卸下，否则该 Carrier
  // 后续的槽访问会指向已释放存储。
  if (g_current_ctx == dropped) g_current_ctx = nullptr;
}

size_t LiveExecutionContextCount() {
  std::lock_guard<std::mutex> lock(g_exec_mu);
  return g_contexts.size();
}

void ResetExecutionContexts() {
  {
    std::lock_guard<std::mutex> lock(g_exec_mu);
    g_contexts.clear();
  }
  g_current_ctx = nullptr;
}

// ---- 任务私有槽代理（interpreter.h §7.1/§7.2）----
// 有任务上下文时读写落到该任务的槽；宿主线程（无 GuestTask）落到槽自带后备存储。
ObjHeader*& ExceptionSlot::Ref() const {
  ExecutionContext* ctx = CurrentExecutionContext();
  return ctx != nullptr ? ctx->pending_exception : fallback_;
}

std::vector<Frame*>& FrameStackSlot::get() const {
  ExecutionContext* ctx = CurrentExecutionContext();
  return ctx != nullptr ? ctx->frame_stack : fallback_;
}

std::vector<std::string>& BacktraceSlot::get() const {
  ExecutionContext* ctx = CurrentExecutionContext();
  return ctx != nullptr ? ctx->last_throw_backtrace : fallback_;
}

}  // namespace dexvm::runtime
