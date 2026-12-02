#pragma once

#include "equinox/scripting/Script.h"

namespace Equinox
{
    // Moves its owner left/right on the local X axis around its starting position.
    class SineMovementScript final : public Script
    {
    public:
        std::unique_ptr<Script> Clone() const override
        {
            return std::make_unique<SineMovementScript>(*this);
        }
        
        // frequencyHz = number of complete left/right cycles per second.
        explicit SineMovementScript(f32 amplitude = 2.0f, f32 frequencyHz = 0.5f)
            : m_Amplitude(amplitude), m_FrequencyHz(frequencyHz)
        {
        }

        void OnUpdate(Entity owner, f32 deltaTime) override;
        
        f32 GetAmplitude() const { return m_Amplitude; }
        void SetAmplitude(f32 value) { m_Amplitude = value; }

        f32 GetFrequencyHz() const { return m_FrequencyHz; }
        void SetFrequencyHz(f32 value) { m_FrequencyHz = value; }
        
    private:
        f32 m_Amplitude;
        f32 m_FrequencyHz;

        f32 m_ElapsedTime = 0.0f;
        f32 m_OriginX = 0.0f;
        bool m_HasCapturedOrigin = false;
    };
}
