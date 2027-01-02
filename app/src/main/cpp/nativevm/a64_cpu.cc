#if defined(__APPLE__) && !defined(_XOPEN_SOURCE)
#define _XOPEN_SOURCE 700
#define _DARWIN_C_SOURCE 1
#endif

#include "nativevm/a64_cpu.h"
#include "nativevm/a64_cpu_internal.h"
#include "nativevm/a64_crypto.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <limits>
#include <mutex>
#include <setjmp.h>
#include <signal.h>
#include <sys/mman.h>
#include <ucontext.h>
#include <unistd.h>
#include <utility>

static_assert(offsetof(nestvm::nativevm::A64ThreadContext, direct_call_lr) == 872);
static_assert(offsetof(nestvm::nativevm::A64ThreadContext, direct_call_sp) == 880);
static_assert(offsetof(nestvm::nativevm::A64ThreadContext, direct_control_changed) == 888);

#if defined(__ANDROID__)
#include <android/log.h>
#include <sys/system_properties.h>
#endif

#include "nativevm/native_types.h"
#include "nativevm/native_runtime.h"


namespace nestvm::nativevm {
namespace {
alignas(64) uint8_t g_native_direct_bloom[kNativeDirectBloomSize] = {};
}  // namespace

uint8_t* NativeDirectBloomTable() { return g_native_direct_bloom; }

void NoteNativeDirectEntry(uint64_t pc) {
  const uint64_t m1 = pc ^ (pc >> 13);
  const uint32_t i1 = static_cast<uint32_t>((m1 >> 2) & 0x1FFFFu);
  const uint64_t m2 = (pc >> 7) ^ (pc >> 25);
  const uint32_t i2 = static_cast<uint32_t>(m2 & 0x1FFFFu);
  __atomic_store_n(&g_native_direct_bloom[i1], static_cast<uint8_t>(1),
                   __ATOMIC_RELEASE);
  __atomic_store_n(&g_native_direct_bloom[i2], static_cast<uint8_t>(1),
                   __ATOMIC_RELEASE);
}
}  // namespace nestvm::nativevm

#if defined(__aarch64__)
extern "C" void NestVmDirectGuestCall(nestvm::nativevm::A64ThreadContext* ctx, uint64_t target);
extern "C" void NestVmDirectCompatBridge();
extern "C" void NestVmDirectGuestCallBridge();
extern "C" int NestVmDirectCompatDispatch(
    nestvm::nativevm::A64ThreadContext* ctx, uint64_t token);
extern "C" int NestVmDirectGuestCallDispatch(
    nestvm::nativevm::A64ThreadContext* ctx, uint64_t target);
#if defined(__APPLE__)
#define NESTVM_DIRECT_GUEST_CALL_SYMBOL "_NestVmDirectGuestCall"
#define NESTVM_DIRECT_COMPAT_BRIDGE_SYMBOL "_NestVmDirectCompatBridge"
#else
#define NESTVM_DIRECT_GUEST_CALL_SYMBOL "NestVmDirectGuestCall"
#define NESTVM_DIRECT_COMPAT_BRIDGE_SYMBOL "NestVmDirectCompatBridge"
#endif
#if defined(__APPLE__)
#define NESTVM_DIRECT_CALL_RETURN_SYMBOL "_NestVmDirectGuestCallReturn"
#else
#define NESTVM_DIRECT_CALL_RETURN_SYMBOL "NestVmDirectGuestCallReturn"
#endif
#if defined(__APPLE__)
#define NESTVM_DIRECT_GUEST_CALL_BRIDGE_SYMBOL "_NestVmDirectGuestCallBridge"
#else
#define NESTVM_DIRECT_GUEST_CALL_BRIDGE_SYMBOL "NestVmDirectGuestCallBridge"
#endif
__asm__(
    ".text\n"
    ".p2align 2\n"
    ".global " NESTVM_DIRECT_GUEST_CALL_SYMBOL "\n"
    NESTVM_DIRECT_GUEST_CALL_SYMBOL ":\n"
    "  stp x29, x30, [sp, #-16]!\n"
    "  mov x29, sp\n"
    "  sub sp, sp, #256\n"
    "  stp x19, x20, [sp, #0]\n"
    "  stp x21, x22, [sp, #16]\n"
    "  stp x23, x24, [sp, #32]\n"
    "  stp x25, x26, [sp, #48]\n"
    "  stp x27, x28, [sp, #64]\n"
    "  stp q8, q9, [sp, #80]\n"
    "  stp q10, q11, [sp, #112]\n"
    "  stp q12, q13, [sp, #144]\n"
    "  stp q14, q15, [sp, #176]\n"
    "  mrs x9, fpcr\n"
    "  str w9, [sp, #208]\n"
    "  mrs x10, fpsr\n"
    "  str w10, [sp, #212]\n"
    "  str x18, [sp, #216]\n"
    "  mov x19, x0\n"
    "  mov x20, x1\n"
    "  mrs x21, tpidr_el0\n"
    "  ldr x9, [x19, #280]\n"
    "  ldr x10, [x9, #-32]\n"
    "  ldr x11, [x9, #-40]\n"
    "  ldr x12, [x9, #-48]\n"
    "  str x10, [sp, #224]\n"
    "  str x11, [sp, #232]\n"
    "  str x12, [sp, #240]\n"
    "  str x20, [sp, #248]\n"
    "  mov x13, sp\n"
    "  str x21, [x9, #-32]\n"
    "  str x19, [x9, #-40]\n"
    "  str x13, [x9, #-48]\n"
    "  msr tpidr_el0, x9\n"
    "  ldr w9, [x19, #268]\n"
    "  msr fpcr, x9\n"
    "  ldr w9, [x19, #272]\n"
    "  msr fpsr, x9\n"
    "  ldr w9, [x19, #264]\n"
    "  lsl w9, w9, #28\n"
    "  msr nzcv, x9\n"
    "  ldp q0, q1, [x19, #304]\n"
    "  ldp q2, q3, [x19, #336]\n"
    "  ldp q4, q5, [x19, #368]\n"
    "  ldp q6, q7, [x19, #400]\n"
    "  ldp q8, q9, [x19, #432]\n"
    "  ldp q10, q11, [x19, #464]\n"
    "  ldp q12, q13, [x19, #496]\n"
    "  ldp q14, q15, [x19, #528]\n"
    "  ldp q16, q17, [x19, #560]\n"
    "  ldp q18, q19, [x19, #592]\n"
    "  ldp q20, q21, [x19, #624]\n"
    "  ldp q22, q23, [x19, #656]\n"
    "  ldp q24, q25, [x19, #688]\n"
    "  ldp q26, q27, [x19, #720]\n"
    "  ldp q28, q29, [x19, #752]\n"
    "  ldp q30, q31, [x19, #784]\n"
    "  ldp x0, x1, [x19, #0]\n"
    "  ldp x2, x3, [x19, #16]\n"
    "  ldp x4, x5, [x19, #32]\n"
    "  ldp x6, x7, [x19, #48]\n"
    "  ldr x8, [x19, #64]\n"
    "  ldr x9, [x19, #248]\n"
    "  mov sp, x9\n"
    "  ldp x9, x10, [x19, #72]\n"
    "  ldp x11, x12, [x19, #88]\n"
    "  ldp x13, x14, [x19, #104]\n"
    "  ldp x15, x16, [x19, #120]\n"
    "  ldr x17, [x19, #136]\n"
    "  ldr x18, [x19, #144]\n"
    "  mov x30, x19\n"
    "  ldp x19, x20, [x30, #152]\n"
    "  ldp x21, x22, [x30, #168]\n"
    "  ldp x23, x24, [x30, #184]\n"
    "  ldp x25, x26, [x30, #200]\n"
    "  ldp x27, x28, [x30, #216]\n"
    "  ldr x29, [x30, #232]\n"
    "  mrs x30, tpidr_el0\n"
    "  ldr x30, [x30, #-48]\n"
    "  ldr x30, [x30, #248]\n"
    "  blr x30\n"
    "  .global " NESTVM_DIRECT_CALL_RETURN_SYMBOL "\n"
    NESTVM_DIRECT_CALL_RETURN_SYMBOL ":\n"
    "  mrs x30, tpidr_el0\n"
    "  ldr x30, [x30, #-40]\n"
    "  stp x0, x1, [x30, #0]\n"
    "  stp x2, x3, [x30, #16]\n"
    "  stp x4, x5, [x30, #32]\n"
    "  stp x6, x7, [x30, #48]\n"
    "  str x8, [x30, #64]\n"
    "  stp x9, x10, [x30, #72]\n"
    "  stp x11, x12, [x30, #88]\n"
    "  stp x13, x14, [x30, #104]\n"
    "  stp x15, x16, [x30, #120]\n"
    "  str x17, [x30, #136]\n"
    "  str x18, [x30, #144]\n"
    "  stp x19, x20, [x30, #152]\n"
    "  stp x21, x22, [x30, #168]\n"
    "  stp x23, x24, [x30, #184]\n"
    "  stp x25, x26, [x30, #200]\n"
    "  stp x27, x28, [x30, #216]\n"
    "  str x29, [x30, #232]\n"
    "  mov x9, sp\n"
    "  str x9, [x30, #248]\n"
    "  mrs x9, fpcr\n"
    "  str w9, [x30, #268]\n"
    "  mrs x9, fpsr\n"
    "  str w9, [x30, #272]\n"
    "  mrs x9, nzcv\n"
    "  lsr w9, w9, #28\n"
    "  str w9, [x30, #264]\n"
    "  add x9, x30, #304\n"
    "  stp q0, q1, [x9, #0]\n"
    "  stp q2, q3, [x9, #32]\n"
    "  stp q4, q5, [x9, #64]\n"
    "  stp q6, q7, [x9, #96]\n"
    "  stp q8, q9, [x9, #128]\n"
    "  stp q10, q11, [x9, #160]\n"
    "  stp q12, q13, [x9, #192]\n"
    "  stp q14, q15, [x9, #224]\n"
    "  stp q16, q17, [x9, #256]\n"
    "  stp q18, q19, [x9, #288]\n"
    "  stp q20, q21, [x9, #320]\n"
    "  stp q22, q23, [x9, #352]\n"
    "  stp q24, q25, [x9, #384]\n"
    "  stp q26, q27, [x9, #416]\n"
    "  stp q28, q29, [x9, #448]\n"
    "  stp q30, q31, [x9, #480]\n"
    "  mrs x9, tpidr_el0\n"
    "  ldr x10, [x9, #-48]\n"
    "  ldr x13, [x9, #-32]\n"
    "  ldr x11, [x10, #232]\n"
    "  ldr x12, [x10, #240]\n"
    "  str x11, [x9, #-40]\n"
    "  str x12, [x9, #-48]\n"
    "  ldr x12, [x10, #224]\n"
    "  str x12, [x9, #-32]\n"
    "  ldp q8, q9, [x10, #80]\n"
    "  ldp q10, q11, [x10, #112]\n"
    "  ldp q12, q13, [x10, #144]\n"
    "  ldp q14, q15, [x10, #176]\n"
    "  ldr w9, [x10, #208]\n"
    "  msr fpcr, x9\n"
    "  ldr w9, [x10, #212]\n"
    "  msr fpsr, x9\n"
    "  ldr x18, [x10, #216]\n"
    "  ldp x19, x20, [x10, #0]\n"
    "  ldp x21, x22, [x10, #16]\n"
    "  ldp x23, x24, [x10, #32]\n"
    "  ldp x25, x26, [x10, #48]\n"
    "  ldp x27, x28, [x10, #64]\n"
    "  msr tpidr_el0, x13\n"
    "  ldr x9, [x10, #256]\n"
    "  ldr x11, [x10, #264]\n"
    "  add sp, x10, #272\n"
    "  mov x29, x9\n"
    "  mov x30, x11\n"
    "  ret\n"
);
#undef NESTVM_DIRECT_GUEST_CALL_SYMBOL
// 直执行 guest 代码通过 compat PLT 调用外部符号时的宿主桥接。
// guest TLS 保留槽：[-40]=A64ThreadContext*, [-32]=宿主 TPIDR_EL0,
// [-48]=trampoline 的宿主栈指针。桥接先把 guest 参数/向量寄存器写入 context，
// 随后立刻切换到宿主栈上保存 callee-saved 状态并运行宿主 C++ 分发；绝不能
// 在 guest 栈上运行宿主 C++（handler 可能 CallNested 重入 guest 回调，会覆盖
// 宿主栈帧和 canary）。返回前恢复 guest 栈、寄存器、FP 状态与 TPIDR_EL0。
__asm__(
    ".text\n"
    ".p2align 2\n"
    ".global " NESTVM_DIRECT_COMPAT_BRIDGE_SYMBOL "\n"
    NESTVM_DIRECT_COMPAT_BRIDGE_SYMBOL ":\n"
    "  mov x14, sp\n"
    "  mrs x9, tpidr_el0\n"
    "  ldr x10, [x9, #-40]\n"
    "  ldr x11, [x9, #-32]\n"
    "  ldr x12, [x9, #-48]\n"
    "  str x30, [x10, #872]\n"
    "  str x14, [x10, #880]\n"
    "  str xzr, [x10, #888]\n"
    "  stp x19, x20, [x10, #152]\n"
    "  stp x21, x22, [x10, #168]\n"
    "  stp x23, x24, [x10, #184]\n"
    "  stp x25, x26, [x10, #200]\n"
    "  stp x27, x28, [x10, #216]\n"
    "  stp x29, x30, [x10, #232]\n"
    "  stp x0, x1, [x10, #0]\n"
    "  stp x2, x3, [x10, #16]\n"
    "  stp x4, x5, [x10, #32]\n"
    "  stp x6, x7, [x10, #48]\n"
    "  str x8, [x10, #64]\n"
    "  str x18, [x10, #144]\n"
    "  add x15, x10, #304\n"
    "  stp q0, q1, [x15, #0]\n"
    "  stp q2, q3, [x15, #32]\n"
    "  stp q4, q5, [x15, #64]\n"
    "  stp q6, q7, [x15, #96]\n"
    // q8-q15（低 64 位）在 AAPCS64 中是 callee-saved；宿主 C++ 分发或
    // setjmp/longjmp 处理器保存/恢复上下文时需要看到 guest 当前真实值。
    "  stp q8, q9, [x15, #128]\n"
    "  stp q10, q11, [x15, #160]\n"
    "  stp q12, q13, [x15, #192]\n"
    "  stp q14, q15, [x15, #224]\n"
    "  ldr x13, [x10, #248]\n"
    "  mov sp, x12\n"
    "  sub sp, sp, #192\n"
    "  stp x19, x20, [sp, #0]\n"
    "  stp x21, x22, [sp, #16]\n"
    "  stp x23, x24, [sp, #32]\n"
    "  stp x25, x26, [sp, #48]\n"
    "  stp x27, x28, [sp, #64]\n"
    "  stp x29, x30, [sp, #80]\n"
    "  str x9, [sp, #96]\n"
    "  str x10, [sp, #104]\n"
    "  str x11, [sp, #112]\n"
    "  str x13, [sp, #120]\n"
    "  str x14, [sp, #128]\n"
    "  str x16, [sp, #136]\n"
    "  mrs x15, fpcr\n"
    "  mrs x0, fpsr\n"
    "  stp x15, x0, [sp, #144]\n"
    "  str x14, [x10, #248]\n"
    "  msr tpidr_el0, x11\n"
    "  msr fpcr, xzr\n"
    "  msr fpsr, xzr\n"
    "  mov x0, x10\n"
    "  mov x1, x16\n"
    "  bl NestVmDirectCompatDispatch\n"
    "  cmp w0, #1\n"
    "  b.eq 2f\n"
    "  ldr x10, [sp, #104]\n"
    "  ldr x15, [x10, #888]\n"
    "  cbnz x15, 4f\n"
    "  ldr x9, [sp, #96]\n"
    "  msr tpidr_el0, x9\n"
    "  ldp x15, x0, [sp, #144]\n"
    "  msr fpcr, x15\n"
    "  msr fpsr, x0\n"
    "  ldr x15, [sp, #120]\n"
    "  str x15, [x10, #248]\n"
    "  ldp x0, x1, [x10, #0]\n"
    "  ldp x2, x3, [x10, #16]\n"
    "  ldp x4, x5, [x10, #32]\n"
    "  ldp x6, x7, [x10, #48]\n"
    "  ldr x8, [x10, #64]\n"
    "  ldr x18, [x10, #144]\n"
    "  add x15, x10, #304\n"
    "  ldp q0, q1, [x15, #0]\n"
    "  ldp q2, q3, [x15, #32]\n"
    "  ldp q4, q5, [x15, #64]\n"
    "  ldp q6, q7, [x15, #96]\n"
    "  ldp x29, x30, [sp, #80]\n"
    "  ldp x27, x28, [sp, #64]\n"
    "  ldp x25, x26, [sp, #48]\n"
    "  ldp x23, x24, [sp, #32]\n"
    "  ldp x21, x22, [sp, #16]\n"
    "  ldp x19, x20, [sp, #0]\n"
    "  ldr x9, [sp, #128]\n"
    "  mov sp, x9\n"
    "  ret\n"
    // 4: 外部兼容实现修改了 guest 控制流（longjmp 等）：按 context 中恢复的
    // 完整 callee-saved/x0-x7/q0-q15/SP/PC 直接跳转，而非 ret 回旧调用点。
    "4:\n"
    "  ldr x9, [sp, #96]\n"
    "  msr tpidr_el0, x9\n"
    "  ldp x15, x0, [sp, #144]\n"
    "  msr fpcr, x15\n"
    "  msr fpsr, x0\n"
    "  add x15, x10, #304\n"
    "  ldp q0, q1, [x15, #0]\n"
    "  ldp q2, q3, [x15, #32]\n"
    "  ldp q4, q5, [x15, #64]\n"
    "  ldp q6, q7, [x15, #96]\n"
    "  ldp q8, q9, [x15, #128]\n"
    "  ldp q10, q11, [x15, #160]\n"
    "  ldp q12, q13, [x15, #192]\n"
    "  ldp q14, q15, [x15, #224]\n"
    "  ldp x0, x1, [x10, #0]\n"
    "  ldp x2, x3, [x10, #16]\n"
    "  ldp x4, x5, [x10, #32]\n"
    "  ldp x6, x7, [x10, #48]\n"
    "  ldr x8, [x10, #64]\n"
    "  ldp x19, x20, [x10, #152]\n"
    "  ldp x21, x22, [x10, #168]\n"
    "  ldp x23, x24, [x10, #184]\n"
    "  ldp x25, x26, [x10, #200]\n"
    "  ldp x27, x28, [x10, #216]\n"
    "  ldp x29, x30, [x10, #232]\n"
    "  ldr x15, [x10, #248]\n"
    "  mov sp, x15\n"
    "  ldr x16, [x10, #256]\n"
    "  ldr x18, [x10, #144]\n"
    "  br x16\n"
    "2:\n"
    // abort()/exit()/pthread_exit() 在直执行 compat 路径上不能返回 guest：
    // 恢复 guest TPIDR 后直接跳到外层直执行 trampoline 的返回点，由 C++
    // 分派循环看到 termination_requested_ 正常退出线程，避免 abort 的
    // noreturn 冷路径 fallthrough 到下一个函数形成 LR==entry 死循环。
    "  ldr x9, [sp, #96]\n"
    "  msr tpidr_el0, x9\n"
    "  b " NESTVM_DIRECT_CALL_RETURN_SYMBOL "\n"
);
__asm__(
    ".text\n"
    ".p2align 2\n"
    ".global " NESTVM_DIRECT_GUEST_CALL_BRIDGE_SYMBOL "\n"
    NESTVM_DIRECT_GUEST_CALL_BRIDGE_SYMBOL ":\n"
    "  mov x14, sp\n"
    "  mrs x9, tpidr_el0\n"
    "  ldr x10, [x9, #-40]\n"
    "  ldr x11, [x9, #-32]\n"
    "  ldr x12, [x9, #-48]\n"
    "  str x30, [x10, #872]\n"
    "  str x14, [x10, #880]\n"
    "  stp x0, x1, [x10, #0]\n"
    "  stp x2, x3, [x10, #16]\n"
    "  stp x4, x5, [x10, #32]\n"
    "  stp x6, x7, [x10, #48]\n"
    "  str x8, [x10, #64]\n"
    "  str x18, [x10, #144]\n"
    "  stp x19, x20, [x10, #152]\n"
    "  stp x21, x22, [x10, #168]\n"
    "  stp x23, x24, [x10, #184]\n"
    "  stp x25, x26, [x10, #200]\n"
    "  stp x27, x28, [x10, #216]\n"
    "  stp x29, x30, [x10, #232]\n"
    "  add x15, x10, #304\n"
    "  stp q0, q1, [x15, #0]\n"
    "  stp q2, q3, [x15, #32]\n"
    "  stp q4, q5, [x15, #64]\n"
    "  stp q6, q7, [x15, #96]\n"
    "  stp q8, q9, [x15, #128]\n"
    "  stp q10, q11, [x15, #160]\n"
    "  stp q12, q13, [x15, #192]\n"
    "  stp q14, q15, [x15, #224]\n"
    "  ldr x13, [x10, #248]\n"
    "  mov sp, x12\n"
    "  sub sp, sp, #192\n"
    "  stp x19, x20, [sp, #0]\n"
    "  stp x21, x22, [sp, #16]\n"
    "  stp x23, x24, [sp, #32]\n"
    "  stp x25, x26, [sp, #48]\n"
    "  stp x27, x28, [sp, #64]\n"
    "  stp x29, x30, [sp, #80]\n"
    "  str x9, [sp, #96]\n"
    "  str x10, [sp, #104]\n"
    "  str x11, [sp, #112]\n"
    "  str x13, [sp, #120]\n"
    "  str x14, [sp, #128]\n"
    "  str x16, [sp, #136]\n"
    "  mrs x15, fpcr\n"
    "  mrs x0, fpsr\n"
    "  stp x15, x0, [sp, #144]\n"
    "  str x14, [x10, #248]\n"
    "  msr tpidr_el0, x11\n"
    "  msr fpcr, xzr\n"
    "  msr fpsr, xzr\n"
    "  mov x0, x10\n"
    "  mov x1, x16\n"
    "  bl NestVmDirectGuestCallDispatch\n"
    "  cmp w0, #1\n"
    "  b.eq 3f\n"
    "  ldr x10, [sp, #104]\n"
    "  ldr x9, [sp, #96]\n"
    "  msr tpidr_el0, x9\n"
    "  ldp x15, x0, [sp, #144]\n"
    "  msr fpcr, x15\n"
    "  msr fpsr, x0\n"
    "  ldr x15, [sp, #120]\n"
    "  str x15, [x10, #248]\n"
    "  ldp x0, x1, [x10, #0]\n"
    "  ldp x2, x3, [x10, #16]\n"
    "  ldp x4, x5, [x10, #32]\n"
    "  ldp x6, x7, [x10, #48]\n"
    "  ldr x8, [x10, #64]\n"
    "  ldr x18, [x10, #144]\n"
    "  add x15, x10, #304\n"
    "  ldp q0, q1, [x15, #0]\n"
    "  ldp q2, q3, [x15, #32]\n"
    "  ldp q4, q5, [x15, #64]\n"
    "  ldp q6, q7, [x15, #96]\n"
    "  ldp x29, x30, [sp, #80]\n"
    "  ldp x27, x28, [sp, #64]\n"
    "  ldp x25, x26, [sp, #48]\n"
    "  ldp x23, x24, [sp, #32]\n"
    "  ldp x21, x22, [sp, #16]\n"
    "  ldp x19, x20, [sp, #0]\n"
    "  ldr x9, [sp, #128]\n"
    "  mov sp, x9\n"
    "  ret\n"
    "3:\n"
    "  ldr x9, [sp, #96]\n"
    "  msr tpidr_el0, x9\n"
    "  b " NESTVM_DIRECT_CALL_RETURN_SYMBOL "\n"
);
#undef NESTVM_DIRECT_GUEST_CALL_BRIDGE_SYMBOL
#undef NESTVM_DIRECT_COMPAT_BRIDGE_SYMBOL
#undef NESTVM_DIRECT_CALL_RETURN_SYMBOL
#else
extern "C" void NestVmDirectCompatBridge() {}
#endif

