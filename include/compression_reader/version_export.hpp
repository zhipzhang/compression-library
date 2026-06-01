#pragma once

namespace compression_reader {

/// C-string view of version(); stable for the lifetime of the library.
const char* version_cstr() noexcept;

}  // namespace compression_reader
