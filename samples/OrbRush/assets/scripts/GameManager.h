#pragma once

// LE script qui fait tourner le jeu : physique du joueur, collisions, ennemis,
// plateformes, règles (orbes, portail, mort, victoire) et caméra.
// Tous les autres scripts ne sont que des réglages.
//
// Pourquoi un seul "cerveau" ? Le moteur exécute les OnUpdate en parallèle (un job par
// entité). Si chaque objet se déplaçait lui-même, ils se liraient et s'écriraient en même
// temps (data race). Ici une seule chaîne de calcul, dans un ordre maîtrisé.
//
// Règle à respecter dans l'éditeur : le joueur, la caméra, les orbes, les ennemis et
// les plateformes mobiles restent à la racine de la hiérarchie (pas de parent).

#include "equinox/scene/Components.h"
#include "equinox/scripting/ScriptApi.h"
#include "equinox/core/EditorHooks.h"

#include "Behaviours.h"
#include "Colliders.h"
#include "Collision.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <vector>

namespace ProjectScripts
{
    class GameManager : public Equinox::Script
    {
        EQN_SCRIPT(GameManager)

    public:
        EQN_PROPERTY(Equinox::f32, KillHeight, -6.0f, EQN_TOOLTIP("Sous cette hauteur (Y), le joueur meurt"));
        EQN_PROPERTY(Equinox::f32, RespawnDelay, 0.7f, EQN_TOOLTIP("Durée de l'animation de mort (s)"));
        EQN_PROPERTY(std::string, NextScene, "", EQN_TOOLTIP("Scene suivante, chemin relatif au projet"));

    private:
        using Vec3 = Equinox::Vec3;
        using Entity = Equinox::Entity;
        using Transform = Equinox::Component::Transform;
        using PointLight = Equinox::Component::PointLight;

        enum class State { Playing, Dying, Won };

        static constexpr float kMaxStep = 1.0f / 120.0f; // sous-pas physiques
        static constexpr float kMaxFallSpeed = 25.0f;

        struct Mover { Entity E; const MovingPlatform* Config; const BoxCollider* Collider; Vec3 Home; };
        struct Orb { Entity E; Vec3 Home; Vec3 HomeScale; float Radius; float HomeLight; Entity Light; bool Collected; int Slot; };
        struct Enemy { Entity E; const Patrol* Config; Vec3 Home; Vec3 HomeScale; float Radius; bool Alive; float DeadTime; float Yaw; };
        struct Pad { Entity E; Box Shape; float Height; Vec3 HomeScale; float Anim; };
        struct Check { Box Shape; Entity Flag; Entity Light; Vec3 FlagHome; float HomeLight; bool Active; };
        struct Portal { Box Shape; Entity Ring; Entity Core; Entity Light; Vec3 RingScale; Vec3 CoreScale; float HomeLight; };
        struct Fragile { Entity E; const BoxCollider* Collider; Box Shape; Vec3 Home; Vec3 HomeScale; std::size_t SolidIndex; float Warning; float Reset; float FallDistance; float Timer; bool Triggered; };
        struct Toggle { Entity E; Box Shape; Vec3 HomeScale; bool Active; };
        struct Gate { Entity E; const LockedDoor* Config; const BoxCollider* Collider; Box Shape; Vec3 Home; Vec3 HomeScale; std::size_t SolidIndex; float OpenTimer; bool Open; };

    public:
        void OnReload() override { m_ReloadedWhilePlaying = true; }

        void Start() override
        {
            // Après un hot-reload pendant Play, le niveau est à moitié joué : impossible
            // de retrouver les positions de départ. Stop restaure la scène.
            if (m_ReloadedWhilePlaying)
            {
                EQN_CORE_WARN("[Jeu] Scripts recharges pendant Play : fais Stop puis Play pour reprendre");
                return;
            }

            BuildWorld();
            if (!m_Ready)
                return;

            ResetGame();
            EQN_CORE_INFO("[Jeu] Ramasse les {} orbes puis entre dans le portail. "
                          "ZQSD/fleches : bouger, Espace : sauter, Maj : ruer, "
                          "clic droit ou J/L : orbiter, E : sceaux, R : recommencer", m_Orbs.size());
            if (!m_Toggles.empty())
                EQN_CORE_INFO("[Jeu] Tourne autour de l'obelisque pour reperer les deux sceaux; approche-toi et appuie sur E.");
        }

        void OnUpdate() override
        {
            if (!m_Ready)
                return;

            const float dt = glm::min(Equinox::Time::DeltaTime(), 0.05f);
            if (dt <= 0.0f)
                return;

            ReadInput();
            if (m_RestartPressed)
            {
                ResetGame();
                EQN_CORE_INFO("[Jeu] Niveau recommence");
                return;
            }

            const int steps = glm::max(1, static_cast<int>(std::ceil(dt / kMaxStep)));
            const float h = dt / static_cast<float>(steps);
            for (int i = 0; i < steps; ++i)
                Step(h);

            UpdateVisuals(dt);
            UpdateCamera(dt, false);

            if (m_State == State::Won && m_WinRotationDegrees >= 720.0f && !m_SceneChangeQueued && !NextScene.empty())
            {
                if (auto* hooks = Equinox::EditorHooks::Get(); hooks && hooks->RequestSceneLoad(NextScene))
                {
                    m_SceneChangeQueued = true;
                    EQN_CORE_INFO("[Jeu] Deux tours de camera : chargement de la scene suivante");
                }
            }
        }

