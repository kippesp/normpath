#include "clipboard.h"

#include "clipboard_windows_conversion.h"

#include <Windows.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <new>
#include <span>
#include <string_view>
#include <type_traits>

namespace np {
namespace {

constexpr std::size_t kMaxUtf8CharacterBytes = 4;

std::size_t firstUtf8ChunkSize(std::string_view a_text, std::size_t a_limit)
{
  if (a_text.size() <= a_limit)
    return a_text.size();

  // Back up from a split within a UTF-8 character.  Bound the search even for
  // malformed input, which the strict native conversion will reject.
  std::size_t size = a_limit;
  while (a_limit - size < kMaxUtf8CharacterBytes - 1 &&
         (static_cast<unsigned char>(a_text.at(size)) & 0xC0U) == 0x80U)
    --size;
  return size;
}

int convertUtf8Chunk(std::string_view a_chunk, std::span<wchar_t> a_output)
{
  return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, a_chunk.data(),
                             static_cast<int>(a_chunk.size()), a_output.data(),
                             static_cast<int>(a_output.size()));
}

struct FreeClipboardStorage {
  void operator()(HGLOBAL a_storage) const { GlobalFree(a_storage); }
};

struct DestroyClipboardWindow {
  void operator()(HWND a_window) const { DestroyWindow(a_window); }
};

struct CloseOpenClipboard {
  void operator()(HWND /*a_owner*/) const { CloseClipboard(); }
};

using ClipboardStorage =
    std::unique_ptr<std::remove_pointer_t<HGLOBAL>, FreeClipboardStorage>;
using ClipboardWindow =
    std::unique_ptr<std::remove_pointer_t<HWND>, DestroyClipboardWindow>;
using OpenedClipboard =
    std::unique_ptr<std::remove_pointer_t<HWND>, CloseOpenClipboard>;

OpenedClipboard openClipboardWithRetry(HWND a_owner)
{
  constexpr int k_attempts = 5;
  constexpr DWORD k_retry_delay_ms = 10;
  for (int attempt = 1; attempt <= k_attempts; ++attempt)
  {
    if (OpenClipboard(a_owner) != 0)
      return OpenedClipboard(a_owner);
    if (attempt < k_attempts)
      Sleep(k_retry_delay_ms);
  }
  return {};
}

std::expected<void, std::string_view> prepareClipboardStorage(
    HGLOBAL a_storage, std::size_t a_code_units, std::string_view a_text)
{
  auto* const k_data = static_cast<wchar_t*>(GlobalLock(a_storage));
  if (k_data == nullptr)
    return std::unexpected(kClipboardStorageLockFailed);
  const auto k_unlock = [a_storage](wchar_t* /*a_data*/) {
    GlobalUnlock(a_storage);
  };
  const std::unique_ptr<wchar_t, decltype(k_unlock)> k_locked(k_data, k_unlock);
  // The movable block has space for a_code_units wchar_t values and remains
  // locked throughout the conversion.
#ifdef __clang__
  #pragma clang diagnostic push
  #pragma clang diagnostic ignored "-Wunsafe-buffer-usage-in-container"
#endif
  const std::span k_output(k_locked.get(), a_code_units);
#ifdef __clang__
  #pragma clang diagnostic pop
#endif
  return clipboard_windows::fillClipboardUtf16(a_text, k_output);
}

}  // namespace

namespace clipboard_windows {

std::expected<std::size_t, std::string_view> measureClipboardUtf16(
    std::string_view a_text, std::size_t a_chunk_limit)
{
  const auto k_limit =
      std::clamp(a_chunk_limit, kMaxUtf8CharacterBytes, kUtf8ChunkLimit);
  std::size_t code_units = 0;
  while (!a_text.empty())
  {
    const auto k_chunk = a_text.substr(0, firstUtf8ChunkSize(a_text, k_limit));
    const int k_units = convertUtf8Chunk(k_chunk, {});
    if (k_units == 0)
      return std::unexpected(kClipboardUtf16ConversionFailed);
    // UTF-16 uses no more code units than UTF-8 uses bytes for each chunk.
    code_units += static_cast<std::size_t>(k_units);
    a_text.remove_prefix(k_chunk.size());
  }
  return code_units;
}

std::expected<void, std::string_view> fillClipboardUtf16(
    std::string_view a_text, std::span<wchar_t> a_output,
    std::size_t a_chunk_limit)
{
  const auto k_limit =
      std::clamp(a_chunk_limit, kMaxUtf8CharacterBytes, kUtf8ChunkLimit);
  while (!a_text.empty())
  {
    const auto k_chunk = a_text.substr(0, firstUtf8ChunkSize(a_text, k_limit));
    if (a_output.size() <= 1)
      return std::unexpected(kClipboardUtf16ConversionFailed);
    // Reserve the final NUL and keep the native capacity within signed int.
    const auto k_capacity =
        std::min<std::size_t>(a_output.size() - 1, k_chunk.size());
    const int k_units = convertUtf8Chunk(k_chunk, a_output.first(k_capacity));
    if (k_units == 0)
      return std::unexpected(kClipboardUtf16ConversionFailed);
    a_output = a_output.subspan(static_cast<std::size_t>(k_units));
    a_text.remove_prefix(k_chunk.size());
  }
  if (a_output.empty())
    return std::unexpected(kClipboardUtf16ConversionFailed);
  a_output.front() = L'\0';
  return {};
}

}  // namespace clipboard_windows

std::expected<void, std::string_view> writeClipboardText(
    std::string_view a_text)
{
  const auto k_length = clipboard_windows::measureClipboardUtf16(a_text);
  if (!k_length)
    return std::unexpected(k_length.error());
  if (*k_length >= SIZE_MAX / sizeof(wchar_t))
    throw std::bad_alloc();

  const auto k_code_units = *k_length + 1;
  ClipboardStorage storage(
      GlobalAlloc(GMEM_MOVEABLE, k_code_units * sizeof(wchar_t)));
  if (!storage)
    throw std::bad_alloc();
  if (auto prepared =
          prepareClipboardStorage(storage.get(), k_code_units, a_text);
      !prepared)
    return prepared;

  // EmptyClipboard requires an owner window before SetClipboardData can
  // publish.
  const ClipboardWindow k_owner(
      CreateWindowExW(0, L"STATIC", nullptr, WS_POPUP, 0, 0, 0, 0, nullptr,
                      nullptr, GetModuleHandleW(nullptr), nullptr));
  if (!k_owner)
    return std::unexpected(kClipboardOwnerCreationFailed);
  const auto k_clipboard = openClipboardWithRetry(k_owner.get());
  if (!k_clipboard)
    return std::unexpected(kClipboardOpenFailed);
  if (EmptyClipboard() == 0)
    return std::unexpected(kClipboardClearFailed);
  if (SetClipboardData(CF_UNICODETEXT, storage.get()) == nullptr)
    return std::unexpected(kClipboardWriteFailed);
  [[maybe_unused]] const auto* const k_transferred = storage.release();
  return {};
}

}  // namespace np
