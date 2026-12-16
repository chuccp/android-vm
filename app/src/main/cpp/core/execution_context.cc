#include "core/execution_context.h"

#include <memory>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "core/interpreter.h"

namespace dexvm::runtime {

namespace {

std::mutex g_exec_mu;
std::unordered_map<void*, std::unique_ptr<ExecutionContext>> g_contexts;
std::unordered_set<ExecutionContext*> g_extra;

}  // namespace

thread_local ExecutionContext* g_execution_context_tls = nullptr;

ExecutionContext* InstallExecutionContext(ExecutionContext* ctx) {
  ExecutionContext* prev = g_execution_context_tls;
  g_execution_context_tls = ctx;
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
  auto ctx = std::make_unique<ExecutionContext>();
  ctx->owner = owner;
  ExecutionContext* raw = ctx.get();
  g_contexts.emplace(owner, std::move(ctx));
  return raw;
}

void ForEachExecutionContext(void (*fn)(ExecutionContext*, void*), void* arg) {
  std::vector<ExecutionContext*> snapshot;
  {
    std::lock_guard<std::mutex> lock(g_exec_mu);
    snapshot.reserve(g_contexts.size() + g_extra.size());
    for (auto& entry : g_contexts) snapshot.push_back(entry.second.get());
    for (ExecutionContext* ctx : g_extra) snapshot.push_back(ctx);
  }
  for (ExecutionContext* ctx : snapshot) fn(ctx, arg);
}

void ReleaseExecutionContext(void* owner) {
  if (owner == nullptr) return;
  ExecutionContext* dropped = nullptr;
  {
    std::lock_guard<std::mutex> lock(g_exec_mu);
    auto it = g_contexts.find(owner);
    if (it == g_contexts.end()) return;
    dropped = it->second.get();
    g_contexts.erase(it);
  }
  if (g_execution_context_tls == dropped) g_execution_context_tls = nullptr;
}

size_t LiveExecutionContextCount() {
  std::lock_guard<std::mutex> lock(g_exec_mu);
  return g_contexts.size() + g_extra.size();
}

void ResetExecutionContexts() {
  {
    std::lock_guard<std::mutex> lock(g_exec_mu);
    g_contexts.clear();
    g_extra.clear();
  }
  g_execution_context_tls = nullptr;
}

// ---- 线程私有槽代理（interpreter.h）----

}  // namespace dexvm::runtime