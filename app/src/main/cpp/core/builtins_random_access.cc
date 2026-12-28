#include "core/builtins.h"
#include "core/builtins_api/builtins.h"
#include "core/builtins_api/io.h"
#include "core/builtins_api/unsafe.h"
#include "core/builtins_io_internal.h"
#include "core/interpreter.h"
#include "core/lib_object_factory.h"
#include "core/process_context.h"
#include "memory/heap.h"

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <string>
#include <vector>

namespace nestvm::runtime {
using namespace object_access;

// ---- java.io.RandomAccessFile native 面（sun-compat：path 键静态直通——
// vendored RandomAccessFile 无 fd 持有语义，逐调用
// open/pread/pwrite/close）---- 语义（java.io.RandomAccessFile
// 公开口径）：nativePrepare 按模式校验/建文件 （writable="rw*" 缺则建；"r"
// 须存在）；nativeReadAt EOF 返回 -1（vendored read()/readFully/EOFException
// 契约）；nativeSetLength = ftruncate。

Value RafNativePrepare(VMState &state, VObject *self, const Value *args,
                       size_t n, bool *ok) {
  (void)self;
  Value r{};
  if (n < 2 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "nativePrepare path");
    *ok = false;
    return r;
  }
  std::string path = Mutf8Arg(args[0]);
  bool writable = args[1].i != 0;
  // 虚拟 procfs 只读文件（如 /proc/<guest_pid>/stat）：与 FileInputStream 同口径
  // 走 GuestProcContent 投影，而不是宿主真实 /proc 路径。
  std::string virtual_content;
  if (!writable && ReadGuestVirtualFile(state, path, &virtual_content)) {
    r.i = 1;
    *ok = true;
    return r;
  }
  int flags = writable ? (O_RDWR | O_CREAT) : O_RDONLY;
  int fd = ::open(VmPathToHost(path).c_str(), flags, 0666);
  r.i = fd >= 0 ? 1 : 0;
  if (fd >= 0)
    ::close(fd);
  *ok = true;
  return r;
}

Value RafNativeSize(VMState &state, VObject *self, const Value *args, size_t n,
                    bool *ok) {
  (void)self;
  Value r{};
  if (n < 1 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "nativeSize path");
    *ok = false;
    return r;
  }
  std::string path = Mutf8Arg(args[0]);
  std::string virtual_content;
  if (ReadGuestVirtualFile(state, path, &virtual_content)) {
    r.l = static_cast<int64_t>(virtual_content.size());
    *ok = true;
    return r;
  }
  struct stat st;
  r.l = ::stat(VmPathToHost(path).c_str(), &st) == 0 ? static_cast<int64_t>(st.st_size) : 0;
  *ok = true;
  return r;
}

Value RafNativeReadAt(VMState &state, VObject *self, const Value *args,
                      size_t n, bool *ok) {
  (void)self;
  Value r{};
  if (n < 5 || args[0].ref == nullptr || args[2].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "nativeReadAt args");
    *ok = false;
    return r;
  }
  std::string path = Mutf8Arg(args[0]);
  int64_t pos = args[1].l;
  VArray *target = reinterpret_cast<VArray *>(args[2].ref);
  int32_t off = args[3].i;
  int32_t len = args[4].i;
  if (off < 0 || len < 0 || off > target->length ||
      len > target->length - off) {
    state.ThrowNew("Ljava/lang/IndexOutOfBoundsException;",
                   "nativeReadAt range");
    *ok = false;
    return r;
  }
  if (len == 0) {
    r.i = 0;
    *ok = true;
    return r;
  }
  {
    std::string virtual_content;
    if (ReadGuestVirtualFile(state, path, &virtual_content)) {
      if (pos < 0) pos = 0;
      const size_t start = static_cast<size_t>(pos);
      if (start >= virtual_content.size()) {
        r.i = -1;
        *ok = true;
        return r;
      }
      int32_t count = static_cast<int32_t>(virtual_content.size() - start);
      if (count > len) count = len;
      ArrSetBytes(target, off, count,
                  reinterpret_cast<const uint8_t *>(virtual_content.data() + start));
      r.i = count;
      *ok = true;
      return r;
    }
  }
  int fd = ::open(VmPathToHost(path).c_str(), O_RDONLY);
  if (fd < 0) {
    r.i = -1; // 读不到 = EOF 口径（vendored read() 契约）
    *ok = true;
    return r;
  }
  std::vector<uint8_t> buf(static_cast<size_t>(len));
  ssize_t got = ::pread(fd, buf.data(), static_cast<size_t>(len),
                        static_cast<off_t>(pos));
  ::close(fd);
  if (got <= 0) {
    r.i = -1;
    *ok = true;
    return r;
  }
  ArrSetBytes(target, off, static_cast<int32_t>(got), buf.data());
  r.i = static_cast<int32_t>(got);
  *ok = true;
  return r;
}

