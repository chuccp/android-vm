#include <unistd.h>

#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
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
  runtime.SetProcessIdentity("com.example.nativevm",
                             "/tmp/dexvm-nativevm-process");

  uint64_t create_token = 0;
  uint64_t join_token = 0;
  uint64_t cleanup_push_token = 0;
  uint64_t exit_token = 0;
  uint64_t attr_init_token = 0;
  uint64_t attr_setstacksize_token = 0;
  uint64_t attr_destroy_token = 0;
  uint64_t getattr_token = 0;
  uint64_t getstacksize_token = 0;
  uint64_t gettid_token = 0;
  uint64_t bionic_gettid_token = 0;
  uint64_t setname_token = 0;
  uint64_t getname_token = 0;
  uint64_t syscall_token = 0;
  uint64_t tgkill_token = 0;
  uint64_t kill_token = 0;
  pass &= Check(runtime.FindExternalSymbol("pthread_create", &create_token) &&
                    runtime.FindExternalSymbol("pthread_join", &join_token) &&
                    runtime.FindExternalSymbol("__pthread_cleanup_push",
                                               &cleanup_push_token) &&
                    runtime.FindExternalSymbol("pthread_exit", &exit_token) &&
                    runtime.FindExternalSymbol("pthread_attr_init",
                                               &attr_init_token) &&
                    runtime.FindExternalSymbol("pthread_attr_setstacksize",
                                               &attr_setstacksize_token) &&
                    runtime.FindExternalSymbol("pthread_attr_destroy",
                                               &attr_destroy_token) &&
                    runtime.FindExternalSymbol("pthread_getattr_np",
                                               &getattr_token) &&
                    runtime.FindExternalSymbol("pthread_attr_getstacksize",
                                               &getstacksize_token) &&
                    runtime.FindExternalSymbol("pthread_gettid_np",
                                               &gettid_token) &&
                    runtime.FindExternalSymbol("gettid",
                                               &bionic_gettid_token) &&
                    runtime.FindExternalSymbol("pthread_setname_np",
                                               &setname_token) &&
                    runtime.FindExternalSymbol("pthread_getname_np",
                                               &getname_token) &&
                    runtime.FindExternalSymbol("syscall", &syscall_token) &&
                    runtime.FindExternalSymbol("tgkill", &tgkill_token) &&
                    runtime.FindExternalSymbol("kill", &kill_token),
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
  const uint64_t thread_attr = arena + 0xC40;
  const uint64_t attr_out = arena + 0xC80;
  const uint64_t attr_status = arena + 0xCC0;
  const uint64_t stacksize_out = arena + 0xCC8;
  const uint64_t stacksize_status = arena + 0xCD0;
  const uint64_t tid_out = arena + 0xCD8;
  const uint64_t bionic_tid_out = arena + 0xCE0;
  const uint64_t name_status = arena + 0xCE8;
  const uint64_t getname_status = arena + 0xCF0;
  const uint64_t guest_name = arena + 0xD00;
  const uint64_t name_out = arena + 0xD20;
  const uint64_t identity_probe = arena + 0x1C00;
  const uint64_t wake_op_program = arena + 0x1D00;
  const uint64_t svc_program = arena + 0x1E00;
  const uint64_t wake_op_value = arena + 0xCF0;

  std::vector<uint32_t> create_code;
  create_code.push_back(0x910003D3u);  // mov x19, x30
  AppendMovWide(&create_code, 16, attr_init_token);
  AppendMovWide(&create_code, 0, thread_attr);
  create_code.push_back(0xD63F0200u);  // blr x16
  AppendMovWide(&create_code, 16, attr_setstacksize_token);
  AppendMovWide(&create_code, 0, thread_attr);
  AppendMovWide(&create_code, 1, 0x10000u);
  create_code.push_back(0xD63F0200u);  // blr x16
  AppendMovWide(&create_code, 16, create_token);
  AppendMovWide(&create_code, 0, thread_out);
  AppendMovWide(&create_code, 1, thread_attr);
  AppendMovWide(&create_code, 2, worker_program);
  AppendMovSmall(&create_code, 3, 0x1234u);
  create_code.push_back(0xD63F0200u);  // blr x16
  AppendMovWide(&create_code, 16, attr_destroy_token);
  AppendMovWide(&create_code, 0, thread_attr);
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
  pass &= Check(runtime.BindJavaThreadPeer(tid, 0x4a415641u, &error) &&
                    runtime.FindJavaThreadPeer(tid) == 0x4a415641u,
                "Guest pthread identity binds its Java Thread peer");
  NativeCallResult worker_tid_result =
      runtime.CallAddress(gettid_token, {tid});
  const uint32_t worker_tid =
      static_cast<uint32_t>(worker_tid_result.value);
  NativeCallResult valid_tgkill =
      runtime.CallAddress(
          tgkill_token,
          {static_cast<uint64_t>(::getpid()), worker_tid, 0});
  NativeCallResult wrong_process =
      runtime.CallAddress(tgkill_token,
                          {static_cast<uint64_t>(::getpid()) + 1, worker_tid, 0});
  NativeCallResult invalid_signal =
      runtime.CallAddress(
          tgkill_token,
          {static_cast<uint64_t>(::getpid()), worker_tid, 64});
  NativeCallResult self_process_signal =
      runtime.CallAddress(
          kill_token, {static_cast<uint64_t>(::getpid()), 0});
  NativeCallResult invalid_process_signal =
      runtime.CallAddress(
          kill_token, {static_cast<uint64_t>(::getpid()), 64});
  if (!worker_tid_result.ok || worker_tid == 0 ||
      !valid_tgkill.ok || valid_tgkill.value != 0 ||
      !wrong_process.ok || wrong_process.value != UINT64_MAX ||
      !invalid_signal.ok || invalid_signal.value != UINT64_MAX ||
      !self_process_signal.ok || self_process_signal.value != 0 ||
      !invalid_process_signal.ok ||
      invalid_process_signal.value != UINT64_MAX) {
    std::cerr << "signal identity: valid=" << valid_tgkill.value
              << "/" << valid_tgkill.error
              << " wrong=" << wrong_process.value << "/"
              << wrong_process.error
              << " badsig=" << invalid_signal.value << "/"
              << invalid_signal.error
              << " self=" << self_process_signal.value << "/"
              << self_process_signal.error
              << " badkill=" << invalid_process_signal.value << "/"
              << invalid_process_signal.error << "\n";
  }
  pass &= Check(worker_tid_result.ok && worker_tid != 0 &&
                    valid_tgkill.ok && valid_tgkill.value == 0 &&
                    wrong_process.ok && wrong_process.value == UINT64_MAX &&
                    invalid_signal.ok && invalid_signal.value == UINT64_MAX &&
                    self_process_signal.ok &&
                    self_process_signal.value == 0 &&
                    invalid_process_signal.ok &&
                    invalid_process_signal.value == UINT64_MAX,
                "tgkill validates VM tgid/tid and returns libc errno shape");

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

  std::vector<uint32_t> identity_code;
  identity_code.push_back(0x910003D3u);  // mov x19, x30
  identity_code.push_back(0xF9400000u);  // ldr x0, [x0]
  identity_code.push_back(0xAA0003F4u);  // mov x20, x0
  AppendMovWide(&identity_code, 16, getattr_token);
  identity_code.push_back(0xAA1403E0u);  // mov x0, x20
  AppendMovWide(&identity_code, 1, attr_out);
  identity_code.push_back(0xD63F0200u);  // blr x16
  AppendMovWide(&identity_code, 21, attr_status);
  identity_code.push_back(0xB90002A0u);  // str w0, [x21]
  AppendMovWide(&identity_code, 16, getstacksize_token);
  AppendMovWide(&identity_code, 0, attr_out);
  AppendMovWide(&identity_code, 1, stacksize_out);
  identity_code.push_back(0xD63F0200u);  // blr x16
  AppendMovWide(&identity_code, 21, stacksize_status);
  identity_code.push_back(0xB90002A0u);  // str w0, [x21]
  AppendMovWide(&identity_code, 16, gettid_token);
  identity_code.push_back(0xAA1403E0u);  // mov x0, x20
  identity_code.push_back(0xD63F0200u);  // blr x16
  AppendMovWide(&identity_code, 21, tid_out);
  identity_code.push_back(0xF90002A0u);  // str x0, [x21]
  AppendMovWide(&identity_code, 16, bionic_gettid_token);
  identity_code.push_back(0xD63F0200u);  // blr x16
  AppendMovWide(&identity_code, 21, bionic_tid_out);
  identity_code.push_back(0xF90002A0u);  // str x0, [x21]
  AppendMovWide(&identity_code, 16, setname_token);
  identity_code.push_back(0xAA1403E0u);  // mov x0, x20
  AppendMovWide(&identity_code, 1, guest_name);
  identity_code.push_back(0xD63F0200u);  // blr x16
  AppendMovWide(&identity_code, 21, name_status);
  identity_code.push_back(0xB90002A0u);  // str w0, [x21]
  AppendMovWide(&identity_code, 16, getname_token);
  identity_code.push_back(0xAA1403E0u);  // mov x0, x20
  AppendMovWide(&identity_code, 1, name_out);
  AppendMovSmall(&identity_code, 2, 32);
  identity_code.push_back(0xD63F0200u);  // blr x16
  AppendMovWide(&identity_code, 21, getname_status);
  identity_code.push_back(0xB90002A0u);  // str w0, [x21]
  identity_code.push_back(0x9100027Eu);  // mov x30, x19
  identity_code.push_back(0xD65F03C0u);  // ret
  std::string guest_name_text = "native-worker";
  pass &= Check(space.Write(identity_probe, identity_code.data(),
                            identity_code.size() * sizeof(uint32_t)) &&
                    space.Write(guest_name, guest_name_text.c_str(),
                                guest_name_text.size() + 1),
                "Guest pthread identity probe prepared");
  NativeCallResult identity = runtime.CallAddress(identity_probe, {thread_out});
  uint32_t attr_read_status = 1;
  uint32_t stack_status = 1;
  uint32_t set_name_status = 1;
  uint32_t get_name_status = 1;
  uint64_t stack_size = 0;
  uint64_t guest_tid = 0;
  uint64_t bionic_tid = 0;
  char observed_name[32] = {};
  space.ReadU32(attr_status, &attr_read_status);
  space.ReadU32(stacksize_status, &stack_status);
  space.ReadU64(stacksize_out, &stack_size);
  space.ReadU32(name_status, &set_name_status);
  space.ReadU32(getname_status, &get_name_status);
  space.ReadU64(tid_out, &guest_tid);
  space.ReadU64(bionic_tid_out, &bionic_tid);
  space.Read(name_out, observed_name, sizeof(observed_name));
  const bool identity_ok =
      identity.ok && attr_read_status == 0 && stack_status == 0 &&
      stack_size == 0x10000u && guest_tid != 0 && set_name_status == 0 &&
      get_name_status == 0 && guest_name_text == observed_name &&
      bionic_tid == static_cast<uint64_t>(::getpid());
  if (!identity_ok) {
    std::cerr << "identity probe: ok=" << identity.ok
              << " attr=" << attr_read_status << " stack=" << stack_status
              << " stack_size=" << stack_size << " tid=" << guest_tid
              << " setname=" << set_name_status
              << " getname=" << get_name_status
              << " gettid=" << bionic_tid
              << " name=" << observed_name << " error=" << identity.error
              << "\n";
  }
  pass &= Check(identity_ok,
                "Guest pthread attrs, tid and name flow through A64 thunks");

  const uint64_t procfs_io = runtime.AllocateGuestMemory(0x1000, 16, &error);
  pass &= Check(procfs_io != 0,
                procfs_io == 0 ? error : "Guest procfs probe storage allocated");
  const std::string task_status_path =
      "/proc/" + std::to_string(::getpid()) + "/task/" +
      std::to_string(::getpid()) + "/status";
  const std::string read_mode = "r";
  uint64_t fopen_token = 0;
  uint64_t fread_token = 0;
  uint64_t fclose_token = 0;
  pass &= Check(runtime.FindExternalSymbol("fopen", &fopen_token) &&
                    runtime.FindExternalSymbol("fread", &fread_token) &&
                    runtime.FindExternalSymbol("fclose", &fclose_token),
                "Guest procfs stdio external tokens found");
  pass &= Check(
      space.Write(procfs_io, task_status_path.c_str(),
                  task_status_path.size() + 1) &&
          space.Write(procfs_io + 0x100, read_mode.c_str(),
                      read_mode.size() + 1),
      "Guest procfs task-status path prepared");
  std::vector<uint32_t> procfs_code;
  procfs_code.push_back(0x910003D3u);  // mov x19, x30
  AppendMovWide(&procfs_code, 20, procfs_io + 0x200);
  AppendMovWide(&procfs_code, 16, fopen_token);
  AppendMovWide(&procfs_code, 0, procfs_io);
  AppendMovWide(&procfs_code, 1, procfs_io + 0x100);
  procfs_code.push_back(0xD63F0200u);  // blr x16
  procfs_code.push_back(0xF9000280u);  // str x0, [x20]
  AppendMovWide(&procfs_code, 16, fread_token);
  AppendMovWide(&procfs_code, 0, procfs_io + 0x400);
  AppendMovSmall(&procfs_code, 1, 1);
  AppendMovSmall(&procfs_code, 2, 768);
  procfs_code.push_back(0xF9400283u);  // ldr x3, [x20]
  procfs_code.push_back(0xD63F0200u);  // blr x16
  AppendMovWide(&procfs_code, 17, procfs_io + 0x208);
  procfs_code.push_back(0xF9000220u);  // str x0, [x17]
  AppendMovWide(&procfs_code, 16, fclose_token);
  procfs_code.push_back(0xF9400280u);  // ldr x0, [x20]
  procfs_code.push_back(0xD63F0200u);  // blr x16
  procfs_code.push_back(0x9100027Eu);  // mov x30, x19
  procfs_code.push_back(0xD65F03C0u);  // ret
  pass &= Check(
      space.Write(procfs_io + 0x800, procfs_code.data(),
                  procfs_code.size() * sizeof(uint32_t)),
      "Guest procfs stdio program prepared");
  NativeCallResult task_probe =
      runtime.CallAddress(procfs_io + 0x800, {});
  uint64_t task_file = 0;
  uint64_t task_read = 0;
  space.ReadU64(procfs_io + 0x200, &task_file);
  space.ReadU64(procfs_io + 0x208, &task_read);
  pass &= Check(task_probe.ok && task_file != 0 &&
                    task_file != std::numeric_limits<uint64_t>::max(),
                task_probe.ok ? "Guest fopen opens its pthread task status"
                              : task_probe.error);
  char task_status[768] = {};
  space.Read(procfs_io + 0x400, task_status, sizeof(task_status) - 1);
  const std::string task_status_text(task_status);
  const bool task_status_ok =
      task_probe.ok && task_read != 0 &&
      task_status_text.find("Name:\tmain\n") !=
          std::string::npos &&
      task_status_text.find("NSpid:\t" + std::to_string(::getpid())) !=
          std::string::npos &&
      task_status_text.find("NSpgid:\t" +
                            std::to_string(static_cast<uint32_t>(::getpgrp()))) !=
          std::string::npos &&
      task_status_text.find("NSsid:\t" +
                            std::to_string(static_cast<uint32_t>(::getsid(0)))) !=
          std::string::npos;
  if (!task_status_ok) {
    std::cerr << "task status: open=" << task_file
              << " read=" << task_read << " path=" << task_status_path
              << " text=" << task_status_text << "\n";
  }
  pass &= Check(task_status_ok,
                "Guest /proc/<pid>/task/<tid>/status exposes its own identity");

  const uint64_t compat_io = runtime.AllocateGuestMemory(0x1000, 16, &error);
  const std::string platform_library = "liblog.so";
  const std::string platform_symbol = "__android_log_write";
  uint64_t dlopen_token = 0;
  uint64_t dlsym_token = 0;
  uint64_t dlclose_token = 0;
  pass &= Check(compat_io != 0 &&
                    runtime.FindExternalSymbol("dlopen", &dlopen_token) &&
                    runtime.FindExternalSymbol("dlsym", &dlsym_token) &&
                    runtime.FindExternalSymbol("dlclose", &dlclose_token),
                "Guest platform-library symbols found");
  pass &= Check(
      space.Write(compat_io, platform_library.c_str(),
                  platform_library.size() + 1) &&
          space.Write(compat_io + 0x40, platform_symbol.c_str(),
                      platform_symbol.size() + 1),
      "Guest platform-library probe strings prepared");
  std::vector<uint32_t> platform_code;
  platform_code.push_back(0x910003D3u);  // mov x19, x30
  AppendMovWide(&platform_code, 16, dlopen_token);
  AppendMovWide(&platform_code, 0, compat_io);
  AppendMovSmall(&platform_code, 1, 2);
  platform_code.push_back(0xD63F0200u);  // blr x16
  platform_code.push_back(0xAA0003F4u);  // mov x20, x0
  AppendMovWide(&platform_code, 17, compat_io + 0x100);
  platform_code.push_back(0xF9000220u);  // str x0, [x17]
  AppendMovWide(&platform_code, 16, dlsym_token);
  platform_code.push_back(0xAA1403E0u);  // mov x0, x20
  AppendMovWide(&platform_code, 1, compat_io + 0x40);
  platform_code.push_back(0xD63F0200u);  // blr x16
  AppendMovWide(&platform_code, 17, compat_io + 0x108);
  platform_code.push_back(0xF9000220u);  // str x0, [x17]
  AppendMovWide(&platform_code, 16, dlclose_token);
  platform_code.push_back(0xAA1403E0u);  // mov x0, x20
  platform_code.push_back(0xD63F0200u);  // blr x16
  platform_code.push_back(0x9100027Eu);  // mov x30, x19
  platform_code.push_back(0xD65F03C0u);  // ret
  pass &= Check(
      space.Write(compat_io + 0x200, platform_code.data(),
                  platform_code.size() * sizeof(uint32_t)),
      "Guest platform-library dlopen program prepared");
  NativeCallResult platform_probe =
      runtime.CallAddress(compat_io + 0x200, {});
  uint64_t platform_handle = 0;
  uint64_t platform_symbol_address = 0;
  space.ReadU64(compat_io + 0x100, &platform_handle);
  space.ReadU64(compat_io + 0x108, &platform_symbol_address);
  pass &= Check(platform_probe.ok && platform_handle != 0 &&
                    platform_symbol_address != 0,
                "Guest dlopen/dlsym resolves liblog.so through platform symbols");

  const std::string format_text = "vm-%d";
  const std::string concat_destination = "ab";
  const std::string concat_source = "cdef";
  uint64_t asprintf_token = 0;
  uint64_t strncat_check_token = 0;
  uint64_t arc4random_uniform_token = 0;
  pass &= Check(
      runtime.FindExternalSymbol("asprintf", &asprintf_token) &&
          runtime.FindExternalSymbol("__strncat_chk", &strncat_check_token) &&
          runtime.FindExternalSymbol("arc4random_uniform",
                                     &arc4random_uniform_token),
      "Guest Bionic compatibility symbols found");
  pass &= Check(
      space.Write(compat_io + 0x300, format_text.c_str(),
                  format_text.size() + 1) &&
          space.Write(compat_io + 0x340, concat_destination.c_str(),
                      concat_destination.size() + 1) &&
          space.Write(compat_io + 0x350, concat_source.c_str(),
                      concat_source.size() + 1),
      "Guest Bionic compatibility probe strings prepared");
  std::vector<uint32_t> compatibility_code;
  compatibility_code.push_back(0x910003D3u);  // mov x19, x30
  AppendMovWide(&compatibility_code, 16, asprintf_token);
  AppendMovWide(&compatibility_code, 0, compat_io + 0x380);
  AppendMovWide(&compatibility_code, 1, compat_io + 0x300);
  AppendMovSmall(&compatibility_code, 2, 7);
  compatibility_code.push_back(0xD63F0200u);  // blr x16
  AppendMovWide(&compatibility_code, 17, compat_io + 0x388);
  compatibility_code.push_back(0xF9000220u);  // str x0, [x17]
  AppendMovWide(&compatibility_code, 16, strncat_check_token);
  AppendMovWide(&compatibility_code, 0, compat_io + 0x340);
  AppendMovWide(&compatibility_code, 1, compat_io + 0x350);
  AppendMovSmall(&compatibility_code, 2, 2);
  AppendMovSmall(&compatibility_code, 3, 5);
  compatibility_code.push_back(0xD63F0200u);  // blr x16
  AppendMovWide(&compatibility_code, 17, compat_io + 0x390);
  compatibility_code.push_back(0xF9000220u);  // str x0, [x17]
  AppendMovWide(&compatibility_code, 16, arc4random_uniform_token);
  AppendMovSmall(&compatibility_code, 0, 1);
  compatibility_code.push_back(0xD63F0200u);  // blr x16
  AppendMovWide(&compatibility_code, 17, compat_io + 0x398);
  compatibility_code.push_back(0xF9000220u);  // str x0, [x17]
  compatibility_code.push_back(0x9100027Eu);  // mov x30, x19
  compatibility_code.push_back(0xD65F03C0u);  // ret
  pass &= Check(
      space.Write(compat_io + 0x500, compatibility_code.data(),
                  compatibility_code.size() * sizeof(uint32_t)),
      "Guest Bionic compatibility program prepared");
  NativeCallResult compatibility_probe =
      runtime.CallAddress(compat_io + 0x500, {});
  uint64_t formatted_string = 0;
  uint64_t formatted_length = 0;
  uint64_t concat_return = 0;
  uint64_t bounded_random = 1;
  char formatted_text[16] = {};
  char concat_text[16] = {};
  space.ReadU64(compat_io + 0x380, &formatted_string);
  space.ReadU64(compat_io + 0x388, &formatted_length);
  space.ReadU64(compat_io + 0x390, &concat_return);
  space.ReadU64(compat_io + 0x398, &bounded_random);
  if (formatted_string != 0) {
    space.Read(formatted_string, formatted_text, sizeof(formatted_text) - 1);
  }
  space.Read(compat_io + 0x340, concat_text, sizeof(concat_text) - 1);
  pass &= Check(compatibility_probe.ok && formatted_length == 4 &&
                    std::string(formatted_text) == "vm-7" &&
                    concat_return == compat_io + 0x340 &&
                    std::string(concat_text) == "abcd" && bounded_random == 0,
                "Guest asprintf, fortified strncat and arc4random execute");

  std::vector<uint32_t> wake_op_code;
  wake_op_code.push_back(0x910003D3u);  // mov x19, x30
  AppendMovWide(&wake_op_code, 16, syscall_token);
  AppendMovSmall(&wake_op_code, 0, 98);
  AppendMovWide(&wake_op_code, 1, wake_op_value);
  AppendMovSmall(&wake_op_code, 2, 5);
  AppendMovSmall(&wake_op_code, 3, 0);
  AppendMovSmall(&wake_op_code, 4, 0);
  AppendMovWide(&wake_op_code, 5, wake_op_value);
  AppendMovSmall(&wake_op_code, 6, 1u << 12);
  wake_op_code.push_back(0xD63F0200u);  // blr x16
  wake_op_code.push_back(0x9100027Eu);  // mov x30, x19
  wake_op_code.push_back(0xD65F03C0u);  // ret
  pass &= Check(space.Write(wake_op_program, wake_op_code.data(),
                            wake_op_code.size() * sizeof(uint32_t)) &&
                    space.WriteU32(wake_op_value, 0),
                "FUTEX_WAKE_OP syscall probe prepared");
  NativeCallResult wake_op = runtime.CallAddress(wake_op_program, {});
  uint32_t wake_op_observed = 0;
  space.ReadU32(wake_op_value, &wake_op_observed);
  if (!wake_op.ok || wake_op.value != 0 || wake_op_observed != 1) {
    std::cerr << "wake_op: ok=" << wake_op.ok
              << " value=" << wake_op.value
              << " observed=" << wake_op_observed
              << " error=" << wake_op.error << "\n";
  }
  pass &= Check(wake_op.ok && wake_op.value == 0 &&
                    wake_op_observed == 1,
                "A64 syscall FUTEX_WAKE_OP reaches the Guest futex table");

  std::vector<uint32_t> svc_code = {
      0xD2801588u,  // mov x8, #172 (getpid)
      0xD4000001u,  // svc #0
      0xD65F03C0u,  // ret
  };
  pass &= Check(space.Write(svc_program, svc_code.data(),
                            svc_code.size() * sizeof(uint32_t)),
                "Guest SVC getpid program prepared");
  NativeCallResult svc = runtime.CallAddress(svc_program, {});
  pass &= Check(svc.ok && svc.value == static_cast<uint64_t>(::getpid()),
                "Guest svc #0 enters the shared syscall dispatcher");
  return pass ? 0 : 1;
}
