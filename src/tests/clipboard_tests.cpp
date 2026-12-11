#include "application.h"
#include "clipboard.h"
#include "standard_streams.h"
#include "stream_failure.h"

#ifdef _WIN32
  #include <Windows.h>
#else
  #include <cstdlib>
  #include <stdlib.h>  // NOLINT(modernize-deprecated-headers): setenv is POSIX.
#endif

#include <cstddef>
#include <cstdint>
#include <expected>
#include <initializer_list>
#ifndef NP_TEST_THROWING_CONVERTER
  #include <array>
  #include <memory_resource>
#endif
#include <new>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>

// Catch assertion macros expand to control flow irrelevant to fixture
// complexity. NOLINTBEGIN(readability-function-cognitive-complexity)

namespace {

enum class EventKind : std::uint8_t {
  kOutput,
  kFailedOutput,
  kDiagnostic,
  kRead,
  kEof,
  kFailedRead,
  kCopy,
};

struct Event {
  EventKind kind;
  std::string text;
};

Event event(EventKind a_kind, std::string_view a_text = {})
{
  return {.kind = a_kind, .text = std::string(a_text)};
}

struct OutputFailure {
  std::size_t attempt;
  std::size_t bytes_delivered;
  std::string_view reason;
};

struct Fixture {
  bool terminal_stdout = true;
  bool fail_input_at_end = false;
  bool exhaust_native_storage = false;
  std::string_view clipboard_failure;
  std::optional<OutputFailure> output_failure;
  std::size_t fail_stderr_on = 0;
  std::vector<np::StdinRecord> input;
  std::vector<Event> events;

  std::size_t terminal_queries = 0;
  std::size_t next_input = 0;
  std::size_t output_attempts = 0;
  std::size_t stderr_attempts = 0;
};

Fixture*& activeFixture()
{
  static Fixture* fixture = nullptr;
  return fixture;
}

int runWithFixture(Fixture& a_fixture,
                   std::initializer_list<std::string_view> a_operands)
{
  std::vector<std::string> storage(a_operands.begin(), a_operands.end());
  std::vector<char*> arguments;
  arguments.reserve(storage.size());
  for (auto& argument : storage)
    arguments.push_back(argument.data());

  activeFixture() = &a_fixture;
  const int k_status = np::runApplication(arguments);
  activeFixture() = nullptr;
  return k_status;
}

Fixture& fixture()
{
  return *activeFixture();
}

void checkEvents(const Fixture& a_fixture,
                 std::initializer_list<Event> a_expected)
{
  REQUIRE(a_fixture.events.size() == a_expected.size());
  std::size_t index = 0;
  for (const auto& k_expected : a_expected)
  {
    CAPTURE(index);
    const auto& k_actual = a_fixture.events.at(index++);
    CHECK(k_actual.kind == k_expected.kind);
    CHECK(k_actual.text == k_expected.text);
  }
}

constexpr char kClipboardEnvironment[] = "NP_COPY_TO_CLIPBOARD";

#ifdef _WIN32
std::optional<std::string> readEnvironment(const char* a_name)
{
  SetLastError(ERROR_SUCCESS);
  const auto k_size = GetEnvironmentVariableA(a_name, nullptr, 0);
  if (k_size == 0)
  {
    if (GetLastError() == ERROR_ENVVAR_NOT_FOUND)
      return std::nullopt;
    return std::string {};
  }
  std::string value(k_size, '\0');
  const auto k_length = GetEnvironmentVariableA(a_name, value.data(), k_size);
  REQUIRE(k_length < k_size);
  value.resize(k_length);
  return value;
}

bool setEnvironment(const char* a_name, const char* a_value)
{
  if (SetEnvironmentVariableA(a_name, a_value) != FALSE)
    return true;
  return a_value == nullptr && GetLastError() == ERROR_ENVVAR_NOT_FOUND;
}
#else
std::optional<std::string> readEnvironment(const char* a_name)
{
  if (const char* k_value = std::getenv(a_name))
    return std::string(k_value);
  return std::nullopt;
}

bool setEnvironment(const char* a_name, const char* a_value)
{
  // The Apple SDK provides both declarations through <stdlib.h>.
  if (a_value == nullptr)
  {
    // NOLINTNEXTLINE(misc-include-cleaner)
    return unsetenv(a_name) == 0;
  }
  // NOLINTNEXTLINE(misc-include-cleaner)
  return setenv(a_name, a_value, 1) == 0;
}
#endif

class ScopedEnvironment {
public:
  // POSIX and Win32 use a null value to distinguish absent from empty.
  // NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
  ScopedEnvironment(const char* a_name, const char* a_value)
      : name_(a_name), previous_(readEnvironment(a_name))
  {
    REQUIRE(setEnvironment(a_name, a_value));
  }

