#include "AppUi.h"

#include "Icons.h"
#include "../app/AppState.h"
#include "../core/FileUtils.h"
#include "../data/DumpJson.h"
#include "../data/Settings.h"
#include "../dumper/DumpService.h"
#include "../export/SdkExporter.h"

#include <algorithm>
#include <commdlg.h>
#include <filesystem>
#include <string>

#include "imgui.h"

#pragma comment(lib, "Comdlg32.lib")

namespace fs = std::filesystem;

namespace
{
    HWND g_ownerWindow = nullptr;

    std::string OpenJsonFileDialog()
    {
        char fileName[MAX_PATH]{};

        OPENFILENAMEA dialog{};
        dialog.lStructSize = sizeof(dialog);
        dialog.hwndOwner = g_ownerWindow;
        dialog.lpstrFile = fileName;
        dialog.nMaxFile = MAX_PATH;
        dialog.lpstrFilter = "JSON Dumps\0*.json\0All Files\0*.*\0";
        dialog.nFilterIndex = 1;
        dialog.Flags = OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;

        return GetOpenFileNameA(&dialog) ? fileName : std::string{};
    }

    bool ClassMatchesSearch(const ClassInfo& cls, const std::string& query)
    {
        if (query.empty())
            return true;

        if (FileUtils::ContainsInsensitive(cls.name, query) ||
            FileUtils::ContainsInsensitive(cls.namespaceName, query) ||
            FileUtils::ContainsInsensitive(cls.fullName, query) ||
            FileUtils::ContainsInsensitive(cls.classPtr, query))
        {
            return true;
        }

        for (const auto& field : cls.fields)
        {
            if (FileUtils::ContainsInsensitive(field.name, query) ||
                FileUtils::ContainsInsensitive(field.type, query) ||
                FileUtils::ContainsInsensitive(field.offset, query))
            {
                return true;
            }
        }

        for (const auto& method : cls.methods)
        {
            if (FileUtils::ContainsInsensitive(method.name, query) ||
                FileUtils::ContainsInsensitive(method.returnType, query) ||
                FileUtils::ContainsInsensitive(method.signature, query) ||
                FileUtils::ContainsInsensitive(method.address, query))
            {
                return true;
            }
        }

        return false;
    }

    void ToggleFavoriteClass(const ClassInfo& cls)
    {
        if (g_app.profile.favoriteClasses.count(cls.fullName))
            g_app.profile.favoriteClasses.erase(cls.fullName);
        else
            g_app.profile.favoriteClasses.insert(cls.fullName);
    }

    void ToggleFavoriteField(const ClassInfo& cls, const FieldInfo& field)
    {
        const std::string key = FileUtils::FieldKey(cls, field);
        if (g_app.profile.favoriteFields.count(key))
            g_app.profile.favoriteFields.erase(key);
        else
            g_app.profile.favoriteFields.insert(key);
    }

