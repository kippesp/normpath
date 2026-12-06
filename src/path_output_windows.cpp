#include "path_output.h"

#include "path_contracts.h"
#include "path_conversion.h"
#include "shell_detection.h"

#include <cstdlib>
#include <expected>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

namespace np {
namespace {

std::optional<std::string> readHome()
{
  char* home = nullptr;
  std::size_t size = 0;
  const int k_error = _dupenv_s(&home, &size, "USERPROFILE");
  const std::unique_ptr<char, decltype(&std::free)> k_owned(home, &std::free);
  if (k_error != 0)
    throw std::runtime_error("could not read USERPROFILE");
  if (k_owned == nullptr)
    return std::nullopt;
  return std::string(k_owned.get());
}

}  // namespace

// An unrecognized parent keeps the existing cmd.exe spelling.
PathConverter::PathConverter()
    : style_(detectParentShell() == Shell::kPowerShell ? PathStyle::kPowerShell
                                                       : PathStyle::kCmd)
{
}

std::expected<std::string, PathRejection> PathConverter::formatInputPath(
    std::string_view a_text) const
{
  const auto k_home = startsWithHomeToken(a_text) ? readHome() : std::nullopt;
  return convertPath(
      a_text, style_,
      k_home ? std::optional<std::string_view>(*k_home) : std::nullopt);
}

}  // namespace np
