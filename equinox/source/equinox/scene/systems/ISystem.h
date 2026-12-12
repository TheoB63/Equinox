#pragma once

#include <entt/entt.hpp>

namespace Equinox
{
    class Scene;

    class ISystem
    {
    public:
        virtual ~ISystem() = default;
        virtual void Update(Scene* scene) = 0;
    };
}
