#include <sys/mman.h>
#include <unistd.h>

#include <cstring>
#include <iostream>
#include <string>
#include <vector>

#include "nativevm/guest_format.h"
#include "nativevm/native_runtime.h"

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

  NativeRuntime runtime;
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

  auto find_token = [&](const char* name, uint64_t* token) {
    return runtime.FindExternalSymbol(name, token);
  };

  uint64_t stdin_symbol = 0;
  uint64_t stdout_symbol = 0;
  uint64_t stderr_symbol = 0;
  const bool stdio_symbols =
      find_token("stdin", &stdin_symbol) &&
      find_token("stdout", &stdout_symbol) &&
      find_token("stderr", &stderr_symbol);
  uint64_t stdin_handle = 0;
  uint64_t stdout_handle = 0;
  uint64_t stderr_handle = 0;
  const bool stdio_handles =
      stdio_symbols &&
      runtime.address_space().ReadU64(stdin_symbol, &stdin_handle) &&
      runtime.address_space().ReadU64(stdout_symbol, &stdout_handle) &&
      runtime.address_space().ReadU64(stderr_symbol, &stderr_handle);
  pass &= Check(stdio_handles && stdin_handle != 0 && stdout_handle != 0 &&
                    stderr_handle != 0,
                "Guest stdin/stdout/stderr globals expose FILE handles");

  uint64_t fileno_token = 0;
  NativeCallResult stdin_fd{};
  NativeCallResult stdout_fd{};
  NativeCallResult stderr_fd{};
  const bool fileno_tokens = find_token("fileno", &fileno_token);
  if (fileno_tokens) {
    stdin_fd = runtime.CallAddress(fileno_token, {stdin_handle});
    stdout_fd = runtime.CallAddress(fileno_token, {stdout_handle});
    stderr_fd = runtime.CallAddress(fileno_token, {stderr_handle});
  }
  pass &= Check(fileno_tokens && stdin_fd.ok && stdin_fd.value == 0 &&
                    stdout_fd.ok && stdout_fd.value == 1 && stderr_fd.ok &&
                    stderr_fd.value == 2,
                "fileno(stdin/stdout/stderr) == 0/1/2");

  const uint64_t stdio_scratch =
      runtime.AllocateGuestMemory(128, 16, &error);
  uint64_t printf_token = 0;
  uint64_t fprintf_token = 0;
  uint64_t putchar_token = 0;
  const bool print_tokens =
      find_token("printf", &printf_token) &&
      find_token("fprintf", &fprintf_token) &&
      find_token("putchar", &putchar_token);
  pass &= Check(print_tokens && stdio_scratch != 0,
                "Guest printf/fprintf/putchar are exposed");
  const char printf_format_text[] = "P:%s:%d\n";
  const char fprintf_format_text[] = "F:%s\n";
  const bool formats_ready =
      stdio_scratch != 0 &&
      runtime.address_space().Write(stdio_scratch, printf_format_text,
                                    sizeof(printf_format_text)) &&
      runtime.address_space().Write(stdio_scratch + 64,
                                    fprintf_format_text,
                                    sizeof(fprintf_format_text));
  pass &= Check(formats_ready, "Guest printf format buffers are writable");

  int capture_pipe[2] = {-1, -1};
  int saved_stdout = -1;
  bool capture_ready = false;
  if (print_tokens && formats_ready) {
    std::cout.flush();
    if (::pipe(capture_pipe) == 0) {
      saved_stdout = ::dup(STDOUT_FILENO);
      if (saved_stdout >= 0 &&
          ::dup2(capture_pipe[1], STDOUT_FILENO) == STDOUT_FILENO) {
        capture_ready = true;
        ::close(capture_pipe[1]);
        capture_pipe[1] = -1;
      } else {
        if (saved_stdout >= 0) ::close(saved_stdout);
        saved_stdout = -1;
        ::close(capture_pipe[0]);
        ::close(capture_pipe[1]);
        capture_pipe[0] = -1;
        capture_pipe[1] = -1;
      }
    }
  }

  NativeCallResult printf_result{};
  NativeCallResult fprintf_result{};
  NativeCallResult putchar_result{};
  if (capture_ready) {
    printf_result =
        runtime.CallAddress(printf_token, {stdio_scratch, source, 7});
    putchar_result = runtime.CallAddress(putchar_token, {'X'});
    fprintf_result = runtime.CallAddress(
        fprintf_token, {stdout_handle, stdio_scratch + 64, source});
    ::dup2(saved_stdout, STDOUT_FILENO);
    ::close(saved_stdout);
    saved_stdout = -1;

    std::string captured;
    char buffer[128];
    ssize_t count = 0;
    while ((count = ::read(capture_pipe[0], buffer, sizeof(buffer))) > 0) {
      captured.append(buffer, static_cast<size_t>(count));
    }
    ::close(capture_pipe[0]);
    capture_pipe[0] = -1;
    pass &= Check(printf_result.ok && printf_result.value == 10 &&
                      putchar_result.ok &&
                      putchar_result.value == static_cast<uint64_t>('X') &&
                      fprintf_result.ok && fprintf_result.value == 8 &&
                      captured == "P:guest:7\nXF:guest\n",
                  "printf/putchar/fprintf write through Guest stdout");
  }
  pass &= Check(capture_ready, "Guest stdio capture setup");

  auto call_external = [&](const char* name,
                           const std::vector<uint64_t>& arguments,
                           NativeCallResult* result) {
    uint64_t token = 0;
    if (!runtime.FindExternalSymbol(name, &token)) return false;
    *result = runtime.CallAddress(token, arguments);
    return true;
  };

  const uint64_t libc_scratch =
      runtime.AllocateGuestMemory(512, 16, &error);
  pass &= Check(libc_scratch != 0, "Guest libc test scratch allocated");

  auto write_guest = [&](uint64_t address, const char* data, size_t size) {
    return runtime.address_space().Write(address, data, size);
  };
  auto read_guest = [&](uint64_t address, void* data, size_t size) {
    return runtime.address_space().Read(address, data, size);
  };

  pass &= Check(write_guest(libc_scratch, "abc", 4),
                "libc test writes strnlen input");
  NativeCallResult strnlen_short{};
  NativeCallResult strnlen_long{};
  const bool strnlen_calls =
      call_external("strnlen", {libc_scratch, 2}, &strnlen_short) &&
      call_external("strnlen", {libc_scratch, 8}, &strnlen_long);
  pass &= Check(strnlen_calls && strnlen_short.ok &&
                    strnlen_short.value == 2 && strnlen_long.ok &&
                    strnlen_long.value == 3,
                "Guest strnlen honors the bound");

  write_guest(libc_scratch + 32, "ZZZZZZZZ", 8);
  write_guest(libc_scratch, "hello", 6);
  NativeCallResult strlcpy_result{};
  bool libc_ok =
      call_external("strlcpy", {libc_scratch + 32, libc_scratch, 4},
                    &strlcpy_result);
  char copied[4] = {};
  libc_ok = libc_ok && strlcpy_result.ok && strlcpy_result.value == 5 &&
            read_guest(libc_scratch + 32, copied, sizeof(copied));
  pass &= Check(libc_ok && std::string(copied, 3) == "hel" && copied[3] == 0,
                "Guest strlcpy copies, truncates, and terminates");

  write_guest(libc_scratch + 48, "he", 3);
  write_guest(libc_scratch + 56, "llo", 4);
  NativeCallResult strlcat_result{};
  libc_ok = call_external("strlcat",
                          {libc_scratch + 48, libc_scratch + 56, 8},
                          &strlcat_result);
  char appended[8] = {};
  libc_ok = libc_ok && strlcat_result.ok && strlcat_result.value == 5 &&
            read_guest(libc_scratch + 48, appended, sizeof(appended));
  pass &= Check(libc_ok && std::string(appended) == "hello",
                "Guest strlcat appends and returns the combined length");

  write_guest(libc_scratch + 64, "ZZZZZZZZ", 8);
  write_guest(libc_scratch + 72, "hi", 3);
  NativeCallResult stpncpy_result{};
  libc_ok = call_external("stpncpy",
                          {libc_scratch + 64, libc_scratch + 72, 4},
                          &stpncpy_result);
  char padded[4] = {};
  libc_ok = libc_ok && stpncpy_result.ok &&
            stpncpy_result.value == libc_scratch + 66 &&
            read_guest(libc_scratch + 64, padded, sizeof(padded));
  pass &= Check(libc_ok && padded[0] == 'h' && padded[1] == 'i' &&
                    padded[2] == 0 && padded[3] == 0,
                "Guest stpncpy pads and returns the terminator");

  write_guest(libc_scratch + 96, "a:b", 4);
  write_guest(libc_scratch + 120, ":", 2);
  uint64_t scratch_pointer = libc_scratch + 96;
  runtime.address_space().WriteU64(libc_scratch + 112, scratch_pointer);
  NativeCallResult strsep_first{};
  NativeCallResult strsep_second{};
  NativeCallResult strsep_end{};
  libc_ok = call_external("strsep",
                          {libc_scratch + 112, libc_scratch + 120},
                          &strsep_first) &&
            read_guest(libc_scratch + 96, copied, 2);
  uint64_t next_pointer = 0;
  libc_ok = libc_ok && strsep_first.ok &&
            strsep_first.value == libc_scratch + 96 && copied[0] == 'a' &&
            copied[1] == 0 &&
            runtime.address_space().ReadU64(libc_scratch + 112,
                                            &next_pointer) &&
            next_pointer == libc_scratch + 98;
  libc_ok = libc_ok &&
            call_external("strsep",
                          {libc_scratch + 112, libc_scratch + 120},
                          &strsep_second);
  libc_ok = libc_ok && strsep_second.ok &&
            strsep_second.value == libc_scratch + 98 &&
            runtime.address_space().ReadU64(libc_scratch + 112,
                                            &next_pointer) &&
            next_pointer == 0 &&
            call_external("strsep",
                          {libc_scratch + 112, libc_scratch + 120},
                          &strsep_end);
  libc_ok = libc_ok && strsep_end.ok && strsep_end.value == 0;
  pass &= Check(libc_ok, "Guest strsep splits and updates the cursor");

  write_guest(libc_scratch + 128, "a:b", 4);
  runtime.address_space().WriteU64(libc_scratch + 136, 0);
  NativeCallResult strtok_first{};
  NativeCallResult strtok_second{};
  NativeCallResult strtok_end{};
  libc_ok = call_external("strtok_r",
                          {libc_scratch + 128, libc_scratch + 120,
                           libc_scratch + 136},
                          &strtok_first) &&
            call_external("strtok_r",
                          {0, libc_scratch + 120, libc_scratch + 136},
                          &strtok_second) &&
            call_external("strtok_r",
                          {0, libc_scratch + 120, libc_scratch + 136},
                          &strtok_end);
  pass &= Check(libc_ok && strtok_first.ok &&
                    strtok_first.value == libc_scratch + 128 &&
                    strtok_second.ok &&
                    strtok_second.value == libc_scratch + 130 &&
                    strtok_end.ok && strtok_end.value == 0,
                "Guest strtok_r resumes from the caller-owned cursor");

  write_guest(libc_scratch + 144, "xxabcyy", 7);
  write_guest(libc_scratch + 160, "abc", 4);
  NativeCallResult memmem_result{};
  libc_ok = call_external("memmem",
                          {libc_scratch + 144, 7, libc_scratch + 160, 3},
                          &memmem_result);
  pass &= Check(libc_ok && memmem_result.ok &&
                    memmem_result.value == libc_scratch + 146,
                "Guest memmem searches binary haystacks");

  write_guest(libc_scratch + 176, "hello", 6);
  NativeCallResult strndup_result{};
  libc_ok = call_external("strndup", {libc_scratch + 176, 3},
                          &strndup_result);
  char duplicated[4] = {};
  libc_ok = libc_ok && strndup_result.ok && strndup_result.value != 0 &&
            read_guest(strndup_result.value, duplicated, sizeof(duplicated));
  pass &= Check(libc_ok && std::string(duplicated, 3) == "hel" &&
                    duplicated[3] == 0,
                "Guest strndup returns a bounded copy");

  NativeCallResult usable_result{};
  libc_ok = call_external("malloc_usable_size", {libc_scratch},
                          &usable_result);
  pass &= Check(libc_ok && usable_result.ok && usable_result.value >= 512,
                "Guest malloc_usable_size reports tracked allocation size");

  std::cout << (pass ? "GUEST FORMAT ALL PASS\n" : "GUEST FORMAT FAIL\n");
  return pass ? 0 : 1;
}