    private:
        // ───────────────────────────── Construction du niveau ─────────────────────────────

        template <typename T>
        static T* Find(Entity e)
        {
            if (!e.HasComponent<Equinox::Component::ScriptContainer>())
                return nullptr;

            for (auto& script : e.GetComponent<Equinox::Component::ScriptContainer>().Instances)
                if (script && std::strcmp(script->GetTypeName(), T::StaticTypeName()) == 0)
                    return static_cast<T*>(script.get());
            return nullptr;
        }

        static Transform& Tr(Entity e) { return e.GetComponent<Transform>(); }

        static bool MouseButtonPressed(int button)
        {
            // Compatibilité avec les anciens headers, où l'API brute n'existe pas encore.
#ifdef EQN_HAS_RAW_MOUSE_INPUT
            return Equinox::Input::IsMouseButtonPressedRaw(button);
#else
            return Equinox::Input::IsMouseButtonPressed(button);
#endif
        }

        static Entity Child(Entity parent, const char* name)
        {
            for (Entity child : parent.GetChildren())
                if (child.GetName() == name)
                    return child;
            return {};
        }

        static Entity LightChild(Entity parent)
        {
            for (Entity child : parent.GetChildren())
                if (child.HasComponent<PointLight>())
                    return child;
            return {};
        }

        static float LightOf(Entity e)
        {
            return (e && e.HasComponent<PointLight>()) ? e.GetComponent<PointLight>().Intensity : 0.0f;
        }

        static void SetLight(Entity e, float intensity)
        {
            if (e && e.HasComponent<PointLight>())
                e.GetComponent<PointLight>().Intensity = intensity;
        }

        static void RequireRoot(Entity e)
        {
            if (e.GetParent())
                EQN_CORE_WARN("[Jeu] '{}' a un parent : mets-le a la racine de la hierarchie", e.GetName());
        }

        void BuildWorld()
        {
            m_Ready = false;
            m_Player = {};
            m_Camera = {};
            m_PlayerConfig = nullptr;
            m_PlayerCollider = nullptr;
            m_Rig = nullptr;
            m_Solids.clear();
            m_Movers.clear();
            m_Orbs.clear();
            m_Enemies.clear();
            m_Hazards.clear();
            m_Pads.clear();
            m_Checks.clear();
            m_Portals.clear();
            m_Fragiles.clear();
            m_Toggles.clear();
            m_Gates.clear();

            for (Entity e : entity.GetEntitiesWith<Equinox::Component::ScriptContainer>())
            {
                if (const auto* player = Find<PlayerController>(e))
                {
                    RequireRoot(e);
                    m_Player = e;
                    m_PlayerConfig = player;
                    m_PlayerCollider = Find<BoxCollider>(e);
                    continue;
                }
                if (const auto* rig = Find<CameraRig>(e))
                {
                    RequireRoot(e);
                    m_Camera = e;
                    m_Rig = rig;
                    continue;
                }
                if (Find<Collectible>(e))
                {
                    RequireRoot(e);
                    const auto* sphere = Find<SphereCollider>(e);
                    const float radius = sphere ? WorldRadius(e, *sphere) : 0.35f;
                    const Entity light = LightChild(e);
                    m_Orbs.push_back({e, Tr(e).Position, Tr(e).Scale, radius, LightOf(light), light, false, 0});
                    continue;
                }
                if (const auto* patrol = Find<Patrol>(e))
                {
                    RequireRoot(e);
                    const auto* sphere = Find<SphereCollider>(e);
                    const float radius = sphere ? WorldRadius(e, *sphere) : 0.4f;
                    m_Enemies.push_back({e, patrol, Tr(e).Position, Tr(e).Scale, radius, true, 0.0f, 0.0f});
                    continue;
                }

                const auto* box = Find<BoxCollider>(e);
                if (!box)
                    continue;

                if (Tr(e).Rotation != Vec3(0.0f))
                    EQN_CORE_WARN("[Jeu] '{}' est tourne : sa collision reste alignee sur les axes", e.GetName());

                if (Find<ToggleSwitch>(e))
                {
                    const Box shape = WorldBox(e, *box);
                    m_Solids.push_back(shape);
                    m_Toggles.push_back({e, shape, Tr(e).Scale, false});
                }
                else if (const auto* fragile = Find<FragilePlatform>(e))
                {
                    const std::size_t solid = m_Solids.size();
                    const Box shape = WorldBox(e, *box);
                    m_Solids.push_back(shape);
                    m_Fragiles.push_back({e, box, shape, Tr(e).Position, Tr(e).Scale, solid,
                                          fragile->WarningTime, fragile->ResetTime, fragile->FallDistance, 0.0f, false});
                }
                else if (const auto* door = Find<LockedDoor>(e))
                {
                    const std::size_t solid = m_Solids.size();
                    const Box shape = WorldBox(e, *box);
                    m_Solids.push_back(shape);
                    m_Gates.push_back({e, door, box, shape, Tr(e).Position, Tr(e).Scale, solid, 0.0f, false});
                }
                else if (const auto* platform = Find<MovingPlatform>(e))
                {
                    RequireRoot(e);
                    m_Movers.push_back({e, platform, box, Tr(e).Position});
                }
                else if (Find<Hazard>(e))
                    m_Hazards.push_back(WorldBox(e, *box));
                else if (const auto* pad = Find<JumpPad>(e))
                    m_Pads.push_back({e, WorldBox(e, *box), pad->Height, Tr(e).Scale, 0.0f});
                else if (Find<Checkpoint>(e))
                {
                    const Entity flag = Child(e, "Drapeau");
                    const Entity light = LightChild(e);
                    const Vec3 flagHome = flag ? Tr(flag).Position : Vec3(0.0f);
                    m_Checks.push_back({WorldBox(e, *box), flag, light, flagHome, LightOf(light), false});
                }
                else if (Find<Goal>(e))
                {
                    const Entity ring = Child(e, "Anneau");
                    const Entity core = Child(e, "Coeur");
                    const Entity light = LightChild(e);
                    m_Portals.push_back({WorldBox(e, *box), ring, core, light,
                                         ring ? Tr(ring).Scale : Vec3(1.0f),
                                         core ? Tr(core).Scale : Vec3(1.0f), LightOf(light)});
                }
                else
                    m_Solids.push_back(WorldBox(e, *box)); // décor solide
            }

            // Les plateformes mobiles sont rangées à la fin de la liste des solides.
            m_FirstMover = m_Solids.size();
            for (const Mover& m : m_Movers)
                m_Solids.push_back(WorldBox(m.E, *m.Collider));

            if (!m_Player || !m_PlayerConfig || !m_PlayerCollider)
            {
                EQN_CORE_ERROR("[Jeu] Il faut une entite avec PlayerController ET BoxCollider");
                return;
            }

            m_PlayerHomeScale = Tr(m_Player).Scale;
            m_PlayerOffset = m_PlayerHomeScale * m_PlayerCollider->Offset;
            m_Body.Half = glm::abs(m_PlayerHomeScale * m_PlayerCollider->Size) * 0.5f;
            m_Spawn = Tr(m_Player).Position + m_PlayerOffset;
            m_Ready = true;
        }