  ~ScopedEnvironment()
  {
    (void)setEnvironment(name_.c_str(),
                         previous_ ? previous_->c_str() : nullptr);
  }

  ScopedEnvironment(const ScopedEnvironment&) = delete;
  ScopedEnvironment& operator=(const ScopedEnvironment&) = delete;
  ScopedEnvironment(ScopedEnvironment&&) = delete;
  ScopedEnvironment& operator=(ScopedEnvironment&&) = delete;

private:
  std::string name_;
  std::optional<std::string> previous_;
};

constexpr std::string_view kUnexpectedDiagnostic =
    "np: error: unexpected failure\n";

}  // namespace

namespace np {

// Substitute these instance methods without changing the production interface.
// NOLINTBEGIN(readability-convert-member-functions-to-static)
bool StandardStreams::stdoutIsTerminal() const noexcept
{
  ++fixture().terminal_queries;
  return fixture().terminal_stdout;
}

std::expected<std::optional<StdinRecord>, StreamFailure>
StandardStreams::nextRecord()
{
  auto& state = fixture();
  if (state.next_input < state.input.size())
  {
    const auto& k_record = state.input.at(state.next_input++);
    state.events.push_back(event(EventKind::kRead, k_record.text));
    return k_record;
  }
  if (state.fail_input_at_end)
  {
    state.events.push_back(event(EventKind::kFailedRead));
    return std::unexpected(StreamFailure {"standard input read failed"});
  }
  state.events.push_back(event(EventKind::kEof));
  return std::nullopt;
}

std::expected<void, StreamFailure> StandardStreams::writeStdout(
    std::string_view a_text)
{
  auto& state = fixture();
  ++state.output_attempts;
  if (state.output_failure &&
      state.output_attempts == state.output_failure->attempt)
  {
    state.events.push_back(
        event(EventKind::kFailedOutput,
              a_text.substr(0, state.output_failure->bytes_delivered)));
    return std::unexpected(
        StreamFailure {std::string(state.output_failure->reason)});
  }
  state.events.push_back(event(EventKind::kOutput, a_text));
  return {};
}

std::expected<void, StreamFailure> StandardStreams::writeStderr(
    std::string_view a_text)
{
  auto& state = fixture();
  state.events.push_back(event(EventKind::kDiagnostic, a_text));
  if (++state.stderr_attempts == state.fail_stderr_on)
    return std::unexpected(StreamFailure {"standard stream write failed"});
  return {};
}
// NOLINTEND(readability-convert-member-functions-to-static)

std::expected<void, std::string_view> writeClipboardText(
    std::string_view a_text)
{
  auto& state = fixture();
  state.events.push_back(event(EventKind::kCopy, a_text));
  if (state.exhaust_native_storage)
    throw std::bad_alloc {};
  if (!state.clipboard_failure.empty())
    return std::unexpected(state.clipboard_failure);
  return {};
}

}  // namespace np

#ifdef NP_TEST_THROWING_CONVERTER

TEST_CASE(
    "An unexpected conversion failure aborts before clipboard publication")
{
  const ScopedEnvironment k_copy(kClipboardEnvironment, nullptr);
  Fixture run;
  CHECK(runWithFixture(run, {"first", "throw", "last", "-"}) == 2);
  CHECK(run.terminal_queries == 1);
  checkEvents(run, {
                       event(EventKind::kOutput, "first\n"),
                       event(EventKind::kDiagnostic, kUnexpectedDiagnostic),
                   });
}

TEST_CASE("A delivered empty result is included in the clipboard payload")
{
  const ScopedEnvironment k_copy(kClipboardEnvironment, nullptr);
  Fixture run;
  CHECK(runWithFixture(run, {""}) == 0);
  checkEvents(run,
              {event(EventKind::kOutput, "\n"), event(EventKind::kCopy, "")});
}

#else

namespace {

