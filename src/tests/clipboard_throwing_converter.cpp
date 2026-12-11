#include "path_output.h"

#include "path_contracts.h"

#include <expected>
#include <new>
#include <string>
#include <string_view>

namespace np {

PathConverter::PathConverter() = default;

// Linked only into the substituted-converter tests.
// NOLINTNEXTLINE(readability-convert-member-functions-to-static)
std::expected<std::string, PathRejection> PathConverter::formatInputPath(
    std::string_view a_text) const
{
#ifdef _WIN32
  (void)style_;
#endif
  if (a_text == "throw")
    throw std::bad_alloc {};
  return std::string(a_text);
}

}  // namespace np