        // ───────────────────────────── Partie ─────────────────────────────────────────────

        void ResetGame()
        {
            m_State = State::Playing;
            m_Clock = 0.0f;
            m_PlayTime = 0.0f;
            m_Deaths = 0;
            m_Collected = 0;
            m_PortalOpen = 0.0f;
            m_PortalHint = false;
            m_CameraYaw = 0.0f;
            m_WinRotationDegrees = 0.0f;
            m_SceneChangeQueued = false;
            m_DashTime = 0.0f;
            m_DashCooldown = 0.0f;
            m_DashHeld = false;
            m_InteractHeld = false;
            m_MouseRotating = false;
            m_LastMousePosition = Equinox::Input::GetMousePosition();

            for (std::size_t i = 0; i < m_Movers.size(); ++i)
            {
                Mover& m = m_Movers[i];
                Tr(m.E).Position = m.Home + m.Config->Travel * PingPong(0.0f, m.Config->Period, m.Config->Phase);
                m_Solids[m_FirstMover + i] = WorldBox(m.E, *m.Collider);
            }
            for (Orb& orb : m_Orbs)
            {
                orb.Collected = false;
                Tr(orb.E).Position = orb.Home;
                Tr(orb.E).Scale = orb.HomeScale;
                SetLight(orb.Light, orb.HomeLight);
            }
            for (Enemy& enemy : m_Enemies)
            {
                enemy.Alive = true;
                enemy.DeadTime = 0.0f;
                Tr(enemy.E).Position = enemy.Home + enemy.Config->Travel *
                                           PingPong(0.0f, enemy.Config->Period, enemy.Config->Phase);
                Tr(enemy.E).Scale = enemy.HomeScale;
            }
            for (Check& check : m_Checks)
            {
                check.Active = false;
                if (check.Flag)
                    Tr(check.Flag).Position = check.FlagHome;
                SetLight(check.Light, check.HomeLight);
            }
            for (Pad& pad : m_Pads)
                pad.Anim = 0.0f;
            for (Fragile& f : m_Fragiles)
            {
                f.Triggered = false;
                f.Timer = 0.0f;
                Tr(f.E).Position = f.Home;
                Tr(f.E).Scale = f.HomeScale;
                m_Solids[f.SolidIndex] = WorldBox(f.E, *f.Collider);
            }
            for (Toggle& t : m_Toggles)
            {
                t.Active = false;
                Tr(t.E).Scale = t.HomeScale;
            }
            for (Gate& g : m_Gates)
            {
                g.Open = false;
                g.OpenTimer = 0.0f;
                Tr(g.E).Position = g.Home;
                Tr(g.E).Scale = g.HomeScale;
                m_Solids[g.SolidIndex] = g.Shape;
            }

            m_Respawn = m_Spawn;
            m_Yaw = 0.0f; // face à la caméra au départ
            m_Squash = Vec3(1.0f);
            PlacePlayer(m_Spawn);
            UpdateVisuals(0.0f);
            UpdateCamera(0.0f, true);
        }

        void PlacePlayer(const Vec3& center)
        {
            m_Body.Center = center;
            m_Velocity = Vec3(0.0f);
            m_Grounded = false;
            m_GroundMover = -1;
            m_Coyote = 0.0f;
            m_JumpBuffer = 0.0f;
            m_Jumping = false;
            m_DashTime = 0.0f;
            m_DashDirection = Vec3(0.0f);
        }

