// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026, Amlal El Mahrouss (amlal@nekernel.org)
// Licensed under the Apache License, Version 2.0 (see LICENSE file)
// Official repository: https://github.com/ne-app-eu/krnl
// Official repository: https://github.com/ne-app-eu/krnl

/// @file chk.hefs.cpp
/// @brief Checks an OpenHeFS volume with the kernel's own checker (hefs_check_volume).
/// @note usage: chk.hefs -in=<image> [-p=<partition_lba>] [-s=<sector_size>] [-replay] [-v]
/// Read-only by default. A volume with an unreplayed journal transaction is reported; -replay
/// opens it writable and applies the transaction first, as a kernel mount would.
/// @return 0 when clean, 1 on usage or I/O errors, 2 when problems were found.

#include <FSKit/OpenHeFS.h>
#include <src/FS/OpenHeFS+Detail.h>
#include <tools/libmkfs/hefs_cli.hpp>
#include <tools/libmkfs/hefs_file.hpp>

#include <cstdlib>
#include <string>

using namespace Ne::Kernel;

namespace {
constexpr int kExitProblems = 2;

void print_problem(void*, const Char* what, UInt64 where) {
  hefs_cli::out() << "chk: hefs: " << what << " (at 0x" << std::hex << where << std::dec << ")\n";
}

int usage() {
  hefs_cli::out()
      << "chk: hefs: usage: chk.hefs -in=<image> [-p=<partition_lba>] [-s=<sector_size>] "
         "[-replay] [-v]\n";
  return EXIT_FAILURE;
}
} // namespace

int main(int argc, char** argv) {
  std::string   input;
  std::size_t   sector   = kHeFSToolMinSector;
  std::uint64_t part_lba = 0;
  bool          replay   = false;
  bool          verbose  = false;

  for (int index = 1; index < argc; ++index) {
    const std::string arg = argv[index];
    const auto        eq  = arg.find('=');
    const std::string key = arg.substr(0, eq);
    const std::string val = eq == std::string::npos ? std::string{} : arg.substr(eq + 1);

    std::uint64_t number = 0;

    if (key == "-in" && !val.empty()) {
      input = val;
    } else if (key == "-p" && hefs_cli::parse_decimal(val, number)) {
      part_lba = number;
    } else if (key == "-s" && hefs_cli::parse_decimal(val, number) &&
               hefs_cli::is_sector_size(number)) {
      sector = number;
    } else if (key == "-replay") {
      replay = true;
    } else if (key == "-v") {
      verbose = true;
    } else {
      return usage();
    }
  }

  if (input.empty()) return usage();

  hefs_host::set_verbose(verbose);

  hefs_host::ImageFile image;
  if (!image.open(input, replay)) {
    hefs_cli::out() << "chk: hefs: error: cannot open " << input << "\n";
    return EXIT_FAILURE;
  }

  if (part_lba * sector >= image.size()) {
    hefs_cli::out() << "chk: hefs: error: partition starts past the end of the image\n";
    return EXIT_FAILURE;
  }

  hefs_host::attach(image.backing(part_lba, sector));

  DriveTrait drive;
  io_construct_main_drive(drive);

  if (replay && !HeFileSystemParser{}.Recover(&drive)) {
    hefs_cli::out() << "chk: hefs: error: journal replay failed (error " << err_global_get()
                    << ")\n";
    return kExitProblems;
  }

  const Int64 problems = Detail::hefs_check_volume(&drive, print_problem, nullptr);

  if (problems < 0) {
    hefs_cli::out() << "chk: hefs: error: I/O failure while checking " << input << "\n";
    return EXIT_FAILURE;
  }

  if (replay && !image.flush()) {
    hefs_cli::out() << "chk: hefs: error: cannot flush " << input << "\n";
    return EXIT_FAILURE;
  }

  if (problems > 0) {
    hefs_cli::out() << "chk: hefs: " << problems << " problem(s) found in " << input << "\n";
    return kExitProblems;
  }

  hefs_cli::out() << "chk: hefs: the OpenHeFS volume is consistent\n";
  return EXIT_SUCCESS;
}
