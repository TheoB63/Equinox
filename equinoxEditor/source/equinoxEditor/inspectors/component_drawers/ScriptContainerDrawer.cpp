#include "eqnepch.h"

#include "equinoxEditor/inspectors/ComponentDrawerRegistry.h"
#include "equinoxEditor/inspectors/component_drawers/RegisterComponentDrawers.h"

#include "equinox/scene/Components.h"
#include "equinox/scene/components/ScriptContainer.h"
#include "equinox/scripting/ScriptReflection.h"

#include <imgui.h>
#include <string>
#include <vector>

namespace Equinox::ComponentDrawers
{
    using namespace Component;

    static void DrawReflectedProperty(Script* script, const ScriptPropertyInfo& prop)
    {
        if (prop.Attributes.HideInInspector)
            return;

        if (!prop.IsPublic && !prop.Attributes.SerializeField)
            return;

        if (!prop.Attributes.Header.empty())
        {
            ImGui::Spacing();
            ImGui::TextDisabled("%s", prop.Attributes.Header.c_str());
            ImGui::Separator();
        }

        if (prop.Attributes.ReadOnly)
            ImGui::BeginDisabled();

        void* ptr = prop.GetPtr(script);
        const char* label = prop.DisplayName.c_str();

        switch (prop.Type)
        {
        case ScriptPropertyType::Float:
        {
            auto* val = static_cast<f32*>(ptr);
            if (prop.Attributes.HasRange)
                ImGui::SliderFloat(label, val, prop.Attributes.RangeMin, prop.Attributes.RangeMax);
            else
                ImGui::DragFloat(label, val, 0.1f);
            break;
        }
        case ScriptPropertyType::Int:
        {
            auto* val = static_cast<i32*>(ptr);
            if (prop.Attributes.HasRange)
                ImGui::SliderInt(label, val, static_cast<i32>(prop.Attributes.RangeMin), static_cast<i32>(prop.Attributes.RangeMax));
            else
                ImGui::DragInt(label, val, 1.0f);
            break;
        }
        case ScriptPropertyType::Bool:
        {
            ImGui::Checkbox(label, static_cast<bool*>(ptr));
            break;
        }
        case ScriptPropertyType::String:
        {
            auto* str = static_cast<std::string*>(ptr);
            char buf[256]{};
            std::strncpy(buf, str->c_str(), sizeof(buf) - 1);
            if (ImGui::InputText(label, buf, sizeof(buf)))
                *str = buf;
            break;
        }
        case ScriptPropertyType::Vec2:
        {
            ImGui::DragFloat2(label, &static_cast<Vec2*>(ptr)->x, 0.1f);
            break;
        }
        case ScriptPropertyType::Vec3:
        {
            ImGui::DragFloat3(label, &static_cast<Vec3*>(ptr)->x, 0.1f);
            break;
        }
        case ScriptPropertyType::Vec4:
        {
            ImGui::DragFloat4(label, &static_cast<Vec4*>(ptr)->x, 0.1f);
            break;
        }
        case ScriptPropertyType::UUID:
        {
            std::string uuidStr = static_cast<UUID*>(ptr)->ToString();
            ImGui::LabelText(label, "%s", uuidStr.c_str());
            break;
        }
        default:
            ImGui::TextDisabled("%s (Unsupported type)", label);
            break;
        }

        if (prop.Attributes.ReadOnly)
            ImGui::EndDisabled();

        if (!prop.Attributes.Tooltip.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
            ImGui::SetTooltip("%s", prop.Attributes.Tooltip.c_str());
    }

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
                    const char* scriptName = script ? script->GetTypeName() : "Null Script";

                    bool removeScript = false;

                    // Category per script (Unity-like)
                    if (ImGui::CollapsingHeader(scriptName, ImGuiTreeNodeFlags_DefaultOpen))
                    {
                        if (script)
                        {
                            if (const ScriptTypeInfo* info = ScriptRegistry::Get().GetScriptInfo(scriptName))
                            {
                                for (const auto& prop : info->GetProperties())
                                    DrawReflectedProperty(script, prop);
                            }
                            else
                            {
                                ImGui::TextDisabled("No reflection metadata found.");
                            }
                        }

                        if (ImGui::Button("Remove script"))
                            removeScript = true;
                    }

                    ImGui::PopID();

                    if (removeScript)
                    {
                        if (script)
                            script->OnDestroy(entity);
                        container.Remove(i);
                        break;
                    }
                }

                ImGui::Separator();

                const std::vector<std::string> availableScripts = ScriptRegistry::Get().GetAllScriptNames();
                static int selectedIndex = 0;

                if (!availableScripts.empty())
                {
                    if (selectedIndex >= static_cast<int>(availableScripts.size()))
                        selectedIndex = 0;

                    if (ImGui::BeginCombo("Script type", availableScripts[selectedIndex].c_str()))
                    {
                        for (int n = 0; n < static_cast<int>(availableScripts.size()); ++n)
                        {
                            const bool isSelected = (selectedIndex == n);
                            if (ImGui::Selectable(availableScripts[n].c_str(), isSelected))
                                selectedIndex = n;
                            if (isSelected)
                                ImGui::SetItemDefaultFocus();
                        }
                        ImGui::EndCombo();
                    }

                    if (ImGui::Button("+ Add Script"))
                    {
                        if (auto newScript = ScriptRegistry::Get().Create(availableScripts[selectedIndex]))
                            container.Instances.emplace_back(std::move(newScript));
                    }
                }
                else
                {
                    ImGui::TextDisabled("No scripts registered in ScriptRegistry.");
                }
            },
            std::move(opts));
    }
}
