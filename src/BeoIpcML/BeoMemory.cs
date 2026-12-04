using System.Runtime.InteropServices;

// Original: Heap classes before the unit BeoIPC (initialization table entry 65, 0x41e815c–0x41e93a0).
// Unit name "BeoMemory": Assumption, only inferred from the order of the PACKAGEINFO list.
// A region consists of a size word (View+0) and the Heap from H = View+4. Heap header from H:
// +0 size, +4 reference to first free block, +8 used, +0xC size of fixed area, +0x10 fixed area.
// Free block: [size][reference to next]; used block: [length] + data. Reference = pointer − H.
namespace BeoIpcML;

/// <summary>Heap management in a memory region (original: TBeoMemoryManager, VMT 0x41e81a8).</summary>
public sealed unsafe class TBeoMemoryManager
{
    private byte* h;      // +0x04
    private bool opened;  // +0x08

    /// <summary>Start of the Heap (field +0x04).</summary>
    public byte* H => h;

    /// <summary>Class method 0x41e82a4: size of the Heap header.</summary>
    public static int HeaderSize() => 0x18;

    /// <summary>Class method 0x41e82ac: block size = length + 4, rounded up to 16.</summary>
    public static int BlockSize(int length) => (length + 0x13) & ~0xF;

    /// <summary>VMT +0x00, 0x41e8924. Name not confirmed in the original.</summary>
    public int GetSize()
    {
        if (!opened)
            throw new EBeoException("Not open");
        return I(0);
    }

    /// <summary>VMT +0x04, 0x41e895c. Name not confirmed in the original.</summary>
    public int GetUsed()
    {
        if (!opened)
            throw new EBeoException("Not open");
        return I(8);
    }

    /// <summary>VMT +0x08, 0x41e8994: fixed area = H + 0x10. Name not confirmed in the original.</summary>
    public byte* GetFixedData()
    {
        if (!opened)
            throw new EBeoException("Not open");
        return h + 0x10;
    }

    /// <summary>
    /// VMT +0x0C, 0x41e82b4: attach or (Init) rebuild: fixed area rounded to 16, one free block
    /// up to 8 bytes before the end. Name not confirmed in the original.
    /// </summary>
    public void Open(byte* heap, int size, bool init, int fixedSize)
    {
        if (opened)
            throw new EBeoException("Already open");
        h = heap;
        opened = true;
        if (!init)
            return;
        var fr = (fixedSize + 0xF) & ~0xF;
        if (HeaderSize() + fr > size)
            throw new EBeoException($"Size is less than {HeaderSize() + fr}");
        new Span<byte>(h, size).Clear();
        I(0) = size;
        I(4) = fr + 0x10;
        I(8) = fr + 0x18;
        I(0xC) = fixedSize;
        I(fr + 0x10) = size - (fr + 0x18);
        I(fr + 0x14) = 0;
    }

    /// <summary>
    /// VMT +0x10, 0x41e83b4 "Relocate" (name from „Relocate can only grow the memory size"): copy the Heap to
    /// <paramref name="newHeap"/> and grow it to <paramref name="newSize"/>. The growth becomes a free
    /// block from old size − 8, which is appended to an adjacent last free block.
    /// </summary>
    public void Relocate(byte* newHeap, int newSize)
    {
        if (!opened)
            throw new EBeoException("MemoryManager is not open");
        var old = I(0);
        if ((uint)newSize < (uint)old)
            throw new EBeoException("Relocate can only grow the memory size");
        Buffer.MemoryCopy(h, newHeap, old, old);
        new Span<byte>(newHeap + old, newSize - old).Clear();
        h = newHeap;
        if ((uint)newSize <= (uint)old)
            return;
        I(0) = newSize;
        if (I(4) == 0)
        {
            I(4) = old - 8;
            I(old - 8 + 4) = 0;
            I(old - 8) = newSize - old;
            return;
        }

        var last = I(4);
        while (I(last + 4) != 0)
            last = I(last + 4);
        I(last + 4) = old - 8;
        if (last + I(last) == old - 8)
        {
            I(last + 4) = 0;
            I(last) += newSize - old;
        }
        else
        {
            I(old - 8 + 4) = 0;
            I(old - 8) = newSize - old;
        }
    }

