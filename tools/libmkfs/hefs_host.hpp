// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026, Amlal El Mahrouss (amlal@nekernel.org)
// Licensed under the Apache License, Version 2.0 (see LICENSE file)
// Official repository: https://github.com/ne-app-eu/krnl

#ifndef LIBMKFS_OpenHeFS_HOST_HPP
#define LIBMKFS_OpenHeFS_HOST_HPP

/// @file hefs_host.hpp
/// @brief Runs the kernel's own OpenHeFS code on a host: kernel service stand-ins (heap, terminal,
/// runtime checks, drive discovery) and a pluggable backing store for the main drive.
/// @note Link hefs_host.cpp with the kernel's src/FS/OpenHeFS+*.cpp, AsciiUtils, UtfUtils and
/// Crc32, compiled with -D__FSKIT_INCLUDES_OPENHEFS__. Used by mkfs.anfs, chk.anfs and the OpenHeFS
/// host tests.

#include <cstddef>
#include <cstdint>

namespace hefs_host {

/// @brief Reads or writes len bytes at a byte offset of the backing store; returns success.
using IoFn = bool (*)(void* ctx, std::uint64_t offset, void* buf, std::size_t len);

struct Backing {
  IoFn          read{nullptr};
  IoFn          write{nullptr}; ///< nullptr makes the drive read-only.
  void*         ctx{nullptr};
  std::uint64_t size{0};     ///< Bytes in the backing store.
  std::size_t   sector{512}; ///< Sector size reported to OpenHeFS.
  std::uint64_t part_lba{0}; ///< First sector of the OpenHeFS partition.
};

/// @brief Makes io_construct_main_drive describe this backing store.
void attach(const Backing& backing);

/// @brief Sends kernel log output (kout) to stderr when on; off by default.
void set_verbose(bool on);

} // namespace hefs_host

#endif
