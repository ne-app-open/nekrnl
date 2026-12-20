// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026, Amlal El Mahrouss (amlal@nekernel.org)
// Licensed under the Apache License, Version 2.0 (see LICENSE file)
// Official repository: https://github.com/ne-app-eu/krnl

#include <SystemKit/Err.h>
#include <SystemKit/Syscall.h>
#include <SystemKit/System.h>
#include <SystemKit/Verify.h>
#include <cstddef>

using namespace System;

/// C++ RUNTIME SPECIFIC EXPORTS

IMPORT_C void* operator new(size_t i) noexcept
{
  if (!i) 
    ++i;

  /// NOTE: This means that no size limit is warranted.
  /// TODO: _cpprt_warrant_heap_size link symbol. (AMLALE)
  return MmCreateHeap(i, 0);
}

IMPORT_C void operator delete(void* p) noexcept { MmDestroyHeap(p); }

IMPORT_C void operator delete(void* p, unsigned long long) noexcept { ::operator delete(p); }

/// C++ SPECIFIC EXPORTS

IMPORT_C Char* StrFmt(const Char* fmt, ...) {
  if (!fmt || *fmt == 0) return const_cast<Char*>("(null)");
  PrintOut(nullptr, "%s", "Deprecated.");

  MUST_PASS(NO);

  return const_cast<Char*>("(null)");
}

// memmove-style copy
IMPORT_C VoidPtr MmCopyMemory(_Input VoidPtr dest, _Input VoidPtr src, _Input UInt64 len) {
  if (dest == src) return dest;
  // handles overlap, prefers 64-bit word copies when aligned
  if (!len || !dest || !src) return nullptr;

  auto s = static_cast<const UInt8*>(src);
  auto d = static_cast<UInt8*>(dest);

  if (d == s) return dest;

  // decide direction
  if (d > s && d < s + len) {
    const UInt8* rs = s + len;
    UInt8*       rd = d + len;

    // try 64-bit aligned backward copy
    if (len >= sizeof(UInt64) && (reinterpret_cast<UIntPtr>(rs) % sizeof(UInt64) == 0) &&
        (reinterpret_cast<UIntPtr>(rd) % sizeof(UInt64) == 0)) {
      auto rsw = reinterpret_cast<const UInt64*>(rs);
      auto rdw = reinterpret_cast<UInt64*>(rd);

      SizeT words = len / sizeof(UInt64);

      for (SizeT i = 0; i < words; ++i) {
        rdw[-1 - static_cast<SizeT>(i)] = rsw[-1 - static_cast<SizeT>(i)];
      }

      SizeT rem = len % sizeof(UInt64);
      for (SizeT i = 0; i < rem; ++i) {
        rd[-1 - i] = rs[-1 - i];
      }
    } else {
      // byte-wise backward
      for (SizeT i = 0; i < len; ++i) {
        rd[-1 - i] = rs[-1 - i];
      }
    }
  } else {
    // try 64-bit aligned forward copy
    if (len >= sizeof(UInt64) && (reinterpret_cast<UIntPtr>(s) % sizeof(UInt64) == 0) &&
        (reinterpret_cast<UIntPtr>(d) % sizeof(UInt64) == 0)) {
      auto  sw    = reinterpret_cast<const UInt64*>(s);
      auto  dw    = reinterpret_cast<UInt64*>(d);
      SizeT words = len / sizeof(UInt64);

      for (SizeT i = 0; i < words; ++i) {
        dw[i] = sw[i];
      }

      SizeT       rem    = len % sizeof(UInt64);
      const SizeT offset = words * sizeof(UInt64);
      for (SizeT i = 0; i < rem; ++i) {
        d[offset + i] = s[offset + i];
      }
    } else {
      for (SizeT i = 0; i < len; ++i) {
        d[i] = s[i];
      }
    }
  }

  return dest;
}

IMPORT_C SInt64 MmStrLen(const Char* in) {
  // strlen via pointer walk
  if (!in) return -kErrorInvalidData;
  if (!*in) return 0;

  const Char* p = in;
  while (*p) ++p;

  return static_cast<SInt64>(p - in);
}

