// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026, Amlal El Mahrouss (amlal@nekernel.org)
// Licensed under the Apache License, Version 2.0 (see LICENSE file)
// Official repository: https://github.com/ne-app-eu/krnl

#include <KernelKit/DebugOutput.h>
#include <KernelKit/IPEFDylibObject.h>
#include <KernelKit/PEF.h>
#include <KernelKit/ProcessScheduler.h>
#include <KernelKit/ThreadLocalStorage.h>
#include <NeKit/Config.h>

/* ========================================

 Revision History:

  01/02/24: Reworked dll ABI, expect a rtl_init_dylib_pef and
 rtl_fini_dylib_pef (amlel)

  15/02/24: Breaking changes, changed the name of the
 routines. (amlel)

  07/28/24: Replace rt_library_free with rtl_fini_dylib_pef

  10/8/24: FIX: Fix log comment.

 ======================================== */

namespace Ne::Kernel {

/***********************************************************************************/
/// @file IPEFDylibObject.cpp
/// @brief PEF's Dylib runtime.
///! @author Amlal El Mahrouss (amlal@nekernel.org)
/***********************************************************************************/

/***********************************************************************************/
/** @brief Library initializer. */
/***********************************************************************************/

EXTERN_C IDylibRef rtl_init_dylib_pef(UserProcess& process) {
  IDylibRef dll_obj = tls_new_class<IPEFDylibObject>();

  if (!dll_obj) {
    process.Crash();
    return nullptr;
  }

  auto traits = new IPEFDylibObject::DylibTraits();

  if (!traits) {
    tls_delete_class(dll_obj);
    process.Crash();

    return nullptr;
  }

  if (!traits->ImageSz || !traits->ImageObject) {
    tls_delete_class(dll_obj);
    process.Crash();

    return nullptr;
  }

  traits->ImageObject = process.Image.LeakBlob().Leak().Leak();
  traits->ImageSz     = process.Image.LeakBlobSz();

  dll_obj->Mount(traits);

  if (!dll_obj->Get()) {
    delete traits;

    tls_delete_class(dll_obj);
    dll_obj = nullptr;

    process.Crash();

    return nullptr;
  }

  dll_obj->Get()->ImageEntrypointOffset =
      dll_obj->Load<VoidPtr>(kPefStart, rt_string_len(kPefStart, 0), kPefCode);

  return dll_obj;
}

/***********************************************************************************/
/** @brief Frees the dll_obj. */
/** @note Please check if the dll_obj got freed! */
/** @param dll_obj The dll_obj to free. */
/** @param successful Reports if successful or not. */
/***********************************************************************************/

EXTERN_C Void rtl_fini_dylib_pef(UserProcess& process, IDylibRef dll_obj, BOOL* successful) {
  MUST_PASS(successful);

  if (!successful) {
    return;
  }

  // sanity check (will also trigger a bug check if this fails)
  if (dll_obj == nullptr) {
    *successful = false;
    process.Crash();
  }

  if (dll_obj->Get()) delete dll_obj->Get();

  if (dll_obj) delete dll_obj;

  dll_obj = nullptr;

  *successful = true;
}

} // namespace Ne::Kernel
