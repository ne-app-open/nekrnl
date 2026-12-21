// SPDX-License-Identifier: Apache-2.0
// Copyright 2026, Amlal El Mahrouss (amlal@nekernel.org)
// Licensed under the Apache License, Version 2.0 (see LICENSE file)
// Official repository: https://github.com/ne-foss/ne-kernel

#include <SystemKit/Err.h>
#include <SystemKit/Syscall.h>
#include <basehost/HostKit/Foundation.h>

typedef UInt32 RPCHostRetT;

#define kNeRegisterSvc "__ne_register_rpc_service"
#define kNeAttachSvc "__ne_attach_rpc_service"
#define kNeShutdownSvc "__ne_call_shutdown_service"

/// @note This called by _NeMain from its own runtime.
IMPORT_C SInt32 launch_startup_fn(Void) {
  /// start the LaunchHelpers.fwrk service, and make the launcher scheduable too (via mgmt.launch)
  volatile RPCHostRetT* ret = static_cast<volatile RPCHostRetT*>(::nesys_syscall_arg_1(
      ::nesys_hash_64(kNeRegisterSvc))); // Register service based on program data.

  if (ret) {
    switch (*ret) {
    case kErrorSuccess: {
      ret = static_cast<volatile RPCHostRetT*>(::nesys_syscall_arg_1(::nesys_hash_64(
          kNeAttachSvc))); // Attach this program as the service process.
      return *ret;
    }
    default:
      break;
    }
  }

  /// The Shutdown Service (neshtdown.exe) is called when the OS goes into a unrecoverable state.
  ::nesys_syscall_arg_1(::nesys_hash_64(kNeShutdownSvc));

  return kErrorExecutable;
}

// EOF