IMPORT_C VoidPtr MmFillMemory(_Input VoidPtr dest, _Input UInt64 len, _Input UInt8 value) {
  if (!len || !dest) return nullptr;

  auto d = static_cast<UInt8*>(dest);

  if (len >= sizeof(UInt64) && (reinterpret_cast<UIntPtr>(d) % sizeof(UInt64)) == 0) {
    UInt64 pattern = static_cast<UInt64>(value);
    pattern |= (pattern << 8);
    pattern |= (pattern << 16);
    pattern |= (pattern << 32);

    auto  dw    = reinterpret_cast<UInt64*>(d);
    SizeT words = len / sizeof(UInt64);

    for (SizeT i = 0; i < words; ++i) {
      dw[i] = pattern;
    }

    SizeT       rem    = len % sizeof(UInt64);
    const SizeT offset = words * sizeof(UInt64);
    for (SizeT i = 0; i < rem; ++i) {
      d[offset + i] = value;
    }
  } else {
    for (SizeT i = 0; i < len; ++i) d[i] = value;
  }

  return dest;
}

/// @brief Write data to a file ref
/// @param file_desc the file descriptor.
/// @param out_data the data to write.
/// @param sz_data the size of the data to write.
/// @return the number of bytes written.
IMPORT_C UInt32 IoWriteFile(_Input Ref file_desc, _Output VoidPtr out_data, UInt64 sz_data) {
  if (!out_data) return kErrorInvalidData;

  return *(UInt32*) nesys_syscall_arg_4(SYSCALL_HASH("IoWriteFile"), file_desc, out_data, &sz_data);
}

/// @brief Read data from a file.
/// @param file_desc the file descriptor.
/// @param out_data the data to read.
/// @param sz_data the size of the data to read.
IMPORT_C UInt32 IoReadFile(_Input Ref file_desc, _Output VoidPtr* out_data, UInt64 sz_data) {
  if (!out_data) return kErrorInvalidData;

  return *(UInt32*) nesys_syscall_arg_4(SYSCALL_HASH("IoReadFile"), file_desc, out_data, &sz_data);
}

/// @brief Read data from a file.
/// @param file_desc the file descriptor.
/// @param out_data the data to read.
/// @param sz_data the size of the data to read.
IMPORT_C UInt32 IoReadFileII(_Input Ref file_desc, _Output VoidPtr out_data, UInt64 sz_data) {
  return *(UInt32*) nesys_syscall_arg_4(SYSCALL_HASH("IoReadFileII"), file_desc, out_data,
                                        &sz_data);
}

IMPORT_C Ref IoOpenFile(_Input const Char* path, _Input const Char* drv_letter) {
  return static_cast<Ref>(nesys_syscall_arg_3(SYSCALL_HASH("IoOpenFile"),
                                              Verify::sys_safe_cast<Char, Void>(path),
                                              Verify::sys_safe_cast<Char, Void>(drv_letter)));
}

IMPORT_C Void IoCloseFile(_Input Ref desc) {
  nesys_syscall_arg_2(SYSCALL_HASH("IoCloseFile"), static_cast<VoidPtr>(desc));
}

IMPORT_C UInt64 IoSeekFile(_Input Ref desc, _Input UInt64 off) {
  auto ret_ptr = nesys_syscall_arg_3(SYSCALL_HASH("IoSeekFile"), static_cast<VoidPtr>(desc),
                                     reinterpret_cast<VoidPtr>(&off));

  if (!ret_ptr) return kNeNPos;

  auto ret = static_cast<volatile UInt64*>(ret_ptr);

  UInt64 result = *ret;
  MUST_PASS(result != kNeNPos);

  return result;
}

IMPORT_C UInt64 IoTellFile(_Input Ref desc) {
  auto ret_ptr = nesys_syscall_arg_2(SYSCALL_HASH("IoTellFile"), static_cast<VoidPtr>(desc));

  if (!ret_ptr) return kNeNPos;

  auto ret = static_cast<volatile UInt64*>(ret_ptr);
  return *ret;
}

IMPORT_C SInt32 PrintRelease(_Input IORef buf) {
  SInt32* ret = static_cast<SInt32*>(
      nesys_syscall_arg_2(SYSCALL_HASH("PrintRelease"), static_cast<VoidPtr>(buf)));

  if (!ret) return -kErrorInvalidData;

  return static_cast<SInt32>(*ret);
}

IMPORT_C IORef PrintCreate(Void) {
  return static_cast<IORef>(nesys_syscall_arg_1(SYSCALL_HASH("PrintCreate")));
}

