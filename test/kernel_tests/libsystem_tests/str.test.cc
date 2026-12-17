/// \file str.test.cc
/// \brief String manipulation API tests.
/// \author Amlal El Mahrouss (amlal at nekernel dot org)

#include <SystemKit/System.h>
#include <public/frameworks/KernelTest/headers/TestCase.h>

/// \note StrMathToNumber tests

KT_DECL_TEST(StrMathToNumberDecimal, []() -> bool {
  return StrMathToNumber("1234", nullptr, 10) == 1234;
});

KT_DECL_TEST(StrMathToNumberHex, []() -> bool {
  return StrMathToNumber("0xFF", nullptr, 16) == 0xFF;
});

KT_DECL_TEST(StrMathToNumberBinary, []() -> bool {
  return StrMathToNumber("0b1010", nullptr, 2) == 10;
});

KT_DECL_TEST(StrMathToNumberAutoBase, []() -> bool {
  return StrMathToNumber("0x10", nullptr, 0) == 16 && StrMathToNumber("010", nullptr, 0) == 8 &&
         StrMathToNumber("10", nullptr, 0) == 10;
});

KT_DECL_TEST(StrMathToNumberLeadingSpace, []() -> bool {
  return StrMathToNumber("  42", nullptr, 10) == 42;
});

KT_DECL_TEST(StrMathToNumberEndPtr, []() -> bool {
  const Char* in  = "512KB";
  const Char* end = nullptr;

  UInt64 num = StrMathToNumber(in, &end, 10);

  return num == 512 && end == in + 3;
});

KT_DECL_TEST(StrMathToNumberNoDigits, []() -> bool {
  const Char* in  = "abc";
  const Char* end = nullptr;

  UInt64 num = StrMathToNumber(in, &end, 10);

  return num == 0 && end == in;
});

KT_DECL_TEST(StrMathToNumberInvalidBase, []() -> bool {
  return StrMathToNumber("10", nullptr, 1) == 0 && StrMathToNumber("10", nullptr, 37) == 0;
});

KT_DECL_TEST(StrMathToNumberNull, []() -> bool { return StrMathToNumber(nullptr, nullptr, 10) == 0; });

/// \note StrFmt tests

KT_DECL_TEST(StrFmtNull, []() -> bool { return MmStrCmp(StrFmt(nullptr), "(null)") == 0; });

KT_DECL_TEST(StrFmtEmpty, []() -> bool { return MmStrCmp(StrFmt(""), "(null)") == 0; });

/// \note MmStrCmp ordering tests

KT_DECL_TEST(MmStrCmpLess, []() -> bool { return MmStrCmp("abc", "abd") < 0; });

KT_DECL_TEST(MmStrCmpGreater, []() -> bool { return MmStrCmp("abd", "abc") > 0; });

KT_DECL_TEST(MmStrCmpPrefix, []() -> bool { return MmStrCmp("ab", "abc") < 0; });

KT_DECL_TEST(MmStrCmpNull, []() -> bool {
  return MmStrCmp(nullptr, nullptr) == 0 && MmStrCmp(nullptr, "a") < 0 &&
         MmStrCmp("a", nullptr) > 0;
});

/// \brief Run string tests.
IMPORT_C SInt32 KT_TEST_MAIN() {
  KT_RUN_TEST(StrMathToNumberDecimal);
  KT_RUN_TEST(StrMathToNumberHex);
  KT_RUN_TEST(StrMathToNumberBinary);
  KT_RUN_TEST(StrMathToNumberAutoBase);
  KT_RUN_TEST(StrMathToNumberLeadingSpace);
  KT_RUN_TEST(StrMathToNumberEndPtr);
  KT_RUN_TEST(StrMathToNumberNoDigits);
  KT_RUN_TEST(StrMathToNumberInvalidBase);
  KT_RUN_TEST(StrMathToNumberNull);

  KT_RUN_TEST(StrFmtNull);
  KT_RUN_TEST(StrFmtEmpty);

  KT_RUN_TEST(MmStrCmpLess);
  KT_RUN_TEST(MmStrCmpGreater);
  KT_RUN_TEST(MmStrCmpPrefix);
  KT_RUN_TEST(MmStrCmpNull);

  return KT_TEST_SUCCESS;
}
