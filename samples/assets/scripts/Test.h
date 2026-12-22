#pragma once

#include "equinox/scripting/ScriptApi.h"

namespace ProjectScripts
{
    class Test : public Equinox::Script
    {
        EQN_SCRIPT(Test)

    public:
        // Public variable: automatically shown in Inspector & serialized
        EQN_PROPERTY(Equinox::f32, RotationSpeed, 45.0f,
            EQN_HEADER("Rotation Settings"),
            EQN_RANGE(-360.0f, 360.0f),
            EQN_TOOLTIP("Rotation speed around the Y axis in degrees/sec"))

        // Private variable with [SerializeField]: shown in Inspector & serialized
        EQN_SERIALIZE_FIELD(bool, m_Reverse, false,
            EQN_TOOLTIP("Invert rotation direction"))

        // Private variable without macro: NOT shown in Inspector, NOT serialized
        Equinox::f32 m_ElapsedTime = 0.0f;

    public:
        void Awake() override
        {
            // Called once when the script is first initialized.
        }

        void Start() override
        {
            // Called once before the first OnUpdate.
        }

        void OnUpdate() override
        {
            auto&& transform = this->entity.GetTransformView();
            m_ElapsedTime += Equinox::Time::DeltaTime();

            const Equinox::f32 dir = m_Reverse ? -1.0f : 1.0f;
            transform.Rotation.y += RotationSpeed * dir * Equinox::Time::DeltaTime();
        }

        void OnDestroy() override
        {
            // Called when the script/entity is destroyed or Play Mode stops.
        }
    };
}