IMPORT_C VoidPtr MmCreateHeap(UInt64 initial_size, UInt32 max_size) {
  return static_cast<VoidPtr>(nesys_syscall_arg_3(SYSCALL_HASH("MmCreateHeap"),
                                                  reinterpret_cast<VoidPtr>(&initial_size),
                                                  reinterpret_cast<VoidPtr>(&max_size)));
}

IMPORT_C SInt32 MmDestroyHeap(VoidPtr heap) {
  auto ret = nesys_syscall_arg_2(SYSCALL_HASH("MmDestroyHeap"), static_cast<VoidPtr>(heap));
  return *static_cast<SInt32*>(ret);
}

IMPORT_C SInt32 PrintIn(_Input IORef desc, const Char* fmt, ...) {
  va_list args;
  va_start(args, fmt);

  auto buf = StrFmt(fmt, args);

  va_end(args);

  // if truncated, `needed` >= kBufferSz; we still send truncated buffer
  auto ret_ptr = nesys_syscall_arg_3(SYSCALL_HASH("PrintIn"), static_cast<VoidPtr>(desc),
                                     Verify::sys_safe_cast<Char, Void>(buf));

  if (!ret_ptr) return -kErrorInvalidData;

  auto ret = static_cast<const volatile SInt32*>(ret_ptr);

  return *ret;
}

IMPORT_C IORef PrintGet(const Char* path) {
  return static_cast<IORef>(
      nesys_syscall_arg_2(SYSCALL_HASH("PrintGet"), Verify::sys_safe_cast<Char, Void>(path)));
}

IMPORT_C ErrRef ErrGetLastError(Void) {
  return *static_cast<ErrRef*>(nesys_syscall_arg_1(SYSCALL_HASH("ErrGetLastError")));
}

IMPORT_C SInt32 PrintOut(_Input IORef desc, const Char* fmt, ...) {
  va_list args;
  va_start(args, fmt);

  auto buf = StrFmt(fmt, args);

  va_end(args);

  // if truncated, `needed` >= kBufferSz; we still send truncated buffer
  auto ret_ptr = nesys_syscall_arg_3(SYSCALL_HASH("PrintOut"), static_cast<VoidPtr>(desc),
                                     Verify::sys_safe_cast<Char, Void>(buf));

  if (!ret_ptr) return -kErrorInvalidData;

  auto ret = static_cast<const volatile SInt32*>(ret_ptr);

  return *ret;
}

IMPORT_C UInt64 PrintSize(IORef ref) {
  return *static_cast<UInt64*>(nesys_syscall_arg_2(SYSCALL_HASH("PrintSize"), ref));
}

IMPORT_C SInt32 ThrJoinThread(ThreadRef ref) {
  if (auto ret = nesys_syscall_arg_2(nesys_hash_64("ThrJoinThread"), (VoidPtr) &ref); ret)
    return *(SInt32*) ret;

  return -kErrorInvalidData;
}

IMPORT_C ThreadRef ThrCurrentThread(Void) {
  if (auto ret = nesys_syscall_arg_1(nesys_hash_64("ThrCurrentThread")); ret)
    return (ThreadRef) ret;

  return nullptr;
}

IMPORT_C SInt32 ThrYieldThread(ThreadRef ref) {
  if (auto ret = nesys_syscall_arg_2(nesys_hash_64("ThrYieldThread"), (VoidPtr) &ref); ret)
    return *(SInt32*) ret;

  return -kErrorInvalidData;
}

IMPORT_C SInt32 ThrDetachThread(ThreadRef ref) {
  if (auto ret = nesys_syscall_arg_2(nesys_hash_64("ThrDetachThread"), (VoidPtr) &ref); ret)
    return *(SInt32*) ret;

  return -kErrorInvalidData;
}

IMPORT_C UIntPtr RtlSpawnProcess(const Char* process_path, UInt32 argc, Char** argv, Char** envp,
                                 UInt32 envp_len) {
  if (!process_path) return 0;
  if (!*process_path) return 0;

  if (argv) {
    if (!argc) return 0;
  }

  if (envp) {
    if (!envp_len) return 0;
  }

  UIntPtr return_pid = 0;

  return_pid = *(UIntPtr*) nesys_syscall_arg_4(nesys_hash_64("RtlSpawnProcess"),
                                               (VoidPtr) process_path, argv, envp);

  MUST_PASS(return_pid != 0);

  return return_pid;
}

