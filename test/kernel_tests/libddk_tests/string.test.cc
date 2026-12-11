/// \file string.test.cc
/// \brief DDK string API tests.
/// \author Amlal El Mahrouss (amlal at nekernel dot org)

#include <SystemKit/System.h>
#include <DriverKit/String.h>
#include <public/frameworks/KernelTest/headers/TestCase.h>

/// \note kstrlen tests

KT_DECL_TEST(KStrLenNonEmpty, []() -> bool { return kstrlen("Hello") == 5; });

KT_DECL_TEST(KStrLenEmpty, []() -> bool { return kstrlen("") == 0; });

KT_DECL_TEST(KStrLenNull, []() -> bool { return kstrlen(nullptr) == 0; });

KT_DECL_TEST(KStrLenEmbeddedNull, []() -> bool {
  const char str[] = "ab\0cd";
  return kstrlen(str) == 2;
});

/// \note kstrncpy tests

KT_DECL_TEST(KStrNCpyValid, []() -> bool {
  char dst[8] = {0};

  if (kstrncpy(dst, "Hello", 6) != 6) return NO;

  return MmStrCmp(dst, "Hello") == 0;
});

KT_DECL_TEST(KStrNCpyPartial, []() -> bool {
  char dst[8] = {0};

  if (kstrncpy(dst, "Hello", 3) != 3) return NO;

  return dst[0] == 'H' && dst[1] == 'e' && dst[2] == 'l' && dst[3] == 0;
});

KT_DECL_TEST(KStrNCpyZeroLen, []() -> bool {
  char dst[4] = "x";

  if (kstrncpy(dst, "abc", 0) != 0) return NO;

  return dst[0] == 'x';
});

KT_DECL_TEST(KStrNCpyNullDst, []() -> bool { return kstrncpy(nullptr, "abc", 3) == 0; });

KT_DECL_TEST(KStrNCpyNullSrc, []() -> bool {
  char dst[4] = {0};
  return kstrncpy(dst, nullptr, 3) == 0;
});

/// \brief Run DDK string tests.
IMPORT_C SInt32 KT_TEST_MAIN() {
  KT_RUN_TEST(KStrLenNonEmpty);
  KT_RUN_TEST(KStrLenEmpty);
  KT_RUN_TEST(KStrLenNull);
  KT_RUN_TEST(KStrLenEmbeddedNull);

  KT_RUN_TEST(KStrNCpyValid);
  KT_RUN_TEST(KStrNCpyPartial);
  KT_RUN_TEST(KStrNCpyZeroLen);
  KT_RUN_TEST(KStrNCpyNullDst);
  KT_RUN_TEST(KStrNCpyNullSrc);

  return KT_TEST_SUCCESS;
}
