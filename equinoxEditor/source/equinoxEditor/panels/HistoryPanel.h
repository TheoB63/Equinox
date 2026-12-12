#pragma once

#include "equinoxEditor/Editor.h"

namespace Equinox
{
    class HistoryPanel : public Panel
    {
    public:
        HistoryPanel();
        void OnInit() override;
        void OnRender() override;
    };
}