IMPORT_C Void RtlExitCurrentProcess(Void) {
  nesys_syscall_arg_1(SYSCALL_HASH("RtlExitCurrentProcess"));
}

IMPORT_C SInt32 ThrExitCurrentThread(SInt32 ex) {
  if (auto ret = nesys_syscall_arg_2(SYSCALL_HASH("ThrExitCurrentThread"), (VoidPtr) &ex); ret)
    return *(SInt32*) ret;

  return -kErrorInvalidData;
}

IMPORT_C SInt32 ThrExitMainThread(SInt32 exit_code) {
  nesys_syscall_arg_2(SYSCALL_HASH("ThrExitMainThread"),
                      reinterpret_cast<VoidPtr>(static_cast<UIntPtr>(exit_code)));

  return exit_code;
}

IMPORT_C SemaphoreRef SemCreate(UInt32 initial_count, UInt32 max_count, const Char* name) {
  if (auto ret = nesys_syscall_arg_4(SYSCALL_HASH("SemCreate"), &initial_count, &max_count,
                                     (VoidPtr) name);
      ret)
    return (SemaphoreRef) ret;

  return nullptr;
}

IMPORT_C SInt32 SemClose(SemaphoreRef sem) {
  if (auto ret = nesys_syscall_arg_2(SYSCALL_HASH("SemClose"), sem); ret) return *(SInt32*) ret;

  return -kErrorInvalidData;
}

IMPORT_C Bool RtlExitProcess(UIntPtr handle, UIntPtr exit_code) {
  if (!handle) return NO;

  auto ret = nesys_syscall_arg_3(SYSCALL_HASH("RtlExitProcess"), reinterpret_cast<VoidPtr>(handle),
                                 reinterpret_cast<VoidPtr>(&exit_code));

  if (!ret) return NO;
  return *static_cast<const volatile Bool*>(ret);
}

/// ------------------------------------------------------------------------------------------ ///
/// @brief Syscall result helpers.
/// ------------------------------------------------------------------------------------------ ///

namespace {
inline SInt32 nesys_ret_sint32(VoidPtr ret) {
  if (!ret) return -kErrorInvalidData;
  return *static_cast<const volatile SInt32*>(ret);
}

inline BOOL nesys_ret_bool(VoidPtr ret) {
  if (!ret) return NO;
  return *static_cast<const volatile BOOL*>(ret);
}

inline Bool nesys_is_drive_letter(Char letter) {
  return (letter >= 'A' && letter <= 'Z') || (letter >= 'a' && letter <= 'z');
}
} // namespace

/// ------------------------------------------------------------------------------------------ ///
/// @brief Memory and string API.
/// ------------------------------------------------------------------------------------------ ///

/// @note memcmp-style compare, returns the difference of the first mismatching byte.
IMPORT_C SInt64 MmCmpMemory(_Input VoidPtr dest, _Input VoidPtr src, _Input UInt64 len) {
  if (dest == src || !len) return 0;
  if (!dest || !src) return -kErrorInvalidData;

  auto d = static_cast<const UInt8*>(dest);
  auto s = static_cast<const UInt8*>(src);

  for (UInt64 i = 0; i < len; ++i) {
    if (d[i] != s[i]) return static_cast<SInt64>(d[i]) - static_cast<SInt64>(s[i]);
  }

  return 0;
}

/// @note strcmp-style compare, a nullptr string sorts before any other string.
IMPORT_C SInt64 MmStrCmp(_Input const Char* dest, _Input const Char* src) {
  if (dest == src) return 0;
  if (!dest) return -1;
  if (!src) return 1;

  auto d = reinterpret_cast<const UInt8*>(dest);
  auto s = reinterpret_cast<const UInt8*>(src);

  while (*d && *d == *s) {
    ++d;
    ++s;
  }

  return static_cast<SInt64>(*d) - static_cast<SInt64>(*s);
}

