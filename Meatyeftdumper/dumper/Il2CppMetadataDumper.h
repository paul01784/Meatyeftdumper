#pragma once
#include "Il2CppDumpTypes.h"
#include "Il2CppMemoryReader.h"
#include "Il2CppDumpConfig.h"

#include <ostream>
#include <string>
#include <unordered_map>

struct RuntimeOptions
{
    bool dumpFields = true;
    bool dumpMethods = true;
    bool dumpFieldTypes = true;

    std::string namespaceFilter;
    std::string classNameContainsFilter;
};

namespace Il2CppDump
{
    class MetadataDumper
    {
    public:
        explicit MetadataDumper(const IMemoryReader& memory);

        bool DumpAll();
        bool SaveJson(const std::string& path) const;
        void PrintToConsole(std::ostream& os) const;

        const DumpResult& GetResult() const { return m_result; }
        const ClassInfo* FindClass(const std::string& fullName) const;

        void SetRuntimeOptions(const RuntimeOptions& options)
        {
            m_runtimeOptions = options;
        }

    private:
        const IMemoryReader& m_mem;
        DumpResult m_result;
        std::unordered_map<std::string, std::size_t> m_classByFullName;

        bool ResolveTypeInfoDefinitionTable();

        bool ReadAllClassHeaders(
            std::uintptr_t tablePtr,
            int typeCount
        );
        bool TryResolveFromSignature(
            const Il2CppDumpConfig::Patterns::Pattern& pattern,
            PatternScanResult& scanResult,
            std::unordered_map<std::uintptr_t, bool>& testedRvas);

        std::string ResolveClassNameFromClassPtr(std::uintptr_t classPtr) const;

        std::uintptr_t ResolveRipRelativeRva(std::uintptr_t instructionAddress, int relOffset, int instructionLength) const;
        bool ValidateTypeInfoTable(std::uintptr_t rva) const;
        bool ProbeTableEntries(std::uintptr_t tablePtr, int startIndex, int count, int required) const;
        bool IsValidClassPtr(std::uintptr_t classPtr) const;
        static bool IsPlausibleName(const std::string& text);

        void DumpClassDetails();
        std::vector<FieldInfo> ReadClassFields(std::uintptr_t classPtr,
                                               const std::unordered_map<int, std::string>& typeIndexToName,
                                               const std::unordered_map<std::uintptr_t, std::string>& typePtrToName) const;
        std::vector<MethodInfo> ReadClassMethods(std::uintptr_t classPtr) const;

        std::string ResolveTypeName(std::uintptr_t typePtr,
                                    const std::unordered_map<int, std::string>& typeIndexToName,
                                    const std::unordered_map<std::uintptr_t, std::string>& typePtrToName) const;
        static std::string TypeEnumName(std::uint8_t typeEnum);
        static std::string Hex(std::uintptr_t value, int minWidth = 0);
        static std::string EscapeJson(const std::string& value);
        bool PassesFilters(const ClassInfo& klass) const;
        void RebuildClassIndex();

        RuntimeOptions m_runtimeOptions{};
    };
}
