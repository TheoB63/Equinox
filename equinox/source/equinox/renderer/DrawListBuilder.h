#pragma once

#include "equinox/core/types/EquinoxTypes.h"
#include "equinox/core/types/EquinoxMath.h"
#include "equinox/core/UUID.h"

#include <entt/entt.hpp>
#include <unordered_map>

namespace Equinox
{
	struct DrawList;

	// Walks the ECS once per frame and partitions WorldTransform + MeshRenderer
	// entities into a DrawList by Material::RenderMode. The builder is stateless;
	// the caller owns the DrawList instance so vectors can be reused across frames.
	//
	// Invariant: BuildGPUObjectBuffer must run first. DrawListBuilder skips any
	// entity absent from entityToSSBOIndex so dc.gpuObjectIndex / dc.entityIndex
	// always match the live GPU indirect buffer.
	//
	// The transparent bucket is sorted back to front (farthest mesh first) relative to
	// cameraPosition: alpha blending is order dependent. Opaque and cutout buckets keep
	// the ECS order, the depth buffer sorts them.
	class DrawListBuilder
	{
	public:
		void Build(entt::registry& registry,
				   const std::unordered_map<UUID, u32, UUIDHash>& materialSlotMap,
				   const std::unordered_map<entt::entity, u32>& entityToSSBOIndex,
				   const Vec3& cameraPosition,
				   DrawList& out);
	};
}
