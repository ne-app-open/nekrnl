// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026, Amlal El Mahrouss (amlal@nekernel.org)
// Licensed under the Apache License, Version 2.0 (see LICENSE file)
// Official repository: https://github.com/ne-app-eu/krnl

#include <ArchKit/ArchKit.h>
#include <HALKit/Generic/PhysicalMemory.h>
#include <KernelKit/DebugOutput.h>
#include <KernelKit/HeapMgr.h>
#include <KernelKit/PEFCodeMgr.h>
#include <KernelKit/ProcessScheduler.h>
#include <NeKit/Config.h>
#include <NeKit/KString.h>
#include <NeKit/KernelPanic.h>
#include <NeKit/OwnPtr.h>
#include <NeKit/Utils.h>

/// @author Amlal El Mahrouss (amlal@nekernel.org)
/// @brief PEF backend for the Code Manager.
/// @file PEFCodeMgr.cpp

/// @brief PEF stack size symbol.
#define kPefStackSizeSymbol "__PEFSizeOfReserveStack"
#define kPefHeapSizeSymbol "__PEFSizeOfReserveHeap"
#define kPefNameSymbol "__PEFProgramName"
#define kPefImageStart "__ImageStart"

namespace Ne::Kernel {

namespace Detail {
  /***********************************************************************************/
  /// @brief Get the PEF platform signature according to the compiled architecture.
  /***********************************************************************************/
  static UInt32 ldr_get_platform(void) {
#if defined(__NE_32X0__)
    return kPefArch32x0;
#elif defined(__NE_64X0__)
    return kPefArch64x0;
#elif defined(__NE_AMD64__)
    return kPefArchAMD64;
#elif defined(__NE_PPC64__)
    return kPefArchPowerPC;
#elif defined(__NE_ARM64__)
    return kPefArchARM64;
#else
    return kPefArchInvalid;
#endif // __32x0__ || __64x0__ || __x86_64__
  }
  /// @brief Compare a container magic against a wanted one.
  STATIC Bool pef_magic_eq(const Char* magic, const Char* want) {
    if (!magic || !want) return NO;

    for (SizeT i{}; i < kPefMagicLen - 1; ++i) {
      if (magic[i] != want[i]) return NO;
    }

    return YES;
  }

  /// @brief Compare a fixed size, possibly unterminated, name field.
  STATIC Bool pef_name_eq(const Char* field, const Char* want) {
    if (!field || !want) return NO;

    auto field_len = rt_string_len(field, kPefNameLen);

    if (field_len >= kPefNameLen) return NO;

    auto want_len = rt_string_len(want, kPefNameLen);

    if (want_len != field_len) return NO;

    for (SizeT i{}; i < field_len; ++i) {
      if (field[i] != want[i]) return NO;
    }

    return YES;
  }

  /// @brief Build the section name for a symbol, mangling spaces.
  STATIC Bool pef_make_name(Char* dst, const SizeT dst_sz, const Int32 kind, const Char* name) {
    if (!dst || !dst_sz || !name || kind == kPefInvalid) return NO;

    const Char* prefix = nullptr;

    switch (kind) {
    case kPefCode:
      prefix = ".code64";
      break;
    case kPefData:
      prefix = ".data64";
      break;
    case kPefZero:
      prefix = ".zero64";
      break;
    default:
      return NO;
    }

    auto prefix_len = rt_string_len(prefix, dst_sz);
    auto name_len   = rt_string_len(name, dst_sz);

    if (name_len >= dst_sz - prefix_len) return NO;

    rt_copy_memory((VoidPtr) prefix, dst, prefix_len);
    rt_copy_memory((VoidPtr) name, dst + prefix_len, name_len);

    for (SizeT i = prefix_len; i < prefix_len + name_len; ++i) {
      if (rt_is_space(dst[i])) dst[i] = '$';
    }

    dst[prefix_len + name_len] = 0;

    return YES;
  }

