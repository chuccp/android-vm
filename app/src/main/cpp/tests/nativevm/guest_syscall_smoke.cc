#include <sys/mman.h>
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <unistd.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <string>

#include "nativevm/guest_syscall.h"

namespace {

bool Check(bool condition, const std::string& message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << "\n";
    return false;
  }
  std::cout << "PASS: " << message << "\n";
  return true;
}

uint64_t WriteString(dexvm::nativevm::GuestAddressSpace& memory,
                     const std::string& value) {
  const uint64_t address = reinterpret_cast<uint64_t>(memory.Reserve(
      value.size() + 1, PROT_READ | PROT_WRITE, "syscall-string", nullptr));
  if (address != 0) {
    memory.Write(address, value.c_str(), value.size() + 1);
  }
  return address;
}

}  // namespace

int main() {
  using namespace dexvm::nativevm;
  GuestAddressSpace memory;
  std::string error;
  void* scratch =
      memory.Reserve(0x4000, PROT_READ | PROT_WRITE, "syscall-scratch", &error);
  if (scratch == nullptr) {
    std::cerr << "FAIL: reserve scratch: " << error << "\n";
    return 1;
  }
  GuestThreadManager threads(
      memory, [](uint64_t, A64Cpu&, std::string*) { return true; });
  GuestThread* main_thread = threads.CreateMain(&error);
  if (main_thread == nullptr) return 1;
  A64Cpu cpu(memory, main_thread->context(),
             [](uint64_t, A64Cpu&, std::string*) { return true; });
  GuestSyscallDispatcher syscalls(memory, threads, 16384);
  syscalls.SetProcessIdentity(10001, 10000, 20001);
  bool pass = true;

  GuestSyscallResult guest_pid = syscalls.Dispatch(
      guest_syscall_numbers::kGetpid, {0, 0, 0, 0, 0, 0}, cpu, main_thread);
  GuestSyscallResult guest_ppid = syscalls.Dispatch(
      guest_syscall_numbers::kGetppid, {0, 0, 0, 0, 0, 0}, cpu, main_thread);
  GuestSyscallResult guest_uid = syscalls.Dispatch(
      guest_syscall_numbers::kGetuid, {0, 0, 0, 0, 0, 0}, cpu, main_thread);
  GuestSyscallResult guest_euid = syscalls.Dispatch(
      guest_syscall_numbers::kGeteuid, {0, 0, 0, 0, 0, 0}, cpu, main_thread);
  pass &= Check(guest_pid.error == 0 && guest_pid.value == 10001 &&
                    guest_ppid.error == 0 && guest_ppid.value == 10000 &&
                    guest_uid.error == 0 && guest_uid.value == 20001 &&
                    guest_euid.error == 0 && guest_euid.value == 20001,
                "Guest getpid/getppid/getuid return VM process identity");

  char path_template[] = "/tmp/dexvm-syscall-XXXXXX";
  const int seed_fd = ::mkstemp(path_template);
  if (seed_fd < 0) return 1;
  ::close(seed_fd);
  const uint64_t path = WriteString(memory, path_template);
  constexpr uint64_t kAtFdcwd = static_cast<uint64_t>(-100);
  constexpr int kOpenReadWriteCreateTrunc = 2 | 0100 | 01000;
  GuestSyscallResult opened = syscalls.Dispatch(
      guest_syscall_numbers::kOpenAt,
      {kAtFdcwd, path, static_cast<uint64_t>(kOpenReadWriteCreateTrunc), 0600,
       0, 0},
      cpu, main_thread);
  if (opened.error != 0) {
    std::cerr << "openat: error=" << opened.error << " path="
              << path_template << "\n";
  }
  pass &= Check(opened.error == 0, "Guest openat creates a host-backed file");

  const uint64_t buffer = reinterpret_cast<uint64_t>(scratch);
  syscalls.SetPathMapping("com.dexvm.test", "/tmp");
  const uint64_t status_path = WriteString(memory, "/proc/self/status");
  GuestSyscallResult opened_status = syscalls.Dispatch(
      guest_syscall_numbers::kOpenAt,
      {kAtFdcwd, status_path, O_RDONLY, 0, 0, 0}, cpu, main_thread);
  GuestSyscallResult read_status;
  if (opened_status.error == 0) {
    read_status = syscalls.Dispatch(
        guest_syscall_numbers::kRead,
        {opened_status.value, buffer + 0x1700, 4095, 0, 0, 0}, cpu,
        main_thread);
  }
  std::string status_text;
  if (read_status.error == 0 && read_status.value > 0) {
    std::vector<char> status(static_cast<size_t>(read_status.value) + 1, '\0');
    memory.Read(buffer + 0x1700, status.data(), status.size() - 1);
    status_text.assign(status.data(), status.size() - 1);
  }
  if (opened_status.error == 0) {
    syscalls.Dispatch(guest_syscall_numbers::kClose,
                      {opened_status.value, 0, 0, 0, 0, 0}, cpu, main_thread);
  }
  pass &= Check(opened_status.error == 0 && read_status.error == 0 &&
                    status_text.find("Tgid:\t10001") != std::string::npos &&
                    status_text.find("PPid:\t10000") != std::string::npos &&
                    status_text.find("Uid:\t20001") != std::string::npos,
                "Guest /proc/self/status projects VM pid, ppid and uid");
  memory.Write(buffer, "abc", 3);
  GuestSyscallResult written = syscalls.Dispatch(
      guest_syscall_numbers::kWrite, {opened.value, buffer, 3, 0, 0, 0}, cpu,
      main_thread);
  GuestSyscallResult seek =
      syscalls.Dispatch(guest_syscall_numbers::kLseek,
                        {opened.value, 0, SEEK_SET, 0, 0, 0}, cpu, main_thread);
  GuestSyscallResult read = syscalls.Dispatch(
      guest_syscall_numbers::kRead, {opened.value, buffer + 0x100, 3, 0, 0, 0},
      cpu, main_thread);
  char observed[4] = {};
  memory.Read(buffer + 0x100, observed, 3);
  pass &= Check(written.value == 3 && seek.value == 0 && read.value == 3 &&
                    std::string(observed) == "abc",
                "Guest write/lseek/read share one file descriptor table");

  const uint64_t stat_output = buffer + 0x200;
  GuestSyscallResult fstat = syscalls.Dispatch(
      guest_syscall_numbers::kFstat, {opened.value, stat_output, 0, 0, 0, 0},
      cpu, main_thread);
  uint64_t guest_size = 0;
  memory.ReadU64(stat_output + 48, &guest_size);
  pass &= Check(fstat.error == 0 && guest_size == 3,
                "Guest fstat writes the target AArch64 stat layout");
  const uint64_t statx_output = buffer + 0x500;
  GuestSyscallResult statx = syscalls.Dispatch(
      guest_syscall_numbers::kStatx,
      {kAtFdcwd, path, 0, 0, statx_output, 0}, cpu, main_thread);
  uint64_t statx_size = 0;
  memory.ReadU64(statx_output + 40, &statx_size);
  pass &= Check(statx.error == 0 && statx_size == 3,
                "Guest statx writes the Android statx ABI layout");

  GuestSyscallResult file_mapping = syscalls.Dispatch(
      guest_syscall_numbers::kMmap,
      {0, 4096, PROT_READ, 0x02, opened.value, 0}, cpu, main_thread);
  char mapped_text[4] = {};
  if (file_mapping.error == 0) {
    memory.Read(file_mapping.value, mapped_text, 3);
    syscalls.Dispatch(guest_syscall_numbers::kMunmap,
                      {file_mapping.value, 4096, 0, 0, 0, 0}, cpu,
                      main_thread);
  }
  pass &= Check(file_mapping.error == 0 &&
                    std::string(mapped_text) == "abc",
                "Guest private file mmap copies file pages into Guest memory");

  GuestSyscallResult shared_mapping = syscalls.Dispatch(
      guest_syscall_numbers::kMmap,
      {0, 4096, PROT_READ | PROT_WRITE, 0x01, opened.value, 0}, cpu,
      main_thread);
  GuestSyscallResult synced;
  GuestSyscallResult unmapped_shared;
  if (shared_mapping.error == 0) {
    memory.WriteU8(shared_mapping.value, 'z');
    synced = syscalls.Dispatch(guest_syscall_numbers::kMsync,
                               {shared_mapping.value, 4096, MS_SYNC, 0, 0, 0},
                               cpu, main_thread);
    unmapped_shared = syscalls.Dispatch(
        guest_syscall_numbers::kMunmap,
        {shared_mapping.value, 4096, 0, 0, 0, 0}, cpu, main_thread);
  }
  syscalls.Dispatch(guest_syscall_numbers::kLseek,
                    {opened.value, 0, SEEK_SET, 0, 0, 0}, cpu, main_thread);
  syscalls.Dispatch(guest_syscall_numbers::kRead,
                    {opened.value, buffer + 0x360, 1, 0, 0, 0}, cpu,
                    main_thread);
  uint8_t shared_byte = 0;
  memory.ReadU8(buffer + 0x360, &shared_byte);
  pass &= Check(shared_mapping.error == 0 && synced.error == 0 &&
                    unmapped_shared.error == 0 && shared_byte == 'z',
                "Guest MAP_SHARED mmap/msync writes back through the FD");

  GuestSyscallResult mapped = syscalls.Dispatch(
      guest_syscall_numbers::kMmap,
      {0, 4096, PROT_READ | PROT_WRITE, 0x22, static_cast<uint64_t>(-1), 0},
      cpu, main_thread);
  const uint64_t mapped_page = mapped.value;
  pass &= Check(mapped.error == 0 && mapped_page != 0 &&
                    (mapped_page & (syscalls.guest_page_size() - 1)) == 0,
                "Guest 16 KB mmap returns Guest-page-aligned memory");
  memory.Write(mapped_page, &main_thread, sizeof(main_thread));
  GuestSyscallResult protected_read = syscalls.Dispatch(
      guest_syscall_numbers::kMprotect,
      {mapped_page, 4096, PROT_READ, 0, 0, 0}, cpu, main_thread);
  pass &= Check(protected_read.error == 0 &&
                    memory.IsReadable(mapped_page, 4096) &&
                    !memory.IsWritable(mapped_page, 4096),
                "Guest mprotect updates host and range metadata protection");
  GuestSyscallResult unmapped = syscalls.Dispatch(
      guest_syscall_numbers::kMunmap, {mapped_page, 4096, 0, 0, 0, 0}, cpu,
      main_thread);
  pass &= Check(unmapped.error == 0 && !memory.Contains(mapped_page),
                "Guest munmap removes the complete mapping");

  const uint64_t pipe_output = buffer + 0x300;
  GuestSyscallResult pipe = syscalls.Dispatch(
      guest_syscall_numbers::kPipe2, {pipe_output, 0, 0, 0, 0, 0}, cpu,
      main_thread);
  uint32_t read_fd = 0;
  uint32_t write_fd = 0;
  memory.ReadU32(pipe_output, &read_fd);
  memory.ReadU32(pipe_output + 4, &write_fd);
  GuestSyscallResult pipe_write = syscalls.Dispatch(
      guest_syscall_numbers::kWrite, {write_fd, buffer, 2, 0, 0, 0}, cpu,
      main_thread);
  GuestSyscallResult pipe_read = syscalls.Dispatch(
      guest_syscall_numbers::kRead, {read_fd, buffer + 0x340, 2, 0, 0, 0}, cpu,
      main_thread);
  pass &= Check(pipe.error == 0 && pipe_write.value == 2 &&
                    pipe_read.value == 2,
                "Guest pipe2 descriptors route through the same FD table");

  const uint64_t directory_path = WriteString(memory, "/tmp");
  GuestSyscallResult directory = syscalls.Dispatch(
      guest_syscall_numbers::kOpenAt,
      {kAtFdcwd, directory_path, O_RDONLY | O_DIRECTORY, 0, 0, 0},
      cpu, main_thread);
  GuestSyscallResult entries = syscalls.Dispatch(
      guest_syscall_numbers::kGetdents64,
      {directory.value, buffer + 0x800, 4096, 0, 0, 0}, cpu, main_thread);
  pass &= Check(directory.error == 0 && entries.error == 0 &&
                    entries.value >= 19,
                "Guest getdents64 returns Linux dirent64 records");
  syscalls.Dispatch(guest_syscall_numbers::kClose,
                    {directory.value, 0, 0, 0, 0, 0}, cpu, main_thread);

  GuestSyscallResult server = syscalls.Dispatch(
      guest_syscall_numbers::kSocket,
      {AF_INET, SOCK_STREAM, 0, 0, 0, 0}, cpu, main_thread);
  GuestSyscallResult client = syscalls.Dispatch(
      guest_syscall_numbers::kSocket,
      {AF_INET, SOCK_STREAM, 0, 0, 0, 0}, cpu, main_thread);
  const uint64_t address_output = buffer + 0x1000;
  const uint64_t address_length = buffer + 0x1080;
  sockaddr_in address{};
  address.sin_family = AF_INET;
  address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  memory.Write(address_output, &address, sizeof(address));
  memory.WriteU32(address_length, sizeof(address));
  GuestSyscallResult bound = syscalls.Dispatch(
      guest_syscall_numbers::kBind,
      {server.value, address_output, sizeof(address), 0, 0, 0}, cpu,
      main_thread);
  GuestSyscallResult listening = syscalls.Dispatch(
      guest_syscall_numbers::kListen,
      {server.value, 1, 0, 0, 0, 0}, cpu, main_thread);
  GuestSyscallResult socket_name = syscalls.Dispatch(
      guest_syscall_numbers::kGetsockname,
      {server.value, address_output, address_length, 0, 0, 0}, cpu,
      main_thread);
  GuestSyscallResult connected = syscalls.Dispatch(
      guest_syscall_numbers::kConnect,
      {client.value, address_output, sizeof(address), 0, 0, 0}, cpu,
      main_thread);
  GuestSyscallResult accepted = syscalls.Dispatch(
      guest_syscall_numbers::kAccept,
      {server.value, 0, 0, 0, 0, 0}, cpu, main_thread);
  pass &= Check(server.error == 0 && client.error == 0 &&
                    bound.error == 0 && listening.error == 0 &&
                    socket_name.error == 0 && connected.error == 0 &&
                    accepted.error == 0,
                "Guest IPv4 loopback bind/listen/connect/accept works");
  syscalls.Dispatch(guest_syscall_numbers::kClose,
                    {accepted.value, 0, 0, 0, 0, 0}, cpu, main_thread);
  syscalls.Dispatch(guest_syscall_numbers::kClose,
                    {client.value, 0, 0, 0, 0, 0}, cpu, main_thread);
  syscalls.Dispatch(guest_syscall_numbers::kClose,
                    {server.value, 0, 0, 0, 0, 0}, cpu, main_thread);

  GuestSyscallResult clock = syscalls.Dispatch(
      guest_syscall_numbers::kClockGettime, {0, buffer + 0x380, 0, 0, 0, 0},
      cpu, main_thread);
  GuestSyscallResult random = syscalls.Dispatch(
      guest_syscall_numbers::kGetrandom, {buffer + 0x3A0, 16, 0, 0, 0, 0},
      cpu, main_thread);
  pass &= Check(clock.error == 0 && random.error == 0 && random.value == 16,
                "Guest clock_gettime and getrandom use AArch64 syscall ABI");

  syscalls.Dispatch(guest_syscall_numbers::kClose, {opened.value, 0, 0, 0, 0, 0},
                    cpu, main_thread);
  syscalls.Dispatch(guest_syscall_numbers::kClose, {read_fd, 0, 0, 0, 0, 0},
                    cpu, main_thread);
  syscalls.Dispatch(guest_syscall_numbers::kClose, {write_fd, 0, 0, 0, 0, 0},
                    cpu, main_thread);
  ::unlink(path_template);
  return pass ? 0 : 1;
}
