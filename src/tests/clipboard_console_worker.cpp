#include <Windows.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <expected>
#include <filesystem>
#include <fstream>
#include <ios>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>

namespace {

constexpr DWORD kChildTimeoutMs = 5000;
constexpr DWORD kCancelTimeoutMs = 7500;
constexpr DWORD kCancelPollMs = 10;

struct CloseNativeHandle {
  void operator()(HANDLE a_handle) const { CloseHandle(a_handle); }
};

using NativeHandle =
    std::unique_ptr<std::remove_pointer_t<HANDLE>, CloseNativeHandle>;

SECURITY_ATTRIBUTES inheritableHandles()
{
  return {
      .nLength = sizeof(SECURITY_ATTRIBUTES),
      .lpSecurityDescriptor = nullptr,
      .bInheritHandle = TRUE,
  };
}

NativeHandle openFile(const wchar_t* a_path, DWORD a_access)
{
  auto inheritable = inheritableHandles();
  auto* const k_file =
      CreateFileW(a_path, a_access, FILE_SHARE_READ | FILE_SHARE_WRITE,
                  &inheritable, OPEN_EXISTING, 0, nullptr);
  if (k_file == INVALID_HANDLE_VALUE)
    return {};
  return NativeHandle(k_file);
}

bool makePipe(NativeHandle& a_read, NativeHandle& a_write)
{
  auto inheritable = inheritableHandles();
  HANDLE read = nullptr;
  HANDLE write = nullptr;
  constexpr DWORD k_pipe_size = 65536;
  if (CreatePipe(&read, &write, &inheritable, k_pipe_size) == 0)
    return false;
  a_read.reset(read);
  a_write.reset(write);
  return true;
}

struct InputHandles {
  NativeHandle read;
  NativeHandle writer;
};

std::expected<InputHandles, int> openInput(std::wstring_view a_kind,
                                           const wchar_t* a_path)
{
  InputHandles input;
  if (a_kind == L"console")
  {
    input.read = openFile(L"CONIN$", GENERIC_READ | GENERIC_WRITE);
  }
  else if (a_kind == L"file")
  {
    input.read = openFile(a_path, GENERIC_READ);
  }
  else if (a_kind == L"pipe" || a_kind == L"abort")
  {
    if (!makePipe(input.read, input.writer) ||
        SetHandleInformation(input.writer.get(), HANDLE_FLAG_INHERIT, 0) == 0)
      return std::unexpected(13);
    if (a_kind == L"pipe")
      input.writer.reset();
  }
  if (!input.read)
    return std::unexpected(14);
  return input;
}

bool waitForCancellation(HANDLE a_thread, const wchar_t* a_signal)
{
  const auto k_start = GetTickCount64();
  while (GetTickCount64() - k_start < kCancelTimeoutMs)
  {
    if (GetFileAttributesW(a_signal) != INVALID_FILE_ATTRIBUTES)
    {
      if (CancelSynchronousIo(a_thread) != 0)
        return true;
      if (GetLastError() != ERROR_NOT_FOUND)
        return false;
    }
    Sleep(kCancelPollMs);
  }
  return false;
}

bool saveResult(const wchar_t* a_path, DWORD a_exit_code, HANDLE a_stderr)
{
  std::ofstream result(std::filesystem::path(a_path), std::ios::binary);
  result << a_exit_code << '\n';
  while (result)
  {
    std::array<char, 4096> bytes {};
    DWORD count = 0;
    if (ReadFile(a_stderr, bytes.data(), static_cast<DWORD>(bytes.size()),
                 &count, nullptr) == 0)
      return GetLastError() == ERROR_BROKEN_PIPE && result.flush().good();
    if (count != 0)
      result.write(bytes.data(), static_cast<std::streamsize>(count));
  }
  return false;
}

struct DeleteAttributeList {
  void operator()(LPPROC_THREAD_ATTRIBUTE_LIST a_list) const
  {
    DeleteProcThreadAttributeList(a_list);
  }
};

struct FreeProcessHeapStorage {
  void operator()(void* a_storage) const
  {
    HeapFree(GetProcessHeap(), 0, a_storage);
  }
};

bool createChild(HANDLE a_job, STARTUPINFOEXW a_startup, const wchar_t* a_exe,
                 std::wstring& a_command, PROCESS_INFORMATION& a_child)
{
  SIZE_T size = 0;
  InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
  if (size == 0)
    return false;
  const std::unique_ptr<void, FreeProcessHeapStorage> k_storage(
      HeapAlloc(GetProcessHeap(), 0, size));
  if (!k_storage)
    return false;
  auto* const k_list =
      static_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(k_storage.get());
  if (InitializeProcThreadAttributeList(k_list, 1, 0, &size) == 0)
    return false;
  const std::unique_ptr<std::remove_pointer_t<LPPROC_THREAD_ATTRIBUTE_LIST>,
                        DeleteAttributeList>
      k_attributes(k_list);
  if (UpdateProcThreadAttribute(
          k_attributes.get(), 0, PROC_THREAD_ATTRIBUTE_JOB_LIST,
          static_cast<void*>(&a_job), sizeof(a_job), nullptr, nullptr) == 0)
    return false;
  a_startup.lpAttributeList = k_attributes.get();
  return CreateProcessW(a_exe, a_command.data(), nullptr, nullptr, TRUE,
                        EXTENDED_STARTUPINFO_PRESENT, nullptr, nullptr,
                        &a_startup.StartupInfo, &a_child) != 0;
}

int runWorker(std::span<wchar_t* const> a_args)
{
  std::array<const wchar_t*, 6> fields {};
  if (a_args.size() != fields.size())
    return 10;
  std::ranges::copy(a_args, fields.begin());
  const auto& [k_exe, k_command, k_input_name, k_input_path, k_result_path,
               k_cancel_path] = fields;
  std::wstring command(k_command);
  const std::wstring_view k_input_kind(k_input_name);

  if (SetConsoleCP(CP_UTF8) == 0 || SetConsoleOutputCP(CP_UTF8) == 0)
    return 11;
  const auto k_output = openFile(L"CONOUT$", GENERIC_READ | GENERIC_WRITE);
  if (!k_output)
    return 12;

  const auto k_input = openInput(k_input_kind, k_input_path);
  if (!k_input)
    return k_input.error();

  NativeHandle stderr_reader;
  NativeHandle stderr_writer;
  if (!makePipe(stderr_reader, stderr_writer) ||
      SetHandleInformation(stderr_reader.get(), HANDLE_FLAG_INHERIT, 0) == 0)
    return 15;

  // Assign np to this job at creation.  Killing the worker closes the job and
  // terminates np, even if the worker has not yet received the child handles.
  const NativeHandle k_job(CreateJobObjectW(nullptr, nullptr));
  JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits {};
  limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
  if (!k_job ||
      SetInformationJobObject(k_job.get(), JobObjectExtendedLimitInformation,
                              &limits, sizeof(limits)) == 0)
    return 16;

  STARTUPINFOEXW startup {};
  startup.StartupInfo.cb = sizeof(startup);
  startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
  startup.StartupInfo.hStdInput = k_input->read.get();
  startup.StartupInfo.hStdOutput = k_output.get();
  startup.StartupInfo.hStdError = stderr_writer.get();
  PROCESS_INFORMATION child {};
  if (!createChild(k_job.get(), startup, k_exe, command, child))
    return 17;
  const NativeHandle k_process(child.hProcess);
  const NativeHandle k_thread(child.hThread);
  stderr_writer.reset();

  const bool k_cancelled = k_input_kind != L"abort" ||
                           waitForCancellation(k_thread.get(), k_cancel_path);
  if (!k_cancelled ||
      WaitForSingleObject(k_process.get(), kChildTimeoutMs) != WAIT_OBJECT_0)
  {
    TerminateProcess(k_process.get(), 1);
    WaitForSingleObject(k_process.get(), kChildTimeoutMs);
    return k_cancelled ? 20 : 19;
  }
  // The fixtures emit bounded diagnostics and np does not start descendants.
  DWORD exit_code = 0;
  if (GetExitCodeProcess(k_process.get(), &exit_code) == 0 ||
      !saveResult(k_result_path, exit_code, stderr_reader.get()))
    return 21;
  return 0;
}

}  // namespace

// The Windows CRT calls this entry point across translation units.
// NOLINTNEXTLINE(misc-use-internal-linkage)
int wmain(int a_argc, wchar_t* a_argv[])
{
#ifdef __clang__
  #pragma clang diagnostic push
  #pragma clang diagnostic ignored "-Wunsafe-buffer-usage-in-container"
#endif
  const std::span<wchar_t* const> k_args(a_argv,
                                         static_cast<std::size_t>(a_argc));
#ifdef __clang__
  #pragma clang diagnostic pop
#endif
  return runWorker(k_args.subspan(1));
}
