// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026, Amlal El Mahrouss (amlal@nekernel.org)
// Licensed under the Apache License, Version 2.0 (see LICENSE file)
// Official repository: https://github.com/ne-app-eu/krnl

#ifdef __FSKIT_INCLUDES_OPENHEFS__

#include <FSKit/OpenHeFS.h>
#include <KernelKit/HeapMgr.h>
#include <KernelKit/KPC.h>
#include <NeKit/KString.h>
#include <NeKit/KernelPanic.h>
#include <NeKit/Utils.h>
#include <modules/AHCI/AHCI.h>
#include <modules/ATA/ATA.h>

#include "OpenHeFS+Detail.h"

/// @file OpenHeFS+FileSystemParser.cpp
/// @brief OpenHeFS format, directory, index node and file data operations.
/// @note Layout (partition-relative byte offsets, see OpenHeFS.h):
/// [boot node][journal][directory slots: fStartIND..fEndIND][index node slots: fStartIN..fEndIN]
/// [cluster bitmap: fBitmap..][data clusters: fStartBlock..fEndBlock].
/// Directories are found through the red-black tree (OpenHeFS+Tree.cpp); index nodes through their
/// directory's fINSlices (and continuation nodes). A file's data is one contiguous extent of
/// clusters; growing past it relocates the file to a new extent and frees the old one.

#ifndef kOpenHeFSActiveEncoding
#define kOpenHeFSActiveEncoding kOpenHeFSEncodingFlagsUTF8
#endif

/// @brief Share of the partition given to directory nodes (1/300th) and index nodes (1/400th).
#define kOpenHeFSDirRatio (300U)
#define kOpenHeFSINodeRatio (400U)

/// @brief Smallest node regions a format accepts, in nodes.
#define kOpenHeFSMinDirNodes (16U)
#define kOpenHeFSMinINodes (16U)

/// @brief Chunk used to zero the node regions while formatting.
#define kOpenHeFSZeroChunk (64U * kOpenHeFSBlockLen)

namespace Ne::Kernel {

namespace Detail {
  static UInt64 hefs_round_up(UInt64 value, UInt64 to) {
    return ((value + to - 1) / to) * to;
  }

  static UInt64 hefs_data_offset(const HEFS_INDEX_NODE& node) {
    return (static_cast<UInt64>(node.fOffsetSliceHigh) << 32) | node.fOffsetSliceLow;
  }

  static Void hefs_set_data_offset(HEFS_INDEX_NODE& node, UInt64 offset) {
    node.fOffsetSliceLow  = static_cast<UInt32>(offset);
    node.fOffsetSliceHigh = static_cast<UInt32>(offset >> 32);
  }

  /// @brief Bytes the file's extent can hold (see hefs_extent_len), 0 when it has none.
  static UInt64 hefs_capacity(const HEFS_INDEX_NODE& node) {
    if (hefs_data_offset(node) == 0) return 0;
    return hefs_extent_len(node.fSize);
  }

  /// @brief Finds the first free node slot in [start, end).
  template <typename Node>
  static UInt64 hefs_find_free_slot(DriveTrait* mnt, UInt64 start, UInt64 end) {
    for (UInt64 offset = start; offset + kOpenHeFSBlockLen <= end; offset += kOpenHeFSBlockLen) {
      Node node{};

      if (!hefs_read(mnt, offset, &node, sizeof(Node))) return 0;
      if (node.fHashPath == 0) return offset;
    }

    err_global_get() = kErrorDiskIsFull;
    return 0;
  }

  static Bool hefs_zero_region(DriveTrait* mnt, UInt64 start, UInt64 end) {
    UInt8* zeros = static_cast<UInt8*>(mm_alloc_ptr(kOpenHeFSZeroChunk, Yes, No));
    if (!zeros) return NO;

    rt_set_memory(zeros, 0, kOpenHeFSZeroChunk);

    Bool good = YES;

    for (UInt64 offset = start; offset < end && good; offset += kOpenHeFSZeroChunk) {
      const UInt64 len = end - offset < kOpenHeFSZeroChunk ? end - offset : kOpenHeFSZeroChunk;
      good             = hefs_write(mnt, offset, zeros, static_cast<SizeT>(len));
    }

    mm_free_ptr(zeros);
    return good;
  }

