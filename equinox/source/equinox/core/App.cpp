#include "eqnpch.h"
#include "equinox/core/App.h"

#include "equinox/platform/Window.h"
#include "equinox/platform/Input.h"

#include "equinox/events/Event.h"
#include "equinox/events/AppEvent.h"

#include "equinox/core/ProjectFile.h"
#include "equinox/core/Version.h"
#include "equinox/core/EditorHooks.h"
#include "equinox/core/diagnostics/Profiler.h"

#include "equinox/resources/FileSystem.h"
#include "equinox/resources/AssetManager.h"
#include "equinox/resources/AssetDatabase.h"

#include "equinox/scene/systems/SystemRegistry.h"
#include "equinox/scene/systems/TransformSystem.h"
#include "equinox/scene/systems/RenderingSystem.h"
#include "equinox/scene/systems/PickingSystem.h"
#include "equinox/scene/systems/AnimationSystem.h"
#include "equinox/scene/systems/ScriptSystem.h"
#include "equinox/scene/SceneSerializer.h"
#include "equinox/scene/Components.h"
#include "equinox/renderer/CameraParams.h"
#include "equinox/renderer/material/Material.h"
#include "equinox/scripting/ScriptEngine.h"

#include <nlohmann/json.hpp>

#include "equinox/jobs/JobSystem.h"
#include "equinox/jobs/IOThread.h"

#include "equinox/renderer/Renderer.h"
#include "equinox/renderer/shader/ShaderLibrary.h"
#include "equinox/renderer/backend/vulkan/PipelineCache.h"

#include "equinox/memory/MemoryTracker.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#endif

namespace Equinox
{
    static fs::path GetExecutableDirectory()
    {
#ifdef _WIN32
        std::vector<wchar_t> pathBuffer(32768);
        const DWORD length = GetModuleFileNameW(nullptr, pathBuffer.data(),
                                                static_cast<DWORD>(pathBuffer.size()));
        if (length > 0 && length < pathBuffer.size())
            return fs::path(std::wstring(pathBuffer.data(), length)).parent_path();
#endif
        return fs::current_path();
    }

    static fs::path GetPackagedDataRoot()
    {
        const fs::path executableDir = GetExecutableDirectory();
#ifdef _WIN32
        std::vector<wchar_t> pathBuffer(32768);
        const DWORD length = GetModuleFileNameW(nullptr, pathBuffer.data(),
                                                static_cast<DWORD>(pathBuffer.size()));
        if (length > 0 && length < pathBuffer.size())
        {
            const fs::path exe(pathBuffer.data());
            const fs::path data = executableDir / (exe.stem().wstring() + L"_Data");
            if (fs::is_directory(data))
                return data;
        }
#endif
        return {};
    }

    // ================================================================
    // Engine Root Discovery
    // ================================================================

    static fs::path DiscoverEngineRoot()
    {
        // The script compiler needs engine headers as well as assets. Prefer the
        // full development tree over the assets-only distribution if available.
        auto findDevelopmentRoot = [](fs::path dir) -> fs::path
        {
            for (int i = 0; i < 10 && !dir.empty(); ++i)
            {
                fs::path candidate = dir / "equinox";
                if (fs::is_regular_file(candidate / "source" / "equinox" / "core" / "App.h") &&
                    fs::is_regular_file(candidate / "assets" / "shaders" / "pbr.vert"))
                    return candidate;
                if (!dir.has_parent_path() || dir == dir.parent_path()) break;
                dir = dir.parent_path();
            }
            return {};
        };

#ifdef _WIN32
        std::vector<wchar_t> executablePath(32768);
        DWORD length = GetModuleFileNameW(nullptr, executablePath.data(),
                                          static_cast<DWORD>(executablePath.size()));
        fs::path executableDir;
        if (length > 0 && length < executablePath.size())
        {
            executableDir = fs::path(std::wstring(executablePath.data(), length)).parent_path();

            // A packaged game must use its private engine data, never a nearby
            // source checkout that happens to be the current working directory.
            const fs::path packagedData = GetPackagedDataRoot();
            const fs::path packagedEngine = packagedData / "Engine";
            if (!packagedData.empty())
                return packagedEngine;

            if (fs::path root = findDevelopmentRoot(executableDir); !root.empty())
                return root;
        }
#endif
        if (fs::path root = findDevelopmentRoot(fs::current_path()); !root.empty())
            return root;

#ifdef _WIN32
        if (!executableDir.empty())
        {
            const fs::path packagedRoot = GetPackagedDataRoot() / "Engine";
            if (fs::is_regular_file(packagedRoot / "assets" / "shaders" / "pbr.vert"))
                return packagedRoot;
        }
#endif
        EQN_CORE_WARN("Could not discover engine root, falling back to CWD");
        return fs::current_path();
    }

