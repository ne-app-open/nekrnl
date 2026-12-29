// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026, Amlal El Mahrouss (amlal@nekernel.org)
// Licensed under the Apache License, Version 2.0 (see LICENSE file)
// Official repository: https://github.com/ne-app-eu/krnl

/// @file PE32Parser.test.cc
/// @brief Host unit tests for the PE32+ parser.
/// @note Built and run by host-tests.make: `make -f host-tests.make pe32`.

#include <KernelKit/MSDOS.h>
#include <KernelKit/PE32Parser.h>

#include <cstdio>
#include <cstring>

using namespace Ne::Kernel;

/// @brief EFI application subsystem, per the PE specification: a valid PE the kernel refuses.
#define kTestEfiSubsystem (0xA)

namespace Details {

constexpr SizeT  kBlobCapacity = 1024;
constexpr UInt32 kLfanew       = 0x80;
constexpr UInt32 kExecOff      = kLfanew;
constexpr UInt32 kOptOff       = kExecOff + sizeof(LDR_EXEC_HEADER);
constexpr UInt32 kNumDataDirs  = 2;
constexpr UInt16 kOptSize = kPeOptionalHeader64Size + kNumDataDirs * sizeof(LDR_DATA_DIRECTORY);
constexpr UInt32 kSecOff  = kOptOff + kOptSize;
constexpr UInt16 kNumSecs = 2;

constexpr UInt32 kTextRva  = 0x1000;
constexpr UInt32 kTextRaw  = 0x200;
constexpr UInt32 kTextSize = 0x20;
constexpr UInt32 kRdRva    = 0x2000;
constexpr UInt32 kRdRaw    = kTextRaw + kTextSize;
constexpr UInt32 kRdSize   = 0x100;

constexpr UInt32 kFuncsRva    = kRdRva + 0x40;
constexpr UInt32 kNamesRva    = kRdRva + 0x50;
constexpr UInt32 kOrdinalsRva = kRdRva + 0x60;
constexpr UInt32 kStringsRva  = kRdRva + 0x70;
constexpr UInt32 kStartRva    = kTextRva + 4;
constexpr UInt32 kStackRva    = kRdRva + 0xF0;

const Char kStartName[] = "__ImageStart";
const Char kStackName[] = "__ANTSizeOfReserveStack";

struct TestImage {
  alignas(16) UInt8 fBytes[kBlobCapacity]{};
  SizeT fSize{0};

