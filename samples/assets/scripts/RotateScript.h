#pragma once

#include "equinox/scripting/ScriptApi.h"

namespace ProjectScripts
{
    class RotateScript : public Equinox::Script
    {
        EQN_SCRIPT(RotateScript)

    public:
        // Public variable: automatically shown in Inspector & serialized
        EQN_PROPERTY(Equinox::f32, DegreesPerSecond, 45.0f,
            EQN_HEADER("Rotation Settings"),
            EQN_RANGE(-360.0f, 360.0f),
            EQN_TOOLTIP("Rotation speed around the Y axis in degrees/sec"))

        EQN_PROPERTY(Equinox::f32, JustTest, 32.0f,
            EQN_HEADER("Test"))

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
            // GetTransformView() returns a short-lived view. Its destructor marks the
            // underlying Transform as dirty, so UpdateTransformsJob will recompute the
            // cached LocalMatrix on the next transform pass.
            auto&& transform = this->entity.GetTransformView();

            const Equinox::f32 dir = m_Reverse ? -1.0f : 1.0f;
            transform.Rotation.y += DegreesPerSecond * dir * Equinox::Time::DeltaTime();
            m_ElapsedTime += Equinox::Time::DeltaTime();
        }

        void OnDestroy() override
        {
            // Called when the script/entity is destroyed or Play Mode stops.
        }
    };
}