    // ================================================================
    // Phase 1: Engine Boot (no project needed)
    // ================================================================

    App::App(int argc, char** argv)
    {
        // 1. Core systems
        Memory::MemoryTracker::Init();
        JobSystem::Init();
        IOThread::Init();
        m_FrameData.Init();

        // Read the package identity before creating the OS window. Runtime
        // packages do not require an editor .eqnproj file.
        m_PackageDataRoot = GetPackagedDataRoot();
        m_RuntimeLaunch = !m_PackageDataRoot.empty();
        if (m_RuntimeLaunch)
        {
            try
            {
                std::ifstream configFile(m_PackageDataRoot / "GameConfig.json");
                const nlohmann::json config = nlohmann::json::parse(configFile);
                m_GameName = config.value("name", std::string("Game"));
                m_StartupScenePath = fs::u8path(config.value("scene", std::string{}));
                m_RuntimeShowFPS = config.value("showFPS", false);
                if (m_StartupScenePath.empty())
                    throw std::runtime_error("startup scene is not configured");
            }
            catch (const std::exception& e)
            {
                EQN_CORE_CRITICAL("Invalid packaged game configuration: {}", e.what());
                m_Running = false;
            }
        }

        // 2. Engine root + engine assets
        fs::path engineRoot = DiscoverEngineRoot();
        FileSystem::InitEngine(engineRoot);
        if (m_RuntimeLaunch)
        {
#ifdef _WIN32
            std::vector<wchar_t> localAppData(32768);
            const DWORD length = GetEnvironmentVariableW(L"LOCALAPPDATA", localAppData.data(),
                                                          static_cast<DWORD>(localAppData.size()));
            const fs::path cacheRoot = (length > 0 && length < localAppData.size())
                ? fs::path(std::wstring(localAppData.data(), length)) / "Equinox" / "Games" / m_GameName / "Cache" / "Engine"
                : fs::temp_directory_path() / "Equinox" / "Games" / m_GameName / "Cache" / "Engine";
            FileSystem::SetEngineCacheRoot(cacheRoot);
#endif
        }
        AssetManager::Init();
        AssetDatabase::InitEngine(FileSystem::EngineAssetsPath());
        AssetManager::ImportDirty();
        AssetDatabase::SaveEngineCacheState();
        AssetDatabase::ClearDirtyAssets();

        // 3. Window + Renderer
        WindowSpec ws = ParseCommandLineArgs(argc, argv);
        SetAppTitle(ws);
        m_Window = Window::Create(ws);
        Input::Init();

        Renderer::Init(m_Window->GetNativeWindow());
        Renderer::SetFrameData(&m_FrameData);
        ShaderLibrary::Init();

        // 4. Scene & Systems (RenderingSystem loads engine shaders — no project needed)
        m_Scene = std::make_shared<Scene>();
        SystemRegistry::Init();
        SystemRegistry::SetScene(m_Scene.get());

        // 5. Editor + Launcher (no-op in runtime-only builds with no hooks registered)
        if (auto* h = EditorHooks::Get())
        {
            h->Init(m_Window.get());
            h->SetActiveScene(m_Scene);
            if (m_RuntimeLaunch)
                h->SetRuntimeShowFPS(m_RuntimeShowFPS);
        }

        // 6. Runtime packages use the sibling <Game>_Data directory. Editor
        // launches without a package continue to use project arguments/launcher.
        fs::path projectHint = m_RuntimeLaunch ? m_PackageDataRoot : fs::path{};
        fs::path executableDir = GetExecutableDirectory();

        for (int i = 1; i < argc; ++i)
        {
            const std::string arg = argv[i] ? argv[i] : "";
            if ((arg == "--project" || arg == "-project") && i + 1 < argc)
            {
                projectHint = fs::u8path(argv[++i]);
                continue;
            }
            if ((arg == "--scene" || arg == "-scene") && i + 1 < argc)
            {
                m_StartupScenePath = fs::u8path(argv[++i]);
                continue;
            }
            if (!arg.empty() && arg[0] != '-')
            {
                fs::path candidate = fs::u8path(arg);
                if (candidate.extension() == ".eqnproj" || fs::is_directory(candidate))
                {
                    projectHint = candidate;
                    break;
                }
            }
        }
        // A packaged game initializes the project context directly from its
        // data directory. No editor project descriptor is shipped or required.
        if (m_RuntimeLaunch)
        {
            ProjectFile package;
            package.Name = m_GameName;
            package.ProjectRoot = m_PackageDataRoot;
            package.AssetsRoot = m_PackageDataRoot / "assets";
            LoadProject(package);
        }
        else if (!projectHint.empty())
        {
            if (projectHint.is_relative() && !executableDir.empty())
                projectHint = executableDir / projectHint;
            ProjectFile project;
            if (project.Discover(projectHint))
                LoadProject(project.FilePath);
            else
            {
                EQN_CORE_WARN("Project hint not found: {}", projectHint.string());
                if (auto* h = EditorHooks::Get()) h->ShowProjectLauncher();
            }
        }
        else
        {
            // No project specified — show the launcher (runtime builds need a package config).
            EQN_CORE_INFO("No project specified -- showing Project Launcher");
            if (auto* h = EditorHooks::Get()) h->ShowProjectLauncher();
        }

        // Subscribe to events
        EventBus::Subscribe<WindowResizeEvent>(BusType::MainThread, [this](Event& e)
        {
            OnWindowResize(static_cast<WindowResizeEvent&>(e));
        });

        EventBus::Subscribe<WindowCloseEvent>(BusType::MainThread, [this](Event& e)
        {
            OnWindowClose(static_cast<WindowCloseEvent&>(e));
        });

        EventBus::Subscribe<FileDropEvent>(BusType::MainThread, [this](Event& e)
        {
            OnFileDrop(static_cast<FileDropEvent&>(e));
        });
    }

