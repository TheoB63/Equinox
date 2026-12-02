#include "eqnepch.h"

#include "equinoxEditor/inspectors/ComponentDrawerRegistry.h"
#include "equinoxEditor/inspectors/component_drawers/RegisterComponentDrawers.h"

#include "equinox/scene/Components.h"

#include "equinox/scene/components/ScriptContainer.h"
#include "equinox/scripting/samples/RotateScript.h"
#include "equinox/scripting/samples/SineMovementScript.h"

#include <imgui.h>
#include <memory>
#include <string>

namespace Equinox::ComponentDrawers
{
    using namespace Component;

    enum class ScriptType
    {
        Rotate = 0,
        SineMovement
    };

    static const char* ScriptTypeNames[] =
    {
        "Rotate Script",
        "Sine Movement Script"
    };

    void RegisterScriptContainer()
    {
        ComponentDrawerOptions opts;

        opts.Removable = false;

        opts.OnAdd = [](Entity entity)
        {
            if (!entity.HasComponent<ScriptContainer>())
                entity.AddComponent<ScriptContainer>();
        };

        ComponentDrawerRegistry::Register<ScriptContainer>(
            "Scripts",
            [](Entity entity, ScriptContainer& container)
            {
                ImGui::Text("Attached scripts: %zu", container.Instances.size());
                ImGui::Separator();

                for (size_t i = 0; i < container.Instances.size(); ++i)
                {
                    ImGui::PushID(static_cast<int>(i));

                    Script* script = container.Instances[i].get();

                    const char* scriptName = "Unknown Script";

                    if (dynamic_cast<RotateScript*>(script))
                        scriptName = "Rotate Script";
                    else if (dynamic_cast<SineMovementScript*>(script))
                        scriptName = "Sine Movement Script";

                    bool removeScript = false;

                    if (ImGui::TreeNode(scriptName))
                    {
                        if (auto* rotate = dynamic_cast<RotateScript*>(script))
                        {
                            float speed = rotate->GetDegreesPerSecond();

                            if (ImGui::DragFloat(
                                "Degrees per second",
                                &speed,
                                1.0f))
                            {
                                rotate->SetDegreesPerSecond(speed);
                            }
                        }
                        else if (auto* sine = dynamic_cast<SineMovementScript*>(script))
                        {
                            float amplitude = sine->GetAmplitude();

                            if (ImGui::DragFloat(
                                "Amplitude",
                                &amplitude,
                                0.1f))
                            {
                                sine->SetAmplitude(amplitude);
                            }

                            float frequency = sine->GetFrequencyHz();

                            if (ImGui::DragFloat(
                                "Frequency (Hz)",
                                &frequency,
                                0.1f))
                            {
                                sine->SetFrequencyHz(frequency);
                            }
                        }

                        if (ImGui::Button("Remove script"))
                            removeScript = true;

                        ImGui::TreePop();
                    }

                    ImGui::PopID();

                    if (removeScript)
                    {
                        container.Remove(i);
                        break;
                    }
                }

                ImGui::Separator();

                static int selectedScript = 0;

                ImGui::Combo(
                    "Script type",
                    &selectedScript,
                    ScriptTypeNames,
                    IM_ARRAYSIZE(ScriptTypeNames));

                if (ImGui::Button("+ Add Script"))
                {
                    switch (static_cast<ScriptType>(selectedScript))
                    {
                    case ScriptType::Rotate:
                        container.Instances.emplace_back(
                            std::make_unique<RotateScript>());
                        break;

                    case ScriptType::SineMovement:
                        container.Instances.emplace_back(
                            std::make_unique<SineMovementScript>());
                        break;
                    }
                }
            },
            std::move(opts));
    }
}
