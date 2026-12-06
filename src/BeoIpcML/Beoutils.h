// C++ port of Beoutils.cs.
#pragma once

#include "mlsrv.h"
#include "mlsrvcontrol.h"

#include <windows.h>
#undef OutputDebugString // Beoutils::OutputDebugString keeps the name of the C# rebuild

#include <functional>
#include <optional>
#include <string>
#include <type_traits>
#include <vector>

namespace BeoIpcML {

/// <summary>
/// Original: unit Beoutils (debug output of the IPC units) and the registry helpers 0x41c7db4/0x41c7ec0 (unit not
/// determined), as far as the group system/sources needs them. Names not confirmed in the original, except DWriteLn.
/// </summary>
namespace Beoutils {

/// <summary>HKCU key "Beolink PC" (spelling of the original in the IPC units).</summary>
inline constexpr const char* BeolinkPC = "Software\\Bang & Olufsen\\Beolink PC";

/// <summary>HKCU key "BeoLinkMedia".</summary>
inline constexpr const char* BeoLinkMedia = "Software\\Bang & Olufsen\\BeoLinkMedia";

/// <summary>0x41d0fe0/0x41d0fd8 DWriteLn: debug line. Rebuild: to the console (and thus into the log).</summary>
void DWriteLn(const std::string& text);

/// <summary>0x419178c OutputDebugStringA. Rebuild: Trace.</summary>
void OutputDebugString(const std::string& text);

/// <summary>
/// 0x41c7db4 (name not confirmed in the original): read an integer from the registry; if missing,
/// <paramref name="defaultValue"/> is written and returned. Assumption: if writing fails (e.g. HKLM without
/// rights), the default applies.
/// </summary>
int RegReadInteger(HKEY root, const std::string& key, const std::string& name, int defaultValue);

/// <summary>0x41c7ec0 (name not confirmed in the original): write an integer. Assumption: errors while writing are swallowed.</summary>
void RegWriteInteger(HKEY root, const std::string& key, const std::string& name, int value);

} // namespace Beoutils

/// <summary>
/// Rebuild-specific: in the original, IPC participants and MLsrv run in the same thread. In the rebuild MLsrv has its own
/// thread (TMLserverControl.Post); <see cref="Invoke"/> executes an action there and waits, so that the order
/// of the calls stays as in the original. Only call from the message loop thread.
/// </summary>
namespace AdminThread {

/// <summary>The control that owns the box thread; set by Program before the participants are created.</summary>
extern mlsrvcontrol* Control;

void Invoke(mlsrv_TMLserverAdmin* admin, const std::function<void()>& action);

template <class F>
    requires(!std::is_void_v<std::invoke_result_t<F>>)
auto Invoke(mlsrv_TMLserverAdmin* admin, F func) -> std::invoke_result_t<F>
{
    decltype(func()) result{};
    Invoke(admin, std::function<void()>([&] { result = func(); }));
    return result;
}

} // namespace AdminThread

/// <summary>
/// C++ port: access to the C interface of MLsrv where C# uses .NET types (no C# original): strings and arrays of the
/// mlsrv.h pattern and the error path mlsrv_LastError that replaces the exceptions of MLsrv.
/// </summary>
namespace MLsrvApi {

/// <summary>String of the pattern int32_t f(char* buffer, int32_t size); -1 (null) → nullopt.</summary>
template <class F>
std::optional<std::string> String(F f)
{
    const auto length = f(nullptr, 0);
    if (length < 0)
        return std::nullopt;
    std::string text(static_cast<size_t>(length), '\0');
    if (length > 0)
        f(text.data(), length);
    while (!text.empty() && text.back() == '\0')
        text.pop_back();
    return text;
}

/// <summary>Array of the pattern int32_t f(T* buffer, int32_t size); -1 (null) → nullopt.</summary>
template <class T, class F>
std::optional<std::vector<T>> Array(F f)
{
    const auto length = f(nullptr, 0);
    if (length < 0)
        return std::nullopt;
    std::vector<T> values(static_cast<size_t>(length));
    if (length > 0)
        f(values.data(), length);
    return values;
}

/// <summary>Message of the exception the last mlsrv_ call of this thread caught (C# catch); nullopt: no exception.</summary>
std::optional<std::string> LastError();

/// <summary>The last mlsrv_ call of this thread failed → std::runtime_error with its message (C#: the exception continues).</summary>
void ThrowLastError();

/// <summary>
/// Call of an mlsrv_ function, then ThrowLastError: the exception of MLsrv takes the same way as in C#.
/// Use: Call(&amp;mlsrv_TMLgenericDevice_Play, device).
/// </summary>
template <class R, class... P>
R Call(R (*function)(P...), std::type_identity_t<P>... arguments)
{
    // C++ port: the parameters are taken as declared, so the arguments convert at the call site as in a direct call.
    if constexpr (std::is_void_v<R>)
    {
        function(arguments...);
        ThrowLastError();
    }
    else
    {
        R result = function(arguments...);
        ThrowLastError();
        return result;
    }
}

/// <summary>The last mlsrvcontrol_ call of this thread failed (mlsrvcontrol_LastError) → std::runtime_error with its message.</summary>
void ThrowControlLastError();

/// <summary>Call of an mlsrvcontrol_ function, then ThrowControlLastError (as Call for mlsrv_ functions).</summary>
template <class R, class... P>
R ControlCall(R (*function)(P...), std::type_identity_t<P>... arguments)
{
    if constexpr (std::is_void_v<R>)
    {
        function(arguments...);
        ThrowControlLastError();
    }
    else
    {
        R result = function(arguments...);
        ThrowControlLastError();
        return result;
    }
}

/// <summary>Output of TMLserverControl.ThreadException in Program: "Fehler im Thread der Box: " + message.</summary>
void ReportThreadException(const std::string& message);

/// <summary>
/// Body of a callback MLsrv calls (box thread): an exception must not leave it (mlsrv.h). C# lets it run into MLsrv and
/// on to TMLserverControl.ThreadException; here it is reported with the same text as Program's ThreadException handler.
/// </summary>
template <class F>
void Callback(F body) noexcept
{
    try
    {
        body();
    }
    catch (const std::exception& ex)
    {
        ReportThreadException(ex.what());
    }
}


} // namespace MLsrvApi

} // namespace BeoIpcML
