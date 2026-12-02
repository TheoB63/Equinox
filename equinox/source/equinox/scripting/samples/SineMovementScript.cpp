#include "eqnpch.h"
#include "equinox/scripting/samples/SineMovementScript.h"

#include "equinox/scene/Entity.h"
#include "equinox/scene/Components.h"

#include <cmath>

namespace Equinox
{
    void SineMovementScript::OnUpdate(Entity owner, f32 deltaTime)
    {
        if (!owner.IsValid() || !owner.HasComponent<Component::Transform>())
            return;

        auto& transform = owner.GetComponent<Component::Transform>();

        // Capture the initial position once, so the movement is relative
        // to the position assigned in the editor / scene setup.
        if (!m_HasCapturedOrigin)
        {
            m_OriginX = transform.Position.x;
            m_HasCapturedOrigin = true;
        }

        m_ElapsedTime += deltaTime;

        constexpr f32 TwoPi = 6.28318530718f;
        const f32 phase = m_ElapsedTime * m_FrequencyHz * TwoPi;

        transform.Position.x = m_OriginX + std::sin(phase) * m_Amplitude;
        transform.IsDirty = true;
    }
}
