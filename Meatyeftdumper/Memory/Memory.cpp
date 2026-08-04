#include "memory.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <thread>

Memory memory;

namespace
{
    std::uint64_t g_memoryMapSize = 0x80000;

    void VfsAddFileCallback(
        _Inout_ HANDLE,
        _In_ LPCSTR name,
        _In_ ULONG64 size,
        _In_opt_ PVMMDLL_VFS_FILELIST_EXINFO)
    {
        if (std::strcmp(name, "dtb.txt") == 0)
            g_memoryMapSize = size;
    }

    const char* HexDigits =
        "\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000"
        "\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000"
        "\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000"
        "\000\001\002\003\004\005\006\007\010\011\000\000\000\000\000\000"
        "\000\012\013\014\015\016\017\000\000\000\000\000\000\000\000\000"
        "\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000"
        "\000\012\013\014\015\016\017\000\000\000\000\000\000\000\000\000"
        "\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000";

    std::uint8_t GetByte(const char* hex)
    {
        return static_cast<std::uint8_t>((HexDigits[hex[0]] << 4) | HexDigits[hex[1]]);
    }
}

DWORD Memory::BuildReadFlags(bool useCache)
{
    DWORD flags = VMMDLL_FLAG_ZEROPAD_ON_FAIL;

    if (!useCache)
    {
        flags |= VMMDLL_FLAG_NOCACHE;
        flags |= VMMDLL_FLAG_NOCACHEPUT;
    }

    return flags;
}

Memory::Memory()
{
    libs_.VMM = LoadLibraryA("vmm.dll");
    libs_.FTD3XX = LoadLibraryA("FTD3XX.dll");
    libs_.LEECHCORE = LoadLibraryA("leechcore.dll");

    if (!libs_.VMM || !libs_.FTD3XX || !libs_.LEECHCORE)
        throw std::runtime_error("Failed to load vmm.dll, FTD3XX.dll, or leechcore.dll");
}

Memory::~Memory()
{
    std::lock_guard<std::mutex> lock(mutex_);

    if (handle_)
    {
        VMMDLL_Close(handle_);
        handle_ = nullptr;
    }
}

bool Memory::Init(const std::string& processName, bool useMemMap, bool debug)
{
    std::lock_guard<std::mutex> lock(mutex_);

    if (initialized_)
        return true;

    LPCSTR args[] = {
        const_cast<LPCSTR>(""),
        const_cast<LPCSTR>("-device"),
        const_cast<LPCSTR>("fpga://algo=0"),
        const_cast<LPCSTR>(""),
        const_cast<LPCSTR>(""),
        const_cast<LPCSTR>("")
    };

    DWORD argc = 3;

    if (debug)
    {
        args[argc++] = const_cast<LPCSTR>("-v");
        args[argc++] = const_cast<LPCSTR>("-printf");
    }

    std::string mapPath;

    if (useMemMap)
    {
        mapPath = (std::filesystem::current_path() / "mmap.txt").string();

        if (!std::filesystem::exists(mapPath))
            DumpMemoryMap(debug);

        if (std::filesystem::exists(mapPath))
        {
            args[argc++] = const_cast<LPCSTR>("-memmap");
            args[argc++] = const_cast<LPCSTR>(mapPath.c_str());
        }
    }

    handle_ = VMMDLL_Initialize(argc, args);
    if (!handle_)
        return false;

    SetRefreshConfig();
    SetFpga();

    process_.pid = GetPidFromName(processName);
    if (!process_.pid)
        return false;

    process_.processName = processName;
    initialized_ = true;
    return true;
}

