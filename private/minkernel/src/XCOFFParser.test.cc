// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026, Amlal El Mahrouss (amlal@nekernel.org)
// Licensed under the Apache License, Version 2.0 (see LICENSE file)
// Official repository: https://github.com/ne-app-eu/krnl

/// @file XCOFFParser.test.cc
/// @brief Host unit tests for the XCOFF64 parser.
/// @note Built and run by host-tests.make: `make -f host-tests.make xcoff`.

#include <KernelKit/XCOFFParser.h>

#include <cstdio>
#include <cstring>

using namespace Ne::Kernel;

namespace Details {

constexpr SizeT   kRawSize      = 16;
constexpr SizeT   kBlobCapacity = 512;
constexpr UInt16  kSecText      = 1;
constexpr UInt16  kSecData      = 2;
constexpr UInt16  kSecBss       = 3;
constexpr UInt16  kSectionCount = 3;
constexpr UIntPtr kTextVirtAddr = 0x10000;
constexpr UIntPtr kDataVirtAddr = 0x20000;
constexpr UIntPtr kBssVirtAddr  = 0x30000;
constexpr UIntPtr kEntryOffset  = 4;
constexpr UIntPtr kSymOffset    = 8;
constexpr UInt64  kMaxStack     = 0x4000;

/// @brief A well-formed image laid out as:
/// [file hdr][aux hdr][3 section hdrs][text raw][data raw][2 symbols][string table].
struct TestImage {
  alignas(16) UInt8 fBytes[kBlobCapacity]{};
  SizeT fSize{0};

  XCOFF_FILE_HEADER*    Header() { return reinterpret_cast<XCOFF_FILE_HEADER*>(fBytes); }
  XCOFF_AUX_HEADER*     Aux() { return reinterpret_cast<XCOFF_AUX_HEADER*>(fBytes + kAuxOff); }
  XCOFF_SECTION_HEADER* Section(UInt16 num) {
    return reinterpret_cast<XCOFF_SECTION_HEADER*>(fBytes + kSecOff) + (num - 1);
  }
  XCOFF_SYMBOL* Symbol(UInt32 idx) {
    return reinterpret_cast<XCOFF_SYMBOL*>(fBytes + kSymTabOff) + idx;
  }
  UInt32* StringTableSize() { return reinterpret_cast<UInt32*>(fBytes + kStrOff); }

