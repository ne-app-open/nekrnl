// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026, Amlal El Mahrouss (amlal@nekernel.org)
// Licensed under the Apache License, Version 2.0 (see LICENSE file)
// Official repository: https://github.com/ne-app-eu/krnl

#ifndef KERNELKIT_XCOFF_H
#define KERNELKIT_XCOFF_H

#include <NeKit/Config.h>

#define kXCOFF64Magic (0x01F7)
#define kXCOFF64ForkNameLen (256U)

#define kXCOFFRelFlg (0x0001)
#define kXCOFFExecutable (0x0002)
#define kXCOFFLnno (0x0004)
#define kXCOFFLSyms (0x0008)

namespace Ne::Kernel {

struct XCOFF_FILE_HEADER;
struct XCOFF_FORK_HEADER;

/// @brief XCoff file header, meant for POWER apps.
typedef struct XCOFF_FILE_HEADER {
  Ne::Kernel::UInt16  fMagic;
  Ne::Kernel::UInt16  fTarget;
  Ne::Kernel::UInt16  fNumSecs;
  Ne::Kernel::UInt32  fTimeDat;
  Ne::Kernel::UIntPtr fSymPtr;
  Ne::Kernel::UInt32  fNumSyms;
  Ne::Kernel::UInt16  fOptHdr; // ?: Number of bytes in optional header
} XCOFF_FILE_HEADER, XCOFF_FILE_HEADER32, XCOFF_FILE_HEADER64;

/// @brief This the executable's manifest fork, designed for NeFS.
/// @param fPropertiesXMLFork The XML fork of the executable.
/// @param fDynamicLoaderFork The DYLD fork metadata.
/// @param fCodeSignFork Executable's certificate contained in a fork.
typedef struct XCOFF_FORK_HEADER {
  Ne::Kernel::Char fPropertiesXMLFork[kXCOFF64ForkNameLen];
  Ne::Kernel::Char fDynamicLoaderFork[kXCOFF64ForkNameLen];
  Ne::Kernel::Char fCodeSignFork[kXCOFF64ForkNameLen];
} XCOFF_FORK_HEADER;

} // namespace Ne::Kernel

#endif // ifndef KERNELKIT_XCOFF_H
