/// \file fs.test.cc
/// \brief Filesystem and installable filesystem API tests.
/// \author Amlal El Mahrouss (amlal at nekernel dot org)

#include <SystemKit/System.h>
#include <public/frameworks/KernelTest/headers/TestCase.h>

/// \note FsCreateFile/FsExists tests

KT_DECL_TEST(FsCreateFileValid, []() -> bool {
  if (!FsCreateFile("/fs_test_file.txt")) return NO;
  return FsExists("/fs_test_file.txt");
});

KT_DECL_TEST(FsCreateFileNull, []() -> bool { return FsCreateFile(nullptr) == NO; });

KT_DECL_TEST(FsCreateFileEmpty, []() -> bool { return FsCreateFile("") == NO; });

KT_DECL_TEST(FsExistsMissing, []() -> bool {
  return FsExists("/invalid/path/that/does/not/exist") == NO;
});

KT_DECL_TEST(FsExistsNull, []() -> bool { return FsExists(nullptr) == NO; });

/// \note FsCreateDir tests

KT_DECL_TEST(FsCreateDirValid, []() -> bool {
  if (!FsCreateDir("/fs_test_dir")) return NO;
  return FsExists("/fs_test_dir");
});

KT_DECL_TEST(FsCreateDirNull, []() -> bool { return FsCreateDir(nullptr) == NO; });

/// \note FsCopy/FsMove tests

KT_DECL_TEST(FsCopyValid, []() -> bool {
  if (!FsCreateFile("/fs_copy_src.txt")) return NO;
  if (!FsCopy("/fs_copy_src.txt", "/fs_copy_dst.txt")) return NO;

  return FsExists("/fs_copy_src.txt") && FsExists("/fs_copy_dst.txt");
});

KT_DECL_TEST(FsCopyNull, []() -> bool {
  return FsCopy(nullptr, "/dst.txt") == NO && FsCopy("/src.txt", nullptr) == NO;
});

KT_DECL_TEST(FsMoveValid, []() -> bool {
  if (!FsCreateFile("/fs_move_src.txt")) return NO;
  if (!FsMove("/fs_move_src.txt", "/fs_move_dst.txt")) return NO;

  return !FsExists("/fs_move_src.txt") && FsExists("/fs_move_dst.txt");
});

KT_DECL_TEST(FsMoveNull, []() -> bool {
  return FsMove(nullptr, "/dst.txt") == NO && FsMove("/src.txt", nullptr) == NO;
});

/// \note FsCreateAlias tests

KT_DECL_TEST(FsCreateAliasNull, []() -> bool {
  return FsCreateAlias(nullptr, "/src.txt") == NO && FsCreateAlias("/alias", nullptr) == NO;
});

/// \note Ifs tests

KT_DECL_TEST(IfsMountInvalidLetter, []() -> bool { return IfsMount("/devices/dvd0", "1") == NO; });

KT_DECL_TEST(IfsMountNull, []() -> bool {
  return IfsMount(nullptr, "Z") == NO && IfsMount("/devices/dvd0", nullptr) == NO;
});

KT_DECL_TEST(IfsUnmountNull, []() -> bool { return IfsUnmount(nullptr) == NO; });

KT_DECL_TEST(IfsIsMountedNull, []() -> bool { return IfsIsMounted(nullptr) == NO; });

KT_DECL_TEST(IfsIsMountedInvalidLetter, []() -> bool { return IfsIsMounted("?") == NO; });

/// \brief Run filesystem tests.
IMPORT_C SInt32 KT_TEST_MAIN() {
  KT_RUN_TEST(FsCreateFileValid);
  KT_RUN_TEST(FsCreateFileNull);
  KT_RUN_TEST(FsCreateFileEmpty);
  KT_RUN_TEST(FsExistsMissing);
  KT_RUN_TEST(FsExistsNull);

  KT_RUN_TEST(FsCreateDirValid);
  KT_RUN_TEST(FsCreateDirNull);

  KT_RUN_TEST(FsCopyValid);
  KT_RUN_TEST(FsCopyNull);
  KT_RUN_TEST(FsMoveValid);
  KT_RUN_TEST(FsMoveNull);

  KT_RUN_TEST(FsCreateAliasNull);

  KT_RUN_TEST(IfsMountInvalidLetter);
  KT_RUN_TEST(IfsMountNull);
  KT_RUN_TEST(IfsUnmountNull);
  KT_RUN_TEST(IfsIsMountedNull);
  KT_RUN_TEST(IfsIsMountedInvalidLetter);

  return KT_TEST_SUCCESS;
}
