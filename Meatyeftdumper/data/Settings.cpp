#include "Settings.h"

#include "../app/AppState.h"
#include "../core/FileUtils.h"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <nlohmann/json.hpp>
#include <vector>

using json = nlohmann::json;
namespace fs = std::filesystem;

namespace
{
    std::string JsonValueToString(const json& value)
    {
        if (value.is_string())
            return value.get<std::string>();
        if (value.is_number_integer() || value.is_number_unsigned())
            return std::to_string(value.get<std::uint64_t>());
        if (value.is_number_float())
            return std::to_string(value.get<double>());
        if (value.is_boolean())
            return value.get<bool>() ? "true" : "false";
        return {};
    }

    void CopyProfileNameToBuffer()
    {
        strncpy_s(g_app.profileName, sizeof(g_app.profileName), g_app.profile.name.c_str(), _TRUNCATE);
    }
}

void SaveConfig()
{
    json document;
    document["windowW"] = g_app.config.windowW;
    document["windowH"] = g_app.config.windowH;
    document["lastDumpPath"] = g_app.config.lastDumpPath;
    document["activeProfilePath"] = g_app.config.activeProfilePath;
    document["recentDumps"] = g_app.config.recentDumps;
    document["accent"] = {
        g_app.config.accent[0],
        g_app.config.accent[1],
        g_app.config.accent[2],
        g_app.config.accent[3]
    };

    FileUtils::WriteTextFile("gui_config.json", document.dump(4));
}

void LoadConfig()
{
    const std::string text = FileUtils::ReadTextFile("gui_config.json");
    if (text.empty())
    {
        SaveConfig();
        return;
    }

    try
    {
        const json document = json::parse(text);
        g_app.config.windowW = document.value("windowW", g_app.config.windowW);
        g_app.config.windowH = document.value("windowH", g_app.config.windowH);
        g_app.config.lastDumpPath = document.value("lastDumpPath", g_app.config.lastDumpPath);
        g_app.config.activeProfilePath = document.value("activeProfilePath", g_app.config.activeProfilePath);

        if (document.contains("recentDumps") && document["recentDumps"].is_array())
            g_app.config.recentDumps = document["recentDumps"].get<std::vector<std::string>>();

        if (document.contains("accent") && document["accent"].is_array() && document["accent"].size() >= 4)
        {
            for (int index = 0; index < 4; ++index)
                g_app.config.accent[index] = document["accent"][index].get<float>();
        }
    }
    catch (...)
    {
        g_app.statusText = "Config parse failed. Defaults loaded.";
    }
}

void AddRecentDump(const std::string& path)
{
    if (path.empty())
        return;

    auto& recentDumps = g_app.config.recentDumps;
    recentDumps.erase(std::remove(recentDumps.begin(), recentDumps.end(), path), recentDumps.end());
    recentDumps.insert(recentDumps.begin(), path);

    if (recentDumps.size() > 10)
        recentDumps.resize(10);
}

void LoadProfile(const std::string& path)
{
    g_app.profile = ProfileData{};

    const std::string text = FileUtils::ReadTextFile(path);
    if (text.empty())
    {
        g_app.profile.name = fs::path(path).stem().string();
        CopyProfileNameToBuffer();
        return;
    }

    try
    {
        const json document = json::parse(text);
        g_app.profile.name = document.value("name", fs::path(path).stem().string());

        if (document.contains("favoriteClasses") && document["favoriteClasses"].is_array())
        {
            for (const auto& item : document["favoriteClasses"])
                g_app.profile.favoriteClasses.insert(JsonValueToString(item));
        }

        if (document.contains("favoriteFields") && document["favoriteFields"].is_array())
        {
            for (const auto& item : document["favoriteFields"])
                g_app.profile.favoriteFields.insert(JsonValueToString(item));
        }

        CopyProfileNameToBuffer();
        g_app.statusText = "Profile loaded: " + path;
    }
    catch (...)
    {
        g_app.statusText = "Profile parse failed: " + path;
    }
}

void SaveProfile(const std::string& path)
{
    g_app.profile.name = g_app.profileName[0] ? g_app.profileName : "default";

    json document;
    document["name"] = g_app.profile.name;
    document["favoriteClasses"] = std::vector<std::string>(
        g_app.profile.favoriteClasses.begin(),
        g_app.profile.favoriteClasses.end());
    document["favoriteFields"] = std::vector<std::string>(
        g_app.profile.favoriteFields.begin(),
        g_app.profile.favoriteFields.end());

    if (FileUtils::WriteTextFile(path, document.dump(4)))
    {
        g_app.config.activeProfilePath = path;
        g_app.statusText = "Profile saved: " + path;
        SaveConfig();
    }
    else
    {
        g_app.statusText = "Could not save profile: " + path;
    }
}
