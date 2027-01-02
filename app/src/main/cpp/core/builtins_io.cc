// java.io（File/Stream/RandomAccessFile/PrintStream）+ java.net socket/InetAddress 面。
// 纯移动自 core/builtins.cc（零行为变更；注册/绑定仍在 registrar）。

#include "core/builtins.h"
#include "core/boot_network.h"
#include "runtime_lib/diag_log.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <new>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <time.h>
#include <unordered_map>
#include <utility>
#include <vector>

#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/time.h>
#include <unistd.h>
#include <pthread.h>

#include <dirent.h>
#include <ifaddrs.h>
#include <zlib.h>
#include <net/if.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <arpa/inet.h>

#if defined(__ANDROID__)
#include <android/log.h>
#include <jni.h>

extern "C" JNIEXPORT jstring JNICALL
Java_com_nestvm_host_NativeBridge_nativeSocketDiag(JNIEnv* env, jclass, jint fd) {
  int soerr = -1; socklen_t sl = sizeof(soerr);
  int rc = ::getsockopt(fd, SOL_SOCKET, SO_ERROR, &soerr, &sl);
  int flags = ::fcntl(fd, F_GETFL, 0);
  int fderr = errno;
  int type = -1; sl = sizeof(type);
  ::getsockopt(fd, SOL_SOCKET, SO_TYPE, &type, &sl);
  struct tcp_info ti{};
  socklen_t tl = sizeof(ti);
  int trc = ::getsockopt(fd, IPPROTO_TCP, TCP_INFO, &ti, &tl);
  struct linger lg{};
  socklen_t ll = sizeof(lg);
  ::getsockopt(fd, SOL_SOCKET, SO_LINGER, &lg, &ll);
  char buf[512];
  std::snprintf(buf, sizeof(buf),
                "getsockopt_rc=%d soerr=%d flags=%x(ferr=%d) type=%d tcp_rc=%d state=%u "
                "rto=%u rcv_ssthresh=%u snd_cwnd=%u linger=%d,%d",
                rc, soerr, flags, fderr, type, trc, (unsigned)ti.tcpi_state,
                (unsigned)ti.tcpi_rto, (unsigned)ti.tcpi_rcv_ssthresh,
                (unsigned)ti.tcpi_snd_cwnd, (int)lg.l_onoff, (int)lg.l_linger);
  return env->NewStringUTF(buf);
}

#endif

#include "core/exception.h"
#include "core/lib_object_factory.h"

#include "core/class_linker.h"
#include "core/process_context.h"
#include "core/intrinsic.h"
#include "core/interpreter.h"
#include "classpath/loader_registry.h"
#include "apk_resources/session.h"


#include "core/builtins_api/common.h"
#include "core/builtins_api/system.h"
#include "core/builtins_api/reflect.h"
#include "core/builtins_api/string.h"
#include "core/builtins_api/builtins.h"
#include "core/builtins_api/unsafe.h"
#include "core/builtins_api/classloader.h"
#include "core/builtins_api/thread.h"
#include "core/builtins_api/io.h"
#include "core/builtins_io_internal.h"
#include "core/builtins_reflect_internal.h"
#include "core/builtins_api/exceptions.h"

namespace nestvm::runtime {
using namespace object_access;

// ---- java.io 文件 IO native 面（Q2 lib 类 VM 语义缝：POSIX 直通）----
// §31.4 归位：FileInputStream/FileDescriptor 类定义走 lib，VM 语义（文件 IO）
// 以 native 面补进 lib 类。字段契约（vm_types.h 槽面）：
//   FileInputStream.fd (Ljava/io/FileDescriptor;)；FileDescriptor.fd (I 低 4 字节)。
// 链上首用：sun.security.provider.SeedGenerator 读 /dev/urandom（SHA1PRNG 熵源）。
namespace {
int CooperativePoll(int fd, short events, long long deadline_ms);
void UntrackLocalSocketFd(int fd);

std::string GuestPackageName() {
  VObject* info = GetContextApplicationInfo();
  if (info == nullptr || info->klass == nullptr) return "";
  VField* field = FindInstField(info->klass, "packageName");
  if (field == nullptr) return "";
  ObjHeader* value = nullptr;
  std::memcpy(&value, info->field_data() + field->offset, sizeof(value));
  if (value == nullptr) return "";
  return static_cast<VString*>(value)->ToModifiedUtf8();
}

std::string GuestCommName(const std::string& package_name) {
  if (package_name.size() <= 15) return package_name;
  return package_name.substr(package_name.size() - 15);
}

std::string GuestSelinuxLabel(int32_t uid) {
  const int32_t app_id = uid >= 10000 ? uid - 10000 : uid;
  const int32_t low = app_id & 0xff;
  const int32_t high = 256 + ((app_id >> 8) & 0xff);
  return "u:r:untrusted_app:s0:c" + std::to_string(low) + ",c" +
         std::to_string(high) + ",c512,c768";
}

// 解析 /proc/self|thread-self|<guest_pid>[/task/<tid>]/<suffix>。
// 返回 suffix（如 attr/current、task/123/status 中的 status）与可选 task tid。
bool ParseGuestProcPath(const std::string& path, std::string* suffix,
                        int32_t* task_tid) {
  if (path.compare(0, 6, "/proc/") != 0) return false;
  const size_t slash = path.find('/', 6);
  if (slash == std::string::npos) return false;
  const std::string owner = path.substr(6, slash - 6);
  const uint32_t guest_pid = GetContextProcessPid();
  if (owner != "self" && owner != "thread-self" &&
      owner != std::to_string(::getpid()) &&
      (guest_pid == 0 || owner != std::to_string(guest_pid))) {
    return false;
  }
  std::string rest = path.substr(slash + 1);
  if (rest.rfind("task/", 0) == 0) {
    const size_t tid_end = rest.find('/', 5);
    if (tid_end == std::string::npos || tid_end == 5) return false;
    const std::string tid_text = rest.substr(5, tid_end - 5);
    for (char c : tid_text) {
      if (c < '0' || c > '9') return false;
    }
    if (task_tid != nullptr) {
      *task_tid = static_cast<int32_t>(std::strtol(tid_text.c_str(), nullptr, 10));
    }
    rest = rest.substr(tid_end + 1);
  }
  *suffix = rest;
  return true;
}

bool ReadHostFile(const std::string& path, std::string* content) {
  std::string host_path = path;
  const uint32_t guest_pid = GetContextProcessPid();
  if (guest_pid != 0) {
    const std::string pid_prefix = "/proc/" + std::to_string(guest_pid);
    if (host_path == pid_prefix) {
      host_path = "/proc/self";
    } else if (host_path.rfind(pid_prefix + "/", 0) == 0) {
      host_path = "/proc/self" + host_path.substr(pid_prefix.size());
    }
  }
  std::ifstream input(host_path, std::ios::binary);
  if (!input) return false;
  content->assign(std::istreambuf_iterator<char>(input),
                  std::istreambuf_iterator<char>());
  return true;
}

void ReplaceStatusIdentity(std::string* content, const std::string& process_name,
                           int32_t tid, int32_t tgid, int32_t uid,
                           int32_t ppid) {
  std::string out;
  out.reserve(content->size() + 128);
  const std::string group_line =
      "Groups:\t3003 9997 " + std::to_string(uid + 10000) + " " +
      std::to_string(uid + 40000);
  size_t pos = 0;
  bool saw_groups = false;
  while (pos < content->size()) {
    size_t end = content->find('\n', pos);
    if (end == std::string::npos) end = content->size();
    std::string line = content->substr(pos, end - pos);
    if (line.rfind("Name:", 0) == 0) {
      line = "Name:\t" + process_name;
    } else if (line.rfind("Tgid:", 0) == 0) {
      line = "Tgid:\t" + std::to_string(tgid);
    } else if (line.rfind("Pid:", 0) == 0) {
      line = "Pid:\t" + std::to_string(tid);
    } else if (line.rfind("PPid:", 0) == 0) {
      line = "PPid:\t" + std::to_string(ppid);
    } else if (line.rfind("Uid:", 0) == 0) {
      line = "Uid:\t" + std::to_string(uid) + "\t" + std::to_string(uid) +
             "\t" + std::to_string(uid) + "\t" + std::to_string(uid);
    } else if (line.rfind("Gid:", 0) == 0) {
      line = "Gid:\t" + std::to_string(uid) + "\t" + std::to_string(uid) +
             "\t" + std::to_string(uid) + "\t" + std::to_string(uid);
    } else if (line.rfind("TracerPid:", 0) == 0) {
      line = "TracerPid:\t0";
    } else if (line.rfind("Groups:", 0) == 0) {
      line = group_line;
      saw_groups = true;
    }
    out.append(line);
    if (end < content->size()) out.push_back('\n');
    pos = end + 1;
  }
  if (!saw_groups) {
    if (!out.empty() && out.back() != '\n') out.push_back('\n');
    out.append(group_line);
    if (!content->empty() && content->back() == '\n') out.push_back('\n');
  }
  if (!content->empty() && content->back() == '\n' &&
      (out.empty() || out.back() != '\n')) {
    out.push_back('\n');
  }
  content->swap(out);
}

std::string VirtualizeCgroup(std::string content, int32_t uid, int32_t pid) {
  auto replace_ids = [&content](const std::string& prefix, int32_t value) {
    const std::string replacement = prefix + std::to_string(value);
    size_t pos = 0;
    while ((pos = content.find(prefix, pos)) != std::string::npos) {
      size_t end = pos + prefix.size();
      while (end < content.size() && content[end] >= '0' && content[end] <= '9') {
        ++end;
      }
      if (end > pos + prefix.size()) {
        content.replace(pos, end - pos, replacement);
        pos += replacement.size();
      } else {
        pos += prefix.size();
      }
    }
  };
  replace_ids("uid_", uid);
  replace_ids("pid_", pid);
  return content;
}

std::string RewriteStat(std::string content, int32_t pid,
                        const std::string& process_name, int32_t ppid) {
  const size_t open = content.find('(');
  const size_t close = content.find(')');
  if (open == std::string::npos || close == std::string::npos || close <= open) {
    return content;
  }
  const std::string rest = content.substr(close + 1);
  std::string out = std::to_string(pid) + " (" + process_name + ")";
  size_t i = 0;
  int field = 0;
  while (i < rest.size()) {
    if (rest[i] == ' ' || rest[i] == '\n' || rest[i] == '\t') {
      out.push_back(rest[i]);
      ++i;
      continue;
    }
    size_t j = i;
    while (j < rest.size() && rest[j] != ' ' && rest[j] != '\n' &&
           rest[j] != '\t') {
      ++j;
    }
    std::string token = rest.substr(i, j - i);
    ++field;
    // state 固定为 R 保证两次读取（self/pid）快照一致；第 2 字段替换 ppid。
    if (field == 1) token = "R";
    if (field == 2) token = std::to_string(ppid);
    out.append(token);
    i = j;
  }
  return out;
}

bool GuestProcContent(const std::string& path, std::string* content,
                      int32_t parent_pid) {
  const std::string package_name = GuestPackageName();
  if (package_name.empty()) return false;
  const std::string process_name_override = GetContextProcessNameOverride();
  const std::string proc_cmdline =
      process_name_override.empty() ? package_name : process_name_override;
  std::string suffix;
  int32_t task_tid = 0;
  if (!ParseGuestProcPath(path, &suffix, &task_tid)) return false;
  const std::string process_name = GuestCommName(proc_cmdline);
  int32_t pid = static_cast<int32_t>(GetContextProcessPid());
  if (pid == 0) pid = static_cast<int32_t>(::getpid());
  int32_t uid = static_cast<int32_t>(GetContextProcessUid());
  if (uid == 0) uid = static_cast<int32_t>(::getuid());
  if (parent_pid == 0) parent_pid = 1000;
  if (suffix == "cmdline") {
    content->assign(proc_cmdline);
    content->push_back('\0');
    return true;
  }
  if (suffix == "comm") {
    *content = process_name + "\n";
    return true;
  }
  if (suffix == "status" && ReadHostFile("/proc/self/status", content)) {
    const int32_t tid = task_tid > 0 ? task_tid : pid;
    ReplaceStatusIdentity(content, process_name, tid, pid, uid, parent_pid);
    return true;
  }
  if (suffix == "stat" && ReadHostFile("/proc/self/stat", content)) {
    const int32_t tid = task_tid > 0 ? task_tid : pid;
    *content = RewriteStat(*content, tid, process_name, parent_pid);
    return true;
  }
  if (suffix == "attr/current") {
    *content = GuestSelinuxLabel(uid);
    return true;
  }
  if (suffix == "maps" && ReadHostFile("/proc/self/maps", content)) {
    return true;
  }
  if (suffix == "syscall" && ReadHostFile("/proc/self/syscall", content)) {
    return true;
  }
  if (suffix == "cgroup" && ReadHostFile("/proc/self/cgroup", content)) {
    *content = VirtualizeCgroup(std::move(*content), uid, pid);
    return true;
  }
  return false;
}

int PipeContent(const std::string& content) {
  int fds[2] = {-1, -1};
  if (::pipe(fds) != 0) return -1;
  size_t written = 0;
  while (written < content.size()) {
    const ssize_t count =
        ::write(fds[1], content.data() + written, content.size() - written);
    if (count <= 0) {
      ::close(fds[0]);
      ::close(fds[1]);
      return -1;
    }
    written += static_cast<size_t>(count);
  }
  ::close(fds[1]);
  return fds[0];
}

VObject* FISDescriptor(VMState& state, VObject* self, bool* ok) {
  if (self == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "FileInputStream receiver");
    *ok = false;
    return nullptr;
  }
  VField* f = FindInstField(self->klass, "fd");
  VObject* fdobj = nullptr;
  if (f != nullptr) {
    std::memcpy(&fdobj, self->field_data() + f->offset, sizeof(fdobj));
  }
  if (fdobj == nullptr) {
    state.ThrowNew("Ljava/lang/IOException;", "FileInputStream is closed");
    *ok = false;
    return nullptr;
  }
  return fdobj;
}
}  // namespace

// 供其他文件系统 intrinsic（RandomAccessFile 等）共用 /proc/<guest>/... 投影。
bool ReadGuestVirtualFile(VMState &state, const std::string &path,
                          std::string *content) {
  if (content == nullptr) return false;
  return GuestProcContent(path, content, state.guest.services.vm_parent_process_id);
}

int32_t FDHostFd(VObject* fdobj) {
  if (fdobj == nullptr) return -1;
  VField* f = FindInstField(fdobj->klass, "fd");
  if (f == nullptr) return -1;
  return GetIField(fdobj, f->offset);
}

void FDSetHostFd(VObject* fdobj, int32_t hostfd) {
  if (fdobj == nullptr) return;
  VField* f = FindInstField(fdobj->klass, "fd");
  if (f != nullptr) SetIField(fdobj, f->offset, hostfd);
}
Value FISInitIDs(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state; (void)self; (void)args; (void)n; (void)ok;
  return Value{};
}

Value FISOpen0(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  if (n < 1 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "open0 path");
    *ok = false;
    return Value{};
  }
  VObject* fdobj = FISDescriptor(state, self, ok);
  if (!*ok) return Value{};
  std::string path = Mutf8Arg(args[0]);
  std::string guest_proc;
  const int32_t parent_pid = state.guest.services.vm_parent_process_id;
  int hostfd = -1;
  std::string proc_suffix;
  int32_t proc_task_tid = 0;
  if (ParseGuestProcPath(path, &proc_suffix, &proc_task_tid) &&
      proc_suffix == "maps") {
    // maps 可能远大于 pipe 缓冲（64KB），用 memfd 承载；并短暂缓存同一份
    // 快照，保证 /proc/self/maps 与 /proc/<guest_pid>/maps 读到的内容一致
    // （宿主 runtime 可能在两次读取间创建 JIT/线程映射）。
    static std::mutex maps_mutex;
    static std::string maps_cache;
    static std::chrono::steady_clock::time_point maps_at{};
    {
      std::lock_guard<std::mutex> lock(maps_mutex);
      const auto now = std::chrono::steady_clock::now();
      if (maps_cache.empty() ||
          now - maps_at > std::chrono::seconds(5)) {
        std::ifstream input("/proc/self/maps", std::ios::binary);
        maps_cache.assign(std::istreambuf_iterator<char>(input),
                          std::istreambuf_iterator<char>());
        maps_at = now;
      }
      hostfd = ::memfd_create("guest_maps", MFD_CLOEXEC);
      if (hostfd >= 0 && !maps_cache.empty()) {
        size_t written = 0;
        while (written < maps_cache.size()) {
          ssize_t n = ::write(hostfd, maps_cache.data() + written,
                              maps_cache.size() - written);
          if (n <= 0) break;
          written += static_cast<size_t>(n);
        }
        ::lseek(hostfd, 0, SEEK_SET);
      }
    }
  } else if (GuestProcContent(path, &guest_proc, parent_pid)) {
    hostfd = PipeContent(guest_proc);
  } else {
    hostfd = ::open(VmPathToHost(path).c_str(), O_RDONLY);
  }
  if (hostfd < 0) {
    state.ThrowNew("Ljava/io/FileNotFoundException;", path + " (" + std::strerror(errno) + ")");
    *ok = false;
    return Value{};
  }
  FDSetHostFd(fdobj, hostfd);
  return Value{};
}

Value FISRead0(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args; (void)n;
  VObject* fdobj = FISDescriptor(state, self, ok);
  if (!*ok) return Value{};
  int32_t hostfd = FDHostFd(fdobj);
  int ready = CooperativePoll(hostfd, POLLIN, -1);
  if (ready <= 0) {
    state.ThrowNew("Ljava/io/IOException;", ready < 0 ? std::strerror(errno)
                                                       : "Read timed out");
    *ok = false;
    return Value{};
  }
  unsigned char b = 0;
  ssize_t r = ::read(hostfd, &b, 1);
  if (r < 0) {
    state.ThrowNew("Ljava/lang/IOException;", std::strerror(errno));
    *ok = false;
    return Value{};
  }
  Value out{};
  out.i = r == 0 ? -1 : static_cast<int32_t>(b);
  return out;
}

