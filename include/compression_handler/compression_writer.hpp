#pragma once

/// @file compression_writer.hpp
/// @warning EXPERIMENTAL — CompressionWriter write path; unstable until Phase 5 polish.
/// @see specs/2026-06-03_compression-writer-write-path/
///
/// Holds up to @c WriteOptions::plain_feed_size bytes of plaintext in a fixed buffer (allocated once
/// per @c open). Larger @c write spans flush pending plaintext and are fed to the codec directly.
///
/// Buffered compressed output: when the internal buffer reaches @c WriteOptions::compressed_flush_size,
/// the full buffer is written to @c StorageBackend. @c close() flushes any pending plaintext, finishes
/// the frame, and writes any compressed remainder.

#include <cstddef>
#include <filesystem>
#include <span>
#include <vector>

#include "compression_handler/backend.hpp"
#include "compression_handler/codec.hpp"

namespace compression_handler {

struct WriteOptions {
  Codec codec = Codec::Auto;
  /// Coalesce plaintext smaller than this before @c feed (default 64 KiB). @c 0 uses default.
  std::size_t plain_feed_size = 64 * 1024;
  /// Write buffered compressed bytes to @c StorageBackend when buffer reaches this size (default 64 KiB).
  std::size_t compressed_flush_size = 64 * 1024;
};

/// Writes plaintext to a compressed stream via @c StorageBackend + codec compress session.
class CompressionWriter {
 public:
  CompressionWriter() = default;
  ~CompressionWriter();

  CompressionWriter(const CompressionWriter&) = delete;
  CompressionWriter& operator=(const CompressionWriter&) = delete;

  CompressionWriter(CompressionWriter&& other) noexcept;
  CompressionWriter& operator=(CompressionWriter&& other) noexcept;

  /// Opens @p path for write (truncates). Uses @p backend (must outlive this writer until @c close).
  /// @throws std::system_error on backend open failure.
  /// @throws CodecError on invalid codec selection.
  void open(const std::filesystem::path& path, WriteOptions options, StorageBackend& backend);

  /// Opens @p path using an internal @c LocalFileBackend.
  void open(const std::filesystem::path& path, WriteOptions options);

  /// Queues plaintext (coalesced when small); may flush compressed data when the compressed buffer is full.
  /// On backend write failure returns @c IoError::IoFailure (caller should @c close).
  /// @throws CodecError on compress failure.
  [[nodiscard]] IoResult write(std::span<const std::byte> src);

  [[nodiscard]] IoResult write(const char* src, std::size_t len);

  /// Writes all of @p src. @throws CodecError if not open or write fails.
  void write_all(std::span<const std::byte> src);

  /// Finishes compress session, flushes remainder, closes backend. Idempotent.
  void close();

  [[nodiscard]] bool is_open() const noexcept { return backend_ != nullptr; }

 private:
  void open_impl(const std::filesystem::path& path, WriteOptions options, StorageBackend& backend,
                 bool backend_owned);
  Codec resolve_codec(const std::filesystem::path& path, WriteOptions options) const;
  void begin_compress_session(Codec codec);
  [[nodiscard]] IoResult feed_plaintext(std::span<const std::byte> chunk);
  [[nodiscard]] IoResult flush_pending_plain();
  void append_compressed(std::span<const std::byte> chunk);
  [[nodiscard]] IoResult drain_codec_output();
  [[nodiscard]] IoResult flush_compressed_buffer();
  [[nodiscard]] IoResult write_buffered_to_backend();

  StorageBackend* backend_ = nullptr;
  LocalFileBackend owned_backend_;
  bool backend_owned_ = false;

  class CodecState;
  CodecState* codec_state_ = nullptr;

  std::vector<std::byte> plain_buf_;
  std::size_t plain_pending_ = 0;
  std::vector<std::byte> compressed_buf_;
  WriteOptions options_{};

  bool compress_finished_ = false;
};

}  // namespace compression_handler
