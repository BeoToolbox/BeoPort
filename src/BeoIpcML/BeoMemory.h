// C++ port of BeoMemory.cs.
// Original: Heap classes before the unit BeoIPC (initialization table entry 65, 0x41e815c–0x41e93a0).
// Unit name "BeoMemory": Assumption, only inferred from the order of the PACKAGEINFO list.
// A region consists of a size word (View+0) and the Heap from H = View+4. Heap header from H:
// +0 size, +4 reference to first free block, +8 used, +0xC size of fixed area, +0x10 fixed area.
// Free block: [size][reference to next]; used block: [length] + data. Reference = pointer − H.
#pragma once

#include "BeoMediaCommunication.h"

#include <windows.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

namespace BeoIpcML {

/// <summary>Heap management in a memory region (original: TBeoMemoryManager, VMT 0x41e81a8).</summary>
class TBeoMemoryManager final
{
public:
    /// <summary>Start of the Heap (field +0x04).</summary>
    uint8_t* H() const { return h; }

    /// <summary>Class method 0x41e82a4: size of the Heap header.</summary>
    static int HeaderSize() { return 0x18; }

    /// <summary>Class method 0x41e82ac: block size = length + 4, rounded up to 16.</summary>
    static int BlockSize(int length) { return (length + 0x13) & ~0xF; }

    /// <summary>VMT +0x00, 0x41e8924. Name not confirmed in the original.</summary>
    int GetSize();

    /// <summary>VMT +0x04, 0x41e895c. Name not confirmed in the original.</summary>
    int GetUsed();

    /// <summary>VMT +0x08, 0x41e8994: fixed area = H + 0x10. Name not confirmed in the original.</summary>
    uint8_t* GetFixedData();

    /// <summary>
    /// VMT +0x0C, 0x41e82b4: attach or (Init) rebuild: fixed area rounded to 16, one free block
    /// up to 8 bytes before the end. Name not confirmed in the original.
    /// </summary>
    void Open(uint8_t* heap, int size, bool init, int fixedSize);

    /// <summary>
    /// VMT +0x10, 0x41e83b4 "Relocate" (name from „Relocate can only grow the memory size"): copy the Heap to
    /// <paramref name="newHeap"/> and grow it to <paramref name="newSize"/>. The growth becomes a free
    /// block from old size − 8, which is appended to an adjacent last free block.
    /// </summary>
    void Relocate(uint8_t* newHeap, int newSize);

    /// <summary>VMT +0x14, 0x41e84e8. Name not confirmed in the original.</summary>
    void Close() { opened = false; }

    /// <summary>
    /// VMT +0x18, 0x41e84f4: first matching free block (first fit), the rest stays free. No space → null
    /// (no exception). Result points past the length word. Name not confirmed in the original.
    /// </summary>
    uint8_t* Alloc(int length);

    /// <summary>
    /// VMT +0x1C, 0x41e85cc: fill the block with zeros, insert it into the free list sorted by address and merge it with
    /// adjacent free blocks (block end = start of the neighbor). Name not confirmed in the original.
    /// </summary>
    void Free(uint8_t* pointer);

    /// <summary>VMT +0x20, 0x41e8710: check the free list; empty report = OK. Name not confirmed in the original.</summary>
    std::string Check();

private:
    void MergeNext(int block);

    int32_t& I(int offset) { return *reinterpret_cast<int32_t*>(h + offset); }

    uint8_t* h = nullptr;  // +0x04
    bool opened = false;   // +0x08
};

/// <summary>
/// Named shared memory region (original: TBeoMappedMemory, VMT 0x41e822c). Size = Size + 4,
/// the first word holds Size; H = View + 4.
/// </summary>
class TBeoMappedMemory final
{
public:
    TBeoMappedMemory() = default;
    ~TBeoMappedMemory();
    TBeoMappedMemory(const TBeoMappedMemory&) = delete;
    TBeoMappedMemory& operator=(const TBeoMappedMemory&) = delete;

    uint8_t* H() const { return h; }

    /// <summary>
    /// 0x41e89e4: CreateFileMappingA(-1, nil, PAGE_READWRITE, 0, Size+4, Name); Existed = GetLastError 183.
    /// New: [View] := Size; existing with a different size → „Failed to map memory". Name not confirmed in the original.
    /// </summary>
    void Open(const std::optional<std::string>& name, int size, bool& existed);

