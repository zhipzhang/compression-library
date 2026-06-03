#pragma once

/// @file zstd_codec.hpp
/// @warning EXPERIMENTAL — in-memory zstd codec; unstable until Phase 5 polish.
/// @see specs/2026-06-01_codec-layer-memory/

#include <cstddef>
#include <span>
#include <vector>

#include "compression_handler/detail/memory_codec.hpp"

namespace compression_handler {

/// In-memory zstd compress/decompress with session `feed` + `finish`.
class ZstdCodec : public detail::MemoryCodec<ZstdCodec> {
 public:
  ZstdCodec() = default;
  ZstdCodec(ZstdCodec&& other) noexcept;
  ZstdCodec& operator=(ZstdCodec&& other) noexcept;
  ~ZstdCodec() override;

  using detail::MemoryCodec<ZstdCodec>::begin_compress;
  using detail::MemoryCodec<ZstdCodec>::begin_decompress;
  using detail::MemoryCodec<ZstdCodec>::feed;
  using detail::MemoryCodec<ZstdCodec>::consume;
  using detail::MemoryCodec<ZstdCodec>::finish;
  using detail::MemoryCodec<ZstdCodec>::compress;
  using detail::MemoryCodec<ZstdCodec>::decompress;

 private:
  friend class detail::MemoryCodec<ZstdCodec>;

  void reset_backend() noexcept;
  void reserve_compress_output();
  void reserve_decompress_output();
  void start_compress();
  void start_decompress();
  void process_feed(std::span<const std::byte> chunk);
  std::vector<std::byte> complete_session();

  struct ZstdContexts;
  ZstdContexts* ctx_ = nullptr;
  std::size_t compress_input_bytes_ = 0;
  /// Last ZSTD_decompressStream hint; 0 means the frame is complete.
  std::size_t decompress_hint_ = 0;
};

}  // namespace compression_handler