/// @note strtoull-style conversion, base 0 detects 0x (16), 0b (2) and 0 (8) prefixes.
IMPORT_C UInt64 StrMathToNumber(const Char* in, const Char** endp, const SInt16 base) {
  if (endp) *endp = in;
  if (!in) return 0;
  if (base != 0 && (base < 2 || base > 36)) return 0;

  const Char* p = in;
  while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') ++p;

  SInt16 radix = base;

  if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X') && (radix == 0 || radix == 16)) {
    radix = 16;
    p += 2;
  } else if (p[0] == '0' && (p[1] == 'b' || p[1] == 'B') && (radix == 0 || radix == 2)) {
    radix = 2;
    p += 2;
  } else if (radix == 0) {
    radix = (p[0] == '0') ? 8 : 10;
  }

  UInt64      result = 0;
  const Char* start  = p;

  for (;; ++p) {
    SInt16 digit = -1;

    if (*p >= '0' && *p <= '9')
      digit = *p - '0';
    else if (*p >= 'a' && *p <= 'z')
      digit = *p - 'a' + 10;
    else if (*p >= 'A' && *p <= 'Z')
      digit = *p - 'A' + 10;

    if (digit < 0 || digit >= radix) break;

    result = result * static_cast<UInt64>(radix) + static_cast<UInt64>(digit);
  }

  if (endp && p != start) *endp = p;

  return result;
}

IMPORT_C SInt32 MmSetHeapFlags(_Input VoidPtr heap, _Input UInt32 flags) {
  if (!heap) return -kErrorInvalidData;

  return nesys_ret_sint32(nesys_syscall_arg_3(SYSCALL_HASH("MmSetHeapFlags"), heap,
                                            reinterpret_cast<VoidPtr>(&flags)));
}

IMPORT_C UInt32 MmGetHeapFlags(_Input VoidPtr heap) {
  if (!heap) return 0;

  if (auto ret = nesys_syscall_arg_2(SYSCALL_HASH("MmGetHeapFlags"), heap); ret)
    return *static_cast<const volatile UInt32*>(ret);

  return 0;
}

IMPORT_C UInt32 MmFillCRC32Heap(_Input VoidPtr heap) {
  if (!heap) return 0;

  if (auto ret = nesys_syscall_arg_2(SYSCALL_HASH("MmFillCRC32Heap"), heap); ret)
    return *static_cast<const volatile UInt32*>(ret);

  return 0;
}

/// ------------------------------------------------------------------------------------------ ///
/// @brief File I/O API.
/// ------------------------------------------------------------------------------------------ ///

IMPORT_C SInt32 IoCtrlFile(_Input Ref file_desc, _Input UInt32 ioctl_code, _Input VoidPtr in_data,
                           _Output VoidPtr out_data) {
  if (!file_desc) return -kErrorInvalidData;

  UInt32 code = ioctl_code;

  VoidPtr args[3] = {reinterpret_cast<VoidPtr>(&code), in_data, out_data};

  return nesys_ret_sint32(nesys_syscall_arg_3(SYSCALL_HASH("IoCtrlFile"),
                                            static_cast<VoidPtr>(file_desc),
                                            reinterpret_cast<VoidPtr>(args)));
}

IMPORT_C const Char* IoMimeFile(_Input Ref file_desc) {
  if (!file_desc) return nullptr;

  return static_cast<const Char*>(
      nesys_syscall_arg_2(SYSCALL_HASH("IoMimeFile"), static_cast<VoidPtr>(file_desc)));
}

IMPORT_C const Char* IoDimFile(_Input Ref dir_desc) {
  if (!dir_desc) return nullptr;

  return static_cast<const Char*>(
      nesys_syscall_arg_2(SYSCALL_HASH("IoDimFile"), static_cast<VoidPtr>(dir_desc)));
}

IMPORT_C UInt64 IoRewindFile(_Input Ref file_desc) {
  if (!file_desc) return kNeNPos;

  auto ret_ptr =
      nesys_syscall_arg_2(SYSCALL_HASH("IoRewindFile"), static_cast<VoidPtr>(file_desc));

  if (!ret_ptr) return kNeNPos;

  return *static_cast<const volatile UInt64*>(ret_ptr);
}

/// ------------------------------------------------------------------------------------------ ///
/// @brief Process and thread API.
/// ------------------------------------------------------------------------------------------ ///

IMPORT_C UInt32 RtlSpawnIB(UIntPtr process_id) {
  if (!process_id) return kErrorInvalidData;

  if (auto ret = nesys_syscall_arg_2(SYSCALL_HASH("RtlSpawnIB"),
                                    reinterpret_cast<VoidPtr>(&process_id));
      ret)
    return *static_cast<const volatile UInt32*>(ret);

  return kErrorInvalidData;
}

