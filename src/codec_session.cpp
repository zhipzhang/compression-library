#include "compression_handler/detail/codec_session.hpp"

#include <compression_handler/gzip_codec.hpp>
#include <compression_handler/zstd_codec.hpp>

namespace compression_handler::detail {

void CodecSession::begin_compress(Codec active) {
  if (active == Codec::Zstd) {
    codec_.emplace<ZstdCodec>();
    std::get<ZstdCodec>(codec_).begin_compress();
  } else {
    codec_.emplace<GzipCodec>();
    std::get<GzipCodec>(codec_).begin_compress();
  }
}

void CodecSession::begin_decompress(Codec active) {
  if (active == Codec::Zstd) {
    codec_.emplace<ZstdCodec>();
    std::get<ZstdCodec>(codec_).begin_decompress();
  } else {
    codec_.emplace<GzipCodec>();
    std::get<GzipCodec>(codec_).begin_decompress();
  }
}

void CodecSession::feed(std::span<const std::byte> chunk) {
  std::visit([&](auto& c) { c.feed(chunk); }, codec_);
}

std::span<const std::byte> CodecSession::consume(std::size_t max_bytes) {
  return std::visit([&](auto& c) { return c.consume(max_bytes); }, codec_);
}

std::vector<std::byte> CodecSession::finish() {
  return std::visit([](auto& c) { return c.finish(); }, codec_);
}

void CodecSession::reset() { codec_ = std::variant<ZstdCodec, GzipCodec>{}; }

}  // namespace compression_handler::detail
