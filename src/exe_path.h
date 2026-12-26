#pragma once
#include <windows.h>
#include <iterator>
#include <string>

// Pfad einer Datei im Ordner der laufenden Exe.
inline std::wstring besideExe(const wchar_t* fileName) {
    wchar_t buf[MAX_PATH * 4];
    const DWORD n = GetModuleFileNameW(nullptr, buf, static_cast<DWORD>(std::size(buf)));
    std::wstring path(buf, n);
    path.erase(path.find_last_of(L'\\') + 1);
    return path + fileName;
}
