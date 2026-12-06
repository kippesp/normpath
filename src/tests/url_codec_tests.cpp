#include "url_codec.h"

#include <array>
#include <cstddef>
#include <string_view>

#include <catch2/catch_test_macros.hpp>

TEST_CASE("URL component encoding preserves only unreserved ASCII bytes")
{
  struct Fixture {
    std::string_view raw;
    std::string_view encoded;
  };
  constexpr auto k_fixtures = std::to_array<Fixture>({
      {.raw = "AZaz09-._~", .encoded = "AZaz09-._~"},
      {
          .raw = "space &slash/percent%question?hash#",
          .encoded = "space%20%26slash%2Fpercent%25question%3Fhash%23",
      },
      {.raw = "é/漢字", .encoded = "%C3%A9%2F%E6%BC%A2%E5%AD%97"},
      {.raw = "\t\r\n\x1B\x7F", .encoded = "%09%0D%0A%1B%7F"},
  });
  for (const auto& fixture : k_fixtures)
  {
    DYNAMIC_SECTION(fixture.raw)
    {
      CHECK(np::encodeUrlComponent(fixture.raw) == fixture.encoded);
    }
  }
  CHECK(np::encodeUrlComponent(std::string_view("a\0b", 3)) == "a%00b");
}

// Catch assertion macros inflate the measured complexity of this short fixture.
// NOLINTNEXTLINE(readability-function-cognitive-complexity)
TEST_CASE(
    "URL component decoding changes each escape once and reports its offset")
{
  const auto k_decoded = np::decodeUrlComponent("A%20%2f%25%C3%A9");
  REQUIRE(k_decoded.has_value());
  CHECK(*k_decoded == "A /%é");

  const auto k_nul = np::decodeUrlComponent("a%00b");
  REQUIRE(k_nul.has_value());
  CHECK(*k_nul == std::string_view("a\0b", 3));

  for (const std::string_view k_bad : {"%", "%A", "%GG", "good%2Z", "x%"})
  {
    DYNAMIC_SECTION(k_bad)
    {
      const auto k_result = np::decodeUrlComponent(k_bad);
      REQUIRE(!k_result.has_value());
      CHECK(k_result.error() == k_bad.find('%'));
    }
  }
}
