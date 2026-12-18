// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026, Amlal El Mahrouss (amlal@nekernel.org)
// Licensed under the Apache License, Version 2.0 (see LICENSE file)
// Official repository: https://github.com/ne-app-open/nekrnl

#include <KernelKit/DriveMgr.h>
#include <KernelKit/FileMgr.h>
#include <common/SystemCallsImpl/SysCalls.h>

using namespace ::Ne::Kernel;
using namespace ::Ne::Kernel::SysCalls;

/////////////////////////////////////////////////////////////////////////////////////
// Helpers
/////////////////////////////////////////////////////////////////////////////////////

/// @brief MIME returned for directories on filesystems without DIM support (see IoDimFile).
#define kSysDimNil "nil-x/nil"

/// @brief Drive A is the main drive, B..D can be mounted by user mode.
STATIC IMountpoint kSysMountpoint;
STATIC Bool        kSysMainDriveReady   = NO;
STATIC Char        kSysDefaultLetter[2] = {'A', 0};

STATIC IFilesystemMgr* sys_fs() {
  return IFilesystemMgr::GetMounted();
}

STATIC Bool sys_is_letter(Char letter) {
  return (letter >= 'A' && letter <= 'Z') || (letter >= 'a' && letter <= 'z');
}

/// @return the IMountpoint index of a drive letter, kDriveIndexInvalid otherwise.
STATIC UInt32 sys_drive_index(Char letter) {
  if (!sys_is_letter(letter)) return IMountpoint::kDriveIndexInvalid;
  if (letter >= 'a') letter -= ('a' - 'A');

  const UInt32 index   = static_cast<UInt32>(letter - 'A');
  const UInt32 invalid = IMountpoint::kDriveIndexInvalid;

  return index < invalid ? index : invalid;
}

STATIC Void sys_ensure_main_drive() {
  if (kSysMainDriveReady) return;

  io_construct_main_drive(kSysMountpoint.A());
  kSysMainDriveReady = YES;
}

STATIC Bool sys_is_drive_mounted(UInt32 index) {
  if (index == IMountpoint::kDriveIndexA) return YES;
  if (index >= IMountpoint::kDriveIndexInvalid) return NO;

  return kSysMountpoint.GetAddressOf(index)->fKind != 0;
}

STATIC Bool sys_mount_drive(const Char* path, Char letter) {
  const UInt32 index = sys_drive_index(letter);

  /// @note the main drive is owned by the kernel and cannot be remounted.
  if (index == IMountpoint::kDriveIndexA || index >= IMountpoint::kDriveIndexInvalid) return NO;
  if (!path || !*path) return NO;

  DriveTraitPtr trait = kSysMountpoint.GetAddressOf(index);
  if (!trait || trait->fKind != 0) return NO;

  rt_set_memory(trait->fName, 0, kDriveNameLen);
  rt_copy_memory((VoidPtr) path, trait->fName, rt_string_len(path, kDriveNameLen - 1));

  trait->fKind = kMassStorageDrive;
  return YES;
}

STATIC Bool sys_unmount_drive(Char letter) {
  const UInt32 index = sys_drive_index(letter);

  if (index == IMountpoint::kDriveIndexA || index >= IMountpoint::kDriveIndexInvalid) return NO;

  DriveTraitPtr trait = kSysMountpoint.GetAddressOf(index);
  if (!trait || trait->fKind == 0) return NO;

  *trait = DriveTrait{};
  return YES;
}

/////////////////////////////////////////////////////////////////////////////////////
// File I/O
/////////////////////////////////////////////////////////////////////////////////////

/// @note IoOpenFile(path, drive_letter): drive_letter is ignored, the mounted filesystem is used.
SYS_HANDLER(sys_io_open_file) {
  const Char* path = static_cast<const Char*>(a1);
  if (!path || !*path) return nullptr;

  return sys_fs()->Open(path, kRestrictWRB);
}

/// @note IFilesystemMgr has no close operation, nodes live until the filesystem is unmounted.
SYS_HANDLER(sys_io_close_file) {
  return sys_ret<Int32>(a1 ? kErrorSuccess : -kErrorInvalidData);
}

