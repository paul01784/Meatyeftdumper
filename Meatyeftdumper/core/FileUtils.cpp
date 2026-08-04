#include "FileUtils.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

namespace FileUtils
{
    std::string ReadTextFile(const fs::path& path)
    {
        std::ifstream file(path, std::ios::binary);
        if (!file.is_open())
            return {};

        std::ostringstream text;
        text << file.rdbuf();
        return text.str();
    }

    bool WriteTextFile(const fs::path& path, const std::string& text)
    {
        std::error_code error;
        if (path.has_parent_path())
            fs::create_directories(path.parent_path(), error);

        if (error)
            return false;

        std::ofstream file(path, std::ios::binary | std::ios::trunc);
        if (!file.is_open())
            return false;

        file << text;
        return file.good();
    }

    std::string ToLowerCopy(std::string value)
    {
        std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
            return static_cast<char>(std::tolower(c));
        });
        return value;
    }

    bool ContainsInsensitive(const std::string& text, const std::string& needle)
    {
        return needle.empty() || ToLowerCopy(text).find(ToLowerCopy(needle)) != std::string::npos;
    }

    std::string FilenameForDisplay(const std::string& path)
    {
        return path.empty() ? "None" : fs::path(path).filename().string();
    }

    bool TryParseOffset(const std::string& text, std::uint64_t& out)
    {
        if (text.empty())
            return false;

        std::string value = text;
        value.erase(std::remove_if(value.begin(), value.end(), [](unsigned char c) {
            return std::isspace(c) != 0;
        }), value.end());

        try
        {
            std::size_t parsedCharacters = 0;
            int base = 10;
            if (value.rfind("0x", 0) == 0 || value.rfind("0X", 0) == 0)
            {
                base = 16;
                value = value.substr(2);
            }

            out = std::stoull(value, &parsedCharacters, base);
            return parsedCharacters == value.size();
        }
        catch (...)
        {
            return false;
        }
    }

    std::string SanitizeIdentifier(const std::string& input)
    {
        std::string output;
        output.reserve(input.size() + 1);

        for (const char character : input)
        {
            const auto value = static_cast<unsigned char>(character);
            output.push_back((std::isalnum(value) || character == '_') ? character : '_');
        }

        if (output.empty())
            output = "unnamed";
        if (std::isdigit(static_cast<unsigned char>(output.front())))
            output.insert(output.begin(), '_');

        return output;
    }

    std::string FieldKey(const ClassInfo& cls, const FieldInfo& field)
    {
        return cls.fullName + "::" + field.name;
    }
}
