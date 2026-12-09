// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026, Amlal El Mahrouss (amlal@nekernel.org)
// Licensed under the Apache License, Version 2.0 (see LICENSE file)
// Official repository: https://github.com/ne-app-eu/krnl

#ifndef FIRMWAREKIT_EPM_H
#define FIRMWAREKIT_EPM_H

#include <NeKit/Config.h>

#define kEPMNameLength (32)
#define kEPMFilesystemLength (16)
#define kEPMMagicLength (5)

/* @brief AMD64 magic for EPM */
#define kEPMMagic86 "EPMAM"

/* @brief RISC-V magic for EPM */
#define kEPMMagicRISCV "EPMRV"

/* @brief ARM magic for EPM */
#define kEPMMagicARM "EPMAR"

/* @brief 64x0 magic for EPM */
#define kEPMMagic64k "EPM64"

/* @brief 32x0 magic for EPM */
#define kEPMMagic32k "EPM32"

/* @brief POWER magic for EPM */
#define kEPMMagicPPC "EPMPC"

/* @brief Invalid magic for EPM */
#define kEPMMagicError "EPM??"

#ifdef __NE_AMD64__
#define kEPMMagic kEPMMagic86
#else
#ifdef __NE_ARM64__
#define kEPMMagic kEPMMagicARM
#else
#define kEPMMagic kEPMMagicError
#endif
#endif

///! @brief partition must start at this address.
///! Anything below is reserved for Data backup by the Main OS.
#define kEPMPartBlockLba (sizeof(EPM_PART_BLOCK))

///! @brief Current EPM revision.
#define kEPMRevisionBcd (0x0100)

/// !@brief EPM boot block address.
#define kEPMBootBlockLba (0U)

#define kEPMReserveLen (399)

struct EPM_GUID;
struct EPM_PART_BLOCK;

/* The first 0 > 128 addresses of a disk contains these headers. */

/// @brief EPM GUID structure.
typedef struct EPM_GUID {
  Ne::Kernel::UInt32 Data1;
  Ne::Kernel::UInt16 Data2;
  Ne::Kernel::UInt16 Data3;
  Ne::Kernel::UInt8  Data4[8];
} PACKED EPM_GUID;

/**
 * @brief The EPM boot block.
 * @note NumBlock and LbaStart are ignored on some platforms.
 */
struct PACKED EPM_PART_BLOCK {
  Ne::Kernel::Char  Magic[kEPMMagicLength];
  Ne::Kernel::Char  Name[kEPMNameLength];
  EPM_GUID          Guid;
  Ne::Kernel::Int32 Version;
  Ne::Kernel::Int64 NumBlocks;
  Ne::Kernel::Int64 SectorSz;
  Ne::Kernel::Int64 LbaStart; // base offset
  Ne::Kernel::Int64 LbaEnd;   // end offset
  Ne::Kernel::Int16 Kind;
  Ne::Kernel::Int16 Flags;
  Ne::Kernel::Int32 FsVersion;
  Ne::Kernel::Char  Fs[kEPMFilesystemLength]; /* NeFS, OpenHeFS... */
  Ne::Kernel::Char  Reserved[kEPMReserveLen]; // to fill a full sector.
};

///! @brief Version kind enum.
///! @brief Use in boot block version field.

enum {
  kEPMInvalid  = 0x00,
  kEPMGeneric  = 0xcf, /// @brief Generic OS
  kEPMLinux    = 0x8f, /// @brief Linux on EPM.
  kEPMBSD      = 0x9f, /// @brief BSD on EPM.
  kEPMNeKernel = 0x1f, /// @brief NeKernel.
  kEPMLegacy   = 0x2f, /// @brief Legacy VMKernel.
  /// @note ... the rest is reserved for future OSes.
  kEPMInvalidOS = 0xff,
};

inline EPM_GUID kEPMNilGuid = {0x0U, 0x0U, 0x0U, {0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0}};

#endif // ifndef FIRMWAREKIT_EPM_H
