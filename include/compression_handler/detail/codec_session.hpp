#pragma once

#include <cstddef>
#include <span>
#include <variant>
#include <vector>

#include "compression_handler/codec.hpp"
#include "compression_handler/gzip_codec.hpp"
#include "compression_handler/zstd_codec.hpp"

namespace compression_handler::detail {

/// Active zstd or gzip codec session (compress or decompress).
class CodecSession {
 public:
  void begin_compress(Codec active);
  void begin_decompress(Codec active);

  void feed(std::span<const std::byte> chunk);

  [[nodiscard]] std::span<const std::byte> consume(std::size_t max_bytes);

  [[nodiscard]] std::vector<std::byte> finish();

  void reset();

 private:
  std::variant<ZstdCodec, GzipCodec> codec_;
};

}  // namespace compression_handler::detail
