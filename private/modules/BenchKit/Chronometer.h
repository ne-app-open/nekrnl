/* ========================================

SPDX-License-Identifier: Apache-2.0
Copyright (C) 2025, Amlal El Mahrouss, licensed under the Apache 2.0 license.

======================================== */

#ifndef BENCHKIT_CHRONO_H
#define BENCHKIT_CHRONO_H

#include <CompilerKit/CompilerKit.h>
#include <NeKit/Config.h>

/// @author Amlal El Mahrouss
/// @brief BenchKit Chrono contract.

#define BENCHKIT_INTERFACE : public ::Ne::Kernel::ChronoInterface

namespace Ne::Kernel {
class ChronoInterface;

/// @brief a Chronometer interface used for benchmarking.
class ChronoInterface {
 public:
  ChronoInterface()          = default;
  virtual ~ChronoInterface() = default;

  NE_COPY_DEFAULT(ChronoInterface)

  virtual Void   Start()                = 0;
  virtual Void   Stop()                 = 0;
  virtual Void   Reset()                = 0;
  virtual UInt64 GetElapsedTime() const = 0;
};
}  // namespace Ne::Kernel

namespace BenchKit {
using namespace Ne::Kernel;
}

#endif  // BENCHKIT_CHRONO_H
