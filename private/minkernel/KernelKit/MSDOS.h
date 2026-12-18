// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026, Amlal El Mahrouss (amlal@nekernel.org)
// Licensed under the Apache License, Version 2.0 (see LICENSE file)
// Official repository: https://github.com/ne-app-eu/krnl

#ifndef KERNEL_KIT_MSDOS_H
#define KERNEL_KIT_MSDOS_H

#include <KernelKit/PE.h>
#include <NeKit/Config.h>

// Last Rev
// Sat Feb 24 CET 2024

#define kMagMz0 'M'
#define kMagMz1 'Z'

/// @note MS-DOS words are 16 bits and e_lfanew is a 32 bit offset: wider types move every field,
/// and e_lfanew must be read at offset 0x3C.
typedef Ne::Kernel::UInt16 DosWord;
typedef Ne::Kernel::Int32  DosLong;

typedef struct _DosHeader {
  Ne::Kernel::UInt8 eMagic[2];
  DosWord           eMagLen;
  DosWord           ePagesCount;
  DosWord           eCrlc;
  DosWord           eCParHdr;
  DosWord           eMinAlloc;
  DosWord           eMaxAlloc;
  DosWord           eStackSeg;
  DosWord           eStackPtr;
  DosWord           eChksum;
  DosWord           eIp;
  DosWord           eCs;
  DosWord           eLfarlc;
  DosWord           eOvno;
  DosWord           eRes[4];
  DosWord           eOemid;
  DosWord           eOeminfo;
  DosWord           eRes2[10];
  DosLong           eLfanew;
} DosHeader, *DosHeaderPtr;

/// @brief Size of the MS-DOS header, and the offset of e_lfanew inside it.
#define kDosHeaderSize (0x40U)
#define kDosLfanewOffset (0x3CU)

static_assert(sizeof(DosHeader) == kDosHeaderSize, "the MS-DOS header is 64 bytes");
static_assert(__builtin_offsetof(DosHeader, eLfanew) == kDosLfanewOffset,
              "e_lfanew lives at offset 0x3C");

#endif /* ifndef KERNEL_KIT_MSDOS_H */
