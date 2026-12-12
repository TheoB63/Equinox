#include "eqnpch.h"
#include "equinox/scene/systems/ScriptSystem.h"

#include "equinox/scene/Scene.h"
#include "equinox/scene/Entity.h"
#include "equinox/scene/components/Common.h"
#include "equinox/scene/components/ScriptContainer.h"
#include "equinox/jobs/JobSystem.h"
#include "equinox/core/time/Time.h"
#include "equinox/core/diagnostics/Profiler.h"

namespace Equinox
{
    namespace
    {
        struct ScriptJobData
        {
            Scene* ScenePtr = nullptr;
            entt::registry* Registry = nullptr;
            const std::vector<entt::entity>* Entities = nullptr;
            f32 DeltaTime = 0.0f;
        };

        static void UpdateScriptsJob(JobSystem::JobArgs args)
        {
            EQN_PROFILE_FUNCTION();

            // The job runs on a worker fiber, concurrently with the render stage and
            // potentially after the user pressed Stop. Re-check the session latch here
            // instead of trusting the dispatcher: one branch is cheaper than a script
            // tick running against a scene that was just restored from snapshot.
            if (!ScriptSystem::IsTickAllowed())
                return;

            auto* data = static_cast<ScriptJobData*>(args.data);
            if (!data || args.jobIndex >= data->Entities->size())
                return;

            const entt::entity handle = (*data->Entities)[args.jobIndex];
            auto& registry = *data->Registry;

            if (!registry.valid(handle) ||
                !registry.all_of<Component::ScriptContainer>(handle) ||
                registry.all_of<Component::Disabled>(handle))
                return;

            auto& container = registry.get<Component::ScriptContainer>(handle);
            Entity owner{handle, data->ScenePtr};

            for (const auto& script : container.Instances)
            {
                if (script)
                    script->OnUpdate(owner, data->DeltaTime);
            }
        }
    }

    void ScriptSystem::BeginPlay(Scene* scene)
    {
        if (IsPlaying())
            return;

        m_PlayingFrames.store(1, std::memory_order_release);
        SetTickAllowed(true);

        if (!scene)
            return;

        // Re-arm the one-shot latches. The scene is a fresh copy of the edit-time
        // snapshot at this point (PlayModeController restored it), but a script may
        // have been ticked by an earlier session or by a hot-reload swap, so clear
        // the flags explicitly rather than assuming.
        auto& registry = scene->Registry();
        auto view = registry.view<Component::ScriptContainer>();
        for (entt::entity entity : view)
        {
            auto& container = registry.get<Component::ScriptContainer>(entity);
            for (const auto& script : container.Instances)
            {
                if (script)
                {
                    script->m_Awoken = false;
                    script->m_Started = false;
                }
            }
        }
    }

    void ScriptSystem::Update(Scene* scene)
    {
        EQN_PROFILE_FUNCTION();

        // Hard gate: nothing below runs outside a play session. This is the single
        // place that decides whether script code may execute — App::Run no longer
        // needs to know, which is what makes the behaviour identical in the editor,
        // in a standalone runtime and in a headless test build.
        if (!scene || !IsPlaying())
            return;

        SetTickAllowed(true);

        auto& registry = scene->Registry();
        auto view = registry.view<Component::ScriptContainer>();

        std::vector<entt::entity> entities;

        // 1. Main-thread lifecycle pass: Awake & Start
        for (entt::entity entity : view)
        {
            if (registry.all_of<Component::Disabled>(entity))
                continue;

            auto& container = registry.get<Component::ScriptContainer>(entity);
            Entity owner{entity, scene};

            for (const auto& script : container.Instances)
            {
                if (!script)
                    continue;

                if (!script->m_Awoken)
                {
                    script->Awake(owner);
                    script->m_Awoken = true;
                }

                if (!script->m_Started)
                {
                    script->Start(owner);
                    script->m_Started = true;
                }
            }

            entities.push_back(entity);
        }

        if (entities.empty())
            return;

        // 2. Parallel OnUpdate pass via JobSystem
        ScriptJobData jobData;
        jobData.ScenePtr = scene;
        jobData.Registry = &registry;
        jobData.Entities = &entities;
        jobData.DeltaTime = Time::DeltaTime();

        JobSystem::Counter counter;
        JobSystem::Dispatch(
            static_cast<u32>(entities.size()),
            1,
            UpdateScriptsJob,
            &jobData,
            &counter,
            "UpdateScriptsJob",
            JobSystem::Priority::Normal);

        JobSystem::WaitForCounter(&counter);
    }

    void ScriptSystem::EndPlay(Scene* scene)
    {
        if (!IsPlaying())
            return;

        // Stop the workers first: from here on any job that is still in flight bails
        // out at its own IsTickAllowed() check instead of touching the scene.
        SetTickAllowed(false);
        m_PlayingFrames.store(0, std::memory_order_release);

        if (!scene)
            return;

        auto& registry = scene->Registry();
        auto view = registry.view<Component::ScriptContainer>();

        for (entt::entity entity : view)
        {
            auto& container = registry.get<Component::ScriptContainer>(entity);
            Entity owner{entity, scene};

            for (const auto& script : container.Instances)
            {
                if (script && script->m_Awoken)
                {
                    script->OnDestroy(owner);
                }
                // Clear the latches whether or not Awake ran, so that a script that was
                // added while paused does not inherit a stale "already started" state.
                if (script)
                {
                    script->m_Awoken = false;
                    script->m_Started = false;
                }
            }
        }
    }
}
