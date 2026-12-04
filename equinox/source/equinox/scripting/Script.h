#pragma once

#include "equinox/core/types/EquinoxTypes.h"
#include "equinox/scene/Entity.h"

#include <memory>


namespace Equinox
{
    class ScriptSystem;
    class ScriptEngine;

    // Base class for runtime scripts
    class Script
    {
    public:
        virtual ~Script() = default;

        virtual std::unique_ptr<Script> Clone() const = 0;
        virtual const char* GetTypeName() const = 0;
        
        virtual void Awake(Entity owner) {}
        virtual void Start(Entity owner) {}
        virtual void OnUpdate(Entity owner, f32 deltaTime) {}
        virtual void OnDestroy(Entity owner) {}
        virtual void OnReload(Entity owner) {}

    private:
        friend class ScriptSystem;
        friend class ScriptEngine;
        bool m_Awoken = false;
        bool m_Started = false;
    };
}
