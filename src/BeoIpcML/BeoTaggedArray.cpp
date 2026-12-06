// C++ port of BeoTaggedArray.cs.
#include "BeoTaggedArray.h"

#include "BeoMediaCommunication.h"

#include <algorithm>
#include <cstring>

namespace BeoIpcML {

namespace {

int32_t ToInt32(const Bytes& bytes, size_t index)
{
    int32_t value;
    std::memcpy(&value, bytes.data() + index, sizeof(value));
    return value;
}

} // namespace

void TBeoTaggedArray::Clear()
{
    if (lockCount != 0)
        throw EBeoException("Clear: Contents locked");
    if (data && OnFree)
        OnFree(*data);
    data.reset();
}

void TBeoTaggedArray::Update(Bytes value)
{
    Clear();
    if (value.size() < 4 || (ToInt32(value, 0) ^ static_cast<int32_t>(value.size())) != Magic)
        throw EBeoException("Update: Invalid contents");
    data = std::move(value);
}

bool TBeoTaggedArray::Locate(const Bytes& key, int& offset, int& size)
{
    offset = 0;
    size = 0;
    if (!data)
        return false;
    const auto& d = *data;
    const auto length = static_cast<int>(d.size());
    auto p = 4;
    while (p < length)
    {
        if (p + 0x14 > length)
            break;
        const auto entrySize = ToInt32(d, static_cast<size_t>(p + 0x10));
        if (key.size() == 0x10 && std::equal(key.begin(), key.end(), d.begin() + p))
        {
            lockCount++;
            size = entrySize;
            offset = p + 0x14;
            return true;
        }
        p += entrySize + 0x14;
    }
    return false;
}

std::optional<int> TBeoTaggedArray::Find(const Bytes& key, int minSize)
{
    int offset, size;
    if (!Locate(key, offset, size))
        return std::nullopt;
    std::optional<int> p = offset;
    if (minSize > size)
    {
        Release(p);
        return std::nullopt;
    }
    return p;
}

void TBeoTaggedArray::Release(std::optional<int>& p)
{
    if (!p)
        return;
    if (lockCount == 0)
        throw EBeoException("Release: Contents not locked");
    lockCount--;
    p.reset();
}

} // namespace BeoIpcML
