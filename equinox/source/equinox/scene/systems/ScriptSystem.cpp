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

    void ScriptSystem::Update(Scene* scene)
    {
        EQN_PROFILE_FUNCTION();

        if (!scene)
            return;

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

    void ScriptSystem::OnSceneStop(Scene* scene)
    {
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
                    script->m_Awoken = false;
                    script->m_Started = false;
                }
            }
        }
    }
}
