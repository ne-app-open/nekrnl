// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026, Amlal El Mahrouss (amlal@nekernel.org)
// Licensed under the Apache License, Version 2.0 (see LICENSE file)
// Official repository: https://github.com/ne-app-eu/krnl

#ifndef KERNELKIT_CODEMGR_PEF_H
#define KERNELKIT_CODEMGR_PEF_H

/// @file PEFCodeMgr.h
/// @brief PEF Code Manager header file.
/// @author Amlal El Mahrouss (amlal@nekernel.org)

#include <KernelKit/FileMgr.h>
#include <KernelKit/PEF.h>
#include <NeKit/ErrorOr.h>
#include <NeKit/KString.h>

#ifndef KERNELKIT_USERPROCESSSCHEDULER_H
#include <KernelKit/ProcessScheduler.h>
#endif

#define kPefApplicationMime "application/vnd-nekernel-executable"

namespace Ne::Kernel {

///
/// \name PEFLoader
/// \brief PEF loader class.
///
class PEFLoader NE_EXEC_LOADER {
private:
  explicit PEFLoader() = delete;

public:
  explicit PEFLoader(const VoidPtr blob, const SizeT len);
  explicit PEFLoader(const Char* path);
  ~PEFLoader() override;

public:
  /// @note The loader may own its blob: copies would free it twice.
  NE_COPY_DELETE(PEFLoader)

public:
  const Char* Path() override;
  const Char* AsString() override;
  const Char* MIME() override;

public:
  ErrorOr<VoidPtr> FindStart() override;
  ErrorOr<VoidPtr> FindSymbol(const Char* name, Int32 kind) override;
  ErrorOr<VoidPtr> GetBlob() override;

public:
  bool  IsLoaded();
  SizeT BlobSz() const { return fCachedBlobSz; }

  /// @brief Whether the loader frees the blob when destroyed.
  BOOL OwnsBlob() const { return fOwnsBlob; }

  /// @brief Hands the blob and the mapped sections over (to a spawned process): the loader stops
  /// freeing them.
  Void ReleaseBlob() {
    fOwnsBlob    = NO;
    fMappedCount = 0;
  }

private:
#ifdef __FSKIT_INCLUDES_NEFS__
  OwnPtr<FileStream<Char, NeFileSystemMgr>> fFile;
#elif defined(__FSKIT_INCLUDES_OPENHEFS__)
  OwnPtr<FileStream<Char, HeFileSystemMgr>> fFile;
#else
  OwnPtr<FileStream<Char>> fFile;
#endif // __FSKIT_INCLUDES_NEFS__

  Ref<KString> fPath;
  ErrorOrAny   fCachedBlob;
  SizeT        fCachedBlobSz{};
  BOOL         fFatBinary{};
  BOOL         fBad{};
  BOOL         fOwnsBlob{};

  /// @brief A section mapped by FindSymbol, so a repeat lookup reuses it instead of mapping it
  /// again over the same address and leaking the first frames.
  struct PEF_MAPPED_SECTION {
    UIntPtr fVMAddress{};
    SizeT   fPages{};
  };

  PEF_MAPPED_SECTION fMapped[kPefMaxSections]{};
  SizeT              fMappedCount{};
};

ProcessID rtl_create_user_process(PEFLoader& exec, const UserProcess::ExecutableKind& procKind);

} // namespace Ne::Kernel

#endif // ifndef KERNELKIT_CODEMGR_PEF_H
