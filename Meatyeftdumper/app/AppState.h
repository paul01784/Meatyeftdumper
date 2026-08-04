#pragma once

#include <cstddef>
#include <cstdint>
#include <set>
#include <string>
#include <vector>

struct FieldInfo
{
    std::string name;
    std::string type;
    std::string offset;
    bool isStatic = false;
};

struct MethodInfo
{
    std::string name;
    std::string returnType;
    std::string signature;
    std::string address;
    bool isStatic = false;
};

struct ClassInfo
{
    std::string name;
    std::string namespaceName;
    std::string fullName;
    std::string classPtr;
    int typeIndex = -1;
    std::vector<FieldInfo> fields;
    std::vector<MethodInfo> methods;
};

struct DumpData
{
    std::string path;
    std::string name;
    std::string createdBy;
    std::string backend;
    std::string source;
    std::string moduleName;
    std::string resolutionMode;
    std::string gameAssemblyBase;
    std::string typeInfoTableRva;
    int expectedClassCount = 0;
    std::size_t namespaceCount = 0;
    std::vector<ClassInfo> classes;
};

struct GuiConfig
{
    int windowW = 1280;
    int windowH = 760;
    float accent[4] = { 0.20f, 0.62f, 0.86f, 1.00f };
    std::string lastDumpPath;
    std::string activeProfilePath = "profiles/default.json";
    std::vector<std::string> recentDumps;
};

struct ProfileData
{
    std::string name = "default";
    std::set<std::string> favoriteClasses;
    std::set<std::string> favoriteFields;
};

struct AppState
{
    GuiConfig config;
    DumpData dump;
    ProfileData profile;

    bool loadingComplete = false;
    std::uint64_t loadingStartMs = 0;
    bool dumpLoaded = false;
    bool inspectMode = false;
    bool showConfigWindow = false;
    bool showDumpWindow = false;

    char dumpFilename[260] = "metadata_dump.json";
    bool dumpFields = true;
    bool dumpMethods = true;
    bool dumpFieldTypes = true;
    char dumpNamespaceFilter[128] = {};
    char dumpClassFilter[128] = {};

    int selectedClass = -1;
    char search[256] = {};
    char profileName[128] = "default";

    std::string statusText = "Ready";
    std::string generatedSdk;
};

extern AppState g_app;
