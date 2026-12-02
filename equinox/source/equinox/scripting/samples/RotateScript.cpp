#include "eqnpch.h"
#include "equinox/scripting/samples/RotateScript.h"

#include "equinox/scene/Entity.h"
#include "equinox/scene/Components.h"

#include <cmath>

namespace Equinox
{
    void RotateScript::OnUpdate(Entity owner, f32 deltaTime)
    {
        if (!owner.IsValid() || !owner.HasComponent<Component::Transform>())
            return;

        auto& transform = owner.GetComponent<Component::Transform>();

        // Rotation is stored as Euler angles in degrees in Equinox.
        transform.Rotation.y += m_DegreesPerSecond * deltaTime;

        // Keep the value bounded to avoid unbounded growth over long sessions.
        transform.Rotation.y = std::fmod(transform.Rotation.y, 360.0f);
        if (transform.Rotation.y < 0.0f)
            transform.Rotation.y += 360.0f;

        transform.IsDirty = true;
    }
}
