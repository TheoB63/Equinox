#pragma once

#include "equinox/scene/systems/ISystem.h"

namespace Equinox
{
    class ScriptSystem final : public ISystem
    {
    public:
        void Update(Scene* scene) override;
    };
}