Value RafNativeWriteAt(VMState &state, VObject *self, const Value *args,
                       size_t n, bool *ok) {
  (void)self;
  Value r{};
  if (n < 5 || args[0].ref == nullptr || args[2].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "nativeWriteAt args");
    *ok = false;
    return r;
  }
  std::string path = Mutf8Arg(args[0]);
  int64_t pos = args[1].l;
  VArray *source = reinterpret_cast<VArray *>(args[2].ref);
  int32_t off = args[3].i;
  int32_t len = args[4].i;
  if (off < 0 || len < 0 || off > source->length ||
      len > source->length - off) {
    state.ThrowNew("Ljava/lang/IndexOutOfBoundsException;",
                   "nativeWriteAt range");
    *ok = false;
    return r;
  }
  std::vector<uint8_t> buf(static_cast<size_t>(len));
  if (len > 0) {
    std::memcpy(buf.data(), source->data() + static_cast<size_t>(off),
                static_cast<size_t>(len));
  }
  int fd = ::open(VmPathToHost(path).c_str(), O_WRONLY | O_CREAT, 0666);
  if (fd < 0) {
    state.ThrowNew("Ljava/io/IOException;",
                   "nativeWriteAt " + path + ": " + std::strerror(errno));
    *ok = false;
    return r;
  }
  ssize_t wrote = ::pwrite(fd, buf.data(), buf.size(), static_cast<off_t>(pos));
  ::close(fd);
  r.i = wrote < 0 ? 0 : static_cast<int32_t>(wrote);
  *ok = true;
  return r;
}

// RandomAccessFile.nativeGetFD：lib getFD 惰性建 fd。返回绑定宿主 fd 的
// FileDescriptor，供 FileOutputStream(FileDescriptor) 承接写入
// （FileDownloader 写盘链/分段下载）。
Value RafNativeGetFD(VMState &state, VObject *self, const Value *args, size_t n,
                     bool *ok) {
  (void)self;
  *ok = true;
  Value r{};
  if (n < 2 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "nativeGetFD path");
    *ok = false;
    return r;
  }
  std::string path = Mutf8Arg(args[0]);
  bool writable = args[1].i != 0;
  int hostfd =
      ::open(VmPathToHost(path).c_str(), writable ? (O_RDWR | O_CREAT) : O_RDONLY, 0666);
  if (hostfd < 0) {
    state.ThrowNew("Ljava/io/IOException;",
                   path + " (" + std::strerror(errno) + ")");
    *ok = false;
    return r;
  }
  VClass *fdc = state.linker != nullptr
                    ? state.linker->FindClass("Ljava/io/FileDescriptor;")
                    : nullptr;
  VObject *fdobj = fdc != nullptr ? state.linker->AllocObject(fdc) : nullptr;
  if (fdobj == nullptr) {
    ::close(hostfd);
    state.ThrowNew("Ljava/io/IOException;", "FileDescriptor alloc failed");
    *ok = false;
    return r;
  }
  FDSetHostFd(fdobj, hostfd);
  r.ref = fdobj;
  return r;
}

// RandomAccessFile.nativeSeekFd：lseek 共享 fd（AOSP RAF.seek 语义）。
// FOS(fd).write 走 ::write，写入偏移随本调用移动。
Value RafNativeSeekFd(VMState &state, VObject *self, const Value *args,
                      size_t n, bool *ok) {
  (void)self;
  *ok = true;
  if (n < 2 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "nativeSeekFd fd");
    *ok = false;
    return Value{};
  }
  VObject *fdobj = static_cast<VObject *>(args[0].ref);
  int32_t hostfd = FDHostFd(fdobj);
  if (hostfd < 0) {
    state.ThrowNew("Ljava/io/IOException;", "Stream Closed");
    *ok = false;
    return Value{};
  }
  if (::lseek(hostfd, static_cast<off_t>(args[1].l), SEEK_SET) < 0) {
    state.ThrowNew("Ljava/io/IOException;", std::strerror(errno));
    *ok = false;
  }
  return Value{};
}

