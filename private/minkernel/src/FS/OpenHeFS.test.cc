// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026, Amlal El Mahrouss (amlal@nekernel.org)
// Licensed under the Apache License, Version 2.0 (see LICENSE file)
// Official repository: https://github.com/ne-app-eu/krnl

/// @file OpenHeFS.test.cc
/// @brief Host tests for OpenHeFS: format, directory tree, index nodes and file data, on a RAM
/// drive.
/// @note Built and run by host-tests.make: `make -f host-tests.make anfs`.
/// @note The kernel services the parser links against (heap, terminal, drive size, mount) are
/// provided below by malloc-backed and RAM-backed stand-ins.

#include <FSKit/OpenHeFS.h>
#include <KernelKit/DebugOutput.h>
#include <KernelKit/FileMgr.h>
#include <KernelKit/HeapMgr.h>

#include "OpenHeFS+Detail.h"

#include <tools/libmkfs/hefs_host.hpp>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

using namespace Ne::Kernel;

/// ================================================================================
/// RAM drive, attached through the shared host layer (private/tools/libmkfs/hefs_host).
/// ================================================================================

namespace {
constexpr SizeT kSectorSize = 512;
constexpr SizeT kDiskSize   = 16 * 1024 * 1024;
constexpr Lba   kPartStart  = 8; ///< The partition does not start at LBA 0, to catch base errors.

std::vector<UInt8> gDisk;
Bool               gFailIo = NO;
long gWriteBudget          = -1; ///< Sector writes left before a simulated power cut; -1 = no cut.

bool ram_read(void*, std::uint64_t at, void* buf, std::size_t len) {
  if (gFailIo || at + len > gDisk.size()) return false;
  std::memcpy(buf, gDisk.data() + at, len);
  return true;
}

bool ram_write(void*, std::uint64_t at, void* buf, std::size_t len) {
  /// @note Power cut: this write and every later one are lost.
  if (gWriteBudget == 0) return false;
  if (gWriteBudget > 0) --gWriteBudget;

  if (gFailIo || at + len > gDisk.size()) return false;
  std::memcpy(gDisk.data() + at, buf, len);
  return true;
}
} // namespace

/// ================================================================================
/// Tests.
/// ================================================================================

