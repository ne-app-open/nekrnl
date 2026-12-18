// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026, Amlal El Mahrouss (amlal@nekernel.org)
// Licensed under the Apache License, Version 2.0 (see LICENSE file)
// Official repository: https://github.com/ne-app-eu/krnl

#ifdef __FSKIT_INCLUDES_OPENHEFS__

#include <KernelKit/HeapMgr.h>
#include <KernelKit/KPC.h>
#include <NeKit/Crc32.h>
#include <NeKit/KString.h>
#include <NeKit/Utils.h>

#include "OpenHeFS+Detail.h"

/// @file OpenHeFS+Disk.cpp
/// @brief OpenHeFS byte-offset I/O and node (de)serialization.
/// @note Drives move whole sectors, while OpenHeFS addresses bytes; hefs_io bridges the two by
/// reading the covering sectors into a bounce buffer, and writing them back for writes.

namespace Ne::Kernel::Detail {

/// @brief Reads, and for writes patches then writes back, the sectors covering a byte range.
static Bool hefs_io(DriveTrait* mnt, UInt64 offset, VoidPtr buf, SizeT len, Bool is_write) {
  if (!mnt || !buf || len == 0 || !mnt->fInput || mnt->fSectorSz == 0) return NO;
  if (is_write && !mnt->fOutput) return NO;

  const SizeT  sector     = mnt->fSectorSz;
  const UInt64 first      = offset / sector;
  const UInt64 last       = (offset + len - 1) / sector;
  const SizeT  span       = static_cast<SizeT>(last - first + 1) * sector;
  const SizeT  head_bytes = static_cast<SizeT>(offset % sector);

  UInt8* bounce = static_cast<UInt8*>(mm_alloc_ptr(span, Yes, No));
  if (!bounce) return NO;

  mnt->fPacket.fPacketLba     = mnt->fLbaStart + first;
  mnt->fPacket.fPacketSize    = span;
  mnt->fPacket.fPacketContent = bounce;
  mnt->fPacket.fPacketGood    = YES;

  mnt->fInput(mnt->fPacket);

  Bool good = mnt->fPacket.fPacketGood;

  if (good && is_write) {
    rt_copy_memory(buf, bounce + head_bytes, len);

    mnt->fPacket.fPacketLba     = mnt->fLbaStart + first;
    mnt->fPacket.fPacketSize    = span;
    mnt->fPacket.fPacketContent = bounce;
    mnt->fPacket.fPacketGood    = YES;

    mnt->fOutput(mnt->fPacket);

    good = mnt->fPacket.fPacketGood;
  } else if (good) {
    rt_copy_memory(bounce + head_bytes, buf, len);
  }

  mm_free_ptr(bounce);

  if (!good) err_global_get() = kErrorDisk;
  return good;
}

Bool hefs_read(DriveTrait* mnt, UInt64 offset, VoidPtr buf, SizeT len) {
  if (len == kOpenHeFSBlockLen && hefs_txn_lookup(mnt, offset, buf)) return YES;
  return hefs_io(mnt, offset, buf, len, NO);
}

Bool hefs_write(DriveTrait* mnt, UInt64 offset, const VoidPtr buf, SizeT len) {
  return hefs_io(mnt, offset, buf, len, YES);
}

/// @brief CRC32 of a node computed with its checksum field zeroed, so it can be verified later.
template <typename Node> static UInt32 hefs_node_crc(const Node& node) {
  Node copy      = node;
  copy.fChecksum = 0;
  return ke_calculate_crc32(reinterpret_cast<VoidPtr>(&copy), static_cast<Int32>(sizeof(Node)));
}

template <typename Node> static Bool hefs_read_node(DriveTrait* mnt, UInt64 offset, Node& node) {
  if (!hefs_read(mnt, offset, &node, sizeof(Node))) return NO;

  /// @note Free slots are zero-filled and carry no checksum.
  if (node.fHashPath != 0 && hefs_node_crc(node) != node.fChecksum) {
    err_global_get() = kErrorDiskIsCorrupted;
    return NO;
  }

  return YES;
}

template <typename Node> static Bool hefs_write_node(DriveTrait* mnt, UInt64 offset, Node& node) {
  node.fChecksum = node.fHashPath != 0 ? hefs_node_crc(node) : 0;

  if (hefs_txn_stage(mnt, offset, &node)) return YES;
  return hefs_write(mnt, offset, &node, sizeof(Node));
}

Bool hefs_read_boot(DriveTrait* mnt, HEFS_BOOT_NODE& boot) {
  if (!hefs_read(mnt, 0, &boot, sizeof(HEFS_BOOT_NODE))) return NO;

  if (!KStringBuilder::Equals(boot.fMagic, kOpenHeFSMagic) || boot.fVersion != kOpenHeFSVersion) {
    err_global_get() = kErrorDisk;
    return NO;
  }

  if (hefs_node_crc(boot) != boot.fChecksum) {
    err_global_get() = kErrorDiskIsCorrupted;
    return NO;
  }

  return YES;
}

Bool hefs_write_boot(DriveTrait* mnt, HEFS_BOOT_NODE& boot) {
  boot.fChecksum = hefs_node_crc(boot);

  if (hefs_txn_stage(mnt, 0, &boot)) return YES;
  return hefs_write(mnt, 0, &boot, sizeof(HEFS_BOOT_NODE));
}

Bool hefs_read_dir(DriveTrait* mnt, UInt64 offset, HEFS_INDEX_NODE_DIRECTORY& dir) {
  return hefs_read_node(mnt, offset, dir);
}

Bool hefs_write_dir(DriveTrait* mnt, UInt64 offset, HEFS_INDEX_NODE_DIRECTORY& dir) {
  return hefs_write_node(mnt, offset, dir);
}

Bool hefs_read_inode(DriveTrait* mnt, UInt64 offset, HEFS_INDEX_NODE& node) {
  return hefs_read_node(mnt, offset, node);
}

Bool hefs_write_inode(DriveTrait* mnt, UInt64 offset, HEFS_INDEX_NODE& node) {
  return hefs_write_node(mnt, offset, node);
}

UInt64 hefs_hash_path(const Utf8Char* path) {
  if (!path || *path == 0) return 0;

  constexpr UInt64 kFnvBaseOffset  = 0xcbf29ce484222325ULL;
  constexpr UInt64 kFnvPrimeNumber = 0x100000001b3ULL;

  UInt64 hash = kFnvBaseOffset;

  while (*path) {
    hash ^= static_cast<UInt8>(*path++);
    hash *= kFnvPrimeNumber;
  }

  /// @note Stored big-endian so that other machines read the same hash.
  UInt64 swapped = 0;

  for (SizeT byte = 0; byte < sizeof(UInt64); ++byte) {
    swapped = (swapped << 8) | ((hash >> (byte * 8)) & 0xFF);
  }

  return swapped;
}

Bool hefs_write_block(DriveTrait* mnt, UInt64 offset, const VoidPtr data) {
  if (hefs_txn_stage(mnt, offset, data)) return YES;
  return hefs_write(mnt, offset, data, kOpenHeFSBlockLen);
}

} // namespace Ne::Kernel::Detail

#endif // ifdef __FSKIT_INCLUDES_OPENHEFS__
