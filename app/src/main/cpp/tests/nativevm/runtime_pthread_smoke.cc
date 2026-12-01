#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

#include "nativevm/guest_native_runtime.h"

namespace {

bool ReadFile(const std::string& path, std::vector<uint8_t>* bytes) {
  std::ifstream input(path, std::ios::binary);
  if (!input) return false;
  bytes->assign(std::istreambuf_iterator<char>(input),
                std::istreambuf_iterator<char>());
  return true;
}

bool Check(bool condition, const std::string& message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << "\n";
    return false;
  }
  std::cout << "PASS: " << message << "\n";
  return true;
}

void AppendMovWide(std::vector<uint32_t>* code, int reg, uint64_t value) {
  code->push_back(0xD2800000u | (static_cast<uint32_t>(value & 0xFFFFu) << 5) |
                  static_cast<uint32_t>(reg));
  for (int shift = 16; shift <= 48; shift += 16) {
    code->push_back(0xF2800000u |
                    (static_cast<uint32_t>(shift / 16) << 21) |
                    (static_cast<uint32_t>((value >> shift) & 0xFFFFu) << 5) |
                    static_cast<uint32_t>(reg));
  }
}

void AppendMovSmall(std::vector<uint32_t>* code, int reg, uint32_t value) {
  code->push_back(0xD2800000u |
                  (static_cast<uint32_t>(value & 0xFFFFu) << 5) |
                  static_cast<uint32_t>(reg));
}

}  // namespace

