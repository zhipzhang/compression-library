#include "compression_handler/compression_writer.hpp"

#include <compression_handler/codec_error.hpp>
#include <compression_handler/detail/codec_session.hpp>

#include <algorithm>
#include <array>
#include <cstring>
#include <string>
#include <utility>

namespace compression_handler {

struct CompressionWriter::CodecState {
  detail::CodecSession session;
};

CompressionWriter::~CompressionWriter() { close(); }

CompressionWriter::CompressionWriter(CompressionWriter&& other) noexcept
    : backend_(other.backend_),
      owned_backend_(std::move(other.owned_backend_)),
      backend_owned_(other.backend_owned_),
      codec_state_(other.codec_state_),
      plain_buf_(std::move(other.plain_buf_)),
      plain_pending_(other.plain_pending_),
      compressed_buf_(std::move(other.compressed_buf_)),
      options_(other.options_),
      compress_finished_(other.compress_finished_) {
  other.plain_pending_ = 0;
  other.backend_ = nullptr;
  other.codec_state_ = nullptr;
  other.backend_owned_ = false;
  other.compress_finished_ = false;
  if (backend_owned_ && backend_ == &other.owned_backend_) {
    backend_ = &owned_backend_;
  }
}

CompressionWriter& CompressionWriter::operator=(CompressionWriter&& other) noexcept {
  if (this != &other) {
    close();
    backend_ = other.backend_;
    owned_backend_ = std::move(other.owned_backend_);
    backend_owned_ = other.backend_owned_;
    codec_state_ = other.codec_state_;
    plain_buf_ = std::move(other.plain_buf_);
    plain_pending_ = other.plain_pending_;
    compressed_buf_ = std::move(other.compressed_buf_);
    options_ = other.options_;
    compress_finished_ = other.compress_finished_;

    other.plain_pending_ = 0;
    other.backend_ = nullptr;
    other.codec_state_ = nullptr;
    other.backend_owned_ = false;
    other.compress_finished_ = false;

    if (backend_owned_ && backend_ == &other.owned_backend_) {
      backend_ = &owned_backend_;
    }
  }
  return *this;
}

void CompressionWriter::open(const std::filesystem::path& path, WriteOptions options,
                             StorageBackend& backend) {
  open_impl(path, options, backend, false);
}

void CompressionWriter::open(const std::filesystem::path& path, WriteOptions options) {
  owned_backend_ = LocalFileBackend{};
  open_impl(path, options, owned_backend_, true);
}

void CompressionWriter::open_impl(const std::filesystem::path& path, WriteOptions options,
                                  StorageBackend& backend, bool backend_owned) {
  close();

  backend_ = &backend;
  backend_owned_ = backend_owned;
  options_ = options;
  if (options_.plain_feed_size == 0) {
    options_.plain_feed_size = 64 * 1024;
  }
  if (options_.compressed_flush_size == 0) {
    options_.compressed_flush_size = 64 * 1024;
  }

  backend_->open(path, FileOpenMode::Write);

  const Codec selected = resolve_codec(path, options_);
  codec_state_ = new CodecState{detail::CodecSession{}};
  begin_compress_session(selected);

  plain_buf_.resize(options_.plain_feed_size);
  plain_pending_ = 0;
  compressed_buf_.clear();
  compress_finished_ = false;
}

Codec CompressionWriter::resolve_codec(const std::filesystem::path& path,
                                       WriteOptions options) const {
  if (options.codec == Codec::Zstd) {
    return Codec::Zstd;
  }
  if (options.codec == Codec::Gzip) {
    return Codec::Gzip;
  }

  const std::string ext = path.extension().string();
  if (ext == ".zst") {
    return Codec::Zstd;
  }
  if (ext == ".gz") {
    return Codec::Gzip;
  }

  throw CodecError(
      "cannot infer codec from path extension; set WriteOptions::codec to Zstd or Gzip");
}

void CompressionWriter::begin_compress_session(Codec codec) {
  codec_state_->session.begin_compress(codec);
}

void CompressionWriter::append_compressed(std::span<const std::byte> chunk) {
  if (chunk.empty()) {
    return;
  }
  compressed_buf_.insert(compressed_buf_.end(), chunk.begin(), chunk.end());
}

IoResult CompressionWriter::drain_codec_output() {
  if (codec_state_ == nullptr || compress_finished_) {
    return {0, IoError::Ok};
  }

  const std::size_t chunk = options_.compressed_flush_size;
  for (;;) {
    const std::span<const std::byte> ready = codec_state_->session.consume(chunk);
    if (ready.empty()) {
      break;
    }
    append_compressed(ready);
    const IoResult flush = flush_compressed_buffer();
    if (flush.error != IoError::Ok) {
      return flush;
    }
  }
  return {0, IoError::Ok};
}

IoResult CompressionWriter::feed_plaintext(std::span<const std::byte> chunk) {
  if (chunk.empty()) {
    return {0, IoError::Ok};
  }
  codec_state_->session.feed(chunk);
  return drain_codec_output();
}

IoResult CompressionWriter::flush_pending_plain() {
  if (plain_pending_ == 0) {
    return {0, IoError::Ok};
  }
  const IoResult fed =
      feed_plaintext(std::span<const std::byte>(plain_buf_.data(), plain_pending_));
  plain_pending_ = 0;
  return fed;
}

IoResult CompressionWriter::write_buffered_to_backend() {
  if (compressed_buf_.empty()) {
    return {0, IoError::Ok};
  }

  const IoResult result =
      backend_->write(compressed_buf_.data(), compressed_buf_.size());
  if (!result.ok() || result.bytes != compressed_buf_.size()) {
    return {0, IoError::IoFailure};
  }

  compressed_buf_.clear();
  return {result.bytes, IoError::Ok};
}

IoResult CompressionWriter::flush_compressed_buffer() {
  while (compressed_buf_.size() >= options_.compressed_flush_size) {
    const IoResult result = write_buffered_to_backend();
    if (result.error != IoError::Ok) {
      return result;
    }
  }
  return {0, IoError::Ok};
}

IoResult CompressionWriter::write(const char* src, std::size_t len) {
  return write(std::span(reinterpret_cast<const std::byte*>(src), len));
}

IoResult CompressionWriter::write(std::span<const std::byte> src) {
  if (backend_ == nullptr || codec_state_ == nullptr || compress_finished_) {
    return {0, IoError::NotOpen};
  }

  if (src.empty()) {
    return {0, IoError::Ok};
  }

  const std::size_t cap = plain_buf_.size();

  if (src.size() > cap) {
    const IoResult pending = flush_pending_plain();
    if (pending.error != IoError::Ok) {
      return {0, IoError::IoFailure};
    }
    const IoResult fed = feed_plaintext(src);
    if (fed.error != IoError::Ok) {
      return {0, IoError::IoFailure};
    }
    return {src.size(), IoError::Ok};
  }

  if (plain_pending_ + src.size() > cap) {
    const IoResult pending = flush_pending_plain();
    if (pending.error != IoError::Ok) {
      return {0, IoError::IoFailure};
    }
  }

  std::memcpy(plain_buf_.data() + plain_pending_, src.data(), src.size());
  plain_pending_ += src.size();

  if (plain_pending_ == cap) {
    const IoResult fed = feed_plaintext(std::span<const std::byte>(plain_buf_.data(), cap));
    plain_pending_ = 0;
    if (fed.error != IoError::Ok) {
      return {0, IoError::IoFailure};
    }
  }

  return {src.size(), IoError::Ok};
}

void CompressionWriter::write_all(std::span<const std::byte> src) {
  std::array<std::byte, 4096> stack{};
  std::size_t offset = 0;

  while (offset < src.size()) {
    const std::size_t n =
        std::min(stack.size(), src.size() - offset);
    const IoResult result = write(
        std::span<const std::byte>(src.data() + offset, n));
    if (result.error == IoError::NotOpen) {
      throw CodecError("write_all called without an open CompressionWriter");
    }
    if (result.error != IoError::Ok) {
      throw CodecError("write failed during write_all");
    }
    offset += result.bytes;
  }
}

void CompressionWriter::close() {
  if (backend_ == nullptr) {
    return;
  }

  if (codec_state_ != nullptr && !compress_finished_) {
    try {
      const IoResult plain = flush_pending_plain();
      if (plain.error != IoError::Ok) {
        throw CodecError("failed to flush plaintext before close");
      }

      std::vector<std::byte> tail = codec_state_->session.finish();
      compress_finished_ = true;
      append_compressed(tail);
      const IoResult remainder = write_buffered_to_backend();
      if (remainder.error != IoError::Ok) {
        throw CodecError("failed to flush compressed output on close");
      }
    } catch (...) {
      if (codec_state_ != nullptr) {
        codec_state_->session.reset();
      }
      compress_finished_ = true;
      if (backend_->is_open()) {
        backend_->close();
      }
      delete codec_state_;
      codec_state_ = nullptr;
      backend_ = nullptr;
      backend_owned_ = false;
      plain_pending_ = 0;
      compressed_buf_.clear();
      throw;
    }
  }

  if (backend_->is_open()) {
    backend_->close();
  }

  if (codec_state_ != nullptr) {
    codec_state_->session.reset();
    delete codec_state_;
    codec_state_ = nullptr;
  }

  backend_ = nullptr;
  backend_owned_ = false;
  plain_pending_ = 0;
  compressed_buf_.clear();
  compress_finished_ = false;
}

}  // namespace compression_handler
