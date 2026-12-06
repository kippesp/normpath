#ifndef NP_MAC_PATH_CONVERSION_H
#define NP_MAC_PATH_CONVERSION_H

#include "path_contracts.h"

#include <expected>
#include <string>
#include <string_view>

namespace np {

[[nodiscard]] std::expected<std::string, PathRejection> convertMacPath(
    std::string_view a_text);

}  // namespace np

#endif  // NP_MAC_PATH_CONVERSION_H