  static constexpr SizeT kAuxOff    = sizeof(XCOFF_FILE_HEADER);
  static constexpr SizeT kSecOff    = kAuxOff + sizeof(XCOFF_AUX_HEADER);
  static constexpr SizeT kTextOff   = kSecOff + kSectionCount * sizeof(XCOFF_SECTION_HEADER);
  static constexpr SizeT kDataOff   = kTextOff + kRawSize;
  static constexpr SizeT kSymTabOff = kDataOff + kRawSize;
  static constexpr SizeT kStrOff    = kSymTabOff + 2 * sizeof(XCOFF_SYMBOL);
};

const Char kStrings[] = "main\0__XCOFFProgramName\0";

static void build_valid(TestImage& img) {
  std::memset(img.fBytes, 0, sizeof(img.fBytes));

  auto* hdr     = img.Header();
  hdr->fMagic   = kXCOFF64Magic;
  hdr->fTarget  = kXCOFFTargetPOWER64;
  hdr->fNumSecs = kSectionCount;
  hdr->fSymPtr  = TestImage::kSymTabOff;
  hdr->fNumSyms = 2;
  hdr->fOptHdr  = sizeof(XCOFF_AUX_HEADER);

  auto* aux         = img.Aux();
  aux->fMagic       = kXCOFFAuxMagic;
  aux->fVersion     = kXCOFFAuxVersion;
  aux->fSecNumEntry = kSecText;
  aux->fSecNumText  = kSecText;
  aux->fSecNumData  = kSecData;
  aux->fSecNumBss   = kSecBss;
  aux->fEntry       = kTextVirtAddr + kEntryOffset;
  aux->fMaxStack    = kMaxStack;

  auto* text = img.Section(kSecText);
  std::memcpy(text->fName, ".text", 5);
  text->fVirtAddr = kTextVirtAddr;
  text->fSize     = kRawSize;
  text->fRawPtr   = TestImage::kTextOff;
  text->fFlags    = kXCOFFSectionText;

  auto* data = img.Section(kSecData);
  std::memcpy(data->fName, ".data", 5);
  data->fVirtAddr = kDataVirtAddr;
  data->fSize     = kRawSize;
  data->fRawPtr   = TestImage::kDataOff;
  data->fFlags    = kXCOFFSectionData;

  auto* bss = img.Section(kSecBss);
  std::memcpy(bss->fName, ".bss", 4);
  bss->fVirtAddr = kBssVirtAddr;
  bss->fSize     = kRawSize;
  bss->fFlags    = kXCOFFSectionBss;

  auto* sym_main          = img.Symbol(0);
  sym_main->fValue        = kTextVirtAddr + kEntryOffset;
  sym_main->fNameOffset   = sizeof(UInt32);
  sym_main->fSecNum       = kSecText;
  sym_main->fStorageClass = kXCOFFStorageExtern;

  auto* sym_name          = img.Symbol(1);
  sym_name->fValue        = kDataVirtAddr + kSymOffset;
  sym_name->fNameOffset   = sizeof(UInt32) + 5;
  sym_name->fSecNum       = kSecData;
  sym_name->fStorageClass = kXCOFFStorageExtern;

  *img.StringTableSize() = sizeof(UInt32) + sizeof(kStrings);
  std::memcpy(img.fBytes + TestImage::kStrOff + sizeof(UInt32), kStrings, sizeof(kStrings));

  img.fSize = TestImage::kStrOff + sizeof(UInt32) + sizeof(kStrings);
}

static ErrorT validate(TestImage& img, XCOFF_IMAGE& out) {
  return ldr_xcoff_validate(img.fBytes, img.fSize, out);
}

Int32 sFailuresCases = 0;
Int32 sTestCases    = 0;

static void expect(bool cond, const char* test, const char* why) {
  ++sTestCases;
  if (cond) return;
  ++sFailuresCases;
  std::printf("FAIL: %s: %s\n", test, why);
}

static void expect_rejected(const char* test, ErrorT expected, void (*mutate)(TestImage&)) {
  TestImage img;
  build_valid(img);
  mutate(img);

  XCOFF_IMAGE out;
  ErrorT      err = validate(img, out);

  expect(err == expected, test, "validator returned the wrong error code for a malformed image");
  expect(out.fBlob == nullptr, test, "validator filled the view despite rejecting the image");
}

static void test_valid_image() {
  TestImage img;
  build_valid(img);

  XCOFF_IMAGE out;
  expect(validate(img, out) == kErrorSuccess, "valid_image", "well-formed image was rejected");
  expect(out.fBlob == img.fBytes, "valid_image", "view does not point at the blob");
  expect(out.fAux && out.fAux->fMaxStack == kMaxStack, "valid_image",
         "aux header not exposed through the view");
}

static void test_rejections() {
  XCOFF_IMAGE out;
  expect(ldr_xcoff_validate(nullptr, 64, out) == kErrorInvalidData, "null_blob",
         "null blob must be rejected");

  TestImage img;
  build_valid(img);
  expect(ldr_xcoff_validate(img.fBytes, sizeof(XCOFF_FILE_HEADER) - 1, out) == kErrorInvalidData,
         "truncated_header", "blob smaller than the file header must be rejected");
  expect(ldr_xcoff_validate(img.fBytes + 1, img.fSize - 1, out) == kErrorInvalidData,
         "misaligned_blob", "misaligned blob must be rejected");

  expect_rejected("bad_magic", kErrorInvalidData,
                  [](TestImage& i) { i.Header()->fMagic = 0x01DF; });
  expect_rejected("opt_hdr_size", kErrorInvalidData,
                  [](TestImage& i) { i.Header()->fOptHdr = sizeof(XCOFF_AUX_HEADER) - 1; });
  expect_rejected("aux_magic", kErrorInvalidData, [](TestImage& i) { i.Aux()->fMagic = 0; });
  expect_rejected("aux_version", kErrorInvalidData,
                  [](TestImage& i) { i.Aux()->fVersion = kXCOFFAuxVersion + 1; });
  expect_rejected("no_sections", kErrorInvalidData, [](TestImage& i) { i.Header()->fNumSecs = 0; });
  expect_rejected("section_table_past_end", kErrorInvalidData,
                  [](TestImage& i) { i.Header()->fNumSecs = 0xFFFF; });
  expect_rejected("raw_past_end", kErrorInvalidData,
                  [](TestImage& i) { i.Section(kSecData)->fSize = kBlobCapacity; });
  expect_rejected("raw_offset_wraps", kErrorInvalidData,
                  [](TestImage& i) { i.Section(kSecText)->fRawPtr = ~static_cast<UIntPtr>(0); });
  expect_rejected("bss_with_raw_data", kErrorInvalidData,
                  [](TestImage& i) { i.Section(kSecBss)->fRawPtr = TestImage::kTextOff; });
  expect_rejected("relocations_unsupported", kErrorExecutable,
                  [](TestImage& i) { i.Section(kSecText)->fNumRel = 1; });
  expect_rejected("entry_section_zero", kErrorExecutable,
                  [](TestImage& i) { i.Aux()->fSecNumEntry = 0; });
  expect_rejected("entry_section_out_of_range", kErrorInvalidData,
                  [](TestImage& i) { i.Aux()->fSecNumEntry = kSectionCount + 1; });
  expect_rejected("data_section_out_of_range", kErrorInvalidData,
                  [](TestImage& i) { i.Aux()->fSecNumData = kSectionCount + 1; });
  expect_rejected("entry_in_bss", kErrorExecutable, [](TestImage& i) {
    i.Aux()->fSecNumEntry = kSecBss;
    i.Aux()->fEntry       = kBssVirtAddr;
  });
  expect_rejected("entry_outside_section", kErrorExecutable,
                  [](TestImage& i) { i.Aux()->fEntry = kTextVirtAddr + kRawSize; });
  expect_rejected("symtab_past_end", kErrorInvalidData,
                  [](TestImage& i) { i.Header()->fNumSyms = 0xFFFFFFFF; });
  expect_rejected("symtab_misaligned", kErrorInvalidData,
                  [](TestImage& i) { i.Header()->fSymPtr = TestImage::kSymTabOff + 1; });
  expect_rejected("strtab_too_small", kErrorInvalidData,
                  [](TestImage& i) { *i.StringTableSize() = sizeof(UInt32) - 1; });
  expect_rejected("strtab_past_end", kErrorInvalidData,
                  [](TestImage& i) { *i.StringTableSize() = kBlobCapacity; });
  expect_rejected("strtab_unterminated", kErrorInvalidData, [](TestImage& i) {
    i.fBytes[TestImage::kStrOff + *i.StringTableSize() - 1] = 'x';
  });
  expect_rejected("symbol_name_out_of_range", kErrorInvalidData,
                  [](TestImage& i) { i.Symbol(1)->fNameOffset = *i.StringTableSize(); });
  expect_rejected("symbol_name_in_length_field", kErrorInvalidData,
                  [](TestImage& i) { i.Symbol(0)->fNameOffset = 0; });
  expect_rejected("symbol_section_out_of_range", kErrorInvalidData,
                  [](TestImage& i) { i.Symbol(0)->fSecNum = kSectionCount + 1; });
}

static void test_stripped_image() {
  TestImage img;
  build_valid(img);
  img.Header()->fSymPtr  = 0;
  img.Header()->fNumSyms = 0;
  img.fSize              = TestImage::kSymTabOff;

  XCOFF_IMAGE out;
  expect(validate(img, out) == kErrorSuccess, "stripped_image",
         "image without a symbol table must be accepted");
  expect(!ldr_xcoff_find_symbol(out, "main", kSecText), "stripped_image",
         "symbol lookup on a stripped image must fail");
}

static void test_find_section() {
  TestImage img;
  build_valid(img);
  XCOFF_IMAGE out;
  validate(img, out);

  auto data = ldr_xcoff_find_section(out, ".data");
  expect(data && data.Leak().Leak() == img.Section(kSecData), "find_section",
         ".data section header not returned");
  expect(!ldr_xcoff_find_section(out, ".rodata"), "find_section_missing",
         "missing section must not be found");
  expect(!ldr_xcoff_find_section(out, ".dat"), "find_section_prefix",
         "a name prefix must not match a longer section name");
  expect(!ldr_xcoff_find_section(out, nullptr), "find_section_null", "null section name must fail");
}

static void test_find_symbol() {
  TestImage img;
  build_valid(img);
  XCOFF_IMAGE out;
  validate(img, out);

  auto name = ldr_xcoff_find_symbol(out, "__XCOFFProgramName", kSecData);
  expect(name && name.Leak().Leak() == img.fBytes + TestImage::kDataOff + kSymOffset, "find_symbol",
         "symbol must resolve to its raw data inside the blob");

  expect(!ldr_xcoff_find_symbol(out, "__XCOFFProgramName", kSecText), "find_symbol_wrong_section",
         "symbol must not resolve in a section it does not live in");
  expect(!ldr_xcoff_find_symbol(out, "__missing", kSecData), "find_symbol_missing",
         "unknown symbol must not resolve");
  expect(!ldr_xcoff_find_symbol(out, nullptr, kSecData), "find_symbol_null",
         "null symbol name must fail");

  img.Symbol(1)->fStorageClass = kXCOFFStorageExtern + 1;
  expect(!ldr_xcoff_find_symbol(out, "__XCOFFProgramName", kSecData), "find_symbol_static",
         "non-extern symbols must stay hidden");

  build_valid(img);
  img.Symbol(1)->fValue = kDataVirtAddr + kRawSize;
  expect(!ldr_xcoff_find_symbol(out, "__XCOFFProgramName", kSecData), "find_symbol_outside_section",
         "symbol past its section's raw data must not resolve");

  build_valid(img);
  img.Symbol(1)->fSecNum = kSecBss;
  img.Symbol(1)->fValue  = kBssVirtAddr;
  expect(!ldr_xcoff_find_symbol(out, "__XCOFFProgramName", kSecBss), "find_symbol_bss",
         "BSS symbols have no file data and must not resolve");
}

static void test_find_string_symbol() {
  TestImage img;
  build_valid(img);
  XCOFF_IMAGE out;
  validate(img, out);

  const Char kName[] = "app";
  std::memcpy(img.fBytes + TestImage::kDataOff + kSymOffset, kName, sizeof(kName));

  auto name = ldr_xcoff_find_string_symbol(out, "__XCOFFProgramName", kSecData);
  expect(name && std::strcmp(static_cast<const char*>(name.Leak().Leak()), kName) == 0,
         "find_string_symbol", "NUL-terminated string symbol must resolve");

  std::memset(img.fBytes + TestImage::kDataOff + kSymOffset, 'x', kRawSize - kSymOffset);
  expect(!ldr_xcoff_find_string_symbol(out, "__XCOFFProgramName", kSecData),
         "find_string_symbol_unterminated",
         "string running to the end of its section must not resolve");
}

static void test_find_entry() {
  TestImage img;
  build_valid(img);
  XCOFF_IMAGE out;
  validate(img, out);

  auto entry = ldr_xcoff_find_entry(out);
  expect(entry && entry.Leak().Leak() == img.fBytes + TestImage::kTextOff + kEntryOffset,
         "find_entry", "entry must resolve inside .text at fEntry - fVirtAddr");

  expect(!ldr_xcoff_find_entry(XCOFF_IMAGE{}), "find_entry_unvalidated",
         "entry lookup on an empty view must fail");
}

} // namespace

int main() {
  Details::test_valid_image();
  Details::test_rejections();
  Details::test_stripped_image();
  Details::test_find_section();
  Details::test_find_symbol();
  Details::test_find_string_symbol();
  Details::test_find_entry();

std::printf("%d/%d checks passed\n", Details::sTestCases - Details::sFailuresCases, 
       Details::sTestCases);
  return Details::sFailuresCases == 0 ? 0 : 1;
}