    App::~App()
    {
    }

    // ===============================================================================
    // Pipelined Engine Loop (V2: Main Thread Isolated)
    // ===============================================================================
    // Structure (target):
    //   1. glfwPollEvents()         — OS message pump (main-thread-only)
    //   2. TryReclaimGPU(N-2)       — Non-blocking GPU completion check
    //   3. KickGame(Frame[N])       — Dispatch game logic to workers
    //   4. WaitForCounter(GameReady) — Main thread busy-spins (V2 isolated)
    //   5. KickRender(Frame[N-1])   — Dispatch render recording to workers
    //   6. WaitForCounter(RenderReady) — Wait for recording
    //   7. Submit(Frame[N-1])       — Send command buffers to GPU
    //   8. Present()                — Swapchain present (main-thread-only)
    //
    // Phase 2 Implementation: Frame data flow is correct. Full job parallelism
    // between Game(N) and Render(N-1) is wired structurally but runs sequentially
    // within each frame until Phase 3 (Render Graph) enables proper parallel recording.

    void App::Run()
    {
        OnInit();

        while (m_Running)
        {
            EQN_PROFILE_FRAME("MainThread");

            u64 frameIndex = m_FrameData.GetFrameIndex();

            // ── Step 1: OS Message Pump ──
            {
                EQN_PROFILE_SCOPE("OS & Events");
                Time::Update();
                m_Window->OnUpdate();
                EventBus::ProcessEvents(BusType::MainThread);
            }
            // Check if user selected a project from launcher
            if (auto* h = EditorHooks::Get(); h && h->HasPendingProject())
                LoadProject(h->ConsumePendingProject());


            if (m_Window->IsMinimized())
            {
                std::this_thread::yield();
                continue;
            }

            // ── Step 2: GPU Reclaim (N-2) ──
            FrameContext& currentFrame = m_FrameData.Current();
            if (frameIndex >= MAX_FRAMES_IN_FLIGHT)
            {
                FrameContext& gpuFrame = m_FrameData.GPU();
            }

            // ── Step 3: Begin Vulkan Frame ──
            {
                EQN_PROFILE_SCOPE("Renderer::BeginFrame");
                Renderer::BeginFrame(frameIndex);
            }

            currentFrame.Reset();
            currentFrame.Params.DeltaTime = Time::DeltaTime();
            currentFrame.Params.TotalTime = Time::GetTime();
            currentFrame.Params.FrameNumber = frameIndex;

            // ── Step 4: Game Logic + Editor ──
            if (auto* h = EditorHooks::Get())
            {
                EQN_PROFILE_SCOPE("Editor::BeginFrame");
                h->BeginFrame();
            }

            OnUpdate();

            // Only update project-dependent systems when a project is loaded
            if (m_ProjectLoaded)
            {
                EQN_PROFILE_SCOPE("Project Maintenance (Scripts & Assets)");
                PlayState currentPlayState = PlayState::Editing;
                if (auto* h = EditorHooks::Get())
                    currentPlayState = h->GetPlayState();

                ScriptEngine::Update(m_Scene.get(), currentPlayState);

                AssetManager::Update();
                AssetDatabase::ProcessPendingChanges();
                AssetManager::ImportDirty();
                AssetDatabase::ClearDirtyAssets();
            }

            if (auto* h = EditorHooks::Get())
            {
                {
                    EQN_PROFILE_SCOPE("Editor::Render");
                    h->Render();
                }
                {
                    EQN_PROFILE_SCOPE("Editor::EndFrame");
                    h->EndFrame();
                }
            }

            // Snapshot editor state once per frame — reused for camera setup
            // and play-mode system gating below. Headless runtime (no editor
            // hook) leaves defaults: hasCamera=false, playState=Editing,
            // previewAnimationInEditor=true → game systems always tick.
            EditorViewportState viewState;
            bool haveEditor = false;
            PlayState playState = PlayState::Editing;
            bool stepThisFrame = false;
            if (auto* h = EditorHooks::Get())
            {
                h->GetViewportState(viewState);
                playState = h->GetPlayState();
                stepThisFrame = h->ConsumeStepRequest();
                haveEditor = true;
            }

            // Feed camera/editor state into RenderingSystem before its Update
            if (auto rs = SystemRegistry::GetSystem<RenderingSystem>())
            {
                CameraParams cp;
                if (haveEditor)
                {
                    if (viewState.hasCamera)
                    {
                        cp.view = viewState.view;
                        cp.projection = viewState.projection;
                        cp.position = viewState.position;
                        cp.nearZ = viewState.nearZ;
                        cp.farZ = viewState.farZ;
                    }
                    cp.iblIntensity = viewState.iblIntensity;
                    cp.skyboxIntensity = viewState.skyboxIntensity;
                    cp.selectedEntities = std::move(viewState.selectedEntities);
                }
                rs->SetCameraParams(cp);
            }

            // Game systems tick only in Playing, Paused+Step, or Editing when
            // the preview toggle is on. Standalone runtime (no editor) always
            // ticks them.
            bool runGameSystems = !haveEditor;
            if (haveEditor)
            {
                runGameSystems = (playState == PlayState::Playing)
                    || (playState == PlayState::Paused && stepThisFrame)
                    || (playState == PlayState::Editing && viewState.previewAnimationInEditor);
            }

            const bool runScripts = !haveEditor
                || playState == PlayState::Playing
                || (playState == PlayState::Paused && stepThisFrame);

            // Scene systems (RenderingSystem must present the swapchain)
            {
                EQN_PROFILE_SCOPE("Scene Systems");
                if (runScripts)
                    SystemRegistry::Update<ScriptSystem>();

                SystemRegistry::Update<TransformSystem>();

                if (runGameSystems)
                    SystemRegistry::Update<AnimationSystem>();

                // A packaged game has no editor viewport camera. Drive the
                // renderer from the first scene Camera after world transforms
                // have been updated. UpdateGlobalUniforms owns the Vulkan Y flip.
                if (m_RuntimeLaunch)
                {
                    if (auto rs = SystemRegistry::GetSystem<RenderingSystem>())
                    {
                        auto cameraView = m_Scene->Registry().view<Component::Camera, Component::WorldTransform>();
                        if (cameraView.begin() != cameraView.end())
                        {
                            const auto entity = *cameraView.begin();
                            const auto& camera = cameraView.get<Component::Camera>(entity);
                            const auto& transform = cameraView.get<Component::WorldTransform>(entity);

                            CameraParams params;
                            params.view = Math::Inverse(transform.Matrix);
                            params.position = Vec3(transform.Matrix[3][0], transform.Matrix[3][1], transform.Matrix[3][2]);
                            const float aspect = (m_Window && m_Window->GetHeight() > 0)
                                ? static_cast<float>(m_Window->GetWidth()) / static_cast<float>(m_Window->GetHeight())
                                : camera.AspectRatio;
                            if (camera.Projection == Component::Camera::ProjectionType::Perspective)
                            {
                                params.projection = Math::Perspective(
                                    Math::Radians(camera.VerticalFOV), aspect,
                                    camera.NearClip, camera.FarClip);
                                params.nearZ = camera.NearClip;
                                params.farZ = camera.FarClip;
                            }
                            else
                            {
                                const float left = -camera.OrthographicSize * aspect * 0.5f;
                                const float right = camera.OrthographicSize * aspect * 0.5f;
                                const float bottom = -camera.OrthographicSize * 0.5f;
                                const float top = camera.OrthographicSize * 0.5f;
                                params.projection = Math::Ortho(left, right, bottom, top,
                                    camera.OrthographicNear, camera.OrthographicFar);
                                params.nearZ = camera.OrthographicNear;
                                params.farZ = camera.OrthographicFar;
                            }
                            rs->SetCameraParams(params);
                        }
                    }
                }

                SystemRegistry::Update<RenderingSystem>();
                SystemRegistry::Update<PickingSystem>();
            }

            // ── Step 5: End Frame (Submit + Present) ──
            Renderer::EndFrame();
            m_FrameData.Advance();
            JobSystem::ResetFrameStats();

            EQN_PROFILE_MARK_FRAME();
        }

        OnShutdown();
        Close();
    }

