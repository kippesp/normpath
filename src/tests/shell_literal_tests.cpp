#include "shell_literal.h"

#include <array>
#include <string_view>

#include <catch2/catch_test_macros.hpp>

TEST_CASE("Simple local paths and encoded SMB URLs stay bare")
{
  for (const std::string_view k_value :
       {"/Users/me/Documents", "smb://server/My%20Share/file.txt", "C:/work"})
  {
    DYNAMIC_SECTION(k_value)
    {
      CHECK(np::quoteShellArgument(k_value) == k_value);
    }
  }
}

TEST_CASE("Shell syntax and controls receive literal single-quote spelling")
{
  struct Fixture {
    std::string_view value;
    std::string_view quoted;
  };
  constexpr auto k_fixtures = std::to_array<Fixture>({
      {.value = "", .quoted = "''"},
      {.value = "a b", .quoted = "'a b'"},
      {.value = "smb://server/share/R&D", .quoted = "'smb://server/share/R&D'"},
      {.value = "o'clock", .quoted = "'o'\\''clock'"},
      {
          .value = "$HOME `date` * ? [ab] (x) ; > < | \\x",
          .quoted = "'$HOME `date` * ? [ab] (x) ; > < | \\x'",
      },
      {.value = "é/漢字", .quoted = "'é/漢字'"},
      {
          .value = "a\tb\rc\nd\033e\x7F",
          .quoted = "'a\tb\rc\nd\033e\x7F'",
      },
  });
  for (const auto& fixture : k_fixtures)
  {
    DYNAMIC_SECTION(fixture.value)
    {
      CHECK(np::quoteShellArgument(fixture.value) == fixture.quoted);
    }
  }
}