    void TextDim(const char* text)
    {
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyle().Colors[ImGuiCol_TextDisabled]);
        ImGui::TextUnformatted(text);
        ImGui::PopStyleColor();
    }

    void RenderTopMenu()
    {
        if (!ImGui::BeginMainMenuBar())
            return;

        if (ImGui::BeginMenu(ICON_FA_FILE "  File"))
        {
            if (ImGui::MenuItem(ICON_FA_FOLDER_OPEN "  Open dump JSON"))
            {
                const std::string path = OpenJsonFileDialog();
                if (!path.empty())
                    LoadDumpJson(path);
            }

            if (ImGui::BeginMenu("Recent dumps"))
            {
                if (g_app.config.recentDumps.empty())
                {
                    ImGui::MenuItem("No recent dumps", nullptr, false, false);
                }
                else
                {
                    for (const std::string& recent : g_app.config.recentDumps)
                    {
                        if (ImGui::MenuItem(recent.c_str()))
                            LoadDumpJson(recent);
                    }
                }
                ImGui::EndMenu();
            }

            ImGui::Separator();
            if (ImGui::MenuItem(ICON_FA_SAVE "  Save config"))
            {
                SaveConfig();
                g_app.statusText = "Config saved.";
            }

            if (ImGui::MenuItem("Exit"))
                PostQuitMessage(0);

            ImGui::EndMenu();
        }

        if (ImGui::BeginMenu(ICON_FA_BOLT "  Dumper"))
        {
            ImGui::MenuItem(ICON_FA_BOLT "  Run dumper...", nullptr, &g_app.showDumpWindow);
            ImGui::EndMenu();
        }

        if (ImGui::BeginMenu(ICON_FA_BOOKMARK "  Profile"))
        {
            if (ImGui::MenuItem("Save active profile"))
                SaveProfile(g_app.config.activeProfilePath);
            if (ImGui::MenuItem("Reload active profile"))
                LoadProfile(g_app.config.activeProfilePath);
            if (ImGui::MenuItem("Clear favourites"))
            {
                g_app.profile.favoriteClasses.clear();
                g_app.profile.favoriteFields.clear();
                g_app.statusText = "Profile favourites cleared.";
            }
            ImGui::EndMenu();
        }

        if (ImGui::BeginMenu(ICON_FA_FILE_EXPORT "  Export"))
        {
            const bool canExport = g_app.dumpLoaded;
            if (ImGui::MenuItem("Export sdk.h", nullptr, false, canExport))
                ExportSdkToFile();

            if (ImGui::MenuItem("Copy SDK to clipboard", nullptr, false, canExport))
            {
                g_app.generatedSdk = BuildSdkHeader();
                ImGui::SetClipboardText(g_app.generatedSdk.c_str());
                g_app.statusText = "Generated SDK copied to clipboard.";
            }

            ImGui::EndMenu();
        }

        if (ImGui::BeginMenu(ICON_FA_GEAR "  Settings"))
        {
            ImGui::MenuItem("Config window", nullptr, &g_app.showConfigWindow);
            ImGui::EndMenu();
        }

        ImGui::EndMainMenuBar();
    }

    void RenderLeftClassPanel()
    {
        ImGui::BeginChild("left_panel", ImVec2(520, 0), true);
        ImGui::Text("%s  Dump", ICON_FA_FILE_CODE);
        ImGui::Separator();

        if (g_app.dumpLoaded)
        {
            ImGui::Text("File: %s", g_app.dump.name.c_str());
            ImGui::Text("Classes: %zu", g_app.dump.classes.size());
            if (g_app.dump.expectedClassCount > 0)
                ImGui::Text("Dump classCount: %d", g_app.dump.expectedClassCount);
            if (g_app.dump.namespaceCount > 0)
                ImGui::Text("Namespaces: %zu", g_app.dump.namespaceCount);
            if (!g_app.dump.backend.empty())
                ImGui::Text("Backend: %s", g_app.dump.backend.c_str());
            if (!g_app.dump.moduleName.empty())
                ImGui::Text("Module: %s", g_app.dump.moduleName.c_str());
            if (!g_app.dump.resolutionMode.empty())
                ImGui::Text("Mode: %s", g_app.dump.resolutionMode.c_str());
            if (!g_app.dump.createdBy.empty())
                ImGui::Text("Generator: %s", g_app.dump.createdBy.c_str());
        }
        else
        {
            TextDim("No dump loaded yet.");
        }

        if (ImGui::Button(ICON_FA_FOLDER_OPEN "  Open dump", ImVec2(-1, 0)))
        {
            const std::string path = OpenJsonFileDialog();
            if (!path.empty())
                LoadDumpJson(path);
        }

        ImGui::Spacing();
        ImGui::Text("%s  Search all", ICON_FA_SEARCH);
        ImGui::SetNextItemWidth(-1);
        ImGui::InputTextWithHint(
            "##search",
            "class, field, method, offset...",
            g_app.search,
            IM_ARRAYSIZE(g_app.search));
        ImGui::Spacing();

        if (!g_app.dumpLoaded)
        {
            ImGui::EndChild();
            return;
        }

        if (ImGui::BeginTable(
            "classes_table",
            1,
            ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV |
                ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable,
            ImVec2(0, -1)))
        {
            ImGui::TableSetupColumn("Class", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableHeadersRow();

            const std::string query = g_app.search;
            for (int index = 0; index < static_cast<int>(g_app.dump.classes.size()); ++index)
            {
                const ClassInfo& cls = g_app.dump.classes[index];
                if (!ClassMatchesSearch(cls, query))
                    continue;

                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                const bool selected = g_app.selectedClass == index;
                const std::string label = cls.fullName + "##class_" + std::to_string(index);
                if (ImGui::Selectable(label.c_str(), selected, ImGuiSelectableFlags_SpanAllColumns))
                    g_app.selectedClass = index;
            }

            ImGui::EndTable();
        }

        ImGui::EndChild();
    }

    void RenderClassHeader(const ClassInfo& cls)
    {
        ImGui::Text("Class");
        ImGui::SameLine();
        ImGui::TextColored(
            ImVec4(
                g_app.config.accent[0],
                g_app.config.accent[1],
                g_app.config.accent[2],
                1.0f),
            "%s",
            cls.fullName.c_str());

        ImGui::Text("Namespace: %s", cls.namespaceName.empty() ? "<global>" : cls.namespaceName.c_str());
        ImGui::Text("Fields: %zu   Methods: %zu", cls.fields.size(), cls.methods.size());
        if (cls.typeIndex >= 0)
            ImGui::Text("Type index: %d", cls.typeIndex);
        if (!cls.classPtr.empty())
            ImGui::Text("Class ptr: %s", cls.classPtr.c_str());

        const bool favorite = g_app.profile.favoriteClasses.count(cls.fullName) > 0;
        if (ImGui::Button(favorite
            ? ICON_FA_STAR "  Unfavourite class"
            : ICON_FA_STAR "  Favourite class"))
        {
            ToggleFavoriteClass(cls);
        }

        ImGui::SameLine();
        if (ImGui::Button(ICON_FA_CODE "  Copy class name"))
        {
            ImGui::SetClipboardText(cls.fullName.c_str());
            g_app.statusText = "Class name copied.";
        }

        ImGui::Separator();
    }

    void RenderFieldsTab(const ClassInfo& cls)
    {
        if (!ImGui::BeginTable(
            "fields_table",
            5,
            ImGuiTableFlags_RowBg | ImGuiTableFlags_Borders |
                ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY,
            ImVec2(0, 0)))
        {
            return;
        }

        ImGui::TableSetupColumn("Fav", ImGuiTableColumnFlags_WidthFixed, 44.0f);
        ImGui::TableSetupColumn("Offset", ImGuiTableColumnFlags_WidthFixed, 90.0f);
        ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch, 0.45f);
        ImGui::TableSetupColumn("Type", ImGuiTableColumnFlags_WidthStretch, 0.35f);
        ImGui::TableSetupColumn("Flags", ImGuiTableColumnFlags_WidthFixed, 80.0f);
        ImGui::TableHeadersRow();

        const std::string query = g_app.search;
        for (int index = 0; index < static_cast<int>(cls.fields.size()); ++index)
        {
            const FieldInfo& field = cls.fields[index];
            if (!query.empty() &&
                !FileUtils::ContainsInsensitive(field.name, query) &&
                !FileUtils::ContainsInsensitive(field.type, query) &&
                !FileUtils::ContainsInsensitive(field.offset, query) &&
                !FileUtils::ContainsInsensitive(cls.fullName, query))
            {
                continue;
            }

            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            const bool favorite = g_app.profile.favoriteFields.count(FileUtils::FieldKey(cls, field)) > 0;
            const std::string favoriteButton =
                std::string(favorite ? ICON_FA_STAR : "+") + "##fieldfav_" + std::to_string(index);
            if (ImGui::SmallButton(favoriteButton.c_str()))
                ToggleFavoriteField(cls, field);

            ImGui::TableSetColumnIndex(1);
            ImGui::TextUnformatted(field.offset.empty() ? "-" : field.offset.c_str());
            ImGui::TableSetColumnIndex(2);
            ImGui::TextUnformatted(field.name.c_str());
            ImGui::TableSetColumnIndex(3);
            ImGui::TextUnformatted(field.type.empty() ? "unknown" : field.type.c_str());
            ImGui::TableSetColumnIndex(4);
            ImGui::TextUnformatted(field.isStatic ? "static" : "");
        }

        ImGui::EndTable();
    }

    void RenderMethodsTab(const ClassInfo& cls)
    {
        if (!ImGui::BeginTable(
            "methods_table",
            4,
            ImGuiTableFlags_RowBg | ImGuiTableFlags_Borders |
                ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY,
            ImVec2(0, 0)))
        {
            return;
        }

        ImGui::TableSetupColumn("Address", ImGuiTableColumnFlags_WidthFixed, 110.0f);
        ImGui::TableSetupColumn("Return", ImGuiTableColumnFlags_WidthStretch, 0.25f);
        ImGui::TableSetupColumn("Signature", ImGuiTableColumnFlags_WidthStretch, 0.65f);
        ImGui::TableSetupColumn("Flags", ImGuiTableColumnFlags_WidthFixed, 80.0f);
        ImGui::TableHeadersRow();

        const std::string query = g_app.search;
        for (const MethodInfo& method : cls.methods)
        {
            if (!query.empty() &&
                !FileUtils::ContainsInsensitive(method.name, query) &&
                !FileUtils::ContainsInsensitive(method.returnType, query) &&
                !FileUtils::ContainsInsensitive(method.signature, query) &&
                !FileUtils::ContainsInsensitive(method.address, query) &&
                !FileUtils::ContainsInsensitive(cls.fullName, query))
            {
                continue;
            }

            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::TextUnformatted(method.address.empty() ? "-" : method.address.c_str());
            ImGui::TableSetColumnIndex(1);
            ImGui::TextUnformatted(method.returnType.empty() ? "unknown" : method.returnType.c_str());
            ImGui::TableSetColumnIndex(2);
            ImGui::TextUnformatted(method.signature.c_str());
            ImGui::TableSetColumnIndex(3);
            ImGui::TextUnformatted(method.isStatic ? "static" : "");
        }

        ImGui::EndTable();
    }

    void RenderProfileTab()
    {
        ImGui::Text("Profile name");
        ImGui::SetNextItemWidth(280.0f);
        ImGui::InputText("##profile_name", g_app.profileName, IM_ARRAYSIZE(g_app.profileName));

        ImGui::SameLine();
        if (ImGui::Button(ICON_FA_SAVE "  Save profile"))
            SaveProfile(g_app.config.activeProfilePath);
        ImGui::SameLine();
        if (ImGui::Button(ICON_FA_FILE_EXPORT "  Export sdk.h"))
            ExportSdkToFile();
        ImGui::SameLine();
        if (ImGui::Button(ICON_FA_CODE "  Copy SDK"))
        {
            g_app.generatedSdk = BuildSdkHeader();
            ImGui::SetClipboardText(g_app.generatedSdk.c_str());
            g_app.statusText = "Generated SDK copied to clipboard.";
        }

        ImGui::Separator();
        ImGui::Text("Favourite classes: %zu", g_app.profile.favoriteClasses.size());
        ImGui::Text("Favourite fields: %zu", g_app.profile.favoriteFields.size());

        if (ImGui::BeginChild("profile_favourites", ImVec2(0, 180), true))
        {
            TextDim("Classes");
            for (const std::string& item : g_app.profile.favoriteClasses)
                ImGui::BulletText("%s", item.c_str());

            ImGui::Spacing();
            TextDim("Fields");
            for (const std::string& item : g_app.profile.favoriteFields)
                ImGui::BulletText("%s", item.c_str());
        }
        ImGui::EndChild();

        ImGui::Spacing();
        TextDim("SDK preview");
        if (g_app.generatedSdk.empty())
            g_app.generatedSdk = BuildSdkHeader();

        ImGui::InputTextMultiline(
            "##sdk_preview",
            g_app.generatedSdk.data(),
            g_app.generatedSdk.size() + 1,
            ImVec2(-1, -1),
            ImGuiInputTextFlags_ReadOnly);
    }

    void RenderRightInspectorPanel()
    {
        ImGui::SameLine();
        ImGui::BeginChild("right_panel", ImVec2(0, 0), true);

        if (!g_app.dumpLoaded)
        {
            ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 10.0f);
            ImGui::Text("%s  Welcome", ICON_FA_INFO);
            ImGui::Separator();
            ImGui::TextWrapped(
                "Open a JSON dump to enter inspect mode. It only loads exported dump data "
                "from MeatyDumper, builds favourite profiles, and generates sdk.h output "
                "from those favourites.");
            ImGui::Spacing();
            if (ImGui::Button(ICON_FA_FOLDER_OPEN "  Open dump JSON", ImVec2(220, 34)))
            {
                const std::string path = OpenJsonFileDialog();
                if (!path.empty())
                    LoadDumpJson(path);
            }
            ImGui::EndChild();
            return;
        }

        if (g_app.selectedClass < 0 ||
            g_app.selectedClass >= static_cast<int>(g_app.dump.classes.size()))
        {
            TextDim("Select a class from the left panel.");
            ImGui::EndChild();
            return;
        }

        const ClassInfo& cls = g_app.dump.classes[g_app.selectedClass];
        RenderClassHeader(cls);

        if (ImGui::BeginTabBar("inspector_tabs"))
        {
            if (ImGui::BeginTabItem("Fields"))
            {
                RenderFieldsTab(cls);
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Methods"))
            {
                RenderMethodsTab(cls);
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Profile / Export"))
            {
                RenderProfileTab();
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }

        ImGui::EndChild();
    }

    void RenderDumpWindow()
    {
        if (!g_app.showDumpWindow)
            return;

        const DumpJobSnapshot job = GetDumpJobSnapshot();
        ImGui::SetNextWindowSize(ImVec2(520.0f, 600.0f), ImGuiCond_FirstUseEver);
        if (!ImGui::Begin(
            ICON_FA_BOLT "  Run Dumper",
            &g_app.showDumpWindow,
            ImGuiWindowFlags_AlwaysAutoResize))
        {
            ImGui::End();
            return;
        }

        ImGui::TextUnformatted("Create IL2CPP metadata JSON dump");
        ImGui::Separator();
        ImGui::TextUnformatted("Output");
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::InputText("##dump_filename", g_app.dumpFilename, sizeof(g_app.dumpFilename));
        ImGui::TextDisabled("Saved to: data/dumps/%s", g_app.dumpFilename);

        ImGui::Spacing();
        ImGui::TextUnformatted("Dump content");
        ImGui::Checkbox("Fields", &g_app.dumpFields);
        ImGui::SameLine();
        ImGui::Checkbox("Methods", &g_app.dumpMethods);
        ImGui::SameLine();
        ImGui::Checkbox("Field types", &g_app.dumpFieldTypes);

        ImGui::Spacing();
        ImGui::TextUnformatted("Optional filters");
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::InputTextWithHint(
            "##namespace_filter",
            "Namespace filter, blank = all namespaces",
            g_app.dumpNamespaceFilter,
            sizeof(g_app.dumpNamespaceFilter));
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::InputTextWithHint(
            "##class_filter",
            "Class name contains, blank = all classes",
            g_app.dumpClassFilter,
            sizeof(g_app.dumpClassFilter));

        ImGui::Spacing();
        ImGui::Separator();
        if (!job.running)
        {
            if (ImGui::Button(ICON_FA_BOLT "  Run dump", ImVec2(150.0f, 0.0f)))
            {
                DumpRequest request;
                request.outputPath = BuildDumpOutputPath(g_app.dumpFilename);
                request.dumpFields = g_app.dumpFields;
                request.dumpMethods = g_app.dumpMethods;
                request.dumpFieldTypes = g_app.dumpFieldTypes;
                request.namespaceFilter = g_app.dumpNamespaceFilter;
                request.classNameFilter = g_app.dumpClassFilter;
                StartDumpWorker(request);
                g_app.statusText = "Dumper started.";
            }

            ImGui::SameLine();
            ImGui::TextDisabled("Ready");
        }
        else
        {
            ImGui::Text("%s", job.stage.c_str());
            const std::string progressLabel =
                std::to_string(static_cast<int>(job.progress * 100.0f)) + "%";
            ImGui::ProgressBar(job.progress, ImVec2(-1.0f, 0.0f), progressLabel.c_str());
            ImGui::TextDisabled("The window remains responsive while the dump runs.");
        }

        if (!job.running && job.succeeded)
        {
            ImGui::Spacing();
            ImGui::TextColored(
                ImVec4(0.35f, 0.85f, 0.45f, 1.0f),
                "%s  Dump completed and loaded into the inspector.",
                ICON_FA_CHECK);
        }

        if (!job.error.empty())
        {
            ImGui::Spacing();
            ImGui::TextColored(
                ImVec4(0.95f, 0.35f, 0.35f, 1.0f),
                "%s  %s",
                ICON_FA_XMARK,
                job.error.c_str());
        }

        ImGui::End();
    }

    void RenderConfigWindow()
    {
        if (!g_app.showConfigWindow)
            return;

        ImGui::Begin("Settings", &g_app.showConfigWindow, ImGuiWindowFlags_AlwaysAutoResize);
        ImGui::Text("Theme");
        if (ImGui::ColorEdit4("Accent", g_app.config.accent))
            ApplyTheme();

        ImGui::Separator();
        ImGui::Text("Paths");
        ImGui::TextWrapped("Config: gui_config.json");
        ImGui::TextWrapped("Profile: %s", g_app.config.activeProfilePath.c_str());
        ImGui::TextWrapped(
            "Last dump: %s",
            g_app.config.lastDumpPath.empty() ? "None" : g_app.config.lastDumpPath.c_str());

        if (ImGui::Button(ICON_FA_SAVE "  Save config"))
        {
            SaveConfig();
            g_app.statusText = "Config saved.";
        }

        ImGui::End();
    }
}

void SetUiOwnerWindow(HWND window)
{
    g_ownerWindow = window;
}

void ApplyTheme()
{
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 8.0f;
    style.ChildRounding = 7.0f;
    style.FrameRounding = 5.0f;
    style.PopupRounding = 7.0f;
    style.ScrollbarRounding = 8.0f;
    style.GrabRounding = 5.0f;
    style.TabRounding = 6.0f;
    style.WindowBorderSize = 1.0f;
    style.FrameBorderSize = 0.0f;
    style.WindowPadding = ImVec2(12, 12);
    style.FramePadding = ImVec2(8, 5);
    style.ItemSpacing = ImVec2(8, 7);

    ImVec4* colors = style.Colors;
    const ImVec4 background = ImVec4(0.030f, 0.035f, 0.040f, 1.00f);
    const ImVec4 panel = ImVec4(0.055f, 0.060f, 0.070f, 1.00f);
    const ImVec4 control = ImVec4(0.085f, 0.090f, 0.105f, 1.00f);
    const ImVec4 border = ImVec4(0.180f, 0.190f, 0.210f, 1.00f);
    const ImVec4 text = ImVec4(0.910f, 0.930f, 0.950f, 1.00f);
    const ImVec4 dim = ImVec4(0.540f, 0.570f, 0.610f, 1.00f);
    const ImVec4 accent = ImVec4(
        g_app.config.accent[0],
        g_app.config.accent[1],
        g_app.config.accent[2],
        g_app.config.accent[3]);
    const ImVec4 accentHover = ImVec4(
        std::min(accent.x + 0.08f, 1.0f),
        std::min(accent.y + 0.08f, 1.0f),
        std::min(accent.z + 0.08f, 1.0f),
        1.0f);

    colors[ImGuiCol_Text] = text;
    colors[ImGuiCol_TextDisabled] = dim;
    colors[ImGuiCol_WindowBg] = background;
    colors[ImGuiCol_ChildBg] = panel;
    colors[ImGuiCol_PopupBg] = panel;
    colors[ImGuiCol_Border] = border;
    colors[ImGuiCol_FrameBg] = control;
    colors[ImGuiCol_FrameBgHovered] = ImVec4(0.120f, 0.130f, 0.150f, 1.0f);
    colors[ImGuiCol_FrameBgActive] = ImVec4(0.150f, 0.160f, 0.180f, 1.0f);
    colors[ImGuiCol_TitleBg] = panel;
    colors[ImGuiCol_TitleBgActive] = control;
    colors[ImGuiCol_MenuBarBg] = panel;
    colors[ImGuiCol_ScrollbarBg] = background;
    colors[ImGuiCol_ScrollbarGrab] = control;
    colors[ImGuiCol_ScrollbarGrabHovered] = ImVec4(0.160f, 0.170f, 0.190f, 1.0f);
    colors[ImGuiCol_CheckMark] = accent;
    colors[ImGuiCol_SliderGrab] = accent;
    colors[ImGuiCol_SliderGrabActive] = accentHover;
    colors[ImGuiCol_Button] = ImVec4(0.100f, 0.110f, 0.125f, 1.0f);
    colors[ImGuiCol_ButtonHovered] = ImVec4(0.145f, 0.155f, 0.175f, 1.0f);
    colors[ImGuiCol_ButtonActive] = accent;
    colors[ImGuiCol_Header] = ImVec4(accent.x, accent.y, accent.z, 0.20f);
    colors[ImGuiCol_HeaderHovered] = ImVec4(accent.x, accent.y, accent.z, 0.30f);
    colors[ImGuiCol_HeaderActive] = ImVec4(accent.x, accent.y, accent.z, 0.45f);
    colors[ImGuiCol_Separator] = border;
    colors[ImGuiCol_ResizeGrip] = ImVec4(accent.x, accent.y, accent.z, 0.25f);
    colors[ImGuiCol_ResizeGripHovered] = ImVec4(accent.x, accent.y, accent.z, 0.45f);
    colors[ImGuiCol_Tab] = control;
    colors[ImGuiCol_TabHovered] = ImVec4(accent.x, accent.y, accent.z, 0.35f);
    colors[ImGuiCol_TabActive] = ImVec4(accent.x, accent.y, accent.z, 0.28f);
    colors[ImGuiCol_TableHeaderBg] = control;
    colors[ImGuiCol_TableBorderStrong] = border;
    colors[ImGuiCol_TableBorderLight] = ImVec4(0.120f, 0.130f, 0.150f, 1.0f);
    colors[ImGuiCol_TableRowBg] = ImVec4(0, 0, 0, 0);
    colors[ImGuiCol_TableRowBgAlt] = ImVec4(1, 1, 1, 0.025f);
}

void LoadFonts()
{
    ImGuiIO& inputOutput = ImGui::GetIO();
    inputOutput.Fonts->AddFontDefault();

    const char* fontPath = "assets/fonts/fa-solid-900.ttf";
    if (!fs::exists(fontPath))
    {
        g_app.statusText = "FontAwesome font not found. Put fa-solid-900.ttf in assets/fonts/.";
        return;
    }

    static const ImWchar iconRanges[] = { ICON_MIN_FA, ICON_MAX_FA, 0 };
    ImFontConfig iconConfig;
    iconConfig.MergeMode = true;
    iconConfig.PixelSnapH = true;
    iconConfig.GlyphMinAdvanceX = 13.0f;
    inputOutput.Fonts->AddFontFromFileTTF(fontPath, 13.0f, &iconConfig, iconRanges);
}

void RenderLoadingScreen()
{
    const std::uint64_t elapsed = GetTickCount64() - g_app.loadingStartMs;
    if (elapsed > 900)
        g_app.loadingComplete = true;

    ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::SetNextWindowSize(viewport->WorkSize);

    const ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoDecoration |
        ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoSavedSettings;
    ImGui::Begin("Loading", nullptr, flags);

    const ImVec2 center(
        viewport->WorkPos.x + viewport->WorkSize.x * 0.5f,
        viewport->WorkPos.y + viewport->WorkSize.y * 0.5f);
    ImGui::SetCursorScreenPos(ImVec2(center.x - 170.0f, center.y - 60.0f));
    ImGui::BeginChild("loading_card", ImVec2(340, 120), true);
    ImGui::Text("%s  MeatyDumper", ICON_FA_BOLT);
    ImGui::Separator();

    const float progress = std::min(1.0f, static_cast<float>(elapsed) / 900.0f);
    const char* phase = progress < 0.35f
        ? "Loading app..."
        : progress < 0.70f ? "Loading config/profile..." : "Preparing inspector...";
    ImGui::TextUnformatted(phase);
    ImGui::ProgressBar(progress, ImVec2(-1.0f, 0.0f));
    TextDim("Dump browser starting...");
    ImGui::EndChild();
    ImGui::End();
}

void RenderMainUi()
{
    RenderTopMenu();
    ConsumeCompletedDump();

    ImGuiViewport* viewport = ImGui::GetMainViewport();
    const float menuOffset = ImGui::GetFrameHeight();
    const float statusHeight = 32.0f;

    ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x, viewport->WorkPos.y + menuOffset));
    ImGui::SetNextWindowSize(ImVec2(
        viewport->WorkSize.x,
        viewport->WorkSize.y - menuOffset - statusHeight));

    const ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoDecoration |
        ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoBringToFrontOnFocus;
    ImGui::Begin("Main", nullptr, flags);
    RenderLeftClassPanel();
    RenderRightInspectorPanel();
    ImGui::End();

    ImGui::SetNextWindowPos(ImVec2(
        viewport->WorkPos.x,
        viewport->WorkPos.y + viewport->WorkSize.y - statusHeight));
    ImGui::SetNextWindowSize(ImVec2(viewport->WorkSize.x, statusHeight));
    ImGui::Begin(
        "StatusBar",
        nullptr,
        ImGuiWindowFlags_NoDecoration |
            ImGuiWindowFlags_NoMove |
            ImGuiWindowFlags_NoSavedSettings);
    ImGui::Text("%s", g_app.statusText.c_str());
    ImGui::End();

    RenderConfigWindow();
    RenderDumpWindow();
}
