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

#define kXCOFFTargetInvalid (0x0000)
#define kXCOFFTargetPOWER64 (0x0001)

#define kXCOFFAuxMagic (0x010B)
#define kXCOFFAuxVersion (0x0001)

#define kXCOFFSectionNameLen (8U)

#define kXCOFFSectionText (0x0020)
#define kXCOFFSectionData (0x0040)
#define kXCOFFSectionBss (0x0080)

#define kXCOFFSectionNumUndefined (0)

#define kXCOFFStorageExtern (2)

namespace Ne::Kernel {

struct XCOFF_FILE_HEADER;
struct XCOFF_AUX_HEADER;
struct XCOFF_SECTION_HEADER;
struct XCOFF_SYMBOL;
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

/// @brief Auxiliary header, follows the file header; its size must equal fOptHdr.
/// @note Section numbers are 1-based indices into the section table, 0 means absent.
/// @note fMaxStack of zero selects the scheduler's default stack size.
typedef struct XCOFF_AUX_HEADER {
  Ne::Kernel::UInt16  fMagic;
  Ne::Kernel::UInt16  fVersion;
  Ne::Kernel::UInt16  fSecNumEntry;
  Ne::Kernel::UInt16  fSecNumText;
  Ne::Kernel::UInt16  fSecNumData;
  Ne::Kernel::UInt16  fSecNumBss;
  Ne::Kernel::UIntPtr fEntry;
  Ne::Kernel::UInt64  fMaxStack;
} XCOFF_AUX_HEADER;

/// @brief Section header, fNumSecs of them follow the auxiliary header.
/// @note fRawPtr is a file offset; BSS sections carry no raw data and keep it at zero.
/// @note fRelPtr/fNumRel are reserved for the relocation milestone; images with fNumRel != 0
/// are rejected until relocations are applied by the loader.
typedef struct XCOFF_SECTION_HEADER {
  Ne::Kernel::Char    fName[kXCOFFSectionNameLen];
  Ne::Kernel::UIntPtr fVirtAddr;
  Ne::Kernel::UInt64  fSize;
  Ne::Kernel::UIntPtr fRawPtr;
  Ne::Kernel::UIntPtr fRelPtr;
  Ne::Kernel::UInt32  fNumRel;
  Ne::Kernel::UInt32  fFlags;
} XCOFF_SECTION_HEADER;

/// @brief Symbol table entry, fNumSyms of them live at fSymPtr.
/// @note The string table follows the symbol table: a UInt32 total length (itself included),
/// then NUL-terminated names addressed by fNameOffset.
typedef struct XCOFF_SYMBOL {
  Ne::Kernel::UIntPtr fValue;
  Ne::Kernel::UInt32  fNameOffset;
  Ne::Kernel::Int16   fSecNum;
  Ne::Kernel::UInt8   fStorageClass;
  Ne::Kernel::UInt8   fReserved;
} XCOFF_SYMBOL;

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
