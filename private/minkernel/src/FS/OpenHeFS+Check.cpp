// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026, Amlal El Mahrouss (amlal@nekernel.org)
// Licensed under the Apache License, Version 2.0 (see LICENSE file)
// Official repository: https://github.com/ne-app-eu/krnl

#ifdef __FSKIT_INCLUDES_OPENHEFS__

#include <KernelKit/HeapMgr.h>
#include <KernelKit/KPC.h>
#include <NeKit/Utils.h>

#include "OpenHeFS+Detail.h"

/// @file OpenHeFS+Check.cpp
/// @brief Read-only consistency check of an OpenHeFS volume (the engine behind chk.anfs).
/// @note Checks, in order: boot node, journal, directory tree, directory chains and hierarchy,
/// index nodes, then data extents against the cluster bitmap. Memory use is one bit per
/// directory slot, index node slot and cluster, plus one counter per directory slot.

namespace Ne::Kernel::Detail {

namespace {
  class BitSet final {
  public:
    explicit BitSet(UInt64 bits) {
      const SizeT bytes = static_cast<SizeT>((bits + 7) / 8);
      fData             = static_cast<UInt8*>(mm_alloc_ptr(bytes > 0 ? bytes : 1, Yes, No));
      if (fData) rt_set_memory(fData, 0, bytes > 0 ? bytes : 1);
    }

    ~BitSet() {
      if (fData) mm_free_ptr(fData);
    }

    NE_COPY_DELETE(BitSet)

    Bool IsValid() const { return fData != nullptr; }

    /// @return The bit's previous value.
    Bool TestAndSet(UInt64 bit) {
      const Bool was = this->Test(bit);
      fData[bit / 8] |= static_cast<UInt8>(1U << (bit % 8));
      return was;
    }

    Bool Test(UInt64 bit) const { return (fData[bit / 8] >> (bit % 8)) & 1; }

  private:
    UInt8* fData{nullptr};
  };

  struct CheckState final {
    DriveTrait*     fMnt;
    HEFS_BOOT_NODE  fBoot;
    HeFSCheckReport fReport;
    VoidPtr         fContext;
    UInt64          fProblems{0};
    Bool            fIoFailed{NO};

    Void Report(const Char* what, UInt64 where) {
      ++fProblems;
      if (fReport) fReport(fContext, what, where);
    }

    UInt64 DirSlots() const { return (fBoot.fEndIND - fBoot.fStartIND) / kOpenHeFSBlockLen; }
    UInt64 INodeSlots() const { return (fBoot.fEndIN - fBoot.fStartIN) / kOpenHeFSBlockLen; }
    UInt64 Clusters() const { return (fBoot.fEndBlock - fBoot.fStartBlock) / kOpenHeFSClusterLen; }

    UInt64 DirIndex(UInt64 off) const { return (off - fBoot.fStartIND) / kOpenHeFSBlockLen; }

    Bool IsDirOffset(UInt64 off) const {
      return off >= fBoot.fStartIND && off + kOpenHeFSBlockLen <= fBoot.fEndIND &&
             (off - fBoot.fStartIND) % kOpenHeFSBlockLen == 0;
    }

    Bool IsINodeOffset(UInt64 off) const {
      return off >= fBoot.fStartIN && off + kOpenHeFSBlockLen <= fBoot.fEndIN &&
             (off - fBoot.fStartIN) % kOpenHeFSBlockLen == 0;
    }
  };

  Bool hefs_check_layout(CheckState& st) {
    const HEFS_BOOT_NODE& b = st.fBoot;

    const Bool ordered = b.fJournalLBA == kOpenHeFSJournalOffset &&
                         b.fStartIND >= kOpenHeFSJournalOffset + kOpenHeFSJournalLen &&
                         b.fStartIND < b.fEndIND && b.fEndIND <= b.fStartIN &&
                         b.fStartIN < b.fEndIN && b.fEndIN <= b.fBitmap &&
                         b.fBitmap < b.fStartBlock && b.fStartBlock <= b.fEndBlock &&
                         b.fEndBlock <= b.fDiskSize && b.fStartBlock % kOpenHeFSClusterLen == 0;

    if (!ordered) {
      st.Report("boot node regions are out of order or misaligned", 0);
      return NO;
    }

    if (b.fBitmap + (st.Clusters() + 7) / 8 > b.fStartBlock) {
      st.Report("cluster bitmap overlaps the data region", b.fBitmap);
      return NO;
    }

    return YES;
  }

