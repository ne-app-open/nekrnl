// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026, Amlal El Mahrouss (amlal@nekernel.org)
// Licensed under the Apache License, Version 2.0 (see LICENSE file)
// Official repository: https://github.com/ne-app-eu/krnl

#ifndef KERNELKIT_PE32PARSER_H
#define KERNELKIT_PE32PARSER_H

#include <KernelKit/PE.h>
#include <NeKit/Config.h>
#include <NeKit/ErrorOr.h>

/// @file PE32Parser.h
/// @brief Bounds-checked parsing of in-memory PE32+ images.
/// @note Kept free of FileMgr/scheduler dependencies so it can be unit-tested on the host.
/// @note The image is the raw file, not a mapped image, so every RVA is translated to a file
/// offset through the section table before use.

/// @brief Offset of e_lfanew inside the MS-DOS stub, as fixed by the PE specification.
#define kPeLfanewOffset (0x3CU)

namespace Ne::Kernel {

/// @brief View over a PE32+ image that passed ldr_pe_validate.
/// @note Every pointer refers into fBlob; the view does not own the blob.
struct PE_IMAGE final {
  const UInt8*               fBlob{nullptr};
  SizeT                      fSize{0};
  const LDR_EXEC_HEADER*     fHeader{nullptr};
  const LDR_OPTIONAL_HEADER* fOptHeader{nullptr};
  const LDR_SECTION_HEADER*  fSections{nullptr};
  const LDR_DATA_DIRECTORY*  fDataDirs{nullptr};
  UInt32                     fNumDataDirs{0};
};

/// @brief Validates the headers, section table and section raw data of a PE32+ image.
/// @param image receives the parsed view on success; untouched on failure.
/// @return kErrorSuccess or kErrorInvalidData.
ErrorT ldr_pe_validate(const VoidPtr blob, SizeT size, PE_IMAGE& image);

/// @brief Finds a section header by name.
ErrorOr<VoidPtr> ldr_pe_find_section(const PE_IMAGE& image, const Char* name);

/// @brief Finds an exported symbol's bytes inside the blob.
/// @param section the section the export must live in.
/// @param remaining when non-null, receives the section bytes from the export to the section's
/// end, so callers can bound reads of the data behind it.
ErrorOr<VoidPtr> ldr_pe_find_export(const PE_IMAGE& image, const Char* name,
                                    const LDR_SECTION_HEADER* section, SizeT* remaining = nullptr);

} // namespace Ne::Kernel

#endif // ifndef KERNELKIT_PE32PARSER_H
