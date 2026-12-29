// 原生直执行试点 fixture：纯 AArch64 计算，不引用 libc/外部符号/TLS/栈保护，
// 覆盖循环热点、跨局部函数调用、4 个整数参数与栈上局部变量。
#include <stdint.h>

__attribute__((noinline, visibility("default")))
uint64_t direct_sum(uint64_t n) {
  uint64_t acc = 0x9e3779b97f4a7c15ull;
  for (uint64_t i = 0; i < n; ++i) {
    uint64_t x = i ^ (i >> 7) ^ (i << 13);
    acc += x * 0x100000001b3ull;
    if ((acc & 7u) == 3u) acc ^= (i << 3);
  }
  return acc;
}

__attribute__((noinline, visibility("default")))
static uint64_t direct_helper(uint64_t a, uint64_t b) {
  static const uint64_t salt[4] = {0x1111111122222222ull,
                                   0x3333333344444444ull,
                                   0x5555555566666666ull,
                                   0x7777777788888888ull};
  return (a * 33ull + b * 17ull) ^ salt[(a ^ b) & 3u];
}

__attribute__((noinline, visibility("default")))
uint64_t direct_mix(uint64_t a, uint64_t b, uint64_t c, uint64_t d) {
  uint64_t x = direct_helper(a, b);
  uint64_t y = direct_helper(c, d);
  return x + (y << 1) + direct_helper(x ^ y, a + c + d);
}

// hybrid guest->direct 分派测试：JIT 执行 direct_caller_sum，其内部 bl
// direct_sum 应被运行时分派到原生直执行入口；不内联保证存在真实调用点。
__attribute__((noinline, visibility("default")))
uint64_t direct_caller_sum(uint64_t n) {
  volatile uint64_t bias = 3;
  return direct_sum(n + bias) + 0x55u;
}

// TLS 切换测试：读取 TPIDR_EL0；两份独立代码，只登记 direct_get_tp_native。
__attribute__((noinline, visibility("default")))
uint64_t direct_get_tp_plain(void) {
  uint64_t value;
  __asm__ volatile("mrs %0, tpidr_el0" : "=r"(value));
  return value;
}

__attribute__((noinline, visibility("default")))
uint64_t direct_get_tp_native(void) {
  uint64_t value;
  __asm__ volatile("mrs %0, tpidr_el0" : "=r"(value));
  return value;
}