        void ReadInput()
        {
            using Equinox::Input;
            using Equinox::Key;

            const Equinox::Vec2 mouse = Input::GetMousePosition();
            const bool rotateCamera = MouseButtonPressed(static_cast<int>(Key::RightMouse));
            if (rotateCamera && m_MouseRotating && m_Rig)
                m_CameraYaw -= (mouse.x - m_LastMousePosition.x) * m_Rig->OrbitSensitivity;
            m_MouseRotating = rotateCamera;
            m_LastMousePosition = mouse;
            const float turn = Equinox::Time::DeltaTime() * 120.0f;
            if (Input::IsKeyPressed(Key::J)) m_CameraYaw -= turn;
            if (Input::IsKeyPressed(Key::L)) m_CameraYaw += turn;

            // Les codes de touches sont physiques : W/A/S/D = Z/Q/S/D sur un clavier AZERTY.
            float x = 0.0f, z = 0.0f;
            if (Input::IsKeyPressed(Key::D) || Input::IsKeyPressed(Key::Right)) x += 1.0f;
            if (Input::IsKeyPressed(Key::A) || Input::IsKeyPressed(Key::Left)) x -= 1.0f;
            if (Input::IsKeyPressed(Key::S) || Input::IsKeyPressed(Key::Down)) z += 1.0f;
            if (Input::IsKeyPressed(Key::W) || Input::IsKeyPressed(Key::Up)) z -= 1.0f;
            Vec3 localMove(x, 0.0f, z);
            if (glm::dot(localMove, localMove) > 1.0f)
                localMove = glm::normalize(localMove);
            const float yaw = glm::radians(m_CameraYaw);
            m_Move = Vec3(std::cos(yaw) * localMove.x + std::sin(yaw) * localMove.z, 0.0f,
                          -std::sin(yaw) * localMove.x + std::cos(yaw) * localMove.z);

            const bool jump = Input::IsKeyPressed(Key::Space);
            // GLFW codes bruts pour rester compatible avec les versions sans noms dans enum Key.
            const bool dash = Input::IsKeyPressed(340) || Input::IsKeyPressed(344);
            const bool restart = Input::IsKeyPressed(Key::R);
            const bool interact = Input::IsKeyPressed(Key::E);
            if (jump && !m_JumpHeld)
                m_JumpBuffer = m_PlayerConfig->JumpBuffer;
            m_RestartPressed = restart && !m_RestartHeld;
            m_DashPressed = dash && !m_DashHeld;
            m_InteractPressed = interact && !m_InteractHeld;
            m_JumpHeld = jump;
            m_DashHeld = dash;
            m_InteractHeld = interact;
            m_RestartHeld = restart;
        }

        void Step(float h)
        {
            m_Clock += h;
            UpdateMovers();
            UpdateEnemies(h);

            switch (m_State)
            {
            case State::Playing:
                m_PlayTime += h;
                UpdatePlayer(h);
                UpdateMechanics(h);
                CheckInteractions();
                break;

            case State::Dying:
                m_StateTime -= h;
                if (m_StateTime <= 0.0f)
                    Respawn();
                break;

            case State::Won: // petite danse de victoire : on rebondit sur place
                m_Velocity.x = m_Velocity.z = 0.0f;
                if (m_Grounded)
                {
                    m_Velocity.y = 6.0f;
                    m_Squash = Vec3(0.8f, 1.25f, 0.8f);
                }
                MoveBody(h);
                break;
            }
        }

        // 0 → 1 → 0 en douceur sur une période.
        static float PingPong(float time, float period, float phase)
        {
            const float t = time / glm::max(period, 0.1f) + phase;
            return 0.5f - 0.5f * std::cos(t * 6.2831853f);
        }

        void UpdateMovers()
        {
            for (std::size_t i = 0; i < m_Movers.size(); ++i)
            {
                Mover& m = m_Movers[i];
                Transform& t = Tr(m.E);
                const Vec3 next = m.Home + m.Config->Travel * PingPong(m_Clock, m.Config->Period, m.Config->Phase);
                const Vec3 delta = next - t.Position;
                t.Position = next;
                m_Solids[m_FirstMover + i].Center += delta;

                // Le joueur posé dessus est transporté.
                if (m_State != State::Dying && m_GroundMover == static_cast<int>(i))
                    m_Body.Center += delta;
            }

            // Une plateforme qui percute le joueur le repousse.
            if (m_State != State::Dying)
                for (std::size_t i = m_FirstMover; i < m_Solids.size(); ++i)
                    Collision::PushOut(m_Body, m_Solids[i]);
        }

        void UpdateEnemies(float h)
        {
            for (Enemy& enemy : m_Enemies)
            {
                if (!enemy.Alive)
                    continue;

                Transform& t = Tr(enemy.E);
                const Vec3 next = enemy.Home + enemy.Config->Travel *
                                      PingPong(m_Clock, enemy.Config->Period, enemy.Config->Phase);
                const Vec3 delta = next - t.Position;
                t.Position = next;

                if (delta.x * delta.x + delta.z * delta.z > 1.0e-10f)
                    enemy.Yaw = LerpAngle(enemy.Yaw, glm::degrees(std::atan2(delta.x, delta.z)),
                                          1.0f - std::exp(-12.0f * h));
                t.Rotation.y = enemy.Yaw;
            }
        }