namespace nestvm::nativevm {
using namespace a64_internal;
namespace {
std::atomic<uint64_t> g_direct_guest_calls{0};
}

uint64_t A64DirectGuestCallCount() {
  return g_direct_guest_calls.load(std::memory_order_relaxed);
}

#if defined(__aarch64__)
extern "C" int NestVmDirectCompatDispatch(A64ThreadContext* ctx,
                                           uint64_t token) {
  if (ctx == nullptr || ctx->direct_cpu == nullptr) return -1;
  auto* cpu = static_cast<A64Cpu*>(ctx->direct_cpu);
  if (cpu->PollDirectCancellation()) return 1;
  std::string error;
  if (cpu->DispatchDirectExternal(token, &error)) {
    return cpu->IsTerminationRequested() ? 1 : 0;
  }
#if defined(__ANDROID__)
  __android_log_print(ANDROID_LOG_ERROR, "NestVmDirect",
                      "direct compat external failed token=0x%llx err=%s",
                      static_cast<unsigned long long>(token), error.c_str());
#endif
  return -1;
}
extern "C" int NestVmDirectGuestCallDispatch(A64ThreadContext* ctx,
                                             uint64_t target) {
  if (ctx == nullptr || ctx->direct_cpu == nullptr) return -1;
  auto* cpu = static_cast<A64Cpu*>(ctx->direct_cpu);
  if (cpu->PollDirectCancellation()) return 1;
  uint64_t out_x[2] = {0, 0};
  uint8_t out_v0[16] = {};
  A64CallResult result;
  const bool ok = cpu->CallNestedFromContext(
      target, ctx->direct_call_sp, out_x, out_v0, &result);
  if (cpu->IsTerminationRequested()) return 1;
  if (!ok) {
#if defined(__ANDROID__)
    __android_log_print(ANDROID_LOG_ERROR, "NestVmDirect",
                        "direct guest call failed target=0x%llx err=%s",
                        static_cast<unsigned long long>(target),
                        result.error.c_str());
#endif
    return -1;
  }
  ctx->x[0] = out_x[0];
  ctx->x[1] = out_x[1];
  std::memcpy(ctx->vector[0], out_v0, 16);
  return 0;
}
#endif
extern "C" void NestVmBlockRingDump();
uint64_t g_debug_watch_lo = 0;
uint64_t g_debug_watch_hi = 0;
thread_local uint64_t g_nestvm_watch_pc = 0;
std::atomic<uint64_t> g_nestvm_stack_watch_lo{0};
std::atomic<uint64_t> g_nestvm_stack_watch_hi{0};
std::atomic<uint32_t> g_nestvm_stack_watch_logs{0};
#if defined(__ANDROID__)
static void WatchStoreEvent(const char* kind, uint64_t pc, uint64_t addr,
                            uint64_t value, size_t size) {
  if (g_debug_watch_lo == 0 || addr < g_debug_watch_lo ||
      addr >= g_debug_watch_hi) {
    return;
  }
  __android_log_print(ANDROID_LOG_INFO, "NestVmGotWrite",
                      "%s pc=0x%llx addr=0x%llx val=0x%llx size=%zu", kind,
                      (unsigned long long)pc, (unsigned long long)addr,
                      (unsigned long long)value, size);
}
#endif
namespace { std::atomic<uint64_t> g_diag_throw_pc{0}; }
void SetDiagThrowPc(uint64_t pc) { g_diag_throw_pc.store(pc, std::memory_order_relaxed); }

namespace {
bool CpuTraceEnabled() {
#if defined(__ANDROID__)
  static const bool enabled = [] {
    char value[PROP_VALUE_MAX] = {};
    return __system_property_get("debug.nestvm.cputrace", value) > 0 &&
           value[0] == '1';
  }();
  return enabled;
#else
  return false;
#endif
}
}  // namespace

namespace {
constexpr size_t kStepRingSlots = 2048;
thread_local uint64_t g_step_ring_pc[kStepRingSlots];
thread_local uint64_t g_step_ring_x29[kStepRingSlots];
thread_local uint64_t g_step_ring_x30[kStepRingSlots];
thread_local uint64_t g_step_ring_sp[kStepRingSlots];
thread_local uint32_t g_step_ring_seq = 0;
thread_local uint32_t g_step_ring_word[kStepRingSlots];
thread_local uint8_t g_step_ring_inj[kStepRingSlots];
void RecordStepInsn(uint32_t word, bool injected) {
  const uint32_t slot = (g_step_ring_seq - 1) & (kStepRingSlots - 1);
  g_step_ring_word[slot] = word;
  g_step_ring_inj[slot] = injected ? 1 : 0;
}
void RecordStepRing(const A64ThreadContext& ctx) {
  const uint32_t slot = g_step_ring_seq & (kStepRingSlots - 1);
  g_step_ring_pc[slot] = ctx.pc;
  g_step_ring_x29[slot] = ctx.x[29];
  g_step_ring_x30[slot] = ctx.x[30];
  g_step_ring_sp[slot] = ctx.sp;
  ++g_step_ring_seq;
}
void DumpStepRing() {
  const uint32_t total = g_step_ring_seq;
  const size_t avail = total < kStepRingSlots ? total : kStepRingSlots;
  const size_t show = avail < 1024 ? avail : 1024;
  const uint32_t start = total - static_cast<uint32_t>(show);
  char buf[64];
  for (size_t i = 0; i < show; i += 4) {
    std::string line = "stepring:";
    for (size_t j = 0; j < 4 && i + j < show; ++j) {
      const uint32_t idx = (start + static_cast<uint32_t>(i + j)) &
                           (kStepRingSlots - 1);
      std::snprintf(buf, sizeof(buf), " %llx,%llx,%llx,%llx",
                    static_cast<unsigned long long>(g_step_ring_pc[idx]),
                    static_cast<unsigned long long>(g_step_ring_x29[idx]),
                    static_cast<unsigned long long>(g_step_ring_x30[idx]),
                    static_cast<unsigned long long>(g_step_ring_sp[idx]));
      line += buf;
    }
    __android_log_print(ANDROID_LOG_INFO, "NestVmFaultDiag", "%s",
                        line.c_str());
  }
}
}  // namespace

void NestVmDumpStepRingForDiag() { DumpStepRing(); }

void NestVmDumpStepInsnForDiag() {
#if defined(__ANDROID__)
  const uint32_t total = g_step_ring_seq;
  const size_t avail = total < kStepRingSlots ? total : kStepRingSlots;
  const size_t show = avail < 128 ? avail : 128;
  const uint32_t start = total - static_cast<uint32_t>(show);
  std::string line = "stepinsn:";
  size_t in_line = 0;
  for (size_t i = 0; i < show; ++i) {
    const uint32_t idx =
        (start + static_cast<uint32_t>(i)) & (kStepRingSlots - 1);
    char buf[40];
    std::snprintf(buf, sizeof(buf), " %llx:%08x:%c",
                  static_cast<unsigned long long>(g_step_ring_pc[idx]),
                  g_step_ring_word[idx], g_step_ring_inj[idx] ? 'I' : 'M');
    line += buf;
    if (++in_line == 6) {
      __android_log_print(ANDROID_LOG_INFO, "NestVmFaultDiag", "%s",
                          line.c_str());
      line = "stepinsn:";
      in_line = 0;
    }
  }
  if (in_line != 0) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmFaultDiag", "%s",
                        line.c_str());
  }
#endif
}


void NestVmDumpStepRingCodeForDiag(GuestAddressSpace* space) {
#if defined(__ANDROID__)
  if (space == nullptr) return;
  const uint32_t total = g_step_ring_seq;
  const size_t avail = total < kStepRingSlots ? total : kStepRingSlots;
  const size_t show = avail < 64 ? avail : 64;
  const uint32_t start = total - static_cast<uint32_t>(show);
  std::string line = "stepcode:";
  size_t in_line = 0;
  for (size_t i = 0; i < show; ++i) {
    const uint32_t idx =
        (start + static_cast<uint32_t>(i)) & (kStepRingSlots - 1);
    const uint64_t pc = g_step_ring_pc[idx];
    uint32_t word = 0;
    char buf[48];
    std::snprintf(buf, sizeof(buf), " %llx:%08x",
                  static_cast<unsigned long long>(pc), word);
    if (space->ReadU32(pc, &word)) {
      std::snprintf(buf, sizeof(buf), " %llx:%08x",
                    static_cast<unsigned long long>(pc), word);
    } else {
      std::snprintf(buf, sizeof(buf), " %llx:????",
                    static_cast<unsigned long long>(pc));
    }
    line += buf;
    if (++in_line == 8) {
      __android_log_print(ANDROID_LOG_INFO, "NestVmFaultDiag", "%s",
                          line.c_str());
      line = "stepcode:";
      in_line = 0;
    }
  }
  if (in_line != 0) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmFaultDiag", "%s",
                        line.c_str());
  }