    // ================================================================
    // Shutdown
    // ================================================================

    void App::Close()
    {
        Renderer::WaitForGPU();

        // Persist editor pipeline cache only; installed games must not write into
        // their read-only package directory.
        if (!m_RuntimeLaunch)
            PipelineCache::SaveToProject();

        // Destroy all script instances and unload ProjectScripts.dll BEFORE clearing scene / editor
        ScriptEngine::ShutdownProject(m_Scene.get());

        if (auto* h = EditorHooks::Get()) h->Shutdown();
        SystemRegistry::Shutdown();

        AssetManager::Shutdown();
        AssetDatabase::Shutdown();
        ShaderLibrary::Shutdown();

        if (m_Scene) m_Scene->Clear();

        Renderer::FlushDeletionQueues();
        Renderer::Shutdown();

        if (m_Window)
        {
            m_Window->Shutdown();
        }

        m_FrameData.Shutdown();
        IOThread::Shutdown();
        JobSystem::Shutdown();
        Memory::MemoryTracker::Shutdown();
    }

    // ================================================================
    // Project Loading
    // ================================================================

    void App::LoadProject(const fs::path& eqnprojPath)
    {
        ProjectFile project;
        if (!project.Load(eqnprojPath))
        {
            EQN_CORE_ERROR("Failed to load project: {}", eqnprojPath.string());
            return;
        }
        LoadProject(project);
    }

