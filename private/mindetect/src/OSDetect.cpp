// SPDX-License-Identifier: Apache-2.0
// Copyright 2026, Amlal El Mahrouss (amlal@nekernel.org)
// Licensed under the Apache License, Version 2.0 (see LICENSE file)
// Official repository: https://github.com/ne-app-eu/krnl

#include <mindetect/DetectKit/DetectKit.h>

#ifdef NE_NEED_SECUREBOOT
/// @brief EFI_GLOBAL_VARIABLE GUID, owner of the SecureBoot and SetupMode variables (UEFI 2.x
/// §3.3).
STATIC EFI_GUID kOSDetectEfiGlobalVariableGUID = {
    0x8BE4DF61, 0x93CA, 0x11D2, {0xAA, 0x0D, 0x00, 0xE0, 0x98, 0x03, 0x2B, 0x8C}};

/// @brief Reads a one byte UEFI global variable.
/// @return Yes if the variable exists and is exactly one byte long.
STATIC Bool osdetect_read_efi_u8(const WideChar* name, UInt8* out) {
  if (!ST || !ST->RuntimeServices || !out) return No;

  UIntPtr sz  = sizeof(UInt8);
  UInt8   val = 0;

  if (ST->RuntimeServices->GetVariable(name, kOSDetectEfiGlobalVariableGUID, nullptr, &sz, &val) !=
      kEfiOk)
    return No;

  if (sz != sizeof(UInt8)) return No;

  *out = val;
  return Yes;
}

/// @brief Detects whether UEFI Secure Boot is enforced.
/// @note Secure Boot is enforced only when SecureBoot == 1 and SetupMode == 0.
/// A missing SecureBoot variable means the firmware doesn't support it.
STATIC Bool osdetect_secure_boot_enabled() {
  UInt8 secure_boot = 0;
  UInt8 setup_mode  = 1;

  if (!osdetect_read_efi_u8(L"SecureBoot", &secure_boot)) return No;
  if (!osdetect_read_efi_u8(L"SetupMode", &setup_mode)) return No;

  return secure_boot == 1 && setup_mode == 0;
}
#endif // ifdef NE_NEED_SECUREBOOT

EXTERN_C Int32 OSDetectModuleMain(Ne::Kernel::HEL::BootInfoHeader* handover) {
  if (!handover) return kEfiFail;

  ::fw_init_efi(static_cast<EfiSystemTable*>(
      handover->f_FirmwareCustomTables[Ne::Kernel::HEL::kHandoverTableST]));

  if (handover->f_HardwareTables.f_MultiProcessingEnabled == NO) return kEfiFail;
  if (handover->f_NumberOfProcessors < 1ULL) return kEfiFail;
  if (handover->f_BitMapSize < 1LL) return kEfiFail;

#ifdef NE_NEED_SECUREBOOT
  auto secure_boot = osdetect_secure_boot_enabled();

  ST->ConOut->OutputString(ST->ConOut, secure_boot ? L"OSDetect: SecureBoot: enabled\r\n"
                                                   : L"OSDetect: SecureBoot: disabled\r\n");

  if (!secure_boot) return kEfiFail;
#endif // ifdef NE_NEED_SECUREBOOT

  return kEfiOk;
}

// END
