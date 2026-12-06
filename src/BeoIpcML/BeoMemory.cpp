// C++ port of BeoMemory.cs.
#include "BeoMemory.h"

#include <cstring>
#include <format>
#include <thread>

namespace BeoIpcML {

// ---- TBeoMemoryManager ----

int TBeoMemoryManager::GetSize()
{
    if (!opened)
        throw EBeoException("Not open");
    return I(0);
}

int TBeoMemoryManager::GetUsed()
{
    if (!opened)
        throw EBeoException("Not open");
    return I(8);
}

uint8_t* TBeoMemoryManager::GetFixedData()
{
    if (!opened)
        throw EBeoException("Not open");
    return h + 0x10;
}

void TBeoMemoryManager::Open(uint8_t* heap, int size, bool init, int fixedSize)
{
    if (opened)
        throw EBeoException("Already open");
    h = heap;
    opened = true;
    if (!init)
        return;
    const auto fr = (fixedSize + 0xF) & ~0xF;
    if (HeaderSize() + fr > size)
        throw EBeoException(std::format("Size is less than {}", HeaderSize() + fr));
    std::memset(h, 0, static_cast<size_t>(size));
    I(0) = size;
    I(4) = fr + 0x10;
    I(8) = fr + 0x18;
    I(0xC) = fixedSize;
    I(fr + 0x10) = size - (fr + 0x18);
    I(fr + 0x14) = 0;
}

void TBeoMemoryManager::Relocate(uint8_t* newHeap, int newSize)
{
    if (!opened)
        throw EBeoException("MemoryManager is not open");
    const auto old = I(0);
    if (static_cast<uint32_t>(newSize) < static_cast<uint32_t>(old))
        throw EBeoException("Relocate can only grow the memory size");
    std::memmove(newHeap, h, static_cast<size_t>(old));
    std::memset(newHeap + old, 0, static_cast<size_t>(newSize - old));
    h = newHeap;
    if (static_cast<uint32_t>(newSize) <= static_cast<uint32_t>(old))
        return;
    I(0) = newSize;
    if (I(4) == 0)
    {
        I(4) = old - 8;
        I(old - 8 + 4) = 0;
        I(old - 8) = newSize - old;
        return;
    }

    auto last = I(4);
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

uint8_t* TBeoMemoryManager::Alloc(int length)
{
    if (!opened)
        throw EBeoException("Not Open");
    const auto size = BlockSize(length);
    int previous = 0, block = I(4);
    while (block != 0 && I(block) < size)
    {
        previous = block;
        block = I(block + 4);
    }
    if (block == 0)
        return nullptr;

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

void TBeoMemoryManager::Free(uint8_t* pointer)
{
    if (pointer == nullptr)
        return;
    auto block = static_cast<int>(pointer - h) - 4;
    const auto size = BlockSize(I(block));
    std::memset(h + block, 0, static_cast<size_t>(size));
    I(8) -= size;

    const auto first = I(4);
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

    for (auto current = first;; current = I(current + 4))
    {
        const auto next = I(current + 4);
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

std::string TBeoMemoryManager::Check()
{
    std::string report;
    if (!opened)
        return report;
    if (static_cast<uint32_t>(I(0)) < static_cast<uint32_t>(I(8)))
        report += "Damage: Used > Size\r\n";
    for (auto node = I(4); node != 0;)
    {
        const auto end = reinterpret_cast<int64_t>(h + I(0));
        const auto nodeEnd = reinterpret_cast<int64_t>(h + node) + I(node);
        if (end < nodeEnd)
        {
            report += std::format("Damage at:{:x} node is ${:x} larger than memory!\r\n",
                static_cast<uint64_t>(reinterpret_cast<int64_t>(h + node)), static_cast<uint64_t>(nodeEnd - end));
            return report;
        }
        for (auto i = 8; i + 4 <= I(node); i += 4)
        {
            if (I(node + i) != 0)
                report += std::format("Damage at:${:x} value:${:x}\r\n", static_cast<uint64_t>(reinterpret_cast<int64_t>(h + node + i)),
                    static_cast<uint32_t>(I(node + i)));
        }
        const auto next = I(node + 4);
        if (next == 0)
            break;
        if (next < node)
            report += "Damage: Next < Node\r\n";
        node = next;
    }
    return report;
}

void TBeoMemoryManager::MergeNext(int block)
{
    const auto next = I(block + 4);
    if (next == 0 || block + I(block) != next)
        return;
    I(block + 4) = I(next + 4);
    I(block) += I(next);
    I(next) = 0;
    I(next + 4) = 0;
}

// ---- TBeoMappedMemory ----

TBeoMappedMemory::~TBeoMappedMemory()
{
    Dispose();
}

void TBeoMappedMemory::Open(const std::optional<std::string>& name, int size, bool& existed)
{
    if (opened)
        throw EBeoException("Already open");
    existed = false;
    uint8_t* view = nullptr;
    try
    {
        const auto wide = name ? DotNet::Wide(*name) : std::wstring();
        mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, static_cast<DWORD>(size + 4),
            name ? wide.c_str() : nullptr);
        const auto error = GetLastError();
        if (mapping == nullptr)
            throw EBeoException("Failed to open memory");
        existed = error == ERROR_ALREADY_EXISTS;
        view = static_cast<uint8_t*>(MapViewOfFile(mapping, FILE_MAP_WRITE, 0, 0, 0));
        if (view == nullptr)
            throw EBeoException("Failed to map memory");
        if (!existed)
            *reinterpret_cast<int32_t*>(view) = size;
        else if (*reinterpret_cast<int32_t*>(view) != size)
            throw EBeoException("Failed to map memory");
        h = view + 4;
        opened = true;
    }
    catch (...)
    {
        // finally of the original: open := 1, Close.
        if (view != nullptr)
            UnmapViewOfFile(view);
        if (mapping != nullptr)
            CloseHandle(mapping);
        mapping = nullptr;
        h = nullptr;
        opened = false;
        throw;
    }
}

void TBeoMappedMemory::Close()
{
    if (!opened)
        return;
    opened = false;
    UnmapViewOfFile(h - 4);
    h = nullptr;
    CloseHandle(mapping);
    mapping = nullptr;
}

int TBeoMappedMemory::GetMappedSize()
{
    if (!opened)
        throw EBeoException("Not open");
    return *reinterpret_cast<int32_t*>(h - 4);
}

// ---- TBeoProcessMemory ----

template <class F>
auto TBeoProcessMemory::Locked(F read) -> decltype(read())
{
    if (!opened)
        throw EBeoException("Not open");
    mutex->Lock(TBeoMutex::Infinite);
    struct Finally
    {
        TBeoMutex* mutex;
        ~Finally() { mutex->UnLock(); }
    } finally{mutex};
    return read();
}

TBeoProcessMemory::~TBeoProcessMemory()
{
    Dispose();
}

void TBeoProcessMemory::Open(const std::string& name, TBeoMutex& lockMutex, int fixedSize, int dataSize)
{
    if (opened)
        throw EBeoException("Already open");
    mutex = &lockMutex;
    mutex->Lock(TBeoMutex::Infinite);
    struct Finally
    {
        TBeoProcessMemory* self;
        ~Finally()
        {
            if (!self->opened)
            {
                self->mapped->Close();
                self->manager.Close();
            }
            self->mutex->UnLock();
        }
    } finally{this};

    const auto total = TotalSize(fixedSize, dataSize);
    bool existed;
    while (true)
    {
        try
        {
            mapped->Open(name, total, existed);
            break;
        }
        catch (const std::exception&)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(1000));
        }
    }
    if (existed)
        manager.Open(mapped->H(), 0, false, 0);
    else
        manager.Open(mapped->H(), total, true, fixedSize);
    opened = true;
}

void TBeoProcessMemory::Close()
{
    if (!opened)
        return;
    manager.Close();
    mapped->Close();
    opened = false;
}

void TBeoProcessMemory::Remap(const std::string& name, int dataSize)
{
    mutex->Lock(TBeoMutex::Infinite);
    struct Finally
    {
        TBeoMutex* mutex;
        ~Finally() { mutex->UnLock(); }
    } finally{mutex};

    const auto total = TotalSize(*reinterpret_cast<int32_t*>(manager.H() + 0xC), dataSize);
    auto next = std::make_unique<TBeoMappedMemory>();
    bool existed;
    while (true)
    {
        try
        {
            next->Open(name, total, existed);
            break;
        }
        catch (const std::exception&)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(1000));
        }
    }
    if (existed)
    {
        manager.Close();
        manager.Open(next->H(), 0, false, 0);
    }
    else
    {
        manager.Relocate(next->H(), total);
    }
    mapped->Dispose();
    mapped = std::move(next);
}

