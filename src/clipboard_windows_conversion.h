#pragma once

#include <climits>
#include <cstddef>
#include <expected>
#include <span>
#include <string_view>

namespace np::clipboard_windows {

inline constexpr auto kUtf8ChunkLimit = static_cast<std::size_t>(INT_MAX);

// The smaller limit is used to exercise chunk boundaries without a large input.
std::expected<std::size_t, std::string_view> measureClipboardUtf16(
    std::string_view a_text, std::size_t a_chunk_limit = kUtf8ChunkLimit);

std::expected<void, std::string_view> fillClipboardUtf16(
    std::string_view a_text, std::span<wchar_t> a_output,
    std::size_t a_chunk_limit = kUtf8ChunkLimit);

}  // namespace np::clipboard_windows