Value FISReadBytes(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  if (n < 3 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "readBytes buffer");
    *ok = false;
    return Value{};
  }
  VObject* fdobj = FISDescriptor(state, self, ok);
  if (!*ok) return Value{};
  VArray* buf = static_cast<VArray*>(args[0].ref);
  int32_t off = args[1].i;
  int32_t len = args[2].i;
  if (off < 0 || len < 0 || off > buf->length - len) {
    state.ThrowNew("Ljava/lang/IndexOutOfBoundsException;", "readBytes range");
    *ok = false;
    return Value{};
  }
  if (len == 0) {
    Value out{};
    out.i = 0;
    return out;
  }
  int32_t hostfd = FDHostFd(fdobj);
  int ready = CooperativePoll(hostfd, POLLIN, -1);
  if (ready <= 0) {
    state.ThrowNew("Ljava/io/IOException;", ready < 0 ? std::strerror(errno)
                                                       : "Read timed out");
    *ok = false;
    return Value{};
  }
  // 直接读进 guest byte[] 数据区：guest heap 非移动且 args[0] 根住数组，
  // 省去每次 read 的临时 vector 分配+memcpy（实测 25s 8.2 万次/80MB churn）。
  unsigned char* dst = buf->data() + static_cast<size_t>(off);
  ssize_t r = ::read(hostfd, dst, static_cast<size_t>(len));
  if (r < 0) {
    state.ThrowNew("Ljava/io/IOException;", std::strerror(errno));
    *ok = false;
    return Value{};
  }
  Value out{};
  // EOF 口径与单字节 FISRead0 统一（Android/InputStream：len>0 且读到尾
  // 返回 -1；len==0 形已在上方返回 0）。
  out.i = r == 0 ? -1 : static_cast<int32_t>(r);
  return out;
}

Value FISSkip0(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)n;
  VObject* fdobj = FISDescriptor(state, self, ok);
  if (!*ok) return Value{};
  int32_t hostfd = FDHostFd(fdobj);
  off_t before = ::lseek(hostfd, 0, SEEK_CUR);
  off_t after = ::lseek(hostfd, static_cast<off_t>(args[0].l), SEEK_CUR);
  Value out{};
  out.l = (before >= 0 && after >= 0) ? static_cast<int64_t>(after - before) : 0;
  return out;
}

Value FISAvailable0(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args; (void)n;
  VObject* fdobj = FISDescriptor(state, self, ok);
  if (!*ok) return Value{};
  int32_t hostfd = FDHostFd(fdobj);
  Value out{};
  struct stat st;
  if (::fstat(hostfd, &st) == 0 && S_ISREG(st.st_mode)) {
    off_t cur = ::lseek(hostfd, 0, SEEK_CUR);
    if (cur >= 0 && st.st_size > cur) out.i = static_cast<int32_t>(st.st_size - cur);
  }
  return out;
}

Value FDInitIDs(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state; (void)self; (void)args; (void)n; (void)ok;
  return Value{};
}

Value FDClose0(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args; (void)n; (void)ok;
  if (self != nullptr) {
    int32_t hostfd = FDHostFd(self);
    if (hostfd >= 0) {
      UntrackLocalSocketFd(hostfd);
      ::close(hostfd);
      FDSetHostFd(self, -1);
    }
  }
  (void)state;
  return Value{};
}

Value FDSync(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args; (void)n;
  int32_t hostfd = self != nullptr ? FDHostFd(self) : -1;
  if (hostfd < 0 || ::fsync(hostfd) != 0) {
    state.ThrowNew("Ljava/io/SyncFailedException;", std::strerror(errno));
    *ok = false;
  }
  return Value{};
}

Value FDGetHandle(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state; (void)self; (void)args; (void)n; (void)ok;
  Value r{};
  r.l = -1;  // POSIX 无 handle 概念
  return r;
}

Value FDGetAppend(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state; (void)self; (void)args; (void)n; (void)ok;
  Value r{};
  r.i = 0;
  return r;
}

Value FCCleanupClose0(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self; (void)ok;
  if (n >= 1 && args[0].i >= 0) {
    ::close(args[0].i);
  }
  (void)state;
  return Value{};
}

// ---- java.io.FileOutputStream native 面（java.io 文件面补全：POSIX 直通）----
// java.net socket 缝的 SocketOutputStream extends FileOutputStream（<clinit> 走
// initIDs）；文件写出面 open0/write/writeBytes 与 FileInputStream 镜像。
namespace {
VObject* FOSDescriptor(VMState& state, VObject* self, bool* ok) {
  if (self == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "FileOutputStream receiver");
    *ok = false;
    return nullptr;
  }
  VField* f = FindInstField(self->klass, "fd");
  VObject* fdobj = nullptr;
  if (f != nullptr) {
    std::memcpy(&fdobj, self->field_data() + f->offset, sizeof(fdobj));
  }
  if (fdobj == nullptr) {
    state.ThrowNew("Ljava/io/IOException;", "FileOutputStream is closed");
    *ok = false;
    return nullptr;
  }
  return fdobj;
}

}  // namespace
Value FOSOpen0(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  if (n < 2 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "open0 path");
    *ok = false;
    return Value{};
  }
  VObject* fdobj = FOSDescriptor(state, self, ok);
  if (!*ok) return Value{};
  std::string path = Mutf8Arg(args[0]);
  bool append = args[1].i != 0;
  int flags = O_CREAT | O_WRONLY | (append ? O_APPEND : O_TRUNC);
  int hostfd = ::open(VmPathToHost(path).c_str(), flags, 0666);
  if (hostfd < 0) {
    state.ThrowNew("Ljava/io/FileNotFoundException;",
                   path + " (" + std::strerror(errno) + ")");
    *ok = false;
    return Value{};
  }
  FDSetHostFd(fdobj, hostfd);
  return Value{};
}

Value FOSWriteByte(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  VObject* fdobj = FOSDescriptor(state, self, ok);
  if (!*ok) return Value{};
  int32_t hostfd = FDHostFd(fdobj);
  unsigned char b = static_cast<unsigned char>(n >= 1 ? args[0].i & 0xff : 0);
  ssize_t r;
  do {
    r = ::write(hostfd, &b, 1);
  } while (r < 0 && errno == EINTR);
  if (r != 1) {
    state.ThrowNew("Ljava/io/IOException;", std::strerror(errno));
    *ok = false;
  }
  return Value{};
}

Value FOSWriteBytes(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  if (n < 3 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "writeBytes buffer");
    *ok = false;
    return Value{};
  }
  VObject* fdobj = FOSDescriptor(state, self, ok);
  if (!*ok) return Value{};
  VArray* buf = static_cast<VArray*>(args[0].ref);
  int32_t off = args[1].i;
  int32_t len = args[2].i;
  if (off < 0 || len < 0 || off > buf->length - len) {
    state.ThrowNew("Ljava/lang/IndexOutOfBoundsException;", "writeBytes range");
    *ok = false;
    return Value{};
  }
  if (len == 0) return Value{};
  std::vector<unsigned char> tmp(static_cast<size_t>(len));
  std::memcpy(tmp.data(), buf->data() + static_cast<size_t>(off),
              static_cast<size_t>(len));
  int32_t hostfd = FDHostFd(fdobj);
  size_t sent = 0;
  while (sent < tmp.size()) {
    ssize_t r = ::write(hostfd, tmp.data() + sent, tmp.size() - sent);
    if (r < 0) {
      if (errno == EINTR) continue;
      state.ThrowNew("Ljava/io/IOException;", std::strerror(errno));
      *ok = false;
      return Value{};
    }
    sent += static_cast<size_t>(r);
  }
  return Value{};
}

// ---- java.io.File native 面（AOSP 形态：resolvePath + stat/目录 POSIX 直通）----
// §31.4 Q2：类定义走 lib，VM 语义（文件系统）以 native 面补进 lib 类。
// nativeToURI（java.net.URI 构造面）/nativeDeleteOnExit（VM 无退出泵）后置。
namespace {
std::string FileArg(const Value& v) {
  return VmPathToHost(Mutf8Arg(v));
}

Value NewBoundFileDescriptor(VMState& state, int hostfd, bool* ok) {
  VClass* fd_class = state.linker->FindClass("Ljava/io/FileDescriptor;");
  VObject* descriptor = fd_class != nullptr ? state.linker->AllocObject(fd_class) : nullptr;
  if (descriptor == nullptr) {
    if (hostfd >= 0) ::close(hostfd);
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "FileDescriptor allocation failed");
    *ok = false;
    return Value{};
  }
  FDSetHostFd(descriptor, hostfd);
  Value result{};
  result.ref = descriptor;
  return result;
}

Value NewDescriptorPair(VMState& state, int fds[2], bool* ok) {
  VClass* fd_class = state.linker->FindClass("Ljava/io/FileDescriptor;");
  VClass* array_class = fd_class != nullptr ? state.linker->FindArrayClass(fd_class) : nullptr;
  VArray* array = array_class != nullptr ? state.linker->AllocArray(array_class, 2) : nullptr;
  if (array == nullptr) {
    ::close(fds[0]);
    ::close(fds[1]);
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "FileDescriptor[] allocation failed");
    *ok = false;
    return Value{};
  }
  for (int i = 0; i < 2; i++) {
    VObject* descriptor = state.linker->AllocObject(fd_class);
    if (descriptor == nullptr) {
      ::close(fds[0]);
      ::close(fds[1]);
      state.ThrowNew("Ljava/lang/OutOfMemoryError;", "FileDescriptor allocation failed");
      *ok = false;
      return Value{};
    }
    FDSetHostFd(descriptor, fds[i]);
    ArrSetRef(array, i, descriptor);
  }
  Value result{};
  result.ref = array;
  return result;
}

VObject* SocketDescriptorArg(VObject* socket) {
  if (socket == nullptr) return nullptr;
  VObject* impl = reinterpret_cast<VObject*>(GetRefSlot(socket, socket->klass, "impl"));
  if (impl == nullptr) return nullptr;
  return reinterpret_cast<VObject*>(GetRefSlot(impl, impl->klass, "fd"));
}
}  // namespace

Value PFDOpen(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  if (n < 2 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "ParcelFileDescriptor.open path");
    *ok = false;
    return Value{};
  }
  int mode = args[1].i;
  int access = mode & 0x30000000;
  int flags = access == 0x10000000 ? O_RDONLY
      : access == 0x20000000 ? O_WRONLY
      : O_RDWR;
  if ((mode & 0x08000000) != 0) flags |= O_CREAT;
  if ((mode & 0x04000000) != 0) flags |= O_TRUNC;
  if ((mode & 0x02000000) != 0) flags |= O_APPEND;
#ifdef O_CLOEXEC
  flags |= O_CLOEXEC;
#endif
  std::string path = FileArg(args[0]);
  int hostfd = ::open(path.c_str(), flags, 0666);
  if (hostfd < 0) {
    state.ThrowNew("Ljava/io/FileNotFoundException;",
                   path + " (" + std::strerror(errno) + ")");
    *ok = false;
    return Value{};
  }
  return NewBoundFileDescriptor(state, hostfd, ok);
}

Value PFDDup(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  VObject* descriptor = n > 0 ? static_cast<VObject*>(args[0].ref) : nullptr;
  int hostfd = FDHostFd(descriptor);
  if (hostfd < 0) {
    state.ThrowNew("Ljava/io/IOException;", "Invalid FileDescriptor");
    *ok = false;
    return Value{};
  }
  int duplicate = ::fcntl(hostfd, F_DUPFD_CLOEXEC, 0);
  if (duplicate < 0) duplicate = ::dup(hostfd);
  if (duplicate < 0) {
    state.ThrowNew("Ljava/io/IOException;", std::strerror(errno));
    *ok = false;
    return Value{};
  }
  return NewBoundFileDescriptor(state, duplicate, ok);
}

Value PFDWrapFd(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  int hostfd = n > 0 ? args[0].i : -1;
  if (hostfd < 0) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "Invalid fd");
    *ok = false;
    return Value{};
  }
  return NewBoundFileDescriptor(state, hostfd, ok);
}

Value PFDFromSocket(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  VObject* descriptor =
      n > 0 ? SocketDescriptorArg(static_cast<VObject*>(args[0].ref)) : nullptr;
  int hostfd = FDHostFd(descriptor);
  if (hostfd < 0) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "Socket has no descriptor");
    *ok = false;
    return Value{};
  }
  int duplicate = ::dup(hostfd);
  if (duplicate < 0) {
    state.ThrowNew("Ljava/io/IOException;", std::strerror(errno));
    *ok = false;
    return Value{};
  }
  return NewBoundFileDescriptor(state, duplicate, ok);
}

Value PFDFromDatagramSocket(VMState& state, VObject* self, const Value* args, size_t n,
                            bool* ok) {
  return PFDFromSocket(state, self, args, n, ok);
}

Value PFDCreatePipe(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  (void)args;
  (void)n;
  int fds[2] = {-1, -1};
  if (::pipe(fds) != 0) {
    state.ThrowNew("Ljava/io/IOException;", std::string("pipe: ") + std::strerror(errno));
    *ok = false;
    return Value{};
  }
  return NewDescriptorPair(state, fds, ok);
}

Value PFDCreateSocketPair(VMState& state, VObject* self, const Value* args, size_t n,
                          bool* ok) {
  (void)self;
  (void)args;
  (void)n;
  int fds[2] = {-1, -1};
  if (::socketpair(AF_UNIX, SOCK_STREAM, 0, fds) != 0) {
    state.ThrowNew("Ljava/io/IOException;",
                   std::string("socketpair: ") + std::strerror(errno));
    *ok = false;
    return Value{};
  }
  return NewDescriptorPair(state, fds, ok);
}

Value PFDGetFd(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  (void)state;
  (void)ok;
  Value result{};
  result.i = FDHostFd(n > 0 ? static_cast<VObject*>(args[0].ref) : nullptr);
  return result;
}

Value PFDGetStatSize(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  (void)state;
  (void)ok;
  Value result{};
  result.l = -1;
  int hostfd = FDHostFd(n > 0 ? static_cast<VObject*>(args[0].ref) : nullptr);
  struct stat st{};
  if (hostfd >= 0 && ::fstat(hostfd, &st) == 0) result.l = st.st_size;
  return result;
}

Value PFDCloseFd(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  int hostfd = n > 0 ? args[0].i : -1;
  if (hostfd < 0) return Value{};
  UntrackLocalSocketFd(hostfd);
  if (::close(hostfd) != 0) {
    state.ThrowNew("Ljava/io/IOException;", std::strerror(errno));
    *ok = false;
    return Value{};
  }
  return Value{};
}

Value FileResolvePath(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self; (void)ok;
  // java.io.File.path is a Guest-visible name. VFS projection belongs only to
  // syscall/file-operation natives; applying it here corrupts child paths and
  // makes later native calls translate an already translated path again.
  std::string parent = (n >= 1 && args[0].ref != nullptr) ? Mutf8Arg(args[0]) : "";
  std::string child = (n >= 2 && args[1].ref != nullptr) ? Mutf8Arg(args[1]) : "";
  std::string joined;
  if (parent.empty()) {
    joined = child;
  } else if (child.empty()) {
    joined = parent;
  } else if (child.front() == '/') {
    joined = child;
  } else {
    joined = parent;
    if (joined.back() != '/') joined.push_back('/');
    joined += child;
  }
  // 归一化：折叠重复 '/'、消 "."、按栈退 ".."（保留根/相对首段）
  bool absolute = !joined.empty() && joined[0] == '/';
  std::vector<std::string> segs;
  size_t pos = 0;
  while (pos <= joined.size()) {
    size_t end = joined.find('/', pos);
    if (end == std::string::npos) end = joined.size();
    std::string seg = joined.substr(pos, end - pos);
    pos = end + 1;
    if (seg.empty() || seg == ".") continue;
    if (seg == "..") {
      if (!segs.empty() && segs.back() != "..") {
        segs.pop_back();
      } else if (!absolute) {
        segs.push_back(seg);
      }
      continue;
    }
    segs.push_back(seg);
  }
  std::string out = absolute ? "/" : "";
  for (size_t i = 0; i < segs.size(); i++) {
    if (i > 0) out += "/";
    out += segs[i];
  }
  if (out.empty()) out = absolute ? "/" : ".";
  VString* s = state.linker->AllocString(DecodeModifiedUtf8(out));
  Value r{};
  r.ref = s;
  return r;
}

Value FileNativeExists(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self; (void)state; (void)ok;
  struct stat st;
  Value r{};
  r.i = (n >= 1 && args[0].ref != nullptr && ::stat(FileArg(args[0]).c_str(), &st) == 0) ? 1 : 0;
  return r;
}

Value FileNativeIsFile(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self; (void)state; (void)ok;
  struct stat st;
  Value r{};
  r.i = (n >= 1 && args[0].ref != nullptr && ::stat(FileArg(args[0]).c_str(), &st) == 0 &&
         S_ISREG(st.st_mode))
            ? 1
            : 0;
  return r;
}

Value FileNativeIsDirectory(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self; (void)state; (void)ok;
  struct stat st;
  Value r{};
  r.i = (n >= 1 && args[0].ref != nullptr && ::stat(FileArg(args[0]).c_str(), &st) == 0 &&
         S_ISDIR(st.st_mode))
            ? 1
            : 0;
  return r;
}

Value FileNativeLength(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self; (void)state; (void)ok;
  struct stat st;
  Value r{};
  if (n >= 1 && args[0].ref != nullptr && ::stat(FileArg(args[0]).c_str(), &st) == 0) {
    r.l = static_cast<int64_t>(st.st_size);
  }
  return r;
}

namespace {
Value FileNativeAccessOp(VMState& state, VObject* self, const Value* args, size_t n, bool* ok,
                         int mode) {
  (void)self; (void)state; (void)ok;
  Value r{};
  r.i = (n >= 1 && args[0].ref != nullptr &&
         ::access(FileArg(args[0]).c_str(), mode) == 0)
            ? 1
            : 0;
  return r;
}

}  // namespace
Value FileNativeCanRead(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  return FileNativeAccessOp(state, self, args, n, ok, R_OK);
}
Value FileNativeCanWrite(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  return FileNativeAccessOp(state, self, args, n, ok, W_OK);
}
Value FileNativeCanExecute(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  return FileNativeAccessOp(state, self, args, n, ok, X_OK);
}

