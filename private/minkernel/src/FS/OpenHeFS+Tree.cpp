// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026, Amlal El Mahrouss (amlal@nekernel.org)
// Licensed under the Apache License, Version 2.0 (see LICENSE file)
// Official repository: https://github.com/ne-app-eu/krnl

#ifdef __FSKIT_INCLUDES_OPENHEFS__

#include <KernelKit/KPC.h>

#include "OpenHeFS+Detail.h"

/// @file OpenHeFS+Tree.cpp
/// @brief Red-black tree of directory nodes, keyed by fHashPath, stored on disk.
/// @note Links are partition-relative offsets with 0 as nil; fPrev is the left child, fNext the
/// right child. Nil nodes count as black. The algorithms follow CLRS (insert/delete fixups),
/// with every node access going through the disk, and boot.fRootIND holding the root.

namespace Ne::Kernel::Detail {

namespace {
  enum class IndLink {
    kLeft,
    kRight,
    kParent
  };

  /// @brief Disk-backed accessors; any I/O failure latches fFailed and stops the algorithm.
  struct IndTree final {
    DriveTrait*     fMnt;
    HEFS_BOOT_NODE& fBoot;
    Bool            fFailed{NO};

    Bool Load(UInt64 off, HEFS_INDEX_NODE_DIRECTORY& dir) {
      if (fFailed || off == 0) return NO;
      if (!hefs_read_dir(fMnt, off, dir)) fFailed = YES;
      return !fFailed;
    }

    Bool Store(UInt64 off, HEFS_INDEX_NODE_DIRECTORY& dir) {
      if (fFailed) return NO;
      if (!hefs_write_dir(fMnt, off, dir)) fFailed = YES;
      return !fFailed;
    }

    UInt64 Get(UInt64 off, IndLink link) {
      HEFS_INDEX_NODE_DIRECTORY dir{};
      if (!Load(off, dir)) return 0;

      switch (link) {
      case IndLink::kLeft:
        return dir.fPrev;
      case IndLink::kRight:
        return dir.fNext;
      case IndLink::kParent:
        return dir.fParent;
      }

      return 0;
    }

    Void Set(UInt64 off, IndLink link, UInt64 value) {
      if (off == 0) return;

      HEFS_INDEX_NODE_DIRECTORY dir{};
      if (!Load(off, dir)) return;

      switch (link) {
      case IndLink::kLeft:
        dir.fPrev = value;
        break;
      case IndLink::kRight:
        dir.fNext = value;
        break;
      case IndLink::kParent:
        dir.fParent = value;
        break;
      }

      Store(off, dir);
    }

    Bool IsRed(UInt64 off) {
      if (off == 0) return NO;

      HEFS_INDEX_NODE_DIRECTORY dir{};
      return Load(off, dir) && dir.fColor == kOpenHeFSRed;
    }

    Void Paint(UInt64 off, UInt8 color) {
      if (off == 0) return;

      HEFS_INDEX_NODE_DIRECTORY dir{};
      if (!Load(off, dir)) return;

      dir.fColor = color;
      Store(off, dir);
    }

    UInt64 Key(UInt64 off) {
      HEFS_INDEX_NODE_DIRECTORY dir{};
      return Load(off, dir) ? dir.fHashPath : 0;
    }

    /// @brief Replaces child old_child of parent (or the root) with new_child.
    Void ReplaceChild(UInt64 parent, UInt64 old_child, UInt64 new_child) {
      if (parent == 0)
        fBoot.fRootIND = new_child;
      else if (Get(parent, IndLink::kLeft) == old_child)
        Set(parent, IndLink::kLeft, new_child);
      else
        Set(parent, IndLink::kRight, new_child);
    }

