#pragma once

#include <string_view>

namespace compression_handler {

/// Library version string (placeholder until semver policy is adopted).
constexpr std::string_view version() noexcept { return "0.1.0"; }

}  // namespace compression_handler
