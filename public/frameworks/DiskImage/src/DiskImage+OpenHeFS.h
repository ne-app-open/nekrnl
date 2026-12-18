// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026, Amlal El Mahrouss (amlal@nekernel.org)
// Licensed under the Apache License, Version 2.0 (see LICENSE file)
// Official repository: https://github.com/ne-app-eu/krnl

#ifndef DI_SRC_DISKIMAGE_OPENHEFS_H
#define DI_SRC_DISKIMAGE_OPENHEFS_H

/// @file DiskImage+OpenHeFS.h
/// @brief Bridge between the System-side image writer and the kernel's OpenHeFS code.
/// @note Plain types only: SystemKit and the kernel's AntKit headers cannot share a
/// translation unit (their gib_cast/mib_cast macros differ).

namespace DI::OpenHeFS {

/// @brief What the kernel's OpenHeFS code needs from the System side.
struct DI_HEFS_IO final {
  /// @brief Reads or writes len bytes at a byte offset of the image; returns success.
  bool (*read)(void* ctx, unsigned long long offset, void* buf, unsigned long long len);
  bool (*write)(void* ctx, unsigned long long offset, void* buf, unsigned long long len);

  void* (*alloc)(unsigned long long len);
  void (*release)(void* ptr);

  /// @brief Called when the kernel code hits a runtime check or stop; must not return.
  void (*fatal)(const char* why);

  void*              ctx;
  unsigned long long size;     ///< Bytes of the whole disk image.
  unsigned long long sector;   ///< Sector size.
  unsigned long long part_lba; ///< First sector of the OpenHeFS partition.
};

/// @brief Formats the partition with OpenHeFS, then checks the result.
/// @return 0 on success, otherwise the kernel error code (or -1 when the check failed).
long long di_hefs_format(const DI_HEFS_IO& io, const char8_t* label);

} // namespace DI::OpenHeFS

#endif
