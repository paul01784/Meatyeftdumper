#pragma once

#include <filesystem>
#include <string>

struct DumpRequest
{
    std::filesystem::path outputPath;
    bool dumpFields = true;
    bool dumpMethods = true;
    bool dumpFieldTypes = true;
    std::string namespaceFilter;
    std::string classNameFilter;
};

struct DumpJobSnapshot
{
    bool running = false;
    float progress = 0.0f;
    std::string stage;
    std::string error;
    bool succeeded = false;
};

std::string BuildDefaultDumpFilename();
std::filesystem::path BuildDumpOutputPath(const char* filename);
void StartDumpWorker(const DumpRequest& request);
void ConsumeCompletedDump();
void ShutdownDumpWorker();
DumpJobSnapshot GetDumpJobSnapshot();
