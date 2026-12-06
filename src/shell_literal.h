#ifndef NP_SHELL_LITERAL_H
#define NP_SHELL_LITERAL_H

#include <string>
#include <string_view>

namespace np {

[[nodiscard]] std::string quoteShellArgument(std::string_view a_value);

}  // namespace np

#endif  // NP_SHELL_LITERAL_H
