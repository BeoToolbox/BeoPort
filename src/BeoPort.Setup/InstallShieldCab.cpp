// C++ port of InstallShieldCab.cs.
#include "InstallShieldCab.h"

#include "SetupError.h"

#include <windows.h>
#include <bcrypt.h>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <map>

namespace BeoPortSetup {

namespace {

[[noreturn]] void Invalid(const std::wstring& message)
{
    throw SetupError{message};
}

// C++ port: raw deflate (RFC 1951) of one stream, appended to out (C#: DeflateStream). The stream ends with its last
// block or, like DeflateStream, when the input ends at a block boundary.
class Inflater
{
public:
    Inflater(const uint8_t* input, size_t length, std::vector<uint8_t>& out) : in(input), size(length), out(out), start(out.size()) {}

    void Run()
    {
        bool last = false;
        while (!last && pos < size)
        {
            last = Bits(1) != 0;
            switch (Bits(2))
            {
            case 0: Stored(); break;
            case 1: Fixed(); break;
            case 2: Dynamic(); break;
            default: Fail();
            }
        }
    }

private:
    struct Huffman
    {
        uint16_t count[16];
        uint16_t symbol[288];
    };

    const uint8_t* in;
    size_t size;
    size_t pos = 0;
    uint32_t bitBuffer = 0;
    int bitCount = 0;
    std::vector<uint8_t>& out;
    size_t start;

    [[noreturn]] static void Fail() { Invalid(L"Invalid deflate data."); }

    uint32_t Bits(int need)
    {
        while (bitCount < need)
        {
            if (pos >= size)
                Fail();
            bitBuffer |= static_cast<uint32_t>(in[pos++]) << bitCount;
            bitCount += 8;
        }
        const auto value = bitBuffer & ((1u << need) - 1);
        bitBuffer >>= need;
        bitCount -= need;
        return value;
    }

    void Stored()
    {
        bitBuffer = 0;
        bitCount = 0;
        if (size - pos < 4)
            Fail();
        const unsigned length = in[pos] | in[pos + 1] << 8;
        const unsigned inverted = in[pos + 2] | in[pos + 3] << 8;
        pos += 4;
        if (length != (~inverted & 0xFFFF) || size - pos < length)
            Fail();
        out.insert(out.end(), in + pos, in + pos + length);
        pos += length;
    }

    static void Build(Huffman& h, const uint8_t* lengths, int n)
    {
        std::memset(h.count, 0, sizeof h.count);
        for (int i = 0; i < n; i++)
            h.count[lengths[i]]++;
        h.count[0] = 0;
        int left = 1;
        for (int len = 1; len < 16; len++)
        {
            left = (left << 1) - h.count[len];
            if (left < 0)
                Fail();   // over-subscribed
        }
        uint16_t offsets[16]{};
        for (int len = 1; len < 15; len++)
            offsets[len + 1] = static_cast<uint16_t>(offsets[len] + h.count[len]);
        for (int i = 0; i < n; i++)
            if (lengths[i] != 0)
                h.symbol[offsets[lengths[i]]++] = static_cast<uint16_t>(i);
    }

    int Decode(const Huffman& h)
    {
        int code = 0, first = 0, index = 0;
        for (int len = 1; len < 16; len++)
        {
            code |= static_cast<int>(Bits(1));
            const int count = h.count[len];
            if (code - count < first)
                return h.symbol[index + (code - first)];
            index += count;
            first = (first + count) << 1;
            code <<= 1;
        }
        Fail();
    }

    void Codes(const Huffman& lengthCode, const Huffman& distanceCode)
    {
        static constexpr uint16_t lengthBase[] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
        static constexpr uint8_t lengthExtra[] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
        static constexpr uint16_t distanceBase[] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
        static constexpr uint8_t distanceExtra[] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
        for (;;)
        {
            int symbol = Decode(lengthCode);
            if (symbol < 256)
                out.push_back(static_cast<uint8_t>(symbol));
            else if (symbol == 256)
                return;
            else
            {
                symbol -= 257;
                if (symbol >= 29)
                    Fail();
                const size_t length = lengthBase[symbol] + Bits(lengthExtra[symbol]);
                const int d = Decode(distanceCode);
                if (d >= 30)
                    Fail();
                const size_t distance = distanceBase[d] + Bits(distanceExtra[d]);
                if (distance > out.size() - start)
                    Fail();
                for (size_t i = 0; i < length; i++)
                    out.push_back(out[out.size() - distance]);
            }
        }
    }

