#pragma once

// Comportements : uniquement des réglages. C'est le GameManager qui les applique.
// Pour créer un nouvel objet de jeu, ajoute le mesh, puis le collider + le comportement.

#include "equinox/scripting/ScriptApi.h"

namespace ProjectScripts
{
    // Le joueur (avec un BoxCollider sur la même entité).
    class PlayerController : public Equinox::Script
    {
        EQN_SCRIPT(PlayerController)

    public:
        EQN_PROPERTY(Equinox::f32, MoveSpeed, 6.0f, EQN_HEADER("Déplacement"));
        EQN_PROPERTY(Equinox::f32, GroundAcceleration, 60.0f);
        EQN_PROPERTY(Equinox::f32, AirAcceleration, 30.0f);
        EQN_PROPERTY(Equinox::f32, JumpHeight, 1.8f, EQN_HEADER("Saut"), EQN_TOOLTIP("En mètres (saut maintenu)"));
        EQN_PROPERTY(Equinox::f32, Gravity, 30.0f);
        EQN_PROPERTY(Equinox::f32, CoyoteTime, 0.1f, EQN_TOOLTIP("Saut encore possible juste après un bord (s)"));
        EQN_PROPERTY(Equinox::f32, JumpBuffer, 0.12f, EQN_TOOLTIP("Saut pressé juste avant d'atterrir (s)"));
        EQN_PROPERTY(Equinox::f32, StompBounce, 9.0f, EQN_TOOLTIP("Rebond après avoir écrasé un ennemi"));
        EQN_PROPERTY(Equinox::f32, DashSpeed, 15.0f, EQN_TOOLTIP("Vitesse de la ruée (Maj gauche)"));
        EQN_PROPERTY(Equinox::f32, DashDuration, 0.18f, EQN_TOOLTIP("Durée de la ruée"));
        EQN_PROPERTY(Equinox::f32, DashCooldown, 1.0f, EQN_TOOLTIP("Recharge de la ruée"));
    };

    // À mettre sur la caméra.
    class CameraRig : public Equinox::Script
    {
        EQN_SCRIPT(CameraRig)

    public:
        EQN_PROPERTY(Equinox::Vec3, Offset, Equinox::Vec3(0.0f, 6.0f, 9.5f), EQN_TOOLTIP("Position par rapport au joueur"));
        EQN_PROPERTY(Equinox::f32, Pitch, -30.0f, EQN_TOOLTIP("Inclinaison (degrés, négatif = vers le bas)"));
        EQN_PROPERTY(Equinox::f32, Smoothing, 8.0f);
        EQN_PROPERTY(Equinox::f32, HeightSmoothing, 4.0f);
        EQN_PROPERTY(Equinox::f32, OrbitSensitivity, 0.22f, EQN_TOOLTIP("Sensibilité en degrés par pixel (clic droit + déplacement)"));
    };

    // Plateforme ou ascenseur : va de sa position de départ à départ + Travel et revient.
    // Avec un BoxCollider.
    class MovingPlatform : public Equinox::Script
    {
        EQN_SCRIPT(MovingPlatform)

    public:
        EQN_PROPERTY(Equinox::Vec3, Travel, Equinox::Vec3(0.0f, 0.0f, -4.0f), EQN_TOOLTIP("Déplacement total"));
        EQN_PROPERTY(Equinox::f32, Period, 4.0f, EQN_TOOLTIP("Durée d'un aller-retour (s)"));
        EQN_PROPERTY(Equinox::f32, Phase, 0.0f, EQN_RANGE(0.0f, 1.0f));
    };

    // Ennemi qui patrouille (avec un SphereCollider). On le bat en lui sautant dessus.
    class Patrol : public Equinox::Script
    {
        EQN_SCRIPT(Patrol)

    public:
        EQN_PROPERTY(Equinox::Vec3, Travel, Equinox::Vec3(3.0f, 0.0f, 0.0f));
        EQN_PROPERTY(Equinox::f32, Period, 3.0f);
        EQN_PROPERTY(Equinox::f32, Phase, 0.0f, EQN_RANGE(0.0f, 1.0f));
    };

    // Objet à ramasser (avec un SphereCollider). Tous doivent l'être pour ouvrir le portail.
    class Collectible : public Equinox::Script
    {
        EQN_SCRIPT(Collectible)
    };

    // Zone mortelle : lave, piques... (avec un BoxCollider)
    class Hazard : public Equinox::Script
    {
        EQN_SCRIPT(Hazard)
    };

    // Trampoline (avec un BoxCollider).
    class JumpPad : public Equinox::Script
    {
        EQN_SCRIPT(JumpPad)

    public:
        EQN_PROPERTY(Equinox::f32, Height, 4.5f, EQN_TOOLTIP("Hauteur du rebond (m)"));
    };

    // Point de réapparition (avec un BoxCollider). Enfants optionnels : "Drapeau", une lumière.
    class Checkpoint : public Equinox::Script
    {
        EQN_SCRIPT(Checkpoint)
    };

    // Sortie du niveau (avec un BoxCollider). Enfants optionnels : "Anneau", "Coeur", une lumière.
    class Goal : public Equinox::Script
    {
        EQN_SCRIPT(Goal)
    };

    // Plateforme qui s'effondre quelques instants après le premier contact.
    class FragilePlatform : public Equinox::Script
    {
        EQN_SCRIPT(FragilePlatform)

    public:
        EQN_PROPERTY(Equinox::f32, WarningTime, 0.65f, EQN_TOOLTIP("Délai avant la chute"));
        EQN_PROPERTY(Equinox::f32, ResetTime, 2.6f, EQN_TOOLTIP("Temps avant la réapparition"));
        EQN_PROPERTY(Equinox::f32, FallDistance, 6.0f, EQN_TOOLTIP("Distance de chute visuelle"));
    };

    // Sceau activable par contact (ou avec E à proximité) ; les sceaux ouvrent les portes de la scène.
    class ToggleSwitch : public Equinox::Script
    {
        EQN_SCRIPT(ToggleSwitch)
    };

    // Porte solide tant que tous les interrupteurs de la scène ne sont pas activés.
    class LockedDoor : public Equinox::Script
    {
        EQN_SCRIPT(LockedDoor)

    public:
        EQN_PROPERTY(Equinox::f32, OpenHeight, 4.5f, EQN_TOOLTIP("Course verticale de l'ouverture"));
    };
}
