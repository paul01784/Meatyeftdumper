#include "DumpJson.h"

#include "Settings.h"
#include "../app/AppState.h"
#include "../core/FileUtils.h"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <iomanip>
#include <initializer_list>
#include <nlohmann/json.hpp>
#include <sstream>
#include <utility>

using json = nlohmann::json;
namespace fs = std::filesystem;

namespace
{
    std::string JsonValueToString(const json& value, const std::string& fallback = {})
    {
        if (value.is_string())
            return value.get<std::string>();
        if (value.is_number_integer() || value.is_number_unsigned())
            return std::to_string(value.get<std::uint64_t>());
        if (value.is_number_float())
            return std::to_string(value.get<double>());
        if (value.is_boolean())
            return value.get<bool>() ? "true" : "false";
        return fallback;
    }

    std::string JsonStringAny(
        const json& object,
        std::initializer_list<const char*> keys,
        const std::string& fallback = {})
    {
        if (!object.is_object())
            return fallback;

        for (const char* key : keys)
        {
            const auto value = object.find(key);
            if (value != object.end())
                return JsonValueToString(*value, fallback);
        }

        return fallback;
    }

    bool JsonBoolAny(
        const json& object,
        std::initializer_list<const char*> keys,
        bool fallback = false)
    {
        if (!object.is_object())
            return fallback;

        for (const char* key : keys)
        {
            const auto value = object.find(key);
            if (value == object.end())
                continue;

            if (value->is_boolean())
                return value->get<bool>();
            if (value->is_number_integer())
                return value->get<int>() != 0;
            if (value->is_string())
            {
                const std::string text = FileUtils::ToLowerCopy(value->get<std::string>());
                return text == "true" || text == "1" || text == "yes";
            }
        }

        return fallback;
    }

    int JsonIntAny(
        const json& object,
        std::initializer_list<const char*> keys,
        int fallback = 0)
    {
        if (!object.is_object())
            return fallback;

        for (const char* key : keys)
        {
            const auto value = object.find(key);
            if (value == object.end())
                continue;

            if (value->is_number_integer() || value->is_number_unsigned())
                return static_cast<int>(value->get<std::int64_t>());

            if (value->is_string())
            {
                try
                {
                    return std::stoi(value->get<std::string>());
                }
                catch (...)
                {
                    return fallback;
                }
            }
        }

        return fallback;
    }

    std::string OffsetToDisplay(const json& object, std::initializer_list<const char*> keys)
    {
        if (!object.is_object())
            return {};

        for (const char* key : keys)
        {
            const auto value = object.find(key);
            if (value == object.end())
                continue;

            if (value->is_string())
                return value->get<std::string>();

            if (value->is_number_integer() || value->is_number_unsigned())
            {
                std::ostringstream text;
                text << "0x" << std::hex << std::uppercase << value->get<std::uint64_t>();
                return text.str();
            }
        }

        return {};
    }

    const json* FindClassArray(const json& root)
    {
        if (root.is_array())
            return &root;
        if (!root.is_object())
            return nullptr;

        for (const char* key : { "classes", "types", "classList", "items" })
        {
            const auto classes = root.find(key);
            if (classes != root.end() && classes->is_array())
                return &(*classes);
        }

        const auto data = root.find("data");
        if (data != root.end() && data->is_object())
        {
            for (const char* key : { "classes", "types", "classList", "items" })
            {
                const auto classes = data->find(key);
                if (classes != data->end() && classes->is_array())
                    return &(*classes);
            }
        }

        return nullptr;
    }

    void SplitFullClassName(ClassInfo& cls)
    {
        if (cls.fullName.empty())
        {
            cls.fullName = cls.namespaceName.empty() ? cls.name : cls.namespaceName + "." + cls.name;
            return;
        }

        if (cls.name.empty())
        {
            const std::size_t separator = cls.fullName.find_last_of('.');
            if (separator != std::string::npos)
            {
                cls.namespaceName = cls.fullName.substr(0, separator);
                cls.name = cls.fullName.substr(separator + 1);
            }
            else
            {
                cls.name = cls.fullName;
            }
        }

        if (cls.namespaceName.empty())
        {
            const std::size_t separator = cls.fullName.find_last_of('.');
            if (separator != std::string::npos)
                cls.namespaceName = cls.fullName.substr(0, separator);
        }
    }

    FieldInfo ParseField(const json& item)
    {
        FieldInfo field;
        if (item.is_string())
        {
            field.name = item.get<std::string>();
            return field;
        }

        field.name = JsonStringAny(item, { "name", "fieldName" });
        field.type = JsonStringAny(item, { "type", "fieldType", "typeName" });
        field.offset = OffsetToDisplay(item, { "offsetHex", "offset", "fieldOffset", "address", "rva" });
        field.isStatic = JsonBoolAny(item, { "static", "isStatic" });
        return field;
    }

