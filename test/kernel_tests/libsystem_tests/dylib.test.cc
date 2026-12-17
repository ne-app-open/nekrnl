/// \file dylib.test.cc
/// \brief Dynamic Loader API tests.
/// \author Amlal El Mahrouss (amlal at nekernel dot org)

#include <SystemKit/System.h>
#include <public/frameworks/KernelTest/headers/TestCase.h>

/// \note LdrOpenDylibHandle tests

KT_DECL_TEST(LdrOpenDylibInvalidPath, []() -> bool {
  auto handle = LdrOpenDylibHandle("/invalid/nonexistent.dll", nullptr);
  if (handle) LdrCloseDylibHandle(&handle);
  return handle == nullptr;
});

KT_DECL_TEST(LdrOpenDylibNullPath, []() -> bool {
  auto handle = LdrOpenDylibHandle(nullptr, nullptr);
  return handle == nullptr;
});

KT_DECL_TEST(LdrOpenDylibValid, []() -> bool {
  auto handle = LdrOpenDylibHandle("\\system\\System.dll", nullptr);
  if (!handle) return NO;
  LdrCloseDylibHandle(&handle);
  return YES;
});

/// \note LdrGetDylibSymbolFromHandle tests

KT_DECL_TEST(LdrGetSymbolValid, []() -> bool {
  auto handle = LdrOpenDylibHandle("\\system\\System.dll", nullptr);
  if (!handle) return NO;

  VoidPtr sym = LdrGetDylibSymbolFromHandle("MmCreateHeap", handle);
  LdrCloseDylibHandle(&handle);

  return sym != nullptr;
});

KT_DECL_TEST(LdrGetSymbolMissing, []() -> bool {
  auto handle = LdrOpenDylibHandle("\\system\\System.dll", nullptr);
  if (!handle) return NO;

  VoidPtr sym = LdrGetDylibSymbolFromHandle("__ThisSymbolDoesNotExist__", handle);
  LdrCloseDylibHandle(&handle);

  return sym == nullptr;
});

KT_DECL_TEST(LdrGetSymbolNullHandle, []() -> bool {
  return LdrGetDylibSymbolFromHandle("MmCreateHeap", nullptr) == nullptr;
});

/// \note LdrCloseDylibHandle tests

KT_DECL_TEST(LdrCloseDylibValid, []() -> bool {
  auto handle = LdrOpenDylibHandle("\\system\\System.dll", nullptr);
  if (!handle) return NO;
  return LdrCloseDylibHandle(&handle) == 0;
});

KT_DECL_TEST(LdrCloseDylibNull, []() -> bool { return LdrCloseDylibHandle(nullptr) != 0; });

/// \brief Run dynamic loader tests.
IMPORT_C SInt32 KT_TEST_MAIN() {
  KT_RUN_TEST(LdrOpenDylibInvalidPath);
  KT_RUN_TEST(LdrOpenDylibNullPath);
  KT_RUN_TEST(LdrOpenDylibValid);

  KT_RUN_TEST(LdrGetSymbolValid);
  KT_RUN_TEST(LdrGetSymbolMissing);
  KT_RUN_TEST(LdrGetSymbolNullHandle);

  KT_RUN_TEST(LdrCloseDylibValid);
  KT_RUN_TEST(LdrCloseDylibNull);

  return KT_TEST_SUCCESS;
}
