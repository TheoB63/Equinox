#pragma once

#include "equinoxEditor/Editor.h"
#include "equinoxEditor/EditorCamera.h"
#include "equinoxEditor/viewport/ViewportRenderer.h"
#include "equinoxEditor/viewport/GizmoController.h"
#include "equinoxEditor/viewport/ViewportOverlays.h"
#include "equinox/scene/Entity.h"
#include "equinox/scene/systems/RenderingSystem.h"

#include <memory>

namespace Equinox
{
    class Scene;

    class ScenePanel : public Panel
    {
    public:
        ScenePanel(RenderingSystem* renderingSystem);
        ~ScenePanel() override;

        void OnInit() override;
        void OnRender() override;

        void SetContext(const std::shared_ptr<Scene>& context) { m_Context = context; }

        bool IsViewportFocused() const { return m_Viewport->IsFocused(); }
        bool IsViewportHovered() const { return m_Viewport->IsHovered(); }

        EditorCamera& GetEditorCamera() { return m_EditorCamera; }

        bool GetShowControlsOverlay() const { return m_ShowControlsOverlay; }
        void SetShowControlsOverlay(bool show) { m_ShowControlsOverlay = show; }

    private:
        std::shared_ptr<Scene> m_Context;
        RenderingSystem* m_RenderingSystem = nullptr;
        EditorCamera m_EditorCamera;
        std::unique_ptr<ViewportRenderer> m_Viewport;
        std::unique_ptr<GizmoController> m_Gizmo;
        std::unique_ptr<ViewportOverlays> m_Overlays;

        Entity m_SelectedEntity;
        bool m_ShowControlsOverlay = true;
    };
}
