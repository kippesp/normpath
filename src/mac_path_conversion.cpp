#include "mac_path_conversion.h"

#include "path_contracts.h"
#include "url_codec.h"
#include "utf8.h"

#include <cstddef>
#include <expected>
#include <string>
#include <string_view>
#include <utility>

namespace np {
namespace {

bool isAsciiLetter(char a_byte)
{
  return (a_byte >= 'A' && a_byte <= 'Z') || (a_byte >= 'a' && a_byte <= 'z');
}

char asciiLower(char a_byte)
{
  if (a_byte >= 'A' && a_byte <= 'Z')
    return static_cast<char>(a_byte + ('a' - 'A'));
  return a_byte;
}

bool equalsAsciiCaseInsensitive(std::string_view a_left,
                                std::string_view a_right)
{
  if (a_left.size() != a_right.size())
    return false;
  for (std::size_t index = 0; index < a_left.size(); ++index)
  {
    if (asciiLower(a_left.at(index)) != asciiLower(a_right.at(index)))
      return false;
  }
  return true;
}

bool isUnreserved(char a_byte)
{
  return isAsciiLetter(a_byte) || (a_byte >= '0' && a_byte <= '9') ||
         a_byte == '-' || a_byte == '.' || a_byte == '_' || a_byte == '~';
}

bool isSubDelimiter(char a_byte)
{
  return std::string_view("!$&'()*+,;=").contains(a_byte);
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

bool hasValidUrlBytes(std::string_view a_text, bool a_authority)
{
  for (std::size_t index = 0; index < a_text.size(); ++index)
  {
    const char k_byte = a_text.at(index);
    if (k_byte == '%')
    {
      if (index + 2 >= a_text.size())
        return false;
      const int k_high = hexValue(a_text.at(index + 1));
      const int k_low = hexValue(a_text.at(index + 2));
      if (k_high < 0 || k_low < 0)
        return false;
      if (a_authority)
      {
        const char k_decoded = static_cast<char>((k_high * 16) + k_low);
        if (k_decoded == '\0' ||
            std::string_view("/\\?#@:").contains(k_decoded))
          return false;
      }
      index += 2;
      continue;
    }
    if (isUnreserved(k_byte) || isSubDelimiter(k_byte))
      continue;
    if (!a_authority && (k_byte == '/' || k_byte == ':' || k_byte == '@'))
      continue;
    return false;
  }
  return true;
}

bool isUncSeparator(char a_byte)
{
  return a_byte == '\\' || a_byte == '/';
}

std::expected<std::string, PathRejection> acceptNulFree(std::string a_value)
{
  if (a_value.contains('\0'))
    return std::unexpected(PathRejection {"path contains a NUL byte"});
  return a_value;
}

std::expected<std::string, PathRejection> convertUnc(std::string_view a_text)
{
  if (a_text.contains('\0'))
    return std::unexpected(PathRejection {"path contains a NUL byte"});

  const std::string_view k_tail = a_text.substr(2);
  const std::size_t k_server_end = k_tail.find_first_of("\\/");
  if (k_server_end == std::string_view::npos || k_server_end == 0)
    return std::unexpected(PathRejection {"UNC path has no server and share"});
  const std::string_view k_server = k_tail.substr(0, k_server_end);
  const std::string_view k_after_server = k_tail.substr(k_server_end + 1);
  const std::size_t k_share_end = k_after_server.find_first_of("\\/");
  const std::string_view k_share = k_after_server.substr(0, k_share_end);
  if (k_share.empty())
    return std::unexpected(PathRejection {"UNC path has no share"});

  const std::string k_server_url = encodeUrlComponent(k_server);
  if (!hasValidUrlBytes(k_server_url, true))
    return std::unexpected(PathRejection {"UNC path has an invalid server"});

  std::string converted = "smb://";
  converted += k_server_url;
  converted += '/';
  converted += encodeUrlComponent(k_share);
  if (k_share_end != std::string_view::npos)
  {
    const std::string_view k_remainder = k_after_server.substr(k_share_end);
    std::size_t component_begin = 0;
    for (std::size_t index = 0; index < k_remainder.size(); ++index)
    {
      if (!isUncSeparator(k_remainder.at(index)))
        continue;
      converted += encodeUrlComponent(
          k_remainder.substr(component_begin, index - component_begin));
      converted += '/';
      component_begin = index + 1;
    }
    converted += encodeUrlComponent(k_remainder.substr(component_begin));
  }
  return acceptNulFree(std::move(converted));
}

std::expected<std::string, PathRejection> convertRecognizedUrl(
    std::string_view a_text, bool a_file_scheme)
{
  const std::size_t k_colon = a_file_scheme ? 4U : 3U;
  if (a_text.substr(k_colon, 3) != "://")
    return std::unexpected(PathRejection {"URL needs // after its scheme"});
  const std::string_view k_hierarchical = a_text.substr(k_colon + 3);
  const std::size_t k_path_begin = k_hierarchical.find('/');
  if (k_path_begin == std::string_view::npos)
    return std::unexpected(PathRejection {"URL has no absolute path"});
  const std::string_view k_authority = k_hierarchical.substr(0, k_path_begin);
  const std::string_view k_path = k_hierarchical.substr(k_path_begin);

  if (!hasValidUrlBytes(k_authority, true))
    return std::unexpected(PathRejection {"URL has an invalid authority"});
  if (!hasValidUrlBytes(k_path, false))
    return std::unexpected(PathRejection {"URL has an invalid path"});

  const bool k_local =
      a_file_scheme && (k_authority.empty() ||
                        equalsAsciiCaseInsensitive(k_authority, "localhost"));
  if (k_local)
  {
    auto decoded = decodeUrlComponent(k_path);
    if (!decoded)
      return std::unexpected(PathRejection {"URL has an invalid escape"});
    if (!isValidUtf8(*decoded))
    {
      return std::unexpected(
          PathRejection {"local URL decodes to invalid UTF-8"});
    }
    return acceptNulFree(std::move(*decoded));
  }

  if (k_authority.empty())
    return std::unexpected(PathRejection {"network URL has no server"});
  const std::string_view k_share_and_rest = k_path.substr(1);
  const std::size_t k_share_end = k_share_and_rest.find('/');
  if (k_share_and_rest.substr(0, k_share_end).empty())
    return std::unexpected(PathRejection {"network URL has no share"});

  if (a_file_scheme)
    return acceptNulFree("smb" + std::string(a_text.substr(k_colon)));
  return acceptNulFree(std::string(a_text));
}

}  // namespace

std::expected<std::string, PathRejection> convertMacPath(
    std::string_view a_text)
{
  if (a_text.empty())
    return std::unexpected(PathRejection {"path is empty"});
  if (a_text.starts_with("\\\\"))
    return convertUnc(a_text);
  if (a_text.size() >= 5 &&
      equalsAsciiCaseInsensitive(a_text.substr(0, 5), "file:"))
    return convertRecognizedUrl(a_text, true);
  if (a_text.size() >= 4 &&
      equalsAsciiCaseInsensitive(a_text.substr(0, 4), "smb:"))
    return convertRecognizedUrl(a_text, false);
  return acceptNulFree(std::string(a_text));
}

}  // namespace np
