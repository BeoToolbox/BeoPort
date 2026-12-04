namespace BeoIpcML;

/// <summary>
/// Original: class TBeoTaggedArray (VMT 0x41efa10, without type information, hence unit not confirmed; Assumption: own unit
/// after CustomNode). Holds a copy of a property in the format "GATB": dword 0 = length xor 0x42544147, then
/// entries of 16-byte key (GUID), dword size and data. Fields: +4 data, +8 length, +0xC own buffer,
/// +0x10 lock counter, +0x18/+0x1C release callback. Names not confirmed except Clear/Update/Release (error texts).
/// Rebuild: buffer as byte[], a found entry as the offset of its data in the buffer instead of a pointer.
/// </summary>
public sealed class TBeoTaggedArray
{
    private const int Magic = 0x42544147; // 'GATB'

    private int lockCount; // +0x10

    /// <summary>Data (+4/+8); null without content.</summary>
    public byte[]? Data { get; private set; }

    /// <summary>
    /// Release callback (+0x18/+0x1C): frees an adopted buffer (TIpcSourceProxy: 0x41f379c, FreeMem). In .NET
    /// without a task; only called for completeness.
    /// </summary>
    public Action<byte[]>? OnFree { get; set; }

    /// <summary>0x41efa4c "Clear": locked → EBeoException; otherwise free the buffer (callback) and clear.</summary>
    public void Clear()
    {
        if (lockCount != 0)
            throw new EBeoException("Clear: Contents locked");
        if (Data is { } data)
            OnFree?.Invoke(data);
        Data = null;
    }

    /// <summary>
    /// 0x41efb20 "Update": Clear, then adopt the buffer; dword 0 xor length must yield 'GATB', otherwise EBeoException.
    /// A buffer under 4 bytes counts as invalid (the original reads past the end there).
    /// </summary>
    public void Update(byte[] data)
    {
        Clear();
        if (data.Length < 4 || (BitConverter.ToInt32(data, 0) ^ data.Length) != Magic)
            throw new EBeoException("Update: Invalid contents");
        Data = data;
    }

    /// <summary>
    /// 0x41efb90 (name not confirmed in the original): search the entry with <paramref name="key"/>; found → lock
    /// counter +1, return size and data offset.
    /// </summary>
    public bool Locate(ReadOnlySpan<byte> key, out int offset, out int size)
    {
        offset = 0;
        size = 0;
        if (Data is not { } data)
            return false;
        var p = 4;
        while (p < data.Length)
        {
            if (p + 0x14 > data.Length)
                break;
            var entrySize = BitConverter.ToInt32(data, p + 0x10);
            if (data.AsSpan(p, 0x10).SequenceEqual(key))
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

    /// <summary>
    /// 0x41efc08 (name not confirmed in the original): search the entry; smaller than <paramref name="minSize"/> →
    /// release again. Result: offset of the data or null.
    /// </summary>
    public int? Find(ReadOnlySpan<byte> key, int minSize)
    {
        if (!Locate(key, out var offset, out var size))
            return null;
        int? p = offset;
        if (minSize > size)
        {
            Release(ref p);
            return null;
        }
        return p;
    }

    /// <summary>0x41efc48 "Release": entry set → not locked: EBeoException; otherwise lock counter −1, clear the entry.</summary>
    public void Release(ref int? p)
    {
        if (p is null)
            return;
        if (lockCount == 0)
            throw new EBeoException("Release: Contents not locked");
        lockCount--;
        p = null;
    }
}
