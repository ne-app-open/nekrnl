// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026, Amlal El Mahrouss (amlal@nekernel.org)
// Licensed under the Apache License, Version 2.0 (see LICENSE file)
// Official repository: https://github.com/ne-app-eu/krnl

#ifndef INC_KERNEL_HEAP_H
#define INC_KERNEL_HEAP_H

/// @date 30/01/24
/// @file: HeapMgr.h
/// @brief: Memory allocation support for the NeKernel.

#include <KernelKit/KPC.h>
#include <NeKit/KernelPanic.h>
#include <hint/CompilerHint.h>

namespace Ne::Kernel {

/// @brief Declare pointer as free.
/// @param heap_ptr the pointer.
/// @return a status code regarding the deallocation.
Int32 mm_free_ptr(VoidPtr heap_ptr);

/// @brief Check if pointer is a valid Ne::Kernel pointer.
/// @param heap_ptr the pointer
/// @return if it exists it returns true.
Boolean mm_is_valid_ptr(VoidPtr heap_ptr);

/// @brief Allocate chunk of memory.
/// @param sz Size of pointer
/// @param wr Read Write bit.
/// @param user User enable bit.
/// @return The newly allocated pointer, or nullptr.
VoidPtr mm_alloc_ptr(SizeT sz, Bool wr, Bool user, SizeT pad_amount = 0);

/// @brief Protect the heap with a CRC value.
/// @param heap_ptr pointer.
/// @return if it valid: point has crc now., otherwise fail.
Boolean mm_protect_ptr(VoidPtr heap_ptr);

/// @brief Makes a Ne::Kernel page.
/// @param heap_ptr the page pointer.
/// @return status code
Int32 mm_control_page(VoidPtr heap_ptr, const Bool);

/// @brief Overwrites and set the flags of a heap header.
/// @param heap_ptr the pointer to update.
/// @param flags the flags to set.
Int32 mm_set_ptr_flags(VoidPtr heap_ptr, UInt64 flags);

/// @brief Gets the flags of a heap header.
/// @param heap_ptr the pointer to get.
UInt64 mm_get_ptr_flags(VoidPtr heap_ptr);

/// @brief Gets the usable size of a heap pointer.
/// @param heap_ptr the pointer to get.
/// @return the size in bytes, 0 if the pointer is null.
SizeT mm_get_ptr_size(VoidPtr heap_ptr);

}  // namespace Ne::Kernel

#include "HeapMgr.inl"

#endif  // !INC_KERNEL_HEAP_H
