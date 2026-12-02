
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

        ScriptContainer() = default;

        // Copie profonde du conteneur et de ses scripts.
        ScriptContainer(const ScriptContainer& other)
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

            return *this;
        }

        // Déplacement : transfère les instances sans les copier.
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