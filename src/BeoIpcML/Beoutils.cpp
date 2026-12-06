// C++ port of Beoutils.cs.
#include "Beoutils.h"

#include "DotNet.h"

#include <exception>
#include <stdexcept>
#include <string>

namespace BeoIpcML {

namespace Beoutils {

void DWriteLn(const std::string& text)
{
    DotNet::ConsoleWriteLine(text);
}

void OutputDebugString(const std::string& text)
{
    DotNet::TraceWriteLine(text);
}

int RegReadInteger(HKEY root, const std::string& key, const std::string& name, int defaultValue)
{
    // C#: missing rights and I/O errors are swallowed; in Win32 these are the error codes of the calls.
    const auto wideKey = DotNet::Wide(key);
    const auto wideName = DotNet::Wide(name);
    HKEY read;
    if (RegOpenKeyExW(root, wideKey.c_str(), 0, KEY_READ, &read) == ERROR_SUCCESS)
    {
        DWORD type = 0, value = 0, size = sizeof(value);
        const auto result = RegQueryValueExW(read, wideName.c_str(), nullptr, &type, reinterpret_cast<BYTE*>(&value), &size);
        RegCloseKey(read);
        if (result == ERROR_SUCCESS && type == REG_DWORD)
            return static_cast<int>(value);
    }
    RegWriteInteger(root, key, name, defaultValue);
    return defaultValue;
}

void RegWriteInteger(HKEY root, const std::string& key, const std::string& name, int value)
{
    HKEY k;
    if (RegCreateKeyExW(root, DotNet::Wide(key).c_str(), 0, nullptr, 0, KEY_WRITE, nullptr, &k, nullptr) != ERROR_SUCCESS)
        return;
    const auto data = static_cast<DWORD>(value);
    RegSetValueExW(k, DotNet::Wide(name).c_str(), 0, REG_DWORD, reinterpret_cast<const BYTE*>(&data), sizeof(data));
    RegCloseKey(k);
}

} // namespace Beoutils

namespace AdminThread {

mlsrvcontrol* Control = nullptr;

namespace {

// State of one posted action (C#: closure with error and ManualResetEventSlim).
struct Invocation
{
    const std::function<void()>* Action;
    std::exception_ptr Error;
    HANDLE Done;
};

void Run(void* context)
{
    auto invocation = static_cast<Invocation*>(context);
    try
    {
        (*invocation->Action)();
    }
    catch (...)
    {
        invocation->Error = std::current_exception();
    }
    SetEvent(invocation->Done);
}

std::string Message(const std::exception_ptr& error)
{
    try
    {
        std::rethrow_exception(error);
    }
    catch (const std::exception& ex)
    {
        return ex.what();
    }
    catch (...)
    {
        return "unknown exception";
    }
}

} // namespace

void Invoke(mlsrv_TMLserverAdmin*, const std::function<void()>& action)
{
    // Before the box thread starts, or in the box thread itself, execute directly (otherwise deadlock).
    if (Control == nullptr || !MLsrvApi::ControlCall(&mlsrvcontrol_InvokeRequired, Control))
    {
        action();
        return;
    }
    Invocation invocation{&action, nullptr, CreateEventW(nullptr, TRUE, FALSE, nullptr)};
    MLsrvApi::ControlCall(&mlsrvcontrol_Post, Control, &Run, &invocation);
    WaitForSingleObject(invocation.Done, INFINITE);
    CloseHandle(invocation.Done);
    if (invocation.Error)
        throw std::logic_error("Fehler im Thread der Box: " + Message(invocation.Error));
}

} // namespace AdminThread

namespace MLsrvApi {

std::optional<std::string> LastError()
{
    return String([](char* buffer, int32_t size) { return mlsrv_LastError(buffer, size); });
}

void ThrowLastError()
{
    if (const auto error = LastError())
        throw std::runtime_error(*error);
}

void ThrowControlLastError()
{
    if (const auto error = String([](char* buffer, int32_t size) { return mlsrvcontrol_LastError(buffer, size); }))
        throw std::runtime_error(*error);
}

void ReportThreadException(const std::string& message)
{
    DotNet::ConsoleWriteLine("Fehler im Thread der Box: " + message);
}

} // namespace MLsrvApi

} // namespace BeoIpcML