  #ifdef _WIN32
constexpr std::string_view kSeparator = "\r\n";
constexpr std::string_view kRejectEmpty = "np: error: operand 2: empty path\n";
constexpr std::string_view kRejectFourth = "np: error: operand 4: empty path\n";
  #else
constexpr std::string_view kSeparator = "\n";
constexpr std::string_view kRejectEmpty =
    "np: error: operand 2: path is empty\n";
constexpr std::string_view kRejectFourth =
    "np: error: operand 4: path is empty\n";
  #endif
constexpr std::string_view kWarningRefusal =
    "np: warning: result was not copied: clipboard refused the write\n";
constexpr std::string_view kWarningRetention =
    "np: warning: result was not copied: could not retain clipboard text\n";
constexpr std::string_view kReadDiagnostic =
    "np: error: standard input read failed\n";

struct OutputAndCopy {
  std::vector<std::string> results;
  std::vector<std::string> payloads;
};

OutputAndCopy checkCopiedOutput(const Fixture& a_fixture)
{
  OutputAndCopy delivered;
  std::string expected;
  for (const auto& k_event : a_fixture.events)
  {
    if (k_event.kind == EventKind::kCopy)
      delivered.payloads.push_back(k_event.text);
    if (k_event.kind != EventKind::kOutput)
      continue;
    CHECK(delivered.payloads.empty());
    REQUIRE(k_event.text.ends_with('\n'));
    if (!delivered.results.empty())
      expected.append(kSeparator);
    delivered.results.push_back(
        k_event.text.substr(0, k_event.text.size() - 1));
    expected.append(delivered.results.back());
  }
  REQUIRE(delivered.payloads.size() == 1);
  CHECK(delivered.payloads.front() == expected);
  return delivered;
}

class FailingResource final : public std::pmr::memory_resource {
public:
  [[nodiscard]] std::size_t attempts() const { return attempts_; }
  [[nodiscard]] std::size_t releases() const { return releases_; }

private:
  void* do_allocate(std::size_t a_bytes, std::size_t a_alignment)
  #ifdef __clang__
      [[clang::lifetimebound]]
  #endif
      override
  {
    if (++attempts_ != 1 || a_bytes > storage_.size() ||
        a_alignment > alignof(std::max_align_t))
      throw std::bad_alloc {};
    return storage_.data();
  }

  void do_deallocate(void* /*a_pointer*/, std::size_t /*a_bytes*/,
                     std::size_t /*a_alignment*/) override
  {
    ++releases_;
  }

  [[nodiscard]] bool do_is_equal(
      const std::pmr::memory_resource& a_other) const noexcept override
  {
    return this == &a_other;
  }

  std::size_t attempts_ = 0;
  std::size_t releases_ = 0;
  alignas(std::max_align_t) std::array<std::byte, 4096> storage_ {};
};

class ScopedDefaultResource {
public:
  explicit ScopedDefaultResource(std::pmr::memory_resource& a_resource)
      : previous_(std::pmr::set_default_resource(&a_resource))
  {
  }

  ~ScopedDefaultResource() { std::pmr::set_default_resource(previous_); }

  ScopedDefaultResource(const ScopedDefaultResource&) = delete;
  ScopedDefaultResource& operator=(const ScopedDefaultResource&) = delete;
  ScopedDefaultResource(ScopedDefaultResource&&) = delete;
  ScopedDefaultResource& operator=(ScopedDefaultResource&&) = delete;

private:
  std::pmr::memory_resource* previous_;
};

}  // namespace

TEST_CASE("Copying requires terminal stdout and is disabled only by exact zero")
{
  for (const bool k_ssh : {false, true})
  {
    const ScopedEnvironment k_connection("SSH_CONNECTION",
                                         k_ssh ? "set" : nullptr);
    const ScopedEnvironment k_client("SSH_CLIENT", k_ssh ? "set" : nullptr);
    const ScopedEnvironment k_tty("SSH_TTY", k_ssh ? "set" : nullptr);
    for (const char* const k_value : {
             static_cast<const char*>(nullptr),
             "",
             "0",
             "1",
             "false",
             "no",
             "off",
             " 0",
             "00",
         })
    {
      const ScopedEnvironment k_copy(kClipboardEnvironment, k_value);
      // The empty case must be distinct from the unset case on this host.
      CHECK(readEnvironment(kClipboardEnvironment) ==
            (k_value == nullptr ? std::nullopt
                                : std::optional<std::string>(k_value)));
      for (const bool k_terminal : {false, true})
      {
        CAPTURE(k_ssh, k_value, k_terminal);
        Fixture run;
        run.terminal_stdout = k_terminal;
        const bool k_enabled =
            k_value == nullptr || std::string_view(k_value) != "0";
        CHECK(runWithFixture(run, {"first"}) == 0);
        CHECK(run.terminal_queries == (k_enabled ? 1U : 0U));
        if (k_enabled && k_terminal)
        {
          checkEvents(run, {
                               event(EventKind::kOutput, "first\n"),
                               event(EventKind::kCopy, "first"),
                           });
        }
        else
        {
          checkEvents(run, {event(EventKind::kOutput, "first\n")});
        }
      }
    }
  }
}

