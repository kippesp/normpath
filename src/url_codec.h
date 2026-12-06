#ifndef NP_URL_CODEC_H
#define NP_URL_CODEC_H

#include <cstddef>
#include <expected>
#include <string>
#include <string_view>

namespace np {

[[nodiscard]] std::string encodeUrlComponent(std::string_view a_bytes);
[[nodiscard]] std::expected<std::string, std::size_t> decodeUrlComponent(
    std::string_view a_text);

}  // namespace np

#endif  // NP_URL_CODEC_H
