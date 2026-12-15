#pragma once

#include "equinoxEditor/Editor.h"
#include "equinoxEditor/viewport/ViewportRenderer.h"
#include "equinox/renderer/FrameTargets.h"

#include <memory>

namespace Equinox
{
    class RenderingSystem;

    // Read-only viewport rendering through the first Component::Camera
    // entity in the active scene. Queues its view each frame for
    // RenderingSystem::Update to record alongside the scene view. No
    // overlays. Owns its own FrameTargets so it resizes independently
    // of the scene panel. Placeholder when no Camera entity exists.
    class GamePanel : public Panel
    {
    public:
        explicit GamePanel(RenderingSystem* renderingSystem);
        ~GamePanel() override;

        void OnInit() override;
        void OnRender() override;
        
        bool AcceptsGameMouse() const { return m_AcceptsGameMouse; }

    private:
        RenderingSystem* m_RenderingSystem = nullptr;
        FrameTargets m_Targets;
        bool m_TargetsAllocated = false;
        std::unique_ptr<ViewportRenderer> m_Viewport;
        
        bool m_AcceptsGameMouse = false;
    };
}
