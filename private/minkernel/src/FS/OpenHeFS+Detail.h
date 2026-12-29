// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026, Amlal El Mahrouss (amlal@nekernel.org)
// Licensed under the Apache License, Version 2.0 (see LICENSE file)
// Official repository: https://github.com/ne-app-eu/krnl

#ifndef FS_OpenHeFS_DETAIL_H
#define FS_OpenHeFS_DETAIL_H

#include <FSKit/OpenHeFS.h>
#include <KernelKit/DriveMgr.h>

/// @file OpenHeFS+Detail.h
/// @brief OpenHeFS internals shared by the parser, the directory tree and the host tests.
/// @note Every offset here is a byte offset from the start of the partition (see OpenHeFS.h).

namespace Ne::Kernel::Detail {

/// @brief Reads len bytes at a partition-relative byte offset.
/// @note Works on whole sectors underneath, so offset and len need no alignment.
Bool hefs_read(DriveTrait* mnt, UInt64 offset, VoidPtr buf, SizeT len);

/// @brief Writes len bytes at a partition-relative byte offset (read-modify-write of sectors).
Bool hefs_write(DriveTrait* mnt, UInt64 offset, const VoidPtr buf, SizeT len);

/// @brief Reads and verifies the boot node.
/// @return NO when unreadable, not OpenHeFS, of another version, or failing its checksum.
Bool hefs_read_boot(DriveTrait* mnt, HEFS_BOOT_NODE& boot);

/// @brief Stamps the boot node's checksum and writes it.
Bool hefs_write_boot(DriveTrait* mnt, HEFS_BOOT_NODE& boot);

/// @brief Reads a directory node; an in-use node (fHashPath != 0) must pass its checksum.
Bool hefs_read_dir(DriveTrait* mnt, UInt64 offset, HEFS_INDEX_NODE_DIRECTORY& dir);

/// @brief Stamps a directory node's checksum and writes it.
Bool hefs_write_dir(DriveTrait* mnt, UInt64 offset, HEFS_INDEX_NODE_DIRECTORY& dir);

/// @brief Reads an index node; an in-use node (fHashPath != 0) must pass its checksum.
Bool hefs_read_inode(DriveTrait* mnt, UInt64 offset, HEFS_INDEX_NODE& node);

/// @brief Stamps an index node's checksum and writes it.
Bool hefs_write_inode(DriveTrait* mnt, UInt64 offset, HEFS_INDEX_NODE& node);

/// @brief Starts staging node writes for drive mnt; nests, only the outermost commit applies.
/// @note One writer at a time: OpenHeFS metadata operations are not reentrant across threads.
Bool hefs_txn_begin(DriveTrait* mnt);

/// @brief Commits the outermost transaction through the journal.
Bool hefs_txn_commit();

/// @brief Drops every staged write of the outermost transaction; nothing reaches the disk.
Void hefs_txn_abort();

/// @brief Stages a 512-byte node image in the open transaction of mnt.
/// @return NO when no transaction is open for mnt (the caller writes through).
Bool hefs_txn_stage(DriveTrait* mnt, UInt64 offset, const VoidPtr data);

/// @brief Reads a staged node image, so a transaction sees its own writes.
Bool hefs_txn_lookup(DriveTrait* mnt, UInt64 offset, VoidPtr out);

/// @brief Replays a committed journal transaction left by a crash, then clears it.
Bool hefs_journal_replay(DriveTrait* mnt);

/// @brief Writes an empty journal header (used by format).
Bool hefs_journal_reset(DriveTrait* mnt);

/// @brief Writes the parent of "/a/b" ("/a") or of "/a" ("/") into out.
/// @return NO for the root, which has no parent, and for malformed paths.
Bool hefs_parent_path(const Utf8Char* dir, Utf8Char (&out)[kOpenHeFSFileNameLen + 1]);

/// @brief Finds an entry by name hash and kind across a directory and its continuation nodes.
/// @param holder_off receives the node holding the entry, slot its fINSlices index.
Bool hefs_dir_find_entry(DriveTrait* mnt, const HEFS_BOOT_NODE& boot, UInt64 head_off, UInt64 hash,
                         UInt8 kind, UInt64& holder_off, SizeT& slot, UInt64& inode_off,
                         HEFS_INDEX_NODE& node);

/// @brief Records inode_off in the first free slot, appending a continuation node when full.
Bool hefs_dir_add_entry(DriveTrait* mnt, const HEFS_BOOT_NODE& boot, UInt64 head_off,
                        UInt64 inode_off);

/// @brief Clears a slot found by hefs_dir_find_entry.
Bool hefs_dir_remove_entry(DriveTrait* mnt, UInt64 head_off, UInt64 holder_off, SizeT slot);

/// @brief Frees every continuation node of a directory (used when it is removed).
Bool hefs_dir_free_chain(DriveTrait* mnt, const HEFS_BOOT_NODE& boot, UInt64 head_off);

/// @brief Bytes an extent of a file of this size occupies: whole clusters, at least one.
UInt64 hefs_extent_len(UInt64 size);

/// @brief Allocates a contiguous extent of at least bytes from the cluster bitmap.
/// @return Its partition-relative offset, 0 when no run is free (kErrorDiskIsFull).
/// @note Updates boot's hint and free count: the caller writes boot in the same transaction.
UInt64 hefs_extent_alloc(DriveTrait* mnt, HEFS_BOOT_NODE& boot, UInt64 bytes);

/// @brief Returns an extent to the bitmap. Call only after nothing references it.
Bool hefs_extent_free(DriveTrait* mnt, HEFS_BOOT_NODE& boot, UInt64 offset, UInt64 bytes);

/// @brief Writes one 512-byte metadata block, through the open transaction if any.
Bool hefs_write_block(DriveTrait* mnt, UInt64 offset, const VoidPtr data);

/// @brief Receives each problem hefs_check_volume finds: a description and the byte offset of
/// the node or cluster concerned.
typedef Void (*HeFSCheckReport)(VoidPtr context, const Char* what, UInt64 where);

/// @brief Read-only consistency check of a whole volume.
/// @return Number of problems found (0 = consistent), -1 on I/O or memory failure.
Int64 hefs_check_volume(DriveTrait* mnt, HeFSCheckReport report, VoidPtr context);

/// @brief FNV-1a hash of a path, as stored in fHashPath.
UInt64 hefs_hash_path(const Utf8Char* path);

/// @brief Finds a directory node by path hash in the red-black tree.
/// @return The node's offset, 0 when absent or on I/O failure (see err_global_get()).
UInt64 hefs_ind_find(DriveTrait* mnt, const HEFS_BOOT_NODE& boot, UInt64 hash);

/// @brief Links an already-written directory node into the tree and rebalances.
/// @note Updates boot.fRootIND in memory; the caller writes the boot node afterwards.
Bool hefs_ind_insert(DriveTrait* mnt, HEFS_BOOT_NODE& boot, UInt64 offset);

/// @brief Unlinks a directory node from the tree and rebalances; the slot itself is untouched.
/// @note Updates boot.fRootIND in memory; the caller writes the boot node afterwards.
Bool hefs_ind_remove(DriveTrait* mnt, HEFS_BOOT_NODE& boot, UInt64 offset);

} // namespace Ne::Kernel::Detail

#endif // ifndef FS_OpenHeFS_DETAIL_H

// EOF
