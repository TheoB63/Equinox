#include "eqnpch.h"
#include "equinox/scene/systems/SystemRegistry.h"
#include "equinox/scene/systems/TransformSystem.h"
#include "equinox/scene/systems/AnimationSystem.h"
#include "equinox/scene/systems/CameraSystem.h"
#include "equinox/scene/systems/LightingSystem.h"
#include "equinox/scene/systems/RenderingSystem.h"
#include "equinox/scene/systems/PickingSystem.h"
#include "equinox/scene/systems/ScriptSystem.h"

namespace Equinox
{
    std::vector<std::unique_ptr<ISystem>> SystemRegistry::s_Systems;
    std::vector<std::pair<size_t, ISystem*>> SystemRegistry::s_Slots;
    Scene* SystemRegistry::s_Scene = nullptr;

    void SystemRegistry::Init()
    {
        EQN_CORE_INFO("Initializing Systems...");
        AddSystem<TransformSystem>();
        AddSystem<AnimationSystem>();
        AddSystem<CameraSystem>();
        AddSystem<LightingSystem>();
        AddSystem<RenderingSystem>();
        AddSystem<PickingSystem>();
        AddSystem<ScriptSystem>();
    }

    void SystemRegistry::Shutdown()
    {
        s_Slots.clear();
        s_Systems.clear();
        s_Scene = nullptr;
    }

    void SystemRegistry::Update()
    {
        if (!s_Scene) return;
        for (size_t i = 0; i < s_Systems.size(); ++i)
        {
            s_Systems[i]->Update(s_Scene);
        }
    }
}
