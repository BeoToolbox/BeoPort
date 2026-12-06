// C++ port: stand-ins for the .NET library calls the C# rebuild uses (no C# original for this file).
#include "DotNet.h"

#include <windows.h>
#include <shlobj.h>

#include <charconv>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <mutex>
#include <stdexcept>
#include <system_error>
#include <typeinfo>

namespace BeoIpcML::DotNet {

std::string Latin1ToUtf8(const uint8_t* data, size_t length)
{
    std::string text;
    text.reserve(length);
    for (size_t i = 0; i < length; i++)
    {
        const auto c = data[i];
        if (c < 0x80)
        {
            text += static_cast<char>(c);
        }
        else
        {
            text += static_cast<char>(0xC0 | (c >> 6));
            text += static_cast<char>(0x80 | (c & 0x3F));
        }
    }
    return text;
}

Bytes Utf8ToLatin1(const std::string& text)
{
    Bytes bytes;
    for (const auto c : Wide(text))
        bytes.push_back(c <= 0xFF ? static_cast<uint8_t>(c) : static_cast<uint8_t>('?'));
    return bytes;
}

std::wstring Wide(const std::string& text)
{
    if (text.empty())
        return {};
    const auto length = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring wide(static_cast<size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), length);
    return wide;
}

std::string Utf8(const std::wstring& text)
{
    if (text.empty())
        return {};
    const auto length = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    std::string narrow(static_cast<size_t>(length), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), narrow.data(), length, nullptr, nullptr);
    return narrow;
}

std::string ToUpperInvariant(const std::string& text)
{
    auto wide = Wide(text);
    if (wide.empty())
        return text;
    std::wstring upper(wide.size(), L'\0');
    LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_UPPERCASE, wide.data(), static_cast<int>(wide.size()), upper.data(),
        static_cast<int>(upper.size()), nullptr, nullptr, 0);
    return Utf8(upper);
}

bool EqualsOrdinalIgnoreCase(const std::string& a, const std::string& b)
{
    const auto wa = Wide(a);
    const auto wb = Wide(b);
    return CompareStringOrdinal(wa.data(), static_cast<int>(wa.size()), wb.data(), static_cast<int>(wb.size()), TRUE) == CSTR_EQUAL;
}

std::vector<std::string> Split(const std::string& text, char separator)
{
    std::vector<std::string> parts;
    size_t start = 0;
    while (true)
    {
        const auto end = text.find(separator, start);
        if (end == std::string::npos)
        {
            parts.push_back(text.substr(start));
            return parts;
        }
        parts.push_back(text.substr(start, end - start));
        start = end + 1;
    }
}

std::string Replace(std::string text, char oldChar, char newChar)
{
    for (auto& c : text)
    {
        if (c == oldChar)
            c = newChar;
    }
    return text;
}

int64_t TickCount64()
{
    return static_cast<int64_t>(GetTickCount64());
}

int32_t TickCount()
{
    return static_cast<int32_t>(GetTickCount64());
}

namespace {

// Console.Out at the start: stdout.
class StdoutWriter final : public TextWriter
{
public:
    void WriteLine(const std::string& value) override
    {
        std::fputs(value.c_str(), stdout);
        std::fputc('\n', stdout);
        std::fflush(stdout);
    }
};

StdoutWriter stdoutWriter;
TextWriter* consoleOut = &stdoutWriter;
std::mutex consoleLock;

} // namespace

TextWriter& ConsoleOut()
{
    std::lock_guard lock(consoleLock);
    return *consoleOut;
}

void ConsoleSetOut(TextWriter& writer)
{
    std::lock_guard lock(consoleLock);
    consoleOut = &writer;
}

void ConsoleWriteLine(const std::string& text)
{
    std::lock_guard lock(consoleLock);
    consoleOut->WriteLine(text);
}

void TraceWriteLine(const std::string& text)
{
    OutputDebugStringW(Wide(text + "\r\n").c_str());
}

std::string TypeName(const std::exception& exception)
{
    std::string name = typeid(exception).name();
    const auto space = name.rfind(' ');
    if (space != std::string::npos)
        name = name.substr(space + 1);
    const auto colon = name.rfind("::");
    if (colon != std::string::npos)
        name = name.substr(colon + 2);
    return name;
}

std::string TypeName(const std::type_info& type)
{
    std::string name = type.name();
    const auto space = name.rfind(' ');
    if (space != std::string::npos)
        name = name.substr(space + 1);
    const auto colon = name.rfind("::");
    if (colon != std::string::npos)
        name = name.substr(colon + 2);
    return name;
}