#else
  (void)space;
#endif
}

A64Cpu::BlockRunResult A64Cpu::ExecuteDecodedBlock(size_t* executed,
                                                   std::string* error) {
  if (executed == nullptr) return BlockRunResult::kNotApplicable;
  *executed = 0;
  if (!A64BlockCacheEnabled()) return BlockRunResult::kNotApplicable;
  const uint64_t start = context_.pc;
  const uint64_t code_epoch = address_space_.CodeEpochFor(start);
  const uint32_t touch_seq =
      static_cast<uint32_t>(address_space_.CodeTouchSeq());
  if (decoded_block_cache_ == nullptr) {
    decoded_block_cache_ = static_cast<DecodedBlockCacheSlot*>(
        std::calloc(kDecodedBlockLimit, sizeof(DecodedBlockCacheSlot)));
    if (decoded_block_cache_ == nullptr) {
      return BlockRunResult::kNotApplicable;
    }
  }
  const uint64_t hash = (start >> 2) * 0x9E3779B97F4A7C15ull;
  DecodedBlockCacheSlot& slot =
      decoded_block_cache_[(hash >> 58) & (kDecodedBlockLimit - 1)];
  bool slot_valid = slot.block.count != 0 && slot.pc == start &&
                    slot.block.code_epoch == code_epoch;
  if (slot_valid && slot.block.touch_seq != touch_seq) {
    if (address_space_.CodeEpochFor(start) != slot.block.code_epoch) {
      slot_valid = false;
    } else {
      slot.block.touch_seq = touch_seq;
    }
  }
  if (!slot_valid) {
    DecodedBlock block;
    block.code_epoch = code_epoch;
    block.touch_seq = touch_seq;
    uint64_t pc = start;
    for (size_t count = 0; count < DecodedBlock::kMaxInstructions; ++count) {
      if (count != 0 && (pc & 0xFFFu) == 0) break;
      uint32_t instruction = 0;
      if (!address_space_.ReadU32(pc, &instruction)) break;
      block.instructions[block.count++] = instruction;
      pc += 4;
    }
    if (block.count == 0) {
      slot.pc = 0;
      slot.block.count = 0;
      return BlockRunResult::kNotApplicable;
    }
    slot.pc = start;
    slot.block = block;
  }
  DecodedBlock& block = slot.block;
  size_t instruction_index = 0;
  for (size_t insn_index = 0; insn_index < block.count; ++insn_index) {
    const uint32_t instruction = block.instructions[insn_index];
    const uint64_t expected_pc = context_.pc;
    injected_instruction_ = instruction;
    injected_instruction_active_ = true;
    // 第一条指令照常做 boundary/cancel 检查；同一解码块后续指令不再重复
    // 调用边界回调与取消轮询，降低非 JIT 回退块逐指令的固定开销。
    if (!Step(error, instruction_index == 0)) {
      injected_instruction_active_ = false;
      return BlockRunResult::kFailed;
    }
    ++instruction_index;
    injected_instruction_active_ = false;
    ++*executed;
    if (context_.pc != expected_pc + 4) break;
    const uint32_t now_seq =
        static_cast<uint32_t>(address_space_.CodeTouchSeq());
    if (now_seq != block.touch_seq) {
      if (address_space_.CodeEpochFor(expected_pc) != block.code_epoch) {
        break;
      }
      block.touch_seq = now_seq;
    }
  }
  A64BlockExecutionStorage().fetch_add(1, std::memory_order_relaxed);
  return *executed == 0 ? BlockRunResult::kNotApplicable
                        : BlockRunResult::kExecuted;
}