    MethodInfo ParseMethod(const json& item)
    {
        MethodInfo method;
        if (item.is_string())
        {
            method.name = item.get<std::string>();
            method.signature = method.name;
            return method;
        }

        method.name = JsonStringAny(item, { "name", "methodName" });
        method.returnType = JsonStringAny(item, { "returnType", "ret", "type" });
        method.signature = JsonStringAny(item, { "signature", "sig", "declaration" });
        method.address = OffsetToDisplay(item, { "address", "rva", "offset", "offsetHex" });
        method.isStatic = JsonBoolAny(item, { "static", "isStatic" });

        if (method.signature.empty())
            method.signature = method.returnType.empty() ? method.name : method.returnType + " " + method.name + "(...)";

        return method;
    }

    ClassInfo ParseClass(const json& item, const std::string& namespaceFallback)
    {
        ClassInfo cls;
        if (!item.is_object())
            return cls;

        cls.name = JsonStringAny(item, { "name", "className", "typeName" });
        cls.namespaceName = JsonStringAny(item, { "namespace", "namespaceName", "ns" }, namespaceFallback);
        cls.fullName = JsonStringAny(item, { "fullName", "fullname", "full_name", "path" });
        cls.classPtr = JsonStringAny(item, { "classPtr", "classPointer", "klass", "ptr" });
        cls.typeIndex = JsonIntAny(item, { "typeIndex", "type_index", "index" }, -1);
        SplitFullClassName(cls);

        for (const char* key : { "fields", "fieldList" })
        {
            const auto fields = item.find(key);
            if (fields != item.end() && fields->is_array())
            {
                for (const auto& field : *fields)
                    cls.fields.push_back(ParseField(field));
                break;
            }
        }

        for (const char* key : { "methods", "methodList" })
        {
            const auto methods = item.find(key);
            if (methods != item.end() && methods->is_array())
            {
                for (const auto& method : *methods)
                    cls.methods.push_back(ParseMethod(method));
                break;
            }
        }

        return cls;
    }

    void AppendClassesFromArray(
        DumpData& dump,
        const json& classArray,
        const std::string& namespaceFallback)
    {
        if (!classArray.is_array())
            return;

        for (const auto& item : classArray)
        {
            ClassInfo cls = ParseClass(item, namespaceFallback);
            if (!cls.name.empty())
                dump.classes.push_back(std::move(cls));
        }
    }
}

bool LoadDumpJson(const std::string& path)
{
    const std::string text = FileUtils::ReadTextFile(path);
    if (text.empty())
    {
        g_app.statusText = "Dump file could not be read.";
        return false;
    }

    try
    {
        const json root = json::parse(text);
        DumpData dump;
        dump.path = path;
        dump.name = fs::path(path).filename().string();
        dump.createdBy = JsonStringAny(root, { "dumpedBy", "createdBy", "generator", "app" });
        dump.backend = JsonStringAny(root, { "backend" });
        dump.source = JsonStringAny(root, { "source" });
        dump.moduleName = JsonStringAny(root, { "moduleName", "module" });
        dump.resolutionMode = JsonStringAny(root, { "resolutionMode" });
        dump.gameAssemblyBase = JsonStringAny(root, { "gameAssemblyBase" });
        dump.typeInfoTableRva = JsonStringAny(root, { "typeInfoTableRva" });
        dump.expectedClassCount = JsonIntAny(root, { "classCount" }, 0);

        const auto namespaces = root.find("namespaces");
        if (namespaces != root.end() && namespaces->is_array())
        {
            dump.namespaceCount = namespaces->size();
            for (const auto& namespaceItem : *namespaces)
            {
                if (!namespaceItem.is_object())
                    continue;

                const std::string namespaceName = JsonStringAny(
                    namespaceItem,
                    { "name", "namespace", "namespaceName" });
                const auto classes = namespaceItem.find("classes");
                if (classes != namespaceItem.end() && classes->is_array())
                    AppendClassesFromArray(dump, *classes, namespaceName);
            }
        }
        else if (const json* classArray = FindClassArray(root))
        {
            AppendClassesFromArray(dump, *classArray, {});
        }

        if (dump.classes.empty())
        {
            g_app.statusText = "No classes found. Expected namespaces/classes or a flat classes array.";
            return false;
        }

        std::sort(dump.classes.begin(), dump.classes.end(), [](const ClassInfo& left, const ClassInfo& right) {
            return FileUtils::ToLowerCopy(left.fullName) < FileUtils::ToLowerCopy(right.fullName);
        });

        g_app.dump = std::move(dump);
        g_app.dumpLoaded = true;
        g_app.inspectMode = true;
        g_app.selectedClass = g_app.dump.classes.empty() ? -1 : 0;
        g_app.config.lastDumpPath = path;
        AddRecentDump(path);
        SaveConfig();

        std::ostringstream status;
        status << "Loaded " << g_app.dump.classes.size() << " classes";
        if (g_app.dump.expectedClassCount > 0 &&
            static_cast<std::size_t>(g_app.dump.expectedClassCount) != g_app.dump.classes.size())
        {
            status << " / expected " << g_app.dump.expectedClassCount;
        }
        status << " from " << FileUtils::FilenameForDisplay(path);
        g_app.statusText = status.str();
        return true;
    }
    catch (const std::exception& error)
    {
        g_app.statusText = std::string("Dump JSON parse failed: ") + error.what();
        return false;
    }
}