    /// <summary>VMT +0x14, 0x41e84e8. Name not confirmed in the original.</summary>
    public void Close() => opened = false;

    /// <summary>
    /// VMT +0x18, 0x41e84f4: first matching free block (first fit), the rest stays free. No space → null
    /// (no exception). Result points past the length word. Name not confirmed in the original.
    /// </summary>
    public byte* Alloc(int length)
    {
        if (!opened)
            throw new EBeoException("Not Open");
        var size = BlockSize(length);
        int previous = 0, block = I(4);
        while (block != 0 && I(block) < size)
        {
            previous = block;
            block = I(block + 4);
        }
        if (block == 0)
            return null;

        int next;
        if (I(block) == size)
        {
            next = I(block + 4);
        }
        else
        {
            next = block + size;
            I(next + 4) = I(block + 4);
            I(next) = I(block) - size;
        }
        I(previous == 0 ? 4 : previous + 4) = next;
        I(8) += size;
        I(block + 4) = 0;
        I(block) = length;
        return h + block + 4;
    }

    /// <summary>
    /// VMT +0x1C, 0x41e85cc: fill the block with zeros, insert it into the free list sorted by address and merge it with
    /// adjacent free blocks (block end = start of the neighbor). Name not confirmed in the original.
    /// </summary>
    public void Free(byte* pointer)
    {
        if (pointer == null)
            return;
        var block = (int)(pointer - h) - 4;
        var size = BlockSize(I(block));
        new Span<byte>(h + block, size).Clear();
        I(8) -= size;

        var first = I(4);
        if (first == 0)
        {
            I(4) = block;
            I(block) = size;
            return;
        }
        if (block < first)
        {
            I(block) = size;
            I(block + 4) = first;
            I(4) = block;
            MergeNext(block);
            return;
        }

        for (var current = first; ; current = I(current + 4))
        {
            var next = I(current + 4);
            if (next != 0 && block > next)
                continue;

            if (current + I(current) == block)
            {
                I(current) += size;
                block = current;
            }
            else
            {
                I(block) = size;
                I(block + 4) = next;
                I(current + 4) = block;
            }
            MergeNext(block);
            return;
        }
    }

    /// <summary>VMT +0x20, 0x41e8710: check the free list; empty report = OK. Name not confirmed in the original.</summary>
    public string Check()
    {
        var report = "";
        if (!opened)
            return report;
        if ((uint)I(0) < (uint)I(8))
            report += "Damage: Used > Size\r\n";
        for (var node = I(4); node != 0;)
        {
            var end = (long)(h + I(0));
            var nodeEnd = (long)(h + node) + I(node);
            if (end < nodeEnd)
            {
                report += $"Damage at:{(long)(h + node):x} node is ${nodeEnd - end:x} larger than memory!\r\n";
                return report;
            }
            for (var i = 8; i + 4 <= I(node); i += 4)
            {
                if (I(node + i) != 0)
                    report += $"Damage at:${(long)(h + node + i):x} value:${I(node + i):x}\r\n";
            }
            var next = I(node + 4);
            if (next == 0)
                break;
            if (next < node)
                report += "Damage: Next < Node\r\n";
            node = next;
        }
        return report;
    }

    private void MergeNext(int block)
    {
        var next = I(block + 4);
        if (next == 0 || block + I(block) != next)
            return;
        I(block + 4) = I(next + 4);
        I(block) += I(next);
        I(next) = 0;
        I(next + 4) = 0;
    }

    private ref int I(int offset) => ref *(int*)(h + offset);
}

/// <summary>
/// Named shared memory region (original: TBeoMappedMemory, VMT 0x41e822c). Size = Size + 4,
/// the first word holds Size; H = View + 4.
/// </summary>
public sealed unsafe class TBeoMappedMemory : IDisposable
{
    private bool opened;  // +0x04
    private nint mapping; // +0x08
    private byte* h;      // +0x0C

