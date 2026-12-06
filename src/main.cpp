#include "application.h"
#include "stream_platform.h"

#include <cstddef>
#include <span>

int main(int a_argc, char* a_argv[])
{
  if (a_argc == 0 || a_argv == nullptr || a_argv[0] == nullptr)
    return 0;

#ifdef __clang__
  #pragma clang diagnostic push
  #pragma clang diagnostic ignored "-Wunsafe-buffer-usage-in-container"
#endif
  const std::span k_arguments(a_argv, static_cast<std::size_t>(a_argc));
#ifdef __clang__
  #pragma clang diagnostic pop
#endif
  if (!np::prepareProcess())
    return 2;
  return np::runApplication(k_arguments.subspan(1));
}
