// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026, Amlal El Mahrouss (amlal@nekernel.org)
// Licensed under the Apache License, Version 2.0 (see LICENSE file)
// Official repository: https://github.com/ne-app-eu/krnl

#ifndef CFKIT_UTILS_H
#define CFKIT_UTILS_H

#include <KernelKit/MSDOS.h>
#include <KernelKit/PE.h>

/// @brief CFKit namespace.
namespace Ne::Kernel::CF {
/// @brief Finds the PE header inside the blob.
inline auto ldr_find_exec_header(DosHeaderPtr ptrDos) -> LDR_EXEC_HEADER_PTR {
  if (!ptrDos) return nullptr;

  if (ptrDos->eMagic[0] != kMagMz0) return nullptr;

  if (ptrDos->eMagic[1] != kMagMz1) return nullptr;

  /// @note The PE header lives at e_lfanew, past the DOS stub; it does not follow the DOS
  /// header. Callers that know the blob's size must bound-check it (see ldr_pe_validate).
  if (ptrDos->eLfanew < (DosLong) sizeof(*ptrDos)) return nullptr;

  return (LDR_EXEC_HEADER_PTR) (VoidPtr) ((Char*) ptrDos + ptrDos->eLfanew);
}

/// @brief Finds the PE optional header inside the blob.
inline auto ldr_find_opt_exec_header(DosHeaderPtr ptrDos) -> LDR_OPTIONAL_HEADER_PTR {
  if (!ptrDos) return nullptr;

  auto exec = ldr_find_exec_header(ptrDos);

  if (!exec) return nullptr;

  return (LDR_OPTIONAL_HEADER_PTR) (VoidPtr) (&exec->Characteristics + 1);
}

/// @brief Finds the PE header inside the blob.
/// @note overloaded function.
inline auto ldr_find_exec_header(const Char* ptrDos) -> LDR_EXEC_HEADER_PTR {
  return ldr_find_exec_header((DosHeaderPtr) ptrDos);
}

/// @brief Finds the PE header inside the blob.
/// @note overloaded function.
inline auto ldr_find_opt_exec_header(const Char* ptrDos) -> LDR_OPTIONAL_HEADER_PTR {
  return ldr_find_opt_exec_header((DosHeaderPtr) ptrDos);
}
} // namespace Ne::Kernel::CF

#endif // ifndef CFKIT_UTILS_H
