// C++ port: stand-ins for the .NET library calls the C# rebuild uses (no C# original for this file). Strings are UTF-8.
#pragma once

#include <cstdint>
#include <exception>
#include <optional>
#include <string>
#include <type_traits>
#include <typeinfo>
#include <vector>

namespace BeoIpcML {

/// <summary>byte[].</summary>
using Bytes = std::vector<uint8_t>;

namespace DotNet {

/// <summary>Encoding.Latin1.GetString.</summary>
std::string Latin1ToUtf8(const uint8_t* data, size_t length);

/// <summary>Encoding.Latin1.GetBytes (characters above U+00FF become '?').</summary>
Bytes Utf8ToLatin1(const std::string& text);

std::wstring Wide(const std::string& text);
std::string Utf8(const std::wstring& text);

/// <summary>string.ToUpperInvariant.</summary>
std::string ToUpperInvariant(const std::string& text);

/// <summary>string.Equals(a, b, StringComparison.OrdinalIgnoreCase).</summary>
bool EqualsOrdinalIgnoreCase(const std::string& a, const std::string& b);

/// <summary>string.Split(separator).</summary>
std::vector<std::string> Split(const std::string& text, char separator);

/// <summary>string.Replace(oldChar, newChar).</summary>
std::string Replace(std::string text, char oldChar, char newChar);

/// <summary>Environment.TickCount64.</summary>
int64_t TickCount64();

/// <summary>Environment.TickCount.</summary>
int32_t TickCount();

/// <summary>TextWriter, only WriteLine (what Console.Out is used for).</summary>
class TextWriter
{
public:
    virtual ~TextWriter() = default;
    virtual void WriteLine(const std::string& value) = 0;
};

/// <summary>Console.Out (at the start: stdout, flushed at once).</summary>
TextWriter& ConsoleOut();

/// <summary>Console.SetOut; <paramref name="writer"/> must live as long as it is set.</summary>
void ConsoleSetOut(TextWriter& writer);

/// <summary>Console.WriteLine: Console.Out.WriteLine, synchronized like the writer of Console.SetOut (TextWriter.Synchronized).</summary>
void ConsoleWriteLine(const std::string& text);

/// <summary>Trace.WriteLine (default listener: OutputDebugString).</summary>
void TraceWriteLine(const std::string& text);

/// <summary>ex.GetType().Name: class name of the exception without namespace.</summary>
std::string TypeName(const std::exception& exception);

/// <summary>
/// try { body } finally { final }: final runs after body also when body throws; the exception of body then continues
/// (an exception of final replaces it, as in C#). Result = result of body.
/// </summary>
template <class Body, class Final>
auto TryFinally(Body&& body, Final&& final) -> std::invoke_result_t<Body>
{
    using Result = std::invoke_result_t<Body>;
    std::exception_ptr error;
    if constexpr (std::is_void_v<Result>)
    {
        try
        {
            body();
        }
        catch (...)
        {
            error = std::current_exception();
        }
        final();
        if (error)
            std::rethrow_exception(error);
    }
    else
    {
        std::optional<Result> result;
        try
        {
            result.emplace(body());
        }
        catch (...)
        {
            error = std::current_exception();
        }
        final();
        if (error)
            std::rethrow_exception(error);
        return std::move(*result);
    }
}

/// <summary>GetType().Name: class name of a type without namespace.</summary>
std::string TypeName(const std::type_info& type);

/// <summary>DateTime.Now.ToString("HH:mm:ss.fff").</summary>
std::string NowTimeOfDay();

/// <summary>Convert.ToHexString: upper case, no separators.</summary>
std::string ToHexString(const Bytes& bytes);

/// <summary>BitConverter.ToInt32(value, startIndex) (little endian); too short → std::out_of_range (C# ArgumentException).</summary>
int32_t ToInt32(const Bytes& value, size_t startIndex);

/// <summary>BitConverter.TryWriteBytes(span[startIndex..], value) (little endian); too short → nothing written, false.</summary>
bool TryWriteBytes(Bytes& destination, size_t startIndex, int32_t value);

/// <summary>Environment.ProcessPath.</summary>
std::string ProcessPath();

/// <summary>Path.GetFullPath.</summary>
std::string GetFullPath(const std::string& path);

/// <summary>Path.GetDirectoryName (empty string instead of null).</summary>
std::string GetDirectoryName(const std::string& path);

/// <summary>Path.Combine for two parts.</summary>
std::string Combine(const std::string& a, const std::string& b);

/// <summary>File.Exists.</summary>
bool FileExists(const std::string& path);

/// <summary>Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData).</summary>
std::string GetFolderPathApplicationData();

/// <summary>Directory.CreateDirectory (with parent folders); failure → std::runtime_error. (Name: CreateDirectory is a macro of windows.h.)</summary>
void DirectoryCreateDirectory(const std::string& path);

/// <summary>File.ReadAllText (UTF-8, a byte order mark is dropped); failure → std::runtime_error.</summary>
std::string ReadAllText(const std::string& path);

/// <summary>File.ReadLines(path).FirstOrDefault(): first line without line end, empty file → nullopt; failure → std::runtime_error.</summary>
std::optional<std::string> ReadFirstLine(const std::string& path);

/// <summary>string.Trim (white space of ASCII).</summary>
std::string Trim(const std::string& text);

/// <summary>int.TryParse(text, NumberStyles.HexNumber, null, out value).</summary>
bool TryParseHexNumber(const std::string& text, int& value);

} // namespace DotNet
} // namespace BeoIpcML
