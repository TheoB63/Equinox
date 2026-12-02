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
            auto* data = static_cast<ScriptJobData*>(args.data);
            if (!data || args.jobIndex >= data->Entities->size())
                return;

            const entt::entity handle = (*data->Entities)[args.jobIndex];
            auto& registry = *data->Registry;

            // The scene structure must remain unchanged while these jobs run.
            if (!registry.valid(handle) ||
                !registry.all_of<Component::ScriptContainer>(handle) ||
                registry.all_of<Component::Disabled>(handle))
                return;

            auto& container = registry.get<Component::ScriptContainer>(handle);
            Entity owner{ handle, data->ScenePtr };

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
        
        std::vector<entt::entity> entities;
        auto view = registry.view<Component::ScriptContainer>();
        
        for (entt::entity entity : view)
        {
            if (!registry.all_of<Component::Disabled>(entity))
                entities.push_back(entity);
        }

        if (entities.empty())
            return;

        ScriptJobData jobData;
        jobData.ScenePtr = scene;
        jobData.Registry = &registry;
        jobData.Entities = &entities;
        jobData.DeltaTime = Time::DeltaTime();

        JobSystem::Counter counter;

        // One job per entity. A single entity's scripts are never split
        // between workers, preventing races on that entity's Transform
        // and on the scripts' private runtime state.
        JobSystem::Dispatch(
            static_cast<u32>(entities.size()),
            1,
            UpdateScriptsJob,
            &jobData,
            &counter,
            JobSystem::Priority::Normal);
        
        JobSystem::WaitForCounter(&counter);
    }
}
