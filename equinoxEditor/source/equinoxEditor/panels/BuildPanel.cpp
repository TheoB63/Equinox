#include "eqnepch.h"
#include "equinoxEditor/panels/BuildPanel.h"

#include "equinox/platform/FileDialog.h"
#include "equinox/resources/AssetDatabase.h"
#include "equinox/resources/FileSystem.h"

#include <imgui.h>
#include <nlohmann/json.hpp>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#endif

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <unordered_map>
#include <unordered_set>

namespace Equinox
{
    namespace
    {
        std::wstring Quote(const std::wstring& value)
        {
            // Escape Windows command-line quoting rules so paths containing
            // spaces, quotes, or a trailing separator stay a single argument.
            std::wstring quoted = L"\"";
            size_t backslashes = 0;
            for (wchar_t ch : value)
            {
                if (ch == L'\\')
                {
                    ++backslashes;
                    continue;
                }
                if (ch == L'"')
                {
                    quoted.append(backslashes * 2 + 1, L'\\');
                    quoted += L'"';
                    backslashes = 0;
                    continue;
                }
                quoted.append(backslashes, L'\\');
                backslashes = 0;
                quoted += ch;
            }
            quoted.append(backslashes * 2, L'\\');
            quoted += L'"';
            return quoted;
        }

        std::string SanitizeBuildName(const std::string& input)
        {
            std::string safe;
            safe.reserve(input.size());
            for (unsigned char ch : input)
            {
                const bool asciiAlphaNumeric = (ch >= 'A' && ch <= 'Z') ||
                    (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9');
                safe.push_back(asciiAlphaNumeric || ch == '_' || ch == '-' ? static_cast<char>(ch) : '_');
            }
            while (!safe.empty() && safe.front() == '_') safe.erase(safe.begin());
            while (!safe.empty() && safe.back() == '_') safe.pop_back();
            return safe.empty() ? "EquinoxGame" : safe;
        }

        std::filesystem::path FindWorkspaceRoot()
        {
            namespace fs = std::filesystem;
            std::vector<fs::path> roots = { FileSystem::EnginePath(), FileSystem::ProjectPath() };
            std::unordered_set<std::string> visited;

            for (fs::path root : roots)
            {
                root = fs::absolute(root).lexically_normal();
                for (int depth = 0; depth < 10 && !root.empty(); ++depth)
                {
                    const std::string key = root.generic_string();
                    if (!visited.insert(key).second)
                        break;

                    if (fs::is_regular_file(root / "scripts" / "build" / "BuildGame.ps1") &&
                        fs::is_regular_file(root / "premake5.lua"))
                        return root;

                    const fs::path parent = root.parent_path();
                    if (parent == root) break;
                    root = parent;
                }
            }
            return {};
        }

        void WriteProgressSnapshot(const std::filesystem::path& path, int percent, const std::string& stage)
        {
            nlohmann::json snapshot = { { "percent", percent }, { "stage", stage } };
            std::ofstream output(path, std::ios::trunc);
            if (output.is_open())
                output << snapshot.dump(2);
        }

        int ReadProgressPercent(const std::filesystem::path& path)
        {
            try
            {
                std::ifstream input(path);
                return nlohmann::json::parse(input).value("percent", 0);
            }
            catch (...) { return 0; }
        }

#ifdef _WIN32
        std::filesystem::path FindWindowsPowerShell(DWORD& outError)
        {
            std::wstring systemDirectory(32768, L'\0');
            const UINT length = GetSystemDirectoryW(systemDirectory.data(),
                static_cast<UINT>(systemDirectory.size()));
            if (length == 0 || length >= systemDirectory.size())
            {
                outError = GetLastError();
                if (outError == ERROR_SUCCESS) outError = ERROR_INSUFFICIENT_BUFFER;
                return {};
            }
            systemDirectory.resize(length);
            const auto executable = std::filesystem::path(systemDirectory) /
                L"WindowsPowerShell" / L"v1.0" / L"powershell.exe";
            const DWORD attributes = GetFileAttributesW(executable.c_str());
            if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_DIRECTORY))
            {
                outError = GetLastError();
                if (outError == ERROR_SUCCESS) outError = ERROR_FILE_NOT_FOUND;
                return {};
            }
            outError = ERROR_SUCCESS;
            return executable;
        }

