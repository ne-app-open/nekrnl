// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026, Amlal El Mahrouss (amlal@nekernel.org)
// Licensed under the Apache License, Version 2.0 (see LICENSE file)
// Official repository: https://github.com/ne-app-eu/krnl

#ifdef __FSKIT_INCLUDES_OPENHEFS__

#include <KernelKit/HeapMgr.h>
#include <KernelKit/KPC.h>
#include <NeKit/Crc32.h>
#include <NeKit/Utils.h>

#include "OpenHeFS+Detail.h"

/// @file OpenHeFS+Journal.cpp
/// @brief OpenHeFS metadata transactions and crash recovery (see HEFS_JOURNAL_HEADER).
/// @note Ordering is what makes this crash-safe: records and offsets reach the journal before
/// the header, and the header before any home location. A crash before the header leaves the
/// disk untouched; a crash after it is repaired by replaying the records at mount. File data is
/// written outside transactions but always before the metadata that references it.

namespace Ne::Kernel::Detail {

namespace {
  constexpr UInt64 kRecordsOffset =
      kOpenHeFSJournalOffset + (1U + kOpenHeFSJournalTableBlocks) * kOpenHeFSBlockLen;

  struct HeFSStaged final {
    UInt64 fOffset;
    UInt8  fData[kOpenHeFSBlockLen];
  };

  struct HeFSTxn final {
    DriveTrait* fMnt{nullptr};
    HeFSStaged* fStaged{nullptr};
    UInt64*     fOffsets{nullptr};
    SizeT       fCount{0};
    SizeT       fCapacity{0};
    SizeT       fDepth{0};
    UInt64      fSequence{0};
    Bool        fFailed{NO};
  };

  HeFSTxn gTxn;

  Void hefs_txn_release() {
    if (gTxn.fStaged) mm_free_ptr(gTxn.fStaged);
    if (gTxn.fOffsets) mm_free_ptr(gTxn.fOffsets);

    gTxn.fStaged   = nullptr;
    gTxn.fOffsets  = nullptr;
    gTxn.fMnt      = nullptr;
    gTxn.fCount    = 0;
    gTxn.fCapacity = 0;
    gTxn.fDepth    = 0;
    gTxn.fFailed   = NO;
  }

  UInt32 hefs_header_crc(const HEFS_JOURNAL_HEADER& header) {
    HEFS_JOURNAL_HEADER copy = header;
    copy.fHeaderChecksum     = 0;
    return ke_calculate_crc32(reinterpret_cast<VoidPtr>(&copy), sizeof(HEFS_JOURNAL_HEADER));
  }

  /// @brief CRC32 over the offsets then the records, chained block by block.
  UInt32 hefs_payload_crc(const UInt64* offsets, const UInt8* records, SizeT count) {
    UInt32 crc = ke_calculate_crc32(reinterpret_cast<VoidPtr>(const_cast<UInt64*>(offsets)),
                                    static_cast<Int32>(count * sizeof(UInt64)));

    for (SizeT index = 0; index < count; ++index) {
      UInt8 block[kOpenHeFSBlockLen + sizeof(UInt32)];

      rt_copy_memory(const_cast<UInt8*>(records + index * kOpenHeFSBlockLen), block,
                     kOpenHeFSBlockLen);
      rt_copy_memory(&crc, block + kOpenHeFSBlockLen, sizeof(UInt32));

      crc = ke_calculate_crc32(block, sizeof(block));
    }

    return crc;
  }

