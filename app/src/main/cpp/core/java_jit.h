// Java 层分层执行：热点统计 + 轻量 DEX→宿主 ARM64 JIT（core/java_jit.cc）。
//
// 设计原则（避免搬 ART 的整套栈映射）：
//   - JIT 代码只把 frame.regs（解释器 vreg 槽）当作唯一寄存器文件，所有
//     机器码临时寄存器只在单条 DEX 指令内活跃；GC 现有 Frame::regs 保守扫描
//     直接覆盖全部引用，不需要额外栈映射。
//   - 复杂指令（invoke / static 字段 / const-string 等）调用解释器已有 helper；
//     未覆盖的 opcode 在 JIT 里直接落回解释器（bailout，frame.dex_pc 指向该
//     指令），语义与纯解释执行完全一致。
//   - 回边/调用前保持安全点轮询（GC STW / 会话挂起 / 取消）与解释器同语义。
#pragma once

#include <cstdint>

namespace nestvm::runtime {

struct VMState;
struct VMethod;
struct Frame;
struct ExecutionContext;

// 运行期开关（默认开启；host 测试/诊断可用 Set 接口覆盖）。
bool JavaJitEnabled();
void JavaJitSetEnabled(bool on);
// 热点阈值（方法入口调用次数；默认 200）。
void JavaJitSetThreshold(uint32_t calls);
uint32_t JavaJitThreshold();
// 代码缓存预算（默认 4MB）：已映射机器码超过预算时先淘汰冷代码再编译。
// 测试/诊断可调小以触发回收。
void JavaJitSetCodeBudget(uint64_t bytes);
uint64_t JavaJitCodeBudget();
// 回收策略阈值（单位 tick = 每 64 次 JIT 运行）：连续 cold_ticks 个 tick 未被
// 采样到、且已驻留 min_residency_ticks 个 tick 的方法才可淘汰。测试可调小。
void JavaJitSetCodeCachePolicy(uint32_t cold_ticks, uint32_t min_residency_ticks);
// 诊断/测试：按当前策略淘汰冷代码并唤醒回收线程，返回本次退役的代码块数。
uint32_t JavaJitRequestCodeReclaim(uint64_t need_bytes);
// 代码缓存观测（诊断与测试用）。
struct JavaJitCodeCacheStats {
  uint64_t budget_bytes = 0;
  uint64_t mapped_bytes = 0;
  uint32_t live_blocks = 0;     // 入口仍有效的代码块
  uint32_t retired_blocks = 0;  // 入口已清空、等待 munmap
  uint32_t evicted = 0;         // 累计被淘汰（清入口）的方法数
  uint32_t deferred = 0;        // 累计因预算不足推迟的编译次数
  uint64_t reclaimed_bytes = 0; // 累计 munmap 回收字节
  uint32_t reclaim_rounds = 0;  // 成功回收轮数
  uint32_t reclaim_skips = 0;   // 有退役块但整轮一个都没释放的次数
  uint32_t protected_blocks = 0;  // 累计因在途帧被保护、暂缓 munmap 的块次
};
void JavaJitGetCodeCacheStats(JavaJitCodeCacheStats* out);

// ---- VMethod 生命周期钩子（core/object_model.cc 调用）----
// 代码缓存记录里的方法指针必须始终指向活着的 VMethod：方法对象被搬移、复制或
// 析构时必须同步记录，否则淘汰路径解引用它会踩到已释放内存（实证：高德动态
// 加载后 RetireColdCode 崩溃）。三个钩子只把方法指针当键用，绝不解引用正在
// 搬移/析构的一方；只拿代码缓存自己的叶子锁，不碰编译锁，避免与类链接互锁。
void JavaJitMoveCodeRecord(const VMethod* from, const VMethod* to);
void JavaJitCopyCodeRecord(const VMethod* from, const VMethod* to, void* entry);
void JavaJitForgetMethod(const VMethod* method);

// 每次 Java 方法调用入口调用：直接映射热点表计数，达到阈值后同步编译。
// 已编译/已拒绝的方法快速返回。
void JavaJitOnInvoke(VMState& state, VMethod* method);

enum class JitRunResult : uint8_t {
  kReturned = 0,     // 方法正常返回，结果在 frame.regs[registers_size]
  kBailToInterpreter = 1,  // frame.dex_pc 已指向当前指令，交给解释器继续
  kAborted = 2,      // 取消/停止请求，ExecuteFrame 直接返回 false
};

// 方法已带 JitEntry 时由 ExecuteFrameWithSlots 调用。
JitRunResult JavaJitRun(VMState& state, ExecutionContext* context, Frame& frame,
                        void* entry);

// ---- 解释器侧 helper（interpreter.cc 实现，JIT 通过函数指针直接 blr 调用）----
// 这些函数遵循 AAPCS64：返回值在 w0，参数依次 x0,x1,...；JIT 代码不依赖 C++
// 引用 ABI 细节（引用参数在机器码层面就是指针）。
bool JavaJitInvokeOpcode(VMState& state, ExecutionContext* context, Frame& frame,
                         uint32_t pc);
bool JavaJitInvokePolymorphicOpcode(VMState& state, ExecutionContext* context,
                                    Frame& frame, uint32_t pc);
bool JavaJitStaticFieldOpcode(VMState& state, ExecutionContext* context, Frame& frame,
                              uint32_t pc);
bool JavaJitConstStringOpcode(VMState& state, Frame& frame, uint32_t pc);
bool JavaJitNewInstanceOpcode(VMState& state, Frame& frame, uint32_t pc);
bool JavaJitNewArrayOpcode(VMState& state, Frame& frame, uint32_t pc);
bool JavaJitFilledNewArrayOpcode(VMState& state, Frame& frame, uint32_t pc);
bool JavaJitCheckCastOpcode(VMState& state, Frame& frame, uint32_t pc);
bool JavaJitInstanceOfOpcode(VMState& state, Frame& frame, uint32_t pc);
bool JavaJitConstClassOpcode(VMState& state, Frame& frame, uint32_t pc);
bool JavaJitThrowOpcode(VMState& state, Frame& frame, uint32_t pc);
bool JavaJitAputObjectOpcode(VMState& state, Frame& frame, uint32_t pc);
bool JavaJitMonitorEnterOpcode(VMState& state, Frame& frame, uint32_t pc);
bool JavaJitMonitorExitOpcode(VMState& state, Frame& frame, uint32_t pc);
bool JavaJitFillArrayDataOpcode(VMState& state, Frame& frame, uint32_t pc);
bool JavaJitBackedgeCheck(VMState& state, ExecutionContext* context);
int32_t JavaJitThrowNull(VMState& state, Frame& frame, int32_t what);
int32_t JavaJitThrowBounds(VMState& state, Frame& frame, int32_t idx, int32_t len);

// JIT 由于未覆盖 opcode 落入解释器时的统计（冷路径，仅做原子计数）。
void JavaJitNoteBailout(uint32_t opcode);
void JavaJitDumpStats();
// 调试开关 debug.nestvm.javajitstats=1 时每 5s 输出一次统计（由宿主循环调用）。
void JavaJitMaybeDumpStats();

}  // namespace nestvm::runtime