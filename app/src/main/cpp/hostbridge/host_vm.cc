#include "hostbridge/host_vm.h"

namespace nestvm::runtime {
namespace {

void* g_host_vm = nullptr;

}  // namespace

void SetHostJavaVM(void* vm) { g_host_vm = vm; }
void* HostJavaVM() { return g_host_vm; }

}  // namespace nestvm::runtime