  /// @brief Validate the container header of a flat blob.
  STATIC Bool pef_read_container(const UInt8* blob, const SizeT len, PEFContainer* out) {
    if (!blob || len < sizeof(PEFContainer)) return NO;

    rt_copy_memory((VoidPtr) blob, out, sizeof(PEFContainer));

    if (!pef_magic_eq(out->Magic, kPefMagic) && !pef_magic_eq(out->Magic, kPefMagicFat)) return NO;

    if (out->Abi != kPefAbi) return NO;
    if (out->Count < 1 || out->Count > kPefMaxSections) return NO;

    /// @note never Count * sizeof(), that product is free to wrap.
    if (out->Count > (len - sizeof(PEFContainer)) / sizeof(PEFCommandHeader)) return NO;

    return YES;
  }

  /// @brief Find a section header by name and kind inside a flat blob.
  STATIC Bool pef_find_section(const UInt8* blob, const SizeT len, const Char* name,
                               const Int32 kind, PEFCommandHeader* out) {
    PEFContainer container{};

    if (!pef_read_container(blob, len, &container)) return NO;

    const Bool  kIsFat   = pef_magic_eq(container.Magic, kPefMagicFat);
    const SizeT kTableSz = container.Count * sizeof(PEFCommandHeader);

    for (SizeT i{}; i < container.Count; ++i) {
      rt_copy_memory((VoidPtr) (blob + sizeof(PEFContainer) + (i * sizeof(PEFCommandHeader))), out,
                     sizeof(PEFCommandHeader));

      if (out->Kind != kind) continue;
      if (!pef_name_eq(out->Name, name)) continue;

      if (out->Cpu != ldr_get_platform() && !kIsFat) return NO;

      if (out->VMSize < 1 || out->VMSize > kPefMaxImageSz) return NO;
      /// @note sections live inside the image window, the heap owns everything past it.
      if (out->VMAddress < kPefBaseOrigin) return NO;
      if (out->VMAddress - kPefBaseOrigin > kPefMaxImageSz - out->VMSize) return NO;
      if (out->OffsetSize > out->VMSize) return NO;

      if (out->OffsetSize > 0) {
        if (out->Offset > len) return NO;
        if (out->OffsetSize > len - out->Offset) return NO;
        /// @note content may not alias the header table it was validated from.
        if (out->Offset < sizeof(PEFContainer) + kTableSz) return NO;
      }

      return YES;
    }

    return NO;
  }

  /// @brief Unmap n pages from base, handing the frames back.
  STATIC Void ldr_unmap_pages(UIntPtr base, SizeT n) {
    if (!n) return;

    while (n-- > 0) {
      HAL::pmmi_free_frame(HAL::mm_unmap_page((VoidPtr) (base + (n * kPageSize))));
    }
  }

  /// @brief Pages a section occupies at its virtual address.
  STATIC SizeT pef_section_pages(const PEFCommandHeader& hdr) {
    return hdr.VMSize / kPageSize + ((hdr.VMSize % kPageSize) ? 1 : 0);
  }

