// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026, Amlal El Mahrouss (amlal@nekernel.org)
// Licensed under the Apache License, Version 2.0 (see LICENSE file)
// Official repository: https://github.com/ne-app-open/nekrnl

#include <KernelKit/CodeMgr.h>
#include <KernelKit/PE32CodeMgr.h>
#include <KernelKit/UserProcessScheduler.h>
#include <common/SystemCallsImpl/SysCalls.h>

using namespace ::Ne::Kernel;
using namespace ::Ne::Kernel::SysCalls;

/////////////////////////////////////////////////////////////////////////////////////
// Helpers
/////////////////////////////////////////////////////////////////////////////////////

/// @brief Name given to threads created without one.
#define kSysDefaultThreadName "UserThread"

/// @brief Maximum number of dylibs opened through LdrOpenDylibHandle at once.
#define kSysMaxDylibs (32U)

/// @brief Loaders handed out to user mode, so handles can be validated before use.
STATIC PE32Loader* kSysDylibs[kSysMaxDylibs] = {nullptr};

/// @note Threads are user processes of the current team. A ThreadRef is (pid + 1), so that pid 0
/// does not encode to nullptr.
STATIC VoidPtr sys_pid_to_thread(ProcessID pid) {
  return reinterpret_cast<VoidPtr>(static_cast<UIntPtr>(pid + 1));
}

STATIC ProcessID sys_thread_to_pid(VoidPtr thread) {
  return static_cast<ProcessID>(reinterpret_cast<UIntPtr>(thread)) - 1;
}

/// @brief Looks up a live process slot in the current team.
/// @return nullptr if pid is out of range or the slot is unused.
STATIC UserProcess* sys_get_process(ProcessID pid) {
  if (pid < 0 || pid >= static_cast<ProcessID>(kCPSProcessLimitPerTeam)) return nullptr;

  UserProcess& process = UserProcessScheduler::The().TheCurrentTeam().AsArray()[pid];
  if (process.Status == ProcessStatusKind::kInvalid) return nullptr;

  return &process;
}

/// @brief The live slot of the calling process (TheCurrentProcess() is a copy).
STATIC UserProcess* sys_current_process() {
  return sys_get_process(UserProcessScheduler::The().TheCurrentProcess().ProcessId);
}

STATIC Bool sys_is_process_done(const UserProcess& process) {
  return process.Status == ProcessStatusKind::kKilled ||
         process.Status == ProcessStatusKind::kFrozen ||
         process.Status == ProcessStatusKind::kFinished;
}

STATIC Bool sys_is_affinity(Int32 value) {
  switch (static_cast<AffinityKind>(value)) {
  case AffinityKind::kUltraHigh:
  case AffinityKind::kVeryHigh:
  case AffinityKind::kHigh:
  case AffinityKind::kStandard:
  case AffinityKind::kLowUsage:
  case AffinityKind::kVeryLowUsage:
    return YES;
  default:
    return NO;
  }
}

STATIC Bool sys_is_dylib(PE32Loader* loader) {
  if (!loader) return NO;

  for (SizeT i = 0UL; i < kSysMaxDylibs; ++i) {
    if (kSysDylibs[i] == loader) return YES;
  }

  return NO;
}

/////////////////////////////////////////////////////////////////////////////////////
// Processes
/////////////////////////////////////////////////////////////////////////////////////

/// @note RtlSpawnProcess(path, argv, envp): argv/envp are not forwarded, the loader has no
/// argument block yet. On success the blob belongs to the process (see ldr_pe_spawn) and the
/// image stays mapped, so the loader itself is no longer needed.
SYS_HANDLER(sys_rtl_spawn_process) {
  const Char* path = static_cast<const Char*>(a1);
  if (!path || !*path) return sys_ret<UIntPtr>(static_cast<UIntPtr>(kCPSInvalidPID));

  PE32Loader* loader = new PE32Loader(path);

  if (!loader || !loader->IsLoaded()) {
    delete loader;

    err_global_get() = kErrorExecutable;
    return sys_ret<UIntPtr>(static_cast<UIntPtr>(kCPSInvalidPID));
  }

  ProcessID pid = rtl_create_user_process(*loader, UserProcess::ExecutableKind::kExecutableKind);

  delete loader;

  if (pid == kCPSInvalidPID) return sys_ret<UIntPtr>(static_cast<UIntPtr>(kCPSInvalidPID));

  return sys_ret<UIntPtr>(static_cast<UIntPtr>(pid));
}

