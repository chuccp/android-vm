#include <sys/mman.h>

#include <cstring>
#include <iostream>
#include <string>

#include "nativevm/guest_format.h"
#include "nativevm/guest_native_runtime.h"

namespace {

bool Check(bool condition, const std::string& message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << "\n";
    return false;
  }
  std::cout << "PASS: " << message << "\n";
  return true;
}

}  // namespace

int main() {
  using namespace dexvm::nativevm;
  std::string error;
  GuestAddressSpace address_space;
  void* scratch =
      address_space.Reserve(0x1000, PROT_READ | PROT_WRITE, "format-test",
                            &error);
  if (scratch == nullptr) {
    std::cerr << error << "\n";
    return 1;
  }
  const char guest_string[] = "guest";
  std::memcpy(scratch, guest_string, sizeof(guest_string));
  A64ThreadContext context;
  A64Cpu cpu(address_space, context, {});
  context.x[0] = reinterpret_cast<uintptr_t>(scratch);
  context.x[1] = static_cast<uint64_t>(-7);
  context.x[2] = 0x2a;
  context.x[3] = 'Z';
  const double floating = 1.5;
  std::memcpy(context.vector[0], &floating, sizeof(floating));

  GuestVarargReader register_arguments =
      GuestVarargReader::FromRegisters(cpu, address_space, 0);
  GuestFormatOutput formatted =
      FormatGuestString(register_arguments,
                        "%s:%d:%08x:%c:%.2f");
  bool pass = Check(formatted.ok &&
                        formatted.text == "guest:-7:0000002a:Z:1.50",
                    formatted.ok ? "AArch64 GP/FP varargs formatting"
                                 : formatted.error);

  context.x[0] = 8;
  context.x[1] = reinterpret_cast<uintptr_t>(scratch);
  GuestVarargReader width_arguments =
      GuestVarargReader::FromRegisters(cpu, address_space, 0);
  GuestFormatOutput width =
      FormatGuestString(width_arguments, "[%*s]");
  pass &= Check(width.ok && width.text == "[   guest]",
                width.ok ? "dynamic positive width" : width.error);

  context.x[0] = -8;
  context.x[1] = reinterpret_cast<uintptr_t>(scratch);
  GuestVarargReader left_arguments =
      GuestVarargReader::FromRegisters(cpu, address_space, 0);
  GuestFormatOutput left = FormatGuestString(left_arguments, "[%*s]");
  pass &= Check(left.ok && left.text == "[guest   ]",
                left.ok ? "negative width selects left alignment" : left.error);

  GuestNativeRuntime runtime;
  pass &= Check(runtime.PrepareJniShell(&error),
                error.empty() ? "Guest format runtime ready" : error);
  const uint64_t destination =
      runtime.AllocateGuestMemory(128, 16, &error);
  const uint64_t source = runtime.AllocateGuestMemory(32, 16, &error);
  const uint64_t format = runtime.AllocateGuestMemory(64, 16, &error);
  const char format_text[] = "G:%s:%d:%08x:%c:%%";
  runtime.address_space().Write(source, guest_string, sizeof(guest_string));
  runtime.address_space().Write(format, format_text, sizeof(format_text));
  uint64_t snprintf_token = 0;
  pass &= Check(runtime.FindExternalSymbol("snprintf", &snprintf_token),
                "snprintf is exposed to Guest native code");
  NativeCallResult snprintf_result = runtime.CallAddress(
      snprintf_token,
      {destination, 128, format, source, static_cast<uint64_t>(-9), 0x2a, 'Q'});
  std::string output(128, '\0');
  runtime.address_space().Read(destination, output.data(), output.size());
  output.resize(output.find('\0'));
  pass &= Check(snprintf_result.ok && snprintf_result.value == output.size() &&
                    output == "G:guest:-9:0000002a:Q:%",
                snprintf_result.ok ? "Guest snprintf writes formatted output"
                                   : snprintf_result.error);

  NativeCallResult truncated = runtime.CallAddress(
      snprintf_token,
      {destination, 8, format, source, static_cast<uint64_t>(-9), 0x2a, 'Q'});
  std::string truncated_output(8, '\0');
  runtime.address_space().Read(destination, truncated_output.data(),
                               truncated_output.size());
  truncated_output.resize(truncated_output.find('\0'));
  pass &= Check(truncated.ok && truncated.value == 23 &&
                    truncated_output == "G:guest",
                truncated.ok ? "snprintf truncates and returns required length"
                             : truncated.error);

  std::cout << (pass ? "GUEST FORMAT ALL PASS\n" : "GUEST FORMAT FAIL\n");
  return pass ? 0 : 1;
}
