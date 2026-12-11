#ifndef NP_PATH_OUTPUT_H
#define NP_PATH_OUTPUT_H

#include "path_contracts.h"

#ifdef _WIN32
  #include "path_conversion.h"
#endif

#include <expected>
#include <string>
#include <string_view>

namespace np {

class PathConverter {
public:
  PathConverter();
  [[nodiscard]] std::expected<std::string, PathRejection> formatInputPath(
      std::string_view a_text) const;

private:
#ifdef _WIN32
  PathStyle style_ = PathStyle::kCmd;
#endif
};

}  // namespace np

#endif  // NP_PATH_OUTPUT_H
