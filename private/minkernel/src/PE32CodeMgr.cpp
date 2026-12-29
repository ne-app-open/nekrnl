// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026, Amlal El Mahrouss (amlal@nekernel.org)
// Licensed under the Apache License, Version 2.0 (see LICENSE file)
// Official repository: https://github.com/ne-app-eu/krnl

#include <CFKit/Utils.h>
#include <HALKit/Generic/PhysicalMemory.h>
#include <KernelKit/DebugOutput.h>
#include <KernelKit/HeapMgr.h>
#include <KernelKit/PE32CodeMgr.h>
#include <KernelKit/ProcessScheduler.h>
#include <NeKit/Config.h>
#include <NeKit/KString.h>
#include <NeKit/KernelPanic.h>
#include <NeKit/OwnPtr.h>

#define kPeStackSizeSymbol "__NESizeOfReserveStack"
#define kPeHeapSizeSymbol "__NESizeOfReserveHeap"
#define kPeNameSymbol "__NEProgramName"
#define kPeImageStart "__ImageStart"

#define kPeBlobFork "__NEPe32Blob"

namespace Ne::Kernel {

namespace Detail {
  /***********************************************************************************/
  /// @brief Get the PE32+ platform signature according to the compiled architecture.
  /***********************************************************************************/

  UInt32 ldr_get_platform_pe(void) {
#if defined(__NE_AMD64__)
    return kPEPlatformAMD64;
#elif defined(__NE_ARM64__)
    return kPEPlatformARM64;
#else
    return kPEPlatformInvalid;
#endif // __32x0__ || __64x0__ || __x86_64__
  }

  /// @brief COFF machine value this build can execute.
  UInt16 ldr_get_platform_pe_machine(void) {
#if defined(__NE_AMD64__)
    return kPeMachineAMD64;
#elif defined(__NE_ARM64__)
    return kPeMachineARM64;
#else
    return 0;
#endif
  }