SYS_HANDLER(sys_rtl_exit_current_process) {
  if (UserProcess* process = sys_current_process(); process) process->Exit(kErrorSuccess);

  return nullptr;
}

/// @note RtlExitProcess(pid, &exit_code): pid is passed by value.
SYS_HANDLER(sys_rtl_exit_process) {
  if (!a2) return sys_ret<Bool>(NO);

  UserProcess* process = sys_get_process(static_cast<ProcessID>(reinterpret_cast<UIntPtr>(a1)));

  if (!process) return sys_ret<Bool>(NO);

  process->Exit(static_cast<Int32>(SYS_ARG(UIntPtr, a2)));
  return sys_ret<Bool>(YES);
}

/// @note RtlSpawnIB(&pid): TIB/GIB creation is not exposed by the scheduler yet.
/// Returns > 0 on error, as RtlSpawnIB documents.
SYS_HANDLER(sys_rtl_spawn_ib) {
  if (!a1 || !sys_get_process(SYS_ARG(ProcessID, a1)))
    return sys_ret<UInt32>(static_cast<UInt32>(kErrorInvalidData));

  return sys_ret<UInt32>(static_cast<UInt32>(kErrorUnimplemented));
}

/////////////////////////////////////////////////////////////////////////////////////
// Threads
/////////////////////////////////////////////////////////////////////////////////////

/// @note ThrCreateThread(name, procedure, {&argc, args, &flags}): arguments are not forwarded,
/// rtl_create_user_process starts the procedure without parameters.
SYS_HANDLER(sys_thr_create_thread) {
  if (!a2) return nullptr;

  const Char* name =
      a1 && *static_cast<const Char*>(a1) ? static_cast<const Char*>(a1) : kSysDefaultThreadName;

  ProcessID pid = rtl_create_user_process(reinterpret_cast<rtl_start_kind>(a2), name);
  if (pid < 0) return nullptr;

  return sys_pid_to_thread(pid);
}

SYS_HANDLER(sys_thr_current_thread) {
  return sys_pid_to_thread(UserProcessScheduler::The().TheCurrentProcess().ProcessId);
}

/// @note ThrJoinThread(&thread): non-blocking, returns the exit code once the thread is done.
SYS_HANDLER(sys_thr_join_thread) {
  if (!a1) return sys_ret<Int32>(-kErrorInvalidData);

  UserProcess* process = sys_get_process(sys_thread_to_pid(SYS_ARG(VoidPtr, a1)));

  if (!process) return sys_ret<Int32>(-kErrorInvalidData);
  if (!sys_is_process_done(*process)) return sys_ret<Int32>(-kErrorUnavailable);

  return sys_ret<Int32>(process->GetExitCode());
}

/// @note ThrYieldThread(&thread): the scheduler preempts on its own timer, nothing to request.
SYS_HANDLER(sys_thr_yield_thread) {
  if (!a1) return sys_ret<Int32>(-kErrorInvalidData);
  if (!sys_get_process(sys_thread_to_pid(SYS_ARG(VoidPtr, a1))))
    return sys_ret<Int32>(-kErrorInvalidData);

  return sys_ret<Int32>(kErrorSuccess);
}

/// @note ThrDetachThread(&thread): threads hold no join state, detaching only validates.
SYS_HANDLER(sys_thr_detach_thread) {
  if (!a1) return sys_ret<Int32>(-kErrorInvalidData);
  if (!sys_get_process(sys_thread_to_pid(SYS_ARG(VoidPtr, a1))))
    return sys_ret<Int32>(-kErrorInvalidData);

  return sys_ret<Int32>(kErrorSuccess);
}

/// @note ThrExitCurrentThread(&code).
SYS_HANDLER(sys_thr_exit_current_thread) {
  if (!a1) return sys_ret<Int32>(-kErrorInvalidData);

  UserProcess* process = sys_current_process();
  if (!process) return sys_ret<Int32>(-kErrorProcessFault);

  process->Exit(SYS_ARG(Int32, a1));
  return sys_ret<Int32>(kErrorSuccess);
}

