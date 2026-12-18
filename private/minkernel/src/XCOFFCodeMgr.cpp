// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026, Amlal El Mahrouss (amlal@nekernel.org)
// Licensed under the Apache License, Version 2.0 (see LICENSE file)
// Official repository: https://github.com/ne-app-eu/krnl

#include <KernelKit/DebugOutput.h>
#include <KernelKit/HeapMgr.h>
#include <KernelKit/ProcessScheduler.h>
#include <KernelKit/XCOFFCodeMgr.h>
#include <NeKit/Config.h>
#include <NeKit/KString.h>
#include <NeKit/OwnPtr.h>

/// @file XCOFFCodeMgr.cpp
/// @brief XCOFF64 backend for the Code Manager.
/// @note Validation lives in XCOFFParser.cpp; this file only binds it to FileMgr and the scheduler.

#define kXCOFFNameSymbol "__XCOFFProgramName"
#define kXCOFFBlobFork "__NEXCOFFBlob"

namespace Ne::Kernel {

namespace Detail {
  /***********************************************************************************/
  /// @brief Get the XCOFF target according to the compiled architecture.
  /***********************************************************************************/
  static UInt16 ldr_get_platform_xcoff(void) {
#if defined(__NE_PPC64__)
    return kXCOFFTargetPOWER64;
#else
    return kXCOFFTargetInvalid;
#endif // __NE_PPC64__
  }
} // namespace Detail

/***********************************************************************************/
/// @brief XCOFF loader constructor w/ blob.
/// @param blob heap blob, owned by the loader from now on.
/***********************************************************************************/
XCOFFLoader::XCOFFLoader(const VoidPtr blob) : fCachedBlob(blob) {
  this->Parse(mm_get_ptr_size(blob));
}

/***********************************************************************************/
/// @brief XCOFF loader constructor.
/// @param path the filesystem path.
/// @param size the image size in bytes.
/***********************************************************************************/
XCOFFLoader::XCOFFLoader(const Char* path, SizeT size)
    : fCachedBlob(static_cast<VoidPtr>(nullptr)) {
  if (!path || size == 0) {
    fBad = YES;
    return;
  }

  fFile.New(const_cast<Char*>(path), kRestrictRB);

  if (!fFile) {
    kout << "XCOFFLoader: error: Unable to open the image.\r";
    fBad = YES;
    return;
  }

  fPath       = KStringBuilder::Construct(path).Leak();
  fCachedBlob = fFile->Read(kXCOFFBlobFork, size);

  this->Parse(size);
}

/***********************************************************************************/
/// @brief Validates the cached blob, marking the loader bad and freeing it on failure.
/***********************************************************************************/
Void XCOFFLoader::Parse(SizeT size) {
  ErrorT err = ldr_xcoff_validate(fCachedBlob.Leak().Leak(), size, fImage);

  if (err == kErrorSuccess) return;

  kout << "XCOFFLoader: warning: Binary format error!\r";

  fBad = YES;

  if (fCachedBlob.Leak().Leak()) mm_free_ptr(fCachedBlob.Leak().Leak());
  fCachedBlob.Leak().Leak() = nullptr;
}

/***********************************************************************************/
/// @brief XCOFF destructor.
/***********************************************************************************/
XCOFFLoader::~XCOFFLoader() {
  if (fCachedBlob.Leak().Leak()) mm_free_ptr(fCachedBlob.Leak().Leak());
}

/***********************************************************************************/
/// @brief Finds the section according to its name.
/// @param name name of section.
/***********************************************************************************/
ErrorOr<VoidPtr> XCOFFLoader::FindSectionByName(const Char* name) {
  if (fBad) return ErrorOr<VoidPtr>{kErrorInvalidData};
  return ldr_xcoff_find_section(fImage, name);
}

/***********************************************************************************/
/// @brief Finds an extern symbol according to its name.
/// @param name name of symbol.
/// @param kind kXCOFFTypeText, kXCOFFTypeData or kXCOFFTypeBSS.
/***********************************************************************************/
ErrorOr<VoidPtr> XCOFFLoader::FindSymbol(const Char* name, Int32 kind) {
  if (fBad) return ErrorOr<VoidPtr>{kErrorInvalidData};

  UInt16 section_num = kXCOFFSectionNumUndefined;

  switch (kind) {
  case kXCOFFTypeText:
    section_num = fImage.fAux->fSecNumText;
    break;
  case kXCOFFTypeData:
    section_num = fImage.fAux->fSecNumData;
    break;
  case kXCOFFTypeBSS:
    section_num = fImage.fAux->fSecNumBss;
    break;
  default:
    return ErrorOr<VoidPtr>{kErrorInvalidData};
  }

  if (section_num == kXCOFFSectionNumUndefined) return ErrorOr<VoidPtr>{kErrorInvalidData};

  return ldr_xcoff_find_symbol(fImage, name, section_num);
}

/// @brief Finds the program name, guaranteed NUL-terminated inside the data section.
ErrorOr<VoidPtr> XCOFFLoader::FindProgramName() {
  if (fBad || fImage.fAux->fSecNumData == kXCOFFSectionNumUndefined)
    return ErrorOr<VoidPtr>{kErrorInvalidData};

  return ldr_xcoff_find_string_symbol(fImage, kXCOFFNameSymbol, fImage.fAux->fSecNumData);
}

/// @brief Finds the executable entrypoint from the auxiliary header.
ErrorOr<VoidPtr> XCOFFLoader::FindStart() {
  if (fBad) return ErrorOr<VoidPtr>{kErrorExecutable};

  auto entry = ldr_xcoff_find_entry(fImage);
  if (!entry) return ErrorOr<VoidPtr>{kErrorExecutable};

  return entry;
}

/// @brief Tells if the executable is loaded or not.
/// @return Whether it's not bad and is cached.
BOOL XCOFFLoader::IsLoaded() {
  return !fBad;
}

BOOL XCOFFLoader::IsRunnable() {
  if (fBad) return NO;

  const UInt16 platform = Detail::ldr_get_platform_xcoff();
  return platform != kXCOFFTargetInvalid && fImage.fHeader->fTarget == platform;
}

SizeT XCOFFLoader::StackSize() {
  if (fBad || fImage.fAux->fMaxStack == 0 || fImage.fAux->fMaxStack > kCPSMaxStackSz)
    return kCPSMaxStackSz;

  return fImage.fAux->fMaxStack;
}

Void XCOFFLoader::ReleaseBlob() {
  fCachedBlob.Leak().Leak() = nullptr;
  fImage                    = XCOFF_IMAGE{};
  fBad                      = YES;
}

const Char* XCOFFLoader::Path() {
  if (!fPath) return "(null)";
  return fPath.Leak().CData();
}

const Char* XCOFFLoader::AsString() {
  return "POWER64 XCOFF";
}

const Char* XCOFFLoader::MIME() {
  return kXCOFFApplicationMime;
}

ErrorOr<VoidPtr> XCOFFLoader::GetBlob() {
  return ErrorOr<VoidPtr>{this->fCachedBlob.Leak().Leak()};
}

namespace Detail {
  /***********************************************************************************/
  /// @brief Spawns a process from a runnable image and hands it the blob.
  /// @note The program name symbol is optional; the image path names the process otherwise.
  /***********************************************************************************/
  static ProcessID ldr_xcoff_spawn(XCOFFLoader&                       exec,
                                   const UserProcess::ExecutableKind& process_kind) {
    if (!exec.IsLoaded()) return kCPSInvalidPID;

    if (!exec.IsRunnable()) {
      kout << "XCOFFLoader: error: Image target does not match this kernel.\r";
      return kCPSInvalidPID;
    }

    auto start = exec.FindStart();
    if (!start) return kCPSInvalidPID;

    auto        name_sym = exec.FindProgramName();
    const Char* name = name_sym ? static_cast<const Char*>(name_sym.Leak().Leak()) : exec.Path();

    /// @note Read before ReleaseBlob(), which drops the parsed view.
    const SizeT stack_size = exec.StackSize();
    const SizeT blob_size  = exec.BlobSize();

    ProcessID id = UserProcessScheduler::The().Spawn(name, start.Leak().Leak(),
                                                     exec.GetBlob().Leak().Leak(), blob_size);

    if (id == kCPSInvalidPID) return kCPSInvalidPID;

    /// @note The process frees Image.fBlob on exit, so the loader must stop owning it.
    exec.ReleaseBlob();

    auto& process     = UserProcessScheduler::The().TheCurrentTeam().AsArray()[id];
    process.Kind      = process_kind;
    process.StackSize = stack_size;

    return id;
  }
} // namespace Detail

ProcessID rtl_create_user_process(XCOFFLoader&                       exec,
                                  const UserProcess::ExecutableKind& process_kind) {
  return Detail::ldr_xcoff_spawn(exec, process_kind);
}

ProcessID rtl_create_kernel_process(XCOFFLoader&                       exec,
                                    const UserProcess::ExecutableKind& process_kind) {
  ProcessID id = Detail::ldr_xcoff_spawn(exec, process_kind);

  if (id == kCPSInvalidPID) return kCPSInvalidPID;

  UserProcessScheduler::The().TheCurrentTeam().AsArray()[id].SubSystem =
      ProcessSubsystem::kProcessSubsystemKernel;

  return id;
}

} // namespace Ne::Kernel
