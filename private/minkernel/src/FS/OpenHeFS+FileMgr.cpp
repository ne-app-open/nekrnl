// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026, Amlal El Mahrouss (amlal@nekernel.org)
// Licensed under the Apache License, Version 2.0 (see LICENSE file)
// Official repository: https://github.com/ne-app-eu/krnl

#ifndef __NE_MINIMAL_OS__
#ifdef __FSKIT_INCLUDES_OPENHEFS__

#include <KernelKit/FileMgr.h>
#include <KernelKit/HeapMgr.h>

#include "OpenHeFS+Detail.h"

/// @brief OpenHeFS File System Manager.
/// @note NodePtrs handed out here are HEFS_OPEN_NODEs (see OpenHeFS.h). OpenHeFS has no forks, so
/// the name argument of the named Read/Write overloads is ignored when a node is given.

namespace Ne::Kernel {

namespace Detail {
  /// @brief Splits "/dir/name" into "/dir" and "name" ("/name" gives "/" and "name").
  static Bool hefs_split_path(const Char* path, Utf8Char (&dir)[kOpenHeFSFileNameLen + 1],
                              Utf8Char (&name)[kOpenHeFSFileNameLen + 1]) {
    if (!path || path[0] != kOpenHeFSSeparator) return NO;

    const SizeT len = rt_string_len(path, kOpenHeFSFileNameLen + 1);
    if (len == 0 || len > kOpenHeFSFileNameLen) return NO;

    SizeT last_sep = 0;
    for (SizeT index = 0; index < len; ++index) {
      if (path[index] == kOpenHeFSSeparator) last_sep = index;
    }

    if (last_sep + 1 >= len) return NO;

    rt_set_memory(dir, 0, sizeof(dir));
    rt_set_memory(name, 0, sizeof(name));

    const SizeT dir_len = last_sep == 0 ? 1 : last_sep;

    for (SizeT index = 0; index < dir_len; ++index) dir[index] = path[index];
    for (SizeT index = last_sep + 1; index < len; ++index) name[index - last_sep - 1] = path[index];

    return YES;
  }

  static Bool hefs_copy_path(const Char* path, Utf8Char (&out)[kOpenHeFSFileNameLen + 1]) {
    if (!path || path[0] != kOpenHeFSSeparator) return NO;

    const SizeT len = rt_string_len(path, kOpenHeFSFileNameLen + 1);
    if (len > kOpenHeFSFileNameLen) return NO;

    rt_set_memory(out, 0, sizeof(out));
    for (SizeT index = 0; index < len; ++index) out[index] = path[index];

    return YES;
  }

  /// @brief Re-reads the open node's index node after a write changed it on disk.
  static Bool hefs_refresh(DriveTrait* mnt, HEFS_OPEN_NODE* open) {
    return hefs_read_inode(mnt, open->fOffset, open->fNode);
  }

  static HEFS_OPEN_NODE* hefs_alloc_open() {
    auto open = static_cast<HEFS_OPEN_NODE*>(mm_alloc_ptr(sizeof(HEFS_OPEN_NODE), Yes, No));
    if (open) rt_set_memory(open, 0, sizeof(HEFS_OPEN_NODE));
    return open;
  }