    void App::LoadProject(const ProjectFile& project)
    {
        EQN_CORE_INFO("Loading project '{}' at '{}'", project.Name, project.ProjectRoot.string());

        // If switching away from an existing project, clean up first
        if (m_ProjectLoaded)
        {
            if (auto* h = EditorHooks::Get()) h->SaveSettings();
            if (!m_RuntimeLaunch)
                PipelineCache::SaveToProject();
            if (auto rs = SystemRegistry::GetSystem<RenderingSystem>())
                rs->OnProjectUnloaded();
            ScriptEngine::ShutdownProject(m_Scene.get());
            AssetDatabase::UnloadProject();
            if (m_Scene) m_Scene->Clear();
        }

        // Set the project root in FileSystem
        FileSystem::SetProjectRoot(project.ProjectRoot, /*createStructure=*/!m_RuntimeLaunch);

        // Load project pipeline cache only in the editor. The player uses the
        // driver cache and does not mutate its installed data directory.
        if (!m_RuntimeLaunch)
            PipelineCache::LoadFromProject();

        // Editor projects scan source assets; shipped games resolve UUIDs from
        // a manifest of pre-cooked binary artifacts.
        if (m_RuntimeLaunch)
        {
            if (!AssetDatabase::LoadCookedProject(FileSystem::ProjectPath("AssetManifest.json")))
            {
                EQN_CORE_CRITICAL("Packaged game asset manifest could not be loaded.");
                m_Running = false;
                return;
            }
        }
        else
        {
            AssetDatabase::LoadProject(FileSystem::AssetsPath());
            AssetManager::ImportDirty();
        }

        // The editor watches assets for hot reload; a packaged runtime is a
        // fixed build and should not start a project-folder watcher.
        if (!m_RuntimeLaunch)
            AssetDatabase::StartWatching();

        // Initialize project scripts & start script hot-reload watcher BEFORE opening scenes
        ScriptEngine::InitProject(m_Scene.get(), /*enableHotReload=*/!m_RuntimeLaunch);

        // Refresh the editor for the new project
        if (auto* h = EditorHooks::Get()) h->OnProjectChanged();

        // Notify systems that depend on project paths (e.g. shader hot-reload watcher)
        if (auto rs = SystemRegistry::GetSystem<RenderingSystem>())
            rs->OnProjectLoaded();

        // Track in recent projects and hide launcher
        if (auto* h = EditorHooks::Get())
        {
            if (!m_RuntimeLaunch)
                h->AddRecentProject(project.Name, project.FilePath);
            h->HideProjectLauncher();
        }

        m_ProjectLoaded = true;
        EQN_CORE_INFO("Project loaded: '{}'", project.Name);

        if (m_RuntimeLaunch)
        {
            fs::path scenePath = m_StartupScenePath;
            if (scenePath.is_relative())
                scenePath = FileSystem::ProjectPath() / scenePath;
            scenePath = fs::absolute(scenePath).lexically_normal();

            if (!fs::exists(scenePath) || !SceneSerializer::Load(*m_Scene, scenePath))
            {
                EQN_CORE_CRITICAL("Runtime startup scene could not be loaded: {}", scenePath.string());
                m_Running = false;
                return;
            }

            const auto startupCameras = m_Scene->Registry().view<Component::Camera, Component::WorldTransform>();
            if (startupCameras.begin() == startupCameras.end())
            {
                EQN_CORE_CRITICAL("Runtime startup scene has no entity with Camera + WorldTransform: {}",
                                  scenePath.string());
                m_Running = false;
                return;
            }

            // Resolve serialized script references after the project's script
            // module has been loaded, then request the scene's asset dependencies.
            ScriptEngine::ResolvePendingScripts(m_Scene.get());
            auto meshView = m_Scene->Registry().view<Component::MeshRenderer>();
            for (auto entity : meshView)
            {
                const auto& mesh = meshView.get<Component::MeshRenderer>(entity);
                if (mesh.ModelUUID.IsValid())
                    AssetManager::LoadAsync(mesh.ModelUUID);
                if (!mesh.MaterialUUID.IsValid())
                    continue;

                auto material = std::static_pointer_cast<Material>(
                    AssetManager::LoadImmediate(mesh.MaterialUUID));
                if (!material)
                    continue;
                for (const auto& texture : material->GetTextures())
                    if (texture.Uuid.IsValid())
                        AssetManager::LoadAsync(texture.Uuid);
            }
            EQN_CORE_INFO("Runtime scene loaded: {}", scenePath.string());
        }
    }

