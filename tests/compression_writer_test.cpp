#include "doctest.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

#include "compression_handler/codec_error.hpp"
#include "compression_handler/compression_reader.hpp"
#include "compression_handler/compression_writer.hpp"

namespace fs = std::filesystem;

namespace {

using compression_handler::Codec;
using compression_handler::CodecError;
using compression_handler::CompressionReader;
using compression_handler::CompressionWriter;
using compression_handler::FileOpenMode;
using compression_handler::IoError;
using compression_handler::LocalFileBackend;
using compression_handler::ReadOptions;
using compression_handler::StorageBackend;
using compression_handler::WriteOptions;

fs::path test_root() {
  const auto root = fs::temp_directory_path() / "compression_handler_writer_tests";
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

std::vector<std::byte> read_all_from_path(const fs::path& path, Codec codec) {
  CompressionReader reader;
  reader.open(path, ReadOptions{.codec = codec});
  const auto recovered = reader.read_all();
  reader.close();
  return recovered;
}

void write_chunked(CompressionWriter& writer, std::span<const std::byte> data,
                   std::size_t chunk_size) {
  std::size_t offset = 0;
  while (offset < data.size()) {
    const std::size_t n = std::min(chunk_size, data.size() - offset);
    const auto result =
        writer.write(std::span<const std::byte>(data.data() + offset, n));
    REQUIRE(result.error == IoError::Ok);
    REQUIRE(result.bytes == n);
    offset += n;
  }
}

class MemoryWriteBackend final : public StorageBackend {
 public:
  void open(const fs::path&, FileOpenMode mode) override {
    if (mode != FileOpenMode::Write) {
      throw CodecError("MemoryWriteBackend supports Write only");
    }
    write_sizes_.clear();
    data_.clear();
    open_ = true;
  }

  compression_handler::IoResult read(std::byte*, std::size_t) override {
    return {0, IoError::WrongMode};
  }

  compression_handler::IoResult write(const std::byte* data, std::size_t size) override {
    if (!open_) {
      return {0, IoError::NotOpen};
    }
    write_sizes_.push_back(size);
    data_.insert(data_.end(), data, data + static_cast<std::ptrdiff_t>(size));
    return {size, IoError::Ok};
  }

  void close() override { open_ = false; }
  bool is_open() const noexcept override { return open_; }

  const std::vector<std::size_t>& write_sizes() const { return write_sizes_; }
  const std::vector<std::byte>& data() const { return data_; }

 private:
  std::vector<std::byte> data_;
  std::vector<std::size_t> write_sizes_;
  bool open_ = false;
};

}  // namespace

TEST_CASE("CompressionWriter zstd round-trip via CompressionReader") {
  const auto plaintext = pseudo_random_payload(2048, 0x7A5D);
  const auto path = unique_path("zst_write", ".zst");

  CompressionWriter writer;
  writer.open(path, {.codec = Codec::Auto});
  writer.write_all(plaintext);
  writer.close();

  const auto recovered = read_all_from_path(path, Codec::Zstd);
  CHECK(recovered == plaintext);
  fs::remove(path);
}

TEST_CASE("CompressionWriter gzip round-trip via CompressionReader") {
  const auto plaintext = pseudo_random_payload(2048, 0xB01);
  const auto path = unique_path("gz_write", ".gz");

  CompressionWriter writer;
  writer.open(path, WriteOptions{.codec = Codec::Auto});
  writer.write_all(plaintext);
  writer.close();

  const auto recovered = read_all_from_path(path, Codec::Gzip);
  CHECK(recovered == plaintext);
  fs::remove(path);
}

TEST_CASE("CompressionWriter chunked write matches write_all") {
  const auto plaintext = pseudo_random_payload(4096, 77);
  const auto path_all = unique_path("zst_chunked_all", ".zst");
  const auto path_chunked = unique_path("zst_chunked_parts", ".zst");

  CompressionWriter writer_all;
  writer_all.open(path_all, {.codec = Codec::Zstd});
  writer_all.write_all(plaintext);
  writer_all.close();

  CompressionWriter writer_chunked;
  writer_chunked.open(path_chunked, {.codec = Codec::Zstd});
  write_chunked(writer_chunked, plaintext, 37);
  writer_chunked.close();

  CHECK(read_all_from_path(path_all, Codec::Zstd) == plaintext);
  CHECK(read_all_from_path(path_chunked, Codec::Zstd) == plaintext);
  fs::remove(path_all);
  fs::remove(path_chunked);
}

TEST_CASE("CompressionWriter gzip chunked write matches write_all") {
  const auto plaintext = pseudo_random_payload(3072, 88);
  const auto path = unique_path("gz_chunked", ".gz");

  CompressionWriter writer;
  writer.open(path, {.codec = Codec::Gzip});
  write_chunked(writer, plaintext, 41);
  writer.close();

  CHECK(read_all_from_path(path, Codec::Gzip) == plaintext);
  fs::remove(path);
}

TEST_CASE("CompressionWriter explicit codec overrides extension") {
  const auto plaintext = pseudo_random_payload(512, 3);
  const auto path = unique_path("mis_ext", ".gz");

  CompressionWriter writer;
  writer.open(path, {.codec = Codec::Zstd});
  writer.write_all(plaintext);
  writer.close();

  CHECK(read_all_from_path(path, Codec::Zstd) == plaintext);
  fs::remove(path);
}

TEST_CASE("CompressionWriter Auto requires known extension") {
  const auto path = unique_path("no_ext", ".bin");

  CompressionWriter writer;
  CHECK_THROWS_AS(writer.open(path, {.codec = Codec::Auto}), CodecError);
}

TEST_CASE("CompressionWriter empty zstd round-trip") {
  const std::vector<std::byte> empty;
  const auto path = unique_path("empty", ".zst");

  CompressionWriter writer;
  writer.open(path, {.codec = Codec::Zstd});
  writer.close();

  CHECK(read_all_from_path(path, Codec::Zstd).empty());
  fs::remove(path);
}

TEST_CASE("CompressionWriter write before open returns NotOpen") {
  CompressionWriter writer;
  const std::array<std::byte, 4> buf{std::byte{1}};
  const auto result = writer.write(std::span<const std::byte>(buf));
  CHECK(result.error == IoError::NotOpen);
  CHECK(result.bytes == 0);
  CHECK_THROWS_AS(writer.write_all(buf), CodecError);
}

class MemoryReadFromVectorBackend final : public StorageBackend {
 public:
  explicit MemoryReadFromVectorBackend(std::vector<std::byte> data) : data_(std::move(data)) {}

