#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace Il2CppDump
{
    struct PatternScanResult
    {
        std::string name;
        std::string description;
        std::string state;
        std::size_t matches = 0;
        std::size_t validMatches = 0;
        std::uintptr_t rva = 0;
        std::uintptr_t signatureAddress = 0;
    };

    struct FieldInfo
    {
        std::string name;
        std::string typeName;
        std::int32_t offset = 0;
        bool isStatic = false;
    };

    struct MethodInfo
    {
        std::string name;
        std::uintptr_t methodInfoPtr = 0;
        std::uintptr_t methodPointer = 0;
        std::uintptr_t rva = 0;
    };

    struct ClassInfo
    {
        int typeIndex = -1;
        std::uintptr_t classPtr = 0;
        std::string namespaceName;
        std::string name;
        std::string fullName;
        std::vector<FieldInfo> fields;
        std::vector<MethodInfo> methods;
    };

    struct DumpResult
    {
        std::string backend = "IL2CPP";
        std::string source = "TypeInfoTable";
        std::string moduleName;
        std::string targetAssemblyLabel;
        std::string resolutionMode;

        std::uintptr_t gameAssemblyBase = 0;
        std::uintptr_t typeInfoTableRva = 0;
        std::uintptr_t typeInfoTableGlobal = 0;
        std::uintptr_t typeInfoDefinitionTable = 0;
        int typeCount = 0;

        std::vector<PatternScanResult> patternResults;
        std::vector<ClassInfo> classes;

        void Clear()
        {
            resolutionMode.clear();
            gameAssemblyBase = 0;
            typeInfoTableRva = 0;
            typeInfoTableGlobal = 0;
            typeInfoDefinitionTable = 0;
            patternResults.clear();
            classes.clear();
        }
    };
}
