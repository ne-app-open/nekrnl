// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026, Amlal El Mahrouss (amlal@nekernel.org)
// Licensed under the Apache License, Version 2.0 (see LICENSE file)
// Official repository: https://github.com/ne-app-eu/krnl

#include <DiskImage/headers/DiskImage.h>
#include <SystemKit/Err.h>

#include <FSKit/NeFS.h>
#include <FirmwareKit/EPM.h>

/// @brief format NeFS over an EPM disk.
/// @param img disk image structure.
/// @return Status code upon completion.
SInt32 DI::DIFormatFilesystemNeFS(struct DI_DISK_IMAGE& img) {
  if (!img.sector_sz || (img.sector_sz % kDISectorSz != 0)) return kDIFailureStatus;
  if (*img.out_name == 0 || *img.disk_name == 0) return kDIFailureStatus;

  struct ::NEFS_ROOT_PARTITION_BLOCK rpb {};

  ::MmCopyMemory(rpb.PartitionName, (VoidPtr) img.disk_name, ::MmStrLen(img.disk_name));
  ::MmCopyMemory(rpb.Ident, (VoidPtr) kNeFSIdent, ::MmStrLen(kNeFSIdent));

  rpb.Version  = kNeFSVersionInteger;
  rpb.EpmBlock = kEPMBootBlockLba;

  rpb.StartCatalog = kNeFSCatalogStartAddress;
  rpb.CatalogCount = 0;

  rpb.DiskSize = img.disk_sz;

  rpb.SectorSize  = img.sector_sz;
  rpb.SectorCount = rpb.DiskSize / rpb.SectorSize;

  rpb.FreeSectors = rpb.SectorCount;
  rpb.FreeCatalog = rpb.DiskSize / sizeof(NEFS_CATALOG_STRUCT);

  if (img.disk_sz < kNeFSCatalogStartAddress || img.disk_sz % img.sector_sz != 0)
    return kDIFailureStatus;

  IORef handle = ::IoOpenFile(img.out_name, nullptr);

  if (!handle) {
    if (!::FsCreateFile(img.out_name)) return kDIFailureStatus;
    handle = ::IoOpenFile(img.out_name, nullptr);
  }

  if (!handle) return kDIFailureStatus;

  /// @note The kernel reads the root block at kNeFSRootCatalogStartAddress, past the EPM block:
  /// writing it at the current position (offset 0) destroyed the EPM block and was never found.
  Bool ok = ::IoSeekFile(handle, kNeFSRootCatalogStartAddress) == kNeFSRootCatalogStartAddress &&
            ::IoWriteFile(handle, (Char*) &rpb, sizeof(struct ::NEFS_ROOT_PARTITION_BLOCK)) ==
                ::kErrorSuccess;

  /// @note Give the image its full length, as DiskSize promises.
  if (ok) {
    UInt8        zero[kDISectorSz] = {};
    const UInt64 last              = img.disk_sz - kDISectorSz;

    ok = ::IoSeekFile(handle, last) == last &&
         ::IoWriteFile(handle, (Char*) zero, kDISectorSz) == ::kErrorSuccess;
  }

  ::IoCloseFile(handle);
  handle = nullptr;

  if (!ok) return kDIFailureStatus;

  return kDISuccessStatus;
}

// EOF
