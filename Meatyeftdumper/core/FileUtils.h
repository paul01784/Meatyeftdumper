#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

#include "../app/AppState.h"

namespace FileUtils
{
    std::string ReadTextFile(const std::filesystem::path& path);
    bool WriteTextFile(const std::filesystem::path& path, const std::string& text);
    std::string ToLowerCopy(std::string value);
    bool ContainsInsensitive(const std::string& text, const std::string& needle);
    std::string FilenameForDisplay(const std::string& path);
    bool TryParseOffset(const std::string& text, std::uint64_t& out);
    std::string SanitizeIdentifier(const std::string& input);
    std::string FieldKey(const ClassInfo& cls, const FieldInfo& field);
}
