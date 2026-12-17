/// \file power.test.cc
/// \brief Power Management API tests.
/// \author Amlal El Mahrouss (amlal at nekernel dot org)

#include <SystemKit/System.h>
#include <public/frameworks/KernelTest/headers/TestCase.h>

/// \note Power code enum tests

KT_DECL_TEST(PwrCodeCountValid, []() -> bool { return kPowerCodeCount == 4; });

KT_DECL_TEST(PwrCodeOrderValid, []() -> bool {
  return kPowerCodeReboot == kPowerCodeShutdown + 1 && kPowerCodeSleep == kPowerCodeShutdown + 2 &&
         kPowerCodeWake == kPowerCodeShutdown + 3;
});

/// \note PwrReadCode tests

KT_DECL_TEST(PwrReadCodeInvalid, []() -> bool { return PwrReadCode(kPowerCodeInvalid) < 0; });

/// \note PwrSendCode tests

KT_DECL_TEST(PwrSendCodeInvalid, []() -> bool { return PwrSendCode(kPowerCodeInvalid) < 0; });

KT_DECL_TEST(PwrSendCodeOutOfRange, []() -> bool { return PwrSendCode(-1) < 0; });

/// \brief Run power tests.
IMPORT_C SInt32 KT_TEST_MAIN() {
  KT_RUN_TEST(PwrCodeCountValid);
  KT_RUN_TEST(PwrCodeOrderValid);

  KT_RUN_TEST(PwrReadCodeInvalid);

  KT_RUN_TEST(PwrSendCodeInvalid);
  KT_RUN_TEST(PwrSendCodeOutOfRange);

  return KT_TEST_SUCCESS;
}
