// C++ port of MLsrvConfig.cs.
#include "MLsrvConfig.h"

#include "Beoutils.h"
#include "DotNet.h"

#include <windows.h>

#include <cstdint>
#include <cstring>
#include <iterator>
#include <stdexcept>
#include <vector>

namespace BeoIpcML {

namespace {

// C++ port: replaces JsonSerializer.Deserialize for TMLserverConfig (System.Text.Json defaults: property names
// case-sensitive, unknown properties ignored, no comments, no trailing commas). Syntax errors and a
// "CompatibilityMode" that is not true/false → std::runtime_error (C#: JsonException).
class ConfigReader
{
public:
    explicit ConfigReader(const std::string& text) : text(text) {}

    TMLserverConfig Read()
    {
        TMLserverConfig config;
        SkipSpace();
        if (Literal("null"))
            ; // C#: null → new TMLserverConfig()
        else
        {
            Expect('{');
            SkipSpace();
            if (!Take('}'))
            {
                do
                {
                    SkipSpace();
                    const auto name = String();
                    SkipSpace();
                    Expect(':');
                    SkipSpace();
                    if (name == "CompatibilityMode")
                    {
                        if (Literal("true"))
                            config.CompatibilityMode = true;
                        else if (Literal("false"))
                            config.CompatibilityMode = false;
                        else
                            Fail("CompatibilityMode is not a boolean");
                    }
                    else
                        Value();
                    SkipSpace();
                } while (Take(','));
                Expect('}');
            }
        }
        SkipSpace();
        if (position != text.size())
            Fail("unexpected data after the end");
        return config;
    }

private:
    [[noreturn]] void Fail(const std::string& message) const
    {
        throw std::runtime_error("beoport.config.json: " + message + " (position " + std::to_string(position) + ")");
    }

    void SkipSpace()
    {
        while (position < text.size() && (text[position] == ' ' || text[position] == '\t' || text[position] == '\r' || text[position] == '\n'))
            position++;
    }

    bool Take(char c)
    {
        if (position < text.size() && text[position] == c)
        {
            position++;
            return true;
        }
        return false;
    }

    void Expect(char c)
    {
        if (!Take(c))
            Fail(std::string("'") + c + "' expected");
    }

    bool Literal(const char* literal)
    {
        const std::string word(literal);
        if (text.compare(position, word.size(), word) != 0)
            return false;
        position += word.size();
        return true;
    }

    // String with escapes; only the property names are compared, so escapes are taken over as they are.
    std::string String()
    {
        Expect('"');
        std::string value;
        while (position < text.size() && text[position] != '"')
        {
            if (static_cast<unsigned char>(text[position]) < 0x20)
                Fail("control character in string");
            if (text[position] == '\\')
            {
                value += text[position++];
                if (position >= text.size())
                    break;
            }
            value += text[position++];
        }
        Expect('"');
        return value;
    }

    // Skips any JSON value.
    void Value()
    {
        if (position >= text.size())
            Fail("value expected");
        const auto c = text[position];
        if (c == '"')
            String();
        else if (c == '{')
        {
            position++;
            SkipSpace();
            if (Take('}'))
                return;
            do
            {
                SkipSpace();
                String();
                SkipSpace();
                Expect(':');
                SkipSpace();
                Value();
                SkipSpace();
            } while (Take(','));
            Expect('}');
        }
        else if (c == '[')
        {
            position++;
            SkipSpace();
            if (Take(']'))
                return;
            do
            {
                SkipSpace();
                Value();
                SkipSpace();
            } while (Take(','));
            Expect(']');
        }
        else if (Literal("true") || Literal("false") || Literal("null"))
            ;
        else
        {
            const auto start = position;
            Take('-');
            while (position < text.size() && std::string("0123456789.eE+-").find(text[position]) != std::string::npos)
                position++;
            if (position == start)
                Fail("value expected");
        }
    }