int main(int argc, char** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  if (argc != 2) {
    std::cerr << "usage: runtime_pthread_smoke <payload.so>\n";
    return 2;
  }
  std::vector<uint8_t> elf;
  if (!ReadFile(argv[1], &elf)) {
    std::cerr << "FAIL: cannot read payload\n";
    return 2;
  }

  using namespace dexvm::nativevm;
  GuestNativeRuntime runtime;
  std::string error;
  NativeLoadResult loaded =
      runtime.Load(elf, "/data/app/lib/arm64/libhardened_payload.so");
  bool pass = loaded.ok;
  pass &= Check(loaded.ok, loaded.ok ? "runtime main thread initialized"
                                     : loaded.error);
  if (!loaded.ok) return 1;

  uint64_t create_token = 0;
  uint64_t join_token = 0;
  uint64_t cleanup_push_token = 0;
  uint64_t exit_token = 0;
  pass &= Check(runtime.FindExternalSymbol("pthread_create", &create_token) &&
                    runtime.FindExternalSymbol("pthread_join", &join_token) &&
                    runtime.FindExternalSymbol("__pthread_cleanup_push",
                                               &cleanup_push_token) &&
                    runtime.FindExternalSymbol("pthread_exit", &exit_token),
                "pthread lifecycle external tokens found");
  const uint64_t arena = runtime.AllocateGuestMemory(0x2000, 16, &error);
  pass &= Check(arena != 0, arena == 0 ? error : "guest synthetic arena allocated");
  if (arena == 0) return 1;

  const uint64_t create_program = arena;
  const uint64_t worker_program = arena + 0x400;
  const uint64_t join_program = arena + 0x800;
  const uint64_t move_probe = arena + 0x1000;
  const uint64_t thread_out = arena + 0xC00;
  const uint64_t retval_out = arena + 0xC10;
  const uint64_t cleanup_node = arena + 0xC20;
  const uint64_t cleanup_result = arena + 0xC28;
  const uint64_t cleanup_routine = arena + 0x1400;
  const uint64_t exit_program = arena + 0x1800;

  std::vector<uint32_t> create_code;
  create_code.push_back(0x910003D3u);  // mov x19, x30
  AppendMovWide(&create_code, 16, create_token);
  AppendMovWide(&create_code, 0, thread_out);
  AppendMovSmall(&create_code, 1, 0);
  AppendMovWide(&create_code, 2, worker_program);
  AppendMovSmall(&create_code, 3, 0x1234u);
  create_code.push_back(0xD63F0200u);  // blr x16
  create_code.push_back(0x9100027Eu);  // mov x30, x19
  create_code.push_back(0xD65F03C0u);  // ret

  std::vector<uint32_t> worker_code = {
      0xD65F03C0u,  // ret x0 (start argument)
  };

  std::vector<uint32_t> join_code;
  join_code.push_back(0x910003D3u);  // mov x19, x30
  AppendMovWide(&join_code, 16, join_token);
  AppendMovWide(&join_code, 17, thread_out);
  join_code.push_back(0xF9400220u);  // ldr x0, [x17]
  AppendMovWide(&join_code, 1, retval_out);
  join_code.push_back(0xD63F0200u);  // blr x16
  join_code.push_back(0x9100027Eu);  // mov x30, x19
  join_code.push_back(0xD65F03C0u);  // ret

  auto& space = runtime.address_space();
  std::vector<uint32_t> move_code;
  AppendMovWide(&move_code, 0, worker_program);
  move_code.push_back(0xD65F03C0u);
  pass &= Check(space.Write(move_probe, move_code.data(),
                            move_code.size() * sizeof(uint32_t)) &&
                    space.Write(create_program, create_code.data(),
                            create_code.size() * sizeof(uint32_t)) &&
                    space.Write(worker_program, worker_code.data(),
                                worker_code.size() * sizeof(uint32_t)) &&
                    space.Write(join_program, join_code.data(),
                                join_code.size() * sizeof(uint32_t)) &&
                    space.WriteU64(thread_out, 0) &&
                    space.WriteU64(retval_out, 0),
                "guest pthread programs prepared");
  NativeCallResult move_result = runtime.CallAddress(move_probe, {});
  pass &= Check(move_result.ok && move_result.value == worker_program,
                "synthetic MOVZ/MOVK address encoding is exact");

  NativeCallResult created = runtime.CallAddress(create_program, {});
  pass &= Check(created.ok && created.value == 0,
                created.ok ? "pthread_create thunk returned 0" : created.error);
  uint64_t tid = 0;
  space.ReadU64(thread_out, &tid);
  pass &= Check(tid != 0, "pthread_create returned a Guest tid");

  NativeCallResult joined = runtime.CallAddress(join_program, {});
  pass &= Check(joined.ok && joined.value == 0,
                joined.ok ? "pthread_join thunk returned 0" : joined.error);
  uint64_t thread_value = 0;
  space.ReadU64(retval_out, &thread_value);
  pass &= Check(thread_value == 0x1234u,
                "worker GuestThread executed and returned its argument");

  std::vector<uint32_t> cleanup_code;
  AppendMovWide(&cleanup_code, 1, cleanup_result);
  AppendMovSmall(&cleanup_code, 2, 0x77u);
  cleanup_code.push_back(0xB9000022u);  // str w2, [x1]
  cleanup_code.push_back(0xD65F03C0u);  // ret

  std::vector<uint32_t> exit_code;
  exit_code.push_back(0x910003F3u);  // mov x19, sp
  AppendMovWide(&exit_code, 16, cleanup_push_token);
  AppendMovWide(&exit_code, 0, cleanup_node);
  AppendMovWide(&exit_code, 1, cleanup_routine);
  AppendMovSmall(&exit_code, 2, 0);
  exit_code.push_back(0xD63F0200u);  // blr x16
  AppendMovWide(&exit_code, 16, exit_token);
  AppendMovSmall(&exit_code, 0, 0x55u);
  exit_code.push_back(0xD63F0200u);  // blr x16
  exit_code.push_back(0xD65F03C0u);  // ret

  pass &= Check(space.Write(cleanup_routine, cleanup_code.data(),
                            cleanup_code.size() * sizeof(uint32_t)) &&
                    space.Write(exit_program, exit_code.data(),
                                exit_code.size() * sizeof(uint32_t)) &&
                    space.WriteU32(cleanup_result, 0),
                "Guest pthread_exit cleanup program prepared");
  NativeCallResult exited = runtime.CallAddress(exit_program, {});
  uint32_t cleanup_value = 0;
  space.ReadU32(cleanup_result, &cleanup_value);
  pass &= Check(exited.ok && exited.value == 0x55u &&
                    exited.termination == A64CallTermination::kExited &&
                    cleanup_value == 0x77u,
                "pthread_exit runs Guest cleanup handlers");
  return pass ? 0 : 1;
}
