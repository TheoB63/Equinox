#pragma once

#include "equinoxEditor/Editor.h"
#include "equinox/core/UUID.h"
#include "equinox/scene/systems/RenderingSystem.h"

#include <map>
#include <string>
#include <functional>

namespace Equinox
{
    class RenderPanel : public Panel
    {
    public:
        RenderPanel();
        void OnInit() override;
        void OnRender() override;

        u32 GetSelectedAttachment() const { return m_SelectedAttachment; }

    private:
        RenderingSystem* m_RS = nullptr;
        std::string m_SelectedMode;
        u32 m_SelectedAttachment = 0;

        u32 m_SelectedTab = 0; // 0 for Model Viewer, 1 for Post Processing
    };
}
