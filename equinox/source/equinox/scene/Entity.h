#pragma once

#include "equinox/core/diagnostics/Log.h"
#include "equinox/core/types/EquinoxMath.h"
#include "equinox/scene/Scene.h"
#include "equinox/scene/components/Transform.h"

#include <entt/entt.hpp>
#include <vector>

namespace Equinox
{
    class Entity
    {
    public:
        Entity() = default;
        Entity(entt::entity handle, Scene* scene);

        template<typename T, typename... Args>
        T& AddComponent(Args&&... args) {
            EQN_CORE_ASSERT(!HasComponent<T>(), "Entity already has component!");
            return m_Scene->Registry().emplace<T>(m_EntityHandle, std::forward<Args>(args)...);
        }

        template<typename T, typename... Args>
        T& AddOrReplaceComponent(Args&&... args) {
            EQN_CORE_ASSERT(*this, "Invalid entity!");
            auto& registry = m_Scene->Registry();

            if (registry.all_of<T>(m_EntityHandle)) {
                registry.replace<T>(m_EntityHandle, std::forward<Args>(args)...);
            }
            else {
                registry.emplace<T>(m_EntityHandle, std::forward<Args>(args)...);
            }
            return registry.get<T>(m_EntityHandle);
        }

        template<typename T>
        T& GetComponent() const {
            EQN_CORE_ASSERT(HasComponent<T>(), "Entity does not have component!");
            return m_Scene->Registry().get<T>(m_EntityHandle);
        }

        template<typename T>
        T& GetComponent() {
            EQN_CORE_ASSERT(HasComponent<T>(), "Entity does not have component!");
            return m_Scene->Registry().get<T>(m_EntityHandle);
        }

        template<typename T>
        void RemoveComponent() {
            EQN_CORE_ASSERT(HasComponent<T>(), "Entity does not have component!");
            m_Scene->Registry().remove<T>(m_EntityHandle);
        }

        template<typename T>
        bool HasComponent() const {
            return m_Scene->Registry().all_of<T>(m_EntityHandle);
        }

        // Returns a temporary TransformAccess. Writing through Position/Rotation/Scale
        // marks the Transform dirty when the view is destroyed. Prefer this over
        // GetComponent<Transform>() when modifying a Transform from gameplay code.
        Component::TransformAccess GetTransformView()
        {
            EQN_CORE_ASSERT(HasComponent<Component::Transform>(), "Entity does not have a Transform component!");
            return Component::TransformAccess(GetComponent<Component::Transform>());
        }

        // Returns every entity in this entity's scene that owns all of the requested
        // components. Useful for scripts that need to discover other scene entities
        // without reaching into the raw entt registry.
        template<typename... Components>
        std::vector<Entity> GetEntitiesWith() const
        {
            EQN_CORE_ASSERT(m_Scene != nullptr, "Entity is not bound to a Scene!");
            std::vector<Entity> result;
            auto view = m_Scene->Registry().view<Components...>();
            for (entt::entity handle : view)
                result.emplace_back(handle, m_Scene);
            return result;
        }

        template<typename T>
        void CopyComponentIfExists(Entity dest) {
            if (HasComponent<T>()) {
                dest.AddOrReplaceComponent<T>(GetComponent<T>());
            }
        }

        bool IsValid() const {
            return m_Scene && m_Scene->Registry().valid(m_EntityHandle);
        }

        std::string GetName() const;
        void SetName(const std::string& name);

        void SetParent(Entity parent);
        Entity GetParent() const;
        void RemoveParent() { SetParent({}); }
        bool HasParent() const { return GetParent().operator bool(); }
        std::vector<Entity> GetChildren() const;

        Entity GetRoot() const;
        bool IsDescendantOf(Entity potentialAncestor) const;
        bool IsAncestorOf(Entity potentialDescendant) const;

        Scene* GetScene() const { return m_Scene; }

        // Backed by Component::Disabled — survives wrapper rebinds and save/load.
        void SetActive(bool active);
        bool IsActive() const;

        bool operator==(const Entity& other) const {
            return m_EntityHandle == other.m_EntityHandle && m_Scene == other.m_Scene;
        }
        bool operator!=(const Entity& other) const { return !(*this == other); }

        operator bool() const { return m_EntityHandle != entt::null && m_Scene != nullptr; }
        operator entt::entity() const { return m_EntityHandle; }

    private:
        entt::entity m_EntityHandle{ entt::null };
        Scene* m_Scene = nullptr;
        bool isVisible = true;
    };
}
