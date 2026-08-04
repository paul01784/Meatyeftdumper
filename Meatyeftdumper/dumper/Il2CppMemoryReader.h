#pragma once

#include <cstdint>
#include <cstddef>
#include <cstring>
#include <type_traits>
#include <string>
#include <vector>

namespace Il2CppDump
{
    class IMemoryReader
    {
    public:
        virtual ~IMemoryReader() = default;

        virtual bool ReadBytes(
            std::uintptr_t address,
            void* buffer,
            std::size_t size
        ) const = 0;

        virtual std::uintptr_t GetModuleBase(
            const std::string& moduleName
        ) const = 0;

        virtual std::vector<std::uintptr_t> FindPattern(
            const std::string& moduleName,
            const std::string& pattern,
            std::size_t maxMatches
        ) const = 0;

        virtual bool IsValidPointer(std::uintptr_t ptr) const
        {
            return ptr > 0x10000 && ptr < 0x0000800000000000ULL;
        }

        template <typename T>
        bool Read(std::uintptr_t address, T& out) const
        {
            static_assert(
                std::is_trivially_copyable_v<T>,
                "Read<T> requires trivially copyable type"
                );

            out = {};

            if (!address)
                return false;

            return ReadBytes(address, &out, sizeof(T));
        }

        template <typename T>
        T Read(std::uintptr_t address, const T& fallback = {}) const
        {
            T out{};

            if (!Read(address, out))
                return fallback;

            return out;
        }

        std::uintptr_t ReadPtr(std::uintptr_t address) const
        {
            std::uintptr_t value = 0;

            if (!Read(address, value))
                return 0;

            return value;
        }

        template <typename T>
        bool ReadArray(
            std::uintptr_t address,
            std::size_t count,
            std::vector<T>& out
        ) const
        {
            static_assert(
                std::is_trivially_copyable_v<T>,
                "ReadArray<T> requires trivially copyable type"
                );

            out.clear();

            if (!address || count == 0)
                return false;

            constexpr std::size_t maxCount = 1'000'000;

            if (count > maxCount)
                return false;

            if (count > static_cast<std::size_t>(-1) / sizeof(T))
                return false;

            out.resize(count);

            if (!ReadBytes(address, out.data(), count * sizeof(T)))
            {
                out.clear();
                return false;
            }

            return true;
        }

        std::string ReadCString(
            std::uintptr_t address,
            std::size_t maxLen
        ) const
        {
            if (!IsValidPointer(address) || maxLen == 0)
                return {};

            constexpr std::size_t hardMaxLen = 4096;

            if (maxLen > hardMaxLen)
                maxLen = hardMaxLen;

            std::string output;
            output.reserve(maxLen);

            for (std::size_t offset = 0; offset < maxLen; offset += 64)
            {
                char buffer[65]{};

                const std::size_t toRead = (std::min<std::size_t>)(
                    64,
                    maxLen - offset
                    );

                if (!ReadBytes(address + offset, buffer, toRead))
                    break;

                for (std::size_t i = 0; i < toRead; ++i)
                {
                    if (buffer[i] == '\0')
                        return output;

                    const unsigned char c = static_cast<unsigned char>(buffer[i]);

                    // Reject obvious garbage.
                    if (c < 0x20 && c != '\t')
                        return {};

                    output.push_back(buffer[i]);
                }
            }

            return output;
        }
    };
}