/// \file pthread.test.cc
/// \brief POSIX threads module tests.
/// \author Amlal El Mahrouss (amlal at nekernel dot org)

#include <SystemKit/System.h>
#include <SystemKit/Err.h>
#include <PThreadKit/Thread.h>
#include <public/frameworks/KernelTest/headers/TestCase.h>

/// \note Thread routine for testing
static VoidPtr test_pthread_routine(VoidPtr arg) {
  return arg;
}

/// \note pthread_create tests

KT_DECL_TEST(PThreadCreateNullThread, []() -> bool {
  SInt32 arg  = 0;
  SInt32 attr = 0;
  return pthread_create(nullptr, &attr, test_pthread_routine, &arg) == kErrorInvalidData;
});

KT_DECL_TEST(PThreadCreateNullRoutine, []() -> bool {
  pthread_ref_t thread = nullptr;
  SInt32        arg    = 0;
  SInt32        attr   = 0;
  return pthread_create(&thread, &attr, nullptr, &arg) == kErrorInvalidData;
});

KT_DECL_TEST(PThreadCreateNullArg, []() -> bool {
  pthread_ref_t thread = nullptr;
  SInt32        attr   = 0;
  return pthread_create(&thread, &attr, test_pthread_routine, nullptr) == kErrorInvalidData;
});

KT_DECL_TEST(PThreadCreateValid, []() -> bool {
  pthread_ref_t thread = nullptr;
  SInt32        arg    = 0;
  SInt32        attr   = 0;

  if (pthread_create(&thread, &attr, test_pthread_routine, &arg) != kErrorSuccess) return NO;
  if (!thread) return NO;

  SInt32 ret = 0;
  pthread_join(thread, (VoidPtr*) &ret);

  return YES;
});

/// \note pthread_join tests

KT_DECL_TEST(PThreadJoinNullRetval, []() -> bool {
  return pthread_join(nullptr, nullptr) == kErrorInvalidData;
});

KT_DECL_TEST(PThreadJoinValid, []() -> bool {
  pthread_ref_t thread = nullptr;
  SInt32        arg    = 0;
  SInt32        attr   = 0;

  if (pthread_create(&thread, &attr, test_pthread_routine, &arg) != kErrorSuccess) return NO;

  SInt32 ret = -1;
  return pthread_join(thread, (VoidPtr*) &ret) == kErrorSuccess;
});

/// \note pthread_self tests

KT_DECL_TEST(PThreadSelfValid, []() -> bool { return pthread_self() != nullptr; });

KT_DECL_TEST(PThreadSelfMatchesCurrent, []() -> bool {
  return pthread_self() == ThrCurrentThread();
});

/// \note pthread_detach tests

KT_DECL_TEST(PThreadDetachValid, []() -> bool {
  pthread_ref_t thread = nullptr;
  SInt32        arg    = 0;
  SInt32        attr   = 0;

  if (pthread_create(&thread, &attr, test_pthread_routine, &arg) != kErrorSuccess) return NO;

  return pthread_detach(thread) == 0;
});

/// \note pthread_yield tests

KT_DECL_TEST(PThreadYieldValid, []() -> bool { return pthread_yield() == 0; });

/// \brief Run pthread tests.
IMPORT_C SInt32 KT_TEST_MAIN() {
  KT_RUN_TEST(PThreadCreateNullThread);
  KT_RUN_TEST(PThreadCreateNullRoutine);
  KT_RUN_TEST(PThreadCreateNullArg);
  KT_RUN_TEST(PThreadCreateValid);

  KT_RUN_TEST(PThreadJoinNullRetval);
  KT_RUN_TEST(PThreadJoinValid);

  KT_RUN_TEST(PThreadSelfValid);
  KT_RUN_TEST(PThreadSelfMatchesCurrent);

  KT_RUN_TEST(PThreadDetachValid);

  KT_RUN_TEST(PThreadYieldValid);

  return KT_TEST_SUCCESS;
}
