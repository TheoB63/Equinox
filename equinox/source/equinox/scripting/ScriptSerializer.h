#pragma once

#include "equinox/scene/components/ScriptContainer.h"
#include "equinox/scripting/ScriptReflection.h"
#include "equinox/scripting/ScriptEngine.h"

#include <nlohmann/json.hpp>

namespace Equinox
{
    inline nlohmann::json SerializeScriptContainer(const Component::ScriptContainer& container)
    {
        nlohmann::json scriptsArray = nlohmann::json::array();

        for (const auto& script : container.Instances)
        {
            if (!script)
                continue;

            const char* typeName = script->GetTypeName();
            const ScriptTypeInfo* info = ScriptRegistry::Get().GetScriptInfo(typeName);

            nlohmann::json scriptJson;
            scriptJson["type"] = typeName;

            nlohmann::json propsJson = nlohmann::json::object();
            if (info)
            {
                for (const auto& prop : info->GetProperties())
                {
                    if (!prop.IsPublic && !prop.Attributes.SerializeField)
                        continue;

                    const void* ptr = prop.GetPtr(script.get());
                    switch (prop.Type)
                    {
                    case ScriptPropertyType::Float:
                        propsJson[prop.Name] = *static_cast<const f32*>(ptr);
                        break;
                    case ScriptPropertyType::Int:
                        propsJson[prop.Name] = *static_cast<const i32*>(ptr);
                        break;
                    case ScriptPropertyType::Bool:
                        propsJson[prop.Name] = *static_cast<const bool*>(ptr);
                        break;
                    case ScriptPropertyType::String:
                        propsJson[prop.Name] = *static_cast<const std::string*>(ptr);
                        break;
                    case ScriptPropertyType::Vec2:
                        {
                            const auto& v = *static_cast<const Vec2*>(ptr);
                            propsJson[prop.Name] = {v.x, v.y};
                            break;
                        }
                    case ScriptPropertyType::Vec3:
                        {
                            const auto& v = *static_cast<const Vec3*>(ptr);
                            propsJson[prop.Name] = {v.x, v.y, v.z};
                            break;
                        }
                    case ScriptPropertyType::Vec4:
                        {
                            const auto& v = *static_cast<const Vec4*>(ptr);
                            propsJson[prop.Name] = {v.x, v.y, v.z, v.w};
                            break;
                        }
                    case ScriptPropertyType::UUID:
                        propsJson[prop.Name] = static_cast<const UUID*>(ptr)->ToString();
                        break;
                    default:
                        break;
                    }
                }
            }

            scriptJson["properties"] = std::move(propsJson);
            scriptsArray.push_back(std::move(scriptJson));
        }

        // Preserve any unresolved scripts so saving or hot-reloading never drops data
        for (const auto& rawJson : container.UnresolvedScriptsJson)
        {
            auto parsed = nlohmann::json::parse(rawJson, nullptr, false);
            if (!parsed.is_discarded() && parsed.is_object())
                scriptsArray.push_back(std::move(parsed));
        }

        return scriptsArray;
    }

    inline void DeserializeScriptContainer(const nlohmann::json& scriptsArray, Component::ScriptContainer& container)
    {
        if (!scriptsArray.is_array())
            return;

        for (const auto& scriptJson : scriptsArray)
        {
            if (!scriptJson.contains("type") || !scriptJson["type"].is_string())
                continue;

            const std::string typeName = scriptJson["type"].get<std::string>();
            auto script = ScriptRegistry::Get().Create(typeName);
            if (!script)
            {
                container.UnresolvedScriptsJson.push_back(scriptJson.dump());
                // Tell ScriptEngine::Update that a resolve pass is needed once the
                // script module is loaded (previously ResolvePendingScripts was never
                // called, so these scripts stayed unresolved for the whole session).
                ScriptEngine::NotifyUnresolvedScriptsPending();
                continue;
            }

            const ScriptTypeInfo* info = ScriptRegistry::Get().GetScriptInfo(typeName);
            if (info && scriptJson.contains("properties") && scriptJson["properties"].is_object())
            {
                const auto& propsJson = scriptJson["properties"];
                for (const auto& prop : info->GetProperties())
                {
                    if (!propsJson.contains(prop.Name))
                        continue;

                    const auto& val = propsJson[prop.Name];
                    void* ptr = prop.GetPtr(script.get());

                    switch (prop.Type)
                    {
                    case ScriptPropertyType::Float:
                        if (val.is_number()) *static_cast<f32*>(ptr) = val.get<f32>();
                        break;
                    case ScriptPropertyType::Int:
                        if (val.is_number_integer()) *static_cast<i32*>(ptr) = val.get<i32>();
                        break;
                    case ScriptPropertyType::Bool:
                        if (val.is_boolean()) *static_cast<bool*>(ptr) = val.get<bool>();
                        break;
                    case ScriptPropertyType::String:
                        if (val.is_string()) *static_cast<std::string*>(ptr) = val.get<std::string>();
                        break;
                    case ScriptPropertyType::Vec2:
                        if (val.is_array() && val.size() >= 2)
                            *static_cast<Vec2*>(ptr) = Vec2(val[0].get<f32>(), val[1].get<f32>());
                        break;
                    case ScriptPropertyType::Vec3:
                        if (val.is_array() && val.size() >= 3)
                            *static_cast<Vec3*>(ptr) = Vec3(val[0].get<f32>(), val[1].get<f32>(), val[2].get<f32>());
                        break;
                    case ScriptPropertyType::Vec4:
                        if (val.is_array() && val.size() >= 4)
                            *static_cast<Vec4*>(ptr) = Vec4(val[0].get<f32>(), val[1].get<f32>(), val[2].get<f32>(),
                                                            val[3].get<f32>());
                        break;
                    case ScriptPropertyType::UUID:
                        if (val.is_string())
                            *static_cast<UUID*>(ptr) = UUID::FromString(val.get<std::string>());
                        break;
                    default:
                        break;
                    }
                }
            }

            container.Instances.emplace_back(std::move(script));
        }
    }
}
