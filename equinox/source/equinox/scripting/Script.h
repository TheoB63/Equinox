#pragma once

#include "equinox/core/types/EquinoxTypes.h"
#include "equinox/scene/Entity.h"

#include <memory>


namespace Equinox
{
    class ScriptSystem;
    class ScriptEngine;

    // Base class for runtime scripts.
    //
    // The owning entity is injected by ScriptSystem before every lifecycle callback.
    // Scripts should use this->entity instead of receiving the owner as a parameter;
    // this keeps the callback signatures stable and lets a script refer to its owner
    // naturally, the same way a component refers to its GameObject.
    class Script
    {
    public:
        virtual ~Script() = default;

        virtual std::unique_ptr<Script> Clone() const = 0;
        virtual const char* GetTypeName() const = 0;

        // The entity that owns this script. Set by ScriptSystem before Awake(), Start(),
        // OnUpdate(), OnDestroy() and OnReload(). Do not reassign it manually.
        Entity entity;

        virtual void Awake() {}
        virtual void Start() {}
        virtual void OnUpdate() {}
        virtual void OnDestroy() {}
        virtual void OnReload() {}

        Entity GetEntity() const { return entity; }

    private:
        friend class ScriptSystem;
        friend class ScriptEngine;
        bool m_Awoken = false;
        bool m_Started = false;
    };
}