namespace {
Value FileNativeSetMode(VMState& state, VObject* self, const Value* args, size_t n, bool* ok,
                        mode_t bits, mode_t owner_bits) {
  (void)self; (void)ok;
  Value r{};
  if (n < 2 || args[0].ref == nullptr) return r;
  std::string path = FileArg(args[0]);
  struct stat st;
  if (::stat(path.c_str(), &st) != 0) return r;
  mode_t mode = st.st_mode;
  bool set = args[1].i != 0;
  bool owner_only = n >= 3 && args[2].i != 0;
  mode_t target = owner_only ? owner_bits : (owner_bits | (owner_bits >> 3) | (owner_bits >> 6));
  if (set) {
    mode |= target;
  } else {
    mode &= ~target;
  }
  r.i = ::chmod(path.c_str(), mode) == 0 ? 1 : 0;
  return r;
}

}  // namespace
Value FileNativeSetReadable(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  return FileNativeSetMode(state, self, args, n, ok, S_IRUSR, S_IRUSR);
}
Value FileNativeSetWritable(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  return FileNativeSetMode(state, self, args, n, ok, S_IWUSR, S_IWUSR);
}
Value FileNativeSetExecutable(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  return FileNativeSetMode(state, self, args, n, ok, S_IXUSR, S_IXUSR);
}

Value FileNativeLastModified(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self; (void)state; (void)ok;
  struct stat st;
  Value r{};
  if (n >= 1 && args[0].ref != nullptr && ::stat(FileArg(args[0]).c_str(), &st) == 0) {
    // Android 语义：File.lastModified() 返回毫秒时间戳，并保留亚秒精度。
#if defined(__APPLE__)
    r.l = static_cast<int64_t>(st.st_mtimespec.tv_sec) * 1000 +
          static_cast<int64_t>(st.st_mtimespec.tv_nsec / 1000000);
#else
    r.l = static_cast<int64_t>(st.st_mtim.tv_sec) * 1000 +
          static_cast<int64_t>(st.st_mtim.tv_nsec / 1000000);
#endif
  }
  return r;
}

Value FileNativeSetLastModified(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok) {
  (void)self; (void)state; (void)ok;
  Value r{};
  if (n < 2 || args[0].ref == nullptr) return r;
  std::string path = FileArg(args[0]);
  struct stat st;
  if (::stat(path.c_str(), &st) != 0) return r;
  struct timeval tv[2];
  tv[0].tv_sec = st.st_atime;
  tv[0].tv_usec = 0;
  tv[1].tv_sec = static_cast<time_t>(args[1].l / 1000);
  tv[1].tv_usec = static_cast<suseconds_t>((args[1].l % 1000) * 1000);
  r.i = ::utimes(path.c_str(), tv) == 0 ? 1 : 0;
  return r;
}

Value FileNativeSpace(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self; (void)state; (void)ok;
  Value r{};
  if (n < 2 || args[0].ref == nullptr) return r;
  struct statvfs vfs;
  std::string path = FileArg(args[0]);
  bool ok_stat = ::statvfs(path.c_str(), &vfs) == 0;
  if (!ok_stat) {
    // 虚拟外部存储目录可能尚未创建：回溯到最近存在的父目录查询容量，
    // 与直装在目录存在时的容量语义一致，避免调用方误判 0 可用空间。
    std::string probe = path;
    while (!probe.empty()) {
      size_t slash = probe.find_last_of('/');
      if (slash == std::string::npos) break;
      probe.resize(slash == 0 ? 1 : slash);
      if (::statvfs(probe.c_str(), &vfs) == 0) { ok_stat = true; break; }
      if (probe == "/") break;
    }
  }
  if (!ok_stat) return r;
  uint64_t blocks = vfs.f_blocks;
  uint64_t bsize = vfs.f_frsize;
  switch (args[1].i) {
    case 1: r.l = static_cast<int64_t>(blocks * bsize); break;  // total
    case 2: r.l = static_cast<int64_t>(vfs.f_bfree * bsize); break;  // free
    default: r.l = static_cast<int64_t>(vfs.f_bavail * bsize); break;  // usable
  }
  return r;
}

Value FileNativeMkdir(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self; (void)ok;
  Value r{};
  if (n < 2 || args[0].ref == nullptr) return r;
  std::string path = FileArg(args[0]);
  if (args[1].i != 0) {
    // recursive：逐级 mkdir（已存在不报错）
    std::string acc;
    size_t pos = path.front() == '/' ? 1 : 0;
    if (path.front() == '/') acc = "/";
    while (pos <= path.size()) {
      size_t end = path.find('/', pos);
      if (end == std::string::npos) end = path.size();
      std::string seg = path.substr(pos, end - pos);
      pos = end + 1;
      if (seg.empty()) continue;
      if (!acc.empty() && acc.back() != '/') acc += "/";
      acc += seg;
      ::mkdir(acc.c_str(), 0777);
    }
    struct stat st;
    r.i = (::stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) ? 1 : 0;
  } else {
    r.i = ::mkdir(path.c_str(), 0777) == 0 ? 1 : 0;
  }
  return r;
}

Value FileNativeCreate(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self; (void)state; (void)ok;
  Value r{};
  if (n < 1 || args[0].ref == nullptr) return r;
  int fd = ::open(FileArg(args[0]).c_str(), O_CREAT | O_EXCL | O_WRONLY, 0666);
  if (fd >= 0) {
    ::close(fd);
    r.i = 1;
  }
  return r;
}

// Android libcore File.deleteOnExit 本身为空实现，这里保持同样语义。
Value FileNativeDeleteOnExit(VMState& state, VObject* self, const Value* args,
                             size_t n, bool* ok) {
  (void)self;
  (void)args;
  (void)n;
  (void)state;
  *ok = true;
  return Value{};
}

Value FileNativeDelete(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self; (void)state; (void)ok;
  Value r{};
  if (n < 1 || args[0].ref == nullptr) return r;
  std::string path = FileArg(args[0]);
  r.i = (::unlink(path.c_str()) == 0 || ::rmdir(path.c_str()) == 0) ? 1 : 0;
  return r;
}

Value FileNativeRename(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self; (void)state; (void)ok;
  Value r{};
  if (n < 2 || args[0].ref == nullptr || args[1].ref == nullptr) return r;
  r.i = ::rename(FileArg(args[0]).c_str(), FileArg(args[1]).c_str()) == 0 ? 1 : 0;
  return r;
}

Value FileNativeList(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  Value r{};
  if (n < 1 || args[0].ref == nullptr) return r;
  std::string path = FileArg(args[0]);
  DIR* dir = ::opendir(path.c_str());
  if (dir == nullptr) return r;  // 非目录/不可读 = null（AOSP 语义）
  // AOSP FileSystem.list 口径：返回完整路径（dir + "/" + name）。lib 侧
  // File.list() 取最后一段作为名字；File.listFiles() 直接用全路径构造子
  // File——若只返回裸名，listFiles() 得到的 File 是相对路径，exists()/
  // isFile() 全部失真（ResourceIntegrityChecker 因此误判 manifest 不存在）。
  std::vector<std::string> names;
  const bool needs_sep = !path.empty() && path.back() != '/';
  struct dirent* ent;
  while ((ent = ::readdir(dir)) != nullptr) {
    std::string name = ent->d_name;
    if (name == "." || name == "..") continue;
    names.push_back(
        HostPathToGuest(needs_sep ? path + "/" + name : path + name));
  }
  ::closedir(dir);
  VClass* arr_class = state.linker->FindClass("[Ljava/lang/String;");
  if (arr_class == nullptr) {
    *ok = false;
    return r;
  }
  VArray* arr = state.linker->AllocArray(arr_class, static_cast<int32_t>(names.size()));
  if (arr == nullptr) {
    ThrowOOM(state, "nativeList");
    *ok = false;
    return r;
  }
  for (size_t i = 0; i < names.size(); i++) {
    VString* s = state.linker->AllocString(
        DecodeModifiedUtf8(names[i]));
    ArrSetRef(arr, static_cast<int32_t>(i), s);
  }
  r.ref = arr;
  return r;
}

// ---- java.net socket native 面（Q2 lib 类 VM 语义缝：POSIX 直通）----
// §31.7 Q2：类定义走 lib，VM 语义（TCP socket / DNS）以 native 面补进 lib 类
// （java.io 文件面 POSIX 直通先例）。字段契约（vm_types.h 槽面）：
//   SocketImpl.fd (Ljava/io/FileDescriptor;)、address (Ljava/net/InetAddress;)、
//   port/localport (I)；FileDescriptor.fd (I 低 4 字节，与 java.io 共用
//   FDHostFd/FDSetHostFd 口径——fd 生命周期两面衔接）。
// vendored native 签名按 runtime-libs java.net 源实际引用清单：
//   PlainSocketImpl 族（create/connect/bind/listen/accept/read/write/available/
//   close/shutdown/setsockopt/getsockopt/urgent）+ SocketInput/OutputStream
//   （socketRead0/socketWrite0）+ Inet4/6AddressImpl 解析面（getaddrinfo 直通）。
// 链上首用：zonfig 配置 fetch（java.net.Socket 面）。

// SocketImpl 子类的 fd 字段（沿继承链；不抛——调用侧决定语义）
namespace {
VObject* SockImplFd(VObject* self) {
  if (self == nullptr) return nullptr;
  VField* f = FindInstField(self->klass, "fd");
  VObject* fdobj = nullptr;
  if (f != nullptr) std::memcpy(&fdobj, self->field_data() + f->offset, sizeof(fdobj));
  return fdobj;
}

void SetObjField(VObject* o, const char* name, VObject* v) {
  VField* f = FindInstField(o->klass, name);
  if (f != nullptr) std::memcpy(o->field_data() + f->offset, &v, sizeof(v));
}

void SetIntObjField(VObject* o, const char* name, int32_t v) {
  VField* f = FindInstField(o->klass, name);
  if (f != nullptr) SetIField(o, f->offset, v);
}

// byte[] 槽（8 字节槽低字节）读写
// [B 参数校验（返回数组；失败抛 AOSP 同形异常）
VArray* ArgByteArray(VMState& state, const Value& v, int32_t off, int32_t len, bool* ok) {
  if (v.ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "byte[] argument");
    *ok = false;
    return nullptr;
  }
  VArray* a = static_cast<VArray*>(v.ref);
  if (off < 0 || len < 0 || off > a->length - len) {
    state.ThrowNew("Ljava/lang/ArrayIndexOutOfBoundsException;",
                   "len == " + std::to_string(len) + " off == " + std::to_string(off) +
                       " buffer length == " + std::to_string(a->length));
    *ok = false;
    return nullptr;
  }
  return a;
}

// 字节 → Inet4Address(4)/Inet6Address(16, scope)（走 lib 构造器；零特判：不手搓字段）
}  // namespace
VObject* MakeInetAddressBytes(VMState& state, const uint8_t* bytes, int32_t len,
                              const char* host, int32_t scope, bool* ok);

// sockaddr → InetAddress（v4-mapped v6 折回 Inet4Address；scope 保留）
namespace {
// 字节 → Inet4Address(4)/Inet6Address(16, scope)（走 lib 构造器；零特判：不手搓字段）
}  // namespace
VObject* MakeInetAddressBytes(VMState& state, const uint8_t* bytes, int32_t len,
                              const char* host, int32_t scope, bool* ok) {
  const char* desc = (len == 4) ? "Ljava/net/Inet4Address;" : "Ljava/net/Inet6Address;";
  VClass* k = state.linker->FindClass(desc);
  if (k == nullptr || !CheckClassDefinition(state, k) ||
      !state.linker->InitializeClass(k, &state)) {
    if (!state.HasPendingException()) {
      state.ThrowNew("Ljava/lang/InternalError;", std::string("missing ") + desc);
    }
    *ok = false;
    return nullptr;
  }
  VObject* obj = state.linker->AllocObject(k);
  if (obj == nullptr) {
    ThrowOOM(state, "InetAddress alloc");
    *ok = false;
    return nullptr;
  }
  VClass* ba_cls = state.linker->FindClass("[B");
  VArray* arr = ba_cls != nullptr ? state.linker->AllocArray(ba_cls, len) : nullptr;
  if (arr == nullptr) {
    ThrowOOM(state, "InetAddress address bytes");
    *ok = false;
    return nullptr;
  }
  ArrSetBytes(arr, 0, len, bytes);
  // InvokeMethod 口径：args[0]=receiver（同 ClsNewInstance 调 ctor）
  Value args[4] = {};
  args[0].ref = obj;
  if (host != nullptr) {
    VString* s = state.linker->AllocString(std::u16string(host, host + std::strlen(host)));
    args[1].ref = s;
  }
  args[2].ref = arr;
  args[3].i = scope;
  VMethod probe;
  probe.name = "<init>";
  probe.return_type = "V";
  if (len == 4) {
    probe.param_types = {"Ljava/lang/String;", "[B"};
  } else {
    probe.param_types = {"Ljava/lang/String;", "[B", "I"};
  }
  VMethod* ctor = k->FindInterfaceImpl(&probe);
  if (ctor == nullptr) {
    state.ThrowNew("Ljava/lang/InternalError;", std::string("no ctor on ") + desc);
    *ok = false;
    return nullptr;
  }
  Value r{};
  if (!InvokeMethod(state, ctor, args, len == 4 ? 3 : 4, &r) || !*ok) {
    *ok = false;
    return nullptr;
  }
  return obj;
}

// AOSP net/socket.cpp socketError 映射（异常类型 + 文案口径）
namespace {
void ThrowConnectErrno(VMState& state, int err) {
  switch (err) {
    case ETIMEDOUT:
      state.ThrowNew("Ljava/net/SocketTimeoutException;", "connect timed out");
      break;
    case ECONNREFUSED:
      state.ThrowNew("Ljava/net/ConnectException;", "Connection refused");
      break;
    case EHOSTUNREACH:
      state.ThrowNew("Ljava/net/NoRouteToHostException;", "No route to host");
      break;
    case ENETUNREACH:
      state.ThrowNew("Ljava/net/NoRouteToHostException;", "No route to network");
      break;
    default:
      state.ThrowNew("Ljava/net/SocketException;", std::strerror(err));
      break;
  }
}

void ThrowBindErrno(VMState& state, int err) {
  switch (err) {
    case EADDRINUSE:
      state.ThrowNew("Ljava/net/BindException;", "Address already in use");
      break;
    case EACCES:
      state.ThrowNew("Ljava/net/BindException;", "Permission denied");
      break;
    default:
      state.ThrowNew("Ljava/net/SocketException;", std::strerror(err));
      break;
  }
}

// PlainSocketImpl.socketCreate(boolean)：vendored create(stream=false→UDP/true→TCP)
}  // namespace
Value NetSocketCreate(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  bool stream = n >= 1 && args[0].i != 0;
  VObject* fdobj = SockImplFd(self);
  if (self == nullptr || fdobj == nullptr) {
    state.ThrowNew("Ljava/net/SocketException;", "Socket is closed");
    *ok = false;
    return Value{};
  }
  int type = stream ? SOCK_STREAM : SOCK_DGRAM;
  int fd = ::socket(AF_INET6, type, 0);
  if (fd >= 0) {
    int off = 0;  // 双栈（v4-mapped）；失败保留 v6-only
    ::setsockopt(fd, IPPROTO_IPV6, IPV6_V6ONLY, &off, sizeof(off));
  } else {
    fd = ::socket(AF_INET, type, 0);
  }
  if (fd < 0) {
    state.ThrowNew("Ljava/io/IOException;", std::string("socket: ") + std::strerror(errno));
    *ok = false;
    return Value{};
  }
  FDSetHostFd(fdobj, fd);
  return Value{};
}

// 协程化阻塞原语（定义见后：socketAccept 之前的匿名命名空间）
namespace {
int CooperativePoll(int fd, short events, long long deadline_ms);
long long MonotonicNowMs();
}  // namespace

// socketConnect(InetAddress, port, timeout)：非阻塞 connect + 协程化就绪等待
Value NetSocketConnect(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  if (BootNetworkOffline()) {
    // 首帧前离线启动：app 的配置/埋点请求立即失败，走本地默认配置出骨架。
    state.ThrowNew("Ljava/net/ConnectException;", "network offline during boot");
    *ok = false;
    return Value{};
  }
  if (n < 3 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "socketConnect address");
    *ok = false;
    return Value{};
  }
  VObject* fdobj = SockImplFd(self);
  if (fdobj == nullptr) {
    state.ThrowNew("Ljava/net/SocketException;", "Socket is closed");
    *ok = false;
    return Value{};
  }
  int fd = FDHostFd(fdobj);
  if (fd < 0) {
    state.ThrowNew("Ljava/net/SocketException;", "Socket is closed");
    *ok = false;
    return Value{};
  }
  sockaddr_storage ss{};
  socklen_t slen = 0;
  if (!InetToSockaddr(state, static_cast<VObject*>(args[0].ref), args[1].i, &ss, &slen, ok)) {
    return Value{};
  }
  std::string aerr;
  if (!AdaptSockaddrForSocket(fd, &ss, &slen, &aerr)) {
    state.ThrowNew("Ljava/net/NoRouteToHostException;", aerr);
    *ok = false;
    return Value{};
  }
  int timeout = args[2].i;
  int err = 0;
  char net_ip[INET6_ADDRSTRLEN] = {0};
  int net_port = 0;
  if (ss.ss_family == AF_INET) {
    const sockaddr_in* s4 = reinterpret_cast<const sockaddr_in*>(&ss);
    ::inet_ntop(AF_INET, &s4->sin_addr, net_ip, sizeof(net_ip));
    net_port = ntohs(s4->sin_port);
  } else if (ss.ss_family == AF_INET6) {
    const sockaddr_in6* s6 = reinterpret_cast<const sockaddr_in6*>(&ss);
    ::inet_ntop(AF_INET6, &s6->sin6_addr, net_ip, sizeof(net_ip));
    net_port = ntohs(s6->sin6_port);
  }
  const long long net_begin_ms = MonotonicNowMs();
  NESTVM_VERBOSE_LOGI("NestVmNet", "connect begin %s:%d timeout=%d fd=%d", net_ip, net_port,
                      timeout, fd);
  {
    // 非阻塞 connect + 协程化就绪等待（timeout>0 期限；0 = 无限）
    int flags = ::fcntl(fd, F_GETFL, 0);
    ::fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    int rc;
    do {
      rc = ::connect(fd, reinterpret_cast<sockaddr*>(&ss), slen);
    } while (rc < 0 && errno == EINTR);
    if (rc < 0 && (errno == EINPROGRESS || errno == EWOULDBLOCK)) {
      long long deadline = timeout > 0 ? MonotonicNowMs() + timeout : -1;
      int pr = CooperativePoll(fd, POLLOUT, deadline);
      if (pr == 0) {
        ::fcntl(fd, F_SETFL, flags);
        NESTVM_VERBOSE_LOGI("NestVmNet", "connect timeout %s:%d after=%lldms", net_ip, net_port,
                            MonotonicNowMs() - net_begin_ms);
        state.ThrowNew("Ljava/net/SocketTimeoutException;", "connect timed out");
        *ok = false;
        return Value{};
      }
      if (pr < 0) {
        err = errno;
      } else {
        int soerr = 0;
        socklen_t l = sizeof(soerr);
        if (::getsockopt(fd, SOL_SOCKET, SO_ERROR, &soerr, &l) == 0 && soerr != 0) {
          err = soerr;
        }
      }
    } else if (rc < 0) {
      err = errno;
    }
    ::fcntl(fd, F_SETFL, flags);
  }
  if (err != 0) {
    NESTVM_VERBOSE_LOGI("NestVmNet", "connect error %s:%d errno=%d after=%lldms", net_ip, net_port,
                        err, MonotonicNowMs() - net_begin_ms);
    ThrowConnectErrno(state, err);
    *ok = false;
    return Value{};
  }
  NESTVM_VERBOSE_LOGI("NestVmNet", "connect OK %s:%d after=%lldms", net_ip, net_port,
                      MonotonicNowMs() - net_begin_ms);
  sockaddr_storage local{};
  socklen_t llen = sizeof(local);
  if (::getsockname(fd, reinterpret_cast<sockaddr*>(&local), &llen) == 0) {
    uint16_t lport = 0;
    if (local.ss_family == AF_INET) {
      sockaddr_in sin{};
      std::memcpy(&sin, &local, sizeof(sin));
      lport = ntohs(sin.sin_port);
    } else if (local.ss_family == AF_INET6) {
      sockaddr_in6 sin6{};
      std::memcpy(&sin6, &local, sizeof(sin6));
      lport = ntohs(sin6.sin6_port);
    }
    SetIntObjField(self, "localport", lport);
  }
  return Value{};
}

