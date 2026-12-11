#ifndef NP_CLIPBOARD_H
#define NP_CLIPBOARD_H

#include <expected>
#include <string_view>

namespace np {

inline constexpr std::string_view kClipboardUnavailable =
    "clipboard is unavailable";
inline constexpr std::string_view kClipboardStringCreationFailed =
    "could not create clipboard text";
inline constexpr std::string_view kClipboardWriteFailed =
    "clipboard refused the write";
inline constexpr std::string_view kClipboardCommunicationFailed =
    "clipboard communication failed";
inline constexpr std::string_view kClipboardUtf16ConversionFailed =
    "could not convert clipboard text to UTF-16";
inline constexpr std::string_view kClipboardStorageLockFailed =
    "could not lock clipboard text storage";
inline constexpr std::string_view kClipboardOwnerCreationFailed =
    "could not create clipboard owner window";
inline constexpr std::string_view kClipboardOpenFailed =
    "could not open clipboard";
inline constexpr std::string_view kClipboardClearFailed =
    "could not empty clipboard";

// The payload is well-formed UTF-8. Native failures return a fixed reason.
// Identified resource exhaustion propagates as std::bad_alloc.
[[nodiscard]] std::expected<void, std::string_view> writeClipboardText(
    std::string_view a_text);

}  // namespace np

#endif  // NP_CLIPBOARD_H