bool A64Cpu::Step(std::string* error, bool check_boundary) {
  fault_kind_ = A64FaultKind::kNone;
  fault_address_ = 0;
  RecordStepRing(context_);
  if (check_boundary) {
    if (boundary_check_ &&
        !boundary_check_(boundary_check_ctx_, *this, error)) return false;
    if (PollCancellation()) return true;
  }
  uint32_t instruction = 0;
  const bool injected = injected_instruction_active_;
  if (injected) {
    instruction = injected_instruction_;
    injected_instruction_active_ = false;
  } else {
    if (IsExternalThunkAddress(context_.pc)) {
      return HandleExternal(context_.pc, error);
    }
    if (!address_space_.ReadU32(context_.pc, &instruction)) {
      fault_kind_ = A64FaultKind::kSegv;
      fault_address_ = context_.pc;
      if (error != nullptr) {
        *error = "nativevm: instruction fetch outside guest memory at 0x" +
                 std::to_string(context_.pc);
      }
      return false;
    }
  }
  const uint64_t current_pc = context_.pc;
  RecordStepInsn(instruction, injected);
  g_nestvm_watch_pc = current_pc;
  if (instruction == 0xf81f83a8u) {
    uint32_t watch_next = 0;
    if (address_space_.ReadU32(current_pc + 4, &watch_next) &&
        watch_next == 0x52800a88u) {
      const uint64_t w_x29 = ReadX(29);
      g_nestvm_stack_watch_lo.store(w_x29 - 8, std::memory_order_relaxed);
      g_nestvm_stack_watch_hi.store(w_x29 + 8, std::memory_order_relaxed);
    }
  }
#if defined(__ANDROID__)
  // 临时诊断：监控 SQLite yyParser 头部 yytos（偏移 0）是否被非法的 store
  // 改写。仅在 debug.nestvm.cputrace=1 的纯解释运行中启用。
  {
    static thread_local uint64_t tw_parser_ptr = 0;
    static thread_local int32_t tw_expected = 0;
    static thread_local uint64_t tw_pending_init = 0;
    static thread_local uint64_t tw_seq = 0;
    static thread_local uint64_t tw_prev_pc = 0;
    static thread_local uint32_t tw_prev_insn = 0;
    static thread_local uint64_t tw_prev_regs[8] = {};
    static thread_local uint32_t tw_logs = 0;
    if (CpuTraceEnabled()) {
      if (tw_pending_init != 0) {
        tw_parser_ptr = tw_pending_init;
        tw_expected = -1;
        tw_pending_init = 0;
      }
      if (tw_parser_ptr != 0) {
        uint32_t cur = 0;
        if (address_space_.ReadU32(tw_parser_ptr, &cur)) {
          const int32_t cur_i = static_cast<int32_t>(cur);
          if (cur_i != tw_expected) {
            const uint64_t prev_off = tw_prev_pc & 0xFFFu;
            const bool legit_store =
                (prev_off == 0x8b4u || prev_off == 0x8c0u ||
                 prev_off == 0xc1cu || prev_off == 0xac0u ||
                 prev_off == 0xac8u || prev_off == 0xd44u);
            if (legit_store && cur_i >= -1 && cur_i <= 99) {
              tw_expected = cur_i;
            } else {
              bool freed = false;
              if (boundary_check_ctx_ != nullptr) {
                const auto *rt = static_cast<const NativeRuntime *>(boundary_check_ctx_);
                const uint64_t seq =
                    rt->guest_heap().DebugLatestSeq(tw_parser_ptr - 8);
                if (seq != tw_seq) freed = true;
              }
              if (freed) {
                tw_parser_ptr = 0;
              } else {
                if (tw_logs++ < 24u) {
                  __android_log_print(
                      ANDROID_LOG_INFO, "NestVmParserWatch",
                      "CORRUPT ptr=%llx expected=%d cur=%d prev_pc=%llx "
                      "prev_off=%llx prev_insn=%08x x0=%llx x1=%llx x2=%llx "
                      "x3=%llx x4=%llx x19=%llx sp=%llx lr=%llx",
                      (unsigned long long)tw_parser_ptr,
                      (int)tw_expected, (int)cur_i,
                      (unsigned long long)tw_prev_pc,
                      (unsigned long long)prev_off, tw_prev_insn,
                      (unsigned long long)tw_prev_regs[0],
                      (unsigned long long)tw_prev_regs[1],
                      (unsigned long long)tw_prev_regs[2],
                      (unsigned long long)tw_prev_regs[3],
                      (unsigned long long)tw_prev_regs[4],
                      (unsigned long long)tw_prev_regs[5],
                      (unsigned long long)tw_prev_regs[6],
                      (unsigned long long)tw_prev_regs[7]);
                }
                tw_expected = cur_i;
              }
            }
          }
        } else {
          tw_parser_ptr = 0;
        }
      }
      if (instruction == 0xb9000009u && boundary_check_ctx_ != nullptr) {
        const auto *rt = static_cast<const NativeRuntime *>(boundary_check_ctx_);
        GuestHeapAllocator::BlockInfo bi;
        if (rt->guest_heap().DescribeAllocation(context_.x[0], &bi) &&
            bi.magic == 0x47554850u && bi.class_index == 15u &&
            bi.requested == 3224u &&
            context_.x[0] == bi.block_start + 0x28u) {
          tw_pending_init = context_.x[0];
          tw_seq = rt->guest_heap().DebugLatestSeq(context_.x[0] - 8);
        }
      }
      tw_prev_pc = current_pc;
      tw_prev_insn = instruction;
      tw_prev_regs[0] = context_.x[0];
      tw_prev_regs[1] = context_.x[1];
      tw_prev_regs[2] = context_.x[2];
      tw_prev_regs[3] = context_.x[3];
      tw_prev_regs[4] = context_.x[4];
      tw_prev_regs[5] = context_.x[19];
      tw_prev_regs[6] = context_.sp;
      tw_prev_regs[7] = context_.x[30];
    }
  }
#endif
  if (CpuTraceEnabled()) {
    FaultTraceEntry& entry =
        fault_trace_[fault_trace_count_++ % kFaultTraceSlots];
    entry.pc = current_pc;
    entry.insn = instruction;
    entry.x0 = context_.x[0];
    entry.x1 = context_.x[1];
    entry.x2 = context_.x[2];
    entry.x3 = context_.x[3];
  }
#if defined(__ANDROID__)
  if (current_pc != 0 && current_pc == g_diag_throw_pc.load(std::memory_order_relaxed)) {
    static std::atomic<int> throw_logs{0};
    if (throw_logs.fetch_add(1) < 40) {
      __android_log_print(ANDROID_LOG_INFO, "NestVmThrowHit",
                          "tid=%u host=%d lr=0x%llx x0=0x%llx x2=0x%llx",
                          static_cast<int>(::gettid()),
                          static_cast<unsigned long long>(ReadX(30)),
                          static_cast<unsigned long long>(ReadX(0)),
                          static_cast<unsigned long long>(ReadX(2)));
      uint64_t fp = ReadX(29);
      for (int i = 0; i < 12 && fp != 0; ++i) {
        uint64_t prev = 0, ret = 0;
        if (!ReadGuestMemory(fp, &prev, 8) || !ReadGuestMemory(fp + 8, &ret, 8) ||
            prev == fp) break;
        __android_log_print(ANDROID_LOG_INFO, "NestVmThrowHit",
                            " frame#%d fp=0x%llx ret=0x%llx", i,
                            static_cast<unsigned long long>(fp),
                            static_cast<unsigned long long>(ret));
        fp = prev;
      }
    }
  }
#endif
  static const bool trace = std::getenv("NESTVM_A64_TRACE") != nullptr;
  if (trace) {
    std::fprintf(stderr,
                 "A64 pc=0x%llx sp=0x%llx x0=0x%llx x30=0x%llx "
                 "nzcv=0x%x insn=0x%08x\n",
                 static_cast<unsigned long long>(context_.pc),
                 static_cast<unsigned long long>(context_.sp),
                 static_cast<unsigned long long>(ReadX(0)),
                 static_cast<unsigned long long>(ReadX(30)), context_.nzcv,
                 instruction);
  }

  if ((instruction & 0xFFE0001Fu) == 0xD4000001u) {
    if (!syscall_handler_ || !syscall_handler_(*this, error)) {
      if (error != nullptr && error->empty()) {
        *error = "nativevm: Guest SVC syscall failed";
      }
      return false;
    }
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0xFFE0001Fu) == 0xD4200000u) {
    fault_kind_ = A64FaultKind::kTrap;
    fault_address_ = current_pc;
    if (error != nullptr) {
      *error = "nativevm: Guest BRK at 0x" + std::to_string(current_pc);
    }
    return false;
  }
  if ((instruction & 0xFFFFF01Fu) == 0xD503201Fu) {
    // Guest hints include NOP, barriers, BTI and PAC instructions. PAC is
    // deliberately disabled for the virtual CPU, so signed return addresses
    // remain ordinary Guest pointers and authenticate as successful no-ops.
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0xFFFFF09Fu) == 0xD503309Fu ||
      instruction == 0xD5033F9Fu || instruction == 0xD5033FBFu ||
      instruction == 0xD5033FDFu || instruction == 0xD5033F5Fu ||
      (instruction & 0xFFFFF0FFu) == 0xD503305Fu) {
    // DSB / DMB / ISB / CLREX：解释器虽然逐条执行，但多线程之间仍受宿主
    // CPU 弱内存序影响，必须真的执行对应的宿主屏障；CLREX 还要清掉解释器
    // 自己的独占监视，否则后续 STXR 可能错误成功。
    const bool barriergroup = (instruction & 0xFFFFF09Fu) == 0xD503309Fu;
    const uint32_t op2 = (instruction >> 5) & 0x7u;
    if (!barriergroup || op2 == 0x2u) {
      ClearExclusiveMonitor();
#if defined(__aarch64__)
      asm volatile("clrex" ::: "memory");
#else
      std::atomic_thread_fence(std::memory_order_seq_cst);
#endif
    } else {
#if defined(__aarch64__)
      if (op2 == 0x4u) {
        asm volatile("dsb ish" ::: "memory");
      } else if (op2 == 0x6u) {
        asm volatile("isb" ::: "memory");
      } else {
        asm volatile("dmb ish" ::: "memory");
      }
#else
      std::atomic_thread_fence(std::memory_order_seq_cst);
#endif
    }
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0xFFFFFFE0u) == 0xD50B7420u) {
    // DC ZVA, Xt：Rt 在指令低 5 位，任意 Rt 都要按对齐到 64B 的行清零。
    const uint64_t address =
        ReadZ(static_cast<int>(instruction & 0x1Fu)) & ~uint64_t{63};
    const std::array<uint8_t, 64> zero{};
    if (!address_space_.Write(address, zero.data(), zero.size())) {
      return MemoryFault(address, "DC ZVA", error);
    }
    context_.pc += 4;
    return true;
  }
  if (instruction == 0xD508751Fu || instruction == 0xD508711Fu) {
    std::string ignored;
    address_space_.InvalidateCode(0, UINT64_MAX, &ignored);
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0xFFF00000u) == 0xD5300000u ||
      (instruction & 0xFFF00000u) == 0xD5100000u) {
    const bool read = (instruction & 0x00200000u) != 0;
    const uint16_t system_register = (instruction >> 5) & 0xFFFFu;
    const int rt = static_cast<int>(instruction & 0x1Fu);
    uint64_t value = 0;
    if (read) {
      switch (system_register) {
      case 0xD801:
        value = 0x8444u;
        break;
      case 0xD807:
        // DCZID_EL0: DZP=0, BS=4 (64-byte DC ZVA block).
        value = 0x4u;
        break;
      case 0xC000:
        value = 0x410FD034u;
        break;
      case 0xC005:
        value = 0x80000000u;
        break;
      case 0xC006:
        value = 0;
        break;
      case 0xC020:
        value = 0x000000000000FF11ULL;
        break;
      case 0xC021:
        value = 0;
        break;
      case 0xC030:
        value = 0x0000000000000100ULL;
        break;
      case 0xC031:
      case 0xC032:
      case 0xC038:
      case 0xC039:
      case 0xC03A:
        value = 0;
        break;
      case 0xC080:
        value = 0;
        break;
      case 0xDA10:
        value = static_cast<uint64_t>(context_.nzcv) << 28;
        break;
      case 0xDA11:
        value = context_.daif;
        break;
      case 0xDA20:
        value = context_.fpcr;
        break;
      case 0xDA21:
        value = context_.fpsr;
        break;
      case 0xDE82:
        value = context_.tpidr_el0;
        break;
      case 0xDE83:
        value = context_.tpidrro_el0;
        break;
      case 0xDF00:
        value = 1000000000ULL;
        break;
      case 0xDF01:
      case 0xDF02: {
        timespec now{};
        if (::clock_gettime(CLOCK_MONOTONIC_RAW, &now) != 0) {
          if (error != nullptr) *error = "nativevm: CNTVCT_EL0 read failed";
          return false;
        }
        value = static_cast<uint64_t>(now.tv_sec) * 1000000000ULL +
                static_cast<uint64_t>(now.tv_nsec);
        break;
      }
      case 0xDCE8: {
        timespec now{};
        if (::clock_gettime(CLOCK_MONOTONIC_RAW, &now) != 0) {
          if (error != nullptr) *error = "nativevm: PMCCNTR_EL0 read failed";
          return false;
        }
        value = static_cast<uint64_t>(now.tv_sec) * 1000000000ULL +
                static_cast<uint64_t>(now.tv_nsec);
        break;
      }
      default:
        if (error != nullptr) {
          char text[96];
          std::snprintf(text, sizeof(text),
                        "nativevm: unsupported MRS system register 0x%x",
                        system_register);
          *error = text;
          fault_kind_ = A64FaultKind::kIll;
          fault_address_ = current_pc;
        }
        return false;
      }
      WriteX(rt, value);
    } else {
      value = ReadZ(rt);
      switch (system_register) {
      case 0xDA10:
        context_.nzcv = static_cast<uint32_t>(value >> 28) & 0xFu;
        break;
      case 0xDA11:
        context_.daif = static_cast<uint32_t>(value) & 0x3C0u;
        break;
      case 0xDA20:
        context_.fpcr = static_cast<uint32_t>(value);
        break;
      case 0xDA21:
        context_.fpsr = static_cast<uint32_t>(value) & 0x0800001Fu;
        break;
      case 0xDE82:
        context_.tpidr_el0 = value;
        break;
      default:
        if (error != nullptr) {
          char text[96];
          std::snprintf(text, sizeof(text),
                        "nativevm: unsupported MSR system register 0x%x",
                        system_register);
          *error = text;
          fault_kind_ = A64FaultKind::kIll;
          fault_address_ = current_pc;
        }
        return false;
      }
    }
    context_.pc += 4;
    return true;
  }
  bool fp_handled = false;
  const bool fp_result = ExecuteFloatingPointSimd(
      instruction, current_pc, &fp_handled, error);
  if (!fp_result) return false;
  if (fp_handled) return true;
  bool atomic_handled = false;
  const bool atomic_result =
      ExecuteAtomicMemory(instruction, current_pc, &atomic_handled, error);
  if (!atomic_result) return false;
  if (atomic_handled) return true;
  if ((instruction & 0x3A000000u) == 0x28000000u) {
    const bool vector = (instruction & 0x04000000u) != 0;
    const uint32_t opc = (instruction >> 30) & 0x3u;
    const bool load = (instruction & 0x00400000u) != 0;
    const uint32_t index_mode = (instruction >> 23) & 0x3u;
    // LDP/STP 编码表（V=0）：
    //   opc=00 -> 32-bit (Wt)；opc=10 -> 64-bit (Xt)；
    //   opc=01 且 L=1 -> LDPSW：读 2 个 32-bit 字并符号扩展写入 Xt，
    //   立即数仍按 4 字节缩放（此前误按 8 字节处理，会读错字段并破坏寄存器）。
    unsigned element_size = 0;
    bool sign_extend_word = false;
    if (vector) {
      if (opc == 0) {
        element_size = 4;
      } else if (opc == 1) {
        element_size = 8;
      } else if (opc == 2) {
        element_size = 16;
      }
    } else if (opc == 0) {
      element_size = 4;
    } else if (opc == 2) {
      element_size = 8;
    } else if (opc == 1 && load) {
      element_size = 4;
      sign_extend_word = true;
    }
    if (element_size == 0) {
      return Fault(A64FaultKind::kIll, current_pc,
                   "invalid load/store pair encoding", error);
    }
    int64_t immediate = SignExtend((instruction >> 15) & 0x7Fu, 7);
    immediate *= element_size;
    const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int rt = static_cast<int>(instruction & 0x1Fu);
    const int rt2 = static_cast<int>((instruction >> 10) & 0x1Fu);
    uint64_t base = rn == kRegSp ? ReadSp() : ReadZ(rn);
    const uint64_t address =
        index_mode == 2 || index_mode == 3
            ? static_cast<uint64_t>(static_cast<int64_t>(base) + immediate)
            : base;
    const uint64_t second = address + element_size;
    auto read_element = [&](uint64_t where, int reg) -> bool {
      if (vector) {
        return address_space_.Read(where, context_.vector[reg], element_size);
      }
      uint64_t value = 0;
      if (!address_space_.Read(where, &value, element_size)) return false;
      if (element_size == 4) {
        if (sign_extend_word) {
          WriteX(reg, static_cast<uint64_t>(SignExtend(value, 32)));
        } else {
          WriteW(reg, static_cast<uint32_t>(value));
        }
      } else {
        WriteX(reg, value);
      }
      return true;
    };
    auto write_element = [&](uint64_t where, int reg) -> bool {
      if (vector) {
        return address_space_.Write(where, context_.vector[reg], element_size);
      }
      uint64_t value =
          element_size == 4 ? static_cast<uint32_t>(ReadZ(reg)) : ReadZ(reg);
#if defined(__ANDROID__)
      WatchStoreEvent("pairstore", current_pc, where, value, element_size);
#endif
      return address_space_.Write(where, &value, element_size);
    };
    if (load) {
      if (trace) {
        std::fprintf(
            stderr,
            "PAIR load pc=0x%llx addr=0x%llx rt=%d/%llx rt2=%d/%llx size=%u\n",
            static_cast<unsigned long long>(current_pc),
            static_cast<unsigned long long>(address), rt,
            static_cast<unsigned long long>(ReadZ(rt)), rt2,
            static_cast<unsigned long long>(ReadZ(rt2)), element_size);
      }
      if (!read_element(address, rt)) {
        return MemoryFault(address, "pair load", error);
      }
      if (!read_element(second, rt2)) {
        return MemoryFault(second, "pair load", error);
      }
    } else {
      if (trace) {
        std::fprintf(
            stderr,
            "PAIR store pc=0x%llx addr=0x%llx rt=%d/%llx rt2=%d/%llx size=%u\n",
            static_cast<unsigned long long>(current_pc),
            static_cast<unsigned long long>(address), rt,
            static_cast<unsigned long long>(ReadZ(rt)), rt2,
            static_cast<unsigned long long>(ReadZ(rt2)), element_size);
      }
      if (!write_element(address, rt)) {
        return MemoryFault(address, "pair store", error);
      }
      if (!write_element(second, rt2)) {
        return MemoryFault(second, "pair store", error);
      }
    }
    if (index_mode == 1 || index_mode == 3) {
      const uint64_t writeback =
          static_cast<uint64_t>(static_cast<int64_t>(base) + immediate);
      if (rn == kRegSp) {
        WriteSp(writeback);
      } else {
        WriteX(rn, writeback);
      }
    }
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0x3B000000u) == 0x18000000u) {
    const uint32_t opc = (instruction >> 30) & 0x3u;
    const bool vector = (instruction & 0x04000000u) != 0;
    const int destination = static_cast<int>(instruction & 0x1Fu);
    const int64_t offset = SignExtend((instruction >> 5) & 0x7FFFFu, 19) << 2;
    const uint64_t address =
        static_cast<uint64_t>(static_cast<int64_t>(current_pc) + offset);
    if (!vector && opc == 3) {
      context_.pc += 4;
      return true;
    }
    size_t size = 0;
    if (vector) {
      size = opc == 0 ? 4u : opc == 1 ? 8u : opc == 2 ? 16u : 0u;
    } else {
      size = opc == 0 ? 4u : 8u;
    }
    if (size == 0) {
      if (error != nullptr) *error = "nativevm: invalid literal load";
      return Fault(A64FaultKind::kIll, current_pc, "literal load", error);
    }
    if (vector) {
      if (!address_space_.Read(address, context_.vector[destination], size)) {
        return MemoryFault(address, "literal vector load", error);
      }
    } else {
      uint64_t value = 0;
      if (!address_space_.Read(address, &value, size)) {
        return MemoryFault(address, "literal load", error);
      }
      if (opc == 2) {
        value = static_cast<uint64_t>(SignExtend(value, 32));
        WriteX(destination, value);
      } else {
        WriteZ(destination, value, opc == 1);
      }
    }
    context_.pc += 4;
    return true;
  }
  // bits[29:24] 才是 LDR/STR SIMD&FP immediate 的稳定 opcode 位：
  // 111101=unsigned offset，111100=unscaled/pre/post（bits[11:10]!=10）。
  // 旧掩码 0x3F200000 把 bit21 也纳入匹配，而 bit21 对 unsigned 形式是
  // imm12[11]、对 unscaled 形式是 imm9[8]（负偏移最高位），导致
  // ldr s0,[sp,#0x2114] / ldr b0,[x20,#0xc](负偏移) 等大量合法指令漏进
  // 只认 GPR 的分支，把字节/单精度值写进 x0（历史 x0=0x19 / 0xbf800000）。
  const uint32_t scalar_memory_pattern = instruction & 0x3F000000u;
  const unsigned scalar_memory_size = instruction >> 30;
  const unsigned scalar_memory_opc = (instruction >> 22) & 0x3u;
  const unsigned scalar_memory_index_mode = (instruction >> 10) & 0x3u;
  const bool simd_register_offset =
      scalar_memory_pattern == 0x3C000000u && scalar_memory_index_mode == 2u;
  if ((scalar_memory_pattern == 0x3D000000u ||
       scalar_memory_pattern == 0x3C000000u) &&
      !simd_register_offset) {
    const unsigned opc = scalar_memory_opc;
    const bool quad = scalar_memory_size == 0 && opc >= 2;
    if (!quad && opc > 1) {
      if (error != nullptr)
        *error = "nativevm: unsupported SIMD load/store opc";
      return false;
    }
    const int reg = static_cast<int>(instruction & 0x1Fu);
    const int base_register = static_cast<int>((instruction >> 5) & 0x1Fu);
    const uint64_t base =
        base_register == kRegSp ? ReadSp() : ReadZ(base_register);
    const unsigned access_size = quad ? 16u : (1u << scalar_memory_size);
    // 128-bit (quad) 立即数形式的 imm12 以 16 字节为单位缩放
    // （例：0x3dc00500 = ldr q0, [x8, #0x10]，imm12=1）。
    const unsigned offset_scale = quad ? 16u : access_size;
    const unsigned index_mode = (instruction >> 10) & 0x3u;
    int64_t offset = 0;
    if (scalar_memory_pattern == 0x3D000000u) {
      offset =
          static_cast<int64_t>((instruction >> 10) & 0xFFFu) * offset_scale;
    } else {
      // Unscaled / pre-index / post-index LDUR/STUR-style forms carry a
      // signed 9-bit byte offset (imm9 is not scaled by the access size).
      offset = SignExtend((instruction >> 12) & 0x1FFu, 9);
    }
    const bool writeback = scalar_memory_pattern == 0x3C000000u &&
                           (index_mode == 1 || index_mode == 3);
    const uint64_t address = static_cast<uint64_t>(
        static_cast<int64_t>(base) +
        (scalar_memory_pattern == 0x3D000000u || index_mode != 1 ? offset : 0));
    const bool load = quad ? opc == 3 : opc == 1;
    if (!AccessVector(address, reg, access_size, load, error)) {
      return false;
    }
    if (writeback) {
      const uint64_t updated =
          static_cast<uint64_t>(static_cast<int64_t>(base) + offset);
      if (base_register == kRegSp) {
        WriteSp(updated);
      } else {
        WriteX(base_register, updated);
      }
    }
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0x3B000000u) == 0x39000000u &&
      (instruction & 0x04000000u) == 0) {
    const unsigned size = instruction >> 30;
    const unsigned opc = (instruction >> 22) & 0x3u;
    const ScalarMemoryOperation operation =
        DecodeScalarMemoryOperation(size, opc);
    const uint64_t offset = static_cast<uint64_t>((instruction >> 10) & 0xFFFu)
                            << size;
    const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int rt = static_cast<int>(instruction & 0x1Fu);
    uint64_t address = rn == kRegSp ? ReadSp() : ReadZ(rn);
    address += offset;
    const unsigned bits = 8u << size;
    if (operation.prefetch) {
      context_.pc += 4;
      return true;
    }
    if (operation.load) {
      uint64_t value = 0;
      bool memory_ok = false;
      if (size == 0) {
        uint8_t v = 0;
        memory_ok = address_space_.ReadU8(address, &v);
        if (memory_ok) value = v;
      } else if (size == 1) {
        uint16_t v = 0;
        memory_ok = address_space_.ReadU16(address, &v);
        if (memory_ok) value = v;
      } else if (size == 2) {
        uint32_t v = 0;
        memory_ok = address_space_.ReadU32(address, &v);
        if (memory_ok) value = v;
      } else {
        memory_ok = address_space_.ReadU64(address, &value);
      }
      if (!memory_ok) {
        return MemoryFault(address, "load", error);
      }
      if (operation.sign_extend) {
        value = static_cast<uint64_t>(SignExtend(value, bits));
      }
      WriteZ(rt, value, operation.destination_64);
    } else {
      uint64_t value = ReadZ(rt);
      size_t bytes = 1u << size;
#if defined(__ANDROID__)
      WatchStoreEvent("store", context_.pc, address, value, bytes);
#endif
      if (!address_space_.Write(address, &value, bytes)) {
        return MemoryFault(address, "store", error);
      }
    }
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0x3B200C00u) == 0x38200800u) {
    const bool vector = (instruction & 0x04000000u) != 0;
    const unsigned size = instruction >> 30;
    const unsigned opc = (instruction >> 22) & 0x3u;
    const int rm = static_cast<int>((instruction >> 16) & 0x1Fu);
    const unsigned option = (instruction >> 13) & 0x7u;
    const unsigned shift = (instruction >> 12) & 0x1u;
    const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int rt = static_cast<int>(instruction & 0x1Fu);
    if (vector) {
      const bool quad = size == 0 && opc >= 2;
      if (!quad && opc > 1) {
        if (error != nullptr) {
          *error = "nativevm: unsupported SIMD register-offset load/store";
        }
        return false;
      }
      const unsigned access_size = quad ? 16u : (1u << size);
      // 寄存器偏移的移位由 S 位控制：S=0 不移位，S=1 时 quad 移 4、其余移 size。
      const unsigned shift_amount =
          shift != 0 ? (quad ? 4u : size) : 0u;
      const uint64_t index =
          ExtendRegisterOffset(ReadZ(rm), option, shift_amount);
      const uint64_t address = (rn == kRegSp ? ReadSp() : ReadZ(rn)) + index;
      const bool load = quad ? opc == 3 : opc == 1;
      if (!AccessVector(address, rt, access_size, load, error)) return false;
      context_.pc += 4;
      return true;
    }
    const ScalarMemoryOperation operation =
        DecodeScalarMemoryOperation(size, opc);
    if (operation.prefetch) {
      context_.pc += 4;
      return true;
    }
    const uint64_t index =
        ExtendRegisterOffset(ReadZ(rm), option, shift != 0 ? size : 0);
    const uint64_t address = (rn == kRegSp ? ReadSp() : ReadZ(rn)) + index;
    const unsigned bits = 8u << size;
    if (operation.load) {
      uint64_t value = 0;
      if (!address_space_.Read(address, &value, 1u << size)) {
        return MemoryFault(address, "register-offset load", error);
      }
      if (operation.sign_extend) {
        value = static_cast<uint64_t>(SignExtend(value, bits));
      }
      WriteZ(rt, value, operation.destination_64);
    } else {
      uint64_t value = ReadZ(rt);
#if defined(__ANDROID__)
      WatchStoreEvent("storer", context_.pc, address, value, 1u << size);
#endif
      if (!address_space_.Write(address, &value, 1u << size)) {
        return MemoryFault(address, "register-offset store", error);
      }
    }
    context_.pc += 4;
    return true;
  }
  if ((instruction & 0x3B200000u) == 0x38000000u &&
      (instruction & 0x04000000u) == 0) {
    const unsigned size = instruction >> 30;
    const unsigned opc = (instruction >> 22) & 0x3u;
    const ScalarMemoryOperation operation =
        DecodeScalarMemoryOperation(size, opc);
    const int64_t offset = SignExtend((instruction >> 12) & 0x1FFu, 9);
    const unsigned index_mode = (instruction >> 10) & 0x3u;
    const int rn = static_cast<int>((instruction >> 5) & 0x1Fu);
    const int rt = static_cast<int>(instruction & 0x1Fu);
    const uint64_t base = rn == kRegSp ? ReadSp() : ReadZ(rn);
    const bool writeback = index_mode == 1 || index_mode == 3;
    const uint64_t address = static_cast<uint64_t>(
        static_cast<int64_t>(base) +
        (index_mode == 0 || index_mode == 2 || index_mode == 3 ? offset : 0));
    const unsigned bits = 8u << size;
    if (operation.prefetch) {
      context_.pc += 4;
      return true;
    }
    if (operation.load) {
      uint64_t value = 0;
      if (!address_space_.Read(address, &value, 1u << size)) {
        return MemoryFault(address, "unscaled load", error);
      }
      if (operation.sign_extend) {
        value = static_cast<uint64_t>(SignExtend(value, bits));
      }
      WriteZ(rt, value, operation.destination_64);
    } else {
      uint64_t value = ReadZ(rt);
#if defined(__ANDROID__)
      WatchStoreEvent("storeu", context_.pc, address, value, 1u << size);
#endif
      if (!address_space_.Write(address, &value, 1u << size)) {
        return MemoryFault(address, "unscaled store", error);
      }
    }
    if (writeback) {
      const uint64_t updated =
          static_cast<uint64_t>(static_cast<int64_t>(base) + offset);
      if (rn == kRegSp) {
        WriteSp(updated);
      } else {
        WriteX(rn, updated);
      }
    }
    context_.pc += 4;
    return true;
  }

  if (error != nullptr) {
    fault_kind_ = A64FaultKind::kIll;
    fault_address_ = current_pc;
    char text[96];
    std::snprintf(text, sizeof(text),
                  "nativevm: unsupported A64 instruction 0x%08x at 0x%llx",
                  instruction, static_cast<unsigned long long>(current_pc));
    *error = text;
  }
  return false;
}