  Bool hefs_write_header(DriveTrait* mnt, HEFS_JOURNAL_HEADER& header) {
    header.fHeaderChecksum = hefs_header_crc(header);
    return hefs_write(mnt, kOpenHeFSJournalOffset, &header, sizeof(HEFS_JOURNAL_HEADER));
  }
} // namespace

Bool hefs_txn_stage(DriveTrait* mnt, UInt64 offset, const VoidPtr data) {
  if (gTxn.fDepth == 0 || gTxn.fMnt != mnt) return NO;

  for (SizeT index = 0; index < gTxn.fCount; ++index) {
    if (gTxn.fStaged[index].fOffset == offset) {
      rt_copy_memory(data, gTxn.fStaged[index].fData, kOpenHeFSBlockLen);
      return YES;
    }
  }

  if (gTxn.fCount == kOpenHeFSJournalCapacity) {
    /// @note Too large for the journal: fail the whole transaction rather than apply part of it.
    gTxn.fFailed     = YES;
    err_global_get() = kErrorDiskIsFull;
    return YES;
  }

  if (gTxn.fCount == gTxn.fCapacity) {
    const SizeT grown = gTxn.fCapacity * 2 < kOpenHeFSJournalCapacity ? gTxn.fCapacity * 2
                                                                      : kOpenHeFSJournalCapacity;
    auto bigger       = static_cast<HeFSStaged*>(mm_alloc_ptr(sizeof(HeFSStaged) * grown, Yes, No));

    if (!bigger) {
      gTxn.fFailed     = YES;
      err_global_get() = kErrorDiskIsFull;
      return YES;
    }

    rt_copy_memory(gTxn.fStaged, bigger, sizeof(HeFSStaged) * gTxn.fCount);
    mm_free_ptr(gTxn.fStaged);

    gTxn.fStaged   = bigger;
    gTxn.fCapacity = grown;
  }

  gTxn.fStaged[gTxn.fCount].fOffset = offset;
  rt_copy_memory(data, gTxn.fStaged[gTxn.fCount].fData, kOpenHeFSBlockLen);
  ++gTxn.fCount;

  return YES;
}

Bool hefs_txn_lookup(DriveTrait* mnt, UInt64 offset, VoidPtr out) {
  if (gTxn.fDepth == 0 || gTxn.fMnt != mnt) return NO;

  for (SizeT index = 0; index < gTxn.fCount; ++index) {
    if (gTxn.fStaged[index].fOffset == offset) {
      rt_copy_memory(gTxn.fStaged[index].fData, out, kOpenHeFSBlockLen);
      return YES;
    }
  }

  return NO;
}

Bool hefs_txn_begin(DriveTrait* mnt) {
  if (!mnt) return NO;

  if (gTxn.fDepth > 0) {
    if (gTxn.fMnt != mnt) return NO;

    ++gTxn.fDepth;
    return YES;
  }

  constexpr SizeT kInitialStaged = 16;

  gTxn.fStaged =
      static_cast<HeFSStaged*>(mm_alloc_ptr(sizeof(HeFSStaged) * kInitialStaged, Yes, No));
  gTxn.fCapacity = kInitialStaged;
  gTxn.fOffsets =
      static_cast<UInt64*>(mm_alloc_ptr(kOpenHeFSJournalTableBlocks * kOpenHeFSBlockLen, Yes, No));

  if (!gTxn.fStaged || !gTxn.fOffsets) {
    hefs_txn_release();
    err_global_get() = kErrorDiskIsFull;
    return NO;
  }

  gTxn.fMnt   = mnt;
  gTxn.fDepth = 1;
  gTxn.fCount = 0;

  return YES;
}

Void hefs_txn_abort() {
  if (gTxn.fDepth == 0) return;

  gTxn.fFailed = YES;

  if (--gTxn.fDepth == 0) hefs_txn_release();
}

Bool hefs_txn_commit() {
  if (gTxn.fDepth == 0) return NO;

  if (--gTxn.fDepth > 0) return !gTxn.fFailed;

  DriveTrait* mnt   = gTxn.fMnt;
  const SizeT count = gTxn.fCount;
  Bool        good  = !gTxn.fFailed;

  if (good && count > 0) {
    rt_set_memory(gTxn.fOffsets, 0, kOpenHeFSJournalTableBlocks * kOpenHeFSBlockLen);

    UInt8* records = static_cast<UInt8*>(mm_alloc_ptr(count * kOpenHeFSBlockLen, Yes, No));
    good           = records != nullptr;

    for (SizeT index = 0; good && index < count; ++index) {
      gTxn.fOffsets[index] = gTxn.fStaged[index].fOffset;
      rt_copy_memory(gTxn.fStaged[index].fData, records + index * kOpenHeFSBlockLen,
                     kOpenHeFSBlockLen);
    }

    good = good && hefs_write(mnt, kRecordsOffset, records, count * kOpenHeFSBlockLen) &&
           hefs_write(mnt, kOpenHeFSJournalOffset + kOpenHeFSBlockLen, gTxn.fOffsets,
                      kOpenHeFSJournalTableBlocks * kOpenHeFSBlockLen);

    HEFS_JOURNAL_HEADER header{};

    if (good) {
      header.fMagic    = kOpenHeFSJournalMagic;
      header.fSequence = ++gTxn.fSequence;
      header.fCount    = static_cast<UInt32>(count);
      header.fChecksum = hefs_payload_crc(gTxn.fOffsets, records, count);

      good = hefs_write_header(mnt, header);
    }

    if (records) mm_free_ptr(records);

    /// @note Past the commit point a failed home write is repaired by replay at next mount.
    for (SizeT index = 0; good && index < count; ++index) {
      good = hefs_write(mnt, gTxn.fStaged[index].fOffset, gTxn.fStaged[index].fData,
                        kOpenHeFSBlockLen);
    }

    if (good) good = hefs_journal_reset(mnt);
  }

  hefs_txn_release();
  return good;
}

Bool hefs_journal_reset(DriveTrait* mnt) {
  HEFS_JOURNAL_HEADER header{};
  return hefs_write_header(mnt, header);
}

Bool hefs_journal_replay(DriveTrait* mnt) {
  HEFS_JOURNAL_HEADER header{};
  if (!hefs_read(mnt, kOpenHeFSJournalOffset, &header, sizeof(HEFS_JOURNAL_HEADER))) return NO;

  /// @note Anything but a whole, valid header means no transaction committed: nothing to do.
  if (header.fMagic != kOpenHeFSJournalMagic || header.fHeaderChecksum != hefs_header_crc(header) ||
      header.fCount == 0 || header.fCount > kOpenHeFSJournalCapacity)
    return YES;

  UInt64* offsets =
      static_cast<UInt64*>(mm_alloc_ptr(kOpenHeFSJournalTableBlocks * kOpenHeFSBlockLen, Yes, No));
  UInt8* records = static_cast<UInt8*>(mm_alloc_ptr(header.fCount * kOpenHeFSBlockLen, Yes, No));

  Bool good = offsets && records &&
              hefs_read(mnt, kOpenHeFSJournalOffset + kOpenHeFSBlockLen, offsets,
                        kOpenHeFSJournalTableBlocks * kOpenHeFSBlockLen) &&
              hefs_read(mnt, kRecordsOffset, records, header.fCount * kOpenHeFSBlockLen);

  if (good && hefs_payload_crc(offsets, records, header.fCount) != header.fChecksum) {
    err_global_get() = kErrorDiskIsCorrupted;
    good             = NO;
  }

  for (SizeT index = 0; good && index < header.fCount; ++index) {
    good = hefs_write(mnt, offsets[index], records + index * kOpenHeFSBlockLen, kOpenHeFSBlockLen);
  }

  if (offsets) mm_free_ptr(offsets);
  if (records) mm_free_ptr(records);

  return good && hefs_journal_reset(mnt);
}

} // namespace Ne::Kernel::Detail

#endif // ifdef __FSKIT_INCLUDES_OPENHEFS__
