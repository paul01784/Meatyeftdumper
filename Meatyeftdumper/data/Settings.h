#pragma once

#include <string>

void SaveConfig();
void LoadConfig();
void AddRecentDump(const std::string& path);
void LoadProfile(const std::string& path);
void SaveProfile(const std::string& path);