        void MoveBody(float h)
        {
            const PlayerController& cfg = *m_PlayerConfig;
            m_Velocity.y = glm::max(m_Velocity.y - cfg.Gravity * h, -kMaxFallSpeed);

            if (Collision::MoveAxis(m_Body, 0, m_Velocity.x * h, m_Solids) >= 0)
                m_Velocity.x = 0.0f;
            if (Collision::MoveAxis(m_Body, 2, m_Velocity.z * h, m_Solids) >= 0)
                m_Velocity.z = 0.0f;

            const float fallSpeed = -m_Velocity.y;
            if (Collision::MoveAxis(m_Body, 1, m_Velocity.y * h, m_Solids) >= 0)
                m_Velocity.y = 0.0f;

            const bool wasGrounded = m_Grounded;
            const int ground = m_Velocity.y <= 0.0f ? Collision::FindGround(m_Body, m_Solids, 0.02f) : -1;
            m_Grounded = ground >= 0;
            m_GroundMover = -1;

            if (m_Grounded)
            {
                m_Body.Center.y = m_Solids[ground].Max().y + m_Body.Half.y;
                m_Velocity.y = 0.0f;
                if (static_cast<std::size_t>(ground) >= m_FirstMover)
                    m_GroundMover = ground - static_cast<int>(m_FirstMover);
                if (!wasGrounded && fallSpeed > 5.0f)
                    m_Squash = Vec3(1.25f, 0.75f, 1.25f); // atterrissage
            }
        }

        void UpdatePlayer(float h)
        {
            const PlayerController& cfg = *m_PlayerConfig;

            m_DashCooldown = glm::max(0.0f, m_DashCooldown - h);
            if (m_DashPressed && m_DashCooldown <= 0.0f)
            {
                Vec3 direction = m_Move;
                if (glm::dot(direction, direction) < 0.01f)
                {
                    const float yaw = glm::radians(m_CameraYaw);
                    direction = Vec3(-std::sin(yaw), 0.0f, -std::cos(yaw));
                }
                m_DashDirection = glm::normalize(direction);
                m_DashTime = glm::max(0.05f, cfg.DashDuration);
                m_DashCooldown = glm::max(0.1f, cfg.DashCooldown);
                m_Jumping = false;
                EQN_CORE_INFO("[Jeu] Ruée !");
            }

            if (m_DashTime > 0.0f)
            {
                m_DashTime = glm::max(0.0f, m_DashTime - h);
                m_Velocity.x = m_DashDirection.x * cfg.DashSpeed;
                m_Velocity.z = m_DashDirection.z * cfg.DashSpeed;
            }
            else
            {
                // Vitesse horizontale : on tend vers la vitesse voulue.
                const Vec3 wanted = m_Move * cfg.MoveSpeed;
                const float accel = (m_Grounded ? cfg.GroundAcceleration : cfg.AirAcceleration) * h;
                const Vec3 change = wanted - Vec3(m_Velocity.x, 0.0f, m_Velocity.z);
                const float length = glm::length(change);
                const Vec3 applied = length > accel ? change * (accel / length) : change;
                m_Velocity.x += applied.x;
                m_Velocity.z += applied.z;
            }

            // Saut (avec "coyote time" et mémoire du bouton).
            m_Coyote = m_Grounded ? cfg.CoyoteTime : m_Coyote - h;
            if (m_JumpBuffer > 0.0f && m_Coyote > 0.0f)
            {
                m_Velocity.y = std::sqrt(2.0f * cfg.Gravity * cfg.JumpHeight);
                m_JumpBuffer = 0.0f;
                m_Coyote = 0.0f;
                m_Grounded = false;
                m_GroundMover = -1;
                m_Jumping = true;
                m_Squash = Vec3(0.8f, 1.25f, 0.8f);
            }
            m_JumpBuffer -= h;

            // Saut court si on relâche Espace tôt.
            if (m_Jumping && !m_JumpHeld && m_Velocity.y > 0.0f)
            {
                m_Velocity.y *= 0.45f;
                m_Jumping = false;
            }
            if (m_Velocity.y <= 0.0f)
                m_Jumping = false;

            MoveBody(h);

            if (m_Body.Center.y < KillHeight)
                Die("Tombe dans le vide");
        }

        void Bounce(float speed)
        {
            m_Velocity.y = speed;
            m_Grounded = false;
            m_GroundMover = -1;
            m_Jumping = false;
            m_Coyote = 0.0f;
        }