IMPORT_C ThreadRef ThrCreateThread(const Char* thread_name, ThrProcKind procedure,
                                   SInt32 argument_count, VoidPtr args, SInt32 flags) {
  if (!procedure || argument_count < 0) return nullptr;

  VoidPtr params[3] = {reinterpret_cast<VoidPtr>(&argument_count), args,
                       reinterpret_cast<VoidPtr>(&flags)};

  return static_cast<ThreadRef>(
      nesys_syscall_arg_4(SYSCALL_HASH("ThrCreateThread"), const_cast<Char*>(thread_name),
                         reinterpret_cast<VoidPtr>(procedure), reinterpret_cast<VoidPtr>(params)));
}

IMPORT_C SInt32 ThrExitThread(_Input ThreadRef thread, _Input SInt32 exit_code) {
  if (!thread) return -kErrorInvalidData;

  return nesys_ret_sint32(nesys_syscall_arg_3(SYSCALL_HASH("ThrExitThread"),
                                            static_cast<VoidPtr>(thread),
                                            reinterpret_cast<VoidPtr>(&exit_code)));
}

/// ------------------------------------------------------------------------------------------ ///
/// @brief Drive management API.
/// ------------------------------------------------------------------------------------------ ///

IMPORT_C Char* DrvGetDefaultDriveLetter(Void) {
  return static_cast<Char*>(nesys_syscall_arg_1(SYSCALL_HASH("DrvGetDefaultDriveLetter")));
}

IMPORT_C Char* DrvGetDriveLetterFromPath(_Input const Char* path) {
  if (!path || !*path) return nullptr;

  return static_cast<Char*>(nesys_syscall_arg_2(SYSCALL_HASH("DrvGetDriveLetterFromPath"),
                                               const_cast<Char*>(path)));
}

IMPORT_C Ref DrvGetMountedDrive(_Input Char letter) {
  if (!nesys_is_drive_letter(letter)) return nullptr;

  return static_cast<Ref>(nesys_syscall_arg_2(SYSCALL_HASH("DrvGetMountedDrive"),
                                             reinterpret_cast<VoidPtr>(&letter)));
}

IMPORT_C Void DrvMountDrive(_Input const Char* path, _Input const Char* letter) {
  if (!path || !letter || !nesys_is_drive_letter(*letter)) return;

  nesys_syscall_arg_3(SYSCALL_HASH("DrvMountDrive"), const_cast<Char*>(path),
                     const_cast<Char*>(letter));
}

IMPORT_C Void DrvUnmountDrive(_Input Char letter) {
  if (!nesys_is_drive_letter(letter)) return;

  nesys_syscall_arg_2(SYSCALL_HASH("DrvUnmountDrive"), reinterpret_cast<VoidPtr>(&letter));
}

/// ------------------------------------------------------------------------------------------ ///
/// @brief Event API.
/// ------------------------------------------------------------------------------------------ ///

IMPORT_C Void EvtAddListener(_Input const Char* event_name, _Input Ref listener) {
  if (!event_name || !*event_name || !listener) return;

  nesys_syscall_arg_3(SYSCALL_HASH("EvtAddListener"), const_cast<Char*>(event_name),
                     static_cast<VoidPtr>(listener));
}

IMPORT_C Void EvtRemoveListener(_Input const Char* event_name, _Input Ref listener) {
  if (!event_name || !*event_name || !listener) return;

  nesys_syscall_arg_3(SYSCALL_HASH("EvtRemoveListener"), const_cast<Char*>(event_name),
                     static_cast<VoidPtr>(listener));
}

IMPORT_C VoidPtr EvtDispatchEvent(_Input const Char* event_name, _Input VoidPtr event_data) {
  if (!event_name || !*event_name) return nullptr;

  return nesys_syscall_arg_3(SYSCALL_HASH("EvtDispatchEvent"), const_cast<Char*>(event_name),
                            event_data);
}

/// ------------------------------------------------------------------------------------------ ///
/// @brief CD-ROM API.
/// ------------------------------------------------------------------------------------------ ///

IMPORT_C IORef CdOpenTray(Void) {
  return static_cast<IORef>(nesys_syscall_arg_1(SYSCALL_HASH("CdOpenTray")));
}

IMPORT_C SInt32 CdEjectDrive(_Input IORef cdrom) {
  if (!cdrom) return -kErrorInvalidData;

  return nesys_ret_sint32(
      nesys_syscall_arg_2(SYSCALL_HASH("CdEjectDrive"), static_cast<VoidPtr>(cdrom)));
}