Value RafNativeSetLength(VMState &state, VObject *self, const Value *args,
                         size_t n, bool *ok) {
  (void)self;
  Value r{};
  if (n < 2 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "nativeSetLength path");
    *ok = false;
    return r;
  }
  std::string path = Mutf8Arg(args[0]);
  int fd = ::open(VmPathToHost(path).c_str(), O_WRONLY | O_CREAT, 0666);
  if (fd < 0) {
    state.ThrowNew("Ljava/io/IOException;",
                   "nativeSetLength " + path + ": " + std::strerror(errno));
    *ok = false;
    return r;
  }
  ::ftruncate(fd, static_cast<off_t>(args[1].l));
  ::close(fd);
  *ok = true;
  return r;
}

// ---- java.nio.channels.FileChannel nativeMap（mmap 面：POSIX mmap 直通）----
// §31.7 Q2：类定义走 lib（java.nio.channels.FileChannel），VM 语义（文件映射）
// 以 native 面补进 lib 类（file 面先例）。语义（java.nio FileChannel.map
// 口径）： 按 path 打开文件，offset 页对齐 mmap（可写 = MAP_SHARED 写穿文件 /
// 只读 = MAP_PRIVATE），映射后关闭 fd（映射随进程存活）；返回 lib
// java.nio.DirectByteBuffer （address = 映射地址 + 页内偏移，cap = size；数据面
// = lib 地址形字节访问）。
Value FCNativeMap(VMState &state, VObject *self, const Value *args, size_t n,
                  bool *ok) {
  (void)self;
  Value r{};
  if (n < 4 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "nativeMap path");
    *ok = false;
    return r;
  }
  std::string path = Mutf8Arg(args[0]);
  bool writable = args[1].i != 0;
  int64_t pos = args[2].l;
  int64_t size = args[3].l;
  if (pos < 0 || size < 0 || size > 0x7fffffffLL) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "nativeMap range");
    *ok = false;
    return r;
  }
  long page = ::sysconf(_SC_PAGESIZE);
  if (page <= 0)
    page = 4096;
  int64_t map_off = pos & ~(static_cast<int64_t>(page) - 1);
  int64_t delta = pos - map_off;
  int64_t map_len = size + delta;
  if (map_len == 0)
    map_len = page; // 空映射占位（cap=0；数据区不可达）
  int fd = ::open(VmPathToHost(path).c_str(), writable ? O_RDWR : O_RDONLY);
  if (fd < 0) {
    state.ThrowNew("Ljava/io/IOException;",
                   "nativeMap open " + path + ": " + std::strerror(errno));
    *ok = false;
    return r;
  }
  // Java FileChannel.map 语义：映射区超出当前文件大小时，可写模式需先把文件
  // 扩展到 position+size（否则访问映射区会触发宿主 SIGBUS）；只读模式无法扩展，
  // 应抛 IOException 而非在访问时崩溃。
  struct stat st{};
  int64_t need_end = pos + size;
  if (::fstat(fd, &st) == 0 && st.st_size < need_end) {
    if (!writable) {
      ::close(fd);
      state.ThrowNew("Ljava/io/IOException;",
                     "Channel not open for writing - cannot extend file to required size");
      *ok = false;
      return r;
    }
    if (::ftruncate(fd, static_cast<off_t>(need_end)) != 0) {
      int err = errno;
      ::close(fd);
      state.ThrowNew("Ljava/io/IOException;",
                     "nativeMap ftruncate " + path + ": " + std::strerror(err));
      *ok = false;
      return r;
    }
  }
  void *mapped = ::mmap(nullptr, static_cast<size_t>(map_len),
                        PROT_READ | (writable ? PROT_WRITE : 0),
                        writable ? MAP_SHARED : MAP_PRIVATE, fd,
                        static_cast<off_t>(map_off));
  ::close(fd);
  if (mapped == MAP_FAILED) {
    state.ThrowNew("Ljava/io/IOException;",
                   "nativeMap mmap " + path + ": " + std::strerror(errno));
    *ok = false;
    return r;
  }
  nestvm::mem::RegisterHostAccessibleRange(
      reinterpret_cast<uintptr_t>(mapped), static_cast<size_t>(map_len), writable);
  int64_t user_addr =
      static_cast<int64_t>(reinterpret_cast<uintptr_t>(mapped)) + delta;

  // lib java.nio.DirectByteBuffer(long addr, int cap, Object ob) 例化（数据面
  // 在 lib：Buffer.address 绝对地址 + Unsafe 地址形字节缝）
  r.ref = NewDirectByteBufferObject(state, user_addr,
                                    static_cast<int32_t>(size), ok);
  return r;
}