/// @note IoWriteFile(desc, data, &size): libSystem always reads a UInt32 byte count back.
SYS_HANDLER(sys_io_write_file) {
  if (!a1 || !a2 || !a3) return sys_ret<UInt32>(0U);

  const UInt64 size = SYS_ARG(UInt64, a3);
  sys_fs()->Write(a1, a2, 0, size);

  return sys_ret<UInt32>(static_cast<UInt32>(size));
}

/// @note IoReadFile(desc, &out_ptr, &size): out_ptr receives the filesystem's buffer.
/// libSystem always reads a UInt32 byte count back.
SYS_HANDLER(sys_io_read_file) {
  if (!a1 || !a2 || !a3) return sys_ret<UInt32>(0U);

  const UInt64 size = SYS_ARG(UInt64, a3);
  VoidPtr      buf  = sys_fs()->Read(a1, 0, size);

  if (!buf) return sys_ret<UInt32>(0U);

  SYS_ARG(VoidPtr, a2) = buf;
  return sys_ret<UInt32>(static_cast<UInt32>(size));
}

/// @note IoReadFileII(desc, out_buffer, &size): data is copied into the caller's buffer.
/// libSystem always reads a UInt32 byte count back.
SYS_HANDLER(sys_io_read_file_ii) {
  if (!a1 || !a2 || !a3) return sys_ret<UInt32>(0U);

  const UInt64 size = SYS_ARG(UInt64, a3);
  VoidPtr      buf  = sys_fs()->Read(a1, 0, size);

  if (!buf) return sys_ret<UInt32>(0U);

  rt_copy_memory(buf, a2, size);
  return sys_ret<UInt32>(static_cast<UInt32>(size));
}

/// @note IoSeekFile(desc, &offset), returns the new position.
SYS_HANDLER(sys_io_seek_file) {
  if (!a1 || !a2) return sys_ret<UInt64>(kFileMgrNPos);

  if (!sys_fs()->Seek(a1, SYS_ARG(UInt64, a2))) return sys_ret<UInt64>(kFileMgrNPos);

  return sys_ret<UInt64>(sys_fs()->Tell(a1));
}

SYS_HANDLER(sys_io_tell_file) {
  if (!a1) return sys_ret<UInt64>(kFileMgrNPos);

  return sys_ret<UInt64>(sys_fs()->Tell(a1));
}

/// @note returns the new position (0 on success).
SYS_HANDLER(sys_io_rewind_file) {
  if (!a1) return sys_ret<UInt64>(kFileMgrNPos);

  if (!sys_fs()->Rewind(a1)) return sys_ret<UInt64>(kFileMgrNPos);

  return sys_ret<UInt64>(sys_fs()->Tell(a1));
}

/// @note IoCtrlFile(desc, {&code, in, out}): no filesystem implements ioctl yet.
SYS_HANDLER(sys_io_ctrl_file) {
  return sys_ret<Int32>(kErrorUnimplemented);
}

SYS_HANDLER(sys_io_mime_file) {
  if (!a1) return nullptr;

  return (VoidPtr) kFileMimeGeneric;
}

SYS_HANDLER(sys_io_dim_file) {
  if (!a1) return nullptr;

  return (VoidPtr) kSysDimNil;
}

/////////////////////////////////////////////////////////////////////////////////////
// Filesystem
/////////////////////////////////////////////////////////////////////////////////////

/// @brief Frees a node returned only to test success; filesystems hand out heap nodes.
/// @return Whether there was a node.
STATIC Bool sys_release_node(NodePtr node) {
  if (!node) return NO;

  mm_free_ptr(node);
  return YES;
}

SYS_HANDLER(sys_fs_exists) {
  const Char* path = static_cast<const Char*>(a1);
  if (!path || !*path) return sys_ret<Bool>(NO);

  return sys_ret<Bool>(sys_release_node(sys_fs()->Open(path, kRestrictR)));
}

SYS_HANDLER(sys_fs_create_file) {
  const Char* path = static_cast<const Char*>(a1);
  if (!path || !*path) return sys_ret<Bool>(NO);

  return sys_ret<Bool>(sys_release_node(sys_fs()->Create(path)));
}

