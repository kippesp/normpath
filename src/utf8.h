#ifndef NP_UTF8_H
#define NP_UTF8_H

#include <string_view>

namespace np {

[[nodiscard]] bool isValidUtf8(std::string_view a_text);

}  // namespace np

#endif  // NP_UTF8_H
