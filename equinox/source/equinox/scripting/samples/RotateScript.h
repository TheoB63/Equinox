#pragma once

#include "equinox/scripting/Script.h"

namespace Equinox
{
    class RotateScript final : public Script
    {
    public:
        std::unique_ptr<Script> Clone() const override
        {
            return std::make_unique<RotateScript>(*this);
        }
        
        explicit RotateScript(f32 degreesPerSecond = 90.0f)
            : m_DegreesPerSecond(degreesPerSecond)
        {
        }

        void OnUpdate(Entity owner, f32 deltaTime) override;

        f32 GetDegreesPerSecond() const { return m_DegreesPerSecond; }
        void SetDegreesPerSecond(f32 value) { m_DegreesPerSecond = value; }
        
    private:
        f32 m_DegreesPerSecond;
    };
}
