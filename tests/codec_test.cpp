#include "doctest.h"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <span>
#include <string>
#include <vector>

#include "compression_handler/codec_error.hpp"
#include "compression_handler/gzip_codec.hpp"
#include "compression_handler/zstd_codec.hpp"

namespace {

using compression_handler::CodecError;
using compression_handler::GzipCodec;
using compression_handler::ZstdCodec;

std::vector<std::byte> pseudo_random_payload(std::size_t size, std::uint32_t seed) {
  std::vector<std::byte> out(size);
  std::uint32_t state = seed;
  for (std::size_t i = 0; i < size; ++i) {
    state = state * 1664525U + 1013904223U;
    out[i] = static_cast<std::byte>(state & 0xFFU);
  }
  return out;
}

void feed_in_chunks(ZstdCodec& codec, std::span<const std::byte> data, std::size_t chunk_size) {
  std::size_t offset = 0;
  while (offset < data.size()) {
    const std::size_t n = std::min(chunk_size, data.size() - offset);
    codec.feed(data.subspan(offset, n));
    offset += n;
  }
}

void feed_in_chunks(GzipCodec& codec, std::span<const std::byte> data, std::size_t chunk_size) {
  std::size_t offset = 0;
  while (offset < data.size()) {
    const std::size_t n = std::min(chunk_size, data.size() - offset);
    codec.feed(data.subspan(offset, n));
    offset += n;
  }
}

constexpr std::size_t kOneMiB = 1024 * 1024;

}  // namespace

TEST_CASE("zstd one-shot round-trip") {
  const auto payload = pseudo_random_payload(2048, 0x7A5);
  const ZstdCodec codec;
  const auto compressed = codec.compress(payload);
  REQUIRE_FALSE(compressed.empty());
  const auto plain = codec.decompress(compressed);
  CHECK(plain == payload);
}

TEST_CASE("gzip one-shot round-trip") {
  const auto payload = pseudo_random_payload(2048, 0xB1E5);
  const GzipCodec codec;
  const auto compressed = codec.compress(payload);
  REQUIRE_FALSE(compressed.empty());
  const auto plain = codec.decompress(compressed);
  CHECK(plain == payload);
}

TEST_CASE("zstd chunked compress and decompress") {
  const auto payload = pseudo_random_payload(4096, 42);
  ZstdCodec compress;
  compress.begin_compress();
  feed_in_chunks(compress, payload, 777);
  const auto compressed = compress.finish();

  ZstdCodec decompress;
  decompress.begin_decompress();
  feed_in_chunks(decompress, compressed, 512);
  const auto plain = decompress.finish();
  CHECK(plain == payload);
}

TEST_CASE("gzip chunked compress and decompress") {
  const auto payload = pseudo_random_payload(4096, 99);
  GzipCodec compress;
  compress.begin_compress();
  feed_in_chunks(compress, payload, 555);
  const auto compressed = compress.finish();

  GzipCodec decompress;
  decompress.begin_decompress();
  feed_in_chunks(decompress, compressed, 400);
  const auto plain = decompress.finish();
  CHECK(plain == payload);
}

TEST_CASE("zstd chunked feed decompress matches one-shot decompress") {
  const auto payload = pseudo_random_payload(3072, 0xC0DE);
  const ZstdCodec codec;
  const auto compressed = codec.compress(payload);
  REQUIRE_FALSE(compressed.empty());

  ZstdCodec session;
  session.begin_decompress();
  feed_in_chunks(session, compressed, 333);
  const auto from_chunked_feed = session.finish();

  const auto from_oneshot = codec.decompress(compressed);

  CHECK(from_chunked_feed == payload);
  CHECK(from_oneshot == payload);
  CHECK(from_chunked_feed == from_oneshot);
}

TEST_CASE("gzip chunked feed decompress matches one-shot decompress") {
  const auto payload = pseudo_random_payload(3072, 0xFEED);
  const GzipCodec codec;
  const auto compressed = codec.compress(payload);
  REQUIRE_FALSE(compressed.empty());

  GzipCodec session;
  session.begin_decompress();
  feed_in_chunks(session, compressed, 257);
  const auto from_chunked_feed = session.finish();

  const auto from_oneshot = codec.decompress(compressed);

  CHECK(from_chunked_feed == payload);
  CHECK(from_oneshot == payload);
  CHECK(from_chunked_feed == from_oneshot);
}

