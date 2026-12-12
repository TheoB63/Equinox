#pragma once

#include "equinoxEditor/commands/ICommand.h"
#include "equinoxEditor/CommandHistory.h"
#include "equinox/core/UUID.h"
#include "equinox/scene/Scene.h"
#include "equinox/scene/Entity.h"
#include "equinox/scene/Components.h"

#include <memory>
#include <type_traits>

#define EXEC_COMPONENT_PROP(NAME, SCENE, ENTITY, COMP, MEMBER, OLD, NEW)                  \
    ::Equinox::CommandHistory::Execute(std::make_unique<                                     \
        ::Equinox::ComponentPropertyCommand<COMP, std::decay_t<decltype(OLD)>>>(             \
        NAME, SCENE, ENTITY, &COMP::MEMBER, OLD, NEW))

namespace Equinox
{
    // Pointer-to-member is re-resolved on each apply so undo/redo stays safe
    // across EnTT pool relocations.
    template <typename C, typename T>
    class ComponentPropertyCommand : public ICommand
    {
    public:
        ComponentPropertyCommand(const char* name, Scene* scene, entt::entity entity,
                                 T C::* member, T oldValue, T newValue)
            : m_Name(name), m_Scene(scene),
              m_Member(member), m_OldValue(std::move(oldValue)), m_NewValue(std::move(newValue))
        {
            Entity e{entity, scene};
            m_EntityUUID = e.GetComponent<Component::ID>().Value;
        }

        void Execute() override { Apply(m_NewValue); }
        void Undo() override { Apply(m_OldValue); }
        void Redo() override { Apply(m_NewValue); }
        const char* GetName() const override { return m_Name; }

        bool CanMerge(const ICommand& other) const override
        {
            auto* o = dynamic_cast<const ComponentPropertyCommand<C, T>*>(&other);
            return o && o->m_EntityUUID == m_EntityUUID && o->m_Member == m_Member;
        }

        void MergeWith(const ICommand& other) override
        {
            m_NewValue = static_cast<const ComponentPropertyCommand<C, T>&>(other).m_NewValue;
        }

    private:
        void Apply(const T& value)
        {
            Entity e = m_Scene->FindEntityByUUID(m_EntityUUID);
            if (!e.IsValid()) return;
            auto& comp = e.GetComponent<C>();
            comp.*m_Member = value;
            if constexpr (requires(C c) { c.IsDirty = true; })
            {
                comp.IsDirty = true;
            }
        }

        const char* m_Name;
        Scene* m_Scene;
        UUID m_EntityUUID;
        T C::* m_Member;
        T m_OldValue;
        T m_NewValue;
    };
}
