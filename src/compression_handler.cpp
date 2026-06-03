#include "compression_reader/compression_handler.hpp"

#include <compression_reader/detail/session_output_buffer.hpp>
#include <compression_reader/gzip_codec.hpp>
#include <compression_reader/zstd_codec.hpp>

#include <algorithm>
#include <array>
#include <string>
#include <utility>
#include <variant>

namespace compression_reader {
namespace {

struct CodecSession {
  std::variant<ZstdCodec, GzipCodec> codec;

  void begin(Codec active) {
    if (active == Codec::Zstd) {
      codec.emplace<ZstdCodec>();
      std::get<ZstdCodec>(codec).begin_decompress();
    } else {
      codec.emplace<GzipCodec>();
      std::get<GzipCodec>(codec).begin_decompress();
    }
  }

  void feed(std::span<const std::byte> chunk) {
    std::visit([&](auto& c) { c.feed(chunk); }, codec);
  }

  [[nodiscard]] std::span<const std::byte> consume(std::size_t max_bytes) {
    return std::visit([&](auto& c) { return c.consume(max_bytes); }, codec);
  }

  std::vector<std::byte> finish() {
    return std::visit([](auto& c) { return c.finish(); }, codec);
  }

  void reset() { codec = std::variant<ZstdCodec, GzipCodec>{}; }
};

}  // namespace

struct CompressionHandler::CodecState {
  CodecSession session;
  detail::SessionOutputBuffer decompressed_limit;
};

CompressionHandler::~CompressionHandler() { close(); }

CompressionHandler::CompressionHandler(CompressionHandler&& other) noexcept
    : backend_(other.backend_),
      owned_backend_(std::move(other.owned_backend_)),
      backend_owned_(other.backend_owned_),
      codec_state_(other.codec_state_),
      pending_plain_(std::move(other.pending_plain_)),
      compressed_buf_(std::move(other.compressed_buf_)),
      options_(other.options_),
      total_plaintext_delivered_(other.total_plaintext_delivered_),
      backend_exhausted_(other.backend_exhausted_),
      decompress_finished_(other.decompress_finished_) {
  other.backend_ = nullptr;
  other.codec_state_ = nullptr;
  other.backend_owned_ = false;
  other.backend_exhausted_ = false;
  other.decompress_finished_ = false;
  if (backend_owned_ && backend_ == &other.owned_backend_) {
    backend_ = &owned_backend_;
  }
}

CompressionHandler& CompressionHandler::operator=(CompressionHandler&& other) noexcept {
  if (this != &other) {
    close();
    backend_ = other.backend_;
    owned_backend_ = std::move(other.owned_backend_);
    backend_owned_ = other.backend_owned_;
    codec_state_ = other.codec_state_;
    pending_plain_ = std::move(other.pending_plain_);
    compressed_buf_ = std::move(other.compressed_buf_);
    options_ = other.options_;
    total_plaintext_delivered_ = other.total_plaintext_delivered_;
    backend_exhausted_ = other.backend_exhausted_;
    decompress_finished_ = other.decompress_finished_;

    other.backend_ = nullptr;
    other.codec_state_ = nullptr;
    other.backend_owned_ = false;
    other.backend_exhausted_ = false;
    other.decompress_finished_ = false;

    if (backend_owned_ && backend_ == &other.owned_backend_) {
      backend_ = &owned_backend_;
    }
  }
  return *this;
}

void CompressionHandler::open(const std::filesystem::path& path, ReadOptions options,
                              StorageBackend& backend) {
  open_impl(path, options, backend, false);
}

void CompressionHandler::open(const std::filesystem::path& path, ReadOptions options) {
  owned_backend_ = LocalFileBackend{};
  open_impl(path, options, owned_backend_, true);
}

void CompressionHandler::open_impl(const std::filesystem::path& path, ReadOptions options,
                                     StorageBackend& backend, bool backend_owned) {
  close();

  backend_ = &backend;
  backend_owned_ = backend_owned;
  options_ = options;
  if (options_.compressed_read_size == 0) {
    options_.compressed_read_size = 64 * 1024;
  }
  compressed_buf_.resize(options_.compressed_read_size);

  backend_->open(path, FileOpenMode::Read);

  const Codec selected = resolve_codec(path, options_);
  codec_state_ =
      new CodecState{CodecSession{}, detail::SessionOutputBuffer(options_.max_decompress_size)};
  begin_decompress_session(selected);

  backend_exhausted_ = false;
  decompress_finished_ = false;
  pending_plain_.clear();
  total_plaintext_delivered_ = 0;
}

Codec CompressionHandler::resolve_codec(const std::filesystem::path& path,
                                            ReadOptions options) const {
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
      "cannot infer codec from path extension; set ReadOptions::codec to Zstd or Gzip");
}

void CompressionHandler::begin_decompress_session(Codec codec) {
  codec_state_->session.begin(codec);
}

void CompressionHandler::check_plaintext_cap(std::size_t additional) const {
  const std::size_t max_bytes = effective_max_decompress_size();
  if (total_plaintext_delivered_ + additional > max_bytes) {
    throw CodecError("decompressed output exceeds maximum " + std::to_string(max_bytes) +
                     " (set ReadOptions::max_decompress_size or MAXIMUM_OUTPUT_BUFFER_SIZE)");
  }
}