bool Memory::DumpMemoryMap(bool debug)
{
    LPCSTR args[] = {
        const_cast<LPCSTR>(""),
        const_cast<LPCSTR>("-device"),
        const_cast<LPCSTR>("fpga://algo=0"),
        const_cast<LPCSTR>(""),
        const_cast<LPCSTR>("")
    };

    int argc = 3;
    if (debug)
    {
        args[argc++] = const_cast<LPCSTR>("-v");
        args[argc++] = const_cast<LPCSTR>("-printf");
    }

    VMM_HANDLE tempHandle = VMMDLL_Initialize(argc, args);
    if (!tempHandle)
        return false;

    PVMMDLL_MAP_PHYSMEM physMap = nullptr;
    if (!VMMDLL_Map_GetPhysMem(tempHandle, &physMap) || !physMap || physMap->cMap == 0)
    {
        if (physMap)
            VMMDLL_MemFree(physMap);
        VMMDLL_Close(tempHandle);
        return false;
    }

    std::ostringstream out;
    for (DWORD i = 0; i < physMap->cMap; ++i)
        out << std::hex << physMap->pMap[i].pa << " " << (physMap->pMap[i].pa + physMap->pMap[i].cb - 1) << '\n';

    std::ofstream file(std::filesystem::current_path() / "mmap.txt");
    file << out.str();

    VMMDLL_MemFree(physMap);
    VMMDLL_Close(tempHandle);
    return true;
}

bool Memory::SetFpga()
{
    if (!handle_)
        return false;

    ULONG64 fpgaId = 0;
    ULONG64 versionMajor = 0;
    ULONG64 versionMinor = 0;

    VMMDLL_ConfigGet(handle_, LC_OPT_FPGA_FPGA_ID, &fpgaId);
    VMMDLL_ConfigGet(handle_, LC_OPT_FPGA_VERSION_MAJOR, &versionMajor);
    VMMDLL_ConfigGet(handle_, LC_OPT_FPGA_VERSION_MINOR, &versionMinor);

    if ((versionMajor >= 4) && ((versionMajor >= 5) || (versionMinor >= 7)))
    {
        unsigned char abortBytes[4] = { 0x10, 0x00, 0x10, 0x00 };
        LC_CONFIG config = { .dwVersion = LC_CONFIG_VERSION, .szDevice = "existing" };
        HANDLE device = LcCreate(&config);
        if (!device)
            return false;

        LcCommand(device, LC_CMD_FPGA_CFGREGPCIE_MARKWR | 0x002, 4, reinterpret_cast<PBYTE>(&abortBytes), nullptr, nullptr);
        LcClose(device);
    }

    return true;
}

void Memory::SetRefreshConfig()
{
    if (!handle_)
        return;

    VMMDLL_ConfigSet(handle_, VMMDLL_OPT_CONFIG_PROCCACHE_TICKS_PARTIAL, 200);
    VMMDLL_ConfigSet(handle_, VMMDLL_OPT_CONFIG_PROCCACHE_TICKS_TOTAL, 2000);
    VMMDLL_ConfigSet(handle_, VMMDLL_OPT_CONFIG_READCACHE_TICKS, 2);
    VMMDLL_ConfigSet(handle_, VMMDLL_OPT_CONFIG_TLBCACHE_TICKS, 50);
}

DWORD Memory::GetPidFromName(const std::string& processName) const
{
    if (!handle_ || processName.empty())
        return 0;

    DWORD pid = 0;
    if (!VMMDLL_PidGetFromName(handle_, const_cast<LPSTR>(processName.c_str()), &pid))
        return 0;

    return pid;
}

std::uintptr_t Memory::GetModuleBase(const std::string& moduleName) const
{
    if (!handle_ || !process_.pid || moduleName.empty())
        return 0;

    std::wstring wideName(moduleName.begin(), moduleName.end());

    PVMMDLL_MAP_MODULEENTRY moduleInfo = nullptr;

    if (!VMMDLL_Map_GetModuleFromNameW(
        handle_,
        process_.pid,
        const_cast<LPWSTR>(wideName.c_str()),
        &moduleInfo,
        VMMDLL_MODULE_FLAG_NORMAL
    ))
    {
        return 0;
    }

    return static_cast<std::uintptr_t>(moduleInfo->vaBase);
}

