// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026, Amlal El Mahrouss (amlal@nekernel.org)
// Licensed under the Apache License, Version 2.0 (see LICENSE file)
// Official repository: https://github.com/ne-app-eu/krnl

#ifndef KERNELKIT_XCOFFCODEMGR_H
#define KERNELKIT_XCOFFCODEMGR_H

#include <KernelKit/FileMgr.h>
#include <KernelKit/ILoader.h>
#include <KernelKit/XCOFF.h>
#include <KernelKit/XCOFFParser.h>
#include <NeKit/ErrorOr.h>
#include <NeKit/KString.h>

#ifndef KERNELKIT_PROCESS_SCHEDULER_H
#include <KernelKit/ProcessScheduler.h>
#endif

#define kXCOFFApplicationMime "application/vnd-xcoff-executable"

namespace Ne::Kernel {

///
/// \name XCOFFLoader
/// \brief XCOFF64 loader class.
/// \note Images are parsed on every architecture, but only spawned on the one fTarget names.
///
class XCOFFLoader NE_EXEC_LOADER {
private:
  explicit XCOFFLoader() = delete;

public:
  /// @param blob a heap blob; the loader takes ownership and sizes it with mm_get_ptr_size.
  explicit XCOFFLoader(const VoidPtr blob);

  /// @param path the filesystem path.
  /// @param size the image size in bytes; FileMgr cannot report a file's size yet.
  explicit XCOFFLoader(const Char* path, SizeT size);

  ~XCOFFLoader() override;

public:
  /// @note Not copyable: the loader owns its blob, and a copy would free it twice.
  NE_COPY_DELETE(XCOFFLoader)

public:
  const Char* Path() override;
  const Char* AsString() override;
  const Char* MIME() override;

public:
  ErrorOr<VoidPtr> FindStart() override;
  ErrorOr<VoidPtr> FindSectionByName(const Char* name);
  ErrorOr<VoidPtr> FindSymbol(const Char* name, Int32 kind) override;
  ErrorOr<VoidPtr> FindProgramName();
  ErrorOr<VoidPtr> GetBlob() override;

public:
  BOOL IsLoaded();

  /// @brief Whether the image's target matches the running kernel's architecture.
  BOOL IsRunnable();

  /// @brief The stack size requested by the image, clamped to the scheduler's maximum.
  SizeT StackSize();

  /// @brief Hands the blob over to a spawned process, which frees it on exit.
  Void ReleaseBlob();

  /// @brief Size of the validated blob, 0 when bad.
  SizeT BlobSize() const { return fImage.fSize; }

private:
  Void Parse(SizeT size);

private:
#ifdef __FSKIT_INCLUDES_NEFS__
  OwnPtr<FileStream<Char, NeFileSystemMgr>> fFile;
#elif defined(__FSKIT_INCLUDES_OPENHEFS__)
  OwnPtr<FileStream<Char, HeFileSystemMgr>> fFile;
#else
  OwnPtr<FileStream<Char>> fFile;
#endif // __FSKIT_INCLUDES_NEFS__

  Ref<KString> fPath;
  ErrorOrAny   fCachedBlob{};
  XCOFF_IMAGE  fImage{};
  BOOL         fBad{};
};

enum {
  kXCOFFTypeInvalid,
  kXCOFFTypeText = 100,
  kXCOFFTypeData,
  kXCOFFTypeBSS
};

ProcessID rtl_create_user_process(XCOFFLoader&                       exec,
                                  const UserProcess::ExecutableKind& process_kind);

ProcessID rtl_create_kernel_process(XCOFFLoader&                       exec,
                                    const UserProcess::ExecutableKind& process_kind);

} // namespace Ne::Kernel

#endif // ifndef KERNELKIT_XCOFFCODEMGR_H