/// @note ThrExitMainThread(code): code is passed by value. The calling thread is its own main
/// thread, so this exits it.
SYS_HANDLER(sys_thr_exit_main_thread) {
  UserProcess* process = sys_current_process();
  if (!process) return sys_ret<Int32>(-kErrorProcessFault);

  process->Exit(static_cast<Int32>(reinterpret_cast<UIntPtr>(a1)));
  return sys_ret<Int32>(kErrorSuccess);
}

/// @note ThrExitThread(thread, &code): thread is passed by value.
SYS_HANDLER(sys_thr_exit_thread) {
  if (!a1 || !a2) return sys_ret<Int32>(-kErrorInvalidData);

  UserProcess* process = sys_get_process(sys_thread_to_pid(a1));
  if (!process) return sys_ret<Int32>(-kErrorInvalidData);

  process->Exit(SYS_ARG(Int32, a2));
  return sys_ret<Int32>(kErrorSuccess);
}

/////////////////////////////////////////////////////////////////////////////////////
// Scheduler
/////////////////////////////////////////////////////////////////////////////////////

SYS_HANDLER(sys_sched_get_current_process_id) {
  return sys_ret<UIntPtr>(
      static_cast<UIntPtr>(UserProcessScheduler::The().TheCurrentProcess().ProcessId));
}

/// @note SchedGetAffinity(&pid, out_affinity)
SYS_HANDLER(sys_sched_get_affinity) {
  if (!a1 || !a2) return sys_ret<Int32>(-kErrorInvalidData);

  UserProcess* process = sys_get_process(SYS_ARG(ProcessID, a1));
  if (!process) return sys_ret<Int32>(-kErrorInvalidData);

  SYS_ARG(Int32, a2) = static_cast<Int32>(process->Affinity);
  return sys_ret<Int32>(kErrorSuccess);
}

/// @note SchedSetAffinity(&pid, &req, in_affinity): req is reserved and ignored.
SYS_HANDLER(sys_sched_set_affinity) {
  if (!a1 || !a3) return sys_ret<Int32>(-kErrorInvalidData);

  UserProcess* process = sys_get_process(SYS_ARG(ProcessID, a1));
  if (!process) return sys_ret<Int32>(-kErrorInvalidData);

  const Int32 affinity = SYS_ARG(Int32, a3);
  if (!sys_is_affinity(affinity)) return sys_ret<Int32>(-kErrorInvalidData);

  process->Affinity = static_cast<AffinityKind>(affinity);
  return sys_ret<Int32>(kErrorSuccess);
}

/// @note SchedFireSignal(&pid, &signal): the scheduler delivers it on the next switch.
SYS_HANDLER(sys_sched_fire_signal) {
  if (!a1 || !a2) return sys_ret<Int32>(-kErrorInvalidData);

  UserProcess* process = sys_get_process(SYS_ARG(ProcessID, a1));
  if (!process) return sys_ret<Int32>(-kErrorInvalidData);

  process->Signal.SignalID  = static_cast<UIntPtr>(SYS_ARG(Int32, a2));
  process->Signal.SignalArg = 0;
  process->Signal.Status    = process->Status;

  return sys_ret<Int32>(kErrorSuccess);
}

/// @note cross-process memory access needs the target's page tables mapped, not supported yet.
SYS_HANDLER(sys_sched_read_memory) {
  if (!a1 || !sys_get_process(SYS_ARG(ProcessID, a1))) return sys_ret<Int32>(-kErrorInvalidData);

  return sys_ret<Int32>(kErrorUnimplemented);
}

SYS_HANDLER(sys_sched_write_memory) {
  if (!a1 || !sys_get_process(SYS_ARG(ProcessID, a1))) return sys_ret<Int32>(-kErrorInvalidData);

  return sys_ret<Int32>(kErrorUnimplemented);
}

/////////////////////////////////////////////////////////////////////////////////////
// Dynamic loader
/////////////////////////////////////////////////////////////////////////////////////

