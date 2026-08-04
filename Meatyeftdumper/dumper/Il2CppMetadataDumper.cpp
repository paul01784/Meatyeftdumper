#include "Il2CppMetadataDumper.h"
#include "Il2CppDumpConfig.h"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <set>
#include <sstream>

namespace Il2CppDump
{
#pragma pack(push, 1)

    struct RawClassNamePtrs
    {
        std::uintptr_t namePtr = 0;       // +0x00, class + 0x10
        std::uintptr_t namespacePtr = 0;  // +0x08, class + 0x18
    };

    struct RawFieldInfoFull
    {
        std::uintptr_t namePtr = 0;   // +0x00
        std::uintptr_t typePtr = 0;   // +0x08
        std::uintptr_t token = 0;     // +0x10
        std::int32_t offset = 0;      // +0x18
        std::uint8_t pad1C[0x04]{};   // +0x1C
    };

    struct RawMethodInfo
    {
        std::uintptr_t methodPointer = 0; // +0x00
        std::uintptr_t virtInvoker = 0;   // +0x08
        std::uintptr_t invokerMethod = 0; // +0x10
        std::uintptr_t namePtr = 0;       // +0x18
    };

    struct RawIl2CppType
    {
        std::uintptr_t data = 0;          // +0x00
        std::uint16_t attrs = 0;          // +0x08
        std::uint8_t typeEnum = 0;        // +0x0A
        std::uint8_t bitfield = 0;        // +0x0B
        std::uint32_t padding = 0;        // +0x0C
    };

#pragma pack(pop)

    static_assert(sizeof(RawClassNamePtrs) == 0x10, "RawClassNamePtrs must be 0x10 bytes");
    static_assert(sizeof(RawFieldInfoFull) == 0x20, "RawFieldInfoFull must be 0x20 bytes");
    static_assert(sizeof(RawMethodInfo) == 0x20, "RawMethodInfo must be 0x20 bytes");
    static_assert(sizeof(RawIl2CppType) == 0x10, "RawIl2CppType must be 0x10 bytes");

    static_assert(offsetof(RawIl2CppType, data) == 0x00);
    static_assert(offsetof(RawIl2CppType, attrs) == 0x08);
    static_assert(offsetof(RawIl2CppType, typeEnum) == 0x0A);
    static_assert(offsetof(RawIl2CppType, bitfield) == 0x0B);
    MetadataDumper::MetadataDumper(const IMemoryReader& memory)
        : m_mem(memory)
    {
        m_result.moduleName = Il2CppDumpConfig::Modules::GameAssemblyName;
        m_result.targetAssemblyLabel = Il2CppDumpConfig::Modules::TargetAssemblyLabel;
    }

    bool MetadataDumper::DumpAll()
    {
        std::cout << "[DumpAll] Start\n";
        std::cout.flush();

        m_result = {};
        m_classByFullName.clear();

        m_result.moduleName = Il2CppDumpConfig::Modules::GameAssemblyName;

        m_result.gameAssemblyBase = m_mem.GetModuleBase(m_result.moduleName);

        std::cout << "[DumpAll] GameAssemblyBase=0x"
            << std::hex << m_result.gameAssemblyBase
            << std::dec << "\n";
        std::cout.flush();

        if (!m_result.gameAssemblyBase)
        {
            m_result.resolutionMode = "FAILED: GameAssembly base not found";
            return false;
        }

        std::cout << "[DumpAll] ResolveTypeInfoDefinitionTable\n";
        std::cout.flush();

        if (!ResolveTypeInfoDefinitionTable())
        {
            m_result.resolutionMode = "FAILED: TypeInfoDefinitionTable not found";
            return false;
        }

        std::cout << "[DumpAll] TypeInfoDefinitionTable=0x"
            << std::hex << m_result.typeInfoDefinitionTable
            << " typeCount=" << std::dec << m_result.typeCount
            << "\n";
        std::cout.flush();

        std::cout << "[DumpAll] ReadAllClassHeaders\n";
        std::cout.flush();

        if (!ReadAllClassHeaders(
            m_result.typeInfoDefinitionTable,
            m_result.typeCount
        ))
        {
            m_result.resolutionMode = "FAILED: class table read failed";
            return false;
        }

        std::cout << "[DumpAll] Classes read: "
            << m_result.classes.size()
            << "\n";
        std::cout.flush();

        if (m_runtimeOptions.dumpFields ||
            m_runtimeOptions.dumpMethods ||
            m_runtimeOptions.dumpFieldTypes)
        {
            std::cout << "[DumpAll] DumpClassDetails\n";
            std::cout.flush();

            DumpClassDetails();

            std::cout << "[DumpAll] DumpClassDetails finished\n";
            std::cout.flush();
        }

        RebuildClassIndex();

        m_result.resolutionMode = "OK";
        return !m_result.classes.empty();
    }

