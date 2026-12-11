/// \file user.test.cc
/// \brief User age authentication API tests.
/// \author Amlal El Mahrouss (amlal at nekernel dot org)

#include <SystemKit/System.h>
#include <public/frameworks/KernelTest/headers/TestCase.h>

/// \note UserGetAccountAgeType tests

KT_DECL_TEST(UserGetAccountAgeTypeInvalid, []() -> bool {
  SInt32 type = UserGetAccountAgeType(-1);
  return type < 0 || type == kAccountInvalid;
});

KT_DECL_TEST(UserGetAccountAgeTypeRoot, []() -> bool {
  SInt32 type = UserGetAccountAgeType(0);
  return type == kAccountChild || type == kAccountTeen || type == kAccountAdult;
});

/// \note UserIsOfAdultAge tests

KT_DECL_TEST(UserIsOfAdultAgeInvalid, []() -> bool { return UserIsOfAdultAge(-1) == NO; });

KT_DECL_TEST(UserIsOfAdultAgeMatchesType, []() -> bool {
  SInt32 type  = UserGetAccountAgeType(0);
  Bool   adult = UserIsOfAdultAge(0);

  return adult == (type == kAccountAdult);
});

KT_DECL_TEST(UserIsAdultAlias, []() -> bool { return UserIsAdult(0) == UserIsOfAdultAge(0); });

/// \brief Run user tests.
IMPORT_C SInt32 KT_TEST_MAIN() {
  KT_RUN_TEST(UserGetAccountAgeTypeInvalid);
  KT_RUN_TEST(UserGetAccountAgeTypeRoot);

  KT_RUN_TEST(UserIsOfAdultAgeInvalid);
  KT_RUN_TEST(UserIsOfAdultAgeMatchesType);
  KT_RUN_TEST(UserIsAdultAlias);


  return KT_TEST_SUCCESS;
}