// ByteBuffer.allocateDirect(int)：匿名 mmap + lib java.nio.DirectByteBuffer
// （数据面同一地址形 Unsafe 缝；释放面后置——进程/考卷生命周期内持有）。
Value ByteBufferAllocateDirect(VMState &state, VObject *self, const Value *args,
                               size_t n, bool *ok) {
  (void)self;
  int32_t cap = n > 0 ? args[0].i : 0;
  if (cap < 0) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "capacity < 0");
    *ok = false;
    return Value{};
  }
  size_t len = cap > 0 ? static_cast<size_t>(cap) : 1;
  void *mem = ::mmap(nullptr, len, PROT_READ | PROT_WRITE,
                     MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (mem == MAP_FAILED) {
    ThrowOOM(state, "allocateDirect");
    *ok = false;
    return Value{};
  }
  nestvm::mem::RegisterHostAccessibleRange(
      reinterpret_cast<uintptr_t>(mem), len, true);
  Value r{};
  r.ref = NewDirectByteBufferObject(
      state, static_cast<int64_t>(reinterpret_cast<uintptr_t>(mem)), cap, ok);
  return r;
}

// DirectByteBuffer 的 address 字段（名字/类型是 C++ 契约：沿类链找 "address"/"J"）。
int64_t DirectByteBufferAddress(VObject* buffer) {
  if (buffer == nullptr || buffer->klass == nullptr) return 0;
  for (VClass* klass = buffer->klass; klass != nullptr; klass = klass->super_class) {
    for (const VField& field : klass->instance_fields) {
      if (field.name == "address" && field.type_descriptor == "J") {
        return GetLField(buffer, field.offset);
      }
    }
  }
  return 0;
}

Value DirectByteBufferNativeGet(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok) {
  *ok = true;
  (void)state;
  Value result{};
  if (self == nullptr || n < 1) {
    *ok = false;
    return result;
  }
  const int64_t address = DirectByteBufferAddress(self);
  if (address == 0) {
    *ok = false;
    return result;
  }
  const auto* bytes = reinterpret_cast<const int8_t*>(static_cast<uintptr_t>(address));
  result.i = static_cast<int32_t>(bytes[static_cast<intptr_t>(args[0].i)]);
  return result;
}

Value DirectByteBufferNativeSet(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok) {
  *ok = true;
  (void)state;
  if (self == nullptr || n < 2) {
    *ok = false;
    return Value{};
  }
  const int64_t address = DirectByteBufferAddress(self);
  if (address == 0) {
    *ok = false;
    return Value{};
  }
  auto* bytes = reinterpret_cast<int8_t*>(static_cast<uintptr_t>(address));
  bytes[static_cast<intptr_t>(args[0].i)] = static_cast<int8_t>(args[1].i);
  return Value{};
}

Value VmBufferCopyFromAddress(VMState& state, VObject* self, const Value* args,
                              size_t n, bool* ok) {
  (void)self;
  *ok = true;
  if (n < 4) return Value{};
  int64_t address = args[0].l;
  VArray* dst = static_cast<VArray*>(args[1].ref);
  int32_t off = args[2].i;
  int32_t len = args[3].i;
  if (dst == nullptr || len < 0 || off < 0 || off > dst->length - len) {
    state.ThrowNew("Ljava/lang/IndexOutOfBoundsException;", "VmBuffer.copyFromAddress");
    *ok = false;
    return Value{};
  }
  if (len > 0 && address != 0) {
    std::memcpy(dst->data() + off,
                reinterpret_cast<const void*>(static_cast<uintptr_t>(address)),
                static_cast<size_t>(len));
  }
  return Value{};
}

Value VmBufferCopyToAddress(VMState& state, VObject* self, const Value* args,
                            size_t n, bool* ok) {
  (void)self;
  *ok = true;
  if (n < 4) return Value{};
  int64_t address = args[0].l;
  VArray* src = static_cast<VArray*>(args[1].ref);
  int32_t off = args[2].i;
  int32_t len = args[3].i;
  if (src == nullptr || len < 0 || off < 0 || off > src->length - len) {
    state.ThrowNew("Ljava/lang/IndexOutOfBoundsException;", "VmBuffer.copyToAddress");
    *ok = false;
    return Value{};
  }
  if (len > 0 && address != 0) {
    std::memcpy(reinterpret_cast<void*>(static_cast<uintptr_t>(address)),
                src->data() + off, static_cast<size_t>(len));
  }
  return Value{};
}

} // namespace nestvm::runtime