    /// <summary>0x41e8bd0: UnmapViewOfFile, CloseHandle. Name not confirmed in the original.</summary>
    void Close();

    /// <summary>0x41e8c34: size word before H. Name not confirmed in the original.</summary>
    int GetMappedSize();

    /// <summary>Destroy 0x41e8c08.</summary>
    void Dispose() { Close(); }

private:
    bool opened = false;        // +0x04
    HANDLE mapping = nullptr;   // +0x08
    uint8_t* h = nullptr;       // +0x0C
};

/// <summary>
/// Heap in a named region, protected by the main mutex of the database (original: TBeoProcessMemory,
/// VMT 0x41e828c). Region size = BlockSize(Data) + 0x18 + BlockSize(Fixed): Head (0x10C, 0) → 0x138,
/// Body (0x1C, 0x4000) → 0x4048.
/// </summary>
class TBeoProcessMemory final
{
public:
    TBeoProcessMemory() = default;
    ~TBeoProcessMemory();
    TBeoProcessMemory(const TBeoProcessMemory&) = delete;
    TBeoProcessMemory& operator=(const TBeoProcessMemory&) = delete;

    /// <summary>Total size of a region (from 0x41e8d00/0x41e8e8c). Name not confirmed in the original.</summary>
    static int TotalSize(int fixedSize, int dataSize)
    {
        return TBeoMemoryManager::BlockSize(dataSize) + TBeoMemoryManager::HeaderSize() + TBeoMemoryManager::BlockSize(fixedSize);
    }

    /// <summary>
    /// 0x41e8d00: open or create under the mutex; if the mapping fails, retry after 1 s (without end).
    /// Name not confirmed in the original.
    /// </summary>
    void Open(const std::string& name, TBeoMutex& lockMutex, int fixedSize, int dataSize);

    /// <summary>0x41e8e6c. Name not confirmed in the original.</summary>
    void Close();

    /// <summary>
    /// 0x41e8e8c: map a new region with space for <paramref name="dataSize"/>. If another program has already
    /// created it, only attach; otherwise copy the previous Heap into it and grow it (Relocate).
    /// Name not confirmed in the original.
    /// </summary>
    void Remap(const std::string& name, int dataSize);

    /// <summary>0x41e8ff0: Manager.Alloc under the mutex; no space → null. Name not confirmed in the original.</summary>
    uint8_t* Alloc(int length);

    /// <summary>0x41e9084: Manager.Free under the mutex. Name not confirmed in the original.</summary>
    void Free(uint8_t* pointer);

    /// <summary>0x41e9110: size word of the region. Name not confirmed in the original.</summary>
    int MappedSize();

    /// <summary>0x41e91a0. Name not confirmed in the original.</summary>
    uint8_t* FixedData();

    /// <summary>0x41e9230: length of the fixed area ([H+0xC]). Name not confirmed in the original.</summary>
    int FixedSize();

    /// <summary>0x41e92cc. Name not confirmed in the original.</summary>
    int PtrToOffset(uint8_t* pointer) const { return static_cast<int>(pointer - manager.H()); }

    /// <summary>0x41e92d8. Name not confirmed in the original.</summary>
    uint8_t* OffsetToPtr(int offset) const { return manager.H() + offset; }

    /// <summary>VMT +0, 0x41e92e4: Manager.Check under the mutex. Name not confirmed in the original.</summary>
    std::string Check();

    /// <summary>Start of the Heap (for the accesses of TBeoIpc). Name not confirmed in the original.</summary>
    uint8_t* H() const { return opened ? manager.H() : nullptr; }

    /// <summary>Destroy 0x41e8cc4: Close, free both objects.</summary>
    void Dispose();

private:
    template <class F>
    auto Locked(F read) -> decltype(read());

    bool opened = false;                                                    // +0x04
    TBeoMemoryManager manager;                                              // +0x08
    std::unique_ptr<TBeoMappedMemory> mapped = std::make_unique<TBeoMappedMemory>(); // +0x0C
    TBeoMutex* mutex = nullptr;                                             // +0x10 (borrowed)
};

} // namespace BeoIpcML