// socketBind(InetAddress, port)：address=null = 通配地址
Value NetSocketBind(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)n;
  VObject* fdobj = SockImplFd(self);
  if (fdobj == nullptr) {
    state.ThrowNew("Ljava/net/SocketException;", "Socket is closed");
    *ok = false;
    return Value{};
  }
  int fd = FDHostFd(fdobj);
  if (fd < 0) {
    state.ThrowNew("Ljava/net/SocketException;", "Socket is closed");
    *ok = false;
    return Value{};
  }
  sockaddr_storage ss{};
  socklen_t slen = 0;
  if (args[0].ref != nullptr) {
    if (!InetToSockaddr(state, static_cast<VObject*>(args[0].ref), args[1].i, &ss, &slen, ok)) {
      return Value{};
    }
    std::string aerr;
    if (!AdaptSockaddrForSocket(fd, &ss, &slen, &aerr)) {
      state.ThrowNew("Ljava/net/BindException;", aerr);
      *ok = false;
      return Value{};
    }
  } else {
    sockaddr_storage local{};
    socklen_t llen = sizeof(local);
    if (::getsockname(fd, reinterpret_cast<sockaddr*>(&local), &llen) == 0 &&
        local.ss_family == AF_INET) {
      sockaddr_in sin{};
      sin.sin_family = AF_INET;
      sin.sin_port = htons(static_cast<uint16_t>(args[1].i));
      sin.sin_addr.s_addr = htonl(INADDR_ANY);
      std::memcpy(&ss, &sin, sizeof(sin));
      slen = sizeof(sin);
    } else {
      sockaddr_in6 sin6{};
      sin6.sin6_family = AF_INET6;
      sin6.sin6_port = htons(static_cast<uint16_t>(args[1].i));
      std::memcpy(&ss, &sin6, sizeof(sin6));
      slen = sizeof(sin6);
    }
  }
  int rc;
  do {
    rc = ::bind(fd, reinterpret_cast<sockaddr*>(&ss), slen);
  } while (rc < 0 && errno == EINTR);
  if (rc < 0) {
    ThrowBindErrno(state, errno);
    *ok = false;
    return Value{};
  }
  sockaddr_storage local{};
  socklen_t llen = sizeof(local);
  if (::getsockname(fd, reinterpret_cast<sockaddr*>(&local), &llen) == 0) {
    uint16_t lport = 0;
    if (local.ss_family == AF_INET) {
      sockaddr_in sin{};
      std::memcpy(&sin, &local, sizeof(sin));
      lport = ntohs(sin.sin_port);
    } else if (local.ss_family == AF_INET6) {
      sockaddr_in6 sin6{};
      std::memcpy(&sin6, &local, sizeof(sin6));
      lport = ntohs(sin6.sin6_port);
    }
    SetIntObjField(self, "localport", lport);
  }
  return Value{};
}

Value NetSocketListen(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)n;
  VObject* fdobj = SockImplFd(self);
  int fd = fdobj != nullptr ? FDHostFd(fdobj) : -1;
  if (fd < 0) {
    state.ThrowNew("Ljava/net/SocketException;", "Socket is closed");
    *ok = false;
    return Value{};
  }
  int backlog = args[0].i > 0 ? args[0].i : 50;
  if (::listen(fd, backlog) != 0) {
    state.ThrowNew("Ljava/io/IOException;", std::string("listen: ") + std::strerror(errno));
    *ok = false;
  }
  return Value{};
}

namespace {
// 阻塞原语协程化：poll 切片 + 调度器让出（单 carrier 下不独占执行流）。
// 返回 1=就绪 0=超时(deadline 到) -1=错误（errno 保留）。
int CooperativePoll(int fd, short events, long long deadline_ms) {
  for (;;) {
    if (nestvm::runtime::GuestExecutionCancelled()) {
      errno = ECANCELED;
      return -1;
    }
    struct pollfd pfd{};
    pfd.fd = fd;
    pfd.events = events;
    int pr;
    do {
      pr = ::poll(&pfd, 1, 0);
    } while (pr < 0 && errno == EINTR);
    if (pr < 0) return -1;
    if (pr > 0) return 1;
    long long now = std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now().time_since_epoch())
                        .count();
    if (deadline_ms >= 0 && now >= deadline_ms) return 0;
    int slice = 20;
    if (deadline_ms >= 0 && deadline_ms - now < slice) {
      slice = static_cast<int>(deadline_ms - now);
    }
    if (slice <= 0) return 0;
    std::this_thread::sleep_for(std::chrono::milliseconds(slice));
  }
}

long long MonotonicNowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}
}  // namespace

// socketAccept(SocketImpl s)：AOSP 形态——接受 fd 写入 s.fd（复用 implAccept 预置
// FileDescriptor），peer/local 地址与端口回填 s.address/port/localport。
Value NetSocketAccept(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  if (n < 1 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "socketAccept target");
    *ok = false;
    return Value{};
  }
  VObject* s = static_cast<VObject*>(args[0].ref);
  VObject* fdobj = SockImplFd(self);
  int fd = fdobj != nullptr ? FDHostFd(fdobj) : -1;
  if (fd < 0) {
    state.ThrowNew("Ljava/net/SocketException;", "Socket is closed");
    *ok = false;
    return Value{};
  }
  // SO_TIMEOUT：ServerSocket.setSoTimeout 语义（AbstractPlainSocketImpl.timeout
  // 字段承载，Java 层 setOption 写入）。超时面 poll(POLLIN) 判定，到期抛
  // SocketTimeoutException（Android accept 超时口径）；0=无限等待。
  int timeout_ms = 0;
  VField* tf = FindInstField(self->klass, "timeout");
  if (tf != nullptr) {
    std::memcpy(&timeout_ms, self->field_data() + tf->offset, sizeof(timeout_ms));
  }
  // 阻塞面协程化：accept 就绪等待切片让出（其它 GuestTask 可推进；
  // SO_TIMEOUT>0 为总期限，0 = 无限等待）
  {
    long long deadline = timeout_ms > 0 ? MonotonicNowMs() + timeout_ms : -1;
    int pr = CooperativePoll(fd, POLLIN, deadline);
    if (pr == 0) {
      state.ThrowNew("Ljava/net/SocketTimeoutException;", "Accept timed out");
      *ok = false;
      return Value{};
    }
    if (pr < 0) {
      state.ThrowNew("Ljava/io/IOException;", std::string("accept poll: ") + std::strerror(errno));
      *ok = false;
      return Value{};
    }
  }
  sockaddr_storage peer{};
  socklen_t plen = sizeof(peer);
  int newfd;
  do {
    newfd = ::accept(fd, reinterpret_cast<sockaddr*>(&peer), &plen);
  } while (newfd < 0 && errno == EINTR);
  if (newfd < 0) {
    state.ThrowNew("Ljava/io/IOException;", std::string("accept: ") + std::strerror(errno));
    *ok = false;
    return Value{};
  }
  VObject* tfdobj = SockImplFd(s);
  if (tfdobj == nullptr) {
    VClass* fdk = state.linker->FindClass("Ljava/io/FileDescriptor;");
    tfdobj = fdk != nullptr ? state.linker->AllocObject(fdk) : nullptr;
    if (tfdobj == nullptr) {
      ::close(newfd);
      ThrowOOM(state, "accept FileDescriptor");
      *ok = false;
      return Value{};
    }
    SetObjField(s, "fd", tfdobj);
  }
  FDSetHostFd(tfdobj, newfd);
  VObject* addr = SockaddrToInetAddress(state, peer, ok);
  if (!*ok) return Value{};
  SetObjField(s, "address", addr);
  uint16_t pport = 0;
  if (peer.ss_family == AF_INET) {
    sockaddr_in sin{};
    std::memcpy(&sin, &peer, sizeof(sin));
    pport = ntohs(sin.sin_port);
  } else if (peer.ss_family == AF_INET6) {
    sockaddr_in6 sin6{};
    std::memcpy(&sin6, &peer, sizeof(sin6));
    pport = ntohs(sin6.sin6_port);
  }
  SetIntObjField(s, "port", pport);
  sockaddr_storage local{};
  socklen_t llen = sizeof(local);
  if (::getsockname(newfd, reinterpret_cast<sockaddr*>(&local), &llen) == 0) {
    uint16_t lport = 0;
    if (local.ss_family == AF_INET) {
      sockaddr_in sin{};
      std::memcpy(&sin, &local, sizeof(sin));
      lport = ntohs(sin.sin_port);
    } else if (local.ss_family == AF_INET6) {
      sockaddr_in6 sin6{};
      std::memcpy(&sin6, &local, sizeof(sin6));
      lport = ntohs(sin6.sin6_port);
    }
    SetIntObjField(s, "localport", lport);
  }
  return Value{};
}

Value NetSocketAvailable(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args; (void)n;
  VObject* fdobj = SockImplFd(self);
  int fd = fdobj != nullptr ? FDHostFd(fdobj) : -1;
  Value r{};
  if (fd < 0) {
    state.ThrowNew("Ljava/net/SocketException;", "Socket is closed");
    *ok = false;
    return r;
  }
  int nbytes = 0;
  if (::ioctl(fd, FIONREAD, &nbytes) != 0) {
    state.ThrowNew("Ljava/io/IOException;", std::strerror(errno));
    *ok = false;
    return r;
  }
  r.i = nbytes > 0 ? nbytes : 0;
  return r;
}

// socketClose0(useDeferredClose)：deferred = shutdown 唤醒阻塞读（fd 保留给在飞
// 使用者，真 close 由 releaseFD→socketClose 走 false 分支）；false = 真关（幂等）。
Value NetSocketClose0(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)n; (void)ok;
  bool deferred = n >= 1 && args[0].i != 0;
  VObject* fdobj = SockImplFd(self);
  if (fdobj == nullptr) return Value{};
  int fd = FDHostFd(fdobj);
  if (fd < 0) return Value{};
  // AOSP closeAndSignalBlockedThreads 语义：通知等待者后关闭 fd（dup 出去的
  // 同一连接不受影响；shutdown 会连带杀掉 dup 的 TLS 连接，必须避免）。
  __android_log_print(ANDROID_LOG_INFO, "NestVmSock", "close0 fd=%d deferred=%d", fd, deferred ? 1 : 0);
  (void)deferred;
  ::close(fd);
  FDSetHostFd(fdobj, -1);
  (void)state;
  return Value{};
}

Value NetSocketShutdown(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)ok;
  VObject* fdobj = SockImplFd(self);
  int fd = fdobj != nullptr ? FDHostFd(fdobj) : -1;
  if (fd >= 0) {
    int howto = n >= 1 ? args[0].i : 2;
    __android_log_print(ANDROID_LOG_INFO, "NestVmSock", "shutdown fd=%d how=%d", fd, howto);
    ::shutdown(fd, howto == 0 ? SHUT_RD : howto == 1 ? SHUT_WR : SHUT_RDWR);
  }
  (void)state;
  return Value{};
}

// socketSetOption0(cmd, on, value)：SocketOptions 常量 → setsockopt 映射
// （SO_TIMEOUT 由 Java 层 timeout 字段承载，native 面 no-op——AOSP 同口径）。
Value NetSocketSetOption0(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  if (n < 2) {
    *ok = true;
    return Value{};
  }
  VObject* fdobj = SockImplFd(self);
  int fd = fdobj != nullptr ? FDHostFd(fdobj) : -1;
  if (fd < 0) {
    state.ThrowNew("Ljava/net/SocketException;", "Socket is closed");
    *ok = false;
    return Value{};
  }
  int cmd = args[0].i;
  bool on = args[1].i != 0;
  VObject* val = n >= 3 ? static_cast<VObject*>(args[2].ref) : nullptr;
  auto int_val = [&](int32_t* out) -> bool {
    if (val == nullptr) return false;
    Value v{};
    return UnboxValue(state, val, 'I', &v) && (*out = v.i, true);
  };
  int rc = -1;
  int err = 0;
  switch (cmd) {
    case 0x0001: {  // TCP_NODELAY
      int v = on ? 1 : 0;
      rc = ::setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &v, sizeof(v));
      break;
    }
    case 0x04: {  // SO_REUSEADDR
      int v = on ? 1 : 0;
      rc = ::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &v, sizeof(v));
      break;
    }
    case 0x0E: {  // SO_REUSEPORT
#ifdef SO_REUSEPORT
      int v = on ? 1 : 0;
      rc = ::setsockopt(fd, SOL_SOCKET, SO_REUSEPORT, &v, sizeof(v));
#else
      err = ENOPROTOOPT;
#endif
      break;
    }
    case 0x0008: {  // SO_KEEPALIVE
      int v = on ? 1 : 0;
      rc = ::setsockopt(fd, SOL_SOCKET, SO_KEEPALIVE, &v, sizeof(v));
      break;
    }
    case 0x1003: {  // SO_OOBINLINE
      int v = on ? 1 : 0;
      rc = ::setsockopt(fd, SOL_SOCKET, SO_OOBINLINE, &v, sizeof(v));
      break;
    }
    case 0x0020: {  // SO_BROADCAST
      int v = on ? 1 : 0;
      rc = ::setsockopt(fd, SOL_SOCKET, SO_BROADCAST, &v, sizeof(v));
      break;
    }
    case 0x0080: {  // SO_LINGER（Boolean=false 关闭；Integer=秒）
      struct linger lg{};
      if (on) {
        int32_t secs = 0;
        if (!int_val(&secs)) {
          state.ThrowNew("Ljava/net/SocketException;", "Bad parameter for SO_LINGER");
          *ok = false;
          return Value{};
        }
        lg.l_onoff = 1;
        lg.l_linger = secs;
      }
      rc = ::setsockopt(fd, SOL_SOCKET, SO_LINGER, &lg, sizeof(lg));
      break;
    }
    case 0x1001:  // SO_SNDBUF
    case 0x1002: {  // SO_RCVBUF
      int32_t v = 0;
      if (!int_val(&v)) {
        state.ThrowNew("Ljava/net/SocketException;", "bad parameter for buffer size");
        *ok = false;
        return Value{};
      }
      rc = ::setsockopt(fd, SOL_SOCKET, cmd == 0x1001 ? SO_SNDBUF : SO_RCVBUF, &v, sizeof(v));
      break;
    }
    case 0x3: {  // IP_TOS（v6 socket 走 IPV6_TOS）
      int32_t v = 0;
      if (!int_val(&v)) {
        state.ThrowNew("Ljava/net/SocketException;", "bad argument for IP_TOS");
        *ok = false;
        return Value{};
      }
      sockaddr_storage local{};
      socklen_t llen = sizeof(local);
      ::getsockname(fd, reinterpret_cast<sockaddr*>(&local), &llen);
      if (local.ss_family == AF_INET6) {
#ifdef IPV6_TOS
        rc = ::setsockopt(fd, IPPROTO_IPV6, IPV6_TOS, &v, sizeof(v));
#else
        rc = ::setsockopt(fd, IPPROTO_IP, IP_TOS, &v, sizeof(v));
#endif
      } else {
        rc = ::setsockopt(fd, IPPROTO_IP, IP_TOS, &v, sizeof(v));
      }
      break;
    }
    case 0x1006:  // SO_TIMEOUT（Java 层 timeout 字段语义；native no-op）
      *ok = true;
      return Value{};
    default:
      state.ThrowNew("Ljava/net/SocketException;", "unrecognized TCP option: " +
                                                        std::to_string(cmd));
      *ok = false;
      return Value{};
  }
  if (rc != 0) {
    err = err != 0 ? err : errno;
    state.ThrowNew("Ljava/net/SocketException;", std::strerror(err));
    *ok = false;
  }
  return Value{};
}

