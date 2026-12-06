#include "url_codec.h"

#include <cstddef>
#include <expected>
#include <string>
#include <string_view>

namespace np {
namespace {

bool isUnreserved(unsigned char a_byte)
{
  return (a_byte >= 'A' && a_byte <= 'Z') || (a_byte >= 'a' && a_byte <= 'z') ||
         (a_byte >= '0' && a_byte <= '9') || a_byte == '-' || a_byte == '.' ||
         a_byte == '_' || a_byte == '~';
}

int hexValue(char a_digit)
{
  if (a_digit >= '0' && a_digit <= '9')
    return a_digit - '0';
  if (a_digit >= 'A' && a_digit <= 'F')
    return a_digit - 'A' + 10;
  if (a_digit >= 'a' && a_digit <= 'f')
    return a_digit - 'a' + 10;
  return -1;
}

}  // namespace

std::string encodeUrlComponent(std::string_view a_bytes)
{
  constexpr std::string_view k_hex = "0123456789ABCDEF";
  std::string encoded;
  for (const char k_raw_byte : a_bytes)
  {
    const auto k_byte = static_cast<unsigned char>(k_raw_byte);
    if (isUnreserved(k_byte))
    {
      encoded += k_raw_byte;
      continue;
    }
    encoded += '%';
    encoded += k_hex.at(k_byte >> 4U);
    encoded += k_hex.at(k_byte & 0x0FU);
  }
  return encoded;
}

std::expected<std::string, std::size_t> decodeUrlComponent(
    std::string_view a_text)
{
  std::string decoded;
  decoded.reserve(a_text.size());
  for (std::size_t index = 0; index < a_text.size(); ++index)
  {
    if (a_text.at(index) != '%')
    {
      decoded += a_text.at(index);
      continue;
    }
    if (index + 2 >= a_text.size())
      return std::unexpected(index);
    const int k_high = hexValue(a_text.at(index + 1));
    const int k_low = hexValue(a_text.at(index + 2));
    if (k_high < 0 || k_low < 0)
      return std::unexpected(index);
    decoded += static_cast<char>((k_high * 16) + k_low);
    index += 2;
  }
  return decoded;
}

}  // namespace np
