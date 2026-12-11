#include "clipboard.h"
#include "clipboard_windows_conversion.h"

#include <Windows.h>
#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <string>
#include <string_view>

namespace {

std::wstring referenceClipboardUtf16(std::string_view a_text)
{
  const int k_reference_size =
      MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, a_text.data(),
                          static_cast<int>(a_text.size()), nullptr, 0);
  REQUIRE(k_reference_size > 0);
  std::wstring reference(static_cast<std::size_t>(k_reference_size), L'\0');
  REQUIRE(MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, a_text.data(),
                              static_cast<int>(a_text.size()), reference.data(),
                              k_reference_size) == k_reference_size);
  return reference;
}

void checkClipboardChunk(std::string_view a_text, std::wstring_view a_reference,
                         std::size_t a_limit)
{
  CAPTURE(a_limit);
  const auto k_size =
      np::clipboard_windows::measureClipboardUtf16(a_text, a_limit);
  REQUIRE(k_size.value_or(0) == a_reference.size());
  std::wstring output(a_reference.size() + 1, L'?');
  REQUIRE(np::clipboard_windows::fillClipboardUtf16(a_text, output, a_limit));
  CHECK(std::wstring_view(output).substr(0, a_reference.size()) == a_reference);
  CHECK(output.back() == L'\0');
}

}  // namespace

TEST_CASE("Chunked native clipboard conversion preserves UTF-16 code units")
{
  constexpr std::string_view k_text = "abc😀\r\n'é中'🚀";
  const auto k_reference = referenceClipboardUtf16(k_text);
  REQUIRE(k_reference == L"abc\U0001F600\r\n'\u00E9\u4E2D'\U0001F680");

  // Limits 4, 5, and 6 split the first four-byte character at each interior
  // byte.
  for (std::size_t limit = 4; limit <= k_text.size(); ++limit)
    checkClipboardChunk(k_text, k_reference, limit);
}

TEST_CASE("Native clipboard conversion rejects malformed UTF-8")
{
  constexpr std::array<std::string_view, 4> k_malformed {
      "abc\xF0\x9F",
      "abc\xED\xA0\x80",
      "abc\xC0\x80",
      "abc\x80\x80\x80\x80\x80",
  };
  for (const auto k_text : k_malformed)
  {
    std::array<wchar_t, 16> output {};
    const auto k_size = np::clipboard_windows::measureClipboardUtf16(k_text, 4);
    const auto k_fill =
        np::clipboard_windows::fillClipboardUtf16(k_text, output, 4);
    REQUIRE(!k_size.has_value());
    REQUIRE(!k_fill.has_value());
    CHECK(k_size.error() == np::kClipboardUtf16ConversionFailed);
    CHECK(k_fill.error() == np::kClipboardUtf16ConversionFailed);
  }
}

TEST_CASE("Native clipboard conversion reserves space for its terminator")
{
  const auto k_size = np::clipboard_windows::measureClipboardUtf16("");
  REQUIRE(k_size.has_value());
  CHECK(*k_size == 0);
  std::array<wchar_t, 1> output {L'?'};
  REQUIRE(np::clipboard_windows::fillClipboardUtf16("", output));
  CHECK(output.front() == L'\0');
  CHECK(!np::clipboard_windows::fillClipboardUtf16("x", output));
  CHECK(!np::clipboard_windows::fillClipboardUtf16("", {}));
}
