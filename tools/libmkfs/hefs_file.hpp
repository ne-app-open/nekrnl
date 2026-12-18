// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026, Amlal El Mahrouss (amlal@nekernel.org)
// Licensed under the Apache License, Version 2.0 (see LICENSE file)
// Official repository: https://github.com/ne-app-eu/krnl

#ifndef LIBMKFS_OpenHeFS_FILE_HPP
#define LIBMKFS_OpenHeFS_FILE_HPP

/// @file hefs_file.hpp
/// @brief A disk image file as an hefs_host backing store, with 64-bit offsets on every host.

#include <tools/libmkfs/hefs_host.hpp>

#include <cstdint>
#include <cstdio>
#include <string>

namespace hefs_host {

class ImageFile final {
public:
  ImageFile() = default;
  ~ImageFile() { this->close(); }

  ImageFile(const ImageFile&)            = delete;
  ImageFile& operator=(const ImageFile&) = delete;

  /// @brief Opens an existing image; read-only unless writable.
  bool open(const std::string& path, bool writable) {
    fFile     = std::fopen(path.c_str(), writable ? "r+b" : "rb");
    fWritable = writable;
    return fFile && this->measure();
  }

  /// @brief Creates (or truncates) an image of size bytes, all zero.
  bool create(const std::string& path, std::uint64_t size) {
    fFile     = std::fopen(path.c_str(), "w+b");
    fWritable = true;

    if (!fFile || size == 0) return false;

    const unsigned char zero = 0;
    if (!seek(size - 1) || std::fwrite(&zero, 1, 1, fFile) != 1) return false;

    return this->measure();
  }

  void close() {
    if (fFile) std::fclose(fFile);
    fFile = nullptr;
  }

  bool flush() { return fFile && std::fflush(fFile) == 0; }

  std::uint64_t size() const { return fSize; }

  /// @brief A backing store over this file; part_lba and sector describe the partition.
  Backing backing(std::uint64_t part_lba, std::size_t sector) {
    Backing b;
    b.read     = &ImageFile::read_at;
    b.write    = fWritable ? &ImageFile::write_at : nullptr;
    b.ctx      = this;
    b.size     = fSize;
    b.sector   = sector;
    b.part_lba = part_lba;
    return b;
  }

private:
  bool seek(std::uint64_t offset) {
#ifdef _WIN32
    return _fseeki64(fFile, static_cast<long long>(offset), SEEK_SET) == 0;
#else
    return fseeko(fFile, static_cast<off_t>(offset), SEEK_SET) == 0;
#endif
  }

  bool measure() {
#ifdef _WIN32
    if (_fseeki64(fFile, 0, SEEK_END) != 0) return false;
    const long long end = _ftelli64(fFile);
#else
    if (fseeko(fFile, 0, SEEK_END) != 0) return false;
    const off_t end = ftello(fFile);
#endif
    if (end < 0) return false;

    fSize = static_cast<std::uint64_t>(end);
    return true;
  }

  static bool read_at(void* ctx, std::uint64_t offset, void* buf, std::size_t len) {
    auto self = static_cast<ImageFile*>(ctx);
    return self->seek(offset) && std::fread(buf, 1, len, self->fFile) == len;
  }

  static bool write_at(void* ctx, std::uint64_t offset, void* buf, std::size_t len) {
    auto self = static_cast<ImageFile*>(ctx);
    return self->seek(offset) && std::fwrite(buf, 1, len, self->fFile) == len;
  }

  std::FILE*    fFile{nullptr};
  std::uint64_t fSize{0};
  bool          fWritable{false};
};

} // namespace hefs_host

#endif
