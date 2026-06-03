#pragma once

/// @file compression_handler.hpp
/// @warning EXPERIMENTAL — CompressionHandler read path; unstable until Phase 5 polish.
/// @see specs/2026-06-02_compression-handler-read-path/

#include <cstddef>
#include <filesystem>
#include <span>
#include <vector>

#include "compression_reader/backend.hpp"

namespace compression_reader {

/// Codec for read mode. @c Auto infers @c .zst / @c .gz only; otherwise pass @c Zstd or @c Gzip.
enum class Codec { Auto, Zstd, Gzip };

/// Default cap on total decompressed bytes for @c ReadOptions (100 MiB).
inline constexpr std::size_t kDefaultMaxDecompressSize = 100U * 1024U * 1024U;

struct ReadOptions {
  Codec codec = Codec::Auto;
  /// Bytes read from @c StorageBackend per decompress step (default 64 KiB).
  std::size_t compressed_read_size = 64 * 1024;
  /// Cap on total decompressed bytes (default @c kDefaultMaxDecompressSize). @c 0 means no
  /// explicit cap from options (env or unlimited via @c SessionOutputBuffer). Overridden by
  /// @c MAXIMUM_OUTPUT_BUFFER_SIZE when that env var is set.
  std::size_t max_decompress_size = kDefaultMaxDecompressSize;
};

/// Reads decompressed data from a compressed stream via @c StorageBackend + codec session.
class CompressionHandler {
 public:
  CompressionHandler() = default;
  ~CompressionHandler();

  CompressionHandler(const CompressionHandler&) = delete;
  CompressionHandler& operator=(const CompressionHandler&) = delete;

  CompressionHandler(CompressionHandler&& other) noexcept;
  CompressionHandler& operator=(CompressionHandler&& other) noexcept;

  /// Opens @p path for read. Uses @p backend (must outlive this handler until @c close).
  /// @throws std::system_error on backend open failure.
  /// @throws CodecError on invalid codec selection.
  void open(const std::filesystem::path& path, ReadOptions options, StorageBackend& backend);

  /// Opens @p path using an internal @c LocalFileBackend.
  void open(const std::filesystem::path& path, ReadOptions options);

  /// Copies decompressed bytes into @p dest. @c bytes == 0 at EOF with @c IoError::Ok.
  /// @throws CodecError on decompress failure.
  [[nodiscard]] IoResult read(std::span<std::byte> dest);

  /// Same as @c read(span) over a writable @p dest buffer of @p len bytes.
  [[nodiscard]] IoResult read(char* dest, std::size_t len);

  /// Reads the entire decompressed stream. Throws if total size exceeds the configured cap.
  /// @throws CodecError on decompress failure or size cap exceeded.
  [[nodiscard]] std::vector<std::byte> read_all();

  /// Ends decompress session and closes the backend. Idempotent.
  void close();

  [[nodiscard]] bool is_open() const noexcept { return backend_ != nullptr; }

 private:
  void open_impl(const std::filesystem::path& path, ReadOptions options, StorageBackend& backend,
                 bool backend_owned);
  Codec resolve_codec(const std::filesystem::path& path, ReadOptions options) const;
  void begin_decompress_session(Codec codec);
  void finish_decompress_session(std::span<std::byte> dest, std::size_t* written_out);
  [[nodiscard]] std::size_t copy_to_dest_or_pending(std::span<const std::byte> src,
                                                    std::span<std::byte> dest, std::size_t written);
  void deliver_plaintext(std::size_t nbytes);
  void check_plaintext_cap(std::size_t additional) const;
  [[nodiscard]] std::size_t effective_max_decompress_size() const;

  StorageBackend* backend_ = nullptr;
  LocalFileBackend owned_backend_;
  bool backend_owned_ = false;

  class CodecState;
  CodecState* codec_state_ = nullptr;

  std::vector<std::byte> pending_plain_;
  std::vector<std::byte> compressed_buf_;
  ReadOptions options_{};
  std::size_t total_plaintext_delivered_ = 0;

  bool backend_exhausted_ = false;
  bool decompress_finished_ = false;
};

}  // namespace compression_reader
