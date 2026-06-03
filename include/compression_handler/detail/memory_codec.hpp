#pragma once

#include <cstddef>
#include <span>
#include <vector>

#include "compression_handler/codec_error.hpp"
#include "compression_handler/detail/session_output_buffer.hpp"

namespace compression_handler::detail {

enum class SessionKind { None, Compress, Decompress };

/// Shared session API for in-memory codecs (CRTP).
template <typename Derived>
class MemoryCodec {
 public:
  MemoryCodec() = default;
  MemoryCodec(const MemoryCodec&) = delete;
  MemoryCodec& operator=(const MemoryCodec&) = delete;

  MemoryCodec(MemoryCodec&& other) noexcept
      : session_(other.session_),
        output_(std::move(other.output_)),
        scratch_(std::move(other.scratch_)) {
    other.session_ = SessionKind::None;
  }

  MemoryCodec& operator=(MemoryCodec&& other) noexcept {
    if (this != &other) {
      derived().reset_backend();
      session_ = other.session_;
      output_ = std::move(other.output_);
      scratch_ = std::move(other.scratch_);
      other.session_ = SessionKind::None;
    }
    return *this;
  }

  virtual ~MemoryCodec() { derived().reset_backend(); }

  void begin_compress() {
    require_no_session("begin_compress");
    output_.reset();
    derived().reserve_compress_output();
    derived().start_compress();
    session_ = SessionKind::Compress;
  }

  void begin_decompress() {
    require_no_session("begin_decompress");
    output_.reset();
    derived().reserve_decompress_output();
    derived().start_decompress();
    session_ = SessionKind::Decompress;
  }

  void feed(std::span<const std::byte> chunk) {
    if (session_ == SessionKind::None) {
      throw CodecError("feed called without an active session");
    }
    derived().process_feed(chunk);
  }

  [[nodiscard]] std::span<const std::byte> consume(std::size_t size) {
    if (session_ == SessionKind::None) {
      throw CodecError("consume called without an active session");
    }
    return output_.consume(size);
  }

  std::vector<std::byte> finish() {
    if (session_ == SessionKind::None) {
      throw CodecError("finish called without an active session");
    }
    return derived().complete_session();
  }

  [[nodiscard]] std::vector<std::byte> compress(std::span<const std::byte> input) const {
    Derived session;
    session.begin_compress();
    session.feed(input);
    return session.finish();
  }

  [[nodiscard]] std::vector<std::byte> decompress(std::span<const std::byte> compressed) const {
    Derived session;
    session.begin_decompress();
    session.feed(compressed);
    return session.finish();
  }

 protected:
  [[nodiscard]] SessionKind session() const noexcept { return session_; }
  void set_session(SessionKind kind) noexcept { session_ = kind; }

  [[nodiscard]] SessionOutputBuffer& output() noexcept { return output_; }
  [[nodiscard]] const SessionOutputBuffer& output() const noexcept { return output_; }
  [[nodiscard]] std::vector<std::byte>& scratch() noexcept { return scratch_; }

  void ensure_session(SessionKind expected, const char* operation) const {
    if (session_ != expected) {
      throw CodecError(std::string{"invalid codec session for "} + operation);
    }
  }

  void append_scratch_to_output() {
    if (!scratch_.empty()) {
      output_.append(scratch_);
      scratch_.clear();
    }
  }

 private:
  [[nodiscard]] Derived& derived() noexcept { return static_cast<Derived&>(*this); }
  [[nodiscard]] const Derived& derived() const noexcept { return static_cast<const Derived&>(*this); }

  void require_no_session(const char* begin_operation) const {
    if (session_ != SessionKind::None) {
      throw CodecError(std::string{"cannot "} + begin_operation + ": session already active");
    }
  }

  SessionKind session_ = SessionKind::None;
  SessionOutputBuffer output_;
  std::vector<std::byte> scratch_;
};

}  // namespace compression_handler::detail
