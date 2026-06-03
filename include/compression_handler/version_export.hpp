#pragma once

namespace compression_handler {

/// C-string view of version(); stable for the lifetime of the library.
const char* version_cstr() noexcept;

}  // namespace compression_handler