A64CallResult A64Cpu::Call(uint64_t guest_pc,
                           const std::vector<uint64_t>& arguments,
                           uint64_t max_steps) {
  return Call(guest_pc, arguments.data(), arguments.size(), max_steps);
}

A64CallResult A64Cpu::Call(uint64_t guest_pc, const uint64_t* arguments,
                           size_t argument_count, uint64_t max_steps) {
  const size_t gp_count = std::min<size_t>(argument_count, 8);
  const size_t stack_count = argument_count > 8 ? argument_count - 8 : 0;
  return CallTyped(guest_pc, arguments, gp_count, nullptr, 0,
                   stack_count != 0 ? arguments + 8 : nullptr, stack_count, max_steps);
}

A64CallResult A64Cpu::CallTyped(uint64_t guest_pc, const uint64_t* gp,
                                size_t gp_count, const uint64_t* fp,
                                size_t fp_count, const uint64_t* stack_arguments,
                                size_t stack_count, uint64_t max_steps) {
  A64CallResult result;
  struct JitStatsFlushGuard {
    A64Cpu* cpu;
    ~JitStatsFlushGuard() { cpu->FlushJitStats(); }
  } jit_stats_flush_guard{this};
  struct CallDepthGuard {
    int* depth;
    explicit CallDepthGuard(int* d) : depth(d) { ++*depth; }
    ~CallDepthGuard() { --*depth; }
  } call_depth_guard{&active_call_depth_};
  termination_requested_ = false;
  requested_termination_ = A64CallTermination::kReturned;
  requested_return_value_ = 0;
  if (const uint64_t stub_target = NestVmResolveDirectGuestCallStub(guest_pc)) {
    guest_pc = stub_target;
  }
  result.first_pc = guest_pc;
  result.last_pc = guest_pc;
  context_.pc = guest_pc;
  WriteX(30, kReturnSentinel);
  for (size_t i = 0; i < gp_count && i < 8; ++i) {
    WriteX(static_cast<int>(i), gp[i]);
  }
  for (size_t i = 0; i < fp_count && i < 8; ++i) {
    const uint64_t bits = fp[i];
    std::memcpy(context_.vector[i], &bits, sizeof(bits));
  }
  // AAPCS64：寄存器溢出的参数经栈传递，调用者分配 16 字节对齐参数区并
  // 按声明顺序铺入 8 字节槽。返回时恢复 sp，保持嵌套 Call 上下文干净。
  const uint64_t saved_entry_sp = context_.sp;
  struct StackArgRestore {
    A64ThreadContext* ctx;
    uint64_t sp;
    ~StackArgRestore() { ctx->sp = sp; }
  } stack_arg_restore{&context_, saved_entry_sp};
  if (stack_count != 0) {
    const uint64_t area = (static_cast<uint64_t>(stack_count) * 8u + 15u) & ~uint64_t{15};
    const uint64_t new_sp = (context_.sp - area) & ~uint64_t{15};
    for (size_t i = 0; i < stack_count; ++i) {
      if (!WriteMemoryValue(new_sp + static_cast<uint64_t>(i) * 8u, 8,
                            stack_arguments[i], "stack argument", &result.error)) {
        return result;
      }
    }
    context_.sp = new_sp;
  }
  // 仅按 recent_count 读写已写入槽位，无需每次 native Call 清零 2KB 环形缓冲。
  std::array<uint64_t, 256> recent_pcs;
  std::array<uint32_t, 256> recent_instructions;
  size_t recent_count = 0;
  auto make_failure = [&](std::string error, bool* handled) {
#if defined(__ANDROID__)
    // 同一故障被反复触发时限制诊断日志总量，避免 logd 洪泛拖慢宿主。
    static std::atomic<int> fault_diag_budget{120};
    const bool diag_enabled = fault_diag_budget.fetch_sub(1, std::memory_order_relaxed) > 0;
    if (fault_kind_ != A64FaultKind::kNone && diag_enabled) {
      uint64_t snap_p10 = 0, snap_48 = 0, snap_40 = 0, snap_50 = 0;
      uint64_t snap_mgr[32] = {};
      address_space_.ReadU64(context_.x[19] + 0x10, &snap_p10);
      if (snap_p10 >= 0x1000) {
        address_space_.ReadU64(snap_p10 + 0x40, &snap_40);
        address_space_.ReadU64(snap_p10 + 0x48, &snap_48);
        address_space_.ReadU64(snap_p10 + 0x50, &snap_50);
        if (snap_48 >= 0x1000) {
          address_space_.Read(snap_48, snap_mgr, sizeof(snap_mgr));
        }
      }
      __android_log_print(ANDROID_LOG_INFO, "NestVmFaultDiag",
                          "snap p10=%llx p40=%llx p48=%llx p50=%llx mgr0=%llx mgr70=%llx mgrC8=%llx mgrE0=%llx",
                          (unsigned long long)snap_p10,
                          (unsigned long long)snap_40,
                          (unsigned long long)snap_48,
                          (unsigned long long)snap_50,
                          (unsigned long long)snap_mgr[0],
                          (unsigned long long)snap_mgr[14],
                          (unsigned long long)snap_mgr[25],
                          (unsigned long long)snap_mgr[28]);
      {
        char comm_path[96] = {};
        char comm[32] = {};
        const long ftid = static_cast<long>(::gettid());
        std::snprintf(comm_path, sizeof(comm_path), "/proc/self/task/%ld/comm", ftid);
        if (FILE *cf = std::fopen(comm_path, "r")) {
          if (std::fgets(comm, sizeof(comm), cf) == nullptr) comm[0] = 0;
          std::fclose(cf);
        }
        for (char *c = comm; *c; ++c) if (*c == '\n') *c = 0;
        __android_log_print(ANDROID_LOG_INFO, "NestVmFaultDiag",
                            "fault_tid=%ld comm=%s", ftid, comm);
      }
      __android_log_print(ANDROID_LOG_INFO, "NestVmFaultDiag",
                          "kind=%d err=%s pc=0x%llx sp=0x%llx stack_top=0x%llx x2=0x%llx x10=0x%llx x14=0x%llx x30=0x%llx",
                          static_cast<int>(fault_kind_), error.c_str(),
                          static_cast<unsigned long long>(result.last_pc),
                          static_cast<unsigned long long>(context_.sp),
                          static_cast<unsigned long long>(context_.stack_top),
                          static_cast<unsigned long long>(context_.x[2]),
                          static_cast<unsigned long long>(context_.x[10]),
                          static_cast<unsigned long long>(context_.x[14]),
                          static_cast<unsigned long long>(context_.x[30]));
      uint64_t mem_x4 = 0, mem_x5 = 0, mem_x19m18 = 0, mem_x19m110 = 0;
      address_space_.ReadU64(context_.x[4], &mem_x4);
      address_space_.ReadU64(context_.x[5], &mem_x5);
      address_space_.ReadU64(context_.x[19] - 0x18, &mem_x19m18);
      address_space_.ReadU64(context_.x[19] - 0x110, &mem_x19m110);
      __android_log_print(ANDROID_LOG_INFO, "NestVmFaultDiag",
                          "x0=0x%llx x1=0x%llx x4=0x%llx x5=0x%llx x19=0x%llx x20=0x%llx x21=0x%llx x29=0x%llx m4=0x%llx m5=0x%llx m19m18=0x%llx m19m110=0x%llx",
                          static_cast<unsigned long long>(context_.x[0]),
                          static_cast<unsigned long long>(context_.x[1]),
                          static_cast<unsigned long long>(context_.x[4]),
                          static_cast<unsigned long long>(context_.x[5]),
                          static_cast<unsigned long long>(context_.x[19]),
                          static_cast<unsigned long long>(context_.x[20]),
                          static_cast<unsigned long long>(context_.x[21]),
                          static_cast<unsigned long long>(context_.x[29]),
                          static_cast<unsigned long long>(mem_x4),
                          static_cast<unsigned long long>(mem_x5),
                          static_cast<unsigned long long>(mem_x19m18),
                          static_cast<unsigned long long>(mem_x19m110));
      const size_t avail = std::min(recent_count, recent_pcs.size());
      const size_t first = (recent_count - avail) % recent_pcs.size();
      const size_t start = avail > 16 ? avail - 16 : 0;
      std::string trace = "recent:";
      for (size_t index = start; index < avail; ++index) {
        const size_t slot = (first + index) % recent_pcs.size();
        char item[64];
        std::snprintf(item, sizeof(item), " %llx/%08x",
                      static_cast<unsigned long long>(recent_pcs[slot]),
                      recent_instructions[slot]);
        trace += item;
      }
      __android_log_print(ANDROID_LOG_INFO, "NestVmFaultDiag", "%s",
                          trace.c_str());
      uint64_t diag_chain_src_pc = 0;
      if (context_.diag_chain_src_meta != 0) {
        for (const auto& entry : native_blocks_) {
          if (entry.second.block == nullptr) continue;
          if (reinterpret_cast<const uint64_t*>(&entry.second.block->meta) ==
              reinterpret_cast<const uint64_t*>(
                  static_cast<uintptr_t>(context_.diag_chain_src_meta))) {
            diag_chain_src_pc = entry.second.block->meta.block_pc;
            break;
          }
        }
      }
      __android_log_print(
          ANDROID_LOG_INFO, "NestVmFaultDiag",
          "chaindiag seq=%llu src_meta=%llx src_block_pc=%llx dst_pc=%llx",
          static_cast<unsigned long long>(context_.diag_chain_seq),
          static_cast<unsigned long long>(context_.diag_chain_src_meta),
          static_cast<unsigned long long>(diag_chain_src_pc),
          static_cast<unsigned long long>(context_.diag_chain_dst_pc));
      NestVmBlockRingDump();
      DumpStepRing();
      if (CpuTraceEnabled() && fault_trace_count_ != 0 &&
          boundary_check_ != nullptr && boundary_check_ctx_ != nullptr) {
        const auto *rt = static_cast<const NativeRuntime *>(boundary_check_ctx_);
        const uint64_t total = fault_trace_count_;
        const size_t show = total < 24 ? static_cast<size_t>(total) : 24;
        for (size_t k = 0; k < show; ++k) {
          const FaultTraceEntry& e =
              fault_trace_[(total - show + k) % kFaultTraceSlots];
          if (e.insn != 0xf9400408u) continue;
          GuestHeapAllocator::BlockInfo ci;
          if (!rt->guest_heap().DescribeAllocation(e.x0, &ci)) continue;
          __android_log_print(
              ANDROID_LOG_INFO, "NestVmFaultDiag",
              "container@%llx start=%llx magic=0x%x class=%u req=%llu blk=%llu ded=%d",
              (unsigned long long)e.x0,
              (unsigned long long)ci.block_start, ci.magic, ci.class_index,
              (unsigned long long)ci.requested,
              (unsigned long long)ci.block_size, ci.dedicated ? 1 : 0);
          uint64_t origin_chain[4] = {};
          rt->guest_heap().DebugOriginChain(e.x0 - 8, origin_chain);
          __android_log_print(
              ANDROID_LOG_INFO, "NestVmFaultDiag",
              "container_org lr=%llx c1=%llx c2=%llx c3=%llx",
              (unsigned long long)origin_chain[0],
              (unsigned long long)origin_chain[1],
              (unsigned long long)origin_chain[2],
              (unsigned long long)origin_chain[3]);
          std::vector<GuestHeapAllocator::DebugEvent> history;
          rt->guest_heap().DebugHistory(e.x0 - 8, &history);
          for (const auto &ev : history) {
            __android_log_print(
                ANDROID_LOG_INFO, "NestVmFaultDiag",
                "container_hist seq=%llu op=%c tid=%u req=%llu lr=%llx c1=%llx c2=%llx c3=%llx",
                (unsigned long long)ev.seq, ev.op, ev.tid,
                (unsigned long long)ev.requested, (unsigned long long)ev.lr,
                (unsigned long long)ev.chain[0],
                (unsigned long long)ev.chain[1],
                (unsigned long long)ev.chain[2]);
          }
          uint64_t head[8] = {};
          if (address_space_.Read(e.x0, head, sizeof(head))) {
            __android_log_print(
                ANDROID_LOG_INFO, "NestVmFaultDiag",
                "container_head: %llx %llx %llx %llx | %llx %llx %llx %llx",
                (unsigned long long)head[0], (unsigned long long)head[1],
                (unsigned long long)head[2], (unsigned long long)head[3],
                (unsigned long long)head[4], (unsigned long long)head[5],
                (unsigned long long)head[6], (unsigned long long)head[7]);
          }
          break;
        }
      }
      if (CpuTraceEnabled() && fault_trace_count_ != 0) {
        const uint64_t total = fault_trace_count_;
        const size_t show = total < 24 ? static_cast<size_t>(total) : 24;
        for (size_t k = 0; k < show; k += 4) {
          char lines[4][200];
          for (size_t j = 0; j < 4 && k + j < show; ++j) {
            const FaultTraceEntry& e =
                fault_trace_[(total - show + k + j) % kFaultTraceSlots];
            std::snprintf(lines[j], sizeof(lines[j]),
                          " #%llu pc=%llx insn=%08x x0=%llx x1=%llx x2=%llx x3=%llx",
                          (unsigned long long)(total - show + k + j),
                          (unsigned long long)e.pc, e.insn,
                          (unsigned long long)e.x0, (unsigned long long)e.x1,
                          (unsigned long long)e.x2, (unsigned long long)e.x3);
          }
          __android_log_print(ANDROID_LOG_INFO, "NestVmFaultDiag",
                              "trace:%s%s%s%s", lines[0],
                              k + 1 < show ? lines[1] : "",
                              k + 2 < show ? lines[2] : "",
                              k + 3 < show ? lines[3] : "");
        }
      }
      if (context_.x[30] >= 0x10) {
        uint32_t caller_words[8] = {};
        if (address_space_.Read(context_.x[30] - 0x10, caller_words,
                                sizeof(caller_words))) {
          __android_log_print(
              ANDROID_LOG_INFO, "NestVmFaultDiag",
              "caller@lr-0x10: %08x %08x %08x %08x | %08x %08x %08x %08x",
              caller_words[0], caller_words[1], caller_words[2],
              caller_words[3], caller_words[4], caller_words[5],
              caller_words[6], caller_words[7]);
        }
      }
      {
        uint64_t slots[8] = {};
        if (context_.x[16] != 0 &&
            address_space_.Read(context_.x[16] - 0x20, slots,
                                sizeof(slots))) {
          __android_log_print(
              ANDROID_LOG_INFO, "NestVmFaultDiag",
              "x16[-0x20..]: %llx %llx %llx %llx | %llx %llx %llx %llx",
              (unsigned long long)slots[0], (unsigned long long)slots[1],
              (unsigned long long)slots[2], (unsigned long long)slots[3],
              (unsigned long long)slots[4], (unsigned long long)slots[5],
              (unsigned long long)slots[6], (unsigned long long)slots[7]);
        }
      }
      if (boundary_check_ != nullptr && boundary_check_ctx_ != nullptr) {
        const auto *rt = static_cast<const NativeRuntime *>(boundary_check_ctx_);
        // 崩溃现场补充：pc/x1/x8/x19/x20 各自落在宿主 /proc/self/maps 的哪个
        // VMA（guest 库/guest heap/guest malloc/栈/TLS），并打印 JNIEnv 链路。
        auto describe_self_vma = [](uint64_t addr) -> std::string {
          char answer[160] = {};
          FILE *maps = std::fopen("/proc/self/maps", "re");
          if (maps == nullptr) return "";
          char line[512];
          while (std::fgets(line, sizeof(line), maps) != nullptr) {
            unsigned long long lo = 0, hi = 0;
            if (std::sscanf(line, "%llx-%llx", &lo, &hi) == 2 &&
                addr >= lo && addr < hi) {
              char *nl = std::strchr(line, '\n');
              if (nl != nullptr) *nl = '\0';
              std::snprintf(answer, sizeof(answer), "%s", line);
              break;
            }
          }
          std::fclose(maps);
          return answer;
        };
        __android_log_print(
            ANDROID_LOG_INFO, "NestVmFaultDiag",
            "vma pc[%s] x1[%s] x8[%s] x19[%s] x20[%s]",
            describe_self_vma(result.last_pc).c_str(),
            describe_self_vma(context_.x[1]).c_str(),
            describe_self_vma(context_.x[8]).c_str(),
            describe_self_vma(context_.x[19]).c_str(),
            describe_self_vma(context_.x[20]).c_str());
        auto describe_guest_range = [rt](uint64_t addr) -> std::string {
          char text[128];
          std::snprintf(text, sizeof(text), "0x%llx", (unsigned long long)addr);
          for (const auto &range : rt->address_space().SnapshotRanges()) {
            if (addr >= range.begin && addr < range.end) {
              std::snprintf(text, sizeof(text), "0x%llx:%s:+0x%llx(kind=%d)",
                            (unsigned long long)addr, range.name.c_str(),
                            (unsigned long long)(addr - range.begin),
                            static_cast<int>(range.kind));
              break;
            }
          }
          return text;
        };
        __android_log_print(ANDROID_LOG_INFO, "NestVmFaultDiag",
                            "grange pc=%s x1=%s x8=%s x19=%s x20=%s",
                            describe_guest_range(result.last_pc).c_str(),
                            describe_guest_range(context_.x[1]).c_str(),
                            describe_guest_range(context_.x[8]).c_str(),
                            describe_guest_range(context_.x[19]).c_str(),
                            describe_guest_range(context_.x[20]).c_str());
        __android_log_print(ANDROID_LOG_INFO, "NestVmFaultDiag",
                            "grange2 x0=%s x2=%s x3=%s x4=%s x5=%s",
                            describe_guest_range(context_.x[0]).c_str(),
                            describe_guest_range(context_.x[2]).c_str(),
                            describe_guest_range(context_.x[3]).c_str(),
                            describe_guest_range(context_.x[4]).c_str(),
                            describe_guest_range(context_.x[5]).c_str());
        {
          uint64_t head[8] = {};
          if (address_space_.Read(context_.x[0], head, sizeof(head))) {
            __android_log_print(
                ANDROID_LOG_INFO, "NestVmFaultDiag",
                "x0head: %llx %llx %llx %llx %llx %llx %llx %llx",
                (unsigned long long)head[0], (unsigned long long)head[1],
                (unsigned long long)head[2], (unsigned long long)head[3],
                (unsigned long long)head[4], (unsigned long long)head[5],
                (unsigned long long)head[6], (unsigned long long)head[7]);
          }
          uint64_t around[16] = {};
          const uint64_t base = context_.x[2] >= 0x40 ? context_.x[2] - 0x40 : 0;
          if (address_space_.Read(base, around, sizeof(around))) {
            for (int row = 0; row < 4; ++row) {
              const uint64_t* q = &around[row * 4];
              __android_log_print(
                  ANDROID_LOG_INFO, "NestVmFaultDiag",
                  "x2%+d[%02x]: %llx %llx %llx %llx", -0x40 + row * 0x20,
                  row * 0x20, (unsigned long long)q[0],
                  (unsigned long long)q[1], (unsigned long long)q[2],
                  (unsigned long long)q[3]);
            }
          }
          GuestHeapAllocator::BlockInfo info0;
          if (rt->guest_heap().DescribeAllocation(context_.x[0], &info0)) {
            __android_log_print(
                ANDROID_LOG_INFO, "NestVmFaultDiag",
                "x0blk start=%llx req=%llu blk=%llu class=%u ded=%d",
                (unsigned long long)info0.block_start,
                (unsigned long long)info0.requested,
                (unsigned long long)info0.block_size, info0.class_index,
                info0.dedicated ? 1 : 0);
          }
          GuestHeapAllocator::BlockInfo info2;
          if (rt->guest_heap().DescribeAllocation(context_.x[2], &info2)) {
            __android_log_print(
                ANDROID_LOG_INFO, "NestVmFaultDiag",
                "x2blk start=%llx req=%llu blk=%llu class=%u ded=%d",
                (unsigned long long)info2.block_start,
                (unsigned long long)info2.requested,
                (unsigned long long)info2.block_size, info2.class_index,
                info2.dedicated ? 1 : 0);
          }
          if (info2.block_start != 0 && info2.requested <= 8192) {
            const uint64_t payload = info2.block_start + 0x20;
            uint64_t rows[32] = {};
            const size_t want = sizeof(rows);
            if (address_space_.Read(payload, rows, want)) {
              for (int row = 0; row < 8; ++row) {
                const uint64_t* q = &rows[row * 4];
                __android_log_print(
                    ANDROID_LOG_INFO, "NestVmFaultDiag",
                    "x2blk+%02x: %llx %llx %llx %llx", row * 0x20,
                    (unsigned long long)q[0], (unsigned long long)q[1],
                    (unsigned long long)q[2], (unsigned long long)q[3]);
              }
            }
          }
        }
        {
          std::string all_regs;
          char item[32];
          for (int i = 0; i <= 30; ++i) {
            std::snprintf(item, sizeof(item), " x%d=%llx", i,
                          (unsigned long long)context_.x[i]);
            all_regs += item;
          }
          __android_log_print(ANDROID_LOG_INFO, "NestVmFaultDiag", "allregs:%s",
                              all_regs.c_str());
        }
        {
          uint64_t stk[0x300 / 8] = {};
          if (address_space_.Read(context_.sp, stk, sizeof(stk))) {
            for (int k = 0; k < 24; ++k) {
              const uint64_t *q = &stk[k * 4];
              __android_log_print(
                  ANDROID_LOG_INFO, "NestVmFaultDiag",
                  "stk+%03x: %llx %llx %llx %llx", k * 0x20,
                  (unsigned long long)q[0], (unsigned long long)q[1],
                  (unsigned long long)q[2], (unsigned long long)q[3]);
            }
          }
        }
        if (context_.pc == 0) {
          const uint64_t low =
              context_.sp > 0x400 ? context_.sp - 0x400 : context_.sp;
          const uint64_t base = low & ~uint64_t{0x1F};
          const uint64_t hi = context_.stack_top != 0
                                  ? context_.stack_top
                                  : context_.sp + 0x1200;
          for (uint64_t addr = base;
               addr < hi && addr < base + 0x1400; addr += 0x20) {
            uint64_t w[4] = {};
            if (!address_space_.Read(addr, w, sizeof(w))) break;
            __android_log_print(
                ANDROID_LOG_INFO, "NestVmFaultDiag",
                "stk0[%llx]: %llx %llx %llx %llx",
                (unsigned long long)addr, (unsigned long long)w[0],
                (unsigned long long)w[1], (unsigned long long)w[2],
                (unsigned long long)w[3]);
          }
        }
        {
          uint64_t fp = context_.x[29];
          std::string chain;
          for (int depth = 0; depth < 10 && fp != 0; ++depth) {
            uint64_t frame[2] = {};
            if (!address_space_.Read(fp, frame, sizeof(frame))) break;
            char item[128];
            const uint64_t ret = frame[1];
            const uintptr_t base = rt->FindModuleBaseAt(ret);
            if (base != 0) {
              std::snprintf(item, sizeof(item), " #%d fp=%llx ret=%llx(%s+0x%llx)",
                            depth, (unsigned long long)fp,
                            (unsigned long long)ret,
                            rt->FindModulePathAt(ret).c_str(),
                            (unsigned long long)(ret - base));
            } else {
              std::snprintf(item, sizeof(item), " #%d fp=%llx ret=%llx", depth,
                            (unsigned long long)fp,
                            (unsigned long long)ret);
            }
            chain += item;
            if (frame[0] <= fp) break;
            fp = frame[0];
          }
          __android_log_print(ANDROID_LOG_INFO, "NestVmFaultDiag", "fpchain:%s",
                              chain.c_str());
        }
        for (int which = 0; which < 3; ++which) {
          const uint64_t addr = which == 0 ? context_.x[19]
                                : which == 1 ? context_.x[1]
                                             : context_.x[8];
          GuestHeapAllocator::BlockInfo info;
          if (rt->guest_heap().DescribeAllocation(addr, &info)) {
            __android_log_print(
                ANDROID_LOG_INFO, "NestVmFaultDiag",
                "gblk[%d]@%llx start=%llx magic=0x%x class=%u req=%llu blk=%llu ded=%d",
                which, (unsigned long long)addr,
                (unsigned long long)info.block_start, info.magic,
                info.class_index, (unsigned long long)info.requested,
                (unsigned long long)info.block_size, info.dedicated ? 1 : 0);
            uint64_t origin_chain[4] = {};
            const uint64_t payload = info.block_start + 32;
            rt->guest_heap().DebugOriginChain(payload, origin_chain);
            __android_log_print(
                ANDROID_LOG_INFO, "NestVmFaultDiag",
                "gorg[%d] lr=%llx c1=%llx c2=%llx c3=%llx", which,
                (unsigned long long)origin_chain[0],
                (unsigned long long)origin_chain[1],
                (unsigned long long)origin_chain[2],
                (unsigned long long)origin_chain[3]);
            std::vector<GuestHeapAllocator::DebugEvent> history;
            rt->guest_heap().DebugHistory(payload, &history);
            for (const auto &ev : history) {
              __android_log_print(
                  ANDROID_LOG_INFO, "NestVmFaultDiag",
                  "ghist[%d] seq=%llu op=%c tid=%u req=%llu lr=%llx c1=%llx c2=%llx c3=%llx",
                  which, (unsigned long long)ev.seq, ev.op, ev.tid,
                  (unsigned long long)ev.requested,
                  (unsigned long long)ev.lr,
                  (unsigned long long)ev.chain[0],
                  (unsigned long long)ev.chain[1],
                  (unsigned long long)ev.chain[2]);
            }
          } else {
            __android_log_print(ANDROID_LOG_INFO, "NestVmFaultDiag",
                                "gblk[%d]@%llx not-found", which,
                                (unsigned long long)addr);
          }
        }
        {
          GuestHeapAllocator::BlockInfo info;
          if (rt->guest_heap().DescribeAllocation(context_.x[20], &info)) {
            __android_log_print(
                ANDROID_LOG_INFO, "NestVmFaultDiag",
                "gblk20@%llx start=%llx magic=0x%x class=%u req=%llu blk=%llu ded=%d",
                (unsigned long long)context_.x[20],
                (unsigned long long)info.block_start, info.magic,
                info.class_index, (unsigned long long)info.requested,
                (unsigned long long)info.block_size, info.dedicated ? 1 : 0);
            uint64_t origin_chain[4] = {};
            const uint64_t payload = info.block_start + 32;
            rt->guest_heap().DebugOriginChain(payload, origin_chain);
            __android_log_print(
                ANDROID_LOG_INFO, "NestVmFaultDiag",
                "gorg20 lr=%llx c1=%llx c2=%llx c3=%llx",
                (unsigned long long)origin_chain[0],
                (unsigned long long)origin_chain[1],
                (unsigned long long)origin_chain[2],
                (unsigned long long)origin_chain[3]);
            std::vector<GuestHeapAllocator::DebugEvent> history;
            rt->guest_heap().DebugHistory(payload, &history);
            for (const auto &ev : history) {
              __android_log_print(
                  ANDROID_LOG_INFO, "NestVmFaultDiag",
                  "ghist20 seq=%llu op=%c tid=%u req=%llu lr=%llx c1=%llx c2=%llx c3=%llx",
                  (unsigned long long)ev.seq, ev.op, ev.tid,
                  (unsigned long long)ev.requested,
                  (unsigned long long)ev.lr,
                  (unsigned long long)ev.chain[0],
                  (unsigned long long)ev.chain[1],
                  (unsigned long long)ev.chain[2]);
            }
          } else {
            __android_log_print(ANDROID_LOG_INFO, "NestVmFaultDiag",
                                "gblk20@%llx not-found",
                                (unsigned long long)context_.x[20]);
          }
          {
            GuestHeapAllocator::BlockInfo info0;
            if (rt->guest_heap().DescribeAllocation(context_.x[0], &info0)) {
              __android_log_print(
                  ANDROID_LOG_INFO, "NestVmFaultDiag",
                  "gblk0@%llx start=%llx magic=0x%x class=%u req=%llu blk=%llu ded=%d",
                  (unsigned long long)context_.x[0],
                  (unsigned long long)info0.block_start, info0.magic,
                  info0.class_index, (unsigned long long)info0.requested,
                  (unsigned long long)info0.block_size, info0.dedicated ? 1 : 0);
              uint64_t oc[4] = {};
              const uint64_t p0 = info0.block_start + 32;
              rt->guest_heap().DebugOriginChain(p0, oc);
              __android_log_print(
                  ANDROID_LOG_INFO, "NestVmFaultDiag",
                  "gorg0 lr=%llx c1=%llx c2=%llx c3=%llx",
                  (unsigned long long)oc[0], (unsigned long long)oc[1],
                  (unsigned long long)oc[2], (unsigned long long)oc[3]);
              std::vector<GuestHeapAllocator::DebugEvent> h0;
              rt->guest_heap().DebugHistory(p0, &h0);
              for (const auto &ev : h0) {
                __android_log_print(
                    ANDROID_LOG_INFO, "NestVmFaultDiag",
                    "ghist0 seq=%llu op=%c tid=%u req=%llu lr=%llx c1=%llx c2=%llx c3=%llx",
                    (unsigned long long)ev.seq, ev.op, ev.tid,
                    (unsigned long long)ev.requested, (unsigned long long)ev.lr,
                    (unsigned long long)ev.chain[0],
                    (unsigned long long)ev.chain[1],
                    (unsigned long long)ev.chain[2]);
              }
            } else {
              __android_log_print(ANDROID_LOG_INFO, "NestVmFaultDiag",
                                  "gblk0@%llx not-found",
                                  (unsigned long long)context_.x[0]);
            }
            {
              const std::string near0 =
                  rt->guest_heap().DumpNeighborhood(context_.x[0]);
              __android_log_print(ANDROID_LOG_INFO, "NestVmFaultDiag",
                                  "%s", near0.c_str());
            }
            {
              // 诊断：x0 前后邻接块的整体字节（ASCII），定位越界写入来源。
              const uint64_t start =
                  context_.x[0] > 0x220 ? context_.x[0] - 0x220 : 0;
              const size_t len = 0x2a0;
              std::vector<unsigned char> buf(len, 0);
              if (start != 0 && address_space_.Read(start, buf.data(), len)) {
                for (size_t off = 0; off < len; off += 96) {
                  char line[100] = {};
                  const size_t chunk = std::min<size_t>(96, len - off);
                  for (size_t i = 0; i < chunk; ++i) {
                    const unsigned char c = buf[off + i];
                    line[i] = (c >= 0x20 && c < 0x7f) ? static_cast<char>(c) : '.';
                  }
                  __android_log_print(
                      ANDROID_LOG_INFO, "NestVmFaultDiag",
                      "memaround@%llx: %s",
                      (unsigned long long)(start + off), line);
                }
              }
            }
            uint64_t w0[8] = {};
            if (address_space_.Read(context_.x[0], w0, sizeof(w0))) {
              char t0[33] = {};
              const unsigned char *b0 = reinterpret_cast<const unsigned char *>(w0);
              for (int i = 0; i < 32; ++i) {
                t0[i] = (b0[i] >= 0x20 && b0[i] < 0x7f) ? static_cast<char>(b0[i]) : '.';
              }
              __android_log_print(
                  ANDROID_LOG_INFO, "NestVmFaultDiag",
                  "mem0: %llx %llx %llx %llx %llx %llx %llx %llx str=%s",
                  (unsigned long long)w0[0], (unsigned long long)w0[1],
                  (unsigned long long)w0[2], (unsigned long long)w0[3],
                  (unsigned long long)w0[4], (unsigned long long)w0[5],
                  (unsigned long long)w0[6], (unsigned long long)w0[7], t0);
            }
          }
          {
            // 查找崩溃指针中出现过的确定性 ASCII 数据（例如 +DRL6lUJ）在
            // guest 地址空间中的位置，判断它来自堆/文件映射/TLS/栈。
            const uint64_t kNeedle = 0x4a556c364c52442bull;  // "+DRL6lUJ"
            const auto scan_ranges = rt->address_space().SnapshotRanges();
            int hits = 0;
            std::vector<uint8_t> chunk(64 * 1024);
            for (const auto &range : scan_ranges) {
              if (hits >= 12) break;
              if ((range.protection & PROT_READ) == 0) continue;
              const uint64_t range_size = range.end - range.begin;
              if (range_size < 8 || range_size > (256ull << 20)) continue;
              for (uint64_t off = 0; off + 8 <= range_size && hits < 12;
                   off += chunk.size()) {
                const size_t read_size = static_cast<size_t>(
                    std::min<uint64_t>(chunk.size(), range_size - off));
                if (!address_space_.Read(range.begin + off, chunk.data(),
                                         read_size)) {
                  break;
                }
                for (size_t i = 0; i + 8 <= read_size; ++i) {
                  uint64_t value = 0;
                  std::memcpy(&value, chunk.data() + i, 8);
                  if (value != kNeedle) continue;
                  const uint64_t hit_address = range.begin + off + i;
                  char context_text[49] = {};
                  const size_t ctx_start = i >= 16 ? i - 16 : 0;
                  const size_t ctx_len = std::min<size_t>(
                      48, read_size - ctx_start);
                  for (size_t k = 0; k < ctx_len; ++k) {
                    const unsigned char c = chunk[ctx_start + k];
                    context_text[k] =
                        (c >= 0x20 && c < 0x7f) ? static_cast<char>(c) : '.';
                  }
                  __android_log_print(
                      ANDROID_LOG_INFO, "NestVmFaultDiag",
                      "findneedle@%llx range=%s kind=%d range_start=%llx "
                      "off=0x%llx ctx=%s",
                      (unsigned long long)hit_address, range.name.c_str(),
                      static_cast<int>(range.kind),
                      (unsigned long long)range.begin,
                      (unsigned long long)(hit_address - range.begin),
                      context_text);
                  ++hits;
                  if (hits >= 12) break;
                }
                if (read_size < chunk.size() && hits < 12) break;
              }
            }
            if (hits == 0) {
              __android_log_print(ANDROID_LOG_INFO, "NestVmFaultDiag",
                                  "findneedle none");
            }
            uint64_t tls_words[16] = {};
            if (context_.tpidr_el0 != 0 &&
                address_space_.Read(context_.tpidr_el0 - 0x30, tls_words,
                                    sizeof(tls_words))) {
              __android_log_print(
                  ANDROID_LOG_INFO, "NestVmFaultDiag",
                  "tls tp=%llx -30=%llx -28=%llx -20=%llx -18=%llx -10=%llx "
                  "-8=%llx 0=%llx 8=%llx 10=%llx 18=%llx 20=%llx 28=%llx "
                  "30=%llx 38=%llx",
                  (unsigned long long)context_.tpidr_el0,
                  (unsigned long long)tls_words[0],
                  (unsigned long long)tls_words[1],
                  (unsigned long long)tls_words[2],
                  (unsigned long long)tls_words[3],
                  (unsigned long long)tls_words[4],
                  (unsigned long long)tls_words[5],
                  (unsigned long long)tls_words[6],
                  (unsigned long long)tls_words[7],
                  (unsigned long long)tls_words[8],
                  (unsigned long long)tls_words[9],
                  (unsigned long long)tls_words[10],
                  (unsigned long long)tls_words[11],
                  (unsigned long long)tls_words[12],
                  (unsigned long long)tls_words[13],
                  (unsigned long long)tls_words[14]);
            }
          }
          uint64_t words[8] = {};
          if (address_space_.Read(context_.x[20], words, sizeof(words))) {
            char text[33] = {};
            const unsigned char *bytes =
                reinterpret_cast<const unsigned char *>(words);
            for (int i = 0; i < 32; ++i) {
              const unsigned char ch = bytes[i];
              text[i] = (ch >= 0x20 && ch < 0x7f) ? static_cast<char>(ch) : '.';
            }
            text[32] = 0;
            __android_log_print(
                ANDROID_LOG_INFO, "NestVmFaultDiag",
                "mem20: %llx %llx %llx %llx %llx %llx %llx %llx str=%s",
                (unsigned long long)words[0], (unsigned long long)words[1],
                (unsigned long long)words[2], (unsigned long long)words[3],
                (unsigned long long)words[4], (unsigned long long)words[5],
                (unsigned long long)words[6], (unsigned long long)words[7],
                text);
          }
        }
        {
          GuestHeapAllocator::BlockInfo info;
          if (rt->guest_heap().DescribeAllocation(context_.x[19], &info) &&
              !info.dedicated) {
            const uint64_t sqlite_ptr = info.block_start + 32 + 8;
            const size_t total = static_cast<size_t>(info.requested);
            const size_t rows = total / 7 + 1;
            uint64_t dump[14] = {};
            for (size_t r = 0; r < rows; ++r) {
              const uint64_t row_addr = sqlite_ptr + r * 0x38;
              if (row_addr + 0x38 > sqlite_ptr + total) break;
              if (!address_space_.Read(row_addr, dump, sizeof(dump))) break;
              __android_log_print(
                  ANDROID_LOG_INFO, "NestVmFaultDiag",
                  "blkrow[%zu]@%llx: %llx %llx %llx %llx %llx %llx %llx", r,
                  (unsigned long long)row_addr, (unsigned long long)dump[0],
                  (unsigned long long)dump[1], (unsigned long long)dump[2],
                  (unsigned long long)dump[3], (unsigned long long)dump[4],
                  (unsigned long long)dump[5], (unsigned long long)dump[6]);
            }
          }
        }
        uint64_t around_x19[7 * 3] = {};
        const uint64_t mem_begin = context_.x[19] - 0x38;
        if (address_space_.Read(mem_begin, around_x19, sizeof(around_x19))) {
          for (int k = 0; k < 3; ++k) {
            const uint64_t *q = &around_x19[k * 7];
            __android_log_print(
                ANDROID_LOG_INFO, "NestVmFaultDiag",
                "mem%+d@%llx: %llx %llx %llx %llx %llx %llx %llx", k - 1,
                (unsigned long long)(mem_begin + k * 0x38),
                (unsigned long long)q[0], (unsigned long long)q[1],
                (unsigned long long)q[2], (unsigned long long)q[3],
                (unsigned long long)q[4], (unsigned long long)q[5],
                (unsigned long long)q[6]);
          }
        }
        uint64_t x1_area[32] = {};
        if (address_space_.Read(context_.x[1] - 0x40, x1_area,
                                sizeof(x1_area))) {
          for (int k = 0; k < 8; ++k) {
            const uint64_t *q = &x1_area[k * 4];
            __android_log_print(
                ANDROID_LOG_INFO, "NestVmFaultDiag",
                "x1-0x40[%02x]: %llx %llx %llx %llx", k * 0x20,
                (unsigned long long)q[0], (unsigned long long)q[1],
                (unsigned long long)q[2], (unsigned long long)q[3]);
          }
        }
        uint64_t mem_x19[4] = {};
        uint64_t mem_x1[8] = {};
        if (address_space_.Read(context_.x[19], mem_x19, sizeof(mem_x19))) {
          __android_log_print(
              ANDROID_LOG_INFO, "NestVmFaultDiag",
              "x19mem: %llx %llx %llx %llx",
              (unsigned long long)mem_x19[0], (unsigned long long)mem_x19[1],
              (unsigned long long)mem_x19[2], (unsigned long long)mem_x19[3]);
        }
        if (address_space_.Read(context_.x[1], mem_x1, sizeof(mem_x1))) {
          __android_log_print(
              ANDROID_LOG_INFO, "NestVmFaultDiag",
              "x1mem: %llx %llx %llx %llx %llx %llx %llx %llx",
              (unsigned long long)mem_x1[0], (unsigned long long)mem_x1[1],
              (unsigned long long)mem_x1[2], (unsigned long long)mem_x1[3],
              (unsigned long long)mem_x1[4], (unsigned long long)mem_x1[5],
              (unsigned long long)mem_x1[6], (unsigned long long)mem_x1[7]);
        }
        {
          const uint64_t genv = rt->guest_jni_env();
          uint64_t genv_tbl = 0;
          address_space_.ReadU64(genv, &genv_tbl);
          __android_log_print(ANDROID_LOG_INFO, "NestVmFaultDiag",
                              "guest_jni_env=0x%llx table=0x%llx",
                              (unsigned long long)genv,
                              (unsigned long long)genv_tbl);
        }
        {
          uint64_t p10 = 0, pv = 0, pslot = 0;
          uint64_t objmem[8] = {};
          if (address_space_.ReadU64(context_.x[19] + 0x10, &p10) &&
              p10 >= 0x1000 && address_space_.ReadU64(p10, &pv)) {
            address_space_.ReadU64(pv + 0x88, &pslot);
            address_space_.Read(p10, objmem, sizeof(objmem));
            __android_log_print(
                ANDROID_LOG_INFO, "NestVmFaultDiag",
                "vchain p10=%llx:%s+0x%llx pv=%llx:%s+0x%llx slot88=%llx:%s+0x%llx obj: %llx %llx %llx %llx %llx %llx %llx %llx",
                (unsigned long long)p10, rt->FindModulePathAt(p10).c_str(),
                (unsigned long long)(p10 - rt->FindModuleBaseAt(p10)),
                (unsigned long long)pv, rt->FindModulePathAt(pv).c_str(),
                (unsigned long long)(pv - rt->FindModuleBaseAt(pv)),
                (unsigned long long)pslot,
                rt->FindModulePathAt(pslot).c_str(),
                (unsigned long long)(pslot - rt->FindModuleBaseAt(pslot)),
                (unsigned long long)objmem[0], (unsigned long long)objmem[1],
                (unsigned long long)objmem[2], (unsigned long long)objmem[3],
                (unsigned long long)objmem[4], (unsigned long long)objmem[5],
                (unsigned long long)objmem[6], (unsigned long long)objmem[7]);
          }
        }
        const uint64_t x22v = context_.x[22];
        const uint64_t lrv = context_.x[30];
        __android_log_print(
            ANDROID_LOG_INFO, "NestVmFaultDiag",
            "mod x22=0x%llx:%s+0x%llx lr=0x%llx:%s+0x%llx x1=0x%llx:%s+0x%llx x19=0x%llx:%s+0x%llx",
            (unsigned long long)x22v, rt->FindModulePathAt(x22v).c_str(),
            (unsigned long long)(x22v - rt->FindModuleBaseAt(x22v)),
            (unsigned long long)lrv, rt->FindModulePathAt(lrv).c_str(),
            (unsigned long long)(lrv - rt->FindModuleBaseAt(lrv)),
            (unsigned long long)context_.x[1],
            rt->FindModulePathAt(context_.x[1]).c_str(),
            (unsigned long long)(context_.x[1] - rt->FindModuleBaseAt(context_.x[1])),
            (unsigned long long)context_.x[19],
            rt->FindModulePathAt(context_.x[19]).c_str(),
            (unsigned long long)(context_.x[19] - rt->FindModuleBaseAt(context_.x[19])));
      }
      __android_log_print(
          ANDROID_LOG_INFO, "NestVmFaultDiag",
          "regs x6=0x%llx x7=0x%llx x8=0x%llx x9=0x%llx x11=0x%llx x12=0x%llx "
          "x13=0x%llx x15=0x%llx x16=0x%llx x17=0x%llx x18=0x%llx x22=0x%llx",
          (unsigned long long)context_.x[6], (unsigned long long)context_.x[7],
          (unsigned long long)context_.x[8], (unsigned long long)context_.x[9],
          (unsigned long long)context_.x[11], (unsigned long long)context_.x[12],
          (unsigned long long)context_.x[13], (unsigned long long)context_.x[15],
          (unsigned long long)context_.x[16], (unsigned long long)context_.x[17],
          (unsigned long long)context_.x[18], (unsigned long long)context_.x[22]);
      {
        uint32_t code_words[16] = {};
        const uint64_t code_begin =
            result.last_pc >= 0x20 ? result.last_pc - 0x20 : 0;
        if (address_space_.Read(code_begin, code_words, sizeof(code_words))) {
          char code_text[256];
          int used = std::snprintf(code_text, sizeof(code_text), "code:");
          for (int ci = 0; ci < 16 && used + 12 < (int)sizeof(code_text); ++ci) {
            used += std::snprintf(code_text + used, sizeof(code_text) - used,
                                  " %08x", code_words[ci]);
          }
          __android_log_print(ANDROID_LOG_INFO, "NestVmFaultDiag", "%s",
                              code_text);
        }
      }
    }
#endif
    *handled = fault_kind_ != A64FaultKind::kNone && fault_handler_ &&
               fault_handler_(fault_kind_, *this, &error);
    if (*handled) return result;
    result.error = std::move(error) + " (guest pc=0x" + [&] {
      char pc_text[32];
      std::snprintf(pc_text, sizeof(pc_text), "%llx",
                    static_cast<unsigned long long>(result.last_pc));
      return std::string(pc_text);
    }() + ")";
    const size_t available = std::min(recent_count, recent_pcs.size());
    const size_t first = (recent_count - available) % recent_pcs.size();
    for (size_t index = 0; index < available; ++index) {
      const size_t slot = (first + index) % recent_pcs.size();
      char line[96];
      std::snprintf(line, sizeof(line), "pc=0x%llx insn=%08x",
                    static_cast<unsigned long long>(recent_pcs[slot]),
                    recent_instructions[slot]);
#if defined(__ANDROID__)
#else
      std::fprintf(stderr, "A64TRACE %s\n", line);
#endif
    }
    return result;
  };
  struct RunStat {
    std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
    uint64_t iters = 0, jit_ok = 0, jit_boundary = 0, jit_fail = 0;
    uint64_t decoded = 0, decoded_ops = 0, step_single = 0;
    uint64_t ext_pc = 0, compat = 0, direct_stub = 0, direct = 0;
    uint64_t start_pc = 0;
    uint64_t t_jit_ns = 0, t_dec_ns = 0, t_ext_ns = 0, t_direct_ns = 0;
    ~RunStat() {
      const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                          std::chrono::steady_clock::now() - t0)
                          .count();
      if (ms < 1000) return;
      __android_log_print(
          ANDROID_LOG_INFO, "NestVmRunStat",
          "tid=%d start=%llx ms=%lld iters=%llu jit=%llu bnd=%llu jfail=%llu dec=%llu decops=%llu step=%llu extpc=%llu compat=%llu dstub=%llu direct=%llu tjit=%lld tdec=%lld text=%lld tdir=%lld",
          static_cast<int>(::gettid()), (unsigned long long)start_pc,
          static_cast<long long>(ms), (unsigned long long)iters,
          (unsigned long long)jit_ok, (unsigned long long)jit_boundary,
          (unsigned long long)jit_fail, (unsigned long long)decoded,
          (unsigned long long)decoded_ops, (unsigned long long)step_single,
          (unsigned long long)ext_pc, (unsigned long long)compat,
          (unsigned long long)direct_stub, (unsigned long long)direct,
          (long long)(t_jit_ns/1000000), (long long)(t_dec_ns/1000000),
          (long long)(t_ext_ns/1000000), (long long)(t_direct_ns/1000000));
    }
  };
  RunStat run_stat;
  run_stat.start_pc = context_.pc;
  for (uint64_t step = 0; step < max_steps; ++step) {
    ++run_stat.iters;
    result.steps = step + 1;
    result.last_pc = context_.pc;
    if (context_.pc == kReturnSentinel) {
      result.termination = requested_termination_;
      result.ok = termination_requested_
                      ? requested_termination_ != A64CallTermination::kCancelled
                      : true;
      result.value = requested_termination_ == A64CallTermination::kCancelled
                         ? std::numeric_limits<uint64_t>::max()
                         : ReadX(0);
      result.float_value = ReadFloat(0);
      result.double_value = ReadDouble(0);
      if (requested_termination_ == A64CallTermination::kExited) {
#if defined(__ANDROID__)
        if (result.value == 134) {
          const size_t available = std::min(recent_count, recent_pcs.size());
          const size_t first = (recent_count - available) % recent_pcs.size();
          for (size_t index = 0; index < available; ++index) {
            const size_t slot = (first + index) % recent_pcs.size();
          }
        }
#endif
      }
      return result;
    }
    if (IsExternalThunkAddress(context_.pc)) {
      ++run_stat.ext_pc;
      if (PollCancellation()) continue;
      std::string external_error;
      const auto t_ext0 = std::chrono::steady_clock::now();
      const bool ok_ext = HandleExternal(context_.pc, &external_error);
      run_stat.t_ext_ns += std::chrono::duration_cast<std::chrono::nanoseconds>(
          std::chrono::steady_clock::now() - t_ext0).count();
      if (!ok_ext) {
        result.last_pc = context_.pc;
        result.error = external_error.empty()
                           ? "nativevm: external call failed"
                           : external_error;
        return result;
      }
      result.steps = step + 1;
      result.last_pc = context_.pc;
      continue;
    }
#if defined(__aarch64__)
    // guest 外部/JNI stub 尾跳宿主 compat bridge（ldr x16, token;
    // ldr x17, bridge; br x17）：JIT 执行到宿主函数地址时在这里分派外部
    // token，并把 LR（x30）作为返回 PC。直执行侧由 NestVmDirectCompatBridge
    // 汇编跳板完成同一语义。
    if (context_.pc == reinterpret_cast<uint64_t>(&NestVmDirectCompatBridge)) {
      ++run_stat.compat;
      if (PollCancellation()) continue;
      std::string bridge_error;
      const auto t_ext0 = std::chrono::steady_clock::now();
      const bool ok_bridge = HandleExternal(context_.x[16], &bridge_error);
      run_stat.t_ext_ns += std::chrono::duration_cast<std::chrono::nanoseconds>(
          std::chrono::steady_clock::now() - t_ext0).count();
      if (!ok_bridge) {
        result.last_pc = context_.pc;
        result.error = bridge_error.empty()
                           ? "nativevm: direct compat bridge dispatch failed"
                           : bridge_error;
        return result;
      }
      result.steps = step + 1;
      result.last_pc = context_.pc;
      continue;
    }
    // 混合直执行：guest 代码（JIT 块尾或解释器）跳转到已登记的原生热点
    // 函数入口时，在 C++ 分派点用 AArch64 跳板带入 guest 寄存器/栈/TLS 直接
    // 执行；返回后用 guest LR 继续走原 JIT/解释路径。未登记普通 PC 时这里
    // 只有一次 atomic 判空 + 一次二分查找。
    if (const uint64_t stub_target = NestVmResolveDirectGuestCallStub(context_.pc)) {
      ++run_stat.direct_stub;
      context_.pc = stub_target;
      result.last_pc = context_.pc;
      continue;
    }
    if (const std::vector<uint64_t>* direct_entries =
            direct_guest_entries_.load(std::memory_order_acquire)) {
      // 先用与 JIT 链式出口相同的 128KB 布隆表过滤绝大多数非直执行 PC，
      // 避免每个 JIT 块分派都做一次 5000+ 项二分查找；布隆假阳性只会
      // 多走一次二分查找，不影响正确性。
      const uint64_t direct_pc = context_.pc;
      const uint64_t db1 = direct_pc ^ (direct_pc >> 13);
      const uint32_t di1 = static_cast<uint32_t>((db1 >> 2) & 0x1FFFFu);
      const uint64_t db2 = (direct_pc >> 7) ^ (direct_pc >> 25);
      const uint32_t di2 = static_cast<uint32_t>(db2 & 0x1FFFFu);
      const bool maybe_direct =
          __atomic_load_n(&g_native_direct_bloom[di1], __ATOMIC_RELAXED) != 0 &&
          __atomic_load_n(&g_native_direct_bloom[di2], __ATOMIC_RELAXED) != 0;
      if (!direct_entries->empty() && maybe_direct &&
          std::binary_search(direct_entries->begin(), direct_entries->end(),
                             direct_pc)) {
        // 直执行入口不经过 Step/JIT 块边界的取消检查；频繁在
        // JIT 块尾与直执行热点函数之间往返的线程在 VM 收卷或
        // pthread_cancel 时必须在这里响应取消，否则会持续空转并
        // 阻断新 App 的启动。
        ++run_stat.direct;
        if (PollCancellation()) continue;
        // 进入直执行 guest 前把参数里指向 JIT-only/加固模块的函数指针改写为
        // guest-call stub（例如 JNI 传入的 jlong 回调地址），避免 native
        // blr/br 跳到未 RX 页触发 SEGV_ACCERR。
        for (int arg = 0; arg < 8; ++arg) {
          context_.x[arg] =
              NestVmRewriteDirectGuestCodePointer(context_.x[arg]);
        }
        const uint64_t target = context_.pc;
        const uint64_t return_pc = context_.x[30];
        const auto t_dir0 = std::chrono::steady_clock::now();
        NestVmDirectGuestCall(&context_, target);
        run_stat.t_direct_ns += std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now() - t_dir0).count();
        if (termination_requested_) {
          context_.pc = kReturnSentinel;
          continue;
        }
        if (return_pc == target) {
          // 正常调用指令不可能把 LR 设成函数入口本身；若出现（例如 guest
          // noreturn 调用意外返回后 fallthrough 到下一函数），直接退出该
          // guest 线程而不是原地无限直执行。
#if defined(__ANDROID__)
          __android_log_print(ANDROID_LOG_WARN, "NestVmDirect",
                              "invalid self-return target=0x%llx; exiting thread",
                              static_cast<unsigned long long>(target));
#endif
          RequestThreadExit(134);
          context_.pc = kReturnSentinel;
          continue;
        }
        context_.pc = return_pc;
        // 直执行热点调用可达每秒百万次：共享原子计数在多线程下造成缓存行
        // 争用。改为每线程累计，满 1M 次再汇入全局计数（仅用于诊断）。
        static thread_local uint64_t tl_direct_calls = 0;
        const uint64_t tl_calls = ++tl_direct_calls;
        const bool flush_direct_stat = (tl_calls & 0xfffffu) == 0;
        if (flush_direct_stat) {
          const uint64_t direct_calls =
              g_direct_guest_calls.fetch_add(0x100000u,
                                             std::memory_order_relaxed) +
              0x100000u;
#if defined(__ANDROID__)
        // 计数每 4M 次抽查一次，最多每 5 秒落一行；此前每 200k 次打印在
        // AutoDirect 全开后刷出上万行 logd，本身成为 UI 卡顿源之一。
        if ((direct_calls & 0x3fffffu) < 0x100000u) {
          static std::atomic<int64_t> last_log_ns{0};
          const int64_t now_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
              std::chrono::steady_clock::now().time_since_epoch()).count();
          int64_t prev = last_log_ns.load(std::memory_order_relaxed);
          if (now_ns - prev >= 5000000000ll &&
              last_log_ns.compare_exchange_strong(prev, now_ns,
                                                  std::memory_order_relaxed)) {
            __android_log_print(ANDROID_LOG_INFO, "NestVmDirect",
                                "guest direct calls=%llu last=0x%llx ret=0x%llx",
                                static_cast<unsigned long long>(direct_calls),
                                static_cast<unsigned long long>(target),
                                static_cast<unsigned long long>(return_pc));
          }
        }
#endif
        }
        result.steps = step + 1;
        result.last_pc = context_.pc;
        continue;
      }
    }
