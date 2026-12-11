/// \file sched.test.cc
/// \brief Scheduler/Debug API tests.
/// \author Amlal El Mahrouss (amlal at nekernel dot org)

#include <SystemKit/System.h>
#include <public/frameworks/KernelTest/headers/TestCase.h>

/// \note Current process/team tests

KT_DECL_TEST(SchedGetCurrentProcessIDValid, []() -> bool { return SchedGetCurrentProcessID() > 0; });

KT_DECL_TEST(SchedGetCurrentProcessIDStable, []() -> bool {
  return SchedGetCurrentProcessID() == SchedGetCurrentProcessID();
});

/// \note Affinity tests

KT_DECL_TEST(SchedGetAffinityValid, []() -> bool {
  AffinityRef affinity = 0;
  return SchedGetAffinity(SchedGetCurrentProcessID(), &affinity) == 0;
});

KT_DECL_TEST(SchedGetAffinityNull, []() -> bool {
  return SchedGetAffinity(SchedGetCurrentProcessID(), nullptr) < 0;
});

KT_DECL_TEST(SchedGetAffinityInvalidPID, []() -> bool {
  AffinityRef affinity = 0;
  return SchedGetAffinity(0, &affinity) < 0;
});

KT_DECL_TEST(SchedSetAffinityRoundTrip, []() -> bool {
  ProcessRef  pid      = SchedGetCurrentProcessID();
  AffinityRef affinity = 0;

  if (SchedGetAffinity(pid, &affinity) != 0) return NO;
  if (SchedSetAffinity(pid, 0, &affinity) != 0) return NO;

  AffinityRef after = -1;
  if (SchedGetAffinity(pid, &after) != 0) return NO;

  return after == affinity;
});

KT_DECL_TEST(SchedSetAffinityNull, []() -> bool {
  return SchedSetAffinity(SchedGetCurrentProcessID(), 0, nullptr) < 0;
});

/// \note Signal/memory tests

KT_DECL_TEST(SchedFireSignalInvalidPID, []() -> bool { return SchedFireSignal(0, 0) < 0; });

KT_DECL_TEST(SchedReadMemoryInvalidPID, []() -> bool { return SchedReadMemory(0, 0, 4) < 0; });

KT_DECL_TEST(SchedReadMemoryZeroSize, []() -> bool {
  return SchedReadMemory(SchedGetCurrentProcessID(), 0, 0) < 0;
});

KT_DECL_TEST(SchedWriteMemoryInvalidPID, []() -> bool { return SchedWriteMemory(0, 0, 0) < 0; });

/// \brief Run scheduler tests.
IMPORT_C SInt32 KT_TEST_MAIN() {
  KT_RUN_TEST(SchedGetCurrentProcessIDValid);
  KT_RUN_TEST(SchedGetCurrentProcessIDStable);

  KT_RUN_TEST(SchedGetAffinityValid);
  KT_RUN_TEST(SchedGetAffinityNull);
  KT_RUN_TEST(SchedGetAffinityInvalidPID);
  KT_RUN_TEST(SchedSetAffinityRoundTrip);
  KT_RUN_TEST(SchedSetAffinityNull);

  KT_RUN_TEST(SchedFireSignalInvalidPID);
  KT_RUN_TEST(SchedReadMemoryInvalidPID);
  KT_RUN_TEST(SchedReadMemoryZeroSize);
  KT_RUN_TEST(SchedWriteMemoryInvalidPID);

  return KT_TEST_SUCCESS;
}
