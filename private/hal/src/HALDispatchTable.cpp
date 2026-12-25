// SPDX-License-Identifier: Apache-2.0
// Copyright 2026, Amlal El Mahrouss (amlal@nekernel.org)
// Licensed under the Apache License, Version 2.0 (see LICENSE file)
// Official repository: https://github.com/ne-app-eu/krnl

#include <ArchKit/ArchKit.h>
#include <hal/HAL/HAL.h>

#ifndef kNeInvalidEntry
#define kNeInvalidEntry (-1)
#endif

STATIC Ne::Kernel::Array<HAL_DISPATCH_ENTRY, kMaxDispatchCallCount> kDispatchCalls;

EXTERN_C Ne::Kernel::SSizeT hali_install_dispatch(const Ne::Kernel::Char* name,
                                                  rt_syscall_proc         proc) {
  if (!name || *name == 0) return kNeInvalidEntry;
  if (!proc) return kNeInvalidEntry;

  auto hash = ke_hash_64(name);
  MUST_PASS(hash != 0);

  STATIC std::atomic_flag kLocked = ATOMIC_FLAG_INIT;
  while (kLocked.test_and_set(std::memory_order_acquire));

  for (Ne::Kernel::SizeT i = 0UL; i < kMaxDispatchCallCount; ++i) {
    if (kDispatchCalls[i].fHooked) continue;

    kDispatchCalls[i].fHash   = hash;
    kDispatchCalls[i].fProc   = proc;
    kDispatchCalls[i].fHooked = YES;

    kLocked.clear(std::memory_order_release);

    return i;
  }

  kLocked.clear(std::memory_order_release);

  return kNeInvalidEntry;
}

/// Interrupt handler for HAL.dll
EXTERN_C Ne::Kernel::Void hal_call_enter(Ne::Kernel::UIntPtr rcx_hash, Ne::Kernel::UIntPtr arg) {
  if (!arg || !rcx_hash) return;

#if defined(__GNUC__)
  MUST_PASS(rcx_hash != __UINTPTR_MAX__);
#endif

  STATIC std::atomic_flag kLocked = ATOMIC_FLAG_INIT;
  while (kLocked.test_and_set(std::memory_order_acquire));

  for (SizeT i = 0UL; i < kMaxDispatchCallCount; ++i) {
    if (kDispatchCalls[i].fHooked && rcx_hash == kDispatchCalls[i].fHash) {
      if (kDispatchCalls[i].fProc) {
        kLocked.clear(std::memory_order_release);

        auto sz = sizeof(arg);
        (kDispatchCalls[i].fProc)((Ne::Kernel::VoidPtr)rcx_hash, (Ne::Kernel::VoidPtr) arg, &sz);

        return;
      }
    }
  }

  kLocked.clear(std::memory_order_release);
}

// EOF