TEST_CASE(
    "Non-conversion actions and conversion with no delivered results do not "
    "copy")
{
  const ScopedEnvironment k_copy(kClipboardEnvironment, nullptr);
  SECTION("Information and parse errors bypass clipboard eligibility")
  {
    for (const auto k_arguments : {
             std::initializer_list<std::string_view> {},
             std::initializer_list<std::string_view> {"--help"},
         })
    {
      Fixture help;
      CHECK(runWithFixture(help, k_arguments) == 0);
      CHECK(help.terminal_queries == 0);
      REQUIRE(help.events.size() == 1);
      CHECK(help.events.front().kind == EventKind::kOutput);
      CHECK(
          help.events.front().text.contains("USAGE: np [options] [PATH...]\n"));
    }

    Fixture version;
    CHECK(runWithFixture(version, {"--version"}) == 0);
    CHECK(version.terminal_queries == 0);
    REQUIRE(version.events.size() == 1);
    CHECK(version.events.front().kind == EventKind::kOutput);
    CHECK(version.events.front().text.contains("(ver. "));
    CHECK(version.events.front().text.ends_with(
        "https://github.com/kippesp/normpath\n"));

    Fixture no_operand;
    CHECK(runWithFixture(no_operand, {"--"}) == 2);
    CHECK(no_operand.terminal_queries == 0);
    checkEvents(no_operand,
                {
                    event(EventKind::kDiagnostic,
                          "np: error: No path provided; see --help\n"),
                });

    Fixture bad_option;
    CHECK(runWithFixture(bad_option, {"first", "--bad"}) == 2);
    CHECK(bad_option.terminal_queries == 0);
    checkEvents(bad_option,
                {
                    event(EventKind::kDiagnostic,
                          "np: error: Unknown option; see --help\n"),
                });
  }
  SECTION("Stdin EOF and rejected inputs leave the clipboard untouched")
  {
    Fixture empty;
    CHECK(runWithFixture(empty, {"-"}) == 0);
    checkEvents(empty, {event(EventKind::kEof)});

    Fixture rejected;
    rejected.input = {{.text = "\xFF", .line = 3, .valid_utf8 = false}};
    CHECK(runWithFixture(rejected, {"-"}) == 1);
    checkEvents(rejected,
                {
                    event(EventKind::kRead, "\xFF"),
                    event(EventKind::kDiagnostic,
                          "np: error: stdin line 3: ill-formed UTF-8\n"),
                    event(EventKind::kEof),
                });
  }
}

TEST_CASE(
    "Copying preserves delivered bytes, shell quotes, and record boundaries")
{
  const ScopedEnvironment k_copy(kClipboardEnvironment, nullptr);
  Fixture run;
  run.input = {
      {.text = "from stdin", .line = 1, .valid_utf8 = true},
      {.text = "caf\xC3\xA9-\xF0\x9F\x98\x80", .line = 2, .valid_utf8 = true},
  };
  #ifdef _WIN32
  CHECK(runWithFixture(run, {"first", "-", "middle", "-", "last"}) == 0);
  #else
  CHECK(runWithFixture(run, {"first", "-", "file:///tmp/a%0Ab", "-", "last"}) ==
        0);
  #endif
  CHECK(run.terminal_queries == 1);
  const auto k_copied = checkCopiedOutput(run);
  REQUIRE(k_copied.results.size() == 5);
  CHECK(k_copied.results.front() == "first");
  CHECK(k_copied.results.at(1).size() ==
        std::string_view("from stdin").size() + 2);
  CHECK(k_copied.results.at(1).contains("from stdin"));
  CHECK(k_copied.results.at(2).contains("caf\xC3\xA9-\xF0\x9F\x98\x80"));
  #ifndef _WIN32
  CHECK(k_copied.results.at(3) == "'/tmp/a\nb'");
  #endif
  CHECK(k_copied.results.back() == "last");
  REQUIRE(run.events.size() == 10);
  CHECK(run.events.at(5).kind == EventKind::kEof);
  CHECK(run.events.at(7).kind == EventKind::kEof);
  CHECK(run.events.back().kind == EventKind::kCopy);
}

