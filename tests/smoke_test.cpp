#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest.h"

#include "compression_handler/version.hpp"
#include "compression_handler/version_export.hpp"

TEST_CASE("version string is exposed") {
  CHECK(compression_handler::version() == "0.1.0");
  CHECK(std::string_view{compression_handler::version_cstr()} == "0.1.0");
}