std::size_t Memory::GetModuleSize(const std::string& moduleName) const
{
    if (!handle_ || !process_.pid || moduleName.empty())
        return 0;

    std::wstring wideName(moduleName.begin(), moduleName.end());

    PVMMDLL_MAP_MODULEENTRY moduleInfo = nullptr;

    if (!VMMDLL_Map_GetModuleFromNameW(
        handle_,
        process_.pid,
        const_cast<LPWSTR>(wideName.c_str()),
        &moduleInfo,
        VMMDLL_MODULE_FLAG_NORMAL
    ))
    {
        return 0;
    }

    return static_cast<std::size_t>(moduleInfo->cbImageSize);
}

bool Memory::Read(std::uintptr_t address, void* buffer, std::size_t size, bool useCache) const
{
    if (!handle_ || !process_.pid || !address || !buffer || size == 0)
        return false;

    DWORD bytesRead = 0;
    const bool ok = VMMDLL_MemReadEx(
        handle_,
        process_.pid,
        address,
        static_cast<PBYTE>(buffer),
        size,
        &bytesRead,
        BuildReadFlags(useCache));

    return ok && bytesRead == size;
}

std::vector<std::uintptr_t> Memory::FindPattern(
    const std::string& moduleName,
    const std::string& pattern,
    std::size_t maxMatches
) const
{
    std::vector<std::uintptr_t> results;

    if (moduleName.empty() || pattern.empty() || maxMatches == 0)
        return results;

    const std::uintptr_t moduleBase = GetModuleBase(moduleName);
    const std::size_t moduleSize = GetModuleSize(moduleName);

    if (!moduleBase || !moduleSize)
        return results;

    const std::uint64_t found = FindSignature(
        pattern.c_str(),
        moduleBase,
        moduleBase + moduleSize,
        false
    );

    if (found)
        results.push_back(static_cast<std::uintptr_t>(found));

    return results;
}

std::uint64_t Memory::FindSignature(
    const char* signature,
    std::uint64_t rangeStart,
    std::uint64_t rangeEnd,
    bool useCache) const
{
    if (!signature || !*signature || rangeStart >= rangeEnd || !process_.pid)
        return 0;

    std::vector<std::uint8_t> pattern;
    std::vector<bool> mask;

    for (const char* cur = signature; *cur;)
    {
        if (*cur == '?')
        {
            pattern.push_back(0);
            mask.push_back(false);
            cur += (cur[1] == '?') ? 2 : 1;
        }
        else
        {
            pattern.push_back(GetByte(cur));
            mask.push_back(true);
            cur += 2;
        }

        if (*cur == ' ')
            ++cur;
    }

    if (pattern.empty())
        return 0;

    constexpr std::size_t chunkSize = 0x10000;
    std::vector<std::uint8_t> buffer(chunkSize + pattern.size());

    for (std::uint64_t addr = rangeStart; addr < rangeEnd; addr += chunkSize)
    {
        const std::size_t bytesToRead = (std::min)(
            chunkSize + pattern.size(),
            static_cast<std::size_t>(rangeEnd - addr)
            );

        DWORD bytesRead = 0;
        if (!VMMDLL_MemReadEx(
            handle_,
            process_.pid,
            addr,
            buffer.data(),
            bytesToRead,
            &bytesRead,
            BuildReadFlags(useCache)))
        {
            continue;
        }

        if (bytesRead < pattern.size())
            continue;

        for (std::size_t i = 0; i <= bytesRead - pattern.size(); ++i)
        {
            bool matched = true;

            for (std::size_t j = 0; j < pattern.size(); ++j)
            {
                if (mask[j] && buffer[i + j] != pattern[j])
                {
                    matched = false;
                    break;
                }
            }

            if (matched)
                return addr + i;
        }
    }

    return 0;
}

bool Memory::QuickRefresh() const
{
    return handle_ && VMMDLL_ConfigSet(handle_, VMMDLL_OPT_REFRESH_ALL, 1);
}