TEST_CASE(
    "Stdin publication follows EOF and a mixed run excludes rejected results")
{
  const ScopedEnvironment k_copy(kClipboardEnvironment, nullptr);
  const std::string k_payload = "first" + std::string(kSeparator) + "last";
  SECTION("Stdin rows reach stdout before EOF and the sole copy")
  {
    Fixture run;
    run.input = {
        {.text = "first", .line = 1, .valid_utf8 = true},
        {.text = "last", .line = 2, .valid_utf8 = true},
    };
    CHECK(runWithFixture(run, {"-"}) == 0);
    checkEvents(run, {
                         event(EventKind::kRead, "first"),
                         event(EventKind::kOutput, "first\n"),
                         event(EventKind::kRead, "last"),
                         event(EventKind::kOutput, "last\n"),
                         event(EventKind::kEof),
                         event(EventKind::kCopy, k_payload),
                     });
  }
  SECTION("A rejection keeps status 1 and does not contribute to the payload")
  {
    Fixture run;
    CHECK(runWithFixture(run, {"first", "", "last"}) == 1);
    checkEvents(run, {
                         event(EventKind::kOutput, "first\n"),
                         event(EventKind::kDiagnostic, kRejectEmpty),
                         event(EventKind::kOutput, "last\n"),
                         event(EventKind::kCopy, k_payload),
                     });
  }
}

TEST_CASE("Traversal failure prevents copying after an earlier delivery")
{
  const ScopedEnvironment k_copy(kClipboardEnvironment, nullptr);
  Fixture run;
  SECTION("Stdin read failure")
  {
    run.fail_input_at_end = true;
    CHECK(runWithFixture(run, {"first", "-", "last"}) == 2);
    checkEvents(run, {
                         event(EventKind::kOutput, "first\n"),
                         event(EventKind::kFailedRead),
                         event(EventKind::kDiagnostic, kReadDiagnostic),
                     });
  }
  SECTION("Stdout write or flush failure")
  {
    for (const auto& k_failure : {
             OutputFailure {
                 .attempt = 2,
                 .bytes_delivered = 3,
                 .reason = "standard stream write failed",
             },
             OutputFailure {
                 .attempt = 2,
                 .bytes_delivered = 7,
                 .reason = "standard stream flush failed",
             },
         })
    {
      Fixture failing_output;
      failing_output.output_failure = k_failure;
      CHECK(runWithFixture(failing_output, {"first", "second", "last"}) == 2);
      checkEvents(
          failing_output,
          {
              event(EventKind::kOutput, "first\n"),
              event(
                  EventKind::kFailedOutput,
                  std::string("second\n").substr(0, k_failure.bytes_delivered)),
              event(EventKind::kDiagnostic,
                    "np: error: " + std::string(k_failure.reason) + "\n"),
          });
    }
  }
  SECTION("Stderr failure when reporting a rejection")
  {
    run.fail_stderr_on = 1;
    CHECK(runWithFixture(run, {"first", "", "last"}) == 2);
    checkEvents(run, {
                         event(EventKind::kOutput, "first\n"),
                         event(EventKind::kDiagnostic, kRejectEmpty),
                     });
  }
}

TEST_CASE(
    "Native refusal warns after stdout and preserves the conversion status")
{
  const ScopedEnvironment k_copy(kClipboardEnvironment, nullptr);
  Fixture run;
  run.clipboard_failure = np::kClipboardWriteFailed;
  const Event k_warning = event(EventKind::kDiagnostic, kWarningRefusal);
  SECTION("Success")
  {
    CHECK(runWithFixture(run, {"first"}) == 0);
    checkEvents(run, {
                         event(EventKind::kOutput, "first\n"),
                         event(EventKind::kCopy, "first"),
                         k_warning,
                     });
  }
  SECTION("Rejection")
  {
    CHECK(runWithFixture(run, {"first", "", "last"}) == 1);
    checkEvents(run, {
                         event(EventKind::kOutput, "first\n"),
                         event(EventKind::kDiagnostic, kRejectEmpty),
                         event(EventKind::kOutput, "last\n"),
                         event(EventKind::kCopy,
                               "first" + std::string(kSeparator) + "last"),
                         k_warning,
                     });
  }
  SECTION("Failed warning delivery returns 2 with no further diagnostic")
  {
    run.fail_stderr_on = 1;
    CHECK(runWithFixture(run, {"first"}) == 2);
    checkEvents(run, {
                         event(EventKind::kOutput, "first\n"),
                         event(EventKind::kCopy, "first"),
                         k_warning,
                     });
  }
}

