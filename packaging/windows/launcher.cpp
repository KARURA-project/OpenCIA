// WinGet links this executable into its Links directory. Resolve the real path
// so that the Windows loader finds OpenCV beside the actual CLI in bin.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstdio>
#include <string>
#include <vector>

int wmain() {
  std::vector<wchar_t> path(32768);
  const auto size = static_cast<DWORD>(path.size());
  auto n = GetModuleFileNameW(nullptr, path.data(), size);
  if (!n || n >= size)
    return 1;
  HANDLE file =
      CreateFileW(path.data(), FILE_READ_ATTRIBUTES,
                  FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                  nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE)
    return 1;
  n = GetFinalPathNameByHandleW(file, path.data(), size, FILE_NAME_NORMALIZED);
  CloseHandle(file);
  if (!n || n >= size)
    return 1;
  std::wstring program(path.data(), n);
  program.resize(program.find_last_of(L'\\') + 1);
  program += L"bin\\opencia_cli.exe";
  std::wstring command(GetCommandLineW());
  STARTUPINFOW startup{};
  startup.cb = sizeof(startup);
  PROCESS_INFORMATION child{};
  if (!CreateProcessW(program.c_str(), command.data(), nullptr, nullptr, TRUE,
                      0, nullptr, nullptr, &startup, &child)) {
    std::fprintf(stderr, "Could not start OpenCIA (Windows error %lu)\n",
                 GetLastError());
    return 1;
  }
  CloseHandle(child.hThread);
  DWORD code = 1;
  if (WaitForSingleObject(child.hProcess, INFINITE) == WAIT_OBJECT_0)
    GetExitCodeProcess(child.hProcess, &code);
  CloseHandle(child.hProcess);
  return static_cast<int>(code);
}
