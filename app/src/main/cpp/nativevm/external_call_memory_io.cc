// External ABI dispatch: DispatchMemoryAndStdio.
#include "runtime_lib/diag_log.h"
#include "nativevm/external_call.h"
#include <fcntl.h>
#include <poll.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace nestvm::nativevm {

bool NativeRuntime::ExternalCallContext::DispatchMemoryAndStdio(bool *handled) {
  *handled = false;
  auto readable = [&](uint64_t address, size_t count) {
    if (count == 0) return true;
    return address_space_.ReadableBytesFrom(static_cast<uintptr_t>(address),
                                            count) >= count ||
           address_space_.IsReadable(address, count);
  };
  auto writable = [&](uint64_t address, size_t count) {
    if (count == 0) return true;
    return address_space_.WritableBytesFrom(static_cast<uintptr_t>(address)) >=
               count ||
           address_space_.IsWritable(address, count);
  };
  auto cancel_requested = [&]() {
    if (GuestExecutionCancellationRequested()) return true;
    GuestThread* thread =
        current_thread != nullptr
            ? current_thread
            : (threads_ != nullptr ? threads_->Current() : nullptr);
    return thread != nullptr && thread->should_cancel_at_point();
  };
  // 非普通文件（管道/套接字/FIFO）的阻塞读必须可被会话取消唤醒；
  // 普通文件 poll 始终就绪，直接跳过等待保持热路径开销。
  auto wait_fd_ready = [&](int fd, short events) -> int {
    struct stat st{};
    if (fd < 0 || (::fstat(fd, &st) == 0 && S_ISREG(st.st_mode))) return 1;
    for (;;) {
      if (cancel_requested()) return -1;
      pollfd pfd{};
      pfd.fd = fd;
      pfd.events = events;
      const int pr = ::poll(&pfd, 1, 20);
      if (pr > 0) return 1;
      if (pr < 0 && errno != EINTR) return -2;
    }
  };
  auto wait_stream_ready = [&](FILE* stream) -> int {
    if (stream == nullptr) return 1;
    return wait_fd_ready(::fileno(stream), POLLIN);
  };
  auto finish = [&](bool value) {
    *handled = true;
    return value;
  };
  auto funopen_call_read = [&](GuestFileState *file, uint64_t buffer,
                               uint64_t length) -> int64_t {
    if (file == nullptr || file->funopen_read == 0) return -1;
    A64CallResult result = cpu.CallNested(
        file->funopen_read,
        {file->funopen_cookie, buffer, length});
    if (!result.ok) {
      file->error = true;
      return -1;
    }
    const int32_t n =
        static_cast<int32_t>(static_cast<uint32_t>(result.value));
    if (n < 0) file->error = true;
    return n;
  };
  auto funopen_call_write = [&](GuestFileState *file, uint64_t buffer,
                                uint64_t length) -> int64_t {
    if (file == nullptr || file->funopen_write == 0) return -1;
    A64CallResult result = cpu.CallNested(
        file->funopen_write,
        {file->funopen_cookie, buffer, length});
    if (!result.ok) {
      file->error = true;
      return -1;
    }
    const int32_t n =
        static_cast<int32_t>(static_cast<uint32_t>(result.value));
    if (n < 0) file->error = true;
    return n;
  };
  auto funopen_call_seek = [&](GuestFileState *file, int64_t offset,
                                int whence) -> int64_t {
    if (file == nullptr || file->funopen_seek == 0) return -1;
    A64CallResult result = cpu.CallNested(
        file->funopen_seek,
        {file->funopen_cookie, static_cast<uint64_t>(offset),
         static_cast<uint64_t>(whence)});
    if (!result.ok) return -1;
    return static_cast<int64_t>(result.value);
  };
  if (name == "strlen")
    return finish(set_result(GuestCStringLength(cpu.ReadX(0))));
  if (name == "memset" || name == "__memset_chk") {
    const uint64_t destination = cpu.ReadX(0);
    const uint64_t count = cpu.ReadX(2);
    if (!writable(destination, count)) {
      if (error != nullptr)
        *error = "nativevm: memset memory fault";
      return finish(false);
    }
    address_space_.FillMemory(destination,
                              static_cast<uint8_t>(cpu.ReadX(1)), count);
    return finish(set_result(destination));
  }
  if (name == "memcpy" || name == "__memcpy_chk") {
    const uint64_t destination = cpu.ReadX(0);
    const uint64_t source = cpu.ReadX(1);
    const uint64_t count = cpu.ReadX(2);
    if (count == 0) {
      return finish(set_result(destination));
    }
    if (!readable(source, count) || !writable(destination, count)) {
      if (error != nullptr)
        *error = "nativevm: memcpy memory fault";
      return finish(false);
    }
#if defined(__ANDROID__)
    if (count >= 8 &&
        *reinterpret_cast<const uint64_t *>(source) == 0xbc600) {
      __android_log_print(ANDROID_LOG_INFO, "NestVmWatch",
                          "memcpy pc=0x%llx dst=0x%llx src=0x%llx count=%llu",
                          (unsigned long long)0, (unsigned long long)destination,
                          (unsigned long long)source, (unsigned long long)count);
    }
#endif
    address_space_.MoveMemory(destination, source, count);
    return finish(set_result(destination));
  }
  if (name == "__strncpy_chk2" || name == "__strncpy_chk" ||
      name == "__strcpy_chk") {
    const uint64_t destination = cpu.ReadX(0);
    const uint64_t source = cpu.ReadX(1);
    if (name == "__strcpy_chk") {
      std::string value;
      if (!ReadGuestCString(address_space_, source, 1u << 20, &value,
                            error)) {
        if (error != nullptr && error->empty())
          *error = "nativevm: __strcpy_chk input fault";
        return finish(false);
      }
      if (!writable(destination, value.size() + 1)) {
        if (error != nullptr)
          *error = "nativevm: __strcpy_chk output fault";
        return finish(false);
      }
      address_space_.Write(destination, value.c_str(), value.size() + 1);
      return finish(set_result(destination));
    }
    const uint64_t count = cpu.ReadX(2);
    if (count == 0) return finish(set_result(destination));
    if (count > (1u << 20) || !writable(destination, count)) {
      if (error != nullptr)
        *error = "nativevm: __strncpy_chk output fault";
      return finish(false);
    }
    std::vector<char> output(static_cast<size_t>(count), '\0');
    for (size_t index = 0; index < output.size(); ++index) {
      uint8_t byte = 0;
      if (!address_space_.ReadU8(source + index, &byte)) {
        if (error != nullptr)
          *error = "nativevm: __strncpy_chk input fault";
        return finish(false);
      }
      output[index] = static_cast<char>(byte);
      if (byte == 0) break;
    }
    address_space_.Write(destination, output.data(), output.size());
    return finish(set_result(destination));
  }
  if (name == "wmemcpy" || name == "wmemmove" || name == "wmemset") {
    const uint64_t destination = cpu.ReadX(0);
    const size_t count = static_cast<size_t>(cpu.ReadX(2));
    if (count > std::numeric_limits<size_t>::max() / sizeof(wchar_t)) {
      return finish(set_syscall_error(ENOMEM));
    }
    const size_t bytes = count * sizeof(wchar_t);
    if (!address_space_.IsWritable(destination, bytes)) {
      return finish(set_syscall_error(EFAULT));
    }
    if (name == "wmemset") {
      const uint32_t value = static_cast<uint32_t>(cpu.ReadX(1));
      const uint8_t *vp = reinterpret_cast<const uint8_t *>(&value);
      for (size_t i = 0; i < bytes; ++i) {
        if (!address_space_.Write(destination + i, vp + (i % sizeof(wchar_t)), 1)) {
          return finish(set_syscall_error(EFAULT));
        }
      }
    } else {
      const uint64_t source = cpu.ReadX(1);
      if (!address_space_.IsReadable(source, bytes)) {
        return finish(set_syscall_error(EFAULT));
      }
      if (!address_space_.MoveMemory(destination, source, bytes)) {
        return finish(set_syscall_error(EFAULT));
      }
    }
    return finish(set_result(destination));
  }
  if (name == "memmove" || name == "__memmove_chk") {
    const uint64_t destination = cpu.ReadX(0);
    const uint64_t source = cpu.ReadX(1);
    const uint64_t count = cpu.ReadX(2);
    if (count == 0) {
      return finish(set_result(destination));
    }
    if (!readable(source, count) || !writable(destination, count)) {
      if (error != nullptr) {
        const uint64_t return_address = cpu.ReadX(30);
        uint64_t return_offset = return_address;
        for (const auto &module : modules_) {
          if (return_address >= module->base() &&
              return_address < module->base() + module->mapped_size()) {
            return_offset = return_address - module->base();
            break;
          }
        }
        char detail[192];
        std::snprintf(
            detail, sizeof(detail),
            "nativevm: memmove memory fault dst=0x%llx src=0x%llx size=%llu "
            "lr=0x%llx off=0x%llx sp=0x%llx x19=0x%llx",
            static_cast<unsigned long long>(destination),
            static_cast<unsigned long long>(source),
            static_cast<unsigned long long>(count),
            static_cast<unsigned long long>(return_address),
            static_cast<unsigned long long>(return_offset),
            static_cast<unsigned long long>(cpu.context().sp),
            static_cast<unsigned long long>(cpu.ReadX(19)));
        *error = detail;
      }
      return finish(false);
    }
    address_space_.MoveMemory(destination, source, count);
    return finish(set_result(destination));
  }
  if (name == "memcmp" || name == "strcmp" || name == "strncmp") {
    const uint64_t left = cpu.ReadX(0);
    const uint64_t right = cpu.ReadX(1);
    int result = 0;
    if (name == "memcmp") {
      const uint64_t count = cpu.ReadX(2);
      // C 标准允许 n==0 时指针不指向有效对象；memcmp(a,b,0) 必须直接返回 0，
      // 不能做可读性检查。React Native 的 JNI_OnLoad 会以 count=0 调用。
      if (count == 0) return finish(set_result(0));
      if (!address_space_.IsReadable(left, count) ||
          !address_space_.IsReadable(right, count)) {
        if (error != nullptr) {
          char detail[192];
          std::snprintf(detail, sizeof(detail),
                        "nativevm: memcmp memory fault left=0x%llx right=0x%llx "
                        "size=%llu lr=0x%llx sp=0x%llx",
                        static_cast<unsigned long long>(left),
                        static_cast<unsigned long long>(right),
                        static_cast<unsigned long long>(count),
                        static_cast<unsigned long long>(cpu.ReadX(30)),
                        static_cast<unsigned long long>(cpu.context().sp));
          *error = detail;
        }
        return finish(false);
      }
      result = std::memcmp(reinterpret_cast<const void *>(left),
                           reinterpret_cast<const void *>(right), count);
    } else {
      const uint64_t limit = name == "strncmp" ? cpu.ReadX(2) : (1u << 20);
      uint64_t index = 0;
      while (index < limit) {
        const size_t span = static_cast<size_t>(std::min<uint64_t>(
            limit - index,
            std::min<uint64_t>(
                address_space_.ReadableBytesFrom(
                    static_cast<uintptr_t>(left + index), limit - index),
                address_space_.ReadableBytesFrom(
                    static_cast<uintptr_t>(right + index), limit - index))));
        if (span == 0) {
          if (error != nullptr)
            *error = "nativevm: strcmp memory fault";
          return finish(false);
        }
        const char* a = reinterpret_cast<const char*>(left + index);
        const char* b = reinterpret_cast<const char*>(right + index);
        const void* a_zero = std::memchr(a, 0, span);
        const size_t check = a_zero != nullptr
                                 ? static_cast<size_t>(
                                       static_cast<const char*>(a_zero) - a) + 1
                                 : span;
        const int diff = std::memcmp(a, b, check);
        if (diff != 0) {
          for (size_t i = 0; i < check; ++i) {
            if (a[i] != b[i]) {
              result = static_cast<int>(static_cast<unsigned char>(a[i])) -
                       static_cast<int>(static_cast<unsigned char>(b[i]));
              break;
            }
          }
          break;
        }
        if (a_zero != nullptr) break;
        index += span;
      }
    }
    return finish(
        set_result(static_cast<uint64_t>(static_cast<int64_t>(result))));
  }
  if (name == "memchr") {
    const uint64_t address = cpu.ReadX(0);
    const uint8_t needle = static_cast<uint8_t>(cpu.ReadX(1));
    const uint64_t count = cpu.ReadX(2);
    uint64_t offset = 0;
    while (offset < count) {
      const size_t span = address_space_.ReadableBytesFrom(
          static_cast<uintptr_t>(address + offset),
          static_cast<size_t>(count - offset));
      if (span == 0) break;
      const void* hit = std::memchr(reinterpret_cast<const void*>(address + offset),
                                    needle, span);
      if (hit != nullptr) {
        return finish(set_result(
            address + offset +
            static_cast<uint64_t>(static_cast<const char*>(hit) -
                                  reinterpret_cast<const char*>(address + offset))));
      }
      offset += span;
    }
    return finish(set_result(0));
  }
  if (name == "qsort" || name == "bsearch") {
    const bool is_qsort = name == "qsort";
    const uint64_t key_or_base = cpu.ReadX(0);
    const uint64_t base = is_qsort ? key_or_base : cpu.ReadX(1);
    const uint64_t count = cpu.ReadX(is_qsort ? 1 : 2);
    const uint64_t size = cpu.ReadX(is_qsort ? 2 : 3);
    const uint64_t comparator = cpu.ReadX(is_qsort ? 3 : 4);
    if (comparator == 0) {
      if (error != nullptr)
        *error = "nativevm: " + name + " comparator is null";
      return finish(false);
    }
    if (count == 0 || size == 0) return finish(set_result(0));
    if (count > std::numeric_limits<uint64_t>::max() / size) {
      if (error != nullptr) *error = "nativevm: " + name + " size overflow";
      return finish(false);
    }
    const uint64_t total = count * size;
    if (!address_space_.IsReadable(base, total) ||
        (is_qsort && !address_space_.IsWritable(base, total))) {
      if (error != nullptr) *error = "nativevm: " + name + " memory fault";
      return finish(false);
    }

    auto compare_guest = [&](uint64_t left, uint64_t right,
                             int32_t* order) -> bool {
      A64CallResult result = cpu.CallNested(comparator, {left, right});
      if (!result.ok) {
        if (error != nullptr) {
          *error = "nativevm: " + name + " guest comparator failed";
          if (!result.error.empty()) *error += ": " + result.error;
        }
        return false;
      }
      *order = static_cast<int32_t>(static_cast<uint32_t>(result.value));
      return true;
    };

    if (!is_qsort) {
      uint64_t low = 0;
      uint64_t high = count;
      while (low < high) {
        const uint64_t middle = low + (high - low) / 2;
        const uint64_t element = base + middle * size;
        int32_t order = 0;
        if (!compare_guest(key_or_base, element, &order))
          return finish(false);
        if (order < 0) {
          high = middle;
        } else if (order > 0) {
          low = middle + 1;
        } else {
          return finish(set_result(element));
        }
      }
      return finish(set_result(0));
    }

    auto swap_elements = [&](uint64_t left_index, uint64_t right_index) -> bool {
      if (left_index == right_index) return true;
      const uint64_t left = base + left_index * size;
      const uint64_t right = base + right_index * size;
      for (uint64_t offset = 0; offset < size;) {
        uint8_t left_bytes[4096] = {};
        uint8_t right_bytes[4096] = {};
        const uint64_t chunk =
            std::min<uint64_t>(size - offset, sizeof(left_bytes));
        if (!address_space_.Read(left + offset, left_bytes, chunk) ||
            !address_space_.Read(right + offset, right_bytes, chunk) ||
            !address_space_.Write(left + offset, right_bytes, chunk) ||
            !address_space_.Write(right + offset, left_bytes, chunk)) {
          if (error != nullptr) *error = "nativevm: qsort memory fault";
          return false;
        }
        offset += chunk;
      }
      return true;
    };

    auto sift_down = [&](uint64_t root, uint64_t end) -> bool {
      for (;;) {
        const uint64_t child = root * 2 + 1;
        if (child >= end) return true;
        uint64_t larger = child;
        if (child + 1 < end) {
          int32_t order = 0;
          if (!compare_guest(base + child * size, base + (child + 1) * size,
                             &order)) {
            return false;
          }
          if (order < 0) larger = child + 1;
        }
        int32_t order = 0;
        if (!compare_guest(base + root * size, base + larger * size, &order))
          return false;
        if (order >= 0) return true;
        if (!swap_elements(root, larger)) return false;
        root = larger;
      }
    };

    for (uint64_t start = count / 2; start > 0; --start) {
      if (!sift_down(start - 1, count)) return finish(false);
    }
    for (uint64_t end = count; end > 1; --end) {
      if (!swap_elements(0, end - 1)) return finish(false);
      if (!sift_down(0, end - 1)) return finish(false);
    }
    return finish(set_result(0));
  }
  const bool debug_heap = owner.guest_heap_->DebugTrackingEnabled();
  auto capture_debug_chain = [&](uint64_t chain[3]) {
    chain[0] = chain[1] = chain[2] = 0;
    if (!debug_heap) return;
    uint64_t fp = cpu.ReadX(29);
    for (int i = 0; i < 3 && fp != 0; ++i) {
      uint64_t frame[2] = {};
      if (!cpu.ReadGuestMemory(fp, frame, sizeof(frame))) break;
      chain[i] = frame[1];
      if (frame[0] <= fp) break;
      fp = frame[0];
    }
  };
  const uint32_t debug_tid =
      debug_heap ? static_cast<uint32_t>(::gettid()) : 0;
  if (debug_heap) GuestHeapAllocator::SetTraceGuest(cpu.ReadX(30), debug_tid);
  if (name == "malloc") {
    const uint64_t size = cpu.ReadX(0);
    const uint64_t address =
        owner.guest_heap_->Allocate(static_cast<size_t>(size), 16, error);
    uint64_t chain[3];
    capture_debug_chain(chain);
    if (debug_heap) {
      owner.guest_heap_->SetDebugOrigin(address, cpu.ReadX(30), chain);
      owner.guest_heap_->RecordDebugEvent(address, 'M', cpu.ReadX(30), chain,
                                          debug_tid);
    }
    return finish(set_result(address));
  }
  if (name == "malloc_usable_size") {
    return finish(set_result(static_cast<uint64_t>(
        owner.guest_heap_->UsableSize(cpu.ReadX(0)))));
  }
  if (name == "calloc") {
    const uint64_t count = cpu.ReadX(0);
    const uint64_t size = cpu.ReadX(1);
    if (count != 0 && size > std::numeric_limits<uint64_t>::max() / count) {
      if (error != nullptr)
        *error = "nativevm: calloc overflow";
      return finish(false);
    }
    const uint64_t result = owner.guest_heap_->Calloc(
        static_cast<size_t>(count), static_cast<size_t>(size), error);
    uint64_t chain[3];
    capture_debug_chain(chain);
    if (debug_heap) {
      owner.guest_heap_->SetDebugOrigin(result, cpu.ReadX(30), chain);
      owner.guest_heap_->RecordDebugEvent(result, 'C', cpu.ReadX(30), chain,
                                          debug_tid);
    }
    return finish(set_result(result));
  }
  if (name == "realloc") {
    const uint64_t old_address = cpu.ReadX(0);
    const uint64_t new_size = cpu.ReadX(1);
    const uint64_t result = owner.guest_heap_->Realloc(
        old_address, static_cast<size_t>(new_size), error);
    if (result != 0) {
      if (debug_heap) {
        uint64_t chain[3];
        capture_debug_chain(chain);
        if (result == old_address) {
          owner.guest_heap_->SetDebugOrigin(result, cpu.ReadX(30), chain);
        } else {
          if (old_address != 0) {
            owner.guest_heap_->RecordDebugEvent(old_address, 'R', cpu.ReadX(30),
                                                 chain, debug_tid);
            owner.guest_heap_->SetDebugOrigin(old_address, 0);
          }
          owner.guest_heap_->SetDebugOrigin(result, cpu.ReadX(30), chain);
        }
        owner.guest_heap_->RecordDebugEvent(result, 'M', cpu.ReadX(30), chain,
                                            debug_tid);
      }
    }
    return finish(set_result(result));
  }
  if (name == "free") {
    const uint64_t address = cpu.ReadX(0);
    if (debug_heap) {
      if (address != 0) {
        uint64_t chain[3];
        capture_debug_chain(chain);
        owner.guest_heap_->RecordDebugEvent(address, 'F', cpu.ReadX(30), chain,
                                            debug_tid);
      }
      owner.guest_heap_->SetDebugOrigin(address, 0);
    }
    owner.guest_heap_->Free(address);
    return finish(set_result(0));
  }
  if (name == "posix_memalign") {
    const uint64_t out = cpu.ReadX(0);
    const uint64_t alignment = cpu.ReadX(1);
    if (alignment == 0 || (alignment & (alignment - 1)) != 0 ||
        alignment % sizeof(void *) != 0) {
      return finish(set_result(static_cast<uint64_t>(EINVAL)));
    }
    const uint64_t address = owner.guest_heap_->Allocate(
        static_cast<size_t>(cpu.ReadX(2)), static_cast<size_t>(alignment),
        error);
    if (address == 0) {
      return finish(set_result(static_cast<uint64_t>(ENOMEM)));
    }
    if (out == 0 || !address_space_.WriteU64(out, address)) {
      owner.guest_heap_->Free(address);
      return finish(set_result(static_cast<uint64_t>(EFAULT)));
    }
    return finish(set_result(0));
  }
  if (name == "memalign") {
    return finish(set_result(owner.guest_heap_->Allocate(
        static_cast<size_t>(cpu.ReadX(1)), static_cast<size_t>(cpu.ReadX(0)),
        error)));
  }
  if (name == "aligned_alloc") {
    const uint64_t alignment = cpu.ReadX(0);
    const uint64_t size = cpu.ReadX(1);
    if (alignment == 0 || (alignment & (alignment - 1)) != 0) {
      errno = EINVAL;
      set_syscall_error(EINVAL);
      return finish(set_result(0));
    }
    return finish(set_result(owner.guest_heap_->Allocate(
        static_cast<size_t>(size),
        static_cast<size_t>(alignment < 16 ? 16 : alignment), error)));
  }
  if (name == "funopen") {
    const uint64_t cookie = cpu.ReadX(0);
    const uint64_t read_fn = cpu.ReadX(1);
    const uint64_t write_fn = cpu.ReadX(2);
    const uint64_t seek_fn = cpu.ReadX(3);
    const uint64_t close_fn = cpu.ReadX(4);
    if ((read_fn == 0 && write_fn == 0) ||
        (read_fn != 0 && write_fn != 0)) {
      errno = EINVAL;
      set_syscall_error(EINVAL);
      return finish(set_result(0));
    }
    auto file = std::make_unique<GuestFileState>();
    file->funopen_file = true;
    file->owned = true;
    file->funopen_cookie = cookie;
    file->funopen_read = read_fn;
    file->funopen_write = write_fn;
    file->funopen_seek = seek_fn;
    file->funopen_close = close_fn;
    std::lock_guard<std::mutex> lock(file_mutex_);
    const uint64_t handle = next_file_handle_++;
    guest_files_[handle] = std::move(file);
    return finish(set_result(handle));
  }
  if (name == "fopen") {
    const std::string path = read_string(cpu.ReadX(0));
    const std::string mode = read_string(cpu.ReadX(1));
    int flags = O_RDONLY;
    const bool plus = mode.find('+') != std::string::npos;
    if (mode.rfind("r", 0) == 0) {
      flags = plus ? O_RDWR : O_RDONLY;
    } else if (mode.rfind("w", 0) == 0) {
      flags = (plus ? O_RDWR : O_WRONLY) | O_CREAT | O_TRUNC;
    } else if (mode.rfind("a", 0) == 0) {
      flags = (plus ? O_RDWR : O_WRONLY) | O_CREAT | O_APPEND;
    } else {
      errno = EINVAL;
      set_syscall_error(EINVAL);
      return finish(set_result(0));
    }
    uint64_t virtual_handle = 0;
    if (!plus && mode.rfind("r", 0) == 0 &&
        owner.OpenVirtualFile(path, flags, &virtual_handle)) {
      return finish(set_result(virtual_handle));
    }
    std::string host_path;
    const bool write_access = (flags & O_ACCMODE) != O_RDONLY ||
                              (flags & (O_CREAT | O_TRUNC | O_APPEND)) != 0;
    const int path_error =
        ResolveHostPath(kGuestAtFdcwd, path, true, write_access, &host_path);
    if (path_error != 0) {
      errno = path_error;
      set_syscall_error(path_error);
      return finish(set_result(0));
    }
    bool creating_new_file = false;
    if ((flags & O_CREAT) != 0) {
      struct stat existing {};
      if (::stat(host_path.c_str(), &existing) != 0 && errno == ENOENT) {
        creating_new_file = true;
      }
    }
    errno = 0;
    const int fd = ::open(host_path.c_str(), flags | O_CLOEXEC, 0666);
    if (fd >= 0) {
      if (creating_new_file) {
        const mode_t guest_mode =
            static_cast<mode_t>(syscalls_->GuestCreationMode(0666));
        if (::fchmod(fd, guest_mode) != 0) {
          const int status = errno;
          ::close(fd);
          set_syscall_error(status);
          return finish(set_result(0));
        }
      }
      auto file = std::make_unique<GuestFileState>();
      file->fd = fd;
      std::lock_guard<std::mutex> lock(file_mutex_);
      const uint64_t handle = next_file_handle_++;
      guest_files_[handle] = std::move(file);
      return finish(set_result(handle));
    } else {
      const int saved_errno = errno == 0 ? EIO : errno;
#if defined(__ANDROID__)
      if (nestvm::runtime::VerboseDiagnosticsEnabled())
      __android_log_print(ANDROID_LOG_ERROR, "NestVmNative",
                          "fopen failed path=%s mode=%s errno=%d", path.c_str(),
                          mode.c_str(), saved_errno);
#endif
      set_syscall_error(saved_errno);
      return finish(set_result(0));
    }
  }
  if (name == "tmpfile") {
    errno = 0;
    FILE *stream = ::tmpfile();
    if (stream == nullptr) {
      return finish(set_syscall_error(errno == 0 ? EIO : errno));
    }
    auto file = std::make_unique<GuestFileState>();
    file->fd = ::fileno(stream);
    file->stream = stream;
    file->owned = true;
    std::lock_guard<std::mutex> lock(file_mutex_);
    const uint64_t handle = next_file_handle_++;
    guest_files_[handle] = std::move(file);
    return finish(set_result(handle));
  }
  if (name == "fdopen") {
    const uint64_t guest_fd = cpu.ReadX(0);
    const std::string mode = read_string(cpu.ReadX(1));
    const GuestSyscallResult duplicate = syscalls_->DuplicateHostFd(guest_fd);
    if (duplicate.error != 0) {
      set_syscall_error(duplicate.error);
      return finish(set_result(0));
    }
    // 取一个共享同一 open file description 的独立宿主 fd 交给 FILE*，
    // 避免宿主 fdsan 把 guest 的 fd 操作误认为宿主自身 FILE* 的所有权冲突。
    const int stream_fd = static_cast<int>(duplicate.value);
    errno = 0;
    FILE *stream = ::fdopen(stream_fd, mode.c_str());
    if (stream != nullptr) {
      // 关闭宿主 stdio 预读缓冲，保证轮询 fd 就绪后再取字符不会阻塞在
      // 已缓冲数据的假象上，也让会话取消可以中断阻塞读。
      ::setvbuf(stream, nullptr, _IONBF, 0);
    }
    if (stream == nullptr) {
      const int saved_errno = errno == 0 ? EIO : errno;
      ::close(stream_fd);
      set_syscall_error(saved_errno);
      return finish(set_result(0));
    }
    auto file = std::make_unique<GuestFileState>();
    file->fd = stream_fd;
    file->stream = stream;
    file->owned = true;
    std::lock_guard<std::mutex> lock(file_mutex_);
    const uint64_t handle = next_file_handle_++;
    guest_files_[handle] = std::move(file);
    return finish(set_result(handle));
  }
  if (name == "fgets" || name == "__fgets_chk") {
    const uint64_t buffer = cpu.ReadX(0);
    const int count = static_cast<int>(cpu.ReadX(1));
    // bionic __fgets_chk(dst, size, dst_len, fp)：第 3 参仅为编译期目标大小。
    GuestFileState *file =
        guest_file(name == "__fgets_chk" ? cpu.ReadX(3) : cpu.ReadX(2));
    if (file == nullptr)
      return finish(set_result(0));
    if (!address_space_.IsWritable(buffer, count)) {
      if (error != nullptr)
        *error = "nativevm: fgets memory fault";
      return finish(false);
    }
    if (count <= 0)
      return finish(set_result(0));
    size_t written = 0;
    while (written + 1 < static_cast<size_t>(count)) {
      char byte = 0;
      if (file->funopen_file) {
        uint64_t scratch = AllocateGuest(1, 1, error);
        if (scratch == 0) break;
        const int64_t got = funopen_call_read(file, scratch, 1);
        uint8_t value = 0;
        if (got == 1) address_space_.ReadU8(scratch, &value);
        owner.guest_heap_->Free(scratch);
        if (got <= 0) {
          if (got == 0) file->eof = true;
          break;
        }
        byte = static_cast<char>(value);
      } else if (file->virtual_file) {
        if (file->offset >= file->bytes.size()) {
          file->eof = true;
          break;
        }
        byte = file->bytes[file->offset++];
      } else if (file->stream != nullptr) {
        const int ready = wait_stream_ready(file->stream);
        if (ready < 0) {
          file->error = true;
          errno = EINTR;
          if (ready == -1) cpu.RequestCancellation();
          break;
        }
        const int value = std::fgetc(file->stream);
        if (value == EOF) {
          if (std::ferror(file->stream) != 0)
            file->error = true;
          break;
        }
        byte = static_cast<char>(value);
      } else {
        const int ready = wait_fd_ready(file->fd, POLLIN);
        if (ready < 0) {
          file->error = true;
          errno = EINTR;
          if (ready == -1) cpu.RequestCancellation();
          break;
        }
        const ssize_t read = ::read(file->fd, &byte, 1);
        if (read < 0) {
          file->error = true;
          break;
        }
        if (read == 0) {
          file->eof = true;
          break;
        }
      }
      if (!address_space_.WriteU8(buffer + written,
                                  static_cast<uint8_t>(byte))) {
        if (error != nullptr)
          *error = "nativevm: fgets output fault";
        return finish(false);
      }
      ++written;
      if (byte == '\n')
        break;
    }
    if (written == 0) {
      return finish(set_result(0));
    }
    {
      static std::atomic<int> fg_log_count{0};
      char probe[16] = {};
      for (int i = 0; i < 8 && i < (int)written; ++i) {
        uint8_t ch = 0;
        address_space_.ReadU8(buffer + i, &ch);
        probe[i] = (char)ch;
      }
      bool interesting = (std::memcmp(probe, "Name: a", 7) == 0) ||
                         (std::memcmp(probe, " ding", 5) == 0) ||
                         (std::memcmp(probe, "Name: ", 6) == 0);
      if (interesting && fg_log_count.fetch_add(1) < 30) {
        std::string line;
        for (size_t i = 0; i < written && i < 200; ++i) {
          uint8_t ch = 0; address_space_.ReadU8(buffer + i, &ch);
          line.push_back((char)ch);
        }
        NESTVM_VERBOSE_LOGI("NestVmLine",
                            "fgets count=%d written=%zu line=[%s]",
                            count, written, line.c_str());
      }
    }
    if (!address_space_.WriteU8(buffer + written, 0)) {
      if (error != nullptr)
        *error = "nativevm: fgets terminator fault";
      return finish(false);
    }
    return finish(set_result(buffer));
  }
  if (name == "fclose") {
    const uint64_t handle = cpu.ReadX(0);
    GuestFileState *file = guest_file(handle);
    if (file == nullptr)
      return finish(set_result(static_cast<uint64_t>(-1LL)));
    int status = 0;
    if (file->funopen_file) {
      if (file->funopen_close != 0) {
        A64CallResult result =
            cpu.CallNested(file->funopen_close, {file->funopen_cookie});
        if (result.ok) {
          status = static_cast<int32_t>(static_cast<uint32_t>(result.value));
        } else {
          status = -1;
        }
      }
    } else if (!file->virtual_file && file->owned) {
      if (file->close_with_pclose && file->stream != nullptr) {
        status = ::pclose(file->stream);
      } else if (file->stream != nullptr) {
        status = ::fclose(file->stream);
      } else {
        status = ::close(file->fd);
      }
    }
    std::lock_guard<std::mutex> lock(file_mutex_);
    guest_files_.erase(handle);
    return finish(set_result(static_cast<uint64_t>(status)));
  }
  if (name == "feof") {
    GuestFileState *file = guest_file(cpu.ReadX(0));
    if (file == nullptr)
      return finish(set_result(0));
    if (file->stream != nullptr) {
      return finish(set_result(std::feof(file->stream) != 0 ? 1 : 0));
    }
    return finish(set_result(file->eof ? 1 : 0));
  }
  if (name == "srand48" || name == "lrand48") {
    static thread_local uint64_t state = 0x1234abcd330eULL;
    if (name == "srand48") {
      state = (static_cast<uint64_t>(cpu.ReadX(0)) << 16) | 0x330eULL;
      return finish(set_result(0));
    }
    state = (state * 0x5deece66dULL + 0xbULL) & ((1ULL << 48) - 1);
    return finish(set_result((state >> 17) & 0x7fffffffULL));
  }
  if (name == "__google_potentially_blocking_region_begin") {
    return finish(set_result(0));
  }
  if (name == "__google_potentially_blocking_region_end") {
    return finish(set_result(0));
  }
  if (name == "ferror") {
    GuestFileState *file = guest_file(cpu.ReadX(0));
    if (file == nullptr)
      return finish(set_result(static_cast<uint64_t>(-1LL)));
    return finish(set_result(file->error || (file->stream != nullptr &&
                                             std::ferror(file->stream) != 0)
                                 ? 1
                                 : 0));
  }
  if (name == "clearerr") {
    GuestFileState *file = guest_file(cpu.ReadX(0));
    if (file != nullptr) {
      file->error = false;
      file->eof = false;
      if (file->stream != nullptr) std::clearerr(file->stream);
    }
    return finish(set_result(0));
  }
  if (name == "fseek" || name == "rewind") {
    GuestFileState *file = guest_file(cpu.ReadX(0));
    if (file == nullptr)
      return finish(set_result(static_cast<uint64_t>(-1LL)));
    const int64_t offset =
        name == "rewind" ? 0 : static_cast<int64_t>(cpu.ReadX(1));
    const int origin =
        name == "rewind" ? SEEK_SET : static_cast<int>(cpu.ReadX(2));
    int status = -1;
    if (file->funopen_file) {
      const int64_t position = funopen_call_seek(file, offset, origin);
      status = position < 0 ? -1 : 0;
    } else if (file->virtual_file) {
      int64_t position = 0;
      if (origin == SEEK_SET) {
        position = offset;
      } else if (origin == SEEK_CUR) {
        position = static_cast<int64_t>(file->offset) + offset;
      } else if (origin == SEEK_END) {
        position = static_cast<int64_t>(file->bytes.size()) + offset;
      }
      if (position >= 0 &&
          static_cast<uint64_t>(position) <= file->bytes.size()) {
        file->offset = static_cast<size_t>(position);
        status = 0;
      }
    } else if (file->stream != nullptr) {
      status = name == "rewind" ? (::rewind(file->stream), 0)
                                : std::fseek(file->stream,
                                             static_cast<long>(offset), origin);
    } else if (file->fd >= 0) {
      status =
          ::lseek(file->fd, static_cast<off_t>(offset), origin) < 0 ? -1 : 0;
    }
    if (status == 0) {
      file->error = false;
      file->eof = false;
    }
    return finish(
        set_result(name == "rewind"
                       ? 0
                       : static_cast<uint64_t>(static_cast<int64_t>(status))));
  }
  if (name == "ftell") {
    GuestFileState *file = guest_file(cpu.ReadX(0));
    if (file == nullptr)
      return finish(set_result(static_cast<uint64_t>(-1LL)));
    if (file->funopen_file) {
      const int64_t position = funopen_call_seek(file, 0, SEEK_CUR);
      return finish(set_result(static_cast<uint64_t>(position)));
    }
    if (file->virtual_file)
      return finish(set_result(file->offset));
    if (file->stream != nullptr) {
      return finish(set_result(static_cast<uint64_t>(
          static_cast<int64_t>(std::ftell(file->stream)))));
    }
    const off_t position =
        file->fd >= 0 ? ::lseek(file->fd, 0, SEEK_CUR) : static_cast<off_t>(-1);
    return finish(set_result(static_cast<uint64_t>(position)));
  }
  if (name == "fscanf" || name == "__isoc99_fscanf" || name == "vfscanf" ||
      name == "__isoc99_vfscanf") {
    const bool from_va_list = name == "vfscanf" || name == "__isoc99_vfscanf";
    GuestFileState *file = guest_file(cpu.ReadX(0));
    if (file == nullptr)
      return finish(set_result(static_cast<uint64_t>(-1LL)));
    std::string format;
    std::string scan_error;
    if (!ReadGuestCString(address_space_, cpu.ReadX(1), 1u << 20, &format,
                          &scan_error)) {
      if (error != nullptr) *error = scan_error;
      return finish(set_result(static_cast<uint64_t>(-1LL)));
    }
    std::string input;
    bool seekable = false;
    int64_t start_position = 0;
    auto read_more = [&](const char* data, size_t size) {
      input.append(data, size);
    };
    if (file->virtual_file) {
      seekable = true;
      start_position = static_cast<int64_t>(file->offset);
      if (file->offset < file->bytes.size()) {
        input.assign(file->bytes, file->offset, std::string::npos);
      }
    } else if (file->stream != nullptr) {
      const long position = std::ftell(file->stream);
      seekable = position >= 0;
      start_position = position;
      char buffer[4096];
      while (input.size() < (1u << 20)) {
        const size_t got = std::fread(buffer, 1, sizeof(buffer), file->stream);
        if (got == 0) {
          if (std::ferror(file->stream) != 0) file->error = true;
          break;
        }
        read_more(buffer, got);
        if (got < sizeof(buffer)) break;
      }
    } else if (file->fd >= 0) {
      const off_t position = ::lseek(file->fd, 0, SEEK_CUR);
      seekable = position >= 0;
      start_position = static_cast<int64_t>(position);
      char buffer[4096];
      while (input.size() < (1u << 20)) {
        const ssize_t got = ::read(file->fd, buffer, sizeof(buffer));
        if (got <= 0) {
          if (got < 0) file->error = true;
          break;
        }
        read_more(buffer, static_cast<size_t>(got));
        if (static_cast<size_t>(got) < sizeof(buffer)) break;
      }
    } else {
      return finish(set_result(static_cast<uint64_t>(-1LL)));
    }
    GuestVarargReader arguments =
        from_va_list ? GuestVarargReader::FromVaList(cpu, address_space_,
                                                     cpu.ReadX(2))
                     : GuestVarargReader::FromRegisters(cpu, address_space_, 2);
    GuestScanOutput scanned = ScanGuestString(arguments, input, format);
    if (!scanned.ok) {
      if (error != nullptr && !scanned.error.empty()) *error = scanned.error;
      return finish(set_result(static_cast<uint64_t>(-1LL)));
    }
    if (seekable) {
      const int64_t next_position =
          start_position + static_cast<int64_t>(scanned.consumed);
      if (file->virtual_file) {
        file->offset = static_cast<size_t>(
            std::max<int64_t>(0, std::min<int64_t>(
                                     next_position,
                                     static_cast<int64_t>(file->bytes.size()))));
      } else if (file->stream != nullptr) {
        std::fseek(file->stream, static_cast<long>(next_position), SEEK_SET);
        std::clearerr(file->stream);
      } else if (file->fd >= 0) {
        ::lseek(file->fd, static_cast<off_t>(next_position), SEEK_SET);
      }
    }
    return finish(set_result(static_cast<uint64_t>(scanned.result)));
  }
  if (name == "strtol") {
    const std::string text = read_string(cpu.ReadX(0));
    return finish(set_result(static_cast<uint64_t>(
        std::strtol(text.c_str(), nullptr, static_cast<int>(cpu.ReadX(2))))));
  }
  if (name == "strdup") {
    const std::string text = read_string(cpu.ReadX(0));
    return finish(set_result(AllocateGuestString(text, error)));
  }
  if (name == "strndup") {
    const uint64_t count = cpu.ReadX(1);
    if (count > (1u << 20)) {
      if (error != nullptr) *error = "nativevm: strndup length too large";
      return finish(false);
    }
    std::string text;
    for (uint64_t index = 0; index < count; ++index) {
      uint8_t byte = 0;
      if (!address_space_.ReadU8(cpu.ReadX(0) + index, &byte)) {
        if (error != nullptr) *error = "nativevm: strndup input fault";
        return finish(false);
      }
      if (byte == 0) break;
      text.push_back(static_cast<char>(byte));
    }
    return finish(set_result(AllocateGuestString(text, error)));
  }
  if (name == "strerror") {
    return finish(set_result(AllocateGuestString(
        std::strerror(static_cast<int>(cpu.ReadX(0))), error)));
  }
  if (name == "strerror_r") {
    // bionic 的 strerror_r 是 POSIX 语义：返回 0 表示成功，非 0 是 errno。
    // 不能返回 buffer 指针（GNU 语义）；libc++ 会因返回值既非 0 也非 -1
    // 直接 abort()。
    const int errnum = static_cast<int>(cpu.ReadX(0));
    const uint64_t buffer = cpu.ReadX(1);
    const size_t capacity = static_cast<size_t>(cpu.ReadX(2));
    if (buffer == 0 || capacity == 0) {
      return finish(set_result(EINVAL));
    }
    const char* message = std::strerror(errnum);
    std::string text = message != nullptr ? message : "Unknown error";
    if (text.size() + 1 > capacity) text.resize(capacity - 1);
    std::vector<uint8_t> storage(text.size() + 1, 0);
    std::memcpy(storage.data(), text.data(), text.size());
    if (!address_space_.IsWritable(buffer, storage.size()) ||
        !address_space_.Write(buffer, storage.data(), storage.size())) {
      return finish(false);
    }
    return finish(set_result(0));
  }
  if (name == "__gnu_strerror_r") {
    // GNU 变体：返回指向错误描述字符串的指针（与 POSIX strerror_r 返回 int 不同）。
    const int errnum = static_cast<int>(cpu.ReadX(0));
    const uint64_t buffer = cpu.ReadX(1);
    const size_t capacity = static_cast<size_t>(cpu.ReadX(2));
    if (buffer == 0 || capacity == 0) return finish(set_result(0));
    const char* message = std::strerror(errnum);
    std::string text = message != nullptr ? message : "Unknown error";
    if (text.size() + 1 > capacity) text.resize(capacity - 1);
    std::vector<uint8_t> storage(text.size() + 1, 0);
    std::memcpy(storage.data(), text.data(), text.size());
    if (!address_space_.IsWritable(buffer, storage.size()) ||
        !address_space_.Write(buffer, storage.data(), storage.size())) {
      return finish(false);
    }
    return finish(set_result(buffer));
  }
  if (name == "freopen") {
    // Guest FILE 由 nativevm 包装，暂不支持重绑定已有流的路径/模式；
    // 返回空指针让调用方按标准失败路径处理。
    return finish(set_result(0));
  }
  if (name == "strcasestr") {
    const std::string haystack = read_string(cpu.ReadX(0));
    const std::string needle = read_string(cpu.ReadX(1));
    auto lower = [](unsigned char value) -> char {
      return static_cast<char>(value >= 'A' && value <= 'Z'
                                   ? value + ('a' - 'A')
                                   : value);
    };
    if (needle.empty()) {
      return finish(set_result(cpu.ReadX(0)));
    }
    std::string folded_haystack = haystack;
    std::string folded_needle = needle;
    for (char &value : folded_haystack) {
      value = lower(static_cast<unsigned char>(value));
    }
    for (char &value : folded_needle) {
      value = lower(static_cast<unsigned char>(value));
    }
    const size_t found = folded_haystack.find(folded_needle);
    return finish(
        set_result(found == std::string::npos
                       ? 0
                       : cpu.ReadX(0) + static_cast<uint64_t>(found)));
  }
  if (name == "strtok") {
    static thread_local uint64_t next_address = 0;
    if (cpu.ReadX(0) != 0)
      next_address = cpu.ReadX(0);
    if (next_address == 0)
      return finish(set_result(0));
    const std::string delimiters = read_string(cpu.ReadX(1));
    uint64_t start = next_address;
    uint8_t byte = 0;
    while (address_space_.ReadU8(start, &byte) && byte != 0 &&
           delimiters.find(static_cast<char>(byte)) != std::string::npos) {
      ++start;
    }
    if (byte == 0) {
      next_address = 0;
      return finish(set_result(0));
    }
    uint64_t end = start;
    while (address_space_.ReadU8(end, &byte) && byte != 0 &&
           delimiters.find(static_cast<char>(byte)) == std::string::npos) {
      ++end;
    }
    if (byte == 0) {
      next_address = 0;
    } else {
      address_space_.WriteU8(end, 0);
      next_address = end + 1;
    }
    return finish(set_result(start));
  }
  // Stateful zlib streams (inflate*/deflate*) are owned by
  // DispatchPlatformRuntime, which keeps a host z_stream per guest stream.
  // Passing a guest z_stream pointer straight to host zlib here loses stream
  // state and breaks real inflate calls, so only the stateless helpers stay.
  if (name == "crc32" || name == "adler32" || name == "get_crc_table") {
#if defined(__ANDROID__)
    if (name == "crc32") {
      return finish(
          set_result(::crc32(static_cast<uLong>(cpu.ReadX(0)),
                             reinterpret_cast<const Bytef *>(cpu.ReadX(1)),
                             static_cast<uInt>(cpu.ReadX(2)))));
    }
    if (name == "adler32") {
      return finish(
          set_result(::adler32(static_cast<uLong>(cpu.ReadX(0)),
                               reinterpret_cast<const Bytef *>(cpu.ReadX(1)),
                               static_cast<uInt>(cpu.ReadX(2)))));
    }
    if (name == "get_crc_table") {
      if (crc_table_guest_ == 0) {
        const z_crc_t *table = ::get_crc_table();
        crc_table_guest_ = AllocateGuest(256 * sizeof(z_crc_t), 8, error);
        if (crc_table_guest_ == 0 ||
            !address_space_.Write(crc_table_guest_, table,
                                  256 * sizeof(z_crc_t))) {
          return finish(false);
        }
      }
      return finish(set_result(crc_table_guest_));
    }
    return finish(set_result(0));
#else
    return finish(set_syscall_error(ENOSYS));
#endif
  }
  if (name == "fwrite" || name == "__fwrite_chk") {
    GuestFileState *file = guest_file(cpu.ReadX(3));
    if (file == nullptr)
      return finish(set_result(0));
    if (cpu.ReadX(1) == 0) return finish(set_result(0));
    const size_t bytes = cpu.ReadX(1) * cpu.ReadX(2);
    if (file->funopen_file) {
      if (file->funopen_write == 0) {
        file->error = true;
        return finish(set_result(0));
      }
      const int64_t written =
          funopen_call_write(file, cpu.ReadX(0), bytes);
      return finish(set_result(
          written <= 0 ? 0 : static_cast<uint64_t>(written) / cpu.ReadX(1)));
    }
    if (file->virtual_file) {
      file->error = true;
      return finish(set_result(0));
    }
    if (file->stream != nullptr) {
      const size_t written =
          std::fwrite(reinterpret_cast<const void *>(cpu.ReadX(0)),
                      cpu.ReadX(1), cpu.ReadX(2), file->stream);
      return finish(set_result(written));
    }
    const ssize_t written =
        file->fd < 0
            ? -1
            : ::write(file->fd, reinterpret_cast<const void *>(cpu.ReadX(0)),
                      bytes);
    return finish(set_result(
        written < 0 ? 0 : static_cast<uint64_t>(written) / cpu.ReadX(1)));
  }
  if (name == "fread" || name == "__fread_chk") {
    const uint64_t buffer = cpu.ReadX(0);
    const uint64_t size = cpu.ReadX(1);
    const uint64_t count = cpu.ReadX(2);
    GuestFileState *file = guest_file(cpu.ReadX(3));
    const uint64_t buffer_capacity =
        name == "__fread_chk" ? cpu.ReadX(4) : UINT64_MAX;
    if (file == nullptr || (size != 0 && count > UINT64_MAX / size) ||
        size * count > buffer_capacity ||
        !address_space_.IsWritable(
            buffer, std::min<uint64_t>(size * count, buffer_capacity))) {
      return finish(set_result(0));
    }
    if (size == 0 || count == 0)
      return finish(set_result(0));
    const uint64_t requested64 =
        std::min<uint64_t>(size * count, buffer_capacity);
    if (requested64 > SIZE_MAX) return finish(set_result(0));
    const size_t requested = static_cast<size_t>(requested64);
    size_t read = 0;
    if (file->funopen_file) {
      if (file->funopen_read == 0) {
        file->error = true;
      } else {
        const int64_t got = funopen_call_read(file, buffer, requested);
        if (got > 0) {
          read = std::min(static_cast<uint64_t>(got), requested);
          file->eof = false;
        } else {
          file->eof = got == 0;
        }
      }
    } else if (file->virtual_file) {
      const size_t available =
          file->bytes.size() - std::min(file->offset, file->bytes.size());
      read = std::min(requested, available);
      if (read != 0 && !address_space_.Write(
                           buffer, file->bytes.data() + file->offset, read)) {
        return finish(set_result(0));
      }
      if (read == 0) {
        file->eof = true;
      } else {
        file->eof = false;
      }
      file->offset += read;
    } else if (file->stream != nullptr) {
      const int stream_fd = ::fileno(file->stream);
      struct stat stream_stat{};
      const bool non_regular =
          stream_fd >= 0 && ::fstat(stream_fd, &stream_stat) == 0 &&
          !S_ISREG(stream_stat.st_mode);
      if (non_regular) {
        uint8_t* out = reinterpret_cast<uint8_t*>(buffer);
        while (read < requested) {
          const int ready = wait_fd_ready(stream_fd, POLLIN);
          if (ready < 0) {
            file->error = true;
            errno = EINTR;
            if (ready == -1) cpu.RequestCancellation();
            break;
          }
          const int value = std::fgetc(file->stream);
          if (value == EOF) break;
          out[read++] = static_cast<uint8_t>(value);
        }
      } else {
        const size_t elements = std::fread(
            reinterpret_cast<void *>(buffer), size, count, file->stream);
        read = elements * size;
        file->error = std::ferror(file->stream) != 0;
      }
    } else {
      while (read < requested) {
        const int ready = wait_fd_ready(file->fd, POLLIN);
        if (ready < 0) {
          file->error = true;
          errno = EINTR;
          if (ready == -1) cpu.RequestCancellation();
          break;
        }
        const ssize_t result = ::read(
            file->fd, reinterpret_cast<void *>(buffer + read),
            requested - read);
        if (result < 0) {
          if (errno == EINTR) continue;
          file->error = true;
          break;
        }
        if (result == 0) {
          file->eof = true;
          break;
        }
        read += static_cast<size_t>(result);
      }
      if (read > 0) file->eof = false;
    }
#if defined(__ANDROID__)
    {
      static std::atomic<int> fr_log_count{0};
      if (read >= 4 && fr_log_count.fetch_add(1) < 50) {
        std::string chunk;
        for (size_t i = 0; i < read && i < 90; ++i) {
          uint8_t ch = 0; address_space_.ReadU8(buffer + i, &ch);
          chunk.push_back((char)ch);
        }
        std::string clean;
        for (char c : chunk) {
          if (c == '\r') clean += "\\r";
          else if (c == '\n') clean += "\\n";
          else clean.push_back(c);
        }
        NESTVM_VERBOSE_LOGI("NestVmLine",
                            "fread req=%zu read=%zu handle=%llu data=[%s]",
                            requested, read, (unsigned long long)cpu.ReadX(3),
                            clean.c_str());
      }
    }
    if (read == 0 && count != 0 && file->error &&
        nestvm::runtime::VerboseDiagnosticsEnabled()) {
      __android_log_print(ANDROID_LOG_ERROR, "NestVmNative",
                          "fread returned zero size=%llu count=%llu errno=%d",
                          static_cast<unsigned long long>(size),
                          static_cast<unsigned long long>(count), errno);
    }
#endif
    return finish(set_result(read / size));
  }
  if (name == "fgetc" || name == "getc") {
    GuestFileState *file = guest_file(cpu.ReadX(0));
    if (file == nullptr)
      return finish(set_result(static_cast<uint64_t>(-1LL)));
    if (file->funopen_file) {
      uint64_t scratch = AllocateGuest(1, 1, error);
      if (scratch == 0)
        return finish(set_result(static_cast<uint64_t>(-1LL)));
      const int64_t got = funopen_call_read(file, scratch, 1);
      uint8_t value = 0;
      if (got == 1) address_space_.ReadU8(scratch, &value);
      owner.guest_heap_->Free(scratch);
      if (got <= 0) {
        if (got == 0) file->eof = true;
        return finish(set_result(static_cast<uint64_t>(-1LL)));
      }
      file->eof = false;
      return finish(set_result(value));
    }
    if (file->virtual_file) {
      if (file->offset >= file->bytes.size()) {
        file->eof = true;
        return finish(set_result(static_cast<uint64_t>(-1LL)));
      }
      file->eof = false;
      const uint8_t byte = static_cast<uint8_t>(file->bytes[file->offset++]);
      return finish(set_result(byte));
    }
    if (file->stream != nullptr) {
      const int ready = wait_stream_ready(file->stream);
      if (ready < 0) {
        file->error = true;
        errno = EINTR;
        if (ready == -1) cpu.RequestCancellation();
        return finish(set_result(static_cast<uint64_t>(-1LL)));
      }
      const int value = std::fgetc(file->stream);
      if (value == EOF) {
        file->error = std::ferror(file->stream) != 0;
        return finish(set_result(static_cast<uint64_t>(-1LL)));
      }
      return finish(set_result(static_cast<uint8_t>(value)));
    }
    const int ready = wait_fd_ready(file->fd, POLLIN);
    if (ready < 0) {
      file->error = true;
      errno = EINTR;
      if (ready == -1) cpu.RequestCancellation();
      return finish(set_result(static_cast<uint64_t>(-1LL)));
    }
    uint8_t byte = 0;
    const ssize_t count = ::read(file->fd, &byte, 1);
    if (count <= 0) {
      if (count < 0) {
        file->error = true;
      } else {
        file->eof = true;
      }
      return finish(set_result(static_cast<uint64_t>(-1LL)));
    }
    file->eof = false;
    return finish(set_result(byte));
  }
  if (name == "getchar") {
    const int value = ::getchar();
    return finish(set_result(static_cast<uint64_t>(value)));
  }
  if (name == "fputc" || name == "putc") {
    GuestFileState *file = guest_file(cpu.ReadX(1));
    if (file == nullptr)
      return finish(set_result(static_cast<uint64_t>(-1LL)));
    if (file->virtual_file) {
      file->error = true;
      return finish(set_result(static_cast<uint64_t>(-1LL)));
    }
    const unsigned char byte = static_cast<unsigned char>(cpu.ReadX(0));
    if (file->funopen_file) {
      uint64_t scratch = AllocateGuest(1, 1, error);
      if (scratch == 0)
        return finish(set_result(static_cast<uint64_t>(-1LL)));
      address_space_.WriteU8(scratch, byte);
      const int64_t written = funopen_call_write(file, scratch, 1);
      owner.guest_heap_->Free(scratch);
      return finish(set_result(written == 1 ? static_cast<uint64_t>(byte)
                                            : static_cast<uint64_t>(-1LL)));
    }
    const int result = file->stream != nullptr ? std::fputc(byte, file->stream)
                                               : ::write(file->fd, &byte, 1);
    return finish(set_result(result < 0 ? static_cast<uint64_t>(-1LL)
                                        : static_cast<uint64_t>(byte)));
  }
  if (name == "fputs") {
    GuestFileState *file = guest_file(cpu.ReadX(1));
    const std::string value = read_string(cpu.ReadX(0));
    if (file == nullptr)
      return finish(set_result(static_cast<uint64_t>(-1LL)));
    if (file->virtual_file) {
      file->error = true;
      return finish(set_result(static_cast<uint64_t>(-1LL)));
    }
    if (file->funopen_file) {
      const int64_t count =
          funopen_call_write(file, cpu.ReadX(0), value.size());
      return finish(set_result(count < 0 ? static_cast<uint64_t>(-1LL)
                                         : static_cast<uint64_t>(count)));
    }
    const ssize_t written =
        file->stream != nullptr
            ? static_cast<ssize_t>(std::fputs(value.c_str(), file->stream)) < 0
                  ? -1
                  : static_cast<ssize_t>(value.size())
            : ::write(file->fd, value.data(), value.size());
    return finish(set_result(written < 0 ? static_cast<uint64_t>(-1LL)
                                         : static_cast<uint64_t>(written)));
  }
  if (name == "puts") {
    std::string output = read_string(cpu.ReadX(0));
    output.push_back('\n');
    const ssize_t written =
        ::write(STDOUT_FILENO, output.data(), output.size());
    return finish(set_result(written < 0 ? static_cast<uint64_t>(-1LL) : 0));
  }
  if (name == "perror") {
    const uint64_t prefix_address = cpu.ReadX(0);
    const std::string prefix =
        prefix_address == 0 ? std::string() : read_string(prefix_address);
    int error_number = 0;
    if (current_thread != nullptr) {
      uint32_t value = 0;
      if (address_space_.ReadU32(threads_->ErrnoAddress(current_thread),
                                 &value)) {
        error_number = static_cast<int>(value);
      }
    }
    std::string output;
    if (!prefix.empty()) output = prefix + ": ";
    output += std::strerror(error_number);
    output.push_back('\n');
    const ssize_t written =
        ::write(STDERR_FILENO, output.data(), output.size());
    return finish(set_result(written < 0 ? static_cast<uint64_t>(-1LL) : 0));
  }
  if (name == "putchar") {
    const unsigned char byte = static_cast<unsigned char>(cpu.ReadX(0));
    const ssize_t written = ::write(STDOUT_FILENO, &byte, 1);
    return finish(set_result(
        written < 0 ? static_cast<uint64_t>(-1LL)
                    : static_cast<uint64_t>(byte)));
  }
  if (name == "printf") {
    std::string formatted;
    if (!format_from_registers(cpu.ReadX(0), 1, &formatted))
      return finish(false);
    const ssize_t written =
        ::write(STDOUT_FILENO, formatted.data(), formatted.size());
    return finish(set_result(written < 0 ? static_cast<uint64_t>(-1LL)
                                         : static_cast<uint64_t>(written)));
  }
  if (name == "setbuf" || name == "setlinebuf" || name == "setvbuf") {
    GuestFileState *file = guest_file(cpu.ReadX(0));
    if (file != nullptr && file->stream != nullptr) {
      if (name == "setbuf") {
        std::setbuf(file->stream, nullptr);
      } else if (name == "setlinebuf") {
        ::setlinebuf(file->stream);
      } else {
        // setvbuf(stream, buf, mode, size)：guest buf 不直接交给宿主 stdio，
        // 使用宿主内部缓冲，保留 mode 语义。
        std::setvbuf(file->stream, nullptr, static_cast<int>(cpu.ReadX(2)),
                     static_cast<size_t>(cpu.ReadX(3)));
      }
    }
    return finish(set_result(0));
  }
  if (name == "getentropy") {
    const uint64_t buffer = cpu.ReadX(0);
    const uint64_t length = cpu.ReadX(1);
    if (length > 256)
      return finish(set_syscall_error(EIO));
    if (!writable(buffer, length))
      return finish(set_syscall_error(EFAULT));
    GuestSyscallDispatcher::Arguments arguments{buffer, length, 0, 0, 0, 0};
    const GuestSyscallResult result =
        syscalls_->Dispatch(syscall_numbers::kGetrandom, arguments, cpu,
                            current_thread);
    if (result.error != 0)
      return finish(set_syscall_error(result.error));
    if (result.value != length)
      return finish(set_syscall_error(EIO));
    return finish(set_result(0));
  }
  if (name == "fflush") {
    const uint64_t address = cpu.ReadX(0);
    if (address != 0 && guest_file(address) == nullptr) {
      return finish(set_result(static_cast<uint64_t>(-1LL)));
    }
    GuestFileState *file = address == 0 ? nullptr : guest_file(address);
    return finish(
        set_result(file != nullptr && file->stream != nullptr
                       ? static_cast<uint64_t>(std::fflush(file->stream))
                       : 0));
  }
  if (name == "popen") {
    const std::string command = read_string(cpu.ReadX(0));
    const std::string mode = read_string(cpu.ReadX(1));
    auto file = std::make_unique<GuestFileState>();
    if (command == "id -u" || command == "id -u\n") {
      const uint32_t uid = process_virtual_uid_ != 0
                               ? process_virtual_uid_
                               : static_cast<uint32_t>(::getuid());
      file->virtual_file = true;
      file->fd = -1;
      file->stream = nullptr;
      file->owned = true;
      file->close_with_pclose = true;
      file->bytes = std::to_string(uid) + "\n";
    } else {
      FILE *stream = ::popen(command.c_str(), mode.c_str());
      if (stream == nullptr) {
        set_syscall_error(errno == 0 ? EIO : errno);
        return finish(true);
      }
      file->fd = ::fileno(stream);
      file->stream = stream;
      file->close_with_pclose = true;
    }
    std::lock_guard<std::mutex> lock(file_mutex_);
    const uint64_t handle = next_file_handle_++;
    guest_files_[handle] = std::move(file);
    return finish(set_result(handle));
  }
  if (name == "pclose") {
    const uint64_t handle = cpu.ReadX(0);
    GuestFileState *file = guest_file(handle);
    if (file == nullptr) {
      return finish(set_result(static_cast<uint64_t>(-1LL)));
    }
    if (file->virtual_file) {
      std::lock_guard<std::mutex> lock(file_mutex_);
      guest_files_.erase(handle);
      return finish(set_result(0));
    }
    if (file->stream == nullptr) {
      return finish(set_result(static_cast<uint64_t>(-1LL)));
    }
    const int status = ::pclose(file->stream);
    std::lock_guard<std::mutex> lock(file_mutex_);
    guest_files_.erase(handle);
    return finish(set_result(static_cast<uint64_t>(status)));
  }
  if (name == "snprintf" || name == "__snprintf_chk") {
    const uint64_t format_address =
        name == "snprintf" ? cpu.ReadX(2) : cpu.ReadX(4);
    const unsigned first_gp = name == "snprintf" ? 3 : 5;
    std::string formatted;
    uint64_t result = 0;
    if (!format_from_registers(format_address, first_gp, &formatted) ||
        !store_formatted(cpu.ReadX(0), cpu.ReadX(1), true, formatted,
                         &result)) {
      return finish(false);
    }
    return finish(set_result(result));
  }
  if (name == "fileno") {
    GuestFileState *file = guest_file(cpu.ReadX(0));
    if (file == nullptr)
      return finish(set_result(static_cast<uint64_t>(-1LL)));
    int descriptor = file->fd;
    if (file->stream != nullptr)
      descriptor = ::fileno(file->stream);
    return finish(set_result(static_cast<uint64_t>(descriptor)));
  }
  if (name == "vsnprintf" || name == "__vsnprintf_chk") {
    const uint64_t format_address =
        name == "vsnprintf" ? cpu.ReadX(2) : cpu.ReadX(4);
    const uint64_t va_list_address =
        name == "vsnprintf" ? cpu.ReadX(3) : cpu.ReadX(5);
    std::string formatted;
    uint64_t result = 0;
    if (!format_from_va_list(format_address, va_list_address, &formatted)) {
      uint64_t apw[3] = {0, 0, 0};
      uint32_t apo[2] = {0, 0};
      uint64_t slot[8] = {0};
      uint64_t grbase = 0;
      uint64_t stkbase = 0;
      address_space_.ReadU64(va_list_address, &apw[0]);
      address_space_.ReadU64(va_list_address + 8, &apw[1]);
      address_space_.ReadU64(va_list_address + 16, &apw[2]);
      address_space_.ReadU32(va_list_address + 24, &apo[0]);
      address_space_.ReadU32(va_list_address + 28, &apo[1]);
      grbase = apw[1] - static_cast<uint64_t>(-static_cast<int32_t>(apo[0]));
      stkbase = apw[0];
      for (int si = 0; si < 4; ++si) address_space_.ReadU64(grbase + si * 8, &slot[si]);
      for (int si = 0; si < 4; ++si) address_space_.ReadU64(stkbase + si * 8, &slot[4 + si]);
      __android_log_print(ANDROID_LOG_ERROR, "NestVmExtFail",
          "vsnchk fail fmt=0x%llx ap=0x%llx dst=0x%llx n=%llu fmt=[%s] err=%s "
          "apw=%llx,%llx,%llx off=%x,%x x5=%llx x6=%llx "
          "gr=[%llx,%llx,%llx,%llx] stk=[%llx,%llx,%llx,%llx] lr=%llx",
          (unsigned long long)format_address, (unsigned long long)va_list_address,
          (unsigned long long)cpu.ReadX(0), (unsigned long long)cpu.ReadX(1),
          read_string(format_address).c_str(),
          error != nullptr ? error->c_str() : "",
          (unsigned long long)apw[0], (unsigned long long)apw[1],
          (unsigned long long)apw[2], apo[0], apo[1],
          (unsigned long long)cpu.ReadX(5), (unsigned long long)cpu.ReadX(6),
          (unsigned long long)slot[0], (unsigned long long)slot[1],
          (unsigned long long)slot[2], (unsigned long long)slot[3],
          (unsigned long long)slot[4], (unsigned long long)slot[5],
          (unsigned long long)slot[6], (unsigned long long)slot[7],
          (unsigned long long)cpu.ReadX(30));
      return finish(false);
    }
    if (!store_formatted(cpu.ReadX(0), cpu.ReadX(1), true, formatted,
                         &result)) {
      return finish(false);
    }
    return finish(set_result(result));
  }
  if (name == "sprintf" || name == "__sprintf_chk") {
    const uint64_t format_address =
        name == "sprintf" ? cpu.ReadX(1) : cpu.ReadX(3);
    const unsigned first_gp = name == "sprintf" ? 2 : 4;
    std::string formatted;
    uint64_t result = 0;
    if (!format_from_registers(format_address, first_gp, &formatted) ||
        !store_formatted(cpu.ReadX(0), 0, false, formatted, &result)) {
      return finish(false);
    }
    return finish(set_result(result));
  }
  if (name == "vsprintf" || name == "__vsprintf_chk") {
    const uint64_t format_address =
        name == "vsprintf" ? cpu.ReadX(1) : cpu.ReadX(3);
    const uint64_t va_list_address =
        name == "vsprintf" ? cpu.ReadX(2) : cpu.ReadX(4);
    std::string formatted;
    uint64_t result = 0;
    if (!format_from_va_list(format_address, va_list_address, &formatted) ||
        !store_formatted(cpu.ReadX(0), 0, false, formatted, &result)) {
      return finish(false);
    }
    return finish(set_result(result));
  }
  if (name == "fprintf") {
    std::string formatted;
    if (!format_from_registers(cpu.ReadX(1), 2, &formatted))
      return finish(false);
    GuestFileState *file = guest_file(cpu.ReadX(0));
    if (file == nullptr)
      return finish(set_result(static_cast<uint64_t>(-1LL)));
    if (file->virtual_file || file->fd < 0) {
      return finish(set_result(static_cast<uint64_t>(-1LL)));
    }
    const ssize_t written =
        ::write(file->fd, formatted.data(), formatted.size());
    return finish(set_result(written < 0 ? static_cast<uint64_t>(-1LL)
                                         : static_cast<uint64_t>(written)));
  }
  if (name == "dprintf") {
    std::string formatted;
    if (!format_from_registers(cpu.ReadX(1), 2, &formatted))
      return finish(false);
    GuestSyscallDispatcher::Arguments arguments{
        cpu.ReadX(0), 0, formatted.size(), 0, 0, 0};
    const uint64_t scratch = AllocateGuest(formatted.size() + 1, 16, error);
    if (scratch == 0)
      return finish(false);
    address_space_.Write(scratch, formatted.c_str(), formatted.size() + 1);
    arguments[1] = scratch;
    return finish(dispatch_syscall(syscall_numbers::kWrite, arguments, true));
  }
  if (name == "vfprintf") {
    std::string formatted;
    if (!format_from_va_list(cpu.ReadX(1), cpu.ReadX(2), &formatted)) {
      return finish(false);
    }
    GuestFileState *file = guest_file(cpu.ReadX(0));
    if (file == nullptr)
      return finish(set_result(static_cast<uint64_t>(-1LL)));
    if (file->virtual_file || file->fd < 0) {
      return finish(set_result(static_cast<uint64_t>(-1LL)));
    }
    const ssize_t written =
        ::write(file->fd, formatted.data(), formatted.size());
    return finish(set_result(written < 0 ? static_cast<uint64_t>(-1LL)
                                         : static_cast<uint64_t>(written)));
  }
  if (name == "vprintf") {
    std::string formatted;
    if (!format_from_va_list(cpu.ReadX(0), cpu.ReadX(1), &formatted)) {
      return finish(false);
    }
    const ssize_t written =
        ::write(STDOUT_FILENO, formatted.data(), formatted.size());
    return finish(set_result(written < 0 ? static_cast<uint64_t>(-1LL)
                                         : static_cast<uint64_t>(written)));
  }
  if (name == "asprintf" || name == "vasprintf") {
    std::string formatted;
    const bool formatted_ok =
        name == "asprintf"
            ? format_from_registers(cpu.ReadX(1), 2, &formatted)
            : format_from_va_list(cpu.ReadX(1), cpu.ReadX(2), &formatted);
    if (!formatted_ok) {
      return finish(false);
    }
    const uint64_t output_address = cpu.ReadX(0);
    if (output_address == 0)
      return finish(set_syscall_error(EFAULT));
    const uint64_t output = AllocateGuest(formatted.size() + 1, 16, error);
    if (output == 0) {
      return finish(set_syscall_error(ENOMEM));
    }
    if (!address_space_.Write(output, formatted.c_str(),
                              formatted.size() + 1)) {
      ReleaseGuestAllocation(output);
      return finish(set_syscall_error(EFAULT));
    }
    if (!address_space_.WriteU64(output_address, output)) {
      ReleaseGuestAllocation(output);
      return finish(set_syscall_error(EFAULT));
    }
    return finish(set_result(static_cast<uint64_t>(
        std::min<size_t>(formatted.size(), static_cast<size_t>(INT_MAX)))));
  }

  return true;
}

} // namespace nestvm::nativevm
