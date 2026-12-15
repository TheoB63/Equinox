#pragma once

#include "equinox/core/types/EquinoxMath.h"

namespace Equinox::Component
{
    struct Transform {
        Vec3 Position = { 0.0f, 0.0f, 0.0f };
        Vec3 Rotation = { 0.0f, 0.0f, 0.0f }; // Euler angles (degrees)
        Vec3 Scale    = { 1.0f, 1.0f, 1.0f };

        Mat4 LocalMatrix = Mat4(1.0f);
        bool IsDirty = true;
    };

    struct WorldTransform {
        Mat4 Matrix = Mat4(1.0f);
    };

    // A temporary view of a Transform returned by Entity::GetTransformView().
    //
    // The view exposes the three editable vectors by reference, so code can write
    // `transform.Position.z += ...` exactly as it would on a plain Transform. Its
    // destructor marks the underlying Transform as dirty, which lets the transform
    // system know that the cached LocalMatrix must be recomputed. This is what makes
    // script-side writes participate in the same dirty-tracking path as editor and
    // animation writes without requiring an explicit SetDirty() call in every script.
    //
    // The view is intentionally short-lived. Do not store it beyond the scope in
    // which it was obtained; use Transform& (or Entity::GetComponent<Transform>())
    // when only a read or a direct engine-side mutation is needed.
    class TransformAccess
    {
    public:
        TransformAccess(Transform& transform)
            : Position(transform.Position),
              Rotation(transform.Rotation),
              Scale(transform.Scale),
              m_Transform(transform)
        {
        }

        ~TransformAccess()
        {
            m_Transform.IsDirty = true;
        }

        TransformAccess(const TransformAccess&) = delete;
        TransformAccess& operator=(const TransformAccess&) = delete;
        TransformAccess(TransformAccess&&) = delete;
        TransformAccess& operator=(TransformAccess&&) = delete;

        Vec3& Position;
        Vec3& Rotation;
        Vec3& Scale;

        Transform& GetTransform() const
        {
            return m_Transform;
        }

    private:
        Transform& m_Transform;
    };
}
