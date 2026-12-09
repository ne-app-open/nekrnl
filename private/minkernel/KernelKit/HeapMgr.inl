// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026, Amlal El Mahrouss (amlal@nekernel.org)
// Licensed under the Apache License, Version 2.0 (see LICENSE file)
// Official repository: https://github.com/ne-app-eu/krnl

#pragma once

#ifndef INC_KERNEL_HEAP_H
#include <KernelKit/HeapMgr.h>
#endif // !INC_KERNEL_HEAP_H

namespace Ne::Kernel {

/// @brief Allocate C++ class for RTL.
/// @param cls The class to allocate.
/// @param args The args to pass.
template <typename T, typename... Args>
inline BOOL mm_new_class(_Input _Output T** cls, _Input Args&&... args) {
  if (*cls) {
    err_global_get() = Ne::Kernel::kErrorInvalidData;
    return NO;
  }

  *cls = new T(move(args)...);
  return *cls;
}

/// @brief Delete and nullify C++ class.
/// @param cls The class to delete.
template <typename T> inline Void mm_delete_class(_Input _Output T** cls) {
  delete *cls;
  *cls = nullptr;
}

} // namespace Ne::Kernel