#pragma once

// Collisions "faites main" : boîtes alignées sur les axes (AABB) et sphères.
// Ce fichier ne dépend que des maths du moteur : il est réutilisable dans n'importe quel jeu.

#include "equinox/core/types/EquinoxMath.h"

#include <cstddef>
#include <vector>

namespace ProjectScripts
{
    struct Box
    {
        Equinox::Vec3 Center = Equinox::Vec3(0.0f);
        Equinox::Vec3 Half = Equinox::Vec3(0.5f); // demi-tailles

        Equinox::Vec3 Min() const { return Center - Half; }
        Equinox::Vec3 Max() const { return Center + Half; }
    };

    namespace Collision
    {
        // Tolérance : deux boîtes qui ne font que se toucher (perso posé sur le sol,
        // collé à un mur) ne comptent pas comme une collision.
        inline constexpr float kSkin = 0.001f;

        // Boîte contre boîte
        inline bool Overlap(const Box& a, const Box& b)
        {
            const Equinox::Vec3 distance = glm::abs(a.Center - b.Center);
            const Equinox::Vec3 reach = a.Half + b.Half - Equinox::Vec3(kSkin);
            return distance.x < reach.x && distance.y < reach.y && distance.z < reach.z;
        }

        // Boîte contre sphère
        inline bool Overlap(const Box& box, const Equinox::Vec3& center, float radius)
        {
            const Equinox::Vec3 closest = glm::clamp(center, box.Min(), box.Max());
            const Equinox::Vec3 d = center - closest;
            return glm::dot(d, d) < radius * radius;
        }

        // Déplace `body` sur UN seul axe (0 = X, 1 = Y, 2 = Z) et l'arrête contre les
        // solides. Traiter les axes un par un permet de "glisser" le long des murs.
        // Retourne l'indice du solide touché, ou -1.
        inline int MoveAxis(Box& body, int axis, float delta, const std::vector<Box>& solids)
        {
            if (delta == 0.0f)
                return -1;

            body.Center[axis] += delta;
            int hit = -1;

            for (std::size_t i = 0; i < solids.size(); ++i)
            {
                const Box& s = solids[i];
                if (!Overlap(body, s))
                    continue;

                body.Center[axis] = delta > 0.0f
                                        ? s.Center[axis] - s.Half[axis] - body.Half[axis]
                                        : s.Center[axis] + s.Half[axis] + body.Half[axis];
                hit = static_cast<int>(i);
            }
            return hit;
        }

        // Cherche un sol juste sous les pieds (à `maxGap` près). Retourne l'indice ou -1.
        inline int FindGround(const Box& body, const std::vector<Box>& solids, float maxGap)
        {
            Box probe = body;
            probe.Center.y -= maxGap;

            int best = -1;
            float bestTop = 0.0f;
            for (std::size_t i = 0; i < solids.size(); ++i)
            {
                const Box& s = solids[i];
                const float top = s.Max().y;
                if (!Overlap(probe, s) || top > body.Min().y + 0.05f) // un mur n'est pas un sol
                    continue;

                if (best < 0 || top > bestTop)
                {
                    best = static_cast<int>(i);
                    bestTop = top;
                }
            }
            return best;
        }

        // Ressort `body` d'un solide qui l'a percuté (plateforme en mouvement) par le
        // chemin le plus court.
        inline bool PushOut(Box& body, const Box& solid)
        {
            if (!Overlap(body, solid))
                return false;

            int axis = 0;
            float push = 0.0f;
            float best = 1.0e9f;
            for (int a = 0; a < 3; ++a)
            {
                const float forward = solid.Max()[a] - body.Min()[a];  // sortir vers +
                const float backward = body.Max()[a] - solid.Min()[a]; // sortir vers -
                if (forward < best) { best = forward; axis = a; push = forward; }
                if (backward < best) { best = backward; axis = a; push = -backward; }
            }
            body.Center[axis] += push;
            return true;
        }
    }
}