        void UpdateMechanics(float h)
        {
            for (Toggle& toggle : m_Toggles)
            {
                if (toggle.Active ||
                    !Collision::Overlap(m_Body, toggle.Shape.Center, glm::length(toggle.Shape.Half) + 0.8f))
                    continue;
                toggle.Active = true;
                Tr(toggle.E).Scale.y = toggle.HomeScale.y * 0.35f;
                EQN_CORE_INFO("[Jeu] Interrupteur active !");
            }

            const bool allSwitches = !m_Toggles.empty() &&
                std::all_of(m_Toggles.begin(), m_Toggles.end(), [](const Toggle& t) { return t.Active; });
            for (Gate& gate : m_Gates)
            {
                if (!gate.Open && allSwitches)
                {
                    gate.Open = true;
                    gate.OpenTimer = 0.0f;
                    EQN_CORE_INFO("[Jeu] Les portes s'ouvrent !");
                }
                if (gate.Open)
                {
                    gate.OpenTimer += h;
                    const float t = glm::clamp(gate.OpenTimer / 0.55f, 0.0f, 1.0f);
                    Tr(gate.E).Position = gate.Home + Vec3(0.0f, gate.Config->OpenHeight * t, 0.0f);
                    Tr(gate.E).Scale = gate.HomeScale * Vec3(1.0f, 1.0f - t * 0.98f, 1.0f);
                    m_Solids[gate.SolidIndex] = Box{Vec3(0.0f, -10000.0f, 0.0f), Vec3(0.0f)};
                }
            }

            for (Fragile& f : m_Fragiles)
            {
                const Vec3 separation = glm::abs(m_Body.Center - f.Shape.Center);
                const bool standingOnTop = m_Grounded &&
                    separation.x < m_Body.Half.x + f.Shape.Half.x &&
                    separation.z < m_Body.Half.z + f.Shape.Half.z &&
                    std::abs(m_Body.Min().y - f.Shape.Max().y) < 0.08f;
                if (!f.Triggered && standingOnTop)
                {
                    f.Triggered = true;
                    f.Timer = 0.0f;
                }
                if (!f.Triggered)
                    continue;

                f.Timer += h;
                if (f.Timer < f.Warning)
                {
                    const float shake = 0.88f + 0.08f * std::sin(f.Timer * 42.0f);
                    Tr(f.E).Scale = f.HomeScale * Vec3(1.0f, shake, 1.0f);
                    m_Solids[f.SolidIndex] = WorldBox(f.E, *f.Collider);
                }
                else if (f.Timer < f.Warning + 0.25f)
                {
                    const float drop = (f.Timer - f.Warning) / 0.25f;
                    Tr(f.E).Position = f.Home - Vec3(0.0f, f.FallDistance * drop, 0.0f);
                    Tr(f.E).Scale = f.HomeScale * Vec3(1.0f, 1.0f - drop, 1.0f);
                    m_Solids[f.SolidIndex] = WorldBox(f.E, *f.Collider);
                }
                else if (f.Timer < f.Warning + 0.25f + f.Reset)
                {
                    Tr(f.E).Position = f.Home - Vec3(0.0f, f.FallDistance, 0.0f);
                    Tr(f.E).Scale = f.HomeScale * Vec3(1.0f, 0.01f, 1.0f);
                    m_Solids[f.SolidIndex] = Box{Vec3(0.0f, -10000.0f, 0.0f), Vec3(0.0f)};
                }
                else
                {
                    f.Triggered = false;
                    f.Timer = 0.0f;
                    Tr(f.E).Position = f.Home;
                    Tr(f.E).Scale = f.HomeScale;
                    m_Solids[f.SolidIndex] = WorldBox(f.E, *f.Collider);
                }
            }
        }

        void CheckInteractions()
        {
            if (m_State != State::Playing)
                return;

            for (Orb& orb : m_Orbs)
            {
                if (orb.Collected || !Collision::Overlap(m_Body, Tr(orb.E).Position, orb.Radius))
                    continue;
                orb.Collected = true;
                orb.Slot = m_Collected++;
                SetLight(orb.Light, orb.HomeLight * 0.15f);
                EQN_CORE_INFO("[Jeu] Orbe {}/{}", m_Collected, m_Orbs.size());
                if (m_Collected == static_cast<int>(m_Orbs.size()))
                    EQN_CORE_INFO("[Jeu] Toutes les orbes ! Le portail s'ouvre.");
            }

            for (Enemy& enemy : m_Enemies)
            {
                if (!enemy.Alive)
                    continue;
                const Vec3 center = Tr(enemy.E).Position;
                if (!Collision::Overlap(m_Body, center, enemy.Radius))
                    continue;

                // Sauter dessus = l'écraser ; le toucher de côté = perdre.
                if (m_Velocity.y < 0.0f && m_Body.Min().y > center.y - enemy.Radius * 0.1f)
                {
                    enemy.Alive = false;
                    enemy.DeadTime = 0.0f;
                    Bounce(m_PlayerConfig->StompBounce * (m_JumpHeld ? 1.3f : 1.0f));
                    m_Squash = Vec3(0.8f, 1.25f, 0.8f);
                    EQN_CORE_INFO("[Jeu] Ennemi ecrase !");
                }
                else
                {
                    Die("Touche par un ennemi");
                    return;
                }
            }

            for (const Box& hazard : m_Hazards)
                if (Collision::Overlap(m_Body, hazard))
                {
                    Die("Aie, ca brule");
                    return;
                }

            for (Pad& pad : m_Pads)
                if (m_Velocity.y <= 0.5f && Collision::Overlap(m_Body, pad.Shape))
                {
                    Bounce(std::sqrt(2.0f * m_PlayerConfig->Gravity * pad.Height));
                    m_Squash = Vec3(0.7f, 1.35f, 0.7f);
                    pad.Anim = 1.0f;
                }

            for (Check& check : m_Checks)
                if (!check.Active && Collision::Overlap(m_Body, check.Shape))
                {
                    for (Check& other : m_Checks)
                        other.Active = false;
                    check.Active = true;
                    m_Respawn = Vec3(check.Shape.Center.x, check.Shape.Min().y + m_Body.Half.y,
                                     check.Shape.Center.z);
                    EQN_CORE_INFO("[Jeu] Checkpoint !");
                }

            bool inPortal = false;
            for (const Portal& portal : m_Portals)
                inPortal = inPortal || Collision::Overlap(m_Body, portal.Shape);

            if (inPortal && m_Collected == static_cast<int>(m_Orbs.size()))
                Win();
            else if (inPortal && !m_PortalHint)
                EQN_CORE_INFO("[Jeu] Le portail est ferme : il manque {} orbe(s)",
                              static_cast<int>(m_Orbs.size()) - m_Collected);
            m_PortalHint = inPortal;
        }

