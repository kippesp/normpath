#include "mac_path_conversion.h"

#include "clipboard.h"
#include "path_contracts.h"

#include <cstdlib>
#include <expected>
#include <new>
#include <string>
#include <string_view>

namespace np {

std::expected<void, std::string_view> writeClipboardText(
    std::string_view a_text)
{
  (void)a_text;
  std::abort();
}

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