TEST_CASE("zstd 1MiB compress and decompress") {
  const auto payload = pseudo_random_payload(kOneMiB, 0x1A110000);

  const ZstdCodec codec;
  const auto compressed_oneshot = codec.compress(payload);
  REQUIRE_FALSE(compressed_oneshot.empty());
  CHECK(codec.decompress(compressed_oneshot) == payload);

  ZstdCodec compress;
  compress.begin_compress();
  feed_in_chunks(compress, payload, 64 * 1024);
  const auto compressed_chunked = compress.finish();
  REQUIRE_FALSE(compressed_chunked.empty());

  ZstdCodec decompress;
  decompress.begin_decompress();
  feed_in_chunks(decompress, compressed_chunked, 32 * 1024);
  CHECK(decompress.finish() == payload);
}

TEST_CASE("gzip 1MiB compress and decompress") {
  const auto payload = pseudo_random_payload(kOneMiB, 0x61B10000);

  const GzipCodec codec;
  const auto compressed_oneshot = codec.compress(payload);
  REQUIRE_FALSE(compressed_oneshot.empty());
  CHECK(codec.decompress(compressed_oneshot) == payload);

  GzipCodec compress;
  compress.begin_compress();
  feed_in_chunks(compress, payload, 64 * 1024);
  const auto compressed_chunked = compress.finish();
  REQUIRE_FALSE(compressed_chunked.empty());

  GzipCodec decompress;
  decompress.begin_decompress();
  feed_in_chunks(decompress, compressed_chunked, 32 * 1024);
  CHECK(decompress.finish() == payload);
}

TEST_CASE("zstd empty input round-trip") {
  const std::vector<std::byte> empty;
  const ZstdCodec codec;
  const auto compressed = codec.compress(empty);
  const auto plain = codec.decompress(compressed);
  CHECK(plain.empty());
}

TEST_CASE("gzip empty input round-trip") {
  const std::vector<std::byte> empty;
  const GzipCodec codec;
  const auto compressed = codec.compress(empty);
  const auto plain = codec.decompress(compressed);
  CHECK(plain.empty());
}

TEST_CASE("zstd corrupt decompress throws") {
  const std::vector<std::byte> garbage(32, std::byte{0xAB});
  const ZstdCodec codec;
  CHECK_THROWS_AS((void)codec.decompress(garbage), CodecError);
}

TEST_CASE("gzip corrupt decompress throws") {
  const std::vector<std::byte> garbage(32, std::byte{0xCD});
  const GzipCodec codec;
  CHECK_THROWS_AS((void)codec.decompress(garbage), CodecError);
}

TEST_CASE("zstd feed after finish throws") {
  ZstdCodec codec;
  codec.begin_compress();
  const std::vector<std::byte> chunk{std::byte{1}};
  codec.feed(chunk);
  (void)codec.finish();
  CHECK_THROWS_AS(codec.feed(chunk), CodecError);
}

TEST_CASE("gzip feed after finish throws") {
  GzipCodec codec;
  codec.begin_compress();
  const std::vector<std::byte> chunk{std::byte{2}};
  codec.feed(chunk);
  (void)codec.finish();
  CHECK_THROWS_AS(codec.feed(chunk), CodecError);
}

TEST_CASE("zstd truncated decompress throws on finish") {
  const auto payload = pseudo_random_payload(1024, 0xFACE);
  const auto compressed = ZstdCodec{}.compress(payload);
  REQUIRE(compressed.size() > 8);

  const auto truncated = std::vector<std::byte>(compressed.begin(), compressed.begin() + 8);

  ZstdCodec codec;
  codec.begin_decompress();
  codec.feed(truncated);
  CHECK_THROWS_AS((void)codec.finish(), CodecError);
}

TEST_CASE("gzip truncated decompress throws on finish") {
  const auto payload = pseudo_random_payload(1024, 0xBEEF);
  const auto compressed = GzipCodec{}.compress(payload);
  REQUIRE(compressed.size() > 8);

  const auto truncated = std::vector<std::byte>(compressed.begin(), compressed.begin() + 8);

  GzipCodec codec;
  codec.begin_decompress();
  codec.feed(truncated);
  CHECK_THROWS_AS((void)codec.finish(), CodecError);
}

