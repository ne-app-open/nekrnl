// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026, Amlal El Mahrouss (amlal@nekernel.org)
// Licensed under the Apache License, Version 2.0 (see LICENSE file)
// Official repository: https://github.com/ne-app-eu/krnl

#include "hefs_host.hpp"

#include <FSKit/OpenHeFS.h>
#include <KernelKit/DebugOutput.h>
#include <KernelKit/HeapMgr.h>
#include <KernelKit/UserProcessScheduler.h>

#include <cstdio>
#include <cstdlib>

namespace {
hefs_host::Backing gBacking;
bool               gVerbose = false;

Ne::Kernel::Void host_io(Ne::Kernel::DriveTrait::DrivePacket& packet, bool write) {
  const std::uint64_t at = packet.fPacketLba * gBacking.sector;

  packet.fPacketGood = false;

  if (packet.fPacketSize % gBacking.sector != 0 || at > gBacking.size ||
      packet.fPacketSize > gBacking.size - at)
    return;

  hefs_host::IoFn fn = write ? gBacking.write : gBacking.read;
  if (!fn) return;

  packet.fPacketGood = fn(gBacking.ctx, at, packet.fPacketContent, packet.fPacketSize);
}

Ne::Kernel::Void host_input(Ne::Kernel::DriveTrait::DrivePacket& packet) {
  host_io(packet, false);
}

Ne::Kernel::Void host_output(Ne::Kernel::DriveTrait::DrivePacket& packet) {
  host_io(packet, true);
}
} // namespace

namespace hefs_host {
void attach(const Backing& backing) {
  gBacking = backing;
}

void set_verbose(bool on) {
  gVerbose = on;
}
} // namespace hefs_host

namespace Ne::Kernel {
VoidPtr mm_alloc_ptr(SizeT sz, Bool, Bool, SizeT) {
  return std::calloc(1, sz);
}

Int32 mm_free_ptr(VoidPtr ptr) {
  std::free(ptr);
  return 0;
}

TerminalDevice::~TerminalDevice() = default;

TerminalDevice TerminalDevice::The() {
  return TerminalDevice(
      [](IDevice<const Char*>*, const Char* text) {
        if (gVerbose && text) std::fputs(text, stderr);
      },
      [](IDevice<const Char*>*, const Char*) {});
}

void ke_runtime_check(bool expr, const Char* file, const Char* line) {
  if (expr) return;
  std::fprintf(stderr, "anfs: runtime check failed: %s:%s\n", file, line);
  std::abort();
}

void ke_stop_runtime(const Int32& id, const Char* message) {
  std::fprintf(stderr, "anfs: kernel stop %d: %s\n", id, message ? message : "");
  std::abort();
}

/// @note IFilesystemMgr's default GetInfo/ReadDir/ReadLink reference the per-process error code.
/// HeFileSystemMgr overrides all three, so these are never reached on a host; they stop loudly
/// rather than invent a process.
[[noreturn]] static void hefs_host_no_scheduler() {
  std::fprintf(stderr, "openhefs: the process scheduler is not available on a host\n");
  std::abort();
}

UserProcessScheduler& UserProcessScheduler::The() {
  hefs_host_no_scheduler();
}

UserProcess& UserProcessScheduler::TheCurrentProcess() {
  hefs_host_no_scheduler();
}

KPCError& UserProcess::GetLocalCode() {
  hefs_host_no_scheduler();
}

Void io_construct_main_drive(DriveTrait& trait) {
  trait           = DriveTrait{};
  trait.fInput    = host_input;
  trait.fOutput   = host_output;
  trait.fSectorSz = gBacking.sector;
  trait.fLbaStart = gBacking.part_lba;
  trait.fLbaEnd   = gBacking.size / gBacking.sector;
  trait.fKind     = kMassStorageDrive;

  trait.fPacket.fPacketReadOnly = gBacking.write == nullptr;
}
} // namespace Ne::Kernel

Ne::Kernel::SizeT drv_std_get_size() {
  return gBacking.size;
}

Ne::Kernel::SizeT drv_std_get_sector_count() {
  return gBacking.sector ? gBacking.size / gBacking.sector : 0;
}
