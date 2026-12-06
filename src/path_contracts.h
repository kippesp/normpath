#ifndef NP_PATH_CONTRACTS_H
#define NP_PATH_CONTRACTS_H

#include <string_view>

namespace np {

struct PathRejection {
  std::string_view reason;
};

}  // namespace np

#endif  // NP_PATH_CONTRACTS_H
