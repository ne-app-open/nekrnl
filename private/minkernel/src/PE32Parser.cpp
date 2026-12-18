// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026, Amlal El Mahrouss (amlal@nekernel.org)
// Licensed under the Apache License, Version 2.0 (see LICENSE file)
// Official repository: https://github.com/ne-app-eu/krnl

#include <KernelKit/MSDOS.h>
#include <KernelKit/PE32Parser.h>
#include <NeKit/Utils.h>

/// @file PE32Parser.cpp
/// @brief Bounds-checked parsing of in-memory PE32+ images.
/// @note Every offset read from the image is treated as hostile: ranges are checked with
/// subtraction against the blob size so that crafted offsets cannot wrap around. Table entries
/// are copied out rather than dereferenced, since RVAs carry no alignment guarantee.

namespace Ne::Kernel {

namespace Detail {
  static Bool ldr_pe_in_bounds(UInt64 offset, UInt64 len, SizeT size) {
    return offset <= size && len <= size - offset;
  }

  static Bool ldr_pe_is_aligned(UIntPtr value, SizeT alignment) {
    return (value % alignment) == 0;
  }

  template <typename T> static T ldr_pe_read(const UInt8* blob, UInt64 offset) {
    T value{};
    rt_copy_memory(const_cast<UInt8*>(blob + offset), &value, sizeof(T));
    return value;
  }

  static Bool ldr_pe_machine_matches(UInt16 machine) {
#if defined(__NE_AMD64__)
    return machine == kPeMachineAMD64;
#elif defined(__ANT_ARM64__)
    return machine == kPeMachineARM64;
#else
    NE_UNUSED(machine);
    return YES;
#endif // __NE_AMD64__ || __ANT_ARM64__
  }

  static ErrorT ldr_pe_check_sections(const LDR_SECTION_HEADER* sects, UInt16 count, SizeT size) {
    for (UInt16 index = 0; index < count; ++index) {
      const LDR_SECTION_HEADER& sect = sects[index];

      if (sect.SizeOfRawData == 0) continue;

      if (!ldr_pe_in_bounds(sect.PointerToRawData, sect.SizeOfRawData, size))
        return kErrorInvalidData;
    }

    return kErrorSuccess;
  }

  /// @brief Translates [rva, rva + len) to a file offset inside one section's raw data.
  /// @param remaining receives the raw bytes left in that section from the returned offset.
  static Bool ldr_pe_rva_to_offset(const PE_IMAGE& image, UInt32 rva, UInt64 len, UInt64& offset,
                                   UInt64& remaining) {
    for (UInt16 index = 0; index < image.fHeader->NumberOfSections; ++index) {
      const LDR_SECTION_HEADER& sect = image.fSections[index];

      if (rva < sect.VirtualAddress || rva - sect.VirtualAddress >= sect.SizeOfRawData) continue;

      const UInt64 delta = rva - sect.VirtualAddress;
      remaining          = sect.SizeOfRawData - delta;

      if (len > remaining) return NO;

      offset = sect.PointerToRawData + delta;
      return YES;
    }

    return NO;
  }