// socketGetOption(opt, iaContainerObj)：Java 面口径——布尔项 -1=off/值=on；
// SO_LINGER -1=off/秒数；SO_BINDADDR 填 InetAddressContainer.addr 返回 0。
Value NetSocketGetOption(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  VObject* fdobj = SockImplFd(self);
  int fd = fdobj != nullptr ? FDHostFd(fdobj) : -1;
  Value r{};
  r.i = -1;
  if (fd < 0) {
    state.ThrowNew("Ljava/net/SocketException;", "Socket is closed");
    *ok = false;
    return r;
  }
  int opt = n >= 1 ? args[0].i : -1;
  VObject* container = n >= 2 ? static_cast<VObject*>(args[1].ref) : nullptr;
  if (opt == 0x000F) {  // SO_BINDADDR
    sockaddr_storage local{};
    socklen_t llen = sizeof(local);
    if (::getsockname(fd, reinterpret_cast<sockaddr*>(&local), &llen) != 0) {
      state.ThrowNew("Ljava/net/SocketException;", std::strerror(errno));
      *ok = false;
      return r;
    }
    VObject* addr = SockaddrToInetAddress(state, local, ok);
    if (!*ok) return r;
    if (container != nullptr) SetObjField(container, "addr", addr);
    r.i = 0;
    return r;
  }
  if (opt == 0x0080) {  // SO_LINGER
    struct linger lg{};
    socklen_t l = sizeof(lg);
    if (::getsockopt(fd, SOL_SOCKET, SO_LINGER, &lg, &l) != 0) {
      state.ThrowNew("Ljava/net/SocketException;", std::strerror(errno));
      *ok = false;
      return r;
    }
    r.i = lg.l_onoff != 0 ? lg.l_linger : -1;
    return r;
  }
  int sys_opt;
  int level = SOL_SOCKET;
  switch (opt) {
    case 0x0001: level = IPPROTO_TCP; sys_opt = TCP_NODELAY; break;
    case 0x04: sys_opt = SO_REUSEADDR; break;
    case 0x0E: sys_opt = SO_REUSEPORT; break;
    case 0x0008: sys_opt = SO_KEEPALIVE; break;
    case 0x1003: sys_opt = SO_OOBINLINE; break;
    case 0x0020: sys_opt = SO_BROADCAST; break;
    case 0x1001: sys_opt = SO_SNDBUF; break;
    case 0x1002: sys_opt = SO_RCVBUF; break;
    case 0x3: {
      sockaddr_storage local{};
      socklen_t llen = sizeof(local);
      ::getsockname(fd, reinterpret_cast<sockaddr*>(&local), &llen);
      if (local.ss_family == AF_INET6) {
#ifdef IPV6_TOS
        level = IPPROTO_IPV6;
        sys_opt = IPV6_TOS;
#else
        level = IPPROTO_IP;
        sys_opt = IP_TOS;
#endif
      } else {
        level = IPPROTO_IP;
        sys_opt = IP_TOS;
      }
      break;
    }
    default:
      return r;  // Java 面 default 不下发；-1 防御
  }
  int v = 0;
  socklen_t l = sizeof(v);
  if (::getsockopt(fd, level, sys_opt, &v, &l) != 0) {
    state.ThrowNew("Ljava/net/SocketException;", std::strerror(errno));
    *ok = false;
    return r;
  }
  bool booleanish = opt != 0x1001 && opt != 0x1002 && opt != 0x3;
  r.i = booleanish ? (v != 0 ? v : -1) : v;
  return r;
}

Value NetSocketSendUrgentData(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok) {
  VObject* fdobj = SockImplFd(self);
  int fd = fdobj != nullptr ? FDHostFd(fdobj) : -1;
  if (fd < 0) {
    state.ThrowNew("Ljava/io/IOException;", "Socket closed");
    *ok = false;
    return Value{};
  }
  unsigned char b = static_cast<unsigned char>(n >= 1 ? args[0].i & 0xff : 0);
  ssize_t r;
  do {
    r = ::send(fd, &b, 1, MSG_OOB);
  } while (r < 0 && errno == EINTR);
  if (r < 0) {
    state.ThrowNew("Ljava/net/SocketException;", std::strerror(errno));
    *ok = false;
  }
  return Value{};
}

// SocketInputStream.socketRead0(fd, b, off, len, timeout)：timeout>0 = poll 限时，
// 到期 SocketTimeoutException（AOSP 文案）；EOF 返 0（Java 面转 -1）；
// ECONNRESET → sun.net.ConnectionResetException（Java 面 catch 转译）。
Value NetSocketRead0(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  if (n < 5 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "socketRead0 fd");
    *ok = false;
    return Value{};
  }
  int fd = FDHostFd(static_cast<VObject*>(args[0].ref));
  if (fd < 0) {
    state.ThrowNew("Ljava/net/SocketException;", "Socket closed");
    *ok = false;
    return Value{};
  }
  int32_t off = args[2].i;
  int32_t len = args[3].i;
  int32_t timeout = args[4].i;
  VArray* buf = ArgByteArray(state, args[1], off, len, ok);
  if (!*ok) return Value{};
  if (len == 0) {
    Value r{};
    r.i = 0;
    return r;
  }
  {
    // 读就绪等待协程化（timeout>0 期限；0 = 阻塞式无限等待亦让出切片）
    long long deadline = timeout > 0 ? MonotonicNowMs() + timeout : -1;
    int pr = CooperativePoll(fd, POLLIN, deadline);
    if (pr == 0) {
      state.ThrowNew("Ljava/net/SocketTimeoutException;", "Read timed out");
      *ok = false;
      return Value{};
    }
    if (pr < 0) {
      state.ThrowNew("Ljava/io/IOException;", std::strerror(errno));
      *ok = false;
      return Value{};
    }
  }
  std::vector<unsigned char> tmp(static_cast<size_t>(len));
  ssize_t r;
  do {
    r = ::recv(fd, tmp.data(), static_cast<size_t>(len), 0);
  } while (r < 0 && errno == EINTR);
  if (r < 0) {
    int err = errno;
    if (err == ECONNRESET) {
      state.ThrowNew("Lsun/net/ConnectionResetException;", "Connection reset");
    } else {
      state.ThrowNew("Ljava/io/IOException;", std::strerror(err));
    }
    *ok = false;
    return Value{};
  }
  if (r > 0) ArrSetBytes(buf, off, static_cast<int32_t>(r), tmp.data());
  Value out{};
  out.i = static_cast<int32_t>(r);
  return out;
}

// SocketOutputStream.socketWrite0(fd, b, off, len)：全量写（EPIPE/ECONNRESET →
// SocketException，Java 面 catch 转 "Socket closed"）。
Value NetSocketWrite0(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  if (n < 4 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "socketWrite0 fd");
    *ok = false;
    return Value{};
  }
  int fd = FDHostFd(static_cast<VObject*>(args[0].ref));
  if (fd < 0) {
    state.ThrowNew("Ljava/net/SocketException;", "Socket closed");
    *ok = false;
    return Value{};
  }
  int32_t off = args[2].i;
  int32_t len = args[3].i;
  VArray* buf = ArgByteArray(state, args[1], off, len, ok);
  if (!*ok) return Value{};
  if (len == 0) return Value{};
  std::vector<unsigned char> tmp(static_cast<size_t>(len));
  ArrGetBytes(buf, off, len, tmp.data());
  size_t sent = 0;
  while (sent < tmp.size()) {
    ssize_t r = ::send(fd, tmp.data() + sent, tmp.size() - sent, 0);
    if (r < 0) {
      if (errno == EINTR) continue;
      int err = errno;
      if (err == EPIPE) {
        state.ThrowNew("Ljava/net/SocketException;", "Broken pipe");
      } else if (err == ECONNRESET) {
        state.ThrowNew("Ljava/net/SocketException;", "Connection reset");
      } else {
        state.ThrowNew("Ljava/net/SocketException;", std::strerror(err));
      }
      *ok = false;
      return Value{};
    }
    sent += static_cast<size_t>(r);
  }
  return Value{};
}

// ---- InetAddress 解析面（Inet4/6AddressImpl 共用；getaddrinfo/getnameinfo 直通）----

Value NetGetLocalHostName(VMState& state, VObject* self, const Value* args, size_t n,
                          bool* ok) {
  (void)self; (void)args; (void)n;
  char buf[256];
  Value r{};
  if (::gethostname(buf, sizeof(buf)) != 0) {
    state.ThrowNew("Ljava/net/UnknownHostException;", std::strerror(errno));
    *ok = false;
    return r;
  }
  buf[sizeof(buf) - 1] = '\0';
  r.ref = state.linker->AllocString(std::u16string(buf, buf + std::strlen(buf)));
  return r;
}

// 设备是否具备可路由的全局 IPv6 地址。Android 解析器在无 IPv6 连通性时
// 会滤掉 AAAA（AI_ADDRCONFIG 口径）；缺这层过滤会让 guest 先连不可达 IPv6，
// 出现 EHOSTUNREACH 重试/长时间卡在离线缓存。
bool HostHasGlobalIPv6() {
  struct ifaddrs* ifs = nullptr;
  if (::getifaddrs(&ifs) != 0) return true;
  bool has = false;
  for (struct ifaddrs* it = ifs; it != nullptr; it = it->ifa_next) {
    if (it->ifa_addr == nullptr || it->ifa_addr->sa_family != AF_INET6) continue;
    const auto* sin6 = reinterpret_cast<const sockaddr_in6*>(it->ifa_addr);
    const in6_addr& a = sin6->sin6_addr;
    const uint8_t b0 = a.s6_addr[0];
    const uint8_t b1 = a.s6_addr[1];
    if (b0 == 0xff) continue;                          // multicast ff00::/8
    if (b0 == 0xfe && (b1 & 0xc0) == 0x80) continue;   // link-local fe80::/10
    if (b0 == 0xfe && (b1 & 0xc0) == 0xc0) continue;   // site-local fec0::/10
    if ((b0 & 0xfe) == 0xfc) continue;                 // ULA fc00::/7
    bool all_zero = true;
    for (int i = 0; i < 15; i++) {
      if (a.s6_addr[i] != 0) { all_zero = false; break; }
    }
    if (all_zero && a.s6_addr[15] <= 1) continue;      // :: / ::1
    has = true;
    break;
  }
  if (ifs != nullptr) ::freeifaddrs(ifs);
  return has;
}

Value NetLookupAllHostAddr(VMState& state, VObject* self, const Value* args, size_t n,
                           bool* ok) {
  (void)self;
  if (BootNetworkOffline()) {
    state.ThrowNew("Ljava/net/UnknownHostException;", "network offline during boot");
    *ok = false;
    return Value{};
  }
  if (n < 1 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/net/UnknownHostException;", "null hostname");
    *ok = false;
    return Value{};
  }
  std::string host = Mutf8Arg(args[0]);
  struct addrinfo hints{};
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  struct addrinfo* res = nullptr;
  int rc = ::getaddrinfo(host.c_str(), nullptr, &hints, &res);
  if (rc != 0 || res == nullptr) {
    std::string msg = host;
    if (rc != 0) {
      msg += ": ";
      msg += ::gai_strerror(rc);
    }
    state.ThrowNew("Ljava/net/UnknownHostException;", msg);
    *ok = false;
    return Value{};
  }
  std::vector<std::vector<uint8_t>> addrs;
  std::vector<int32_t> scopes;
  const bool hasGlobalV6 = HostHasGlobalIPv6();
  std::vector<std::vector<uint8_t>> v6Fallback;
  std::vector<int32_t> v6FallbackScopes;
  for (struct addrinfo* p = res; p != nullptr; p = p->ai_next) {
    if (p->ai_family == AF_INET && p->ai_addrlen >= sizeof(sockaddr_in)) {
      sockaddr_in sin{};
      std::memcpy(&sin, p->ai_addr, sizeof(sin));
      addrs.emplace_back(reinterpret_cast<const uint8_t*>(&sin.sin_addr),
                         reinterpret_cast<const uint8_t*>(&sin.sin_addr) + 4);
      scopes.push_back(0);
    } else if (p->ai_family == AF_INET6 && p->ai_addrlen >= sizeof(sockaddr_in6)) {
      sockaddr_in6 sin6{};
      std::memcpy(&sin6, p->ai_addr, sizeof(sin6));
      const uint8_t* p6 = reinterpret_cast<const uint8_t*>(&sin6.sin6_addr);
      if (IsV4MappedV6(sin6)) {  // 归一化 v4-mapped（与 socketAccept 同口径）
        addrs.emplace_back(p6 + 12, p6 + 16);
        scopes.push_back(0);
      } else if (hasGlobalV6) {
        addrs.emplace_back(p6, p6 + 16);
        scopes.push_back(static_cast<int32_t>(sin6.sin6_scope_id));
      } else {
        v6Fallback.emplace_back(p6, p6 + 16);
        v6FallbackScopes.push_back(static_cast<int32_t>(sin6.sin6_scope_id));
      }
    }
  }
  ::freeaddrinfo(res);
  if (addrs.empty() && !v6Fallback.empty()) {
    addrs.swap(v6Fallback);
    scopes.swap(v6FallbackScopes);
  }
  if (addrs.empty()) {
    state.ThrowNew("Ljava/net/UnknownHostException;", host);
    *ok = false;
    return Value{};
  }
  VClass* arr_class = state.linker->FindClass("[Ljava/net/InetAddress;");
  if (arr_class == nullptr) {
    *ok = false;
    return Value{};
  }
  VArray* arr = state.linker->AllocArray(arr_class, static_cast<int32_t>(addrs.size()));
  if (arr == nullptr) {
    ThrowOOM(state, "lookupAllHostAddr");
    *ok = false;
    return Value{};
  }
  for (size_t i = 0; i < addrs.size(); i++) {
    VObject* ia = MakeInetAddressBytes(state, addrs[i].data(),
                                       static_cast<int32_t>(addrs[i].size()), host.c_str(),
                                       scopes[i], ok);
    if (!*ok) return Value{};
    ArrSetRef(arr, static_cast<int32_t>(i), ia);
  }
  Value r{};
  r.ref = arr;
  return r;
}

Value NetGetHostByAddr(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  if (n < 1) {
    *ok = true;
    return Value{};
  }
  int32_t alen = args[0].ref != nullptr ? static_cast<VArray*>(args[0].ref)->length : 0;
  VArray* in = ArgByteArray(state, args[0], 0, alen, ok);
  if (!*ok) return Value{};
  if (alen != 4 && alen != 16) {
    state.ThrowNew("Ljava/net/UnknownHostException;", "invalid address length");
    *ok = false;
    return Value{};
  }
  std::vector<uint8_t> bytes(static_cast<size_t>(alen));
  ArrGetBytes(in, 0, alen, bytes.data());
  sockaddr_storage ss{};
  socklen_t slen = 0;
  std::memset(&ss, 0, sizeof(ss));
  if (alen == 4) {
    sockaddr_in sin{};
    sin.sin_family = AF_INET;
    std::memcpy(&sin.sin_addr, bytes.data(), 4);
    std::memcpy(&ss, &sin, sizeof(sin));
    slen = sizeof(sin);
  } else {
    sockaddr_in6 sin6{};
    sin6.sin6_family = AF_INET6;
    std::memcpy(&sin6.sin6_addr, bytes.data(), 16);
    std::memcpy(&ss, &sin6, sizeof(sin6));
    slen = sizeof(sin6);
  }
  char host[NI_MAXHOST];
  int rc = ::getnameinfo(reinterpret_cast<sockaddr*>(&ss), slen, host, sizeof(host), nullptr, 0,
                         NI_NAMEREQD);
  Value r{};
  if (rc != 0) {
    state.ThrowNew("Ljava/net/UnknownHostException;",
                   std::string(::gai_strerror(rc)));
    *ok = false;
    return r;
  }
  r.ref = state.linker->AllocString(std::u16string(host, host + std::strlen(host)));
  return r;
}

// isReachable0（ICMP 需原始套接字权限面；java.net 规范回退 TCP echo 端口 7 探测，
// 连通 true / 否则 false——不伪造成功）。
namespace {
Value NetIsReachable0Common(VMState& state, const Value* args, bool* ok, size_t addr_idx,
                            size_t timeout_idx) {
  Value r{};
  r.i = 0;
  int32_t alen = (addr_idx < 5 && args[addr_idx].ref != nullptr)
                     ? static_cast<VArray*>(args[addr_idx].ref)->length
                     : 0;
  if (alen != 4 && alen != 16) return r;
  std::vector<uint8_t> bytes(static_cast<size_t>(alen));
  ArrGetBytes(static_cast<VArray*>(args[addr_idx].ref), 0, alen, bytes.data());
  int32_t timeout = args[timeout_idx].i;
  if (timeout <= 0) timeout = 1000;
  sockaddr_storage ss{};
  socklen_t slen = 0;
  std::memset(&ss, 0, sizeof(ss));
  if (alen == 4) {
    sockaddr_in sin{};
    sin.sin_family = AF_INET;
    sin.sin_port = htons(7);
    std::memcpy(&sin.sin_addr, bytes.data(), 4);
    std::memcpy(&ss, &sin, sizeof(sin));
    slen = sizeof(sin);
  } else {
    sockaddr_in6 sin6{};
    sin6.sin6_family = AF_INET6;
    sin6.sin6_port = htons(7);
    std::memcpy(&sin6.sin6_addr, bytes.data(), 16);
    std::memcpy(&ss, &sin6, sizeof(sin6));
    slen = sizeof(sin6);
  }
  int fd = ::socket(ss.ss_family, SOCK_STREAM, 0);
  if (fd < 0) return r;
  int flags = ::fcntl(fd, F_GETFL, 0);
  ::fcntl(fd, F_SETFL, flags | O_NONBLOCK);
  int rc = ::connect(fd, reinterpret_cast<sockaddr*>(&ss), slen);
  if (rc < 0 && errno == EINPROGRESS) {
    struct pollfd pfd{fd, POLLOUT, 0};
    int pr = ::poll(&pfd, 1, timeout);
    if (pr > 0) {
      int soerr = 0;
      socklen_t l = sizeof(soerr);
      ::getsockopt(fd, SOL_SOCKET, SO_ERROR, &soerr, &l);
      rc = soerr == 0 ? 0 : -1;
    } else {
      rc = -1;
    }
  }
  ::close(fd);
  r.i = rc == 0 ? 1 : 0;
  (void)ok;
  return r;
}

}  // namespace
Value NetIsReachable0V4(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self; (void)n;
  return NetIsReachable0Common(state, args, ok, 0, 1);
}

Value NetIsReachable0V6(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self; (void)n;
  return NetIsReachable0Common(state, args, ok, 0, 2);
}

Value NetIsIPv6Supported(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state; (void)self; (void)args; (void)n; (void)ok;
  Value r{};
  int fd = ::socket(AF_INET6, SOCK_STREAM, 0);
  r.i = fd >= 0 ? 1 : 0;
  if (fd >= 0) ::close(fd);
  return r;
}

Value NetIsReusePortAvailable0(VMState& state, VObject* self, const Value* args, size_t n,
                               bool* ok) {
  (void)state; (void)self; (void)args; (void)n; (void)ok;
  Value r{};
  r.i = 0;
#ifdef SO_REUSEPORT
  int fd = ::socket(AF_INET6, SOCK_STREAM, 0);
  if (fd < 0) fd = ::socket(AF_INET, SOCK_STREAM, 0);
  if (fd >= 0) {
    int one = 1;
    r.i = ::setsockopt(fd, SOL_SOCKET, SO_REUSEPORT, &one, sizeof(one)) == 0 ? 1 : 0;
    ::close(fd);
  }
#endif
  return r;
}

