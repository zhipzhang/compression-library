#include "doctest.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <system_error>
#include <vector>

#include "compression_reader/codec_error.hpp"
#include "compression_reader/compression_handler.hpp"
#include "compression_reader/gzip_codec.hpp"
#include "compression_reader/zstd_codec.hpp"

namespace fs = std::filesystem;

namespace {

using compression_reader::Codec;
using compression_reader::CodecError;
using compression_reader::CompressionHandler;
using compression_reader::FileOpenMode;
using compression_reader::GzipCodec;
using compression_reader::IoError;
using compression_reader::LocalFileBackend;
using compression_reader::ReadOptions;
using compression_reader::StorageBackend;
using compression_reader::ZstdCodec;

fs::path test_root() {
  const auto root = fs::temp_directory_path() / "compression_reader_handler_tests";
  fs::create_directories(root);
  return root;
}

fs::path unique_path(const char* stem, const char* ext) {
  return test_root() / (std::string{stem} + "_" + std::to_string(std::rand()) + ext);
}

std::vector<std::byte> pseudo_random_payload(std::size_t size, std::uint32_t seed) {
  std::vector<std::byte> out(size);
  std::uint32_t state = seed;
  for (std::size_t i = 0; i < size; ++i) {
    state = state * 1664525U + 1013904223U;
    out[i] = static_cast<std::byte>(state & 0xFFU);
  }
  return out;
}

void write_bytes(const fs::path& path, std::span<const std::byte> data) {
  LocalFileBackend backend;
  backend.open(path, FileOpenMode::Write);
  const auto result = backend.write(data.data(), data.size());
  REQUIRE(result.ok());
  REQUIRE(result.bytes == data.size());
  backend.close();
}

std::vector<std::byte> read_chunked(CompressionHandler& handler, std::size_t chunk_size) {
  std::vector<std::byte> out;
  std::vector<std::byte> buf(chunk_size);
  for (;;) {
    const auto result = handler.read(std::span(buf));
    REQUIRE(result.error == IoError::Ok);
    if (result.bytes == 0) {
      break;
    }
    out.insert(out.end(), buf.begin(),
               buf.begin() + static_cast<std::ptrdiff_t>(result.bytes));
  }
  return out;
}

class MemoryReadBackend final : public StorageBackend {
 public:
  explicit MemoryReadBackend(std::vector<std::byte> data) : data_(std::move(data)) {}

  void open(const fs::path&, FileOpenMode mode) override {
    if (mode != FileOpenMode::Read) {
      throw CodecError("MemoryReadBackend supports Read only");
    }
    pos_ = 0;
    open_ = true;
  }

  compression_reader::IoResult read(std::byte* data, std::size_t size) override {
    if (!open_) {
      return {0, IoError::NotOpen};
    }
    if (pos_ >= data_.size()) {
      return {0, IoError::Ok};
    }
    const std::size_t n = std::min(size, data_.size() - pos_);
    std::copy_n(data_.begin() + static_cast<std::ptrdiff_t>(pos_), n, data);
    pos_ += n;
    return {n, IoError::Ok};
  }

  compression_reader::IoResult write(const std::byte*, std::size_t) override {
    return {0, IoError::WrongMode};
  }

  void close() override { open_ = false; }
  bool is_open() const noexcept override { return open_; }

 private:
  std::vector<std::byte> data_;
  std::size_t pos_ = 0;
  bool open_ = false;
};

}  // namespace

TEST_CASE("CompressionHandler zstd read_all matches generated plaintext") {
  const auto plaintext = pseudo_random_payload(2048, 0x7A5D);
  const ZstdCodec codec;
  const auto compressed = codec.compress(plaintext);

  const auto path = unique_path("zst_read_all", ".zst");
  write_bytes(path, compressed);

  CompressionHandler handler;
  handler.open(path, {.codec = Codec::Auto});
  const auto recovered = handler.read_all();
  handler.close();

  CHECK(recovered == plaintext);
  fs::remove(path);
}

