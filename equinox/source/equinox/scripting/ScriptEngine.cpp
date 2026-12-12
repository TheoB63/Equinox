#include "eqnpch.h"
#include "equinox/scripting/ScriptEngine.h"

#include "equinox/resources/AssetDatabase.h"
#include "equinox/resources/FileSystem.h"
#include "equinox/resources/MetaFile.h"
#include "equinox/scene/Entity.h"
#include "equinox/scene/Scene.h"
#include "equinox/scene/components/ScriptContainer.h"
#include "equinox/scripting/ScriptModuleLoader.h"
#include "equinox/scripting/ScriptReflection.h"
#include "equinox/scripting/ScriptSerializer.h"

#include <nlohmann/json.hpp>

namespace Equinox
{
    u64 ScriptEngine::LoadSavedScriptsHash(const std::filesystem::path& projectRoot)
    {
        const std::filesystem::path statePath = projectRoot / "Library" / "ScriptBuild" / "ScriptBuildState.json";
        std::error_code ec;
        if (!std::filesystem::exists(statePath, ec))
            return 0;

        try
        {
            std::ifstream in(statePath);
            nlohmann::json j;
            in >> j;
            return j.value("scriptsHash", static_cast<u64>(0));
        }
        catch (...)
        {
            return 0;
        }
    }

    void ScriptEngine::SaveScriptsHash(const std::filesystem::path& projectRoot, u64 hash)
    {
        const std::filesystem::path statePath = projectRoot / "Library" / "ScriptBuild" / "ScriptBuildState.json";
        std::error_code ec;
        std::filesystem::create_directories(statePath.parent_path(), ec);

        nlohmann::json j;
        j["scriptsHash"] = hash;
        j["configuration"] = ScriptCompiler::GetHostBuildConfiguration();

        std::ofstream out(statePath, std::ios::trunc);
        if (out.is_open())
            out << j.dump(4);
    }

    void ScriptEngine::DestroySceneScriptInstances(Scene* scene)
    {
        if (!scene)
            return;

        auto& registry = scene->Registry();
        auto view = registry.view<Component::ScriptContainer>();
        for (entt::entity entity : view)
        {
            auto& container = view.get<Component::ScriptContainer>(entity);
            container.Instances.clear();
        }
    }

