#include "DumpService.h"

#include "Il2CppDumpConfig.h"
#include "Il2CppMetadataDumper.h"
#include "../Memory/Memory.h"
#include "../app/AppState.h"
#include "../data/DumpJson.h"

#include <atomic>
#include <chrono>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <mutex>
#include <sstream>
#include <thread>

namespace fs = std::filesystem;

namespace
{
    struct DumpJob
    {
        std::atomic<bool> running{ false };
        std::atomic<float> progress{ 0.0f };
        std::mutex mutex;
        std::string stage = "Idle";
        std::string error;
        std::string completedPath;
        bool succeeded = false;
        bool loadResultPending = false;
    };

    DumpJob g_dumpJob;
    std::thread g_dumpThread;

    void LogLine(std::ofstream& log, const std::string& text)
    {
        std::cout << text << '\n';
        log << text << '\n';
        log.flush();
        std::cout.flush();
    }

    float Clamp01(float value)
    {
        if (value < 0.0f)
            return 0.0f;
        if (value > 1.0f)
            return 1.0f;
        return value;
    }

    void SetDumpProgress(float progress, const std::string& stage)
    {
        g_dumpJob.progress.store(Clamp01(progress), std::memory_order_release);
        std::lock_guard<std::mutex> lock(g_dumpJob.mutex);
        g_dumpJob.stage = stage;
    }

    bool RunDumperForRequest(const DumpRequest& request, std::string& error)
    {
        const fs::path outputPath = request.outputPath;
        const fs::path logPath = outputPath.parent_path() / "dumper_debug_log.txt";
        std::ofstream log(logPath, std::ios::out | std::ios::trunc);

        try
        {
            if (outputPath.empty())
            {
                error = "No dump output path was supplied.";
                return false;
            }

            std::error_code directoryError;
            fs::create_directories(outputPath.parent_path(), directoryError);
            if (directoryError)
            {
                error = "Could not create dump output directory: " + directoryError.message();
                return false;
            }

            LogLine(log, "[GUI Dumper] Starting dump request");
            SetDumpProgress(0.05f, "Initialising memory...");

            if (!memory.Init(Il2CppDumpConfig::Modules::GameProcess, true, false))
            {
                LogLine(log, "[GUI Dumper] Memory init failed");
                error = "Memory initialisation failed.";
                return false;
            }

            LogLine(log, "[GUI Dumper] Memory init OK");
            SetDumpProgress(0.18f, "Locating GameAssembly.dll...");

            const auto gameAssemblyBase = memory.GetModuleBase(Il2CppDumpConfig::Modules::GameAssemblyName);
            const auto gameAssemblySize = memory.GetModuleSize(Il2CppDumpConfig::Modules::GameAssemblyName);
            {
                std::ostringstream message;
                message << "[GUI Dumper] GameAssembly base=0x"
                        << std::hex << gameAssemblyBase
                        << " size=0x" << gameAssemblySize;
                LogLine(log, message.str());
            }

            if (!gameAssemblyBase || !gameAssemblySize)
            {
                LogLine(log, "[GUI Dumper] GameAssembly invalid");
                error = std::string("Could not find valid module: ") +
                    Il2CppDumpConfig::Modules::GameAssemblyName;
                return false;
            }

            SetDumpProgress(0.30f, "Creating metadata dumper...");
            Il2CppDump::MetadataDumper dumper(memory);
            RuntimeOptions options;
            options.dumpFields = request.dumpFields;
            options.dumpMethods = request.dumpMethods;
            options.dumpFieldTypes = request.dumpFieldTypes;
            options.namespaceFilter = request.namespaceFilter;
            options.classNameContainsFilter = request.classNameFilter;
            dumper.SetRuntimeOptions(options);

            LogLine(log, "[GUI Dumper] Calling DumpAll");
            SetDumpProgress(0.42f, "Resolving IL2CPP metadata and dumping classes...");
            const bool dumpSucceeded = dumper.DumpAll();
            LogLine(log, "[GUI Dumper] DumpAll returned");

            if (!dumpSucceeded)
            {
                LogLine(log, "[GUI Dumper] IL2CPP dump failed");
                const auto& result = dumper.GetResult();

                {
                    std::ostringstream message;
                    message << "[Debug] ResolutionMode: " << result.resolutionMode;
                    LogLine(log, message.str());
                }
                {
                    std::ostringstream message;
                    message << "[Debug] GameAssemblyBase: 0x" << std::hex << result.gameAssemblyBase;
                    LogLine(log, message.str());
                }
                {
                    std::ostringstream message;
                    message << "[Debug] TypeInfoTableRva: 0x" << std::hex << result.typeInfoTableRva;
                    LogLine(log, message.str());
                }
                {
                    std::ostringstream message;
                    message << "[Debug] TypeInfoDefinitionTable: 0x"
                            << std::hex << result.typeInfoDefinitionTable;
                    LogLine(log, message.str());
                }
                {
                    std::ostringstream message;
                    message << "[Debug] TypeCount: " << std::dec << result.typeCount;
                    LogLine(log, message.str());
                }
                {
                    std::ostringstream message;
                    message << "[Debug] PatternResults: " << result.patternResults.size();
                    LogLine(log, message.str());
                }

                for (const auto& scan : result.patternResults)
                {
                    std::ostringstream message;
                    message << "Pattern: " << scan.name
                            << " | State: " << scan.state
                            << " | Matches: " << scan.matches
                            << " | Valid: " << scan.validMatches
                            << " | RVA: 0x" << std::hex << scan.rva
                            << " | Sig: 0x" << scan.signatureAddress;
                    LogLine(log, message.str());
                }

                error = "DumpAll failed: " + result.resolutionMode;
                return false;
            }

            LogLine(log, "[GUI Dumper] Dump succeeded");
            SetDumpProgress(0.92f, "Saving JSON dump...");

            const std::string outputPathString = outputPath.string();
            dumper.SaveJson(outputPathString);
            if (!fs::exists(outputPath))
            {
                LogLine(log, "[GUI Dumper] SaveJson returned but output file was not found");
                error = "Dump completed, but the JSON output file was not created.";
                return false;
            }

            LogLine(log, "[GUI Dumper] JSON saved: " + outputPathString);
            SetDumpProgress(1.0f, "Dump complete.");
            return true;
        }
        catch (const std::exception& exception)
        {
            LogLine(log, std::string("[GUI Dumper] std::exception: ") + exception.what());
            error = std::string("Dumper exception: ") + exception.what();
            return false;
        }
        catch (...)
        {
            LogLine(log, "[GUI Dumper] Unknown exception");
            error = "Unknown exception while running dumper.";
            return false;
        }
    }