  /// @brief Instantiate a section at its virtual address, backed by frames.
  /// @param src the section's file contents, or null for a zero filled (.zero64) section.
  STATIC ErrorOr<VoidPtr> pef_load_section(const PEFCommandHeader& hdr, const VoidPtr src) {
    if (hdr.VMSize < 1 || hdr.VMAddress == 0) return ErrorOr<VoidPtr>{kErrorInvalidData};
    if (!src && hdr.OffsetSize > 0) return ErrorOr<VoidPtr>{kErrorInvalidData};

    SizeT pages = pef_section_pages(hdr);

    for (SizeT i{}; i < pages; ++i) {
      auto frame = HAL::pmmi_alloc_frame();

      if (!frame || HAL::mm_map_page((VoidPtr) (hdr.VMAddress + (i * kPageSize)), (VoidPtr) frame,
                                     HAL::kMMFlagsPresent | HAL::kMMFlagsWr | HAL::kMMFlagsUser) !=
                        kErrorSuccess) {
        HAL::pmmi_free_frame(frame);
        ldr_unmap_pages(hdr.VMAddress, i);

        return ErrorOr<VoidPtr>{kErrorHeapOutOfMemory};
      }
    }

    /// @note Fresh frames hold stale data: whatever the file does not cover reads as zero.
    rt_set_memory((VoidPtr) hdr.VMAddress, 0, pages * kPageSize);

    if (src && hdr.OffsetSize > 0) {
      rt_copy_memory_safe(src, (VoidPtr) hdr.VMAddress, hdr.OffsetSize, hdr.VMSize);
    }

    return ErrorOr<VoidPtr>{(VoidPtr) hdr.VMAddress};
  }
} // namespace Detail

/***********************************************************************************/
/// @brief PEF loader constructor w/ blob.
/// @param blob file blob.
/// @param len size of the blob, bounds every walk over it.
/***********************************************************************************/
PEFLoader::PEFLoader(const VoidPtr blob, const SizeT len)
    : fCachedBlob(blob), fCachedBlobSz(len), fOwnsBlob(NO) {
  if (!fCachedBlob.Leak().Leak() || len < sizeof(PEFContainer)) {
    this->fBad = YES;
    return;
  }

  PEFContainer* container = reinterpret_cast<PEFContainer*>(fCachedBlob.Leak().Leak());

  if (container->Abi == kPefAbi &&
      container->Count >=
          3) { /* if same ABI, AND: .text, .bss, .data (or at least similar) exists */
    if (container->Cpu == Detail::ldr_get_platform() && container->Magic[0] == kPefMagic[0] &&
        container->Magic[1] == kPefMagic[1] && container->Magic[2] == kPefMagic[2] &&
        container->Magic[3] == kPefMagic[3] && container->Magic[4] == kPefMagic[4]) {
      return;
    } else if (container->Magic[0] == kPefMagicFat[0] && container->Magic[1] == kPefMagicFat[1] &&
               container->Magic[2] == kPefMagicFat[2] && container->Magic[3] == kPefMagicFat[3] &&
               container->Magic[4] == kPefMagicFat[4]) {
      /// This is a fat binary. Treat it as such.
      this->fFatBinary = YES;
      return;
    }
  }

  kout << "PEFLoader: warning: Binary format error!\r";

  this->fFatBinary = NO;
  this->fBad       = YES;

  this->fCachedBlob.Leak().Leak() = nullptr;
}

/***********************************************************************************/
/// @brief PEF loader constructor.
/// @param path the filesystem path.
/***********************************************************************************/
PEFLoader::PEFLoader(const Char* path) : fCachedBlob(nullptr), fFatBinary(false), fBad(false) {
  if (!path || *path == 0) {
    this->fBad = YES;
    return;
  }

  fFile.New(const_cast<Char*>(path), kRestrictRB);

  if (!fFile || !fFile->IsOpen()) {
    this->fBad = YES;
    return;
  }

  fPath = KStringBuilder::Construct(path).Leak();

  constexpr auto kPefHeader = "PEF_CONTAINER";

  /// @note Read the whole file: every later walk is bounded by fCachedBlobSz.
  fCachedBlobSz = fFile->Size();

  if (fCachedBlobSz < sizeof(PEFContainer)) {
    kout << "PEFLoader: warning: Binary format error!\r";
    this->fBad = YES;
    return;
  }

  fCachedBlob = fFile->Read(kPefHeader, fCachedBlobSz);
  fOwnsBlob   = YES;

  if (fCachedBlob.HasError() || !fCachedBlob.Leak().Leak()) {
    fCachedBlob = ErrorOrAny{static_cast<VoidPtr>(nullptr)};
    kout << "PEFLoader: warning: Binary format error!\r";
    this->fBad       = YES;
    this->fFatBinary = NO;

    return;
  }

  PEFContainer* container = reinterpret_cast<PEFContainer*>(fCachedBlob.Leak().Leak());

  if (container->Abi == kPefAbi &&
      container->Count >=
          3) { /* if same ABI, AND: .text, .bss, .data (or at least similar) exists */
    if (container->Cpu == Detail::ldr_get_platform() && container->Magic[0] == kPefMagic[0] &&
        container->Magic[1] == kPefMagic[1] && container->Magic[2] == kPefMagic[2] &&
        container->Magic[3] == kPefMagic[3] && container->Magic[4] == kPefMagic[4]) {
      return;
    } else if (container->Magic[0] == kPefMagicFat[0] && container->Magic[1] == kPefMagicFat[1] &&
               container->Magic[2] == kPefMagicFat[2] && container->Magic[3] == kPefMagicFat[3] &&
               container->Magic[4] == kPefMagicFat[4]) {
      /// This is a fat binary, treat it as such.
      this->fFatBinary = YES;
      return;
    }
  }

  kout << "PEFLoader: warning: Binary format error!\r";

  this->fFatBinary = NO;
  this->fBad       = YES;

  if (this->fCachedBlob.Leak().Leak()) mm_free_ptr(this->fCachedBlob.Leak().Leak());
  this->fCachedBlob.Leak().Leak() = nullptr;
}

/***********************************************************************************/
/// @brief PEF destructor.
/***********************************************************************************/
PEFLoader::~PEFLoader() {
  /// @note Sections nobody took over (no successful spawn) go back with the loader.
  for (SizeT index = 0; index < fMappedCount; ++index)
    Detail::ldr_unmap_pages(fMapped[index].fVMAddress, fMapped[index].fPages);

  fMappedCount = 0;

  if (fOwnsBlob && fCachedBlob.Leak().Leak()) {
    mm_free_ptr(fCachedBlob.Leak().Leak());
  }
}

/***********************************************************************************/
/// @brief Finds the symbol according to it's name.
/// @param name name of symbol.
/// @param kind kind of symbol we want.
/***********************************************************************************/
ErrorOr<VoidPtr> PEFLoader::FindSymbol(const Char* name, Int32 kind) {
  if (!fCachedBlob.Leak().Leak() || fBad || !name) return ErrorOr<VoidPtr>{kErrorInvalidData};

  if (fCachedBlobSz > 0) {
    Char             sect_name[kPefNameLen] = {0};
    PEFCommandHeader hdr{};

    if (!Detail::pef_make_name(sect_name, kPefNameLen, kind, name))
      return ErrorOr<VoidPtr>{kErrorInvalidData};

    auto blob_ptr = reinterpret_cast<const UInt8*>(fCachedBlob.Leak().Leak());

    if (!Detail::pef_find_section(blob_ptr, fCachedBlobSz, sect_name, kind, &hdr))
      return ErrorOr<VoidPtr>{kErrorInvalidData};

    const UIntPtr kBegin = hdr.VMAddress;
    const UIntPtr kEnd   = kBegin + Detail::pef_section_pages(hdr) * kPageSize;

    if (hdr.VMSize < 1 || kBegin == 0 || kEnd <= kBegin) return ErrorOr<VoidPtr>{kErrorInvalidData};

    for (SizeT index = 0; index < fMappedCount; ++index) {
      const UIntPtr kMappedBegin = fMapped[index].fVMAddress;
      const UIntPtr kMappedEnd   = kMappedBegin + fMapped[index].fPages * kPageSize;

      /// @note Already mapped: hand the same section back.
      if (kMappedBegin == kBegin && fMapped[index].fPages == Detail::pef_section_pages(hdr))
        return ErrorOr<VoidPtr>{(VoidPtr) kBegin};

      /// @note Mapping over another section would leak its frames and corrupt its contents.
      if (kBegin < kMappedEnd && kMappedBegin < kEnd) return ErrorOr<VoidPtr>{kErrorInvalidData};
    }

    if (fMappedCount >= kPefMaxSections) return ErrorOr<VoidPtr>{kErrorInvalidData};

    kout << "PEFLoader: info: Load stub: " << hdr.Name << "!\r";

    auto section = Detail::pef_load_section(
        hdr, hdr.OffsetSize > 0 ? (VoidPtr) (blob_ptr + hdr.Offset) : nullptr);

    if (section.Error() != kErrorSuccess || !section.Leak().Leak()) return section;

    fMapped[fMappedCount].fVMAddress = kBegin;
    fMapped[fMappedCount].fPages     = Detail::pef_section_pages(hdr);
    ++fMappedCount;

    return section;
  }

  /// @note Both constructors either set fCachedBlobSz or mark the loader bad, so this is only
  /// reached by a broken invariant: refuse rather than map an unbounded section.
  return ErrorOr<VoidPtr>{kErrorInvalidData};
}

/// @brief Finds the executable entrypoint.
/// @return
ErrorOr<VoidPtr> PEFLoader::FindStart() {
  if (auto sym = this->FindSymbol(kPefStart, kPefCode); sym) return sym;

  return ErrorOr<VoidPtr>(kErrorExecutable);
}

/// @brief Tells if the executable is loaded or not.
/// @return Whether it's not bad and is cached.
bool PEFLoader::IsLoaded() {
  return fBad == false;
}

const Char* PEFLoader::Path() {
  return fPath.Leak().CData();
}

const Char* PEFLoader::AsString() {
#ifdef __32x0__
  return "32x0 PEF";
#elif defined(__64x0__)
  return "64x0 PEF";
#elif defined(__x86_64__)
  return "x86_64 PEF";
#elif defined(__aarch64__)
  return "AARCH64 PEF";
#elif defined(__powerpc64__)
  return "POWER64 PEF";
#else
  return "???? PEF";
#endif // __32x0__ || __64x0__ || __x86_64__ || __powerpc64__
}

const Char* PEFLoader::MIME() {
  return kPefApplicationMime;
}

ErrorOr<VoidPtr> PEFLoader::GetBlob() {
  return ErrorOr<VoidPtr>{this->fCachedBlob};
}

namespace Detail {
  /// @brief Spawns exec's process and fills in what both spawn flavors share.
  /// @note The blob is handed to the process: the scheduler frees Image.fBlob at exit when it is
  /// a heap pointer, so a borrowed heap blob is refused and an owned one is released.
  /// @note FindSymbol maps each section it returns at the section's VM address: the name and
  /// stack buffers back the process's own pages and must not be freed here.
  /// @note A found section has at least one whole page mapped, so reads shorter than a page
  /// from its start stay inside it.
  static_assert(kCPSNameLen <= kPageSize, "the name read must fit in a section's first page");
  static_assert(sizeof(UIntPtr) <= kPageSize, "the stack read must fit in a section's first page");

