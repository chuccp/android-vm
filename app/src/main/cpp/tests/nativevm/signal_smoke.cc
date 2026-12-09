#include <cstdint>
#include <csignal>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
#include <atomic>
#include <chrono>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

#include "nativevm/guest_native_runtime.h"

namespace {

bool Check(bool condition, const std::string& message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << "\n";
    return false;
  }
  std::cout << "PASS: " << message << "\n";
  return true;
}

void MovWide(std::vector<uint32_t>* code, int reg, uint64_t value) {
  code->push_back(0xD2800000u |
                  (static_cast<uint32_t>(value & 0xFFFFu) << 5) |
                  static_cast<uint32_t>(reg));
  for (int shift = 16; shift <= 48; shift += 16) {
    code->push_back(
        0xF2800000u |
        (static_cast<uint32_t>(shift / 16) << 21) |
        (static_cast<uint32_t>((value >> shift) & 0xFFFFu) << 5) |
        static_cast<uint32_t>(reg));
  }
}

}  // namespace

int main() {
  using namespace dexvm::nativevm;
  GuestNativeRuntime runtime;
  std::string error;
  bool pass = Check(runtime.PrepareJniShell(&error),
                    error.empty() ? "Guest signal runtime ready" : error);
  uint64_t sigaction_token = 0;
  uint64_t raise_token = 0;
  uint64_t procmask_token = 0;
  uint64_t pending_token = 0;
  uint64_t sigwait_token = 0;
  uint64_t sigwaitinfo_token = 0;
  uint64_t sigtimedwait_token = 0;
  uint64_t sigsuspend_token = 0;
  uint64_t setitimer_token = 0;
  uint64_t fork_token = 0;
  uint64_t kill_token = 0;
  uint64_t waitpid_token = 0;
  uint64_t wait_token = 0;
  uint64_t getpgrp_token = 0;
  uint64_t getpgid_token = 0;
  uint64_t setpgid_token = 0;
  uint64_t getsid_token = 0;
  pass &= Check(runtime.FindExternalSymbol("sigaction", &sigaction_token) &&
                    runtime.FindExternalSymbol("raise", &raise_token) &&
                    runtime.FindExternalSymbol("sigprocmask", &procmask_token) &&
                    runtime.FindExternalSymbol("sigpending", &pending_token) &&
                    runtime.FindExternalSymbol("sigwait", &sigwait_token) &&
                    runtime.FindExternalSymbol("sigwaitinfo",
                                               &sigwaitinfo_token) &&
                    runtime.FindExternalSymbol("sigtimedwait",
                                               &sigtimedwait_token) &&
                    runtime.FindExternalSymbol("sigsuspend",
                                               &sigsuspend_token) &&
                    runtime.FindExternalSymbol("setitimer", &setitimer_token) &&
                    runtime.FindExternalSymbol("fork", &fork_token) &&
                    runtime.FindExternalSymbol("kill", &kill_token) &&
                    runtime.FindExternalSymbol("waitpid", &waitpid_token) &&
                    runtime.FindExternalSymbol("wait", &wait_token) &&
                    runtime.FindExternalSymbol("getpgrp", &getpgrp_token) &&
                    runtime.FindExternalSymbol("getpgid", &getpgid_token) &&
                    runtime.FindExternalSymbol("setpgid", &setpgid_token) &&
                    runtime.FindExternalSymbol("getsid", &getsid_token),
                "Guest signal entry points are installed");

  uint32_t next_child_pid = 31000;
  runtime.SetProcessIdentity(
      "com.dexvm.signal-test", "/tmp", 30001, 10000, 20001,
      [](void* context) {
        return ++*static_cast<uint32_t*>(context);
      },
      &next_child_pid);
  NativeCallResult self_group =
      runtime.CallAddress(getpgrp_token, {});
  NativeCallResult own_pid_group =
      runtime.CallAddress(getpgid_token, {30001});
  NativeCallResult unknown_group =
      runtime.CallAddress(getpgid_token, {999999});
  NativeCallResult own_session =
      runtime.CallAddress(getsid_token, {30001});
  auto fork_blocked_child = [&](pid_t* host_pid) {
    int child_ready[2] = {-1, -1};
    if (::pipe(child_ready) != 0) return NativeCallResult{};
    NativeCallResult result = runtime.CallAddress(fork_token, {});
    if (result.ok && result.value == 0) {
      ::close(child_ready[0]);
      const pid_t child_host_pid = ::getpid();
      (void)::write(child_ready[1], &child_host_pid, sizeof(child_host_pid));
      ::close(child_ready[1]);
      for (;;) ::pause();
    }
    ::close(child_ready[1]);
    (void)::read(child_ready[0], host_pid, sizeof(*host_pid));
    ::close(child_ready[0]);
    return result;
  };
  pass &= Check(self_group.ok && self_group.value == 30001 &&
                    own_pid_group.ok && own_pid_group.value == 30001 &&
                    unknown_group.ok && unknown_group.value == UINT64_MAX &&
                    own_session.ok && own_session.value == 30001,
                "Guest process-group/session queries use VM identity");
  pid_t host_child_pid = 0;
  NativeCallResult forked = fork_blocked_child(&host_child_pid);
  const uint32_t guest_child_pid = static_cast<uint32_t>(forked.value);
  NativeCallResult unknown_target;
  NativeCallResult self_target;
  NativeCallResult group_target;
  NativeCallResult unknown_group_target;
  NativeCallResult child_initial_group;
  NativeCallResult child_set_group;
  NativeCallResult child_moved_group;
  NativeCallResult child_session;
  NativeCallResult killed;
  NativeCallResult reaped;
  NativeCallResult stale_target;
  int child_status = 0;
  const uint64_t child_status_address =
      runtime.AllocateGuestMemory(16, 16, &error);
  if (forked.ok && forked.value > 0) {
    child_initial_group =
        runtime.CallAddress(getpgid_token, {guest_child_pid});
    child_set_group =
        runtime.CallAddress(setpgid_token, {guest_child_pid, 0});
    child_moved_group =
        runtime.CallAddress(getpgid_token, {guest_child_pid});
    child_session =
        runtime.CallAddress(getsid_token, {guest_child_pid});
    unknown_target =
        runtime.CallAddress(kill_token, {guest_child_pid + 1000u, 0});
    self_target = runtime.CallAddress(kill_token, {30001, 0});
    group_target = runtime.CallAddress(kill_token, {30001, 0});
    unknown_group_target =
        runtime.CallAddress(kill_token, {static_cast<uint64_t>(-999999), 0});
    killed = runtime.CallAddress(
        kill_token, {guest_child_pid, static_cast<uint64_t>(SIGKILL)});
    reaped = runtime.CallAddress(
        waitpid_token, {guest_child_pid, child_status_address, 0});
    runtime.address_space().ReadU32(child_status_address,
                                    reinterpret_cast<uint32_t*>(&child_status));
    stale_target = runtime.CallAddress(kill_token, {guest_child_pid, 0});
  }
  if (!killed.ok || killed.value != 0) {
    if (host_child_pid > 0) ::kill(host_child_pid, SIGKILL);
    if (host_child_pid > 0) ::waitpid(host_child_pid, nullptr, 0);
  }
  if (!forked.ok) {
    std::cerr << "fork: error=" << forked.error << "\n";
  }
  pass &= Check(forked.ok && forked.value == 31001 &&
                    child_initial_group.ok &&
                    child_initial_group.value == 30001 &&
                    child_set_group.ok && child_set_group.value == 0 &&
                    child_moved_group.ok &&
                    child_moved_group.value == guest_child_pid &&
                    child_session.ok && child_session.value == 30001 &&
                    unknown_target.ok && unknown_target.value == UINT64_MAX &&
                    self_target.ok && self_target.value == 0 &&
                    group_target.ok && group_target.value == 0 &&
                    unknown_group_target.ok &&
                    unknown_group_target.value == UINT64_MAX,
                "Guest process groups cover only mapped VM members");
  if (!killed.ok || killed.value != 0 || !reaped.ok ||
      reaped.value != guest_child_pid || !WIFSIGNALED(child_status) ||
      WTERMSIG(child_status) != SIGKILL) {
    std::cerr << "child kill: host_pid=" << host_child_pid
              << " guest_pid=" << guest_child_pid
              << " killed_ok=" << killed.ok
              << " killed_value=" << killed.value
              << " killed_error=" << killed.error
              << " reaped_ok=" << reaped.ok
              << " reaped_value=" << reaped.value
              << " reaped_error=" << reaped.error
              << " status=" << child_status << "\n";
  }
  pass &= Check(killed.ok && killed.value == 0 && reaped.ok &&
                    reaped.value == guest_child_pid &&
                    WIFSIGNALED(child_status) &&
                    WTERMSIG(child_status) == SIGKILL,
                "Guest kill reaches the host child behind a VM PID");
  pass &= Check(stale_target.ok && stale_target.value == UINT64_MAX,
                "reaped Guest child PID no longer maps to a host process");

  pid_t host_any_child_pid = 0;
  NativeCallResult forked_any = fork_blocked_child(&host_any_child_pid);
  const uint32_t guest_any_child_pid =
      static_cast<uint32_t>(forked_any.value);
  NativeCallResult any_set_group;
  NativeCallResult any_group;
  NativeCallResult any_not_ready;
  NativeCallResult killed_any;
  NativeCallResult reaped_any;
  int any_status = 0;
  if (forked_any.ok && forked_any.value > 0) {
    any_set_group =
        runtime.CallAddress(setpgid_token, {guest_any_child_pid, 0});
    any_group =
        runtime.CallAddress(getpgid_token, {guest_any_child_pid});
    runtime.address_space().WriteU32(child_status_address, 0);
    any_not_ready = runtime.CallAddress(
        waitpid_token,
        {static_cast<uint64_t>(-static_cast<int64_t>(guest_any_child_pid)),
         child_status_address,
                        static_cast<uint64_t>(WNOHANG)});
    killed_any = runtime.CallAddress(
        kill_token, {static_cast<uint64_t>(-static_cast<int64_t>(
                         guest_any_child_pid)),
                     static_cast<uint64_t>(SIGKILL)});
    reaped_any = runtime.CallAddress(
        waitpid_token,
        {static_cast<uint64_t>(-static_cast<int64_t>(guest_any_child_pid)),
         child_status_address, 0});
    runtime.address_space().ReadU32(
        child_status_address, reinterpret_cast<uint32_t*>(&any_status));
  }
  if (!killed_any.ok || killed_any.value != 0) {
    if (host_any_child_pid > 0) ::kill(host_any_child_pid, SIGKILL);
    if (host_any_child_pid > 0) {
      ::waitpid(host_any_child_pid, nullptr, 0);
    }
  }
  if (!forked_any.ok) {
    std::cerr << "fork any: error=" << forked_any.error << "\n";
  }
  pass &= Check(forked_any.ok && forked_any.value == 31002 &&
                    any_set_group.ok && any_set_group.value == 0 &&
                    any_group.ok && any_group.value == guest_any_child_pid &&
                    any_not_ready.ok && any_not_ready.value == 0 &&
                    killed_any.ok && killed_any.value == 0 &&
                    reaped_any.ok && reaped_any.value == guest_any_child_pid &&
                    WIFSIGNALED(any_status) &&
                    WTERMSIG(any_status) == SIGKILL,
                "Guest process-group signal and wait stay in the App map");

  pid_t host_anywait_child_pid = 0;
  NativeCallResult forked_anywait =
      fork_blocked_child(&host_anywait_child_pid);
  const uint32_t guest_anywait_child_pid =
      static_cast<uint32_t>(forked_anywait.value);
  NativeCallResult killed_anywait;
  NativeCallResult reaped_anywait;
  int anywait_status = 0;
  if (forked_anywait.ok && forked_anywait.value > 0) {
    runtime.address_space().WriteU32(child_status_address, 0);
    killed_anywait = runtime.CallAddress(
        kill_token,
        {guest_anywait_child_pid, static_cast<uint64_t>(SIGKILL)});
    reaped_anywait = runtime.CallAddress(
        waitpid_token, {0, child_status_address, 0});
    runtime.address_space().ReadU32(
        child_status_address, reinterpret_cast<uint32_t*>(&anywait_status));
  }
  if (!killed_anywait.ok || killed_anywait.value != 0) {
    if (host_anywait_child_pid > 0) {
      ::kill(host_anywait_child_pid, SIGKILL);
    }
    if (host_anywait_child_pid > 0) {
      ::waitpid(host_anywait_child_pid, nullptr, 0);
    }
  }
  if (!forked_anywait.ok) {
    std::cerr << "fork anywait: error=" << forked_anywait.error << "\n";
  }
  pass &= Check(forked_anywait.ok && forked_anywait.value == 31003 &&
                    killed_anywait.ok && killed_anywait.value == 0 &&
                    reaped_anywait.ok &&
                    reaped_anywait.value == guest_anywait_child_pid &&
                    WIFSIGNALED(anywait_status) &&
                    WTERMSIG(anywait_status) == SIGKILL,
                "waitpid(0) selects the current Guest process group");

  pid_t host_anypid_child_pid = 0;
  NativeCallResult forked_anypid =
      fork_blocked_child(&host_anypid_child_pid);
  const uint32_t guest_anypid_child_pid =
      static_cast<uint32_t>(forked_anypid.value);
  NativeCallResult killed_anypid;
  NativeCallResult reaped_anypid;
  int anypid_status = 0;
  if (forked_anypid.ok && forked_anypid.value > 0) {
    runtime.address_space().WriteU32(child_status_address, 0);
    killed_anypid = runtime.CallAddress(
        kill_token,
        {guest_anypid_child_pid, static_cast<uint64_t>(SIGKILL)});
    reaped_anypid = runtime.CallAddress(
        waitpid_token, {UINT64_MAX, child_status_address, 0});
    runtime.address_space().ReadU32(
        child_status_address, reinterpret_cast<uint32_t*>(&anypid_status));
  }
  if (!killed_anypid.ok || killed_anypid.value != 0) {
    if (host_anypid_child_pid > 0) {
      ::kill(host_anypid_child_pid, SIGKILL);
    }
    if (host_anypid_child_pid > 0) {
      ::waitpid(host_anypid_child_pid, nullptr, 0);
    }
  }
  if (!forked_anypid.ok) {
    std::cerr << "fork anypid: error=" << forked_anypid.error << "\n";
  }
  pass &= Check(forked_anypid.ok && forked_anypid.value == 31004 &&
                    killed_anypid.ok && killed_anypid.value == 0 &&
                    reaped_anypid.ok &&
                    reaped_anypid.value == guest_anypid_child_pid &&
                    WIFSIGNALED(anypid_status) &&
                    WTERMSIG(anypid_status) == SIGKILL,
                "waitpid(-1) selects only children in the current App map");

  pid_t host_wait_child_pid = 0;
  NativeCallResult forked_wait = fork_blocked_child(&host_wait_child_pid);
  const uint32_t guest_wait_child_pid =
      static_cast<uint32_t>(forked_wait.value);
  NativeCallResult killed_wait;
  NativeCallResult waited_any;
  int wait_status = 0;
  if (forked_wait.ok && forked_wait.value > 0) {
    runtime.address_space().WriteU32(child_status_address, 0);
    killed_wait = runtime.CallAddress(
        kill_token,
        {guest_wait_child_pid, static_cast<uint64_t>(SIGKILL)});
    waited_any = runtime.CallAddress(wait_token, {child_status_address});
    runtime.address_space().ReadU32(
        child_status_address, reinterpret_cast<uint32_t*>(&wait_status));
  }
  if (!killed_wait.ok || killed_wait.value != 0) {
    if (host_wait_child_pid > 0) ::kill(host_wait_child_pid, SIGKILL);
    if (host_wait_child_pid > 0) {
      ::waitpid(host_wait_child_pid, nullptr, 0);
    }
  }
  if (!forked_wait.ok) {
    std::cerr << "fork wait: error=" << forked_wait.error << "\n";
  }
  pass &= Check(forked_wait.ok && forked_wait.value == 31005 &&
                    killed_wait.ok && killed_wait.value == 0 &&
                    waited_any.ok && waited_any.value == guest_wait_child_pid &&
                    WIFSIGNALED(wait_status) &&
                    WTERMSIG(wait_status) == SIGKILL,
                "wait() reaps only a child from the current App map");

  pid_t host_job_child_pid = 0;
  NativeCallResult forked_job = fork_blocked_child(&host_job_child_pid);
  const uint32_t guest_job_child_pid =
      static_cast<uint32_t>(forked_job.value);
  NativeCallResult job_stopped;
  NativeCallResult job_stop_reaped;
  NativeCallResult job_still_mapped;
  NativeCallResult job_continued;
  NativeCallResult job_killed;
  NativeCallResult job_final_reaped;
  int job_stop_status = 0;
  int job_final_status = 0;
  if (forked_job.ok && forked_job.value > 0) {
    job_stopped = runtime.CallAddress(
        kill_token,
        {guest_job_child_pid, static_cast<uint64_t>(SIGSTOP)});
    job_stop_reaped = runtime.CallAddress(
        waitpid_token,
        {guest_job_child_pid, child_status_address,
         static_cast<uint64_t>(WUNTRACED)});
    runtime.address_space().ReadU32(
        child_status_address, reinterpret_cast<uint32_t*>(&job_stop_status));
    job_still_mapped =
        runtime.CallAddress(kill_token, {guest_job_child_pid, 0});
    job_continued = runtime.CallAddress(
        kill_token,
        {guest_job_child_pid, static_cast<uint64_t>(SIGCONT)});
    job_killed = runtime.CallAddress(
        kill_token,
        {guest_job_child_pid, static_cast<uint64_t>(SIGKILL)});
    job_final_reaped = runtime.CallAddress(
        waitpid_token, {guest_job_child_pid, child_status_address, 0});
    runtime.address_space().ReadU32(
        child_status_address, reinterpret_cast<uint32_t*>(&job_final_status));
  }
  if (!job_killed.ok || job_killed.value != 0) {
    if (host_job_child_pid > 0) {
      ::kill(host_job_child_pid, SIGCONT);
      ::kill(host_job_child_pid, SIGKILL);
      ::waitpid(host_job_child_pid, nullptr, 0);
    }
  }
  if (!forked_job.ok) {
    std::cerr << "fork job: error=" << forked_job.error << "\n";
  }
  pass &= Check(
      forked_job.ok && forked_job.value == 31006 && job_stopped.ok &&
          job_stopped.value == 0 && job_stop_reaped.ok &&
          job_stop_reaped.value == guest_job_child_pid &&
          WIFSTOPPED(job_stop_status) &&
          WSTOPSIG(job_stop_status) == SIGSTOP && job_still_mapped.ok &&
          job_still_mapped.value == 0 && job_continued.ok &&
          job_continued.value == 0 && job_killed.ok && job_killed.value == 0 &&
          job_final_reaped.ok &&
          job_final_reaped.value == guest_job_child_pid &&
          WIFSIGNALED(job_final_status) &&
          WTERMSIG(job_final_status) == SIGKILL,
      "STOP/CONT preserves child mapping until final termination");

  const uint64_t handler = runtime.AllocateGuestMemory(0x1000, 16, &error);
  const uint64_t state = runtime.AllocateGuestMemory(0x1000, 16, &error);
  const uint64_t action = state + 0x100;
  const uint64_t blocked_set = state + 0x200;
  const uint64_t pending_set = state + 0x208;
  const uint64_t counter = state + 0x300;
  const uint64_t observed_pc = state + 0x308;
  const uint64_t observed_sp = state + 0x310;
  std::vector<uint32_t> code;
  MovWide(&code, 9, counter);
  code.push_back(0xB940012Au);  // ldr w10, [x9]
  code.push_back(0x1100054Au);  // add w10, w10, #1
  code.push_back(0xB900012Au);  // str w10, [x9]
  MovWide(&code, 10, observed_pc);
  code.push_back(0xF940DC4Bu);  // ldr x11, [x2, #440]
  code.push_back(0xF900014Bu);  // str x11, [x10]
  MovWide(&code, 10, observed_sp);
  code.push_back(0xF940D84Bu);  // ldr x11, [x2, #432]
  code.push_back(0xF900014Bu);  // str x11, [x10]
  code.push_back(0x52800000u);  // mov w0, #0
  code.push_back(0xD65F03C0u);  // ret
  runtime.address_space().Write(handler, code.data(),
                                code.size() * sizeof(uint32_t));
  runtime.address_space().WriteU32(action, 4);  // SA_SIGINFO
  runtime.address_space().WriteU64(action + 8, handler);
  runtime.address_space().WriteU64(action + 16, 0);
  runtime.address_space().WriteU64(action + 24, 0);
  NativeCallResult installed =
      runtime.CallAddress(sigaction_token, {10, action, 0});
  NativeCallResult raised = runtime.CallAddress(raise_token, {10});
  uint32_t handler_count = 0;
  uint64_t context_pc = 0;
  uint64_t context_sp = 0;
  runtime.address_space().ReadU32(counter, &handler_count);
  runtime.address_space().ReadU64(observed_pc, &context_pc);
  runtime.address_space().ReadU64(observed_sp, &context_sp);
  if (!installed.ok || installed.value != 0 || !raised.ok ||
      handler_count != 1 || context_pc == 0 || context_sp == 0) {
    std::cerr << "raise: install_ok=" << installed.ok
              << " install_value=" << installed.value
              << " raise_ok=" << raised.ok << " raise_value=" << raised.value
              << " raise_error=" << raised.error << " count=" << handler_count
              << " pc=" << context_pc << " sp=" << context_sp << "\n";
  }
  pass &= Check(installed.ok && installed.value == 0 && raised.ok &&
                    handler_count == 1 && context_pc != 0 &&
                    context_sp != 0,
                "raise executes the Guest handler with siginfo/ucontext");
  NativeCallResult process_signal =
      runtime.CallAddress(kill_token, {30001, 10});
  runtime.address_space().ReadU32(counter, &handler_count);
  pass &= Check(process_signal.ok && process_signal.value == 0 &&
                    handler_count == 2,
                "kill(self) delivers through the Guest process thread group");
  runtime.address_space().WriteU32(counter, 0);

  runtime.address_space().WriteU64(blocked_set, uint64_t{1} << 11);
  pass &= Check(runtime.CallAddress(sigaction_token, {12, action, 0}).ok,
                "second Guest signal action installed");
  NativeCallResult block_result =
      runtime.CallAddress(procmask_token, {0, blocked_set, 0});
  if (!block_result.ok || block_result.value != 0) {
    std::cerr << "block: ok=" << block_result.ok
              << " value=" << block_result.value
              << " error=" << block_result.error << "\n";
  }
  pass &= Check(block_result.ok && block_result.value == 0,
                "Guest SIGUSR2 blocked");
  runtime.CallAddress(raise_token, {12});
  runtime.address_space().ReadU32(counter, &handler_count);
  if (handler_count != 0) {
    std::cerr << "blocked raise count=" << handler_count << "\n";
  }
  pass &= Check(handler_count == 0,
                "blocked Guest signal remains pending");
  pass &= Check(runtime.CallAddress(pending_token, {pending_set, 0, 0}).ok,
                "sigpending reads the Guest thread mask");
  uint64_t pending = 0;
  runtime.address_space().ReadU64(pending_set, &pending);
  if ((pending & (uint64_t{1} << 11)) == 0) {
    std::cerr << "pending mask=0x" << std::hex << pending << std::dec << "\n";
  }
  pass &= Check((pending & (uint64_t{1} << 11)) != 0,
                "pending mask contains SIGUSR2");
  pass &= Check(runtime.CallAddress(procmask_token, {1, blocked_set, 0}).ok,
                "Guest SIGUSR2 unblocked");
  runtime.address_space().ReadU32(counter, &handler_count);
  pass &= Check(handler_count == 1,
                "unblocking delivers the pending Guest signal");
  runtime.CallAddress(procmask_token, {0, blocked_set, 0});
  runtime.CallAddress(raise_token, {12});
  runtime.address_space().ReadU32(counter, &handler_count);
  const uint64_t wait_result = state + 0x218;
  NativeCallResult waited =
      runtime.CallAddress(sigwait_token, {blocked_set, wait_result, 0});
  uint32_t waited_signal = 0;
  runtime.address_space().ReadU32(wait_result, &waited_signal);
  runtime.address_space().ReadU32(counter, &handler_count);
  pass &= Check(waited.ok && waited.value == 0 && waited_signal == 12 &&
                    handler_count == 1,
                "sigwait consumes the pending Guest signal");
  runtime.CallAddress(procmask_token, {1, blocked_set, 0});
  runtime.CallAddress(raise_token, {12});
  runtime.address_space().ReadU32(counter, &handler_count);
  pass &= Check(handler_count == 2,
                "signal delivery resumes after sigwait clears the pending state");

  runtime.CallAddress(procmask_token, {0, blocked_set, 0});
  runtime.CallAddress(raise_token, {12});
  const uint64_t info_address = state + 0x240;
  NativeCallResult waited_info =
      runtime.CallAddress(sigwaitinfo_token, {blocked_set, info_address, 0});
  uint32_t info_signal = 0;
  uint32_t info_error = 1;
  runtime.address_space().ReadU32(info_address, &info_signal);
  runtime.address_space().ReadU32(info_address + 4, &info_error);
  pass &= Check(waited_info.ok && waited_info.value == 12 &&
                    info_signal == 12 && info_error == 0,
                "sigwaitinfo writes siginfo to its result pointer");
  const uint64_t timeout_address = state + 0x280;
  runtime.address_space().WriteU64(timeout_address, 0);
  runtime.address_space().WriteU64(timeout_address + 8, 1000000);
  NativeCallResult timed_out = runtime.CallAddress(
      sigtimedwait_token, {blocked_set, info_address, timeout_address});
  pass &= Check(timed_out.ok && timed_out.value == UINT64_MAX,
                "sigtimedwait returns -1 when its timespec expires");
  runtime.CallAddress(procmask_token, {1, blocked_set, 0});

  const uint64_t fault_handler = state + 0x500;
  const uint64_t fault_counter = state + 0x600;
  std::vector<uint32_t> fault_code;
  MovWide(&fault_code, 9, fault_counter);
  fault_code.push_back(0xB940012Au);  // ldr w10, [x9]
  fault_code.push_back(0x1100054Au);  // add w10, w10, #1
  fault_code.push_back(0xB900012Au);  // str w10, [x9]
  fault_code.push_back(0xF940DC4Au);  // ldr x10, [x2, #440]
  fault_code.push_back(0x9100114Au);  // add x10, x10, #4
  fault_code.push_back(0xF900DC4Au);  // str x10, [x2, #440]
  fault_code.push_back(0xD65F03C0u);  // ret
  runtime.address_space().Write(fault_handler, fault_code.data(),
                                fault_code.size() * sizeof(uint32_t));
  runtime.address_space().WriteU32(action, 4);
  runtime.address_space().WriteU64(action + 8, fault_handler);
  pass &= Check(runtime.CallAddress(sigaction_token, {4, action, 0}).ok,
                "Guest SIGILL action installed");
  const uint64_t fault_program = state + 0x700;
  const uint32_t fault_words[] = {
      0x00000000u,  // undefined instruction
      0x528000E0u,  // mov w0, #7
      0xD65F03C0u,  // ret
  };
  runtime.address_space().Write(fault_program, fault_words,
                                sizeof(fault_words));
  NativeCallResult recovered = runtime.CallAddress(fault_program, {});
  uint32_t fault_count = 0;
  runtime.address_space().ReadU32(fault_counter, &fault_count);
  pass &= Check(recovered.ok && recovered.value == 7 && fault_count == 1,
                "SIGILL handler rewrites ucontext PC and resumes Guest");

  const uint64_t segv_handler = state + 0x800;
  const uint64_t segv_counter = state + 0x900;
  const uint64_t segv_address = state + 0x908;
  const uint64_t segv_code = state + 0x910;
  std::vector<uint32_t> segv_code_words;
  MovWide(&segv_code_words, 9, segv_counter);
  segv_code_words.push_back(0xB940012Au);  // ldr w10, [x9]
  segv_code_words.push_back(0x1100054Au);  // add w10, w10, #1
  segv_code_words.push_back(0xB900012Au);  // str w10, [x9]
  segv_code_words.push_back(0xF940082Bu);  // ldr x11, [x1, #16]
  MovWide(&segv_code_words, 10, segv_address);
  segv_code_words.push_back(0xF900014Bu);  // str x11, [x10]
  segv_code_words.push_back(0xB940082Bu);  // ldr w11, [x1, #8]
  MovWide(&segv_code_words, 10, segv_code);
  segv_code_words.push_back(0xB900014Bu);  // str w11, [x10]
  segv_code_words.push_back(0xF940DC4Au);  // ldr x10, [x2, #440]
  segv_code_words.push_back(0x9100114Au);  // add x10, x10, #4
  segv_code_words.push_back(0xF900DC4Au);  // str x10, [x2, #440]
  segv_code_words.push_back(0xD65F03C0u);  // ret
  runtime.address_space().Write(segv_handler, segv_code_words.data(),
                                segv_code_words.size() * sizeof(uint32_t));
  runtime.address_space().WriteU32(action, 4);
  runtime.address_space().WriteU64(action + 8, segv_handler);
  pass &= Check(runtime.CallAddress(sigaction_token, {11, action, 0}).ok,
                "Guest SIGSEGV action installed");
  const uint64_t segv_program = state + 0x980;
  std::vector<uint32_t> segv_program_words;
  MovWide(&segv_program_words, 9, 0x12345000);
  segv_program_words.push_back(0xB940012Au);  // ldr w10, [x9]
  segv_program_words.push_back(0x52800120u);  // mov w0, #9
  segv_program_words.push_back(0xD65F03C0u);  // ret
  runtime.address_space().Write(segv_program, segv_program_words.data(),
                                segv_program_words.size() * sizeof(uint32_t));
  NativeCallResult segv_recovered = runtime.CallAddress(segv_program, {});
  uint32_t segv_count = 0;
  uint64_t segv_fault_address = 0;
  uint32_t segv_fault_code = 0;
  runtime.address_space().ReadU32(segv_counter, &segv_count);
  runtime.address_space().ReadU64(segv_address, &segv_fault_address);
  runtime.address_space().ReadU32(segv_code, &segv_fault_code);
  if (!segv_recovered.ok || segv_recovered.value != 9 || segv_count != 1 ||
      segv_fault_address != 0x12345000 || segv_fault_code != 1) {
    std::cerr << "SIGSEGV recover: ok=" << segv_recovered.ok
              << " value=" << segv_recovered.value
              << " error=" << segv_recovered.error << " count=" << segv_count
              << " address=0x" << std::hex << segv_fault_address
              << " code=" << std::dec << segv_fault_code << "\n";
  }
  pass &= Check(segv_recovered.ok && segv_recovered.value == 9 &&
                    segv_count == 1 && segv_fault_address == 0x12345000 &&
                    segv_fault_code == 1,
                "data access faults carry SIGSEGV si_addr/si_code and recover");
  void* readonly_memory = runtime.address_space().Reserve(
      0x1000, PROT_READ, "signal-readonly-probe", &error);
  pass &= Check(readonly_memory != nullptr,
                error.empty() ? "read-only fault probe mapped" : error);
  if (readonly_memory == nullptr) return 1;
  runtime.address_space().WriteU32(segv_counter, 0);
  runtime.address_space().WriteU64(segv_address, 0);
  runtime.address_space().WriteU32(segv_code, 0);
  const uint64_t permission_program = state + 0x9c0;
  std::vector<uint32_t> permission_program_words;
  MovWide(&permission_program_words, 9,
          reinterpret_cast<uintptr_t>(readonly_memory));
  permission_program_words.push_back(0xB900013Fu);  // str wzr, [x9]
  permission_program_words.push_back(0x52800140u);  // mov w0, #10
  permission_program_words.push_back(0xD65F03C0u);  // ret
  runtime.address_space().Write(permission_program,
                                permission_program_words.data(),
                                permission_program_words.size() *
                                    sizeof(uint32_t));
  NativeCallResult permission_recovered =
      runtime.CallAddress(permission_program, {});
  runtime.address_space().ReadU32(segv_counter, &segv_count);
  runtime.address_space().ReadU64(segv_address, &segv_fault_address);
  runtime.address_space().ReadU32(segv_code, &segv_fault_code);
  pass &= Check(permission_recovered.ok && permission_recovered.value == 10 &&
                    segv_count == 1 &&
                    segv_fault_address ==
                        reinterpret_cast<uintptr_t>(readonly_memory) &&
                    segv_fault_code == 2,
                "read-only writes report SIGSEGV SEGV_ACCERR");
  runtime.address_space().WriteU32(segv_counter, 0);
  runtime.address_space().WriteU64(segv_address, 0);
  runtime.address_space().WriteU32(segv_code, 0);
  runtime.address_space().WriteU32(action, 4);
  runtime.address_space().WriteU64(action + 8, segv_handler);
  pass &= Check(runtime.CallAddress(sigaction_token, {5, action, 0}).ok,
                "Guest SIGTRAP action installed");
  const uint64_t trap_program = state + 0xa00;
  const uint32_t trap_words[] = {
      0xD4200000u,  // brk #0
      0x52800160u,  // mov w0, #11
      0xD65F03C0u,  // ret
  };
  runtime.address_space().Write(trap_program, trap_words,
                                sizeof(trap_words));
  NativeCallResult trap_recovered = runtime.CallAddress(trap_program, {});
  runtime.address_space().ReadU32(segv_counter, &segv_count);
  runtime.address_space().ReadU64(segv_address, &segv_fault_address);
  runtime.address_space().ReadU32(segv_code, &segv_fault_code);
  pass &= Check(trap_recovered.ok && trap_recovered.value == 11 &&
                    segv_count == 1 && segv_fault_address == trap_program &&
                    segv_fault_code == 1,
                "BRK reports SIGTRAP TRAP_BRKPT and resumes after the trap");

  runtime.address_space().WriteU32(segv_counter, 0);
  runtime.address_space().WriteU64(segv_address, 0);
  runtime.address_space().WriteU32(segv_code, 0);
  runtime.address_space().WriteU32(action, 4);
  runtime.address_space().WriteU64(action + 8, segv_handler);
  pass &= Check(runtime.CallAddress(sigaction_token, {7, action, 0}).ok,
                "Guest SIGBUS action installed");
  const uint64_t bus_program = state + 0xb00;
  const uint64_t misaligned_word = ((state + 0xc00) & ~uint64_t{7}) + 2;
  std::vector<uint32_t> bus_words;
  MovWide(&bus_words, 9, misaligned_word);
  bus_words.push_back(0x885F7D20u);  // ldxr w0, [x9]
  bus_words.push_back(0x528001A0u);  // mov w0, #13
  bus_words.push_back(0xD65F03C0u);
  runtime.address_space().Write(bus_program, bus_words.data(),
                                bus_words.size() * sizeof(uint32_t));
  NativeCallResult bus_recovered = runtime.CallAddress(bus_program, {});
  runtime.address_space().ReadU32(segv_counter, &segv_count);
  runtime.address_space().ReadU64(segv_address, &segv_fault_address);
  runtime.address_space().ReadU32(segv_code, &segv_fault_code);
  if (!bus_recovered.ok || bus_recovered.value != 13 || segv_count != 1 ||
      segv_fault_address != misaligned_word || segv_fault_code != 1) {
    std::cerr << "SIGBUS recover: ok=" << bus_recovered.ok
              << " value=" << bus_recovered.value
              << " error=" << bus_recovered.error << " count=" << segv_count
              << " address=0x" << std::hex << segv_fault_address
              << " code=" << std::dec << segv_fault_code << "\n";
  }
  pass &= Check(bus_recovered.ok && bus_recovered.value == 13 &&
                    segv_count == 1 &&
                    segv_fault_address == misaligned_word &&
                    segv_fault_code == 1,
                "unaligned exclusive access reports SIGBUS BUS_ADRALN");

  runtime.address_space().WriteU32(segv_counter, 0);
  runtime.address_space().WriteU64(segv_address, 0);
  runtime.address_space().WriteU32(segv_code, 0);
  pass &= Check(runtime.CallAddress(sigaction_token, {8, action, 0}).ok,
                "Guest SIGFPE action installed");
  const uint64_t fpe_program = state + 0xd00;
  std::vector<uint32_t> fpe_words;
  MovWide(&fpe_words, 1, 0x7FF8000000000000ULL);
  fpe_words.push_back(0x9E670021u);  // fmov d1, x1
  fpe_words.push_back(0xD2802000u);  // mov x0, #0x100
  fpe_words.push_back(0xD51B4400u);  // msr fpcr, x0
  fpe_words.push_back(0x9E780020u);  // fcvtzs x0, d1
  fpe_words.push_back(0x528001C0u);  // mov w0, #14
  fpe_words.push_back(0xD65F03C0u);
  runtime.address_space().Write(fpe_program, fpe_words.data(),
                                fpe_words.size() * sizeof(uint32_t));
  NativeCallResult fpe_recovered = runtime.CallAddress(fpe_program, {});
  runtime.address_space().ReadU32(segv_counter, &segv_count);
  runtime.address_space().ReadU32(segv_code, &segv_fault_code);
  if (!fpe_recovered.ok || fpe_recovered.value != 14 || segv_count != 1 ||
      segv_fault_code != 7) {
    std::cerr << "SIGFPE recover: ok=" << fpe_recovered.ok
              << " value=" << fpe_recovered.value
              << " error=" << fpe_recovered.error << " count=" << segv_count
              << " code=" << segv_fault_code << "\n";
  }
  pass &= Check(fpe_recovered.ok && fpe_recovered.value == 14 &&
                    segv_count == 1 && segv_fault_code == 7,
                "enabled FP invalid operation reports SIGFPE FPE_FLTINV");

  runtime.address_space().WriteU32(action, 4);
  runtime.address_space().WriteU64(action + 8, handler);
  pass &= Check(runtime.CallAddress(sigaction_token, {14, action, 0}).ok,
                "Guest SIGALRM action installed");
  const uint64_t timer_value = state + 0x680;
  runtime.address_space().WriteU64(timer_value, 0);
  runtime.address_space().WriteU64(timer_value + 8, 0);
  runtime.address_space().WriteU64(timer_value + 16, 0);
  runtime.address_space().WriteU64(timer_value + 24, 5000);
  runtime.address_space().WriteU32(counter, 0);
  NativeCallResult timer_set =
      runtime.CallAddress(setitimer_token, {0, timer_value, 0});
  NativeCallResult suspended_alarm =
      runtime.CallAddress(sigsuspend_token, {blocked_set});
  runtime.address_space().ReadU32(counter, &handler_count);
  pass &= Check(timer_set.ok && timer_set.value == 0 &&
                    suspended_alarm.ok &&
                    suspended_alarm.value == UINT64_MAX &&
                    handler_count == 1,
                "sigsuspend restores handler delivery and returns EINTR");
  runtime.address_space().WriteU32(counter, 0);
  timer_set =
      runtime.CallAddress(setitimer_token, {0, timer_value, 0});
  const uint64_t timer_loop = state + 0x700;
  std::vector<uint32_t> timer_code;
  MovWide(&timer_code, 10, counter);
  timer_code.push_back(0xB9400149u);  // ldr w9, [x10]
  timer_code.push_back(0x35000049u);  // cbnz w9, +8
  timer_code.push_back(0x17FFFFFEu);  // b -8
  timer_code.push_back(0xD65F03C0u);  // ret
  runtime.address_space().Write(timer_loop, timer_code.data(),
                                timer_code.size() * sizeof(uint32_t));
  NativeCallResult timer_wait = runtime.CallAddress(timer_loop, {});
  runtime.address_space().ReadU32(counter, &handler_count);
  pass &= Check(timer_set.ok && timer_set.value == 0 && timer_wait.ok &&
                    handler_count == 1,
                "setitimer posts SIGALRM at a Guest instruction boundary");

  GuestNativeRuntime stop_runtime;
  std::string stop_error;
  bool stop_ready = stop_runtime.PrepareJniShell(&stop_error);
  stop_runtime.SetProcessIdentity("com.dexvm.stop-test", "/tmp", 50001, 10000,
                                  20003);
  uint64_t stop_kill_token = 0;
  stop_ready &= stop_runtime.FindExternalSymbol("kill", &stop_kill_token);
  const uint64_t stop_program =
      stop_runtime.AllocateGuestMemory(0x1000, 16, &stop_error);
  std::vector<uint32_t> stop_code;
  stop_code.push_back(0x910003D3u);  // mov x19, x30
  MovWide(&stop_code, 16, stop_kill_token);
  MovWide(&stop_code, 0, 50001);
  MovWide(&stop_code, 1, 19);  // Android/Linux SIGSTOP
  stop_code.push_back(0xD63F0200u);  // blr x16
  stop_code.push_back(0x528000E0u);  // mov w0, #7
  stop_code.push_back(0x9100027Eu);  // mov x30, x19
  stop_code.push_back(0xD65F03C0u);  // ret
  stop_ready &=
      stop_program != 0 &&
      stop_runtime.address_space().Write(
          stop_program, stop_code.data(),
          stop_code.size() * sizeof(uint32_t));
  std::atomic<bool> resumed{false};
  std::thread resume_thread([&] {
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    resumed.store(stop_runtime.SendProcessSignal(18),  // Android/Linux SIGCONT
                  std::memory_order_release);
  });
  const auto stop_started = std::chrono::steady_clock::now();
  NativeCallResult stopped_call =
      stop_ready ? stop_runtime.CallAddress(stop_program, {})
                 : NativeCallResult{};
  const auto stop_elapsed = std::chrono::steady_clock::now() - stop_started;
  resume_thread.join();
  if (!stop_ready || !stopped_call.ok || stopped_call.value != 7 ||
      !resumed.load(std::memory_order_acquire) ||
      stop_elapsed < std::chrono::milliseconds(40)) {
    std::cerr << "stop: ready=" << stop_ready
              << " ok=" << stopped_call.ok
              << " value=" << stopped_call.value
              << " error=" << stopped_call.error
              << " resumed=" << resumed.load(std::memory_order_acquire)
              << " elapsed_ms="
              << std::chrono::duration_cast<std::chrono::milliseconds>(
                     stop_elapsed)
                     .count()
              << "\n";
  }
  pass &= Check(stop_ready && stopped_call.ok && stopped_call.value == 7 &&
                    resumed.load(std::memory_order_acquire) &&
                    stop_elapsed >= std::chrono::milliseconds(40),
                "SIGSTOP pauses the Guest thread group until SIGCONT");

  GuestNativeRuntime kill_runtime;
  std::string kill_error;
  bool kill_ready =
      kill_runtime.PrepareJniShell(&kill_error);
  kill_runtime.SetProcessIdentity("com.dexvm.kill-test", "/tmp", 40001, 10000,
                                  20002);
  uint64_t kill_self_token = 0;
  kill_ready &=
      kill_runtime.FindExternalSymbol("kill", &kill_self_token);
  NativeCallResult killed_process =
      kill_ready ? kill_runtime.CallAddress(
                       kill_self_token,
                       {40001, static_cast<uint64_t>(SIGKILL)})
                 : NativeCallResult{};
  pass &= Check(
      kill_ready && killed_process.ok &&
          killed_process.termination == A64CallTermination::kExited,
      "SIGKILL terminates the Guest thread group without running handlers");
  return pass ? 0 : 1;
}
