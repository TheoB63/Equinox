#pragma once

#include "equinox/core/types/EquinoxTypes.h"

namespace Equinox
{
    class Entity;

    // Base class for runtime scripts
    class Script
    {
    public:
        virtual std::unique_ptr<Script> Clone() const = 0;
        
        virtual ~Script() = default;

        // Called once per frame
        virtual void OnUpdate(Entity owner, f32 deltaTime) = 0;
    };
}
