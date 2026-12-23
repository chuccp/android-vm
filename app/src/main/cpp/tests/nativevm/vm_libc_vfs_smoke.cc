#include <fcntl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

#include "nativevm/native_runtime.h"

namespace {

bool Check(bool condition, const std::string& message) {
  if (!condition) std::cerr << "FAIL: " << message << "\n";
  else std::cout << "PASS: " << message << "\n";
  return condition;
}

}  // namespace

int main() {
  using nestvm::nativevm::NativeRuntime;
  using nestvm::nativevm::NativeCallResult;

  char root_template[] = "/tmp/nestvm-libc-vfs-root-XXXXXX";
  char outside_template[] = "/tmp/nestvm-libc-vfs-outside-XXXXXX";
  char* root = ::mkdtemp(root_template);
  char* outside = ::mkdtemp(outside_template);
  if (root == nullptr || outside == nullptr) return 1;
  const std::string data_root = root;
  const std::string outside_root = outside;

  NativeRuntime runtime;
  runtime.SetProcessIdentity("com.nestvm.test", data_root, 10001, 10000, 20001);
  std::string allocation_error;
  if (!runtime.PrepareJniShell(&allocation_error)) {
    std::cerr << "FAIL: Guest libc VFS runtime ready: " << allocation_error
              << "\n";
    return 1;
  }

  const std::vector<std::string> names = {
      "ASharedMemory_create", "ASharedMemory_getSize",
      "ASharedMemory_setProt", "__errno", "access", "chdir", "close",
      "copy_file_range",
      "close_range", "clock_getres", "clock_nanosleep", "epoll_pwait2",
      "faccessat2", "getcpu", "sched_getaffinity", "sched_setaffinity",
      "closedir", "chmod", "chown", "fchmod", "fchmodat", "fchmodat2",
      "fchown", "fchownat", "linkat", "symlinkat",
      "fclose", "fdopendir", "fgetc", "fopen", "fputc", "fread", "fstatfs",
      "freeaddrinfo", "getaddrinfo", "getauxval", "getc", "getcwd",
      "getpeername", "getsockopt", "madvise",
      "gmtime_r", "inet_ntop", "inet_pton", "localtime_r", "mktime",
      "perror", "putc", "setsockopt", "timegm",
      "getegid", "fsync", "fdatasync", "futimens", "futimes", "futimesat",
      "fallocate", "posix_fallocate", "posix_fadvise", "readahead", "sync",
      "utimensat",
      "getgid", "getresgid", "getgroups", "isatty", "lchown", "mkdir",
      "mknod", "mknodat", "mmap", "munmap", "open", "openat2", "opendir",
      "qsort", "bsearch",
      "readdir", "readlink",
      "readv", "writev", "preadv", "pwritev", "preadv2", "pwritev2",
      "ppoll", "realpath", "remove", "rename", "sendfile", "setfsuid",
      "socket",
      "setgid",
      "setgroups", "setresgid", "setresuid", "setuid", "statfs", "symlink",
      "truncate", "umask"};
  std::vector<uint64_t> tokens;
  bool symbols_ready = true;
  for (const std::string& name : names) {
    uint64_t token = 0;
    symbols_ready &= runtime.FindExternalSymbol(name, &token);
    tokens.push_back(token);
  }
  bool pass = Check(symbols_ready, "Guest libc VFS symbols are registered");
  if (!pass) return 1;

  const auto token = [&](const std::string& name) {
    return tokens[static_cast<size_t>(
        std::find(names.begin(), names.end(), name) - names.begin())];
  };
  const auto call = [&](const std::string& name,
                        const std::vector<uint64_t>& arguments) {
    return runtime.CallAddress(token(name), arguments);
  };
  const auto guest_errno = [&]() {
    const NativeCallResult result = call("__errno", {});
    uint32_t value = 0;
    if (result.value != 0) runtime.address_space().ReadU32(result.value, &value);
    return value;
  };
  const auto string_address = [&](const std::string& value) {
    const uint64_t address = runtime.AllocateGuestMemory(
        value.size() + 1, 16, &allocation_error);
    if (address != 0) {
      runtime.address_space().Write(address, value.c_str(), value.size() + 1);
    }
    return address;
  };
  const uint64_t output = runtime.AllocateGuestMemory(4096, 16,
                                                       &allocation_error);
  if (output == 0) return 1;

  {
    NativeCallResult errno_pointer = call("__errno", {});
    if (errno_pointer.ok && errno_pointer.value != 0) {
      runtime.address_space().WriteU32(errno_pointer.value, ENOENT);
    }
    const uint64_t prefix = string_address("guest");
    int capture[2] = {-1, -1};
    int saved_stderr = -1;
    bool capture_ready = ::pipe(capture) == 0;
    if (capture_ready) {
      saved_stderr = ::dup(STDERR_FILENO);
      capture_ready =
          saved_stderr >= 0 &&
          ::dup2(capture[1], STDERR_FILENO) == STDERR_FILENO;
      ::close(capture[1]);
      capture[1] = -1;
    }
    NativeCallResult perror_result{};
    std::string captured;
    if (capture_ready) {
      perror_result = call("perror", {prefix});
      ::dup2(saved_stderr, STDERR_FILENO);
      ::close(saved_stderr);
      saved_stderr = -1;
      char buffer[128];
      ssize_t count = 0;
      while ((count = ::read(capture[0], buffer, sizeof(buffer))) > 0) {
        captured.append(buffer, static_cast<size_t>(count));
      }
      ::close(capture[0]);
      capture[0] = -1;
    } else {
      if (capture[0] >= 0) ::close(capture[0]);
      if (capture[1] >= 0) ::close(capture[1]);
    }
    const std::string expected =
        "guest: " + std::string(std::strerror(ENOENT)) + "\n";
    pass &= Check(errno_pointer.ok && errno_pointer.value != 0 &&
                      capture_ready && perror_result.ok &&
                      captured == expected,
                  "Guest perror writes the prefix and Guest errno text");
  }

  NativeCallResult madvise_ok = call("madvise", {output, 4096, 0});
  NativeCallResult madvise_bad = call("madvise", {1, 4096, 0});
  pass &= Check(madvise_ok.ok && madvise_ok.value == 0 &&
                    madvise_bad.value == UINT64_MAX &&
                    guest_errno() == EINVAL,
                "Guest madvise validates Guest memory ranges");

  const uint64_t comparator_code =
      runtime.AllocateGuestMemory(32, 16, &allocation_error);
  pass &= Check(comparator_code != 0,
                "Guest qsort comparator code allocated");
  if (comparator_code != 0) {
    const uint32_t comparator[] = {
        0xB9400008u,  // ldr w8, [x0]
        0xB9400029u,  // ldr w9, [x1]
        0x4B090100u,  // sub w0, w8, w9
        0xD65F03C0u,  // ret
    };
    runtime.address_space().Write(comparator_code, comparator,
                                  sizeof(comparator));
  }
  const uint64_t sort_array =
      runtime.AllocateGuestMemory(64, 16, &allocation_error);
  const int unsorted[] = {9, -3, 7, 0, 2, -8, 5};
  const size_t sort_count = sizeof(unsorted) / sizeof(unsorted[0]);
  pass &= Check(sort_array != 0 && comparator_code != 0,
                "Guest qsort test memory allocated");
  if (sort_array != 0 && comparator_code != 0) {
    runtime.address_space().Write(sort_array, unsorted, sizeof(unsorted));
    NativeCallResult qsort_result =
        call("qsort", {sort_array, sort_count, sizeof(unsorted[0]),
                       comparator_code});
    int sorted[sizeof(unsorted) / sizeof(unsorted[0])] = {};
    runtime.address_space().Read(sort_array, sorted, sizeof(sorted));
    const int expected[] = {-8, -3, 0, 2, 5, 7, 9};
    pass &= Check(qsort_result.ok && qsort_result.value == 0 &&
                      std::equal(std::begin(sorted), std::end(sorted),
                                 std::begin(expected)),
                  "Guest qsort sorts through a nested Guest comparator");
    const uint64_t key = runtime.AllocateGuestMemory(16, 16,
                                                     &allocation_error);
    int32_t key_value = 5;
    if (key != 0) {
      runtime.address_space().Write(key, &key_value, sizeof(key_value));
    }
    NativeCallResult bsearch_result =
        call("bsearch", {key, sort_array, sort_count, sizeof(unsorted[0]),
                         comparator_code});
    pass &= Check(key != 0 && bsearch_result.ok &&
                      bsearch_result.value ==
                          sort_array + 4 * sizeof(unsorted[0]),
                  "Guest bsearch returns the matching element");
    key_value = 6;
    if (key != 0) {
      runtime.address_space().Write(key, &key_value, sizeof(key_value));
    }
    NativeCallResult bsearch_missing =
        call("bsearch", {key, sort_array, sort_count, sizeof(unsorted[0]),
                         comparator_code});
    pass &= Check(key != 0 && bsearch_missing.ok &&
                      bsearch_missing.value == 0,
                  "Guest bsearch reports a missing key");
  }

  NativeCallResult getgid = call("getgid", {});
  NativeCallResult getegid = call("getegid", {});
  NativeCallResult getresgid = call("getresgid", {output, output + 4,
                                                  output + 8});
  uint32_t real_gid = 0;
  uint32_t effective_gid = 0;
  uint32_t saved_gid = 0;
  runtime.address_space().ReadU32(output, &real_gid);
  runtime.address_space().ReadU32(output + 4, &effective_gid);
  runtime.address_space().ReadU32(output + 8, &saved_gid);
  constexpr uint64_t kAtUid = 11;
  constexpr uint64_t kAtEuid = 12;
  constexpr uint64_t kAtGid = 13;
  constexpr uint64_t kAtEgid = 14;
  pass &= Check(getgid.value == 20001 && getegid.value == 20001 &&
                    getresgid.value == 0 && real_gid == 20001 &&
                    effective_gid == 20001 && saved_gid == 20001 &&
                    call("getauxval", {kAtUid}).value == 20001 &&
                    call("getauxval", {kAtEuid}).value == 20001 &&
                    call("getauxval", {kAtGid}).value == 20001 &&
                    call("getauxval", {kAtEgid}).value == 20001,
                "Guest libc UID/GID reads stay on the virtual identity");
  pass &= Check(call("getgroups", {0, 0}).value == 4 &&
                    call("setuid", {20001}).value == 0 &&
                    call("setuid", {0}).value == UINT64_MAX &&
                    call("setgid", {20001}).value == 0 &&
                    call("setgid", {20002}).value == UINT64_MAX &&
                    call("setfsuid", {0}).value == 20001 &&
                    call("setresuid",
                         {static_cast<uint64_t>(-1), 20001,
                          static_cast<uint64_t>(-1)})
                            .value == 0 &&
                    call("setresgid", {20002, 0, 0}).value == UINT64_MAX &&
                    call("setgroups", {0, 0}).value == UINT64_MAX,
                "Guest identity setters reject privilege changes");

  const std::string package_root = "/data/data/com.nestvm.test";
  const uint64_t fopen_path = string_address(package_root + "/fopen.txt");
  const uint64_t write_mode = string_address("w");
  NativeCallResult file = call("fopen", {fopen_path, write_mode});
  NativeCallResult closed =
      file.value == 0 ? NativeCallResult{} : call("fclose", {file.value});
  if (file.value == 0 || closed.value != 0) {
    std::cerr << "fopen file=" << file.value << " ok=" << file.ok
              << " close=" << closed.value << " error=" << file.error << "\n";
  }
  pass &= Check(file.value != 0 && closed.value == 0 &&
                    ::access((data_root + "/fopen.txt").c_str(), F_OK) == 0,
                "Guest fopen writes inside the configured data root");

  const uint64_t char_path = string_address(package_root + "/char-io.txt");
  NativeCallResult char_file = call("fopen", {char_path, write_mode});
  NativeCallResult putc_result =
      char_file.value == 0 ? NativeCallResult{}
                           : call("putc", {65, char_file.value});
  NativeCallResult fputc_result =
      char_file.value == 0 ? NativeCallResult{}
                           : call("fputc", {66, char_file.value});
  NativeCallResult char_close =
      char_file.value == 0 ? NativeCallResult{}
                           : call("fclose", {char_file.value});
  const uint64_t read_mode = string_address("r");
  NativeCallResult char_read = call("fopen", {char_path, read_mode});
  NativeCallResult fgetc_result =
      char_read.value == 0 ? NativeCallResult{}
                           : call("fgetc", {char_read.value});
  NativeCallResult getc_result =
      char_read.value == 0 ? NativeCallResult{}
                           : call("getc", {char_read.value});
  NativeCallResult fgetc_eof =
      char_read.value == 0 ? NativeCallResult{}
                           : call("fgetc", {char_read.value});
  NativeCallResult char_read_close =
      char_read.value == 0 ? NativeCallResult{}
                           : call("fclose", {char_read.value});
  pass &= Check(char_file.value != 0 && putc_result.value == 65 &&
                    fputc_result.value == 66 && char_close.value == 0 &&
                    char_read.value != 0 && fgetc_result.value == 65 &&
                    getc_result.value == 66 &&
                    fgetc_eof.value == UINT64_MAX &&
                    char_read_close.value == 0,
                "Guest fgetc/getc/putc/fputc share Guest FILE state");

  NativeCallResult libc_previous_umask = call("umask", {0027});
  NativeCallResult umask_file =
      call("fopen", {string_address(package_root + "/umask-libc.txt"),
                     write_mode});
  if (umask_file.value != 0) call("fclose", {umask_file.value});
  struct stat umask_file_stat {};
  NativeCallResult libc_restore_umask = call("umask", {0022});
  pass &= Check(libc_previous_umask.value == 0022 &&
                    umask_file.value != 0 && libc_restore_umask.value == 0027 &&
                    ::stat((data_root + "/umask-libc.txt").c_str(),
                           &umask_file_stat) == 0 &&
                    (umask_file_stat.st_mode & 0777) == 0640,
                "Guest libc umask constrains fopen creation mode");

  const uint64_t vector_iov = output + 0x800;
  const uint64_t vector_source_a = output + 0x900;
  const uint64_t vector_source_b = output + 0x910;
  const uint64_t vector_output_a = output + 0xa00;
  const uint64_t vector_output_b = output + 0xa10;
  runtime.address_space().Write(vector_source_a, "AB", 2);
  runtime.address_space().Write(vector_source_b, "CD", 2);
  runtime.address_space().WriteU64(vector_iov, vector_source_a);
  runtime.address_space().WriteU64(vector_iov + 8, 2);
  runtime.address_space().WriteU64(vector_iov + 16, vector_source_b);
  runtime.address_space().WriteU64(vector_iov + 24, 2);
  constexpr uint64_t kGuestWriteOnly = 1;
  constexpr uint64_t kGuestCreate = 0100;
  constexpr uint64_t kGuestTruncate = 01000;
  NativeCallResult vector_fd =
      call("open", {string_address(package_root + "/vector-io.bin"),
                    kGuestWriteOnly | kGuestCreate | kGuestTruncate, 0600});
  NativeCallResult libc_writev =
      vector_fd.value == UINT64_MAX
          ? NativeCallResult{}
          : call("writev", {vector_fd.value, vector_iov, 2});
  NativeCallResult libc_fstatfs =
      vector_fd.value == UINT64_MAX
          ? NativeCallResult{}
          : call("fstatfs", {vector_fd.value, output + 0xb00});
  const uint64_t libc_vector_times = output + 0xc00;
  runtime.address_space().WriteU64(libc_vector_times, 1700000400);
  runtime.address_space().WriteU64(libc_vector_times + 8, 555);
  runtime.address_space().WriteU64(libc_vector_times + 16, 1700000500);
  runtime.address_space().WriteU64(libc_vector_times + 24, 666);
  NativeCallResult libc_utimensat =
      vector_fd.value == UINT64_MAX
          ? NativeCallResult{}
          : call("utimensat",
                 {static_cast<uint64_t>(-100),
                  string_address(package_root + "/vector-io.bin"),
                  libc_vector_times, 0});
  runtime.address_space().WriteU64(libc_vector_times, 1700000600);
  runtime.address_space().WriteU64(libc_vector_times + 8, 777);
  runtime.address_space().WriteU64(libc_vector_times + 16, 1700000700);
  runtime.address_space().WriteU64(libc_vector_times + 24, 888);
  NativeCallResult libc_futimens =
      vector_fd.value == UINT64_MAX
          ? NativeCallResult{}
          : call("futimens", {vector_fd.value, libc_vector_times});
  NativeCallResult libc_fsync =
      vector_fd.value == UINT64_MAX
          ? NativeCallResult{}
          : call("fsync", {vector_fd.value});
  NativeCallResult libc_fdatasync =
      vector_fd.value == UINT64_MAX
          ? NativeCallResult{}
          : call("fdatasync", {vector_fd.value});
  NativeCallResult libc_utimensat_bad_flags =
      vector_fd.value == UINT64_MAX
          ? NativeCallResult{}
          : call("utimensat",
                 {static_cast<uint64_t>(-100),
                  string_address(package_root + "/vector-io.bin"),
                  libc_vector_times, 0x2000});
  if (vector_fd.value != UINT64_MAX) call("close", {vector_fd.value});
  struct stat libc_vector_stat {};
  const bool libc_vector_stat_ready =
      ::stat((data_root + "/vector-io.bin").c_str(), &libc_vector_stat) == 0;
  NativeCallResult vector_read_fd =
      call("open", {string_address(package_root + "/vector-io.bin"), 0});
  runtime.address_space().WriteU64(vector_iov, vector_output_a);
  runtime.address_space().WriteU64(vector_iov + 16, vector_output_b);
  NativeCallResult libc_readv =
      vector_read_fd.value == UINT64_MAX
          ? NativeCallResult{}
          : call("readv", {vector_read_fd.value, vector_iov, 2});
  std::vector<char> vector_a(3, '\0');
  std::vector<char> vector_b(3, '\0');
  runtime.address_space().Read(vector_output_a, vector_a.data(), 2);
  runtime.address_space().Read(vector_output_b, vector_b.data(), 2);
  runtime.address_space().WriteU64(vector_iov, vector_output_a);
  runtime.address_space().WriteU64(vector_iov + 16, vector_output_b);
  NativeCallResult libc_preadv =
      vector_read_fd.value == UINT64_MAX
          ? NativeCallResult{}
          : call("preadv", {vector_read_fd.value, vector_iov, 2, 1});
  NativeCallResult libc_preadv2 =
      vector_read_fd.value == UINT64_MAX
          ? NativeCallResult{}
          : call("preadv2", {vector_read_fd.value, vector_iov, 2, 0, 1});
  const uint64_t libc_copy_input_offset = output + 0xe00;
  const uint64_t libc_copy_output_offset = output + 0xe08;
  runtime.address_space().WriteU64(libc_copy_input_offset, 1);
  runtime.address_space().WriteU64(libc_copy_output_offset, 0);
  NativeCallResult libc_copy_destination =
      call("open", {string_address(package_root + "/copy-file-range.bin"),
                    kGuestWriteOnly | kGuestCreate | kGuestTruncate, 0600});
  NativeCallResult libc_copy =
      vector_read_fd.value == UINT64_MAX ||
              libc_copy_destination.value == UINT64_MAX
          ? NativeCallResult{}
          : call("copy_file_range",
                 {vector_read_fd.value, libc_copy_input_offset,
                  libc_copy_destination.value, libc_copy_output_offset, 3,
                  0});
  if (libc_copy_destination.value != UINT64_MAX) {
    call("close", {libc_copy_destination.value});
  }
  if (vector_read_fd.value != UINT64_MAX) {
    call("close", {vector_read_fd.value});
  }
  std::ifstream vector_file(data_root + "/vector-io.bin", std::ios::binary);
  const std::string vector_text((std::istreambuf_iterator<char>(vector_file)),
                                std::istreambuf_iterator<char>());
  std::ifstream libc_copy_file(data_root + "/copy-file-range.bin",
                               std::ios::binary);
  const std::string libc_copy_text(
      (std::istreambuf_iterator<char>(libc_copy_file)),
      std::istreambuf_iterator<char>());
  uint64_t libc_copy_input_after = 0;
  uint64_t libc_copy_output_after = 0;
  runtime.address_space().ReadU64(libc_copy_input_offset,
                                  &libc_copy_input_after);
  runtime.address_space().ReadU64(libc_copy_output_offset,
                                  &libc_copy_output_after);
  uint64_t vector_filesystem_type = 0;
  uint64_t vector_filesystem_block_size = 0;
  runtime.address_space().ReadU64(output + 0xb00, &vector_filesystem_type);
  runtime.address_space().ReadU64(output + 0xb08,
                                  &vector_filesystem_block_size);
  pass &= Check(libc_writev.value == 4 && libc_readv.value == 4 &&
                    std::string(vector_a.data()) == "AB" &&
                    std::string(vector_b.data()) == "CD" &&
                    libc_preadv.value == 3 && libc_preadv2.value == UINT64_MAX &&
                    guest_errno() == EINVAL && libc_fstatfs.value == 0 &&
                    vector_filesystem_type == 0xef53 &&
                    vector_filesystem_block_size != 0 &&
                    vector_text == "ABCD",
                "Guest libc vector I/O and fstatfs share Guest FD policy");
  pass &= Check(libc_copy.value == 3 && libc_copy_input_after == 4 &&
                    libc_copy_output_after == 3 && libc_copy_text == "BCD",
                "Guest libc copy_file_range maps Guest FDs and offsets");
  const NativeCallResult libc_sync = call("sync", {});
  if (libc_fsync.value != 0 || libc_fdatasync.value != 0 ||
      libc_utimensat.value != 0 || libc_futimens.value != 0 ||
      libc_utimensat_bad_flags.value != UINT64_MAX ||
      libc_sync.value != 0 || !libc_vector_stat_ready
#if defined(__APPLE__)
      || libc_vector_stat.st_atimespec.tv_sec != 1700000600 ||
      libc_vector_stat.st_mtimespec.tv_sec != 1700000700
#else
      || libc_vector_stat.st_atim.tv_sec != 1700000600 ||
      libc_vector_stat.st_mtim.tv_sec != 1700000700
#endif
  ) {
    std::cerr << "libc sync/timestamp fsync=" << libc_fsync.value
              << " fdatasync=" << libc_fdatasync.value
              << " utimensat=" << libc_utimensat.value
              << " futimens=" << libc_futimens.value
              << " bad_flags=" << libc_utimensat_bad_flags.value
              << " sync=" << libc_sync.value
              << " stat=" << libc_vector_stat_ready
#if defined(__APPLE__)
              << " atime=" << libc_vector_stat.st_atimespec.tv_sec
              << " mtime=" << libc_vector_stat.st_mtimespec.tv_sec
#else
              << " atime=" << libc_vector_stat.st_atim.tv_sec
              << " mtime=" << libc_vector_stat.st_mtim.tv_sec
#endif
              << " errno=" << guest_errno() << "\n";
  }
  pass &= Check(libc_fsync.value == 0 && libc_fdatasync.value == 0 &&
                    libc_utimensat.value == 0 && libc_futimens.value == 0 &&
                    libc_utimensat_bad_flags.value == UINT64_MAX &&
                    libc_sync.value == 0 &&
                    libc_vector_stat_ready &&
#if defined(__APPLE__)
                    libc_vector_stat.st_atimespec.tv_sec == 1700000600 &&
                    libc_vector_stat.st_mtimespec.tv_sec == 1700000700,
#else
                    libc_vector_stat.st_atim.tv_sec == 1700000600 &&
                    libc_vector_stat.st_mtim.tv_sec == 1700000700,
#endif
                "Guest libc sync and timestamp APIs use Guest FD policy");
  NativeCallResult libc_futimes_fd =
      call("open", {string_address(package_root + "/vector-io.bin"), 2});
  const uint64_t libc_timeval = output + 0xf00;
  runtime.address_space().WriteU64(libc_timeval, 1700000800);
  runtime.address_space().WriteU64(libc_timeval + 8, 123456);
  runtime.address_space().WriteU64(libc_timeval + 16, 1700000900);
  runtime.address_space().WriteU64(libc_timeval + 24, 654321);
  NativeCallResult libc_futimes =
      libc_futimes_fd.value == UINT64_MAX
          ? NativeCallResult{}
          : call("futimes", {libc_futimes_fd.value, libc_timeval});
  NativeCallResult libc_futimesat =
      call("futimesat",
           {static_cast<uint64_t>(-100),
            string_address(package_root + "/vector-io.bin"), libc_timeval});
  runtime.address_space().WriteU64(libc_timeval + 8, 1000000);
  NativeCallResult libc_futimes_bad_usec =
      libc_futimes_fd.value == UINT64_MAX
          ? NativeCallResult{}
          : call("futimes", {libc_futimes_fd.value, libc_timeval});
  if (libc_futimes_fd.value != UINT64_MAX) {
    call("close", {libc_futimes_fd.value});
  }
  struct stat libc_futimes_stat {};
  const bool libc_futimes_stat_ready =
      ::stat((data_root + "/vector-io.bin").c_str(), &libc_futimes_stat) == 0;
  pass &= Check(libc_futimes.value == 0 && libc_futimesat.value == 0 &&
                    libc_futimes_bad_usec.value == UINT64_MAX &&
                    libc_futimes_stat_ready &&
#if defined(__APPLE__)
                    libc_futimes_stat.st_atimespec.tv_sec == 1700000800 &&
                    libc_futimes_stat.st_mtimespec.tv_sec == 1700000900,
#else
                    libc_futimes_stat.st_atim.tv_sec == 1700000800 &&
                    libc_futimes_stat.st_mtim.tv_sec == 1700000900,
#endif
                "Guest libc futimes/futimesat convert timeval safely");
  NativeCallResult libc_fallocate_fd =
      call("open", {string_address(package_root + "/fallocate.bin"),
                    kGuestWriteOnly | kGuestCreate | kGuestTruncate, 0600});
  NativeCallResult libc_fallocate =
      libc_fallocate_fd.value == UINT64_MAX
          ? NativeCallResult{}
          : call("fallocate", {libc_fallocate_fd.value, 0, 4096, 8192});
  struct stat libc_fallocate_stat {};
  const bool libc_fallocate_size_ready =
      ::stat((data_root + "/fallocate.bin").c_str(),
             &libc_fallocate_stat) == 0;
  NativeCallResult libc_posix_fallocate =
      libc_fallocate_fd.value == UINT64_MAX
          ? NativeCallResult{}
          : call("posix_fallocate", {libc_fallocate_fd.value, 0, 16384});
  NativeCallResult libc_posix_fadvise =
      libc_fallocate_fd.value == UINT64_MAX
          ? NativeCallResult{}
          : call("posix_fadvise", {libc_fallocate_fd.value, 0, 16384, 0});
  NativeCallResult libc_posix_fadvise_bad =
      libc_fallocate_fd.value == UINT64_MAX
          ? NativeCallResult{}
          : call("posix_fadvise", {libc_fallocate_fd.value, 0, 16384, 7});
  NativeCallResult libc_readahead =
      libc_fallocate_fd.value == UINT64_MAX
          ? NativeCallResult{}
          : call("readahead", {libc_fallocate_fd.value, 0, 128});
  if (libc_fallocate_fd.value != UINT64_MAX) {
    call("close", {libc_fallocate_fd.value});
  }
  pass &= Check(libc_fallocate.value == 0 &&
                    libc_fallocate_size_ready &&
                    libc_fallocate_stat.st_size == 12288 &&
                    libc_posix_fallocate.value == 0 &&
                    libc_posix_fadvise.value == 0 &&
                    libc_posix_fadvise_bad.value == EINVAL &&
                    libc_readahead.value == 0,
                "Guest libc allocation and advisory APIs use Guest FDs");
  const uint64_t libc_ppoll_timeout = output + 0xd00;
  runtime.address_space().WriteU64(libc_ppoll_timeout, 0);
  runtime.address_space().WriteU64(libc_ppoll_timeout + 8, 0);
  NativeCallResult libc_ppoll =
      call("ppoll", {0, 0, libc_ppoll_timeout, 0});
  NativeCallResult libc_ppoll_sigmask =
      call("ppoll", {0, 0, libc_ppoll_timeout, output + 0xd20});
  pass &= Check(libc_ppoll.value == 0 &&
                    libc_ppoll_sigmask.value == UINT64_MAX &&
                    guest_errno() == ENOTSUP,
                "Guest libc ppoll validates timeout and sigmask boundary");
  const uint64_t libc_clock_resolution = output + 0x400;
  const uint64_t libc_clock_request = output + 0x420;
  const uint64_t libc_clock_remain = output + 0x440;
  const uint64_t libc_affinity_mask = output + 0x460;
  const uint64_t libc_cpu = output + 0x470;
  const uint64_t libc_node = output + 0x474;
  runtime.address_space().WriteU64(libc_clock_request, 0);
  runtime.address_space().WriteU64(libc_clock_request + 8, 1000000);
  runtime.address_space().WriteU64(libc_clock_remain, 1);
  NativeCallResult libc_clock_getres =
      call("clock_getres", {1, libc_clock_resolution});
  NativeCallResult libc_clock_nanosleep =
      call("clock_nanosleep",
           {1, 0, libc_clock_request, libc_clock_remain});
  NativeCallResult libc_clock_nanosleep_bad =
      call("clock_nanosleep", {7, 0, libc_clock_request, 0});
  NativeCallResult libc_affinity_get =
      call("sched_getaffinity", {0, 8, libc_affinity_mask});
  NativeCallResult libc_affinity_set =
      call("sched_setaffinity", {0, 8, libc_affinity_mask});
  NativeCallResult libc_getcpu = call("getcpu", {libc_cpu, libc_node, 0});
  uint64_t libc_clock_resolution_nsec = 0;
  uint64_t libc_clock_remainder = 1;
  uint64_t libc_affinity_bits = 0;
  uint32_t libc_cpu_value = UINT32_MAX;
  uint32_t libc_node_value = UINT32_MAX;
  runtime.address_space().ReadU64(libc_clock_resolution + 8,
                                  &libc_clock_resolution_nsec);
  runtime.address_space().ReadU64(libc_clock_remain,
                                  &libc_clock_remainder);
  runtime.address_space().ReadU64(libc_affinity_mask, &libc_affinity_bits);
  runtime.address_space().ReadU32(libc_cpu, &libc_cpu_value);
  runtime.address_space().ReadU32(libc_node, &libc_node_value);
  pass &= Check(libc_clock_getres.value == 0 &&
                    libc_clock_resolution_nsec == 1 &&
                    libc_clock_nanosleep.value == 0 &&
                    libc_clock_remainder == 0 &&
                    libc_clock_nanosleep_bad.value == EINVAL &&
                    libc_affinity_get.value == 0 &&
                    libc_affinity_bits == 0xff &&
                    libc_affinity_set.value == 0 && libc_getcpu.value == 0 &&
                    libc_cpu_value == 0 && libc_node_value == 0,
                "Guest libc clock and affinity APIs use Guest identity");
  NativeCallResult libc_close_range =
      call("close_range", {9000, 9002, 1});
  NativeCallResult libc_faccessat2 =
      call("faccessat2",
           {static_cast<uint64_t>(-100),
            string_address(package_root + "/fopen.txt"), F_OK, 0});
  const uint64_t libc_epoll_timeout = output + 0x500;
  runtime.address_space().WriteU64(libc_epoll_timeout, 0);
  runtime.address_space().WriteU64(libc_epoll_timeout + 8, 0);
  NativeCallResult libc_epoll_pwait2 =
      call("epoll_pwait2",
           {static_cast<uint64_t>(-1), output + 0x540, 1, libc_epoll_timeout,
            0, 0});
  const uint32_t libc_epoll_pwait2_errno = guest_errno();
  NativeCallResult libc_epoll_pwait2_sigmask =
      call("epoll_pwait2",
           {static_cast<uint64_t>(-1), output + 0x540, 1, libc_epoll_timeout,
            output + 0x580, 8});
  const uint32_t libc_epoll_pwait2_sigmask_errno = guest_errno();
  pass &= Check(libc_close_range.value == 0 &&
                    libc_faccessat2.value == 0 &&
                    libc_epoll_pwait2.value == UINT64_MAX &&
                    libc_epoll_pwait2_errno == EINVAL &&
                    libc_epoll_pwait2_sigmask.value == UINT64_MAX &&
                    libc_epoll_pwait2_sigmask_errno == ENOTSUP,
                "Guest libc close_range/faccessat2/epoll_pwait2 are wired");
  NativeCallResult libc_mknod =
      call("mknod", {string_address(package_root + "/node-regular"),
                     static_cast<uint64_t>(S_IFREG | 0640), 0});
  NativeCallResult libc_mknodat =
      call("mknodat", {static_cast<uint64_t>(-100),
                       string_address(package_root + "/node-fifo"),
                       static_cast<uint64_t>(S_IFIFO | 0600), 0});
  NativeCallResult libc_mknod_device =
      call("mknod", {string_address(package_root + "/node-device"),
                     static_cast<uint64_t>(S_IFCHR | 0600), 1});
  const uint64_t libc_open_how = output + 0x600;
  runtime.address_space().WriteU64(libc_open_how, O_RDONLY);
  runtime.address_space().WriteU64(libc_open_how + 8, 0);
  runtime.address_space().WriteU64(libc_open_how + 16, 0x18);
  NativeCallResult libc_openat2 =
      call("openat2",
           {static_cast<uint64_t>(-100),
            string_address(package_root + "/fopen.txt"), libc_open_how, 24});
  if (libc_openat2.value != UINT64_MAX) {
    call("close", {libc_openat2.value});
  }
  runtime.address_space().WriteU64(libc_open_how + 16, 0x40);
  NativeCallResult libc_openat2_unsupported =
      call("openat2",
           {static_cast<uint64_t>(-100),
            string_address(package_root + "/fopen.txt"), libc_open_how, 24});
  struct stat libc_node_regular_stat {};
  struct stat libc_node_fifo_stat {};
  pass &= Check(libc_mknod.value == 0 && libc_mknodat.value == 0 &&
                    libc_mknod_device.value == UINT64_MAX &&
                    ::stat((data_root + "/node-regular").c_str(),
                           &libc_node_regular_stat) == 0 &&
                    ::stat((data_root + "/node-fifo").c_str(),
                           &libc_node_fifo_stat) == 0 &&
                    S_ISREG(libc_node_regular_stat.st_mode) &&
                    S_ISFIFO(libc_node_fifo_stat.st_mode) &&
                    libc_openat2.value != UINT64_MAX &&
                    libc_openat2_unsupported.value == UINT64_MAX &&
                    guest_errno() == ENOTSUP,
                "Guest libc mknod/openat2 use safe VFS subsets");

  NativeCallResult ashmem =
      call("ASharedMemory_create",
           {string_address("ndk-ashmem"), 8192});
  NativeCallResult ashmem_size =
      ashmem.value == UINT64_MAX
          ? NativeCallResult{}
          : call("ASharedMemory_getSize", {ashmem.value});
  NativeCallResult ashmem_prot =
      ashmem.value == UINT64_MAX
          ? NativeCallResult{}
          : call("ASharedMemory_setProt",
                 {ashmem.value, PROT_READ | PROT_WRITE});
  NativeCallResult ashmem_mapping =
      ashmem.value == UINT64_MAX
          ? NativeCallResult{}
          : call("mmap", {0, 8192, PROT_READ | PROT_WRITE, 1, ashmem.value, 0});
  if (ashmem_mapping.value != UINT64_MAX && ashmem_mapping.value != 0) {
    runtime.address_space().Write(ashmem_mapping.value, "ndk", 3);
    call("munmap", {ashmem_mapping.value, 8192});
  }
  NativeCallResult ashmem_closed =
      ashmem.value == UINT64_MAX ? NativeCallResult{}
                                 : call("close", {ashmem.value});
  pass &= Check(ashmem.value != UINT64_MAX && ashmem_size.value == 8192 &&
                    ashmem_prot.value == 0 &&
                    ashmem_mapping.value != UINT64_MAX &&
                    ashmem_mapping.value != 0 && ashmem_closed.value == 0,
                "Guest ASharedMemory maps the legacy ashmem boundary");

  NativeCallResult full_fd =
      call("open", {string_address("/dev/full"), 2});
  NativeCallResult full_is_tty =
      full_fd.value == UINT64_MAX
          ? NativeCallResult{}
          : call("isatty", {full_fd.value});
  NativeCallResult full_closed =
      full_fd.value == UINT64_MAX ? NativeCallResult{}
                                 : call("close", {full_fd.value});
  NativeCallResult tty_fd =
      call("open", {string_address("/dev/tty"), 2});
  pass &= Check(full_fd.value != UINT64_MAX && full_is_tty.value == 0 &&
                    full_closed.value == 0 && tty_fd.value == UINT64_MAX,
                "Guest libc maps deterministic /dev/full and /dev/tty");

  NativeCallResult task_directory =
      call("opendir", {string_address("/proc/self/task")});
  NativeCallResult task_entry =
      task_directory.value == 0
          ? NativeCallResult{}
          : call("readdir", {task_directory.value});
  NativeCallResult task_closed =
      task_directory.value == 0
          ? NativeCallResult{}
          : call("closedir", {task_directory.value});
  pass &= Check(task_directory.value != 0 && task_entry.value != 0 &&
                    task_closed.value == 0,
                "Guest libc opendir enumerates the virtual task directory");

  NativeCallResult mountinfo =
      call("fopen", {string_address("/proc/self/mountinfo"),
                     string_address("r")});
  NativeCallResult mountinfo_read =
      mountinfo.value == 0
          ? NativeCallResult{}
          : call("fread", {output, 1, 4095, mountinfo.value});
  if (mountinfo.value != 0) call("fclose", {mountinfo.value});
  std::vector<char> mountinfo_text(4096, '\0');
  runtime.address_space().Read(output, mountinfo_text.data(), 4095);
  pass &= Check(mountinfo.value != 0 && mountinfo_read.value > 0 &&
                    std::string(mountinfo_text.data())
                            .find("/data/user/0/com.nestvm.test") !=
                        std::string::npos &&
                    std::string(mountinfo_text.data()).find(data_root) ==
                        std::string::npos,
                "Guest libc mountinfo projects virtual mounts without host paths");

  NativeCallResult maps =
      call("fopen", {string_address("/proc/self/maps"), string_address("r")});
  NativeCallResult maps_read =
      maps.value == 0 ? NativeCallResult{}
                      : call("fread", {output, 1, 4095, maps.value});
  if (maps.value != 0) call("fclose", {maps.value});
  std::vector<char> maps_text(4096, '\0');
  runtime.address_space().Read(output, maps_text.data(), 4095);
  pass &= Check(maps.value != 0 && maps_read.value > 0 &&
                    std::string(maps_text.data()).find("guest-") !=
                        std::string::npos &&
                    std::string(maps_text.data()).find(data_root) ==
                        std::string::npos,
                "Guest libc maps projects Guest ranges without host paths");

  NativeCallResult proc_label =
      call("fopen", {string_address("/proc/self/attr/current"),
                     string_address("r")});
  NativeCallResult proc_label_read =
      proc_label.value == 0
          ? NativeCallResult{}
          : call("fread", {output, 1, 4095, proc_label.value});
  if (proc_label.value != 0) call("fclose", {proc_label.value});
  std::vector<char> proc_label_text(4096, '\0');
  runtime.address_space().Read(output, proc_label_text.data(), 4095);
  pass &= Check(proc_label.value != 0 && proc_label_read.value > 0 &&
                    std::string(proc_label_text.data())
                            .find("u:r:untrusted_app:s0:c17,c295") == 0,
                "Guest libc attr/current uses the virtual SELinux label");

  const std::string directory_guest = package_root + "/directory";
  NativeCallResult mkdir_result =
      call("mkdir", {string_address(directory_guest), 0700});
  if (mkdir_result.value != 0) {
    std::cerr << "mkdir value=" << mkdir_result.value
              << " ok=" << mkdir_result.ok << " error=" << mkdir_result.error
              << "\n";
  }
  pass &= Check(mkdir_result.value == 0 &&
                    ::access((data_root + "/directory").c_str(), F_OK) == 0,
                "Guest mkdir uses the shared VFS policy");

  NativeCallResult mode_fd =
      call("open", {string_address(package_root + "/fopen.txt"), 2});
  NativeCallResult changed_mode =
      mode_fd.value == UINT64_MAX
          ? NativeCallResult{}
          : call("fchmod", {mode_fd.value, 0640});
  NativeCallResult terminal = mode_fd.value == UINT64_MAX
                                  ? NativeCallResult{}
                                  : call("isatty", {mode_fd.value});
  NativeCallResult closed_mode =
      mode_fd.value == UINT64_MAX ? NativeCallResult{}
                                  : call("close", {mode_fd.value});
  struct stat mode_stat {};
  pass &= Check(mode_fd.value != UINT64_MAX && changed_mode.value == 0 &&
                    terminal.value == 0 && closed_mode.value == 0 &&
                    ::stat((data_root + "/fopen.txt").c_str(), &mode_stat) ==
                        0 &&
                    (mode_stat.st_mode & 0777) == 0640,
                "Guest fchmod/isatty resolve Guest FDs instead of host FDs");

  constexpr uint64_t kGuestODirectory = 040000;
  NativeCallResult directory_fd =
      call("open", {string_address(directory_guest), kGuestODirectory});
  NativeCallResult directory_handle =
      directory_fd.value == UINT64_MAX
          ? NativeCallResult{}
          : call("fdopendir", {directory_fd.value});
  NativeCallResult first_entry =
      directory_handle.value == 0
          ? NativeCallResult{}
          : call("readdir", {directory_handle.value});
  NativeCallResult directory_closed =
      directory_handle.value == 0
          ? NativeCallResult{}
          : call("closedir", {directory_handle.value});
  NativeCallResult transferred_fd_closed =
      directory_fd.value == UINT64_MAX
          ? NativeCallResult{}
          : call("close", {directory_fd.value});
  pass &= Check(directory_fd.value != UINT64_MAX &&
                    directory_handle.value != 0 && first_entry.value != 0 &&
                    directory_closed.value == 0 &&
                    transferred_fd_closed.value != 0,
                "Guest fdopendir transfers ownership of a Guest FD");

  pass &= Check(call("chdir", {string_address(directory_guest)}).value == 0,
                "Guest chdir updates the virtual working directory");
  NativeCallResult getcwd_result = call("getcwd", {output, 4096});
  char cwd_buffer[256] = {};
  runtime.address_space().Read(output, cwd_buffer, sizeof(cwd_buffer) - 1);
  pass &= Check(getcwd_result.ok && getcwd_result.value == output &&
                    std::string(cwd_buffer) == directory_guest,
                "Guest getcwd reports the virtual working directory");

  NativeCallResult socket_fd = call("socket", {2, 1, 0});
  if (socket_fd.value != UINT64_MAX) {
    runtime.address_space().WriteU32(output + 0x240, 128);
  }
  NativeCallResult peer_name =
      socket_fd.value == UINT64_MAX
          ? NativeCallResult{}
          : call("getpeername",
                 {socket_fd.value, output + 0x200, output + 0x240});
  NativeCallResult set_option{};
  NativeCallResult get_option{};
  if (socket_fd.value != UINT64_MAX) {
    runtime.address_space().WriteU32(output + 0x250, 1);
    runtime.address_space().WriteU32(output + 0x258, sizeof(int));
    set_option =
        call("setsockopt", {socket_fd.value, SOL_SOCKET, SO_REUSEADDR,
                            output + 0x250, sizeof(int)});
    get_option = call("getsockopt",
                      {socket_fd.value, SOL_SOCKET, SO_TYPE, output + 0x270,
                       output + 0x258});
  }
  uint32_t socket_type = 0;
  runtime.address_space().ReadU32(output + 0x270, &socket_type);
  NativeCallResult socket_closed =
      socket_fd.value == UINT64_MAX
          ? NativeCallResult{}
          : call("close", {socket_fd.value});
  pass &= Check(socket_fd.ok && socket_fd.value != UINT64_MAX &&
                    peer_name.ok && peer_name.value == UINT64_MAX &&
                    set_option.ok && set_option.value == 0 &&
                    get_option.ok && get_option.value == 0 &&
                    socket_type == SOCK_STREAM &&
                    socket_closed.value == 0,
                "Guest getpeername/getsockopt/setsockopt use Guest socket FDs");

  const uint64_t text_address = string_address("192.0.2.5");
  NativeCallResult inet_pton_result =
      call("inet_pton", {AF_INET, text_address, output + 0x300});
  uint8_t packed_address[4] = {};
  runtime.address_space().Read(output + 0x300, packed_address,
                               sizeof(packed_address));
  NativeCallResult inet_ntop_result =
      call("inet_ntop", {AF_INET, output + 0x300, output + 0x310, 32});
  char address_text[32] = {};
  runtime.address_space().Read(output + 0x310, address_text,
                               sizeof(address_text) - 1);
  pass &= Check(inet_pton_result.ok && inet_pton_result.value == 1 &&
                    packed_address[0] == 192 && packed_address[1] == 0 &&
                    packed_address[2] == 2 && packed_address[3] == 5 &&
                    inet_ntop_result.ok &&
                    inet_ntop_result.value == output + 0x310 &&
                    std::string(address_text) == "192.0.2.5",
                "Guest inet_pton/inet_ntop round-trip IPv4");

  constexpr int kGuestAfInet6 = 10;
  const uint64_t text6_address = string_address("::1");
  NativeCallResult inet6_pton_result =
      call("inet_pton", {kGuestAfInet6, text6_address, output + 0x320});
  uint8_t packed6_address[16] = {};
  runtime.address_space().Read(output + 0x320, packed6_address,
                               sizeof(packed6_address));
  NativeCallResult inet6_ntop_result =
      call("inet_ntop",
           {kGuestAfInet6, output + 0x320, output + 0x340, 64});
  char address_text6[64] = {};
  runtime.address_space().Read(output + 0x340, address_text6,
                               sizeof(address_text6) - 1);
  bool packed6_ok = packed6_address[15] == 1;
  for (int index = 0; index < 15; ++index) {
    packed6_ok &= packed6_address[index] == 0;
  }
  pass &= Check(inet6_pton_result.ok && inet6_pton_result.value == 1 &&
                    packed6_ok && inet6_ntop_result.ok &&
                    inet6_ntop_result.value == output + 0x340 &&
                    std::string(address_text6) == "::1",
                "Guest inet_pton/inet_ntop round-trip IPv6");

  const uint64_t gai_hints =
      runtime.AllocateGuestMemory(64, 16, &allocation_error);
  const uint64_t gai_result =
      runtime.AllocateGuestMemory(16, 16, &allocation_error);
  bool gai_ok = gai_hints != 0 && gai_result != 0;
  if (gai_ok) {
    uint8_t zero_hints[48] = {};
    runtime.address_space().Write(gai_hints, zero_hints, sizeof(zero_hints));
    runtime.address_space().WriteU32(gai_hints + 4, AF_INET);
    runtime.address_space().WriteU32(gai_hints + 8, SOCK_STREAM);
    runtime.address_space().WriteU64(gai_result, 0);
    NativeCallResult gai = call(
        "getaddrinfo",
        {string_address("127.0.0.1"), string_address("80"), gai_hints,
         gai_result});
    uint64_t head = 0;
    runtime.address_space().ReadU64(gai_result, &head);
    uint32_t guest_family = 0;
    uint32_t guest_socktype = 0;
    uint32_t guest_addrlen = 0;
    uint64_t guest_addr = 0;
    uint8_t guest_sockaddr[16] = {};
    if (head != 0) {
      runtime.address_space().ReadU32(head + 4, &guest_family);
      runtime.address_space().ReadU32(head + 8, &guest_socktype);
      runtime.address_space().ReadU32(head + 16, &guest_addrlen);
      runtime.address_space().ReadU64(head + 32, &guest_addr);
      if (guest_addrlen == 16 && guest_addr != 0) {
        runtime.address_space().Read(guest_addr, guest_sockaddr,
                                     sizeof(guest_sockaddr));
      }
    }
    const bool address_ok =
        guest_family == AF_INET && guest_socktype == SOCK_STREAM &&
        guest_addrlen == 16 && guest_addr != 0 &&
        guest_sockaddr[0] == 2 && guest_sockaddr[1] == 0 &&
        guest_sockaddr[2] == 0 && guest_sockaddr[3] == 80 &&
        guest_sockaddr[4] == 127 && guest_sockaddr[5] == 0 &&
        guest_sockaddr[6] == 0 && guest_sockaddr[7] == 1;
    NativeCallResult freed =
        head == 0 ? NativeCallResult{} : call("freeaddrinfo", {head});
    gai_ok = gai.ok && gai.value == 0 && head != 0 && address_ok &&
             freed.ok && freed.value == 0;
  }
  pass &= Check(gai_ok,
                "Guest getaddrinfo/freeaddrinfo translate IPv4 results");

  bool gai6_ok = gai_hints != 0 && gai_result != 0;
  if (gai6_ok) {
    uint8_t zero_hints[48] = {};
    runtime.address_space().Write(gai_hints, zero_hints, sizeof(zero_hints));
    runtime.address_space().WriteU32(gai_hints + 4, kGuestAfInet6);
    runtime.address_space().WriteU32(gai_hints + 8, SOCK_STREAM);
    runtime.address_space().WriteU64(gai_result, 0);
    NativeCallResult gai6 = call(
        "getaddrinfo",
        {string_address("::1"), string_address("80"), gai_hints, gai_result});
    uint64_t head = 0;
    runtime.address_space().ReadU64(gai_result, &head);
    uint32_t guest_family = 0;
    uint32_t guest_socktype = 0;
    uint32_t guest_addrlen = 0;
    uint64_t guest_addr = 0;
    uint8_t guest_sockaddr[28] = {};
    if (head != 0) {
      runtime.address_space().ReadU32(head + 4, &guest_family);
      runtime.address_space().ReadU32(head + 8, &guest_socktype);
      runtime.address_space().ReadU32(head + 16, &guest_addrlen);
      runtime.address_space().ReadU64(head + 32, &guest_addr);
      if (guest_addrlen == 28 && guest_addr != 0) {
        runtime.address_space().Read(guest_addr, guest_sockaddr,
                                     sizeof(guest_sockaddr));
      }
    }
    const bool address_ok =
        guest_family == kGuestAfInet6 && guest_socktype == SOCK_STREAM &&
        guest_addrlen == 28 && guest_addr != 0 &&
        guest_sockaddr[0] == 10 && guest_sockaddr[1] == 0 &&
        guest_sockaddr[2] == 0 && guest_sockaddr[3] == 80 &&
        guest_sockaddr[23] == 1;
    NativeCallResult freed =
        head == 0 ? NativeCallResult{} : call("freeaddrinfo", {head});
    gai6_ok = gai6.ok && gai6.value == 0 && head != 0 && address_ok &&
              freed.ok && freed.value == 0;
  }
  pass &= Check(gai6_ok,
                "Guest getaddrinfo/freeaddrinfo translate IPv6 results");

  const uint64_t time_value_address = output + 0x360;
  const uint64_t tm_address = output + 0x370;
  runtime.address_space().WriteU64(time_value_address, 0);
  NativeCallResult gmtime_r_result =
      call("gmtime_r", {time_value_address, tm_address});
  uint32_t tm_sec = 0;
  uint32_t tm_min = 0;
  uint32_t tm_hour = 0;
  uint32_t tm_mday = 0;
  uint32_t tm_mon = 0;
  uint32_t tm_year = 0;
  uint32_t tm_wday = 0;
  uint32_t tm_yday = 0;
  runtime.address_space().ReadU32(tm_address + 0, &tm_sec);
  runtime.address_space().ReadU32(tm_address + 4, &tm_min);
  runtime.address_space().ReadU32(tm_address + 8, &tm_hour);
  runtime.address_space().ReadU32(tm_address + 12, &tm_mday);
  runtime.address_space().ReadU32(tm_address + 16, &tm_mon);
  runtime.address_space().ReadU32(tm_address + 20, &tm_year);
  runtime.address_space().ReadU32(tm_address + 24, &tm_wday);
  runtime.address_space().ReadU32(tm_address + 28, &tm_yday);
  pass &= Check(gmtime_r_result.ok &&
                    gmtime_r_result.value == tm_address && tm_sec == 0 &&
                    tm_min == 0 && tm_hour == 0 && tm_mday == 1 &&
                    tm_mon == 0 && tm_year == 70 && tm_wday == 4 &&
                    tm_yday == 0,
                "Guest gmtime_r reports the UTC epoch");
  NativeCallResult timegm_result = call("timegm", {tm_address});
  pass &= Check(timegm_result.ok && timegm_result.value == 0,
                "Guest timegm converts the UTC epoch");
  NativeCallResult localtime_r_result =
      call("localtime_r", {time_value_address, tm_address});
  NativeCallResult mktime_result = call("mktime", {tm_address});
  pass &= Check(localtime_r_result.ok &&
                    localtime_r_result.value == tm_address &&
                    mktime_result.ok && mktime_result.value == 0,
                "Guest localtime_r/mktime round-trip the epoch");

  const uint64_t relative_path = string_address("relative.txt");
  file = call("fopen", {relative_path, write_mode});
  closed = file.value == 0 ? NativeCallResult{} : call("fclose", {file.value});
  const uint64_t renamed_path = string_address("renamed.txt");
  NativeCallResult renamed = call("rename", {relative_path, renamed_path});
  if (file.value == 0 || closed.value != 0 || renamed.value != 0 ||
      ::access((data_root + "/directory/renamed.txt").c_str(), F_OK) != 0) {
    std::cerr << "relative fopen=" << file.value << " close=" << closed.value
              << " rename=" << renamed.value << " ok=" << renamed.ok
              << " rename_error=" << renamed.error
              << " errno=" << guest_errno() << "\n";
  }
  pass &= Check(file.value != 0 && closed.value == 0 &&
                    renamed.value == 0 &&
                    ::access((data_root + "/directory/renamed.txt").c_str(),
                             F_OK) == 0,
                "Guest relative fopen/chdir/rename stay in the virtual root");

  NativeCallResult traversal = call(
      "mkdir", {string_address(package_root + "/../../escape"), 0700});
  NativeCallResult host_access =
      call("access", {string_address("/etc/passwd"), F_OK});
  const uint32_t host_access_errno = guest_errno();
  pass &= Check(traversal.value != 0 && host_access.value != 0 &&
                    host_access_errno == EACCES,
                "Guest libc rejects traversal and host-private paths");

  const std::string outside_link = data_root + "/outside-link";
  if (::symlink(outside_root.c_str(), outside_link.c_str()) != 0) return 1;
  NativeCallResult escaped =
      call("fopen", {string_address(package_root + "/outside-link/file"),
                     string_address("w")});
  const uint32_t escaped_errno = guest_errno();
  if (escaped.value != 0) {
    std::cerr << "symlink escape fopen=" << escaped.value
              << " ok=" << escaped.ok << " error=" << escaped.error
              << " errno=" << guest_errno() << "\n";
  }
  pass &= Check(escaped.value == 0 && escaped_errno == EACCES,
                "Guest fopen rejects symlink escapes from the data root");

  NativeCallResult link_created =
      call("symlink", {string_address("/etc/passwd"),
                       string_address("host-link")});
  NativeCallResult linked_open =
      call("fopen", {string_address("host-link"), string_address("r")});
  NativeCallResult link_target =
      call("readlink", {string_address("host-link"), output, 128});
  std::vector<char> link_text(129, '\0');
  if (link_target.value <= 128) {
    runtime.address_space().Read(
        output, link_text.data(), static_cast<size_t>(link_target.value));
  }
  if (link_created.value != 0 || linked_open.value != 0 ||
      link_target.value != 11) {
    std::cerr << "symlink create=" << link_created.value
              << " open=" << linked_open.value
              << " readlink=" << link_target.value
              << " text=" << link_text.data()
              << " errno=" << guest_errno() << "\n";
  }
  pass &= Check(link_created.value == 0 && linked_open.value == 0 &&
                    link_target.value == 11 &&
                    std::string(link_text.data()) == "/etc/passwd",
                "Guest symlink creation is confined and readlink is projected");

  NativeCallResult canonical =
      call("realpath", {string_address("../fopen.txt"), output});
  std::vector<char> canonical_text(4096, '\0');
  runtime.address_space().Read(output, canonical_text.data(), 4095);
  if (canonical.value != output ||
      std::string(canonical_text.data()) != package_root + "/fopen.txt") {
    std::cerr << "realpath value=" << canonical.value
              << " text=" << canonical_text.data()
              << " error=" << canonical.error
              << " errno=" << guest_errno() << "\n";
  }
  pass &= Check(canonical.value == output &&
                    std::string(canonical_text.data()) ==
                        package_root + "/fopen.txt",
                "Guest realpath returns a Guest path instead of a host path");

  NativeCallResult truncate =
      call("truncate", {string_address(package_root + "/fopen.txt"), 4});
  struct stat truncated {};
  pass &= Check(truncate.value == 0 &&
                    ::stat((data_root + "/fopen.txt").c_str(), &truncated) ==
                        0 &&
                    truncated.st_size == 4,
                "Guest truncate follows the VFS-resolved host file");

  const std::string sendfile_source =
      data_root + "/sendfile-source.bin";
  const int sendfile_source_host =
      ::open(sendfile_source.c_str(),
             O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
  if (sendfile_source_host < 0 ||
      ::write(sendfile_source_host, "hello", 5) != 5) {
    return 1;
  }
  ::close(sendfile_source_host);
  NativeCallResult sendfile_input = call(
      "open", {string_address(package_root + "/sendfile-source.bin"), 0});
  constexpr uint64_t kGuestO_wronly = 1;
  constexpr uint64_t kGuestO_create = 0100;
  constexpr uint64_t kGuestO_truncate = 01000;
  NativeCallResult sendfile_output = call(
      "open", {string_address(package_root + "/sendfile-offset.bin"),
               kGuestO_wronly | kGuestO_create | kGuestO_truncate, 0600});
  const uint64_t sendfile_offset =
      runtime.AllocateGuestMemory(sizeof(uint64_t), 16, &allocation_error);
  runtime.address_space().WriteU64(sendfile_offset, 0);
  NativeCallResult offset_copy = call(
      "sendfile", {sendfile_output.value, sendfile_input.value,
                   sendfile_offset, 5});
  call("close", {sendfile_output.value});
  uint64_t observed_offset = 0;
  runtime.address_space().ReadU64(sendfile_offset, &observed_offset);
  std::ifstream offset_output(data_root + "/sendfile-offset.bin",
                              std::ios::binary);
  const std::string offset_bytes(
      (std::istreambuf_iterator<char>(offset_output)),
      std::istreambuf_iterator<char>());
  if (offset_copy.value != 5 || observed_offset != 5 ||
      offset_bytes != "hello") {
    std::cerr << "sendfile offset in=" << sendfile_input.value
              << " out=" << sendfile_output.value
              << " copied=" << offset_copy.value
              << " offset=" << observed_offset << " bytes=" << offset_bytes
              << " errno=" << guest_errno() << "\n";
  }
  pass &= Check(sendfile_input.value != UINT64_MAX &&
                    sendfile_output.value != UINT64_MAX &&
                    offset_copy.value == 5 && observed_offset == 5 &&
                    offset_bytes == "hello",
                "Guest sendfile copies through Guest FDs and offset memory");
  NativeCallResult sendfile_output_position = call(
      "open", {string_address(package_root + "/sendfile-position.bin"),
               kGuestO_wronly | kGuestO_create | kGuestO_truncate, 0600});
  NativeCallResult position_copy =
      call("sendfile", {sendfile_output_position.value, sendfile_input.value,
                        0, 5});
  call("close", {sendfile_output_position.value});
  std::ifstream position_output(data_root + "/sendfile-position.bin",
                                std::ios::binary);
  const std::string position_bytes(
      (std::istreambuf_iterator<char>(position_output)),
      std::istreambuf_iterator<char>());
  if (position_copy.value != 5 || position_bytes != "hello") {
    std::cerr << "sendfile position out=" << sendfile_output_position.value
              << " copied=" << position_copy.value
              << " bytes=" << position_bytes
              << " errno=" << guest_errno() << "\n";
  }
  pass &= Check(sendfile_output_position.value != UINT64_MAX &&
                    position_copy.value == 5 && position_bytes == "hello",
                "Guest sendfile supports current input position");
  call("close", {sendfile_input.value});

  NativeCallResult chmod =
      call("fchmodat", {static_cast<uint64_t>(-100),
                        string_address(package_root + "/fopen.txt"), 0600, 0});
  struct stat chmod_stat {};
  pass &= Check(chmod.value == 0 &&
                    ::stat((data_root + "/fopen.txt").c_str(), &chmod_stat) ==
                        0 &&
                    (chmod_stat.st_mode & 0777) == 0600,
                "Guest fchmodat resolves the same confined path");

  NativeCallResult chmod_path =
      call("chmod", {string_address(package_root + "/fopen.txt"), 0644});
  struct stat chmod_path_stat {};
  NativeCallResult chown_ok =
      call("chown", {string_address(package_root + "/fopen.txt"), 20001,
                     20001});
  NativeCallResult chown_root =
      call("chown", {string_address(package_root + "/fopen.txt"), 0, 0});
  NativeCallResult lchown_ok =
      call("lchown", {string_address("host-link"), 20001, 20001});
  NativeCallResult fchown_fd =
      call("open", {string_address(package_root + "/fopen.txt"), 2});
  NativeCallResult fchown_ok =
      fchown_fd.value == UINT64_MAX
          ? NativeCallResult{}
          : call("fchown", {fchown_fd.value, 20001, 20001});
  if (fchown_fd.value != UINT64_MAX) call("close", {fchown_fd.value});
  pass &= Check(chmod_path.value == 0 &&
                    ::stat((data_root + "/fopen.txt").c_str(),
                           &chmod_path_stat) == 0 &&
                    (chmod_path_stat.st_mode & 0777) == 0644 &&
                    chown_ok.value == 0 &&
                    chown_root.value == UINT64_MAX && lchown_ok.value == 0 &&
                    fchown_ok.value == 0,
                "Guest chmod/chown stay on virtual paths and identities");
  const uint64_t link_source =
      string_address(package_root + "/fopen.txt");
  const uint64_t hard_link_destination =
      string_address(package_root + "/linkat.txt");
  NativeCallResult linkat =
      call("linkat", {static_cast<uint64_t>(-100), link_source,
                      static_cast<uint64_t>(-100), hard_link_destination, 0});
  const uint64_t symlink_target = string_address("fopen.txt");
  const uint64_t symlink_destination =
      string_address(package_root + "/symlinkat.txt");
  NativeCallResult symlinkat =
      call("symlinkat", {symlink_target, static_cast<uint64_t>(-100),
                         symlink_destination});
  NativeCallResult fchmodat2 =
      call("fchmodat2", {static_cast<uint64_t>(-100),
                         hard_link_destination, 0600, 0});
  NativeCallResult fchownat =
      call("fchownat", {static_cast<uint64_t>(-100), hard_link_destination,
                        20001, 20001, 0});
  NativeCallResult fchownat_root =
      call("fchownat", {static_cast<uint64_t>(-100), hard_link_destination, 0,
                        0, 0});
  struct stat hard_link_stat {};
  pass &= Check(linkat.value == 0 && symlinkat.value == 0 &&
                    ::access((data_root + "/linkat.txt").c_str(), F_OK) == 0 &&
                    ::access((data_root + "/symlinkat.txt").c_str(), F_OK) ==
                        0 &&
                    fchmodat2.value == 0 &&
                    ::stat((data_root + "/linkat.txt").c_str(),
                           &hard_link_stat) == 0 &&
                    (hard_link_stat.st_mode & 0777) == 0600 &&
                    fchownat.value == 0 &&
                    fchownat_root.value == UINT64_MAX,
                "Guest linkat/symlinkat and fchmodat2/fchownat stay confined");

  NativeCallResult statfs =
      call("statfs", {string_address(package_root), output});
  pass &= Check(statfs.value == 0,
                "Guest statfs resolves the configured data root");

  NativeCallResult removed =
      call("remove", {string_address(package_root + "/directory/renamed.txt")});
  if (removed.value != 0) {
    std::cerr << "remove value=" << removed.value << " ok=" << removed.ok
              << " error=" << removed.error
              << " errno=" << guest_errno() << "\n";
  }
  pass &= Check(removed.value == 0 &&
                    ::access((data_root + "/directory/renamed.txt").c_str(),
                             F_OK) != 0,
                "Guest remove cannot bypass the shared path policy");

  return pass ? 0 : 1;
}
