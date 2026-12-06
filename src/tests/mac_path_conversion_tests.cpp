#include "mac_path_conversion.h"

#include "path_output.h"

#include <array>
#include <string_view>

#include <catch2/catch_test_macros.hpp>

namespace {

// Input and expected value form an explicit conversion fixture pair.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
void checkValue(std::string_view a_input, std::string_view a_expected)
{
  const auto k_result = np::convertMacPath(a_input);
  REQUIRE(k_result.has_value());
  CHECK(*k_result == a_expected);
  CHECK(!k_result->contains('\0'));
}

void checkRejection(std::string_view a_input)
{
  const auto k_result = np::convertMacPath(a_input);
  REQUIRE(!k_result.has_value());
  CHECK(!k_result.error().reason.empty());
}

}  // namespace

TEST_CASE(
    "UNC construction encodes raw components and keeps separator boundaries")
{
  struct Fixture {
    std::string_view input;
    std::string_view value;
  };
  constexpr auto k_fixtures = std::to_array<Fixture>({
      {
          .input = R"(\\server\share\dir\file)",
          .value = "smb://server/share/dir/file",
      },
      {.input = R"(\\server/share/dir)", .value = "smb://server/share/dir"},
      {
          .input = R"(\\server\My Share\R&D#?.txt)",
          .value = "smb://server/My%20Share/R%26D%23%3F.txt",
      },
      {
          .input = R"(\\sérver\漢字\é)",
          .value = "smb://s%C3%A9rver/%E6%BC%A2%E5%AD%97/%C3%A9",
      },
      {
          .input = R"(\\server\share\\tail\)",
          .value = "smb://server/share//tail/",
      },
      {
          .input = "\\\\server\\share\\a\tb\rc\nd\033e\x7F",
          .value = "smb://server/share/a%09b%0Dc%0Ad%1Be%7F",
      },
  });
  for (const auto& fixture : k_fixtures)
  {
    DYNAMIC_SECTION(fixture.input)
    {
      checkValue(fixture.input, fixture.value);
    }
  }
  checkRejection(R"(\\server)");
  checkRejection(R"(\\server\)");
  checkRejection(R"(\\\share)");
  checkRejection(R"(\\server\\share)");
  checkRejection(R"(\\ser?ver\share)");
  constexpr char k_unc_nul[] = "\\\\server\\share\\a\0b";
  checkRejection(std::string_view(k_unc_nul, sizeof(k_unc_nul) - 1));
}

TEST_CASE("Remote file and SMB URLs preserve existing escape spelling")
{
  checkValue("file://server/My%20Share/dir", "smb://server/My%20Share/dir");
  checkValue("FILE://server/share/%2f%25%00", "smb://server/share/%2f%25%00");
  checkValue("SmB://server/share/%2F%3f", "SmB://server/share/%2F%3f");
  checkValue("smb://s%C3%A9rver/share", "smb://s%C3%A9rver/share");
  checkValue("smb://server/share/R&D", "smb://server/share/R&D");
  checkValue("smb://server/sh%2Fare/file%3F", "smb://server/sh%2Fare/file%3F");
}

TEST_CASE("Local file URLs decode once and validate resulting UTF-8")
{
  checkValue("file:///Users/me/My%20File", "/Users/me/My File");
  checkValue("FILE://LOCALHOST/%E6%BC%A2%E5%AD%97", "/漢字");
  checkValue("file://localhost/%2520/%2F%3F%23", "/%20//?#");
  checkValue("file:///cafe%CC%81", "/café");
  checkValue("file:///a%09b%0Dc%0Ad%1Be%7F", "/a\tb\rc\nd\033e\x7F");
  checkValue("file:///", "/");
  for (const std::string_view k_bad : {
           "file:///tmp/%FF",
           "file://localhost/tmp/%C0%AF",
           "file:///tmp/%ED%A0%80",
           "file:///tmp/%F4%90%80%80",
           "file://localhost/tmp/%E2%82",
           "file:///tmp/%00",
           "file://localhost/tmp/%00",
       })
  {
    DYNAMIC_SECTION(k_bad)
    {
      checkRejection(k_bad);
    }
  }
}

TEST_CASE("Malformed recognized network URLs reject without fallback")
{
  for (const std::string_view k_bad : {
           "file:/server/share",
           "smb:server/share",
           "file://server/",
           "smb://server/",
           "smb:///share",
           "file://server//share",
           "smb://user@server/share",
           "file://server:445/share",
           "smb://[::1]/share",
           "file://server%2Fname/share",
           "smb://server/share%",
           "file:///tmp/%G0",
           "smb://server/share?query",
           "file:///tmp#fragment",
           "smb://server/share\\part",
           "smb://server/share space",
           "smb://server/share/é",
           "file://localhost",
           "",
       })
  {
    DYNAMIC_SECTION(k_bad)
    {
      checkRejection(k_bad);
    }
  }
}

TEST_CASE("Ordinary Mac text preserves all bytes except embedded NUL")
{
  for (const std::string_view k_value : {
           "//server/share",
           "//Users/me",
           "/Users//me",
           "/Users//me//dir",
           R"(C:\Users\me\Documents)",
           "./a/../b.",
           "~/file",
           "é/漢字",
           "a\tb\rc\nd\033e\x7F",
           "other://host/path",
       })
  {
    DYNAMIC_SECTION(k_value)
    {
      checkValue(k_value, k_value);
    }
  }
  checkRejection(std::string_view("a\0b", 3));
}

TEST_CASE(
    "Mac PathConverter quotes every accepted value and propagates rejection")
{
  const np::PathConverter k_converter;
  const auto k_bare =
      k_converter.formatInputPath("smb://server/share/My%20File");
  REQUIRE(k_bare.has_value());
  CHECK(*k_bare == "smb://server/share/My%20File");

  const auto k_quoted = k_converter.formatInputPath("file:///tmp/o%27clock");
  REQUIRE(k_quoted.has_value());
  CHECK(*k_quoted == "'/tmp/o'\\''clock'");

  const auto k_remote_quoted =
      k_converter.formatInputPath("smb://server/share/R&D");
  REQUIRE(k_remote_quoted.has_value());
  CHECK(*k_remote_quoted == "'smb://server/share/R&D'");

  const auto k_bad = k_converter.formatInputPath(std::string_view("a\0b", 3));
  REQUIRE(!k_bad.has_value());
  CHECK(!k_bad.error().reason.empty());
}
