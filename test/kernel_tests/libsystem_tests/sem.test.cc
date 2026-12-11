/// \file sem.test.cc
/// \brief Semaphore API tests.
/// \author Amlal El Mahrouss (amlal at nekernel dot org)

#include <SystemKit/System.h>
#include <public/frameworks/KernelTest/headers/TestCase.h>

/// \note SemCreate tests

KT_DECL_TEST(SemCreateValid, []() -> bool {
  auto sem = SemCreate(1, 1, "test_sem");
  if (!sem) return NO;
  SemClose(sem);
  return YES;
});

KT_DECL_TEST(SemCreateZeroInitial, []() -> bool {
  auto sem = SemCreate(0, 4, "test_sem_zero");
  if (!sem) return NO;
  SemClose(sem);
  return YES;
});

KT_DECL_TEST(SemCreateZeroMax, []() -> bool {
  auto sem = SemCreate(0, 0, "test_sem_zero_max");
  if (sem) SemClose(sem);
  return sem == nullptr;
});

KT_DECL_TEST(SemCreateInitialAboveMax, []() -> bool {
  auto sem = SemCreate(8, 2, "test_sem_overflow");
  if (sem) SemClose(sem);
  return sem == nullptr;
});

KT_DECL_TEST(SemCreateMultiple, []() -> bool {
  auto sem1 = SemCreate(1, 1, "test_sem_multi_1");
  auto sem2 = SemCreate(1, 1, "test_sem_multi_2");

  Bool ok = sem1 && sem2 && sem1 != sem2;

  if (sem1) SemClose(sem1);
  if (sem2) SemClose(sem2);

  return ok;
});

/// \note SemClose tests

KT_DECL_TEST(SemCloseValid, []() -> bool {
  auto sem = SemCreate(1, 1, "test_sem_close");
  if (!sem) return NO;
  return SemClose(sem) == 0;
});

KT_DECL_TEST(SemCloseNull, []() -> bool { return SemClose(nullptr) != 0; });

/// \brief Run semaphore tests.
IMPORT_C SInt32 KT_TEST_MAIN() {
  KT_RUN_TEST(SemCreateValid);
  KT_RUN_TEST(SemCreateZeroInitial);
  KT_RUN_TEST(SemCreateZeroMax);
  KT_RUN_TEST(SemCreateInitialAboveMax);
  KT_RUN_TEST(SemCreateMultiple);

  KT_RUN_TEST(SemCloseValid);
  KT_RUN_TEST(SemCloseNull);

  return KT_TEST_SUCCESS;
}