    bool MetadataDumper::ResolveTypeInfoDefinitionTable()
    {
        const std::string moduleName = Il2CppDumpConfig::Modules::GameAssemblyName;

        for (int patternIndex = 0;
            patternIndex < static_cast<int>(std::size(Il2CppDumpConfig::TypeInfoDefinitionTable::Patterns));
            ++patternIndex)
        {
            const char* pattern = Il2CppDumpConfig::TypeInfoDefinitionTable::Patterns[patternIndex];

            const auto matches = m_mem.FindPattern(
                moduleName,
                pattern,
                8
            );

            if (matches.empty())
                continue;

            for (const std::uintptr_t sig : matches)
            {
                std::uintptr_t movOpcodeOffset = 0;

                switch (patternIndex)
                {
                case 0:
                    movOpcodeOffset = 9;
                    break;

                case 1:
                    movOpcodeOffset = 0;
                    break;

                case 2:
                    movOpcodeOffset = 0;
                    break;

                case 3:
                    movOpcodeOffset = 0;
                    break;

                default:
                    movOpcodeOffset = 0;
                    break;
                }

                // Pattern 0/1/3 may not start exactly at the MOV.
                // Search forward for: 48 89 05
                bool foundMov = false;

                for (std::uintptr_t off = movOpcodeOffset; off < movOpcodeOffset + 64; ++off)
                {
                    std::uint8_t bytes[3]{};

                    if (!m_mem.ReadBytes(sig + off, bytes, sizeof(bytes)))
                        continue;

                    if (bytes[0] == 0x48 && bytes[1] == 0x89 && bytes[2] == 0x05)
                    {
                        movOpcodeOffset = off;
                        foundMov = true;
                        break;
                    }
                }

                if (!foundMov)
                    continue;

                std::int32_t disp32 = 0;

                if (!m_mem.Read(sig + movOpcodeOffset + 3, disp32))
                    continue;

                const std::uintptr_t typeDefPtrAddr =
                    sig + movOpcodeOffset + 7 + static_cast<std::intptr_t>(disp32);

                const std::uintptr_t tablePtr = m_mem.ReadPtr(typeDefPtrAddr);

                if (!m_mem.IsValidPointer(tablePtr))
                    continue;

                int typeCount = 0;

                for (const int countOffset : Il2CppDumpConfig::TypeInfoDefinitionTable::CountOffsets)
                {
                    int rawByteCount = 0;

                    if (!m_mem.Read(tablePtr + countOffset, rawByteCount))
                        continue;

                    const int candidateCount = rawByteCount / 8;

                    if (candidateCount > 1 &&
                        candidateCount < Il2CppDumpConfig::TypeInfoDefinitionTable::MaxTypeCount)
                    {
                        typeCount = candidateCount;
                        break;
                    }
                }

                if (typeCount <= 0)
                    continue;

                m_result.typeInfoDefinitionTable = tablePtr;
                m_result.typeCount = typeCount;
                m_result.typeInfoTableRva = typeDefPtrAddr - m_result.gameAssemblyBase;
                m_result.resolutionMode = "TypeInfoDefinitionTable";

                std::cout
                    << "[Il2CppDump] TypeInfoDefinitionTable resolved\n"
                    << "  sig:        0x" << std::hex << sig << "\n"
                    << "  ptr addr:   0x" << typeDefPtrAddr << "\n"
                    << "  table ptr:  0x" << tablePtr << "\n"
                    << "  count:      " << std::dec << typeCount << "\n";

                return true;
            }
        }

        return false;
    }

    bool MetadataDumper::TryResolveFromSignature(
        const Il2CppDumpConfig::Patterns::Pattern& pattern,
        PatternScanResult& scanResult,
        std::unordered_map<std::uintptr_t, bool>& testedRvas)
    {
        scanResult.name = pattern.name;
        scanResult.description = pattern.description;
        scanResult.state = "MISS";
        scanResult.matches = 0;
        scanResult.validMatches = 0;
        scanResult.rva = 0;
        scanResult.signatureAddress = 0;

        const auto matches = m_mem.FindPattern(
            Il2CppDumpConfig::Modules::GameAssemblyName,
            pattern.bytes,
            Il2CppDumpConfig::Limits::MaxPatternMatches
        );

        scanResult.matches = matches.size();

        if (matches.empty())
            return false;

        std::uintptr_t duplicateRva = 0;
        std::uintptr_t lastInvalidRva = 0;
        std::uintptr_t lastInvalidSignature = 0;

        for (const std::uintptr_t match : matches)
        {
            const std::uintptr_t rva = ResolveRipRelativeRva(
                match,
                pattern.ripRelativeOffset,
                pattern.instructionLength
            );

            // Store this even if validation fails, so debug output is useful.
            if (rva != 0)
            {
                lastInvalidRva = rva;
                lastInvalidSignature = match;
            }

            if (rva == 0)
                continue;

            if (!ValidateTypeInfoTable(rva))
                continue;

            ++scanResult.validMatches;
            scanResult.rva = rva;
            scanResult.signatureAddress = match;

            if (testedRvas.find(rva) == testedRvas.end())
            {
                testedRvas.emplace(rva, true);
                scanResult.state = "OK";
                return true;
            }

            duplicateRva = rva;
        }

        if (duplicateRva != 0)
        {
            scanResult.state = "DUPLICATE";
            scanResult.rva = duplicateRva;
        }
        else
        {
            scanResult.state = "INVALID";
            scanResult.rva = lastInvalidRva;
            scanResult.signatureAddress = lastInvalidSignature;
        }

        return false;
    }

