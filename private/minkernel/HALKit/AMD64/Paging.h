// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026, Amlal El Mahrouss (amlal@nekernel.org)
// Licensed under the Apache License, Version 2.0 (see LICENSE file)
// Official repository: https://github.com/ne-app-eu/krnl

#ifndef HALKIT_PAGING_H
#define HALKIT_PAGING_H

#ifdef __NE_AMD64__

/** ---------------------------------------------------

  * THIS FILE CONTAINS CODE FOR X86_64 PAGING.

------------======================================== */

#include <NeKit/Config.h>

#ifndef kPageMax
#define kPageMax (0x200)
#endif //! kPageMax

#ifndef kPageAlign
#define kPageAlign (0x08)
#endif //! kPageAlign

#ifndef kPageSize
#define kPageSize (0x1000)
#endif // !kPageSize

#ifndef kAlign
#define kAlign __BIGGEST_ALIGNMENT__
#endif // !kAlign

EXTERN_C void hal_flush_tlb();
EXTERN_C void hal_invl_tlb(Ne::Kernel::VoidPtr addr);
EXTERN_C void hal_write_cr3(Ne::Kernel::VoidPtr cr3);
EXTERN_C void hal_write_cr0(Ne::Kernel::VoidPtr bit);

EXTERN_C Ne::Kernel::VoidPtr hal_read_cr0(); // @brief CPU control register.
EXTERN_C Ne::Kernel::VoidPtr hal_read_cr2(); // @brief Fault address.
EXTERN_C Ne::Kernel::VoidPtr hal_read_cr3(); // @brief Page directory inside cr3 register.

namespace Ne::Kernel::HAL {
namespace Detail {
  enum struct ControlRegisterBits {
    kProtectedModeEnable = 0,
    kMonitorCoProcessor  = 1,
    kEmulation           = 2,
    kTaskSwitched        = 3,
    kExtensionType       = 4,
    kNumericError        = 5,
    kWriteProtect        = 16,
    kAlignementMask      = 18,
    kNotWriteThrough     = 29,
    kCacheDisable        = 30,
    kPageEnable          = 31,
  };

  inline UInt8 control_register_cast(ControlRegisterBits reg) {
    return static_cast<UInt8>(reg);
  }
} // namespace Detail

auto mm_alloc_bitmap(Boolean wr, Boolean user, SizeT size, Bool is_page, SizeT pad = 0) -> VoidPtr;
auto mm_free_bitmap(VoidPtr page_ptr) -> Bool;
} // namespace Ne::Kernel::HAL

namespace Ne::Kernel {
struct PTE {
  UInt64 Present : 1;
  UInt64 Wr : 1;
  UInt64 User : 1;
  UInt64 Pwt : 1; // Page-level Write-Through
  UInt64 Pcd : 1; // Page-level Cache Disable
  UInt64 Accessed : 1;
  UInt64 Dirty : 1;
  UInt64 Pat : 1; // Page Attribute Table (or PS for PDE)
  UInt64 Global : 1;
  UInt64 Ignored1 : 3;         // Available to software
  UInt64 PhysicalAddress : 40; // Physical page frame address (bits 12–51)
  UInt64 Ignored2 : 7;         // More software bits / reserved
  UInt64 ProtectionKey : 4;    // Optional (if PKU enabled)
  UInt64 Nx : 1;               // No Execute, bit 63
};

struct PDE {
  ATTRIBUTE(aligned(kib_cast(4))) PTE fPTE[512];
};
} // namespace Ne::Kernel

#endif // __NE_AMD64__

#endif
