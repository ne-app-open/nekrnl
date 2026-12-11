// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026, Amlal El Mahrouss (amlal@nekernel.org)
// Licensed under the Apache License, Version 2.0 (see LICENSE file)
// Official repository: https://github.com/ne-app-eu/krnl

#ifndef ARCHKIT_ARCHKIT_H
#define ARCHKIT_ARCHKIT_H

#include <NeKit/Array.h>
#include <NeKit/Config.h>
#include <NeKit/Function.h>

#include <FirmwareKit/Handover.h>

#ifdef __NE_AMD64__
#include <HALKit/AMD64/Hypervisor.h>
#include <HALKit/AMD64/Paging.h>
#include <HALKit/AMD64/Processor.h>
#elif defined(__NE_POWER64__)
#include <HALKit/POWER/Processor.h>
#elif defined(__NE_ARM64__)
#include <HALKit/ARM64/Processor.h>
#elif defined(__NE_SDK__)
#include <HALKit/ARM64/Processor.h>
#else
#error !!! unknown architecture !!!
#endif

#define kMaxDispatchCallCount (512U)

namespace Ne::Kernel {
inline SizeT rt_hash_seed(const Char* seed, UInt32 mul) {
  SizeT hash = 0;

  for (SSizeT idx = 0; seed[idx] != 0; ++idx) {
    hash += seed[idx];
    hash ^= mul;
  }

  return hash;
}

/// @brief write to mapped memory register
/// @param base the base address.
/// @param reg the register.
/// @param value the write to write on it.
template <typename DataKind> inline Void ke_dma_write(UIntPtr base, DataKind reg, DataKind value) {
  *(volatile DataKind*) (base + reg) = value;
}

/// @brief read from mapped memory register.
/// @param base base address
/// @param reg the register.
/// @return the value inside the register.
template <typename DataKind> inline UInt32 ke_dma_read(UIntPtr base, DataKind reg) {
  return *(volatile DataKind*) (base + reg);
}

/// @brief Hardware Abstraction Layer
namespace HAL {
  /// @brief Check whether this pointer is a bitmap object.
  /// @param ptr argument to verify.
  /// @param whether successful or not.
  auto mm_is_bitmap(VoidPtr ptr) -> Bool;
} // namespace HAL
} // namespace Ne::Kernel

/// @brief System call handler: receives up to three arguments, returns a pointer to its result.
/// @note Unused arguments are undefined, the handler must only read the ones its stub passes.
using rt_syscall_proc = Ne::Kernel::VoidPtr (*)(Ne::Kernel::VoidPtr, Ne::Kernel::VoidPtr,
                                                Ne::Kernel::VoidPtr);

/// @brief System Call Dispatch.
struct HAL_DISPATCH_ENTRY final {
  Ne::Kernel::UInt64 fHash;
  Ne::Kernel::Bool   fHooked;
  rt_syscall_proc    fProc;

  BOOL IsKernCall() { return NO; }
  BOOL IsSysCall() { return YES; }

  operator bool() { return fHooked; }
};

using rt_kerncall_proc = Ne::Kernel::Void (*)(Ne::Kernel::SizeT, Ne::Kernel::VoidPtr,
                                              Ne::Kernel::SizeT);

/// @brief Ne::Kernel Call Dispatch.
struct HAL_KERNEL_DISPATCH_ENTRY final {
  Ne::Kernel::UInt64 fHash;
  Ne::Kernel::Bool   fHooked;
  rt_kerncall_proc   fProc;

  BOOL IsKernCall() { return YES; }
  BOOL IsSysCall() { return NO; }

  operator bool() { return fHooked; }
};

inline Ne::Kernel::Array<HAL_DISPATCH_ENTRY, kMaxDispatchCallCount> kSysCalls;

inline Ne::Kernel::Array<HAL_KERNEL_DISPATCH_ENTRY, kMaxDispatchCallCount> kKernCalls;

/// @brief Registers every libSystem handler into kSysCalls, see common/SystemCallsImpl.
EXTERN_C Ne::Kernel::Void rt_install_system_calls(Ne::Kernel::Void);

/// @brief FNV-64 of a call name.
/// @note must stay bit for bit identical to libSystem's nesys_hash_64.
inline Ne::Kernel::UInt64 ke_hash_64(const Ne::Kernel::Char* name) {
  if (!name || *name == 0) return 0;

  const Ne::Kernel::UInt64 kFNVSeed  = 0xcbf29ce484222325ULL;
  const Ne::Kernel::UInt64 kFNVPrime = 0x100000001b3ULL;

  Ne::Kernel::UInt64 hash = kFNVSeed;

  while (*name) {
    hash ^= (Ne::Kernel::Char) (*name++);
    hash *= kFNVPrime;
  }

  return hash;
}

/// @brief Bind a system call to a free dispatch slot.
/// @return the slot it took, -1 when the table is full.
inline Ne::Kernel::SSizeT ke_install_syscall(const Ne::Kernel::Char* name, rt_syscall_proc proc) {
  if (!name || *name == 0) return -1;

  auto hash = ke_hash_64(name);

  if (!hash || !proc) return -1;

  for (Ne::Kernel::SizeT i = 0UL; i < kMaxDispatchCallCount; ++i) {
    if (kSysCalls[i].fHooked) continue;

    kSysCalls[i].fHash   = hash;
    kSysCalls[i].fProc   = proc;
    kSysCalls[i].fHooked = YES;

    return i;
  }

  return -1;
}

/// @brief Bind a kernel call to a free dispatch slot.
/// @return the slot it took, -1 when the table is full.
inline Ne::Kernel::SSizeT ke_install_kerncall(const Ne::Kernel::Char* name, rt_kerncall_proc proc) {
  if (!name || *name == 0) return -1;

  auto hash = ke_hash_64(name);

  if (!hash || !proc) return -1;

  for (Ne::Kernel::SizeT i = 0UL; i < kMaxDispatchCallCount; ++i) {
    if (kKernCalls[i].fHooked) continue;

    kKernCalls[i].fHash   = hash;
    kKernCalls[i].fProc   = proc;
    kKernCalls[i].fHooked = YES;

    return i;
  }

  return -1;
}

#ifdef __NE_VIRTUAL_MEMORY_SUPPORT__

inline Ne::Kernel::VoidPtr kKernelVM = nullptr;

#endif // __NE_VIRTUAL_MEMORY_SUPPORT__

inline Ne::Kernel::SizeT kBitMapCursor = 0UL;

#endif
