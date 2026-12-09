#pragma once

#include "equinoxEditor/Editor.h"

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace Equinox
{
    class BuildPanel final : public Panel
    {
    public:
        BuildPanel() = default;
        ~BuildPanel() override;

        void OnInit() override {}
        void OnRender() override;
        void Open() { m_Open = true; }

    private:
        struct SceneOption
        {
            std::filesystem::path Path;
            std::string Label;
            bool Included = true;
        };

        void RefreshSceneOptions();
        void PollBuildOutput();
        void LoadSettings();
        void SaveSettings() const;
        void StartBuild();
        void SetStatus(std::string status);

        bool m_Open = false;
        std::filesystem::path m_CachedProjectRoot;
        std::vector<SceneOption> m_Scenes;
        std::array<char, 128> m_BuildName{};
        std::array<char, 1024> m_OutputDirectory{};
        std::filesystem::path m_LogPath;
        std::filesystem::path m_ProgressPath;
        std::string m_LogPreview;
        std::string m_ProgressHistory;
        std::string m_LastRecordedStage;
        std::string m_ProgressStage = "Idle";
        float m_Progress = 0.0f;
        std::chrono::steady_clock::time_point m_BuildStartTime{};
        std::chrono::steady_clock::time_point m_LastLogUpdate{};
        std::chrono::steady_clock::time_point m_LastPoll{};
        bool m_IncludeTracy = false;
        bool m_ShowFPS = false;

        std::atomic<bool> m_Building{ false };
        std::atomic<std::uint32_t> m_ProcessId{ 0 };
        mutable std::mutex m_StatusMutex;
        std::string m_Status = "Configure scenes and build options.";
        std::thread m_BuildThread;
        bool m_LastRenderedBuilding = false;
        bool m_WindowSizeInitialized = false;
    };
}
