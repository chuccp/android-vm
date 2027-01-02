#include "nativevm/vm_math.h"

#include <cmath>
#include <cstring>
#include <iterator>
#include <limits>

namespace nestvm::nativevm {
namespace {

struct UnaryDouble {
  const char* name;
  double (*function)(double);
};

struct UnaryFloat {
  const char* name;
  float (*function)(float);
};

struct BinaryDouble {
  const char* name;
  double (*function)(double, double);
};

struct BinaryFloat {
  const char* name;
  float (*function)(float, float);
};

constexpr UnaryDouble kUnaryDouble[] = {
    {"acos", ::acos},       {"acosh", ::acosh},   {"asin", ::asin},
    {"asinh", ::asinh},     {"atan", ::atan},     {"atanh", ::atanh},
    {"cbrt", ::cbrt},       {"ceil", ::ceil},     {"cos", ::cos},
    {"cosh", ::cosh},       {"erf", ::erf},       {"erfc", ::erfc},
    {"exp", ::exp},         {"exp2", ::exp2},     {"expm1", ::expm1},
    {"fabs", ::fabs},       {"floor", ::floor},   {"lgamma", ::lgamma},
    {"log", ::log},         {"log10", ::log10},   {"log1p", ::log1p},
    {"log2", ::log2},       {"logb", ::logb},     {"nearbyint", ::nearbyint},
    {"rint", ::rint},       {"round", ::round},   {"sin", ::sin},
    {"sinh", ::sinh},       {"sqrt", ::sqrt},     {"tan", ::tan},
    {"tanh", ::tanh},       {"tgamma", ::tgamma}, {"trunc", ::trunc},
};

constexpr UnaryFloat kUnaryFloat[] = {
    {"acosf", ::acosf},       {"acoshf", ::acoshf},
    {"asinf", ::asinf},       {"asinhf", ::asinhf},
    {"atanf", ::atanf},       {"atanhf", ::atanhf},
    {"cbrtf", ::cbrtf},       {"ceilf", ::ceilf},
    {"cosf", ::cosf},         {"coshf", ::coshf},
    {"erff", ::erff},         {"erfcf", ::erfcf},
    {"expf", ::expf},         {"exp2f", ::exp2f},
    {"expm1f", ::expm1f},     {"fabsf", ::fabsf},
    {"floorf", ::floorf},     {"lgammaf", ::lgammaf},
    {"logf", ::logf},         {"log10f", ::log10f},
    {"log1pf", ::log1pf},     {"log2f", ::log2f},
    {"logbf", ::logbf},       {"nearbyintf", ::nearbyintf},
    {"rintf", ::rintf},       {"roundf", ::roundf},
    {"sinf", ::sinf},         {"sinhf", ::sinhf},
    {"sqrtf", ::sqrtf},       {"tanf", ::tanf},
    {"tanhf", ::tanhf},       {"tgammaf", ::tgammaf},
    {"truncf", ::truncf},
};

constexpr BinaryDouble kBinaryDouble[] = {
    {"atan2", ::atan2},       {"copysign", ::copysign},
    {"fdim", ::fdim},         {"fmax", ::fmax},
    {"fmin", ::fmin},         {"fmod", ::fmod},
    {"hypot", ::hypot},       {"nextafter", ::nextafter},
    {"pow", ::pow},           {"remainder", ::remainder},
};

struct UnaryLongDouble {
  const char* name;
  long double (*function)(long double);
};

struct BinaryLongDouble {
  const char* name;
  long double (*function)(long double, long double);
};

constexpr UnaryLongDouble kUnaryLongDouble[] = {
    {"sqrtl", ::sqrtl},   {"sinl", ::sinl},     {"cosl", ::cosl},
    {"tanl", ::tanl},     {"asinf", nullptr},   {"logl", ::logl},
    {"log10l", ::log10l}, {"expl", ::expl},     {"floorl", ::floorl},
    {"ceill", ::ceill},   {"fabsl", ::fabsl},   {"truncl", ::truncl},
    {"atanl", ::atanl},
};

constexpr BinaryLongDouble kBinaryLongDouble[] = {
    {"powl", ::powl},   {"atan2l", ::atan2l}, {"fmodl", ::fmodl},
    {"fmaxl", ::fmaxl}, {"fminl", ::fminl},
};

constexpr BinaryFloat kBinaryFloat[] = {
    {"atan2f", ::atan2f},       {"copysignf", ::copysignf},
    {"fdimf", ::fdimf},         {"fmaxf", ::fmaxf},
    {"fminf", ::fminf},         {"fmodf", ::fmodf},
    {"hypotf", ::hypotf},       {"nextafterf", ::nextafterf},
    {"powf", ::powf},           {"remainderf", ::remainderf},
};

template <typename Entry>
void Visit(const Entry* entries, size_t count,
           const GuestMathSymbolVisitor& visitor) {
  for (size_t index = 0; index < count; ++index) {
    visitor(entries[index].name);
  }
}

}  // namespace

void VisitGuestMathSymbols(const GuestMathSymbolVisitor& visitor) {
  Visit(kUnaryDouble, std::size(kUnaryDouble), visitor);
  Visit(kUnaryFloat, std::size(kUnaryFloat), visitor);
  Visit(kBinaryDouble, std::size(kBinaryDouble), visitor);
  Visit(kBinaryFloat, std::size(kBinaryFloat), visitor);
  for (const UnaryLongDouble& entry : kUnaryLongDouble) {
    if (entry.function != nullptr) visitor(entry.name);
  }
  for (const BinaryLongDouble& entry : kBinaryLongDouble) {
    visitor(entry.name);
  }
  visitor("modf");
  visitor("modff");
  visitor("frexp");
  visitor("frexpf");
  visitor("frexpl");
  visitor("ilogb");
  visitor("ilogbf");
  visitor("fma");
  visitor("fmaf");
  visitor("ldexp");
  visitor("ldexpf");
  visitor("scalbn");
  visitor("scalbnf");
  visitor("lrint");
  visitor("lrintf");
  visitor("llrint");
  visitor("llrintf");
  visitor("lround");
  visitor("lroundf");
  visitor("lroundl");
  visitor("llround");
  visitor("llroundf");
  visitor("llroundl");
  visitor("ldexpl");
  visitor("fegetexceptflag");
  visitor("fesetexceptflag");
  // C11 <fenv.h> 常用浮点环境接口（AArch64 bionic ABI）。React Native/Fabric
  // 及其依赖会引用这些符号；当前 VM 不维护 guest 浮点环境状态，按默认
  // round-to-nearest、无异常状态实现。
  visitor("feclearexcept");
  visitor("feraiseexcept");
  visitor("fetestexcept");
  visitor("fegetround");
  visitor("fesetround");
  visitor("nan");
  visitor("nanf");
  // bionic libm 导出的分类判定入口（ffmpeg 等原生库会直接引用）。
  visitor("isinf");
  visitor("isinff");
  visitor("__isinf");
  visitor("__isinff");
  visitor("isnan");
  visitor("isnanf");
  visitor("__isnan");
  visitor("__isnanf");
  visitor("isfinite");
  visitor("__isfinite");
  visitor("__isfinitef");
  visitor("isfinitef");
  visitor("finite");
  visitor("finitef");
  visitor("isnormal");
  visitor("isnormalf");
  visitor("signbit");
  visitor("fpclassify");
}

bool IsGuestMathSymbol(const std::string& name) {
  bool found = false;
  VisitGuestMathSymbols([&](const std::string& candidate) {
    if (!found && candidate == name) found = true;
  });
  return found;
}

bool HandleGuestMathSymbol(const std::string& name, A64Cpu& cpu,
                           std::string* error) {
  (void)error;
  if (name == "nan") {
    cpu.SetDoubleReturn(std::numeric_limits<double>::quiet_NaN());
    return true;
  }
  if (name == "nanf") {
    cpu.SetFloatReturn(std::numeric_limits<float>::quiet_NaN());
    return true;
  }
  if (name == "isinf" || name == "__isinf" || name == "isnan" ||
      name == "__isnan" || name == "isfinite" || name == "__isfinite" ||
      name == "finite" || name == "isnormal" || name == "signbit" ||
      name == "fpclassify") {
    const double v = cpu.ReadDouble(0);
    int r = 0;
    if (name == "isinf" || name == "__isinf") r = std::isinf(v) ? 1 : 0;
    else if (name == "isnan" || name == "__isnan") r = std::isnan(v) ? 1 : 0;
    else if (name == "isfinite" || name == "__isfinite") r = std::isfinite(v) ? 1 : 0;
    else if (name == "finite") r = std::isfinite(v) ? 1 : 0;
    else if (name == "isnormal") r = std::isnormal(v) ? 1 : 0;
    else if (name == "signbit") r = std::signbit(v) ? 1 : 0;
    else if (name == "fpclassify") {
      if (std::isnan(v)) r = 0;
      else if (std::isinf(v)) r = (v > 0) ? 1 : 2;
      else if (std::isnormal(v)) r = 4;
      else if (v == 0) r = 3;
      else r = 5;
    }
    cpu.SetReturnValue(static_cast<uint64_t>(r));
    return true;
  }
  if (name == "isinff" || name == "__isinff" || name == "isnanf" ||
      name == "__isnanf" || name == "isfinitef" || name == "__isfinitef" ||
      name == "finitef" || name == "isnormalf") {
    const float v = cpu.ReadFloat(0);
    int r = 0;
    if (name == "isinff" || name == "__isinff") r = std::isinf(v) ? 1 : 0;
    else if (name == "isnanf" || name == "__isnanf") r = std::isnan(v) ? 1 : 0;
    else if (name == "isfinitef" || name == "__isfinitef") r = std::isfinite(v) ? 1 : 0;
    else if (name == "finitef") r = std::isfinite(v) ? 1 : 0;
    else if (name == "isnormalf") r = std::isnormal(v) ? 1 : 0;
    cpu.SetReturnValue(static_cast<uint64_t>(r));
    return true;
  }
  for (const UnaryDouble& entry : kUnaryDouble) {
    if (name == entry.name) {
      cpu.SetDoubleReturn(entry.function(cpu.ReadDouble(0)));
      return true;
    }
  }
  for (const UnaryFloat& entry : kUnaryFloat) {
    if (name == entry.name) {
      cpu.SetFloatReturn(entry.function(cpu.ReadFloat(0)));
      return true;
    }
  }
  for (const BinaryDouble& entry : kBinaryDouble) {
    if (name == entry.name) {
      cpu.SetDoubleReturn(entry.function(cpu.ReadDouble(0), cpu.ReadDouble(1)));
      return true;
    }
  }
  for (const BinaryFloat& entry : kBinaryFloat) {
    if (name == entry.name) {
      cpu.SetFloatReturn(entry.function(cpu.ReadFloat(0), cpu.ReadFloat(1)));
      return true;
    }
  }
  for (const UnaryLongDouble& entry : kUnaryLongDouble) {
    if (entry.function != nullptr && name == entry.name) {
      long double value = 0;
      std::memcpy(&value, cpu.context().vector[0], sizeof(value));
      long double result = entry.function(value);
      std::memcpy(cpu.context().vector[0], &result, sizeof(result));
      return true;
    }
  }
  for (const BinaryLongDouble& entry : kBinaryLongDouble) {
    if (name == entry.name) {
      long double left = 0, right = 0;
      std::memcpy(&left, cpu.context().vector[0], sizeof(left));
      std::memcpy(&right, cpu.context().vector[1], sizeof(right));
      long double result = entry.function(left, right);
      std::memcpy(cpu.context().vector[0], &result, sizeof(result));
      return true;
    }
  }
  if (name == "ilogb") {
    cpu.SetReturnValue(static_cast<uint64_t>(static_cast<int64_t>(
        ::ilogb(cpu.ReadDouble(0)))));
    return true;
  }
  if (name == "ilogbf") {
    cpu.SetReturnValue(static_cast<uint64_t>(static_cast<int64_t>(
        ::ilogbf(cpu.ReadFloat(0)))));
    return true;
  }
  if (name == "fma" || name == "fmaf") {
    if (name == "fma") {
      cpu.SetDoubleReturn(::fma(cpu.ReadDouble(0), cpu.ReadDouble(1),
                                cpu.ReadDouble(2)));
    } else {
      cpu.SetFloatReturn(::fmaf(cpu.ReadFloat(0), cpu.ReadFloat(1),
                                cpu.ReadFloat(2)));
    }
    return true;
  }
  if (name == "ldexp" || name == "scalbn") {
    cpu.SetDoubleReturn(
        name == "ldexp"
            ? ::ldexp(cpu.ReadDouble(0), static_cast<int>(cpu.ReadX(0)))
            : ::scalbn(cpu.ReadDouble(0), static_cast<int>(cpu.ReadX(0))));
    return true;
  }
  if (name == "ldexpf" || name == "scalbnf") {
    cpu.SetFloatReturn(
        name == "ldexpf"
            ? ::ldexpf(cpu.ReadFloat(0), static_cast<int>(cpu.ReadX(0)))
            : ::scalbnf(cpu.ReadFloat(0), static_cast<int>(cpu.ReadX(0))));
    return true;
  }
  if (name == "lrint" || name == "llrint") {
    cpu.SetReturnValue(static_cast<uint64_t>(::llrint(cpu.ReadDouble(0))));
    return true;
  }
  if (name == "lrintf" || name == "llrintf") {
    cpu.SetReturnValue(static_cast<uint64_t>(::llrintf(cpu.ReadFloat(0))));
    return true;
  }
  if (name == "lround" || name == "llround") {
    cpu.SetReturnValue(static_cast<uint64_t>(::llround(cpu.ReadDouble(0))));
    return true;
  }
  if (name == "lroundf" || name == "llroundf") {
    cpu.SetReturnValue(static_cast<uint64_t>(::llroundf(cpu.ReadFloat(0))));
    return true;
  }
  if (name == "lroundl" || name == "llroundl") {
    long double value = 0;
    std::memcpy(&value, cpu.context().vector[0], sizeof(value));
    cpu.SetReturnValue(static_cast<uint64_t>(::llroundl(value)));
    return true;
  }
  if (name == "ldexpl") {
    long double value = 0;
    std::memcpy(&value, cpu.context().vector[0], sizeof(value));
    const long double result =
        ::ldexpl(value, static_cast<int>(cpu.ReadX(0)));
    std::memcpy(cpu.context().vector[0], &result, sizeof(result));
    return true;
  }
  if (name == "fegetexceptflag" || name == "fesetexceptflag") {
    cpu.SetReturnValue(0);
    return true;
  }
  if (name == "feclearexcept" || name == "feraiseexcept") {
    cpu.SetReturnValue(0);
    return true;
  }
  if (name == "fetestexcept") {
    cpu.SetReturnValue(0);
    return true;
  }
  if (name == "fegetround") {
    cpu.SetReturnValue(0);  // FE_TONEAREST
    return true;
  }
  if (name == "fesetround") {
    cpu.SetReturnValue(0);
    return true;
  }
  if (error != nullptr) *error = "nativevm: unsupported Guest math symbol";
  return false;
}

}  // namespace nestvm::nativevm