TEST_CASE("CompressionHandler gzip read_all") {
  const auto plaintext = pseudo_random_payload(2048, 0xB01);
  const GzipCodec codec;
  const auto compressed = codec.compress(plaintext);

  const auto path = unique_path("gz_read_all", ".gz");
  write_bytes(path, compressed);

  CompressionHandler handler;
  handler.open(path, ReadOptions{.codec = Codec::Auto});
  const auto recovered = handler.read_all();
  handler.close();

  CHECK(recovered == plaintext);
  fs::remove(path);
}

TEST_CASE("CompressionHandler chunked read matches read_all") {
  const auto plaintext = pseudo_random_payload(4096, 77);
  const ZstdCodec codec;
  const auto compressed = codec.compress(plaintext);

  const auto path = unique_path("zst_chunked", ".zst");
  write_bytes(path, compressed);

  CompressionHandler handler;
  handler.open(path, {.codec = Codec::Zstd});
  const auto all = handler.read_all();
  handler.close();

  CompressionHandler handler2;
  handler2.open(path, {.codec = Codec::Zstd});
  const auto chunked = read_chunked(handler2, 37);
  handler2.close();

  CHECK(all == plaintext);
  CHECK(chunked == plaintext);
  CHECK(chunked == all);
  fs::remove(path);
}

TEST_CASE("CompressionHandler gzip chunked read matches read_all") {
  const auto plaintext = pseudo_random_payload(3072, 88);
  const GzipCodec codec;
  const auto compressed = codec.compress(plaintext);

  const auto path = unique_path("gz_chunked", ".gz");
  write_bytes(path, compressed);

  CompressionHandler all_handler;
  all_handler.open(path, {.codec = Codec::Gzip});
  const auto all = all_handler.read_all();
  all_handler.close();

  CompressionHandler chunked_handler;
  chunked_handler.open(path, {.codec = Codec::Gzip});
  const auto chunked = read_chunked(chunked_handler, 41);
  chunked_handler.close();

  CHECK(all == plaintext);
  CHECK(chunked == all);
  fs::remove(path);
}

TEST_CASE("CompressionHandler explicit codec overrides extension") {
  const auto plaintext = pseudo_random_payload(512, 3);
  const ZstdCodec codec;
  const auto compressed = codec.compress(plaintext);

  const auto path = unique_path("mis_ext", ".gz");
  write_bytes(path, compressed);

  CompressionHandler handler;
  handler.open(path, {.codec = Codec::Zstd});
  const auto recovered = handler.read_all();
  handler.close();

  CHECK(recovered == plaintext);
  fs::remove(path);
}

TEST_CASE("CompressionHandler Auto requires known extension") {
  const auto path = unique_path("no_ext", ".bin");
  write_bytes(path, std::span<const std::byte>{});

  CompressionHandler handler;
  CHECK_THROWS_AS(handler.open(path, {.codec = Codec::Auto}), CodecError);
  fs::remove(path);
}

TEST_CASE("CompressionHandler open missing file throws system_error") {
  const auto path = test_root() / "missing.zst";
  fs::remove(path);

  CompressionHandler handler;
  CHECK_THROWS_AS(handler.open(path, {.codec = Codec::Zstd}), std::system_error);
}

TEST_CASE("CompressionHandler corrupt compressed input throws") {
  const auto path = unique_path("corrupt", ".zst");
  const std::vector<std::byte> garbage(128, std::byte{0xAB});
  write_bytes(path, garbage);

  CompressionHandler handler;
  handler.open(path, {.codec = Codec::Zstd});
  CHECK_THROWS_AS(static_cast<void>(handler.read_all()), CodecError);
  fs::remove(path);
}

