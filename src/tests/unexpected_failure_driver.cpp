#include "mac_path_conversion.h"

#include "path_contracts.h"

#include <expected>
#include <new>
#include <string>
#include <string_view>

namespace np {

std::expected<std::string, PathRejection> convertMacPath(
    std::string_view a_text)
{
  // Linked only into the failure driver; production has no injection switch.
  if (a_text == "throw")
    throw std::bad_alloc {};
  if (a_text == "reject")
    return std::unexpected(PathRejection {"test rejection"});
  return std::string(a_text);
}

}  // namespace np
