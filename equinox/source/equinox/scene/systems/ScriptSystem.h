#pragma once

#include "equinox/scene/systems/ISystem.h"

namespace Equinox
{
    class ScriptSystem : public ISystem
    {
    public:
        void Update(Scene* scene) override;
        void OnSceneStop(Scene* scene);
    };
}
