// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026, Amlal El Mahrouss (amlal@nekernel.org)
// Licensed under the Apache License, Version 2.0 (see LICENSE file)
// Official repository: https://github.com/ne-app-eu/krnl

#include <KernelKit/XCOFFParser.h>
#include <NeKit/Utils.h>

/// @file XCOFFParser.cpp
/// @brief Bounds-checked parsing of in-memory XCOFF64 images.
/// @note Every offset read from the image is treated as hostile: ranges are checked with
/// subtraction against the blob size so that crafted offsets cannot wrap around.

namespace Ne::Kernel {

namespace Detail {
  /// @brief Whether [offset, offset + len) lies inside a blob of the given size.
  static Bool ldr_xcoff_in_bounds(UIntPtr offset, UInt64 len, SizeT size) {
    return offset <= size && len <= size - offset;
  }

  static Bool ldr_xcoff_is_aligned(UIntPtr value, SizeT alignment) {
    return (value % alignment) == 0;
  }

  /// @brief Whether a 1-based section number names a section of the image.
  static Bool ldr_xcoff_is_section_num(UInt16 num, UInt16 count) {
    return num != kXCOFFSectionNumUndefined && num <= count;
  }

  static Bool ldr_xcoff_is_bss(const XCOFF_SECTION_HEADER& sect) {
    return (sect.fFlags & kXCOFFSectionBss) != 0;
  }

  static ErrorT ldr_xcoff_check_sections(const XCOFF_SECTION_HEADER* sects, UInt16 count,
                                         SizeT size) {
    for (UInt16 index = 0; index < count; ++index) {
      const XCOFF_SECTION_HEADER& sect = sects[index];

      if (ldr_xcoff_is_bss(sect)) {
        if (sect.fRawPtr != 0) return kErrorInvalidData;
      } else if (!ldr_xcoff_in_bounds(sect.fRawPtr, sect.fSize, size)) {
        return kErrorInvalidData;
      }

      if (sect.fNumRel != 0) return kErrorExecutable;
    }

    return kErrorSuccess;
  }

  static ErrorT ldr_xcoff_check_aux(const XCOFF_AUX_HEADER& aux, const XCOFF_SECTION_HEADER* sects,
                                    UInt16 count) {
    if (aux.fMagic != kXCOFFAuxMagic || aux.fVersion != kXCOFFAuxVersion) return kErrorInvalidData;

    /// @note text/data/bss may be absent (zero), but must name a real section when present.
    const UInt16 optional_secs[] = {aux.fSecNumText, aux.fSecNumData, aux.fSecNumBss};

    for (UInt16 num : optional_secs) {
      if (num != kXCOFFSectionNumUndefined && num > count) return kErrorInvalidData;
    }

    if (aux.fSecNumEntry == kXCOFFSectionNumUndefined) return kErrorExecutable;
    if (aux.fSecNumEntry > count) return kErrorInvalidData;

    const XCOFF_SECTION_HEADER& entry_sect = sects[aux.fSecNumEntry - 1];

    if (ldr_xcoff_is_bss(entry_sect)) return kErrorExecutable;

    if (aux.fEntry < entry_sect.fVirtAddr || aux.fEntry - entry_sect.fVirtAddr >= entry_sect.fSize)
      return kErrorExecutable;

    return kErrorSuccess;
  }

