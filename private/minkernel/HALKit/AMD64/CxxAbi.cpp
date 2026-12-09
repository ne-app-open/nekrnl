// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026, Amlal El Mahrouss (amlal@nekernel.org)
// Licensed under the Apache License, Version 2.0 (see LICENSE file)
// Official repository: https://github.com/ne-app-eu/krnl

#include <KernelKit/DebugOutput.h>
#include <KernelKit/KPC.h>
#include <KernelKit/UserProcessScheduler.h>
#include <NeKit/CxxAbi.h>

#define kAtExitMaxDestructors (128U)

atexit_func_entry_t __atexit_funcs[kAtExitMaxDestructors];
uarch_t             __atexit_func_count;

/// @brief dynamic shared object Handle.
Ne::Kernel::UIntPtr __dso_handle;

EXTERN_C Ne::Kernel::Void __cxa_pure_virtual(void* self) {
  (Ne::Kernel::Void)(Ne::Kernel::kout
                     << "object: "
                     << Ne::Kernel::number(reinterpret_cast<Ne::Kernel::UIntPtr>(self)));
  (Ne::Kernel::Void)(Ne::Kernel::kout << ", has unimplemented virtual functions.\r");
}

EXTERN_C int atexit(void (*f)()) {
  if (__atexit_func_count >= kAtExitMaxDestructors) return 1;

  __atexit_funcs[__atexit_func_count].destructor_func = f;

  __atexit_func_count++;

  return 0;
}

EXTERN_C void __cxa_finalize(void* f) {
  uarch_t i = __atexit_func_count;
  if (!f) {
    while (i--) {
      if (__atexit_funcs[i].destructor_func) {
        (*__atexit_funcs[i].destructor_func)();
      };
    }

    return;
  }

  while (i--) {
    if (__atexit_funcs[i].destructor_func) {
      (*__atexit_funcs[i].destructor_func)();
      __atexit_funcs[i].destructor_func = 0;
    };
  }
}

namespace cxxabiv1 {
/// @note returns 1 when the caller still has to run the constructor, 0 when it is done.
EXTERN_C int __cxa_guard_acquire(__guard g) {
  if (*g & 1) return 0;

  *g |= 2;

  return 1;
}

EXTERN_C void __cxa_guard_release(__guard g) {
  *g |= 1;
  *g &= ~2;
}

EXTERN_C void __cxa_guard_abort(__guard g) {
  *g &= ~2;
}
} // namespace cxxabiv1