IMPORT_C SInt32 CdCloseTray(Void) {
  return nesys_ret_sint32(nesys_syscall_arg_1(SYSCALL_HASH("CdCloseTray")));
}

/// ------------------------------------------------------------------------------------------ ///
/// @brief Scheduler/Debug API.
/// ------------------------------------------------------------------------------------------ ///

IMPORT_C SInt32 SchedSetAffinity(_Input ProcessRef pid, SInt32 req, _Input AffinityRef* affinity) {
  if (!pid || !affinity) return -kErrorInvalidData;

  return nesys_ret_sint32(nesys_syscall_arg_4(
      SYSCALL_HASH("SchedSetAffinity"), reinterpret_cast<VoidPtr>(&pid),
      reinterpret_cast<VoidPtr>(&req), reinterpret_cast<VoidPtr>(affinity)));
}

IMPORT_C SInt32 SchedGetAffinity(_Input ProcessRef pid, _InOut AffinityRef* affinity) {
  if (!pid || !affinity) return -kErrorInvalidData;

  return nesys_ret_sint32(nesys_syscall_arg_3(SYSCALL_HASH("SchedGetAffinity"),
                                            reinterpret_cast<VoidPtr>(&pid),
                                            reinterpret_cast<VoidPtr>(affinity)));
}

IMPORT_C SInt32 SchedFireSignal(_Input ProcessRef pid, SInt32 signal) {
  if (!pid) return -kErrorInvalidData;

  return nesys_ret_sint32(nesys_syscall_arg_3(SYSCALL_HASH("SchedFireSignal"),
                                            reinterpret_cast<VoidPtr>(&pid),
                                            reinterpret_cast<VoidPtr>(&signal)));
}

IMPORT_C SInt32 SchedReadMemory(_Input ProcessRef pid, SInt32 address, SInt32 size) {
  if (!pid || size <= 0) return -kErrorInvalidData;

  return nesys_ret_sint32(nesys_syscall_arg_4(
      SYSCALL_HASH("SchedReadMemory"), reinterpret_cast<VoidPtr>(&pid),
      reinterpret_cast<VoidPtr>(&address), reinterpret_cast<VoidPtr>(&size)));
}

IMPORT_C SInt32 SchedWriteMemory(_Input ProcessRef pid, SInt32 address, SInt32 value) {
  if (!pid) return -kErrorInvalidData;

  return nesys_ret_sint32(nesys_syscall_arg_4(
      SYSCALL_HASH("SchedWriteMemory"), reinterpret_cast<VoidPtr>(&pid),
      reinterpret_cast<VoidPtr>(&address), reinterpret_cast<VoidPtr>(&value)));
}

IMPORT_C UIntPtr SchedGetCurrentProcessID(Void) {
  if (auto ret = nesys_syscall_arg_1(SYSCALL_HASH("SchedGetCurrentProcessID")); ret)
    return *static_cast<const volatile UIntPtr*>(ret);

  return 0;
}

/// ------------------------------------------------------------------------------------------ ///
/// @brief Filesystem API.
/// ------------------------------------------------------------------------------------------ ///

IMPORT_C BOOL FsCopy(const Char* path, const Char* dst) {
  if (!path || !*path || !dst || !*dst) return NO;

  return nesys_ret_bool(nesys_syscall_arg_3(SYSCALL_HASH("FsCopy"), const_cast<Char*>(path),
                                          const_cast<Char*>(dst)));
}

IMPORT_C BOOL FsMove(const Char* path, const Char* dst) {
  if (!path || !*path || !dst || !*dst) return NO;

  return nesys_ret_bool(nesys_syscall_arg_3(SYSCALL_HASH("FsMove"), const_cast<Char*>(path),
                                          const_cast<Char*>(dst)));
}

IMPORT_C BOOL FsExists(const Char* path) {
  if (!path || !*path) return NO;

  return nesys_ret_bool(nesys_syscall_arg_2(SYSCALL_HASH("FsExists"), const_cast<Char*>(path)));
}

IMPORT_C BOOL FsCreateDir(const Char* path) {
  if (!path || !*path) return NO;

  return nesys_ret_bool(
      nesys_syscall_arg_2(SYSCALL_HASH("FsCreateDir"), const_cast<Char*>(path)));
}

IMPORT_C BOOL FsCreateFile(const Char* path) {
  if (!path || !*path) return NO;

  return nesys_ret_bool(
      nesys_syscall_arg_2(SYSCALL_HASH("FsCreateFile"), const_cast<Char*>(path)));
}