  /// @brief Unmap n pages from base, handing the frames back.
  STATIC Void ldr_unmap_pages(UIntPtr base, SizeT n) {
    while (n-- > 0) {
      HAL::pmmi_free_frame(HAL::mm_unmap_page((VoidPtr) (base + (n * kPageSize))));
    }
  }
} // namespace Detail

/***********************************************************************************/
/// @brief Validates the cached blob; any failure marks the loader bad.
/***********************************************************************************/

Void PE32Loader::Parse() {
  auto blob = fCachedBlob.Leak().Leak();

  if (!blob || ldr_pe_validate(blob, fCachedBlobSz, fView) != kErrorSuccess) {
    fBad = YES;
    return;
  }

  if (fView.fHeader->Machine != Detail::ldr_get_platform_pe_machine() ||
      fView.fOptHeader->SizeOfImage < 1 || fView.fOptHeader->SizeOfImage > kPeMaxImageSz) {
    fBad = YES;
  }
}

/***********************************************************************************/
/// @brief PE32+ loader constructor w/ blob.
/// @param blob file blob, borrowed: the loader never frees it, and cannot spawn from it.
/// @param len its size in bytes.
/***********************************************************************************/

PE32Loader::PE32Loader(const VoidPtr blob, const SizeT len)
    : fCachedBlob(blob), fCachedBlobSz(len), fOwnsBlob(NO) {
  this->Parse();
}

/***********************************************************************************/
/// @brief PE32+ loader constructor.
/// @param path the filesystem path. The loader owns the blob it reads.
/***********************************************************************************/

PE32Loader::PE32Loader(const Char* path)
    : fCachedBlob(static_cast<VoidPtr>(nullptr)), fBad(NO), fOwnsBlob(YES) {
  if (!path || *path == 0) {
    fBad = YES;
    return;
  }

  fFile.New(const_cast<Char*>(path), kRestrictRB);
  fPath = KStringBuilder::Construct(path).Leak();

  if (!fFile || !fFile->IsOpen()) {
    fBad = YES;
    return;
  }

  fCachedBlobSz = fFile->Size();

  if (fCachedBlobSz == 0) {
    fBad = YES;
    return;
  }

  auto kPefHeader = kPeBlobFork;
  fCachedBlob     = fFile->Read(kPefHeader, fCachedBlobSz);

  if (fCachedBlob.HasError() || !fCachedBlob.Leak().Leak()) {
    fCachedBlob = ErrorOrAny{static_cast<VoidPtr>(nullptr)};
    fBad        = YES;
    return;
  }

  this->Parse();
}

/***********************************************************************************/
/// @brief PE32+ destructor.
/***********************************************************************************/

PE32Loader::~PE32Loader() {
  if (fOwnsBlob && fCachedBlob.Leak().Leak()) mm_free_ptr(fCachedBlob.Leak().Leak());

  fFile.Reset();
}

/***********************************************************************************/
/// @brief Finds the section  according to its name.
/// @param name name of section.
/***********************************************************************************/

ErrorOr<VoidPtr> PE32Loader::FindSectionByName(const Char* name) {
  if (fBad || !name) return ErrorOr<VoidPtr>{kErrorInvalidData};

  return ldr_pe_find_section(fView, name);
}

/***********************************************************************************/
/// @brief Finds the symbol according to it's name.
/// @param name name of symbol.
/// @param kind kind of symbol we want.
/// @return For kPETypeText, the symbol's address in the mapped image (the image is mapped on
/// demand); for data and BSS, its bytes inside the file blob.
/***********************************************************************************/

ErrorOr<VoidPtr> PE32Loader::FindSymbol(const Char* name, Int32 kind) {
  if (fBad || !name) return ErrorOr<VoidPtr>{kErrorInvalidData};

  const Char* section_name = nullptr;

  switch (kind) {
  case kPETypeData:
    section_name = ".data";
    break;
  case kPETypeBSS:
    section_name = ".bss";
    break;
  case kPETypeText:
    section_name = ".text";
    break;
  default:
    return ErrorOr<VoidPtr>{kErrorInvalidData};
  }

  auto sec = ldr_pe_find_section(fView, section_name);
  if (!sec) return ErrorOr<VoidPtr>{kErrorInvalidData};

  auto section = static_cast<const LDR_SECTION_HEADER*>(sec.Leak().Leak());
  auto symbol  = ldr_pe_find_export(fView, name, section);

  if (!symbol || kind != kPETypeText) return symbol;

  /// @note Code must be reached through the mapped image, not the file blob.
  auto image = this->LoadImage();
  if (!image) return ErrorOr<VoidPtr>{kErrorExecutable};

  const UIntPtr file_off = (UIntPtr) symbol.Leak().Leak() - (UIntPtr) fView.fBlob;
  const UIntPtr rva      = file_off - section->PointerToRawData + section->VirtualAddress;

  return ErrorOr<VoidPtr>{(VoidPtr) (fView.fOptHeader->ImageBase + rva)};
}

ErrorOr<VoidPtr> PE32Loader::FindDataSymbol(const Char* name, SizeT& remaining) {
  remaining = 0;
  if (fBad || !name) return ErrorOr<VoidPtr>{kErrorInvalidData};

  auto sec = ldr_pe_find_section(fView, ".data");
  if (!sec) return ErrorOr<VoidPtr>{kErrorInvalidData};

  return ldr_pe_find_export(fView, name, static_cast<const LDR_SECTION_HEADER*>(sec.Leak().Leak()),
                            &remaining);
}

/***********************************************************************************/
/// @brief Instantiate the image and map it at its preferred base.
/// @return the kernel address of the image.
/***********************************************************************************/

ErrorOr<VoidPtr> PE32Loader::LoadImage() {
  if (this->fImage) return ErrorOr<VoidPtr>{fImage};

  if (this->fBad || !this->fCachedBlob.Leak().Leak() || !fCachedBlobSz)
    return ErrorOr<VoidPtr>{kErrorInvalidData};

  /// @note Parse() already bounds-checked the headers and the section table.
  auto blob   = reinterpret_cast<const Char*>(fView.fBlob);
  auto header = fView.fHeader;
  auto opt    = fView.fOptHeader;

  // This count the amount of pages from the SizeOfImage field of a PE32 image.
  SizeT pages = opt->SizeOfImage / kPageSize + ((opt->SizeOfImage % kPageSize) ? 1 : 0);

  /// @note frames back the image, the heap is not page aligned and the PTE
  /// would silently shift the whole view. Frames come zeroed, so BSS is done.
  for (SizeT i{}; i < pages; ++i) {
    auto frame = HAL::pmmi_alloc_frame();

    if (!frame || HAL::mm_map_page((VoidPtr) (opt->ImageBase + (i * kPageSize)), (VoidPtr) frame,
                                   HAL::kMMFlagsPresent | HAL::kMMFlagsWr | HAL::kMMFlagsUser) !=
                      kErrorSuccess) {
      HAL::pmmi_free_frame(frame);
      Detail::ldr_unmap_pages(opt->ImageBase, i);

      return ErrorOr<VoidPtr>{kErrorHeapOutOfMemory};
    }
  }

  auto sect = fView.fSections;

  for (SizeT i = 0UL; i < header->NumberOfSections; ++i) {
    const LDR_SECTION_HEADER* sec = &sect[i];

    if (!sec->SizeOfRawData) continue;

    /// @note never a + b, both sums are free to wrap.
    if (sec->VirtualAddress > opt->SizeOfImage ||
        sec->SizeOfRawData > opt->SizeOfImage - sec->VirtualAddress ||
        sec->PointerToRawData > fCachedBlobSz ||
        sec->SizeOfRawData > fCachedBlobSz - sec->PointerToRawData) {
      Detail::ldr_unmap_pages(opt->ImageBase, pages);

      return ErrorOr<VoidPtr>{kErrorInvalidData};
    }

    rt_copy_memory_safe((VoidPtr) (blob + sec->PointerToRawData),
                        (VoidPtr) (opt->ImageBase + sec->VirtualAddress), sec->SizeOfRawData,
                        opt->SizeOfImage - sec->VirtualAddress);
  }

  fImage = (VoidPtr) opt->ImageBase;

  (Void)(kout << "PE32Loader: info: Mapped image at " << hex_number(opt->ImageBase) << kendl);

  return ErrorOr<VoidPtr>{fImage};
}

ErrorOr<VoidPtr> PE32Loader::FindStart() {
  auto image = this->LoadImage();

  if (!image.Leak().Leak()) return ErrorOr<VoidPtr>(kErrorExecutable);

  auto opt = fView.fOptHeader;

  if (!opt->AddressOfEntryPoint || opt->AddressOfEntryPoint >= opt->SizeOfImage)
    return ErrorOr<VoidPtr>(kErrorExecutable);

  return ErrorOr<VoidPtr>{(VoidPtr) (opt->ImageBase + opt->AddressOfEntryPoint)};
}

/// @brief Tells if the executable is loaded or not.
/// @return Whether it's not bad and is cached.
bool PE32Loader::IsLoaded() {
  return !fBad;
}

const Char* PE32Loader::Path() {
  return fPath.Leak().CData();
}

const Char* PE32Loader::AsString() {
#ifdef __32x0__
  return "32x0 PE";
#elif defined(__64x0__)
  return "64x0 PE";
#elif defined(__x86_64__)
  return "x86_64 PE";
#elif defined(__aarch64__)
  return "AARCH64 PE";
#elif defined(__powerpc64__)
  return "POWER64 PE";
#else
  return "???? PE";
#endif // __32x0__ || __64x0__ || __x86_64__ || __powerpc64__
}

const Char* PE32Loader::MIME() {
  return kPeApplicationMime;
}

ErrorOr<VoidPtr> PE32Loader::GetBlob() {
  return ErrorOr<VoidPtr>{this->fCachedBlob.Leak().Leak()};
}

namespace Detail {
  /// @brief Spawns exec's process and fills in what both spawn flavors share.
  /// @note The blob is handed to the process: the scheduler frees Image.fBlob at exit when it is
  /// a heap pointer. A borrowed heap blob would be freed under its owner, so it is refused;
  /// borrowed non-heap memory (the boot handover image) is never freed and may be spawned.
  STATIC ProcessID ldr_pe_spawn(PE32Loader& exec, const UserProcess::ExecutableKind& process_kind,
                                const Bool kernel) {
    if (!exec.IsLoaded()) return kCPSInvalidPID;
    if (!exec.OwnsBlob() && mm_is_valid_ptr(exec.GetBlob().Leak().Leak())) return kCPSInvalidPID;

    ErrorOrAny start = exec.FindStart();
    if (start.Error() != kErrorSuccess) return kCPSInvalidPID;

    /// @note The name symbol is untrusted data: copy at most what its section still holds.
    Char  name[kCPSNameLen] = {};
    SizeT remaining         = 0;
    auto  name_sym          = exec.FindDataSymbol(kPeNameSymbol, remaining);

    const Char* name_src =
        name_sym ? static_cast<const Char*>(name_sym.Leak().Leak()) : kPeImageStart;
    const SizeT name_max = name_sym ? remaining : rt_string_len(kPeImageStart);

    for (SizeT index = 0; index < name_max && index + 1 < kCPSNameLen && name_src[index]; ++index)
      name[index] = name_src[index];

    if (name[0] == 0)
      rt_copy_memory_safe((VoidPtr) kPeImageStart, name, rt_string_len(kPeImageStart),
                          kCPSNameLen - 1);

    /// @note Read the stack size before the hand-off below.
    UIntPtr stack_size = kCPSMaxStackSz;
    auto    stack_sym  = exec.FindDataSymbol(kPeStackSizeSymbol, remaining);

    if (stack_sym && remaining >= sizeof(UIntPtr)) {
      rt_copy_memory(stack_sym.Leak().Leak(), &stack_size, sizeof(UIntPtr));
      if (stack_size == 0 || stack_size > kCPSMaxStackSz) stack_size = kCPSMaxStackSz;
    }

    ProcessID id = UserProcessScheduler::The().Spawn(name, start.Leak().Leak(),
                                                     exec.GetBlob().Leak().Leak(), exec.BlobSize());

    if (id == kCPSInvalidPID) return kCPSInvalidPID;

    exec.ReleaseBlob();

    auto& process     = UserProcessScheduler::The().TheCurrentTeam().AsArray()[id];
    process.Kind      = process_kind;
    process.StackSize = stack_size;

    if (kernel) process.SubSystem = ProcessSubsystem::kProcessSubsystemKernel;

    return id;
  }
} // namespace Detail

ProcessID rtl_create_user_process(PE32Loader&                        exec,
                                  const UserProcess::ExecutableKind& process_kind) {
  return Detail::ldr_pe_spawn(exec, process_kind, NO);
}

ProcessID rtl_kernel_user_process(PE32Loader&                        exec,
                                  const UserProcess::ExecutableKind& process_kind) {
  return Detail::ldr_pe_spawn(exec, process_kind, YES);
}

} // namespace Ne::Kernel

// EOF
