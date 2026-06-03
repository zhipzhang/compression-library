#include "compression_handler/detail/session_output_buffer.hpp"

#include <compression_handler/codec_error.hpp>

#include <algorithm>
#include <cstdlib>
#include <limits>
#include <string>

namespace compression_handler::detail {
namespace {

constexpr std::size_t kDefaultMaxCapacity = std::numeric_limits<std::size_t>::max();

bool env_max_capacity_is_set() {
  const char* const value = std::getenv("MAXIMUM_OUTPUT_BUFFER_SIZE");
  return value != nullptr && value[0] != '\0';
}

std::size_t parse_env_max_capacity() {
  const char* const value = std::getenv("MAXIMUM_OUTPUT_BUFFER_SIZE");
  if (value == nullptr || value[0] == '\0') {
    throw CodecError("parse_env_max_capacity called without env set");
  }
  char* end = nullptr;
  const unsigned long long parsed = std::strtoull(value, &end, 10);
  if (end == value || (end != nullptr && *end != '\0')) {
    throw CodecError(
        "MAXIMUM_OUTPUT_BUFFER_SIZE must be a non-negative decimal byte count");
  }
  if (parsed > std::numeric_limits<std::size_t>::max()) {
    throw CodecError("MAXIMUM_OUTPUT_BUFFER_SIZE is too large");
  }
  return static_cast<std::size_t>(parsed);
}

[[noreturn]] void throw_capacity_exceeded(std::size_t requested, std::size_t max_capacity) {
  throw CodecError("codec output buffer capacity " + std::to_string(requested) +
                   " exceeds maximum " + std::to_string(max_capacity) +
                   " (set MAXIMUM_OUTPUT_BUFFER_SIZE or SessionOutputBuffer max)");
}

}  // namespace

std::size_t SessionOutputBuffer::effective_max_capacity(std::size_t options_max_bytes) {
  if (env_max_capacity_is_set()) {
    return parse_env_max_capacity();
  }
  if (options_max_bytes != 0) {
    return options_max_bytes;
  }
  return kDefaultMaxCapacity;
}

SessionOutputBuffer::SessionOutputBuffer(std::size_t options_max_bytes,
                                         std::size_t initial_capacity_bytes)
    : max_capacity_bytes_(effective_max_capacity(options_max_bytes)),
      initial_capacity_bytes_(std::min(initial_capacity_bytes, max_capacity_bytes_)) {}

void SessionOutputBuffer::reset() noexcept {
  read_offset_ = 0;
  r_remaining_ = 0;
  w_remaining_ = buffer_.size();
  warned_realloc_ = false;
}

void SessionOutputBuffer::reserve_capacity(std::size_t capacity) {
  if (capacity > max_capacity_bytes_) {
    throw_capacity_exceeded(capacity, max_capacity_bytes_);
  }
  if (capacity > buffer_.size()) {
    buffer_.resize(capacity);
  }
  read_offset_ = 0;
  r_remaining_ = 0;
  w_remaining_ = buffer_.size();
  warned_realloc_ = false;
}

void SessionOutputBuffer::compact_to_front() {
  if (read_offset_ == 0) {
    return;
  }
  if (r_remaining_ > 0) {
    std::memmove(buffer_.data(), buffer_.data() + read_offset_, r_remaining_);
  }
  read_offset_ = 0;
  refresh_writable_remaining();
}

void SessionOutputBuffer::refresh_writable_remaining() noexcept {
  w_remaining_ = buffer_.size() - read_offset_ - r_remaining_;
}

std::size_t SessionOutputBuffer::capacity_at_least(std::size_t min_size) const {
  if (min_size > max_capacity_bytes_) {
    throw_capacity_exceeded(min_size, max_capacity_bytes_);
  }

  const std::size_t current = buffer_.size();
  if (current >= min_size) {
    return current;
  }

  if (current == 0) {
    const std::size_t first = std::max(min_size, initial_capacity_bytes_);
    return std::min(first, max_capacity_bytes_);
  }

  std::size_t next = current;
  while (next < min_size) {
    if (next > max_capacity_bytes_ / 2) {
      next = max_capacity_bytes_;
      break;
    }
    next *= 2;
  }
  next = std::max(next, min_size);
  return std::min(next, max_capacity_bytes_);
}

void SessionOutputBuffer::ensure_capacity(std::size_t min_unconsumed_peak) {
  compact_to_front();
  if (buffer_.size() < min_unconsumed_peak) {
    grow_to_fit(min_unconsumed_peak);
  }
  refresh_writable_remaining();
}

void SessionOutputBuffer::ensure_writable(std::size_t nbytes) {
  // w_remaining_ is free space at the tail of the backing array (after unconsumed data).
  // If the append fits there, we are done — growing would only waste memory.
  if (nbytes <= w_remaining_) {
    return;
  }

  // Otherwise try to reclaim prefix space left by consume() before allocating.
  compact_to_front();
  if (nbytes <= w_remaining_) {
    return;
  }

  const std::size_t required_total = read_offset_ + r_remaining_ + nbytes;
  grow_to_fit(required_total);
  refresh_writable_remaining();
}

void SessionOutputBuffer::append(std::span<const std::byte> data) {
  if (data.empty()) {
    return;
  }
  ensure_writable(data.size());
  std::memcpy(buffer_.data() + read_offset_ + r_remaining_, data.data(), data.size());
  r_remaining_ += data.size();
  w_remaining_ -= data.size();
}

std::span<const std::byte> SessionOutputBuffer::consume(std::size_t size) {
  const std::size_t n = std::min(size, r_remaining_);
  if (n == 0) {
    return {};
  }
  const std::span<const std::byte> view(buffer_.data() + read_offset_, n);
  read_offset_ += n;
  r_remaining_ -= n;
  refresh_writable_remaining();
  return view;
}

std::vector<std::byte> SessionOutputBuffer::take_unconsumed() {
  std::vector<std::byte> out;
  if (r_remaining_ > 0) {
    out.assign(buffer_.begin() + static_cast<std::ptrdiff_t>(read_offset_),
               buffer_.begin() + static_cast<std::ptrdiff_t>(read_offset_ + r_remaining_));
  }
  read_offset_ = 0;
  r_remaining_ = 0;
  w_remaining_ = buffer_.size();
  warned_realloc_ = false;
  return out;
}

void SessionOutputBuffer::grow_to_fit(std::size_t required) {
  compact_to_front();
  const std::size_t grown = capacity_at_least(required);
  if (grown > buffer_.size()) {
    if (!warned_realloc_) {
      std::fputs("compression_handler: warning: codec output buffer capacity exceeded; "
                 "reallocating\n",
                 stderr);
      warned_realloc_ = true;
    }
    buffer_.resize(grown);
    read_offset_ = 0;
    refresh_writable_remaining();
  }
}

}  // namespace compression_handler::detail
