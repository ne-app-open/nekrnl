/// \file drive.test.cc
/// \brief Drive management and event API tests.
/// \author Amlal El Mahrouss (amlal at nekernel dot org)

#include <SystemKit/System.h>
#include <public/frameworks/KernelTest/headers/TestCase.h>

/// \note Drive letter tests

KT_DECL_TEST(DrvGetDefaultDriveLetterValid, []() -> bool {
  Char* letter = DrvGetDefaultDriveLetter();
  return letter && *letter >= 'A' && *letter <= 'Z';
});

KT_DECL_TEST(DrvGetDriveLetterFromPathValid, []() -> bool {
  Char* letter = DrvGetDriveLetterFromPath("C:/test.txt");
  return letter && *letter == 'C';
});

KT_DECL_TEST(DrvGetDriveLetterFromPathNull, []() -> bool {
  return DrvGetDriveLetterFromPath(nullptr) == nullptr;
});

KT_DECL_TEST(DrvGetDriveLetterFromPathEmpty, []() -> bool {
  return DrvGetDriveLetterFromPath("") == nullptr;
});

/// \note Mounted drive tests

KT_DECL_TEST(DrvGetMountedDriveDefault, []() -> bool {
  Char* letter = DrvGetDefaultDriveLetter();
  if (!letter) return NO;

  return DrvGetMountedDrive(*letter) != nullptr;
});

KT_DECL_TEST(DrvGetMountedDriveInvalidLetter, []() -> bool {
  return DrvGetMountedDrive('1') == nullptr && DrvGetMountedDrive(0) == nullptr;
});

KT_DECL_TEST(DrvMountUnmountNull, []() -> bool {
  /// \note must not crash on invalid input.
  DrvMountDrive(nullptr, nullptr);
  DrvMountDrive("/devices/dvd0", "1");
  DrvUnmountDrive(0);
  return YES;
});

/// \note Event tests

KT_DECL_TEST(EvtDispatchEventNull, []() -> bool {
  return EvtDispatchEvent(nullptr, nullptr) == nullptr;
});

KT_DECL_TEST(EvtDispatchEventEmpty, []() -> bool { return EvtDispatchEvent("", nullptr) == nullptr; });

KT_DECL_TEST(EvtListenerNull, []() -> bool {
  /// \note must not crash on invalid input.
  EvtAddListener(nullptr, nullptr);
  EvtAddListener("evt_test", nullptr);
  EvtRemoveListener(nullptr, nullptr);
  EvtRemoveListener("evt_test", nullptr);
  return YES;
});

/// \note CD-ROM tests

KT_DECL_TEST(CdEjectDriveNull, []() -> bool { return CdEjectDrive(nullptr) < 0; });

/// \brief Run drive and event tests.
IMPORT_C SInt32 KT_TEST_MAIN() {
  KT_RUN_TEST(DrvGetDefaultDriveLetterValid);
  KT_RUN_TEST(DrvGetDriveLetterFromPathValid);
  KT_RUN_TEST(DrvGetDriveLetterFromPathNull);
  KT_RUN_TEST(DrvGetDriveLetterFromPathEmpty);

  KT_RUN_TEST(DrvGetMountedDriveDefault);
  KT_RUN_TEST(DrvGetMountedDriveInvalidLetter);
  KT_RUN_TEST(DrvMountUnmountNull);

  KT_RUN_TEST(EvtDispatchEventNull);
  KT_RUN_TEST(EvtDispatchEventEmpty);
  KT_RUN_TEST(EvtListenerNull);

  KT_RUN_TEST(CdEjectDriveNull);

  return KT_TEST_SUCCESS;
}