TEST_CASE("zstd truncated one-shot decompress throws") {
  const auto compressed = ZstdCodec{}.compress(pseudo_random_payload(512, 3));
  REQUIRE(compressed.size() > 4);
  const std::vector<std::byte> truncated(compressed.begin(), compressed.end() - 4);
  CHECK_THROWS_AS((void)ZstdCodec{}.decompress(truncated), CodecError);
}

TEST_CASE("gzip truncated one-shot decompress throws") {
  const auto compressed = GzipCodec{}.compress(pseudo_random_payload(512, 5));
  REQUIRE(compressed.size() > 4);
  const std::vector<std::byte> truncated(compressed.begin(), compressed.end() - 4);
  CHECK_THROWS_AS((void)GzipCodec{}.decompress(truncated), CodecError);
}

namespace {

std::vector<std::byte> collect_consumed(std::span<const std::byte> span) {
  return std::vector<std::byte>(span.begin(), span.end());
}

template <typename Codec>
std::vector<std::byte> compress_with_consume(const std::vector<std::byte>& payload,
                                             std::size_t chunk_size, std::size_t consume_size) {
  Codec codec;
  codec.begin_compress();
  std::vector<std::byte> out;
  std::size_t offset = 0;
  while (offset < payload.size()) {
    const std::size_t n = std::min(chunk_size, payload.size() - offset);
    codec.feed(std::span<const std::byte>(payload).subspan(offset, n));
    offset += n;
    for (;;) {
      const auto piece = codec.consume(consume_size);
      if (piece.empty()) {
        break;
      }
      const auto copied = collect_consumed(piece);
      out.insert(out.end(), copied.begin(), copied.end());
    }
  }
  const auto tail = codec.finish();
  out.insert(out.end(), tail.begin(), tail.end());
  return out;
}

template <typename Codec>
std::vector<std::byte> decompress_with_consume(const std::vector<std::byte>& compressed,
                                               std::size_t chunk_size, std::size_t consume_size) {
  Codec codec;
  codec.begin_decompress();
  std::vector<std::byte> out;
  std::size_t offset = 0;
  while (offset < compressed.size()) {
    const std::size_t n = std::min(chunk_size, compressed.size() - offset);
    codec.feed(std::span<const std::byte>(compressed).subspan(offset, n));
    offset += n;
    for (;;) {
      const auto piece = codec.consume(consume_size);
      if (piece.empty()) {
        break;
      }
      const auto copied = collect_consumed(piece);
      out.insert(out.end(), copied.begin(), copied.end());
    }
  }
  const auto tail = codec.finish();
  out.insert(out.end(), tail.begin(), tail.end());
  return out;
}

}  // namespace

TEST_CASE("zstd incremental consume matches one-shot compress") {
  const auto payload = pseudo_random_payload(8192, 0xC0DE);
  const auto expected = ZstdCodec{}.compress(payload);
  const auto actual = compress_with_consume<ZstdCodec>(payload, 1000, 512);
  CHECK(actual == expected);
}

TEST_CASE("gzip incremental consume matches one-shot compress") {
  const auto payload = pseudo_random_payload(8192, 0x6A5A);
  const auto expected = GzipCodec{}.compress(payload);
  const auto actual = compress_with_consume<GzipCodec>(payload, 900, 256);
  CHECK(actual == expected);
}

TEST_CASE("zstd incremental consume matches one-shot decompress") {
  const auto payload = pseudo_random_payload(8192, 0xD1CE);
  const ZstdCodec codec;
  const auto compressed = codec.compress(payload);
  const auto expected = codec.decompress(compressed);
  const auto actual = decompress_with_consume<ZstdCodec>(compressed, 512, 400);
  CHECK(actual == expected);
  CHECK(actual == payload);
}

TEST_CASE("gzip incremental consume matches one-shot decompress") {
  const auto payload = pseudo_random_payload(8192, 0x6E77);
  const GzipCodec codec;
  const auto compressed = codec.compress(payload);
  const auto expected = codec.decompress(compressed);
  const auto actual = decompress_with_consume<GzipCodec>(compressed, 400, 300);
  CHECK(actual == expected);
  CHECK(actual == payload);
}

