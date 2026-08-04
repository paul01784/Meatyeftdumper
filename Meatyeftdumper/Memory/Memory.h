#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif

#define WIN32_LEAN_AND_MEAN

#include <Windows.h>
#include <winternl.h>

#include "../libs/vmmdll.h"
#include "../dumper/Il2CppMemoryReader.h"

#include <atomic>
#include <cstdint>
#include <cstring>
#include <limits>
#include <mutex>
#include <optional>
#include <string>
#include <type_traits>
#include <vector>

class Memory final : public Il2CppDump::IMemoryReader
{
private:
    struct LibModules
    {
        HMODULE VMM = nullptr;
        HMODULE FTD3XX = nullptr;
        HMODULE LEECHCORE = nullptr;
    };

    struct ProcessInfo
    {
        DWORD pid = 0;
        std::uintptr_t baseAddress = 0;
        std::size_t baseSize = 0;
        std::string processName;
    };

public:
    Memory();
    ~Memory();

    Memory(const Memory&) = delete;
    Memory& operator=(const Memory&) = delete;

    bool Init(const std::string& processName, bool useMemMap = true, bool debug = false);

    DWORD GetPidFromName(const std::string& processName) const;

    std::uintptr_t GetModuleBase(const std::string& moduleName) const override;
    std::size_t GetModuleSize(const std::string& moduleName) const;

    bool Read(std::uintptr_t address, void* buffer, std::size_t size, bool useCache = false) const;

    bool ReadBytes(
        std::uintptr_t address,
        void* buffer,
        std::size_t size
    ) const override
    {
        return Read(address, buffer, size, false);
    }

    template <typename T>
    bool TryRead(std::uintptr_t address, T& out, bool useCache = false) const
    {
        static_assert(std::is_trivially_copyable_v<T>, "TryRead<T> requires trivially copyable type");

        out = {};

        if (!address)
            return false;

        return Read(address, &out, sizeof(T), useCache);
    }

    template <typename T>
    T ReadValue(std::uintptr_t address, bool useCache = false) const
    {
        static_assert(std::is_trivially_copyable_v<T>, "ReadValue<T> requires trivially copyable type");

        T value{};

        Read(address, &value, sizeof(T), useCache);

        return value;
    }

    std::uint64_t FindSignature(
        const char* signature,
        std::uint64_t rangeStart,
        std::uint64_t rangeEnd,
        bool useCache = false
    ) const;

    std::vector<std::uintptr_t> FindPattern(
        const std::string& moduleName,
        const std::string& pattern,
        std::size_t maxMatches
    ) const override;

    bool IsValidPointer(std::uintptr_t ptr) const override
    {
        return IsValidPointerValue(ptr);
    }

    static bool IsValidPointerValue(std::uintptr_t ptr)
    {
        return ptr > 0x10000 && ptr < 0x0000800000000000ULL;
    }

    bool QuickRefresh() const;

    VMM_HANDLE Handle() const { return handle_; }
    DWORD Pid() const { return process_.pid; }

private:
    static DWORD BuildReadFlags(bool useCache);
    bool DumpMemoryMap(bool debug);
    bool SetFpga();
    void SetRefreshConfig();

private:
    LibModules libs_{};
    ProcessInfo process_{};
    VMM_HANDLE handle_ = nullptr;
    mutable std::mutex mutex_;
    std::atomic_bool initialized_{ false };
};

extern Memory memory;