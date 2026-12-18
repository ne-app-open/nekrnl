// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026, Amlal El Mahrouss (amlal@nekernel.org)
// Licensed under the Apache License, Version 2.0 (see LICENSE file)
// Official repository: https://github.com/ne-app-eu/krnl

#ifndef KERNELKIT_XCOFFPARSER_H
#define KERNELKIT_XCOFFPARSER_H

#include <KernelKit/XCOFF.h>
#include <NeKit/Config.h>
#include <NeKit/ErrorOr.h>

/// @file XCOFFParser.h
/// @brief Bounds-checked parsing of in-memory XCOFF64 images.
/// @note Kept free of FileMgr/scheduler dependencies so it can be unit-tested on the host.

namespace Ne::Kernel {

/// @brief View over an XCOFF64 image that passed ldr_xcoff_validate.
/// @note Every pointer refers into fBlob; the view does not own the blob.
struct XCOFF_IMAGE final {
  const UInt8*                fBlob{nullptr};
  SizeT                       fSize{0};
  const XCOFF_FILE_HEADER*    fHeader{nullptr};
  const XCOFF_AUX_HEADER*     fAux{nullptr};
  const XCOFF_SECTION_HEADER* fSections{nullptr};
  const XCOFF_SYMBOL*         fSymbols{nullptr};
  const Char*                 fStrings{nullptr};
  UInt32                      fStringsSize{0};
};

/// @brief Validates every header, table and offset of an XCOFF64 image.
/// @param blob the image bytes.
/// @param size the image size in bytes.
/// @param image receives the parsed view on success; untouched on failure.
/// @return kErrorSuccess, or kErrorInvalidData/kErrorExecutable describing the failure.
ErrorT ldr_xcoff_validate(const VoidPtr blob, SizeT size, XCOFF_IMAGE& image);

/// @brief Finds a section header by name.
ErrorOr<VoidPtr> ldr_xcoff_find_section(const XCOFF_IMAGE& image, const Char* name);

/// @brief Finds an extern symbol's data inside the blob.
/// @param section_num the 1-based section the symbol must live in.
ErrorOr<VoidPtr> ldr_xcoff_find_symbol(const XCOFF_IMAGE& image, const Char* name,
                                       UInt16 section_num);

/// @brief Finds an extern symbol holding a string NUL-terminated within its section.
ErrorOr<VoidPtr> ldr_xcoff_find_string_symbol(const XCOFF_IMAGE& image, const Char* name,
                                              UInt16 section_num);

/// @brief Finds the entrypoint inside the blob, as described by the auxiliary header.
ErrorOr<VoidPtr> ldr_xcoff_find_entry(const XCOFF_IMAGE& image);

} // namespace Ne::Kernel

#endif // ifndef KERNELKIT_XCOFFPARSER_H