  /// @return Black height, or -1 when the subtree is invalid (already reported).
  Int32 hefs_check_tree(CheckState& st, BitSet& in_tree, UInt64 off, UInt64 parent, UInt64 lo,
                        UInt64 hi, UInt64 depth, UInt64& count) {
    if (off == 0) return 1;

    if (!st.IsDirOffset(off) || depth > st.DirSlots()) {
      st.Report("tree link points outside the directory region", off);
      return -1;
    }

    if (in_tree.TestAndSet(st.DirIndex(off))) {
      st.Report("tree node reached twice (cycle or shared child)", off);
      return -1;
    }

    HEFS_INDEX_NODE_DIRECTORY dir{};
    if (!hefs_read_dir(st.fMnt, off, dir)) {
      st.Report("tree node unreadable or fails its checksum", off);
      return -1;
    }

    if (dir.fHashPath == 0 || (dir.fFlags & kOpenHeFSDirFlagContinuation)) {
      st.Report("tree holds a free or continuation node", off);
      return -1;
    }

    if (dir.fParent != parent) st.Report("tree parent link is wrong", off);
    if (dir.fHashPath < lo || dir.fHashPath > hi) st.Report("tree is out of key order", off);

    if (dir.fColor != kOpenHeFSRed && dir.fColor != kOpenHeFSBlack) {
      st.Report("tree node has no valid color", off);
      return -1;
    }

    if (dir.fColor == kOpenHeFSRed) {
      const UInt64 children[] = {dir.fPrev, dir.fNext};

      for (UInt64 child : children) {
        HEFS_INDEX_NODE_DIRECTORY c{};
        if (child && st.IsDirOffset(child) && hefs_read_dir(st.fMnt, child, c) &&
            c.fColor == kOpenHeFSRed)
          st.Report("red tree node has a red child", off);
      }
    }

    ++count;

    const UInt64 key = dir.fHashPath;
    const Int32  left =
        hefs_check_tree(st, in_tree, dir.fPrev, off, lo, key ? key - 1 : 0, depth + 1, count);
    const Int32 right = hefs_check_tree(st, in_tree, dir.fNext, off, key + 1, hi, depth + 1, count);

    if (left < 0 || right < 0) return -1;

    if (left != right) {
      st.Report("tree black heights differ", off);
      return -1;
    }

    return left + (dir.fColor == kOpenHeFSBlack ? 1 : 0);
  }

  /// @brief Marks an index node's extent in the shadow bitmap.
  Void hefs_check_extent(CheckState& st, BitSet& shadow, const HEFS_INDEX_NODE& node,
                         UInt64 inode_off) {
    const UInt64 extent = (static_cast<UInt64>(node.fOffsetSliceHigh) << 32) | node.fOffsetSliceLow;
    if (extent == 0) return;

    const UInt64 len = hefs_extent_len(node.fSize);

    if (extent < st.fBoot.fStartBlock ||
        (extent - st.fBoot.fStartBlock) % kOpenHeFSClusterLen != 0 ||
        extent + len > st.fBoot.fEndBlock) {
      st.Report("file extent lies outside the data region", inode_off);
      return;
    }

    const UInt64 first = (extent - st.fBoot.fStartBlock) / kOpenHeFSClusterLen;

    for (UInt64 cluster = first; cluster < first + len / kOpenHeFSClusterLen; ++cluster) {
      if (shadow.TestAndSet(cluster)) {
        st.Report("two files share a data cluster", inode_off);
        return;
      }
    }
  }

