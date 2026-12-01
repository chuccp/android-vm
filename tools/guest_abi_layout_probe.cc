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
#define DEXVM_SIZE(key, type) std::printf("  \"sizeof_" key "\": %zu,\n", sizeof(type))
  DEXVM_SIZE("stat", struct stat);
  DEXVM_SIZE("dirent", struct dirent);
  DEXVM_SIZE("pollfd", struct pollfd);
  DEXVM_SIZE("sigaction", struct sigaction);
  DEXVM_SIZE("siginfo_t", siginfo_t);
  DEXVM_SIZE("ucontext_t", ucontext_t);
  DEXVM_SIZE("stack_t", stack_t);
  DEXVM_SIZE("pthread_attr_t", pthread_attr_t);
  DEXVM_SIZE("pthread_mutex_t", pthread_mutex_t);
  DEXVM_SIZE("pthread_cond_t", pthread_cond_t);
  DEXVM_SIZE("pthread_rwlock_t", pthread_rwlock_t);
  DEXVM_SIZE("pthread_barrier_t", pthread_barrier_t);
  DEXVM_SIZE("jmp_buf", jmp_buf);
  DEXVM_SIZE("iovec", struct iovec);
  DEXVM_SIZE("msghdr", struct msghdr);
  DEXVM_SIZE("sockaddr_storage", struct sockaddr_storage);
#undef DEXVM_SIZE
#define DEXVM_OFFSET(key, type, field) \
  std::printf("  \"offsetof_" key "\": %zu,\n", offsetof(type, field))
  DEXVM_OFFSET("stat_st_size", struct stat, st_size);
  DEXVM_OFFSET("stat_st_mode", struct stat, st_mode);
  DEXVM_OFFSET("stat_st_mtim", struct stat, st_mtim);
  DEXVM_OFFSET("sigaction_sa_handler", struct sigaction, sa_handler);
  DEXVM_OFFSET("sigaction_sa_mask", struct sigaction, sa_mask);
  DEXVM_OFFSET("ucontext_t_uc_mcontext", ucontext_t, uc_mcontext);
  DEXVM_OFFSET("sockaddr_storage_ss_family", struct sockaddr_storage, ss_family);
#undef DEXVM_OFFSET
  std::printf("  \"file_opaque\": true,\n");
  std::printf("  \"page_size\": %ld\n", sysconf(_SC_PAGESIZE));
  std::printf("}\n");
  return 0;
}