        void Die(const char* reason)
        {
            if (m_State != State::Playing)
                return;
            m_State = State::Dying;
            m_StateTime = RespawnDelay;
            m_Velocity = Vec3(0.0f);
            m_GroundMover = -1;
            ++m_Deaths;
            EQN_CORE_INFO("[Jeu] {} (mort n.{})", reason, m_Deaths);
        }

        void Respawn()
        {
            m_State = State::Playing;
            PlacePlayer(m_Respawn);
            m_Squash = Vec3(1.4f, 0.5f, 1.4f);
        }

        void Win()
        {
            m_State = State::Won;
            m_WinRotationDegrees = 0.0f;
            m_SceneChangeQueued = false;
            EQN_CORE_INFO("[Jeu] GAGNE en {:.1f} s avec {} mort(s) ! La camera fait deux tours avant le niveau suivant.", m_PlayTime, m_Deaths);
        }

        // ───────────────────────────── Affichage ──────────────────────────────────────────

        static float LerpAngle(float from, float to, float k)
        {
            float diff = std::fmod(to - from, 360.0f);
            if (diff > 180.0f) diff -= 360.0f;
            if (diff < -180.0f) diff += 360.0f;
            return from + diff * k;
        }

        void UpdateVisuals(float dt)
        {
            // Joueur : se tourne vers sa direction, s'écrase et s'étire, pieds au sol.
            Transform& player = Tr(m_Player);
            const float horizontal = m_Velocity.x * m_Velocity.x + m_Velocity.z * m_Velocity.z;
            if (m_State == State::Won)
                m_Yaw += 360.0f * dt;
            else if (horizontal > 0.25f)
                m_Yaw = LerpAngle(m_Yaw, glm::degrees(std::atan2(m_Velocity.x, m_Velocity.z)),
                                  1.0f - std::exp(-15.0f * dt));

            m_Squash = glm::mix(m_Squash, Vec3(1.0f), 1.0f - std::exp(-10.0f * dt));
            const float alive = m_State == State::Dying
                                    ? glm::clamp(m_StateTime / glm::max(RespawnDelay, 0.01f), 0.0f, 1.0f)
                                    : 1.0f;
            player.Position = m_Body.Center - m_PlayerOffset;
            player.Position.y -= m_Body.Half.y * (1.0f - m_Squash.y * alive);
            player.Rotation = Vec3(0.0f, m_Yaw, 0.0f);
            player.Scale = m_PlayerHomeScale * m_Squash * alive;

            // Orbes : flottent et tournent ; une fois prises, elles orbitent autour du joueur.
            const float total = static_cast<float>(glm::max<std::size_t>(m_Orbs.size(), 1));
            for (std::size_t i = 0; i < m_Orbs.size(); ++i)
            {
                Orb& orb = m_Orbs[i];
                Transform& t = Tr(orb.E);
                t.Rotation.y = std::fmod(m_Clock * 120.0f + static_cast<float>(i) * 36.0f, 360.0f);
                if (!orb.Collected)
                {
                    t.Position = orb.Home + Vec3(0.0f, 0.12f * std::sin(m_Clock * 2.5f + static_cast<float>(i)), 0.0f);
                    continue;
                }
                const float angle = m_Clock * 2.0f + 6.2831853f * static_cast<float>(orb.Slot) / total;
                const Vec3 target = m_Body.Center + Vec3(std::cos(angle) * 0.9f, 0.55f + 0.08f * std::sin(angle * 3.0f),
                                                         std::sin(angle) * 0.9f);
                const float k = 1.0f - std::exp(-14.0f * dt);
                t.Position = glm::mix(t.Position, target, k);
                t.Scale = glm::mix(t.Scale, orb.HomeScale * 0.4f, k);
            }

            // Ennemis écrasés : aplatis un instant puis cachés loin sous le niveau.
            for (Enemy& enemy : m_Enemies)
            {
                if (enemy.Alive)
                    continue;
                Transform& t = Tr(enemy.E);
                enemy.DeadTime += dt;
                if (enemy.DeadTime < 0.5f)
                {
                    t.Scale = enemy.HomeScale * Vec3(1.4f, 0.2f, 1.4f);
                    t.Position.y = enemy.Home.y - enemy.Radius * 0.8f;
                }
                else
                {
                    t.Position = enemy.Home + Vec3(0.0f, -100.0f, 0.0f);
                }
            }

            // Trampolines : s'écrasent puis reviennent.
            for (Pad& pad : m_Pads)
            {
                pad.Anim = glm::max(0.0f, pad.Anim - dt * 4.0f);
                Tr(pad.E).Scale = pad.HomeScale * Vec3(1.0f + 0.15f * pad.Anim, 1.0f - 0.6f * pad.Anim,
                                                       1.0f + 0.15f * pad.Anim);
            }

            // Checkpoints : le drapeau monte et la lumière s'allume.
            const float k = 1.0f - std::exp(-6.0f * dt);
            for (const Check& check : m_Checks)
            {
                if (check.Flag)
                {
                    const float height = check.Active ? check.FlagHome.y + 0.95f : check.FlagHome.y;
                    Transform& flag = Tr(check.Flag);
                    flag.Position.y = glm::mix(flag.Position.y, height, k);
                }
                SetLight(check.Light, glm::mix(LightOf(check.Light),
                                               check.Active ? check.HomeLight * 8.0f : check.HomeLight, k));
            }

            // Portail : petit et éteint tant qu'il manque des orbes.
            const bool open = m_Collected == static_cast<int>(m_Orbs.size());
            m_PortalOpen = glm::mix(m_PortalOpen, open ? 1.0f : 0.0f, 1.0f - std::exp(-3.0f * dt));
            const float size = glm::mix(0.45f, 1.0f, m_PortalOpen);
            const float pulse = 1.0f + 0.08f * std::sin(m_Clock * 5.0f);
            for (const Portal& portal : m_Portals)
            {
                if (portal.Ring)
                {
                    Transform& ring = Tr(portal.Ring);
                    ring.Scale = portal.RingScale * size;
                    ring.Rotation.y = 25.0f * std::sin(m_Clock * 1.5f) * m_PortalOpen;
                }
                if (portal.Core)
                    Tr(portal.Core).Scale = portal.CoreScale * glm::mix(0.05f, pulse, m_PortalOpen);
                SetLight(portal.Light, portal.HomeLight * glm::mix(0.08f, 1.0f, m_PortalOpen));
            }
        }