std::string NowTimeOfDay()
{
    SYSTEMTIME now;
    GetLocalTime(&now);
    return std::format("{:02}:{:02}:{:02}.{:03}", now.wHour, now.wMinute, now.wSecond, now.wMilliseconds);
}

std::string ToHexString(const Bytes& bytes)
{
    static const char digits[] = "0123456789ABCDEF";
    std::string text;
    text.reserve(bytes.size() * 2);
    for (const auto b : bytes)
    {
        text += digits[b >> 4];
        text += digits[b & 0x0F];
    }
    return text;
}

int32_t ToInt32(const Bytes& value, size_t startIndex)
{
    if (startIndex > value.size() || value.size() - startIndex < sizeof(int32_t))
        throw std::out_of_range("BitConverter.ToInt32: startIndex");
    int32_t result;
    std::memcpy(&result, value.data() + startIndex, sizeof(result));
    return result;
}

bool TryWriteBytes(Bytes& destination, size_t startIndex, int32_t value)
{
    if (startIndex > destination.size() || destination.size() - startIndex < sizeof(int32_t))
        return false;
    std::memcpy(destination.data() + startIndex, &value, sizeof(value));
    return true;
}

std::string ProcessPath()
{
    std::wstring path(MAX_PATH, L'\0');
    while (true)
    {
        const auto length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
        if (length < path.size())
        {
            path.resize(length);
            return Utf8(path);
        }
        path.resize(path.size() * 2);
    }
}

std::string GetFullPath(const std::string& path)
{
    const auto wide = Wide(path);
    const auto length = GetFullPathNameW(wide.c_str(), 0, nullptr, nullptr);
    if (length == 0)
        return path;
    std::wstring full(length, L'\0');
    const auto written = GetFullPathNameW(wide.c_str(), length, full.data(), nullptr);
    full.resize(written);
    return Utf8(full);
}

std::string GetDirectoryName(const std::string& path)
{
    const auto separator = path.find_last_of("\\/");
    if (separator == std::string::npos)
        return "";
    // Root ("C:\") keeps its separator.
    if (separator == 2 && path.size() > 1 && path[1] == ':')
        return path.size() == 3 ? "" : path.substr(0, 3);
    return path.substr(0, separator);
}

std::string Combine(const std::string& a, const std::string& b)
{
    if (b.empty())
        return a;
    if (a.empty() || (b.size() >= 2 && b[1] == ':') || b[0] == '\\' || b[0] == '/')
        return b;
    const auto last = a.back();
    return last == '\\' || last == '/' || last == ':' ? a + b : a + "\\" + b;
}

bool FileExists(const std::string& path)
{
    const auto attributes = GetFileAttributesW(Wide(path).c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

std::string GetFolderPathApplicationData()
{
    PWSTR path = nullptr;
    std::string result;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, KF_FLAG_DONT_VERIFY, nullptr, &path)))
        result = Utf8(path);
    CoTaskMemFree(path);
    return result;
}

void DirectoryCreateDirectory(const std::string& path)
{
    std::error_code error;
    std::filesystem::create_directories(std::filesystem::path(Wide(path)), error);
    if (error)
        throw std::runtime_error(std::format("Directory.CreateDirectory: {} ({})", path, error.message()));
}

namespace {

// Bytes of a file (File.ReadAllBytes).
std::string ReadAllBytes(const std::string& path)
{
    std::ifstream file(std::filesystem::path(Wide(path)), std::ios::binary);
    if (!file)
        throw std::runtime_error("Could not find or open file '" + path + "'.");
    return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}

} // namespace

std::string ReadAllText(const std::string& path)
{
    auto text = ReadAllBytes(path);
    if (text.starts_with("\xEF\xBB\xBF"))
        text.erase(0, 3);
    return text;
}

std::optional<std::string> ReadFirstLine(const std::string& path)
{
    const auto text = ReadAllText(path);
    if (text.empty())
        return std::nullopt;
    const auto end = text.find_first_of("\r\n");
    return end == std::string::npos ? text : text.substr(0, end);
}

std::string Trim(const std::string& text)
{
    const auto space = " \t\n\v\f\r";
    const auto first = text.find_first_not_of(space);
    if (first == std::string::npos)
        return "";
    return text.substr(first, text.find_last_not_of(space) - first + 1);
}

bool TryParseHexNumber(const std::string& text, int& value)
{
    const auto digits = Trim(text);
    uint32_t result = 0;
    const auto [end, error] = std::from_chars(digits.data(), digits.data() + digits.size(), result, 16);
    if (digits.empty() || error != std::errc() || end != digits.data() + digits.size() || digits[0] == '-' || digits[0] == '+')
    {
        value = 0;
        return false;
    }
    value = static_cast<int>(result);
    return true;
}

} // namespace BeoIpcML::DotNet