    /// @brief Rotates x down to the side `side`, lifting its child on the other side.
    Void Rotate(UInt64 x, IndLink side) {
      const IndLink other = side == IndLink::kLeft ? IndLink::kRight : IndLink::kLeft;

      const UInt64 y = Get(x, other);
      if (y == 0) return;

      const UInt64 inner = Get(y, side);

      Set(x, other, inner);
      if (inner) Set(inner, IndLink::kParent, x);

      const UInt64 parent = Get(x, IndLink::kParent);

      Set(y, IndLink::kParent, parent);
      ReplaceChild(parent, x, y);

      Set(y, side, x);
      Set(x, IndLink::kParent, y);
    }

    Void InsertFixup(UInt64 z) {
      while (!fFailed && IsRed(Get(z, IndLink::kParent))) {
        const UInt64  parent  = Get(z, IndLink::kParent);
        const UInt64  grand   = Get(parent, IndLink::kParent);
        const Bool    on_left = Get(grand, IndLink::kLeft) == parent;
        const IndLink side    = on_left ? IndLink::kLeft : IndLink::kRight;
        const IndLink other   = on_left ? IndLink::kRight : IndLink::kLeft;
        const UInt64  uncle   = Get(grand, other);

        if (IsRed(uncle)) {
          Paint(parent, kOpenHeFSBlack);
          Paint(uncle, kOpenHeFSBlack);
          Paint(grand, kOpenHeFSRed);
          z = grand;
          continue;
        }

        if (Get(parent, other) == z) {
          z = parent;
          Rotate(z, side);
        }

        const UInt64 new_parent = Get(z, IndLink::kParent);
        const UInt64 new_grand  = Get(new_parent, IndLink::kParent);

        Paint(new_parent, kOpenHeFSBlack);
        Paint(new_grand, kOpenHeFSRed);
        Rotate(new_grand, other);
      }

      Paint(fBoot.fRootIND, kOpenHeFSBlack);
    }