#endif
    size_t native_operations = 0;
    std::string native_error;
    const auto t_jit0 = std::chrono::steady_clock::now();
    const BlockRunResult native_result =
        TryExecuteNativeBlock(&native_operations, &native_error);
    run_stat.t_jit_ns += std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now() - t_jit0).count();
    if (context_.pc == kReturnSentinel) continue;
    if (native_result == BlockRunResult::kExecuted) {
      ++run_stat.jit_ok;
      if (native_operations > 1) step += native_operations - 1;
      result.steps = step + 1;
      result.last_pc = context_.pc;
      continue;
    }
    if (native_result == BlockRunResult::kRuntimeBoundary) {
      ++run_stat.jit_boundary;
      if (native_operations > 1) step += native_operations - 1;
      result.steps = step + 1;
      result.last_pc = context_.pc;
    }
    if (native_result == BlockRunResult::kFailed) {
      ++run_stat.jit_fail;
      result.last_pc = context_.pc;
      // guest 语义为 RWX 的页在宿主上只能映射为 RX（Android W^X），JIT 生成的
      // 原生写指令直接写入这类页会触发 SEGV_ACCERR。这里不是真正的 guest 故障：
      // 用解释器单步重放该指令，GuestAddressSpace::Write 会临时切 RW 写完再恢复
      // RX（运行时生成/自修改代码页在 RWX 语义下会命中该路径）。
      if (fault_kind_ == A64FaultKind::kSegv && fault_address_ != 0 &&
          address_space_.IsWritable(fault_address_) &&
          address_space_.IsExecutable(fault_address_)) {
        fault_kind_ = A64FaultKind::kNone;
        fault_address_ = 0;
        std::string step_error;
        if (Step(&step_error)) {
          result.steps = step + 1;
          result.last_pc = context_.pc;
          continue;
        }
        native_error = step_error;
      }
      bool handled = false;
      A64CallResult failure = make_failure(std::move(native_error), &handled);
      if (handled) continue;
      return failure;
    }
    if (native_result != BlockRunResult::kRuntimeBoundary) {
      size_t block_operations = 0;
      std::string block_error;
      const auto t_dec0 = std::chrono::steady_clock::now();
      const BlockRunResult block_result =
          ExecuteDecodedBlock(&block_operations, &block_error);
      run_stat.t_dec_ns += std::chrono::duration_cast<std::chrono::nanoseconds>(
          std::chrono::steady_clock::now() - t_dec0).count();
      if (block_result == BlockRunResult::kFailed) {
        if (TryArmInterpreterJitFallback(block_error)) continue;
        result.last_pc = context_.pc;
        bool handled = false;
        A64CallResult failure = make_failure(std::move(block_error), &handled);
        if (handled) continue;
        return failure;
      }
      if (block_result == BlockRunResult::kExecuted) {
        ++run_stat.decoded;
        run_stat.decoded_ops += block_operations;
        if (block_operations > 1) step += block_operations - 1;
        result.steps = step + 1;
        result.last_pc = context_.pc;
        continue;
      }
    }
    uint32_t traced_instruction = 0;
    const uint64_t traced_pc = context_.pc;
    if (address_space_.ReadU32(traced_pc, &traced_instruction)) {
      const size_t slot = recent_count % recent_pcs.size();
      recent_pcs[slot] = traced_pc;
      recent_instructions[slot] = traced_instruction;
      ++recent_count;
    }
    std::string error;
    ++run_stat.step_single;
    if (!Step(&error)) {
      if (TryArmInterpreterJitFallback(error)) continue;
      bool handled = false;
      A64CallResult failure = make_failure(std::move(error), &handled);
      if (handled) continue;
      return failure;
    }
  }
  result.error = "nativevm: instruction step limit exceeded";
