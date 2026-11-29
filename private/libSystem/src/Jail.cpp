// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026, Amlal El Mahrouss (amlal@nekernel.org)
// Licensed under the Apache License, Version 2.0 (see LICENSE file)
// Official repository: https://github.com/ne-app-open/nekrnl

#include <SystemKit/Jail.h>
#include <SystemKit/Syscall.h>

IMPORT_C struct JAIL* JailGetCurrent(Void) {
  auto ptr = nesys_syscall_arg_1(SYSCALL_HASH("_JailGetCurrent"));

#ifdef _DEBUG
  _rtl_assert(ptr != nullptr, "JailGetCurrent: Jail pointer is null");
#endif

  if (!ptr) return nullptr;
  if (((JAIL*)ptr)->fClient == 0) return nullptr;
  if (((JAIL*)ptr)->fACL == 0) return nullptr;
  if (((JAIL*)ptr)->fJailHash == 0) return nullptr;

  return (struct JAIL*) ptr;
}

IMPORT_C Void JailSetCurrent(struct JAIL* ptr)
{
  if (!ptr) return;

  if (ptr->fClient == 0) return;
  if (ptr->fACL == 0) return;
  if (ptr->fJailHash == 0) return;

  auto ret = nesys_syscall_arg_2(SYSCALL_HASH("_JailSetCurrentExe"), ptr);

  if (!ret)
    nesys_syscall_arg_1(nesys_hash_64("_JailTriggerHardError"));
}

// EOF