    /// @brief Fixes a double-black at x (possibly nil), whose parent is x_parent.
    Void RemoveFixup(UInt64 x, UInt64 x_parent) {
      while (!fFailed && x != fBoot.fRootIND && !IsRed(x) && x_parent != 0) {
        const Bool    on_left = Get(x_parent, IndLink::kLeft) == x;
        const IndLink side    = on_left ? IndLink::kLeft : IndLink::kRight;
        const IndLink other   = on_left ? IndLink::kRight : IndLink::kLeft;
        UInt64        sibling = Get(x_parent, other);

        if (IsRed(sibling)) {
          Paint(sibling, kOpenHeFSBlack);
          Paint(x_parent, kOpenHeFSRed);
          Rotate(x_parent, side);
          sibling = Get(x_parent, other);
        }

        if (!IsRed(Get(sibling, side)) && !IsRed(Get(sibling, other))) {
          Paint(sibling, kOpenHeFSRed);
          x        = x_parent;
          x_parent = Get(x, IndLink::kParent);
          continue;
        }

        if (!IsRed(Get(sibling, other))) {
          Paint(Get(sibling, side), kOpenHeFSBlack);
          Paint(sibling, kOpenHeFSRed);
          Rotate(sibling, other);
          sibling = Get(x_parent, other);
        }

        Paint(sibling, IsRed(x_parent) ? kOpenHeFSRed : kOpenHeFSBlack);
        Paint(x_parent, kOpenHeFSBlack);
        Paint(Get(sibling, other), kOpenHeFSBlack);
        Rotate(x_parent, side);

        x = fBoot.fRootIND;
        break;
      }

      Paint(x, kOpenHeFSBlack);
    }
  };
} // namespace

UInt64 hefs_ind_find(DriveTrait* mnt, const HEFS_BOOT_NODE& boot, UInt64 hash) {
  UInt64 cursor = boot.fRootIND;
  SizeT  depth  = 0;

  /// @note A valid red-black tree is at most 2*log2(n+1) deep; the bound only stops a corrupted,
  /// cyclic tree from looping forever.
  const SizeT kMaxDepth =
      static_cast<SizeT>((boot.fEndIND - boot.fStartIND) / kOpenHeFSBlockLen) + 1;

  while (cursor != 0 && depth++ <= kMaxDepth) {
    HEFS_INDEX_NODE_DIRECTORY dir{};
    if (!hefs_read_dir(mnt, cursor, dir)) return 0;

    if (dir.fHashPath == hash) return cursor;

    cursor = hash < dir.fHashPath ? dir.fPrev : dir.fNext;
  }

  if (cursor != 0) err_global_get() = kErrorDiskIsCorrupted;
  return 0;
}

Bool hefs_ind_insert(DriveTrait* mnt, HEFS_BOOT_NODE& boot, UInt64 offset) {
  IndTree tree{mnt, boot};

  HEFS_INDEX_NODE_DIRECTORY node{};
  if (!tree.Load(offset, node) || node.fHashPath == 0) return NO;

  UInt64 parent = 0;
  UInt64 cursor = boot.fRootIND;

  while (cursor != 0 && !tree.fFailed) {
    const UInt64 key = tree.Key(cursor);

    if (key == node.fHashPath) {
      err_global_get() = kErrorInvalidData;
      return NO;
    }

    parent = cursor;
    cursor = tree.Get(cursor, node.fHashPath < key ? IndLink::kLeft : IndLink::kRight);
  }

  if (tree.fFailed) return NO;

  node.fParent = parent;
  node.fPrev   = 0;
  node.fNext   = 0;
  node.fChild  = 0;
  node.fColor  = kOpenHeFSRed;

  if (!tree.Store(offset, node)) return NO;

  if (parent == 0)
    boot.fRootIND = offset;
  else
    tree.Set(parent, node.fHashPath < tree.Key(parent) ? IndLink::kLeft : IndLink::kRight, offset);

  tree.InsertFixup(offset);

  return !tree.fFailed;
}

Bool hefs_ind_remove(DriveTrait* mnt, HEFS_BOOT_NODE& boot, UInt64 offset) {
  IndTree tree{mnt, boot};

  HEFS_INDEX_NODE_DIRECTORY z{};
  if (!tree.Load(offset, z)) return NO;

  UInt64 x        = 0;
  UInt64 x_parent = 0;
  Bool   was_red  = z.fColor == kOpenHeFSRed;

  if (z.fPrev == 0 || z.fNext == 0) {
    x        = z.fPrev != 0 ? z.fPrev : z.fNext;
    x_parent = z.fParent;

    tree.ReplaceChild(z.fParent, offset, x);
    if (x) tree.Set(x, IndLink::kParent, z.fParent);
  } else {
    /// @note Two children: splice in the successor (minimum of the right subtree).
    UInt64 y = z.fNext;
    while (UInt64 left = tree.Get(y, IndLink::kLeft)) y = left;

    if (tree.fFailed) return NO;

    was_red = tree.IsRed(y);
    x       = tree.Get(y, IndLink::kRight);

    if (tree.Get(y, IndLink::kParent) == offset) {
      x_parent = y;
    } else {
      x_parent = tree.Get(y, IndLink::kParent);

      tree.ReplaceChild(x_parent, y, x);
      if (x) tree.Set(x, IndLink::kParent, x_parent);

      tree.Set(y, IndLink::kRight, z.fNext);
      tree.Set(z.fNext, IndLink::kParent, y);
    }

    tree.ReplaceChild(z.fParent, offset, y);
    tree.Set(y, IndLink::kParent, z.fParent);

    tree.Set(y, IndLink::kLeft, z.fPrev);
    tree.Set(z.fPrev, IndLink::kParent, y);

    tree.Paint(y, z.fColor);
  }

  if (!was_red) tree.RemoveFixup(x, x_parent);

  return !tree.fFailed;
}

} // namespace Ne::Kernel::Detail

#endif // ifdef __FSKIT_INCLUDES_OPENHEFS__
