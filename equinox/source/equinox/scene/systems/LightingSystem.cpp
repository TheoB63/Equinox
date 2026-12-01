#include "eqnpch.h"
#include "equinox/scene/systems/LightingSystem.h"
#include "equinox/core/diagnostics/Profiler.h"

namespace Equinox
{
	void LightingSystem::UpdateFor(entt::registry& registry, const CameraParams& camera)
	{
		EQN_PROFILE_FUNCTION();
		m_Gatherer.Gather(registry, m_Lights, m_Shadow);
		m_Builder.Build(m_Lights.dirLight.direction, camera, m_Shadow, m_Cascades);
	}
}