// ---- java.net.VmPlainDatagramSocketImpl：UDP native 面（POSIX 直通）----
// 字段契约同 TCP 面：DatagramSocketImpl.fd(FileDescriptor) / localPort(I)；
// AbstractPlainDatagramSocketImpl.timeout(I)/connected(Z)；
// DatagramPacket.buf([B)/offset/length/address/port。
namespace {

VObject* DatagramGetObjField(VObject* o, const char* name) {
  if (o == nullptr) return nullptr;
  VField* f = FindInstField(o->klass, name);
  VObject* v = nullptr;
  if (f != nullptr) std::memcpy(&v, o->field_data() + f->offset, sizeof(v));
  return v;
}

int32_t DatagramGetIntField(VObject* o, const char* name, int32_t def = 0) {
  if (o == nullptr) return def;
  VField* f = FindInstField(o->klass, name);
  return f != nullptr ? GetIField(o, f->offset) : def;
}

int DatagramSockFamily(int fd) {
  sockaddr_storage local{};
  socklen_t llen = sizeof(local);
  if (::getsockname(fd, reinterpret_cast<sockaddr*>(&local), &llen) == 0)
    return local.ss_family;
  return AF_INET6;
}

int DatagramSockPort(const sockaddr_storage& ss) {
  if (ss.ss_family == AF_INET) {
    sockaddr_in sin{};
    std::memcpy(&sin, &ss, sizeof(sin));
    return ntohs(sin.sin_port);
  }
  if (ss.ss_family == AF_INET6) {
    sockaddr_in6 sin6{};
    std::memcpy(&sin6, &ss, sizeof(sin6));
    return ntohs(sin6.sin6_port);
  }
  return 0;
}

bool DatagramReadPacket(VMState& state, VObject* p, std::vector<uint8_t>* out,
                        int32_t* off, VObject** addr, int32_t* port, bool* ok) {
  if (p == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "DatagramPacket is null");
    *ok = false;
    return false;
  }
  VObject* buf = DatagramGetObjField(p, "buf");
  int32_t o = DatagramGetIntField(p, "offset");
  int32_t len = DatagramGetIntField(p, "length");
  if (buf == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "DatagramPacket buffer is null");
    *ok = false;
    return false;
  }
  out->resize(static_cast<size_t>(len > 0 ? len : 0));
  if (len > 0) {
    int32_t array_len = reinterpret_cast<VArray*>(buf)->length;
    if (o < 0 || len < 0 || o > array_len - len) {
      state.ThrowNew("Ljava/lang/IndexOutOfBoundsException;", "DatagramPacket offset/length");
      *ok = false;
      return false;
    }
    ArrGetBytes(reinterpret_cast<VArray*>(buf), o, len, out->data());
  }
  *off = 0;
  *addr = static_cast<VObject*>(DatagramGetObjField(p, "address"));
  *port = DatagramGetIntField(p, "port", -1);
  return true;
}
}  // namespace

Value NetDatagramSocketCreate(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok) {
  (void)args; (void)n;
  VObject* fdobj = SockImplFd(self);
  if (self == nullptr || fdobj == nullptr) {
    state.ThrowNew("Ljava/net/SocketException;", "Socket is closed");
    *ok = false;
    return Value{};
  }
  int fd = ::socket(AF_INET6, SOCK_DGRAM, 0);
  if (fd >= 0) {
    int off = 0;  // 双栈（v4-mapped）；失败保留 v6-only
    ::setsockopt(fd, IPPROTO_IPV6, IPV6_V6ONLY, &off, sizeof(off));
  } else {
    fd = ::socket(AF_INET, SOCK_DGRAM, 0);
  }
  if (fd < 0) {
    state.ThrowNew("Ljava/net/SocketException;", std::string("socket: ") + std::strerror(errno));
    *ok = false;
    return Value{};
  }
  FDSetHostFd(fdobj, fd);
  SetIntObjField(self, "localPort", 0);
  return Value{};
}

Value NetDatagramSocketClose(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok) {
  (void)state; (void)args; (void)n; (void)ok;
  VObject* fdobj = SockImplFd(self);
  if (fdobj == nullptr) return Value{};
  int fd = FDHostFd(fdobj);
  if (fd >= 0) {
    ::close(fd);
    FDSetHostFd(fdobj, -1);
  }
  return Value{};
}

// bind0(lport, laddr)：laddr=null 视作通配地址（与 TCP socketBind 同口径）。
Value NetDatagramBind0(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  VObject* fdobj = SockImplFd(self);
  int fd = fdobj != nullptr ? FDHostFd(fdobj) : -1;
  if (fd < 0) {
    state.ThrowNew("Ljava/net/SocketException;", "Socket is closed");
    *ok = false;
    return Value{};
  }
  int32_t lport = n >= 1 ? args[0].i : 0;
  VObject* laddr = n >= 2 ? static_cast<VObject*>(args[1].ref) : nullptr;
  sockaddr_storage ss{};
  socklen_t slen = 0;
  if (laddr != nullptr) {
    if (!InetToSockaddr(state, laddr, lport, &ss, &slen, ok)) return Value{};
    std::string aerr;
    if (!AdaptSockaddrForSocket(fd, &ss, &slen, &aerr)) {
      state.ThrowNew("Ljava/net/SocketException;", aerr);
      *ok = false;
      return Value{};
    }
  } else {
    int family = DatagramSockFamily(fd);
    if (family == AF_INET) {
      sockaddr_in sin{};
      sin.sin_family = AF_INET;
      sin.sin_port = htons(static_cast<uint16_t>(lport));
      sin.sin_addr.s_addr = htonl(INADDR_ANY);
      std::memcpy(&ss, &sin, sizeof(sin));
      slen = sizeof(sin);
    } else {
      sockaddr_in6 sin6{};
      sin6.sin6_family = AF_INET6;
      sin6.sin6_port = htons(static_cast<uint16_t>(lport));
      std::memcpy(&ss, &sin6, sizeof(sin6));
      slen = sizeof(sin6);
    }
  }
  int rc;
  do {
    rc = ::bind(fd, reinterpret_cast<sockaddr*>(&ss), slen);
  } while (rc < 0 && errno == EINTR);
  if (rc < 0) {
    ThrowBindErrno(state, errno);
    *ok = false;
    return Value{};
  }
  sockaddr_storage local{};
  socklen_t llen = sizeof(local);
  if (::getsockname(fd, reinterpret_cast<sockaddr*>(&local), &llen) == 0) {
    SetIntObjField(self, "localPort", DatagramSockPort(local));
  }
  return Value{};
}

Value NetDatagramConnect0(VMState& state, VObject* self, const Value* args, size_t n,
                          bool* ok) {
  if (n < 2 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "connect address");
    *ok = false;
    return Value{};
  }
  VObject* fdobj = SockImplFd(self);
  int fd = fdobj != nullptr ? FDHostFd(fdobj) : -1;
  if (fd < 0) {
    state.ThrowNew("Ljava/net/SocketException;", "Socket is closed");
    *ok = false;
    return Value{};
  }
  sockaddr_storage ss{};
  socklen_t slen = 0;
  if (!InetToSockaddr(state, static_cast<VObject*>(args[0].ref), args[1].i, &ss, &slen, ok))
    return Value{};
  std::string aerr;
  if (!AdaptSockaddrForSocket(fd, &ss, &slen, &aerr)) {
    state.ThrowNew("Ljava/net/SocketException;", aerr);
    *ok = false;
    return Value{};
  }
  int rc;
  do {
    rc = ::connect(fd, reinterpret_cast<sockaddr*>(&ss), slen);
  } while (rc < 0 && errno == EINTR);
  if (rc < 0) {
    ThrowConnectErrno(state, errno);
    *ok = false;
    return Value{};
  }
  sockaddr_storage local{};
  socklen_t llen = sizeof(local);
  if (::getsockname(fd, reinterpret_cast<sockaddr*>(&local), &llen) == 0) {
    int lport = DatagramSockPort(local);
    if (lport > 0) SetIntObjField(self, "localPort", lport);
  }
  return Value{};
}

Value NetDatagramDisconnect0(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok) {
  VObject* fdobj = SockImplFd(self);
  int fd = fdobj != nullptr ? FDHostFd(fdobj) : -1;
  if (fd >= 0) {
    // Linux：connect(AF_UNSPEC) 解除 UDP 默认对端。
    sockaddr sa{};
    sa.sa_family = AF_UNSPEC;
    (void)n;
    (void)args;
    ::connect(fd, &sa, sizeof(sa));
  }
  (void)state;
  *ok = true;
  return Value{};
}

// send0(p)：p.address!=null → sendto；否则（已 connect 的 socket）走 send。
Value NetDatagramSend0(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  VObject* p = n >= 1 ? static_cast<VObject*>(args[0].ref) : nullptr;
  std::vector<uint8_t> data;
  int32_t off = 0;
  VObject* addr = nullptr;
  int32_t port = -1;
  if (!DatagramReadPacket(state, p, &data, &off, &addr, &port, ok)) return Value{};
  VObject* fdobj = SockImplFd(self);
  int fd = fdobj != nullptr ? FDHostFd(fdobj) : -1;
  if (fd < 0) {
    state.ThrowNew("Ljava/net/SocketException;", "Socket is closed");
    *ok = false;
    return Value{};
  }
  ssize_t r;
  if (addr != nullptr) {
    sockaddr_storage ss{};
    socklen_t slen = 0;
    if (!InetToSockaddr(state, addr, port, &ss, &slen, ok)) return Value{};
    std::string aerr;
    if (!AdaptSockaddrForSocket(fd, &ss, &slen, &aerr)) {
      state.ThrowNew("Ljava/net/SocketException;", aerr);
      *ok = false;
      return Value{};
    }
    do {
      r = ::sendto(fd, data.data(), data.size(), 0, reinterpret_cast<sockaddr*>(&ss), slen);
    } while (r < 0 && errno == EINTR);
  } else {
    if (DatagramGetIntField(self, "connected", 0) == 0) {
      state.ThrowNew("Ljava/net/SocketException;", "Destination address is null");
      *ok = false;
      return Value{};
    }
    do {
      r = ::send(fd, data.data(), data.size(), 0);
    } while (r < 0 && errno == EINTR);
  }
  if (r < 0) {
    state.ThrowNew("Ljava/net/SocketException;", std::strerror(errno));
    *ok = false;
  }
  return Value{};
}

// receive0(p)：按 SO_TIMEOUT（AbstractPlainDatagramSocketImpl.timeout 字段）
// 协程化等待 + recvfrom，回填 buf/address/port/length（AOSP packet 语义）。
Value NetDatagramReceive0(VMState& state, VObject* self, const Value* args, size_t n,
                          bool* ok) {
  *ok = true;
  VObject* p = n >= 1 ? static_cast<VObject*>(args[0].ref) : nullptr;
  if (p == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "DatagramPacket is null");
    *ok = false;
    return Value{};
  }
  VObject* fdobj = SockImplFd(self);
  int fd = fdobj != nullptr ? FDHostFd(fdobj) : -1;
  if (fd < 0) {
    state.ThrowNew("Ljava/net/SocketException;", "Socket is closed");
    *ok = false;
    return Value{};
  }
  VObject* buf = DatagramGetObjField(p, "buf");
  int32_t off = DatagramGetIntField(p, "offset");
  int32_t len = DatagramGetIntField(p, "length");
  if (buf == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "DatagramPacket buffer is null");
    *ok = false;
    return Value{};
  }
  int32_t array_len = reinterpret_cast<VArray*>(buf)->length;
  if (off < 0 || len < 0 || off > array_len - len) {
    state.ThrowNew("Ljava/lang/IndexOutOfBoundsException;", "DatagramPacket offset/length");
    *ok = false;
    return Value{};
  }
  int timeout_ms = DatagramGetIntField(self, "timeout", 0);
  long long deadline = timeout_ms > 0 ? MonotonicNowMs() + timeout_ms : -1;
  int pr = CooperativePoll(fd, POLLIN, deadline);
  if (pr == 0) {
    state.ThrowNew("Ljava/net/SocketTimeoutException;", "Receive timed out");
    *ok = false;
    return Value{};
  }
  if (pr < 0) {
    state.ThrowNew("Ljava/net/SocketException;", std::strerror(errno));
    *ok = false;
    return Value{};
  }
  std::vector<uint8_t> tmp(static_cast<size_t>(len > 0 ? len : 1));
  sockaddr_storage ss{};
  socklen_t slen = sizeof(ss);
  ssize_t r;
  do {
    r = ::recvfrom(fd, tmp.data(), static_cast<size_t>(len), 0,
                   reinterpret_cast<sockaddr*>(&ss), &slen);
  } while (r < 0 && errno == EINTR);
  if (r < 0) {
    state.ThrowNew("Ljava/net/SocketException;", std::strerror(errno));
    *ok = false;
    return Value{};
  }
  if (r > 0) ArrSetBytes(reinterpret_cast<VArray*>(buf), off, static_cast<int32_t>(r), tmp.data());
  VObject* addr = SockaddrToInetAddress(state, ss, ok);
  if (!*ok) return Value{};
  SetObjField(p, "address", addr);
  SetIntObjField(p, "port", DatagramSockPort(ss));
  SetIntObjField(p, "length", static_cast<int32_t>(r));
  return Value{};
}

Value NetDatagramPeek(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)n; (void)args;
  VObject* fdobj = SockImplFd(self);
  int fd = fdobj != nullptr ? FDHostFd(fdobj) : -1;
  Value r{};
  if (fd < 0) {
    state.ThrowNew("Ljava/net/SocketException;", "Socket is closed");
    *ok = false;
    return r;
  }
  uint8_t dummy = 0;
  sockaddr_storage ss{};
  socklen_t slen = sizeof(ss);
  ssize_t nr = ::recvfrom(fd, &dummy, 0, MSG_PEEK, reinterpret_cast<sockaddr*>(&ss), &slen);
  if (nr < 0 && errno != EAGAIN && errno != EWOULDBLOCK) {
    state.ThrowNew("Ljava/net/SocketException;", std::strerror(errno));
    *ok = false;
    return r;
  }
  r.i = DatagramSockPort(ss);
  return r;
}

// peekData(p)：MSG_PEEK|MSG_TRUNC 取数据长度与来源，不消费内核队列。
Value NetDatagramPeekData(VMState& state, VObject* self, const Value* args, size_t n,
                          bool* ok) {
  *ok = true;
  VObject* p = n >= 1 ? static_cast<VObject*>(args[0].ref) : nullptr;
  if (p == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "DatagramPacket is null");
    *ok = false;
    return Value{};
  }
  VObject* fdobj = SockImplFd(self);
  int fd = fdobj != nullptr ? FDHostFd(fdobj) : -1;
  if (fd < 0) {
    state.ThrowNew("Ljava/net/SocketException;", "Socket is closed");
    *ok = false;
    return Value{};
  }
  sockaddr_storage ss{};
  socklen_t slen = sizeof(ss);
  uint8_t dummy = 0;
  ssize_t nr = ::recvfrom(fd, &dummy, 1, MSG_PEEK | MSG_TRUNC,
                          reinterpret_cast<sockaddr*>(&ss), &slen);
  if (nr < 0) {
    state.ThrowNew("Ljava/net/SocketException;", std::strerror(errno));
    *ok = false;
    return Value{};
  }
  VObject* addr = SockaddrToInetAddress(state, ss, ok);
  if (!*ok) return Value{};
  SetObjField(p, "address", addr);
  SetIntObjField(p, "port", DatagramSockPort(ss));
  Value r{};
  r.i = static_cast<int32_t>(nr);
  return r;
}

Value NetDatagramSetTimeToLive(VMState& state, VObject* self, const Value* args, size_t n,
                               bool* ok) {
  *ok = true;
  int ttl = n >= 1 ? args[0].i : 1;
  if (ttl < 0 || ttl > 255) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "ttl out of range");
    *ok = false;
    return Value{};
  }
  VObject* fdobj = SockImplFd(self);
  int fd = fdobj != nullptr ? FDHostFd(fdobj) : -1;
  if (fd < 0) {
    state.ThrowNew("Ljava/net/SocketException;", "Socket is closed");
    *ok = false;
    return Value{};
  }
  uint8_t v = static_cast<uint8_t>(ttl);
  int rc4 = ::setsockopt(fd, IPPROTO_IP, IP_MULTICAST_TTL, &v, sizeof(v));
  int rc6 = ::setsockopt(fd, IPPROTO_IPV6, IPV6_MULTICAST_HOPS, &ttl, sizeof(ttl));
  if (rc4 != 0 && rc6 != 0) {
    state.ThrowNew("Ljava/net/SocketException;", std::strerror(errno));
    *ok = false;
  }
  return Value{};
}

Value NetDatagramGetTimeToLive(VMState& state, VObject* self, const Value* args, size_t n,
                               bool* ok) {
  (void)args; (void)n;
  VObject* fdobj = SockImplFd(self);
  int fd = fdobj != nullptr ? FDHostFd(fdobj) : -1;
  Value r{};
  if (fd < 0) {
    state.ThrowNew("Ljava/net/SocketException;", "Socket is closed");
    *ok = false;
    return r;
  }
  uint8_t v4 = 0;
  socklen_t l4 = sizeof(v4);
  if (::getsockopt(fd, IPPROTO_IP, IP_MULTICAST_TTL, &v4, &l4) == 0) {
    r.i = v4;
    return r;
  }
  int v6 = 0;
  socklen_t l6 = sizeof(v6);
  if (::getsockopt(fd, IPPROTO_IPV6, IPV6_MULTICAST_HOPS, &v6, &l6) == 0) {
    r.i = v6;
    return r;
  }
  int ttl = 1;
  socklen_t l = sizeof(ttl);
  if (::getsockopt(fd, IPPROTO_IP, IP_TTL, &ttl, &l) == 0) {
    r.i = ttl;
    return r;
  }
  state.ThrowNew("Ljava/net/SocketException;", std::strerror(errno));
  *ok = false;
  return r;
}

Value NetDatagramSetTTL(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  int ttl = n >= 1 ? (args[0].i & 0xff) : 1;
  VObject* fdobj = SockImplFd(self);
  int fd = fdobj != nullptr ? FDHostFd(fdobj) : -1;
  if (fd < 0) {
    state.ThrowNew("Ljava/net/SocketException;", "Socket is closed");
    *ok = false;
    return Value{};
  }
  if (::setsockopt(fd, IPPROTO_IP, IP_TTL, &ttl, sizeof(ttl)) != 0) {
    state.ThrowNew("Ljava/net/SocketException;", std::strerror(errno));
    *ok = false;
  }
  return Value{};
}

