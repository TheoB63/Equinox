#include "eqnepch.h"
#include "equinoxEditor/Bootstrap.h"
#include "equinox/core/EditorHooks.h"
#include "equinox/core/types/EquinoxMath.h"
#include "equinox/scene/Components.h"
#include "equinox/scene/Scene.h"
#include "equinoxEditor/Editor.h"
#include "equinoxEditor/EditorCamera.h"
#include "equinoxEditor/EditorSelection.h"
#include "equinoxEditor/PlayModeController.h"
#include "equinoxEditor/ProjectLauncher.h"
#include "equinoxEditor/panels/ScenePanel.h"
#include "equinoxEditor/panels/ProjectPanel.h"

namespace Equinox
{
    namespace
    {
        class EquinoxEditorEditorHooks : public IEditorHooks
        {
        public:
            // Lifecycle
            void Init(Window* w) override
            {
                Editor::Init(w);
                ProjectLauncher::Init();
            }

            void SetActiveScene(std::shared_ptr<Scene> s) override { Editor::SetActiveScene(s); }
            void Shutdown() override { Editor::Shutdown(); }

            // Per-frame
            void BeginFrame() override { Editor::BeginFrame(); }
            void Render() override { Editor::Render(); }
            void EndFrame() override { Editor::EndFrame(); }

            // Project lifecycle
            void OnProjectChanged() override { Editor::OnProjectChanged(); }
            void SaveSettings() override { Editor::SaveSettings(); }

            // Input capture
            bool WantCaptureKeyboard() override { return Editor::WantCaptureKeyboard(); }
            bool WantCaptureMouse() override { return Editor::WantCaptureMouse(); }

            // Viewport state snapshot
            void GetViewportState(EditorViewportState& out) override
            {
                if (auto* sp = Editor::GetPanel<ScenePanel>())
                {
                    EditorCamera& cam = sp->GetEditorCamera();
                    out.hasCamera = true;
                    out.view = cam.GetViewMatrix();
                    out.projection = cam.GetProjectionMatrix();
                    out.position = cam.GetPosition();
                    out.nearZ = cam.GetNearClip();
                    out.farZ = cam.GetFarClip();
                }
                out.iblIntensity = Editor::GetSettings().iblIntensity;
                out.skyboxIntensity = Editor::GetSettings().skyboxIntensity;
                out.selectedEntities = EditorSelection::GetSelectedEntities();
                out.previewAnimationInEditor = Editor::GetSettings().previewAnimationInEditor;
            }

            // Play-mode state forwarded from PlayModeController
            PlayState GetPlayState() const override { return PlayModeController::GetState(); }
            bool ConsumeStepRequest() override { return PlayModeController::ConsumeStepRequest(); }
            bool RequestSceneLoad(const std::filesystem::path& path) override
            {
                if (PlayModeController::GetState() != PlayState::Playing) return false;
                PlayModeController::RequestSceneLoad(path);
                return true;
            }

            std::filesystem::path GetProjectCurrentDir() override
            {
                if (auto* pp = Editor::GetPanel<ProjectPanel>())
                    return pp->GetCurrentDirectory();
                return {};
            }

            // Project launcher
            void ShowProjectLauncher() override { Editor::ShowProjectLauncher(); }
            bool HasPendingProject() override { return ProjectLauncher::HasPendingProject(); }
            std::filesystem::path ConsumePendingProject() override { return ProjectLauncher::ConsumePendingProject(); }

            void AddRecentProject(const std::string& n, const std::filesystem::path& p) override
            {
                ProjectLauncher::AddRecent(n, p);
            }

            void HideProjectLauncher() override { ProjectLauncher::Hide(); }
            void SetPendingProject(const std::filesystem::path& p) override { ProjectLauncher::SetPendingProject(p); }
        };

        EquinoxEditorEditorHooks s_EditorHooks;
    }

    void InstallEquinoxEditorHooks()
    {
        EditorHooks::Register(&s_EditorHooks);
    }
}