        void UpdateCamera(float dt, bool snap)
        {
            if (!m_Camera || !m_Rig)
                return;

            // Après la victoire, la caméra effectue deux tours complets avant le changement.
            if (m_State == State::Won)
            {
                const float turn = 360.0f * dt;
                m_CameraYaw += turn;
                m_WinRotationDegrees += turn;
            }

            Vec3 focus = m_Body.Center;
            focus.y = glm::max(focus.y, KillHeight + 4.0f); // ne pas suivre la chute trop bas

            const Equinox::Quat orbit(Vec3(0.0f, glm::radians(m_CameraYaw), 0.0f));
            const Vec3 wanted = focus + orbit * m_Rig->Offset;

            Transform& t = Tr(m_Camera);
            if (snap)
            {
                t.Position = wanted;
            }
            else
            {
                const float kh = m_State == State::Won ? 1.0f : 1.0f - std::exp(-m_Rig->Smoothing * dt);
                const float kv = 1.0f - std::exp(-m_Rig->HeightSmoothing * dt);
                t.Position.x = glm::mix(t.Position.x, wanted.x, kh);
                t.Position.z = glm::mix(t.Position.z, wanted.z, kh);
                t.Position.y = glm::mix(t.Position.y, wanted.y, kv);
            }
            t.Rotation = Vec3(m_Rig->Pitch, m_CameraYaw, 0.0f);
        }

        // ───────────────────────────── État ───────────────────────────────────────────────

        bool m_Ready = false;
        bool m_ReloadedWhilePlaying = false;

        Entity m_Player, m_Camera;
        const PlayerController* m_PlayerConfig = nullptr;
        const BoxCollider* m_PlayerCollider = nullptr;
        const CameraRig* m_Rig = nullptr;

        std::vector<Box> m_Solids; // fixes d'abord, puis les plateformes mobiles
        std::size_t m_FirstMover = 0;
        std::vector<Mover> m_Movers;
        std::vector<Orb> m_Orbs;
        std::vector<Enemy> m_Enemies;
        std::vector<Box> m_Hazards;
        std::vector<Pad> m_Pads;
        std::vector<Check> m_Checks;
        std::vector<Portal> m_Portals;
        std::vector<Fragile> m_Fragiles;
        std::vector<Toggle> m_Toggles;
        std::vector<Gate> m_Gates;

        Box m_Body; // boîte de collision du joueur
        Vec3 m_PlayerOffset = Vec3(0.0f);
        Vec3 m_PlayerHomeScale = Vec3(1.0f);
        Vec3 m_Velocity = Vec3(0.0f);
        Vec3 m_Spawn = Vec3(0.0f);
        Vec3 m_Respawn = Vec3(0.0f);
        Vec3 m_Squash = Vec3(1.0f);
        float m_Yaw = 0.0f;
        bool m_Grounded = false;
        int m_GroundMover = -1;
        float m_Coyote = 0.0f;
        float m_JumpBuffer = 0.0f;
        bool m_Jumping = false;

        Vec3 m_Move = Vec3(0.0f);
        bool m_JumpHeld = false;
        bool m_DashHeld = false;
        bool m_DashPressed = false;
        bool m_InteractHeld = false;
        bool m_InteractPressed = false;
        bool m_RestartHeld = false;
        bool m_RestartPressed = false;
        bool m_MouseRotating = false;
        Equinox::Vec2 m_LastMousePosition = Equinox::Vec2(0.0f);
        Vec3 m_DashDirection = Vec3(0.0f);
        float m_DashTime = 0.0f;
        float m_DashCooldown = 0.0f;

        State m_State = State::Playing;
        float m_StateTime = 0.0f;
        float m_Clock = 0.0f;
        float m_PlayTime = 0.0f;
        int m_Deaths = 0;
        int m_Collected = 0;
        float m_PortalOpen = 0.0f;
        bool m_PortalHint = false;
        float m_CameraYaw = 0.0f;
        float m_WinRotationDegrees = 0.0f;
        bool m_SceneChangeQueued = false;
    };
}