/// @note LdrOpenDylibHandle(&path, &drive_letter): both are passed by address, the drive letter
/// is ignored. Returns a slot holding the handle.
SYS_HANDLER(sys_ldr_open_dylib_handle) {
  if (!a1) return sys_ret<VoidPtr>(nullptr);

  const Char* path = SYS_ARG(const Char*, a1);
  if (!path || !*path) return sys_ret<VoidPtr>(nullptr);

  SizeT free_slot = kSysMaxDylibs;

  for (SizeT i = 0UL; i < kSysMaxDylibs; ++i) {
    if (!kSysDylibs[i]) {
      free_slot = i;
      break;
    }
  }

  if (free_slot == kSysMaxDylibs) {
    err_global_get() = kErrorUnavailable;
    return sys_ret<VoidPtr>(nullptr);
  }

  PE32Loader* loader = new PE32Loader(path);

  if (!loader || !loader->IsLoaded()) {
    delete loader;

    err_global_get() = kErrorExecutableLib;
    return sys_ret<VoidPtr>(nullptr);
  }

  kSysDylibs[free_slot] = loader;
  return sys_ret<VoidPtr>(loader);
}

/// @note LdrGetDylibSymbolFromHandle(&symbol, &handle). Returns a slot holding the symbol.
SYS_HANDLER(sys_ldr_get_dylib_symbol) {
  if (!a1 || !a2) return sys_ret<VoidPtr>(nullptr);

  const Char* symbol = SYS_ARG(const Char*, a1);
  auto        loader = static_cast<PE32Loader*>(SYS_ARG(VoidPtr, a2));

  if (!symbol || !*symbol || !sys_is_dylib(loader)) return sys_ret<VoidPtr>(nullptr);

  auto result = loader->FindSymbol(symbol, kPETypeText);
  if (!result) return sys_ret<VoidPtr>(nullptr);

  return sys_ret<VoidPtr>(result.Leak().Leak());
}

/// @note LdrCloseDylibHandle(&user_handle_ptr): user_handle_ptr points at the caller's handle,
/// which is cleared on success.
SYS_HANDLER(sys_ldr_close_dylib_handle) {
  if (!a1) return sys_ret<Int32>(-kErrorInvalidData);

  VoidPtr* user_handle = SYS_ARG(VoidPtr*, a1);
  if (!user_handle) return sys_ret<Int32>(-kErrorInvalidData);

  auto loader = static_cast<PE32Loader*>(*user_handle);

  for (SizeT i = 0UL; i < kSysMaxDylibs; ++i) {
    if (kSysDylibs[i] && kSysDylibs[i] == loader) {
      kSysDylibs[i] = nullptr;
      delete loader;

      *user_handle = nullptr;
      return sys_ret<Int32>(kErrorSuccess);
    }
  }

  return sys_ret<Int32>(-kErrorInvalidData);
}

/////////////////////////////////////////////////////////////////////////////////////
// Registration
/////////////////////////////////////////////////////////////////////////////////////

namespace Ne::Kernel::SysCalls {
Void sys_install_proc_calls() {
  sys_register("RtlSpawnProcess", sys_rtl_spawn_process);
  sys_register("RtlExitCurrentProcess", sys_rtl_exit_current_process);
  sys_register("RtlExitProcess", sys_rtl_exit_process);
  sys_register("RtlSpawnIB", sys_rtl_spawn_ib);

  sys_register("ThrCreateThread", sys_thr_create_thread);
  sys_register("ThrCurrentThread", sys_thr_current_thread);
  sys_register("ThrJoinThread", sys_thr_join_thread);
  sys_register("ThrYieldThread", sys_thr_yield_thread);
  sys_register("ThrDetachThread", sys_thr_detach_thread);
  sys_register("ThrExitCurrentThread", sys_thr_exit_current_thread);
  sys_register("ThrExitMainThread", sys_thr_exit_main_thread);
  sys_register("ThrExitThread", sys_thr_exit_thread);

  sys_register("SchedGetCurrentProcessID", sys_sched_get_current_process_id);
  sys_register("SchedGetAffinity", sys_sched_get_affinity);
  sys_register("SchedSetAffinity", sys_sched_set_affinity);
  sys_register("SchedFireSignal", sys_sched_fire_signal);
  sys_register("SchedReadMemory", sys_sched_read_memory);
  sys_register("SchedWriteMemory", sys_sched_write_memory);

  sys_register("LdrOpenDylibHandle", sys_ldr_open_dylib_handle);
  sys_register("LdrGetDylibSymbolFromHandle", sys_ldr_get_dylib_symbol);
  sys_register("LdrCloseDylibHandle", sys_ldr_close_dylib_handle);
}
} // namespace Ne::Kernel::SysCalls

// EOF
