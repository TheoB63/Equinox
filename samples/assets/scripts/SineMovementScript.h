#pragma once

#include "equinox/scripting/Script.h"
#include "equinox/scripting/ScriptReflection.h"
#include "equinox/scene/Entity.h"
#include "equinox/scene/components/Transform.h"

#include <cmath>

namespace ProjectScripts
{
    class SineMovementScript : public Equinox::Script
    {
        EQN_SCRIPT(SineMovementScript)

    public:
        EQN_PROPERTY(Equinox::f32, Amplitude, 1.0f,
            EQN_HEADER("Sine Movement"),
            EQN_RANGE(0.0f, 50.0f),
            EQN_TOOLTIP("Vertical movement amplitude"))

        EQN_PROPERTY(Equinox::f32, FrequencyHz, 1.0f,
            EQN_RANGE(0.01f, 20.0f),
            EQN_TOOLTIP("Oscillation frequency in Hertz"))

        EQN_SERIALIZE_FIELD(Equinox::Vec3, m_Axis, Equinox::Vec3(0.0f, 1.0f, 0.0f),
            EQN_TOOLTIP("Movement direction axis"))

    private:
        Equinox::f32 m_Time = 0.0f;
        Equinox::Vec3 m_StartPosition = Equinox::Vec3(0.0f);

    public:
        void Awake(Equinox::Entity owner) override
        {
            if (owner.HasComponent<Equinox::Component::Transform>())
                m_StartPosition = owner.GetComponent<Equinox::Component::Transform>().Position;
        }

        void OnUpdate(Equinox::Entity owner, Equinox::f32 deltaTime) override
        {
            if (!owner.HasComponent<Equinox::Component::Transform>())
                return;

            m_Time += deltaTime;
            const Equinox::f32 offset = std::sin(m_Time * FrequencyHz * 6.28318530718f) * Amplitude;

            auto& transform = owner.GetComponent<Equinox::Component::Transform>();
            transform.Position = m_StartPosition + m_Axis * offset;
        }
    };
}
