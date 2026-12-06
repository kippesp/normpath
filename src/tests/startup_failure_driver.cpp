#include "application.h"
#include "stream_platform.h"

#include <cstdlib>
#include <span>

namespace np {

bool prepareProcess() noexcept
{
  return false;
}

int runApplication(std::span<char*> a_arguments) noexcept
{
  (void)a_arguments;
  // Reaching the application after failed preparation is a test failure.
  std::abort();
}

}  // namespace np