  /// @brief Walks one directory's chain: continuation links, entries, their index nodes.
  Void hefs_check_chain(CheckState& st, BitSet& in_chain, BitSet& inodes, BitSet& shadow,
                        UInt64 head_off, const HEFS_INDEX_NODE_DIRECTORY& head) {
    UInt64 entries = 0;
    UInt64 at      = head_off;

    for (UInt64 depth = 0; at != 0; ++depth) {
      if (!st.IsDirOffset(at) || depth > st.DirSlots()) {
        st.Report("continuation link points outside the directory region", head_off);
        return;
      }

      HEFS_INDEX_NODE_DIRECTORY dir{};
      if (!hefs_read_dir(st.fMnt, at, dir)) {
        st.Report("directory chain node unreadable or fails its checksum", at);
        return;
      }

      if (at != head_off) {
        if (in_chain.TestAndSet(st.DirIndex(at))) {
          st.Report("continuation node shared or looped", at);
          return;
        }

        if (!(dir.fFlags & kOpenHeFSDirFlagContinuation) || dir.fHashPath != head.fHashPath)
          st.Report("continuation node does not belong to its directory", at);
      }

      for (SizeT index = 0; index < kOpenHeFSSliceCount; ++index) {
        const UInt64 inode_off = dir.fINSlices[index];
        if (inode_off == 0) continue;

        ++entries;

        if (!st.IsINodeOffset(inode_off)) {
          st.Report("directory entry points outside the index node region", at);
          continue;
        }

        if (inodes.TestAndSet((inode_off - st.fBoot.fStartIN) / kOpenHeFSBlockLen)) {
          st.Report("index node listed by two directory entries", inode_off);
          continue;
        }

        HEFS_INDEX_NODE node{};
        if (!hefs_read_inode(st.fMnt, inode_off, node) || node.fHashPath == 0) {
          st.Report("directory entry names a free or corrupted index node", inode_off);
          continue;
        }

        if (node.fKind >= kOpenHeFSFileKindCount)
          st.Report("index node has an unknown kind", inode_off);

        hefs_check_extent(st, shadow, node, inode_off);
      }

      at = dir.fChild;
    }

    if (entries != head.fEntryCount) st.Report("directory entry count is wrong", head_off);
  }
} // namespace

Int64 hefs_check_volume(DriveTrait* mnt, HeFSCheckReport report, VoidPtr context) {
  if (!mnt) return -1;

  CheckState st{mnt, {}, report, context};

  if (!hefs_read_boot(mnt, st.fBoot)) {
    st.Report("boot node missing, of another version, or fails its checksum", 0);
    return static_cast<Int64>(st.fProblems);
  }

  if (!hefs_check_layout(st)) return static_cast<Int64>(st.fProblems);

  HEFS_JOURNAL_HEADER header{};
  if (!hefs_read(mnt, kOpenHeFSJournalOffset, &header, sizeof(header))) return -1;

  if (header.fMagic == kOpenHeFSJournalMagic) {
    st.Report("journal holds a transaction not yet replayed (mount to apply it)",
              kOpenHeFSJournalOffset);
    return static_cast<Int64>(st.fProblems);
  }

  BitSet in_tree(st.DirSlots()), in_chain(st.DirSlots()), inodes(st.INodeSlots()),
      shadow(st.Clusters());

  UInt32* subdirs = static_cast<UInt32*>(
      mm_alloc_ptr(static_cast<SizeT>(st.DirSlots() * sizeof(UInt32)) + 1, Yes, No));

  if (!in_tree.IsValid() || !in_chain.IsValid() || !inodes.IsValid() || !shadow.IsValid() ||
      !subdirs) {
    if (subdirs) mm_free_ptr(subdirs);
    err_global_get() = kErrorDiskIsFull;
    return -1;
  }

  rt_set_memory(subdirs, 0, static_cast<SizeT>(st.DirSlots() * sizeof(UInt32)));

  /// 1. The tree.
  UInt64 tree_count = 0;

  if (st.fBoot.fRootIND != 0) {
    HEFS_INDEX_NODE_DIRECTORY root{};
    if (st.IsDirOffset(st.fBoot.fRootIND) && hefs_read_dir(mnt, st.fBoot.fRootIND, root) &&
        root.fColor != kOpenHeFSBlack)
      st.Report("tree root is not black", st.fBoot.fRootIND);
  }

  hefs_check_tree(st, in_tree, st.fBoot.fRootIND, 0, 0, ~0ULL, 0, tree_count);

  if (tree_count != st.fBoot.fINDCount) st.Report("boot node directory count is wrong", 0);

  /// 2. Every directory: in the tree, parent present, chain and entries sound.
  for (UInt64 index = 0; index < st.DirSlots(); ++index) {
    const UInt64              off = st.fBoot.fStartIND + index * kOpenHeFSBlockLen;
    HEFS_INDEX_NODE_DIRECTORY dir{};

    if (!hefs_read_dir(mnt, off, dir)) {
      st.Report("directory node fails its checksum", off);
      continue;
    }

    if (dir.fHashPath == 0 || (dir.fFlags & kOpenHeFSDirFlagContinuation)) continue;

    if (!in_tree.Test(index)) st.Report("directory not reachable from the tree", off);

    if (dir.fParentHash != 0) {
      const UInt64 parent = hefs_ind_find(mnt, st.fBoot, dir.fParentHash);

      if (parent == 0 || !st.IsDirOffset(parent))
        st.Report("directory's parent does not exist", off);
      else
        ++subdirs[st.DirIndex(parent)];
    } else if (dir.fHashPath != hefs_hash_path(kOpenHeFSRootDirectoryU8)) {
      st.Report("directory other than the root has no parent", off);
    }

    hefs_check_chain(st, in_chain, inodes, shadow, off, dir);
  }

  /// 3. Subdirectory counts, and continuation nodes no chain reached.
  for (UInt64 index = 0; index < st.DirSlots(); ++index) {
    const UInt64              off = st.fBoot.fStartIND + index * kOpenHeFSBlockLen;
    HEFS_INDEX_NODE_DIRECTORY dir{};

    if (!hefs_read_dir(mnt, off, dir) || dir.fHashPath == 0) continue;

    if (dir.fFlags & kOpenHeFSDirFlagContinuation) {
      if (!in_chain.Test(index)) st.Report("orphaned continuation node", off);
      continue;
    }

    if (dir.fSubdirCount != subdirs[index]) st.Report("directory subdirectory count is wrong", off);
  }

  mm_free_ptr(subdirs);

  /// 4. Index nodes no directory lists.
  for (UInt64 index = 0; index < st.INodeSlots(); ++index) {
    const UInt64    off = st.fBoot.fStartIN + index * kOpenHeFSBlockLen;
    HEFS_INDEX_NODE node{};

    if (!hefs_read(mnt, off, &node, sizeof(node))) return -1;
    if (node.fHashPath != 0 && !inodes.Test(index)) st.Report("orphaned index node", off);
  }

  /// 5. The cluster bitmap against the extents actually in use.
  UInt8  block[kOpenHeFSBlockLen];
  UInt64 free_count = 0;

  for (UInt64 cluster = 0; cluster < st.Clusters(); ++cluster) {
    const UInt64 bit = cluster % kOpenHeFSBitsPerBitmapBlock;

    if (bit == 0 &&
        !hefs_read(mnt,
                   st.fBoot.fBitmap + (cluster / kOpenHeFSBitsPerBitmapBlock) * kOpenHeFSBlockLen,
                   block, kOpenHeFSBlockLen))
      return -1;

    const Bool marked = (block[bit / 8] >> (bit % 8)) & 1;
    const Bool used   = shadow.Test(cluster);

    if (!marked) ++free_count;

    if (used && !marked) {
      st.Report("cluster in use by a file is marked free",
                st.fBoot.fStartBlock + cluster * kOpenHeFSClusterLen);
    } else if (marked && !used) {
      st.Report("cluster marked used but no file owns it (leak)",
                st.fBoot.fStartBlock + cluster * kOpenHeFSClusterLen);
    }
  }

  if (free_count != st.fBoot.fFreeClusters) st.Report("boot node free cluster count is wrong", 0);

  return static_cast<Int64>(st.fProblems);
}

} // namespace Ne::Kernel::Detail

#endif // ifdef __FSKIT_INCLUDES_OPENHEFS__
