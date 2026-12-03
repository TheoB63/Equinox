#include "eqnepch.h"
#include "equinoxEditor/inspectors/ScriptInspector.h"
#include "equinoxEditor/widgets/CollapsingHeader.h"

#include "equinox/scene/components/ScriptContainer.h"
#include "equinox/scripting/Script.h"
#include "equinox/scripting/ScriptReflection.h"


#include <imgui.h>

namespace Equinox
{
    namespace
    {
        void DrawScriptProperty(Script* script, const ScriptPropertyInfo& prop)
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
                    auto* value = static_cast<f32*>(ptr);
                    if (prop.Attributes.HasRange)
                        ImGui::SliderFloat(label, value,
                                           prop.Attributes.RangeMin, prop.Attributes.RangeMax);
                    else
                        ImGui::DragFloat(label, value, 0.1f);
                    break;
                }
            case ScriptPropertyType::Int:
                {
                    auto* value = static_cast<i32*>(ptr);
                    if (prop.Attributes.HasRange)
                        ImGui::SliderInt(label, value,
                                         static_cast<i32>(prop.Attributes.RangeMin),
                                         static_cast<i32>(prop.Attributes.RangeMax));
                    else
                        ImGui::DragInt(label, value, 1.0f);
                    break;
                }
            case ScriptPropertyType::Bool:
                ImGui::Checkbox(label, static_cast<bool*>(ptr));
                break;

            case ScriptPropertyType::Vec3:
                ImGui::DragFloat3(label, &static_cast<Vec3*>(ptr)->x, 0.1f);
                break;

            case ScriptPropertyType::String:
                {
                    auto* str = static_cast<std::string*>(ptr);
                    char buffer[256]{};
                    std::strncpy(buffer, str->c_str(), sizeof(buffer) - 1);
                    if (ImGui::InputText(label, buffer, sizeof(buffer)))
                        *str = buffer;
                    break;
                }

            default:
                ImGui::TextDisabled("%s (unsupported)", label);
                break;
            }

            if (prop.Attributes.ReadOnly)
                ImGui::EndDisabled();

            if (!prop.Attributes.Tooltip.empty() &&
                ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
            {
                ImGui::SetTooltip("%s", prop.Attributes.Tooltip.c_str());
            }
        }
    }

    void ScriptInspector::Draw(Entity entity)
    {
        if (!entity.IsValid())
            return;

        int indexToRemove = -1;

        if (entity.HasComponent<Component::ScriptContainer>())
        {
            auto& container =
                entity.GetComponent<Component::ScriptContainer>();

            for (int i = 0;
                 i < static_cast<int>(container.Instances.size());
                 ++i)
            {
                Script* script = container.Instances[i].get();
                if (!script)
                    continue;

                ImGui::PushID(i);

                bool removeRequested = false;

                auto contextMenu = [&]()
                {
                    if (ImGui::MenuItem("Remove Script"))
                        removeRequested = true;
                };

                if (UI::BeginCollapsingHeader(
                    script->GetTypeName(),
                    true,
                    contextMenu))
                {
                    if (const auto* info =
                        ScriptRegistry::Get().GetScriptInfo(
                            script->GetTypeName()))
                    {
                        for (const auto& prop : info->GetProperties())
                        {
                            DrawScriptProperty(script, prop);
                        }
                    }
                    else
                    {
                        ImGui::TextDisabled(
                            "No reflection metadata found.");
                    }

                    UI::EndCollapsingHeader();
                }

                ImGui::PopID();

                if (removeRequested)
                    indexToRemove = i;
            }

            if (indexToRemove >= 0)
            {
                Script* script =
                    container.Instances[indexToRemove].get();

                if (script)
                    script->OnDestroy(entity);

                container.Remove(
                    static_cast<size_t>(indexToRemove));
            }
        }

        ImGui::Dummy({0, 4});

        if (ImGui::Button("+ Add Script"))
            ImGui::OpenPopup("##AddScriptPopup");

        if (ImGui::BeginPopup("##AddScriptPopup"))
        {
            for (const auto& name :
                 ScriptRegistry::Get().GetAllScriptNames())
            {
                if (ImGui::MenuItem(name.c_str()))
                {
                    if (!entity.HasComponent<
                        Component::ScriptContainer>())
                    {
                        entity.AddComponent<
                            Component::ScriptContainer>();
                    }

                    auto script =
                        ScriptRegistry::Get().Create(name);

                    if (script)
                    {
                        entity.GetComponent<
                                  Component::ScriptContainer>()
                              .Instances.emplace_back(
                                  std::move(script));
                    }
                }
            }

            ImGui::EndPopup();
        }
    }
}