  /// @brief Opens a file at a path with a given index node kind.
  /// @return A heap HEFS_OPEN_NODE, nullptr when absent (see err_global_get()).
  static NodePtr hefs_open_kind(HeFileSystemParser* parser, DriveTrait* mnt, const Char* path,
                                UInt8 kind) {
    Utf8Char dir[kOpenHeFSFileNameLen + 1];
    Utf8Char name[kOpenHeFSFileNameLen + 1];

    if (!parser || !hefs_split_path(path, dir, name)) {
      err_global_get() = kErrorInvalidData;
      return nullptr;
    }

    HEFS_OPEN_NODE* open = hefs_alloc_open();
    if (!open) return nullptr;

    if (!parser->FetchINode(mnt, dir, name, kind, open->fNode, open->fOffset)) {
      mm_free_ptr(open);
      return nullptr;
    }

    return open;
  }
} // namespace Detail

/// @brief C++ constructor
HeFileSystemMgr::HeFileSystemMgr() {
  mParser = new HeFileSystemParser();
  MUST_PASS(mParser);

  io_construct_main_drive(mDriveTrait);

  kout << "OpenHeFS: Allocated HeFileSystemParser...\r";
}

HeFileSystemMgr::~HeFileSystemMgr() {
  if (mParser) {
    kout << "OpenHeFS: Destroying HeFileSystemParser...\r";

    delete mParser;
    mParser = nullptr;
  }
}

/// @brief Removes a file, or an empty directory, at a path.
bool HeFileSystemMgr::Remove(_Input const Char* path) {
  Utf8Char dir[kOpenHeFSFileNameLen + 1];
  Utf8Char name[kOpenHeFSFileNameLen + 1];

  if (Detail::hefs_split_path(path, dir, name) &&
      mParser->DeleteINode(&mDriveTrait, 0, dir, name, kOpenHeFSFileKindRegular))
    return YES;

  Utf8Char full[kOpenHeFSFileNameLen + 1];
  if (!Detail::hefs_copy_path(path, full)) return NO;

  return mParser->RemoveINodeDirectory(&mDriveTrait, 0, full);
}

/// @brief Creates a regular file.
/// @return The new file, opened; the caller frees it with mm_free_ptr.
NodePtr HeFileSystemMgr::Create(_Input const Char* path) {
  Utf8Char dir[kOpenHeFSFileNameLen + 1];
  Utf8Char name[kOpenHeFSFileNameLen + 1];

  if (!Detail::hefs_split_path(path, dir, name)) {
    err_global_get() = kErrorInvalidData;
    return nullptr;
  }

  if (!mParser->CreateINode(&mDriveTrait, 0, dir, name, kOpenHeFSFileKindRegular)) return nullptr;

  return Detail::hefs_open_kind(mParser, &mDriveTrait, path, kOpenHeFSFileKindRegular);
}

/// @brief Creates a directory.
/// @return An HEFS_OPEN_NODE describing the directory (no index node); the caller frees it.
NodePtr HeFileSystemMgr::CreateDirectory(const Char* path) {
  Utf8Char full[kOpenHeFSFileNameLen + 1];

  if (!Detail::hefs_copy_path(path, full)) {
    err_global_get() = kErrorInvalidData;
    return nullptr;
  }

  if (!mParser->CreateINodeDirectory(&mDriveTrait, 0, full)) return nullptr;

  HEFS_OPEN_NODE* open = Detail::hefs_alloc_open();
  if (!open) return nullptr;

  open->fNode.fKind = kOpenHeFSFileKindDirectory;
  return open;
}

/// @brief Creates a symbolic link node; its target is written as the file's data.
/// @return The new link, opened; the caller frees it with mm_free_ptr.
NodePtr HeFileSystemMgr::CreateAlias(const Char* path) {
  Utf8Char dir[kOpenHeFSFileNameLen + 1];
  Utf8Char name[kOpenHeFSFileNameLen + 1];

  if (!Detail::hefs_split_path(path, dir, name)) {
    err_global_get() = kErrorInvalidData;
    return nullptr;
  }

  if (!mParser->CreateINode(&mDriveTrait, 0, dir, name, kOpenHeFSFileKindSymbolicLink))
    return nullptr;

  return Detail::hefs_open_kind(mParser, &mDriveTrait, path, kOpenHeFSFileKindSymbolicLink);
}

NodePtr HeFileSystemMgr::CreateSwapFile(const Char* path) {
  if (!path || *path == 0) {
    kout << "OpenHeFS: CreateSwapFile called with null or empty path\r";
    return nullptr;
  }

  kout << "OpenHeFS: ERROR: Swap Files are not supported natively by OpenHeFS.\r";
  err_global_get() = kErrorInvalidData;

  return nullptr;
}

/// @brief Gets the root directory.
/// @return
const Char* NeFileSystemHelper::Root() {
  return kOpenHeFSRootDirectory;
}

/// @brief Gets the up-dir directory.
/// @return
const Char* NeFileSystemHelper::UpDir() {
  return kOpenHeFSUpDir;
}

/// @brief Gets the separator character.
/// @return
Char NeFileSystemHelper::Separator() {
  return kOpenHeFSSeparator;
}

/// @brief Gets the metafile character.
/// @return
Char NeFileSystemHelper::MetaFile() {
  return '\0';
}

/// @brief Opens an existing regular file.
/// @return A heap HEFS_OPEN_NODE, nullptr when absent; the caller frees it with mm_free_ptr.
_Output NodePtr HeFileSystemMgr::Open(_Input const Char* path, _Input const Char* r) {
  if (!path || *path == 0 || !r || *r == 0) {
    err_global_get() = kErrorInvalidData;
    return nullptr;
  }

  return Detail::hefs_open_kind(mParser, &mDriveTrait, path, kOpenHeFSFileKindRegular);
}

/// @brief Writes at the stream position, then advances it.
Void HeFileSystemMgr::Write(_Input NodePtr node, _Input VoidPtr data, _Input Int32 flags,
                            _Input SizeT size) {
  NE_UNUSED(flags);

  HEFS_OPEN_NODE* open = static_cast<HEFS_OPEN_NODE*>(node);
  if (!open || open->fOffset == 0 || !data || size == 0) return;

  if (!mParser->WriteINode(&mDriveTrait, open->fOffset, open->fPosition, data, size)) return;

  open->fPosition += size;
  Detail::hefs_refresh(&mDriveTrait, open);
}

/// @brief Reads size bytes from the stream position, then advances it.
/// @return A heap buffer of size bytes, zero-filled past the end of the file.
_Output VoidPtr HeFileSystemMgr::Read(_Input NodePtr node, _Input Int32 flags, _Input SizeT size) {
  NE_UNUSED(flags);

  HEFS_OPEN_NODE* open = static_cast<HEFS_OPEN_NODE*>(node);
  if (!open || open->fOffset == 0 || size == 0) return nullptr;

  VoidPtr buf = mm_alloc_ptr(size, Yes, No);
  if (!buf) return nullptr;

  rt_set_memory(buf, 0, size);

  open->fPosition += mParser->ReadINode(&mDriveTrait, open->fNode, open->fPosition, buf, size);

  return buf;
}

/// @brief Replaces the whole file with data.
Void HeFileSystemMgr::Write(_Input const Char* name, _Input NodePtr node, _Input VoidPtr data,
                            _Input Int32 flags, _Input SizeT size) {
  NE_UNUSED(name);
  NE_UNUSED(flags);

  HEFS_OPEN_NODE* open = static_cast<HEFS_OPEN_NODE*>(node);
  if (!open || open->fOffset == 0 || !data || size == 0) return;

  if (!mParser->ReplaceINode(&mDriveTrait, open->fOffset, data, size)) return;

  open->fPosition = size;
  Detail::hefs_refresh(&mDriveTrait, open);
}

/// @brief Reads the file from its start.
/// @return A heap buffer of sz bytes, zero-filled past the end of the file.
_Output VoidPtr HeFileSystemMgr::Read(_Input const Char* name, _Input NodePtr node,
                                      _Input Int32 flags, _Input SizeT sz) {
  NE_UNUSED(name);
  NE_UNUSED(flags);

  HEFS_OPEN_NODE* open = static_cast<HEFS_OPEN_NODE*>(node);
  if (!open || open->fOffset == 0 || sz == 0) return nullptr;

  VoidPtr buf = mm_alloc_ptr(sz, Yes, No);
  if (!buf) return nullptr;

  rt_set_memory(buf, 0, sz);
  mParser->ReadINode(&mDriveTrait, open->fNode, 0, buf, sz);

  return buf;
}

/// @brief Moves the stream position; writes past the end grow the file with zeros.
_Output Bool HeFileSystemMgr::Seek(NodePtr node, SizeT off) {
  HEFS_OPEN_NODE* open = static_cast<HEFS_OPEN_NODE*>(node);
  if (!open || open->fOffset == 0) return NO;

  open->fPosition = off;
  return YES;
}

/// @brief Tell the stream position.
/// @return kFileMgrNPos if invalid, else the current offset.
_Output SizeT HeFileSystemMgr::Tell(NodePtr node) {
  HEFS_OPEN_NODE* open = static_cast<HEFS_OPEN_NODE*>(node);
  if (!open || open->fOffset == 0) return kFileMgrNPos;

  return open->fPosition;
}

/// @brief Rewinds the stream position to the start.
_Output Bool HeFileSystemMgr::Rewind(NodePtr node) {
  return this->Seek(node, 0);
}

/// @brief Size of a file's data.
/// @param node an HEFS_OPEN_NODE, as returned by Open().
/// @return The index node's recorded size, zero for a null node.
_Output SizeT HeFileSystemMgr::Size(NodePtr node) {
  if (!node) return 0UL;
  return static_cast<HEFS_OPEN_NODE*>(node)->fNode.fSize;
}

/// @brief Describes an open node; directories carry no index node, so only fDirectory is set.
BOOL HeFileSystemMgr::GetInfo(_Input NodePtr node, _Output FILEMGR_STAT* out) {
  HEFS_OPEN_NODE* open = static_cast<HEFS_OPEN_NODE*>(node);

  if (!open || !out) {
    err_global_get() = kErrorInvalidData;
    return NO;
  }

  rt_set_memory(out, 0, sizeof(FILEMGR_STAT));

  out->fDirectory = open->fNode.fKind == kOpenHeFSFileKindDirectory;
  out->fType      = static_cast<UInt8>(open->fNode.fKind);

  if (open->fOffset == 0) return YES;

  const HEFS_INDEX_NODE& in = open->fNode;

  out->fCreationTime   = in.fCreated;
  out->fLastAccessTime = in.fAccessed;
  out->fLastWriteTime  = in.fModified;
  out->fChangeTime     = in.fModified;
  out->fEndOfFile      = in.fSize;
  out->fAllocationSize = Detail::hefs_extent_len(in.fSize);
  out->fNumberOfLinks  = 1;
  out->fInodeNumber    = static_cast<UInt32>(open->fOffset / kOpenHeFSBlockLen);
  out->fMode           = in.fMode;
  out->fUID            = in.fUID;
  out->fGID            = in.fGID;

  return YES;
}

/// @brief Directory listing is not possible: OpenHeFS stores names only as hashes.
BOOL HeFileSystemMgr::ReadDir(_Input NodePtr node, _Input UInt64 cookie,
                              _Output FILEMGR_DIRENT* out, _Output UInt64* next_cookie) {
  NE_UNUSED(node);
  NE_UNUSED(cookie);
  NE_UNUSED(out);
  NE_UNUSED(next_cookie);

  err_global_get() = kErrorUnimplemented;
  return NO;
}

/// @brief Reads a symbolic link's target, which is stored as the link's data.
/// @return Bytes copied (not NUL-terminated), -1 when the node is not a link.
Int32 HeFileSystemMgr::ReadLink(_Input NodePtr node, _Output Char* buf, _Input SizeT buf_size) {
  HEFS_OPEN_NODE* open = static_cast<HEFS_OPEN_NODE*>(node);

  if (!open || !buf || buf_size == 0 || open->fOffset == 0 ||
      open->fNode.fKind != kOpenHeFSFileKindSymbolicLink) {
    err_global_get() = kErrorInvalidData;
    return -1;
  }

  return static_cast<Int32>(mParser->ReadINode(&mDriveTrait, open->fNode, 0, buf, buf_size));
}

/// @brief Returns the parser of OpenHeFS.
_Output HeFileSystemParser* HeFileSystemMgr::GetParser() {
  return mParser;
}

} // namespace Ne::Kernel

#endif // ifdef __FSKIT_INCLUDES_OPENHEFS__
#endif // ifndef __NE_MINIMAL_OS__
