#pragma once

/// @file gzip_codec.hpp
/// @warning EXPERIMENTAL — in-memory gzip (zlib) codec; unstable until Phase 5 polish.
/// @see specs/2026-06-01_codec-layer-memory/

#include <cstddef>
#include <span>
#include <vector>

#include "compression_handler/detail/memory_codec.hpp"

namespace compression_handler {

/// In-memory gzip compress/decompress with session `feed` + `finish`.
class GzipCodec : public detail::MemoryCodec<GzipCodec> {
 public:
  GzipCodec() = default;
  GzipCodec(GzipCodec&& other) noexcept;
  GzipCodec& operator=(GzipCodec&& other) noexcept;
  ~GzipCodec() override;

  using detail::MemoryCodec<GzipCodec>::begin_compress;
  using detail::MemoryCodec<GzipCodec>::begin_decompress;
  using detail::MemoryCodec<GzipCodec>::feed;
  using detail::MemoryCodec<GzipCodec>::consume;
  using detail::MemoryCodec<GzipCodec>::finish;
  using detail::MemoryCodec<GzipCodec>::compress;
  using detail::MemoryCodec<GzipCodec>::decompress;

 private:
  friend class detail::MemoryCodec<GzipCodec>;

  void reset_backend() noexcept;
  void reserve_compress_output();
  void reserve_decompress_output();
  void start_compress();
  void start_decompress();
  void process_feed(std::span<const std::byte> chunk);
  std::vector<std::byte> complete_session();

  struct ZlibStream;
  ZlibStream* stream_ = nullptr;
  std::size_t compress_input_bytes_ = 0;
  bool decompress_at_end_ = false;
};

}  // namespace compression_handler
