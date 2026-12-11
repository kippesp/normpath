#ifndef NP_STREAM_PLATFORM_H
#define NP_STREAM_PLATFORM_H

#include "stream_failure.h"

#include <cstdint>
#include <cstdio>
#include <expected>

namespace np {

enum class InputTermination : std::uint8_t { kEndOfStream, kConsoleCtrlZ };

// Call once at process entry, before application construction or stream I/O.
[[nodiscard]] bool prepareProcess() noexcept;
[[nodiscard]] bool streamIsTerminal(std::FILE* a_stream) noexcept;
[[nodiscard]] std::expected<InputTermination, StreamFailure> prepareInputStream(
    std::FILE* a_stream);
[[nodiscard]] std::expected<void, StreamFailure> prepareOutputStream(
    std::FILE* a_stream);

}  // namespace np

#endif  // NP_STREAM_PLATFORM_H