#if defined(__ANDROID__)
  const size_t available = std::min(recent_count, recent_pcs.size());
  const size_t first = (recent_count - available) % recent_pcs.size();
  for (size_t index = 0; index < available; ++index) {
    const size_t slot = (first + index) % recent_pcs.size();
  }
#endif
  return result;
}


A64CallResult A64Cpu::CallTypedNested(uint64_t guest_pc, const uint64_t* gp,
                                      size_t gp_count, const uint64_t* fp,
                                      size_t fp_count,
                                      const uint64_t* stack_arguments,
                                      size_t stack_count, uint64_t max_steps) {
  const A64ThreadContext saved_context = context_;
  const bool saved_termination_requested = termination_requested_;
  const A64CallTermination saved_termination = requested_termination_;
  const uint64_t saved_return_value = requested_return_value_;
  A64CallResult result = CallTyped(guest_pc, gp, gp_count, fp, fp_count,
                                   stack_arguments, stack_count, max_steps);
  context_ = saved_context;
  termination_requested_ = saved_termination_requested;
  requested_termination_ = saved_termination;
  requested_return_value_ = saved_return_value;
  return result;
}

A64CallResult A64Cpu::CallNested(uint64_t guest_pc,
                                 const std::vector<uint64_t>& arguments,
                                 uint64_t max_steps) {
  return CallNested(guest_pc, arguments.data(), arguments.size(), max_steps);
}

