// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026, Amlal El Mahrouss (amlal@nekernel.org)
// Licensed under the Apache License, Version 2.0 (see LICENSE file)
// Official repository: https://github.com/ne-app-eu/krnl

#ifndef KERNELKIT_BINARYMUTEX_H
#define KERNELKIT_BINARYMUTEX_H

#include <CompilerKit/CompilerKit.h>
#include <KernelKit/CoreProcessScheduler.h>
#include <KernelKit/Timer.h>
#include <NeKit/Config.h>

namespace Ne::Kernel {
class UserProcess;

/// @brief Access control class, which locks a task until one is done.
/// Implements priority inheritance to prevent priority inversion.
class BinaryMutex final {
public:
  using LockedPtr = UserProcess*;

  explicit BinaryMutex() = default;
  ~BinaryMutex()         = default;

public:
  bool IsLocked() const;
  bool Unlock();

public:
  BOOL WaitForProcess(const UInt32& sec);

public:
  bool Lock(LockedPtr process);
  bool LockAndWait(LockedPtr process, ITimer* timer);

public:
  NE_COPY_DEFAULT(BinaryMutex)

private:
  LockedPtr    fLockingProcess{nullptr};
  AffinityKind fOwnerOriginalAffinity{AffinityKind::kInvalid}; // for priority inheritance
};
} // namespace Ne::Kernel

#endif
