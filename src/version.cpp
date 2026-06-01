#include "compression_reader/version.hpp"

// Ensures the shared/static library has at least one translation unit to link.

namespace compression_reader {

const char* version_cstr() noexcept { return version().data(); }

}  // namespace compression_reader