  template <typename T> T* At(UInt32 off) { return reinterpret_cast<T*>(fBytes + off); }
  LDR_EXEC_HEADER*         Exec() { return At<LDR_EXEC_HEADER>(kExecOff); }
  LDR_OPTIONAL_HEADER*     Opt() { return At<LDR_OPTIONAL_HEADER>(kOptOff); }
  LDR_DATA_DIRECTORY*      Dir(UInt32 idx) {
    return At<LDR_DATA_DIRECTORY>(kOptOff + kPeOptionalHeader64Size) + idx;
  }
  LDR_SECTION_HEADER*   Section(UInt32 idx) { return At<LDR_SECTION_HEADER>(kSecOff) + idx; }
  LDR_EXPORT_DIRECTORY* Exports() { return At<LDR_EXPORT_DIRECTORY>(kRdRaw); }
  /// @brief File offset of an RVA inside .rdata.
  static UInt32 Rd(UInt32 rva) { return kRdRaw + (rva - kRdRva); }
};

static void build_valid(TestImage& img) {
  std::memset(img.fBytes, 0, sizeof(img.fBytes));

  img.fBytes[0] = kMagMz0;
  img.fBytes[1] = kMagMz1;
  std::memcpy(img.fBytes + kPeLfanewOffset, &kLfanew, sizeof(kLfanew));

  auto* exec                 = img.Exec();
  exec->Signature            = kPeSignature;
  exec->Machine              = kPeMachineAMD64;
  exec->NumberOfSections     = kNumSecs;
  exec->SizeOfOptionalHeader = kOptSize;

  auto* opt                = img.Opt();
  opt->Magic               = kPeMagic64;
  opt->Subsystem           = kNeKernelPESubsystem;
  opt->NumberOfRvaAndSizes = kNumDataDirs;

  img.Dir(kExecExport)->VirtualAddress = kRdRva;
  img.Dir(kExecExport)->Size           = sizeof(LDR_EXPORT_DIRECTORY);

  auto* text = img.Section(0);
  std::memcpy(text->Name, ".text", 5);
  text->VirtualAddress   = kTextRva;
  text->VirtualSize      = kTextSize;
  text->SizeOfRawData    = kTextSize;
  text->PointerToRawData = kTextRaw;

  auto* rdata = img.Section(1);
  std::memcpy(rdata->Name, ".rdata", 6);
  rdata->VirtualAddress   = kRdRva;
  rdata->VirtualSize      = kRdSize;
  rdata->SizeOfRawData    = kRdSize;
  rdata->PointerToRawData = kRdRaw;

  auto* exports                 = img.Exports();
  exports->NumberOfFunctions    = 2;
  exports->NumberOfNames        = 2;
  exports->AddressOfFunctions   = kFuncsRva;
  exports->AddressOfNames       = kNamesRva;
  exports->AddressOfNameOrdinal = kOrdinalsRva;

  const UInt32 funcs[]    = {kStartRva, kStackRva};
  const UInt32 names[]    = {kStringsRva, kStringsRva + sizeof(kStartName)};
  const UInt16 ordinals[] = {0, 1};

  std::memcpy(img.At<UInt8>(TestImage::Rd(kFuncsRva)), funcs, sizeof(funcs));
  std::memcpy(img.At<UInt8>(TestImage::Rd(kNamesRva)), names, sizeof(names));
  std::memcpy(img.At<UInt8>(TestImage::Rd(kOrdinalsRva)), ordinals, sizeof(ordinals));
  std::memcpy(img.At<UInt8>(TestImage::Rd(names[0])), kStartName, sizeof(kStartName));
  std::memcpy(img.At<UInt8>(TestImage::Rd(names[1])), kStackName, sizeof(kStackName));

  img.fSize = kRdRaw + kRdSize;
}

static Int32 sFailuresCases = 0;
static Int32 sTestsCases    = 0;

static void expect(bool cond, const char* test, const char* why) {
  ++sTestsCases;
  if (cond) return;
  ++sFailuresCases;
  std::printf("FAIL: %s: %s\n", test, why);
}

static void expect_rejected(const char* test, void (*mutate)(TestImage&)) {
  TestImage img;
  build_valid(img);
  mutate(img);

  PE_IMAGE out;
  expect(ldr_pe_validate(img.fBytes, img.fSize, out) == kErrorInvalidData, test,
         "malformed image was not rejected with kErrorInvalidData");
  expect(out.fBlob == nullptr, test, "validator filled the view despite rejecting the image");
}

/// @brief Validates a mutated image, then expects an export lookup to fail.
static void expect_export_missing(const char* test, const Char* name, UInt32 section_idx,
                           void (*mutate)(TestImage&)) {
  TestImage img;
  build_valid(img);
  mutate(img);

  PE_IMAGE out;
  expect(ldr_pe_validate(img.fBytes, img.fSize, out) == kErrorSuccess, test,
         "mutation should leave the headers valid");
  expect(!ldr_pe_find_export(out, name, img.Section(section_idx)), test,
         "export lookup must fail on a malformed export table");
}

static void test_validate() {
  TestImage img;
  build_valid(img);

  PE_IMAGE out;
  expect(ldr_pe_validate(img.fBytes, img.fSize, out) == kErrorSuccess, "valid_image",
         "well-formed PE32+ image was rejected");
  expect(out.fNumDataDirs == kNumDataDirs, "valid_image", "data directory count not exposed");

  expect(ldr_pe_validate(nullptr, img.fSize, out) == kErrorInvalidData, "null_blob",
         "null blob must be rejected");
  expect(ldr_pe_validate(img.fBytes, kPeLfanewOffset, out) == kErrorInvalidData,
         "truncated_dos_stub", "blob ending before e_lfanew must be rejected");

  expect_rejected("bad_mz", [](TestImage& i) { i.fBytes[0] = 'X'; });
  expect_rejected("lfanew_past_end", [](TestImage& i) {
    const UInt32 lfanew = kBlobCapacity;
    std::memcpy(i.fBytes + kPeLfanewOffset, &lfanew, sizeof(lfanew));
  });
  expect_rejected("lfanew_misaligned", [](TestImage& i) {
    const UInt32 lfanew = kLfanew + 1;
    std::memcpy(i.fBytes + kPeLfanewOffset, &lfanew, sizeof(lfanew));
  });
  expect_rejected("bad_signature", [](TestImage& i) { i.Exec()->Signature = 0; });
  expect_rejected("wrong_machine", [](TestImage& i) { i.Exec()->Machine = kPeMachineARM64; });
  expect_rejected("pe32_not_plus", [](TestImage& i) { i.Opt()->Magic = 0x010b; });
  expect_rejected("wrong_subsystem", [](TestImage& i) { i.Opt()->Subsystem = kTestEfiSubsystem; });
  expect_rejected("no_sections", [](TestImage& i) { i.Exec()->NumberOfSections = 0; });
  expect_rejected("opt_header_too_small", [](TestImage& i) {
    i.Exec()->SizeOfOptionalHeader = kPeOptionalHeader64Size - 1;
  });
  expect_rejected("data_dirs_exceed_opt_header",
                  [](TestImage& i) { i.Opt()->NumberOfRvaAndSizes = kNumDataDirs + 1; });
  expect_rejected("section_table_past_end",
                  [](TestImage& i) { i.Exec()->NumberOfSections = 0xFFFF; });
  expect_rejected("section_raw_past_end",
                  [](TestImage& i) { i.Section(1)->SizeOfRawData = kBlobCapacity; });
  expect_rejected("section_raw_offset_wraps",
                  [](TestImage& i) { i.Section(0)->PointerToRawData = 0xFFFFFFF0; });
}

static void test_find_section() {
  TestImage img;
  build_valid(img);
  PE_IMAGE out;
  ldr_pe_validate(img.fBytes, img.fSize, out);

  auto rdata = ldr_pe_find_section(out, ".rdata");
  expect(rdata && rdata.Leak().Leak() == img.Section(1), "find_section",
         ".rdata section header not returned");
  expect(!ldr_pe_find_section(out, ".data"), "find_section_missing",
         "missing section must not be found");
  expect(!ldr_pe_find_section(out, ".tex"), "find_section_prefix",
         "a name prefix must not match a longer section name");
  expect(!ldr_pe_find_section(out, nullptr), "find_section_null", "null name must fail");
}

static void test_find_export() {
  TestImage img;
  build_valid(img);
  PE_IMAGE out;
  ldr_pe_validate(img.fBytes, img.fSize, out);

  auto start = ldr_pe_find_export(out, kStartName, img.Section(0));
  expect(start && start.Leak().Leak() == img.fBytes + kTextRaw + (kStartRva - kTextRva),
         "find_export_text", "export must resolve to its file offset, not its RVA");

  auto stack = ldr_pe_find_export(out, kStackName, img.Section(1));
  expect(stack && stack.Leak().Leak() == img.fBytes + TestImage::Rd(kStackRva), "find_export_data",
         "data export must resolve inside .rdata");

  SizeT remaining = 0;
  expect(ldr_pe_find_export(out, kStackName, img.Section(1), &remaining) &&
             remaining == kRdSize - (kStackRva - kRdRva),
         "find_export_remaining", "remaining must count section bytes after the export");

  expect(!ldr_pe_find_export(out, kStartName, img.Section(1)), "find_export_wrong_section",
         "export must not resolve in a section it does not live in");
  expect(!ldr_pe_find_export(out, "__Missing", img.Section(0)), "find_export_missing",
         "unknown export must not resolve");
  expect(!ldr_pe_find_export(out, nullptr, img.Section(0)), "find_export_null",
         "null name must fail");
  expect(!ldr_pe_find_export(out, kStartName, nullptr), "find_export_null_section",
         "null section must fail");

  expect_export_missing("no_export_dir", kStartName, 0, [](TestImage& i) {
    i.Dir(kExecExport)->VirtualAddress = 0;
    i.Dir(kExecExport)->Size           = 0;
  });
  expect_export_missing("export_dir_outside_sections", kStartName, 0,
                        [](TestImage& i) { i.Dir(kExecExport)->VirtualAddress = 0x9000; });
  expect_export_missing("name_table_past_section", kStartName, 0,
                        [](TestImage& i) { i.Exports()->NumberOfNames = kRdSize; });
  expect_export_missing("ordinal_out_of_range", kStartName, 0, [](TestImage& i) {
    const UInt16 bad = 2;
    std::memcpy(i.At<UInt8>(TestImage::Rd(kOrdinalsRva)), &bad, sizeof(bad));
  });
  expect_export_missing("name_unterminated", kStackName, 1, [](TestImage& i) {
    const UInt32 last_byte = kRdRva + kRdSize - 1;
    std::memcpy(i.At<UInt8>(TestImage::Rd(kNamesRva) + sizeof(UInt32)), &last_byte,
                sizeof(last_byte));
    i.fBytes[TestImage::Rd(last_byte)] = 'x';
  });
}

} // namespace

int main() {
  Details::test_validate();
  Details::test_find_section();
  Details::test_find_export();

  std::printf("%d/%d checks passed\n", Details::sTestsCases - Details::sFailuresCases, 
       Details::sTestsCases);
  return Details::sFailuresCases == 0 ? 0 : 1;
}
