#include "utf8.h"

#include <cstddef>
#include <optional>
#include <string_view>

namespace np {
namespace {

bool isContinuation(unsigned char a_byte)
{
  return (a_byte & 0xC0U) == 0x80U;
}

struct Utf8Sequence {
  std::size_t length;
  unsigned int minimum_second = 0x80U;
  unsigned int maximum_second = 0xBFU;
};

std::optional<Utf8Sequence> sequenceFor(unsigned char a_lead)
{
  if (a_lead >= 0xC2U && a_lead <= 0xDFU)
    return Utf8Sequence {.length = 2};
  if (a_lead >= 0xE0U && a_lead <= 0xEFU)
  {
    return Utf8Sequence {
        .length = 3,
        .minimum_second = a_lead == 0xE0U ? 0xA0U : 0x80U,
        .maximum_second = a_lead == 0xEDU ? 0x9FU : 0xBFU,
    };
  }
  if (a_lead >= 0xF0U && a_lead <= 0xF4U)
  {
    return Utf8Sequence {
        .length = 4,
        .minimum_second = a_lead == 0xF0U ? 0x90U : 0x80U,
        .maximum_second = a_lead == 0xF4U ? 0x8FU : 0xBFU,
    };
  }
  return std::nullopt;
}

}  // namespace

bool isValidUtf8(std::string_view a_text)
{
  for (std::size_t index = 0; index < a_text.size();)
  {
    const auto k_lead = static_cast<unsigned char>(a_text.at(index));
    if (k_lead < 0x80U)
    {
      ++index;
      continue;
    }

    const auto k_sequence = sequenceFor(k_lead);
    if (!k_sequence)
      return false;

    if (index + k_sequence->length > a_text.size())
      return false;
    const auto k_second = static_cast<unsigned char>(a_text.at(index + 1));
    if (k_second < k_sequence->minimum_second ||
        k_second > k_sequence->maximum_second)
      return false;
    for (std::size_t offset = 2; offset < k_sequence->length; ++offset)
    {
      if (!isContinuation(
              static_cast<unsigned char>(a_text.at(index + offset))))
        return false;
    }
    index += k_sequence->length;
  }
  return true;
}

}  // namespace np
