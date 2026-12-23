#include <sys/mman.h>
#include <sys/stat.h>
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <string>

#include "nativevm/syscall_runtime.h"
#include "nativevm/vm_signal.h"

namespace {

bool Check(bool condition, const std::string& message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << "\n";
    return false;
  }
  std::cout << "PASS: " << message << "\n";
  return true;
}

uint64_t WriteString(nestvm::nativevm::GuestAddressSpace& memory,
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
  using namespace nestvm::nativevm;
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
  GuestSignalDispatcher signals(memory, threads);
  GuestSyscallDispatcher syscalls(memory, threads, 16384);
  syscalls.SetSignalDispatcher(&signals);
  syscalls.SetProcessIdentity(10001, 10000, 20001, 10002, 10003);
  bool pass = true;

  GuestSyscallResult guest_pid = syscalls.Dispatch(
      syscall_numbers::kGetpid, {0, 0, 0, 0, 0, 0}, cpu, main_thread);
  GuestSyscallResult guest_ppid = syscalls.Dispatch(
      syscall_numbers::kGetppid, {0, 0, 0, 0, 0, 0}, cpu, main_thread);
  GuestSyscallResult guest_uid = syscalls.Dispatch(
      syscall_numbers::kGetuid, {0, 0, 0, 0, 0, 0}, cpu, main_thread);
  GuestSyscallResult guest_euid = syscalls.Dispatch(
      syscall_numbers::kGeteuid, {0, 0, 0, 0, 0, 0}, cpu, main_thread);
  GuestSyscallResult guest_gid = syscalls.Dispatch(
      syscall_numbers::kGetgid, {0, 0, 0, 0, 0, 0}, cpu, main_thread);
  GuestSyscallResult guest_egid = syscalls.Dispatch(
      syscall_numbers::kGetegid, {0, 0, 0, 0, 0, 0}, cpu, main_thread);
  const uint64_t identity_buffer = reinterpret_cast<uint64_t>(scratch);
  GuestSyscallResult guest_resuid = syscalls.Dispatch(
      syscall_numbers::kGetresuid,
      {identity_buffer, identity_buffer + 4, identity_buffer + 8, 0, 0, 0},
      cpu, main_thread);
  GuestSyscallResult guest_resgid = syscalls.Dispatch(
      syscall_numbers::kGetresgid,
      {identity_buffer + 16, identity_buffer + 20, identity_buffer + 24, 0, 0,
       0},
      cpu, main_thread);
  GuestSyscallResult guest_groups = syscalls.Dispatch(
      syscall_numbers::kGetgroups, {0, 0, 0, 0, 0, 0}, cpu, main_thread);
  GuestSyscallResult set_same_uid = syscalls.Dispatch(
      syscall_numbers::kSetuid, {20001, 0, 0, 0, 0, 0}, cpu, main_thread);
  GuestSyscallResult set_root_uid = syscalls.Dispatch(
      syscall_numbers::kSetuid, {0, 0, 0, 0, 0, 0}, cpu, main_thread);
  GuestSyscallResult set_same_gid = syscalls.Dispatch(
      syscall_numbers::kSetgid, {20001, 0, 0, 0, 0, 0}, cpu, main_thread);
  GuestSyscallResult set_other_gid = syscalls.Dispatch(
      syscall_numbers::kSetgid, {20002, 0, 0, 0, 0, 0}, cpu, main_thread);
  GuestSyscallResult set_groups = syscalls.Dispatch(
      syscall_numbers::kSetgroups, {0, 0, 0, 0, 0, 0}, cpu, main_thread);
  GuestSyscallResult set_resuid_noop = syscalls.Dispatch(
      syscall_numbers::kSetresuid,
      {static_cast<uint64_t>(-1), 20001, static_cast<uint64_t>(-1), 0, 0, 0},
      cpu, main_thread);
  GuestSyscallResult set_resgid_other = syscalls.Dispatch(
      syscall_numbers::kSetresgid, {20002, 0, 0, 0, 0, 0}, cpu, main_thread);
  uint32_t resolved_uid = 0;
  uint32_t resolved_gid = 0;
  memory.ReadU32(identity_buffer + 8, &resolved_uid);
  memory.ReadU32(identity_buffer + 24, &resolved_gid);
  pass &= Check(guest_pid.error == 0 && guest_pid.value == 10001 &&
                    guest_ppid.error == 0 && guest_ppid.value == 10000 &&
                    guest_uid.error == 0 && guest_uid.value == 20001 &&
                    guest_euid.error == 0 && guest_euid.value == 20001 &&
                    guest_gid.error == 0 && guest_gid.value == 20001 &&
                    guest_egid.error == 0 && guest_egid.value == 20001 &&
                    guest_resuid.error == 0 &&
                    guest_resgid.error == 0 &&
                    resolved_uid == 20001 && resolved_gid == 20001 &&
                    guest_groups.error == 0 && guest_groups.value == 0 &&
                    set_same_uid.error == 0 && set_root_uid.error == EPERM &&
                    set_same_gid.error == 0 &&
                    set_other_gid.error == EPERM &&
                    set_groups.error == EPERM &&
                    set_resuid_noop.error == 0 &&
                    set_resgid_other.error == EPERM,
                "Guest getpid/getppid/getuid return VM process identity");

  char data_root_template[] = "/tmp/nestvm-syscall-root-XXXXXX";
  char outside_root_template[] = "/tmp/nestvm-syscall-outside-XXXXXX";
  char* data_root_path = ::mkdtemp(data_root_template);
  char* outside_root_path = ::mkdtemp(outside_root_template);
  if (data_root_path == nullptr || outside_root_path == nullptr) return 1;
  const std::string data_root = data_root_path;
  const std::string outside_root = outside_root_path;
  pass &= Check(::mkdir((data_root + "/external").c_str(), 0700) == 0,
                "VFS test creates a Guest external root");
  const int outside_file =
      ::open((outside_root + "/secret.txt").c_str(),
             O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
  if (outside_file >= 0) ::close(outside_file);
  syscalls.SetPathMapping("com.nestvm.test", data_root);
  char path_template[] = "/tmp/nestvm-syscall-XXXXXX";
  const int seed_fd = ::mkstemp(path_template);
  if (seed_fd < 0) return 1;
  ::close(seed_fd);
  const uint64_t path = WriteString(memory, path_template);
  constexpr uint64_t kAtFdcwd = static_cast<uint64_t>(-100);
  constexpr int kOpenReadWriteCreateTrunc = 2 | 0100 | 01000;
  GuestSyscallResult opened = syscalls.Dispatch(
      syscall_numbers::kOpenAt,
      {kAtFdcwd, path, static_cast<uint64_t>(kOpenReadWriteCreateTrunc), 0600,
       0, 0},
      cpu, main_thread);
  if (opened.error != 0) {
    std::cerr << "openat: error=" << opened.error << " path="
              << path_template << "\n";
  }
  pass &= Check(opened.error == 0, "Guest openat creates a host-backed file");

  GuestSyscallResult previous_umask = syscalls.Dispatch(
      syscall_numbers::kUmask, {0027, 0, 0, 0, 0, 0}, cpu, main_thread);
  const uint64_t umask_file_path =
      WriteString(memory, "/data/data/com.nestvm.test/umask-file.txt");
  GuestSyscallResult umask_file = syscalls.Dispatch(
      syscall_numbers::kOpenAt,
      {kAtFdcwd, umask_file_path, 2 | 0100 | 01000, 0666, 0, 0}, cpu,
      main_thread);
  if (umask_file.error == 0) {
    syscalls.Dispatch(syscall_numbers::kClose,
                      {umask_file.value, 0, 0, 0, 0, 0}, cpu, main_thread);
  }
  const uint64_t umask_directory_path =
      WriteString(memory, "/data/data/com.nestvm.test/umask-directory");
  GuestSyscallResult umask_directory = syscalls.Dispatch(
      syscall_numbers::kMkdirAt,
      {kAtFdcwd, umask_directory_path, 0777, 0, 0, 0}, cpu, main_thread);
  struct stat umask_file_stat {};
  struct stat umask_directory_stat {};
  const bool umask_modes =
      ::stat((data_root + "/umask-file.txt").c_str(), &umask_file_stat) == 0 &&
      ::stat((data_root + "/umask-directory").c_str(),
             &umask_directory_stat) == 0;
  GuestSyscallResult restore_umask = syscalls.Dispatch(
      syscall_numbers::kUmask, {0022, 0, 0, 0, 0, 0}, cpu, main_thread);
  pass &= Check(previous_umask.value == 0022 && umask_file.error == 0 &&
                    umask_directory.error == 0 && umask_modes &&
                    (umask_file_stat.st_mode & 0777) == 0640 &&
                    (umask_directory_stat.st_mode & 0777) == 0750 &&
                    restore_umask.value == 0027,
                "Guest umask constrains open and mkdir creation modes");

  const uint64_t policy_buffer = reinterpret_cast<uint64_t>(scratch);
  constexpr int kGuestReadWrite = 2;
  constexpr int kGuestOCreate = 0100;
  constexpr int kGuestOTruncate = 01000;
  const auto open_guest = [&](const std::string& guest_path, uint64_t dirfd,
                              int flags) {
    const uint64_t address = WriteString(memory, guest_path);
    return syscalls.Dispatch(
        syscall_numbers::kOpenAt,
        {dirfd, address, static_cast<uint64_t>(flags), 0600, 0, 0}, cpu,
        main_thread);
  };
  const auto read_virtual_file = [&](const std::string& guest_path,
                                     uint64_t output,
                                     uint64_t capacity) {
    GuestSyscallResult opened_file =
        open_guest(guest_path, kAtFdcwd, O_RDONLY);
    std::string text;
    GuestSyscallResult read_file;
    if (opened_file.error == 0) {
      read_file = syscalls.Dispatch(
          syscall_numbers::kRead,
          {opened_file.value, output, capacity, 0, 0, 0}, cpu, main_thread);
      if (read_file.error == 0 && read_file.value > 0) {
        std::vector<char> bytes(static_cast<size_t>(read_file.value) + 1, '\0');
        memory.Read(output, bytes.data(), static_cast<size_t>(read_file.value));
        text.assign(bytes.data(), static_cast<size_t>(read_file.value));
      }
      syscalls.Dispatch(syscall_numbers::kClose,
                        {opened_file.value, 0, 0, 0, 0, 0}, cpu,
                        main_thread);
    }
    return std::pair<GuestSyscallResult, std::string>{read_file, text};
  };
  const auto maps = read_virtual_file("/proc/self/maps", policy_buffer,
                                      0x3c00);
  const auto smaps = read_virtual_file("/proc/self/smaps", policy_buffer,
                                       0x3c00);
  const auto mountinfo =
      read_virtual_file("/proc/self/mountinfo", policy_buffer, 0x3c00);
  pass &= Check(maps.first.error == 0 &&
                    maps.second.find("rw-p") != std::string::npos &&
                    maps.second.find("syscall-scratch") != std::string::npos &&
                    maps.second.find(data_root) == std::string::npos,
                "Guest /proc/self/maps projects Guest ranges only");
  pass &= Check(smaps.first.error == 0 &&
                    smaps.second.find("Size:") != std::string::npos,
                "Guest /proc/self/smaps includes per-range size fields");
  pass &= Check(mountinfo.first.error == 0 &&
                    mountinfo.second.find(
                        "/data/user/0/com.nestvm.test") != std::string::npos &&
                    mountinfo.second.find(
                        "/storage/emulated/0/Android/data/com.nestvm.test") !=
                        std::string::npos &&
                    mountinfo.second.find(data_root) == std::string::npos,
                "Guest /proc/self/mountinfo exposes virtual mounts only");
  GuestSyscallResult maps_stat = syscalls.Dispatch(
      syscall_numbers::kNewfstatat,
      {kAtFdcwd, WriteString(memory, "/proc/self/maps"),
       policy_buffer + 0x300, 0, 0, 0},
      cpu, main_thread);
  uint16_t maps_mode = 0;
  uint64_t maps_size = 0;
  memory.ReadU16(policy_buffer + 0x300 + 16, &maps_mode);
  memory.ReadU64(policy_buffer + 0x300 + 48, &maps_size);
  pass &= Check(maps_stat.error == 0 && (maps_mode & S_IFMT) == S_IFREG &&
                    maps_size > 0,
                "Guest stat projects maps as a readable regular file");
  const auto list_virtual_directory = [&](const std::string& guest_path,
                                          uint64_t output,
                                          uint64_t capacity) {
    GuestSyscallResult directory = syscalls.Dispatch(
        syscall_numbers::kOpenAt,
        {kAtFdcwd, WriteString(memory, guest_path), 040000, 0, 0, 0}, cpu,
        main_thread);
    std::vector<std::string> names;
    GuestSyscallResult entries;
    if (directory.error == 0) {
      entries = syscalls.Dispatch(
          syscall_numbers::kGetdents64,
          {directory.value, output, capacity, 0, 0, 0}, cpu, main_thread);
      if (entries.error == 0) {
        size_t offset = 0;
        while (offset + 19 <= entries.value) {
          uint16_t record_length = 0;
          memory.ReadU16(output + offset + 16, &record_length);
          if (record_length < 19 || offset + record_length > entries.value) {
            break;
          }
          std::vector<char> name(256, '\0');
          memory.Read(output + offset + 19, name.data(), 255);
          names.emplace_back(name.data());
          offset += record_length;
        }
      }
      syscalls.Dispatch(syscall_numbers::kClose,
                        {directory.value, 0, 0, 0, 0, 0}, cpu,
                        main_thread);
    }
    return std::pair<GuestSyscallResult, std::vector<std::string>>{
        entries, std::move(names)};
  };
  const auto tasks =
      list_virtual_directory("/proc/self/task", policy_buffer + 0x800,
                             0x1000);
  const std::string task_path =
      "/proc/self/task/" + std::to_string(main_thread->tid());
  const auto task_files =
      list_virtual_directory(task_path, policy_buffer + 0x1800, 0x1000);
  const auto contains_name = [](const std::vector<std::string>& names,
                                const std::string& expected) {
    return std::find(names.begin(), names.end(), expected) != names.end();
  };
  pass &= Check(tasks.first.error == 0 &&
                    contains_name(tasks.second,
                                  std::to_string(main_thread->tid())) &&
                    task_files.first.error == 0 &&
                    contains_name(task_files.second, "comm") &&
                    contains_name(task_files.second, "stat") &&
                    contains_name(task_files.second, "status"),
                "Guest /proc/self/task enumerates Guest thread IDs and files");
  const auto proc_statm =
      read_virtual_file("/proc/self/statm", policy_buffer, 0x3c00);
  const auto proc_limits =
      read_virtual_file("/proc/self/limits", policy_buffer, 0x3c00);
  const auto proc_mounts =
      read_virtual_file("/proc/self/mounts", policy_buffer, 0x3c00);
  pass &= Check(proc_statm.first.error == 0 &&
                    proc_statm.second.find(' ') != std::string::npos &&
                    proc_limits.first.error == 0 &&
                    proc_limits.second.find("Max open files") !=
                        std::string::npos &&
                    proc_mounts.first.error == 0 &&
                    proc_mounts.second.find(
                        "/data/user/0/com.nestvm.test") != std::string::npos &&
                    proc_mounts.second.find(data_root) == std::string::npos,
                "Guest procfs projects statm, limits and mounts");
  const auto selinux =
      read_virtual_file("/proc/self/attr/current", policy_buffer, 0x3c00);
  const auto cgroup =
      read_virtual_file("/proc/self/cgroup", policy_buffer, 0x3c00);
  const auto loginuid =
      read_virtual_file("/proc/self/loginuid", policy_buffer, 0x3c00);
  const auto oom_adjust =
      read_virtual_file("/proc/self/oom_score_adj", policy_buffer, 0x3c00);
  pass &= Check(selinux.first.error == 0 &&
                    selinux.second.find("u:r:untrusted_app:s0:c17,c295") == 0 &&
                    selinux.second.find("u:r:shell") == std::string::npos &&
                    cgroup.first.error == 0 && cgroup.second == "0::/\n" &&
                    loginuid.first.error == 0 &&
                    loginuid.second == "4294967295\n" &&
                    oom_adjust.first.error == 0 &&
                    oom_adjust.second == "0\n",
                "Guest procfs identity files project SELinux/cgroup state");

  const uint64_t system_escape =
      WriteString(memory, "/system/nestvm-policy-write");
  GuestSyscallResult read_only_mkdir = syscalls.Dispatch(
      syscall_numbers::kMkdirAt,
      {kAtFdcwd, system_escape, 0700, 0, 0, 0}, cpu, main_thread);
  GuestSyscallResult unknown_open =
      open_guest("/etc/nestvm-policy", kAtFdcwd, O_RDONLY);
  const uint64_t traversal_path = WriteString(
      memory, "/data/data/com.nestvm.test/../../nestvm-policy");
  GuestSyscallResult traversal_open = syscalls.Dispatch(
      syscall_numbers::kOpenAt,
      {kAtFdcwd, traversal_path, O_RDONLY, 0, 0, 0}, cpu, main_thread);
  pass &= Check(read_only_mkdir.error == EROFS &&
                    unknown_open.error == EACCES &&
                    traversal_open.error == EACCES,
                "Guest VFS rejects host paths, read-only roots and traversal");

  const std::string escape_link = data_root + "/escape";
  if (::symlink(outside_root.c_str(), escape_link.c_str()) != 0) return 1;
  GuestSyscallResult symlink_escape =
      open_guest("/data/data/com.nestvm.test/escape/secret.txt", kAtFdcwd,
                 O_RDONLY);
  pass &= Check(symlink_escape.error == EACCES,
                "Guest VFS rejects symlink escapes from the data root");

  const std::string guest_directory = data_root + "/directory";
  if (::mkdir(guest_directory.c_str(), 0700) != 0) return 1;
  constexpr int kGuestODirectory = 040000;
  constexpr int kGuestONofollow = 0400000;
  GuestSyscallResult directory_fd =
      open_guest("/data/data/com.nestvm.test/directory", kAtFdcwd,
                 kGuestODirectory);
  if (directory_fd.error == 0) {
    const uint64_t child_path = WriteString(memory, "child.txt");
    GuestSyscallResult relative_child = syscalls.Dispatch(
        syscall_numbers::kOpenAt,
        {directory_fd.value, child_path,
         static_cast<uint64_t>(kGuestReadWrite | kGuestOCreate |
                               kGuestOTruncate),
         0600, 0, 0},
        cpu, main_thread);
    if (relative_child.error == 0) {
      syscalls.Dispatch(syscall_numbers::kClose,
                        {relative_child.value, 0, 0, 0, 0, 0}, cpu,
                        main_thread);
    }
    const uint64_t nested_path = WriteString(memory, "nested");
    GuestSyscallResult relative_mkdir = syscalls.Dispatch(
        syscall_numbers::kMkdirAt,
        {directory_fd.value, nested_path, 0700, 0, 0, 0}, cpu,
        main_thread);
    const std::string link_name = "outside-link";
    if (::symlink((outside_root + "/secret.txt").c_str(),
                  (guest_directory + "/" + link_name).c_str()) != 0) {
      return 1;
    }
    const uint64_t link_path = WriteString(memory, link_name);
    GuestSyscallResult nofollow_open = syscalls.Dispatch(
        syscall_numbers::kOpenAt,
        {directory_fd.value, link_path,
         static_cast<uint64_t>(kGuestONofollow), 0, 0, 0}, cpu,
        main_thread);
    GuestSyscallResult followed_link = syscalls.Dispatch(
        syscall_numbers::kOpenAt,
        {directory_fd.value, link_path, static_cast<uint64_t>(O_RDONLY), 0, 0,
         0},
        cpu, main_thread);
    GuestSyscallResult read_link = syscalls.Dispatch(
        syscall_numbers::kReadlinkAt,
        {directory_fd.value, link_path, policy_buffer + 0x3a00, 512, 0, 0}, cpu,
        main_thread);
    char read_link_text[513] = {};
    if (read_link.error == 0) {
      memory.Read(policy_buffer + 0x3a00, read_link_text,
                  static_cast<size_t>(read_link.value));
    }
    pass &= Check(relative_child.error == 0 &&
                      ::access((guest_directory + "/child.txt").c_str(),
                               F_OK) == 0 &&
                      relative_mkdir.error == 0 &&
                      ::access((guest_directory + "/nested").c_str(), F_OK) ==
                          0,
                  "Guest dirfd-relative open/mkdir stays in the data root");
    pass &= Check(nofollow_open.error == ELOOP &&
                      followed_link.error == EACCES &&
                      std::string(read_link_text) ==
                          outside_root + "/secret.txt",
                  "Guest dirfd nofollow, symlink escape and readlink agree");
    const uint64_t renamed_path = WriteString(memory, "renamed.txt");
    GuestSyscallResult rename_relative = syscalls.Dispatch(
        syscall_numbers::kRenameAt,
        {directory_fd.value, child_path, directory_fd.value, renamed_path, 0,
         0},
        cpu, main_thread);
    const uint64_t renameat2_path = WriteString(memory, "renameat2.txt");
    GuestSyscallResult unsupported_renameat2 = syscalls.Dispatch(
        syscall_numbers::kRenameAt2,
        {directory_fd.value, renamed_path, directory_fd.value, renameat2_path,
         4, 0},
        cpu, main_thread);
    const uint64_t escape_destination =
        WriteString(memory, "../../escape-rename.txt");
    GuestSyscallResult escaping_rename = syscalls.Dispatch(
        syscall_numbers::kRenameAt,
        {directory_fd.value, renamed_path, directory_fd.value,
         escape_destination, 0, 0},
        cpu, main_thread);
    pass &= Check(rename_relative.error == 0 &&
                      ::access((guest_directory + "/renamed.txt").c_str(),
                               F_OK) == 0 &&
                      unsupported_renameat2.error == ENOTSUP &&
                      escaping_rename.error == EACCES &&
                      ::access((data_root + "/escape-rename.txt").c_str(),
                               F_OK) != 0,
                  "Guest renameat uses dirfd policy and rejects escapes");

    const auto create_file = [&](const std::string& name,
                                 const std::string& contents) {
      const int fd = ::open((guest_directory + "/" + name).c_str(),
                            O_WRONLY | O_CREAT | O_TRUNC, 0600);
      if (fd < 0) return false;
      const bool ok =
          ::write(fd, contents.data(), contents.size()) ==
          static_cast<ssize_t>(contents.size());
      ::close(fd);
      return ok;
    };
    const bool noreplace_files =
        create_file("noreplace-source.txt", "source") &&
        create_file("noreplace-target.txt", "target");
    const uint64_t noreplace_source =
        WriteString(memory, "noreplace-source.txt");
    const uint64_t noreplace_target =
        WriteString(memory, "noreplace-target.txt");
    GuestSyscallResult noreplace_existing = syscalls.Dispatch(
        syscall_numbers::kRenameAt2,
        {directory_fd.value, noreplace_source, directory_fd.value,
         noreplace_target, 1, 0},
        cpu, main_thread);
    const uint64_t noreplace_new =
        WriteString(memory, "noreplace-new.txt");
    GuestSyscallResult noreplace_success = syscalls.Dispatch(
        syscall_numbers::kRenameAt2,
        {directory_fd.value, noreplace_source, directory_fd.value,
         noreplace_new, 1, 0},
        cpu, main_thread);
    const bool exchange_files =
        create_file("exchange-a.txt", "A") &&
        create_file("exchange-b.txt", "B");
    const uint64_t exchange_a = WriteString(memory, "exchange-a.txt");
    const uint64_t exchange_b = WriteString(memory, "exchange-b.txt");
    GuestSyscallResult exchange = syscalls.Dispatch(
        syscall_numbers::kRenameAt2,
        {directory_fd.value, exchange_a, directory_fd.value, exchange_b, 2,
         0},
        cpu, main_thread);
    auto read_host_file = [&](const std::string& name) {
      std::ifstream input(guest_directory + "/" + name, std::ios::binary);
      return std::string(std::istreambuf_iterator<char>(input),
                         std::istreambuf_iterator<char>());
    };
    pass &= Check(noreplace_files && noreplace_existing.error == EEXIST &&
                      noreplace_success.error == 0 &&
                      ::access((guest_directory + "/noreplace-target.txt")
                                   .c_str(),
                               F_OK) == 0 &&
                      exchange_files && exchange.error == 0 &&
                      read_host_file("exchange-a.txt") == "B" &&
                      read_host_file("exchange-b.txt") == "A",
                  "Guest renameat2 supports NOREPLACE and EXCHANGE");
    const uint64_t hard_link_path = WriteString(memory, "hard-link.txt");
    GuestSyscallResult hard_link = syscalls.Dispatch(
        syscall_numbers::kLinkAt,
        {directory_fd.value, renamed_path, directory_fd.value, hard_link_path,
         0, 0},
        cpu, main_thread);
    GuestSyscallResult invalid_link_flags = syscalls.Dispatch(
        syscall_numbers::kLinkAt,
        {directory_fd.value, renamed_path, directory_fd.value,
         WriteString(memory, "invalid-link.txt"), 1, 0},
        cpu, main_thread);
    const uint64_t symlink_target = WriteString(memory, "renamed.txt");
    const uint64_t relative_symlink_path =
        WriteString(memory, "relative-symlink.txt");
    GuestSyscallResult relative_symlink = syscalls.Dispatch(
        syscall_numbers::kSymlinkAt,
        {symlink_target, directory_fd.value, relative_symlink_path, 0, 0, 0},
        cpu, main_thread);
    GuestSyscallResult chmod_at = syscalls.Dispatch(
        syscall_numbers::kFchmodAt,
        {directory_fd.value, renamed_path, 0640, 0, 0, 0}, cpu, main_thread);
    GuestSyscallResult chmod_at2 = syscalls.Dispatch(
        syscall_numbers::kFchmodAt2,
        {directory_fd.value, exchange_a, 0600, 0, 0, 0}, cpu,
        main_thread);
    GuestSyscallResult chown_at = syscalls.Dispatch(
        syscall_numbers::kFchownAt,
        {directory_fd.value, renamed_path, 20001, 20001, 0, 0}, cpu,
        main_thread);
    GuestSyscallResult chown_at_root = syscalls.Dispatch(
        syscall_numbers::kFchownAt,
        {directory_fd.value, renamed_path, 0, 0, 0, 0}, cpu, main_thread);
    GuestSyscallResult chown_at_nofollow = syscalls.Dispatch(
        syscall_numbers::kFchownAt,
        {directory_fd.value, relative_symlink_path, 20001, 20001, 0x100, 0},
        cpu, main_thread);
    struct stat chmod_at_stat {};
    struct stat chmod_at2_stat {};
    pass &= Check(hard_link.error == 0 && invalid_link_flags.error == EINVAL &&
                      relative_symlink.error == 0 &&
                      ::access((guest_directory + "/hard-link.txt").c_str(),
                               F_OK) == 0 &&
                      ::access(
                          (guest_directory + "/relative-symlink.txt").c_str(),
                          F_OK) == 0 &&
                      chmod_at.error == 0 && chmod_at2.error == 0 &&
                      ::stat((guest_directory + "/renamed.txt").c_str(),
                             &chmod_at_stat) == 0 &&
                      ::stat((guest_directory + "/exchange-a.txt").c_str(),
                             &chmod_at2_stat) == 0 &&
                      (chmod_at_stat.st_mode & 0777) == 0640 &&
                      (chmod_at2_stat.st_mode & 0777) == 0600 &&
                      chown_at.error == 0 &&
                      chown_at_root.error == EPERM &&
                      chown_at_nofollow.error == 0,
                  "Guest linkat/symlinkat and fchmodat/fchownat stay confined");
    const uint64_t regular_node_path = WriteString(memory, "node-regular");
    const uint64_t fifo_node_path = WriteString(memory, "node-fifo");
    GuestSyscallResult regular_node = syscalls.Dispatch(
        syscall_numbers::kMknodAt,
        {directory_fd.value, regular_node_path,
         static_cast<uint64_t>(S_IFREG | 0640), 0, 0, 0},
        cpu, main_thread);
    GuestSyscallResult fifo_node = syscalls.Dispatch(
        syscall_numbers::kMknodAt,
        {directory_fd.value, fifo_node_path,
         static_cast<uint64_t>(S_IFIFO | 0600), 0, 0, 0},
        cpu, main_thread);
    GuestSyscallResult device_node = syscalls.Dispatch(
        syscall_numbers::kMknodAt,
        {directory_fd.value, WriteString(memory, "node-device"),
         static_cast<uint64_t>(S_IFCHR | 0600), 1, 0, 0},
        cpu, main_thread);
    const uint64_t open_how = policy_buffer + 0x2000;
    memory.WriteU64(open_how, O_RDONLY);
    memory.WriteU64(open_how + 8, 0);
    memory.WriteU64(open_how + 16, 0x18);
    GuestSyscallResult openat2 = syscalls.Dispatch(
        syscall_numbers::kOpenAt2,
        {directory_fd.value, renamed_path, open_how, 24, 0, 0}, cpu,
        main_thread);
    if (openat2.error == 0) {
      syscalls.Dispatch(syscall_numbers::kClose,
                        {openat2.value, 0, 0, 0, 0, 0}, cpu, main_thread);
    }
    memory.WriteU64(open_how + 16, 0x40);
    GuestSyscallResult openat2_unsupported_resolve = syscalls.Dispatch(
        syscall_numbers::kOpenAt2,
        {directory_fd.value, renamed_path, open_how, 24, 0, 0}, cpu,
        main_thread);
    GuestSyscallResult openat2_short_how = syscalls.Dispatch(
        syscall_numbers::kOpenAt2,
        {directory_fd.value, renamed_path, open_how, 8, 0, 0}, cpu,
        main_thread);
    struct stat regular_node_stat {};
    struct stat fifo_node_stat {};
    if (regular_node.error != 0 || fifo_node.error != 0 ||
        device_node.error != EPERM ||
        ::stat((guest_directory + "/node-regular").c_str(),
               &regular_node_stat) != 0 ||
        ::stat((guest_directory + "/node-fifo").c_str(),
               &fifo_node_stat) != 0 ||
        openat2.error != 0 ||
        openat2_unsupported_resolve.error != ENOTSUP ||
        openat2_short_how.error != EINVAL) {
      std::cerr << "mknodat/openat2 regular=" << regular_node.error
                << " fifo=" << fifo_node.error
                << " device=" << device_node.error
                << " regular_mode=0" << std::oct
                << (regular_node_stat.st_mode & 07777)
                << " fifo_mode=0" << (fifo_node_stat.st_mode & 07777)
                << " openat2=" << std::dec << openat2.error
                << " resolve=" << openat2_unsupported_resolve.error
                << " short=" << openat2_short_how.error << "\n";
    }
    pass &= Check(regular_node.error == 0 && fifo_node.error == 0 &&
                      device_node.error == EPERM &&
                      ::stat((guest_directory + "/node-regular").c_str(),
                             &regular_node_stat) == 0 &&
                      ::stat((guest_directory + "/node-fifo").c_str(),
                             &fifo_node_stat) == 0 &&
                      S_ISREG(regular_node_stat.st_mode) &&
                      S_ISFIFO(fifo_node_stat.st_mode) &&
                      (regular_node_stat.st_mode & 0777) == 0640 &&
                      (fifo_node_stat.st_mode & 0777) == 0600 &&
                      openat2.error == 0 &&
                      openat2_unsupported_resolve.error == ENOTSUP &&
                      openat2_short_how.error == EINVAL,
                  "Guest mknodat and openat2 use safe VFS subsets");
    syscalls.Dispatch(syscall_numbers::kClose,
                      {directory_fd.value, 0, 0, 0, 0, 0}, cpu, main_thread);
  } else {
    pass &= Check(false, "Guest dirfd-relative VFS uses root-confined path policy");
  }

  const uint64_t relative_path = WriteString(memory, "at-fdcwd.txt");
  GuestSyscallResult relative_cwd = syscalls.Dispatch(
      syscall_numbers::kOpenAt,
      {kAtFdcwd, relative_path,
       static_cast<uint64_t>(kGuestReadWrite | kGuestOCreate |
                             kGuestOTruncate),
       0600, 0, 0},
      cpu, main_thread);
  if (relative_cwd.error == 0) {
    syscalls.Dispatch(syscall_numbers::kClose,
                      {relative_cwd.value, 0, 0, 0, 0, 0}, cpu, main_thread);
  }
  GuestSyscallResult cwd = syscalls.Dispatch(
      syscall_numbers::kGetcwd, {policy_buffer + 0x3b00, 64, 0, 0, 0, 0}, cpu,
      main_thread);
  char cwd_text[65] = {};
  if (cwd.error == 0) memory.Read(policy_buffer + 0x3b00, cwd_text, 64);
  pass &= Check(relative_cwd.error == 0 &&
                    ::access((data_root + "/cache/tmp/at-fdcwd.txt").c_str(),
                             F_OK) == 0,
                "Guest AT_FDCWD resolves inside the virtual data root");
  pass &= Check(std::string(cwd_text) == "/tmp",
                "Guest getcwd returns the virtual working directory");

  const uint64_t buffer = reinterpret_cast<uint64_t>(scratch);
  const uint64_t status_path = WriteString(memory, "/proc/self/status");
  GuestSyscallResult opened_status = syscalls.Dispatch(
      syscall_numbers::kOpenAt,
      {kAtFdcwd, status_path, O_RDONLY, 0, 0, 0}, cpu, main_thread);
  GuestSyscallResult read_status;
  if (opened_status.error == 0) {
    read_status = syscalls.Dispatch(
        syscall_numbers::kRead,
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
    syscalls.Dispatch(syscall_numbers::kClose,
                      {opened_status.value, 0, 0, 0, 0, 0}, cpu, main_thread);
  }
  pass &= Check(opened_status.error == 0 && read_status.error == 0 &&
                    status_text.find("Tgid:\t10001") != std::string::npos &&
                    status_text.find("PPid:\t10000") != std::string::npos &&
                    status_text.find("Uid:\t20001") != std::string::npos &&
                    status_text.find("NSpid:\t10001") != std::string::npos &&
                    status_text.find("NSpgid:\t10002") != std::string::npos &&
                    status_text.find("NSsid:\t10003") != std::string::npos,
                "Guest /proc/self/status projects pid/ppid/uid/pgid/sid");

  const uint64_t stat_path = WriteString(memory, "/proc/10001/stat");
  GuestSyscallResult opened_stat = syscalls.Dispatch(
      syscall_numbers::kOpenAt,
      {kAtFdcwd, stat_path, O_RDONLY, 0, 0, 0}, cpu, main_thread);
  GuestSyscallResult read_stat;
  std::string stat_text;
  if (opened_stat.error == 0) {
    read_stat = syscalls.Dispatch(
        syscall_numbers::kRead,
        {opened_stat.value, buffer + 0x1900, 4095, 0, 0, 0}, cpu,
        main_thread);
  }
  if (read_stat.error == 0 && read_stat.value > 0) {
    std::vector<char> stat(static_cast<size_t>(read_stat.value) + 1, '\0');
    memory.Read(buffer + 0x1900, stat.data(), stat.size() - 1);
    stat_text.assign(stat.data(), stat.size() - 1);
  }
  if (opened_stat.error == 0) {
    syscalls.Dispatch(syscall_numbers::kClose,
                      {opened_stat.value, 0, 0, 0, 0, 0}, cpu, main_thread);
  }
  pass &= Check(opened_stat.error == 0 && read_stat.error == 0 &&
                    stat_text.rfind(
                        "10001 (com.nestvm.test) S 10000 10002 10003 ",
                        0) == 0,
                "Guest /proc/<VM PID>/stat exposes PID/PPID/PGID/SID");

  const std::string fd_link_guest_path =
      "/proc/self/fd/" + std::to_string(opened.value);
  const uint64_t fd_link_path = WriteString(memory, fd_link_guest_path);
  GuestSyscallResult fd_link = syscalls.Dispatch(
      syscall_numbers::kReadlinkAt,
      {kAtFdcwd, fd_link_path, buffer + 0x1c00, 512, 0, 0}, cpu,
      main_thread);
  char fd_link_text[513] = {};
  if (fd_link.error == 0) {
    memory.Read(buffer + 0x1c00, fd_link_text,
                static_cast<size_t>(fd_link.value));
  }
  pass &= Check(fd_link.error == 0 &&
                    std::string(fd_link_text) == path_template,
                "Guest /proc/self/fd/<n> exposes the Guest path");

  const uint64_t fd_directory_path =
      WriteString(memory, "/proc/self/fd");
  GuestSyscallResult fd_directory = syscalls.Dispatch(
      syscall_numbers::kOpenAt,
      {kAtFdcwd, fd_directory_path, O_RDONLY | O_DIRECTORY, 0, 0, 0}, cpu,
      main_thread);
  const uint64_t fd_directory_stat = buffer + 0x1e00;
  GuestSyscallResult fd_directory_fstat = syscalls.Dispatch(
      syscall_numbers::kFstat,
      {fd_directory.value, fd_directory_stat, 0, 0, 0, 0}, cpu,
      main_thread);
  uint32_t fd_directory_mode = 0;
  memory.ReadU32(fd_directory_stat + 16, &fd_directory_mode);
  GuestSyscallResult fd_entries = syscalls.Dispatch(
      syscall_numbers::kGetdents64,
      {fd_directory.value, buffer + 0x2000, 4096, 0, 0, 0}, cpu,
      main_thread);
  std::vector<std::string> listed_fds;
  if (fd_entries.error == 0) {
    size_t offset = 0;
    while (offset + 19 <= fd_entries.value) {
      uint16_t record_length = 0;
      memory.ReadU16(buffer + 0x2000 + offset + 16, &record_length);
      if (record_length < 19 || offset + record_length > fd_entries.value) {
        break;
      }
      std::vector<char> name(256, '\0');
      memory.Read(buffer + 0x2000 + offset + 19, name.data(), 255);
      listed_fds.emplace_back(name.data());
      offset += record_length;
    }
  }
  const auto lists_fd = [&](uint64_t fd) {
    return std::find(listed_fds.begin(), listed_fds.end(),
                     std::to_string(fd)) != listed_fds.end();
  };
  if (fd_directory.error == 0) {
    syscalls.Dispatch(syscall_numbers::kClose,
                      {fd_directory.value, 0, 0, 0, 0, 0}, cpu,
                      main_thread);
  }
  pass &= Check(fd_directory.error == 0 && fd_directory_fstat.error == 0 &&
                    (fd_directory_mode & S_IFMT) == S_IFDIR &&
                    fd_entries.error == 0 && lists_fd(opened.value) &&
                    lists_fd(fd_directory.value),
                "Guest /proc/self/fd enumerates only the virtual FD table");

  const std::string fdinfo_guest_path =
      "/proc/self/fdinfo/" + std::to_string(opened.value);
  const uint64_t fdinfo_path = WriteString(memory, fdinfo_guest_path);
  GuestSyscallResult opened_fdinfo = syscalls.Dispatch(
      syscall_numbers::kOpenAt,
      {kAtFdcwd, fdinfo_path, O_RDONLY, 0, 0, 0}, cpu, main_thread);
  GuestSyscallResult read_fdinfo;
  std::string fdinfo_text;
  if (opened_fdinfo.error == 0) {
    read_fdinfo = syscalls.Dispatch(
        syscall_numbers::kRead,
        {opened_fdinfo.value, buffer + 0x1d00, 1024, 0, 0, 0}, cpu,
        main_thread);
    if (read_fdinfo.error == 0 && read_fdinfo.value > 0) {
      std::vector<char> text(static_cast<size_t>(read_fdinfo.value) + 1, '\0');
      memory.Read(buffer + 0x1d00, text.data(), text.size() - 1);
      fdinfo_text.assign(text.data(), text.size() - 1);
    }
    syscalls.Dispatch(syscall_numbers::kClose,
                      {opened_fdinfo.value, 0, 0, 0, 0, 0}, cpu,
                      main_thread);
  }
  const uint64_t fd_reopen_path = WriteString(memory, fd_link_guest_path);
  GuestSyscallResult reopened_fd = syscalls.Dispatch(
      syscall_numbers::kOpenAt,
      {kAtFdcwd, fd_reopen_path, O_RDONLY, 0, 0, 0}, cpu, main_thread);
  GuestSyscallResult fd_statx = syscalls.Dispatch(
      syscall_numbers::kStatx,
      {kAtFdcwd, fd_link_path, 0, 0, buffer + 0x1f00, 0}, cpu,
      main_thread);
  uint16_t fd_link_mode = 0;
  uint64_t fd_link_size = 0;
  memory.ReadU16(buffer + 0x1f00 + 28, &fd_link_mode);
  memory.ReadU64(buffer + 0x1f00 + 40, &fd_link_size);
  pass &= Check(opened_fdinfo.error == 0 && read_fdinfo.error == 0 &&
                    fdinfo_text.find("pos:\t0\n") != std::string::npos &&
                    fdinfo_text.find("flags:\t") != std::string::npos &&
                    fdinfo_text.find("ino:\t" + std::to_string(opened.value)) !=
                        std::string::npos &&
                    reopened_fd.error == 0 && fd_statx.error == 0 &&
                    (fd_link_mode & S_IFMT) == S_IFLNK &&
                    fd_link_size == std::string(path_template).size(),
                "fdinfo, reopen and statx stay inside the Guest FD table");

  constexpr uint64_t kFcntlGetFd = 1;
  constexpr uint64_t kFcntlSetFd = 2;
  constexpr uint64_t kFcntlGetFl = 3;
  constexpr uint64_t kFcntlSetFl = 4;
  constexpr uint64_t kFcntlDupFdCloexec = 1030;
  constexpr uint64_t kGuestOAppend = 02000;
  constexpr uint64_t kGuestONonblock = 04000;
  constexpr uint64_t kGuestOCloexec = 02000000;
  constexpr uint64_t kGuestSockNonblock = 00004000;
  constexpr uint64_t kGuestSockCloexec = 02000000;
  GuestSyscallResult flags_before = syscalls.Dispatch(
      syscall_numbers::kFcntl,
      {opened.value, kFcntlGetFl, 0, 0, 0, 0}, cpu, main_thread);
  GuestSyscallResult set_status = syscalls.Dispatch(
      syscall_numbers::kFcntl,
      {opened.value, kFcntlSetFl, kGuestOAppend | kGuestONonblock, 0, 0, 0},
      cpu, main_thread);
  GuestSyscallResult flags_after = syscalls.Dispatch(
      syscall_numbers::kFcntl,
      {opened.value, kFcntlGetFl, 0, 0, 0, 0}, cpu, main_thread);
  GuestSyscallResult set_cloexec = syscalls.Dispatch(
      syscall_numbers::kFcntl,
      {opened.value, kFcntlSetFd, 1, 0, 0, 0}, cpu, main_thread);
  GuestSyscallResult get_cloexec = syscalls.Dispatch(
      syscall_numbers::kFcntl,
      {opened.value, kFcntlGetFd, 0, 0, 0, 0}, cpu, main_thread);
  GuestSyscallResult duplicated_cloexec = syscalls.Dispatch(
      syscall_numbers::kFcntl,
      {opened.value, kFcntlDupFdCloexec, 100, 0, 0, 0}, cpu, main_thread);
  GuestSyscallResult duplicated_fd_flags;
  if (duplicated_cloexec.error == 0) {
    duplicated_fd_flags = syscalls.Dispatch(
        syscall_numbers::kFcntl,
        {duplicated_cloexec.value, kFcntlGetFd, 0, 0, 0, 0}, cpu,
        main_thread);
  }
  GuestSyscallResult dup3_result = syscalls.Dispatch(
      syscall_numbers::kDup3,
      {opened.value, 120, kGuestOCloexec, 0, 0, 0}, cpu, main_thread);
  GuestSyscallResult dup3_flags;
  if (dup3_result.error == 0) {
    dup3_flags = syscalls.Dispatch(
        syscall_numbers::kFcntl,
        {dup3_result.value, kFcntlGetFd, 0, 0, 0, 0}, cpu, main_thread);
  }
  pass &= Check(flags_before.error == 0 &&
                    (flags_before.value & 3) == O_RDWR &&
                    set_status.error == 0 && flags_after.error == 0 &&
                    (flags_after.value & kGuestOAppend) != 0 &&
                    (flags_after.value & kGuestONonblock) != 0 &&
                    set_cloexec.error == 0 && get_cloexec.value == 1 &&
                    duplicated_cloexec.error == 0 &&
                    duplicated_cloexec.value >= 100 &&
                    duplicated_fd_flags.value == 1 && dup3_result.error == 0 &&
                    dup3_result.value == 120 && dup3_flags.value == 1,
                "Guest fcntl and dup3 preserve Guest flags and FD_CLOEXEC");
  if (duplicated_cloexec.error == 0) {
    syscalls.Dispatch(syscall_numbers::kClose,
                      {duplicated_cloexec.value, 0, 0, 0, 0, 0}, cpu,
                      main_thread);
  }
  if (dup3_result.error == 0) {
    syscalls.Dispatch(syscall_numbers::kClose,
                      {dup3_result.value, 0, 0, 0, 0, 0}, cpu,
                      main_thread);
  }
  GuestSyscallResult close_range_fd_210 = syscalls.Dispatch(
      syscall_numbers::kDup3, {opened.value, 210, 0, 0, 0, 0}, cpu,
      main_thread);
  GuestSyscallResult close_range_fd_211 = syscalls.Dispatch(
      syscall_numbers::kDup3, {opened.value, 211, 0, 0, 0, 0}, cpu,
      main_thread);
  GuestSyscallResult close_range_fd_212 = syscalls.Dispatch(
      syscall_numbers::kDup3, {opened.value, 212, 0, 0, 0, 0}, cpu,
      main_thread);
  GuestSyscallResult close_range_cloexec = syscalls.Dispatch(
      syscall_numbers::kCloseRange, {210, 212, 1, 0, 0, 0}, cpu,
      main_thread);
  GuestSyscallResult close_range_210_flags = syscalls.Dispatch(
      syscall_numbers::kFcntl, {210, kFcntlGetFd, 0, 0, 0, 0}, cpu,
      main_thread);
  GuestSyscallResult close_range_211_flags = syscalls.Dispatch(
      syscall_numbers::kFcntl, {211, kFcntlGetFd, 0, 0, 0, 0}, cpu,
      main_thread);
  GuestSyscallResult close_range_212_flags = syscalls.Dispatch(
      syscall_numbers::kFcntl, {212, kFcntlGetFd, 0, 0, 0, 0}, cpu,
      main_thread);
  GuestSyscallResult close_range_unshare = syscalls.Dispatch(
      syscall_numbers::kCloseRange, {210, 212, 2, 0, 0, 0}, cpu,
      main_thread);
  GuestSyscallResult close_range_invalid = syscalls.Dispatch(
      syscall_numbers::kCloseRange, {212, 210, 0, 0, 0, 0}, cpu,
      main_thread);
  GuestSyscallResult close_range_closed = syscalls.Dispatch(
      syscall_numbers::kCloseRange, {210, 212, 0, 0, 0, 0}, cpu,
      main_thread);
  GuestSyscallResult close_range_210_closed = syscalls.Dispatch(
      syscall_numbers::kFcntl, {210, kFcntlGetFd, 0, 0, 0, 0}, cpu,
      main_thread);
  GuestSyscallResult close_range_211_closed = syscalls.Dispatch(
      syscall_numbers::kFcntl, {211, kFcntlGetFd, 0, 0, 0, 0}, cpu,
      main_thread);
  GuestSyscallResult close_range_212_closed = syscalls.Dispatch(
      syscall_numbers::kFcntl, {212, kFcntlGetFd, 0, 0, 0, 0}, cpu,
      main_thread);
  pass &= Check(close_range_fd_210.error == 0 &&
                    close_range_fd_211.error == 0 &&
                    close_range_fd_212.error == 0 &&
                    close_range_cloexec.error == 0 &&
                    close_range_210_flags.value == 1 &&
                    close_range_211_flags.value == 1 &&
                    close_range_212_flags.value == 1 &&
                    close_range_unshare.error == ENOTSUP &&
                    close_range_invalid.error == EINVAL &&
                    close_range_closed.error == 0 &&
                    close_range_210_closed.error == EBADF &&
                    close_range_211_closed.error == EBADF &&
                    close_range_212_closed.error == EBADF,
                "Guest close_range applies CLOEXEC and closes Guest FDs");

  const std::string task_stat_guest_path =
      "/proc/self/task/" + std::to_string(main_thread->tid()) + "/stat";
  const uint64_t task_stat_path = WriteString(memory, task_stat_guest_path);
  GuestSyscallResult opened_task_stat = syscalls.Dispatch(
      syscall_numbers::kOpenAt,
      {kAtFdcwd, task_stat_path, O_RDONLY, 0, 0, 0}, cpu, main_thread);
  GuestSyscallResult read_task_stat;
  std::string task_stat_text;
  if (opened_task_stat.error == 0) {
    read_task_stat = syscalls.Dispatch(
        syscall_numbers::kRead,
        {opened_task_stat.value, buffer + 0x1a00, 4095, 0, 0, 0}, cpu,
        main_thread);
  }
  if (read_task_stat.error == 0 && read_task_stat.value > 0) {
    std::vector<char> text(static_cast<size_t>(read_task_stat.value) + 1, '\0');
    memory.Read(buffer + 0x1a00, text.data(), text.size() - 1);
    task_stat_text.assign(text.data(), text.size() - 1);
  }
  if (opened_task_stat.error == 0) {
    syscalls.Dispatch(syscall_numbers::kClose,
                      {opened_task_stat.value, 0, 0, 0, 0, 0}, cpu,
                      main_thread);
  }
  pass &= Check(
      opened_task_stat.error == 0 && read_task_stat.error == 0 &&
          task_stat_text.rfind(std::to_string(main_thread->tid()) +
                                   " (main) S 10000 10002 10003 ",
                               0) == 0,
      "Guest task stat exposes TID and VM process-group identity");
  memory.Write(buffer, "abc", 3);
  GuestSyscallResult written = syscalls.Dispatch(
      syscall_numbers::kWrite, {opened.value, buffer, 3, 0, 0, 0}, cpu,
      main_thread);
  GuestSyscallResult reopened_read;
  if (reopened_fd.error == 0) {
    reopened_read = syscalls.Dispatch(
        syscall_numbers::kPread,
        {reopened_fd.value, buffer + 0x1c80, 3, 0, 0, 0}, cpu,
        main_thread);
  }
  char reopened_text[4] = {};
  if (reopened_read.error == 0 && reopened_read.value == 3) {
    memory.Read(buffer + 0x1c80, reopened_text, 3);
  }
  GuestSyscallResult seek =
      syscalls.Dispatch(syscall_numbers::kLseek,
                        {opened.value, 0, SEEK_SET, 0, 0, 0}, cpu, main_thread);
  GuestSyscallResult read = syscalls.Dispatch(
      syscall_numbers::kRead, {opened.value, buffer + 0x100, 3, 0, 0, 0},
      cpu, main_thread);
  char observed[4] = {};
  memory.Read(buffer + 0x100, observed, 3);
  pass &= Check(written.value == 3 && seek.value == 0 && read.value == 3 &&
                    std::string(observed) == "abc",
                "Guest write/lseek/read share one file descriptor table");
  pass &= Check(reopened_read.error == 0 && reopened_read.value == 3 &&
                    std::string(reopened_text) == "abc",
                "Guest /proc/self/fd/<n> reopens the virtual target");

  const uint64_t stat_output = buffer + 0x200;
  GuestSyscallResult fstat = syscalls.Dispatch(
      syscall_numbers::kFstat, {opened.value, stat_output, 0, 0, 0, 0},
      cpu, main_thread);
  uint64_t guest_size = 0;
  uint32_t guest_stat_uid = 0;
  uint32_t guest_stat_gid = 0;
  memory.ReadU64(stat_output + 48, &guest_size);
  memory.ReadU32(stat_output + 24, &guest_stat_uid);
  memory.ReadU32(stat_output + 28, &guest_stat_gid);
  const uint64_t empty_path = WriteString(memory, "");
  GuestSyscallResult statat = syscalls.Dispatch(
      syscall_numbers::kNewfstatat,
      {kAtFdcwd, path, buffer + 0x300, 0, 0, 0}, cpu, main_thread);
  GuestSyscallResult statat_empty = syscalls.Dispatch(
      syscall_numbers::kNewfstatat,
      {opened.value, empty_path, buffer + 0x380,
       static_cast<uint64_t>(0x1000), 0, 0},
      cpu, main_thread);
  uint32_t statat_uid = 0;
  uint32_t statat_empty_uid = 0;
  memory.ReadU32(buffer + 0x300 + 24, &statat_uid);
  memory.ReadU32(buffer + 0x380 + 24, &statat_empty_uid);
  pass &= Check(fstat.error == 0 && guest_size == 3 &&
                    guest_stat_uid == 20001 && guest_stat_gid == 20001 &&
                    statat.error == 0 && statat_uid == 20001 &&
                    statat_empty.error == 0 && statat_empty_uid == 20001,
                "Guest fstat writes the target AArch64 stat layout");
  const uint64_t statx_output = buffer + 0x500;
  GuestSyscallResult statx = syscalls.Dispatch(
      syscall_numbers::kStatx,
      {kAtFdcwd, path, 0, 0, statx_output, 0}, cpu, main_thread);
  uint64_t statx_size = 0;
  uint32_t statx_uid = 0;
  uint32_t statx_gid = 0;
  memory.ReadU64(statx_output + 40, &statx_size);
  memory.ReadU32(statx_output + 20, &statx_uid);
  memory.ReadU32(statx_output + 24, &statx_gid);
  pass &= Check(statx.error == 0 && statx_size == 3 && statx_uid == 20001 &&
                    statx_gid == 20001,
                "Guest statx writes the Android statx ABI layout");

  GuestSyscallResult file_mapping = syscalls.Dispatch(
      syscall_numbers::kMmap,
      {0, 4096, PROT_READ, 0x02, opened.value, 0}, cpu, main_thread);
  char mapped_text[4] = {};
  if (file_mapping.error == 0) {
    memory.Read(file_mapping.value, mapped_text, 3);
    syscalls.Dispatch(syscall_numbers::kMunmap,
                      {file_mapping.value, 4096, 0, 0, 0, 0}, cpu,
                      main_thread);
  }
  pass &= Check(file_mapping.error == 0 &&
                    std::string(mapped_text) == "abc",
                "Guest private file mmap copies file pages into Guest memory");

  GuestSyscallResult shared_mapping = syscalls.Dispatch(
      syscall_numbers::kMmap,
      {0, 4096, PROT_READ | PROT_WRITE, 0x01, opened.value, 0}, cpu,
      main_thread);
  GuestSyscallResult synced;
  GuestSyscallResult unmapped_shared;
  if (shared_mapping.error == 0) {
    memory.WriteU8(shared_mapping.value, 'z');
    synced = syscalls.Dispatch(syscall_numbers::kMsync,
                               {shared_mapping.value, 4096, MS_SYNC, 0, 0, 0},
                               cpu, main_thread);
    unmapped_shared = syscalls.Dispatch(
        syscall_numbers::kMunmap,
        {shared_mapping.value, 4096, 0, 0, 0, 0}, cpu, main_thread);
  }
  syscalls.Dispatch(syscall_numbers::kLseek,
                    {opened.value, 0, SEEK_SET, 0, 0, 0}, cpu, main_thread);
  syscalls.Dispatch(syscall_numbers::kRead,
                    {opened.value, buffer + 0x360, 1, 0, 0, 0}, cpu,
                    main_thread);
  uint8_t shared_byte = 0;
  memory.ReadU8(buffer + 0x360, &shared_byte);
  pass &= Check(shared_mapping.error == 0 && synced.error == 0 &&
                    unmapped_shared.error == 0 && shared_byte == 'z',
                "Guest MAP_SHARED mmap/msync writes back through the FD");

  const uint64_t vector_io_path =
      WriteString(memory, "/data/data/com.nestvm.test/vector-io.bin");
  GuestSyscallResult vector_io_file = syscalls.Dispatch(
      syscall_numbers::kOpenAt,
      {kAtFdcwd, vector_io_path,
       static_cast<uint64_t>(kGuestReadWrite | kGuestOCreate |
                             kGuestOTruncate),
       0600, 0, 0},
      cpu, main_thread);
  const uint64_t vector_io_iov = buffer + 0x3c80;
  const uint64_t vector_io_source_a = buffer + 0x3c00;
  const uint64_t vector_io_source_b = buffer + 0x3c10;
  const uint64_t vector_io_output_a = buffer + 0x3c20;
  const uint64_t vector_io_output_b = buffer + 0x3c30;
  memory.Write(vector_io_source_a, "AB", 2);
  memory.Write(vector_io_source_b, "CD", 2);
  memory.WriteU64(vector_io_iov, vector_io_source_a);
  memory.WriteU64(vector_io_iov + 8, 2);
  memory.WriteU64(vector_io_iov + 16, vector_io_source_b);
  memory.WriteU64(vector_io_iov + 24, 2);
  GuestSyscallResult vector_written;
  GuestSyscallResult vector_positioned_written;
  GuestSyscallResult vector_read;
  GuestSyscallResult vector_positioned_read;
  GuestSyscallResult vector_unsupported_flags;
  GuestSyscallResult vector_negative_offset;
  GuestSyscallResult vector_too_many;
  GuestSyscallResult vector_fstatfs;
  GuestSyscallResult vector_fstatfs_bad_fd;
  GuestSyscallResult vector_statfs;
  GuestSyscallResult vector_faccessat2;
  GuestSyscallResult vector_faccessat2_bad_flags;
  GuestSyscallResult copy_file_result;
  GuestSyscallResult copy_file_invalid_flags;
  GuestSyscallResult copy_file_invalid_fd;
  GuestSyscallResult copy_file_overlap;
  uint64_t copy_input_offset = 1;
  uint64_t copy_output_offset = 0;
  GuestSyscallResult fallocate_file;
  GuestSyscallResult fallocate_result;
  GuestSyscallResult fallocate_keep_size;
  GuestSyscallResult fallocate_bad_mode;
  GuestSyscallResult fallocate_bad_fd;
  GuestSyscallResult fadvise_result;
  GuestSyscallResult fadvise_bad_advice;
  GuestSyscallResult readahead_result;
  GuestSyscallResult sendfile_direct;
  GuestSyscallResult vector_fsync;
  GuestSyscallResult vector_fdatasync;
  GuestSyscallResult vector_utimensat;
  GuestSyscallResult vector_futimens;
  GuestSyscallResult vector_utimensat_bad_flags;
  GuestSyscallResult vector_futimens_bad_target;
  GuestSyscallResult global_sync;
  char vector_read_a[3] = {};
  char vector_read_b[3] = {};
  char vector_positioned_a[3] = {};
  char vector_positioned_b[3] = {};
  if (vector_io_file.error == 0) {
    vector_written = syscalls.Dispatch(
        syscall_numbers::kWritev,
        {vector_io_file.value, vector_io_iov, 2, 0, 0, 0}, cpu, main_thread);
    syscalls.Dispatch(syscall_numbers::kLseek,
                      {vector_io_file.value, 0, SEEK_SET, 0, 0, 0}, cpu,
                      main_thread);
    memory.WriteU64(vector_io_iov, vector_io_output_a);
    memory.WriteU64(vector_io_iov + 16, vector_io_output_b);
    vector_read = syscalls.Dispatch(
        syscall_numbers::kReadv,
        {vector_io_file.value, vector_io_iov, 2, 0, 0, 0}, cpu, main_thread);
    memory.Read(vector_io_output_a, vector_read_a, 2);
    memory.Read(vector_io_output_b, vector_read_b, 2);
    memory.WriteU64(vector_io_output_a, 0);
    memory.WriteU64(vector_io_output_b, 0);
    memory.WriteU64(vector_io_iov, vector_io_output_a);
    memory.WriteU64(vector_io_iov + 16, vector_io_output_b);
    vector_positioned_read = syscalls.Dispatch(
        syscall_numbers::kPreadv,
        {vector_io_file.value, vector_io_iov, 2, 1, 0, 0}, cpu, main_thread);
    memory.Read(vector_io_output_a, vector_positioned_a, 2);
    memory.Read(vector_io_output_b, vector_positioned_b, 2);
    memory.WriteU64(vector_io_iov, vector_io_source_a);
    memory.WriteU64(vector_io_iov + 8, 1);
    memory.WriteU64(vector_io_iov + 16, vector_io_source_b);
    memory.WriteU64(vector_io_iov + 24, 1);
    memory.Write(vector_io_source_a, "E", 1);
    memory.Write(vector_io_source_b, "F", 1);
    vector_positioned_written = syscalls.Dispatch(
        syscall_numbers::kPwritev,
        {vector_io_file.value, vector_io_iov, 2, 4, 0, 0}, cpu, main_thread);
    vector_unsupported_flags = syscalls.Dispatch(
        syscall_numbers::kPreadv2,
        {vector_io_file.value, vector_io_iov, 2, 0, 1, 0}, cpu, main_thread);
    vector_negative_offset = syscalls.Dispatch(
        syscall_numbers::kPreadv,
        {vector_io_file.value, vector_io_iov, 2, static_cast<uint64_t>(-1), 0,
         0},
        cpu, main_thread);
    vector_too_many = syscalls.Dispatch(
        syscall_numbers::kReadv,
        {vector_io_file.value, vector_io_iov, 1025, 0, 0, 0}, cpu,
        main_thread);
    vector_fstatfs = syscalls.Dispatch(
        syscall_numbers::kFstatfs,
        {vector_io_file.value, buffer + 0x3d00, 0, 0, 0, 0}, cpu,
        main_thread);
    vector_fstatfs_bad_fd = syscalls.Dispatch(
        syscall_numbers::kFstatfs,
        {UINT32_MAX, buffer + 0x3d00, 0, 0, 0, 0}, cpu, main_thread);
    vector_statfs = syscalls.Dispatch(
        syscall_numbers::kStatfs,
        {vector_io_path, buffer + 0x3d80, 0, 0, 0, 0}, cpu, main_thread);
    vector_faccessat2 = syscalls.Dispatch(
        syscall_numbers::kFaccessAt2,
        {kAtFdcwd, vector_io_path, F_OK, 0, 0, 0}, cpu, main_thread);
    vector_faccessat2_bad_flags = syscalls.Dispatch(
        syscall_numbers::kFaccessAt2,
        {kAtFdcwd, vector_io_path, F_OK, 0x8000, 0, 0}, cpu, main_thread);
    GuestSyscallResult copy_input =
        open_guest("/data/data/com.nestvm.test/vector-io.bin", kAtFdcwd,
                   O_RDONLY);
    GuestSyscallResult copy_output = syscalls.Dispatch(
        syscall_numbers::kOpenAt,
        {kAtFdcwd,
         WriteString(memory,
                     "/data/data/com.nestvm.test/copy-file-range.bin"),
         static_cast<uint64_t>(kGuestReadWrite | kGuestOCreate |
                               kGuestOTruncate),
         0600, 0, 0},
        cpu, main_thread);
    const uint64_t copy_input_offset_address = buffer + 0x3c60;
    const uint64_t copy_output_offset_address = buffer + 0x3c68;
    memory.WriteU64(copy_input_offset_address, copy_input_offset);
    memory.WriteU64(copy_output_offset_address, copy_output_offset);
    if (copy_input.error == 0 && copy_output.error == 0) {
      copy_file_result = syscalls.Dispatch(
          syscall_numbers::kCopyFileRange,
          {copy_input.value, copy_input_offset_address, copy_output.value,
           copy_output_offset_address, 3, 0},
          cpu, main_thread);
      memory.ReadU64(copy_input_offset_address, &copy_input_offset);
      memory.ReadU64(copy_output_offset_address, &copy_output_offset);
      copy_file_invalid_flags = syscalls.Dispatch(
          syscall_numbers::kCopyFileRange,
          {copy_input.value, 0, copy_output.value, 0, 1, 1}, cpu,
          main_thread);
      copy_file_overlap = syscalls.Dispatch(
          syscall_numbers::kCopyFileRange,
          {copy_input.value, copy_input_offset_address, copy_input.value,
           copy_output_offset_address, 3, 0},
          cpu, main_thread);
    }
    copy_file_invalid_fd = syscalls.Dispatch(
        syscall_numbers::kCopyFileRange,
        {UINT32_MAX, 0, UINT32_MAX, 0, 1, 0}, cpu, main_thread);
    if (copy_input.error == 0) {
      syscalls.Dispatch(syscall_numbers::kClose,
                        {copy_input.value, 0, 0, 0, 0, 0}, cpu,
                        main_thread);
    }
    if (copy_output.error == 0) {
      syscalls.Dispatch(syscall_numbers::kClose,
                        {copy_output.value, 0, 0, 0, 0, 0}, cpu,
                        main_thread);
    }
    fallocate_file = open_guest("/data/data/com.nestvm.test/fallocate.bin",
                                kAtFdcwd,
                                kGuestReadWrite | kGuestOCreate |
                                    kGuestOTruncate);
    if (fallocate_file.error == 0) {
      fallocate_result = syscalls.Dispatch(
          syscall_numbers::kFallocate,
          {fallocate_file.value, 0, 4096, 8192, 0, 0}, cpu, main_thread);
      fallocate_keep_size = syscalls.Dispatch(
          syscall_numbers::kFallocate,
          {fallocate_file.value, 1, 0, 16384, 0, 0}, cpu, main_thread);
      fallocate_bad_mode = syscalls.Dispatch(
          syscall_numbers::kFallocate,
          {fallocate_file.value, 2, 0, 4096, 0, 0}, cpu, main_thread);
      fadvise_result = syscalls.Dispatch(
          syscall_numbers::kFadvise64,
          {fallocate_file.value, 0, 4096, 0, 0, 0}, cpu, main_thread);
      fadvise_bad_advice = syscalls.Dispatch(
          syscall_numbers::kFadvise64,
          {fallocate_file.value, 0, 4096, 7, 0, 0}, cpu, main_thread);
      readahead_result = syscalls.Dispatch(
          syscall_numbers::kReadahead,
          {fallocate_file.value, 0, 128, 0, 0, 0}, cpu, main_thread);
      syscalls.Dispatch(syscall_numbers::kClose,
                        {fallocate_file.value, 0, 0, 0, 0, 0}, cpu,
                        main_thread);
    }
    fallocate_bad_fd = syscalls.Dispatch(
        syscall_numbers::kFallocate,
        {UINT32_MAX, 0, 0, 4096, 0, 0}, cpu, main_thread);

    GuestSyscallResult sendfile_input =
        open_guest("/data/data/com.nestvm.test/vector-io.bin", kAtFdcwd,
                   O_RDONLY);
    GuestSyscallResult sendfile_output = syscalls.Dispatch(
        syscall_numbers::kOpenAt,
        {kAtFdcwd,
         WriteString(memory,
                     "/data/data/com.nestvm.test/sendfile-direct.bin"),
         static_cast<uint64_t>(kGuestReadWrite | kGuestOCreate |
                               kGuestOTruncate),
         0600, 0, 0},
        cpu, main_thread);
    if (sendfile_input.error == 0 && sendfile_output.error == 0) {
      sendfile_direct = syscalls.Dispatch(
          syscall_numbers::kSendfile,
          {sendfile_output.value, sendfile_input.value, 0, 3, 0, 0}, cpu,
          main_thread);
    }
    if (sendfile_input.error == 0) {
      syscalls.Dispatch(syscall_numbers::kClose,
                        {sendfile_input.value, 0, 0, 0, 0, 0}, cpu,
                        main_thread);
    }
    if (sendfile_output.error == 0) {
      syscalls.Dispatch(syscall_numbers::kClose,
                        {sendfile_output.value, 0, 0, 0, 0, 0}, cpu,
                        main_thread);
    }
    const uint64_t vector_times = buffer + 0x3e00;
    memory.WriteU64(vector_times, 1700000000);
    memory.WriteU64(vector_times + 8, 111);
    memory.WriteU64(vector_times + 16, 1700000100);
    memory.WriteU64(vector_times + 24, 222);
    vector_utimensat = syscalls.Dispatch(
        syscall_numbers::kUtimensat,
        {kAtFdcwd, vector_io_path, vector_times, 0, 0, 0}, cpu,
        main_thread);
    memory.WriteU64(vector_times, 1700000200);
    memory.WriteU64(vector_times + 8, 333);
    memory.WriteU64(vector_times + 16, 1700000300);
    memory.WriteU64(vector_times + 24, 444);
    vector_futimens = syscalls.Dispatch(
        syscall_numbers::kUtimensat,
        {vector_io_file.value, 0, vector_times, 0, 0, 0}, cpu, main_thread);
    vector_utimensat_bad_flags = syscalls.Dispatch(
        syscall_numbers::kUtimensat,
        {kAtFdcwd, vector_io_path, vector_times, 0x2000, 0, 0}, cpu,
        main_thread);
    vector_futimens_bad_target = syscalls.Dispatch(
        syscall_numbers::kUtimensat,
        {kAtFdcwd, 0, vector_times, 0, 0, 0}, cpu, main_thread);
    vector_fsync = syscalls.Dispatch(
        syscall_numbers::kFsync,
        {vector_io_file.value, 0, 0, 0, 0, 0}, cpu, main_thread);
    vector_fdatasync = syscalls.Dispatch(
        syscall_numbers::kFdatasync,
        {vector_io_file.value, 0, 0, 0, 0, 0}, cpu, main_thread);
    global_sync = syscalls.Dispatch(
        syscall_numbers::kSync, {0, 0, 0, 0, 0, 0}, cpu, main_thread);
    syscalls.Dispatch(syscall_numbers::kClose,
                      {vector_io_file.value, 0, 0, 0, 0, 0}, cpu,
                      main_thread);
  }
  struct stat vector_stat {};
  const bool vector_stat_ready =
      ::stat((data_root + "/vector-io.bin").c_str(), &vector_stat) == 0;
  std::ifstream vector_output(data_root + "/vector-io.bin",
                              std::ios::binary);
  const std::string vector_bytes((std::istreambuf_iterator<char>(vector_output)),
                                 std::istreambuf_iterator<char>());
  std::ifstream copy_file_output(data_root + "/copy-file-range.bin",
                                 std::ios::binary);
  const std::string copy_file_bytes(
      (std::istreambuf_iterator<char>(copy_file_output)),
      std::istreambuf_iterator<char>());
  std::ifstream sendfile_direct_output(data_root + "/sendfile-direct.bin",
                                       std::ios::binary);
  const std::string sendfile_direct_bytes(
      (std::istreambuf_iterator<char>(sendfile_direct_output)),
      std::istreambuf_iterator<char>());
  struct stat fallocate_stat {};
  const bool fallocate_stat_ready =
      ::stat((data_root + "/fallocate.bin").c_str(), &fallocate_stat) == 0;
  uint64_t vector_filesystem_type = 0;
  uint64_t vector_filesystem_block_size = 0;
  uint64_t vector_path_filesystem_type = 0;
  memory.ReadU64(buffer + 0x3d00, &vector_filesystem_type);
  memory.ReadU64(buffer + 0x3d08, &vector_filesystem_block_size);
  memory.ReadU64(buffer + 0x3d80, &vector_path_filesystem_type);
  if (vector_io_file.error != 0 || vector_written.error != 0 ||
      vector_written.value != 4 || vector_read.error != 0 ||
      vector_read.value != 4 || std::string(vector_read_a) != "AB" ||
      std::string(vector_read_b) != "CD" ||
      vector_positioned_read.error != 0 ||
      vector_positioned_read.value != 3 ||
      std::string(vector_positioned_a) != "BC" ||
      std::string(vector_positioned_b) != "D" ||
      vector_positioned_written.error != 0 ||
      vector_positioned_written.value != 2 ||
      vector_unsupported_flags.error != EINVAL ||
      vector_negative_offset.error != EINVAL ||
      vector_too_many.error != EINVAL ||
      vector_fstatfs.error != 0 || vector_filesystem_type != 0xef53 ||
      vector_filesystem_block_size == 0 ||
      vector_fstatfs_bad_fd.error != EBADF || vector_bytes != "ABCDEF") {
    std::cerr << "vector I/O open=" << vector_io_file.error
              << " write=" << vector_written.error << "/"
              << vector_written.value << " read=" << vector_read.error << "/"
              << vector_read.value << " read_bytes=" << vector_read_a
              << vector_read_b << " positioned_read="
              << vector_positioned_read.error << "/"
              << vector_positioned_read.value << " positioned_bytes="
              << vector_positioned_a << vector_positioned_b
              << " positioned_write=" << vector_positioned_written.error << "/"
              << vector_positioned_written.value
              << " flags=" << vector_unsupported_flags.error
              << " negative=" << vector_negative_offset.error
              << " too_many=" << vector_too_many.error
              << " fstatfs=" << vector_fstatfs.error << "/"
              << vector_filesystem_type << "/"
              << vector_filesystem_block_size
              << " fstatfs_bad_fd=" << vector_fstatfs_bad_fd.error
              << " bytes=" << vector_bytes << "\n";
  }
  pass &= Check(vector_io_file.error == 0 && vector_written.error == 0 &&
                    vector_written.value == 4 && vector_read.error == 0 &&
                    vector_read.value == 4 &&
                    std::string(vector_read_a) == "AB" &&
                    std::string(vector_read_b) == "CD" &&
                    vector_positioned_read.error == 0 &&
                    vector_positioned_read.value == 3 &&
                    std::string(vector_positioned_a) == "BC" &&
                    std::string(vector_positioned_b) == "D" &&
                    vector_positioned_written.error == 0 &&
                    vector_positioned_written.value == 2 &&
                    vector_unsupported_flags.error == EINVAL &&
                    vector_negative_offset.error == EINVAL &&
                    vector_too_many.error == EINVAL &&
                    vector_fstatfs.error == 0 &&
                    vector_filesystem_type == 0xef53 &&
                    vector_filesystem_block_size != 0 &&
                    vector_statfs.error == 0 &&
                    vector_path_filesystem_type == 0xef53 &&
                    vector_faccessat2.error == 0 &&
                    vector_faccessat2_bad_flags.error == EINVAL &&
                    vector_fstatfs_bad_fd.error == EBADF &&
                    vector_bytes == "ABCDEF",
                "Guest vector I/O and fstatfs share Guest FD policy");
  pass &= Check(copy_file_result.error == 0 && copy_file_result.value == 3 &&
                    copy_input_offset == 4 && copy_output_offset == 3 &&
                    copy_file_bytes == "BCD" &&
                    copy_file_invalid_flags.error == EINVAL &&
                    copy_file_overlap.error == EINVAL &&
                    copy_file_invalid_fd.error == EBADF,
                "Guest copy_file_range preserves offsets and validates ranges");
  pass &= Check(fallocate_file.error == 0 && fallocate_result.error == 0 &&
                    fallocate_keep_size.error == 0 &&
                    fallocate_bad_mode.error == ENOTSUP &&
                    fallocate_bad_fd.error == EBADF &&
                    fallocate_stat_ready &&
                    fallocate_stat.st_size == 12288 &&
                    fadvise_result.error == 0 &&
                    fadvise_bad_advice.error == EINVAL &&
                    readahead_result.error == 0 &&
                    sendfile_direct.error == 0 &&
                    sendfile_direct.value == 3 &&
                    sendfile_direct_bytes == "ABC",
                "Guest fallocate, advice and direct sendfile use Guest FDs");
  pass &= Check(vector_utimensat.error == 0 && vector_futimens.error == 0 &&
                    vector_utimensat_bad_flags.error == EINVAL &&
                    vector_futimens_bad_target.error == EBADF &&
                    vector_fsync.error == 0 &&
                    vector_fdatasync.error == 0 && global_sync.error == 0 &&
                    vector_stat_ready &&
#if defined(__APPLE__)
                    vector_stat.st_atimespec.tv_sec == 1700000200 &&
                    vector_stat.st_mtimespec.tv_sec == 1700000300,
#else
                    vector_stat.st_atim.tv_sec == 1700000200 &&
                    vector_stat.st_mtim.tv_sec == 1700000300,
#endif
                "Guest fsync/fdatasync and timestamps use Guest FD policy");

  GuestSyscallResult mapped = syscalls.Dispatch(
      syscall_numbers::kMmap,
      {0, 4096, PROT_READ | PROT_WRITE, 0x22, static_cast<uint64_t>(-1), 0},
      cpu, main_thread);
  const uint64_t mapped_page = mapped.value;
  pass &= Check(mapped.error == 0 && mapped_page != 0 &&
                    (mapped_page & (syscalls.guest_page_size() - 1)) == 0,
                "Guest 16 KB mmap returns Guest-page-aligned memory");
  memory.Write(mapped_page, &main_thread, sizeof(main_thread));
  GuestSyscallResult protected_read = syscalls.Dispatch(
      syscall_numbers::kMprotect,
      {mapped_page, 4096, PROT_READ, 0, 0, 0}, cpu, main_thread);
  pass &= Check(protected_read.error == 0 &&
                    memory.IsReadable(mapped_page, 4096) &&
                    !memory.IsWritable(mapped_page, 4096),
                "Guest mprotect updates host and range metadata protection");
  GuestSyscallResult unmapped = syscalls.Dispatch(
      syscall_numbers::kMunmap, {mapped_page, 4096, 0, 0, 0, 0}, cpu,
      main_thread);
  pass &= Check(unmapped.error == 0 && !memory.Contains(mapped_page),
                "Guest munmap removes the complete mapping");

  const uint64_t fixed_size = syscalls.guest_page_size();
  GuestSyscallResult fixed_original = syscalls.Dispatch(
      syscall_numbers::kMmap,
      {0, fixed_size, PROT_READ | PROT_WRITE, 0x22,
       static_cast<uint64_t>(-1), 0},
      cpu, main_thread);
  if (fixed_original.error == 0) {
    memory.WriteU32(fixed_original.value, 0xdeadbeef);
  }
  GuestSyscallResult fixed_replacement = syscalls.Dispatch(
      syscall_numbers::kMmap,
      {fixed_original.value, fixed_size, PROT_READ | PROT_WRITE, 0x32,
       static_cast<uint64_t>(-1), 0},
      cpu, main_thread);
  uint32_t fixed_initial = 0;
  if (fixed_replacement.error == 0) {
    memory.ReadU32(fixed_replacement.value, &fixed_initial);
    memory.WriteU32(fixed_replacement.value, 0x12345678);
  }
  GuestSyscallResult fixed_unmapped = syscalls.Dispatch(
      syscall_numbers::kMunmap,
      {fixed_original.value, fixed_size, 0, 0, 0, 0}, cpu, main_thread);
  GuestSyscallResult fixed_missing = syscalls.Dispatch(
      syscall_numbers::kMmap,
      {fixed_original.value, fixed_size, PROT_READ | PROT_WRITE, 0x32,
       static_cast<uint64_t>(-1), 0},
      cpu, main_thread);
  pass &= Check(fixed_original.error == 0 &&
                    fixed_replacement.error == 0 && fixed_initial == 0 &&
                    fixed_unmapped.error == 0 &&
                    !memory.Contains(fixed_original.value) &&
                    fixed_missing.error == ENOTSUP,
                "Guest MAP_FIXED replaces complete existing mappings only");

  const uint64_t pipe_output = buffer + 0x300;
  GuestSyscallResult pipe = syscalls.Dispatch(
      syscall_numbers::kPipe2,
      {pipe_output, kGuestOCloexec | kGuestONonblock, 0, 0, 0, 0}, cpu,
      main_thread);
  uint32_t read_fd = 0;
  uint32_t write_fd = 0;
  memory.ReadU32(pipe_output, &read_fd);
  memory.ReadU32(pipe_output + 4, &write_fd);
  GuestSyscallResult pipe_write = syscalls.Dispatch(
      syscall_numbers::kWrite, {write_fd, buffer, 2, 0, 0, 0}, cpu,
      main_thread);
  GuestSyscallResult pipe_read = syscalls.Dispatch(
      syscall_numbers::kRead, {read_fd, buffer + 0x340, 2, 0, 0, 0}, cpu,
      main_thread);
  const uint64_t pipe_link_path = WriteString(
      memory, "/proc/self/fd/" + std::to_string(read_fd));
  GuestSyscallResult pipe_link = syscalls.Dispatch(
      syscall_numbers::kReadlinkAt,
      {kAtFdcwd, pipe_link_path, buffer + 0x1480, 128, 0, 0}, cpu,
      main_thread);
  char pipe_link_text[129] = {};
  if (pipe_link.error == 0) {
    memory.Read(buffer + 0x1480, pipe_link_text,
                static_cast<size_t>(pipe_link.value));
  }
  GuestSyscallResult pipe_cloexec = syscalls.Dispatch(
      syscall_numbers::kFcntl,
      {read_fd, kFcntlGetFd, 0, 0, 0, 0}, cpu, main_thread);
  GuestSyscallResult pipe_flags = syscalls.Dispatch(
      syscall_numbers::kFcntl,
      {read_fd, kFcntlGetFl, 0, 0, 0, 0}, cpu, main_thread);
  pass &= Check(pipe.error == 0 && pipe_write.value == 2 &&
                    pipe_read.value == 2 && pipe_cloexec.value == 1 &&
                    (pipe_flags.value & kGuestONonblock) != 0 &&
                    std::string(pipe_link_text) ==
                        "pipe:[" + std::to_string(read_fd) + "]",
                "Guest pipe2 preserves flags and exposes a Guest pipe link");

  const uint64_t ppoll_fd = buffer + 0x1520;
  const uint64_t ppoll_timeout = buffer + 0x1580;
  memory.WriteU32(ppoll_fd, read_fd);
  memory.WriteU16(ppoll_fd + 4, POLLIN);
  memory.WriteU64(ppoll_timeout, 0);
  memory.WriteU64(ppoll_timeout + 8, 20000000);
  GuestSyscallResult ppoll_empty = syscalls.Dispatch(
      syscall_numbers::kPpoll,
      {ppoll_fd, 1, ppoll_timeout, 0, 0, 0}, cpu, main_thread);
  memory.Write(buffer, "p", 1);
  syscalls.Dispatch(syscall_numbers::kWrite,
                    {write_fd, buffer, 1, 0, 0, 0}, cpu, main_thread);
  memory.WriteU64(ppoll_timeout, 0);
  memory.WriteU64(ppoll_timeout + 8, 0);
  GuestSyscallResult ppoll_ready = syscalls.Dispatch(
      syscall_numbers::kPpoll,
      {ppoll_fd, 1, ppoll_timeout, 0, 0, 0}, cpu, main_thread);
  uint16_t ppoll_revents = 0;
  memory.ReadU16(ppoll_fd + 6, &ppoll_revents);
  GuestSyscallResult ppoll_sigmask = syscalls.Dispatch(
      syscall_numbers::kPpoll,
      {ppoll_fd, 1, ppoll_timeout, buffer + 0x15c0, 0, 0}, cpu,
      main_thread);
  syscalls.Dispatch(syscall_numbers::kRead,
                    {read_fd, buffer + 0x15c8, 1, 0, 0, 0}, cpu,
                    main_thread);
  pass &= Check(ppoll_empty.error == 0 && ppoll_empty.value == 0 &&
                    ppoll_ready.error == 0 && ppoll_ready.value == 1 &&
                    (ppoll_revents & POLLIN) != 0 &&
                    ppoll_sigmask.error == ENOTSUP,
                "Guest ppoll maps timespec timeout and rejects sigmask");

  const uint64_t ashmem_path = WriteString(memory, "/dev/ashmem");
  GuestSyscallResult ashmem_open = syscalls.Dispatch(
      syscall_numbers::kOpenAt,
      {kAtFdcwd, ashmem_path, O_RDWR, 0, 0, 0}, cpu, main_thread);
  const uint64_t ashmem_name = WriteString(memory, "nestvm-test-ashmem");
  constexpr uint64_t kAshMemSetName = 0x40107701;
  constexpr uint64_t kAshMemGetName = 0x80107702;
  constexpr uint64_t kAshMemSetSize = 0x40087703;
  constexpr uint64_t kAshMemGetSize = 0x7704;
  constexpr uint64_t kAshMemSetProtMask = 0x40087705;
  constexpr uint64_t kAshMemGetProtMask = 0x7706;
  constexpr uint64_t kAshMemGetFileId = 0x8008770b;
  GuestSyscallResult ashmem_set_name =
      syscalls.Dispatch(syscall_numbers::kIoctl,
                        {ashmem_open.value, kAshMemSetName, ashmem_name, 0, 0,
                         0},
                        cpu, main_thread);
  GuestSyscallResult ashmem_get_name =
      syscalls.Dispatch(syscall_numbers::kIoctl,
                        {ashmem_open.value, kAshMemGetName,
                         buffer + 0x3500, 0, 0, 0},
                        cpu, main_thread);
  GuestSyscallResult ashmem_set_size =
      syscalls.Dispatch(syscall_numbers::kIoctl,
                        {ashmem_open.value, kAshMemSetSize, 32768, 0, 0, 0},
                        cpu, main_thread);
  GuestSyscallResult ashmem_get_size =
      syscalls.Dispatch(syscall_numbers::kIoctl,
                        {ashmem_open.value, kAshMemGetSize, 0, 0, 0, 0}, cpu,
                        main_thread);
  GuestSyscallResult ashmem_set_prot =
      syscalls.Dispatch(syscall_numbers::kIoctl,
                        {ashmem_open.value, kAshMemSetProtMask, PROT_READ, 0,
                         0, 0},
                        cpu, main_thread);
  GuestSyscallResult ashmem_get_prot =
      syscalls.Dispatch(syscall_numbers::kIoctl,
                        {ashmem_open.value, kAshMemGetProtMask, 0, 0, 0, 0},
                        cpu, main_thread);
  GuestSyscallResult ashmem_file_id =
      syscalls.Dispatch(syscall_numbers::kIoctl,
                        {ashmem_open.value, kAshMemGetFileId, 0, 0, 0, 0},
                        cpu, main_thread);
  char ashmem_name_text[257] = {};
  if (ashmem_get_name.error == 0) {
    memory.Read(buffer + 0x3500, ashmem_name_text, 256);
  }
  GuestSyscallResult ashmem_mapping = syscalls.Dispatch(
      syscall_numbers::kMmap,
      {0, 4096, PROT_READ | PROT_WRITE, 0x1, ashmem_open.value, 0}, cpu,
      main_thread);
  if (ashmem_mapping.error == 0) {
    memory.Write(ashmem_mapping.value, "ash", 3);
    syscalls.Dispatch(syscall_numbers::kMunmap,
                      {ashmem_mapping.value, 4096, 0, 0, 0, 0}, cpu,
                      main_thread);
  }
  GuestSyscallResult ashmem_remapping = syscalls.Dispatch(
      syscall_numbers::kMmap,
      {0, 4096, PROT_READ, 0x1, ashmem_open.value, 0}, cpu, main_thread);
  char ashmem_text[4] = {};
  if (ashmem_remapping.error == 0) {
    memory.Read(ashmem_remapping.value, ashmem_text, 3);
    syscalls.Dispatch(syscall_numbers::kMunmap,
                      {ashmem_remapping.value, 4096, 0, 0, 0, 0}, cpu,
                      main_thread);
  }
  if (ashmem_open.error == 0) {
    syscalls.Dispatch(syscall_numbers::kClose,
                      {ashmem_open.value, 0, 0, 0, 0, 0}, cpu, main_thread);
  }
  if (ashmem_open.error != 0 || ashmem_set_name.error != 0 ||
      ashmem_get_name.error != 0 || ashmem_set_size.error != 0 ||
      ashmem_get_size.value != 32768 || ashmem_set_prot.error != 0 ||
      ashmem_get_prot.value != PROT_READ || ashmem_file_id.error != 0 ||
      ashmem_mapping.error != 0 || ashmem_remapping.error != 0 ||
      std::string(ashmem_name_text) != "nestvm-test-ashmem" ||
      std::string(ashmem_text) != "ash") {
    std::cerr << "ashmem open=" << ashmem_open.error
              << " setName=" << ashmem_set_name.error
              << " getName=" << ashmem_get_name.error
              << " name=" << ashmem_name_text
              << " setSize=" << ashmem_set_size.error
              << " size=" << ashmem_get_size.value
              << " setProt=" << ashmem_set_prot.error
              << " prot=" << ashmem_get_prot.value
              << " fileId=" << ashmem_file_id.error
              << " map=" << ashmem_mapping.error
              << " remap=" << ashmem_remapping.error
              << " text=" << ashmem_text << "\n";
  }
  pass &= Check(ashmem_open.error == 0 && ashmem_set_name.error == 0 &&
                    ashmem_get_name.error == 0 &&
                    std::string(ashmem_name_text) == "nestvm-test-ashmem" &&
                    ashmem_set_size.error == 0 &&
                    ashmem_get_size.value == 32768 &&
                    ashmem_set_prot.error == 0 &&
                    ashmem_get_prot.value == PROT_READ &&
                    ashmem_file_id.error == 0 && ashmem_mapping.error == 0 &&
                    ashmem_remapping.error == 0 &&
                    std::string(ashmem_text) == "ash",
                "Guest /dev/ashmem keeps ioctl state and shared mappings");

  GuestSyscallResult full_open = syscalls.Dispatch(
      syscall_numbers::kOpenAt,
      {kAtFdcwd, WriteString(memory, "/dev/full"), O_RDWR, 0, 0, 0}, cpu,
      main_thread);
  GuestSyscallResult full_read = syscalls.Dispatch(
      syscall_numbers::kRead,
      {full_open.value, buffer + 0x3300, 16, 0, 0, 0}, cpu, main_thread);
  uint8_t full_bytes[16] = {};
  if (full_read.error == 0 && full_read.value == sizeof(full_bytes)) {
    memory.Read(buffer + 0x3300, full_bytes, sizeof(full_bytes));
  }
  memory.Write(buffer, "x", 1);
  GuestSyscallResult full_write = syscalls.Dispatch(
      syscall_numbers::kWrite, {full_open.value, buffer, 1, 0, 0, 0}, cpu,
      main_thread);
  GuestSyscallResult full_seek = syscalls.Dispatch(
      syscall_numbers::kLseek, {full_open.value, 0, SEEK_CUR, 0, 0, 0}, cpu,
      main_thread);
  GuestSyscallResult full_stat = syscalls.Dispatch(
      syscall_numbers::kFstat,
      {full_open.value, buffer + 0x3100, 0, 0, 0, 0}, cpu, main_thread);
  uint16_t full_mode = 0;
  memory.ReadU16(buffer + 0x3100 + 16, &full_mode);
  GuestSyscallResult tty_open = syscalls.Dispatch(
      syscall_numbers::kOpenAt,
      {kAtFdcwd, WriteString(memory, "/dev/tty"), O_RDWR, 0, 0, 0}, cpu,
      main_thread);
  if (full_open.error == 0) {
    syscalls.Dispatch(syscall_numbers::kClose,
                      {full_open.value, 0, 0, 0, 0, 0}, cpu, main_thread);
  }
  pass &= Check(full_open.error == 0 && full_read.error == 0 &&
                    full_read.value == sizeof(full_bytes) &&
                    std::all_of(std::begin(full_bytes), std::end(full_bytes),
                                [](uint8_t value) { return value == 0; }) &&
                    full_write.error == ENOSPC && full_seek.error == 0 &&
                    full_stat.error == 0 &&
                    (full_mode & S_IFMT) == S_IFCHR &&
                    tty_open.error == ENXIO,
                "Guest /dev/full and /dev/tty expose deterministic devices");

  GuestSyscallResult proc_poll_fd =
      open_guest("/proc/self/statm", kAtFdcwd, O_RDONLY);
  const uint64_t poll_input = buffer + 0x3600;
  memory.WriteU32(poll_input, static_cast<uint32_t>(proc_poll_fd.value));
  memory.WriteU16(poll_input + 4, POLLIN);
  GuestSyscallResult proc_poll = syscalls.Dispatch(
      syscall_numbers::kPoll, {poll_input, 1, 0, 0, 0, 0}, cpu, main_thread);
  uint16_t proc_poll_revents = 0;
  memory.ReadU16(poll_input + 6, &proc_poll_revents);
  GuestSyscallResult proc_fstatfs = syscalls.Dispatch(
      syscall_numbers::kFstatfs,
      {proc_poll_fd.value, buffer + 0x3680, 0, 0, 0, 0}, cpu, main_thread);
  GuestSyscallResult proc_fsync = syscalls.Dispatch(
      syscall_numbers::kFsync,
      {proc_poll_fd.value, 0, 0, 0, 0, 0}, cpu, main_thread);
  GuestSyscallResult proc_empty_readv = syscalls.Dispatch(
      syscall_numbers::kReadv,
      {proc_poll_fd.value, 0, 0, 0, 0, 0}, cpu, main_thread);
  uint64_t proc_filesystem_type = 0;
  memory.ReadU64(buffer + 0x3680, &proc_filesystem_type);
  GuestSyscallResult proc_epoll = syscalls.Dispatch(
      syscall_numbers::kEpollCreate1, {kGuestOCloexec, 0, 0, 0, 0, 0}, cpu,
      main_thread);
  const uint64_t proc_epoll_event = buffer + 0x3620;
  memory.WriteU32(proc_epoll_event, POLLIN);
  memory.WriteU64(proc_epoll_event + 4, 0x5678);
  GuestSyscallResult proc_epoll_add = syscalls.Dispatch(
      syscall_numbers::kEpollCtl,
      {proc_epoll.value, 1, proc_poll_fd.value, proc_epoll_event, 0, 0}, cpu,
      main_thread);
  GuestSyscallResult proc_epoll_wait = syscalls.Dispatch(
      syscall_numbers::kEpollPwait,
      {proc_epoll.value, buffer + 0x3640, 1, 0, 0, 0}, cpu, main_thread);
  uint32_t proc_epoll_events = 0;
  uint64_t proc_epoll_data = 0;
  memory.ReadU32(buffer + 0x3640, &proc_epoll_events);
  memory.ReadU64(buffer + 0x3644, &proc_epoll_data);
  GuestSyscallResult full_poll_fd =
      open_guest("/dev/full", kAtFdcwd, O_RDWR);
  memory.WriteU32(poll_input, static_cast<uint32_t>(full_poll_fd.value));
  memory.WriteU16(poll_input + 4, POLLIN | POLLOUT);
  GuestSyscallResult full_poll = syscalls.Dispatch(
      syscall_numbers::kPoll, {poll_input, 1, 0, 0, 0, 0}, cpu, main_thread);
  uint16_t full_poll_revents = 0;
  memory.ReadU16(poll_input + 6, &full_poll_revents);
  if (proc_epoll.error == 0) {
    syscalls.Dispatch(syscall_numbers::kClose,
                      {proc_epoll.value, 0, 0, 0, 0, 0}, cpu, main_thread);
  }
  if (proc_poll_fd.error == 0) {
    syscalls.Dispatch(syscall_numbers::kClose,
                      {proc_poll_fd.value, 0, 0, 0, 0, 0}, cpu, main_thread);
  }
  if (full_poll_fd.error == 0) {
    syscalls.Dispatch(syscall_numbers::kClose,
                      {full_poll_fd.value, 0, 0, 0, 0, 0}, cpu, main_thread);
  }
  pass &= Check(proc_poll_fd.error == 0 && proc_poll.error == 0 &&
                    proc_poll.value == 1 &&
                    (proc_poll_revents & POLLIN) != 0 &&
                    proc_epoll_add.error == 0 &&
                    proc_epoll_wait.error == 0 &&
                    proc_epoll_wait.value == 1 &&
                    (proc_epoll_events & POLLIN) != 0 &&
                    proc_epoll_data == 0x5678 && proc_fstatfs.error == 0 &&
                    proc_filesystem_type == 0x9fa0 &&
                    proc_empty_readv.error == 0 && proc_fsync.error == EINVAL &&
                    full_poll.value == 1 &&
                    (full_poll_revents & (POLLIN | POLLOUT)) ==
                        (POLLIN | POLLOUT),
                "Guest poll/epoll report virtual fd readiness counts");

  const uint64_t memfd_name = WriteString(memory, "nestvm-memfd-test");
  GuestSyscallResult memfd =
      syscalls.Dispatch(syscall_numbers::kMemfdCreate,
                        {memfd_name, 3, 0, 0, 0, 0}, cpu, main_thread);
  GuestSyscallResult memfd_cloexec =
      syscalls.Dispatch(syscall_numbers::kFcntl,
                        {memfd.value, kFcntlGetFd, 0, 0, 0, 0}, cpu,
                        main_thread);
  const uint64_t memfd_link_path =
      WriteString(memory, "/proc/self/fd/" + std::to_string(memfd.value));
  GuestSyscallResult memfd_link = syscalls.Dispatch(
      syscall_numbers::kReadlinkAt,
      {kAtFdcwd, memfd_link_path, buffer + 0x3900, 128, 0, 0}, cpu,
      main_thread);
  char memfd_link_text[129] = {};
  if (memfd_link.error == 0) {
    memory.Read(buffer + 0x3900, memfd_link_text,
                static_cast<size_t>(memfd_link.value));
  }
  GuestSyscallResult memfd_truncate =
      syscalls.Dispatch(syscall_numbers::kFtruncate,
                        {memfd.value, 8192, 0, 0, 0, 0}, cpu, main_thread);
  GuestSyscallResult memfd_mapping = syscalls.Dispatch(
      syscall_numbers::kMmap,
      {0, 4096, PROT_READ | PROT_WRITE, 0x1, memfd.value, 0}, cpu,
      main_thread);
  if (memfd_mapping.error == 0) {
    memory.Write(memfd_mapping.value, "mfd", 3);
    syscalls.Dispatch(syscall_numbers::kMunmap,
                      {memfd_mapping.value, 4096, 0, 0, 0, 0}, cpu,
                      main_thread);
  }
  GuestSyscallResult memfd_remapping = syscalls.Dispatch(
      syscall_numbers::kMmap,
      {0, 4096, PROT_READ, 0x1, memfd.value, 0}, cpu, main_thread);
  char memfd_text[4] = {};
  if (memfd_remapping.error == 0) {
    memory.Read(memfd_remapping.value, memfd_text, 3);
    syscalls.Dispatch(syscall_numbers::kMunmap,
                      {memfd_remapping.value, 4096, 0, 0, 0, 0}, cpu,
                      main_thread);
  }
  constexpr uint64_t kFAddSeals = 1033;
  constexpr uint64_t kFGetSeals = 1034;
  constexpr uint64_t kSealWrite = 0x8;
  GuestSyscallResult memfd_add_seal = syscalls.Dispatch(
      syscall_numbers::kFcntl,
      {memfd.value, kFAddSeals, kSealWrite, 0, 0, 0}, cpu, main_thread);
  GuestSyscallResult memfd_get_seals = syscalls.Dispatch(
      syscall_numbers::kFcntl,
      {memfd.value, kFGetSeals, 0, 0, 0, 0}, cpu, main_thread);
  memory.Write(buffer, "blocked", 7);
  GuestSyscallResult sealed_write = syscalls.Dispatch(
      syscall_numbers::kWrite, {memfd.value, buffer, 7, 0, 0, 0}, cpu,
      main_thread);
  GuestSyscallResult sealed_pwrite = syscalls.Dispatch(
      syscall_numbers::kPwrite, {memfd.value, buffer, 7, 0, 0, 0}, cpu,
      main_thread);
  GuestSyscallResult sealed_truncate = syscalls.Dispatch(
      syscall_numbers::kFtruncate, {memfd.value, 0, 0, 0, 0, 0}, cpu,
      main_thread);
  GuestSyscallResult sealed_mmap = syscalls.Dispatch(
      syscall_numbers::kMmap,
      {0, 4096, PROT_READ | PROT_WRITE, 0x1, memfd.value, 0}, cpu,
      main_thread);
  if (memfd.error == 0) {
    syscalls.Dispatch(syscall_numbers::kClose,
                      {memfd.value, 0, 0, 0, 0, 0}, cpu, main_thread);
  }
  pass &= Check(memfd.error == 0 && memfd_cloexec.value == 1 &&
                    memfd_link.error == 0 &&
                    std::string(memfd_link_text) ==
                        "/memfd:nestvm-memfd-test (deleted)" &&
                    memfd_truncate.error == 0 && memfd_mapping.error == 0 &&
                    memfd_remapping.error == 0 &&
                    std::string(memfd_text) == "mfd" &&
                    memfd_add_seal.error == 0 &&
                    memfd_get_seals.value == kSealWrite &&
                    sealed_write.error == EPERM &&
                    sealed_pwrite.error == EPERM &&
                    sealed_truncate.error == EPERM &&
                    sealed_mmap.error == EPERM,
                "Guest memfd_create preserves name, CLOEXEC and shared maps");

  constexpr uint32_t kGuestEpollIn = 0x001;
  GuestSyscallResult epoll = syscalls.Dispatch(
      syscall_numbers::kEpollCreate1,
      {kGuestOCloexec, 0, 0, 0, 0, 0}, cpu, main_thread);
  const uint64_t epoll_event = buffer + 0x2800;
  const uint64_t epoll_events = buffer + 0x2840;
  memory.WriteU32(epoll_event, kGuestEpollIn);
  memory.WriteU64(epoll_event + 4, 0x1234);
  GuestSyscallResult epoll_add = syscalls.Dispatch(
      syscall_numbers::kEpollCtl,
      {epoll.value, 1, read_fd, epoll_event, 0, 0}, cpu, main_thread);
  syscalls.Dispatch(syscall_numbers::kWrite,
                    {write_fd, buffer, 1, 0, 0, 0}, cpu, main_thread);
  const uint64_t epoll_pwait2_timeout = buffer + 0x2e00;
  memory.WriteU64(epoll_pwait2_timeout, 0);
  memory.WriteU64(epoll_pwait2_timeout + 8, 100000000);
  GuestSyscallResult epoll_pwait2 = syscalls.Dispatch(
      syscall_numbers::kEpollPwait2,
      {epoll.value, epoll_events, 1, epoll_pwait2_timeout, 0, 0}, cpu,
      main_thread);
  GuestSyscallResult epoll_pwait2_sigmask = syscalls.Dispatch(
      syscall_numbers::kEpollPwait2,
      {epoll.value, epoll_events, 1, epoll_pwait2_timeout,
       buffer + 0x2e40, 0},
      cpu, main_thread);
  GuestSyscallResult epoll_waited = syscalls.Dispatch(
      syscall_numbers::kEpollPwait,
      {epoll.value, epoll_events, 1, 100, 0, 0}, cpu, main_thread);
  uint32_t epoll_result_events = 0;
  uint64_t epoll_first_data = 0;
  memory.ReadU32(epoll_events, &epoll_result_events);
  memory.ReadU64(epoll_events + 4, &epoll_first_data);
  memory.WriteU64(epoll_event + 4, 0x5678);
  GuestSyscallResult epoll_mod = syscalls.Dispatch(
      syscall_numbers::kEpollCtl,
      {epoll.value, 2, read_fd, epoll_event, 0, 0}, cpu, main_thread);
  syscalls.Dispatch(syscall_numbers::kRead,
                    {read_fd, buffer + 0x2880, 1, 0, 0, 0}, cpu,
                    main_thread);
  syscalls.Dispatch(syscall_numbers::kWrite,
                    {write_fd, buffer, 1, 0, 0, 0}, cpu, main_thread);
  GuestSyscallResult epoll_waited_mod = syscalls.Dispatch(
      syscall_numbers::kEpollPwait,
      {epoll.value, epoll_events, 1, 100, 0, 0}, cpu, main_thread);
  uint64_t epoll_mod_data = 0;
  memory.ReadU64(epoll_events + 4, &epoll_mod_data);
  GuestSyscallResult epoll_del = syscalls.Dispatch(
      syscall_numbers::kEpollCtl,
      {epoll.value, 3, read_fd, 0, 0, 0}, cpu, main_thread);
  GuestSyscallResult epoll_empty = syscalls.Dispatch(
      syscall_numbers::kEpollPwait,
      {epoll.value, epoll_events, 1, 0, 0, 0}, cpu, main_thread);
  const uint64_t guest_read_set = buffer + 0x2900;
  const uint64_t guest_timeout = buffer + 0x2980;
  for (size_t offset = 0; offset < 128; offset += 8) {
    memory.WriteU64(guest_read_set + offset, 0);
  }
  const uint64_t read_byte = read_fd / 8;
  uint8_t read_mask = 0;
  memory.ReadU8(guest_read_set + read_byte, &read_mask);
  read_mask |= static_cast<uint8_t>(1u << (read_fd % 8));
  memory.WriteU8(guest_read_set + read_byte, read_mask);
  memory.WriteU64(guest_timeout, 0);
  memory.WriteU64(guest_timeout + 8, 100000000);
  GuestSyscallResult pselected = syscalls.Dispatch(
      syscall_numbers::kPselect6,
      {static_cast<uint64_t>(read_fd) + 1, guest_read_set, 0, 0, guest_timeout,
       0},
      cpu, main_thread);
  memory.ReadU8(guest_read_set + read_byte, &read_mask);
  GuestSyscallResult event_fd = syscalls.Dispatch(
      syscall_numbers::kEventFd2,
      {0, kGuestONonblock | kGuestOCloexec, 0, 0, 0, 0}, cpu,
      main_thread);
  const uint64_t event_value = buffer + 0x2a00;
  GuestSyscallResult empty_event_read = syscalls.Dispatch(
      syscall_numbers::kRead,
      {event_fd.value, event_value, 8, 0, 0, 0}, cpu, main_thread);
  memory.WriteU64(event_value, 5);
  GuestSyscallResult event_write = syscalls.Dispatch(
      syscall_numbers::kWrite,
      {event_fd.value, event_value, 8, 0, 0, 0}, cpu, main_thread);
  for (size_t offset = 0; offset < 128; offset += 8) {
    memory.WriteU64(guest_read_set + offset, 0);
  }
  const uint64_t event_byte = event_fd.value / 8;
  uint8_t event_mask = static_cast<uint8_t>(
      1u << (event_fd.value % 8));
  memory.WriteU8(guest_read_set + event_byte, event_mask);
  GuestSyscallResult event_selected = syscalls.Dispatch(
      syscall_numbers::kPselect6,
      {event_fd.value + 1, guest_read_set, 0, 0, guest_timeout, 0}, cpu,
      main_thread);
  GuestSyscallResult event_read = syscalls.Dispatch(
      syscall_numbers::kRead,
      {event_fd.value, event_value, 8, 0, 0, 0}, cpu, main_thread);
  uint64_t event_counter = 0;
  memory.ReadU64(event_value, &event_counter);
  pass &= Check(
      event_fd.error == 0 && empty_event_read.error == EAGAIN &&
          event_write.error == 0 && event_write.value == 8 &&
          event_selected.value == 1 && event_read.error == 0 &&
          event_read.value == 8 && event_counter == 5,
      "Guest eventfd supports nonblock, counter and pselect readiness");
  if (event_fd.error == 0) {
    syscalls.Dispatch(syscall_numbers::kClose,
                      {event_fd.value, 0, 0, 0, 0, 0}, cpu, main_thread);
  }
  GuestSyscallResult timer_fd = syscalls.Dispatch(
      syscall_numbers::kTimerFdCreate,
      {1, kGuestONonblock | kGuestOCloexec, 0, 0, 0, 0}, cpu,
      main_thread);
  const uint64_t timer_spec = buffer + 0x2b00;
  const uint64_t timer_old = buffer + 0x2b40;
  const uint64_t timer_read_value = buffer + 0x2b80;
  memory.WriteU64(timer_spec, 0);
  memory.WriteU64(timer_spec + 8, 0);
  memory.WriteU64(timer_spec + 16, 0);
  memory.WriteU64(timer_spec + 24, 10000000);
  GuestSyscallResult timer_set = syscalls.Dispatch(
      syscall_numbers::kTimerFdSettime,
      {timer_fd.value, 0, timer_spec, timer_old, 0, 0}, cpu, main_thread);
  GuestSyscallResult timer_empty = syscalls.Dispatch(
      syscall_numbers::kRead,
      {timer_fd.value, timer_read_value, 8, 0, 0, 0}, cpu, main_thread);
  for (size_t offset = 0; offset < 128; offset += 8) {
    memory.WriteU64(guest_read_set + offset, 0);
  }
  const uint64_t timer_byte = timer_fd.value / 8;
  const uint8_t timer_mask = static_cast<uint8_t>(
      1u << (timer_fd.value % 8));
  memory.WriteU8(guest_read_set + timer_byte, timer_mask);
  memory.WriteU64(guest_timeout, 0);
  memory.WriteU64(guest_timeout + 8, 100000000);
  GuestSyscallResult timer_selected = syscalls.Dispatch(
      syscall_numbers::kPselect6,
      {timer_fd.value + 1, guest_read_set, 0, 0, guest_timeout, 0}, cpu,
      main_thread);
  GuestSyscallResult timer_read = syscalls.Dispatch(
      syscall_numbers::kRead,
      {timer_fd.value, timer_read_value, 8, 0, 0, 0}, cpu, main_thread);
  uint64_t timer_expirations = 0;
  memory.ReadU64(timer_read_value, &timer_expirations);
  GuestSyscallResult timer_get =
      syscalls.Dispatch(syscall_numbers::kTimerFdGettime,
                        {timer_fd.value, timer_old, 0, 0, 0, 0}, cpu,
                        main_thread);
  pass &= Check(timer_fd.error == 0 && timer_set.error == 0 &&
                    timer_empty.error == EAGAIN && timer_selected.value == 1 &&
                    timer_read.value == 8 && timer_expirations >= 1 &&
                    timer_get.error == 0,
                "Guest timerfd deadline drives pselect and read");
  if (timer_fd.error == 0) {
    syscalls.Dispatch(syscall_numbers::kClose,
                      {timer_fd.value, 0, 0, 0, 0, 0}, cpu, main_thread);
  }
  const uint64_t signal_mask = buffer + 0x2d00;
  const uint64_t signal_info = buffer + 0x2d40;
  memory.WriteU64(signal_mask, uint64_t{1} << 9);
  GuestSyscallResult signal_fd = syscalls.Dispatch(
      syscall_numbers::kSignalFd4,
      {UINT64_MAX, signal_mask, kGuestONonblock | kGuestOCloexec, 0, 0, 0},
      cpu, main_thread);
  cpu.context().x[0] = 0;
  cpu.context().x[1] = signal_mask;
  std::string signal_error;
  signals.HandleExternal("sigprocmask", cpu, &signal_error);
  GuestSyscallResult empty_signal_read = syscalls.Dispatch(
      syscall_numbers::kRead,
      {signal_fd.value, signal_info, 128, 0, 0, 0}, cpu, main_thread);
  cpu.context().x[0] = 10;
  signals.HandleExternal("raise", cpu, &signal_error);
  GuestSyscallResult signal_read = syscalls.Dispatch(
      syscall_numbers::kRead,
      {signal_fd.value, signal_info, 128, 0, 0, 0}, cpu, main_thread);
  uint32_t signal_info_number = 0;
  memory.ReadU32(signal_info, &signal_info_number);
  cpu.context().x[0] = 1;
  cpu.context().x[1] = signal_mask;
  signals.HandleExternal("sigprocmask", cpu, &signal_error);
  if (signal_fd.error != 0 || empty_signal_read.error != EAGAIN ||
      signal_read.error != 0 || signal_read.value != 128 ||
      signal_info_number != 10) {
    std::cerr << "signalfd: create=" << signal_fd.error
              << " empty=" << empty_signal_read.error
              << " read=" << signal_read.error << "/"
              << signal_read.value << " signo=" << signal_info_number
              << " signal_error=" << signal_error << "\n";
  }
  pass &= Check(signal_fd.error == 0 &&
                    empty_signal_read.error == EAGAIN &&
                    signal_read.error == 0 && signal_read.value == 128 &&
                    signal_info_number == 10,
                "Guest signalfd reads pending signal info");
  if (signal_fd.error == 0) {
    syscalls.Dispatch(syscall_numbers::kClose,
                      {signal_fd.value, 0, 0, 0, 0, 0}, cpu, main_thread);
  }
  syscalls.Dispatch(syscall_numbers::kRead,
                    {read_fd, buffer + 0x2c00, 1, 0, 0, 0}, cpu,
                    main_thread);
  constexpr uint32_t kGuestEpollEdge = 0x80000000u;
  memory.WriteU32(epoll_event, kGuestEpollIn | kGuestEpollEdge);
  memory.WriteU64(epoll_event + 4, 0x9abc);
  GuestSyscallResult edge_add = syscalls.Dispatch(
      syscall_numbers::kEpollCtl,
      {epoll.value, 1, read_fd, epoll_event, 0, 0}, cpu, main_thread);
  syscalls.Dispatch(syscall_numbers::kWrite,
                    {write_fd, buffer, 1, 0, 0, 0}, cpu, main_thread);
  GuestSyscallResult edge_first = syscalls.Dispatch(
      syscall_numbers::kEpollPwait,
      {epoll.value, epoll_events, 1, 100, 0, 0}, cpu, main_thread);
  GuestSyscallResult edge_duplicate = syscalls.Dispatch(
      syscall_numbers::kEpollPwait,
      {epoll.value, epoll_events, 1, 0, 0, 0}, cpu, main_thread);
  syscalls.Dispatch(syscall_numbers::kRead,
                    {read_fd, buffer + 0x2c08, 1, 0, 0, 0}, cpu,
                    main_thread);
  GuestSyscallResult edge_drained = syscalls.Dispatch(
      syscall_numbers::kEpollPwait,
      {epoll.value, epoll_events, 1, 0, 0, 0}, cpu, main_thread);
  syscalls.Dispatch(syscall_numbers::kWrite,
                    {write_fd, buffer, 1, 0, 0, 0}, cpu, main_thread);
  GuestSyscallResult edge_retriggered = syscalls.Dispatch(
      syscall_numbers::kEpollPwait,
      {epoll.value, epoll_events, 1, 100, 0, 0}, cpu, main_thread);
  GuestSyscallResult edge_del = syscalls.Dispatch(
      syscall_numbers::kEpollCtl,
      {epoll.value, 3, read_fd, 0, 0, 0}, cpu, main_thread);
  const bool epoll_ok =
      epoll.error == 0 && epoll_add.error == 0 &&
                    epoll_pwait2.error == 0 && epoll_pwait2.value == 1 &&
                    epoll_pwait2_sigmask.error == ENOTSUP &&
                    epoll_waited.value == 1 &&
                    (epoll_result_events & kGuestEpollIn) != 0 &&
                    epoll_first_data == 0x1234 && epoll_mod.error == 0 &&
                    epoll_waited_mod.value == 1 &&
                    epoll_mod_data == 0x5678 && epoll_del.error == 0 &&
                    epoll_empty.value == 0 && pselected.value == 1 &&
                    edge_add.error == 0 && edge_first.value == 1 &&
                    edge_duplicate.value == 0 && edge_drained.value == 0 &&
                    edge_retriggered.value == 1 && edge_del.error == 0 &&
                    (read_mask & static_cast<uint8_t>(1u << (read_fd % 8))) !=
                        0;
  if (!epoll_ok) {
    std::cerr << "epoll: create=" << epoll.error
              << " add=" << epoll_add.error
              << " wait=" << epoll_waited.value
              << " events=0x" << std::hex << epoll_result_events
              << " data=0x" << epoll_first_data
              << " mod=" << std::dec << epoll_mod.error
              << " wait_mod=" << epoll_waited_mod.value
              << " data_mod=0x" << std::hex << epoll_mod_data
              << " del=" << std::dec << epoll_del.error
              << " empty=" << epoll_empty.value
              << " pselect=" << pselected.value
              << " edge_add=" << edge_add.error
              << " edge_first=" << edge_first.value
              << " edge_duplicate=" << edge_duplicate.value
              << " edge_drained=" << edge_drained.value
              << " edge_retriggered=" << edge_retriggered.value
              << " edge_del=" << edge_del.error
              << " read_mask=0x" << static_cast<unsigned>(read_mask) << "\n";
  }
  pass &= Check(epoll_ok,
                "Guest epoll/pselect use virtual fd readiness");
  if (epoll.error == 0) {
    syscalls.Dispatch(syscall_numbers::kClose,
                      {epoll.value, 0, 0, 0, 0, 0}, cpu, main_thread);
  }
  syscalls.Dispatch(syscall_numbers::kClose,
                    {read_fd, 0, 0, 0, 0, 0}, cpu, main_thread);
  syscalls.Dispatch(syscall_numbers::kClose,
                    {write_fd, 0, 0, 0, 0, 0}, cpu, main_thread);

  const uint64_t directory_path = WriteString(memory, "/tmp");
  GuestSyscallResult directory = syscalls.Dispatch(
      syscall_numbers::kOpenAt,
      {kAtFdcwd, directory_path, O_RDONLY | O_DIRECTORY, 0, 0, 0},
      cpu, main_thread);
  GuestSyscallResult entries = syscalls.Dispatch(
      syscall_numbers::kGetdents64,
      {directory.value, buffer + 0x800, 4096, 0, 0, 0}, cpu, main_thread);
  pass &= Check(directory.error == 0 && entries.error == 0 &&
                    entries.value >= 19,
                "Guest getdents64 returns Linux dirent64 records");
  syscalls.Dispatch(syscall_numbers::kClose,
                    {directory.value, 0, 0, 0, 0, 0}, cpu, main_thread);

  GuestSyscallResult server = syscalls.Dispatch(
      syscall_numbers::kSocket,
      {AF_INET, SOCK_STREAM | kGuestSockNonblock | kGuestSockCloexec, 0, 0, 0,
       0},
      cpu, main_thread);
  GuestSyscallResult client = syscalls.Dispatch(
      syscall_numbers::kSocket,
      {AF_INET, SOCK_STREAM, 0, 0, 0, 0}, cpu, main_thread);
  const uint64_t server_link_path = WriteString(
      memory, "/proc/self/fd/" + std::to_string(server.value));
  GuestSyscallResult server_link = syscalls.Dispatch(
      syscall_numbers::kReadlinkAt,
      {kAtFdcwd, server_link_path, buffer + 0x1500, 128, 0, 0}, cpu,
      main_thread);
  char server_link_text[129] = {};
  if (server_link.error == 0) {
    memory.Read(buffer + 0x1500, server_link_text,
                static_cast<size_t>(server_link.value));
  }
  GuestSyscallResult server_cloexec = syscalls.Dispatch(
      syscall_numbers::kFcntl,
      {server.value, kFcntlGetFd, 0, 0, 0, 0}, cpu, main_thread);
  GuestSyscallResult server_flags = syscalls.Dispatch(
      syscall_numbers::kFcntl,
      {server.value, kFcntlGetFl, 0, 0, 0, 0}, cpu, main_thread);
  pass &= Check(server.error == 0 && server_cloexec.value == 1 &&
                    (server_flags.value & kGuestONonblock) != 0 &&
                    std::string(server_link_text) ==
                        "socket:[" + std::to_string(server.value) + "]",
                "Guest socket preserves flags and exposes a Guest socket link");
  syscalls.Dispatch(syscall_numbers::kFcntl,
                    {server.value, kFcntlSetFl, 0, 0, 0, 0}, cpu,
                    main_thread);
  const uint64_t address_output = buffer + 0x1000;
  const uint64_t address_length = buffer + 0x1080;
  sockaddr_in address{};
  address.sin_family = AF_INET;
  address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  memory.Write(address_output, &address, sizeof(address));
  memory.WriteU32(address_length, sizeof(address));
  GuestSyscallResult bound = syscalls.Dispatch(
      syscall_numbers::kBind,
      {server.value, address_output, sizeof(address), 0, 0, 0}, cpu,
      main_thread);
  GuestSyscallResult listening = syscalls.Dispatch(
      syscall_numbers::kListen,
      {server.value, 1, 0, 0, 0, 0}, cpu, main_thread);
  GuestSyscallResult socket_name = syscalls.Dispatch(
      syscall_numbers::kGetsockname,
      {server.value, address_output, address_length, 0, 0, 0}, cpu,
      main_thread);
  GuestSyscallResult connected = syscalls.Dispatch(
      syscall_numbers::kConnect,
      {client.value, address_output, sizeof(address), 0, 0, 0}, cpu,
      main_thread);
  const uint64_t poll_fds = buffer + 0x1600;
  memory.WriteU32(poll_fds, static_cast<uint32_t>(server.value));
  memory.WriteU16(poll_fds + 4, POLLIN);
  memory.WriteU16(poll_fds + 6, 0);
  memory.WriteU32(poll_fds + 8, static_cast<uint32_t>(client.value));
  memory.WriteU16(poll_fds + 12, POLLOUT);
  memory.WriteU16(poll_fds + 14, 0);
  GuestSyscallResult polled = syscalls.Dispatch(
      syscall_numbers::kPoll, {poll_fds, 2, 100, 0, 0, 0}, cpu,
      main_thread);
  uint16_t server_revents = 0;
  uint16_t client_revents = 0;
  memory.ReadU16(poll_fds + 6, &server_revents);
  memory.ReadU16(poll_fds + 14, &client_revents);
  GuestSyscallResult accepted = syscalls.Dispatch(
      syscall_numbers::kAccept4,
      {server.value, 0, 0, kGuestONonblock | kGuestOCloexec, 0, 0}, cpu,
      main_thread);
  const uint64_t accepted_link_path = WriteString(
      memory, "/proc/self/fd/" + std::to_string(accepted.value));
  GuestSyscallResult accepted_link = syscalls.Dispatch(
      syscall_numbers::kReadlinkAt,
      {kAtFdcwd, accepted_link_path, buffer + 0x1580, 128, 0, 0}, cpu,
      main_thread);
  char accepted_link_text[129] = {};
  if (accepted_link.error == 0) {
    memory.Read(buffer + 0x1580, accepted_link_text,
                static_cast<size_t>(accepted_link.value));
  }
  GuestSyscallResult accepted_cloexec = syscalls.Dispatch(
      syscall_numbers::kFcntl,
      {accepted.value, kFcntlGetFd, 0, 0, 0, 0}, cpu, main_thread);
  GuestSyscallResult accepted_flags = syscalls.Dispatch(
      syscall_numbers::kFcntl,
      {accepted.value, kFcntlGetFl, 0, 0, 0, 0}, cpu, main_thread);
  if (server.error != 0 || client.error != 0 || bound.error != 0 ||
      listening.error != 0 || socket_name.error != 0 ||
      connected.error != 0 || polled.error != 0 || accepted.error != 0) {
    std::cerr << "network: server=" << server.error
              << " client=" << client.error << " bind=" << bound.error
              << " listen=" << listening.error
              << " name=" << socket_name.error
              << " connect=" << connected.error
              << " poll=" << polled.error << "/" << polled.value
              << " server_events=0x" << std::hex << server_revents
              << " client_events=0x" << client_revents << std::dec
              << " accept=" << accepted.error << "\n";
  }
  if (polled.error != 0 || polled.value < 1 ||
      (client_revents & POLLOUT) == 0 ||
      accepted_cloexec.value != 1 ||
      (accepted_flags.value & kGuestONonblock) == 0) {
    std::cerr << "network flags: poll=" << polled.value
              << " server_events=0x" << std::hex << server_revents
              << " client_events=0x" << client_revents
              << " accepted_cloexec=" << std::dec << accepted_cloexec.value
              << " accepted_flags=0x" << std::hex << accepted_flags.value
              << " link=" << accepted_link_text << "\n";
  }
  pass &= Check(server.error == 0 && client.error == 0 &&
                    bound.error == 0 && listening.error == 0 &&
                    socket_name.error == 0 && connected.error == 0 &&
                    polled.error == 0 && polled.value >= 1 &&
                    (client_revents & POLLOUT) != 0 &&
                    accepted.error == 0 && accepted_cloexec.value == 1 &&
                    (accepted_flags.value & kGuestONonblock) != 0 &&
                    std::string(accepted_link_text) ==
                        "socket:[" + std::to_string(accepted.value) + "]",
                "Guest IPv4 loopback bind/listen/connect/accept works");
  syscalls.Dispatch(syscall_numbers::kFcntl,
                    {accepted.value, kFcntlSetFl, 0, 0, 0, 0}, cpu,
                    main_thread);
  memory.Write(buffer, "hi", 2);
  GuestSyscallResult sent_data = syscalls.Dispatch(
      syscall_numbers::kSendto,
      {client.value, buffer, 2, 0, 0, 0}, cpu, main_thread);
  GuestSyscallResult received_data = syscalls.Dispatch(
      syscall_numbers::kRecvfrom,
      {accepted.value, buffer + 0x1680, 2, 0, 0, 0}, cpu, main_thread);
  char received_text[3] = {};
  if (received_data.error == 0 && received_data.value == 2) {
    memory.Read(buffer + 0x1680, received_text, 2);
  }
  pass &= Check(sent_data.error == 0 && sent_data.value == 2 &&
                    received_data.error == 0 &&
                    received_data.value == 2 &&
                    std::string(received_text) == "hi",
                "Guest socket send/recv routes through the Guest FD table");

  const uint64_t message = buffer + 0x2200;
  const uint64_t message_iov = buffer + 0x2240;
  const uint64_t send_part_a = buffer + 0x2300;
  const uint64_t send_part_b = buffer + 0x2310;
  memory.Write(send_part_a, "ab", 2);
  memory.Write(send_part_b, "cd", 2);
  memory.WriteU64(message_iov, send_part_a);
  memory.WriteU64(message_iov + 8, 2);
  memory.WriteU64(message_iov + 16, send_part_b);
  memory.WriteU64(message_iov + 24, 2);
  memory.WriteU64(message, 0);
  memory.WriteU32(message + 8, 0);
  memory.WriteU64(message + 16, message_iov);
  memory.WriteU64(message + 24, 2);
  memory.WriteU64(message + 32, 0);
  memory.WriteU64(message + 40, 0);
  memory.WriteU32(message + 48, 0);
  GuestSyscallResult sent_message = syscalls.Dispatch(
      syscall_numbers::kSendmsg,
      {client.value, message, 0, 0, 0, 0}, cpu, main_thread);
  const uint64_t receive_start = buffer + 0x2380;
  memory.WriteU64(message_iov, receive_start);
  memory.WriteU64(message_iov + 8, 2);
  memory.WriteU64(message_iov + 16, receive_start + 2);
  memory.WriteU64(message_iov + 24, 2);
  GuestSyscallResult received_message = syscalls.Dispatch(
      syscall_numbers::kRecvmsg,
      {accepted.value, message, 0, 0, 0, 0}, cpu, main_thread);
  char gathered[5] = {};
  memory.Read(receive_start, gathered, 4);
  pass &= Check(sent_message.error == 0 && sent_message.value == 4 &&
                    received_message.error == 0 &&
                    received_message.value == 4 &&
                    std::string(gathered) == "abcd",
                "Guest sendmsg/recvmsg perform scatter-gather I/O");

  const uint64_t mmsg = buffer + 0x3000;
  const uint64_t mmsg_iov = buffer + 0x3080;
  memory.WriteU64(mmsg_iov, buffer + 0x30a0);
  memory.WriteU64(mmsg_iov + 8, 1);
  memory.WriteU64(mmsg_iov + 16, buffer + 0x30b0);
  memory.WriteU64(mmsg_iov + 24, 1);
  memory.Write(buffer + 0x30a0, "A", 1);
  memory.Write(buffer + 0x30b0, "B", 1);
  for (size_t index = 0; index < 2; ++index) {
    const uint64_t message_base = mmsg + index * 64;
    memory.WriteU64(message_base, 0);
    memory.WriteU32(message_base + 8, 0);
    memory.WriteU64(message_base + 16, mmsg_iov + index * 16);
    memory.WriteU64(message_base + 24, 1);
    memory.WriteU64(message_base + 32, 0);
    memory.WriteU64(message_base + 40, 0);
    memory.WriteU32(message_base + 48, 0);
    memory.WriteU32(message_base + 56, 0);
  }
  GuestSyscallResult sent_mmessages = syscalls.Dispatch(
      syscall_numbers::kSendmmsg,
      {client.value, mmsg, 2, 0, 0, 0}, cpu, main_thread);
  memory.WriteU64(mmsg_iov, buffer + 0x30c0);
  memory.WriteU64(mmsg_iov + 8, 1);
  memory.WriteU64(mmsg_iov + 16, buffer + 0x30d0);
  memory.WriteU64(mmsg_iov + 24, 1);
  GuestSyscallResult received_mmessages = syscalls.Dispatch(
      syscall_numbers::kRecvmmsg,
      {accepted.value, mmsg, 2, 0, 0, 0}, cpu, main_thread);
  char batch_a = 0;
  char batch_b = 0;
  uint32_t batch_len_a = 0;
  uint32_t batch_len_b = 0;
  memory.ReadU8(buffer + 0x30c0, reinterpret_cast<uint8_t*>(&batch_a));
  memory.ReadU8(buffer + 0x30d0, reinterpret_cast<uint8_t*>(&batch_b));
  memory.ReadU32(mmsg + 56, &batch_len_a);
  memory.ReadU32(mmsg + 64 + 56, &batch_len_b);
  pass &= Check(sent_mmessages.error == 0 &&
                    sent_mmessages.value == 2 &&
                    received_mmessages.error == 0 &&
                    received_mmessages.value == 2 && batch_len_a == 1 &&
                    batch_len_b == 1 && batch_a == 'A' && batch_b == 'B',
                "Guest sendmmsg/recvmmsg process message vectors");

  const uint64_t socket_pair_output = buffer + 0x2400;
  GuestSyscallResult rights_pair = syscalls.Dispatch(
      syscall_numbers::kSocketPair,
      {AF_UNIX, SOCK_STREAM, 0, socket_pair_output, 0, 0}, cpu,
      main_thread);
  uint32_t rights_send_fd = 0;
  uint32_t rights_recv_fd = 0;
  memory.ReadU32(socket_pair_output, &rights_send_fd);
  memory.ReadU32(socket_pair_output + 4, &rights_recv_fd);
  const uint64_t rights_control = buffer + 0x2440;
  memory.WriteU64(rights_control, 20);
  memory.WriteU32(rights_control + 8, 1);
  memory.WriteU32(rights_control + 12, 1);
  memory.WriteU32(rights_control + 16, static_cast<uint32_t>(opened.value));
  const uint64_t rights_data = buffer + 0x2480;
  memory.Write(rights_data, "r", 1);
  memory.WriteU64(message_iov, rights_data);
  memory.WriteU64(message_iov + 8, 1);
  memory.WriteU64(message, 0);
  memory.WriteU32(message + 8, 0);
  memory.WriteU64(message + 16, message_iov);
  memory.WriteU64(message + 24, 1);
  memory.WriteU64(message + 32, rights_control);
  memory.WriteU64(message + 40, 24);
  GuestSyscallResult sent_rights = syscalls.Dispatch(
      syscall_numbers::kSendmsg,
      {rights_send_fd, message, 0, 0, 0, 0}, cpu, main_thread);
  const uint64_t received_control = buffer + 0x24c0;
  memory.WriteU64(message_iov, rights_data + 1);
  memory.WriteU64(message_iov + 8, 1);
  memory.WriteU64(message + 32, received_control);
  memory.WriteU64(message + 40, 64);
  GuestSyscallResult received_rights = syscalls.Dispatch(
      syscall_numbers::kRecvmsg,
      {rights_recv_fd, message, 0, 0, 0, 0}, cpu, main_thread);
  uint64_t received_control_length = 0;
  uint32_t received_guest_fd = 0;
  memory.ReadU64(message + 40, &received_control_length);
  if (received_control_length >= 20) {
    memory.ReadU32(received_control + 16, &received_guest_fd);
  }
  GuestSyscallResult received_rights_read;
  char received_rights_text[4] = {};
  if (received_rights.error == 0 && received_guest_fd != 0) {
    received_rights_read = syscalls.Dispatch(
        syscall_numbers::kPread,
        {received_guest_fd, buffer + 0x2520, 3, 0, 0, 0}, cpu,
        main_thread);
    memory.Read(buffer + 0x2520, received_rights_text, 3);
  }
  pass &= Check(rights_pair.error == 0 && sent_rights.error == 0 &&
                    sent_rights.value == 1 && received_rights.error == 0 &&
                    received_rights.value == 1 &&
                    received_control_length >= 20 && received_guest_fd != 0 &&
                    received_guest_fd != opened.value &&
                    received_rights_read.value == 3 &&
                    std::string(received_rights_text) == "zbc",
                "Guest sendmsg/recvmsg translate SCM_RIGHTS guest fds");
  if (received_guest_fd != 0) {
    syscalls.Dispatch(syscall_numbers::kClose,
                      {received_guest_fd, 0, 0, 0, 0, 0}, cpu,
                      main_thread);
  }
  if (memfd_add_seal.error != 0 || memfd_get_seals.value != kSealWrite ||
      sealed_write.error != EPERM || sealed_pwrite.error != EPERM ||
      sealed_truncate.error != EPERM || sealed_mmap.error != EPERM) {
    std::cerr << "memfd seals add=" << memfd_add_seal.error
              << " get=" << memfd_get_seals.value
              << " write=" << sealed_write.error
              << " pwrite=" << sealed_pwrite.error
              << " truncate=" << sealed_truncate.error
              << " mmap=" << sealed_mmap.error << "\n";
  }
  if (rights_pair.error == 0) {
    syscalls.Dispatch(syscall_numbers::kClose,
                      {rights_send_fd, 0, 0, 0, 0, 0}, cpu, main_thread);
    syscalls.Dispatch(syscall_numbers::kClose,
                      {rights_recv_fd, 0, 0, 0, 0, 0}, cpu, main_thread);
  }
  syscalls.Dispatch(syscall_numbers::kClose,
                    {accepted.value, 0, 0, 0, 0, 0}, cpu, main_thread);
  syscalls.Dispatch(syscall_numbers::kClose,
                    {client.value, 0, 0, 0, 0, 0}, cpu, main_thread);
  syscalls.Dispatch(syscall_numbers::kClose,
                    {server.value, 0, 0, 0, 0, 0}, cpu, main_thread);

  GuestSyscallResult clock = syscalls.Dispatch(
      syscall_numbers::kClockGettime, {0, buffer + 0x380, 0, 0, 0, 0},
      cpu, main_thread);
  GuestSyscallResult random = syscalls.Dispatch(
      syscall_numbers::kGetrandom, {buffer + 0x3A0, 16, 0, 0, 0, 0},
      cpu, main_thread);
  pass &= Check(clock.error == 0 && random.error == 0 && random.value == 16,
                "Guest clock_gettime and getrandom use AArch64 syscall ABI");

  const uint64_t clock_resolution = buffer + 0x3c00;
  GuestSyscallResult clock_getres = syscalls.Dispatch(
      syscall_numbers::kClockGetres,
      {1, clock_resolution, 0, 0, 0, 0}, cpu, main_thread);
  uint64_t clock_resolution_nsec = 0;
  memory.ReadU64(clock_resolution + 8, &clock_resolution_nsec);
  GuestSyscallResult clock_getres_bad_clock = syscalls.Dispatch(
      syscall_numbers::kClockGetres,
      {7, clock_resolution, 0, 0, 0, 0}, cpu, main_thread);
  const uint64_t clock_sleep_request = buffer + 0x3c20;
  const uint64_t clock_sleep_remain = buffer + 0x3c40;
  memory.WriteU64(clock_sleep_request, 0);
  memory.WriteU64(clock_sleep_request + 8, 1000000);
  GuestSyscallResult clock_nanosleep = syscalls.Dispatch(
      syscall_numbers::kClockNanosleep,
      {1, 0, clock_sleep_request, clock_sleep_remain, 0, 0}, cpu,
      main_thread);
  uint64_t clock_sleep_remainder = 1;
  memory.ReadU64(clock_sleep_remain, &clock_sleep_remainder);
  GuestSyscallResult clock_nanosleep_bad_flags = syscalls.Dispatch(
      syscall_numbers::kClockNanosleep,
      {1, 2, clock_sleep_request, 0, 0, 0}, cpu, main_thread);
  const uint64_t clock_now = buffer + 0x3d00;
  const uint64_t clock_deadline = buffer + 0x3d20;
  GuestSyscallResult clock_monotonic = syscalls.Dispatch(
      syscall_numbers::kClockGettime,
      {1, clock_now, 0, 0, 0, 0}, cpu, main_thread);
  uint64_t clock_now_seconds = 0;
  uint64_t clock_now_nanoseconds = 0;
  memory.ReadU64(clock_now, &clock_now_seconds);
  memory.ReadU64(clock_now + 8, &clock_now_nanoseconds);
  clock_now_nanoseconds += 1000000;
  if (clock_now_nanoseconds >= 1000000000ULL) {
    ++clock_now_seconds;
    clock_now_nanoseconds -= 1000000000ULL;
  }
  memory.WriteU64(clock_deadline, clock_now_seconds);
  memory.WriteU64(clock_deadline + 8, clock_now_nanoseconds);
  GuestSyscallResult clock_nanosleep_absolute = syscalls.Dispatch(
      syscall_numbers::kClockNanosleep,
      {1, 1, clock_deadline, 0, 0, 0}, cpu, main_thread);
  const uint64_t affinity_mask = buffer + 0x3c80;
  GuestSyscallResult affinity_get = syscalls.Dispatch(
      syscall_numbers::kSchedGetAffinity,
      {10001, 8, affinity_mask, 0, 0, 0}, cpu, main_thread);
  uint64_t affinity_bits = 0;
  memory.ReadU64(affinity_mask, &affinity_bits);
  GuestSyscallResult affinity_set = syscalls.Dispatch(
      syscall_numbers::kSchedSetAffinity,
      {0, 8, affinity_mask, 0, 0, 0}, cpu, main_thread);
  memory.WriteU64(affinity_mask, 0);
  GuestSyscallResult affinity_set_empty = syscalls.Dispatch(
      syscall_numbers::kSchedSetAffinity,
      {0, 8, affinity_mask, 0, 0, 0}, cpu, main_thread);
  GuestSyscallResult affinity_get_other = syscalls.Dispatch(
      syscall_numbers::kSchedGetAffinity,
      {10002, 8, affinity_mask, 0, 0, 0}, cpu, main_thread);
  const uint64_t cpu_output = buffer + 0x3cc0;
  const uint64_t node_output = buffer + 0x3cc4;
  GuestSyscallResult getcpu = syscalls.Dispatch(
      syscall_numbers::kGetcpu,
      {cpu_output, node_output, 0, 0, 0, 0}, cpu, main_thread);
  uint32_t guest_cpu = UINT32_MAX;
  uint32_t guest_node = UINT32_MAX;
  memory.ReadU32(cpu_output, &guest_cpu);
  memory.ReadU32(node_output, &guest_node);
  pass &= Check(clock_getres.error == 0 && clock_resolution_nsec == 1 &&
                    clock_getres_bad_clock.error == EINVAL &&
                    clock_nanosleep.error == 0 &&
                    clock_sleep_remainder == 0 &&
                    clock_nanosleep_bad_flags.error == EINVAL &&
                    clock_monotonic.error == 0 &&
                    clock_nanosleep_absolute.error == 0 &&
                    affinity_get.error == 0 && affinity_bits == 0xff &&
                    affinity_set.error == 0 &&
                    affinity_set_empty.error == EINVAL &&
                    affinity_get_other.error == ESRCH && getcpu.error == 0 &&
                    guest_cpu == 0 && guest_node == 0,
                "Guest clock and scheduler syscalls project Guest identity");

  syscalls.Dispatch(syscall_numbers::kClose, {opened.value, 0, 0, 0, 0, 0},
                    cpu, main_thread);
  syscalls.Dispatch(syscall_numbers::kClose, {read_fd, 0, 0, 0, 0, 0},
                    cpu, main_thread);
  syscalls.Dispatch(syscall_numbers::kClose, {write_fd, 0, 0, 0, 0, 0},
                    cpu, main_thread);
  ::unlink(path_template);
  return pass ? 0 : 1;
}
