// Java DEX JIT 冒烟：热点编译 + ARM64 执行 + 解释器兜底/混合执行。
//
// 手工构造最小 DEX（Ltest/T;），覆盖：
//   - int 算术/位移/字面量/类型转换（arith）
//   - 循环回边安全点（sumLoop）
//   - 数组 aget/aput/array-length（arrayOps）+ 空数组越界（boundsCheck）
//   - 实例字段 iget/iput（fieldOps）、静态字段 sget/sput（staticOps）
//   - long 运算（longOps）
//   - invoke-static/move-result helper（twice -> add）
//   - const-string helper（hello）
//   - 未覆盖 opcode bailout 回解释器（hybrid）
//   - JIT 内抛异常后被解释器 catch（safeLen）
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <new>
#include <string>
#include <thread>
#include <vector>

#include "core/builtins.h"
#include "core/class_linker.h"
#include "core/interpreter.h"
#include "core/java_jit.h"
#include "dex/dex_file.h"
#include "dex/opcodes.h"
#include "memory/heap.h"

namespace dex = nestvm::dex;

namespace {

int g_failures = 0;

#define CHECK(cond, msg)                                          \
  do {                                                            \
    if (!(cond)) {                                                \
      std::printf("FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__); \
      g_failures++;                                               \
    } else {                                                      \
      std::printf("PASS: %s\n", msg);                             \
    }                                                             \
  } while (0)

class DexBuilder {
 public:
  std::vector<uint8_t> b;

  void W8(uint8_t v) { b.push_back(v); }
  void W16(uint16_t v) {
    b.push_back(static_cast<uint8_t>(v));
    b.push_back(static_cast<uint8_t>(v >> 8));
  }
  void W32(uint32_t v) {
    for (int i = 0; i < 4; i++) b.push_back(static_cast<uint8_t>(v >> (8 * i)));
  }
  void Uleb(uint32_t v) {
    while (true) {
      uint8_t byte = v & 0x7fu;
      v >>= 7;
      if (v != 0) byte |= 0x80u;
      W8(byte);
      if (v == 0) break;
    }
  }
  void Patch32(size_t pos, uint32_t v) {
    for (int i = 0; i < 4; i++) b[pos + i] = static_cast<uint8_t>(v >> (8 * i));
  }
  void Align4() {
    while (b.size() % 4 != 0) b.push_back(0);
  }
  size_t Pos() const { return b.size(); }

  size_t WriteCodeItem(uint16_t regs, uint16_t ins, uint16_t outs,
                       const std::vector<uint16_t>& insns, bool with_try,
                       uint32_t handler_addr, uint32_t handler_type_idx) {
    Align4();
    size_t off = Pos();
    W16(regs);
    W16(ins);
    W16(outs);
    W16(with_try ? 1 : 0);
    W32(0);
    W32(static_cast<uint32_t>(insns.size()));
    for (uint16_t u : insns) W16(u);
    if (with_try) {
      Align4();
      W32(0);
      W16(static_cast<uint16_t>(handler_addr));  // insn_count（start=0）
      W16(1);
      Uleb(1);
      Uleb(1);
      Uleb(handler_type_idx);
      Uleb(handler_addr);
    }
    return off;
  }
};

// ---- 字符串表 ----
const char* kStrings[] = {
    "<init>",                          // 0
    "I",                               // 1
    "II",                              // 2
    "III",                             // 3
    "L",                               // 4
    "LL",                              // 5
    "Ljava/lang/ArithmeticException;", // 6
    "Ljava/lang/Object;",              // 7
    "Ljava/lang/String;",              // 8
    "Ltest/T;",                        // 9
    "V",                               // 10
    "VL",                              // 11
    "add",                             // 12
    "boom",                            // 13
    "caught",                          // 14
    "hello",                           // 15
    "mk",                              // 16
    "twice",                           // 17
    "uncaught",                        // 18
    "[I",                              // 19
    "Ljava/lang/NullPointerException;",// 20
    "IL",                              // 21
    "ILI",                             // 22
    "JJJ",                             // 23
    "J",                               // 24
    "sumLoop",                         // 25
    "arrayOps",                        // 26
    "fieldOps",                        // 27
    "value",                           // 28
    "sval",                            // 29
    "hybrid",                          // 30
    "safeLen",                         // 31
    "staticOps",                       // 32
    "longOps",                         // 33
    "arith",                           // 34
    "boundsCheck",                     // 35
    "divOps",                          // 36
    "divZero",                         // 37
    "litDiv",                          // 38
    "div2addr",                        // 39
    "rem2addr",                        // 40
    "longDiv",                         // 41
    "longRem",                         // 42
    "newInstanceOp",                   // 43
    "instanceOfOp",                    // 44
    "constClassOp",                    // 45
    "newArrayOp",                      // 46
    "filledArrayOp",                   // 47
    "aputObjectOp",                    // 48
    "throwCatch",                      // 49
    "monitorOp",                       // 50
    "fillDataOp",                      // 51
    "[Ljava/lang/Object;",             // 52
    "packedSwitch",                    // 53
    "sparseSwitch",                    // 54
    "floatOps",                        // 55
    "doubleOps",                       // 56
    "[J",                              // 57
    "wideCmp",                         // 58
};
constexpr size_t kNumStrings = sizeof(kStrings) / sizeof(kStrings[0]);

// ---- 类型表 ----
constexpr uint32_t kTypeArithEx = 0;
constexpr uint32_t kTypeObject = 1;
constexpr uint32_t kTypeString = 2;
constexpr uint32_t kTypeT = 3;
constexpr uint32_t kTypeI = 4;
constexpr uint32_t kTypeV = 5;
constexpr uint32_t kTypeArrI = 6;
constexpr uint32_t kTypeNpe = 7;
constexpr uint32_t kTypeJ = 8;
constexpr uint32_t kTypeArrObj = 9;
constexpr uint32_t kTypeArrJ = 10;
constexpr uint32_t kNumTypes = 11;

// ---- 方法 id ----
constexpr uint32_t kMAdd = 0;
constexpr uint32_t kMBoom = 1;
constexpr uint32_t kMCaught = 2;
constexpr uint32_t kMHello = 3;
constexpr uint32_t kMMk = 4;
constexpr uint32_t kMTwice = 5;
constexpr uint32_t kMUncaught = 6;
constexpr uint32_t kMStringInit = 7;
constexpr uint32_t kMArith = 8;
constexpr uint32_t kMSumLoop = 9;
constexpr uint32_t kMArrayOps = 10;
constexpr uint32_t kMFieldOps = 11;
constexpr uint32_t kMHybrid = 12;
constexpr uint32_t kMSafeLen = 13;
constexpr uint32_t kMStaticOps = 14;
constexpr uint32_t kMLongOps = 15;
constexpr uint32_t kMBoundsCheck = 16;
constexpr uint32_t kMDivOps = 17;
constexpr uint32_t kMDivZero = 18;
constexpr uint32_t kMLitDiv = 19;
constexpr uint32_t kMDiv2addr = 20;
constexpr uint32_t kMRem2addr = 21;
constexpr uint32_t kMLongDiv = 22;
constexpr uint32_t kMLongRem = 23;
constexpr uint32_t kMNewInstanceOp = 24;
constexpr uint32_t kMInstanceOfOp = 25;
constexpr uint32_t kMConstClassOp = 26;
constexpr uint32_t kMNewArrayOp = 27;
constexpr uint32_t kMFilledArrayOp = 28;
constexpr uint32_t kMAputObjectOp = 29;
constexpr uint32_t kMThrowCatch = 30;
constexpr uint32_t kMMonitorOp = 31;
constexpr uint32_t kMFillDataOp = 32;
constexpr uint32_t kMPackedSwitch = 33;
constexpr uint32_t kMSparseSwitch = 34;
constexpr uint32_t kMFloatOps = 35;
constexpr uint32_t kMDoubleOps = 36;
constexpr uint32_t kMWideCmp = 37;
constexpr uint32_t kNumMethods = 38;

// ---- 字段 id（按 class_idx, name_idx 排序：value(28) < sval(29)）----
constexpr uint32_t kFieldValue = 0;
constexpr uint32_t kFieldSval = 1;
constexpr uint32_t kNumFields = 2;

// 指令编码辅助
constexpr uint16_t Op12x(uint8_t op, uint32_t a, uint32_t b) {
  return static_cast<uint16_t>(op | ((a & 0xfu) << 8) | ((b & 0xfu) << 12));
}
constexpr uint16_t Op11x(uint8_t op, uint32_t a) {
  return static_cast<uint16_t>(op | ((a & 0xffu) << 8));
}
constexpr uint16_t Op21c(uint8_t op, uint32_t a, uint32_t idx) {
  (void)idx;
  return static_cast<uint16_t>(op | ((a & 0xffu) << 8));
}
constexpr uint16_t Op23x(uint8_t op, uint32_t a) {
  return static_cast<uint16_t>(op | ((a & 0xffu) << 8));
}
constexpr uint16_t Op22x(uint32_t b, uint32_t c) {
  return static_cast<uint16_t>((b & 0xffu) | ((c & 0xffu) << 8));
}
constexpr uint16_t Op22t(uint8_t op, uint32_t a, uint32_t b) {
  return static_cast<uint16_t>(op | ((a & 0xfu) << 8) | ((b & 0xfu) << 12));
}
constexpr uint16_t Op10t(uint8_t op, int32_t rel) {
  const uint8_t r = static_cast<uint8_t>(rel);
  return static_cast<uint16_t>(op | (static_cast<uint16_t>(r) << 8));
}
constexpr uint16_t Op11n(uint8_t op, uint32_t a, uint32_t lit) {
  return static_cast<uint16_t>(op | ((a & 0xfu) << 8) | ((lit & 0xfu) << 12));
}

std::vector<uint8_t> BuildDex() {
  DexBuilder d;
  d.b.resize(0x70, 0);

  size_t string_ids_pos = d.Pos();
  for (size_t i = 0; i < kNumStrings; i++) d.W32(0);

  size_t type_ids_pos = d.Pos();
  d.W32(6);   // 0 ArithmeticException
  d.W32(7);   // 1 Object
  d.W32(8);   // 2 String
  d.W32(9);   // 3 T
  d.W32(1);   // 4 I
  d.W32(10);  // 5 V
  d.W32(19);  // 6 [I
  d.W32(20);  // 7 NPE
  d.W32(24);  // 8 J
  d.W32(52);  // 9 [Ljava/lang/Object;
  d.W32(57);  // 10 [J

  // proto_ids
  size_t proto_ids_pos = d.Pos();
  d.W32(3); d.W32(kTypeI); size_t p0 = d.Pos(); d.W32(0);       // 0 (II)I
  d.W32(2); d.W32(kTypeI); size_t p1 = d.Pos(); d.W32(0);       // 1 (I)I
  d.W32(4); d.W32(kTypeString); d.W32(0);                       // 2 ()String
  d.W32(5); d.W32(kTypeString); size_t p3 = d.Pos(); d.W32(0);  // 3 (String)String
  d.W32(11); d.W32(kTypeV); size_t p4 = d.Pos(); d.W32(0);      // 4 (String)V
  d.W32(1); d.W32(kTypeI); d.W32(0);                            // 5 ()I
  d.W32(21); d.W32(kTypeI); size_t p6 = d.Pos(); d.W32(0);      // 6 ([I)I
  d.W32(22); d.W32(kTypeI); size_t p7 = d.Pos(); d.W32(0);      // 7 (T,I)I
  d.W32(23); d.W32(kTypeJ); size_t p8 = d.Pos(); d.W32(0);      // 8 (JJ)J

  // field_ids（8B：class_idx u2, type_idx u2, name_idx u4）
  size_t field_ids_pos = d.Pos();
  auto FieldId = [&d](uint16_t cls, uint16_t type, uint32_t name) {
    d.W16(cls);
    d.W16(type);
    d.W32(name);
  };
  FieldId(kTypeT, kTypeI, 28);  // 0 value
  FieldId(kTypeT, kTypeI, 29);  // 1 sval

  // method_ids
  size_t method_ids_pos = d.Pos();
  auto MethodId = [&d](uint16_t cls, uint16_t proto, uint32_t name) {
    d.W16(cls);
    d.W16(proto);
    d.W32(name);
  };
  MethodId(kTypeT, 0, 12);  // 0 add(II)I
  MethodId(kTypeT, 0, 13);  // 1 boom(II)I
  MethodId(kTypeT, 5, 14);  // 2 caught()I
  MethodId(kTypeT, 2, 15);  // 3 hello()String
  MethodId(kTypeT, 3, 16);  // 4 mk(String)String
  MethodId(kTypeT, 1, 17);  // 5 twice(I)I
  MethodId(kTypeT, 0, 18);  // 6 uncaught(II)I
  MethodId(kTypeString, 4, 0);  // 7 String.<init>(String)
  MethodId(kTypeT, 0, 34);  // 8 arith(II)I
  MethodId(kTypeT, 1, 25);  // 9 sumLoop(I)I
  MethodId(kTypeT, 6, 26);  // 10 arrayOps([I)I
  MethodId(kTypeT, 7, 27);  // 11 fieldOps(T,I)I
  MethodId(kTypeT, 1, 30);  // 12 hybrid(I)I
  MethodId(kTypeT, 6, 31);  // 13 safeLen([I)I
  MethodId(kTypeT, 1, 32);  // 14 staticOps(I)I
  MethodId(kTypeT, 8, 33);  // 15 longOps(JJ)J
  MethodId(kTypeT, 6, 35);  // 16 boundsCheck([I)I
  MethodId(kTypeT, 0, 36);  // 17 divOps(II)I
  MethodId(kTypeT, 0, 37);  // 18 divZero(II)I
  MethodId(kTypeT, 1, 38);  // 19 litDiv(I)I
  MethodId(kTypeT, 1, 39);  // 20 div2addr(I)I
  MethodId(kTypeT, 1, 40);  // 21 rem2addr(I)I
  MethodId(kTypeT, 8, 41);  // 22 longDiv(JJ)J
  MethodId(kTypeT, 8, 42);  // 23 longRem(JJ)J
  MethodId(kTypeT, 5, 43);  // 24 newInstanceOp()I
  MethodId(kTypeT, 5, 44);  // 25 instanceOfOp()I
  MethodId(kTypeT, 5, 45);  // 26 constClassOp()I
  MethodId(kTypeT, 1, 46);  // 27 newArrayOp(I)I
  MethodId(kTypeT, 5, 47);  // 28 filledArrayOp()I
  MethodId(kTypeT, 5, 48);  // 29 aputObjectOp()I
  MethodId(kTypeT, 5, 49);  // 30 throwCatch()I
  MethodId(kTypeT, 5, 50);  // 31 monitorOp()I
  MethodId(kTypeT, 5, 51);  // 32 fillDataOp()I
  MethodId(kTypeT, 1, 53);  // 33 packedSwitch(I)I
  MethodId(kTypeT, 1, 54);  // 34 sparseSwitch(I)I
  MethodId(kTypeT, 5, 55);  // 35 floatOps()I
  MethodId(kTypeT, 5, 56);  // 36 doubleOps()I
  MethodId(kTypeT, 5, 58);  // 37 wideCmp()I

  // class_defs
  size_t class_defs_pos = d.Pos();
  d.W32(kTypeT);
  d.W32(0x1);
  d.W32(kTypeObject);
  d.W32(0);
  d.W32(0xffffffff);
  d.W32(0);
  size_t class_data_patch = d.Pos();
  d.W32(0);
  d.W32(0);

  uint32_t data_off = static_cast<uint32_t>(d.Pos());

  d.Align4();
  uint32_t tl_ii = static_cast<uint32_t>(d.Pos());
  d.W32(2); d.W16(kTypeI); d.W16(kTypeI);
  d.Align4();
  uint32_t tl_i = static_cast<uint32_t>(d.Pos());
  d.W32(1); d.W16(kTypeI);
  d.Align4();
  uint32_t tl_str = static_cast<uint32_t>(d.Pos());
  d.W32(1); d.W16(kTypeString);
  d.Align4();
  uint32_t tl_arr = static_cast<uint32_t>(d.Pos());
  d.W32(1); d.W16(kTypeArrI);
  d.Align4();
  uint32_t tl_ti = static_cast<uint32_t>(d.Pos());
  d.W32(2); d.W16(kTypeT); d.W16(kTypeI);
  d.Align4();
  uint32_t tl_jj = static_cast<uint32_t>(d.Pos());
  d.W32(2); d.W16(kTypeJ); d.W16(kTypeJ);
  d.Patch32(p0, tl_ii);
  d.Patch32(p1, tl_i);
  d.Patch32(p3, tl_str);
  d.Patch32(p4, tl_str);
  d.Patch32(p6, tl_arr);
  d.Patch32(p7, tl_ti);
  d.Patch32(p8, tl_jj);

  for (size_t i = 0; i < kNumStrings; i++) {
    uint32_t off = static_cast<uint32_t>(d.Pos());
    d.Patch32(string_ids_pos + i * 4, off);
    const char* s = kStrings[i];
    d.Uleb(static_cast<uint32_t>(std::strlen(s)));
    for (const char* c = s; *c != 0; c++) d.W8(static_cast<uint8_t>(*c));
    d.W8(0);
  }

  // ---- code items ----
  size_t code_add = d.WriteCodeItem(3, 2, 0, {0x0090, 0x0201, 0x000F}, false, 0, 0);
  size_t code_boom = d.WriteCodeItem(3, 2, 0, {0x0093, 0x0201, 0x000F}, false, 0, 0);
  size_t code_twice = d.WriteCodeItem(3, 1, 2,
      {0x2071, kMAdd, 0x0022, 0x000A, 0x000F}, false, 0, 0);
  size_t code_hello = d.WriteCodeItem(1, 0, 0, {0x001A, 15, 0x0011}, false, 0, 0);
  size_t code_mk = d.WriteCodeItem(2, 1, 2,
      {0x0022, kTypeString, 0x2070, kMStringInit, 0x0010, 0x0011}, false, 0, 0);
  size_t code_caught = d.WriteCodeItem(3, 0, 2,
      {0x1012, 0x0112, 0x2071, kMBoom, 0x0010, 0x000A, 0x000F,
       0x000D, 0x0013, 0x002A, 0x000F},
      true, 7, kTypeArithEx);
  size_t code_uncaught = d.WriteCodeItem(3, 2, 2,
      {0x2071, kMBoom, 0x0021, 0x000A, 0x000F}, false, 0, 0);

  // arith(II)I: v2=a, v3=b
  std::vector<uint16_t> arith = {
      Op11n(dex::kConst4, 0, 0),                 // const/4 v0, 0
      Op23x(dex::kAddInt, 0), Op22x(2, 3),       // add-int v0, v2, v3
      Op23x(dex::kSubInt, 1), Op22x(2, 3),       // sub-int v1, v2, v3
      Op23x(dex::kXorInt, 0), Op22x(0, 1),       // xor-int v0, v0, v1
      0x00DA, 0x0300,                            // mul-int/lit8 v0, v0, 3
      0x00D0, 0x0064,                            // add-int/lit16 v0, v0, 100
      0x00D1, 0x0032,                            // rsub-int v0, v0, 50
      0x01E1, 0x0200,                            // shr-int/lit8 v1, v0, 2
      0x02E2, 0x0100,                            // ushr-int/lit8 v2, v0, 1
      Op23x(dex::kAndInt, 0), Op22x(1, 2),       // and-int v0, v1, v2
      Op12x(dex::kIntToByte, 0, 0),              // int-to-byte v0, v0
      Op11x(dex::kReturn, 0),                    // return v0
  };
  size_t code_arith = d.WriteCodeItem(4, 2, 0, arith, false, 0, 0);

  // sumLoop(I)I: v3=n
  std::vector<uint16_t> sum_loop = {
      Op11n(dex::kConst4, 0, 0),                 // pc0: const/4 v0, 0
      Op11n(dex::kConst4, 1, 0),                 // pc1: const/4 v1, 0
      Op22t(dex::kIfGe, 1, 3), 9,                // pc2: if-ge v1, v3, +9 -> pc11
      0x02DA, 0x0301,                            // pc4: mul-int/lit8 v2, v1, 3
      Op23x(dex::kAddInt, 0), Op22x(0, 2),       // pc6: add-int v0, v0, v2
      0x01D8, 0x0101,                            // pc8: add-int/lit8 v1, v1, 1
      Op10t(dex::kGoto, -8),                     // pc10: goto pc2
      Op11x(dex::kReturn, 0),                    // pc11: return v0
  };
  size_t code_sum = d.WriteCodeItem(4, 1, 0, sum_loop, false, 0, 0);

  // arrayOps([I)I: v4=arr
  std::vector<uint16_t> array_ops = {
      Op11n(dex::kConst4, 0, 0),                 // pc0: const/4 v0, 0
      Op11n(dex::kConst4, 1, 0),                 // pc1: const/4 v1, 0
      Op12x(dex::kArrayLength, 2, 4),            // pc2: array-length v2, v4
      Op22t(dex::kIfGe, 1, 2), 9,                // pc3: if-ge v1,v2,+9 -> pc12
      Op23x(dex::kAget, 3), Op22x(4, 1),         // pc5: aget v3, v4, v1
      Op23x(dex::kAddInt, 0), Op22x(0, 3),       // pc7: add-int v0, v0, v3
      0x01D8, 0x0101,                            // pc9: add-int/lit8 v1, v1, 1
      Op10t(dex::kGoto, -8),                     // pc11: goto pc3
      Op11n(dex::kConst4, 3, 7),                 // pc12: const/4 v3, 7
      Op11n(dex::kConst4, 1, 0),                 // pc13: const/4 v1, 0
      Op23x(dex::kAput, 3), Op22x(4, 1),         // pc14: aput v3, v4, v1
      Op23x(dex::kAget, 3), Op22x(4, 1),         // pc16: aget v3, v4, v1
      Op23x(dex::kAddInt, 0), Op22x(0, 3),       // pc18: add-int v0, v0, v3
      Op11x(dex::kReturn, 0),                    // pc20: return v0
  };
  size_t code_array = d.WriteCodeItem(5, 1, 0, array_ops, false, 0, 0);

  // fieldOps(T,I)I: v2=obj, v3=x
  std::vector<uint16_t> field_ops = {
      static_cast<uint16_t>(dex::kIget | (0 << 8) | (2 << 12)), (uint16_t)kFieldValue,
      Op23x(dex::kAddInt, 0), Op22x(0, 3),
      static_cast<uint16_t>(dex::kIput | (0 << 8) | (2 << 12)), (uint16_t)kFieldValue,
      Op11x(dex::kReturn, 0),
  };
  size_t code_field = d.WriteCodeItem(4, 2, 0, field_ops, false, 0, 0);

  // hybrid(I)I: v1=x；第一条覆盖 op，第二条 div-int/lit8 未覆盖 -> bailout
  std::vector<uint16_t> hybrid = {
      0x00D8, 0x0501,                            // pc0: add-int/lit8 v0, v1, 5
      0x00DB, 0x0200,                            // pc2: div-int/lit8 v0, v0, 2
      Op11x(dex::kReturn, 0),                    // pc4: return v0
  };
  size_t code_hybrid = d.WriteCodeItem(2, 1, 0, hybrid, false, 0, 0);

  // safeLen([I)I: try { array-length; return } catch (NPE) { return 99 }
  std::vector<uint16_t> safe_len = {
      Op12x(dex::kArrayLength, 0, 1),
      Op11x(dex::kReturn, 0),
      Op11x(dex::kMoveException, 0),
      Op21c(dex::kConst16, 0, 0), 99,
      Op11x(dex::kReturn, 0),
  };
  size_t code_safe_len = d.WriteCodeItem(2, 1, 0, safe_len, true, 2, kTypeNpe);

  // staticOps(I)I: v2=x
  std::vector<uint16_t> static_ops = {
      Op21c(dex::kSput, 2, 0), (uint16_t)kFieldSval,
      Op21c(dex::kSget, 0, 0), (uint16_t)kFieldSval,
      0x00D8, 0x0500,                            // add-int/lit8 v0, v0, 5
      Op11x(dex::kReturn, 0),
  };
  size_t code_static = d.WriteCodeItem(3, 1, 0, static_ops, false, 0, 0);

  // longOps(JJ)J: v2/v3=a, v4/v5=b
  std::vector<uint16_t> long_ops = {
      Op23x(dex::kAddLong, 0), Op22x(2, 4),
      Op23x(dex::kMulLong, 0), Op22x(0, 2),
      Op11x(dex::kReturnWide, 0),
  };
  size_t code_long = d.WriteCodeItem(6, 4, 0, long_ops, false, 0, 0);

  // boundsCheck([I)I: v1=arr
  std::vector<uint16_t> bounds_check = {
      Op11n(dex::kConst4, 0, 0),
      Op23x(dex::kAget, 0), Op22x(1, 0),
      Op11x(dex::kReturn, 0),
  };
  size_t code_bounds = d.WriteCodeItem(2, 1, 0, bounds_check, false, 0, 0);

  // divOps(II)I: (a/b)*100 + (a%b)
  std::vector<uint16_t> div_ops = {
      Op23x(dex::kDivInt, 0), Op22x(2, 3),
      Op23x(dex::kRemInt, 1), Op22x(2, 3),
      0x00DA, 0x6400,                             // mul-int/lit8 v0, v0, 100
      Op23x(dex::kAddInt, 0), Op22x(0, 1),
      Op11x(dex::kReturn, 0),
  };
  size_t code_div_ops = d.WriteCodeItem(4, 2, 0, div_ops, false, 0, 0);

  // divZero(II)I: try { return a/b } catch (ArithmeticException) { return 77 }
  std::vector<uint16_t> div_zero = {
      Op23x(dex::kDivInt, 0), Op22x(2, 3),
      Op11x(dex::kReturn, 0),
      Op11x(dex::kMoveException, 0),
      Op21c(dex::kConst16, 0, 0), 77,
      Op11x(dex::kReturn, 0),
  };
  size_t code_div_zero = d.WriteCodeItem(4, 2, 0, div_zero, true, 3, kTypeArithEx);

  // litDiv(I)I: 100/7 => 14; 14/3(lit16) => 4; 4%3 => 1; 1%2(lit16) => 1
  std::vector<uint16_t> lit_div = {
      Op21c(dex::kConst16, 0, 0), 100,
      0x00DB, 0x0700,                             // div-int/lit8 v0, v0, 7
      0x00D3, 3,                                  // div-int/lit16 v0, v0, 3
      0x00DC, 0x0300,                             // rem-int/lit8 v0, v0, 3
      0x00D4, 2,                                  // rem-int/lit16 v0, v0, 2
      Op11x(dex::kReturn, 0),
  };
  size_t code_lit_div = d.WriteCodeItem(2, 1, 0, lit_div, false, 0, 0);

  // div2addr(I)I: v0=100; v0 /= v1; return v0
  std::vector<uint16_t> div_2addr = {
      Op21c(dex::kConst16, 0, 0), 100,
      static_cast<uint16_t>(dex::kDivInt2addr | (0u << 8) | (1u << 12)),
      Op11x(dex::kReturn, 0),
  };
  size_t code_div_2addr = d.WriteCodeItem(2, 1, 0, div_2addr, false, 0, 0);

  // rem2addr(I)I: v0=100; v0 %= v1; return v0
  std::vector<uint16_t> rem_2addr = {
      Op21c(dex::kConst16, 0, 0), 100,
      static_cast<uint16_t>(dex::kRemInt2addr | (0u << 8) | (1u << 12)),
      Op11x(dex::kReturn, 0),
  };
  size_t code_rem_2addr = d.WriteCodeItem(2, 1, 0, rem_2addr, false, 0, 0);

  // longDiv(JJ)J: v2/v3=a, v4/v5=b -> v0 = a / b
  std::vector<uint16_t> long_div = {
      Op23x(dex::kDivLong, 0), Op22x(2, 4),
      Op11x(dex::kReturnWide, 0),
  };
  size_t code_long_div = d.WriteCodeItem(6, 4, 0, long_div, false, 0, 0);

  // longRem(JJ)J: v2/v3=a, v4/v5=b -> v0 = a % b
  std::vector<uint16_t> long_rem = {
      Op23x(dex::kRemLong, 0), Op22x(2, 4),
      Op11x(dex::kReturnWide, 0),
  };
  size_t code_long_rem = d.WriteCodeItem(6, 4, 0, long_rem, false, 0, 0);

  // newInstanceOp()I: new T; check-cast T; return obj != null ? 1 : 0
  std::vector<uint16_t> new_instance_op = {
      Op21c(dex::kNewInstance, 0, 0), 3,
      Op21c(dex::kCheckCast, 0, 0), 3,
      Op11n(dex::kConst4, 1, 0),
      static_cast<uint16_t>(dex::kIfEqz | (0u << 8)), 3,
      Op11n(dex::kConst4, 1, 1),
      Op11x(dex::kReturn, 1),
  };
  size_t code_new_instance = d.WriteCodeItem(3, 0, 0, new_instance_op, false, 0, 0);

  // instanceOfOp()I: new T; instance-of v1, v0, T; return v1
  std::vector<uint16_t> instance_of_op = {
      Op21c(dex::kNewInstance, 0, 0), 3,
      static_cast<uint16_t>(dex::kInstanceOf | (1u << 8) | (0u << 12)), 3,
      Op11x(dex::kReturn, 1),
  };
  size_t code_instance_of = d.WriteCodeItem(2, 0, 0, instance_of_op, false, 0, 0);

  // constClassOp()I: const-class v0, T; return v0 != null ? 1 : 0
  std::vector<uint16_t> const_class_op = {
      Op21c(dex::kConstClass, 0, 0), 3,
      Op11n(dex::kConst4, 1, 0),
      static_cast<uint16_t>(dex::kIfEqz | (0u << 8)), 3,
      Op11n(dex::kConst4, 1, 1),
      Op11x(dex::kReturn, 1),
  };
  size_t code_const_class = d.WriteCodeItem(2, 0, 0, const_class_op, false, 0, 0);

  // newArrayOp(I)I: new int[v1]; return array-length
  std::vector<uint16_t> new_array_op = {
      static_cast<uint16_t>(dex::kNewArray | (0u << 8) | (1u << 12)), 6,
      Op12x(dex::kArrayLength, 0, 0),
      Op11x(dex::kReturn, 0),
  };
  size_t code_new_array = d.WriteCodeItem(2, 1, 0, new_array_op, false, 0, 0);

  // filledArrayOp()I: new int[]{10,20,30}; return len + a[1] = 23
  std::vector<uint16_t> filled_array_op = {
      Op21c(dex::kConst16, 0, 0), 10,
      Op21c(dex::kConst16, 1, 0), 20,
      Op21c(dex::kConst16, 2, 0), 30,
      static_cast<uint16_t>(dex::kFilledNewArray | (3u << 12)), 6, 0x0210,
      Op11x(dex::kMoveResultObject, 0),
      Op12x(dex::kArrayLength, 1, 0),
      Op11n(dex::kConst4, 3, 1),
      Op23x(dex::kAget, 2), Op22x(0, 3),
      Op23x(dex::kAddInt, 1), Op22x(1, 2),
      Op11x(dex::kReturn, 1),
  };
  size_t code_filled_array = d.WriteCodeItem(4, 0, 0, filled_array_op, false, 0, 0);

  // aputObjectOp()I: Object[2]; a[0]="hello"; return a[0] != null ? 1 : 0
  std::vector<uint16_t> aput_object_op = {
      Op11n(dex::kConst4, 1, 2),
      static_cast<uint16_t>(dex::kNewArray | (0u << 8) | (1u << 12)), kTypeArrObj,
      Op11n(dex::kConst4, 1, 0),
      Op21c(dex::kConstString, 2, 0), 15,
      static_cast<uint16_t>(dex::kAputObject | (2u << 8)), 0x0100,
      static_cast<uint16_t>(dex::kAgetObject | (3u << 8)), 0x0100,
      Op11n(dex::kConst4, 0, 0),
      static_cast<uint16_t>(dex::kIfEqz | (3u << 8)), 3,
      Op11n(dex::kConst4, 0, 1),
      Op11x(dex::kReturn, 0),
  };
  size_t code_aput_object = d.WriteCodeItem(4, 0, 0, aput_object_op, false, 0, 0);

  // throwCatch()I: try { throw null } catch (NPE) { return 5 }
  std::vector<uint16_t> throw_catch = {
      Op11n(dex::kConst4, 0, 0),
      Op11x(dex::kThrow, 0),
      Op11x(dex::kReturn, 0),
      Op11x(dex::kMoveException, 0),
      Op21c(dex::kConst16, 0, 0), 5,
      Op11x(dex::kReturn, 0),
  };
  size_t code_throw_catch = d.WriteCodeItem(2, 0, 0, throw_catch, true, 3, kTypeNpe);

  // monitorOp()I: new T; synchronized(obj) {}; return 1
  std::vector<uint16_t> monitor_op = {
      Op21c(dex::kNewInstance, 0, 0), 3,
      Op11x(dex::kMonitorEnter, 0),
      Op11x(dex::kMonitorExit, 0),
      Op11n(dex::kConst4, 1, 1),
      Op11x(dex::kReturn, 1),
  };
  size_t code_monitor = d.WriteCodeItem(2, 0, 0, monitor_op, false, 0, 0);

  // fillDataOp()I: new int[3]; fill-array-data {11,22,33}; return a[1] = 22
  std::vector<uint16_t> fill_data = {
      Op11n(dex::kConst4, 1, 3),
      static_cast<uint16_t>(dex::kNewArray | (0u << 8) | (1u << 12)), 6,
      static_cast<uint16_t>(dex::kFillArrayData | (0u << 8)), 7, 0,
      Op11n(dex::kConst4, 2, 1),
      Op23x(dex::kAget, 1), Op22x(0, 2),
      Op11x(dex::kReturn, 1),
      0x0300, 4, 3, 0,
      11, 0, 22, 0, 33, 0,
  };
  size_t code_fill_data = d.WriteCodeItem(3, 0, 0, fill_data, false, 0, 0);

  // packedSwitch(I)I: switch(v1) 0->4, 1->5, 2->6, default->7
  std::vector<uint16_t> packed_switch = {
      static_cast<uint16_t>(dex::kPackedSwitch | (1u << 8)), 12, 0,
      Op11n(dex::kConst4, 0, 7), Op11x(dex::kReturn, 0),
      Op11n(dex::kConst4, 0, 4), Op11x(dex::kReturn, 0),
      Op11n(dex::kConst4, 0, 5), Op11x(dex::kReturn, 0),
      Op11n(dex::kConst4, 0, 6), Op11x(dex::kReturn, 0),
      0x0000,
      0x0100, 3, 0, 0,
      5, 0, 7, 0, 9, 0,
  };
  size_t code_packed_switch = d.WriteCodeItem(2, 1, 0, packed_switch, false, 0, 0);

  // sparseSwitch(I)I: keys 100->5, -7->6, 1000->7, default->7
  std::vector<uint16_t> sparse_switch = {
      static_cast<uint16_t>(dex::kSparseSwitch | (1u << 8)), 12, 0,
      Op11n(dex::kConst4, 0, 7), Op11x(dex::kReturn, 0),
      Op11n(dex::kConst4, 0, 5), Op11x(dex::kReturn, 0),
      Op11n(dex::kConst4, 0, 6), Op11x(dex::kReturn, 0),
      Op11n(dex::kConst4, 0, 7), Op11x(dex::kReturn, 0),
      0x0000,
      0x0200, 3,
      100, 0, 0xFFF9, 0xFFFF, 1000, 0,
      5, 0, 7, 0, 9, 0,
  };
  size_t code_sparse_switch = d.WriteCodeItem(2, 1, 0, sparse_switch, false, 0, 0);

  // floatOps()I: 3.0/1.5/2.0/NaN 标量 float 算术、比较与转换 -> 25
  std::vector<uint16_t> float_ops = {
      Op21c(dex::kConstHigh16, 0, 0), 0x4040,    // v0 = 3.0f
      Op21c(dex::kConstHigh16, 1, 0), 0x3FC0,    // v1 = 1.5f
      Op23x(dex::kAddFloat, 2), Op22x(0, 1),     // 4.5
      Op23x(dex::kSubFloat, 2), Op22x(2, 1),     // 3.0
      Op23x(dex::kMulFloat, 2), Op22x(2, 0),     // 9.0
      Op23x(dex::kDivFloat, 2), Op22x(2, 0),     // 3.0
      Op12x(dex::kNegFloat, 2, 2),               // -3.0
      Op21c(dex::kConstHigh16, 3, 0), 0x4000,    // v3 = 2.0f
      Op23x(dex::kRemFloat, 4), Op22x(2, 3),     // -1.0f
      Op23x(dex::kAddFloat, 4), Op22x(4, 3),     // 1.0f
      Op12x(dex::kFloatToInt, 5, 4),             // v5 = 1
      Op21c(dex::kConstHigh16, 2, 0), 0x40A0,    // v2 = 5.0f
      Op21c(dex::kConstHigh16, 3, 0), 0x4080,    // v3 = 4.0f
      Op12x(dex::kAddFloat2addr, 2, 3),          // 9.0f
      Op12x(dex::kFloatToInt, 6, 2),             // v6 = 9
      Op23x(dex::kAddInt, 5), Op22x(5, 6),       // v5 = 10
      Op11n(dex::kConst4, 2, 7),
      Op12x(dex::kIntToFloat, 2, 2),             // 7.0f
      Op12x(dex::kFloatToInt, 3, 2),             // 7
      Op23x(dex::kAddInt, 5), Op22x(5, 3),       // v5 = 17
      Op23x(dex::kCmplFloat, 6), Op22x(0, 1),    // 1
      Op23x(dex::kCmpgFloat, 7), Op22x(0, 1),    // 1
      Op23x(dex::kAddInt, 6), Op22x(6, 7),       // 2
      Op23x(dex::kAddInt, 5), Op22x(5, 6),       // v5 = 19
      Op21c(dex::kConstHigh16, 7, 0), 0x7FC0,    // NaN
      Op23x(dex::kCmplFloat, 4), Op22x(7, 0),    // -1
      Op23x(dex::kCmpgFloat, 6), Op22x(7, 0),    // 1
      Op23x(dex::kAddInt, 4), Op22x(4, 6),       // 0
      Op23x(dex::kAddInt, 5), Op22x(5, 4),       // v5 = 19
      Op21c(dex::kConstHigh16, 7, 0), 0x40C0,    // 6.0f
      Op12x(dex::kFloatToLong, 8, 7),            // v8/v9 = 6L
      Op12x(dex::kLongToFloat, 7, 8),            // 6.0f
      Op12x(dex::kFloatToInt, 4, 7),             // 6
      Op23x(dex::kAddInt, 5), Op22x(5, 4),       // v5 = 25
      Op11x(dex::kReturn, 5),
  };
  size_t code_float_ops = d.WriteCodeItem(10, 0, 0, float_ops, false, 0, 0);

  // doubleOps()I: double 算术/比较/NaN/转换 -> 27（wide 寄存器按对占用）
  std::vector<uint16_t> double_ops = {
      Op21c(dex::kConstWideHigh16, 0, 0), 0x4008,  // v0/v1 = 3.0
      Op21c(dex::kConstWideHigh16, 2, 0), 0x3FF8,  // v2/v3 = 1.5
      Op23x(dex::kAddDouble, 4), Op22x(0, 2),      // 4.5
      Op23x(dex::kSubDouble, 4), Op22x(4, 2),      // 3.0
      Op23x(dex::kMulDouble, 4), Op22x(4, 0),      // 9.0
      Op23x(dex::kDivDouble, 4), Op22x(4, 0),      // 3.0
      Op12x(dex::kNegDouble, 4, 4),                // -3.0
      Op21c(dex::kConstWideHigh16, 6, 0), 0x4000,  // v6/v7 = 2.0
      Op23x(dex::kRemDouble, 8), Op22x(4, 6),      // -1.0
      Op23x(dex::kAddDouble, 8), Op22x(8, 6),      // 1.0
      Op12x(dex::kDoubleToInt, 10, 8),             // v10 = 1
      Op21c(dex::kConstWide16, 8, 0), 5,           // v8/v9 = 5L
      Op12x(dex::kLongToDouble, 8, 8),             // 5.0
      Op12x(dex::kDoubleToInt, 11, 8),             // 5
      Op23x(dex::kAddInt, 10), Op22x(10, 11),      // v10 = 6
      Op11n(dex::kConst4, 8, 7),
      Op12x(dex::kIntToDouble, 8, 8),              // 7.0
      Op12x(dex::kDoubleToInt, 11, 8),             // 7
      Op23x(dex::kAddInt, 10), Op22x(10, 11),      // v10 = 13
      Op21c(dex::kConstWideHigh16, 4, 0), 0x4014,  // 5.0
      Op21c(dex::kConstWideHigh16, 6, 0), 0x4010,  // 4.0
      Op12x(dex::kAddDouble2addr, 4, 6),           // 9.0
      Op12x(dex::kDoubleToInt, 11, 4),             // 9
      Op23x(dex::kAddInt, 10), Op22x(10, 11),      // v10 = 22
      Op23x(dex::kCmplDouble, 12), Op22x(0, 2),    // 1
      Op23x(dex::kCmpgDouble, 13), Op22x(0, 2),    // 1
      Op23x(dex::kAddInt, 12), Op22x(12, 13),      // 2
      Op23x(dex::kAddInt, 10), Op22x(10, 12),      // v10 = 24
      Op21c(dex::kConstWide, 8, 0), 0, 0, 0, 0x7FF8, // NaN
      Op23x(dex::kCmplDouble, 12), Op22x(8, 0),    // -1
      Op23x(dex::kCmpgDouble, 13), Op22x(8, 0),    // 1
      Op23x(dex::kAddInt, 12), Op22x(12, 13),      // 0
      Op23x(dex::kAddInt, 10), Op22x(10, 12),      // v10 = 24
      Op12x(dex::kDoubleToFloat, 11, 0),           // 3.0f
      Op12x(dex::kFloatToDouble, 11, 11),          // 3.0
      Op12x(dex::kDoubleToInt, 13, 11),            // 3
      Op23x(dex::kAddInt, 10), Op22x(10, 13),      // v10 = 27
      Op11x(dex::kReturn, 10),
  };
  size_t code_double_ops = d.WriteCodeItem(14, 0, 0, double_ops, false, 0, 0);

  // wideCmp()I: new long[2]; a[1]=0x1234; aget-wide destination==index overlay;
  // cmp-long with wide zero; return loaded != 0 期望 1
  std::vector<uint16_t> wide_cmp = {
      Op11n(dex::kConst4, 0, 2),
      static_cast<uint16_t>(dex::kNewArray | (2u << 8) | (0u << 12)), kTypeArrJ,
      Op11n(dex::kConst4, 1, 1),
      static_cast<uint16_t>(dex::kConstWide16 | (3u << 8)), 0x1234,
      static_cast<uint16_t>(dex::kAputWide | (3u << 8)), Op22x(2, 1),
      static_cast<uint16_t>(dex::kConstWide16 | (5u << 8)), 0x0000,
      Op11n(dex::kConst4, 0, 1),
      static_cast<uint16_t>(dex::kAgetWide | (3u << 8)), Op22x(2, 0),
      static_cast<uint16_t>(dex::kCmpLong | (1u << 8)), Op22x(3, 5),
      static_cast<uint16_t>(dex::kIfEqz | (1u << 8)), 4,
      Op11n(dex::kConst4, 0, 1),
      Op11x(dex::kReturn, 0),
      Op11n(dex::kConst4, 0, 0),
      Op11x(dex::kReturn, 0),
  };
  size_t code_wide_cmp = d.WriteCodeItem(7, 0, 0, wide_cmp, false, 0, 0);

  // class_data：static 1(value? sval) / instance 1(value) / direct 34
  d.Align4();
  uint32_t class_data_off = static_cast<uint32_t>(d.Pos());
  d.Uleb(1);  // static_fields_size
  d.Uleb(1);  // instance_fields_size
  d.Uleb(37); // direct_methods_size
  d.Uleb(0);  // virtual_methods_size
  // static field: field_idx_diff = 1 (sval), flags public static
  d.Uleb(1);
  d.Uleb(0x9);
  // instance field: field_idx_diff = 0 (value), flags public
  d.Uleb(0);
  d.Uleb(0x1);
  struct Emitted {
    uint32_t diff;
    size_t code_off;
  } kEmitted[] = {
      {0, code_add},      {1, code_boom},    {1, code_caught},  {1, code_hello},
      {1, code_mk},       {1, code_twice},   {1, code_uncaught},
      {2, code_arith},    {1, code_sum},     {1, code_array},   {1, code_field},
      {1, code_hybrid},   {1, code_safe_len},{1, code_static}, {1, code_long},
      {1, code_bounds},
      {1, code_div_ops},  {1, code_div_zero}, {1, code_lit_div},
      {1, code_div_2addr},{1, code_rem_2addr},{1, code_long_div},
      {1, code_long_rem}, {1, code_new_instance},{1, code_instance_of},
      {1, code_const_class},{1, code_new_array},{1, code_filled_array},
      {1, code_aput_object},{1, code_throw_catch},{1, code_monitor},
      {1, code_fill_data},{1, code_packed_switch},{1, code_sparse_switch},
      {1, code_float_ops},{1, code_double_ops},{1, code_wide_cmp},
  };
  for (const auto& e : kEmitted) {
    d.Uleb(e.diff);
    d.Uleb(0x9);  // public static
    d.Uleb(static_cast<uint32_t>(e.code_off));
  }
  d.Patch32(class_data_patch, class_data_off);

  // map_list
  d.Align4();
  uint32_t map_off = static_cast<uint32_t>(d.Pos());
  d.W32(11);
  auto MapItem = [&d](uint16_t type, uint32_t size, uint32_t off) {
    d.W16(type);
    d.W16(0);
    d.W32(size);
    d.W32(off);
  };
  MapItem(0x0000, 1, 0);
  MapItem(0x0001, static_cast<uint32_t>(kNumStrings), static_cast<uint32_t>(string_ids_pos));
  MapItem(0x0002, kNumTypes, static_cast<uint32_t>(type_ids_pos));
  MapItem(0x0003, 9, static_cast<uint32_t>(proto_ids_pos));
  MapItem(0x0004, kNumFields, static_cast<uint32_t>(field_ids_pos));
  MapItem(0x0005, kNumMethods, static_cast<uint32_t>(method_ids_pos));
  MapItem(0x0006, 1, static_cast<uint32_t>(class_defs_pos));
  MapItem(0x1001, 6, tl_ii);
  MapItem(0x2000, 1, class_data_off);
  MapItem(0x2001, 37, static_cast<uint32_t>(code_add));
  MapItem(0x1000, 1, map_off);

  std::memcpy(d.b.data(), "dex\n035\0", 8);
  uint32_t file_size = static_cast<uint32_t>(d.b.size());
  d.Patch32(0x20, file_size);
  d.Patch32(0x24, 0x70);
  d.Patch32(0x28, 0x12345678);
  d.Patch32(0x34, map_off);
  d.Patch32(0x38, static_cast<uint32_t>(kNumStrings));
  d.Patch32(0x3c, static_cast<uint32_t>(string_ids_pos));
  d.Patch32(0x40, kNumTypes);
  d.Patch32(0x44, static_cast<uint32_t>(type_ids_pos));
  d.Patch32(0x48, 9);
  d.Patch32(0x4c, static_cast<uint32_t>(proto_ids_pos));
  d.Patch32(0x50, kNumFields);
  d.Patch32(0x54, static_cast<uint32_t>(field_ids_pos));
  d.Patch32(0x58, kNumMethods);
  d.Patch32(0x5c, static_cast<uint32_t>(method_ids_pos));
  d.Patch32(0x60, 1);
  d.Patch32(0x64, static_cast<uint32_t>(class_defs_pos));
  d.Patch32(0x68, file_size - data_off);
  d.Patch32(0x6c, data_off);
  return d.b;
}

using nestvm::runtime::InvokeMethod;
using nestvm::runtime::Value;
using nestvm::runtime::VArray;
using nestvm::runtime::VClass;
using nestvm::runtime::VMethod;
using nestvm::runtime::VObject;
using nestvm::runtime::VString;
using nestvm::runtime::VMState;

VMethod* FindMethod(VClass* klass, const char* name, size_t param_count) {
  for (auto& m : klass->direct_methods) {
    if (m.name == name && m.param_types.size() == param_count) return &m;
  }
  return nullptr;
}

VArray* MakeIntArray(nestvm::mem::Heap& heap, const std::vector<int32_t>& vals) {
  const size_t bytes = sizeof(VArray) + vals.size() * sizeof(int32_t);
  void* mem = heap.Alloc(bytes);
  if (mem == nullptr) return nullptr;
  VArray* arr = new (mem) VArray();
  arr->klass = nullptr;
  arr->length = static_cast<int32_t>(vals.size());
  arr->elem_size = 4;
  for (size_t i = 0; i < vals.size(); ++i) {
    std::memcpy(arr->data() + i * 4, &vals[i], sizeof(int32_t));
  }
  return arr;
}

int32_t ReadIntArray(VArray* arr, int32_t i) {
  int32_t v = 0;
  std::memcpy(&v, arr->data() + static_cast<size_t>(i) * 4, sizeof(int32_t));
  return v;
}

const nestvm::runtime::VField* FindField(const std::vector<nestvm::runtime::VField>& fields,
                                         const char* name) {
  for (const auto& f : fields) {
    if (f.name == name) return &f;
  }
  return nullptr;
}

}  // namespace

int main() {
  static std::vector<uint8_t> dex_bytes = BuildDex();
  std::string error;
  auto dex = nestvm::dex::DexFile::Open(dex_bytes.data(), dex_bytes.size(), &error);
  if (dex == nullptr) {
    std::printf("FAIL: DexFile::Open: %s\n", error.c_str());
    return 1;
  }

  nestvm::mem::Heap heap;
  nestvm::runtime::InternTable intern;
  nestvm::runtime::ClassLinker linker(&heap, &intern);
  nestvm::runtime::RegisterBuiltins(&linker);
  linker.AddAppDexFile(dex.get());

  VMState state;
  state.heap = &heap;
  state.intern = &intern;
  state.linker = &linker;

  VClass* t = linker.FindClass("Ltest/T;");
  CHECK(t != nullptr, "FindClass Ltest/T;");
  if (t == nullptr) {
    std::printf("last_error=%s\n", linker.last_error().c_str());
    return 1;
  }
  bool inited = linker.InitializeClass(t, &state);
  CHECK(inited && !state.HasPendingException(), "InitializeClass T");
  if (state.HasPendingException()) state.ClearException();

  // 开启 Java JIT：阈值 4，方便 8 次调用内触发编译并验证机器码路径。
  nestvm::runtime::JavaJitSetEnabled(true);
  nestvm::runtime::JavaJitSetThreshold(4);
  std::printf("jitt threshold=%u enabled=%d\n",
              nestvm::runtime::JavaJitThreshold(),
              nestvm::runtime::JavaJitEnabled() ? 1 : 0);

  // ---- 1. arith(II)I ----
  {
    VMethod* m = FindMethod(t, "arith", 2);
    CHECK(m != nullptr, "resolve arith(II)I");
    int32_t expected = -56;
    bool all_ok = true;
    for (int i = 0; i < 8 && m != nullptr; ++i) {
      Value args[2] = {};
      args[0].i = 10;
      args[1].i = 3;
      Value result{};
      bool ok = InvokeMethod(state, m, args, 2, &result);
      if (!ok || state.HasPendingException() || result.i != expected) {
        std::printf("  arith iter=%d ok=%d res=%d pend=%d\n", i, (int)ok, result.i,
                    (int)state.HasPendingException());
        if (state.HasPendingException()) state.ClearException();
        all_ok = false;
        break;
      }
    }
    CHECK(all_ok, "arith(10,3) == -56 across 8 calls");
    CHECK(m != nullptr && m->JitEntry() != nullptr, "arith JIT compiled");
  }

  // ---- 2. sumLoop(I)I ----
  {
    VMethod* m = FindMethod(t, "sumLoop", 1);
    CHECK(m != nullptr, "resolve sumLoop(I)I");
    bool all_ok = true;
    for (int i = 0; i < 8 && m != nullptr; ++i) {
      Value args[1] = {};
      args[0].i = 10;
      Value result{};
      bool ok = InvokeMethod(state, m, args, 1, &result);
      if (!ok || state.HasPendingException() || result.i != 135) {
        std::printf("  sumLoop iter=%d ok=%d res=%d pend=%d\n", i, (int)ok, result.i,
                    (int)state.HasPendingException());
        if (state.HasPendingException()) state.ClearException();
        all_ok = false;
        break;
      }
    }
    CHECK(all_ok, "sumLoop(10) == 135 across 8 calls");
    CHECK(m != nullptr && m->JitEntry() != nullptr, "sumLoop JIT compiled");
  }

  // ---- 3. arrayOps([I)I ----
  {
    VMethod* m = FindMethod(t, "arrayOps", 1);
    CHECK(m != nullptr, "resolve arrayOps([I)I");
    VArray* arr = MakeIntArray(heap, {1, 2, 3, 4});
    CHECK(arr != nullptr, "alloc int[4]");
    bool all_ok = true;
    for (int i = 0; i < 8 && m != nullptr && arr != nullptr; ++i) {
      arr->store_raw(0, 1);
      Value args[1] = {};
      args[0].ref = reinterpret_cast<nestvm::runtime::ObjHeader*>(arr);
      Value result{};
      bool ok = InvokeMethod(state, m, args, 1, &result);
      const bool arr_ok = ReadIntArray(arr, 0) == 7;
      if (!ok || state.HasPendingException() || result.i != 17 || !arr_ok) {
        std::printf("  arrayOps iter=%d ok=%d res=%d a0=%d pend=%d\n", i, (int)ok,
                    result.i, ReadIntArray(arr, 0), (int)state.HasPendingException());
        if (state.HasPendingException()) state.ClearException();
        all_ok = false;
        break;
      }
    }
    CHECK(all_ok, "arrayOps([1,2,3,4]) == 17 and a[0]==7");
    CHECK(m != nullptr && m->JitEntry() != nullptr, "arrayOps JIT compiled");
  }

  // ---- 4. fieldOps(T,I)I ----
  {
    VMethod* m = FindMethod(t, "fieldOps", 2);
    CHECK(m != nullptr, "resolve fieldOps(T,I)I");
    const auto* f = FindField(t->instance_fields, "value");
    CHECK(f != nullptr, "T.value field resolved");
    VObject* obj = linker.AllocObject(t);
    CHECK(obj != nullptr, "AllocObject T");
    bool all_ok = f != nullptr && obj != nullptr;
    for (int i = 0; i < 8 && all_ok && m != nullptr; ++i) {
      int64_t init = 40;
      std::memcpy(obj->field_data() + f->offset, &init, sizeof(init));
      Value args[2] = {};
      args[0].ref = reinterpret_cast<nestvm::runtime::ObjHeader*>(obj);
      args[1].i = 2;
      Value result{};
      bool ok = InvokeMethod(state, m, args, 2, &result);
      int64_t stored = 0;
      std::memcpy(&stored, obj->field_data() + f->offset, sizeof(stored));
      if (!ok || state.HasPendingException() || result.i != 42 || stored != 42) {
        std::printf("  fieldOps iter=%d ok=%d res=%d stored=%lld pend=%d\n", i, (int)ok,
                    result.i, (long long)stored, (int)state.HasPendingException());
        if (state.HasPendingException()) state.ClearException();
        all_ok = false;
      }
    }
    CHECK(all_ok, "fieldOps(obj,2): iget+iput == 42");
    CHECK(m != nullptr && m->JitEntry() != nullptr, "fieldOps JIT compiled");
  }

  // ---- 5. staticOps(I)I ----
  {
    VMethod* m = FindMethod(t, "staticOps", 1);
    CHECK(m != nullptr, "resolve staticOps(I)I");
    const auto* f = FindField(t->static_fields, "sval");
    CHECK(f != nullptr, "T.sval static field resolved");
    bool all_ok = f != nullptr;
    for (int i = 0; i < 8 && all_ok && m != nullptr; ++i) {
      Value args[1] = {};
      args[0].i = 12;
      Value result{};
      bool ok = InvokeMethod(state, m, args, 1, &result);
      int64_t stored = 0;
      if (f->offset < t->static_storage.size()) {
        stored = t->static_storage[f->offset].l;
      }
      if (!ok || state.HasPendingException() || result.i != 17 || stored != 12) {
        std::printf("  staticOps iter=%d ok=%d res=%d stored=%lld pend=%d\n", i, (int)ok,
                    result.i, (long long)stored, (int)state.HasPendingException());
        if (state.HasPendingException()) state.ClearException();
        all_ok = false;
      }
    }
    CHECK(all_ok, "staticOps(12): sput+sget+5 == 17");
    CHECK(m != nullptr && m->JitEntry() != nullptr, "staticOps JIT compiled");
  }

  // ---- 6. longOps(JJ)J ----
  {
    VMethod* m = FindMethod(t, "longOps", 2);
    CHECK(m != nullptr, "resolve longOps(JJ)J");
    bool all_ok = true;
    const int64_t expect = (100000ll + 23ll) * 100000ll;
    for (int i = 0; i < 8 && m != nullptr; ++i) {
      Value args[2] = {};
      args[0].l = 100000ll;
      args[1].l = 23ll;
      Value result{};
      bool ok = InvokeMethod(state, m, args, 2, &result);
      if (!ok || state.HasPendingException() || result.l != expect) {
        std::printf("  longOps iter=%d ok=%d res=%lld pend=%d\n", i, (int)ok,
                    (long long)result.l, (int)state.HasPendingException());
        if (state.HasPendingException()) state.ClearException();
        all_ok = false;
        break;
      }
    }
    CHECK(all_ok, "longOps(100000,23) == (a+b)*a");
    CHECK(m != nullptr && m->JitEntry() != nullptr, "longOps JIT compiled");
  }

  // ---- 7. twice(I)I: invoke-static helper + move-result ----
  {
    VMethod* m = FindMethod(t, "twice", 1);
    VMethod* add = FindMethod(t, "add", 2);
    CHECK(m != nullptr && add != nullptr, "resolve twice/add");
    bool all_ok = true;
    for (int i = 0; i < 8 && m != nullptr; ++i) {
      Value args[1] = {};
      args[0].i = 5;
      Value result{};
      bool ok = InvokeMethod(state, m, args, 1, &result);
      if (!ok || state.HasPendingException() || result.i != 10) {
        std::printf("  twice iter=%d ok=%d res=%d pend=%d\n", i, (int)ok, result.i,
                    (int)state.HasPendingException());
        if (state.HasPendingException()) state.ClearException();
        all_ok = false;
        break;
      }
    }
    CHECK(all_ok, "twice(5) == 10 (invoke helper)");
    CHECK(m != nullptr && m->JitEntry() != nullptr, "twice JIT compiled");
    CHECK(add != nullptr && add->JitEntry() != nullptr, "add JIT compiled via invoke");
  }

  // ---- 8. hello(): const-string helper ----
  {
    VMethod* m = FindMethod(t, "hello", 0);
    CHECK(m != nullptr, "resolve hello()");
    bool all_ok = true;
    for (int i = 0; i < 8 && m != nullptr; ++i) {
      Value result{};
      bool ok = InvokeMethod(state, m, nullptr, 0, &result);
      VString* s = reinterpret_cast<VString*>(result.ref);
      if (!ok || state.HasPendingException() || s == nullptr ||
          s->ToModifiedUtf8() != "hello") {
        std::printf("  hello iter=%d ok=%d pend=%d\n", i, (int)ok,
                    (int)state.HasPendingException());
        if (state.HasPendingException()) state.ClearException();
        all_ok = false;
        break;
      }
    }
    CHECK(all_ok, "hello() == \"hello\" (const-string helper)");
    CHECK(m != nullptr && m->JitEntry() != nullptr, "hello JIT compiled");
  }

  // ---- 9. hybrid(I)I: add + div-int/lit8（现均可 JIT 编译） ----
  {
    VMethod* m = FindMethod(t, "hybrid", 1);
    CHECK(m != nullptr, "resolve hybrid(I)I");
    bool all_ok = true;
    for (int i = 0; i < 8 && m != nullptr; ++i) {
      Value args[1] = {};
      args[0].i = 7;
      Value result{};
      bool ok = InvokeMethod(state, m, args, 1, &result);
      if (!ok || state.HasPendingException() || result.i != 6) {
        std::printf("  hybrid iter=%d ok=%d res=%d pend=%d\n", i, (int)ok, result.i,
                    (int)state.HasPendingException());
        if (state.HasPendingException()) state.ClearException();
        all_ok = false;
        break;
      }
    }
    CHECK(all_ok, "hybrid(7): JIT add + div-int/lit8 == 6");
    CHECK(m != nullptr && m->JitEntry() != nullptr, "hybrid JIT compiled (prefix)");
  }

  // ---- 10. safeLen([I)I: JIT 内 null 异常 -> 解释器 catch ----
  {
    VMethod* m = FindMethod(t, "safeLen", 1);
    CHECK(m != nullptr, "resolve safeLen([I)I");
    bool all_ok = true;
    for (int i = 0; i < 8 && m != nullptr; ++i) {
      Value args[1] = {};
      args[0].ref = nullptr;
      Value result{};
      bool ok = InvokeMethod(state, m, args, 1, &result);
      if (!ok || state.HasPendingException() || result.i != 99) {
        std::printf("  safeLen iter=%d ok=%d res=%d pend=%d\n", i, (int)ok, result.i,
                    (int)state.HasPendingException());
        if (state.HasPendingException()) state.ClearException();
        all_ok = false;
        break;
      }
    }
    CHECK(all_ok, "safeLen(null) -> catch NPE -> 99");
    CHECK(m != nullptr && m->JitEntry() != nullptr, "safeLen JIT compiled");
  }

  // ---- 11. boundsCheck([I)I: JIT 内越界异常未捕获 -> 上抛 AIOOBE ----
  {
    VMethod* m = FindMethod(t, "boundsCheck", 1);
    CHECK(m != nullptr, "resolve boundsCheck([I)I");
    VArray* empty = MakeIntArray(heap, {});
    CHECK(empty != nullptr, "alloc int[0]");
    bool all_ok = empty != nullptr;
    for (int i = 0; i < 8 && all_ok && m != nullptr; ++i) {
      Value args[1] = {};
      args[0].ref = reinterpret_cast<nestvm::runtime::ObjHeader*>(empty);
      Value result{};
      bool ok = InvokeMethod(state, m, args, 1, &result);
      nestvm::runtime::ObjHeader* ex = state.pending_exception;
      const std::string desc =
          ex != nullptr && ex->klass != nullptr ? ex->klass->descriptor : "<null>";
      if (ok || ex == nullptr || desc != "Ljava/lang/ArrayIndexOutOfBoundsException;") {
        std::printf("  boundsCheck iter=%d ok=%d ex=%s\n", i, (int)ok, desc.c_str());
        all_ok = false;
      }
      if (state.HasPendingException()) state.ClearException();
    }
    CHECK(all_ok, "boundsCheck(int[0]) throws AIOOBE");
    CHECK(m != nullptr && m->JitEntry() != nullptr, "boundsCheck JIT compiled");
  }

  // ---- 12. divOps(II)I / divZero(II)I ----
  {
    VMethod* m = FindMethod(t, "divOps", 2);
    CHECK(m != nullptr, "resolve divOps(II)I");
    bool all_ok = true;
    for (int i = 0; i < 8 && m != nullptr; ++i) {
      Value args[2] = {};
      args[0].i = 17; args[1].i = 5;
      Value result{};
      bool ok = InvokeMethod(state, m, args, 2, &result);
      if (!ok || state.HasPendingException() || result.i != 302) {
        std::printf("  divOps iter=%d ok=%d res=%d pend=%d\n", i, (int)ok, result.i,
                    (int)state.HasPendingException());
        if (state.HasPendingException()) state.ClearException();
        all_ok = false; break;
      }
    }
    CHECK(all_ok, "divOps(17,5) == 3*100+2 == 302");
    CHECK(m != nullptr && m->JitEntry() != nullptr, "divOps JIT compiled");
    // MIN / -1 与 % -1 语义：不抛异常
    if (m != nullptr) {
      Value args[2] = {};
      args[0].i = INT32_MIN; args[1].i = -1;
      Value result{};
      bool ok = InvokeMethod(state, m, args, 2, &result);
      const int32_t expected = static_cast<int32_t>(
          static_cast<uint32_t>(INT32_MIN) * 100u);
      CHECK(ok && !state.HasPendingException() && result.i == expected,
            "divOps(INT_MIN,-1) no exception (bailout path)");
      if (state.HasPendingException()) state.ClearException();
    }

    VMethod* dz = FindMethod(t, "divZero", 2);
    CHECK(dz != nullptr, "resolve divZero(II)I");
    bool dz_ok = true;
    for (int i = 0; i < 8 && dz != nullptr; ++i) {
      Value args[2] = {};
      args[0].i = 9; args[1].i = 0;
      Value result{};
      bool ok = InvokeMethod(state, dz, args, 2, &result);
      if (!ok || state.HasPendingException() || result.i != 77) {
        std::printf("  divZero iter=%d ok=%d res=%d pend=%d\n", i, (int)ok, result.i,
                    (int)state.HasPendingException());
        if (state.HasPendingException()) state.ClearException();
        dz_ok = false; break;
      }
    }
    CHECK(dz_ok, "divZero(9,0) -> catch ArithmeticException -> 77");
    CHECK(dz != nullptr && dz->JitEntry() != nullptr, "divZero JIT compiled");
  }

  // ---- 13. litDiv/div2addr/rem2addr ----
  {
    VMethod* lit = FindMethod(t, "litDiv", 1);
    CHECK(lit != nullptr, "resolve litDiv(I)I");
    bool ok_all = true;
    for (int i = 0; i < 8 && lit != nullptr; ++i) {
      Value args[1] = {}; args[0].i = 5;
      Value r{};
      bool ok = InvokeMethod(state, lit, args, 1, &r);
      if (!ok || state.HasPendingException() || r.i != 1) {
        std::printf("  litDiv iter=%d ok=%d res=%d pend=%d\n", i, (int)ok, r.i,
                    (int)state.HasPendingException());
        if (state.HasPendingException()) state.ClearException();
        ok_all = false; break;
      }
    }
    CHECK(ok_all, "litDiv: 100/7/3/rem8/rem16 == 1");
    CHECK(lit != nullptr && lit->JitEntry() != nullptr, "litDiv JIT compiled");

    VMethod* d2 = FindMethod(t, "div2addr", 1);
    CHECK(d2 != nullptr, "resolve div2addr(I)I");
    ok_all = true;
    for (int i = 0; i < 8 && d2 != nullptr; ++i) {
      Value args[1] = {}; args[0].i = 7;
      Value r{};
      bool ok = InvokeMethod(state, d2, args, 1, &r);
      if (!ok || state.HasPendingException() || r.i != 14) {
        std::printf("  div2addr iter=%d ok=%d res=%d pend=%d\n", i, (int)ok, r.i,
                    (int)state.HasPendingException());
        if (state.HasPendingException()) state.ClearException();
        ok_all = false; break;
      }
    }
    CHECK(ok_all, "div2addr: 100/7 == 14");
    CHECK(d2 != nullptr && d2->JitEntry() != nullptr, "div2addr JIT compiled");

    VMethod* r2 = FindMethod(t, "rem2addr", 1);
    CHECK(r2 != nullptr, "resolve rem2addr(I)I");
    ok_all = true;
    for (int i = 0; i < 8 && r2 != nullptr; ++i) {
      Value args[1] = {}; args[0].i = 7;
      Value r{};
      bool ok = InvokeMethod(state, r2, args, 1, &r);
      if (!ok || state.HasPendingException() || r.i != 2) {
        std::printf("  rem2addr iter=%d ok=%d res=%d pend=%d\n", i, (int)ok, r.i,
                    (int)state.HasPendingException());
        if (state.HasPendingException()) state.ClearException();
        ok_all = false; break;
      }
    }
    CHECK(ok_all, "rem2addr: 100%7 == 2");
    CHECK(r2 != nullptr && r2->JitEntry() != nullptr, "rem2addr JIT compiled");
  }

  // ---- 14. longDiv/longRem ----
  {
    VMethod* ld = FindMethod(t, "longDiv", 2);
    VMethod* lr = FindMethod(t, "longRem", 2);
    CHECK(ld != nullptr && lr != nullptr, "resolve longDiv/longRem");
    bool ok_all = true;
    for (int i = 0; i < 8 && ld != nullptr && lr != nullptr; ++i) {
      Value args[2] = {};
      args[0].l = 1234567890123ll; args[1].l = 1000ll;
      Value rd{}, rr{};
      bool ok1 = InvokeMethod(state, ld, args, 2, &rd);
      bool ok2 = InvokeMethod(state, lr, args, 2, &rr);
      if (!ok1 || !ok2 || state.HasPendingException() ||
          rd.l != 1234567890ll || rr.l != 123ll) {
        std::printf("  longDiv/Rem iter=%d ok=%d/%d div=%lld rem=%lld pend=%d\n", i,
                    (int)ok1, (int)ok2, (long long)rd.l, (long long)rr.l,
                    (int)state.HasPendingException());
        if (state.HasPendingException()) state.ClearException();
        ok_all = false; break;
      }
    }
    CHECK(ok_all, "longDiv/longRem(1234567890123,1000) == 1234567890/123");
    CHECK(ld != nullptr && ld->JitEntry() != nullptr, "longDiv JIT compiled");
    CHECK(lr != nullptr && lr->JitEntry() != nullptr, "longRem JIT compiled");
    if (ld != nullptr) {
      Value args[2] = {};
      args[0].l = INT64_MIN; args[1].l = -1;
      Value r{};
      bool ok = InvokeMethod(state, ld, args, 2, &r);
      CHECK(ok && !state.HasPendingException() && r.l == INT64_MIN,
            "longDiv(INT64_MIN,-1) == INT64_MIN (bailout path)");
      if (state.HasPendingException()) state.ClearException();
    }
  }

  // ---- 15. new-instance / check-cast / instance-of / const-class ----
  {
    VMethod* ni = FindMethod(t, "newInstanceOp", 0);
    VMethod* io = FindMethod(t, "instanceOfOp", 0);
    VMethod* cc = FindMethod(t, "constClassOp", 0);
    CHECK(ni && io && cc, "resolve newInstance/instanceOf/constClass");
    bool all_ok = ni && io && cc;
    for (int i = 0; i < 8 && all_ok; ++i) {
      Value rn{}, ri{}, rc{};
      bool ok1 = InvokeMethod(state, ni, nullptr, 0, &rn);
      bool ok2 = InvokeMethod(state, io, nullptr, 0, &ri);
      bool ok3 = InvokeMethod(state, cc, nullptr, 0, &rc);
      if (!ok1 || !ok2 || !ok3 || state.HasPendingException() ||
          rn.i != 1 || ri.i != 1 || rc.i != 1) {
        std::printf("  alloc/type iter=%d ok=%d/%d/%d res=%d/%d/%d pend=%d\n", i,
                    (int)ok1, (int)ok2, (int)ok3, rn.i, ri.i, rc.i,
                    (int)state.HasPendingException());
        if (state.HasPendingException()) state.ClearException();
        all_ok = false;
      }
    }
    CHECK(all_ok, "new-instance+check-cast / instance-of / const-class all == 1");
    CHECK(ni && ni->JitEntry() != nullptr, "newInstanceOp JIT compiled");
    CHECK(io && io->JitEntry() != nullptr, "instanceOfOp JIT compiled");
    CHECK(cc && cc->JitEntry() != nullptr, "constClassOp JIT compiled");
  }

  // ---- 16. new-array / filled-new-array / aput-object / fill-array-data ----
  {
    VMethod* na = FindMethod(t, "newArrayOp", 1);
    VMethod* fa = FindMethod(t, "filledArrayOp", 0);
    VMethod* ao = FindMethod(t, "aputObjectOp", 0);
    VMethod* fd = FindMethod(t, "fillDataOp", 0);
    CHECK(na && fa && ao && fd, "resolve array alloc ops");
    bool all_ok = na && fa && ao && fd;
    for (int i = 0; i < 8 && all_ok; ++i) {
      Value args[1] = {}; args[0].i = 5;
      Value rna{}, rfa{}, rao{}, rfd{};
      bool ok1 = InvokeMethod(state, na, args, 1, &rna);
      bool ok2 = InvokeMethod(state, fa, nullptr, 0, &rfa);
      bool ok3 = InvokeMethod(state, ao, nullptr, 0, &rao);
      bool ok4 = InvokeMethod(state, fd, nullptr, 0, &rfd);
      if (!ok1 || !ok2 || !ok3 || !ok4 || state.HasPendingException() ||
          rna.i != 5 || rfa.i != 23 || rao.i != 1 || rfd.i != 22) {
        std::printf("  arrays iter=%d ok=%d/%d/%d/%d res=%d/%d/%d/%d pend=%d\n", i,
                    (int)ok1, (int)ok2, (int)ok3, (int)ok4,
                    rna.i, rfa.i, rao.i, rfd.i, (int)state.HasPendingException());
        if (state.HasPendingException()) state.ClearException();
        all_ok = false;
      }
    }
    CHECK(all_ok, "new-array/filled-new-array/aput-object/fill-array-data");
    CHECK(na && na->JitEntry() != nullptr, "newArrayOp JIT compiled");
    CHECK(fa && fa->JitEntry() != nullptr, "filledArrayOp JIT compiled");
    CHECK(ao && ao->JitEntry() != nullptr, "aputObjectOp JIT compiled");
    CHECK(fd && fd->JitEntry() != nullptr, "fillDataOp JIT compiled");
  }

  // ---- 17. throw-catch / monitor-enter-exit ----
  {
    VMethod* tc = FindMethod(t, "throwCatch", 0);
    VMethod* mo = FindMethod(t, "monitorOp", 0);
    CHECK(tc && mo, "resolve throwCatch/monitorOp");
    bool all_ok = tc && mo;
    for (int i = 0; i < 8 && all_ok; ++i) {
      Value rt{}, rm{};
      bool ok1 = InvokeMethod(state, tc, nullptr, 0, &rt);
      bool ok2 = InvokeMethod(state, mo, nullptr, 0, &rm);
      if (!ok1 || !ok2 || state.HasPendingException() ||
          rt.i != 5 || rm.i != 1) {
        std::printf("  throw/monitor iter=%d ok=%d/%d res=%d/%d pend=%d\n", i,
                    (int)ok1, (int)ok2, rt.i, rm.i, (int)state.HasPendingException());
        if (state.HasPendingException()) state.ClearException();
        all_ok = false;
      }
    }
    CHECK(all_ok, "throw null caught NPE == 5; monitor-enter/exit == 1");
    CHECK(tc && tc->JitEntry() != nullptr, "throwCatch JIT compiled");
    CHECK(mo && mo->JitEntry() != nullptr, "monitorOp JIT compiled");
  }

  // ---- 18. packed-switch / sparse-switch ----
  {
    VMethod* ps = FindMethod(t, "packedSwitch", 1);
    VMethod* ss = FindMethod(t, "sparseSwitch", 1);
    CHECK(ps && ss, "resolve packedSwitch/sparseSwitch");
    bool all_ok = ps && ss;
    for (int iter = 0; iter < 8 && all_ok; ++iter) {
      Value a{};
      Value rp{}, rs{};
      a.i = 0;
      bool ok = InvokeMethod(state, ps, &a, 1, &rp) && !state.HasPendingException() && rp.i == 4;
      a.i = 1;
      ok = ok && InvokeMethod(state, ps, &a, 1, &rp) && !state.HasPendingException() && rp.i == 5;
      a.i = 2;
      ok = ok && InvokeMethod(state, ps, &a, 1, &rp) && !state.HasPendingException() && rp.i == 6;
      a.i = 9;
      ok = ok && InvokeMethod(state, ps, &a, 1, &rp) && !state.HasPendingException() && rp.i == 7;
      a.i = 100;
      ok = ok && InvokeMethod(state, ss, &a, 1, &rs) && !state.HasPendingException() && rs.i == 5;
      a.i = -7;
      ok = ok && InvokeMethod(state, ss, &a, 1, &rs) && !state.HasPendingException() && rs.i == 6;
      a.i = 1000;
      ok = ok && InvokeMethod(state, ss, &a, 1, &rs) && !state.HasPendingException() && rs.i == 7;
      a.i = 3;
      ok = ok && InvokeMethod(state, ss, &a, 1, &rs) && !state.HasPendingException() && rs.i == 7;
      if (!ok) {
        std::printf("  switch iter=%d failed pend=%d\n", iter,
                    (int)state.HasPendingException());
        if (state.HasPendingException()) state.ClearException();
        all_ok = false;
      }
    }
    CHECK(all_ok, "packed/sparse switch dispatch + default");
    CHECK(ps && ps->JitEntry() != nullptr, "packedSwitch JIT compiled");
    CHECK(ss && ss->JitEntry() != nullptr, "sparseSwitch JIT compiled");
  }

  // ---- 19. float / double 算术、比较、转换 ----
  {
    VMethod* fl = FindMethod(t, "floatOps", 0);
    VMethod* db = FindMethod(t, "doubleOps", 0);
    CHECK(fl && db, "resolve floatOps/doubleOps");
    bool all_ok = fl && db;
    for (int i = 0; i < 8 && all_ok; ++i) {
      Value rf{}, rd{};
      bool ok1 = InvokeMethod(state, fl, nullptr, 0, &rf);
      bool ok2 = InvokeMethod(state, db, nullptr, 0, &rd);
      if (!ok1 || !ok2 || state.HasPendingException() ||
          rf.i != 25 || rd.i != 27) {
        std::printf("  fp iter=%d ok=%d/%d res=%d/%d pend=%d\n", i,
                    (int)ok1, (int)ok2, rf.i, rd.i,
                    (int)state.HasPendingException());
        if (state.HasPendingException()) state.ClearException();
        all_ok = false;
      }
    }
    CHECK(all_ok, "float/double arithmetic/compare/convert");
    CHECK(fl && fl->JitEntry() != nullptr, "floatOps JIT compiled");
    CHECK(db && db->JitEntry() != nullptr, "doubleOps JIT compiled");
  }

  // ---- 20. wide aget + cmp-long（dest 覆盖 index 寄存器）----
  {
    VMethod* wc = FindMethod(t, "wideCmp", 0);
    CHECK(wc != nullptr, "resolve wideCmp");
    bool all_ok = wc != nullptr;
    for (int i = 0; i < 8 && all_ok; ++i) {
      Value rw{};
      bool ok = InvokeMethod(state, wc, nullptr, 0, &rw);
      if (!ok || state.HasPendingException() || rw.i != 1) {
        std::printf("  wideCmp iter=%d ok=%d res=%d pend=%d\n", i, (int)ok, rw.i,
                    (int)state.HasPendingException());
        if (state.HasPendingException()) state.ClearException();
        all_ok = false;
      }
    }
    CHECK(all_ok, "aget-wide/cmp-long dest-index overlap");
    CHECK(wc && wc->JitEntry() != nullptr, "wideCmp JIT compiled");
  }

  // ---- 21. 可回收代码缓存：淘汰冷代码 + 维护型 STW 下 munmap，语义不变 ----
  {
    nestvm::runtime::JavaJitCodeCacheStats before{};
    nestvm::runtime::JavaJitGetCodeCacheStats(&before);
    CHECK(before.live_blocks > 0 && before.mapped_bytes > 0,
          "code cache has live blocks before reclaim");
    // 调小回收阈值：此刻所有已编译方法都算「冷」，便于确定性触发淘汰。
    nestvm::runtime::JavaJitSetCodeCachePolicy(0, 0);
    const uint32_t retired =
        nestvm::runtime::JavaJitRequestCodeReclaim(1u << 20);
    CHECK(retired > 0, "cold code retired on reclaim request");
    // 被淘汰的方法回落解释器（或重新编译），结果必须不变。
    VMethod* arith = FindMethod(t, "arith", 2);
    bool ok_after = arith != nullptr;
    for (int i = 0; i < 8 && ok_after; ++i) {
      Value args[2] = {};
      args[0].i = 10;
      args[1].i = 3;
      Value result{};
      ok_after = InvokeMethod(state, arith, args, 2, &result) &&
                 !state.HasPendingException() && result.i == -56;
      if (state.HasPendingException()) state.ClearException();
    }
    CHECK(ok_after, "arith still correct after code eviction");
    // 回收线程异步在维护型 STW 下 munmap：轮询等待，上限约 3s。
    nestvm::runtime::JavaJitCodeCacheStats after{};
    for (int i = 0; i < 300; ++i) {
      nestvm::runtime::JavaJitGetCodeCacheStats(&after);
      if (after.reclaimed_bytes > 0 && after.retired_blocks == 0) break;
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    std::printf("  code cache before: live=%u mappedKB=%llu | after: live=%u "
                "retired=%u evicted=%u reclaimedKB=%llu rounds=%u skips=%u\n",
                before.live_blocks,
                static_cast<unsigned long long>(before.mapped_bytes >> 10),
                after.live_blocks, after.retired_blocks, after.evicted,
                static_cast<unsigned long long>(after.reclaimed_bytes >> 10),
                after.reclaim_rounds, after.reclaim_skips);
    CHECK(after.evicted >= retired, "evicted counter tracks retired blocks");
    CHECK(after.reclaimed_bytes > 0, "retired code unmapped at safepoint");
    CHECK(after.mapped_bytes < before.mapped_bytes, "mapped bytes dropped");
    nestvm::runtime::JavaJitSetCodeCachePolicy(1024, 256);
  }

  // ---- 22. VMethod 生命周期钩子：析构退役 + 复制共享块永不 munmap ----
  {
    VMethod* a = FindMethod(t, "arith", 2);
    VMethod* b = FindMethod(t, "hello", 0);
    VMethod* c = FindMethod(t, "sumLoop", 1);
    bool ok = a != nullptr && b != nullptr && c != nullptr;
    // 上一段把缓存整体淘汰过：先重新编译出三块代码。
    for (int i = 0; i < 8 && ok; ++i) {
      Value a_args[2] = {};
      a_args[0].i = 10;
      a_args[1].i = 3;
      Value c_args[1] = {};
      c_args[0].i = 10;
      Value ra{}, rb{}, rc{};
      ok = InvokeMethod(state, a, a_args, 2, &ra) &&
           !state.HasPendingException() && ra.i == -56;
      ok = ok && InvokeMethod(state, b, nullptr, 0, &rb) &&
           !state.HasPendingException();
      ok = ok && InvokeMethod(state, c, c_args, 1, &rc) &&
           !state.HasPendingException() && rc.i == 135;
      if (state.HasPendingException()) state.ClearException();
    }
    CHECK(ok, "three methods recompiled for lifecycle hooks");
    CHECK(a && a->JitEntry() != nullptr && b && b->JitEntry() != nullptr &&
              c && c->JitEntry() != nullptr,
          "arith/hello/sumLoop have code blocks");

    nestvm::runtime::JavaJitCodeCacheStats s0{};
    nestvm::runtime::JavaJitGetCodeCacheStats(&s0);

    // (1) 析构钩子：记录退役（只把方法指针当键用，不解引用方法）。
    nestvm::runtime::JavaJitForgetMethod(c);
    nestvm::runtime::JavaJitCodeCacheStats s1{};
    nestvm::runtime::JavaJitGetCodeCacheStats(&s1);
    CHECK(s1.retired_blocks >= 1, "forgotten method record retired");

    // (2) 复制共享：a 的代码块多一个 owner（b），两块都不再可淘汰、永不 munmap。
    nestvm::runtime::JavaJitCopyCodeRecord(a, b, a->JitEntry());
    nestvm::runtime::JavaJitSetCodeCachePolicy(0, 0);
    const uint32_t retired =
        nestvm::runtime::JavaJitRequestCodeReclaim(1u << 20);
    CHECK(a->JitEntry() != nullptr && b->JitEntry() != nullptr,
          "shared blocks keep their entries (never evicted)");
    // 请求已唤醒回收线程：c 的退役块应在维护型 STW 下 munmap。
    nestvm::runtime::JavaJitCodeCacheStats s2{};
    for (int i = 0; i < 300; ++i) {
      nestvm::runtime::JavaJitGetCodeCacheStats(&s2);
      if (s2.reclaimed_bytes > s0.reclaimed_bytes && s2.retired_blocks == 0) break;
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    std::printf("  lifecycle hooks: retired=%u live=%u mappedKB=%llu "
                "reclaimedKB=%llu rounds=%u skips=%u protected=%u\n",
                retired, s2.live_blocks,
                static_cast<unsigned long long>(s2.mapped_bytes >> 10),
                static_cast<unsigned long long>(s2.reclaimed_bytes >> 10),
                s2.reclaim_rounds, s2.reclaim_skips, s2.protected_blocks);
    CHECK(s2.reclaimed_bytes > s0.reclaimed_bytes,
          "forgotten method block unmapped at safepoint");

    // (3) 共享块两个 owner 都析构：记录丢弃但绝不 munmap（否则另一方悬空）。
    const uint64_t mapped_before = s2.mapped_bytes;
    nestvm::runtime::JavaJitForgetMethod(b);
    nestvm::runtime::JavaJitForgetMethod(a);
    nestvm::runtime::JavaJitCodeCacheStats s3{};
    nestvm::runtime::JavaJitGetCodeCacheStats(&s3);
    CHECK(s3.mapped_bytes == mapped_before, "shared block never unmapped");
    nestvm::runtime::JavaJitSetCodeCachePolicy(1024, 256);
  }

  nestvm::runtime::JavaJitDumpStats();
  std::printf("== java jit smoke: %s (%d failures) ==\n",
              g_failures == 0 ? "PASS" : "FAIL", g_failures);
  return g_failures == 0 ? 0 : 1;
}