  STATIC ProcessID ldr_pef_spawn(PEFLoader& exec, const UserProcess::ExecutableKind& process_kind,
                                 const Bool kernel) {
    if (!exec.IsLoaded()) return kCPSInvalidPID;
    if (!exec.OwnsBlob() && mm_is_valid_ptr(exec.GetBlob().Leak().Leak())) return kCPSInvalidPID;

    auto start = exec.FindStart();
    if (start.Error() != kErrorSuccess) return kCPSInvalidPID;

    Char name[kCPSNameLen] = {};
    auto name_sym          = exec.FindSymbol(kPefNameSymbol, kPefData);

    if (auto src = static_cast<const Char*>(name_sym.Leak().Leak());
        name_sym.Error() == kErrorSuccess && src) {
      for (SizeT index = 0; index + 1 < kCPSNameLen && src[index]; ++index)
        name[index] = src[index];
    }

    if (name[0] == 0)
      rt_copy_memory_safe((VoidPtr) kPefImageStart, name, rt_string_len(kPefImageStart),
                          kCPSNameLen - 1);

    UIntPtr stack_size = kCPSMaxStackSz;
    auto    stack_sym  = exec.FindSymbol(kPefStackSizeSymbol, kPefData);

    if (stack_sym.Error() == kErrorSuccess && stack_sym.Leak().Leak()) {
      rt_copy_memory(stack_sym.Leak().Leak(), &stack_size, sizeof(UIntPtr));
      if (stack_size == 0 || stack_size > kCPSMaxStackSz) stack_size = kCPSMaxStackSz;
    }

    ProcessID id = UserProcessScheduler::The().Spawn(name, start.Leak().Leak(),
                                                     exec.GetBlob().Leak().Leak(), exec.BlobSz());

    if (id == kCPSInvalidPID) return kCPSInvalidPID;

    exec.ReleaseBlob();

    auto& process     = UserProcessScheduler::The().TheCurrentTeam().AsArray()[id];
    process.Kind      = process_kind;
    process.StackSize = stack_size;

    if (kernel) process.SubSystem = ProcessSubsystem::kProcessSubsystemKernel;

    return id;
  }
} // namespace Detail

ProcessID rtl_create_kernel_process(PEFLoader&                         exec,
                                    const UserProcess::ExecutableKind& process_kind) {
  return Detail::ldr_pef_spawn(exec, process_kind, YES);
}

ProcessID rtl_create_user_process(PEFLoader&                         exec,
                                  const UserProcess::ExecutableKind& process_kind) {
  return Detail::ldr_pef_spawn(exec, process_kind, NO);
}

} // namespace Ne::Kernel

// END
