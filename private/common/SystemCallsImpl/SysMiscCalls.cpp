// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026, Amlal El Mahrouss (amlal@nekernel.org)
// Licensed under the Apache License, Version 2.0 (see LICENSE file)
// Official repository: https://github.com/ne-app-open/nekrnl

#include <common/SystemCallsImpl/SysCalls.h>
#include <KernelKit/HeapMgr.h>
#include <KernelKit/Semaphore.h>
#include <KernelKit/User.h>
#include <KernelKit/UserProcessScheduler.h>

using namespace ::Ne::Kernel;
using namespace ::Ne::Kernel::SysCalls;

/////////////////////////////////////////////////////////////////////////////////////
// Helpers
/////////////////////////////////////////////////////////////////////////////////////

/// @brief Account age types, must match the kAccount* enum in SystemKit/System.h.
#define kSysAccountChild (0x67)
#define kSysAccountAdult (0x69)

/// @brief Maximum number of event listeners registered at once.
#define kSysMaxListeners (64U)

struct SYS_EVT_LISTENER final {
  UInt64  fHash{0UL};
  VoidPtr fListener{nullptr};
};

STATIC SYS_EVT_LISTENER kSysListeners[kSysMaxListeners];

/// @brief Semaphore owners are (pid + 1), since rtl_sem_acquire rejects owner 0.
STATIC UInt64 sys_sem_owner() {
  return static_cast<UInt64>(UserProcessScheduler::The().TheCurrentProcess().ProcessId + 1);
}

/// @brief uid -> user table.
/// @note 0 root, 1 guest, 2 current, 3 host, 4 dll.
STATIC User* sys_uid_to_user(Int32 uid) {
  switch (uid) {
  case 0:
    return kRootUser;
  case 1:
    return kGuest;
  case 2:
    return kCurrentUser;
  case 3:
    return kHostUser;
  case 4:
    return kDLLUser;
  default:
    return nullptr;
  }
}

/// @note the kernel only records adult or not, so minors are reported as children (the most
/// restrictive age type).
STATIC Int32 sys_user_age_type(User* user) {
  return user->IsAdult() ? kSysAccountAdult : kSysAccountChild;
}

/////////////////////////////////////////////////////////////////////////////////////
// Semaphores
/////////////////////////////////////////////////////////////////////////////////////

/// @note SemCreate(&initial_count, &max_count, name): name is informative only.
SYS_HANDLER(sys_sem_create) {
  if (!a1 || !a2) return nullptr;

  const UInt32 initial = SYS_ARG(UInt32, a1);
  const UInt32 max     = SYS_ARG(UInt32, a2);

  if (max == 0 || initial > max) {
    err_global_get() = kErrorInvalidData;
    return nullptr;
  }

  auto sem = static_cast<SemaphoreArr*>(mm_alloc_ptr(sizeof(SemaphoreArr), YES, NO));
  if (!sem) {
    err_global_get() = kErrorHeapOutOfMemory;
    return nullptr;
  }

  if (!rtl_sem_acquire(*sem, sys_sem_owner())) {
    mm_free_ptr(sem);
    return nullptr;
  }

  (*sem)[kSemaphoreCountIndex] = initial;
  return sem;
}

/// @note non-blocking: fails with kErrorUnavailable when the count is 0.
SYS_HANDLER(sys_sem_wait) {
  if (!a1) return sys_ret<Int32>(-kErrorInvalidData);

  auto sem       = static_cast<SemaphoreArr*>(a1);
  Bool condition = NO;

  if (!rtl_sem_wait(*sem, sys_sem_owner(), 1UL, condition)) return sys_ret<Int32>(-err_global_get());

  return sys_ret<Int32>(kErrorSuccess);
}

SYS_HANDLER(sys_sem_close) {
  if (!a1) return sys_ret<Int32>(-kErrorInvalidData);

  auto sem = static_cast<SemaphoreArr*>(a1);

  if ((*sem)[kSemaphoreOwnerIndex] != sys_sem_owner()) return sys_ret<Int32>(-kErrorAccessDenied);

  rtl_sem_release(*sem);
  mm_free_ptr(sem);

  return sys_ret<Int32>(kErrorSuccess);
}

/////////////////////////////////////////////////////////////////////////////////////
// Users
/////////////////////////////////////////////////////////////////////////////////////

/// @note UserGetAccountAgeType(&uid)
SYS_HANDLER(sys_user_get_account_age_type) {
  if (!a1) return sys_ret<Int32>(-kErrorInvalidData);

  User* user = sys_uid_to_user(SYS_ARG(Int32, a1));
  if (!user) return sys_ret<Int32>(-kErrorInvalidData);

  return sys_ret<Int32>(sys_user_age_type(user));
}

/// @note UserIsOfAdultAge(&uid): libSystem compares the age type against kAccountAdult itself.
SYS_HANDLER(sys_user_is_of_adult_age) {
  return sys_user_get_account_age_type(a1, a2, a3);
}

/////////////////////////////////////////////////////////////////////////////////////
// Events
/////////////////////////////////////////////////////////////////////////////////////

/// @note EvtAddListener(name, listener): duplicates are ignored.
SYS_HANDLER(sys_evt_add_listener) {
  const UInt64 hash = sys_hash_64(static_cast<const Char*>(a1));
  if (!hash || !a2) return nullptr;

  SYS_EVT_LISTENER* free_slot = nullptr;

  for (auto& entry : kSysListeners) {
    if (entry.fHash == hash && entry.fListener == a2) return nullptr;
    if (!free_slot && !entry.fListener) free_slot = &entry;
  }

  if (!free_slot) {
    err_global_get() = kErrorUnavailable;
    return nullptr;
  }

  free_slot->fHash     = hash;
  free_slot->fListener = a2;

  return nullptr;
}

SYS_HANDLER(sys_evt_remove_listener) {
  const UInt64 hash = sys_hash_64(static_cast<const Char*>(a1));
  if (!hash || !a2) return nullptr;

  for (auto& entry : kSysListeners) {
    if (entry.fHash == hash && entry.fListener == a2) {
      entry = SYS_EVT_LISTENER{};
      break;
    }
  }

  return nullptr;
}

/// @note EvtDispatchEvent(name, data): listeners are opaque references, so delivery is left to
/// user mode. Returns data when at least one listener is registered, nullptr otherwise.
SYS_HANDLER(sys_evt_dispatch_event) {
  const UInt64 hash = sys_hash_64(static_cast<const Char*>(a1));
  if (!hash) return nullptr;

  for (auto& entry : kSysListeners) {
    if (entry.fHash == hash && entry.fListener) return a2;
  }

  return nullptr;
}

/////////////////////////////////////////////////////////////////////////////////////
// Registration
/////////////////////////////////////////////////////////////////////////////////////

namespace Ne::Kernel::SysCalls {
Void sys_install_misc_calls() {
  sys_register("SemCreate", sys_sem_create);
  sys_register("SemWait", sys_sem_wait);
  sys_register("SemClose", sys_sem_close);

  sys_register("UserGetAccountAgeType", sys_user_get_account_age_type);
  sys_register("UserIsOfAdultAge", sys_user_is_of_adult_age);

  sys_register("EvtAddListener", sys_evt_add_listener);
  sys_register("EvtRemoveListener", sys_evt_remove_listener);
  sys_register("EvtDispatchEvent", sys_evt_dispatch_event);
}
} // namespace Ne::Kernel::SysCalls

// EOF