TEST_CASE("zstd consume without session throws") {
  ZstdCodec codec;
  CHECK_THROWS_AS((void)codec.consume(1), CodecError);
}

TEST_CASE("gzip consume without session throws") {
  GzipCodec codec;
  CHECK_THROWS_AS((void)codec.consume(1), CodecError);
}

TEST_CASE("session output buffer enforces max capacity") {
  compression_handler::detail::SessionOutputBuffer capped(64 * 1024);
  CHECK_THROWS_AS(capped.reserve_capacity(100 * 1024), CodecError);

  compression_handler::detail::SessionOutputBuffer ok(200 * 1024);
  ok.reserve_capacity(100 * 1024);
  CHECK(ok.capacity() == 100 * 1024);

  compression_handler::detail::SessionOutputBuffer tiny(4096, 4096);
  tiny.reserve_capacity(4096);
  CHECK(tiny.capacity() == 4096);
  const std::vector<std::byte> chunk(5000, std::byte{0xAB});
  CHECK_THROWS_AS(tiny.append(chunk), CodecError);
}

TEST_CASE("session output buffer grows by doubling") {
  compression_handler::detail::SessionOutputBuffer buf(
      0, 4096);  // unlimited max, 4 KiB initial floor on first grow from empty
  buf.reserve_capacity(4096);
  CHECK(buf.capacity() == 4096);
  const std::vector<std::byte> chunk(5000, std::byte{0xAB});
  buf.append(chunk);
  CHECK(buf.capacity() == 8192);
  CHECK(buf.unconsumed_size() == 5000);
}

TEST_CASE("session output buffer first grow uses initial floor") {
  compression_handler::detail::SessionOutputBuffer buf(0, 64 * 1024);
  const std::vector<std::byte> small(100, std::byte{0xCD});
  buf.append(small);
  CHECK(buf.capacity() == 64 * 1024);
}

namespace {

/// Restores @p name to its prior value (set or unset) on destruction.
class ScopedEnv {
 public:
  ScopedEnv(const char* name, const char* value) : name_(name) {
    if (const char* const prior = std::getenv(name_)) {
      had_prior_ = true;
      prior_value_ = prior;
    }
    if (value == nullptr) {
      unsetenv(name_);
    } else {
      setenv(name_, value, 1);
    }
  }

  ~ScopedEnv() {
    if (had_prior_) {
      setenv(name_, prior_value_.c_str(), 1);
    } else {
      unsetenv(name_);
    }
  }

  ScopedEnv(const ScopedEnv&) = delete;
  ScopedEnv& operator=(const ScopedEnv&) = delete;

 private:
  const char* name_;
  bool had_prior_ = false;
  std::string prior_value_;
};

}  // namespace

TEST_CASE("session output buffer env overrides ReadOptions-style max") {
  ScopedEnv guard("MAXIMUM_OUTPUT_BUFFER_SIZE", "8192");
  compression_handler::detail::SessionOutputBuffer buf(1'000'000);
  CHECK(buf.max_capacity() == 8192);
  CHECK(compression_handler::detail::SessionOutputBuffer::effective_max_capacity(1'000'000) ==
        8192);
}

TEST_CASE("session output buffer reads MAXIMUM_OUTPUT_BUFFER_SIZE from env") {
  ScopedEnv guard("MAXIMUM_OUTPUT_BUFFER_SIZE", "32768");
  compression_handler::detail::SessionOutputBuffer buf(0, 4096);
  CHECK(buf.max_capacity() == 32768);
  buf.reserve_capacity(16384);
  CHECK(buf.capacity() == 16384);
  CHECK_THROWS_AS(buf.reserve_capacity(40000), CodecError);
}

TEST_CASE("session output buffer rejects invalid MAXIMUM_OUTPUT_BUFFER_SIZE env") {
  ScopedEnv guard("MAXIMUM_OUTPUT_BUFFER_SIZE", "not-a-number");
  CHECK_THROWS_AS((void)compression_handler::detail::SessionOutputBuffer(0), CodecError);
}