  /// @brief Validates the symbol and string tables, filling the view's symbol fields.
  /// @note A stripped image (no symbols) is valid and leaves the symbol fields empty.
  static ErrorT ldr_xcoff_check_symbols(const UInt8* blob, SizeT size, UInt16 sect_count,
                                        const XCOFF_FILE_HEADER& hdr, XCOFF_IMAGE& view) {
    if (hdr.fNumSyms == 0) return kErrorSuccess;

    if (!ldr_xcoff_is_aligned(hdr.fSymPtr, alignof(XCOFF_SYMBOL)) || hdr.fSymPtr > size)
      return kErrorInvalidData;

    if (hdr.fNumSyms > (size - hdr.fSymPtr) / sizeof(XCOFF_SYMBOL)) return kErrorInvalidData;

    const UIntPtr strtab_off = hdr.fSymPtr + hdr.fNumSyms * sizeof(XCOFF_SYMBOL);

    if (!ldr_xcoff_in_bounds(strtab_off, sizeof(UInt32), size)) return kErrorInvalidData;

    UInt32 strtab_size = 0;
    rt_copy_memory(const_cast<UInt8*>(blob + strtab_off), &strtab_size, sizeof(UInt32));

    /// @note The size includes the length field itself, and at least one name byte must follow.
    if (strtab_size <= sizeof(UInt32) || !ldr_xcoff_in_bounds(strtab_off, strtab_size, size))
      return kErrorInvalidData;

    const Char* strings = reinterpret_cast<const Char*>(blob + strtab_off);

    if (strings[strtab_size - 1] != 0) return kErrorInvalidData;

    const XCOFF_SYMBOL* syms = reinterpret_cast<const XCOFF_SYMBOL*>(blob + hdr.fSymPtr);

    for (UInt32 index = 0; index < hdr.fNumSyms; ++index) {
      const XCOFF_SYMBOL& sym = syms[index];

      if (sym.fNameOffset < sizeof(UInt32) || sym.fNameOffset >= strtab_size)
        return kErrorInvalidData;

      if (sym.fSecNum < 0 || sym.fSecNum > sect_count) return kErrorInvalidData;
    }

    view.fSymbols     = syms;
    view.fStrings     = strings;
    view.fStringsSize = strtab_size;

    return kErrorSuccess;
  }

  /// @brief Resolves a virtual address inside a section to its bytes in the blob.
  /// @param remaining receives the number of section bytes from the result to the section's end.
  static ErrorOr<VoidPtr> ldr_xcoff_resolve(const XCOFF_IMAGE& image, UInt16 section_num,
                                            UIntPtr vaddr, SizeT& remaining) {
    if (!ldr_xcoff_is_section_num(section_num, image.fHeader->fNumSecs))
      return ErrorOr<VoidPtr>{kErrorInvalidData};

    const XCOFF_SECTION_HEADER& sect = image.fSections[section_num - 1];

    if (ldr_xcoff_is_bss(sect)) return ErrorOr<VoidPtr>{kErrorInvalidData};

    if (vaddr < sect.fVirtAddr || vaddr - sect.fVirtAddr >= sect.fSize)
      return ErrorOr<VoidPtr>{kErrorInvalidData};

    const UIntPtr offset = vaddr - sect.fVirtAddr;
    remaining            = sect.fSize - offset;

    return ErrorOr<VoidPtr>{
        static_cast<VoidPtr>(const_cast<UInt8*>(image.fBlob + sect.fRawPtr) + offset)};
  }

