// Error type of the C++ port of BeoPort.Setup (C#: the exception whose Message the wizard shows).
#pragma once

#include <windows.h>

#include <string>

namespace BeoPortSetup {

/// <summary>Error with a message for the user (C#: InvalidDataException, InvalidOperationException, Win32Exception).</summary>
struct SetupError
{
    std::wstring message;
};

/// <summary>System text of a Win32 error code (C#: Win32Exception.Message).</summary>
inline std::wstring Win32Message(DWORD code)
{
    wchar_t* buffer = nullptr;
    const auto length = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, code, 0, reinterpret_cast<wchar_t*>(&buffer), 0, nullptr);
    std::wstring text = length > 0 ? std::wstring(buffer, length) : L"Error " + std::to_wstring(code);
    LocalFree(buffer);
    while (!text.empty() && (text.back() == L'\r' || text.back() == L'\n' || text.back() == L' '))
        text.pop_back();
    return text;
}

[[noreturn]] inline void ThrowWin32(DWORD code)
{
    throw SetupError{Win32Message(code)};
}

[[noreturn]] inline void ThrowLastError()
{
    ThrowWin32(GetLastError());
}

} // namespace BeoPortSetup
