#include <dirent.h>
#include <poll.h>
#include <pthread.h>
#include <setjmp.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/uio.h>
#include <sys/ucontext.h>
#include <unistd.h>

#include <cstddef>
#include <cstdio>

int main() {
  std::printf("{\n");
  std::printf("  \"api\": %d,\n", __ANDROID_API__);
#define NESTVM_SIZE(key, type) std::printf("  \"sizeof_" key "\": %zu,\n", sizeof(type))
  NESTVM_SIZE("stat", struct stat);
  NESTVM_SIZE("dirent", struct dirent);
  NESTVM_SIZE("pollfd", struct pollfd);
  NESTVM_SIZE("sigaction", struct sigaction);
  NESTVM_SIZE("siginfo_t", siginfo_t);
  NESTVM_SIZE("ucontext_t", ucontext_t);
  NESTVM_SIZE("stack_t", stack_t);
  NESTVM_SIZE("pthread_attr_t", pthread_attr_t);
  NESTVM_SIZE("pthread_mutex_t", pthread_mutex_t);
  NESTVM_SIZE("pthread_cond_t", pthread_cond_t);
  NESTVM_SIZE("pthread_rwlock_t", pthread_rwlock_t);
  NESTVM_SIZE("pthread_barrier_t", pthread_barrier_t);
  NESTVM_SIZE("jmp_buf", jmp_buf);
  NESTVM_SIZE("iovec", struct iovec);
  NESTVM_SIZE("msghdr", struct msghdr);
  NESTVM_SIZE("sockaddr_storage", struct sockaddr_storage);
#undef NESTVM_SIZE
#define NESTVM_OFFSET(key, type, field) \
  std::printf("  \"offsetof_" key "\": %zu,\n", offsetof(type, field))
  NESTVM_OFFSET("stat_st_size", struct stat, st_size);
  NESTVM_OFFSET("stat_st_mode", struct stat, st_mode);
  NESTVM_OFFSET("stat_st_mtim", struct stat, st_mtim);
  NESTVM_OFFSET("sigaction_sa_handler", struct sigaction, sa_handler);
  NESTVM_OFFSET("sigaction_sa_mask", struct sigaction, sa_mask);
  NESTVM_OFFSET("ucontext_t_uc_mcontext", ucontext_t, uc_mcontext);
  NESTVM_OFFSET("sockaddr_storage_ss_family", struct sockaddr_storage, ss_family);
#undef NESTVM_OFFSET
  std::printf("  \"file_opaque\": true,\n");
  std::printf("  \"page_size\": %ld\n", sysconf(_SC_PAGESIZE));
  std::printf("}\n");
  return 0;
}