    public byte* H => h;

    /// <summary>
    /// 0x41e89e4: CreateFileMappingA(-1, nil, PAGE_READWRITE, 0, Size+4, Name); Existed = GetLastError 183.
    /// New: [View] := Size; existing with a different size → „Failed to map memory". Name not confirmed in the original.
    /// </summary>
    public void Open(string? name, int size, out bool existed)
    {
        if (opened)
            throw new EBeoException("Already open");
        existed = false;
        byte* view = null;
        try
        {
            mapping = CreateFileMappingW(-1, 0, 4, 0, (uint)(size + 4), name);
            if (mapping == 0)
                throw new EBeoException("Failed to open memory");
            existed = Marshal.GetLastPInvokeError() == 183;
            view = (byte*)MapViewOfFile(mapping, 2, 0, 0, 0);
            if (view == null)
                throw new EBeoException("Failed to map memory");
            if (!existed)
                *(int*)view = size;
            else if (*(int*)view != size)
                throw new EBeoException("Failed to map memory");
            h = view + 4;
            opened = true;
        }
        catch
        {
            // finally of the original: open := 1, Close.
            if (view != null)
                UnmapViewOfFile((nint)view);
            if (mapping != 0)
                TBeoMutex.CloseHandle(mapping);
            mapping = 0;
            h = null;
            opened = false;
            throw;
        }
    }

    /// <summary>0x41e8bd0: UnmapViewOfFile, CloseHandle. Name not confirmed in the original.</summary>
    public void Close()
    {
        if (!opened)
            return;
        opened = false;
        UnmapViewOfFile((nint)(h - 4));
        h = null;
        TBeoMutex.CloseHandle(mapping);
        mapping = 0;
    }

    /// <summary>0x41e8c34: size word before H. Name not confirmed in the original.</summary>
    public int GetMappedSize()
    {
        if (!opened)
            throw new EBeoException("Not open");
        return *(int*)(h - 4);
    }

    /// <summary>Destroy 0x41e8c08.</summary>
    public void Dispose() => Close();

    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern nint CreateFileMappingW(nint file, nint attributes, uint protect, uint sizeHigh, uint sizeLow, string? name);

    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern nint MapViewOfFile(nint mapping, uint access, uint offsetHigh, uint offsetLow, nuint bytes);

    [DllImport("kernel32.dll")]
    private static extern bool UnmapViewOfFile(nint view);
}

/// <summary>
/// Heap in a named region, protected by the main mutex of the database (original: TBeoProcessMemory,
/// VMT 0x41e828c). Region size = BlockSize(Data) + 0x18 + BlockSize(Fixed): Head (0x10C, 0) → 0x138,
/// Body (0x1C, 0x4000) → 0x4048.
/// </summary>
public sealed unsafe class TBeoProcessMemory : IDisposable
{
    private bool opened;                                   // +0x04
    private readonly TBeoMemoryManager manager = new();    // +0x08
    private TBeoMappedMemory mapped = new();               // +0x0C
    private TBeoMutex? mutex;                              // +0x10 (borrowed)

    /// <summary>Total size of a region (from 0x41e8d00/0x41e8e8c). Name not confirmed in the original.</summary>
    public static int TotalSize(int fixedSize, int dataSize) =>
        TBeoMemoryManager.BlockSize(dataSize) + TBeoMemoryManager.HeaderSize() + TBeoMemoryManager.BlockSize(fixedSize);

    /// <summary>
    /// 0x41e8d00: open or create under the mutex; if the mapping fails, retry after 1 s (without end).
    /// Name not confirmed in the original.
    /// </summary>
    public void Open(string name, TBeoMutex lockMutex, int fixedSize, int dataSize)
    {
        if (opened)
            throw new EBeoException("Already open");
        mutex = lockMutex;
        mutex.Lock(TBeoMutex.Infinite);
        try
        {
            var total = TotalSize(fixedSize, dataSize);
            bool existed;
            while (true)
            {
                try
                {
                    mapped.Open(name, total, out existed);
                    break;
                }
                catch (Exception)
                {
                    Thread.Sleep(1000);
                }
            }
            if (existed)
                manager.Open(mapped.H, 0, false, 0);
            else
                manager.Open(mapped.H, total, true, fixedSize);
            opened = true;
        }
        finally
        {
            if (!opened)
            {
                mapped.Close();
                manager.Close();
            }
            mutex.UnLock();
        }
    }