Value NetDatagramGetTTL(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args; (void)n;
  VObject* fdobj = SockImplFd(self);
  int fd = fdobj != nullptr ? FDHostFd(fdobj) : -1;
  Value r{};
  if (fd < 0) {
    state.ThrowNew("Ljava/net/SocketException;", "Socket is closed");
    *ok = false;
    return r;
  }
  int ttl = 1;
  socklen_t l = sizeof(ttl);
  if (::getsockopt(fd, IPPROTO_IP, IP_TTL, &ttl, &l) != 0) {
    if (::getsockopt(fd, IPPROTO_IPV6, IPV6_UNICAST_HOPS, &ttl, &l) != 0) {
      state.ThrowNew("Ljava/net/SocketException;", std::strerror(errno));
      *ok = false;
      return r;
    }
  }
  r.i = static_cast<int8_t>(ttl);
  return r;
}

namespace {
int32_t DatagramNetIfIndex(VObject* net_if) {
  if (net_if == nullptr) return 0;
  VField* f = FindInstField(net_if->klass, "index");
  return f != nullptr ? GetIField(net_if, f->offset) : 0;
}

Value DatagramMulticast(VMState& state, VObject* self, const Value* args, size_t n,
                        bool join, bool* ok) {
  *ok = true;
  if (n < 1 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "multicast address");
    *ok = false;
    return Value{};
  }
  VObject* fdobj = SockImplFd(self);
  int fd = fdobj != nullptr ? FDHostFd(fdobj) : -1;
  if (fd < 0) {
    state.ThrowNew("Ljava/net/SocketException;", "Socket is closed");
    *ok = false;
    return Value{};
  }
  std::vector<uint8_t> bytes;
  int32_t scope = 0;
  if (!InetAddrBytes(state, static_cast<VObject*>(args[0].ref), &bytes, &scope, ok))
    return Value{};
  VObject* net_if = n >= 2 ? static_cast<VObject*>(args[1].ref) : nullptr;
  int32_t ifindex = DatagramNetIfIndex(net_if);
  int rc = -1;
  if (bytes.size() == 4) {
    ip_mreqn req{};
    std::memcpy(&req.imr_multiaddr, bytes.data(), 4);
    req.imr_address.s_addr = htonl(INADDR_ANY);
    req.imr_ifindex = ifindex;
    rc = ::setsockopt(fd, IPPROTO_IP, join ? IP_ADD_MEMBERSHIP : IP_DROP_MEMBERSHIP, &req,
                      sizeof(req));
  } else {
    ipv6_mreq req{};
    std::memcpy(&req.ipv6mr_multiaddr, bytes.data(), 16);
    req.ipv6mr_interface = static_cast<unsigned int>(ifindex);
    rc = ::setsockopt(fd, IPPROTO_IPV6, join ? IPV6_JOIN_GROUP : IPV6_LEAVE_GROUP, &req,
                      sizeof(req));
  }
  if (rc != 0) {
    state.ThrowNew("Ljava/net/SocketException;", std::strerror(errno));
    *ok = false;
  }
  return Value{};
}
}  // namespace

Value NetDatagramJoin(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  return DatagramMulticast(state, self, args, n, true, ok);
}

Value NetDatagramLeave(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  return DatagramMulticast(state, self, args, n, false, ok);
}

namespace {
// val（Boolean/Integer）→ int；失败返回 false（不抛，调用侧兜底）。
bool DatagramBoxedInt(VMState& state, VObject* val, int32_t* out) {
  if (val == nullptr || val->klass == nullptr) return false;
  const std::string& desc = val->klass->descriptor;
  Value v{};
  if (desc == "Ljava/lang/Boolean;") {
    if (!UnboxValue(state, val, 'Z', &v)) return false;
    *out = v.i != 0 ? 1 : 0;
    return true;
  }
  if (desc == "Ljava/lang/Integer;") {
    if (!UnboxValue(state, val, 'I', &v)) return false;
    *out = v.i;
    return true;
  }
  return false;
}
}  // namespace

Value NetDatagramSetOption0(VMState& state, VObject* self, const Value* args, size_t n,
                            bool* ok) {
  *ok = true;
  VObject* fdobj = SockImplFd(self);
  int fd = fdobj != nullptr ? FDHostFd(fdobj) : -1;
  if (fd < 0) {
    state.ThrowNew("Ljava/net/SocketException;", "Socket is closed");
    *ok = false;
    return Value{};
  }
  int opt = n >= 1 ? args[0].i : -1;
  VObject* val = n >= 2 ? static_cast<VObject*>(args[1].ref) : nullptr;
  int32_t iv = 0;
  int rc = 0;
  switch (opt) {
    case 0x0004:  // SO_REUSEADDR
    case 0x000E:  // SO_REUSEPORT
    case 0x0020: {  // SO_BROADCAST
      if (!DatagramBoxedInt(state, val, &iv)) {
        state.ThrowNew("Ljava/net/SocketException;", "bad boolean option value");
        *ok = false;
        return Value{};
      }
      int sys_opt = opt == 0x0004 ? SO_REUSEADDR : opt == 0x000E ? SO_REUSEPORT : SO_BROADCAST;
      rc = ::setsockopt(fd, SOL_SOCKET, sys_opt, &iv, sizeof(iv));
      break;
    }
    case 0x1001:  // SO_SNDBUF
    case 0x1002: {  // SO_RCVBUF
      if (!DatagramBoxedInt(state, val, &iv)) {
        state.ThrowNew("Ljava/net/SocketException;", "bad buffer size option value");
        *ok = false;
        return Value{};
      }
      rc = ::setsockopt(fd, SOL_SOCKET, opt == 0x1001 ? SO_SNDBUF : SO_RCVBUF, &iv, sizeof(iv));
      break;
    }
    case 0x0003: {  // IP_TOS
      if (!DatagramBoxedInt(state, val, &iv)) {
        state.ThrowNew("Ljava/net/SocketException;", "bad IP_TOS value");
        *ok = false;
        return Value{};
      }
      if (DatagramSockFamily(fd) == AF_INET6) {
#ifdef IPV6_TCLASS
        rc = ::setsockopt(fd, IPPROTO_IPV6, IPV6_TCLASS, &iv, sizeof(iv));
#else
        rc = ::setsockopt(fd, IPPROTO_IP, IP_TOS, &iv, sizeof(iv));
#endif
      } else {
        rc = ::setsockopt(fd, IPPROTO_IP, IP_TOS, &iv, sizeof(iv));
      }
      break;
    }
    case 0x0012: {  // IP_MULTICAST_LOOP
      if (!DatagramBoxedInt(state, val, &iv)) {
        state.ThrowNew("Ljava/net/SocketException;", "bad IP_MULTICAST_LOOP value");
        *ok = false;
        return Value{};
      }
      uint8_t loop = static_cast<uint8_t>(iv != 0 ? 1 : 0);
      rc = ::setsockopt(fd, IPPROTO_IP, IP_MULTICAST_LOOP, &loop, sizeof(loop));
      if (rc != 0) {
        rc = ::setsockopt(fd, IPPROTO_IPV6, IPV6_MULTICAST_LOOP, &loop, sizeof(loop));
      }
      break;
    }
    case 0x0010: {  // IP_MULTICAST_IF（InetAddress）
      if (val == nullptr) {
        state.ThrowNew("Ljava/net/SocketException;", "bad IP_MULTICAST_IF value");
        *ok = false;
        return Value{};
      }
      sockaddr_storage ss{};
      socklen_t slen = 0;
      if (!InetToSockaddr(state, val, 0, &ss, &slen, ok)) return Value{};
      if (ss.ss_family == AF_INET) {
        sockaddr_in sin{};
        std::memcpy(&sin, &ss, sizeof(sin));
        rc = ::setsockopt(fd, IPPROTO_IP, IP_MULTICAST_IF, &sin.sin_addr, sizeof(sin.sin_addr));
      } else {
        sockaddr_in6 sin6{};
        std::memcpy(&sin6, &ss, sizeof(sin6));
        rc = ::setsockopt(fd, IPPROTO_IPV6, IPV6_MULTICAST_IF, &sin6.sin6_scope_id,
                          sizeof(sin6.sin6_scope_id));
      }
      break;
    }
    case 0x001F: {  // IP_MULTICAST_IF2（NetworkInterface）
      int32_t ifindex = DatagramNetIfIndex(val);
      rc = ::setsockopt(fd, IPPROTO_IPV6, IPV6_MULTICAST_IF, &ifindex, sizeof(ifindex));
      break;
    }
    case 0x1006:  // SO_TIMEOUT：Java 层 timeout 字段承载（同 TCP native no-op）
    default:
      return Value{};
  }
  if (rc != 0) {
    state.ThrowNew("Ljava/net/SocketException;", std::strerror(errno));
    *ok = false;
  }
  return Value{};
}

Value NetDatagramGetOption(VMState& state, VObject* self, const Value* args, size_t n,
                           bool* ok) {
  *ok = true;
  VObject* fdobj = SockImplFd(self);
  int fd = fdobj != nullptr ? FDHostFd(fdobj) : -1;
  if (fd < 0) {
    state.ThrowNew("Ljava/net/SocketException;", "Socket is closed");
    *ok = false;
    return Value{};
  }
  int opt = n >= 1 ? args[0].i : -1;
  if (opt == 0x000F) {  // SO_BINDADDR → InetAddress
    sockaddr_storage local{};
    socklen_t llen = sizeof(local);
    if (::getsockname(fd, reinterpret_cast<sockaddr*>(&local), &llen) != 0 ||
        (local.ss_family != AF_INET && local.ss_family != AF_INET6)) {
      uint8_t any[4] = {0, 0, 0, 0};
      VObject* addr = MakeInetAddressBytes(state, any, 4, nullptr, 0, ok);
      Value r{};
      r.ref = addr;
      return r;
    }
    VObject* addr = SockaddrToInetAddress(state, local, ok);
    Value r{};
    if (*ok) r.ref = addr;
    return r;
  }
  auto box_int = [&](int32_t v) -> Value {
    Value in{};
    in.i = v;
    ObjHeader* boxed = nullptr;
    if (!BoxValue(state, 'I', in, &boxed) || boxed == nullptr) {
      *ok = false;
      return Value{};
    }
    Value out{};
    out.ref = boxed;
    return out;
  };
  auto get_int_opt = [&](int level, int name, int* out) -> bool {
    *out = 0;
    socklen_t l = sizeof(*out);
    return ::getsockopt(fd, level, name, out, &l) == 0;
  };
  int v = 0;
  bool boolish = false;
  bool success = false;
  switch (opt) {
    case 0x0004:  // SO_REUSEADDR
      boolish = true;
      success = get_int_opt(SOL_SOCKET, SO_REUSEADDR, &v);
      break;
    case 0x000E:  // SO_REUSEPORT
      boolish = true;
      success = get_int_opt(SOL_SOCKET, SO_REUSEPORT, &v);
      break;
    case 0x0020:  // SO_BROADCAST
      boolish = true;
      success = get_int_opt(SOL_SOCKET, SO_BROADCAST, &v);
      break;
    case 0x1001:  // SO_SNDBUF
      success = get_int_opt(SOL_SOCKET, SO_SNDBUF, &v);
      break;
    case 0x1002:  // SO_RCVBUF
      success = get_int_opt(SOL_SOCKET, SO_RCVBUF, &v);
      break;
    case 0x0003:  // IP_TOS
      if (DatagramSockFamily(fd) == AF_INET6) {
#ifdef IPV6_TCLASS
        success = get_int_opt(IPPROTO_IPV6, IPV6_TCLASS, &v);
#else
        success = get_int_opt(IPPROTO_IP, IP_TOS, &v);
#endif
      } else {
        success = get_int_opt(IPPROTO_IP, IP_TOS, &v);
      }
      break;
    case 0x0012: {  // IP_MULTICAST_LOOP
      boolish = true;
      uint8_t loop = 0;
      socklen_t l = sizeof(loop);
      success = ::getsockopt(fd, IPPROTO_IP, IP_MULTICAST_LOOP, &loop, &l) == 0;
      if (!success) success = ::getsockopt(fd, IPPROTO_IPV6, IPV6_MULTICAST_LOOP, &loop, &l) == 0;
      v = loop != 0 ? 1 : 0;
      break;
    }
    case 0x0010: {  // IP_MULTICAST_IF → InetAddress
      in_addr ia{};
      socklen_t l = sizeof(ia);
      if (::getsockopt(fd, IPPROTO_IP, IP_MULTICAST_IF, &ia, &l) != 0) {
        return Value{};  // null（Java 面按 InetAddress 处理）
      }
      VObject* addr = MakeInetAddressBytes(state, reinterpret_cast<const uint8_t*>(&ia), 4,
                                           nullptr, 0, ok);
      Value r{};
      if (*ok) r.ref = addr;
      return r;
    }
    case 0x001F:  // IP_MULTICAST_IF2：Java 面要求 NetworkInterface；未实现返回 null
      return Value{};
    case 0x1006:  // SO_TIMEOUT 在 Java 层处理
    default:
      return Value{};
  }
  if (!success) {
    state.ThrowNew("Ljava/net/SocketException;", std::strerror(errno));
    *ok = false;
    return Value{};
  }
  if (boolish) v = v != 0 ? 1 : 0;
  return box_int(v);
}

Value NetDatagramDataAvailable(VMState& state, VObject* self, const Value* args, size_t n,
                               bool* ok) {
  (void)args; (void)n;
  VObject* fdobj = SockImplFd(self);
  int fd = fdobj != nullptr ? FDHostFd(fdobj) : -1;
  Value r{};
  if (fd < 0) {
    state.ThrowNew("Ljava/net/SocketException;", "Socket is closed");
    *ok = false;
    return r;
  }
  int nbytes = 0;
  if (::ioctl(fd, FIONREAD, &nbytes) != 0) {
    r.i = 0;
    return r;
  }
  r.i = nbytes > 0 ? nbytes : 0;
  return r;
}

// java.lang.StringUTF16.isBigEndian（lib native 面：byte[] UTF16 打包字节序探测；
}  // namespace nestvm::runtime

namespace nestvm::runtime {

// ---- android.net.LocalSocket / LocalServerSocket AF_UNIX 原生桥 ----
// AOSP LocalSocket 以 AF_UNIX 承载 abstract / reserved / filesystem 命名空间；
// 宿主机核与 guest app 同进程命名空间，桥直接操作宿主 fd 即可被系统侧或其他
// app 进程连接。阻塞原语沿用 CooperativePoll 切片等待，避免卡住宿主线程。
namespace {
std::mutex g_local_socket_fd_mu;
std::unordered_map<int, VMState*> g_local_socket_fd_owners;

void TrackLocalSocketFd(VMState& state, int fd) {
  if (fd < 0) return;
  std::lock_guard<std::mutex> lock(g_local_socket_fd_mu);
  g_local_socket_fd_owners[fd] = &state;
}

void UntrackLocalSocketFd(int fd) {
  if (fd < 0) return;
  std::lock_guard<std::mutex> lock(g_local_socket_fd_mu);
  g_local_socket_fd_owners.erase(fd);
}

void ThrowLocalSocketError(VMState& state, const char* what, int err, bool* ok) {
  state.ThrowNew("Ljava/io/IOException;",
                 std::string(what ? what : "local socket") + ": " + std::strerror(err));
  *ok = false;
}

bool BuildUnixSocketAddress(const std::string& name, int namespace_kind,
                            sockaddr_un* addr, socklen_t* addr_len,
                            std::string* error) {
  std::memset(addr, 0, sizeof(*addr));
  addr->sun_family = AF_UNIX;
  std::string path;
  if (namespace_kind == 0) {  // ABSTRACT
    path.reserve(name.size() + 1);
    path.push_back('\0');
    path.append(name);
  } else if (namespace_kind == 1) {  // RESERVED
    static const char kReservedPrefix[] = "android:";
    path.reserve(sizeof(kReservedPrefix) - 1 + name.size() + 1);
    path.push_back('\0');
    path.append(kReservedPrefix, sizeof(kReservedPrefix) - 1);
    path.append(name);
  } else {  // FILESYSTEM
    if (name.empty() || name[0] != '/') {
      if (error != nullptr) *error = "filesystem socket name must be absolute";
      return false;
    }
    path = name;
  }
  if (path.size() >= sizeof(addr->sun_path)) {
    if (error != nullptr) *error = "socket path too long";
    return false;
  }
  std::memcpy(addr->sun_path, path.data(), path.size());
  if (namespace_kind == 2) {
    *addr_len = static_cast<socklen_t>(offsetof(sockaddr_un, sun_path) + path.size() + 1);
  } else {
    *addr_len = static_cast<socklen_t>(offsetof(sockaddr_un, sun_path) + path.size());
  }
  return true;
}

int CreateUnixSocketFd(int sock_type) {
  int linux_type = -1;
  switch (sock_type) {
    case 1:  // LocalSocket.SOCKET_DGRAM
      linux_type = SOCK_DGRAM;
      break;
    case 2:  // LocalSocket.SOCKET_STREAM
      linux_type = SOCK_STREAM;
      break;
    case 3:  // LocalSocket.SOCKET_SEQPACKET
      linux_type = SOCK_SEQPACKET;
      break;
    default:
      errno = EINVAL;
      return -1;
  }
  int fd;
  do {
    fd = ::socket(AF_UNIX, linux_type | SOCK_CLOEXEC, 0);
  } while (fd < 0 && errno == EINTR);
  if (fd >= 0) {
    int flags = ::fcntl(fd, F_GETFL, 0);
    if (flags >= 0) ::fcntl(fd, F_SETFL, flags | O_NONBLOCK);
  }
  return fd;
}

std::string LocalSocketAddressName(const sockaddr_un& addr, socklen_t len) {
  if (len <= offsetof(sockaddr_un, sun_path)) return std::string();
  const size_t max_len = sizeof(addr.sun_path);
  size_t path_len = std::min<size_t>(len - offsetof(sockaddr_un, sun_path), max_len);
  const char* raw = addr.sun_path;
  if (path_len > 0 && raw[0] == '\0') {
    std::string s(raw + 1, path_len > 1 ? path_len - 1 : 0);
    return s;
  }
  size_t n = 0;
  while (n < path_len && raw[n] != '\0') ++n;
  return std::string(raw, n);
}

bool QueryUnixSocketName(int fd, bool peer, std::string* name) {
  sockaddr_un addr{};
  socklen_t len = sizeof(addr);
  int rc = peer ? ::getpeername(fd, reinterpret_cast<sockaddr*>(&addr), &len)
                : ::getsockname(fd, reinterpret_cast<sockaddr*>(&addr), &len);
  if (rc != 0) return false;
  *name = LocalSocketAddressName(addr, len);
  return true;
}
}  // namespace

Value VmLocalSocketCreate(VMState& state, VObject* self, const Value* args, size_t n,
                          bool* ok) {
  (void)self;
  *ok = true;
  int sock_type = n >= 1 ? args[0].i : 2;
  int fd = CreateUnixSocketFd(sock_type);
  if (fd < 0) {
    ThrowLocalSocketError(state, "socket", errno, ok);
    return Value{};
  }
  TrackLocalSocketFd(state, fd);
  Value r{};
  r.i = fd;
  return r;
}

Value VmLocalSocketBind(VMState& state, VObject* self, const Value* args, size_t n,
                        bool* ok) {
  (void)self;
  *ok = true;
  if (n < 3 || args[1].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "local socket name");
    *ok = false;
    return Value{};
  }
  int fd = args[0].i;
  std::string name = Mutf8Arg(args[1]);
  sockaddr_un addr{};
  socklen_t addr_len = 0;
  std::string err;
  if (!BuildUnixSocketAddress(name, args[2].i, &addr, &addr_len, &err)) {
    state.ThrowNew("Ljava/io/IOException;", err);
    *ok = false;
    return Value{};
  }
  int rc;
  do {
    rc = ::bind(fd, reinterpret_cast<sockaddr*>(&addr), addr_len);
  } while (rc < 0 && errno == EINTR);
  if (rc != 0) ThrowLocalSocketError(state, "bind", errno, ok);
  return Value{};
}