std::size_t CompressionHandler::effective_max_decompress_size() const {
  if (codec_state_ == nullptr) {
    return detail::SessionOutputBuffer::effective_max_capacity(options_.max_decompress_size);
  }
  return codec_state_->decompressed_limit.max_capacity();
}

void CompressionHandler::deliver_plaintext(std::size_t nbytes) {
  if (nbytes == 0) {
    return;
  }
  check_plaintext_cap(nbytes);
  total_plaintext_delivered_ += nbytes;
}

std::size_t CompressionHandler::copy_to_dest_or_pending(std::span<const std::byte> src,
                                                          std::span<std::byte> dest,
                                                          std::size_t written) {
  if (src.empty() || written >= dest.size()) {
    return written;
  }

  const std::size_t room = dest.size() - written;
  const std::size_t n = std::min(room, src.size());
  std::copy_n(src.begin(), n, dest.begin() + static_cast<std::ptrdiff_t>(written));
  deliver_plaintext(n);
  written += n;

  if (n < src.size()) {
    pending_plain_.insert(pending_plain_.end(), src.begin() + static_cast<std::ptrdiff_t>(n),
                          src.end());
  }
  return written;
}

void CompressionHandler::finish_decompress_session(std::span<std::byte> dest,
                                                   std::size_t* written_out) {
  if (decompress_finished_ || codec_state_ == nullptr) {
    return;
  }
  std::vector<std::byte> tail = codec_state_->session.finish();
  decompress_finished_ = true;
  if (written_out != nullptr) {
    *written_out = copy_to_dest_or_pending(tail, dest, *written_out);
  } else if (!tail.empty()) {
    pending_plain_.insert(pending_plain_.end(), tail.begin(), tail.end());
  }
}

IoResult CompressionHandler::read(char* dest, std::size_t len) {
  return read(std::span(reinterpret_cast<std::byte*>(dest), len));
}

IoResult CompressionHandler::read(std::span<std::byte> dest) {
  if (backend_ == nullptr || codec_state_ == nullptr) {
    return {0, IoError::NotOpen};
  }

  std::size_t written = 0;
  while (written < dest.size()) {
    if (!pending_plain_.empty()) {
      const std::size_t n =
          std::min(dest.size() - written, pending_plain_.size());
      written = copy_to_dest_or_pending(
          std::span<const std::byte>(pending_plain_.data(), n), dest, written);
      pending_plain_.erase(pending_plain_.begin(),
                           pending_plain_.begin() + static_cast<std::ptrdiff_t>(n));
      continue;
    }

    if (decompress_finished_) {
      break;
    }

    const std::size_t room = dest.size() - written;
    if (room > 0) {
      const std::span<const std::byte> ready = codec_state_->session.consume(room);
      if (!ready.empty()) {
        written = copy_to_dest_or_pending(ready, dest, written);
        continue;
      }
    }

    if (!backend_exhausted_) {
      const IoResult raw =
          backend_->read(compressed_buf_.data(), compressed_buf_.size());
      if (!raw.ok()) {
        return {written, raw.error};
      }
      if (raw.bytes > 0) {
        codec_state_->session.feed(
            std::span<const std::byte>(compressed_buf_.data(), raw.bytes));
        continue;
      }
      backend_exhausted_ = true;
    }

    finish_decompress_session(dest, &written);
  }

  return {written, IoError::Ok};
}

std::vector<std::byte> CompressionHandler::read_all() {
  std::vector<std::byte> out;
  std::array<std::byte, 4096> stack{};

  for (;;) {
    const IoResult chunk = read(stack);
    if (chunk.error == IoError::NotOpen) {
      throw CodecError("read_all called without an open CompressionHandler");
    }
    if (chunk.error != IoError::Ok) {
      throw CodecError("read failed during read_all");
    }
    if (chunk.bytes == 0) {
      break;
    }
    out.insert(out.end(), stack.begin(),
               stack.begin() + static_cast<std::ptrdiff_t>(chunk.bytes));
  }

  return out;
}

void CompressionHandler::close() {
  if (backend_ == nullptr) {
    return;
  }

  if (codec_state_ != nullptr && !decompress_finished_) {
    try {
      if (!backend_exhausted_) {
        while (true) {
          const IoResult raw =
              backend_->read(compressed_buf_.data(), compressed_buf_.size());
          if (!raw.ok() || raw.bytes == 0) {
            backend_exhausted_ = true;
            break;
          }
          codec_state_->session.feed(
              std::span<const std::byte>(compressed_buf_.data(), raw.bytes));
        }
      }
      finish_decompress_session({}, nullptr);
    } catch (...) {
      codec_state_->session.reset();
      decompress_finished_ = true;
      backend_->close();
      delete codec_state_;
      codec_state_ = nullptr;
      backend_ = nullptr;
      backend_owned_ = false;
      pending_plain_.clear();
      compressed_buf_.clear();
      backend_exhausted_ = false;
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
  pending_plain_.clear();
  compressed_buf_.clear();
  backend_exhausted_ = false;
  decompress_finished_ = false;
  total_plaintext_delivered_ = 0;
}

}  // namespace compression_reader