IMPORT_C BOOL FsCreateAlias(const Char* path, const Char* from) {
  if (!path || !*path || !from || !*from) return NO;

  return nesys_ret_bool(nesys_syscall_arg_3(SYSCALL_HASH("FsCreateAlias"),
                                          const_cast<Char*>(path), const_cast<Char*>(from)));
}

/// ------------------------------------------------------------------------------------------ ///
/// @brief Installable filesystem API.
/// ------------------------------------------------------------------------------------------ ///

IMPORT_C BOOL IfsMount(const Char* path, const Char* drive_letter) {
  if (!path || !*path || !drive_letter || !nesys_is_drive_letter(*drive_letter)) return NO;

  return nesys_ret_bool(nesys_syscall_arg_3(SYSCALL_HASH("IfsMount"), const_cast<Char*>(path),
                                          const_cast<Char*>(drive_letter)));
}

IMPORT_C BOOL IfsUnmount(const Char* drive_letter) {
  if (!drive_letter || !nesys_is_drive_letter(*drive_letter)) return NO;

  return nesys_ret_bool(
      nesys_syscall_arg_2(SYSCALL_HASH("IfsUnmount"), const_cast<Char*>(drive_letter)));
}

IMPORT_C BOOL IfsIsMounted(const Char* drive_letter) {
  if (!drive_letter || !nesys_is_drive_letter(*drive_letter)) return NO;

  return nesys_ret_bool(
      nesys_syscall_arg_2(SYSCALL_HASH("IfsIsMounted"), const_cast<Char*>(drive_letter)));
}

/// ------------------------------------------------------------------------------------------ ///
/// @brief Semaphore API.
/// ------------------------------------------------------------------------------------------ ///

IMPORT_C SInt32 SemWait(_Input SemaphoreRef sem) {
  if (!sem) return -kErrorInvalidData;

  return nesys_ret_sint32(nesys_syscall_arg_2(SYSCALL_HASH("SemWait"), sem));
}

/// ------------------------------------------------------------------------------------------ ///
/// @brief User API.
/// ------------------------------------------------------------------------------------------ ///

/// ------------------------------------------------------------------------------------------ ///
/// @brief User, dynamic loader and power API.
/// ------------------------------------------------------------------------------------------ ///

IMPORT_C Bool UserIsOfAdultAge(SInt32 uid) {
  if (auto ret = nesys_syscall_arg_2(SYSCALL_HASH("UserIsOfAdultAge"), (VoidPtr) &uid); ret)
    return *(SInt32*) ret == kAccountAdult;

  return NO;
}

IMPORT_C SInt32 UserGetAccountAgeType(_Input SInt32 uid) {
  if (auto ret = nesys_syscall_arg_2(SYSCALL_HASH("UserGetAccountAgeType"), (VoidPtr) &uid); ret)
    return *(SInt32*) ret;

  return -kErrorInvalidData;
}

IMPORT_C UInt32 LdrCloseDylibHandle(Ref* handle) {
  if (auto ret = nesys_syscall_arg_2(SYSCALL_HASH("LdrCloseDylibHandle"), (VoidPtr) &handle);
      ret)
    return *(SInt32*) ret;

  return -kErrorInvalidData;
}

IMPORT_C Ref LdrOpenDylibHandle(_Input const Char* path, _Input const Char* drive_letter) {
  if (auto ret = nesys_syscall_arg_3(SYSCALL_HASH("LdrOpenDylibHandle"), (VoidPtr) &path,
                                    (VoidPtr) &drive_letter);
      ret)
    return *(Ref*) ret;

  return nullptr;
}

IMPORT_C VoidPtr LdrGetDylibSymbolFromHandle(_Input const Char* symbol, _Input Ref dll_handle) {
  if (auto ret = nesys_syscall_arg_3(SYSCALL_HASH("LdrGetDylibSymbolFromHandle"),
                                    (VoidPtr) &symbol, (VoidPtr) &dll_handle);
      ret)
    return *(VoidPtr*) ret;

  return nullptr;
}

IMPORT_C SInt32 PwrReadCode(_Output SInt32) {
  return -kErrorInvalidData;
}

IMPORT_C SInt32 PwrSendCode(_Output SInt32) {
  return -kErrorInvalidData;
}

// END
