// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026, Amlal El Mahrouss (amlal@nekernel.org)
// Licensed under the Apache License, Version 2.0 (see LICENSE file)
// Official repository: https://github.com/ne-app-eu/krnl

#include <DiskImage/headers/DiskImage.h>
#include <SystemKit/Err.h>

#include "DiskImage+OpenHeFS.h"

/// @file DiskImage+OpenHeFS.cpp
/// @brief Writes an OpenHeFS volume into a disk image, after its EPM boot block.
/// @note The format itself is the kernel's (DiskImage+OpenHeFSKernel.cc), so images always match
/// what the kernel mounts. The EPM block takes the first sectors; OpenHeFS starts on the next one.

/// @brief Size of the EPM boot block at the start of the image (see FirmwareKit/EPM.h).
#define kDIEpmBlockLen (512U)

namespace {
struct DiImage final {
  IORef fHandle{nullptr};
};

bool di_read(void* ctx, unsigned long long offset, void* buf, unsigned long long len) {
  auto img = static_cast<DiImage*>(ctx);

  if (::IoSeekFile(img->fHandle, offset) != offset) return false;
  return ::IoReadFileII(img->fHandle, buf, len) == kErrorSuccess;
}

bool di_write(void* ctx, unsigned long long offset, void* buf, unsigned long long len) {
  auto img = static_cast<DiImage*>(ctx);

  if (::IoSeekFile(img->fHandle, offset) != offset) return false;
  return ::IoWriteFile(img->fHandle, buf, len) == kErrorSuccess;
}

void* di_alloc(unsigned long long len) {
  return ::MmCreateHeap(len, 0);
}

void di_release(void* ptr) {
  ::MmDestroyHeap(ptr);
}

void di_fatal(const char* why) {
  ::PrintOut(nullptr, "DiskImage: OpenHeFS: fatal: %s\n", why);
  ::ThrExitMainThread(kDIFailureStatus);
}
} // namespace

/// @brief Format OpenHeFS over an EPM disk.
/// @param img disk image structure.
/// @return Status code upon completion.
SInt32 DI::DIFormatFilesystemOpenHeFS(struct DI_DISK_IMAGE& img) {
  if (img.sector_sz <= 0 || (img.sector_sz % kDISectorSz) != 0) return kDIFailureStatus;
  if (*img.out_name == 0 || *img.disk_name == 0) return kDIFailureStatus;
  if (img.disk_sz < kDIMinDiskSz || img.disk_sz % img.sector_sz != 0) return kDIFailureStatus;

  DiImage image;
  image.fHandle = ::IoOpenFile(img.out_name, nullptr);

  if (!image.fHandle) {
    if (!::FsCreateFile(img.out_name)) return kDIFailureStatus;
    image.fHandle = ::IoOpenFile(img.out_name, nullptr);
  }

  if (!image.fHandle) return kDIFailureStatus;

  const UInt64 sector = static_cast<UInt64>(img.sector_sz);

  OpenHeFS::DI_HEFS_IO io{};
  io.read     = di_read;
  io.write    = di_write;
  io.alloc    = di_alloc;
  io.release  = di_release;
  io.fatal    = di_fatal;
  io.ctx      = &image;
  io.size     = img.disk_sz;
  io.sector   = sector;
  io.part_lba = (kDIEpmBlockLen + sector - 1) / sector;

  char8_t label[kDIDiskNameLen + 1] = {};
  for (SizeT index = 0; index < kDIDiskNameLen && img.disk_name[index] != 0; ++index)
    label[index] = static_cast<char8_t>(img.disk_name[index]);

  long long status = OpenHeFS::di_hefs_format(io, label);

  /// @note Give the image its full length: the data region is never written by a format.
  if (status == 0) {
    UInt8 zero[kDISectorSz] = {};
    if (!di_write(&image, img.disk_sz - kDISectorSz, zero, kDISectorSz)) status = -1;
  }

  ::IoCloseFile(image.fHandle);
  image.fHandle = nullptr;

  return status == 0 ? kDISuccessStatus : kDIFailureStatus;
}
