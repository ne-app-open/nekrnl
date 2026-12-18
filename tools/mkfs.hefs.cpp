// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026, Amlal El Mahrouss (amlal@nekernel.org)
// Licensed under the Apache License, Version 2.0 (see LICENSE file)
// Official repository: https://github.com/ne-app-eu/krnl
// Official repository: https://github.com/ne-app-eu/krnl

/// @file mkfs.hefs.cpp
/// @brief Makes an OpenHeFS disk image with the kernel's own OpenHeFS code, optionally filled with
/// files.
/// @note usage: mkfs.hefs -o=<image> (-S=<GiB> | -M=<MiB>) [-s=<sector_size>] [-L=<label>]
///              [-p=<partition_lba>] [-d=<hefs_dir>]... [-f=<host_file>:<hefs_path>]... [-v]
/// OpenHeFS paths may use '/' or '\'. Parent directories of -f targets are created as needed.

#include <FSKit/OpenHeFS.h>
#include <src/FS/OpenHeFS+Detail.h>
#include <tools/libmkfs/hefs_cli.hpp>
#include <tools/libmkfs/hefs_file.hpp>

#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

using namespace Ne::Kernel;

namespace {
constexpr std::uint64_t kMiB = 1024ULL * 1024ULL;
constexpr std::uint64_t kGiB = 1024ULL * kMiB;

struct FileSpec {
  std::string host;
  std::string target;
};

struct Options {
  std::string              output;
  std::uint64_t            size{0};
  std::size_t              sector{kHeFSToolMinSector};
  std::uint64_t            part_lba{0};
  std::string              label;
  std::vector<std::string> dirs;
  std::vector<FileSpec>    files;
  bool                     verbose{false};
};

int usage() {
  hefs_cli::out() << "hefs: usage: mkfs.hefs -o=<image> (-S=<GiB> | -M=<MiB>) "
                     "[-s=<sector_size>] [-L=<label>] [-p=<partition_lba>] "
                     "[-d=<hefs_dir>]... [-f=<host_file>:<hefs_path>]... [-v]\n";
  return EXIT_FAILURE;
}

bool fail(const std::string& why) {
  hefs_cli::out() << "hefs: error: " << why << "\n";
  return false;
}

/// @brief "/a/b" or "\a\b" to "\a\b"; empty when not absolute or too long.
std::string to_hefs_path(const std::string& path) {
  std::string out = path;
  for (char& c : out)
    if (c == '\\') c = kOpenHeFSSeparator;

  while (out.size() > 1 && out.back() == kOpenHeFSSeparator) out.pop_back();

  if (out.empty() || out[0] != kOpenHeFSSeparator || out.size() > kOpenHeFSFileNameLen) return {};
  return out;
}

bool parse_args(int argc, char** argv, Options& opt) {
  for (int index = 1; index < argc; ++index) {
    const std::string arg = argv[index];
    const auto        eq  = arg.find('=');
    const std::string key = arg.substr(0, eq);
    const std::string val = eq == std::string::npos ? std::string{} : arg.substr(eq + 1);

    std::uint64_t number = 0;

    if (key == "-v") {
      opt.verbose = true;
    } else if (key == "-o" && !val.empty()) {
      opt.output = val;
    } else if (key == "-S" && hefs_cli::parse_decimal(val, number) && number > 0) {
      opt.size = number * kGiB;
    } else if (key == "-M" && hefs_cli::parse_decimal(val, number) && number > 0) {
      opt.size = number * kMiB;
    } else if (key == "-s" && hefs_cli::parse_decimal(val, number) &&
               hefs_cli::is_sector_size(number)) {
      opt.sector = number;
    } else if (key == "-p" && hefs_cli::parse_decimal(val, number)) {
      opt.part_lba = number;
    } else if (key == "-L") {
      opt.label = val;
    } else if (key == "-d" && !to_hefs_path(val).empty()) {
      opt.dirs.push_back(to_hefs_path(val));
    } else if (key == "-f") {
      /// @note Split at the last ':' so Windows host paths ("C:\x") keep their drive letter.
      const auto colon = val.rfind(':');
      if (colon == std::string::npos || colon == 0)
        return fail("bad -f, want <host_file>:<hefs_path>");

      const std::string target = to_hefs_path(val.substr(colon + 1));
      if (target.empty() || target == kOpenHeFSRootDirectory)
        return fail("bad -f target \"" + val.substr(colon + 1) + "\"");

      opt.files.push_back({val.substr(0, colon), target});
    } else {
      return fail("unknown or invalid argument \"" + arg + "\"");
    }
  }

  if (opt.output.empty() || opt.size == 0) return false;

  if (opt.size % opt.sector != 0) return fail("disk size is not a multiple of the sector size");
  if (opt.part_lba * opt.sector >= opt.size)
    return fail("partition starts past the end of the disk");

  if (opt.label.size() >= kOpenHeFSPartNameLen) return fail("label is too long");

  return true;
}

/// @brief Creates path and every missing parent ("\a", then "\a\b", ...).
bool make_dirs(HeFileSystemParser& parser, DriveTrait& drive, const std::string& path) {
  for (std::size_t at = 1; at <= path.size(); ++at) {
    if (at != path.size() && path[at] != kOpenHeFSSeparator) continue;

    const std::string prefix = path.substr(0, at);

    Ne::Kernel::HEFS_BOOT_NODE boot{};
    if (!Detail::hefs_read_boot(&drive, boot)) return fail("cannot read the boot node");

    if (Detail::hefs_ind_find(
            &drive, boot,
            Detail::hefs_hash_path(reinterpret_cast<const Utf8Char*>(prefix.c_str()))) != 0)
      continue;

    if (!parser.CreateINodeDirectory(&drive, 0, reinterpret_cast<const Utf8Char*>(prefix.c_str())))
      return fail("cannot create directory " + prefix + " (error " +
                  std::to_string(err_global_get()) + ")");
  }

  return true;
}

bool add_file(HeFileSystemParser& parser, DriveTrait& drive, const FileSpec& spec) {
  std::ifstream in(spec.host, std::ios::binary);
  if (!in) return fail("cannot open " + spec.host);

  const std::vector<char> data((std::istreambuf_iterator<char>(in)),
                               std::istreambuf_iterator<char>());
  if (in.bad()) return fail("cannot read " + spec.host);

  if (data.size() > 0xFFFFFFFFULL)
    return fail(spec.host + " is larger than OpenHeFS's 4 GiB file limit");

  const auto        sep = spec.target.rfind(kOpenHeFSSeparator);
  const std::string dir =
      sep == 0 ? std::string(kOpenHeFSRootDirectory) : spec.target.substr(0, sep);
  const std::string name = spec.target.substr(sep + 1);

  if (!make_dirs(parser, drive, dir)) return false;

  auto dir_u8  = reinterpret_cast<const Utf8Char*>(dir.c_str());
  auto name_u8 = reinterpret_cast<const Utf8Char*>(name.c_str());

  if (!parser.CreateINode(&drive, 0, dir_u8, name_u8, kOpenHeFSFileKindRegular))
    return fail("cannot create " + spec.target + " (error " + std::to_string(err_global_get()) +
                ")");

  if (data.empty()) return true;

  Ne::Kernel::HEFS_INDEX_NODE node{};
  UInt64                      offset = 0;

  if (!parser.FetchINode(&drive, dir_u8, name_u8, kOpenHeFSFileKindRegular, node, offset) ||
      !parser.ReplaceINode(&drive, offset, const_cast<char*>(data.data()), data.size()))
    return fail("cannot write " + spec.target + " (error " + std::to_string(err_global_get()) +
                ")");

  return true;
}

void print_problem(void*, const Char* what, UInt64 where) {
  hefs_cli::out() << "hefs: check: " << what << " (at 0x" << std::hex << where << std::dec << ")\n";
}
} // namespace