        bool RunPowerShell(const std::filesystem::path& executablePath,
                           const std::wstring& commandLine,
                           const std::filesystem::path& workingDirectory,
                           const std::filesystem::path& logPath,
                           const std::filesystem::path& progressPath,
                           DWORD& outExitCode,
                           DWORD& outWin32Error,
                           std::atomic<std::uint32_t>& outProcessId,
                           bool& outStartupTimeout)
        {
            SECURITY_ATTRIBUTES security{};
            security.nLength = sizeof(security);
            security.bInheritHandle = TRUE;
            HANDLE logFile = CreateFileW(logPath.c_str(), FILE_APPEND_DATA,
                FILE_SHARE_READ | FILE_SHARE_WRITE, &security, OPEN_EXISTING,
                FILE_ATTRIBUTE_NORMAL, nullptr);
            if (logFile == INVALID_HANDLE_VALUE)
            {
                outWin32Error = GetLastError();
                return false;
            }

            HANDLE nullInput = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                &security, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            STARTUPINFOW startup{};
            startup.cb = sizeof(startup);
            startup.dwFlags = STARTF_USESHOWWINDOW | STARTF_USESTDHANDLES;
            startup.wShowWindow = SW_HIDE;
            startup.hStdInput = nullInput != INVALID_HANDLE_VALUE ? nullInput : GetStdHandle(STD_INPUT_HANDLE);
            startup.hStdOutput = logFile;
            startup.hStdError = logFile;

            PROCESS_INFORMATION process{};
            std::vector<wchar_t> mutableCommand(commandLine.begin(), commandLine.end());
            mutableCommand.push_back(L'\0');
            const BOOL launched = CreateProcessW(executablePath.c_str(), mutableCommand.data(), nullptr, nullptr,
                TRUE, CREATE_NO_WINDOW, nullptr, workingDirectory.c_str(), &startup, &process);
            const DWORD createError = launched ? ERROR_SUCCESS : GetLastError();
            CloseHandle(logFile);
            if (nullInput != INVALID_HANDLE_VALUE)
                CloseHandle(nullInput);
            if (!launched)
            {
                outWin32Error = createError;
                return false;
            }

            outProcessId.store(process.dwProcessId);
            const auto startupDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(45);
            bool scriptHandshake = false;
            for (;;)
            {
                const DWORD waitResult = WaitForSingleObject(process.hProcess, 250);
                if (waitResult == WAIT_OBJECT_0)
                    break;
                if (waitResult == WAIT_FAILED)
                {
                    outWin32Error = GetLastError();
                    TerminateProcess(process.hProcess, outWin32Error);
                    WaitForSingleObject(process.hProcess, 5000);
                    outExitCode = 1;
                    break;
                }

                if (!scriptHandshake && ReadProgressPercent(progressPath) >= 1)
                    scriptHandshake = true;
                if (!scriptHandshake && std::chrono::steady_clock::now() >= startupDeadline)
                {
                    outStartupTimeout = true;
                    TerminateProcess(process.hProcess, ERROR_TIMEOUT);
                    WaitForSingleObject(process.hProcess, 5000);
                    outExitCode = ERROR_TIMEOUT;
                    break;
                }
            }

            if (outExitCode != ERROR_TIMEOUT && !GetExitCodeProcess(process.hProcess, &outExitCode))
            {
                outWin32Error = GetLastError();
                outExitCode = 1;
            }
            CloseHandle(process.hThread);
            CloseHandle(process.hProcess);
            outProcessId.store(0);
            return true;
        }
#endif
    }

    BuildPanel::~BuildPanel()
    {
        if (m_BuildThread.joinable())
            m_BuildThread.join();
    }

    void BuildPanel::SetStatus(std::string status)
    {
        std::lock_guard<std::mutex> lock(m_StatusMutex);
        m_Status = std::move(status);
    }

    void BuildPanel::PollBuildOutput()
    {
        const auto now = std::chrono::steady_clock::now();
        if (m_LastPoll.time_since_epoch().count() != 0 &&
            now - m_LastPoll < std::chrono::milliseconds(250))
            return;
        m_LastPoll = now;

        if (!m_ProgressPath.empty() && std::filesystem::is_regular_file(m_ProgressPath))
        {
            try
            {
                std::ifstream input(m_ProgressPath);
                const auto snapshot = nlohmann::json::parse(input);
                const int percent = snapshot.value("percent", 0);
                m_Progress = std::clamp(percent / 100.0f, 0.0f, 1.0f);
                m_ProgressStage = snapshot.value("stage", std::string("Working..."));
                if (m_ProgressStage != m_LastRecordedStage)
                {
                    m_ProgressHistory += "[" + std::to_string(percent) + "%] " + m_ProgressStage + "\n";
                    m_LastRecordedStage = m_ProgressStage;
                }
            }
            catch (...) { /* A concurrent progress-file write will be retried next poll. */ }
        }

        if (!m_LogPath.empty() && std::filesystem::is_regular_file(m_LogPath))
        {
            std::error_code ec;
            const auto size = std::filesystem::file_size(m_LogPath, ec);
            if (!ec)
            {
                constexpr std::uintmax_t kLogTailBytes = 24 * 1024;
                const auto start = size > kLogTailBytes ? size - kLogTailBytes : 0;
                std::ifstream input(m_LogPath, std::ios::binary);
                input.seekg(static_cast<std::streamoff>(start), std::ios::beg);
                std::string latest(static_cast<size_t>(size - start), '\0');
                if (!latest.empty())
                    input.read(latest.data(), static_cast<std::streamsize>(latest.size()));
                if (latest != m_LogPreview)
                {
                    m_LogPreview = std::move(latest);
                    m_LastLogUpdate = now;
                }
            }
        }
    }

    void BuildPanel::LoadSettings()
    {
        if (!FileSystem::HasProject())
            return;

        const auto projectRoot = FileSystem::ProjectPath();
        const std::string defaultOutput = (projectRoot / "Builds").string();
        const std::string defaultBuildName = projectRoot.filename().string().empty()
            ? "EquinoxGame" : projectRoot.filename().string();
        std::memset(m_BuildName.data(), 0, m_BuildName.size());
        std::strncpy(m_BuildName.data(), defaultBuildName.c_str(), m_BuildName.size() - 1);
        std::memset(m_OutputDirectory.data(), 0, m_OutputDirectory.size());
        std::strncpy(m_OutputDirectory.data(), defaultOutput.c_str(), m_OutputDirectory.size() - 1);
        m_IncludeTracy = false;
        m_ShowFPS = false;
        m_Scenes.clear();

        const auto settingsPath = projectRoot / "Library" / "BuildSettings.json";
        if (!std::filesystem::is_regular_file(settingsPath))
            return;

        try
        {
            std::ifstream input(settingsPath);
            const auto settings = nlohmann::json::parse(input);
            const std::string output = settings.value("outputDirectory", defaultOutput);
            const std::string buildName = settings.value("buildName", defaultBuildName);
            std::memset(m_BuildName.data(), 0, m_BuildName.size());
            std::strncpy(m_BuildName.data(), buildName.c_str(), m_BuildName.size() - 1);
            std::memset(m_OutputDirectory.data(), 0, m_OutputDirectory.size());
            std::strncpy(m_OutputDirectory.data(), output.c_str(), m_OutputDirectory.size() - 1);
            m_IncludeTracy = settings.value("includeTracy", false);
            m_ShowFPS = settings.value("showFPS", false);

            for (const auto& scene : settings.value("scenes", nlohmann::json::array()))
            {
                const std::string path = scene.value("path", std::string{});
                if (path.empty()) continue;
                m_Scenes.push_back({ std::filesystem::u8path(path), path,
                                     scene.value("included", true) });
            }
        }
        catch (const std::exception& e)
        {
            SetStatus(std::string("Could not read BuildSettings.json: ") + e.what());
        }
    }

    void BuildPanel::SaveSettings() const
    {
        if (!FileSystem::HasProject())
            return;

        const auto projectRoot = FileSystem::ProjectPath();
        nlohmann::json settings;
        settings["buildName"] = std::string(m_BuildName.data());
        settings["outputDirectory"] = std::string(m_OutputDirectory.data());
        settings["includeTracy"] = m_IncludeTracy;
        settings["showFPS"] = m_ShowFPS;
        settings["scenes"] = nlohmann::json::array();
        for (const auto& scene : m_Scenes)
            settings["scenes"].push_back({
                { "path", scene.Label },
                { "included", scene.Included }
            });

        std::error_code ec;
        std::filesystem::create_directories(projectRoot / "Library", ec);
        std::ofstream output(projectRoot / "Library" / "BuildSettings.json", std::ios::trunc);
        if (output.is_open())
            output << settings.dump(4);
    }

    void BuildPanel::RefreshSceneOptions()
    {
        if (!FileSystem::HasProject())
            return;

        const auto projectRoot = FileSystem::ProjectPath();
        std::vector<SceneOption> discovered;
        for (const auto& [uuid, metadata] : AssetDatabase::GetRegistry())
        {
            (void)uuid;
            if (metadata.Type != AssetType::Scene || metadata.Path.empty() ||
                !std::filesystem::is_regular_file(metadata.Path))
                continue;

            std::error_code ec;
            auto relative = std::filesystem::relative(metadata.Path, projectRoot, ec);
            if (ec || relative.empty() || relative.is_absolute())
                continue;
            discovered.push_back({ metadata.Path, relative.generic_string(), true });
        }
        std::sort(discovered.begin(), discovered.end(), [](const SceneOption& a, const SceneOption& b)
        {
            return a.Label < b.Label;
        });

        std::unordered_map<std::string, bool> includeByPath;
        for (const auto& oldScene : m_Scenes)
            includeByPath[oldScene.Label] = oldScene.Included;

        std::vector<SceneOption> refreshed;
        std::unordered_set<std::string> added;
        for (auto& oldScene : m_Scenes)
        {
            auto it = std::find_if(discovered.begin(), discovered.end(), [&](const SceneOption& scene)
            {
                return scene.Label == oldScene.Label;
            });
            if (it == discovered.end()) continue;
            oldScene.Path = it->Path;
            refreshed.push_back(oldScene);
            added.insert(oldScene.Label);
        }
        for (auto& scene : discovered)
        {
            if (added.insert(scene.Label).second)
            {
                if (const auto it = includeByPath.find(scene.Label); it != includeByPath.end())
                    scene.Included = it->second;
                refreshed.push_back(std::move(scene));
            }
        }
        m_Scenes = std::move(refreshed);
    }

    void BuildPanel::StartBuild()
    {
#ifdef _WIN32
        if (m_Building.exchange(true))
            return;
        if (m_BuildThread.joinable())
            m_BuildThread.join();

        const auto projectRoot = FileSystem::ProjectPath();
        const auto workspaceRoot = FindWorkspaceRoot();
        if (workspaceRoot.empty())
        {
            m_Building.store(false);
            SetStatus("Cannot locate the Equinox workspace. Expected scripts/build/BuildGame.ps1 beside premake5.lua.");
            return;
        }

        const auto scriptPath = workspaceRoot / "scripts" / "build" / "BuildGame.ps1";
        const auto outputRoot = std::filesystem::absolute(
            std::filesystem::path(m_OutputDirectory.data())).lexically_normal();
        std::vector<std::string> includedScenes;
        for (const auto& scene : m_Scenes)
            if (scene.Included)
                includedScenes.push_back(scene.Label);
        if (includedScenes.empty())
        {
            m_Building.store(false);
            SetStatus("Include at least one scene in the build list.");
            return;
        }

        std::error_code ec;
        std::filesystem::create_directories(outputRoot, ec);
        if (ec)
        {
            m_Building.store(false);
            SetStatus("Could not create output folder: " + outputRoot.string());
            return;
        }

        nlohmann::json buildSettings;
        buildSettings["scenes"] = nlohmann::json::array();
        for (const auto& scenePath : includedScenes)
            buildSettings["scenes"].push_back(scenePath);
        buildSettings["includeTracy"] = m_IncludeTracy;
        buildSettings["showFPS"] = m_ShowFPS;
        const auto settingsPath = outputRoot / ".EquinoxBuildSettings.json";
        {
            std::ofstream settingsFile(settingsPath, std::ios::trunc);
            if (!settingsFile.is_open())
            {
                m_Building.store(false);
                SetStatus("Could not write temporary build settings file: " + settingsPath.string());
                return;
            }
            settingsFile << buildSettings.dump(4);
        }
        SaveSettings();

        const auto logPath = outputRoot / "EquinoxBuild.log";
        const auto progressPath = outputRoot / "EquinoxBuildProgress.json";
        m_LogPath = logPath;
        m_ProgressPath = progressPath;
        m_LogPreview.clear();
        m_ProgressHistory.clear();
        m_LastRecordedStage.clear();
        m_Progress = 0.0f;
        m_ProgressStage = "Starting PowerShell; waiting up to 45 seconds for script handshake";
        m_BuildStartTime = std::chrono::steady_clock::now();
        m_LastLogUpdate = m_BuildStartTime;
        m_LastPoll = {};
        WriteProgressSnapshot(progressPath, 0, m_ProgressStage);
        {
            std::ofstream log(logPath, std::ios::trunc);
            if (!log.is_open())
            {
                m_Building.store(false);
                SetStatus("Could not create the build log: " + logPath.string());
                return;
            }
            log << "Equinox build request started\n"
                << "Workspace: " << workspaceRoot.string() << '\n'
                << "Project: " << projectRoot.string() << '\n'
                << "Build script: " << scriptPath.string() << '\n'
                << "PowerShell: Windows PowerShell, non-interactive\n";
        }

        m_ProcessId.store(0);
        const std::string buildName = SanitizeBuildName(std::string(m_BuildName.data()));
        SetStatus("Launching Windows PowerShell... See the live log below.");

        m_BuildThread = std::thread([this, workspaceRoot, projectRoot, outputRoot, buildName,
                                     scriptPath, settingsPath, logPath, progressPath]()
        {
            DWORD exitCode = 1;
            DWORD win32Error = ERROR_SUCCESS;
            bool startupTimeout = false;
            const auto powershellPath = FindWindowsPowerShell(win32Error);
            bool started = false;
            if (powershellPath.empty())
            {
                std::ofstream log(logPath, std::ios::app);
                if (log.is_open())
                    log << "Could not locate Windows PowerShell at the standard system path. Win32 error "
                        << win32Error << '\n';
            }
            else
            {
                const std::wstring command = Quote(powershellPath.wstring()) +
                    L" -NoLogo -NoProfile -NonInteractive -ExecutionPolicy Bypass -File " +
                    Quote(scriptPath.wstring()) +
                    L" -WorkspaceRoot " + Quote(workspaceRoot.wstring()) +
                    L" -ProjectRoot " + Quote(projectRoot.wstring()) +
                    L" -SettingsFile " + Quote(settingsPath.wstring()) +
                    L" -OutputDirectory " + Quote(outputRoot.wstring()) +
                    L" -BuildName " + Quote(std::filesystem::path(buildName).wstring());
                started = RunPowerShell(powershellPath, command, workspaceRoot, logPath, progressPath,
                                        exitCode, win32Error, m_ProcessId, startupTimeout);
            }
            std::error_code removeError;
            std::filesystem::remove(settingsPath, removeError);
            if (startupTimeout)
            {
                const std::string error = "PowerShell did not report script startup within 45 seconds; the process was stopped.";
                WriteProgressSnapshot(progressPath, 0, error);
                std::ofstream log(logPath, std::ios::app);
                if (log.is_open()) log << error << '\n';
                SetStatus(error + " Full log: " + logPath.string());
            }
            else if (started && exitCode == 0)
            {
                WriteProgressSnapshot(progressPath, 100, "Build complete");
                SetStatus("Build succeeded: " + (outputRoot / buildName).string());
            }
            else if (!started)
            {
                const std::string error = "Could not start PowerShell or open its log (Win32 error " + std::to_string(win32Error) + ").";
                WriteProgressSnapshot(progressPath, 0, error);
                std::ofstream log(logPath, std::ios::app);
                if (log.is_open()) log << error << '\n';
                SetStatus(error + " Full log: " + logPath.string());
            }
            else
            {
                const std::string error = "PowerShell/build exited with code " + std::to_string(exitCode) + ".";
                WriteProgressSnapshot(progressPath, ReadProgressPercent(progressPath), error);
                std::ofstream log(logPath, std::ios::app);
                if (log.is_open()) log << error << '\n';
                SetStatus(error + " Full log: " + logPath.string());
            }
            m_Building.store(false);
        });
#else
        SetStatus("The first export target is Windows x64; this editor build cannot create it on this OS.");
#endif
    }

    void BuildPanel::OnRender()
    {
        if (!m_Open)
            return;

        PollBuildOutput();

        if (FileSystem::HasProject())
        {
            const auto projectRoot = FileSystem::ProjectPath();
            if (projectRoot != m_CachedProjectRoot)
            {
                m_CachedProjectRoot = projectRoot;
                m_LogPath.clear();
                m_ProgressPath.clear();
                m_LogPreview.clear();
                m_ProgressHistory.clear();
                m_LastRecordedStage.clear();
                m_Progress = 0.0f;
                m_ProgressStage = "Idle";
                LoadSettings();
            }
            RefreshSceneOptions();
        }

        const bool building = m_Building.load();
        if (!m_WindowSizeInitialized)
        {
            ImGui::SetNextWindowSize(ImVec2(760.0f, building ? 930.0f : 640.0f), ImGuiCond_FirstUseEver);
            m_WindowSizeInitialized = true;
        }
        else if (building != m_LastRenderedBuilding)
        {
            // Grow for the live monitor, then return to the compact profile view.
            ImGui::SetNextWindowSize(ImVec2(760.0f, building ? 930.0f : 640.0f), ImGuiCond_Always);
        }
        m_LastRenderedBuilding = building;

        if (!ImGui::Begin("Build Profiles", &m_Open))
        {
            ImGui::End();
            return;
        }

        // Platform / build-target summary (Unity Build Profiles-style header).
        ImGui::TextUnformatted("BUILD TARGET");
        ImGui::SameLine();
        ImGui::TextDisabled("Windows x64");
        ImGui::SameLine();
        ImGui::TextDisabled("| Vulkan | Dist");
        ImGui::Separator();

        if (!FileSystem::HasProject())
        {
            ImGui::Spacing();
            ImGui::TextWrapped("Open an Equinox project to configure a standalone Windows game build.");
        }
        else
        {
            ImGui::TextUnformatted("Scenes in Build");
            ImGui::TextDisabled("Check scenes to include them. The first checked scene is the startup scene; use the arrows to reorder.");
            ImGui::Spacing();

            int moveFrom = -1;
            int moveTo = -1;
            if (ImGui::BeginChild("##BuildSceneList", ImVec2(0.0f, 200.0f), true))
            {
                if (ImGui::BeginTable("##BuildScenes", 3,
                    ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchProp))
                {
                    ImGui::TableSetupColumn("Include", ImGuiTableColumnFlags_WidthFixed, 74.0f);
                    ImGui::TableSetupColumn("Scene", ImGuiTableColumnFlags_WidthStretch);
                    ImGui::TableSetupColumn("Order", ImGuiTableColumnFlags_WidthFixed, 82.0f);
                    ImGui::TableHeadersRow();

                    int startupIndex = -1;
                    for (int i = 0; i < static_cast<int>(m_Scenes.size()); ++i)
                        if (m_Scenes[i].Included) { startupIndex = i; break; }

                    for (int i = 0; i < static_cast<int>(m_Scenes.size()); ++i)
                    {
                        auto& scene = m_Scenes[i];
                        ImGui::PushID(i);
                        ImGui::TableNextRow();
                        ImGui::TableSetColumnIndex(0);
                        if (ImGui::Checkbox("##IncludeScene", &scene.Included))
                            SaveSettings();
                        ImGui::TableSetColumnIndex(1);
                        ImGui::TextUnformatted(scene.Label.c_str());
                        if (i == startupIndex && scene.Included)
                        {
                            ImGui::SameLine();
                            ImGui::TextDisabled("(Startup)");
                        }
                        ImGui::TableSetColumnIndex(2);
                        ImGui::BeginDisabled(i == 0);
                        if (ImGui::ArrowButton("##MoveUp", ImGuiDir_Up))
                        {
                            moveFrom = i;
                            moveTo = i - 1;
                        }
                        ImGui::EndDisabled();
                        ImGui::SameLine();
                        ImGui::BeginDisabled(i + 1 >= static_cast<int>(m_Scenes.size()));
                        if (ImGui::ArrowButton("##MoveDown", ImGuiDir_Down))
                        {
                            moveFrom = i;
                            moveTo = i + 1;
                        }
                        ImGui::EndDisabled();
                        ImGui::PopID();
                        if (moveFrom >= 0) break;
                    }
                    ImGui::EndTable();
                }
                if (m_Scenes.empty())
                    ImGui::TextDisabled("No .equinox scenes found in this project.");
            }
            ImGui::EndChild();
            if (moveFrom >= 0 && moveTo >= 0)
            {
                std::swap(m_Scenes[moveFrom], m_Scenes[moveTo]);
                SaveSettings();
            }

            ImGui::Spacing();
            ImGui::TextUnformatted("Build Settings");
            if (ImGui::BeginTable("##BuildOptions", 2,
                ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_NoSavedSettings))
            {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                if (ImGui::Checkbox("Include Tracy profiler", &m_IncludeTracy)) SaveSettings();
                ImGui::TextDisabled("Compile profiling support into the runtime.");
                ImGui::TableSetColumnIndex(1);
                if (ImGui::Checkbox("Show FPS counter", &m_ShowFPS)) SaveSettings();
                ImGui::TextDisabled("Display an FPS overlay at the top-left of the game.");
                ImGui::EndTable();
            }

            ImGui::Spacing();
            ImGui::TextUnformatted("Build Location");
            ImGui::TextUnformatted("Package name");
            ImGui::SetNextItemWidth(-1.0f);
            if (ImGui::InputText("##BuildName", m_BuildName.data(), m_BuildName.size()))
                SaveSettings();
            ImGui::TextDisabled("Letters, numbers, hyphen and underscore are kept; other characters become underscores.");

            ImGui::TextUnformatted("Output folder");
            ImGui::SetNextItemWidth(-112.0f);
            if (ImGui::InputText("##BuildOutput", m_OutputDirectory.data(), m_OutputDirectory.size()))
                SaveSettings();
            ImGui::SameLine();
            if (ImGui::Button("Browse..."))
            {
                if (auto folder = FileDialog::SelectFolder("Choose the folder where the build will be created"))
                {
                    const std::string value = folder->string();
                    std::memset(m_OutputDirectory.data(), 0, m_OutputDirectory.size());
                    std::strncpy(m_OutputDirectory.data(), value.c_str(), m_OutputDirectory.size() - 1);
                    SaveSettings();
                }
            }
            ImGui::TextDisabled("Final package: %s", SanitizeBuildName(std::string(m_BuildName.data())).c_str());

            if (Editor::IsDirty())
            {
                ImGui::Spacing();
                ImGui::TextColored(ImVec4(1.0f, 0.70f, 0.25f, 1.0f),
                    "The active scene has unsaved edits. Save it before building.");
            }

            int includedCount = 0;
            for (const auto& scene : m_Scenes)
                if (scene.Included) ++includedCount;

            if (building)
            {
                ImGui::Spacing();
                ImGui::SeparatorText("Build in Progress");
                ImGui::TextWrapped("%s", m_ProgressStage.c_str());
                char progressLabel[128]{};
                std::snprintf(progressLabel, sizeof(progressLabel), "%d%%",
                    static_cast<int>(m_Progress * 100.0f));
                ImGui::ProgressBar(m_Progress, ImVec2(-1.0f, 0.0f), progressLabel);

                const float elapsed = std::chrono::duration<float>(
                    std::chrono::steady_clock::now() - m_BuildStartTime).count();
                ImGui::TextDisabled("Elapsed: %.1f s    PowerShell PID: %u", elapsed, m_ProcessId.load());
                if (m_Progress < 0.01f && elapsed >= 15.0f)
                {
                    const int remaining = std::max(0, 45 - static_cast<int>(elapsed));
                    ImGui::TextColored(ImVec4(1.0f, 0.70f, 0.25f, 1.0f),
                        "Waiting for the build script handshake. Timeout in %d seconds.", remaining);
                }
                else if (std::chrono::steady_clock::now() - m_LastLogUpdate > std::chrono::seconds(20))
                {
                    ImGui::TextColored(ImVec4(1.0f, 0.70f, 0.25f, 1.0f),
                        "No new log text for 20+ seconds; the current compiler phase may still be active.");
                }

                ImGui::TextUnformatted("Build output");
                if (ImGui::BeginChild("##BuildLiveLog", ImVec2(0.0f, 230.0f), true,
                    ImGuiWindowFlags_HorizontalScrollbar))
                {
                    if (m_ProgressHistory.empty() && m_LogPreview.empty())
                        ImGui::TextDisabled("Waiting for PowerShell/MSBuild output...");
                    else
                    {
                        const bool wasAtBottom = ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 8.0f;
                        if (!m_ProgressHistory.empty())
                            ImGui::TextUnformatted(m_ProgressHistory.c_str());
                        if (!m_LogPreview.empty())
                        {
                            if (!m_ProgressHistory.empty()) ImGui::Separator();
                            ImGui::TextUnformatted(m_LogPreview.c_str());
                        }
                        if (wasAtBottom)
                            ImGui::SetScrollHereY(1.0f);
                    }
                }
                ImGui::EndChild();
            }

            std::string status;
            {
                std::lock_guard<std::mutex> lock(m_StatusMutex);
                status = m_Status;
            }
            if (!status.empty())
            {
                ImGui::Spacing();
                ImGui::TextWrapped("%s", status.c_str());
            }

            ImGui::Separator();
            const bool canBuild = includedCount > 0 && m_OutputDirectory[0] != '\0' &&
                m_BuildName[0] != '\0' && !building;
            if (!canBuild) ImGui::BeginDisabled();
            const float buttonWidth = 160.0f;
            const float buttonOffset = std::max(0.0f, ImGui::GetContentRegionAvail().x - buttonWidth);
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + buttonOffset);
            if (ImGui::Button(building ? "Building..." : "Build", ImVec2(buttonWidth, 0.0f)))
                StartBuild();
            if (!canBuild) ImGui::EndDisabled();
        }

        ImGui::End();
    }

}