  /// @brief Finds an extern symbol, reporting how many section bytes follow it.
  static ErrorOr<VoidPtr> ldr_xcoff_lookup(const XCOFF_IMAGE& image, const Char* name,
                                           UInt16 section_num, SizeT& remaining) {
    if (!image.fBlob || !image.fSymbols || !name || *name == 0)
      return ErrorOr<VoidPtr>{kErrorInvalidData};

    for (UInt32 index = 0; index < image.fHeader->fNumSyms; ++index) {
      const XCOFF_SYMBOL& sym = image.fSymbols[index];

      if (sym.fStorageClass != kXCOFFStorageExtern || sym.fSecNum != section_num) continue;

      const Char* sym_name = image.fStrings + sym.fNameOffset;
      const SizeT max_len  = image.fStringsSize - sym.fNameOffset;
      const SizeT sym_len  = rt_string_len(sym_name, max_len);

      if (rt_string_len(name, sym_len + 1) != sym_len) continue;
      if (rt_string_cmp(sym_name, name, sym_len) != 0) continue;

      return ldr_xcoff_resolve(image, section_num, sym.fValue, remaining);
    }

    return ErrorOr<VoidPtr>{kErrorInvalidData};
  }
} // namespace Detail

ErrorT ldr_xcoff_validate(const VoidPtr blob, SizeT size, XCOFF_IMAGE& image) {
  if (!blob || size < sizeof(XCOFF_FILE_HEADER)) return kErrorInvalidData;

  const UInt8* bytes = static_cast<const UInt8*>(blob);

  if (!Detail::ldr_xcoff_is_aligned(reinterpret_cast<UIntPtr>(bytes),
                                    alignof(XCOFF_SECTION_HEADER)))
    return kErrorInvalidData;

  const XCOFF_FILE_HEADER* hdr = reinterpret_cast<const XCOFF_FILE_HEADER*>(bytes);

  if (hdr->fMagic != kXCOFF64Magic || hdr->fOptHdr != sizeof(XCOFF_AUX_HEADER) ||
      hdr->fNumSecs == 0)
    return kErrorInvalidData;

  constexpr SizeT kSectionsOff = sizeof(XCOFF_FILE_HEADER) + sizeof(XCOFF_AUX_HEADER);

  if (!Detail::ldr_xcoff_in_bounds(kSectionsOff, hdr->fNumSecs * sizeof(XCOFF_SECTION_HEADER),
                                   size))
    return kErrorInvalidData;

  const XCOFF_AUX_HEADER* aux =
      reinterpret_cast<const XCOFF_AUX_HEADER*>(bytes + sizeof(XCOFF_FILE_HEADER));
  const XCOFF_SECTION_HEADER* sects =
      reinterpret_cast<const XCOFF_SECTION_HEADER*>(bytes + kSectionsOff);

  if (ErrorT err = Detail::ldr_xcoff_check_sections(sects, hdr->fNumSecs, size);
      err != kErrorSuccess)
    return err;

  if (ErrorT err = Detail::ldr_xcoff_check_aux(*aux, sects, hdr->fNumSecs); err != kErrorSuccess)
    return err;

  XCOFF_IMAGE view;

  if (ErrorT err = Detail::ldr_xcoff_check_symbols(bytes, size, hdr->fNumSecs, *hdr, view);
      err != kErrorSuccess)
    return err;

  view.fBlob     = bytes;
  view.fSize     = size;
  view.fHeader   = hdr;
  view.fAux      = aux;
  view.fSections = sects;

  image = view;

  return kErrorSuccess;
}

ErrorOr<VoidPtr> ldr_xcoff_find_section(const XCOFF_IMAGE& image, const Char* name) {
  if (!image.fBlob || !name) return ErrorOr<VoidPtr>{kErrorInvalidData};

  const SizeT name_len = rt_string_len(name, kXCOFFSectionNameLen + 1);

  if (name_len == 0 || name_len > kXCOFFSectionNameLen) return ErrorOr<VoidPtr>{kErrorInvalidData};

  for (UInt16 index = 0; index < image.fHeader->fNumSecs; ++index) {
    const XCOFF_SECTION_HEADER& sect = image.fSections[index];

    /// @note fName is NUL-padded, not NUL-terminated, when the name fills all eight bytes.
    const Bool name_ends = name_len == kXCOFFSectionNameLen || sect.fName[name_len] == 0;

    if (name_ends && rt_string_cmp(sect.fName, name, name_len) == 0)
      return ErrorOr<VoidPtr>{static_cast<VoidPtr>(const_cast<XCOFF_SECTION_HEADER*>(&sect))};
  }

  return ErrorOr<VoidPtr>{kErrorInvalidData};
}

ErrorOr<VoidPtr> ldr_xcoff_find_symbol(const XCOFF_IMAGE& image, const Char* name,
                                       UInt16 section_num) {
  SizeT remaining = 0;
  return Detail::ldr_xcoff_lookup(image, name, section_num, remaining);
}

ErrorOr<VoidPtr> ldr_xcoff_find_string_symbol(const XCOFF_IMAGE& image, const Char* name,
                                              UInt16 section_num) {
  SizeT remaining = 0;
  auto  sym       = Detail::ldr_xcoff_lookup(image, name, section_num, remaining);

  if (!sym) return sym;

  const Char* str = static_cast<const Char*>(sym.Leak().Leak());

  if (rt_string_len(str, remaining) == remaining) return ErrorOr<VoidPtr>{kErrorInvalidData};

  return sym;
}

ErrorOr<VoidPtr> ldr_xcoff_find_entry(const XCOFF_IMAGE& image) {
  if (!image.fBlob) return ErrorOr<VoidPtr>{kErrorInvalidData};

  SizeT remaining = 0;
  return Detail::ldr_xcoff_resolve(image, image.fAux->fSecNumEntry, image.fAux->fEntry, remaining);
}

} // namespace Ne::Kernel