SYS_HANDLER(sys_fs_create_dir) {
  const Char* path = static_cast<const Char*>(a1);
  if (!path || !*path) return sys_ret<Bool>(NO);

  return sys_ret<Bool>(sys_release_node(sys_fs()->CreateDirectory(path)));
}

/// @note FsCreateAlias(path, from): IFilesystemMgr::CreateAlias takes no target, from is unused.
SYS_HANDLER(sys_fs_create_alias) {
  const Char* path = static_cast<const Char*>(a1);
  if (!path || !*path || !a2) return sys_ret<Bool>(NO);

  return sys_ret<Bool>(sys_release_node(sys_fs()->CreateAlias(path)));
}

/// @brief Copies a file's contents to a new file at dst; dst must not exist.
/// @return Whether dst now holds an exact copy. A failed copy removes the partial dst.
STATIC Bool sys_copy_file(IFilesystemMgr* fs, const Char* path, const Char* dst) {
  if (!fs || !path || !*path || !dst || !*dst) {
    err_global_get() = kErrorInvalidData;
    return NO;
  }

  NodePtr existing = fs->Open(dst, kRestrictR);
  if (existing) {
    mm_free_ptr(existing);
    err_global_get() = kErrorInvalidData;
    return NO;
  }

  NodePtr from = fs->Open(path, kRestrictR);
  if (!from) return NO;

  const SizeT size = fs->Size(from);
  VoidPtr     data = size > 0 ? fs->Read(from, kFileReadAll, size) : nullptr;

  mm_free_ptr(from);

  if (size > 0 && !data) return NO;

  NodePtr to = fs->Create(dst);
  if (!to) {
    if (data) mm_free_ptr(data);
    return NO;
  }

  if (data) fs->Write(to, data, kFileWriteAll, size);
  mm_free_ptr(to);

  if (data) mm_free_ptr(data);

  /// @note Write reports nothing; reopen and check the size the filesystem recorded.
  NodePtr    check = fs->Open(dst, kRestrictR);
  const Bool good  = check && fs->Size(check) == size;

  if (check) mm_free_ptr(check);

  if (!good) {
    fs->Remove(dst);
    err_global_get() = kErrorDiskIsFull;
    return NO;
  }

  err_global_get() = kErrorSuccess;
  return YES;
}

/// @note FsCopy(path, dst)
SYS_HANDLER(sys_fs_copy) {
  return sys_ret<Bool>(
      sys_copy_file(sys_fs(), static_cast<const Char*>(a1), static_cast<const Char*>(a2)));
}

/// @note FsMove(path, dst): copy, then remove the source; if that fails the copy is undone.
SYS_HANDLER(sys_fs_move) {
  IFilesystemMgr* fs   = sys_fs();
  const Char*     path = static_cast<const Char*>(a1);
  const Char*     dst  = static_cast<const Char*>(a2);

  if (!sys_copy_file(fs, path, dst)) return sys_ret<Bool>(NO);

  if (!fs->Remove(path)) {
    fs->Remove(dst);
    return sys_ret<Bool>(NO);
  }

  return sys_ret<Bool>(YES);
}

/////////////////////////////////////////////////////////////////////////////////////
// Installable filesystem
/////////////////////////////////////////////////////////////////////////////////////

/// @note IfsMount(path, letter_str)
SYS_HANDLER(sys_ifs_mount) {
  const Char* letter = static_cast<const Char*>(a2);
  if (!letter) return sys_ret<Bool>(NO);

  return sys_ret<Bool>(sys_mount_drive(static_cast<const Char*>(a1), *letter));
}

SYS_HANDLER(sys_ifs_unmount) {
  const Char* letter = static_cast<const Char*>(a1);
  if (!letter) return sys_ret<Bool>(NO);

  return sys_ret<Bool>(sys_unmount_drive(*letter));
}

SYS_HANDLER(sys_ifs_is_mounted) {
  const Char* letter = static_cast<const Char*>(a1);
  if (!letter) return sys_ret<Bool>(NO);

  return sys_ret<Bool>(sys_is_drive_mounted(sys_drive_index(*letter)));
}

/////////////////////////////////////////////////////////////////////////////////////
// Drives
/////////////////////////////////////////////////////////////////////////////////////

SYS_HANDLER(sys_drv_get_default_drive_letter) {
  return kSysDefaultLetter;
}

