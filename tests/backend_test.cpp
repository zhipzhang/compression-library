#include "doctest.h"

#include <array>
#include <cstddef>
#include <filesystem>
#include <cstdlib>
#include <string>
#include <system_error>
#include <vector>

#include "compression_handler/backend.hpp"

namespace fs = std::filesystem;
using compression_handler::FileOpenMode;
using compression_handler::IoError;
using compression_handler::LocalFileBackend;

namespace {

fs::path test_root() {
  auto root = fs::temp_directory_path() / "compression_handler_backend_tests";
  fs::create_directories(root);
  return root;
}

fs::path unique_path(const char* name) {
  return test_root() / (std::string{name} + "_" + std::to_string(std::rand()));
}

std::vector<std::byte> bytes(std::initializer_list<uint8_t> values) {
  std::vector<std::byte> out;
  out.reserve(values.size());
  for (uint8_t v : values) {
    out.push_back(static_cast<std::byte>(v));
  }
  return out;
}

void write_file(const fs::path& path, const std::vector<std::byte>& payload) {
  LocalFileBackend backend;
  backend.open(path, FileOpenMode::Write);
  const auto result = backend.write(payload.data(), payload.size());
  REQUIRE(result.ok());
  REQUIRE(result.bytes == payload.size());
  backend.close();
}

std::vector<std::byte> read_file(const fs::path& path) {
  LocalFileBackend backend;
  backend.open(path, FileOpenMode::Read);
  std::vector<std::byte> buffer(256);
  std::vector<std::byte> out;
  for (;;) {
    const auto result = backend.read(buffer.data(), buffer.size());
    REQUIRE(result.ok());
    out.insert(out.end(), buffer.begin(), buffer.begin() + static_cast<std::ptrdiff_t>(result.bytes));
    if (result.bytes < buffer.size()) {
      break;
    }
  }
  backend.close();
  return out;
}

}  // namespace

TEST_CASE("local backend round-trip") {
  const auto path = unique_path("roundtrip");
  const auto payload = bytes({0xDE, 0xAD, 0xBE, 0xEF, 0x00, 0xFF});

  write_file(path, payload);
  const auto read_back = read_file(path);
  CHECK(read_back == payload);

  fs::remove(path);
}

TEST_CASE("open read on missing file throws system_error") {
  const auto path = test_root() / "does_not_exist.bin";
  fs::remove(path);

  LocalFileBackend backend;
  CHECK_THROWS_AS(backend.open(path, FileOpenMode::Read), std::system_error);
}

TEST_CASE("write truncates existing file") {
  const auto path = unique_path("truncate");
  write_file(path, bytes({1, 2, 3}));
  write_file(path, bytes({9}));
  CHECK(read_file(path) == bytes({9}));
  fs::remove(path);
}

TEST_CASE("read at eof returns zero bytes without throw") {
  const auto path = unique_path("eof");
  write_file(path, bytes({0x01}));

  LocalFileBackend backend;
  backend.open(path, FileOpenMode::Read);

  std::array<std::byte, 8> buffer{};
  const auto first = backend.read(buffer.data(), buffer.size());
  REQUIRE(first.ok());
  CHECK(first.bytes == 1);

  const auto second = backend.read(buffer.data(), buffer.size());
  CHECK(second.ok());
  CHECK(second.bytes == 0);
  CHECK(second.error == IoError::Ok);

  backend.close();
  fs::remove(path);
}

TEST_CASE("write creates nested parent directories") {
  const auto path = unique_path("nested") / "a" / "b" / "file.dat";
  fs::remove_all(path.parent_path().parent_path().parent_path());

  LocalFileBackend backend;
  backend.open(path, FileOpenMode::Write);
  const auto payload = bytes({0x42});
  const auto written = backend.write(payload.data(), payload.size());
  REQUIRE(written.ok());
  backend.close();

  CHECK(fs::exists(path));
  CHECK(read_file(path) == payload);

  fs::remove_all(path.parent_path().parent_path().parent_path());
}

TEST_CASE("read on write-only backend returns WrongMode") {
  const auto path = unique_path("wrong_mode");
  LocalFileBackend backend;
  backend.open(path, FileOpenMode::Write);

  std::array<std::byte, 4> buffer{};
  const auto result = backend.read(buffer.data(), buffer.size());
  CHECK(result.bytes == 0);
  CHECK(result.error == IoError::WrongMode);

  backend.close();
  fs::remove(path);
}

TEST_CASE("write on read-only backend returns WrongMode") {
  const auto path = unique_path("wrong_mode_read");
  write_file(path, bytes({1}));

  LocalFileBackend backend;
  backend.open(path, FileOpenMode::Read);

  const std::array<std::byte, 1> byte{std::byte{0x02}};
  const auto result = backend.write(byte.data(), byte.size());
  CHECK(result.bytes == 0);
  CHECK(result.error == IoError::WrongMode);

  backend.close();
  fs::remove(path);
}

TEST_CASE("read when not open returns NotOpen") {
  LocalFileBackend backend;
  std::array<std::byte, 1> buffer{};
  const auto result = backend.read(buffer.data(), buffer.size());
  CHECK(result.error == IoError::NotOpen);
}
