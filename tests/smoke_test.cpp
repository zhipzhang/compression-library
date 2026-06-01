#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest.h"

#include "compression_reader/version.hpp"
#include "compression_reader/version_export.hpp"

TEST_CASE("version string is exposed") {
  CHECK(compression_reader::version() == "0.1.0");
  CHECK(std::string_view{compression_reader::version_cstr()} == "0.1.0");
}
