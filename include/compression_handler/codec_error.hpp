#pragma once

#include <stdexcept>

namespace compression_handler {

/// Thrown on codec failures, corrupt input, or invalid session state.
class CodecError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

}  // namespace compression_handler
