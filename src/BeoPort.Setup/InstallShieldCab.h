// C++ port of InstallShieldCab.cs.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace BeoPortSetup {

/// <summary>
/// Reads the B&amp;O setup beoport.exe (InstallShield 2010, version 16): the PE overlay holds the setup files one after
/// another (name, path, version, size as text, each 0-terminated, then the bytes); among them data1.hdr with the file
/// table and data1.cab/data2.cab with the zlib-compressed files. Errors → SetupError.
/// C++ port: the parts stay in the read file (offsets instead of copies); raw deflate by a small inflater
/// (C#: DeflateStream), MD5 by BCrypt (C#: MD5.HashData).
/// </summary>
class InstallShieldCab final
{
public:
    struct CabFile
    {
        int Index;
        std::wstring Group;
        std::wstring Directory;
        std::wstring Name;
        int64_t Size;
    };

    explicit InstallShieldCab(const std::wstring& setupExe);

    std::vector<CabFile> Files() const;

    /// <summary>Unpack one file; checks size and MD5.</summary>
    std::vector<uint8_t> Extract(const CabFile& file) const;

private:
    struct Part
    {
        std::wstring Name;
        size_t Offset;
        size_t Size;
    };

    struct Entry
    {
        CabFile File;
        uint16_t Flags;
        int64_t Compressed;
        int64_t Offset;
        uint8_t Md5[16];
        int Volume;
    };

    std::vector<uint8_t> data;
    std::vector<Part> parts;
    const Part* hdrPart = nullptr;
    std::vector<Entry> entries;

    void ReadOverlay(size_t pos);
    const Part* FindPart(const std::wstring& name) const;
    const uint8_t* PartData(const Part& part) const { return data.data() + part.Offset; }
    uint32_t U32(size_t pos) const;
    std::wstring Text(size_t pos) const;
    void ReadHeader();
    std::vector<uint8_t> ReadCompressed(int volume, int64_t offset, int64_t length) const;
};

} // namespace BeoPortSetup