TEST_CASE("CompressionHandler read_all throws when decompressed size exceeds max_decompress_size") {
  constexpr std::size_t kPlaintextBytes = 16 * 1024;
  constexpr std::size_t kMaxDecompress = 8 * 1024;

  const auto plaintext = pseudo_random_payload(kPlaintextBytes, 0xCA01);
  const ZstdCodec codec;
  const auto compressed = codec.compress(plaintext);

  const auto path = unique_path("cap", ".zst");
  write_bytes(path, compressed);

  CompressionHandler handler;
  ReadOptions opts;
  opts.codec = Codec::Zstd;
  opts.max_decompress_size = kMaxDecompress;
  handler.open(path, opts);

  CHECK_THROWS_AS(static_cast<void>(handler.read_all()), CodecError);
  handler.close();
  fs::remove(path);
}

TEST_CASE("CompressionHandler read throws when chunked delivery exceeds max_decompress_size") {
  constexpr std::size_t kPlaintextBytes = 12 * 1024;
  constexpr std::size_t kMaxDecompress = 8 * 1024;

  const auto plaintext = pseudo_random_payload(kPlaintextBytes, 0xCA02);
  const ZstdCodec codec;
  const auto compressed = codec.compress(plaintext);

  const auto path = unique_path("cap_chunked", ".zst");
  write_bytes(path, compressed);

  CompressionHandler handler;
  ReadOptions opts;
  opts.codec = Codec::Zstd;
  opts.max_decompress_size = kMaxDecompress;
  handler.open(path, opts);

  std::array<std::byte, 4096> buf{};
  std::size_t delivered = 0;
  CHECK_THROWS_AS(
      {
        while (true) {
          const auto result = handler.read(std::span(buf));
          REQUIRE(result.error == IoError::Ok);
          if (result.bytes == 0) {
            break;
          }
          delivered += result.bytes;
        }
      },
      CodecError);
  CHECK(delivered == kMaxDecompress);
  handler.close();
  fs::remove(path);
}

TEST_CASE("CompressionHandler read before open returns NotOpen") {
  CompressionHandler handler;
  std::array<std::byte, 8> buf{};
  const auto result = handler.read(std::span(buf));
  CHECK(result.error == IoError::NotOpen);
  CHECK(result.bytes == 0);
  CHECK_THROWS_AS(static_cast<void>(handler.read_all()), CodecError);
}

TEST_CASE("CompressionHandler injected MemoryReadBackend") {
  const auto plaintext = pseudo_random_payload(1024, 0xBEEF);
  const GzipCodec codec;
  const auto compressed = codec.compress(plaintext);

  MemoryReadBackend backend(compressed);
  CompressionHandler handler;
  handler.open(fs::path("ignored.gz"), {.codec = Codec::Gzip}, backend);
  const auto recovered = handler.read_all();
  handler.close();

  CHECK(recovered == plaintext);
}

TEST_CASE("CompressionHandler EOF returns zero bytes without throw") {
  const auto plaintext = pseudo_random_payload(256, 1);
  const ZstdCodec codec;
  const auto compressed = codec.compress(plaintext);

  const auto path = unique_path("eof", ".zst");
  write_bytes(path, compressed);

  CompressionHandler handler;
  handler.open(path, {.codec = Codec::Zstd});
  REQUIRE(handler.read_all() == plaintext);

  std::array<std::byte, 16> tail{};
  const auto eof_read = handler.read(std::span(tail));
  CHECK(eof_read.bytes == 0);
  CHECK(eof_read.error == IoError::Ok);
  handler.close();
  fs::remove(path);
}

TEST_CASE("CompressionHandler empty zstd round-trip") {
  const std::vector<std::byte> empty;
  const ZstdCodec codec;
  const auto compressed = codec.compress(empty);

  const auto path = unique_path("empty", ".zst");
  write_bytes(path, compressed);

  CompressionHandler handler;
  handler.open(path, {.codec = Codec::Zstd});
  const auto recovered = handler.read_all();
  handler.close();

  CHECK(recovered.empty());
  fs::remove(path);
}
