// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026, Amlal El Mahrouss (amlal@nekernel.org)
// Licensed under the Apache License, Version 2.0 (see LICENSE file)
// Official repository: https://github.com/ne-app-eu/krnl

#ifdef __FSKIT_INCLUDES_OPENHEFS__

#include <KernelKit/KPC.h>
#include <NeKit/Utils.h>

#include "OpenHeFS+Detail.h"

/// @file OpenHeFS+Alloc.cpp
/// @brief Data cluster bitmap: next-fit allocation of contiguous extents, and freeing.
/// @note Bitmap blocks go through hefs_write_block, so they commit with the nodes that use them.
/// Callers free an extent only after the nodes that referenced it no longer do, so a freed
/// extent cannot be reused for new data before the transaction that freed it commits.

namespace Ne::Kernel::Detail {

namespace {
  UInt64 hefs_cluster_count(const HEFS_BOOT_NODE& boot) {
    return boot.fEndBlock > boot.fStartBlock
               ? (boot.fEndBlock - boot.fStartBlock) / kOpenHeFSClusterLen
               : 0;
  }

  /// @brief One cached bitmap block; written back when another block is needed or on Flush.
  class BitmapCursor final {
  public:
    BitmapCursor(DriveTrait* mnt, const HEFS_BOOT_NODE& boot) : fMnt(mnt), fBase(boot.fBitmap) {}

    NE_COPY_DELETE(BitmapCursor)

    /// @return 1 when used, 0 when free, -1 on I/O failure.
    Int32 Get(UInt64 cluster) {
      if (!this->Load(cluster / kOpenHeFSBitsPerBitmapBlock)) return -1;

      const UInt64 bit = cluster % kOpenHeFSBitsPerBitmapBlock;
      return (fData[bit / 8] >> (bit % 8)) & 1;
    }

    Bool Set(UInt64 cluster, Bool used) {
      if (!this->Load(cluster / kOpenHeFSBitsPerBitmapBlock)) return NO;

      const UInt64 bit  = cluster % kOpenHeFSBitsPerBitmapBlock;
      const UInt8  mask = static_cast<UInt8>(1U << (bit % 8));

      if (used)
        fData[bit / 8] |= mask;
      else
        fData[bit / 8] &= static_cast<UInt8>(~mask);

      fDirty = YES;
      return YES;
    }

    Bool Flush() {
      if (!fDirty) return YES;

      fDirty = NO;
      return hefs_write_block(fMnt, fBase + fBlock * kOpenHeFSBlockLen, fData);
    }

  private:
    Bool Load(UInt64 block) {
      if (fLoaded && block == fBlock) return YES;
      if (!this->Flush()) return NO;

      fLoaded = hefs_read(fMnt, fBase + block * kOpenHeFSBlockLen, fData, kOpenHeFSBlockLen);
      fBlock  = block;

      return fLoaded;
    }

    DriveTrait* fMnt{};
    UInt64      fBase{};
    UInt64      fBlock{};
    Bool        fLoaded{NO};
    Bool        fDirty{NO};
    UInt8       fData[kOpenHeFSBlockLen]{};
  };
} // namespace

UInt64 hefs_extent_len(UInt64 size) {
  const UInt64 bytes = size > 0 ? size : 1;
  return ((bytes + kOpenHeFSClusterLen - 1) / kOpenHeFSClusterLen) * kOpenHeFSClusterLen;
}

UInt64 hefs_extent_alloc(DriveTrait* mnt, HEFS_BOOT_NODE& boot, UInt64 bytes) {
  const UInt64 total = hefs_cluster_count(boot);
  const UInt64 need  = hefs_extent_len(bytes) / kOpenHeFSClusterLen;

  if (need == 0 || need > boot.fFreeClusters || need > total) {
    err_global_get() = kErrorDiskIsFull;
    return 0;
  }

  BitmapCursor bitmap(mnt, boot);

  /// @note Next-fit: search [hint, total), then [0, hint). A run never wraps past the end.
  const UInt64 hint = boot.fAllocHint < total ? boot.fAllocHint : 0;

  for (UInt64 pass = 0; pass < 2; ++pass) {
    UInt64       start = pass == 0 ? hint : 0;
    const UInt64 stop  = pass == 0 ? total : hint + need - 1;
    UInt64       run   = 0;

    for (UInt64 cluster = start; cluster < stop && cluster < total; ++cluster) {
      const Int32 used = bitmap.Get(cluster);
      if (used < 0) return 0;

      if (used) {
        run   = 0;
        start = cluster + 1;
        continue;
      }

      if (++run < need) continue;

      for (UInt64 index = start; index < start + need; ++index) {
        if (!bitmap.Set(index, YES)) return 0;
      }

      if (!bitmap.Flush()) return 0;

      boot.fAllocHint = start + need < total ? start + need : 0;
      boot.fFreeClusters -= need;

      return boot.fStartBlock + start * kOpenHeFSClusterLen;
    }
  }

  err_global_get() = kErrorDiskIsFull;
  return 0;
}

Bool hefs_extent_free(DriveTrait* mnt, HEFS_BOOT_NODE& boot, UInt64 offset, UInt64 bytes) {
  const UInt64 total = hefs_cluster_count(boot);
  const UInt64 count = hefs_extent_len(bytes) / kOpenHeFSClusterLen;

  if (offset < boot.fStartBlock || (offset - boot.fStartBlock) % kOpenHeFSClusterLen != 0) {
    err_global_get() = kErrorDiskIsCorrupted;
    return NO;
  }

  const UInt64 first = (offset - boot.fStartBlock) / kOpenHeFSClusterLen;

  if (first >= total || count > total - first) {
    err_global_get() = kErrorDiskIsCorrupted;
    return NO;
  }

  BitmapCursor bitmap(mnt, boot);

  for (UInt64 cluster = first; cluster < first + count; ++cluster) {
    const Int32 used = bitmap.Get(cluster);
    if (used < 0) return NO;

    /// @note Freeing a free cluster means two owners or a bad node: stop before it spreads.
    if (used == 0) {
      err_global_get() = kErrorDiskIsCorrupted;
      return NO;
    }

    if (!bitmap.Set(cluster, NO)) return NO;
  }

  if (!bitmap.Flush()) return NO;

  boot.fFreeClusters += count;
  return YES;
}

} // namespace Ne::Kernel::Detail

#endif // ifdef __FSKIT_INCLUDES_OPENHEFS__