    /// <summary>0x41e8e6c. Name not confirmed in the original.</summary>
    public void Close()
    {
        if (!opened)
            return;
        manager.Close();
        mapped.Close();
        opened = false;
    }

    /// <summary>
    /// 0x41e8e8c: map a new region with space for <paramref name="dataSize"/>. If another program has already
    /// created it, only attach; otherwise copy the previous Heap into it and grow it (Relocate).
    /// Name not confirmed in the original.
    /// </summary>
    public void Remap(string name, int dataSize)
    {
        mutex!.Lock(TBeoMutex.Infinite);
        try
        {
            var total = TotalSize(*(int*)(manager.H + 0xC), dataSize);
            var next = new TBeoMappedMemory();
            bool existed;
            while (true)
            {
                try
                {
                    next.Open(name, total, out existed);
                    break;
                }
                catch (Exception)
                {
                    Thread.Sleep(1000);
                }
            }
            if (existed)
            {
                manager.Close();
                manager.Open(next.H, 0, false, 0);
            }
            else
            {
                manager.Relocate(next.H, total);
            }
            mapped.Dispose();
            mapped = next;
        }
        finally
        {
            mutex.UnLock();
        }
    }

    /// <summary>0x41e8ff0: Manager.Alloc under the mutex; no space → null. Name not confirmed in the original.</summary>
    public byte* Alloc(int length)
    {
        if (!opened)
            throw new EBeoException("Not open");
        mutex!.Lock(TBeoMutex.Infinite);
        try
        {
            return manager.Alloc(length);
        }
        finally
        {
            mutex.UnLock();
        }
    }

    /// <summary>0x41e9084: Manager.Free under the mutex. Name not confirmed in the original.</summary>
    public void Free(byte* pointer)
    {
        if (!opened)
            throw new EBeoException("Not open");
        mutex!.Lock(TBeoMutex.Infinite);
        try
        {
            manager.Free(pointer);
        }
        finally
        {
            mutex.UnLock();
        }
    }

    /// <summary>0x41e9110: size word of the region. Name not confirmed in the original.</summary>
    public int MappedSize() => Locked(() => mapped.GetMappedSize());

    /// <summary>0x41e91a0. Name not confirmed in the original.</summary>
    public byte* FixedData()
    {
        if (!opened)
            throw new EBeoException("Not open");
        return manager.GetFixedData();
    }

    /// <summary>0x41e9230: length of the fixed area ([H+0xC]). Name not confirmed in the original.</summary>
    public int FixedSize() => Locked(() => *(int*)(manager.H + 0xC));

    /// <summary>0x41e92cc. Name not confirmed in the original.</summary>
    public int PtrToOffset(byte* pointer) => (int)(pointer - manager.H);

    /// <summary>0x41e92d8. Name not confirmed in the original.</summary>
    public byte* OffsetToPtr(int offset) => manager.H + offset;

    /// <summary>VMT +0, 0x41e92e4: Manager.Check under the mutex. Name not confirmed in the original.</summary>
    public string Check() => Locked(manager.Check);

    /// <summary>Start of the Heap (for the accesses of TBeoIpc). Name not confirmed in the original.</summary>
    public byte* H => opened ? manager.H : null;

    /// <summary>Destroy 0x41e8cc4: Close, free both objects.</summary>
    public void Dispose()
    {
        Close();
        mapped.Dispose();
    }

    private T Locked<T>(Func<T> read)
    {
        if (!opened)
            throw new EBeoException("Not open");
        mutex!.Lock(TBeoMutex.Infinite);
        try
        {
            return read();
        }
        finally
        {
            mutex.UnLock();
        }
    }
}