    void ScriptEngine::InitProject(Scene* activeScene)
    {
        if (s_ProjectInitialized)
            ShutdownProject(activeScene);

        if (!FileSystem::HasProject())
            return;

        s_ProjectRoot = FileSystem::ProjectPath();
        s_ScriptsDir = FileSystem::AssetsPath("scripts");

        std::error_code ec;
        std::filesystem::create_directories(s_ScriptsDir, ec);

        // Clean unlocked temporary DLL/PDB copies from previous editor runs
        ScriptModuleLoader::CleanAssembliesDirectory(s_ProjectRoot / "Library" / "ScriptAssemblies");

        {
            std::lock_guard<std::mutex> lock(s_StatusMutex);
            s_State = ScriptBuildState::Idle;
            s_LastDiagnostics.clear();
            s_LastRawOutput.clear();
            s_LastBuildDuration = 0.0f;
        }

        // 1. Try loading an already-compiled DLL immediately so initial scene load
        //    can instantiate existing script classes right away.
        ++s_Epoch;
        const bool loadedExisting = ScriptModuleLoader::LoadExistingBuild(s_ProjectRoot, s_Epoch);

        // 2. Compare current script files hash against last successful build hash.
        const u64 currentHash = ScriptCompiler::ComputeScriptsHash(s_ScriptsDir);
        const u64 savedHash = LoadSavedScriptsHash(s_ProjectRoot);

        // Check if there are any script files in assets/scripts
        bool hasAnyScripts = false;
        for (const auto& entry : std::filesystem::recursive_directory_iterator(
                 s_ScriptsDir, std::filesystem::directory_options::skip_permission_denied, ec))
        {
            if (!entry.is_regular_file(ec))
                continue;
            std::string ext = entry.path().extension().string();
            std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return (char)std::tolower(c); });
            if (ext == ".h" || ext == ".hpp" || ext == ".cpp")
            {
                hasAnyScripts = true;
                break;
            }
        }

        if (hasAnyScripts && (!loadedExisting || currentHash != savedHash))
        {
            EQN_CORE_INFO("[ScriptEngine] Scripts out-of-date or missing DLL - scheduling background MSBuild...");
            StartAsyncBuild();
        }

        // 3. Start dedicated FileWatcher on <projectRoot>/assets/scripts (0.35s poll)
        s_ScriptWatcher = std::make_unique<FileWatcher>(0.35f);
        s_ScriptWatcher->AddWatch(s_ScriptsDir);
        s_ScriptWatcher->SetCallback([](const std::filesystem::path& path, FileWatcher::FileStatus /*status*/)
        {
            std::string ext = path.extension().string();
            std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return (char)std::tolower(c); });
            if (ext != ".h" && ext != ".hpp" && ext != ".cpp")
                return;

            std::lock_guard<std::mutex> lock(s_DebounceMutex);
            s_PendingFileDebounce = true;
            s_LastFileEventTime = Clock::now();
        });
        s_ScriptWatcher->Start(true);

        s_ProjectInitialized = true;
        EQN_CORE_INFO("[ScriptEngine] Initialized for project '{}' (watching '{}')",
                      s_ProjectRoot.filename().string(), s_ScriptsDir.string());
    }

    void ScriptEngine::ShutdownProject(Scene* activeScene)
    {
        if (s_ScriptWatcher)
        {
            s_ScriptWatcher->Stop();
            s_ScriptWatcher.reset();
        }

        {
            std::lock_guard<std::mutex> lock(s_DebounceMutex);
            s_PendingFileDebounce = false;
        }
        s_QueuedRebuild.store(false);

        // Wait for any in-flight MSBuild process before touching DLLs
        if (s_BuildThread.joinable())
            s_BuildThread.join();

        s_IsBuilding.store(false);
        s_BuildWorkerDone.store(false);

        // CRITICAL: Destroy all Script instances BEFORE FreeLibrary unmaps their vtables!
        DestroySceneScriptInstances(activeScene);
        ScriptModuleLoader::Unload();

        s_ProjectInitialized = false;
    }

    void ScriptEngine::TriggerRebuild()
    {
        if (!s_ProjectInitialized || !FileSystem::HasProject())
            return;

        if (s_IsBuilding.load())
        {
            // Queue one follow-up build as soon as the current build completes
            s_QueuedRebuild.store(true);
            return;
        }

        StartAsyncBuild();
    }

    void ScriptEngine::StartAsyncBuild()
    {
        if (s_IsBuilding.exchange(true))
        {
            s_QueuedRebuild.store(true);
            return;
        }

        if (s_BuildThread.joinable())
            s_BuildThread.join();

        s_BuildWorkerDone.store(false);
        const u64 buildEpoch = ++s_Epoch;
        const std::filesystem::path engineRoot = FileSystem::EnginePath();
        const std::filesystem::path projectRoot = s_ProjectRoot;

        {
            std::lock_guard<std::mutex> lock(s_StatusMutex);
            s_State = ScriptBuildState::Compiling;
            s_BuildStartTime = Clock::now();
        }

        EQN_CORE_INFO("[ScriptEngine] Compiling project scripts (epoch #{})...", buildEpoch);

        s_BuildThread = std::thread([engineRoot, projectRoot, buildEpoch]()
        {
            ScriptCompileResult res = ScriptCompiler::BuildProjectScripts(engineRoot, projectRoot, buildEpoch);
            {
                std::lock_guard<std::mutex> lock(s_StatusMutex);
                s_PendingResult = std::move(res);
            }
            s_BuildWorkerDone.store(true);
        });
    }

    void ScriptEngine::PerformHotReloadSwap(
        Scene* scene,
        PlayState playState,
        const std::filesystem::path& builtDllPath)
    {
        struct EntityScriptSnapshot
        {
            entt::entity Handle = entt::null;
            nlohmann::json ScriptsJson;
        };

        std::vector<EntityScriptSnapshot> snapshots;

        // ── Phase 1: Snapshot live script properties & destroy old instances ──
        // All ~Script() destructors execute while the OLD DLL is still mapped in memory.
        if (scene)
        {
            auto& registry = scene->Registry();
            auto view = registry.view<Component::ScriptContainer>();

            for (entt::entity entity : view)
            {
                auto& container = view.get<Component::ScriptContainer>(entity);
                snapshots.push_back({entity, SerializeScriptContainer(container)});
                container.Instances.clear();
                container.UnresolvedScriptsJson.clear();
            }
        }

        // ── Phase 2: Unload old DLL & Load new shadow-copied DLL ──
        const std::filesystem::path assembliesDir = s_ProjectRoot / "Library" / "ScriptAssemblies";
        const bool loaded = ScriptModuleLoader::LoadVersioned(builtDllPath, assembliesDir, s_Epoch);
        if (!loaded)
        {
            EQN_CORE_ERROR("[ScriptEngine] Hot-reload failed to load compiled DLL: {}", builtDllPath.string());
            return;
        }

        // ── Phase 3: Re-instantiate scripts & restore serialized property values ──
        if (scene)
        {
            auto& registry = scene->Registry();
            for (const auto& snap : snapshots)
            {
                if (!registry.valid(snap.Handle) || !registry.all_of<Component::ScriptContainer>(snap.Handle))
                    continue;

                auto& container = registry.get<Component::ScriptContainer>(snap.Handle);
                DeserializeScriptContainer(snap.ScriptsJson, container);

                if (playState != PlayState::Editing)
                {
                    Entity owner{snap.Handle, scene};
                    for (const auto& script : container.Instances)
                    {
                        if (script)
                            script->OnReload(owner);
                    }
                }
            }
        }

        ++s_ReloadGeneration;
    }

    void ScriptEngine::ResolvePendingScripts(Scene* scene)
    {
        if (!scene || !ScriptModuleLoader::IsLoaded())
        {
            // Module not ready yet: keep the flag set so the next frame retries.
            s_PendingUnresolvedScripts.store(true, std::memory_order_relaxed);
            return;
        }

        auto& registry = scene->Registry();
        auto view = registry.view<Component::ScriptContainer>();
        for (entt::entity entity : view)
        {
            auto& container = view.get<Component::ScriptContainer>(entity);
            if (container.UnresolvedScriptsJson.empty())
                continue;

            nlohmann::json scriptsArray = nlohmann::json::array();
            for (const auto& raw : container.UnresolvedScriptsJson)
            {
                auto parsed = nlohmann::json::parse(raw, nullptr, false);
                if (!parsed.is_discarded() && parsed.is_object())
                    scriptsArray.push_back(std::move(parsed));
            }
            container.UnresolvedScriptsJson.clear();
            DeserializeScriptContainer(scriptsArray, container);
        }
    }

    void ScriptEngine::Update(Scene* activeScene, PlayState playState)
    {
        if (!s_ProjectInitialized)
            return;

        // 0. Retry hook for scripts that could not be bound when they were
        //    deserialized. ResolvePendingScripts keeps the flag set when the
        //    module is not loaded yet, so the test has to come AFTER the call:
        //    clearing it here whenever s_ReloadGeneration did not move loses the
        //    retry and the entities never run their scripts, not even in Play.
        //    The flag is only cleared once the module is actually loaded.
        if (s_PendingUnresolvedScripts.load(std::memory_order_relaxed))
        {
            ResolvePendingScripts(activeScene);
            if (ScriptModuleLoader::IsLoaded())
                s_PendingUnresolvedScripts.store(false, std::memory_order_relaxed);
        }

        // 1. Check debounced filesystem events
        if (s_AutoReloadEnabled.load())
        {
            bool triggerNow = false;
            {
                std::lock_guard<std::mutex> lock(s_DebounceMutex);
                if (s_PendingFileDebounce)
                {
                    const f32 elapsed = std::chrono::duration<f32>(Clock::now() - s_LastFileEventTime).count();
                    if (elapsed >= k_DebounceSeconds)
                    {
                        s_PendingFileDebounce = false;
                        triggerNow = true;
                    }
                }
            }
            if (triggerNow)
                TriggerRebuild();
        }

        // 2. Finalize completed background build on the Main Thread
        if (s_BuildWorkerDone.load())
        {
            if (s_BuildThread.joinable())
                s_BuildThread.join();

            ScriptCompileResult finishedResult;
            {
                std::lock_guard<std::mutex> lock(s_StatusMutex);
                finishedResult = std::move(s_PendingResult);
            }

            s_BuildWorkerDone.store(false);
            s_IsBuilding.store(false);

            if (finishedResult.Success)
            {
                PerformHotReloadSwap(activeScene, playState, finishedResult.BuiltDllPath);

                const u64 currentHash = ScriptCompiler::ComputeScriptsHash(s_ScriptsDir);
                SaveScriptsHash(s_ProjectRoot, currentHash);

                {
                    std::lock_guard<std::mutex> lock(s_StatusMutex);
                    s_State = ScriptBuildState::Succeeded;
                    s_LastBuildDuration = finishedResult.DurationSeconds;
                    s_LastDiagnostics = std::move(finishedResult.Diagnostics);
                    s_LastRawOutput = std::move(finishedResult.RawOutput);
                    s_BuildEndTime = Clock::now();
                }

                EQN_CORE_INFO("[ScriptEngine] Hot-reload succeeded in {:.2f}s ({} scripts active)",
                              finishedResult.DurationSeconds,
                              ScriptRegistry::Get().GetAllScriptNames().size());
            }
            else
            {
                for (const auto& d : finishedResult.Diagnostics)
                {
                    if (d.IsError)
                    {
                        EQN_CORE_ERROR("[ScriptCompiler] {}({}): {} {}",
                                       d.File.filename().string(), d.Line, d.Code, d.Message);
                    }
                }

                {
                    std::lock_guard<std::mutex> lock(s_StatusMutex);
                    s_State = ScriptBuildState::Failed;
                    s_LastBuildDuration = finishedResult.DurationSeconds;
                    s_LastDiagnostics = std::move(finishedResult.Diagnostics);
                    s_LastRawOutput = std::move(finishedResult.RawOutput);
                    s_BuildEndTime = Clock::now();
                }

                EQN_CORE_ERROR("[ScriptEngine] Script build failed in {:.2f}s ({} errors)",
                               finishedResult.DurationSeconds,
                               finishedResult.GetErrorCount());
            }

            // If another save arrived mid-compile, kick off the next build immediately
            if (s_QueuedRebuild.exchange(false))
            {
                StartAsyncBuild();
            }
        }
    }

    ScriptStatusSnapshot ScriptEngine::GetStatusSnapshot()
    {
        ScriptStatusSnapshot snap;
        const auto now = Clock::now();

        {
            std::lock_guard<std::mutex> lock(s_StatusMutex);
            snap.State = s_State;
            snap.Diagnostics = s_LastDiagnostics;
            snap.RawBuildOutput = s_LastRawOutput;

            if (s_State == ScriptBuildState::Compiling)
            {
                snap.ElapsedSeconds = std::chrono::duration<f32>(now - s_BuildStartTime).count();
            }
            else
            {
                snap.ElapsedSeconds = s_LastBuildDuration;
                if (s_State == ScriptBuildState::Succeeded || s_State == ScriptBuildState::Failed)
                    snap.SecondsSinceCompletion = std::chrono::duration<f32>(now - s_BuildEndTime).count();
            }
        }

        snap.IsModuleLoaded = ScriptModuleLoader::IsLoaded();
        snap.AutoReloadEnabled = s_AutoReloadEnabled.load();
        snap.LoadedScriptCount = static_cast<u32>(ScriptRegistry::Get().GetAllScriptNames().size());
        snap.ReloadGeneration = s_ReloadGeneration;
        return snap;
    }

    bool ScriptEngine::IsCompiling()
    {
        return s_IsBuilding.load();
    }

    bool ScriptEngine::HasCompileErrors()
    {
        std::lock_guard<std::mutex> lock(s_StatusMutex);
        return s_State == ScriptBuildState::Failed;
    }

    bool ScriptEngine::CreateNewScriptFile(
        const std::filesystem::path& targetDir,
        const std::string& desiredName,
        std::filesystem::path& outPath)
    {
        // Sanitize C++ identifier
        std::string className;
        for (char c : desiredName)
        {
            if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                (!className.empty() && c >= '0' && c <= '9') || c == '_')
            {
                className += c;
            }
        }
        if (className.empty())
            className = "NewScript";

        std::filesystem::path scriptsFolder = targetDir.empty() ? FileSystem::AssetsPath("scripts") : targetDir;
        // Always ensure scripts live under assets/scripts if user right-clicked root assets
        const std::string scriptsNorm = FileSystem::AssetsPath("scripts").generic_string();
        if (scriptsFolder.generic_string().find(scriptsNorm) == std::string::npos)
            scriptsFolder = FileSystem::AssetsPath("scripts");

        std::error_code ec;
        std::filesystem::create_directories(scriptsFolder, ec);

        std::string finalClass = className;
        std::filesystem::path candidate = scriptsFolder / (finalClass + ".h");
        int counter = 1;
        while (std::filesystem::exists(candidate, ec))
        {
            finalClass = className + std::to_string(counter++);
            candidate = scriptsFolder / (finalClass + ".h");
        }

        std::ofstream out(candidate, std::ios::trunc);
        if (!out.is_open())
            return false;

        out << "#pragma once\n\n"
            << "#include \"equinox/scripting/Script.h\"\n"
            << "#include \"equinox/scripting/ScriptReflection.h\"\n"
            << "#include \"equinox/scene/Entity.h\"\n"
            << "#include \"equinox/scene/components/Transform.h\"\n\n"
            << "namespace ProjectScripts\n"
            << "{\n"
            << "    class " << finalClass << " : public Equinox::Script\n"
            << "    {\n"
            << "        EQN_SCRIPT(" << finalClass << ")\n\n"
            << "    public:\n"
            << "        EQN_PROPERTY(Equinox::f32, VariableName, 5.0f,\n"
            << "            EQN_HEADER(\"HeaderName\"),\n"
            << "            EQN_TOOLTIP(\"Summary and Description of the Variable\"))\n\n"
            << "    public:\n"
            << "        void Awake(Equinox::Entity owner) override\n"
            << "        {\n"
            << "        }\n\n"
            << "        void Start(Equinox::Entity owner) override\n"
            << "        {\n"
            << "        }\n\n"
            << "        void OnUpdate(Equinox::Entity owner, Equinox::f32 deltaTime) override\n"
            << "        {\n"
            << "        }\n"
            << "    };\n"
            << "}\n";
        out.close();

        UUID uuid = MetaFile::Create(candidate, AssetType::Script);
        AssetDatabase::RegisterAsset(candidate, uuid, AssetType::Script);

        outPath = candidate;
        TriggerRebuild();
        return true;
    }
}
