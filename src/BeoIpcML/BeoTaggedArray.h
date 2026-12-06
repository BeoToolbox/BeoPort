// C++ port of BeoTaggedArray.cs.
#pragma once

#include "DotNet.h"

#include <cstdint>
#include <functional>
#include <optional>

namespace BeoIpcML {

/// <summary>
/// Original: class TBeoTaggedArray (VMT 0x41efa10, without type information, hence unit not confirmed; Assumption: own unit
/// after CustomNode). Holds a copy of a property in the format "GATB": dword 0 = length xor 0x42544147, then
/// entries of 16-byte key (GUID), dword size and data. Fields: +4 data, +8 length, +0xC own buffer,
/// +0x10 lock counter, +0x18/+0x1C release callback. Names not confirmed except Clear/Update/Release (error texts).
/// Rebuild: buffer as byte[], a found entry as the offset of its data in the buffer instead of a pointer.
/// </summary>
class TBeoTaggedArray final
{
public:
    /// <summary>Data (+4/+8); null without content.</summary>
    const std::optional<Bytes>& Data() const { return data; }

    /// <summary>
    /// Release callback (+0x18/+0x1C): frees an adopted buffer (TIpcSourceProxy: 0x41f379c, FreeMem). In .NET
    /// without a task; only called for completeness.
    /// </summary>
    std::function<void(const Bytes&)> OnFree;

    /// <summary>0x41efa4c "Clear": locked → EBeoException; otherwise free the buffer (callback) and clear.</summary>
    void Clear();

    /// <summary>
    /// 0x41efb20 "Update": Clear, then adopt the buffer; dword 0 xor length must yield 'GATB', otherwise EBeoException.
    /// A buffer under 4 bytes counts as invalid (the original reads past the end there).
    /// </summary>
    void Update(Bytes value);

    /// <summary>
    /// 0x41efb90 (name not confirmed in the original): search the entry with <paramref name="key"/>; found → lock
    /// counter +1, return size and data offset.
    /// </summary>
    bool Locate(const Bytes& key, int& offset, int& size);

    /// <summary>
    /// 0x41efc08 (name not confirmed in the original): search the entry; smaller than <paramref name="minSize"/> →
    /// release again. Result: offset of the data or null.
    /// </summary>
    std::optional<int> Find(const Bytes& key, int minSize);

    /// <summary>0x41efc48 "Release": entry set → not locked: EBeoException; otherwise lock counter −1, clear the entry.</summary>
    void Release(std::optional<int>& p);

private:
    static constexpr int Magic = 0x42544147; // 'GATB'

    int lockCount = 0; // +0x10
    std::optional<Bytes> data;
};

} // namespace BeoIpcML
