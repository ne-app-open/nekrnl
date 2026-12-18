// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026, Amlal El Mahrouss (amlal@nekernel.org)
// Licensed under the Apache License, Version 2.0 (see LICENSE file)
// Official repository: https://github.com/ne-app-eu/krnl

#ifndef LIBMKFS_OpenHeFS_CLI_HPP
#define LIBMKFS_OpenHeFS_CLI_HPP

/// @file hefs_cli.hpp
/// @brief Console and argument helpers for the OpenHeFS tools.
/// @note mkfs.hpp cannot be used next to kernel headers: its gib_cast clashes with the kernel's.

#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>

#define kHeFSToolMinSector (512U)

namespace hefs_cli {

/// @brief Tool output; every message names its tool ("anfs:", "chk: anfs:").
inline std::ostream& out() {
  return std::cout;
}

/// @brief Parses a whole string as an unsigned decimal number.
inline bool parse_decimal(const std::string& text, std::uint64_t& value) {
  if (text.empty() || text[0] == '-' || text[0] == '+') return false;

  char* end = nullptr;
  value     = std::strtoull(text.c_str(), &end, 10);

  return end && *end == '\0';
}

/// @brief Whether a sector size is a power of two of at least 512 bytes.
inline bool is_sector_size(std::uint64_t value) {
  return value >= kHeFSToolMinSector && (value & (value - 1)) == 0;
}

} // namespace hefs_cli

#endif
