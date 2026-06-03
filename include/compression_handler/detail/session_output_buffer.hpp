#pragma once

#include <cstddef>
#include <cstdio>
#include <cstring>
#include <span>
#include <vector>

namespace compression_handler::detail {

/// Session output accumulator: unconsumed bytes at [read_offset_, read_offset_ + r_remaining_)
/// with w_remaining_ bytes writable immediately after that range.
///
/// Backing capacity grows by doubling from the current size (or from @p initial_capacity_bytes
/// when empty). Hard cap resolution: `MAXIMUM_OUTPUT_BUFFER_SIZE` env (if set) overrides
/// @p options_max_bytes; else non-zero @p options_max_bytes; else no practical cap.
class SessionOutputBuffer {
 public:
  static constexpr std::size_t kDefaultInitialCapacity = 1024 * 1024;

  /// Resolves the effective max byte cap (env overrides @p options_max_bytes).
  [[nodiscard]] static std::size_t effective_max_capacity(std::size_t options_max_bytes = 0);

  /// @param options_max_bytes Suggested cap from caller (e.g. ReadOptions). 0 = no suggestion.
  /// @param initial_capacity_bytes Minimum backing size on first grow from empty (clamped to max).
  explicit SessionOutputBuffer(std::size_t options_max_bytes = 0,
                               std::size_t initial_capacity_bytes = kDefaultInitialCapacity);

  void reset() noexcept;

  /// Reserves at least @p capacity bytes (exact size when growing; not doubled).
  void reserve_capacity(std::size_t capacity);

  /// Ensures the buffer can hold at least @p min_unconsumed_peak unconsumed bytes (after
  /// compacting consumed prefix). Reuses space freed by prior consume() when possible.
  void ensure_capacity(std::size_t min_unconsumed_peak);

  /// Appends bytes at the write end of the unconsumed range.
  void append(std::span<const std::byte> data);

  /// Returns up to @p size unconsumed bytes and advances the read cursor (no copy).
  [[nodiscard]] std::span<const std::byte> consume(std::size_t size);

  /// Copies all unconsumed bytes into a vector and clears unconsumed state.
  [[nodiscard]] std::vector<std::byte> take_unconsumed();

  [[nodiscard]] std::vector<std::byte> take() { return take_unconsumed(); }

  [[nodiscard]] std::size_t unconsumed_size() const noexcept { return r_remaining_; }
  [[nodiscard]] std::size_t writable_remaining() const noexcept { return w_remaining_; }
  [[nodiscard]] std::size_t max_capacity() const noexcept { return max_capacity_bytes_; }
  [[nodiscard]] std::size_t initial_capacity() const noexcept { return initial_capacity_bytes_; }

  /// Unconsumed byte count (alias for codec checks).
  [[nodiscard]] std::size_t size() const noexcept { return r_remaining_; }
  [[nodiscard]] std::size_t capacity() const noexcept { return buffer_.size(); }

 private:
  void compact_to_front();
  /// Ensures @p nbytes can be appended without realloc (compact first, then grow).
  void ensure_writable(std::size_t nbytes);
  void grow_to_fit(std::size_t min_total_size);

  void refresh_writable_remaining() noexcept;
  [[nodiscard]] std::size_t capacity_at_least(std::size_t min_size) const;

  std::vector<std::byte> buffer_;
  std::size_t read_offset_ = 0;
  std::size_t r_remaining_ = 0;
  std::size_t w_remaining_ = 0;
  std::size_t max_capacity_bytes_ = 0;
  std::size_t initial_capacity_bytes_ = kDefaultInitialCapacity;
  bool warned_realloc_ = false;
};

}  // namespace compression_handler::detail
