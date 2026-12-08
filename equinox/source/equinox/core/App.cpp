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
#include "equinox/scripting/ScriptEngine.h"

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
            if (fs::path root = findDevelopmentRoot(executableDir); !root.empty())
                return root;
        }
#endif
        if (fs::path root = findDevelopmentRoot(fs::current_path()); !root.empty())
            return root;

#ifdef _WIN32
        if (!executableDir.empty())
        {
            fs::path packagedRoot = executableDir / "equinox";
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

        // 2. Engine root + engine assets
        fs::path engineRoot = DiscoverEngineRoot();
        FileSystem::InitEngine(engineRoot);
        AssetManager::Init();
        AssetDatabase::InitEngine(FileSystem::EngineAssetsPath());
        AssetManager::ImportDirty();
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
        }

        // 6. Check CLI args for a .eqnproj to open immediately
        fs::path projectHint;
        for (int i = 1; i < argc; ++i)
        {
            fs::path arg(argv[i]);
            if (arg.extension() == ".eqnproj" || fs::is_directory(arg))
            {
                projectHint = arg;
                break;
            }
        }

        // Try to auto-discover project from CLI arg or CWD
        if (!projectHint.empty())
        {
            ProjectFile project;
            if (project.Discover(projectHint))
            {
                LoadProject(project.FilePath);
            }
            else
            {
                EQN_CORE_WARN("CLI project hint not found: {}", projectHint.string());
                if (auto* h = EditorHooks::Get()) h->ShowProjectLauncher();
            }
        }
        else
        {
            // No project specified — show the launcher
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
                    // Play-mode scene camera wins over editor camera when present
                    if (viewState.hasPlayCamera)
                    {
                        cp.view = viewState.playView;
                        cp.projection = viewState.playProjection;
                        cp.position = viewState.playPosition;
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

        // Persist the Vulkan pipeline cache to the active project before tearing
        // down systems / the renderer. SaveToProject is a no-op if no project.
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

        EQN_CORE_INFO("Loading project '{}' at '{}'", project.Name, project.ProjectRoot.string());

        // If switching away from an existing project, clean up first
        if (m_ProjectLoaded)
        {
            if (auto* h = EditorHooks::Get()) h->SaveSettings();
            PipelineCache::SaveToProject();
            if (auto rs = SystemRegistry::GetSystem<RenderingSystem>())
                rs->OnProjectUnloaded();
            ScriptEngine::ShutdownProject(m_Scene.get());
            AssetDatabase::UnloadProject();
            if (m_Scene) m_Scene->Clear();
        }

        // Set the project root in FileSystem
        FileSystem::SetProjectRoot(project.ProjectRoot);

        // Load any persisted Vulkan pipeline cache for this project
        PipelineCache::LoadFromProject();

        // Scan project assets
        AssetDatabase::LoadProject(FileSystem::AssetsPath());

        // Import dirty assets
        AssetManager::ImportDirty();

        // Start watching for file changes
        AssetDatabase::StartWatching();

        // Initialize project scripts & start script hot-reload watcher BEFORE opening scenes
        ScriptEngine::InitProject(m_Scene.get());

        // Refresh the editor for the new project
        if (auto* h = EditorHooks::Get()) h->OnProjectChanged();

        // Notify systems that depend on project paths (e.g. shader hot-reload watcher)
        if (auto rs = SystemRegistry::GetSystem<RenderingSystem>())
            rs->OnProjectLoaded();

        // Track in recent projects and hide launcher
        if (auto* h = EditorHooks::Get())
        {
            h->AddRecentProject(project.Name, project.FilePath);
            h->HideProjectLauncher();
        }

        m_ProjectLoaded = true;
        EQN_CORE_INFO("Project loaded: '{}'", project.Name);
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
        std::string title = Equinox::GetFullTitleString();

#ifdef _WIN32
        title += " - Windows";
#endif

        ws.Title = title;
    }

    void App::OnWindowResize(WindowResizeEvent& e)
    {
        if (e.GetWidth() == 0 || e.GetHeight() == 0)
            return;

        Renderer::OnResize(e.GetWidth(), e.GetHeight());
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