    std::uintptr_t MetadataDumper::ResolveRipRelativeRva(
        std::uintptr_t instructionAddress,
        int relOffset,
        int instructionLength) const
    {
        std::int32_t rel = 0;
        if (!m_mem.Read(instructionAddress + static_cast<std::uintptr_t>(relOffset), rel))
            return 0;

        const auto globalVa = static_cast<std::uintptr_t>(
            static_cast<std::intptr_t>(instructionAddress) + instructionLength + rel);

        if (globalVa <= m_result.gameAssemblyBase)
            return 0;

        return globalVa - m_result.gameAssemblyBase;
    }

    bool MetadataDumper::ValidateTypeInfoTable(std::uintptr_t rva) const
    {
        if (rva == 0 || !m_mem.IsValidPointer(m_result.gameAssemblyBase + rva))
            return false;

        const std::uintptr_t global = m_result.gameAssemblyBase + rva;
        const std::uintptr_t tablePtr = Il2CppDumpConfig::Globals::TypeInfoTableRvaIsPointer
            ? m_mem.ReadPtr(global)
            : global;

        if (!m_mem.IsValidPointer(tablePtr))
            return false;

        return ProbeTableEntries(
                   tablePtr,
                   0,
                   Il2CppDumpConfig::Resolver::EarlyProbeCount,
                   Il2CppDumpConfig::Resolver::EarlyProbeRequired) &&
               ProbeTableEntries(
                   tablePtr,
                   Il2CppDumpConfig::Resolver::MidProbeOffset,
                   Il2CppDumpConfig::Resolver::MidProbeCount,
                   Il2CppDumpConfig::Resolver::MidProbeRequired);
    }

    bool MetadataDumper::ProbeTableEntries(std::uintptr_t tablePtr, int startIndex, int count, int required) const
    {
        int valid = 0;
        for (int i = 0; i < count; ++i)
        {
            const auto entryAddress = tablePtr + static_cast<std::uintptr_t>(startIndex + i) * sizeof(std::uintptr_t);
            const std::uintptr_t classPtr = m_mem.ReadPtr(entryAddress);
            if (IsValidClassPtr(classPtr) && ++valid >= required)
                return true;
        }
        return false;
    }

    bool MetadataDumper::IsValidClassPtr(std::uintptr_t classPtr) const
    {
        if (!m_mem.IsValidPointer(classPtr))
            return false;

        const auto namePtr = m_mem.ReadPtr(classPtr + Il2CppDumpConfig::Offsets::Il2CppClass::Name);
        if (!m_mem.IsValidPointer(namePtr))
            return false;

        const auto name = m_mem.ReadCString(namePtr, Il2CppDumpConfig::Limits::MaxNameLen);
        return !name.empty() && name.length() < Il2CppDumpConfig::Limits::MaxNameLen && IsPlausibleName(name);
    }

    bool MetadataDumper::IsPlausibleName(const std::string& text)
    {
        for (const unsigned char c : text)
        {
            if (c < 0x20 || (c > 0x7E && c < 0xA0))
                return false;
        }
        return true;
    }

    bool MetadataDumper::ReadAllClassHeaders(
        std::uintptr_t tablePtr,
        int typeCount
    )
    {
        if (!m_mem.IsValidPointer(tablePtr))
        {
            std::cout << "[Il2CppDump] ReadAllClassHeaders failed: tablePtr invalid\n";
            return false;
        }

        if (typeCount <= 0 || typeCount > 100000)
        {
            std::cout << "[Il2CppDump] ReadAllClassHeaders failed: bad typeCount "
                << typeCount << "\n";
            return false;
        }

        std::size_t validClassPtrs = 0;
        std::size_t validNamePtrs = 0;
        std::size_t classesBuilt = 0;

        m_result.classes.clear();
        m_result.classes.reserve(static_cast<std::size_t>(typeCount));

        std::cout << "[Il2CppDump] Reading TypeInfoDefinitionTable\n";
        std::cout << "  tablePtr: 0x" << std::hex << tablePtr << std::dec << "\n";
        std::cout << "  typeCount: " << typeCount << "\n";

        for (int i = 0; i < typeCount; ++i)
        {
            const std::uintptr_t classPtrAddress =
                tablePtr + static_cast<std::uintptr_t>(i) * sizeof(std::uintptr_t);

            const std::uintptr_t classPtr =
                m_mem.ReadPtr(classPtrAddress);

            if (!m_mem.IsValidPointer(classPtr))
                continue;

            ++validClassPtrs;

            const std::uintptr_t namePtr =
                m_mem.ReadPtr(classPtr + Il2CppDumpConfig::Offsets::Il2CppClass::Name);

            if (!m_mem.IsValidPointer(namePtr))
                continue;

            ++validNamePtrs;

            const std::string className =
                m_mem.ReadCString(namePtr, Il2CppDumpConfig::Limits::MaxNameLen);

            if (className.empty())
                continue;

            if (!IsPlausibleName(className))
                continue;

            std::string namespaceName;

            const std::uintptr_t namespacePtr =
                m_mem.ReadPtr(classPtr + Il2CppDumpConfig::Offsets::Il2CppClass::Namespace);

            if (m_mem.IsValidPointer(namespacePtr))
            {
                namespaceName =
                    m_mem.ReadCString(namespacePtr, Il2CppDumpConfig::Limits::MaxNameLen);

                if (!namespaceName.empty() && !IsPlausibleName(namespaceName))
                    namespaceName.clear();
            }

            ClassInfo klass{};
            klass.typeIndex = i;
            klass.classPtr = classPtr;
            klass.name = className;
            klass.namespaceName = namespaceName;
            klass.fullName = namespaceName.empty()
                ? className
                : namespaceName + "." + className;

            if (!PassesFilters(klass))
                continue;

            m_result.classes.push_back(std::move(klass));
            ++classesBuilt;
        }

        std::cout << "[Il2CppDump] Class table result\n";
        std::cout << "  valid class ptrs: " << validClassPtrs << "\n";
        std::cout << "  valid name ptrs:  " << validNamePtrs << "\n";
        std::cout << "  classes built:    " << classesBuilt << "\n";

        const std::size_t previewCount = (std::min<std::size_t>)(
            m_result.classes.size(),
            20
            );

        for (std::size_t i = 0; i < previewCount; ++i)
        {
            const auto& klass = m_result.classes[i];

            std::cout
                << "  [" << klass.typeIndex << "] "
                << "0x" << std::hex << klass.classPtr << std::dec
                << "  " << klass.fullName
                << "\n";
        }

        return !m_result.classes.empty();
    }

