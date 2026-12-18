// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026, Amlal El Mahrouss (amlal@nekernel.org)
// Licensed under the Apache License, Version 2.0 (see LICENSE file)
// Official repository: https://github.com/ne-app-eu/krnl

#ifdef __FSKIT_INCLUDES_OPENHEFS__

#include <KernelKit/KPC.h>
#include <NeKit/Utils.h>

#include "OpenHeFS+Detail.h"

/// @file OpenHeFS+Directory.cpp
/// @brief Directory entry chains and the parent/child relation between directories.
/// @note A directory's entries live in its tree node's fINSlices, then in continuation nodes
/// linked through fChild. Continuations sit in the directory region, carry the directory's
/// fHashPath and kOpenHeFSDirFlagContinuation, and are never in the red-black tree.

namespace Ne::Kernel::Detail {

namespace {
  /// @brief Most nodes a chain can have: one per directory slot. Bounds walks on a bad disk.
  UInt64 hefs_chain_limit(const HEFS_BOOT_NODE& boot) {
    return boot.fEndIND > boot.fStartIND ? (boot.fEndIND - boot.fStartIND) / kOpenHeFSBlockLen : 0;
  }

  Bool hefs_chain_corrupt() {
    err_global_get() = kErrorDiskIsCorrupted;
    return NO;
  }
} // namespace

Bool hefs_parent_path(const Utf8Char* dir, Utf8Char (&out)[kOpenHeFSFileNameLen + 1]) {
  if (!dir || dir[0] != kOpenHeFSSeparator) return NO;

  const SizeT len = urt_string_len(dir);
  if (len <= 1 || len > kOpenHeFSFileNameLen) return NO;

  SizeT last_sep = 0;
  for (SizeT index = 0; index < len; ++index) {
    if (dir[index] == kOpenHeFSSeparator) last_sep = index;
  }

  /// @note A trailing separator ("/a/") names no directory.
  if (last_sep + 1 == len) return NO;

  const SizeT parent_len = last_sep == 0 ? 1 : last_sep;

  rt_set_memory(out, 0, sizeof(out));
  for (SizeT index = 0; index < parent_len; ++index) out[index] = dir[index];

  return YES;
}

Bool hefs_dir_find_entry(DriveTrait* mnt, const HEFS_BOOT_NODE& boot, UInt64 head_off, UInt64 hash,
                         UInt8 kind, UInt64& holder_off, SizeT& slot, UInt64& inode_off,
                         HEFS_INDEX_NODE& node) {
  const UInt64 limit = hefs_chain_limit(boot);
  UInt64       at    = head_off;

  for (UInt64 depth = 0; at != 0; ++depth) {
    if (depth >= limit) return hefs_chain_corrupt();

    HEFS_INDEX_NODE_DIRECTORY dir{};
    if (!hefs_read_dir(mnt, at, dir)) return NO;

    for (SizeT index = 0; index < kOpenHeFSSliceCount; ++index) {
      if (dir.fINSlices[index] == 0) continue;

      if (!hefs_read_inode(mnt, dir.fINSlices[index], node)) return NO;

      if (node.fHashPath == hash && node.fKind == kind) {
        holder_off = at;
        slot       = index;
        inode_off  = dir.fINSlices[index];
        return YES;
      }
    }

    at = dir.fChild;
  }

  err_global_get() = kErrorFileNotFound;
  return NO;
}

Bool hefs_dir_add_entry(DriveTrait* mnt, const HEFS_BOOT_NODE& boot, UInt64 head_off,
                        UInt64 inode_off) {
  const UInt64 limit = hefs_chain_limit(boot);

  HEFS_INDEX_NODE_DIRECTORY head{};
  if (!hefs_read_dir(mnt, head_off, head)) return NO;

  UInt64 at   = head_off;
  UInt64 last = head_off;

  for (UInt64 depth = 0; at != 0; ++depth) {
    if (depth >= limit) return hefs_chain_corrupt();

    HEFS_INDEX_NODE_DIRECTORY dir{};
    if (!hefs_read_dir(mnt, at, dir)) return NO;

    for (SizeT index = 0; index < kOpenHeFSSliceCount; ++index) {
      if (dir.fINSlices[index] != 0) continue;

      dir.fINSlices[index] = inode_off;
      if (!hefs_write_dir(mnt, at, dir)) return NO;

      /// @note Re-read: when at is the head, the write above already changed it.
      if (!hefs_read_dir(mnt, head_off, head)) return NO;
      ++head.fEntryCount;
      return hefs_write_dir(mnt, head_off, head);
    }

    last = at;
    at   = dir.fChild;
  }

  /// @note Every node is full: append a continuation node.
  UInt64 next = 0;

  for (UInt64 offset = boot.fStartIND; offset + kOpenHeFSBlockLen <= boot.fEndIND;
       offset += kOpenHeFSBlockLen) {
    HEFS_INDEX_NODE_DIRECTORY probe{};
    if (!hefs_read(mnt, offset, &probe, sizeof(probe))) return NO;

    if (probe.fHashPath == 0) {
      next = offset;
      break;
    }
  }

  if (next == 0) {
    err_global_get() = kErrorDiskIsFull;
    return NO;
  }

  HEFS_INDEX_NODE_DIRECTORY cont{};
  cont.fHashPath    = head.fHashPath;
  cont.fFlags       = kOpenHeFSDirFlagContinuation;
  cont.fColor       = kOpenHeFSBlack;
  cont.fINSlices[0] = inode_off;

  if (!hefs_write_dir(mnt, next, cont)) return NO;

  HEFS_INDEX_NODE_DIRECTORY tail{};
  if (!hefs_read_dir(mnt, last, tail)) return NO;

  tail.fChild = next;
  if (!hefs_write_dir(mnt, last, tail)) return NO;

  if (!hefs_read_dir(mnt, head_off, head)) return NO;
  ++head.fEntryCount;

  return hefs_write_dir(mnt, head_off, head);
}

Bool hefs_dir_remove_entry(DriveTrait* mnt, UInt64 head_off, UInt64 holder_off, SizeT slot) {
  if (slot >= kOpenHeFSSliceCount) {
    err_global_get() = kErrorInvalidData;
    return NO;
  }

  HEFS_INDEX_NODE_DIRECTORY holder{};
  if (!hefs_read_dir(mnt, holder_off, holder)) return NO;

  holder.fINSlices[slot] = 0;
  if (!hefs_write_dir(mnt, holder_off, holder)) return NO;

  HEFS_INDEX_NODE_DIRECTORY head{};
  if (!hefs_read_dir(mnt, head_off, head)) return NO;

  if (head.fEntryCount == 0) return hefs_chain_corrupt();

  --head.fEntryCount;
  return hefs_write_dir(mnt, head_off, head);
}

Bool hefs_dir_free_chain(DriveTrait* mnt, const HEFS_BOOT_NODE& boot, UInt64 head_off) {
  const UInt64 limit = hefs_chain_limit(boot);

  HEFS_INDEX_NODE_DIRECTORY head{};
  if (!hefs_read_dir(mnt, head_off, head)) return NO;

  UInt64 at = head.fChild;

  for (UInt64 depth = 0; at != 0; ++depth) {
    if (depth >= limit) return hefs_chain_corrupt();

    HEFS_INDEX_NODE_DIRECTORY cont{};
    if (!hefs_read_dir(mnt, at, cont)) return NO;

    if (!(cont.fFlags & kOpenHeFSDirFlagContinuation) || cont.fHashPath != head.fHashPath)
      return hefs_chain_corrupt();

    const UInt64 next = cont.fChild;

    rt_set_memory(&cont, 0, sizeof(cont));
    if (!hefs_write_dir(mnt, at, cont)) return NO;

    at = next;
  }

  head.fChild = 0;
  return hefs_write_dir(mnt, head_off, head);
}

} // namespace Ne::Kernel::Detail

#endif // ifdef __FSKIT_INCLUDES_OPENHEFS__
