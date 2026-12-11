#include "stream_platform.h"

#include "stream_failure.h"

#include <Windows.h>
#include <fcntl.h>
#include <io.h>

#include <cstdio>
#include <expected>
#include <utility>

namespace np {
namespace {

std::expected<void, StreamFailure> setBinaryMode(std::FILE* a_stream)
{
  const int k_descriptor = _fileno(a_stream);
  if (k_descriptor < 0 || _setmode(k_descriptor, _O_BINARY) == -1)
    return std::unexpected(StreamFailure {"could not set binary stream mode"});
  return {};
}

}  // namespace

bool streamIsTerminal(std::FILE* a_stream) noexcept
{
  const int k_descriptor = _fileno(a_stream);
  if (k_descriptor < 0)
    return false;
  // The CRT exposes the native HANDLE as an integer-valued descriptor.
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast,performance-no-int-to-ptr)
  auto* const k_handle = reinterpret_cast<HANDLE>(_get_osfhandle(k_descriptor));
  DWORD mode = 0;
  return GetConsoleMode(k_handle, &mode) != 0;
}

bool prepareProcess() noexcept
{
  return true;
}

std::expected<InputTermination, StreamFailure> prepareInputStream(
    std::FILE* a_stream)
{
  const bool k_console = streamIsTerminal(a_stream);
  if (auto mode = setBinaryMode(a_stream); !mode)
    return std::unexpected(std::move(mode.error()));
  return k_console ? InputTermination::kConsoleCtrlZ
                   : InputTermination::kEndOfStream;
}

std::expected<void, StreamFailure> prepareOutputStream(std::FILE* a_stream)
{
  return setBinaryMode(a_stream);
}

}  // namespace np
