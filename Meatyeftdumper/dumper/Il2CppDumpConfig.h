#pragma once
#include <cstdint>
#include <cstddef>

namespace Il2CppDumpConfig
{
    namespace Modules
    {
        inline constexpr const char* GameProcess = "EscapeFromTarkov.exe";
        inline constexpr const char* GameAssemblyName = "GameAssembly.dll";
        inline constexpr const char* TargetAssemblyLabel = "Assembly-CSharp.dll";
        inline constexpr const char* OutputJsonFile = "il2cpp_dump.json";
    }

    namespace Limits
    {
        inline constexpr std::size_t MaxClasses = 80'000;
        inline constexpr std::size_t ClassPointerChunkSize = 4096;
        inline constexpr std::size_t MaxNameLen = 256;
        inline constexpr std::size_t MaxFieldsPerClass = 512;
        inline constexpr std::size_t MaxMethodsPerClass = 4096;
        inline constexpr std::size_t MaxPatternMatches = 64;
    }

    namespace Options
    {
        inline constexpr bool DumpFields = true;
        inline constexpr bool DumpMethods = false;
        inline constexpr bool DumpFieldTypes = true;
        inline constexpr bool PrintToConsoleByDefault = false;

        // Leave empty to dump everything found in the TypeInfoTable.
        inline constexpr const char* NamespaceFilter = "";
        inline constexpr const char* ClassNameContainsFilter = "";
    }

    namespace Globals
    {
        inline constexpr std::uintptr_t FallbackTypeInfoTableRva = 0x5AA9118;
        inline constexpr bool TypeInfoTableRvaIsPointer = true;
    }

    namespace Resolver
    {
        inline constexpr int EarlyProbeCount = 16;
        inline constexpr int EarlyProbeRequired = 8;
        inline constexpr int MidProbeOffset = 5000;
        inline constexpr int MidProbeCount = 8;
        inline constexpr int MidProbeRequired = 3;
    }

    namespace Patterns
    {
        struct Pattern
        {
            const char* name;
            const char* bytes;
            int ripRelativeOffset;
            int instructionLength;
            const char* description;
        };

        //from TypeInfoTableResolver
        inline constexpr Pattern TypeInfoTableSigs[] =
        {
            {
                "TypeInfoTable_Read_TableLookup",
                "48 8B 05 ? ? ? ? ? ? ? ? ? ? ? 90 48 85 DB 75 ? 48 8D 2D ? ? ? ? 48 89 6C 24 ? 48 8B CD E8 ? ? ? ? 90 ? ? ? 48 85 DB 75 ? 8B CF",
                3,
                7,
                "read: mov rax,[rip+rel32] (table lookup)"
            },
            {
                "TypeInfoTable_InitStore",
                "48 89 05 ? ? ? ? 48 8B 05 ? ? ? ? 8B 48",
                3,
                7,
                "write: mov [rip+rel32],rax (init store)"
            },
            {
                "TypeInfoTable_MinimalStore",
                "48 89 05 ? ? ? ? 48 8B 05",
                3,
                7,
                "write: mov [rip+rel32],rax; mov rax,[rip+rel32] (minimal)"
            }
        };
    }

    namespace TypeInfoDefinitionTable
    {
        inline constexpr const char* Patterns[] =
        {
            "48 C1 E9 04 BA 08 00 00 00 ? ? ? 48 89 05 ? ? ? ? 48 8B 05 ? ? ? ?",
            "48 C1 E9 04 BA 08 00 00 00",
            "48 89 05 ? ? ? ? 48 8B 05 ? ? ? ? 48 85 C0",
            "48 C1 E9 04 BA ? 00 00 00 ? ? ? 48 89"
        };

        inline constexpr int CountOffsets[] =
        {
            -0x10,
            -0x8,
            -0x18,
            -0x20
        };

        inline constexpr int MaxTypeCount = 100000;
    }

    namespace Offsets
    {
        namespace Il2CppClass
        {
            inline constexpr std::uintptr_t Name            = 0x10;   // char* name
            inline constexpr std::uintptr_t Namespace       = 0x18;   // char* namespaze
            inline constexpr std::uintptr_t Type            = 0x20;   // Il2CppType*
            inline constexpr std::uintptr_t Fields          = 0x80;   // FieldInfo* direct array
            inline constexpr std::uintptr_t Methods         = 0x98;   // MethodInfo** pointer array
            inline constexpr std::uintptr_t MethodCount     = 0x120;  // uint16_t
            inline constexpr std::uintptr_t FieldCount      = 0x124;  // uint16_t
        }

        namespace FieldInfo
        {
            inline constexpr std::uintptr_t Name            = 0x00; // char* name
            inline constexpr std::uintptr_t Type            = 0x08; // Il2CppType*
            inline constexpr std::uintptr_t Token           = 0x10; // uint64_t / token area
            inline constexpr std::uintptr_t Offset          = 0x18; // uint16_t offset in your C# layout
            inline constexpr std::uintptr_t Size            = 0x20; // stride
        }

        namespace MethodInfo
        {
            inline constexpr std::uintptr_t MethodPointer   = 0x00; // void* methodPointer
            inline constexpr std::uintptr_t Name            = 0x18; // char* name
            inline constexpr std::uintptr_t Size            = 0x20; // enough to read methodPointer + name
        }

        namespace Il2CppType
        {
            inline constexpr std::uintptr_t Data            = 0x00;
            inline constexpr std::uintptr_t Attrs           = 0x08;
            inline constexpr std::uintptr_t TypeEnum        = 0x0A;
            inline constexpr std::uintptr_t Bitfield        = 0x0B;
            inline constexpr std::uintptr_t Size            = 0x10;
        }
    }
}
