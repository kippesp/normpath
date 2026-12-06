#include "path_output.h"

#include "mac_path_conversion.h"
#include "path_contracts.h"
#include "shell_literal.h"

#include <expected>
#include <string>
#include <string_view>

namespace np {

PathConverter::PathConverter() = default;

// The shared PathConverter API is an instance method because Windows owns
// state. NOLINTNEXTLINE(readability-convert-member-functions-to-static)
std::expected<std::string, PathRejection> PathConverter::formatInputPath(
    std::string_view a_text) const
{
  auto value = convertMacPath(a_text);
  if (!value)
    return std::unexpected(value.error());
  return quoteShellArgument(*value);
}

}  // namespace np
