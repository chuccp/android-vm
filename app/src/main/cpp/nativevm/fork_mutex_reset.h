#pragma once

#include <mutex>
#include <new>
#include <shared_mutex>

namespace nestvm::nativevm {

// A guest `fork()` calls the host `::fork()` from a multi-threaded VM process.
// Only the calling host thread survives in the child, but the inherited VM
// contains std::mutex / std::shared_mutex instances that may have been locked
// (or shared-locked) by threads that no longer exist.  The child owns the only
// thread, so any such stale lock state must be discarded before guest code
// continues; otherwise the first external call that touches that lock (for
// example file_mutex_ in a popen handler) blocks forever in futex.
//
// std::mutex / std::shared_mutex on the Android libc++ build are thin wrappers
// around pthread_mutex_t / pthread_rwlock_t with no heap allocation, so
// destroying and placement-constructing the object is sufficient to drop stale
// ownership and return the lock to the unlocked state.
template <typename Mutex>
inline void ResetMutexAfterForkChild(Mutex &mutex) {
  mutex.~Mutex();
  new (&mutex) Mutex();
}

}  // namespace nestvm::nativevm