    void MetadataDumper::DumpClassDetails()
    {
        std::unordered_map<int, std::string> typeIndexToName;
        std::unordered_map<std::uintptr_t, std::string> typePtrToName;

        typeIndexToName.reserve(m_result.classes.size());
        typePtrToName.reserve(m_result.classes.size() * 2);

        for (const auto& klass : m_result.classes)
        {
            typeIndexToName.emplace(klass.typeIndex, klass.fullName);

            // Fallback for builds where raw.data is direct Il2CppClass*.
            typePtrToName.emplace(klass.classPtr, klass.fullName);

            // Main fix for your build:
            // raw.data appears to point to the class's Il2CppType, not Il2CppClass.
            const std::uintptr_t classTypePtr = m_mem.ReadPtr(
                klass.classPtr + Il2CppDumpConfig::Offsets::Il2CppClass::Type
            );

            if (m_mem.IsValidPointer(classTypePtr))
            {
                typePtrToName.emplace(classTypePtr, klass.fullName);
            }
        }

        for (auto& klass : m_result.classes)
        {
            if (m_runtimeOptions.dumpFields)
            {
                klass.fields = ReadClassFields(
                    klass.classPtr,
                    typeIndexToName,
                    typePtrToName
                );
            }

            if (m_runtimeOptions.dumpMethods)
            {
                klass.methods = ReadClassMethods(klass.classPtr);
            }
        }
    }

    std::vector<FieldInfo> MetadataDumper::ReadClassFields(
        std::uintptr_t classPtr,
        const std::unordered_map<int, std::string>& typeIndexToName,
        const std::unordered_map<std::uintptr_t, std::string>& typePtrToName) const
    {
        std::vector<FieldInfo> fields;

        if (!m_mem.IsValidPointer(classPtr))
            return fields;

        const std::uintptr_t fieldsBase = m_mem.ReadPtr(
            classPtr + Il2CppDumpConfig::Offsets::Il2CppClass::Fields
        );

        std::uint16_t fieldCount = 0;
        m_mem.Read(
            classPtr + Il2CppDumpConfig::Offsets::Il2CppClass::FieldCount,
            fieldCount
        );

        if (!m_mem.IsValidPointer(fieldsBase))
            return fields;

        if (fieldCount == 0 || fieldCount > 4096)
            return fields;

        fields.reserve(fieldCount);

        for (std::uint16_t i = 0; i < fieldCount; ++i)
        {
            const std::uintptr_t fieldAddr =
                fieldsBase + static_cast<std::uintptr_t>(i) *
                Il2CppDumpConfig::Offsets::FieldInfo::Size;

            RawFieldInfoFull raw{};

            if (!m_mem.Read(fieldAddr, raw))
                continue;

            if (!m_mem.IsValidPointer(raw.namePtr))
                continue;

            const std::string fieldName = m_mem.ReadCString(
                raw.namePtr,
                Il2CppDumpConfig::Limits::MaxNameLen
            );

            if (fieldName.empty() || !IsPlausibleName(fieldName))
                continue;

            FieldInfo field{};
            field.name = fieldName;
            field.offset = raw.offset;
            field.isStatic = false;

            std::string resolvedType = "?";

            if (m_runtimeOptions.dumpFieldTypes)
            {
                if (m_mem.IsValidPointer(raw.typePtr))
                {
                    RawIl2CppType rawType{};

                    if (m_mem.Read(raw.typePtr, rawType))
                    {
                        field.isStatic = (rawType.attrs & 0x10) != 0;

                        resolvedType = ResolveTypeName(
                            raw.typePtr,
                            typeIndexToName,
                            typePtrToName
                        );

                        if (resolvedType.empty())
                            resolvedType = "?";
                    }
                }
            }

            field.typeName = resolvedType;

            // Important: always push once the field name is valid.
            fields.push_back(std::move(field));
        }

        return fields;
    }

