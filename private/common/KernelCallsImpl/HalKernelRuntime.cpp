// SPDX-License-Identifier: Apache-2.0
// Copyright 2026, Ne.app.
// Licensed under the Apache License, Version 2.0 (see LICENSE file)
// Official repository: https://github.com/ne-app-open/nekrnl

#include <NeKit/NeKit.h>

#ifndef IMPORT_C
#define IMPORT_C extern "C"
#endif

using namespace ::Ne::Kernel;

/// @brief In x64, placed alongside the program's TIB. Equivalent register in ARM64.
struct PACKED NE_KERNEL_RUNTIME_HEADER {
  SInt32 fMagic;
  SInt32 fCrc32;
  SInt16 fCanary;
};

// EOF