    // ================================================================
    // Utility
    // ================================================================

    WindowSpec App::ParseCommandLineArgs(int argc, char** argv)
    {
        WindowSpec spec;
        return spec;
    }

    void App::SetAppTitle(WindowSpec& ws)
    {
        std::string title = m_RuntimeLaunch && !m_GameName.empty()
            ? m_GameName : Equinox::GetFullTitleString();

#ifdef _WIN32
        if (!m_RuntimeLaunch)
            title += " - Windows";
#endif

        ws.Title = title;
    }

    void App::OnWindowResize(WindowResizeEvent& e)
    {
        if (e.GetWidth() == 0 || e.GetHeight() == 0)
            return;

        Renderer::OnResize(e.GetWidth(), e.GetHeight());
        if (m_RuntimeLaunch)
        {
            if (auto rs = SystemRegistry::GetSystem<RenderingSystem>())
                rs->Resize(e.GetWidth(), e.GetHeight());
        }
    }

    void App::OnWindowClose(WindowCloseEvent& e)
    {
        m_Running = false;
    }

    // ================================================================
    // File Drop Handling
    // ================================================================

    void App::OnFileDrop(FileDropEvent& e)
    {
        for (const auto& srcPath : e.GetPaths())
        {
            if (srcPath.extension() == ".eqnproj")
            {
                if (auto* h = EditorHooks::Get())
                {
                    h->AddRecentProject(srcPath.stem().string(), srcPath);
                    h->SetPendingProject(srcPath);
                }
                return;
            }
        }

        if (!m_ProjectLoaded) return;

        fs::path destDir = FileSystem::AssetsPath();
        if (auto* h = EditorHooks::Get())
        {
            auto dir = h->GetProjectCurrentDir();
            if (!dir.empty()) destDir = dir;
        }

        for (const auto& srcPath : e.GetPaths())
        {
            if (srcPath.extension() == ".eqnproj") continue;
            AssetDatabase::IngestFile(srcPath, destDir);
        }
    }
}