  /// @brief Whether the section header is one of the image's own.
  static Bool ldr_pe_owns_section(const PE_IMAGE& image, const LDR_SECTION_HEADER* section) {
    if (section < image.fSections) return NO;
    return static_cast<SizeT>(section - image.fSections) < image.fHeader->NumberOfSections;
  }
} // namespace Detail

ErrorT ldr_pe_validate(const VoidPtr blob, SizeT size, PE_IMAGE& image) {
  if (!blob || size < kPeLfanewOffset + sizeof(UInt32)) return kErrorInvalidData;

  const UInt8* bytes = static_cast<const UInt8*>(blob);

  if (!Detail::ldr_pe_is_aligned(reinterpret_cast<UIntPtr>(bytes), alignof(LDR_OPTIONAL_HEADER)))
    return kErrorInvalidData;

  if (bytes[0] != kMagMz0 || bytes[1] != kMagMz1) return kErrorInvalidData;

  const UInt32 lfanew  = Detail::ldr_pe_read<UInt32>(bytes, kPeLfanewOffset);
  const UInt64 opt_off = static_cast<UInt64>(lfanew) + sizeof(LDR_EXEC_HEADER);

  if (!Detail::ldr_pe_in_bounds(lfanew, sizeof(LDR_EXEC_HEADER) + kPeOptionalHeader64Size, size) ||
      !Detail::ldr_pe_is_aligned(opt_off, alignof(LDR_OPTIONAL_HEADER)))
    return kErrorInvalidData;

  const LDR_EXEC_HEADER* hdr = reinterpret_cast<const LDR_EXEC_HEADER*>(bytes + lfanew);

  if (hdr->Signature != kPeSignature || !Detail::ldr_pe_machine_matches(hdr->Machine) ||
      hdr->NumberOfSections == 0 || hdr->SizeOfOptionalHeader < kPeOptionalHeader64Size)
    return kErrorInvalidData;

  if (!Detail::ldr_pe_in_bounds(opt_off, hdr->SizeOfOptionalHeader, size)) return kErrorInvalidData;

  const LDR_OPTIONAL_HEADER* opt = reinterpret_cast<const LDR_OPTIONAL_HEADER*>(bytes + opt_off);

  if (opt->Magic != kPeMagic64) return kErrorInvalidData;

#if !defined(__ant_allow_non_nekernel_pe)
#if !defined(__nekernel_allow_non_nekernel_pe)
  if (opt->Subsystem != kNeKernelPESubsystem) return kErrorInvalidData;
#endif
#endif

  const UInt64 dirs_size =
      static_cast<UInt64>(opt->NumberOfRvaAndSizes) * sizeof(LDR_DATA_DIRECTORY);

  if (dirs_size > hdr->SizeOfOptionalHeader - kPeOptionalHeader64Size) return kErrorInvalidData;

  const UInt64 sects_off = opt_off + hdr->SizeOfOptionalHeader;

  if (!Detail::ldr_pe_is_aligned(sects_off, alignof(LDR_SECTION_HEADER)) ||
      !Detail::ldr_pe_in_bounds(sects_off, hdr->NumberOfSections * sizeof(LDR_SECTION_HEADER),
                                size))
    return kErrorInvalidData;

  const LDR_SECTION_HEADER* sects = reinterpret_cast<const LDR_SECTION_HEADER*>(bytes + sects_off);

  if (ErrorT err = Detail::ldr_pe_check_sections(sects, hdr->NumberOfSections, size);
      err != kErrorSuccess)
    return err;

  PE_IMAGE view;
  view.fBlob      = bytes;
  view.fSize      = size;
  view.fHeader    = hdr;
  view.fOptHeader = opt;
  view.fSections  = sects;
  view.fDataDirs =
      reinterpret_cast<const LDR_DATA_DIRECTORY*>(bytes + opt_off + kPeOptionalHeader64Size);
  view.fNumDataDirs = opt->NumberOfRvaAndSizes;

  image = view;

  return kErrorSuccess;
}

ErrorOr<VoidPtr> ldr_pe_find_section(const PE_IMAGE& image, const Char* name) {
  constexpr SizeT kNameLen = sizeof(LDR_SECTION_HEADER::Name);

  if (!image.fBlob || !name) return ErrorOr<VoidPtr>{kErrorInvalidData};

  const SizeT name_len = rt_string_len(name, kNameLen + 1);

  if (name_len == 0 || name_len > kNameLen) return ErrorOr<VoidPtr>{kErrorInvalidData};

  for (UInt16 index = 0; index < image.fHeader->NumberOfSections; ++index) {
    const LDR_SECTION_HEADER& sect = image.fSections[index];

    /// @note Name is NUL-padded, not NUL-terminated, when the name fills all eight bytes.
    const Bool name_ends = name_len == kNameLen || sect.Name[name_len] == 0;

    if (name_ends && rt_string_cmp(sect.Name, name, name_len) == 0)
      return ErrorOr<VoidPtr>{static_cast<VoidPtr>(const_cast<LDR_SECTION_HEADER*>(&sect))};
  }

  return ErrorOr<VoidPtr>{kErrorInvalidData};
}

ErrorOr<VoidPtr> ldr_pe_find_export(const PE_IMAGE& image, const Char* name,
                                    const LDR_SECTION_HEADER* section, SizeT* remaining_out) {
  if (!image.fBlob || !name || *name == 0 || !Detail::ldr_pe_owns_section(image, section))
    return ErrorOr<VoidPtr>{kErrorInvalidData};

  if (image.fNumDataDirs <= kExecExport) return ErrorOr<VoidPtr>{kErrorInvalidData};

  const LDR_DATA_DIRECTORY dir = image.fDataDirs[kExecExport];

  if (dir.VirtualAddress == 0 || dir.Size == 0) return ErrorOr<VoidPtr>{kErrorInvalidData};

  UInt64 dir_off = 0, names_off = 0, ords_off = 0, funcs_off = 0, remaining = 0;

  if (!Detail::ldr_pe_rva_to_offset(image, dir.VirtualAddress, sizeof(LDR_EXPORT_DIRECTORY),
                                    dir_off, remaining))
    return ErrorOr<VoidPtr>{kErrorInvalidData};

  const auto exports = Detail::ldr_pe_read<LDR_EXPORT_DIRECTORY>(image.fBlob, dir_off);

  const UInt64 names_len = static_cast<UInt64>(exports.NumberOfNames) * sizeof(UInt32);
  const UInt64 ords_len  = static_cast<UInt64>(exports.NumberOfNames) * sizeof(UInt16);
  const UInt64 funcs_len = static_cast<UInt64>(exports.NumberOfFunctions) * sizeof(UInt32);

  if (!Detail::ldr_pe_rva_to_offset(image, exports.AddressOfNames, names_len, names_off,
                                    remaining) ||
      !Detail::ldr_pe_rva_to_offset(image, exports.AddressOfNameOrdinal, ords_len, ords_off,
                                    remaining) ||
      !Detail::ldr_pe_rva_to_offset(image, exports.AddressOfFunctions, funcs_len, funcs_off,
                                    remaining))
    return ErrorOr<VoidPtr>{kErrorInvalidData};

  for (UInt32 index = 0; index < exports.NumberOfNames; ++index) {
    const UInt32 name_rva = Detail::ldr_pe_read<UInt32>(image.fBlob, names_off + index * 4ULL);
    UInt64       str_off  = 0;

    if (!Detail::ldr_pe_rva_to_offset(image, name_rva, 1, str_off, remaining))
      return ErrorOr<VoidPtr>{kErrorInvalidData};

    const Char* exported = reinterpret_cast<const Char*>(image.fBlob + str_off);
    const SizeT len      = rt_string_len(exported, remaining);

    if (len == remaining) return ErrorOr<VoidPtr>{kErrorInvalidData};

    if (rt_string_len(name, len + 1) != len || rt_string_cmp(exported, name, len) != 0) continue;

    const UInt16 ordinal = Detail::ldr_pe_read<UInt16>(image.fBlob, ords_off + index * 2ULL);

    if (ordinal >= exports.NumberOfFunctions) return ErrorOr<VoidPtr>{kErrorInvalidData};

    const UInt32 func_rva = Detail::ldr_pe_read<UInt32>(image.fBlob, funcs_off + ordinal * 4ULL);

    if (func_rva < section->VirtualAddress ||
        func_rva - section->VirtualAddress >= section->SizeOfRawData)
      return ErrorOr<VoidPtr>{kErrorInvalidData};

    const UInt32 delta = func_rva - section->VirtualAddress;

    if (remaining_out) *remaining_out = section->SizeOfRawData - delta;

    return ErrorOr<VoidPtr>{
        static_cast<VoidPtr>(const_cast<UInt8*>(image.fBlob + section->PointerToRawData + delta))};
  }

  return ErrorOr<VoidPtr>{kErrorInvalidData};
}

} // namespace Ne::Kernel
