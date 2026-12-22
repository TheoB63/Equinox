#pragma once

#include "equinox/scripting/ScriptApi.h"
#include <algorithm>

namespace ProjectScripts
{
    class PlayerControllerScript : public Equinox::Script
    {
        EQN_SCRIPT(PlayerControllerScript)

    public:
        EQN_PROPERTY(Equinox::f32, MoveSpeed, 5.0f,
                     EQN_TOOLTIP("Movement speed in units per second"))

    public:
        void OnUpdate() override
        {
            using namespace Equinox;

            if (!entity.HasComponent<Component::Transform>())
                return;

            const Vec2 mouse = Input::GetMousePosition();
            const bool looking = Input::IsMouseButtonPressed(static_cast<int>(Key::RightMouse));

            // Ignore the first delta when the right mouse button is pressed.
            Vec2 mouseDelta(0.0f);
            if (looking && m_WasLooking)
                mouseDelta = mouse - m_LastMouse;

            m_LastMouse = mouse;
            m_WasLooking = looking;

            auto transform = entity.GetTransformView();

            if (looking)
            {
                constexpr float sensitivity = 0.15f; // Degrees per pixel.
                transform.Rotation.x = std::clamp(
                    transform.Rotation.x - mouseDelta.y * sensitivity,
                    -89.0f, 89.0f);
                transform.Rotation.y -= mouseDelta.x * sensitivity;
            }

            // Use the same Euler-to-quaternion conversion as TransformSystem.
            const Quat orientation(Math::Radians(transform.Rotation));
            const Vec3 forward = orientation * Vec3(0.0f, 0.0f, -1.0f);
            const Vec3 right = orientation * Vec3(1.0f, 0.0f, 0.0f);
            const Vec3 up(0.0f, 1.0f, 0.0f);

            Vec3 movement(0.0f);
            if (Input::IsKeyPressed(Key::W)) movement += forward;
            if (Input::IsKeyPressed(Key::S)) movement -= forward;
            if (Input::IsKeyPressed(Key::D)) movement += right;
            if (Input::IsKeyPressed(Key::A)) movement -= right;
            if (Input::IsKeyPressed(Key::Q)) movement += up;
            if (Input::IsKeyPressed(Key::E)) movement -= up;

            const float length = Math::Length(movement);
            // if (length > 0.0f)
            //     transform.Position += (movement / length)
            //         * MoveSpeed * Time::DeltaTime();

            if (length > 0.0f)
                if (this->entity.GetParent().HasComponent<Component::Transform>())
                    entity.GetParent().GetComponent<Component::Transform>().Position += (movement / length)
                        * MoveSpeed * Time::DeltaTime();
        }

    private:
        Equinox::Vec2 m_LastMouse{0.0f, 0.0f};
        bool m_WasLooking = false;
    };
}
