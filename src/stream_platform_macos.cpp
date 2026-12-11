#include "stream_platform.h"

#include "stream_failure.h"

#include <signal.h>  // NOLINT(modernize-deprecated-headers): sigaction is POSIX.
#include <sys/signal.h>
#include <unistd.h>

#include <cstdio>
#include <expected>

namespace np {

bool prepareProcess() noexcept
{
  struct sigaction action {};
  action.sa_handler = SIG_IGN;
  return sigemptyset(&action.sa_mask) == 0 &&
         sigaction(SIGPIPE, &action, nullptr) == 0;
}

bool streamIsTerminal(std::FILE* a_stream) noexcept
{
  // NOLINTNEXTLINE(misc-include-cleaner): fileno is from Darwin stdio.h.
  return isatty(fileno(a_stream)) != 0;
}

std::expected<InputTermination, StreamFailure> prepareInputStream(
    std::FILE* a_stream)
{
  (void)a_stream;
  return InputTermination::kEndOfStream;
}

std::expected<void, StreamFailure> prepareOutputStream(std::FILE* a_stream)
{
  (void)a_stream;
  return {};
}

}  // namespace np