    std::vector<MethodInfo> MetadataDumper::ReadClassMethods(std::uintptr_t classPtr) const
    {
        std::vector<MethodInfo> result;

        const auto methodCount = m_mem.Read<std::uint16_t>(
            classPtr + Il2CppDumpConfig::Offsets::Il2CppClass::MethodCount);

        if (methodCount == 0 || methodCount > Il2CppDumpConfig::Limits::MaxMethodsPerClass)
            return result;

        const std::uintptr_t methodsBase = m_mem.ReadPtr(classPtr + Il2CppDumpConfig::Offsets::Il2CppClass::Methods);
        if (!m_mem.IsValidPointer(methodsBase))
            return result;

        std::vector<std::uintptr_t> methodInfoPtrs;
        if (!m_mem.ReadArray(methodsBase, methodCount, methodInfoPtrs))
            return result;

        result.reserve(methodInfoPtrs.size());

        for (const auto methodInfoPtr : methodInfoPtrs)
        {
            if (!m_mem.IsValidPointer(methodInfoPtr))
                continue;

            RawMethodInfo raw{};
            if (!m_mem.Read(methodInfoPtr, raw))
                continue;

            if (!m_mem.IsValidPointer(raw.methodPointer) || raw.methodPointer < m_result.gameAssemblyBase)
                continue;

            if (!m_mem.IsValidPointer(raw.namePtr))
                continue;

            MethodInfo method;
            method.methodInfoPtr = methodInfoPtr;
            method.methodPointer = raw.methodPointer;
            method.rva = raw.methodPointer - m_result.gameAssemblyBase;
            method.name = m_mem.ReadCString(raw.namePtr, Il2CppDumpConfig::Limits::MaxNameLen);

            if (method.name.empty())
                continue;

            result.push_back(std::move(method));
        }

        std::sort(result.begin(), result.end(), [](const MethodInfo& a, const MethodInfo& b)
        {
            return a.rva < b.rva;
        });

        return result;
    }

