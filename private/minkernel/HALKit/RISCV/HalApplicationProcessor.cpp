// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026, Amlal El Mahrouss (amlal@nekernel.org)
// Licensed under the Apache License, Version 2.0 (see LICENSE file)
// Official repository: https://github.com/ne-app-eu/krnl

#include <HALKit/RISCV/AP.h>
#include <HALKit/RISCV/Processor.h>
#include <KernelKit/DebugOutput.h>

using namespace Ne::Kernel;

namespace Ne::Kernel {
namespace Detail {
  STATIC void mp_hang_fn(void) {
    while (YES);
  }

} // namespace Detail

/// @brief wakes up thread.
/// wakes up thread from hang.
void mp_wakeup_thread(HAL::StackFramePtr stack) {
  if (!stack) return;

  hal_set_pc_to_hart(reinterpret_cast<HAL_HARDWARE_THREAD*>(stack->R15),
                     reinterpret_cast<VoidPtr>(stack->IP));
}

/// @brief makes thread sleep.
/// hooks and hangs thread to prevent code from executing.
void mp_hang_thread(HAL::StackFramePtr stack) {
  if (!stack) return;

  hal_set_pc_to_hart(reinterpret_cast<HAL_HARDWARE_THREAD*>(stack->R15),
                     reinterpret_cast<VoidPtr>(Ne::Kernel::Detail::mp_hang_fn));
}

} // namespace Ne::Kernel