    void Fixed()
    {
        static Huffman lengthCode, distanceCode;
        static bool built = false;
        if (!built)
        {
            uint8_t lengths[288];
            std::fill(lengths, lengths + 144, uint8_t{8});
            std::fill(lengths + 144, lengths + 256, uint8_t{9});
            std::fill(lengths + 256, lengths + 280, uint8_t{7});
            std::fill(lengths + 280, lengths + 288, uint8_t{8});
            Build(lengthCode, lengths, 288);
            std::fill(lengths, lengths + 30, uint8_t{5});
            Build(distanceCode, lengths, 30);
            built = true;
        }
        Codes(lengthCode, distanceCode);
    }

    void Dynamic()
    {
        static constexpr uint8_t order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
        const int literals = static_cast<int>(Bits(5)) + 257;
        const int distances = static_cast<int>(Bits(5)) + 1;
        const int codeLengths = static_cast<int>(Bits(4)) + 4;
        if (literals > 286 || distances > 30)
            Fail();
        uint8_t lengths[320]{};
        for (int i = 0; i < codeLengths; i++)
            lengths[order[i]] = static_cast<uint8_t>(Bits(3));
        Huffman lengthCode, distanceCode;
        Build(lengthCode, lengths, 19);

        for (int i = 0; i < literals + distances;)
        {
            const int symbol = Decode(lengthCode);
            if (symbol < 16)
            {
                lengths[i++] = static_cast<uint8_t>(symbol);
                continue;
            }
            uint8_t value = 0;
            int repeat;
            if (symbol == 16)
            {
                if (i == 0)
                    Fail();
                value = lengths[i - 1];
                repeat = 3 + static_cast<int>(Bits(2));
            }
            else if (symbol == 17)
                repeat = 3 + static_cast<int>(Bits(3));
            else
                repeat = 11 + static_cast<int>(Bits(7));
            if (i + repeat > literals + distances)
                Fail();
            while (repeat-- > 0)
                lengths[i++] = value;
        }
        if (lengths[256] == 0)
            Fail();   // no end-of-block code
        Build(lengthCode, lengths, literals);
        Build(distanceCode, lengths + literals, distances);
        Codes(lengthCode, distanceCode);
    }
};

int64_t I64(const uint8_t* p)
{
    int64_t value;
    std::memcpy(&value, p, sizeof value);
    return value;
}

uint16_t U16(const uint8_t* p)
{
    return static_cast<uint16_t>(p[0] | p[1] << 8);
}

// Blocks of: 16-bit length, raw deflate data.
std::vector<uint8_t> Inflate(const std::vector<uint8_t>& raw)
{
    std::vector<uint8_t> output;
    size_t pos = 0;
    while (pos < raw.size())
    {
        if (raw.size() - pos < 2)
            Invalid(L"Invalid deflate data.");
        const size_t length = U16(raw.data() + pos);
        pos += 2;
        if (raw.size() - pos < length)
            Invalid(L"Invalid deflate data.");
        Inflater(raw.data() + pos, length, output).Run();
        pos += length;
    }
    return output;
}

void Deobfuscate(std::vector<uint8_t>& data)
{
    for (size_t i = 0; i < data.size(); i++)
    {
        const auto x = static_cast<uint8_t>(data[i] ^ 0xD5);
        data[i] = static_cast<uint8_t>(static_cast<uint8_t>((x >> 2) | (x << 6)) - i % 0x47);
    }
}

// Path.GetFileName: the part after the last \, / or :.
std::wstring FileName(const std::wstring& path)
{
    const auto slash = path.find_last_of(L"\\/:");
    return slash == std::wstring::npos ? path : path.substr(slash + 1);
}

// long.TryParse (NumberStyles.Integer): optional white space and sign around the digits.
bool TryParseLong(const std::string& text, int64_t& value)
{
    size_t i = 0, end = text.size();
    while (i < end && std::isspace(static_cast<unsigned char>(text[i])))
        i++;
    while (end > i && std::isspace(static_cast<unsigned char>(text[end - 1])))
        end--;
    bool negative = false;
    if (i < end && (text[i] == '+' || text[i] == '-'))
        negative = text[i++] == '-';
    if (i == end)
        return false;
    int64_t result = 0;
    for (; i < end; i++)
    {
        if (text[i] < '0' || text[i] > '9' || result > (INT64_MAX - (text[i] - '0')) / 10)
            return false;
        result = result * 10 + (text[i] - '0');
    }
    value = negative ? -result : result;
    return true;
}

} // namespace

InstallShieldCab::InstallShieldCab(const std::wstring& setupExe)
{
    const HANDLE file = CreateFileW(setupExe.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        ThrowLastError();
    LARGE_INTEGER length{};
    if (!GetFileSizeEx(file, &length) || length.QuadPart > 0x7FFFFFFF)
    {
        CloseHandle(file);
        Invalid(L"No InstallShield setup (data1.hdr missing).");
    }
    data.resize(static_cast<size_t>(length.QuadPart));
    DWORD read = 0;
    const bool ok = ReadFile(file, data.data(), static_cast<DWORD>(data.size()), &read, nullptr) && read == data.size();
    const auto error = GetLastError();
    CloseHandle(file);
    if (!ok)
        ThrowWin32(error);

    // PEReader: the end of the section with the highest file offset is the start of the overlay.
    const auto badPe = [] { Invalid(L"No InstallShield setup (data1.hdr missing)."); };
    if (data.size() < sizeof(IMAGE_DOS_HEADER))
        badPe();
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(data.data());
    const size_t nt = static_cast<size_t>(dos->e_lfanew);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || nt + sizeof(IMAGE_NT_HEADERS32) > data.size()
        || *reinterpret_cast<const DWORD*>(data.data() + nt) != IMAGE_NT_SIGNATURE)
        badPe();
    const auto* header = reinterpret_cast<const IMAGE_FILE_HEADER*>(data.data() + nt + 4);
    const size_t sections = nt + 4 + sizeof(IMAGE_FILE_HEADER) + header->SizeOfOptionalHeader;
    if (sections + header->NumberOfSections * sizeof(IMAGE_SECTION_HEADER) > data.size() || header->NumberOfSections == 0)
        badPe();
    const IMAGE_SECTION_HEADER* last = nullptr;
    for (int i = 0; i < header->NumberOfSections; i++)
    {
        const auto* s = reinterpret_cast<const IMAGE_SECTION_HEADER*>(data.data() + sections) + i;
        if (last == nullptr || s->PointerToRawData > last->PointerToRawData)
            last = s;
    }
    ReadOverlay(static_cast<size_t>(last->PointerToRawData) + last->SizeOfRawData);

    hdrPart = FindPart(L"data1.hdr");
    if (hdrPart == nullptr)
        Invalid(L"No InstallShield setup (data1.hdr missing).");
    ReadHeader();
}

void InstallShieldCab::ReadOverlay(size_t pos)
{
    while (pos < data.size())
    {
        std::string fields[4];
        for (auto& field : fields)
        {
            const auto end = std::find(data.begin() + static_cast<ptrdiff_t>(pos), data.end(), uint8_t{0});
            if (end == data.end())
                return;
            field.assign(data.begin() + static_cast<ptrdiff_t>(pos), end);
            pos = static_cast<size_t>(end - data.begin()) + 1;
        }
        int64_t size;
        if (!TryParseLong(fields[3], size))
            return;   // end of the file list (signature follows)
        if (size < 0 || static_cast<uint64_t>(size) > data.size() - pos)
            Invalid(L"Invalid setup file list.");
        std::wstring name(fields[1].begin(), fields[1].end());   // ASCII
        name = FileName(name);
        Part part{name, pos, static_cast<size_t>(size)};
        auto existing = std::find_if(parts.begin(), parts.end(), [&](const Part& p) { return _wcsicmp(p.Name.c_str(), name.c_str()) == 0; });
        if (existing != parts.end())
            *existing = part;
        else
            parts.push_back(part);
        pos += static_cast<size_t>(size);
    }
}

const InstallShieldCab::Part* InstallShieldCab::FindPart(const std::wstring& name) const
{
    for (const auto& part : parts)
        if (_wcsicmp(part.Name.c_str(), name.c_str()) == 0)
            return &part;
    return nullptr;
}

uint32_t InstallShieldCab::U32(size_t pos) const
{
    if (pos + 4 > hdrPart->Size)
        Invalid(L"data1.hdr: invalid offset.");
    uint32_t value;
    std::memcpy(&value, PartData(*hdrPart) + pos, sizeof value);
    return value;
}

std::wstring InstallShieldCab::Text(size_t pos) const
{
    const auto* hdr = PartData(*hdrPart);
    if (pos >= hdrPart->Size)
        Invalid(L"data1.hdr: invalid offset.");
    const auto* end = static_cast<const uint8_t*>(std::memchr(hdr + pos, 0, hdrPart->Size - pos));
    if (end == nullptr)
        Invalid(L"data1.hdr: invalid offset.");
    return std::wstring(hdr + pos, end);   // Latin-1 = the first 256 code points
}

void InstallShieldCab::ReadHeader()
{
    if (U32(0) != 0x28635349)
        Invalid(L"data1.hdr: no ISc( signature.");
    const auto version = U32(4);
    const int major = (version >> 24 == 2 || version >> 24 == 4) ? static_cast<int>(version & 0xFFFF) / 100 : static_cast<int>(version >> 12) & 0xF;
    if (major < 6)
        Invalid(L"InstallShield version " + std::to_wstring(major) + L" is not supported.");

    const size_t cd = U32(12);
    const size_t fileTable = cd + U32(cd + 0x0C);
    const size_t dirCount = U32(cd + 0x1C);
    const size_t fileCount = U32(cd + 0x28);
    const size_t descriptors = fileTable + U32(cd + 0x2C);
    std::vector<std::wstring> dirs;
    for (size_t i = 0; i < dirCount; i++)
        dirs.push_back(Text(fileTable + U32(fileTable + i * 4)));

    // File groups: 71 linked lists (name, descriptor, next); the descriptor holds the first and last file index.
    std::map<int, std::wstring> groupOf;
    for (size_t g = 0; g < 71; g++)
    {
        size_t offset = U32(cd + 0x3E + g * 4);
        while (offset != 0)
        {
            const size_t desc = cd + U32(cd + offset + 4);
            const auto name = Text(cd + U32(desc));
            for (auto k = static_cast<int>(U32(desc + 0x16)); k <= static_cast<int>(U32(desc + 0x1A)); k++)
                groupOf[k] = name;
            offset = U32(cd + offset + 8);
        }
    }

    const auto* hdr = PartData(*hdrPart);
    for (size_t i = 0; i < fileCount; i++)
    {
        const size_t p = descriptors + i * 0x57;
        if (p + 0x57 > hdrPart->Size)
            Invalid(L"data1.hdr: invalid offset.");
        const auto* span = hdr + p;
        const auto flags = U16(span);
        if ((flags & 8) != 0)
            continue;   // invalid entry
        Entry e{};
        e.Flags = flags;
        const auto expanded = I64(span + 2);
        e.Compressed = I64(span + 10);
        e.Offset = I64(span + 18);
        std::memcpy(e.Md5, span + 26, 16);
        const auto name = Text(fileTable + U32(p + 58));
        const auto dir = U16(span + 62);
        if (dir >= dirs.size())
            Invalid(L"data1.hdr: invalid offset.");
        e.Volume = U16(span + 85);
        if (!name.empty())
        {
            const auto group = groupOf.find(static_cast<int>(i));
            e.File = CabFile{static_cast<int>(i), group != groupOf.end() ? group->second : L"", dirs[dir], name, expanded};
            entries.push_back(std::move(e));
        }
    }
}

std::vector<InstallShieldCab::CabFile> InstallShieldCab::Files() const
{
    std::vector<CabFile> files;
    for (const auto& e : entries)
        files.push_back(e.File);
    return files;
}

std::vector<uint8_t> InstallShieldCab::Extract(const CabFile& file) const
{
    const auto e = std::find_if(entries.begin(), entries.end(), [&](const Entry& x) { return x.File.Index == file.Index; });
    if (e == entries.end())
        Invalid(L"Sequence contains no matching element");
    auto raw = ReadCompressed(e->Volume, e->Offset, e->Compressed);
    if ((e->Flags & 2) != 0)
        Deobfuscate(raw);
    auto result = (e->Flags & 4) == 0 ? std::move(raw) : Inflate(raw);

    uint8_t md5[16]{};
    const bool hashed = BCRYPT_SUCCESS(BCryptHash(BCRYPT_MD5_ALG_HANDLE, nullptr, 0, result.data(), static_cast<ULONG>(result.size()), md5, sizeof md5));
    if (static_cast<int64_t>(result.size()) != file.Size || !hashed || std::memcmp(md5, e->Md5, 16) != 0)
        Invalid(file.Name + L": checksum does not match.");
    return result;
}

// A file split over two volumes runs to the end of the first and continues at the first file of the next.
std::vector<uint8_t> InstallShieldCab::ReadCompressed(int volume, int64_t offset, int64_t length) const
{
    if (length < 0 || offset < 0)
        Invalid(L"data1.hdr: invalid offset.");
    std::vector<uint8_t> result(static_cast<size_t>(length));
    size_t done = 0;
    while (done < result.size())
    {
        const auto* cab = FindPart(L"data" + std::to_wstring(volume) + L".cab");
        if (cab == nullptr)
            Invalid(L"data" + std::to_wstring(volume) + L".cab missing.");
        if (static_cast<uint64_t>(offset) > cab->Size)
            Invalid(L"data1.hdr: invalid offset.");
        const auto count = std::min(result.size() - done, cab->Size - static_cast<size_t>(offset));
        std::memcpy(result.data() + done, PartData(*cab) + offset, count);
        done += count;
        volume++;
        if (done < result.size())
        {
            const auto* next = FindPart(L"data" + std::to_wstring(volume) + L".cab");
            if (next == nullptr)
                Invalid(L"data" + std::to_wstring(volume) + L".cab missing.");
            if (next->Size < 44)
                Invalid(L"data1.hdr: invalid offset.");
            offset = I64(PartData(*next) + 36);
        }
    }
    return result;
}

} // namespace BeoPortSetup