  void open(const fs::path&, FileOpenMode mode) override {
    if (mode != FileOpenMode::Read) {
      throw CodecError("MemoryReadFromVectorBackend supports Read only");
    }
    pos_ = 0;
    open_ = true;
  }

  compression_handler::IoResult read(std::byte* data, std::size_t size) override {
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

  compression_handler::IoResult write(const std::byte*, std::size_t) override {
    return {0, IoError::WrongMode};
  }

  void close() override { open_ = false; }
  bool is_open() const noexcept override { return open_; }

 private:
  std::vector<std::byte> data_;
  std::size_t pos_ = 0;
  bool open_ = false;
};

TEST_CASE("CompressionWriter flush threshold produces multiple backend writes") {
  const auto plaintext = pseudo_random_payload(32 * 1024, 0xF100);

  MemoryWriteBackend backend;
  CompressionWriter writer;
  WriteOptions opts;
  opts.codec = Codec::Gzip;
  opts.compressed_flush_size = 1;
  writer.open(fs::path("ignored.gz"), opts, backend);
  write_chunked(writer, plaintext, 256);
  writer.close();

  CHECK(backend.write_sizes().size() >= 2U);
  REQUIRE_FALSE(backend.data().empty());

  MemoryReadFromVectorBackend read_backend(backend.data());
  CompressionReader reader;
  reader.open(fs::path("ignored.gz"), {.codec = Codec::Gzip}, read_backend);
  CHECK(reader.read_all() == plaintext);
  reader.close();
}

TEST_CASE("CompressionWriter many single-byte writes round-trip") {
  constexpr std::size_t kBytes = 16 * 1024;
  const auto plaintext = pseudo_random_payload(kBytes, 0x1B17);
  const auto path = unique_path("single_byte", ".zst");

  CompressionWriter writer;
  WriteOptions opts;
  opts.codec = Codec::Zstd;
  opts.plain_feed_size = 4096;
  writer.open(path, opts);

  for (std::size_t i = 0; i < plaintext.size(); ++i) {
    const auto result = writer.write(std::span<const std::byte>(&plaintext[i], 1));
    REQUIRE(result.error == IoError::Ok);
    REQUIRE(result.bytes == 1);
  }
  writer.close();

  CHECK(read_all_from_path(path, Codec::Zstd) == plaintext);
  fs::remove(path);
}

TEST_CASE("CompressionWriter char pointer overload") {
  const std::string text = "hello gzip";
  const auto path = unique_path("char_ptr", ".gz");

  CompressionWriter writer;
  writer.open(path, {.codec = Codec::Gzip});
  const auto result = writer.write(text.data(), text.size());
  REQUIRE(result.ok());
  REQUIRE(result.bytes == text.size());
  writer.close();

  const auto recovered = read_all_from_path(path, Codec::Gzip);
  REQUIRE(recovered.size() == text.size());
  std::string recovered_text(reinterpret_cast<const char*>(recovered.data()),
                             recovered.size());
  CHECK(recovered_text == text);
  fs::remove(path);
}
