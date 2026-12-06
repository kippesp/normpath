#include "shell_literal.h"

#include <string>
#include <string_view>

namespace np {
namespace {

bool isBareShellByte(unsigned char a_byte)
{
  return (a_byte >= 'A' && a_byte <= 'Z') || (a_byte >= 'a' && a_byte <= 'z') ||
         (a_byte >= '0' && a_byte <= '9') || a_byte == '/' || a_byte == '.' ||
         a_byte == '_' || a_byte == ':' || a_byte == '-' || a_byte == '%';
}

}  // namespace

std::string quoteShellArgument(std::string_view a_value)
{
  bool needs_quote = a_value.empty();
  for (const char k_byte : a_value)
  {
    needs_quote =
        needs_quote || !isBareShellByte(static_cast<unsigned char>(k_byte));
  }
  if (!needs_quote)
    return std::string(a_value);

  std::string quoted = "'";
  for (const char k_byte : a_value)
  {
    if (k_byte == '\'')
    {
      quoted += "'\\''";
    }
    else
    {
      quoted += k_byte;
    }
  }
  quoted += '\'';
  return quoted;
}

}  // namespace np
