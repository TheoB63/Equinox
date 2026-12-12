#pragma once

#include "equinox/scene/systems/ISystem.h"

#include <atomic>

namespace Equinox
{
    class ScriptSystem : public ISystem
    {
    public:
        void Update(Scene* scene) override;

        void BeginPlay(Scene* scene);

        void EndPlay(Scene* scene);

        bool IsPlaying() const { return m_PlayingFrames.load(std::memory_order_acquire) != 0; }

        static void SetTickAllowed(bool allowed) { s_TickAllowed.store(allowed, std::memory_order_release); }
        static bool IsTickAllowed() { return s_TickAllowed.load(std::memory_order_acquire); }

    private:
        std::atomic<u32> m_PlayingFrames{0};

        static inline std::atomic<bool> s_TickAllowed{false};
    };
}