  static Bool hefs_check_name(const Utf8Char* name) {
    if (!name || *name == 0 || urt_string_len(name) > kOpenHeFSFileNameLen) return NO;
    if (KStringBuilder::Equals(name, kOpenHeFSSearchAllStr)) return NO;

    for (SizeT index = 0; name[index] != 0; ++index) {
      if (name[index] == kOpenHeFSSeparator) return NO;
    }

    return YES;
  }

  static Bool hefs_check_dir(const Utf8Char* dir) {
    if (!dir || dir[0] != kOpenHeFSSeparator || urt_string_len(dir) > kOpenHeFSFileNameLen)
      return NO;
    return !KStringBuilder::Equals(dir, kOpenHeFSSearchAllStr);
  }

  /// @brief Reads the boot node and the directory named by dir.
  static Bool hefs_open_dir(DriveTrait* mnt, const Utf8Char* dir, HEFS_BOOT_NODE& boot,
                            UInt64& dir_off, HEFS_INDEX_NODE_DIRECTORY& dirent) {
    if (!hefs_read_boot(mnt, boot)) return NO;

    dir_off = hefs_ind_find(mnt, boot, hefs_hash_path(dir));

    if (dir_off == 0) {
      if (err_global_get() == kErrorSuccess) err_global_get() = kErrorDirectoryNotFound;
      return NO;
    }

    return hefs_read_dir(mnt, dir_off, dirent);
  }
  /// @brief Holds a metadata transaction open for one operation; aborts unless committed.
  class HeFSTxnScope final {
  public:
    explicit HeFSTxnScope(DriveTrait* mnt) : fOpen(hefs_txn_begin(mnt)) {}

    ~HeFSTxnScope() {
      if (fOpen && !fDone) hefs_txn_abort();
    }

    NE_COPY_DELETE(HeFSTxnScope)

    Bool IsOpen() const { return fOpen; }

    Bool Commit() {
      fDone = YES;
      return fOpen && hefs_txn_commit();
    }

  private:
    Bool fOpen{NO};
    Bool fDone{NO};
  };

