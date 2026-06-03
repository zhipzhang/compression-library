#pragma once

/// @file backend.hpp
/// @warning EXPERIMENTAL — storage backend API; unstable until Phase 5 polish.
/// @see specs/2026-06-01_local-uncompressed-io/

#include <cstddef>
#include <filesystem>
#include <system_error>

namespace compression_handler {

enum class FileOpenMode { Read, Write };

enum class IoError {
  Ok = 0,
  NotOpen,
  WrongMode,
  IoFailure,
};

struct IoResult {
  std::size_t bytes = 0;
  IoError error = IoError::Ok;

  bool ok() const noexcept { return error == IoError::Ok; }
};

/// Abstract storage backend: open, read, write, close (no seek in Phase 1).
class StorageBackend {
 public:
  virtual ~StorageBackend() = default;

  StorageBackend(const StorageBackend&) = delete;
  StorageBackend& operator=(const StorageBackend&) = delete;

  /// @throws std::system_error on failure. Write mode truncates and creates parent directories.
  virtual void open(const std::filesystem::path& path, FileOpenMode mode) = 0;

  /// Read up to @p size bytes. Short read at EOF returns fewer bytes with IoError::Ok.
  virtual IoResult read(std::byte* data, std::size_t size) = 0;

  virtual IoResult write(const std::byte* data, std::size_t size) = 0;

  /// Idempotent when not open. @throws std::system_error if the platform close fails.
  virtual void close() = 0;

  virtual bool is_open() const noexcept = 0;

 protected:
  StorageBackend() = default;
};

/// Local filesystem backend using stdio (fopen/fread/fwrite).
class LocalFileBackend final : public StorageBackend {
 public:
  LocalFileBackend() = default;
  ~LocalFileBackend() noexcept override;

  LocalFileBackend(const LocalFileBackend&) = delete;
  LocalFileBackend& operator=(const LocalFileBackend&) = delete;

  LocalFileBackend(LocalFileBackend&& other) noexcept;
  LocalFileBackend& operator=(LocalFileBackend&& other) noexcept;

  void open(const std::filesystem::path& path, FileOpenMode mode) override;
  IoResult read(std::byte* data, std::size_t size) override;
  IoResult write(const std::byte* data, std::size_t size) override;
  void close() override;
  bool is_open() const noexcept override;

 private:
  void reset() noexcept;

  struct StdioFile;
  StdioFile* file_ = nullptr;
  FileOpenMode mode_ = FileOpenMode::Read;
};

}  // namespace compression_handler