namespace {
Int32 gFailures = 0;
Int32 gTests    = 0;

void expect(bool cond, const char* test, const char* why) {
  ++gTests;
  if (cond) return;
  ++gFailures;
  std::printf("FAIL: %s: %s\n", test, why);
}

DriveTrait fresh_drive() {
  gDisk.assign(kDiskSize, 0xA5); ///< Non-zero garbage: format must not rely on a blank disk.
  gFailIo = NO;

  hefs_host::Backing backing;
  backing.read     = ram_read;
  backing.write    = ram_write;
  backing.size     = kDiskSize;
  backing.sector   = kSectorSize;
  backing.part_lba = kPartStart;
  hefs_host::attach(backing);

  DriveTrait drive;
  io_construct_main_drive(drive);
  return drive;
}

DriveTrait formatted_drive() {
  DriveTrait drive = fresh_drive();
  HeFileSystemParser{}.Format(&drive, 0, u8"TEST");
  return drive;
}

/// @brief Checks BST order, parent links, red-red and black-height; returns black height or -1.
Int32 check_subtree(DriveTrait& drive, UInt64 off, UInt64 parent, UInt64 lo, UInt64 hi,
                    SizeT& count) {
  if (off == 0) return 1;

  Ne::Kernel::HEFS_INDEX_NODE_DIRECTORY dir{};
  if (!Detail::hefs_read_dir(&drive, off, dir)) return -1;
  if (dir.fParent != parent || dir.fHashPath < lo || dir.fHashPath > hi) return -1;

  if (dir.fColor == kOpenHeFSRed) {
    for (UInt64 child : {dir.fPrev, dir.fNext}) {
      Ne::Kernel::HEFS_INDEX_NODE_DIRECTORY c{};
      if (child && Detail::hefs_read_dir(&drive, child, c) && c.fColor == kOpenHeFSRed) return -1;
    }
  } else if (dir.fColor != kOpenHeFSBlack) {
    return -1;
  }

  ++count;

  const Int32 left  = check_subtree(drive, dir.fPrev, off, lo, dir.fHashPath - 1, count);
  const Int32 right = check_subtree(drive, dir.fNext, off, dir.fHashPath + 1, hi, count);

  if (left < 0 || right < 0 || left != right) return -1;
  return left + (dir.fColor == kOpenHeFSBlack ? 1 : 0);
}

/// @brief Whether the directory tree is a valid red-black tree holding exactly `expected` nodes.
bool tree_is_valid(DriveTrait& drive, SizeT expected) {
  Ne::Kernel::HEFS_BOOT_NODE boot{};
  if (!Detail::hefs_read_boot(&drive, boot)) return false;

  if (boot.fRootIND) {
    Ne::Kernel::HEFS_INDEX_NODE_DIRECTORY root{};
    if (!Detail::hefs_read_dir(&drive, boot.fRootIND, root) || root.fColor != kOpenHeFSBlack)
      return false;
  }

  SizeT count = 0;
  return check_subtree(drive, boot.fRootIND, 0, 0, ~0ULL, count) > 0 && count == expected &&
         boot.fINDCount == expected;
}

void make_dir_name(Utf8Char* out, Int32 index) {
  char tmp[32];
  std::snprintf(tmp, sizeof(tmp), "/dir%03d", index);
  std::memcpy(out, tmp, std::strlen(tmp) + 1);
}

constexpr SizeT kDefaultDirCount = 9;

void test_format() {
  DriveTrait         drive = fresh_drive();
  HeFileSystemParser parser;

  expect(parser.Format(&drive, 0, u8"TEST"), "format", "format of a garbage-filled disk failed");

  Ne::Kernel::HEFS_BOOT_NODE boot{};
  expect(Detail::hefs_read_boot(&drive, boot), "format_boot", "boot node unreadable after format");
  expect(gDisk[kPartStart * kSectorSize] == kOpenHeFSMagic[0], "format_partition_base",
         "boot node must be written at the partition start, not at LBA 0");
  expect(tree_is_valid(drive, kDefaultDirCount), "format_tree",
         "default directories must form a valid red-black tree");

  Ne::Kernel::HEFS_BOOT_NODE before = boot;
  expect(parser.Format(&drive, 0, u8"OTHER"), "format_idempotent",
         "formatting an existing volume must succeed without change");
  Detail::hefs_read_boot(&drive, boot);
  expect(std::memcmp(&before, &boot, sizeof(boot)) == 0, "format_idempotent",
         "existing volume was rewritten");

  gDisk[kPartStart * kSectorSize + offsetof(Ne::Kernel::HEFS_BOOT_NODE, fINDCount)] ^= 0xFF;
  expect(!parser.Format(&drive, 0, u8"TEST"), "format_corrupt_refused",
         "a corrupted current-version volume must not be formatted over");
}

void test_directories() {
  DriveTrait         drive = formatted_drive();
  HeFileSystemParser parser;

  constexpr Int32 kDirs = 60;
  Utf8Char        name[32];

  for (Int32 i = 0; i < kDirs; ++i) {
    make_dir_name(name, i);
    if (!parser.CreateINodeDirectory(&drive, 0, name)) {
      expect(false, "dir_create", "directory creation failed");
      return;
    }
  }

  expect(tree_is_valid(drive, kDefaultDirCount + kDirs), "dir_tree_after_insert",
         "tree invariants broken after inserts");

  make_dir_name(name, 7);
  expect(!parser.CreateINodeDirectory(&drive, 0, name), "dir_duplicate",
         "creating an existing directory must fail");

  for (Int32 i = 0; i < kDirs; i += 2) {
    make_dir_name(name, i);
    expect(parser.RemoveINodeDirectory(&drive, 0, name), "dir_remove", "directory removal failed");
  }

  expect(tree_is_valid(drive, kDefaultDirCount + kDirs / 2), "dir_tree_after_remove",
         "tree invariants broken after removals");

  Ne::Kernel::HEFS_BOOT_NODE boot{};
  Detail::hefs_read_boot(&drive, boot);

  for (Int32 i = 0; i < kDirs; ++i) {
    make_dir_name(name, i);
    const Bool present = Detail::hefs_ind_find(&drive, boot, Detail::hefs_hash_path(name)) != 0;
    expect(present == (i % 2 == 1), "dir_find", "lookup disagrees with what was created/removed");
  }

  Int32 extra = 0;
  while (extra < 1000) {
    make_dir_name(name, 100 + extra);
    if (!parser.CreateINodeDirectory(&drive, 0, name)) break;
    ++extra;
  }
  expect(extra < 1000 && err_global_get() == kErrorDiskIsFull, "dir_region_full",
         "a full directory region must report kErrorDiskIsFull");
  expect(tree_is_valid(drive, kDefaultDirCount + kDirs / 2 + extra), "dir_tree_when_full",
         "tree must stay valid when the region fills up");

  expect(!parser.RemoveINodeDirectory(&drive, 0, u8"/nope"), "dir_remove_missing",
         "removing a missing directory must fail");
  expect(!parser.CreateINodeDirectory(&drive, 0, u8"relative"), "dir_relative",
         "directory paths must start at the root");
}

void test_files() {
  DriveTrait         drive = formatted_drive();
  HeFileSystemParser parser;

  expect(parser.CreateINode(&drive, 0, u8"/system", u8"list", kOpenHeFSFileKindRegular),
         "file_create", "file creation failed");
  expect(!parser.CreateINode(&drive, 0, u8"/system", u8"list", kOpenHeFSFileKindRegular),
         "file_duplicate", "creating an existing file must fail");
  expect(!parser.CreateINode(&drive, 0, u8"/missing", u8"x", kOpenHeFSFileKindRegular),
         "file_missing_dir", "creating a file in a missing directory must fail");
  expect(!parser.RemoveINodeDirectory(&drive, 0, u8"/system"), "dir_not_empty",
         "a directory with files must not be removable");

  Ne::Kernel::HEFS_INDEX_NODE node{};
  UInt64                      offset = 0;

  expect(parser.FetchINode(&drive, u8"/system", u8"list", kOpenHeFSFileKindRegular, node, offset) &&
             node.fSize == 0,
         "file_fetch_empty", "new file must be found with size 0");

  /// @note Larger than one block, so the extent must be relocated.
  std::vector<UInt8> data(3000);
  for (SizeT i = 0; i < data.size(); ++i) data[i] = static_cast<UInt8>(i * 7);

  expect(parser.WriteINode(&drive, offset, 0, data.data(), data.size()), "file_write",
         "writing 3000 bytes failed");

  parser.FetchINode(&drive, u8"/system", u8"list", kOpenHeFSFileKindRegular, node, offset);
  expect(node.fSize == data.size(), "file_size", "fSize must record the written length");

  std::vector<UInt8> back(data.size() + 100, 0);
  expect(parser.ReadINode(&drive, node, 0, back.data(), back.size()) == data.size() &&
             std::memcmp(back.data(), data.data(), data.size()) == 0,
         "file_read", "read must return exactly the written bytes, clamped to fSize");

  expect(parser.ReadINode(&drive, node, 2990, back.data(), 50) == 10, "file_read_tail",
         "a read near the end must be clamped");

  const UInt8 patch[4] = {1, 2, 3, 4};
  expect(parser.WriteINode(&drive, offset, 100, (VoidPtr) patch, sizeof(patch)), "file_patch",
         "in-place write failed");
  parser.FetchINode(&drive, u8"/system", u8"list", kOpenHeFSFileKindRegular, node, offset);
  parser.ReadINode(&drive, node, 0, back.data(), data.size());
  expect(node.fSize == data.size() && back[100] == 1 && back[103] == 4 && back[99] == data[99] &&
             back[104] == data[104],
         "file_patch", "in-place write must change only its bytes");

  const UInt8 tail = 0xEE;
  expect(parser.WriteINode(&drive, offset, 5000, (VoidPtr) &tail, 1), "file_sparse",
         "write past the end failed");
  parser.FetchINode(&drive, u8"/system", u8"list", kOpenHeFSFileKindRegular, node, offset);
  std::vector<UInt8> grown(5001, 0xFF);
  parser.ReadINode(&drive, node, 0, grown.data(), grown.size());
  expect(node.fSize == 5001 && grown[5000] == 0xEE && grown[4000] == 0 && grown[50] == data[50],
         "file_sparse", "growth must keep old bytes and zero the gap");

  std::vector<UInt8> whole(64, 0x42);
  expect(parser.INodeManip(&drive, whole.data(), whole.size(), u8"/system", u8"list",
                           kOpenHeFSFileKindRegular, NO),
         "manip_output", "whole-file write failed");
  parser.FetchINode(&drive, u8"/system", u8"list", kOpenHeFSFileKindRegular, node, offset);
  expect(node.fSize == whole.size(), "manip_truncates", "whole-file write must truncate");

  expect(parser.DeleteINode(&drive, 0, u8"/system", u8"list", kOpenHeFSFileKindRegular),
         "file_delete", "file deletion failed");
  expect(!parser.FetchINode(&drive, u8"/system", u8"list", kOpenHeFSFileKindRegular, node, offset),
         "file_deleted", "deleted file must not be found");
  expect(parser.RemoveINodeDirectory(&drive, 0, u8"/system"), "dir_empty_removable",
         "an emptied directory must be removable");
}

void test_disk_errors() {
  DriveTrait         drive = formatted_drive();
  HeFileSystemParser parser;

  gFailIo = YES;
  expect(!parser.CreateINodeDirectory(&drive, 0, u8"/x"), "io_error",
         "I/O failure must be reported, not ignored");
  gFailIo = NO;

  Ne::Kernel::HEFS_BOOT_NODE boot{};
  Detail::hefs_read_boot(&drive, boot);
  const UInt64 sys = Detail::hefs_ind_find(&drive, boot, Detail::hefs_hash_path(u8"/system"));
  gDisk[kPartStart * kSectorSize + sys + 3] ^= 0xFF;

  Ne::Kernel::HEFS_INDEX_NODE node{};
  UInt64                      offset = 0;
  expect(!parser.FetchINode(&drive, u8"/system", u8"x", kOpenHeFSFileKindRegular, node, offset),
         "corrupt_dir", "a directory failing its checksum must not be trusted");
}
void test_file_mgr() {
  formatted_drive();
  HeFileSystemMgr fs;

  NodePtr created = fs.Create("/system/app");
  expect(created != nullptr, "mgr_create", "Create must return the opened file");

  const Char payload[] = "hello, anfs";
  fs.Write("ignored-fork", created, (VoidPtr) payload, 0, sizeof(payload));
  expect(fs.Size(created) == sizeof(payload), "mgr_size_after_write",
         "Size must follow a whole-file write");
  mm_free_ptr(created);

  NodePtr opened = fs.Open("/system/app", "rb");
  expect(opened != nullptr && fs.Size(opened) == sizeof(payload), "mgr_open_size",
         "Open must find the file and report its size");

  auto whole = static_cast<Char*>(fs.Read("ignored-fork", opened, 0, fs.Size(opened)));
  expect(whole && std::memcmp(whole, payload, sizeof(payload)) == 0, "mgr_read_whole",
         "named Read must return the file from its start");
  mm_free_ptr(whole);

  FILEMGR_STAT st{};
  expect(fs.GetInfo(opened, &st) && st.fEndOfFile == sizeof(payload) && !st.fDirectory,
         "mgr_getinfo", "GetInfo must report the file's size and kind");

  NodePtr    link     = fs.CreateAlias("/system/link");
  const Char target[] = "/system/app";
  fs.Write("ignored-fork", link, (VoidPtr) target, 0, sizeof(target) - 1);
  Char got[32] = {};
  expect(link && fs.ReadLink(link, got, sizeof(got)) == static_cast<Int32>(sizeof(target) - 1) &&
             std::memcmp(got, target, sizeof(target) - 1) == 0,
         "mgr_readlink", "ReadLink must return the link's target");
  expect(fs.ReadLink(opened, got, sizeof(got)) == -1, "mgr_readlink_regular",
         "ReadLink on a regular file must fail");
  mm_free_ptr(link);

  expect(fs.Seek(opened, 7) && fs.Tell(opened) == 7, "mgr_seek", "Seek/Tell must track position");
  auto part = static_cast<Char*>(fs.Read(opened, 0, 4));
  expect(part && std::memcmp(part, "anfs", 4) == 0 && fs.Tell(opened) == 11, "mgr_read_at",
         "positional Read must read at and advance the position");
  mm_free_ptr(part);
  mm_free_ptr(opened);

  expect(fs.Open("/system/missing", "rb") == nullptr, "mgr_open_missing",
         "opening a missing file must fail");
  expect(fs.Open("system/app", "rb") == nullptr, "mgr_open_relative",
         "relative paths must be rejected");

  NodePtr dir = fs.CreateDirectory("/apps");
  expect(dir != nullptr, "mgr_mkdir", "CreateDirectory must report success with a node");
  mm_free_ptr(dir);

  NodePtr at_root = fs.Create("/apps/tool");
  expect(at_root != nullptr, "mgr_create_in_new_dir", "file in a new directory must work");
  mm_free_ptr(at_root);

  expect(fs.Remove("/apps/tool") && fs.Remove("/apps"), "mgr_remove",
         "Remove must delete a file, then its emptied directory");
  expect(fs.Open("/apps/tool", "rb") == nullptr, "mgr_removed", "removed file must be gone");
}
Void print_problem(VoidPtr, const Char* what, UInt64 where) {
  std::printf("  fsck: %s (at 0x%llx)\n", what, static_cast<unsigned long long>(where));
}

/// @brief Whether the full volume checker finds the disk consistent.
bool fsck_clean(DriveTrait& drive) {
  return Detail::hefs_check_volume(&drive, print_problem, nullptr) == 0;
}

/// @brief Cuts power after every possible number of writes during op, then remounts and checks
/// the volume is consistent and holds either the old state or the new one.
template <typename Op, typename OldCheck, typename NewCheck>
void crash_sweep(const char* test, Op op, OldCheck old_state, NewCheck new_state) {
  DriveTrait               base     = formatted_drive();
  const std::vector<UInt8> snapshot = gDisk;

  for (long budget = 0;; ++budget) {
    gDisk        = snapshot;
    gWriteBudget = budget;

    DriveTrait drive = base;
    const Bool done  = op(drive);
    const bool cut   = gWriteBudget == 0;
    gWriteBudget     = -1;

    /// @note Remount: Format replays the journal and keeps the existing volume.
    const Bool mounted = HeFileSystemParser{}.Format(&drive, 0, u8"TEST");

    char why[160];
    std::snprintf(why, sizeof(why), "after a power cut at write %ld the volume is inconsistent",
                  budget);
    expect(mounted && fsck_clean(drive) && (old_state(drive) || new_state(drive)), test, why);

    if (!cut) {
      expect(done && new_state(drive), test, "the uncut run must reach the new state");
      break;
    }
  }
}

void test_crash_safety() {
  crash_sweep(
      "crash_mkdir",
      [](DriveTrait& d) { return HeFileSystemParser{}.CreateINodeDirectory(&d, 0, u8"/crash"); },
      [](DriveTrait& d) { return tree_is_valid(d, kDefaultDirCount); },
      [](DriveTrait& d) { return tree_is_valid(d, kDefaultDirCount + 1); });

  crash_sweep(
      "crash_rmdir",
      [](DriveTrait& d) {
        const long saved = gWriteBudget;
        gWriteBudget     = -1;
        HeFileSystemParser{}.CreateINodeDirectory(&d, 0, u8"/gone");
        gWriteBudget = saved;
        return HeFileSystemParser{}.RemoveINodeDirectory(&d, 0, u8"/gone");
      },
      [](DriveTrait& d) { return tree_is_valid(d, kDefaultDirCount + 1); },
      [](DriveTrait& d) { return tree_is_valid(d, kDefaultDirCount); });

  auto file_state = [](DriveTrait& d, const char* want) {
    Ne::Kernel::HEFS_INDEX_NODE node{};
    UInt64                      off = 0;
    if (!HeFileSystemParser{}.FetchINode(&d, u8"/system", u8"cfg", kOpenHeFSFileKindRegular, node,
                                         off))
      return want == nullptr;
    if (!want) return false;

    char        buf[64] = {};
    const SizeT n       = HeFileSystemParser{}.ReadINode(&d, node, 0, buf, sizeof(buf));
    return n == std::strlen(want) && std::memcmp(buf, want, n) == 0 &&
           tree_is_valid(d, kDefaultDirCount);
  };

  crash_sweep(
      "crash_create_file",
      [](DriveTrait& d) {
        return HeFileSystemParser{}.CreateINode(&d, 0, u8"/system", u8"cfg",
                                                kOpenHeFSFileKindRegular);
      },
      [&](DriveTrait& d) { return file_state(d, nullptr); },
      [&](DriveTrait& d) { return file_state(d, ""); });

  /// @note Replace: start from a file holding the old text, crash while writing the new text.
  crash_sweep(
      "crash_replace_file",
      [](DriveTrait& d) {
        HeFileSystemParser          p;
        Ne::Kernel::HEFS_INDEX_NODE node{};
        UInt64                      off = 0;
        if (!p.FetchINode(&d, u8"/system", u8"cfg", kOpenHeFSFileKindRegular, node, off)) {
          const long saved = gWriteBudget;
          gWriteBudget     = -1;
          p.CreateINode(&d, 0, u8"/system", u8"cfg", kOpenHeFSFileKindRegular);
          p.FetchINode(&d, u8"/system", u8"cfg", kOpenHeFSFileKindRegular, node, off);
          p.ReplaceINode(&d, off, (VoidPtr) "old contents here", 17);
          gWriteBudget = saved;
        }
        return p.ReplaceINode(&d, off, (VoidPtr) "new", 3);
      },
      [&](DriveTrait& d) { return file_state(d, "old contents here"); },
      [&](DriveTrait& d) { return file_state(d, "new"); });
}

void test_fsck() {
  DriveTrait         drive = formatted_drive();
  HeFileSystemParser parser;

  expect(fsck_clean(drive), "fsck_fresh", "a fresh volume must check clean");

  parser.CreateINodeDirectory(&drive, 0, u8"/apps");
  for (Int32 index = 0; index < 20; ++index) {
    char name[16];
    std::snprintf(name, sizeof(name), "a%02d", index);
    parser.CreateINode(&drive, 0, u8"/apps", (const Utf8Char*) name, kOpenHeFSFileKindRegular);
  }
  expect(fsck_clean(drive), "fsck_busy", "a volume with chained directories must check clean");

  /// @note Damage: mark a free cluster used without any owner (a leak).
  Ne::Kernel::HEFS_BOOT_NODE boot{};
  Detail::hefs_read_boot(&drive, boot);
  UInt8        block[kOpenHeFSBlockLen];
  const UInt64 last =
      boot.fBitmap + ((boot.fEndBlock - boot.fStartBlock) / kOpenHeFSClusterLen - 1) /
                         kOpenHeFSBitsPerBitmapBlock * kOpenHeFSBlockLen;
  Detail::hefs_read(&drive, last, block, sizeof(block));
  const std::vector<UInt8> saved(block, block + sizeof(block));
  const UInt64             bit =
      ((boot.fEndBlock - boot.fStartBlock) / kOpenHeFSClusterLen - 1) % kOpenHeFSBitsPerBitmapBlock;
  block[bit / 8] |= static_cast<UInt8>(1U << (bit % 8));
  Detail::hefs_write(&drive, last, block, sizeof(block));

  expect(Detail::hefs_check_volume(&drive, nullptr, nullptr) >= 1, "fsck_leak",
         "a cluster marked used with no owner must be reported");
  Detail::hefs_write(&drive, last, const_cast<UInt8*>(saved.data()), saved.size());

  /// @note Damage: break a subdirectory count.
  const UInt64 apps = Detail::hefs_ind_find(&drive, boot, Detail::hefs_hash_path(u8"/"));
  Ne::Kernel::HEFS_INDEX_NODE_DIRECTORY root{};
  Detail::hefs_read_dir(&drive, apps, root);
  ++root.fSubdirCount;
  Detail::hefs_write_dir(&drive, apps, root);

  expect(Detail::hefs_check_volume(&drive, nullptr, nullptr) >= 1, "fsck_subdirs",
         "a wrong subdirectory count must be reported");
}

void test_journal_torn_header() {
  DriveTrait drive = formatted_drive();

  /// @note A header with the magic but a bad checksum is a torn commit: it must be ignored.
  Ne::Kernel::HEFS_JOURNAL_HEADER header{};
  header.fMagic = kOpenHeFSJournalMagic;
  header.fCount = 1;
  Detail::hefs_write(&drive, kOpenHeFSJournalOffset, &header, sizeof(header));

  expect(HeFileSystemParser{}.Recover(&drive) && tree_is_valid(drive, kDefaultDirCount),
         "journal_torn_header", "a torn journal header must be discarded without damage");
}

void test_journal_overflow() {
  DriveTrait drive = formatted_drive();

  /// @note More staged nodes than the journal holds must abort the whole transaction.
  Detail::hefs_txn_begin(&drive);
  Ne::Kernel::HEFS_BOOT_NODE boot{};
  Detail::hefs_read_boot(&drive, boot);

  for (UInt32 index = 0; index <= kOpenHeFSJournalCapacity; ++index) {
    Ne::Kernel::HEFS_INDEX_NODE_DIRECTORY dir{};
    dir.fHashPath = 0x1000 + index;
    Detail::hefs_write_dir(&drive, boot.fStartIND + (40 + index) * kOpenHeFSBlockLen, dir);
  }

  expect(!Detail::hefs_txn_commit(), "journal_overflow", "an oversized transaction must fail");
  expect(tree_is_valid(drive, kDefaultDirCount), "journal_overflow_untouched",
         "a failed transaction must leave the disk untouched");
}
SizeT used_dir_slots(DriveTrait& drive) {
  Ne::Kernel::HEFS_BOOT_NODE boot{};
  Detail::hefs_read_boot(&drive, boot);

  SizeT used = 0;
  for (UInt64 off = boot.fStartIND; off + kOpenHeFSBlockLen <= boot.fEndIND;
       off += kOpenHeFSBlockLen) {
    Ne::Kernel::HEFS_INDEX_NODE_DIRECTORY dir{};
    Detail::hefs_read(&drive, off, &dir, sizeof(dir));
    if (dir.fHashPath) ++used;
  }
  return used;
}

void test_large_directory() {
  DriveTrait         drive = formatted_drive();
  HeFileSystemParser parser;
  const SizeT        slots_before = used_dir_slots(drive);

  expect(parser.CreateINodeDirectory(&drive, 0, u8"/big"), "bigdir_mkdir", "mkdir must work");

  constexpr Int32 kFiles      = 40; ///< Spans the head node and two continuation nodes.
  bool            all_created = true;

  for (Int32 index = 0; index < kFiles; ++index) {
    char name[16];
    std::snprintf(name, sizeof(name), "f%02d", index);
    all_created &= parser.CreateINode(&drive, 0, u8"/big", (const Utf8Char*) name,
                                      kOpenHeFSFileKindRegular) == YES;
  }
  expect(all_created, "bigdir_create", "more than 16 files must fit in one directory");

  for (Int32 index = 0; index < kFiles; index += 3) {
    char name[16];
    std::snprintf(name, sizeof(name), "f%02d", index);
    parser.DeleteINode(&drive, 0, u8"/big", (const Utf8Char*) name, kOpenHeFSFileKindRegular);
  }

  bool lookups_right = true;
  for (Int32 index = 0; index < kFiles; ++index) {
    char name[16];
    std::snprintf(name, sizeof(name), "f%02d", index);
    Ne::Kernel::HEFS_INDEX_NODE node{};
    UInt64                      off   = 0;
    const bool                  found = parser.FetchINode(&drive, u8"/big", (const Utf8Char*) name,
                                                          kOpenHeFSFileKindRegular, node, off);
    lookups_right &= found == (index % 3 != 0);
  }
  expect(lookups_right, "bigdir_lookup", "every entry, in any chain node, must be found or gone");

  expect(!parser.RemoveINodeDirectory(&drive, 0, u8"/big"), "bigdir_nonempty",
         "a directory with files must not be removable");

  for (Int32 index = 0; index < kFiles; ++index) {
    if (index % 3 == 0) continue;
    char name[16];
    std::snprintf(name, sizeof(name), "f%02d", index);
    parser.DeleteINode(&drive, 0, u8"/big", (const Utf8Char*) name, kOpenHeFSFileKindRegular);
  }

  expect(parser.RemoveINodeDirectory(&drive, 0, u8"/big") &&
             used_dir_slots(drive) == slots_before && tree_is_valid(drive, kDefaultDirCount),
         "bigdir_freed", "removing the emptied directory must free its continuation nodes");
}

void test_hierarchy() {
  DriveTrait         drive = formatted_drive();
  HeFileSystemParser parser;

  expect(!parser.CreateINodeDirectory(&drive, 0, u8"/nope/child") &&
             err_global_get() == kErrorDirectoryNotFound,
         "hier_needs_parent", "a directory whose parent is missing must be refused");
  expect(!parser.RemoveINodeDirectory(&drive, 0, u8"/mnt"), "hier_has_child",
         "a directory with subdirectories must not be removable");
  expect(!parser.RemoveINodeDirectory(&drive, 0, u8"/"), "hier_root",
         "the root must not be removable");
  expect(parser.RemoveINodeDirectory(&drive, 0, u8"/mnt/c") &&
             parser.RemoveINodeDirectory(&drive, 0, u8"/mnt"),
         "hier_leaf_first", "removing the child first must allow removing the parent");
  expect(tree_is_valid(drive, kDefaultDirCount - 2), "hier_tree", "tree must stay valid");
}

void test_crash_large_directory() {
  /// @note The 17th file appends a continuation node: crash through that path too.
  crash_sweep(
      "crash_continuation",
      [](DriveTrait& d) {
        HeFileSystemParser p;
        const long         saved = gWriteBudget;
        gWriteBudget             = -1;
        for (Int32 index = 0; index < static_cast<Int32>(kOpenHeFSSliceCount); ++index) {
          char name[16];
          std::snprintf(name, sizeof(name), "f%02d", index);
          p.CreateINode(&d, 0, u8"/system", (const Utf8Char*) name, kOpenHeFSFileKindRegular);
        }
        gWriteBudget = saved;
        return p.CreateINode(&d, 0, u8"/system", u8"extra", kOpenHeFSFileKindRegular);
      },
      [](DriveTrait& d) {
        Ne::Kernel::HEFS_INDEX_NODE n{};
        UInt64                      o = 0;
        return tree_is_valid(d, kDefaultDirCount) &&
               !HeFileSystemParser{}.FetchINode(&d, u8"/system", u8"extra",
                                                kOpenHeFSFileKindRegular, n, o) &&
               HeFileSystemParser{}.FetchINode(&d, u8"/system", u8"f15", kOpenHeFSFileKindRegular,
                                               n, o);
      },
      [](DriveTrait& d) {
        Ne::Kernel::HEFS_INDEX_NODE n{};
        UInt64                      o = 0;
        return tree_is_valid(d, kDefaultDirCount) &&
               HeFileSystemParser{}.FetchINode(&d, u8"/system", u8"extra", kOpenHeFSFileKindRegular,
                                               n, o);
      });
}
UInt64 free_clusters(DriveTrait& drive) {
  Ne::Kernel::HEFS_BOOT_NODE boot{};
  Detail::hefs_read_boot(&drive, boot);
  return boot.fFreeClusters;
}

/// @brief Counts clear bits in the bitmap, to check fFreeClusters against the real map.
UInt64 bitmap_free(DriveTrait& drive) {
  Ne::Kernel::HEFS_BOOT_NODE boot{};
  Detail::hefs_read_boot(&drive, boot);

  const UInt64 clusters = (boot.fEndBlock - boot.fStartBlock) / kOpenHeFSClusterLen;
  UInt64       free     = 0;
  UInt8        block[kOpenHeFSBlockLen];

  for (UInt64 cluster = 0; cluster < clusters; ++cluster) {
    const UInt64 bit = cluster % kOpenHeFSBitsPerBitmapBlock;
    if (bit == 0)
      Detail::hefs_read(&drive,
                        boot.fBitmap + (cluster / kOpenHeFSBitsPerBitmapBlock) * kOpenHeFSBlockLen,
                        block, kOpenHeFSBlockLen);
    if (!((block[bit / 8] >> (bit % 8)) & 1)) ++free;
  }
  return free;
}

void test_space_reuse() {
  DriveTrait         drive = formatted_drive();
  HeFileSystemParser parser;
  const UInt64       start_free = free_clusters(drive);

  expect(start_free == bitmap_free(drive), "alloc_count_matches",
         "fFreeClusters must match the bitmap after format");

  /// @note Each round writes a quarter of the disk; ten rounds write far more than it holds.
  const SizeT        chunk = kDiskSize / 4;
  std::vector<UInt8> data(chunk, 0x5A);
  bool               all_good = true;

  for (Int32 round = 0; round < 10; ++round) {
    all_good &=
        parser.CreateINode(&drive, 0, u8"/system", u8"big", kOpenHeFSFileKindRegular) == YES;

    Ne::Kernel::HEFS_INDEX_NODE node{};
    UInt64                      off = 0;
    all_good &=
        parser.FetchINode(&drive, u8"/system", u8"big", kOpenHeFSFileKindRegular, node, off) == YES;
    all_good &= parser.ReplaceINode(&drive, off, data.data(), chunk) == YES;
    all_good &=
        parser.DeleteINode(&drive, 0, u8"/system", u8"big", kOpenHeFSFileKindRegular) == YES;
  }

  expect(all_good, "alloc_reuse", "deleted files' space must be reused");
  expect(free_clusters(drive) == start_free && bitmap_free(drive) == start_free, "alloc_conserved",
         "every cluster must be back after create/write/delete rounds");

  /// @note Growing in small steps relocates repeatedly; the old extents must come back.
  parser.CreateINode(&drive, 0, u8"/system", u8"grow", kOpenHeFSFileKindRegular);
  Ne::Kernel::HEFS_INDEX_NODE node{};
  UInt64                      off = 0;
  parser.FetchINode(&drive, u8"/system", u8"grow", kOpenHeFSFileKindRegular, node, off);

  bool grew = true;
  for (Int32 step = 0; step < 64; ++step) {
    Ne::Kernel::HEFS_INDEX_NODE cur{};
    Detail::hefs_read_inode(&drive, off, cur);
    grew &= parser.WriteINode(&drive, off, cur.fSize, data.data(), 3000) == YES;
  }

  Detail::hefs_read_inode(&drive, off, node);
  const UInt64 used = start_free - free_clusters(drive);
  expect(grew && node.fSize == 64 * 3000 &&
             used == Detail::hefs_extent_len(node.fSize) / kOpenHeFSClusterLen &&
             bitmap_free(drive) == free_clusters(drive),
         "alloc_grow_frees", "relocation must free the extent it leaves");
}

void test_disk_full() {
  DriveTrait         drive = formatted_drive();
  HeFileSystemParser parser;

  parser.CreateINode(&drive, 0, u8"/system", u8"huge", kOpenHeFSFileKindRegular);
  Ne::Kernel::HEFS_INDEX_NODE node{};
  UInt64                      off = 0;
  parser.FetchINode(&drive, u8"/system", u8"huge", kOpenHeFSFileKindRegular, node, off);

  const UInt64       before = free_clusters(drive);
  std::vector<UInt8> data(kDiskSize, 1);

  expect(!parser.ReplaceINode(&drive, off, data.data(), kDiskSize) &&
             err_global_get() == kErrorDiskIsFull,
         "alloc_full", "a file larger than the free space must fail with kErrorDiskIsFull");
  expect(free_clusters(drive) == before && bitmap_free(drive) == before, "alloc_full_untouched",
         "a failed allocation must leave the bitmap untouched");
}

void test_crash_reuse() {
  /// @note Replacing frees the old extent: a crash must never leave it both free and in use.
  crash_sweep(
      "crash_replace_bitmap",
      [](DriveTrait& d) {
        HeFileSystemParser          p;
        Ne::Kernel::HEFS_INDEX_NODE n{};
        UInt64                      o     = 0;
        const long                  saved = gWriteBudget;
        gWriteBudget                      = -1;
        p.CreateINode(&d, 0, u8"/system", u8"r", kOpenHeFSFileKindRegular);
        p.FetchINode(&d, u8"/system", u8"r", kOpenHeFSFileKindRegular, n, o);
        std::vector<UInt8> old_data(20000, 'o');
        p.ReplaceINode(&d, o, old_data.data(), old_data.size());
        gWriteBudget = saved;
        std::vector<UInt8> new_data(9000, 'n');
        return p.ReplaceINode(&d, o, new_data.data(), new_data.size());
      },
      [](DriveTrait& d) {
        Ne::Kernel::HEFS_INDEX_NODE n{};
        UInt64                      o = 0;
        return HeFileSystemParser{}.FetchINode(&d, u8"/system", u8"r", kOpenHeFSFileKindRegular, n,
                                               o) &&
               n.fSize == 20000 && bitmap_free(d) == free_clusters(d);
      },
      [](DriveTrait& d) {
        Ne::Kernel::HEFS_INDEX_NODE n{};
        UInt64                      o = 0;
        return HeFileSystemParser{}.FetchINode(&d, u8"/system", u8"r", kOpenHeFSFileKindRegular, n,
                                               o) &&
               n.fSize == 9000 && bitmap_free(d) == free_clusters(d);
      });
}
} // namespace

int main() {
  test_format();
  test_directories();
  test_files();
  test_disk_errors();
  test_file_mgr();
  test_fsck();
  test_crash_safety();
  test_journal_torn_header();
  test_journal_overflow();
  test_large_directory();
  test_hierarchy();
  test_crash_large_directory();
  test_space_reuse();
  test_disk_full();
  test_crash_reuse();

  std::printf("%d/%d checks passed\n", gTests - gFailures, gTests);
  return gFailures == 0 ? 0 : 1;
}
