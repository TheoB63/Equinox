#pragma once

#include "equinox/core/EditorHooks.h"
#include "equinox/core/types/EquinoxTypes.h"
#include "equinox/resources/FileWatcher.h"
#include "equinox/scripting/ScriptCompiler.h"

#include <atomic>
#include <chrono>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace Equinox
{
    class Scene;

    enum class ScriptBuildState
    {
        Idle = 0,
        Compiling,
        Succeeded,
        Failed
    };

    struct ScriptStatusSnapshot
    {
        ScriptBuildState State = ScriptBuildState::Idle;
        bool IsModuleLoaded = false;
        bool AutoReloadEnabled = true;
        u32 LoadedScriptCount = 0;
        u64 ReloadGeneration = 0;
        f32 ElapsedSeconds = 0.0f; // Live timer while compiling, or build duration once done
        f32 SecondsSinceCompletion = 0.0f; // Time elapsed since Succeeded/Failed (for UI fade-out)
        std::vector<ScriptDiagnostic> Diagnostics;
        std::string RawBuildOutput;

        u32 GetErrorCount() const
        {
            u32 n = 0;
            for (const auto& d : Diagnostics)
                if (d.IsError) ++n;
            return n;
        }

        u32 GetWarningCount() const
        {
            u32 n = 0;
            for (const auto& d : Diagnostics)
                if (!d.IsError) ++n;
            return n;
        }
    };

    class ScriptEngine
    {
    public:
        // Called from App::LoadProject once FileSystem & AssetDatabase are ready,
        // BEFORE the initial scene is deserialized.
        static void InitProject(Scene* activeScene);

        // Safely destroys all live Script instances in activeScene, stops file watching,
        // joins any in-flight MSBuild worker, and unloads the script DLL.
        static void ShutdownProject(Scene* activeScene);

        // Main-thread per-frame tick. Must run at a safe synchronization point
        // (before Editor::Render and before ScriptSystem::Update).
        static void Update(Scene* activeScene, PlayState playState);

        // Request an asynchronous MSBuild recompile + hot-reload.
        static void TriggerRebuild();

        // Re-attempt instantiation of any UnresolvedScriptsJson on entities in scene.
        static void ResolvePendingScripts(Scene* scene);

        // Arm the deferred resolve pass performed by Update(). Called by
        // DeserializeScriptContainer whenever a script type cannot be instantiated yet
        // (e.g. the assembly has not finished loading). Cheap, lock-free.
        static void NotifyUnresolvedScriptsPending() noexcept
        {
            s_PendingUnresolvedScripts.store(true, std::memory_order_relaxed);
        }

        // Settings & Queries (thread-safe for Editor UI)
        static ScriptStatusSnapshot GetStatusSnapshot();
        static bool IsCompiling();
        static bool HasCompileErrors();

        static bool IsAutoReloadEnabled() { return s_AutoReloadEnabled.load(); }
        static void SetAutoReloadEnabled(bool enabled) { s_AutoReloadEnabled.store(enabled); }

        // Utility: generates a ready-to-compile C++ script header in targetDir.
        static bool CreateNewScriptFile(
            const std::filesystem::path& targetDir,
            const std::string& desiredName,
            std::filesystem::path& outPath);

    private:
        static void StartAsyncBuild();
        static void PerformHotReloadSwap(
            Scene* scene,
            PlayState playState,
            const std::filesystem::path& builtDllPath);
        static void DestroySceneScriptInstances(Scene* scene);

        static u64 LoadSavedScriptsHash(const std::filesystem::path& projectRoot);
        static void SaveScriptsHash(const std::filesystem::path& projectRoot, u64 hash);

    private:
        using Clock = std::chrono::steady_clock;

        static inline bool s_ProjectInitialized = false;
        static inline std::filesystem::path s_ProjectRoot;
        static inline std::filesystem::path s_ScriptsDir;
        // Root that contains the Premake-generated ProjectScripts.vcxproj. Defaults to
        // FileSystem::EnginePath(); the editor overrides it with the workspace root.
        static inline std::filesystem::path s_DllSourcePath;

        // File watcher + debounce (coalesces multi-write IDE saves)
        static inline std::unique_ptr<FileWatcher> s_ScriptWatcher;
        static inline std::mutex s_DebounceMutex;
        static inline bool s_PendingFileDebounce = false;
        static inline Clock::time_point s_LastFileEventTime{};
        static constexpr f32 k_DebounceSeconds = 0.35f;

        // Async MSBuild worker state
        static inline std::thread s_BuildThread;
        static inline std::atomic<bool> s_IsBuilding{false};
        static inline std::atomic<bool> s_BuildWorkerDone{false};
        static inline std::atomic<bool> s_QueuedRebuild{false};
        static inline std::atomic<bool> s_AutoReloadEnabled{true};

        static inline std::mutex s_StatusMutex;
        static inline ScriptBuildState s_State = ScriptBuildState::Idle;
        static inline ScriptCompileResult s_PendingResult;
        static inline std::vector<ScriptDiagnostic> s_LastDiagnostics;
        static inline std::string s_LastRawOutput;
        static inline f32 s_LastBuildDuration = 0.0f;
        static inline Clock::time_point s_BuildStartTime{};
        static inline Clock::time_point s_BuildEndTime{};
        static inline u64 s_Epoch = 0;
        static inline u64 s_ReloadGeneration = 0;
        // Set when an entity carries UnresolvedScriptsJson (scene loaded before the script
        // module was ready). Keeps ScriptEngine::Update's resolve step down to one branch
        // per frame instead of walking every ScriptContainer.
        static inline std::atomic<bool> s_PendingUnresolvedScripts{false};
    };
}