    const std::string& text;
    size_t position = 0;
};

// Registry.CurrentUser.CreateSubKey(key) + SetValue: a failure throws (C#: UnauthorizedAccessException/IOException).
void SetValue(const char* key, const char* name, DWORD type, const BYTE* data, DWORD size)
{
    HKEY handle = nullptr;
    auto status = RegCreateKeyExW(HKEY_CURRENT_USER, DotNet::Wide(key).c_str(), 0, nullptr, 0, KEY_SET_VALUE, nullptr, &handle, nullptr);
    if (status == ERROR_SUCCESS)
    {
        status = RegSetValueExW(handle, DotNet::Wide(name).c_str(), 0, type, data, size);
        RegCloseKey(handle);
    }
    if (status != ERROR_SUCCESS)
        throw std::runtime_error(std::string("Registry ") + key + "\\" + name + ": error " + std::to_string(status));
}

} // namespace

std::string TMLserverConfig::FilePath()
{
    static const auto path =
        DotNet::Combine(DotNet::Combine(DotNet::Combine(DotNet::GetFolderPathApplicationData(), "Bang & Olufsen"), "BeoPort"), "beoport.config.json");
    return path;
}

TMLserverConfig TMLserverConfig::Load()
{
    if (!DotNet::FileExists(FilePath()))
        return TMLserverConfig();
    const auto text = DotNet::ReadAllText(FilePath());
    return ConfigReader(text).Read();
}

void TMLserverConfig::AttachRegistry(mlsrv_TMLserverSettings* settings)
{
    for (const auto keyName : {mlsrv_TMLserverSettings_BeoLinkPC, mlsrv_TMLserverSettings_BeoLinkMedia})
    {
        HKEY key = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, DotNet::Wide(keyName).c_str(), 0, KEY_READ, &key) != ERROR_SUCCESS)
            continue;
        for (DWORD index = 0;; index++)
        {
            wchar_t name[16384];
            DWORD nameLength = static_cast<DWORD>(std::size(name));
            DWORD type = 0;
            DWORD size = 0;
            auto status = RegEnumValueW(key, index, name, &nameLength, nullptr, &type, nullptr, &size);
            if (status == ERROR_NO_MORE_ITEMS)
                break;
            if (status != ERROR_SUCCESS)
                continue;
            std::vector<uint8_t> data(size);
            nameLength = static_cast<DWORD>(std::size(name));
            status = RegEnumValueW(key, index, name, &nameLength, nullptr, &type, data.data(), &size);
            if (status != ERROR_SUCCESS)
                continue;
            data.resize(size);
            const auto utf8Name = DotNet::Utf8(std::wstring(name, nameLength));
            if (type == REG_DWORD && data.size() == sizeof(int32_t))
            {
                int32_t value;
                memcpy(&value, data.data(), sizeof value);
                MLsrvApi::Call(&mlsrv_TMLserverSettings_Load, settings, keyName, utf8Name.c_str(), value);
            }
            else if (type == REG_BINARY)
                MLsrvApi::Call(&mlsrv_TMLserverSettings_Load_2, settings, keyName, utf8Name.c_str(), data.data(), static_cast<int32_t>(data.size()));
        }
        RegCloseKey(key);
    }
    // C++ port: callbacks must not throw (mlsrv.h); a failed write is reported like ThreadException (C#: the exception
    // of the registry continues into MLsrv).
    MLsrvApi::Call(&mlsrv_TMLserverSettings_OnWriteInteger,
        settings, [](void*, const char* key, const char* name, int32_t value) {
            MLsrvApi::Callback([&] {
                const DWORD data = static_cast<DWORD>(value);
                SetValue(key, name, REG_DWORD, reinterpret_cast<const BYTE*>(&data), sizeof data);
            });
        },
        nullptr);
    MLsrvApi::Call(&mlsrv_TMLserverSettings_OnWriteBinary,
        settings, [](void*, const char* key, const char* name, const uint8_t* value, int32_t length) {
            MLsrvApi::Callback([&] {
                SetValue(key, name, REG_BINARY, value, static_cast<DWORD>(length));
            });
        },
        nullptr);
}

} // namespace BeoIpcML
