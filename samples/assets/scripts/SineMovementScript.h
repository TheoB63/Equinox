#pragma once

#include "equinox/scripting/ScriptApi.h"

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
        void Awake() override
        {
            if (this->entity.HasComponent<Equinox::Component::Transform>())
                m_StartPosition = this->entity.GetComponent<Equinox::Component::Transform>().Position;
        }

        void OnUpdate() override
        {
            if (!this->entity.HasComponent<Equinox::Component::Transform>())
                return;

            auto&& transform = this->entity.GetTransformView();
            m_Time += Equinox::Time::DeltaTime();
            const Equinox::f32 offset = std::sin(m_Time * FrequencyHz * 6.28318530718f) * Amplitude;
            transform.Position = m_StartPosition + m_Axis * offset;
        }
    };
}
