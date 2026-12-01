#include <sys/mman.h>

#include <array>
#include <cerrno>
#include <cstdint>
#include <iostream>
#include <string>

#include "nativevm/guest_thread.h"

namespace {

bool Check(bool condition, const std::string& message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << "\n";
    return false;
  }
  std::cout << "PASS: " << message << "\n";
  return true;
}

}  // namespace

int main() {
  using namespace dexvm::nativevm;
  GuestAddressSpace memory;
  std::string error;
  GuestThreadManager manager(
      memory, [](uint64_t, A64Cpu&, std::string*) { return true; });
  GuestThread* main = manager.CreateMain(&error);
  if (main == nullptr) {
    std::cerr << "FAIL: create main thread: " << error << "\n";
    return 1;
  }
  bool pass = true;

  void* state =
      memory.Reserve(0x1000, PROT_READ | PROT_WRITE, "thread-attrs", &error);
  if (state == nullptr) return 1;
  const uint64_t attr = reinterpret_cast<uint64_t>(state);
  int value = -1;
  uint64_t size = 0;
  pass &= Check(manager.ThreadAttrInit(attr) == 0 &&
                    manager.ThreadAttrSetDetachState(attr, 1) == 0 &&
                    manager.ThreadAttrGetDetachState(attr, &value) == 0 &&
                    value == 1 &&
                    manager.ThreadAttrSetStackSize(attr, 64 * 1024) == 0 &&
                    manager.ThreadAttrGetStackSize(attr, &size) == 0 &&
                    size == 64 * 1024,
                "pthread attributes preserve detach state and stack size");
  pass &= Check(manager.ThreadAttrSetSchedPolicy(attr, 0) == 0 &&
                    manager.ThreadAttrSetSchedPriority(attr, 3) == 0 &&
                    manager.ThreadAttrSetInheritSched(attr, 0) == 0 &&
                    manager.ThreadAttrGetSchedPolicy(attr, &value) == 0 &&
                    value == 0 &&
                    manager.ThreadAttrGetSchedPriority(attr, &value) == 0 &&
                    value == 3 &&
                    manager.ThreadAttrGetInheritSched(attr, &value) == 0 &&
                    value == 0,
                "pthread scheduling attributes round-trip");

  const uint64_t cond = attr + 0x300;
  const uint64_t cond_attr = attr + 0x340;
  const uint64_t rwlock_attr = attr + 0x380;
  const uint64_t barrier_attr = attr + 0x3c0;
  pass &= Check(manager.CondAttrInit(cond_attr) == 0 &&
                    manager.CondAttrSetClock(cond_attr, 1) == 0 &&
                    manager.CondAttrGetClock(cond_attr, &value) == 0 &&
                    value == 1 && manager.CondInit(cond, value) == 0 &&
                    manager.CondGetClock(cond, &value) == 0 && value == 1,
                "condition attributes select and persist CLOCK_MONOTONIC");
  pass &= Check(manager.RwLockAttrInit(rwlock_attr) == 0 &&
                    manager.RwLockAttrSetKind(rwlock_attr, 1) == 0 &&
                    manager.RwLockAttrGetKind(rwlock_attr, &value) == 0 &&
                    value == 1 &&
                    manager.BarrierAttrInit(barrier_attr) == 0 &&
                    manager.BarrierAttrSetPshared(barrier_attr, 0) == 0 &&
                    manager.BarrierAttrGetPshared(barrier_attr, &value) == 0 &&
                    value == 0,
                "rwlock and barrier attributes round-trip");

  GuestThreadAttributes create_attributes;
  create_attributes.stack_size = 64 * 1024;
  GuestThread* worker = manager.Create(create_attributes, &error);
  if (worker == nullptr) {
    std::cerr << "FAIL: create attributed worker: " << error << "\n";
    return 1;
  }
  pass &= Check(worker->stack_size() == 64 * 1024 &&
                    worker->carrier_id() != main->carrier_id() &&
                    worker->jni_env() != 0 && main->jni_env() != 0 &&
                    worker->jni_env() != main->jni_env(),
                "GuestThread has stable stack, carrier and JNIEnv identity");
  pass &= Check(manager.SetThreadName(worker, "worker-1") == 0,
                "pthread_setname_np accepts a short name");
  std::string name;
  pass &= Check(manager.GetThreadName(worker, &name) == 0 &&
                    name == "worker-1" &&
                    manager.SetThreadName(worker, "sixteen-byte-name") ==
                        ERANGE,
                "pthread_getname_np round-trips and rejects long names");

  std::array<uint8_t, kGuestCpuSetSize> affinity{};
  affinity[0] = 0x0f;
  std::array<uint8_t, kGuestCpuSetSize> observed{};
  pass &= Check(manager.SetThreadAffinity(worker, affinity.data(),
                                          affinity.size()) == 0 &&
                    manager.GetThreadAffinity(worker, observed.data(),
                                              observed.size()) == 0 &&
                    observed[0] == 0x0f,
                "pthread affinity mask round-trips through GuestThread identity");
  worker->SetJavaThreadPeer(0x12345678);
  pass &= Check(worker->java_thread_peer() == 0x12345678,
                "Guest native thread binds a stable Java Thread peer");

  const uint64_t spin = attr + 0x800;
  pass &= Check(manager.SpinInit(spin) == 0 &&
                    manager.SpinTryLock(spin) == 0 &&
                    manager.SpinTryLock(spin) == EBUSY &&
                    manager.SpinUnlock(spin) == 0 &&
                    manager.SpinDestroy(spin) == 0,
                "pthread spinlock lifecycle");
  return pass ? 0 : 1;
}