uint8_t* TBeoProcessMemory::Alloc(int length)
{
    if (!opened)
        throw EBeoException("Not open");
    mutex->Lock(TBeoMutex::Infinite);
    struct Finally
    {
        TBeoMutex* mutex;
        ~Finally() { mutex->UnLock(); }
    } finally{mutex};
    return manager.Alloc(length);
}

void TBeoProcessMemory::Free(uint8_t* pointer)
{
    if (!opened)
        throw EBeoException("Not open");
    mutex->Lock(TBeoMutex::Infinite);
    struct Finally
    {
        TBeoMutex* mutex;
        ~Finally() { mutex->UnLock(); }
    } finally{mutex};
    manager.Free(pointer);
}

int TBeoProcessMemory::MappedSize()
{
    return Locked([this] { return mapped->GetMappedSize(); });
}

uint8_t* TBeoProcessMemory::FixedData()
{
    if (!opened)
        throw EBeoException("Not open");
    return manager.GetFixedData();
}

int TBeoProcessMemory::FixedSize()
{
    return Locked([this] { return *reinterpret_cast<int32_t*>(manager.H() + 0xC); });
}

std::string TBeoProcessMemory::Check()
{
    return Locked([this] { return manager.Check(); });
}

void TBeoProcessMemory::Dispose()
{
    Close();
    mapped->Dispose();
}

} // namespace BeoIpcML