Value VmLocalSocketListen(VMState& state, VObject* self, const Value* args, size_t n,
                          bool* ok) {
  (void)self;
  *ok = true;
  int fd = n >= 1 ? args[0].i : -1;
  int backlog = n >= 2 ? args[1].i : 50;
  int rc;
  do {
    rc = ::listen(fd, backlog);
  } while (rc < 0 && errno == EINTR);
  if (rc != 0) ThrowLocalSocketError(state, "listen", errno, ok);
  return Value{};
}

Value VmLocalSocketAccept(VMState& state, VObject* self, const Value* args, size_t n,
                          bool* ok) {
  (void)self;
  *ok = true;
  int fd = n >= 1 ? args[0].i : -1;
  if (fd < 0) {
    state.ThrowNew("Ljava/io/IOException;", "Socket closed");
    *ok = false;
    return Value{};
  }
  for (;;) {
    int pr = CooperativePoll(fd, POLLIN, -1);
    if (pr == 0) continue;
    if (pr < 0) {
      ThrowLocalSocketError(state, "accept poll", errno, ok);
      return Value{};
    }
    int client_fd;
    do {
      client_fd = ::accept4(fd, nullptr, nullptr, SOCK_CLOEXEC);
    } while (client_fd < 0 && errno == EINTR);
    if (client_fd >= 0) {
      int flags = ::fcntl(client_fd, F_GETFL, 0);
      if (flags >= 0) ::fcntl(client_fd, F_SETFL, flags | O_NONBLOCK);
      TrackLocalSocketFd(state, client_fd);
      Value r{};
      r.i = client_fd;
      return r;
    }
    if (errno == EAGAIN || errno == EWOULDBLOCK) continue;
    ThrowLocalSocketError(state, "accept", errno, ok);
    return Value{};
  }
}

Value VmLocalSocketConnect(VMState& state, VObject* self, const Value* args, size_t n,
                           bool* ok) {
  (void)self;
  *ok = true;
  if (n < 4 || args[1].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "local socket name");
    *ok = false;
    return Value{};
  }
  int fd = args[0].i;
  std::string name = Mutf8Arg(args[1]);
  int timeout_ms = args[3].i;
  sockaddr_un addr{};
  socklen_t addr_len = 0;
  std::string err;
  if (!BuildUnixSocketAddress(name, args[2].i, &addr, &addr_len, &err)) {
    state.ThrowNew("Ljava/io/IOException;", err);
    *ok = false;
    return Value{};
  }
  int rc;
  do {
    rc = ::connect(fd, reinterpret_cast<sockaddr*>(&addr), addr_len);
  } while (rc < 0 && errno == EINTR);
  if (rc == 0) return Value{};
  if (errno != EINPROGRESS && errno != EWOULDBLOCK && errno != EAGAIN) {
    ThrowLocalSocketError(state, "connect", errno, ok);
    return Value{};
  }
  long long deadline = timeout_ms > 0 ? MonotonicNowMs() + timeout_ms : -1;
  int pr = CooperativePoll(fd, POLLOUT, deadline);
  if (pr == 0) {
    state.ThrowNew("Ljava/net/SocketTimeoutException;", "connect timed out");
    *ok = false;
    return Value{};
  }
  if (pr < 0) {
    ThrowLocalSocketError(state, "connect poll", errno, ok);
    return Value{};
  }
  int soerr = 0;
  socklen_t soerr_len = sizeof(soerr);
  if (::getsockopt(fd, SOL_SOCKET, SO_ERROR, &soerr, &soerr_len) != 0) soerr = errno;
  if (soerr != 0) {
    ThrowLocalSocketError(state, "connect", soerr, ok);
  }
  return Value{};
}

Value VmLocalSocketReadWithFds(VMState& state, VObject* self, const Value* args,
                               size_t n, bool* ok) {
  (void)self;
  *ok = true;
  if (n < 5 || args[1].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "local socket read buffer");
    *ok = false;
    return Value{};
  }
  int fd = args[0].i;
  int32_t off = args[2].i;
  int32_t len = args[3].i;
  int32_t timeout_ms = args[4].i;
  VArray* anc_out =
      (n >= 6 && args[5].ref != nullptr) ? static_cast<VArray*>(args[5].ref) : nullptr;
  if (anc_out != nullptr && anc_out->length > 0) anc_out->store_raw(0, 0);
  VArray* buf = ArgByteArray(state, args[1], off, len, ok);
  if (!*ok) return Value{};
  if (len == 0) {
    Value r{};
    r.i = 0;
    return r;
  }
  long long deadline = timeout_ms > 0 ? MonotonicNowMs() + timeout_ms : -1;
  for (;;) {
    int pr = CooperativePoll(fd, POLLIN, deadline);
    if (pr == 0) {
      state.ThrowNew("Ljava/net/SocketTimeoutException;", "Read timed out");
      *ok = false;
      return Value{};
    }
    if (pr < 0) {
      ThrowLocalSocketError(state, "read poll", errno, ok);
      return Value{};
    }
    std::vector<unsigned char> tmp(static_cast<size_t>(len));
    struct iovec iov {};
    iov.iov_base = tmp.data();
    iov.iov_len = tmp.size();
    char cbuf[CMSG_SPACE(sizeof(int) * 16)] = {};
    struct msghdr msg {};
    msg.msg_iov = &iov;
    msg.msg_iovlen = 1;
    msg.msg_control = cbuf;
    msg.msg_controllen = sizeof(cbuf);
    ssize_t r;
    do {
      r = ::recvmsg(fd, &msg, MSG_CMSG_CLOEXEC);
    } while (r < 0 && errno == EINTR);
    if (r >= 0) {
      if (r > 0) ArrSetBytes(buf, off, static_cast<int32_t>(r), tmp.data());
      std::vector<int> received_fds;
      for (struct cmsghdr* cm = CMSG_FIRSTHDR(&msg); cm != nullptr;
           cm = CMSG_NXTHDR(&msg, cm)) {
        if (cm->cmsg_level != SOL_SOCKET || cm->cmsg_type != SCM_RIGHTS) continue;
        if (cm->cmsg_len < CMSG_LEN(0)) continue;
        size_t payload = cm->cmsg_len - CMSG_LEN(0);
        size_t count = payload / sizeof(int);
        const int* data = reinterpret_cast<const int*>(CMSG_DATA(cm));
        for (size_t i = 0; i < count; ++i) {
          if (data[i] >= 0) received_fds.push_back(data[i]);
        }
      }
      int capacity = 0;
      if (anc_out != nullptr && anc_out->length > 0) {
        capacity = anc_out->length - 1;
      }
      int stored = 0;
      for (int newfd : received_fds) {
        if (stored < capacity) {
          TrackLocalSocketFd(state, newfd);
          anc_out->store_raw(static_cast<uint32_t>(stored + 1),
                             static_cast<uint32_t>(newfd));
          ++stored;
        } else {
          ::close(newfd);
        }
      }
      if (anc_out != nullptr && anc_out->length > 0) {
        anc_out->store_raw(0, static_cast<uint32_t>(stored));
      }
      Value out{};
      out.i = static_cast<int32_t>(r);
      return out;
    }
    if (errno == EAGAIN || errno == EWOULDBLOCK) continue;
    ThrowLocalSocketError(state, "read", errno, ok);
    return Value{};
  }
}

Value VmLocalSocketRead(VMState& state, VObject* self, const Value* args, size_t n,
                        bool* ok) {
  return VmLocalSocketReadWithFds(state, self, args, std::min<size_t>(n, 5), ok);
}

Value VmLocalSocketWriteWithFds(VMState& state, VObject* self, const Value* args,
                                size_t n, bool* ok) {
  (void)self;
  *ok = true;
  if (n < 4 || args[1].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "local socket write buffer");
    *ok = false;
    return Value{};
  }
  int fd = args[0].i;
  int32_t off = args[2].i;
  int32_t len = args[3].i;
  std::vector<int> send_fds;
  if (n >= 5 && args[4].ref != nullptr) {
    VArray* fd_array = static_cast<VArray*>(args[4].ref);
    for (int32_t i = 0; i < fd_array->length; ++i) {
      int hostfd = static_cast<int32_t>(fd_array->load_raw(i));
      if (hostfd < 0) {
        ThrowLocalSocketError(state, "write", EBADF, ok);
        return Value{};
      }
      send_fds.push_back(hostfd);
    }
  }
  VArray* buf = ArgByteArray(state, args[1], off, len, ok);
  if (!*ok) return Value{};
  if (len == 0) return Value{};
  std::vector<unsigned char> tmp(static_cast<size_t>(len));
  ArrGetBytes(buf, off, len, tmp.data());
  size_t sent = 0;
  bool control_sent = send_fds.empty();
  while (sent < tmp.size()) {
    if (!control_sent) {
      struct iovec iov {};
      iov.iov_base = tmp.data();
      iov.iov_len = tmp.size();
      std::vector<char> control(CMSG_SPACE(sizeof(int) * send_fds.size()));
      struct msghdr msg {};
      msg.msg_iov = &iov;
      msg.msg_iovlen = 1;
      msg.msg_control = control.data();
      msg.msg_controllen = control.size();
      struct cmsghdr* cm = CMSG_FIRSTHDR(&msg);
      cm->cmsg_level = SOL_SOCKET;
      cm->cmsg_type = SCM_RIGHTS;
      cm->cmsg_len = CMSG_LEN(sizeof(int) * send_fds.size());
      std::memcpy(CMSG_DATA(cm), send_fds.data(), sizeof(int) * send_fds.size());
      ssize_t r = ::sendmsg(fd, &msg, MSG_NOSIGNAL);
      if (r > 0) {
        sent += static_cast<size_t>(r);
        control_sent = true;
        continue;
      }
      if (r < 0 && errno == EINTR) continue;
      if (r < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
        int pr = CooperativePoll(fd, POLLOUT, -1);
        if (pr > 0) continue;
        ThrowLocalSocketError(state, "write poll", errno, ok);
        return Value{};
      }
      ThrowLocalSocketError(state, "write", r < 0 ? errno : EPIPE, ok);
      return Value{};
    }
    ssize_t r = ::send(fd, tmp.data() + sent, tmp.size() - sent, MSG_NOSIGNAL);
    if (r > 0) {
      sent += static_cast<size_t>(r);
      continue;
    }
    if (r < 0 && errno == EINTR) continue;
    if (r < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
      int pr = CooperativePoll(fd, POLLOUT, -1);
      if (pr > 0) continue;
      ThrowLocalSocketError(state, "write poll", errno, ok);
      return Value{};
    }
    ThrowLocalSocketError(state, "write", r < 0 ? errno : EPIPE, ok);
    return Value{};
  }
  return Value{};
}

Value VmLocalSocketWrite(VMState& state, VObject* self, const Value* args, size_t n,
                         bool* ok) {
  return VmLocalSocketWriteWithFds(state, self, args, std::min<size_t>(n, 4), ok);
}

Value VmLocalSocketAvailable(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok) {
  (void)self;
  *ok = true;
  int fd = n >= 1 ? args[0].i : -1;
  int avail = 0;
  if (fd >= 0 && ::ioctl(fd, FIONREAD, &avail) != 0) {
    ThrowLocalSocketError(state, "available", errno, ok);
    return Value{};
  }
  Value r{};
  r.i = avail;
  return r;
}

Value VmLocalSocketClose(VMState& state, VObject* self, const Value* args, size_t n,
                         bool* ok) {
  (void)self;
  (void)state;
  *ok = true;
  int fd = n >= 1 ? args[0].i : -1;
  if (fd >= 0) {
    UntrackLocalSocketFd(fd);
    ::close(fd);
  }
  return Value{};
}

Value VmLocalSocketShutdown(VMState& state, VObject* self, const Value* args, size_t n,
                            bool* ok) {
  (void)self;
  *ok = true;
  int fd = n >= 1 ? args[0].i : -1;
  int how = n >= 2 ? args[1].i : 2;
  int linux_how = how == 0 ? SHUT_RD : how == 1 ? SHUT_WR : SHUT_RDWR;
  if (fd < 0 || ::shutdown(fd, linux_how) != 0) {
    ThrowLocalSocketError(state, "shutdown", fd < 0 ? EBADF : errno, ok);
  }
  return Value{};
}

Value VmLocalSocketSetBufferSize(VMState& state, VObject* self, const Value* args,
                                 size_t n, bool* ok) {
  (void)self;
  *ok = true;
  if (n < 3) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "buffer size");
    *ok = false;
    return Value{};
  }
  int fd = args[0].i;
  int opt = args[1].i == 0 ? SO_RCVBUF : SO_SNDBUF;
  int size = args[2].i;
  if (::setsockopt(fd, SOL_SOCKET, opt, &size, sizeof(size)) != 0) {
    ThrowLocalSocketError(state, "setsockopt", errno, ok);
  }
  return Value{};
}

Value VmLocalSocketGetBufferSize(VMState& state, VObject* self, const Value* args,
                                 size_t n, bool* ok) {
  (void)self;
  *ok = true;
  int fd = n >= 1 ? args[0].i : -1;
  int opt = (n >= 2 && args[1].i == 0) ? SO_RCVBUF : SO_SNDBUF;
  int size = 0;
  socklen_t len = sizeof(size);
  if (::getsockopt(fd, SOL_SOCKET, opt, &size, &len) != 0) {
    ThrowLocalSocketError(state, "getsockopt", errno, ok);
    return Value{};
  }
  Value r{};
  r.i = size;
  return r;
}

Value VmLocalSocketPeerCredentials(VMState& state, VObject* self, const Value* args,
                                   size_t n, bool* ok) {
  (void)self;
  *ok = true;
  int fd = n >= 1 ? args[0].i : -1;
  struct ucred cred{};
  socklen_t len = sizeof(cred);
  if (fd < 0 || ::getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &len) != 0) {
    ThrowLocalSocketError(state, "peer credentials", fd < 0 ? EBADF : errno, ok);
    return Value{};
  }
  VClass* array_class = state.linker->FindClass("[I");
  VArray* arr =
      array_class != nullptr ? state.linker->AllocArray(array_class, 3) : nullptr;
  if (arr == nullptr) {
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "peer credentials array");
    *ok = false;
    return Value{};
  }
  arr->store_raw(0, static_cast<uint32_t>(cred.pid));
  arr->store_raw(1, static_cast<uint32_t>(cred.uid));
  arr->store_raw(2, static_cast<uint32_t>(cred.gid));
  Value r{};
  r.ref = arr;
  return r;
}

Value VmLocalSocketSocketName(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok) {
  (void)self;
  *ok = true;
  int fd = n >= 1 ? args[0].i : -1;
  bool peer = n >= 2 && args[1].i != 0;
  std::string name;
  if (fd < 0 || !QueryUnixSocketName(fd, peer, &name)) {
    Value r{};
    return r;
  }
  Value r{};
  r.ref = state.linker->AllocString(std::u16string(name.begin(), name.end()));
  return r;
}

Value VmLocalSocketWrapFileDescriptor(VMState& state, VObject* self, const Value* args,
                                      size_t n, bool* ok) {
  (void)self;
  *ok = true;
  int fd = n >= 1 ? args[0].i : -1;
  VClass* fd_class = state.linker->FindClass("Ljava/io/FileDescriptor;");
  VObject* descriptor = fd_class != nullptr ? state.linker->AllocObject(fd_class) : nullptr;
  if (descriptor == nullptr) {
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "FileDescriptor allocation failed");
    *ok = false;
    return Value{};
  }
  FDSetHostFd(descriptor, fd);
  Value r{};
  r.ref = descriptor;
  return r;
}

Value VmLocalSocketFdFromFileDescriptor(VMState& state, VObject* self, const Value* args,
                                        size_t n, bool* ok) {
  (void)self;
  (void)state;
  *ok = true;
  Value r{};
  r.i = (n >= 1 && args[0].ref != nullptr)
            ? FDHostFd(static_cast<VObject*>(args[0].ref))
            : -1;
  return r;
}

void CloseLocalSocketFdsForState(VMState* state) {
  if (state == nullptr) return;
  std::vector<int> fds;
  {
    std::lock_guard<std::mutex> lock(g_local_socket_fd_mu);
    for (auto it = g_local_socket_fd_owners.begin();
         it != g_local_socket_fd_owners.end();) {
      if (it->second == state) {
        fds.push_back(it->first);
        it = g_local_socket_fd_owners.erase(it);
      } else {
        ++it;
      }
    }
  }
  for (int fd : fds) {
    ::close(fd);
  }
}

}  // namespace nestvm::runtime
