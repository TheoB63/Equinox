#include "eqnpch.h"
#include "equinox/scripting/ScriptReflection.h"

#include <algorithm>

namespace Equinox
{
    ScriptRegistry& ScriptRegistry::Get()
    {
        static ScriptRegistry s_Instance;
        return s_Instance;
    }

    void ScriptRegistry::RegisterScript(ScriptTypeInfo info)
    {
        m_Scripts[info.Name] = std::move(info);
    }

    void ScriptRegistry::UnregisterAll()
    {
        m_Scripts.clear();
    }

    std::unique_ptr<Script> ScriptRegistry::Create(const std::string& name) const
    {
        auto it = m_Scripts.find(name);
        if (it != m_Scripts.end() && it->second.Create)
            return it->second.Create();
        return nullptr;
    }

    const ScriptTypeInfo* ScriptRegistry::GetScriptInfo(const std::string& name) const
    {
        auto it = m_Scripts.find(name);
        if (it != m_Scripts.end())
            return &it->second;
        return nullptr;
    }

    std::vector<std::string> ScriptRegistry::GetAllScriptNames() const
    {
        std::vector<std::string> names;
        names.reserve(m_Scripts.size());
        for (const auto& [name, _] : m_Scripts)
            names.push_back(name);
        std::sort(names.begin(), names.end());
        return names;
    }
}