/// @note "X:..." yields X, any other path lives on the default drive.
SYS_HANDLER(sys_drv_get_drive_letter_from_path) {
  const Char* path = static_cast<const Char*>(a1);
  if (!path || !*path) return nullptr;

  if (sys_is_letter(path[0]) && path[1] == ':') {
    Char* slot = static_cast<Char*>(sys_result_slot());
    slot[0]    = path[0] >= 'a' ? path[0] - ('a' - 'A') : path[0];

    return slot;
  }

  return kSysDefaultLetter;
}

/// @note DrvGetMountedDrive(&letter)
SYS_HANDLER(sys_drv_get_mounted_drive) {
  if (!a1) return nullptr;

  const UInt32 index = sys_drive_index(SYS_ARG(Char, a1));
  if (!sys_is_drive_mounted(index)) return nullptr;

  sys_ensure_main_drive();
  return kSysMountpoint.GetAddressOf(index);
}

/// @note DrvMountDrive(path, letter_str)
SYS_HANDLER(sys_drv_mount_drive) {
  const Char* letter = static_cast<const Char*>(a2);
  if (letter) sys_mount_drive(static_cast<const Char*>(a1), *letter);

  return nullptr;
}

/// @note DrvUnmountDrive(&letter)
SYS_HANDLER(sys_drv_unmount_drive) {
  if (a1) sys_unmount_drive(SYS_ARG(Char, a1));

  return nullptr;
}

/////////////////////////////////////////////////////////////////////////////////////
// CD-ROM
/////////////////////////////////////////////////////////////////////////////////////

/// @note no optical drive driver is exposed to the system call layer yet.
SYS_HANDLER(sys_cd_open_tray) {
  err_global_get() = kErrorUnimplemented;
  return nullptr;
}

SYS_HANDLER(sys_cd_eject_drive) {
  return sys_ret<Int32>(a1 ? kErrorUnimplemented : -kErrorInvalidData);
}

SYS_HANDLER(sys_cd_close_tray) {
  return sys_ret<Int32>(kErrorUnimplemented);
}

/////////////////////////////////////////////////////////////////////////////////////
// Registration
/////////////////////////////////////////////////////////////////////////////////////

namespace Ne::Kernel::SysCalls {
Void sys_install_file_calls() {
  sys_register("IoOpenFile", sys_io_open_file);
  sys_register("IoCloseFile", sys_io_close_file);
  sys_register("IoWriteFile", sys_io_write_file);
  sys_register("IoReadFile", sys_io_read_file);
  sys_register("IoReadFileII", sys_io_read_file_ii);
  sys_register("IoSeekFile", sys_io_seek_file);
  sys_register("IoTellFile", sys_io_tell_file);
  sys_register("IoRewindFile", sys_io_rewind_file);
  sys_register("IoCtrlFile", sys_io_ctrl_file);
  sys_register("IoMimeFile", sys_io_mime_file);
  sys_register("IoDimFile", sys_io_dim_file);

  sys_register("FsExists", sys_fs_exists);
  sys_register("FsCreateFile", sys_fs_create_file);
  sys_register("FsCreateDir", sys_fs_create_dir);
  sys_register("FsCreateAlias", sys_fs_create_alias);
  sys_register("FsCopy", sys_fs_copy);
  sys_register("FsMove", sys_fs_move);

  sys_register("IfsMount", sys_ifs_mount);
  sys_register("IfsUnmount", sys_ifs_unmount);
  sys_register("IfsIsMounted", sys_ifs_is_mounted);

  sys_register("DrvGetDefaultDriveLetter", sys_drv_get_default_drive_letter);
  sys_register("DrvGetDriveLetterFromPath", sys_drv_get_drive_letter_from_path);
  sys_register("DrvGetMountedDrive", sys_drv_get_mounted_drive);
  sys_register("DrvMountDrive", sys_drv_mount_drive);
  sys_register("DrvUnmountDrive", sys_drv_unmount_drive);

  sys_register("CdOpenTray", sys_cd_open_tray);
  sys_register("CdEjectDrive", sys_cd_eject_drive);
  sys_register("CdCloseTray", sys_cd_close_tray);
}
} // namespace Ne::Kernel::SysCalls

// EOF