  const Utf8Char* kDefaultDirs[] = {u8"/",      u8"/boot", u8"/system", u8"/network", u8"/devices",
                                    u8"/media", u8"/dev",  u8"/mnt",    u8"/mnt/c"};
} // namespace Detail

/// @brief Creates whichever default directories are missing, e.g. after a crash mid-format.
static Bool hefs_ensure_default_dirs(HeFileSystemParser& parser, DriveTrait* mnt) {
  for (const Utf8Char* dir : Detail::kDefaultDirs) {
    HEFS_BOOT_NODE boot{};
    if (!Detail::hefs_read_boot(mnt, boot)) return NO;

    if (Detail::hefs_ind_find(mnt, boot, Detail::hefs_hash_path(dir)) != 0) continue;
    if (err_global_get() == kErrorDiskIsCorrupted) return NO;

    if (!parser.CreateINodeDirectory(mnt, kOpenHeFSActiveEncoding, dir)) return NO;
  }

  err_global_get() = kErrorSuccess;
  return YES;
}

_Output Bool HeFileSystemParser::Recover(_Input DriveTrait* mnt) {
  if (!mnt) return NO;
  return Detail::hefs_journal_replay(mnt);
}

/// @brief Make an OpenHeFS volume out of the partition, unless one of this version is already
/// there.
/// @return If it was sucessful, see err_global_get().
_Output Bool HeFileSystemParser::Format(_Input _Output DriveTrait* mnt, _Input const Int32 flags,
                                        _Input const Utf8Char* vol_name) {
  if (!mnt || !vol_name) return NO;

  err_global_get() = kErrorSuccess;

  if (mnt->fVerify) {
    mnt->fVerify(mnt->fPacket);

    if (!mnt->fPacket.fPacketGood) {
      err_global_get() = kErrorDiskIsCorrupted;
      return NO;
    }
  }

  /// @note Replay first: the boot node itself may be in a committed, unapplied transaction.
  if (!this->Recover(mnt)) return NO;

  HEFS_BOOT_NODE boot{};

  if (Detail::hefs_read_boot(mnt, boot)) return hefs_ensure_default_dirs(*this, mnt);

  /// @note A current-version volume that fails its checksum is corrupted, not blank: refuse
  /// to format over it. Other versions are reformatted (see kOpenHeFSVersion).
  if (err_global_get() == kErrorDiskIsCorrupted) return NO;

  err_global_get() = kErrorSuccess;

  const UInt64 size = mnt->fLbaEnd > mnt->fLbaStart
                          ? (mnt->fLbaEnd - mnt->fLbaStart) * mnt->fSectorSz
                          : drv_std_get_size();

  if (size < kOpenHeFSMinimumDiskSize) {
    (Void)(kout << "OpenHeFS recommends at least 128 GiB of free space." << kendl);
  }

  const UInt64 dir_len = Detail::hefs_round_up(size / kOpenHeFSDirRatio, kOpenHeFSBlockLen);
  const UInt64 in_len  = Detail::hefs_round_up(size / kOpenHeFSINodeRatio, kOpenHeFSBlockLen);

  rt_set_memory(&boot, 0, sizeof(HEFS_BOOT_NODE));

  boot.fJournalLBA = kOpenHeFSJournalOffset;
  boot.fStartIND   = kOpenHeFSJournalOffset + kOpenHeFSJournalLen;
  boot.fEndIND     = boot.fStartIND + dir_len;
  boot.fStartIN    = boot.fEndIND;
  boot.fEndIN      = boot.fStartIN + in_len;

  /// @note The bitmap is sized for every cluster after the inodes, a slight over-estimate.
  const UInt64 max_clusters = size > boot.fEndIN ? (size - boot.fEndIN) / kOpenHeFSClusterLen : 0;
  const UInt64 bitmap_len   = Detail::hefs_round_up((max_clusters + 7) / 8, kOpenHeFSBlockLen);

  boot.fBitmap     = boot.fEndIN;
  boot.fStartBlock = Detail::hefs_round_up(boot.fBitmap + bitmap_len, kOpenHeFSClusterLen);

  const UInt64 clusters =
      size > boot.fStartBlock ? (size - boot.fStartBlock) / kOpenHeFSClusterLen : 0;

  boot.fEndBlock     = boot.fStartBlock + clusters * kOpenHeFSClusterLen;
  boot.fFreeClusters = clusters;
  boot.fAllocHint    = 0;

  if (dir_len < kOpenHeFSMinDirNodes * kOpenHeFSBlockLen ||
      in_len < kOpenHeFSMinINodes * kOpenHeFSBlockLen || clusters < kOpenHeFSMinINodes) {
    kout << "OpenHeFS: Error: Partition is too small to format.\r";
    err_global_get() = kErrorDiskIsFull;
    return NO;
  }

  /// @note Zeroing from the journal on clears its header, so no stale transaction survives.
  if (!Detail::hefs_zero_region(mnt, kOpenHeFSJournalOffset, boot.fStartBlock)) return NO;

  rt_copy_memory_safe((VoidPtr) kOpenHeFSMagic, boot.fMagic, kOpenHeFSMagicLen - 1,
                      sizeof(boot.fMagic));
  urt_copy_memory((VoidPtr) vol_name, boot.fVolName,
                  urt_string_len(vol_name) < kOpenHeFSPartNameLen ? urt_string_len(vol_name)
                                                                  : kOpenHeFSPartNameLen - 1);

  boot.fVersion     = kOpenHeFSVersion;
  boot.fSectorSize  = mnt->fSectorSz;
  boot.fSectorCount = size / mnt->fSectorSz;
  boot.fDiskSize    = size;
  boot.fDiskStatus  = kOpenHeFSStatusUnlocked;
  boot.fDiskFlags   = flags;
  boot.fEncoding    = kOpenHeFSActiveEncoding;
  boot.fVID         = kOpenHeFSInvalidVID;
  boot.fDiskKind = (mnt->fKind & kMassStorageDrive) ? kOpenHeFSMassStorageDevice : kOpenHeFSUnknown;

  if (!Detail::hefs_write_boot(mnt, boot)) return NO;

  return hefs_ensure_default_dirs(*this, mnt);
}

/// @brief Creates or removes a directory node.
_Output Bool HeFileSystemParser::INodeDirectoryCtlManip(_Input DriveTrait* mnt,
                                                        _Input const Int32 flags,
                                                        const Utf8Char*    dir,
                                                        const BOOL         delete_or_create) {
  if (!mnt || !Detail::hefs_check_dir(dir)) {
    err_global_get() = kErrorInvalidData;
    return NO;
  }

  Detail::HeFSTxnScope txn(mnt);
  if (!txn.IsOpen()) return NO;

  HEFS_BOOT_NODE boot{};
  if (!Detail::hefs_read_boot(mnt, boot)) return NO;

  const UInt64 hash     = Detail::hefs_hash_path(dir);
  const UInt64 existing = Detail::hefs_ind_find(mnt, boot, hash);

  if (existing == 0 && err_global_get() == kErrorDiskIsCorrupted) return NO;

  if (delete_or_create) {
    if (existing == 0) {
      err_global_get() = kErrorDirectoryNotFound;
      return NO;
    }

    HEFS_INDEX_NODE_DIRECTORY dirent{};
    if (!Detail::hefs_read_dir(mnt, existing, dirent)) return NO;

    /// @note Refuse to orphan files or subdirectories, and never remove the root.
    if (dirent.fEntryCount != 0 || dirent.fSubdirCount != 0 || dirent.fParentHash == 0) {
      err_global_get() = kErrorInvalidData;
      return NO;
    }

    const UInt64 parent_off = Detail::hefs_ind_find(mnt, boot, dirent.fParentHash);
    if (parent_off == 0) {
      err_global_get() = kErrorDiskIsCorrupted;
      return NO;
    }

    if (!Detail::hefs_dir_free_chain(mnt, boot, existing)) return NO;
    if (!Detail::hefs_ind_remove(mnt, boot, existing)) return NO;

    rt_set_memory(&dirent, 0, sizeof(HEFS_INDEX_NODE_DIRECTORY));
    if (!Detail::hefs_write_dir(mnt, existing, dirent)) return NO;

    HEFS_INDEX_NODE_DIRECTORY parent{};
    if (!Detail::hefs_read_dir(mnt, parent_off, parent)) return NO;

    if (parent.fSubdirCount == 0) {
      err_global_get() = kErrorDiskIsCorrupted;
      return NO;
    }

    --parent.fSubdirCount;
    if (!Detail::hefs_write_dir(mnt, parent_off, parent)) return NO;

    --boot.fINDCount;
  } else {
    if (existing != 0) {
      err_global_get() = kErrorInvalidData;
      return NO;
    }

    /// @note Every directory but the root needs an existing parent.
    Utf8Char parent_path[kOpenHeFSFileNameLen + 1];
    UInt64   parent_hash = 0;
    UInt64   parent_off  = 0;

    if (Detail::hefs_parent_path(dir, parent_path)) {
      parent_hash = Detail::hefs_hash_path(parent_path);
      parent_off  = Detail::hefs_ind_find(mnt, boot, parent_hash);

      if (parent_off == 0) {
        if (err_global_get() != kErrorDiskIsCorrupted) err_global_get() = kErrorDirectoryNotFound;
        return NO;
      }
    }

    const UInt64 slot =
        Detail::hefs_find_free_slot<HEFS_INDEX_NODE_DIRECTORY>(mnt, boot.fStartIND, boot.fEndIND);
    if (slot == 0) return NO;

    HEFS_INDEX_NODE_DIRECTORY dirent{};
    dirent.fHashPath   = hash;
    dirent.fFlags      = static_cast<UInt32>(flags) & ~kOpenHeFSDirFlagContinuation;
    dirent.fCreated    = YES;
    dirent.fParentHash = parent_hash;

    if (!Detail::hefs_write_dir(mnt, slot, dirent)) return NO;
    if (!Detail::hefs_ind_insert(mnt, boot, slot)) return NO;

    if (parent_off != 0) {
      HEFS_INDEX_NODE_DIRECTORY parent{};
      if (!Detail::hefs_read_dir(mnt, parent_off, parent)) return NO;

      ++parent.fSubdirCount;
      if (!Detail::hefs_write_dir(mnt, parent_off, parent)) return NO;
    }

    ++boot.fINDCount;
  }

  if (!Detail::hefs_write_boot(mnt, boot) || !txn.Commit()) return NO;

  err_global_get() = kErrorSuccess;
  return YES;
}

_Output Bool HeFileSystemParser::RemoveINodeDirectory(_Input DriveTrait* mnt,
                                                      _Input const Int32 flags,
                                                      const Utf8Char*    dir) {
  return this->INodeDirectoryCtlManip(mnt, flags, dir, YES);
}

_Output Bool HeFileSystemParser::CreateINodeDirectory(_Input DriveTrait* mnt,
                                                      _Input const Int32 flags,
                                                      const Utf8Char*    dir) {
  return this->INodeDirectoryCtlManip(mnt, flags, dir, NO);
}

_Output Bool HeFileSystemParser::DeleteINode(_Input DriveTrait* mnt, _Input const Int32 flags,
                                             const Utf8Char* dir, const Utf8Char* name,
                                             const UInt8 kind) {
  return this->INodeCtlManip(mnt, flags, dir, name, YES, kind);
}

_Output Bool HeFileSystemParser::CreateINode(_Input DriveTrait* mnt, _Input const Int32 flags,
                                             const Utf8Char* dir, const Utf8Char* name,
                                             const UInt8 kind) {
  return this->INodeCtlManip(mnt, flags, dir, name, NO, kind);
}

/// @brief Creates or deletes a file's index node inside a directory.
/// @note A new file gets one data block reserved up front.
_Output Bool HeFileSystemParser::INodeCtlManip(_Input DriveTrait* mnt, _Input const Int32 flags,
                                               const Utf8Char* dir, const Utf8Char* name,
                                               const BOOL delete_or_create, const UInt8 kind) {
  if (!mnt || !Detail::hefs_check_dir(dir) || !Detail::hefs_check_name(name) ||
      kind >= kOpenHeFSFileKindCount) {
    err_global_get() = kErrorInvalidData;
    return NO;
  }

  Detail::HeFSTxnScope txn(mnt);
  if (!txn.IsOpen()) return NO;

  HEFS_BOOT_NODE            boot{};
  HEFS_INDEX_NODE_DIRECTORY dirent{};
  UInt64                    dir_off = 0;

  if (!Detail::hefs_open_dir(mnt, dir, boot, dir_off, dirent)) return NO;

  const UInt64    hash       = Detail::hefs_hash_path(name);
  SizeT           slot       = 0;
  UInt64          holder_off = 0;
  UInt64          inode_off  = 0;
  HEFS_INDEX_NODE node{};

  const Bool found = Detail::hefs_dir_find_entry(mnt, boot, dir_off, hash, kind, holder_off, slot,
                                                 inode_off, node);

  if (!found && err_global_get() != kErrorFileNotFound) return NO;

  if (delete_or_create) {
    if (!found) return NO;

    const UInt64 extent = Detail::hefs_data_offset(node);
    const UInt64 size   = node.fSize;

    rt_set_memory(&node, 0, sizeof(HEFS_INDEX_NODE));
    if (!Detail::hefs_write_inode(mnt, inode_off, node)) return NO;
    if (!Detail::hefs_dir_remove_entry(mnt, dir_off, holder_off, slot)) return NO;

    if (extent != 0 && !Detail::hefs_extent_free(mnt, boot, extent, size)) return NO;
  } else {
    if (found) {
      err_global_get() = kErrorInvalidData;
      return NO;
    }

    inode_off = Detail::hefs_find_free_slot<HEFS_INDEX_NODE>(mnt, boot.fStartIN, boot.fEndIN);
    if (inode_off == 0) return NO;

    const UInt64 extent = Detail::hefs_extent_alloc(mnt, boot, kOpenHeFSClusterLen);
    if (extent == 0) return NO;

    rt_set_memory(&node, 0, sizeof(HEFS_INDEX_NODE));
    node.fHashPath = hash;
    node.fKind     = kind;
    node.fFlags    = static_cast<UInt32>(flags);
    node.fCreated  = YES;
    Detail::hefs_set_data_offset(node, extent);

    if (!Detail::hefs_write_inode(mnt, inode_off, node)) return NO;
    if (!Detail::hefs_dir_add_entry(mnt, boot, dir_off, inode_off)) return NO;
  }

  if (!Detail::hefs_write_boot(mnt, boot) || !txn.Commit()) return NO;

  err_global_get() = kErrorSuccess;
  return YES;
}

_Output Bool HeFileSystemParser::FetchINode(_Input DriveTrait* mnt, const Utf8Char* dir,
                                            const Utf8Char* name, const UInt8 kind,
                                            HEFS_INDEX_NODE& node, UInt64& offset) {
  if (!mnt || !Detail::hefs_check_dir(dir) || !Detail::hefs_check_name(name)) {
    err_global_get() = kErrorInvalidData;
    return NO;
  }

  HEFS_BOOT_NODE            boot{};
  HEFS_INDEX_NODE_DIRECTORY dirent{};
  UInt64                    dir_off = 0;

  if (!Detail::hefs_open_dir(mnt, dir, boot, dir_off, dirent)) return NO;

  SizeT  slot       = 0;
  UInt64 holder_off = 0;

  if (!Detail::hefs_dir_find_entry(mnt, boot, dir_off, Detail::hefs_hash_path(name), kind,
                                   holder_off, slot, offset, node))
    return NO;

  err_global_get() = kErrorSuccess;
  return YES;
}

/// @brief Whether a file of this kind exists in dir.
_Output Bool HeFileSystemParser::INodeExists(_Input DriveTrait* mnt, const Utf8Char* dir,
                                             const Utf8Char* name, const UInt8 kind) {
  HEFS_INDEX_NODE node{};
  UInt64          offset = 0;

  return this->FetchINode(mnt, dir, name, kind, node, offset);
}

_Output SizeT HeFileSystemParser::ReadINode(_Input DriveTrait* mnt, const HEFS_INDEX_NODE& node,
                                            UInt64 pos, VoidPtr buf, SizeT len) {
  if (!mnt || !buf || node.fHashPath == 0 || pos >= node.fSize) return 0;

  const SizeT count = node.fSize - pos < len ? static_cast<SizeT>(node.fSize - pos) : len;

  if (count == 0 || !Detail::hefs_read(mnt, Detail::hefs_data_offset(node) + pos, buf, count))
    return 0;

  return count;
}

_Output Bool HeFileSystemParser::WriteINode(_Input DriveTrait* mnt, UInt64 offset, UInt64 pos,
                                            const VoidPtr data, SizeT len) {
  if (!mnt || !data || len == 0) {
    err_global_get() = kErrorInvalidData;
    return NO;
  }

  Detail::HeFSTxnScope txn(mnt);
  if (!txn.IsOpen()) return NO;

  HEFS_BOOT_NODE  boot{};
  HEFS_INDEX_NODE node{};

  if (!Detail::hefs_read_boot(mnt, boot) || !Detail::hefs_read_inode(mnt, offset, node)) return NO;

  if (node.fHashPath == 0) {
    err_global_get() = kErrorFileNotFound;
    return NO;
  }

  if (node.fFlags & kOpenHeFSFlagsReadOnly) {
    kout << "OpenHeFS: Error: File is read-only\r";
    err_global_get() = kErrorInvalidData;
    return NO;
  }

  /// @note fSize is 32-bit on disk; refuse what it cannot describe.
  constexpr UInt64 kMaxFileSize = 0xFFFFFFFFULL;

  if (pos > kMaxFileSize || len > kMaxFileSize - pos) {
    err_global_get() = kErrorInvalidData;
    return NO;
  }

  const UInt64 new_size   = pos + len > node.fSize ? pos + len : node.fSize;
  Bool         boot_dirty = NO;
  UInt64       old_extent = 0;
  const UInt64 old_size   = node.fSize;

  if (new_size > Detail::hefs_capacity(node)) {
    const UInt64 extent = Detail::hefs_extent_alloc(mnt, boot, new_size);
    if (extent == 0) return NO;

    old_extent = Detail::hefs_data_offset(node);

    /// @note Copy the bytes that stay ahead of pos into the new extent.
    const UInt64 keep = pos < node.fSize ? pos : node.fSize;

    if (keep > 0) {
      VoidPtr old_data = mm_alloc_ptr(static_cast<SizeT>(keep), Yes, No);
      if (!old_data) return NO;

      const Bool moved = Detail::hefs_read(mnt, Detail::hefs_data_offset(node), old_data,
                                           static_cast<SizeT>(keep)) &&
                         Detail::hefs_write(mnt, extent, old_data, static_cast<SizeT>(keep));

      mm_free_ptr(old_data);
      if (!moved) return NO;
    }

    Detail::hefs_set_data_offset(node, extent);
    boot_dirty = YES;
  }

  /// @note A write past the end leaves a gap; zero it so stale disk contents never leak out.
  if (pos > node.fSize &&
      !Detail::hefs_zero_region(mnt, Detail::hefs_data_offset(node) + node.fSize,
                                Detail::hefs_data_offset(node) + pos))
    return NO;

  if (!Detail::hefs_write(mnt, Detail::hefs_data_offset(node) + pos, data, len)) return NO;

  node.fSize = static_cast<UInt32>(new_size);

  /// @note Data is already on disk; the node and boot updates land together or not at all.
  if (!Detail::hefs_write_inode(mnt, offset, node)) return NO;

  /// @note Freed only now that the node points at the new extent.
  if (old_extent != 0 && !Detail::hefs_extent_free(mnt, boot, old_extent, old_size)) return NO;

  if (boot_dirty && !Detail::hefs_write_boot(mnt, boot)) return NO;
  if (!txn.Commit()) return NO;

  err_global_get() = kErrorSuccess;
  return YES;
}

_Output Bool HeFileSystemParser::INodeManip(_Input DriveTrait* mnt, VoidPtr block, SizeT block_sz,
                                            const Utf8Char* dir, const Utf8Char* name,
                                            const UInt8 kind, const BOOL is_input) {
  if (!block || block_sz == 0) {
    err_global_get() = kErrorInvalidData;
    return NO;
  }

  HEFS_INDEX_NODE node{};
  UInt64          offset = 0;

  if (!this->FetchINode(mnt, dir, name, kind, node, offset)) return NO;

  if (is_input) {
    rt_set_memory(block, 0, block_sz);
    this->ReadINode(mnt, node, 0, block, block_sz);
    return YES;
  }

  return this->ReplaceINode(mnt, offset, block, block_sz);
}

/// @brief Truncates then writes from the start, in one transaction: a crash leaves either the
/// old contents or the new ones, never a truncated file.
_Output Bool HeFileSystemParser::ReplaceINode(_Input DriveTrait* mnt, UInt64 offset,
                                              const VoidPtr data, SizeT len) {
  if (!mnt || !data || len == 0) {
    err_global_get() = kErrorInvalidData;
    return NO;
  }

  Detail::HeFSTxnScope txn(mnt);
  if (!txn.IsOpen()) return NO;

  HEFS_INDEX_NODE node{};
  if (!Detail::hefs_read_inode(mnt, offset, node)) return NO;

  if (node.fHashPath == 0) {
    err_global_get() = kErrorFileNotFound;
    return NO;
  }

  /// @note Overwriting the live extent in place would break all-or-nothing: detach it, write
  /// the new contents to a fresh extent, then free the old one, all in this transaction.
  const UInt64 old_extent = Detail::hefs_data_offset(node);
  const UInt64 old_size   = node.fSize;

  node.fSize = 0;
  Detail::hefs_set_data_offset(node, 0);
  if (!Detail::hefs_write_inode(mnt, offset, node)) return NO;

  if (!this->WriteINode(mnt, offset, 0, data, len)) return NO;

  if (old_extent != 0) {
    HEFS_BOOT_NODE boot{};
    if (!Detail::hefs_read_boot(mnt, boot)) return NO;
    if (!Detail::hefs_extent_free(mnt, boot, old_extent, old_size)) return NO;
    if (!Detail::hefs_write_boot(mnt, boot)) return NO;
  }

  return txn.Commit();
}

STATIC IMountpoint kMountpoint;

/// @brief Initialize the OpenHeFS filesystem.
/// @return To check its status, see err_local_get().
Boolean OpenHeFS::fs_init_openhefs(Void) {
  io_construct_main_drive(kMountpoint.A());

  if (kMountpoint.A().fPacket.fPacketReadOnly == YES) {
    kout << "OpenHeFS: Error: Main disk cannot be mounted (read-only media).\r";
    return YES;
  }

  return HeFileSystemParser{}.Format(&kMountpoint.A(), kOpenHeFSActiveEncoding,
                                     kOpenHeFSDefaultVolumeName);
}

} // namespace Ne::Kernel

#endif // ifdef __FSKIT_INCLUDES_OPENHEFS__
