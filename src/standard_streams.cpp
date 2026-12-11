#include "standard_streams.h"

#include "stream_failure.h"
#include "stream_platform.h"
#include "utf8.h"

#include <cstddef>
#include <cstdio>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace np {

std::optional<StdinRecord> StandardStreams::finishRecord(std::string a_text,
                                                         bool a_terminated)
{
  if (a_terminated && !a_text.empty() && a_text.back() == '\r')
    a_text.pop_back();
  if (at_stream_start_)
  {
    at_stream_start_ = false;
    if (a_text.starts_with("\xEF\xBB\xBF"))
      a_text.erase(0, 3);
  }
  if (!a_terminated && a_text.empty())
    return std::nullopt;
  const bool k_valid_utf8 = isValidUtf8(a_text);
  return StdinRecord {
      .text = std::move(a_text),
      .line = next_line_++,
      .valid_utf8 = k_valid_utf8,
  };
}

std::expected<std::optional<StdinRecord>, StreamFailure>
StandardStreams::nextRecord()
{
  if (input_state_ == InputState::kFailed)
    return std::unexpected(input_failure_);
  if (input_state_ == InputState::kFinished)
    return std::nullopt;
  if (input_state_ == InputState::kUnopened)
  {
    auto termination = prepareInputStream(input_);
    if (!termination)
    {
      input_failure_ = std::move(termination.error());
      input_state_ = InputState::kFailed;
      return std::unexpected(input_failure_);
    }
    input_termination_ = *termination;
    input_state_ = InputState::kReady;
  }

  std::string text;
  while (true)
  {
    const int k_byte = std::fgetc(input_);
    if (k_byte == EOF)
    {
      if (std::ferror(input_) != 0)
      {
        input_failure_ = StreamFailure {"standard input read failed"};
        input_state_ = InputState::kFailed;
        return std::unexpected(input_failure_);
      }
      input_state_ = InputState::kFinished;
      if (text.empty())
        return std::nullopt;
    }
    else if (k_byte != '\n')
    {
      text.push_back(static_cast<char>(k_byte));
      continue;
    }

    // A console sends Ctrl+Z followed by Enter as a line. Redirected 0x1A
    // remains ordinary input, including when it is the entire record.
    if (input_termination_ == InputTermination::kConsoleCtrlZ &&
        (text == "\x1A\r" || text == "\x1A"))
    {
      input_state_ = InputState::kFinished;
      return std::nullopt;
    }
    return finishRecord(std::move(text), k_byte == '\n');
  }
}

std::expected<void, StreamFailure> StandardStreams::write(
    std::FILE* a_stream, bool& a_mode_ready, std::string_view a_text)
{
  if (!a_mode_ready)
  {
    if (auto mode = prepareOutputStream(a_stream); !mode)
      return mode;
    a_mode_ready = true;
  }
  if (!a_text.empty())
  {
    // Keep a UTF-8 record together when an unbuffered CRT stream targets a
    // console.
#ifdef __clang__
  #pragma clang diagnostic push
  #pragma clang diagnostic ignored "-Wunsafe-buffer-usage-in-libc-call"
#endif
    const std::size_t k_written =
        std::fwrite(a_text.data(), 1, a_text.size(), a_stream);
#ifdef __clang__
  #pragma clang diagnostic pop
#endif
    // The UCRT can report a full fwrite count on an unbuffered stream even
    // when the underlying write sets the stream error indicator.
    if (k_written != a_text.size() || std::ferror(a_stream) != 0)
      return std::unexpected(StreamFailure {"standard stream write failed"});
  }
  if (std::fflush(a_stream) != 0)
    return std::unexpected(StreamFailure {"standard stream flush failed"});
  return {};
}

bool StandardStreams::stdoutIsTerminal() const noexcept
{
  return streamIsTerminal(output_);
}

std::expected<void, StreamFailure> StandardStreams::writeStdout(
    std::string_view a_text)
{
  return write(output_, output_ready_, a_text);
}

std::expected<void, StreamFailure> StandardStreams::writeStderr(
    std::string_view a_text)
{
  return write(error_, error_ready_, a_text);
}

}  // namespace np
