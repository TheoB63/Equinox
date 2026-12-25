#pragma once

// Les "composants collider" à ajouter dans l'Inspector (Add Component > script).
// Ils ne font rien seuls : le GameManager les lit et calcule les collisions.

#include "equinox/scripting/ScriptApi.h"

#include "Collision.h"

namespace ProjectScripts
{
    // Boîte alignée sur les axes. Size est exprimée en unités locales : la taille réelle
    // vaut Size x Scale de l'entité. Avec le cube du projet (1x1x1), laisser (1,1,1)
    // fait coller le collider au mesh, et redimensionner le cube redimensionne le collider.
    // La rotation est ignorée.
    class BoxCollider : public Equinox::Script
    {
        EQN_SCRIPT(BoxCollider)

    public:
        EQN_PROPERTY(Equinox::Vec3, Size, Equinox::Vec3(1.0f), EQN_TOOLTIP("Taille locale (multipliée par le Scale)"));
        EQN_PROPERTY(Equinox::Vec3, Offset, Equinox::Vec3(0.0f), EQN_TOOLTIP("Décalage local du centre"));
    };

    // Sphère. Rayon réel = Radius x plus grand Scale de l'entité.
    class SphereCollider : public Equinox::Script
    {
        EQN_SCRIPT(SphereCollider)

    public:
        EQN_PROPERTY(Equinox::f32, Radius, 0.5f, EQN_TOOLTIP("Rayon local (multiplié par le Scale)"));
    };

    // Position et échelle "monde" d'une entité : on remonte les parents (translation et
    // échelle seulement, les rotations des parents sont ignorées).
    inline void WorldPositionScale(Equinox::Entity e, Equinox::Vec3& position, Equinox::Vec3& scale)
    {
        const auto& local = e.GetComponent<Equinox::Component::Transform>();
        position = local.Position;
        scale = local.Scale;

        for (Equinox::Entity p = e.GetParent(); p; p = p.GetParent())
        {
            const auto& parent = p.GetComponent<Equinox::Component::Transform>();
            position = parent.Position + parent.Scale * position;
            scale *= parent.Scale;
        }
    }

    inline Box WorldBox(Equinox::Entity e, const BoxCollider& collider)
    {
        Equinox::Vec3 position, scale;
        WorldPositionScale(e, position, scale);
        return Box{position + scale * collider.Offset, glm::abs(scale * collider.Size) * 0.5f};
    }

    inline float WorldRadius(Equinox::Entity e, const SphereCollider& collider)
    {
        Equinox::Vec3 position, scale;
        WorldPositionScale(e, position, scale);
        const Equinox::Vec3 s = glm::abs(scale);
        return collider.Radius * glm::max(s.x, glm::max(s.y, s.z));
    }
}
