// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026, Amlal El Mahrouss (amlal@nekernel.org)
// Licensed under the Apache License, Version 2.0 (see LICENSE file)
// Official repository: https://github.com/ne-app-eu/krnl

/// @file DiskImage+OpenHeFSKernel.cc
/// @brief Kernel side of the OpenHeFS image writer: runs the kernel's own OpenHeFS format and
/// checker, with the kernel services they use (heap, terminal, runtime checks, main drive) mapped
/// onto the DI_HEFS_IO the System side provides.

#include "DiskImage+OpenHeFS.h"

#include <FSKit/OpenHeFS.h>
#include <KernelKit/DebugOutput.h>
#include <KernelKit/HeapMgr.h>
#include <src/FS/OpenHeFS+Detail.h>

namespace {
const DI::OpenHeFS::DI_HEFS_IO* gIo = nullptr;

Ne::Kernel::Void di_io(Ne::Kernel::DriveTrait::DrivePacket& packet, bool write) {
  packet.fPacketGood = false;
  if (!gIo || gIo->sector == 0) return;

  const unsigned long long at = packet.fPacketLba * gIo->sector;

  if (packet.fPacketSize % gIo->sector != 0 || at > gIo->size ||
      packet.fPacketSize > gIo->size - at)
    return;

  packet.fPacketGood = write ? gIo->write(gIo->ctx, at, packet.fPacketContent, packet.fPacketSize)
                             : gIo->read(gIo->ctx, at, packet.fPacketContent, packet.fPacketSize);
}

Ne::Kernel::Void di_input(Ne::Kernel::DriveTrait::DrivePacket& packet) {
  di_io(packet, false);
}

Ne::Kernel::Void di_output(Ne::Kernel::DriveTrait::DrivePacket& packet) {
  di_io(packet, true);
}
} // namespace

namespace Ne::Kernel {
VoidPtr mm_alloc_ptr(SizeT sz, Bool, Bool, SizeT) {
  if (!gIo || sz == 0) return nullptr;

  VoidPtr ptr = gIo->alloc(sz);
  if (ptr) rt_set_memory(ptr, 0, sz);

  return ptr;
}

Int32 mm_free_ptr(VoidPtr ptr) {
  if (gIo && ptr) gIo->release(ptr);
  return 0;
}

TerminalDevice::~TerminalDevice() = default;

TerminalDevice TerminalDevice::The() {
  return TerminalDevice([](IDevice<const Char*>*, const Char*) {},
                        [](IDevice<const Char*>*, const Char*) {});
}

void ke_runtime_check(bool expr, const Char* file, const Char* line) {
  NE_UNUSED(file);
  NE_UNUSED(line);

  if (!expr && gIo) gIo->fatal("OpenHeFS: runtime check failed");
}

void ke_stop_runtime(const Int32& id, const Char* message) {
  NE_UNUSED(id);
  if (gIo) gIo->fatal(message ? message : "OpenHeFS: kernel stop");
}

Void io_construct_main_drive(DriveTrait& trait) {
  trait = DriveTrait{};
  if (!gIo) return;

  trait.fInput    = di_input;
  trait.fOutput   = di_output;
  trait.fSectorSz = gIo->sector;
  trait.fLbaStart = gIo->part_lba;
  trait.fLbaEnd   = gIo->size / gIo->sector;
  trait.fKind     = kMassStorageDrive;
}
} // namespace Ne::Kernel

/// @brief The kernel sources use new/delete (AsciiUtils); route them to the image's allocator
/// instead of pulling libstdc++ into the DLL.
void* operator new(__SIZE_TYPE__ sz) {
  return Ne::Kernel::mm_alloc_ptr(sz, true, false, 0);
}

void* operator new[](__SIZE_TYPE__ sz) {
  return Ne::Kernel::mm_alloc_ptr(sz, true, false, 0);
}

void operator delete(void* ptr) noexcept {
  Ne::Kernel::mm_free_ptr(ptr);
}

void operator delete[](void* ptr) noexcept {
  Ne::Kernel::mm_free_ptr(ptr);
}

void operator delete(void* ptr, __SIZE_TYPE__) noexcept {
  Ne::Kernel::mm_free_ptr(ptr);
}

void operator delete[](void* ptr, __SIZE_TYPE__) noexcept {
  Ne::Kernel::mm_free_ptr(ptr);
}

Ne::Kernel::SizeT drv_std_get_size() {
  return gIo ? gIo->size : 0;
}

Ne::Kernel::SizeT drv_std_get_sector_count() {
  return gIo && gIo->sector ? gIo->size / gIo->sector : 0;
}

long long DI::OpenHeFS::di_hefs_format(const DI_HEFS_IO& io, const char8_t* label) {
  using namespace Ne::Kernel;

  if (!io.read || !io.write || !io.alloc || !io.release || !io.fatal || io.sector == 0 ||
      io.part_lba * io.sector >= io.size || !label)
    return kErrorInvalidData;

  gIo = &io;

  DriveTrait drive;
  io_construct_main_drive(drive);

  long long result = 0;

  if (!HeFileSystemParser{}.Format(&drive, kOpenHeFSEncodingFlagsUTF8, label)) {
    result = err_global_get() != kErrorSuccess ? err_global_get() : kErrorDiskIsCorrupted;
  } else if (Detail::hefs_check_volume(&drive, nullptr, nullptr) != 0) {
    result = -1;
  }

  gIo = nullptr;
  return result;
}