A64CallResult A64Cpu::CallNested(uint64_t guest_pc, const uint64_t* arguments,
                                 size_t argument_count, uint64_t max_steps) {
  const A64ThreadContext saved_context = context_;
  const bool saved_termination_requested = termination_requested_;
  const A64CallTermination saved_termination = requested_termination_;
  const uint64_t saved_return_value = requested_return_value_;
  A64CallResult result = Call(guest_pc, arguments, argument_count, max_steps);
  context_ = saved_context;
  termination_requested_ = saved_termination_requested;
  requested_termination_ = saved_termination;
  requested_return_value_ = saved_return_value;
  return result;
}

bool A64Cpu::CallNestedFromContext(uint64_t target, uint64_t stack_pointer,
                                   uint64_t out_x[2], uint8_t out_v0[16],
                                   A64CallResult* result) {
  const A64ThreadContext saved_context = context_;
  const bool saved_termination_requested = termination_requested_;
  const A64CallTermination saved_termination = requested_termination_;
  const uint64_t saved_return_value = requested_return_value_;
  termination_requested_ = false;
  requested_termination_ = A64CallTermination::kReturned;
  context_.sp = stack_pointer;
  uint64_t gp[8] = {};
  for (int i = 0; i < 8; ++i) gp[i] = saved_context.x[i];
  // 不传 fp 参数给 CallTyped（它只写 v0..v7 低 64 位）；当前 context_.vector
  // 已保存完整 128-bit guest 参数，保持不动即可让嵌套 callee 读到完整值。
  A64CallResult local =
      CallTyped(target, gp, 8, nullptr, 0, nullptr, 0, 1ull << 40);
  const bool nested_termination = termination_requested_;
  const A64CallTermination nested_termination_kind = requested_termination_;
  const uint64_t nested_return_value = requested_return_value_;
  if (out_x != nullptr) {
    out_x[0] = context_.x[0];
    out_x[1] = context_.x[1];
  }
  if (out_v0 != nullptr) {
    std::memcpy(out_v0, context_.vector[0], 16);
  }
  context_ = saved_context;
  if (nested_termination) {
    termination_requested_ = true;
    requested_termination_ = nested_termination_kind;
    requested_return_value_ = nested_return_value;
    if (result != nullptr) *result = local;
    return false;
  }
  termination_requested_ = saved_termination_requested;
  requested_termination_ = saved_termination;
  requested_return_value_ = saved_return_value;
  if (result != nullptr) *result = local;
  return local.ok && local.termination == A64CallTermination::kReturned;
}

} // namespace nestvm::nativevm
