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

namespace Ne::Kernel::Detail {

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

static HeFSTxn sTxnHeFS;

Void hefs_txn_release() {
  if (sTxnHeFS.fStaged) mm_free_ptr(sTxnHeFS.fStaged);
  if (sTxnHeFS.fOffsets) mm_free_ptr(sTxnHeFS.fOffsets);

  sTxnHeFS.fStaged   = nullptr;
  sTxnHeFS.fOffsets  = nullptr;
  sTxnHeFS.fMnt      = nullptr;
  sTxnHeFS.fCount    = 0;
  sTxnHeFS.fCapacity = 0;
  sTxnHeFS.fDepth    = 0;
  sTxnHeFS.fFailed   = NO;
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

Bool hefs_txn_stage(DriveTrait* mnt, UInt64 offset, const VoidPtr data) {
  if (sTxnHeFS.fDepth == 0 || sTxnHeFS.fMnt != mnt) return NO;

  for (SizeT index = 0; index < sTxnHeFS.fCount; ++index) {
    if (sTxnHeFS.fStaged[index].fOffset == offset) {
      rt_copy_memory(data, sTxnHeFS.fStaged[index].fData, kOpenHeFSBlockLen);
      return YES;
    }
  }

  if (sTxnHeFS.fCount == kOpenHeFSJournalCapacity) {
    /// @note Too large for the journal: fail the whole transaction rather than apply part of it.
    sTxnHeFS.fFailed     = YES;
    err_global_get() = kErrorDiskIsFull;
    return YES;
  }

  if (sTxnHeFS.fCount == sTxnHeFS.fCapacity) {
    const SizeT grown = sTxnHeFS.fCapacity * 2 < kOpenHeFSJournalCapacity ? sTxnHeFS.fCapacity * 2
                                                                      : kOpenHeFSJournalCapacity;
    auto bigger       = static_cast<HeFSStaged*>(mm_alloc_ptr(sizeof(HeFSStaged) * grown, Yes, No));

    if (!bigger) {
      sTxnHeFS.fFailed     = YES;
      err_global_get() = kErrorDiskIsFull;
      return YES;
    }

    rt_copy_memory(sTxnHeFS.fStaged, bigger, sizeof(HeFSStaged) * sTxnHeFS.fCount);
    mm_free_ptr(sTxnHeFS.fStaged);

    sTxnHeFS.fStaged   = bigger;
    sTxnHeFS.fCapacity = grown;
  }

  sTxnHeFS.fStaged[sTxnHeFS.fCount].fOffset = offset;
  rt_copy_memory(data, sTxnHeFS.fStaged[sTxnHeFS.fCount].fData, kOpenHeFSBlockLen);
  ++sTxnHeFS.fCount;

  return YES;
}

Bool hefs_txn_lookup(DriveTrait* mnt, UInt64 offset, VoidPtr out) {
  if (sTxnHeFS.fDepth == 0 || sTxnHeFS.fMnt != mnt) return NO;

  for (SizeT index = 0; index < sTxnHeFS.fCount; ++index) {
    if (sTxnHeFS.fStaged[index].fOffset == offset) {
      rt_copy_memory(sTxnHeFS.fStaged[index].fData, out, kOpenHeFSBlockLen);
      return YES;
    }
  }

  return NO;
}

Bool hefs_txn_begin(DriveTrait* mnt) {
  if (!mnt) return NO;

  if (sTxnHeFS.fDepth > 0) {
    if (sTxnHeFS.fMnt != mnt) return NO;

    ++sTxnHeFS.fDepth;
    return YES;
  }

  constexpr SizeT kInitialStaged = 16;

  sTxnHeFS.fStaged =
      static_cast<HeFSStaged*>(mm_alloc_ptr(sizeof(HeFSStaged) * kInitialStaged, Yes, No));
  sTxnHeFS.fCapacity = kInitialStaged;
  sTxnHeFS.fOffsets =
      static_cast<UInt64*>(mm_alloc_ptr(kOpenHeFSJournalTableBlocks * kOpenHeFSBlockLen, Yes, No));

  if (!sTxnHeFS.fStaged || !sTxnHeFS.fOffsets) {
    hefs_txn_release();
    err_global_get() = kErrorDiskIsFull;
    return NO;
  }

  sTxnHeFS.fMnt   = mnt;
  sTxnHeFS.fDepth = 1;
  sTxnHeFS.fCount = 0;

  return YES;
}

Void hefs_txn_abort() {
  if (sTxnHeFS.fDepth == 0) return;

  sTxnHeFS.fFailed = YES;

  if (--sTxnHeFS.fDepth == 0) hefs_txn_release();
}

Bool hefs_txn_commit() {
  if (sTxnHeFS.fDepth == 0) return NO;

  if (--sTxnHeFS.fDepth > 0) return !sTxnHeFS.fFailed;

  DriveTrait* mnt   = sTxnHeFS.fMnt;
  const SizeT count = sTxnHeFS.fCount;
  Bool        good  = !sTxnHeFS.fFailed;

  if (good && count > 0) {
    rt_set_memory(sTxnHeFS.fOffsets, 0, kOpenHeFSJournalTableBlocks * kOpenHeFSBlockLen);

    UInt8* records = static_cast<UInt8*>(mm_alloc_ptr(count * kOpenHeFSBlockLen, Yes, No));
    good           = records != nullptr;

    for (SizeT index = 0; good && index < count; ++index) {
      sTxnHeFS.fOffsets[index] = sTxnHeFS.fStaged[index].fOffset;
      rt_copy_memory(sTxnHeFS.fStaged[index].fData, records + index * kOpenHeFSBlockLen,
                     kOpenHeFSBlockLen);
    }

    good = good && hefs_write(mnt, kRecordsOffset, records, count * kOpenHeFSBlockLen) &&
           hefs_write(mnt, kOpenHeFSJournalOffset + kOpenHeFSBlockLen, sTxnHeFS.fOffsets,
                      kOpenHeFSJournalTableBlocks * kOpenHeFSBlockLen);

    HEFS_JOURNAL_HEADER header{};

    if (good) {
      header.fMagic    = kOpenHeFSJournalMagic;
      header.fSequence = ++sTxnHeFS.fSequence;
      header.fCount    = static_cast<UInt32>(count);
      header.fChecksum = hefs_payload_crc(sTxnHeFS.fOffsets, records, count);

      good = hefs_write_header(mnt, header);
    }

    if (records) mm_free_ptr(records);

    /// @note Past the commit point a failed home write is repaired by replay at next mount.
    for (SizeT index = 0; good && index < count; ++index) {
      good = hefs_write(mnt, sTxnHeFS.fStaged[index].fOffset, sTxnHeFS.fStaged[index].fData,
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
