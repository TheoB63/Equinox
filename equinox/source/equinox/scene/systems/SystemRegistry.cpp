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
		s_Systems.clear();
		s_Scene = nullptr;
	}

	void SystemRegistry::Update()
	{
		if (!s_Scene) return;
		for (auto& system : s_Systems)
		{
			system->Update(s_Scene);
		}
	}
}