TEST_CASE("Native conversion storage exhaustion takes the fatal path")
{
  const ScopedEnvironment k_copy(kClipboardEnvironment, nullptr);
  Fixture run;
  run.exhaust_native_storage = true;
  CHECK(runWithFixture(run, {"first"}) == 2);
  checkEvents(run, {
                       event(EventKind::kOutput, "first\n"),
                       event(EventKind::kCopy, "first"),
                       event(EventKind::kDiagnostic, kUnexpectedDiagnostic),
                   });
}

  #ifndef _WIN32
TEST_CASE(
    "Ill-formed operand bytes remain on stdout and abandon an eligible copy")
{
  const ScopedEnvironment k_copy(kClipboardEnvironment, nullptr);
  const Event k_good = event(EventKind::kOutput, "/tmp/ok\n");
  const Event k_invalid = event(EventKind::kOutput,
                                "'/tmp/a\xFF"
                                "b'\n");
  Fixture run;
  SECTION("Warning after complete output")
  {
    CHECK(runWithFixture(run, {"/tmp/ok",
                               "/tmp/a\xFF"
                               "b",
                               "last"}) == 0);
    checkEvents(
        run,
        {
            k_good,
            k_invalid,
            event(EventKind::kOutput, "last\n"),
            event(EventKind::kDiagnostic,
                  "np: warning: result was not copied: result is not UTF-8\n"),
        });
  }
  SECTION("Aborted traversal suppresses the warning")
  {
    run.fail_input_at_end = true;
    CHECK(runWithFixture(run, {"/tmp/ok",
                               "/tmp/a\xFF"
                               "b",
                               "-"}) == 2);
    checkEvents(run, {
                         k_good,
                         k_invalid,
                         event(EventKind::kFailedRead),
                         event(EventKind::kDiagnostic, kReadDiagnostic),
                     });
  }
  SECTION("Ineligible invocation does not validate the clipboard text")
  {
    run.terminal_stdout = false;
    CHECK(runWithFixture(run, {"/tmp/ok",
                               "/tmp/a\xFF"
                               "b"}) == 0);
    checkEvents(run, {k_good, k_invalid});
  }
}
  #endif

TEST_CASE("Retention exhaustion releases earlier text and stops retention")
{
  const ScopedEnvironment k_copy(kClipboardEnvironment, nullptr);
  FailingResource resource;
  Fixture run;
  const std::string k_first(1024, 'a');
  const std::string k_second(4096, 'b');
  const std::string k_third(6144, 'c');
  const Event k_first_output = event(EventKind::kOutput, k_first + '\n');
  const Event k_second_output = event(EventKind::kOutput, k_second + '\n');
  const Event k_third_output = event(EventKind::kOutput, k_third + '\n');
  const Event k_warning = event(EventKind::kDiagnostic, kWarningRetention);

  SECTION("Completed traversal with status 0")
  {
    const ScopedDefaultResource k_pmr(resource);
    CHECK(runWithFixture(run, {k_first, k_second, k_third}) == 0);
    checkEvents(run,
                {k_first_output, k_second_output, k_third_output, k_warning});
  }
  SECTION("Completed traversal with a later rejection")
  {
    const ScopedDefaultResource k_pmr(resource);
    CHECK(runWithFixture(run, {k_first, k_second, k_third, ""}) == 1);
    checkEvents(run, {
                         k_first_output,
                         k_second_output,
                         k_third_output,
                         event(EventKind::kDiagnostic, kRejectFourth),
                         k_warning,
                     });
  }
  SECTION("Aborted traversal suppresses the pending warning")
  {
    run.fail_input_at_end = true;
    const ScopedDefaultResource k_pmr(resource);
    CHECK(runWithFixture(run, {k_first, k_second, k_third, "-"}) == 2);
    checkEvents(run, {
                         k_first_output,
                         k_second_output,
                         k_third_output,
                         event(EventKind::kFailedRead),
                         event(EventKind::kDiagnostic, kReadDiagnostic),
                     });
  }
  CHECK(resource.attempts() == 2);
  CHECK(resource.releases() == 1);
}

#endif

// NOLINTEND(readability-function-cognitive-complexity)
