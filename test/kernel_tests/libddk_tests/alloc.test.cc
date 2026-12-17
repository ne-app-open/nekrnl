/// \file alloc.test.cc
/// \brief DDK kernel allocator tests.
/// \author Amlal El Mahrouss (amlal at nekernel dot org)

#include <SystemKit/System.h>
#include <DriverKit/DriverKit.h>
#include <public/frameworks/KernelTest/headers/TestCase.h>

/// \note kalloc tests

KT_DECL_TEST(KAllocValid, []() -> bool {
  void* ptr = kalloc(64);
  if (!ptr) return NO;
  kfree(ptr);
  return YES;
});

KT_DECL_TEST(KAllocZeroSize, []() -> bool {
  /// \note kalloc bumps a zero size to one byte.
  void* ptr = kalloc(0);
  if (!ptr) return NO;
  kfree(ptr);
  return YES;
});

KT_DECL_TEST(KAllocWritable, []() -> bool {
  auto ptr = static_cast<char*>(kalloc(16));
  if (!ptr) return NO;

  MmFillMemory(ptr, 16, 0x5A);

  Bool ok = YES;
  for (int i = 0; i < 16; i++) {
    if ((unsigned char) ptr[i] != 0x5A) ok = NO;
  }

  kfree(ptr);
  return ok;
});

KT_DECL_TEST(KAllocDistinct, []() -> bool {
  void* ptr1 = kalloc(32);
  void* ptr2 = kalloc(32);

  Bool ok = ptr1 && ptr2 && ptr1 != ptr2;

  if (ptr1) kfree(ptr1);
  if (ptr2) kfree(ptr2);

  return ok;
});

/// \brief Run DDK allocator tests.
IMPORT_C SInt32 KT_TEST_MAIN() {
  KT_RUN_TEST(KAllocValid);
  KT_RUN_TEST(KAllocZeroSize);
  KT_RUN_TEST(KAllocWritable);
  KT_RUN_TEST(KAllocDistinct);

  return KT_TEST_SUCCESS;
}