    std::string MetadataDumper::ResolveTypeName(
        std::uintptr_t typePtr,
        const std::unordered_map<int, std::string>& typeIndexToName,
        const std::unordered_map<std::uintptr_t, std::string>& typePtrToName) const
    {
        if (!m_mem.IsValidPointer(typePtr))
            return "?";

        RawIl2CppType raw{};
        if (!m_mem.Read(typePtr, raw))
            return "?";

        switch (raw.typeEnum)
        {
        case 0x0F: // ptr
        {
            const std::string nested = ResolveTypeName(
                raw.data,
                typeIndexToName,
                typePtrToName
            );

            return nested.empty() || nested == "?"
                ? "ptr"
                : nested + "*";
        }

        case 0x10: // byref
        {
            const std::string nested = ResolveTypeName(
                raw.data,
                typeIndexToName,
                typePtrToName
            );

            return nested.empty() || nested == "?"
                ? "byref"
                : nested + "&";
        }

        case 0x11: // valuetype
        case 0x12: // class
        case 0x55: // enum
        {
            const int index = static_cast<int>(
                static_cast<std::uint32_t>(raw.data & 0xFFFF'FFFFULL)
                );

            if (auto it = typeIndexToName.find(index); it != typeIndexToName.end())
                return it->second;

            if (auto it = typePtrToName.find(raw.data); it != typePtrToName.end())
                return it->second;

            // Do not gate this with IsValidClassPtr().
            const std::string directName = ResolveClassNameFromClassPtr(raw.data);

            if (!directName.empty())
                return directName;

            //temp debug
            static int classTypeDebugCount = 0;

            if (classTypeDebugCount < 50)
            {
                const bool foundTypePtr =
                    typePtrToName.find(raw.data) != typePtrToName.end();

                std::cout
                    << "[TypeResolveDebug]"
                    << " typeEnum=0x" << std::hex << static_cast<int>(raw.typeEnum)
                    << " raw.data=0x" << raw.data
                    << " foundTypePtr=" << std::dec << foundTypePtr
                    << "\n";

                std::cout.flush();

                ++classTypeDebugCount;
            }
            //// end temp debug


            return TypeEnumName(raw.typeEnum);
        }

        case 0x1D: // szarray
        {
            const std::string nested = ResolveTypeName(
                raw.data,
                typeIndexToName,
                typePtrToName
            );

            return nested.empty() || nested == "?"
                ? "[]"
                : nested + "[]";
        }

        default:
            return TypeEnumName(raw.typeEnum);
        }
    }

    std::string MetadataDumper::TypeEnumName(std::uint8_t t)
    {
        switch (t)
        {
        case 0x00: return "end";
        case 0x01: return "void";
        case 0x02: return "bool";
        case 0x03: return "char";
        case 0x04: return "int8_t";      // IL2CPP_TYPE_I1
        case 0x05: return "uint8_t";     // IL2CPP_TYPE_U1
        case 0x06: return "int16_t";     // IL2CPP_TYPE_I2
        case 0x07: return "uint16_t";    // IL2CPP_TYPE_U2
        case 0x08: return "int32_t";     // IL2CPP_TYPE_I4
        case 0x09: return "uint32_t";    // IL2CPP_TYPE_U4
        case 0x0A: return "int64_t";     // IL2CPP_TYPE_I8
        case 0x0B: return "uint64_t";    // IL2CPP_TYPE_U8
        case 0x0C: return "float";       // IL2CPP_TYPE_R4
        case 0x0D: return "double";      // IL2CPP_TYPE_R8
        case 0x0E: return "string";
        case 0x0F: return "ptr";
        case 0x10: return "byref";
        case 0x11: return "valuetype";
        case 0x12: return "class";
        case 0x13: return "var";
        case 0x14: return "array";
        case 0x15: return "genericinst";
        case 0x16: return "typedbyref";
        case 0x18: return "intptr";
        case 0x19: return "uintptr";
        case 0x1B: return "fnptr";
        case 0x1C: return "object";
        case 0x1D: return "szarray";
        case 0x1E: return "mvar";
        case 0x1F: return "cmod_reqd";
        case 0x20: return "cmod_opt";
        case 0x21: return "internal";
        case 0x40: return "modifier";
        case 0x41: return "sentinel";
        case 0x45: return "pinned";
        case 0x55: return "enum";
        case 0xFF: return "type_index";
        default:
        {
            std::ostringstream ss;
            ss << "type_0x"
                << std::uppercase
                << std::hex
                << std::setw(2)
                << std::setfill('0')
                << static_cast<int>(t);

            return ss.str();
        }
        }
    }

    std::string MetadataDumper::ResolveClassNameFromClassPtr(std::uintptr_t classPtr) const
    {
        if (!m_mem.IsValidPointer(classPtr))
            return {};

        const std::uintptr_t namePtr = m_mem.ReadPtr(
            classPtr + Il2CppDumpConfig::Offsets::Il2CppClass::Name
        );

        if (!m_mem.IsValidPointer(namePtr))
            return {};

        const std::string className = m_mem.ReadCString(
            namePtr,
            Il2CppDumpConfig::Limits::MaxNameLen
        );

        if (className.empty() || !IsPlausibleName(className))
            return {};

        std::string namespaceName;

        const std::uintptr_t namespacePtr = m_mem.ReadPtr(
            classPtr + Il2CppDumpConfig::Offsets::Il2CppClass::Namespace
        );

        if (m_mem.IsValidPointer(namespacePtr))
        {
            namespaceName = m_mem.ReadCString(
                namespacePtr,
                Il2CppDumpConfig::Limits::MaxNameLen
            );

            if (!namespaceName.empty() && !IsPlausibleName(namespaceName))
                namespaceName.clear();
        }

        return namespaceName.empty()
            ? className
            : namespaceName + "." + className;
    }

    void MetadataDumper::PrintToConsole(std::ostream& os) const
    {
        os << "[Il2CppDump] Module: " << m_result.moduleName << "\n";
        os << "[Il2CppDump] GameAssemblyBase: " << Hex(m_result.gameAssemblyBase, 16) << "\n";
        os << "[Il2CppDump] TypeInfoTableRva: " << Hex(m_result.typeInfoTableRva) << "\n";
        os << "[Il2CppDump] typeInfoDefinitionTable: " << Hex(m_result.typeInfoDefinitionTable, 16) << "\n";
        os << "[Il2CppDump] Resolution: " << m_result.resolutionMode << "\n";
        os << "[Il2CppDump] Classes: " << m_result.classes.size() << "\n\n";

        for (const auto& scan : m_result.patternResults)
        {
            os << "[Pattern] " << scan.name
               << " state=" << scan.state
               << " matches=" << scan.matches
               << " valid=" << scan.validMatches
               << " rva=" << Hex(scan.rva)
               << "\n";
        }

        os << "\n";

        for (const auto& klass : m_result.classes)
        {
            os << "[" << klass.typeIndex << "] " << klass.fullName
               << " ptr=" << Hex(klass.classPtr, 16) << "\n";

            if (!klass.fields.empty())
            {
                os << "  Fields (" << klass.fields.size() << "):\n";
                for (const auto& field : klass.fields)
                {
                    if (field.isStatic)
                    {
                        os << "    static  " << std::left << std::setw(38) << field.name
                           << " : " << field.typeName << "\n";
                    }
                    else
                    {
                        os << "    " << Hex(static_cast<std::uint32_t>(field.offset), 4)
                           << "  " << std::left << std::setw(38) << field.name
                           << " : " << field.typeName << "\n";
                    }
                }
            }

            if (!klass.methods.empty())
            {
                os << "  Methods (" << klass.methods.size() << "):\n";
                for (const auto& method : klass.methods)
                    os << "    +" << Hex(method.rva) << "  " << method.name << "\n";
            }

            os << "\n";
        }
    }

    bool MetadataDumper::SaveJson(const std::string& path) const
    {
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        if (!out.is_open())
            return false;

        std::map<std::string, std::vector<const ClassInfo*>> namespaces;
        for (const auto& klass : m_result.classes)
            namespaces[klass.namespaceName].push_back(&klass);

        out << "{\n";
        out << "  \"dumpedBy\": \"MeatyDumper\",\n";
        out << "  \"backend\": \"" << EscapeJson(m_result.backend) << "\",\n";
        out << "  \"source\": \"" << EscapeJson(m_result.source) << "\",\n";
        out << "  \"moduleName\": \"" << EscapeJson(m_result.moduleName) << "\",\n";
        out << "  \"targetAssemblyLabel\": \"" << EscapeJson(m_result.targetAssemblyLabel) << "\",\n";
        out << "  \"resolutionMode\": \"" << EscapeJson(m_result.resolutionMode) << "\",\n";
        out << "  \"gameAssemblyBase\": \"" << Hex(m_result.gameAssemblyBase, 16) << "\",\n";
        out << "  \"typeInfoTableRva\": \"" << Hex(m_result.typeInfoTableRva) << "\",\n";
        out << "  \"typeInfoTableGlobal\": \"" << Hex(m_result.typeInfoTableGlobal, 16) << "\",\n";
        out << "  \"typeInfoDefinitionTable\": \"" << Hex(m_result.typeInfoDefinitionTable, 16) << "\",\n";
        out << "  \"classCount\": " << m_result.classes.size() << ",\n";

        out << "  \"patterns\": [\n";
        for (std::size_t i = 0; i < m_result.patternResults.size(); ++i)
        {
            const auto& p = m_result.patternResults[i];
            out << "    {\n";
            out << "      \"name\": \"" << EscapeJson(p.name) << "\",\n";
            out << "      \"description\": \"" << EscapeJson(p.description) << "\",\n";
            out << "      \"state\": \"" << EscapeJson(p.state) << "\",\n";
            out << "      \"matches\": " << p.matches << ",\n";
            out << "      \"validMatches\": " << p.validMatches << ",\n";
            out << "      \"rva\": \"" << Hex(p.rva) << "\",\n";
            out << "      \"signatureAddress\": \"" << Hex(p.signatureAddress, 16) << "\"\n";
            out << "    }" << (i + 1 == m_result.patternResults.size() ? "\n" : ",\n");
        }
        out << "  ],\n";

        out << "  \"namespaces\": [\n";
        std::size_t nsIndex = 0;
        for (const auto& [ns, classes] : namespaces)
        {
            out << "    {\n";
            out << "      \"name\": \"" << EscapeJson(ns) << "\",\n";
            out << "      \"classes\": [\n";

            for (std::size_t ci = 0; ci < classes.size(); ++ci)
            {
                const auto& klass = *classes[ci];
                out << "        {\n";
                out << "          \"typeIndex\": " << klass.typeIndex << ",\n";
                out << "          \"name\": \"" << EscapeJson(klass.name) << "\",\n";
                out << "          \"fullName\": \"" << EscapeJson(klass.fullName) << "\",\n";
                out << "          \"classPtr\": \"" << Hex(klass.classPtr, 16) << "\",\n";

                out << "          \"fields\": [\n";
                for (std::size_t fi = 0; fi < klass.fields.size(); ++fi)
                {
                    const auto& field = klass.fields[fi];
                    out << "            {\n";
                    out << "              \"name\": \"" << EscapeJson(field.name) << "\",\n";
                    out << "              \"type\": \"" << EscapeJson(field.typeName) << "\",\n";
                    out << "              \"offset\": " << field.offset << ",\n";
                    out << "              \"offsetHex\": \"" << (field.isStatic ? std::string("static") : Hex(static_cast<std::uint32_t>(field.offset), 4)) << "\",\n";
                    out << "              \"isStatic\": " << (field.isStatic ? "true" : "false") << "\n";
                    out << "            }" << (fi + 1 == klass.fields.size() ? "\n" : ",\n");
                }
                out << "          ],\n";

                out << "          \"methods\": [\n";
                for (std::size_t mi = 0; mi < klass.methods.size(); ++mi)
                {
                    const auto& method = klass.methods[mi];
                    out << "            {\n";
                    out << "              \"name\": \"" << EscapeJson(method.name) << "\",\n";
                    out << "              \"methodInfoPtr\": \"" << Hex(method.methodInfoPtr, 16) << "\",\n";
                    out << "              \"methodPointer\": \"" << Hex(method.methodPointer, 16) << "\",\n";
                    out << "              \"rva\": \"" << Hex(method.rva) << "\"\n";
                    out << "            }" << (mi + 1 == klass.methods.size() ? "\n" : ",\n");
                }
                out << "          ]\n";

                out << "        }" << (ci + 1 == classes.size() ? "\n" : ",\n");
            }

            out << "      ]\n";
            out << "    }" << (++nsIndex == namespaces.size() ? "\n" : ",\n");
        }
        out << "  ]\n";
        out << "}\n";

        return out.good();
    }

    const ClassInfo* MetadataDumper::FindClass(const std::string& fullName) const
    {
        const auto it = m_classByFullName.find(fullName);
        if (it == m_classByFullName.end())
            return nullptr;
        return &m_result.classes[it->second];
    }

    void MetadataDumper::RebuildClassIndex()
    {
        m_classByFullName.clear();
        m_classByFullName.reserve(m_result.classes.size());
        for (std::size_t i = 0; i < m_result.classes.size(); ++i)
            m_classByFullName.try_emplace(m_result.classes[i].fullName, i);
    }

    bool MetadataDumper::PassesFilters(const ClassInfo& klass) const
    {
        const std::string& nsFilter = m_runtimeOptions.namespaceFilter;
        if (!nsFilter.empty() && klass.namespaceName.rfind(nsFilter, 0) != 0)
            return false;

        const std::string& nameContains = m_runtimeOptions.classNameContainsFilter;
        if (!nameContains.empty() && klass.fullName.find(nameContains) == std::string::npos)
            return false;

        return true;
    }

    std::string MetadataDumper::Hex(std::uintptr_t value, int minWidth)
    {
        std::ostringstream ss;
        ss << "0x" << std::uppercase << std::hex << std::setfill('0');
        if (minWidth > 0)
            ss << std::setw(minWidth);
        ss << value;
        return ss.str();
    }

    std::string MetadataDumper::EscapeJson(const std::string& value)
    {
        static constexpr char kHex[] = "0123456789ABCDEF";

        const auto IsContinuation = [](unsigned char byte) -> bool
            {
                return (byte & 0xC0u) == 0x80u;
            };

        std::string out;
        out.reserve(value.size() + 32);

        for (std::size_t i = 0; i < value.size();)
        {
            const unsigned char c =
                static_cast<unsigned char>(value[i]);

            switch (c)
            {
            case '"':
                out += "\\\"";
                ++i;
                continue;

            case '\\':
                out += "\\\\";
                ++i;
                continue;

            case '\b':
                out += "\\b";
                ++i;
                continue;

            case '\f':
                out += "\\f";
                ++i;
                continue;

            case '\n':
                out += "\\n";
                ++i;
                continue;

            case '\r':
                out += "\\r";
                ++i;
                continue;

            case '\t':
                out += "\\t";
                ++i;
                continue;

            default:
                break;
            }

            // JSON strings cannot contain raw control characters.
            if (c < 0x20)
            {
                out += "\\u00";
                out += kHex[(c >> 4) & 0x0F];
                out += kHex[c & 0x0F];

                ++i;
                continue;
            }

            // Plain ASCII is always valid.
            if (c < 0x80)
            {
                out += static_cast<char>(c);
                ++i;
                continue;
            }

            const std::size_t remaining = value.size() - i;

            std::size_t sequenceLength = 0;
            bool validUtf8 = false;

            // 2-byte UTF-8.
            if (c >= 0xC2 && c <= 0xDF && remaining >= 2)
            {
                const unsigned char b1 =
                    static_cast<unsigned char>(value[i + 1]);

                if (IsContinuation(b1))
                {
                    sequenceLength = 2;
                    validUtf8 = true;
                }
            }

            // 3-byte UTF-8: excludes overlong encodings.
            else if (c == 0xE0 && remaining >= 3)
            {
                const unsigned char b1 =
                    static_cast<unsigned char>(value[i + 1]);

                const unsigned char b2 =
                    static_cast<unsigned char>(value[i + 2]);

                if (b1 >= 0xA0 && b1 <= 0xBF &&
                    IsContinuation(b2))
                {
                    sequenceLength = 3;
                    validUtf8 = true;
                }
            }
            else if (c >= 0xE1 && c <= 0xEC && remaining >= 3)
            {
                const unsigned char b1 =
                    static_cast<unsigned char>(value[i + 1]);

                const unsigned char b2 =
                    static_cast<unsigned char>(value[i + 2]);

                if (IsContinuation(b1) && IsContinuation(b2))
                {
                    sequenceLength = 3;
                    validUtf8 = true;
                }
            }
            else if (c == 0xED && remaining >= 3)
            {
                const unsigned char b1 =
                    static_cast<unsigned char>(value[i + 1]);

                const unsigned char b2 =
                    static_cast<unsigned char>(value[i + 2]);

                // Reject UTF-16 surrogate range.
                if (b1 >= 0x80 && b1 <= 0x9F &&
                    IsContinuation(b2))
                {
                    sequenceLength = 3;
                    validUtf8 = true;
                }
            }
            else if (c >= 0xEE && c <= 0xEF && remaining >= 3)
            {
                const unsigned char b1 =
                    static_cast<unsigned char>(value[i + 1]);

                const unsigned char b2 =
                    static_cast<unsigned char>(value[i + 2]);

                if (IsContinuation(b1) && IsContinuation(b2))
                {
                    sequenceLength = 3;
                    validUtf8 = true;
                }
            }

            // 4-byte UTF-8.
            else if (c == 0xF0 && remaining >= 4)
            {
                const unsigned char b1 =
                    static_cast<unsigned char>(value[i + 1]);

                const unsigned char b2 =
                    static_cast<unsigned char>(value[i + 2]);

                const unsigned char b3 =
                    static_cast<unsigned char>(value[i + 3]);

                if (b1 >= 0x90 && b1 <= 0xBF &&
                    IsContinuation(b2) &&
                    IsContinuation(b3))
                {
                    sequenceLength = 4;
                    validUtf8 = true;
                }
            }
            else if (c >= 0xF1 && c <= 0xF3 && remaining >= 4)
            {
                const unsigned char b1 =
                    static_cast<unsigned char>(value[i + 1]);

                const unsigned char b2 =
                    static_cast<unsigned char>(value[i + 2]);

                const unsigned char b3 =
                    static_cast<unsigned char>(value[i + 3]);

                if (IsContinuation(b1) &&
                    IsContinuation(b2) &&
                    IsContinuation(b3))
                {
                    sequenceLength = 4;
                    validUtf8 = true;
                }
            }
            else if (c == 0xF4 && remaining >= 4)
            {
                const unsigned char b1 =
                    static_cast<unsigned char>(value[i + 1]);

                const unsigned char b2 =
                    static_cast<unsigned char>(value[i + 2]);

                const unsigned char b3 =
                    static_cast<unsigned char>(value[i + 3]);

                if (b1 >= 0x80 && b1 <= 0x8F &&
                    IsContinuation(b2) &&
                    IsContinuation(b3))
                {
                    sequenceLength = 4;
                    validUtf8 = true;
                }
            }

            if (validUtf8)
            {
                out.append(value, i, sequenceLength);
                i += sequenceLength;
            }
            else
            {
                // Bad byte from memory. Keep the JSON valid.
                out += "\\uFFFD";
                ++i;
            }
        }

        return out;
    }
}
