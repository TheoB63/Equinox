#include "eqnepch.h"
#include "equinoxEditor/inspectors/ScriptInspector.h"
#include "equinoxEditor/Editor.h"
#include "equinoxEditor/EditorColors.h"
#include "equinoxEditor/PlayModeController.h"
#include "equinoxEditor/widgets/CollapsingHeader.h"

#include "equinox/scene/components/ScriptContainer.h"
#include "equinox/scripting/Script.h"
#include "equinox/scripting/ScriptEngine.h"
#include "equinox/scripting/ScriptReflection.h"

#include <nlohmann/json.hpp>
#include <imgui.h>
#include <cstring>

namespace Equinox
{
    namespace
    {
        bool DrawScriptProperty(Script* script, const ScriptPropertyInfo& prop)
        {
            if (prop.Attributes.HideInInspector)
                return false;

            if (!prop.IsPublic && !prop.Attributes.SerializeField)
                return false;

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
            bool changed = false;

            switch (prop.Type)
            {
            case ScriptPropertyType::Float:
                {
                    auto* value = static_cast<f32*>(ptr);
                    if (prop.Attributes.HasRange)
                        changed = ImGui::SliderFloat(label, value, prop.Attributes.RangeMin, prop.Attributes.RangeMax);
                    else
                        changed = ImGui::DragFloat(label, value, 0.1f);
                    break;
                }
            case ScriptPropertyType::Int:
                {
                    auto* value = static_cast<i32*>(ptr);
                    if (prop.Attributes.HasRange)
                        changed = ImGui::SliderInt(label, value,
                                                   static_cast<i32>(prop.Attributes.RangeMin),
                                                   static_cast<i32>(prop.Attributes.RangeMax));
                    else
                        changed = ImGui::DragInt(label, value, 1.0f);
                    break;
                }
            case ScriptPropertyType::Bool:
                changed = ImGui::Checkbox(label, static_cast<bool*>(ptr));
                break;

            case ScriptPropertyType::Vec2:
                changed = ImGui::DragFloat2(label, &static_cast<Vec2*>(ptr)->x, 0.1f);
                break;

            case ScriptPropertyType::Vec3:
                changed = ImGui::DragFloat3(label, &static_cast<Vec3*>(ptr)->x, 0.1f);
                break;

            case ScriptPropertyType::Vec4:
                changed = ImGui::DragFloat4(label, &static_cast<Vec4*>(ptr)->x, 0.1f);
                break;

            case ScriptPropertyType::String:
                {
                    auto* str = static_cast<std::string*>(ptr);
                    char buffer[256]{};
                    std::strncpy(buffer, str->c_str(), sizeof(buffer) - 1);
                    if (ImGui::InputText(label, buffer, sizeof(buffer)))
                    {
                        *str = buffer;
                        changed = true;
                    }
                    break;
                }

            case ScriptPropertyType::UUID:
                {
                    auto* uuid = static_cast<UUID*>(ptr);
                    const std::string uuidStr = uuid->ToString();
                    ImGui::LabelText(label, "%s", uuidStr.c_str());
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

            return changed;
        }
    }

    void ScriptInspector::Draw(Entity entity)
    {
        if (!entity.IsValid())
            return;

        const bool isEditing = (PlayModeController::GetState() == PlayState::Editing);
        int indexToRemove = -1;
        int unresolvedToRemove = -1;

        if (entity.HasComponent<Component::ScriptContainer>())
        {
            auto& container = entity.GetComponent<Component::ScriptContainer>();

            for (int i = 0; i < static_cast<int>(container.Instances.size()); ++i)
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
                    if (ImGui::MenuItem("Recompile All Scripts"))
                        ScriptEngine::TriggerRebuild();
                };

                if (UI::BeginCollapsingHeader(script->GetTypeName(), true, contextMenu))
                {
                    if (const auto* info = ScriptRegistry::Get().GetScriptInfo(script->GetTypeName()))
                    {
                        for (const auto& prop : info->GetProperties())
                        {
                            if (DrawScriptProperty(script, prop) && isEditing)
                                Editor::MarkDirty();
                        }
                    }
                    else
                    {
                        ImGui::TextDisabled("No reflection metadata found.");
                    }

                    UI::EndCollapsingHeader();
                }

                ImGui::PopID();

                if (removeRequested)
                    indexToRemove = i;
            }

            if (indexToRemove >= 0)
            {
                Script* script = container.Instances[indexToRemove].get();
                if (script && !isEditing)
                    script->OnDestroy(entity);

                container.Remove(static_cast<size_t>(indexToRemove));
                if (isEditing)
                    Editor::MarkDirty();
            }

            // Show any unresolved scripts (e.g. while MSBuild is compiling on cold start)
            for (int u = 0; u < static_cast<int>(container.UnresolvedScriptsJson.size()); ++u)
            {
                ImGui::PushID(10000 + u);
                std::string missingType = "UnknownScript";
                auto parsed = nlohmann::json::parse(container.UnresolvedScriptsJson[u], nullptr, false);
                if (!parsed.is_discarded() && parsed.contains("type") && parsed["type"].is_string())
                    missingType = parsed["type"].get<std::string>();

                bool removeMissing = false;
                auto missingMenu = [&]()
                {
                    if (ImGui::MenuItem("Remove Missing Script"))
                        removeMissing = true;
                };

                const std::string headerLabel = missingType + " (Unloaded)";
                if (UI::BeginCollapsingHeader(headerLabel.c_str(), true, missingMenu))
                {
                    if (ScriptEngine::IsCompiling())
                        ImGui::TextColored(EditorColors::InfoBlue, "Waiting for C++ script compilation...");
                    else
                        ImGui::TextColored(EditorColors::WarningYellow,
                                           "Script class '%s' not found in loaded assembly.", missingType.c_str());

                    UI::EndCollapsingHeader();
                }

                if (removeMissing)
                    unresolvedToRemove = u;

                ImGui::PopID();
            }

            if (unresolvedToRemove >= 0)
            {
                container.UnresolvedScriptsJson.erase(container.UnresolvedScriptsJson.begin() + unresolvedToRemove);
                if (isEditing)
                    Editor::MarkDirty();
            }
        }

        ImGui::Dummy({0, 4});

        if (ImGui::Button("+ Add Script"))
            ImGui::OpenPopup("##AddScriptPopup");

        if (ImGui::BeginPopup("##AddScriptPopup"))
        {
            const auto names = ScriptRegistry::Get().GetAllScriptNames();
            if (names.empty())
            {
                if (ScriptEngine::IsCompiling())
                    ImGui::TextDisabled("Compiling scripts...");
                else
                    ImGui::TextDisabled("No compiled scripts available");
            }

            for (const auto& name : names)
            {
                if (ImGui::MenuItem(name.c_str()))
                {
                    if (!entity.HasComponent<Component::ScriptContainer>())
                        entity.AddComponent<Component::ScriptContainer>();

                    if (auto script = ScriptRegistry::Get().Create(name))
                    {
                        entity.GetComponent<Component::ScriptContainer>().Instances.emplace_back(std::move(script));
                        if (isEditing)
                            Editor::MarkDirty();
                    }
                }
            }

            ImGui::Separator();
            if (ImGui::MenuItem("Recompile Scripts (Ctrl+R)"))
                ScriptEngine::TriggerRebuild();

            ImGui::EndPopup();
        }
    }
}