int main(int argc, char** argv) {
  Options opt;
  if (!parse_args(argc, argv, opt)) return usage();

  hefs_host::set_verbose(opt.verbose);

  hefs_host::ImageFile image;
  if (!image.create(opt.output, opt.size)) {
    hefs_cli::out() << "hefs: error: cannot create " << opt.output << "\n";
    return EXIT_FAILURE;
  }

  hefs_host::attach(image.backing(opt.part_lba, opt.sector));

  DriveTrait drive;
  io_construct_main_drive(drive);

  std::u8string label;
  for (char c : opt.label.empty()
                    ? std::string(reinterpret_cast<const char*>(kOpenHeFSDefaultVolumeName))
                    : opt.label)
    label.push_back(static_cast<char8_t>(c));

  HeFileSystemParser parser;

  if (!parser.Format(&drive, kOpenHeFSEncodingFlagsUTF8, label.c_str())) {
    hefs_cli::out() << "hefs: error: format failed (error " << err_global_get() << ")\n";
    return EXIT_FAILURE;
  }

  for (const auto& dir : opt.dirs)
    if (!make_dirs(parser, drive, dir)) return EXIT_FAILURE;

  for (const auto& file : opt.files)
    if (!add_file(parser, drive, file)) return EXIT_FAILURE;

  const Int64 problems = Detail::hefs_check_volume(&drive, print_problem, nullptr);

  if (!image.flush() || problems != 0) {
    hefs_cli::out() << "hefs: error: the new volume failed its check\n";
    return EXIT_FAILURE;
  }

  hefs_cli::out() << "hefs: info: wrote " << opt.output << " (" << opt.size / kMiB << " MiB, "
                  << opt.dirs.size() << " directories, " << opt.files.size()
                  << " files), check clean\n";

  return EXIT_SUCCESS;
}

// EOF
