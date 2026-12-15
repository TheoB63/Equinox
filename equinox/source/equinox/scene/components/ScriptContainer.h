
#pragma once

#include "equinox/scripting/Script.h"

#include <memory>
#include <type_traits>
#include <utility>
#include <vector>

namespace Equinox::Component
{
    struct ScriptContainer
    {
        std::vector<std::unique_ptr<Script>> Instances;

        // Raw JSON objects (serialized strings) for scripts whose C++ class is not
        // yet loaded (e.g. while MSBuild is compiling on cold start or after a temporary error).
        // Automatically re-instantiated once the matching type appears in ScriptRegistry.
        std::vector<std::string> UnresolvedScriptsJson;

        ScriptContainer() = default;

        // Deep copy: clones every script instance so that an entity can be
        // duplicated without sharing script state.
        ScriptContainer(const ScriptContainer& other)
            : UnresolvedScriptsJson(other.UnresolvedScriptsJson)
        {
            Instances.reserve(other.Instances.size());

            for (const auto& script : other.Instances)
            {
                if (script)
                    Instances.emplace_back(script->Clone());
                else
                    Instances.emplace_back(nullptr);
            }
        }

        ScriptContainer& operator=(const ScriptContainer& other)
        {
            if (this == &other)
                return *this;

            ScriptContainer copy(other);
            Instances.swap(copy.Instances);
            UnresolvedScriptsJson.swap(copy.UnresolvedScriptsJson);

            return *this;
        }

        // Move: transfers ownership of the instances without cloning them.
        ScriptContainer(ScriptContainer&&) noexcept = default;
        ScriptContainer& operator=(ScriptContainer&&) noexcept = default;

        template <typename T, typename... Args>
        T& Add(Args&&... args)
        {
            static_assert(std::is_base_of_v<Script, T>,
                          "T must derive from Equinox::Script");

            auto instance = std::make_unique<T>(
                std::forward<Args>(args)...
            );

            T& result = *instance;

            Instances.emplace_back(std::move(instance));
            return result;
        }

        void Remove(size_t index)
        {
            if (index < Instances.size())
                Instances.erase(Instances.begin() + index);
        }
    };
}