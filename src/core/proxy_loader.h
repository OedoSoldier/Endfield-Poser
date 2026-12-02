#pragma once
// Shared loader for the EIEM-derived DX / Vulkan forwarding proxies (AGPL-3.0).
#include "plugin_paths.h"
#include <vector>

static std::vector<std::wstring> LoadDisabledPlugins(const std::wstring &directory) {
  std::vector<std::wstring> disabled;
  FILE *f = _wfopen((directory + L"\\applepie_manager_config.txt").c_str(), L"rt, ccs=UTF-8");
  if (!f) return disabled;
  bool inPlugins = false;
  wchar_t line[512];
  while (fgetws(line, 512, f)) {
    size_t n = wcslen(line);
    while (n && (line[n-1] == L'\n' || line[n-1] == L'\r' || line[n-1] == L' ')) line[--n] = 0;
    if (line[0] == L'[') { inPlugins = _wcsicmp(line, L"[plugins]") == 0; continue; }
    if (!inPlugins) continue;
    wchar_t *eq = wcschr(line, L'=');
    if (!eq) continue;
    *eq = 0;
    wchar_t *end = eq;
    while (end > line && end[-1] == L' ') *--end = 0;
    const wchar_t *value = eq + 1;
    while (*value == L' ') ++value;
    if (wcscmp(value, L"0") == 0 && line[0]) disabled.emplace_back(line);
  }
  fclose(f);
  return disabled;
}

static bool IsPluginDisabledInList(const std::vector<std::wstring> &disabled, const wchar_t *name) {
  for (const auto &entry : disabled)
    if (_wcsicmp(entry.c_str(), name) == 0) return true;
  return false;
}

static bool IsPluginDisabled(const std::wstring &directory, const wchar_t *name) {
  return IsPluginDisabledInList(LoadDisabledPlugins(directory), name);
}

static void LoadPluginDirectory(const std::wstring &directory, const char *source) {
  if (directory.empty()) return;
  HANDLE log = CreateFileW((directory + L"\\poser_log.txt").c_str(), FILE_APPEND_DATA,
                           FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
  if (log != INVALID_HANDLE_VALUE) {
    char msg[256];
    int len = _snprintf_s(msg, sizeof(msg), _TRUNCATE,
                          "[PROXY] plugins loaded via %s (absolute executable directory)\n", source);
    if (len > 0) {
      DWORD written = 0;
      WriteFile(log, msg, DWORD(len), &written, nullptr);
    }
    CloseHandle(log);
  }
  const auto disabled = LoadDisabledPlugins(directory);
  WIN32_FIND_DATAW data;
  HANDLE find = FindFirstFileW((directory + L"\\*.dll").c_str(), &data);
  if (find != INVALID_HANDLE_VALUE) {
    do {
      if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
          _wcsicmp(data.cFileName, L"applepie_manager.dll") == 0 ||
          IsPluginDisabledInList(disabled, data.cFileName)) continue;
      LoadLibraryW((directory + L"\\" + data.cFileName).c_str());
    } while (FindNextFileW(find, &data));
    FindClose(find);
  }
  LoadLibraryW((directory + L"\\applepie_manager.dll").c_str());
}

static DWORD WINAPI LoadPlugin(LPVOID source) {
  try { LoadPluginDirectory(ProxyPluginDirectory(), static_cast<const char *>(source)); }
  catch (...) { OutputDebugStringW(L"Endfield Poser: plugin loader failed\n"); }
  return 0;
}
static void StartPluginLoader(HMODULE module, const char *source) {
  DisableThreadLibraryCalls(module);
  HANDLE thread = CreateThread(nullptr, 0, LoadPlugin, const_cast<char *>(source), 0, nullptr);
  if (thread) CloseHandle(thread);
}
