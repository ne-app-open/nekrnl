// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026, Amlal El Mahrouss (amlal@nekernel.org)
// Licensed under the Apache License, Version 2.0 (see LICENSE file)
// Official repository: https://github.com/ne-app-open/nekrnl

#include <common/SystemCallsImpl/SysCalls.h>
#include <NeKit/Crc32.h>
#include <KernelKit/DebugOutput.h>
#include <KernelKit/HeapMgr.h>

using namespace ::Ne::Kernel;
using namespace ::Ne::Kernel::SysCalls;

/////////////////////////////////////////////////////////////////////////////////////
// Helpers
/////////////////////////////////////////////////////////////////////////////////////

/// @brief Opaque handle for the kernel terminal, the only print device exposed for now.
STATIC UInt64 kSysTerminalRef[2] = {0x5454590000000000ULL /* 'TTY' */, 0UL};

STATIC Bool sys_is_terminal(VoidPtr ref) {
  return ref == nullptr || ref == kSysTerminalRef;
}

/////////////////////////////////////////////////////////////////////////////////////
// Heap
/////////////////////////////////////////////////////////////////////////////////////

/// @note MmCreateHeap(&size, &flags), returns the heap pointer itself.
SYS_HANDLER(sys_mm_create_heap) {
  if (!a1 || !a2) return nullptr;

  const UInt64 size  = SYS_ARG(UInt64, a1);
  const UInt32 flags = SYS_ARG(UInt32, a2);

  if (size == 0) {
    err_global_get() = kErrorInvalidData;
    return nullptr;
  }

  VoidPtr heap = mm_alloc_ptr(size, YES, YES);

  if (!heap) {
    err_global_get() = kErrorHeapOutOfMemory;
    return nullptr;
  }

  if (flags) mm_set_ptr_flags(heap, flags);

  err_global_get() = kErrorSuccess;
  return heap;
}

SYS_HANDLER(sys_mm_destroy_heap) {
  if (!a1) return sys_ret<Int32>(-kErrorInvalidData);

  return sys_ret<Int32>(mm_free_ptr(a1));
}

/// @note MmSetHeapFlags(heap, &flags)
SYS_HANDLER(sys_mm_set_heap_flags) {
  if (!a1 || !a2) return sys_ret<Int32>(-kErrorInvalidData);

  return sys_ret<Int32>(mm_set_ptr_flags(a1, SYS_ARG(UInt32, a2)));
}

SYS_HANDLER(sys_mm_get_heap_flags) {
  if (!a1) return sys_ret<UInt32>(0U);

  return sys_ret<UInt32>(static_cast<UInt32>(mm_get_ptr_flags(a1)));
}

SYS_HANDLER(sys_mm_fill_crc32_heap) {
  if (!a1) return sys_ret<UInt32>(0U);

  const SizeT size = mm_get_ptr_size(a1);
  if (!size) return sys_ret<UInt32>(0U);

  return sys_ret<UInt32>(ke_calculate_crc32(a1, static_cast<Int32>(size)));
}

/////////////////////////////////////////////////////////////////////////////////////
// Errors
/////////////////////////////////////////////////////////////////////////////////////

SYS_HANDLER(sys_err_get_last_error) {
  return sys_ret<Int32>(err_global_get());
}

/////////////////////////////////////////////////////////////////////////////////////
// Print
/////////////////////////////////////////////////////////////////////////////////////

SYS_HANDLER(sys_print_create) {
  return kSysTerminalRef;
}

SYS_HANDLER(sys_print_release) {
  if (!a1 || !sys_is_terminal(a1)) return sys_ret<Int32>(-kErrorInvalidData);

  return sys_ret<Int32>(kErrorSuccess);
}

/// @note PrintGet(path): nullptr selects the terminal, named devices are not exposed yet.
SYS_HANDLER(sys_print_get) {
  if (!a1) return kSysTerminalRef;

  return nullptr;
}

/// @note PrintOut(desc, formatted_buffer), returns the number of bytes written.
SYS_HANDLER(sys_print_out) {
  const Char* buf = static_cast<const Char*>(a2);

  if (!buf) return sys_ret<Int32>(-kErrorInvalidData);
  if (!sys_is_terminal(a1)) return sys_ret<Int32>(-kErrorInvalidData);

  (Void)(TerminalDevice::The() << buf);

  return sys_ret<Int32>(static_cast<Int32>(rt_string_len(buf)));
}

/// @note the terminal device has no input path yet.
SYS_HANDLER(sys_print_in) {
  if (!sys_is_terminal(a1)) return sys_ret<Int32>(-kErrorInvalidData);

  return sys_ret<Int32>(kErrorUnimplemented);
}

/// @note the terminal is unbuffered, so nothing is pending.
SYS_HANDLER(sys_print_size) {
  return sys_ret<UInt64>(0UL);
}

/////////////////////////////////////////////////////////////////////////////////////
// Registration
/////////////////////////////////////////////////////////////////////////////////////

namespace Ne::Kernel::SysCalls {
Void sys_install_mem_calls() {
  sys_register("MmCreateHeap", sys_mm_create_heap);
  sys_register("MmDestroyHeap", sys_mm_destroy_heap);
  sys_register("MmSetHeapFlags", sys_mm_set_heap_flags);
  sys_register("MmGetHeapFlags", sys_mm_get_heap_flags);
  sys_register("MmFillCRC32Heap", sys_mm_fill_crc32_heap);

  sys_register("ErrGetLastError", sys_err_get_last_error);

  sys_register("PrintCreate", sys_print_create);
  sys_register("PrintRelease", sys_print_release);
  sys_register("PrintGet", sys_print_get);
  sys_register("PrintOut", sys_print_out);
  sys_register("PrintIn", sys_print_in);
  sys_register("PrintSize", sys_print_size);
}
} // namespace Ne::Kernel::SysCalls

// EOF