    void DumpWorkerMain(DumpRequest request)
    {
        std::string error;
        const bool succeeded = RunDumperForRequest(request, error);

        {
            std::lock_guard<std::mutex> lock(g_dumpJob.mutex);
            g_dumpJob.succeeded = succeeded;
            g_dumpJob.error = error;
            g_dumpJob.completedPath = succeeded ? request.outputPath.string() : "";
            g_dumpJob.loadResultPending = succeeded;
            g_dumpJob.stage = succeeded ? "Dump complete." : "Dump failed.";
        }

        g_dumpJob.progress.store(succeeded ? 1.0f : 0.0f, std::memory_order_release);
        g_dumpJob.running.store(false, std::memory_order_release);
    }
}

std::string BuildDefaultDumpFilename()
{
    const auto now = std::chrono::system_clock::now();
    const std::time_t currentTime = std::chrono::system_clock::to_time_t(now);
    std::tm localTime{};
    localtime_s(&localTime, &currentTime);

    std::ostringstream filename;
    filename << "metadata_dump_"
             << std::put_time(&localTime, "%Y-%m-%d_%H-%M-%S")
             << ".json";
    return filename.str();
}

fs::path BuildDumpOutputPath(const char* filename)
{
    const fs::path inputPath = filename ? fs::path(filename) : fs::path{};
    std::string cleanName = inputPath.filename().string();
    if (cleanName.empty())
        cleanName = BuildDefaultDumpFilename();

    fs::path outputName(cleanName);
    if (outputName.extension() != ".json")
        outputName += ".json";

    const fs::path outputDirectory = fs::path("data") / "dumps";
    fs::path outputPath = outputDirectory / outputName;

    std::error_code existsError;
    if (!fs::exists(outputPath, existsError))
        return outputPath;

    const std::string stem = outputName.stem().string();
    const std::string extension = outputName.extension().string();
    for (unsigned int suffix = 2; ; ++suffix)
    {
        fs::path candidate = outputDirectory /
            fs::path(stem + "_" + std::to_string(suffix) + extension);
        existsError.clear();
        if (!fs::exists(candidate, existsError))
            return candidate;
    }
}

void StartDumpWorker(const DumpRequest& request)
{
    if (g_dumpJob.running.load(std::memory_order_acquire))
        return;

    if (g_dumpThread.joinable())
        g_dumpThread.join();

    {
        std::lock_guard<std::mutex> lock(g_dumpJob.mutex);
        g_dumpJob.stage = "Starting...";
        g_dumpJob.error.clear();
        g_dumpJob.completedPath.clear();
        g_dumpJob.succeeded = false;
        g_dumpJob.loadResultPending = false;
    }

    g_dumpJob.progress.store(0.0f, std::memory_order_release);
    g_dumpJob.running.store(true, std::memory_order_release);
    g_dumpThread = std::thread(DumpWorkerMain, request);
}

void ConsumeCompletedDump()
{
    std::string completedPath;
    {
        std::lock_guard<std::mutex> lock(g_dumpJob.mutex);
        if (!g_dumpJob.loadResultPending)
            return;

        g_dumpJob.loadResultPending = false;
        completedPath = g_dumpJob.completedPath;
    }

    if (completedPath.empty() || !fs::exists(completedPath))
    {
        g_app.statusText = "Dump completed, but the JSON file was not found.";
        return;
    }

    if (LoadDumpJson(completedPath))
    {
        g_app.inspectMode = true;
        g_app.statusText = "Dump loaded into inspector: " + completedPath;
    }
    else
    {
        g_app.statusText = "Dump completed, but the JSON could not be loaded.";
    }
}

void ShutdownDumpWorker()
{
    if (g_dumpThread.joinable())
        g_dumpThread.join();
}

DumpJobSnapshot GetDumpJobSnapshot()
{
    DumpJobSnapshot snapshot;
    snapshot.running = g_dumpJob.running.load(std::memory_order_acquire);
    snapshot.progress = g_dumpJob.progress.load(std::memory_order_acquire);

    std::lock_guard<std::mutex> lock(g_dumpJob.mutex);
    snapshot.stage = g_dumpJob.stage;
    snapshot.error = g_dumpJob.error;
    snapshot.succeeded = g_dumpJob.succeeded;
    return snapshot;
}
