// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026, Amlal El Mahrouss (amlal@nekernel.org)
// Licensed under the Apache License, Version 2.0 (see LICENSE file)
// Official repository: https://github.com/ne-app-open/nekrnl

#ifndef COMMON_SYSTEMCALLSIMPL_SYSCALLS_H
#define COMMON_SYSTEMCALLSIMPL_SYSCALLS_H

#include <NeKit/NeKit.h>
#include <ArchKit/ArchKit.h>
#include <KernelKit/KPC.h>

#ifndef IMPORT_C
#define IMPORT_C extern "C"
#endif

/// ================================================================================
/// @brief libSystem system call handlers.
/// @file SysCalls.h
/// @note Each handler mirrors one nesys_syscall_arg_N stub in private/libSystem/src/System.cpp:
/// it reads exactly the arguments that stub passes, encoded the same way (raw value or pointer to
/// value), and returns what that stub dereferences (a result slot, or a raw pointer).
/// ================================================================================

/// @brief Declares a system call handler.
#define SYS_HANDLER(NAME)                                                                          \
  STATIC ::Ne::Kernel::VoidPtr NAME([[maybe_unused]] ::Ne::Kernel::VoidPtr a1,                    \
                                     [[maybe_unused]] ::Ne::Kernel::VoidPtr a2,                    \
                                     [[maybe_unused]] ::Ne::Kernel::VoidPtr a3)

/// @brief Reads a pointer-to-value argument, see the matching libSystem stub for the type.
#define SYS_ARG(TYPE, PTR) (*static_cast<TYPE*>(PTR))

namespace Ne::Kernel::SysCalls {
/// @brief FNV-1a 64-bit, must stay identical to nesys_hash_64 in libSystem.
UInt64 sys_hash_64(const Char* name);

/// @brief Registers (or replaces) a handler under a routine name.
Bool sys_register(const Char* name, rt_syscall_proc proc);

/// @brief Returns the next zeroed result slot (16 bytes), readable from user mode.
/// @note Slots rotate: a caller must read its result before 64 more system calls are made.
VoidPtr sys_result_slot();

/// @brief Stores a value in a result slot and returns the slot.
template <typename T> inline VoidPtr sys_ret(T value) {
  static_assert(sizeof(T) <= 16, "system call result does not fit in a result slot.");

  VoidPtr slot           = sys_result_slot();
  *static_cast<T*>(slot) = value;

  return slot;
}

Void sys_install_file_calls();
Void sys_install_mem_calls();
Void sys_install_proc_calls();
Void sys_install_misc_calls();
} // namespace Ne::Kernel::SysCalls

#endif // COMMON_SYSTEMCALLSIMPL_SYSCALLS_H
