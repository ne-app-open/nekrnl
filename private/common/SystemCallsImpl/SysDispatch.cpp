// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026, Amlal El Mahrouss (amlal@nekernel.org)
// Licensed under the Apache License, Version 2.0 (see LICENSE file)
// Official repository: https://github.com/ne-app-open/nekrnl

#include <common/SystemCallsImpl/SysCalls.h>
#include <KernelKit/HeapMgr.h>

using namespace ::Ne::Kernel;

/////////////////////////////////////////////////////////////////////////////////////
// Result slots
/////////////////////////////////////////////////////////////////////////////////////

#define kSysResultSlotSz (16U)
#define kSysResultSlotCnt (64U)

/// @brief User-readable arena, allocated by rt_install_system_calls.
STATIC UInt8* kSysResultArena = nullptr;

/// @brief Used until the arena is allocated, or if allocation failed.
STATIC UInt8 ALIGN(16) kSysResultFallback[kSysResultSlotSz * kSysResultSlotCnt];

STATIC SizeT kSysResultCursor = 0UL;

namespace Ne::Kernel::SysCalls {
UInt64 sys_hash_64(const Char* name) {
  return ke_hash_64(name);
}

VoidPtr sys_result_slot() {
  UInt8* arena = kSysResultArena ? kSysResultArena : kSysResultFallback;
  UInt8* slot  = arena + (kSysResultCursor % kSysResultSlotCnt) * kSysResultSlotSz;

  ++kSysResultCursor;

  rt_set_memory(slot, 0, kSysResultSlotSz);
  return slot;
}

Bool sys_register(const Char* name, rt_syscall_proc proc) {
  if (!name || !proc) return NO;

  const UInt64 hash = sys_hash_64(name);

  for (SizeT i = 0UL; i < kMaxDispatchCallCount; ++i) {
    if (kSysCalls[i].fHooked && kSysCalls[i].fHash == hash) {
      kSysCalls[i].fProc = proc;
      return YES;
    }
  }

  return ke_install_syscall(name, proc) >= 0;
}
} // namespace Ne::Kernel::SysCalls

/// @brief Installs every libSystem handler, called once from hal_real_init.
EXTERN_C Void rt_install_system_calls(Void) {
  using namespace ::Ne::Kernel::SysCalls;

  if (!kSysResultArena)
    kSysResultArena =
        static_cast<UInt8*>(mm_alloc_ptr(kSysResultSlotSz * kSysResultSlotCnt, YES, YES));

  sys_install_file_calls();
  sys_install_mem_calls();
  sys_install_proc_calls();
  sys_install_misc_calls();
}

// EOF
