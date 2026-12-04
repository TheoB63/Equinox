#pragma once

#include "equinox/core/types/EquinoxTypes.h"
#include "equinox/core/types/EquinoxMath.h"
#include "equinox/core/UUID.h"
#include "equinox/scripting/Script.h"

#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace Equinox
{
    enum class ScriptPropertyType
    {
        Unknown = 0,
        Float,
        Int,
        Bool,
        String,
        Vec2,
        Vec3,
        Vec4,
        UUID
    };

    struct ScriptPropertyAttributes
    {
        bool SerializeField = false;
        bool HideInInspector = false;
        bool ReadOnly = false;

        bool HasRange = false;
        f32 RangeMin = 0.0f;
        f32 RangeMax = 1.0f;

        std::string Header;
        std::string Tooltip;
    };

    struct ScriptPropertyInfo
    {
        std::string Name;
        std::string DisplayName;
        ScriptPropertyType Type = ScriptPropertyType::Unknown;
        size_t Offset = 0;
        bool IsPublic = true;
        ScriptPropertyAttributes Attributes;

        void* GetPtr(Script* instance) const
        {
            return reinterpret_cast<u8*>(instance) + Offset;
        }

        const void* GetPtr(const Script* instance) const
        {
            return reinterpret_cast<const u8*>(instance) + Offset;
        }
    };

    struct ScriptTypeInfo
    {
        std::string Name;
        std::unique_ptr<Script> (*Create)() = nullptr;
        const std::vector<ScriptPropertyInfo>& (*GetProperties)() = nullptr;
    };

    class ScriptRegistry
    {
    public:
        static inline ScriptRegistry* s_ExternalInstance = nullptr;

        static void SetInstance(ScriptRegistry* instance)
        {
            if (instance && instance != &GetLocal())
            {
                for (const auto& [name, info] : GetLocal().m_Scripts)
                    instance->RegisterScript(info);
            }
            s_ExternalInstance = instance;
        }

        static void ResetInstance()
        {
            s_ExternalInstance = nullptr;
        }

        static ScriptRegistry& Get()
        {
            if (s_ExternalInstance)
                return *s_ExternalInstance;
            return GetLocal();
        }

        void RegisterScript(ScriptTypeInfo info);
        void UnregisterAll();

        std::unique_ptr<Script> Create(const std::string& name) const;
        const ScriptTypeInfo* GetScriptInfo(const std::string& name) const;
        std::vector<std::string> GetAllScriptNames() const;

    private:
        static ScriptRegistry& GetLocal()
        {
            static ScriptRegistry s_Instance;
            return s_Instance;
        }

        ScriptRegistry() = default;
        std::unordered_map<std::string, ScriptTypeInfo> m_Scripts;
    };

    // Type-deduction helper for reflection
    template <typename T>
    struct ScriptPropertyTypeTraits
    {
        static constexpr ScriptPropertyType Value = ScriptPropertyType::Unknown;
    };

    template <>
    struct ScriptPropertyTypeTraits<f32>
    {
        static constexpr ScriptPropertyType Value = ScriptPropertyType::Float;
    };

    template <>
    struct ScriptPropertyTypeTraits<i32>
    {
        static constexpr ScriptPropertyType Value = ScriptPropertyType::Int;
    };

    template <>
    struct ScriptPropertyTypeTraits<bool>
    {
        static constexpr ScriptPropertyType Value = ScriptPropertyType::Bool;
    };

    template <>
    struct ScriptPropertyTypeTraits<std::string>
    {
        static constexpr ScriptPropertyType Value = ScriptPropertyType::String;
    };

    template <>
    struct ScriptPropertyTypeTraits<Vec2>
    {
        static constexpr ScriptPropertyType Value = ScriptPropertyType::Vec2;
    };

    template <>
    struct ScriptPropertyTypeTraits<Vec3>
    {
        static constexpr ScriptPropertyType Value = ScriptPropertyType::Vec3;
    };

    template <>
    struct ScriptPropertyTypeTraits<Vec4>
    {
        static constexpr ScriptPropertyType Value = ScriptPropertyType::Vec4;
    };

    template <>
    struct ScriptPropertyTypeTraits<UUID>
    {
        static constexpr ScriptPropertyType Value = ScriptPropertyType::UUID;
    };

    namespace Detail
    {
        inline std::string FormatDisplayName(const char* rawName)
        {
            std::string s(rawName);
            if (s.rfind("m_", 0) == 0)
                s = s.substr(2);
            return s;
        }
    }
}

// ── Attribute helpers (variadic, Unity-style) ─────────────────────────────────
#define EQN_RANGE(minVal, maxVal)   [](Equinox::ScriptPropertyAttributes& a){ a.HasRange = true; a.RangeMin = (minVal); a.RangeMax = (maxVal); }
#define EQN_HEADER(text)            [](Equinox::ScriptPropertyAttributes& a){ a.Header = (text); }
#define EQN_TOOLTIP(text)           [](Equinox::ScriptPropertyAttributes& a){ a.Tooltip = (text); }
#define EQN_HIDE_IN_INSPECTOR()     [](Equinox::ScriptPropertyAttributes& a){ a.HideInInspector = true; }
#define EQN_READ_ONLY()             [](Equinox::ScriptPropertyAttributes& a){ a.ReadOnly = true; }

// ── Script class registration macro ──────────────────────────────────────────
#define EQN_SCRIPT(ClassName)                                                               \
public:                                                                                     \
    using SelfType = ClassName;                                                             \
    static const char* StaticTypeName() { return #ClassName; }                              \
    const char* GetTypeName() const override { return #ClassName; }                         \
    std::unique_ptr<Equinox::Script> Clone() const override                                 \
    {                                                                                       \
        return std::make_unique<ClassName>(*this);                                          \
    }                                                                                       \
private:                                                                                    \
    static inline std::vector<Equinox::ScriptPropertyInfo>& _GetStaticProperties()          \
    {                                                                                       \
        static std::vector<Equinox::ScriptPropertyInfo> s_Props;                            \
        return s_Props;                                                                     \
    }                                                                                       \
    struct _ScriptAutoRegister                                                              \
    {                                                                                       \
        _ScriptAutoRegister()                                                               \
        {                                                                                   \
            Equinox::ScriptTypeInfo info;                                                   \
            info.Name = #ClassName;                                                         \
            info.Create = []() -> std::unique_ptr<Equinox::Script> { return std::make_unique<ClassName>(); }; \
            info.GetProperties = []() -> const std::vector<Equinox::ScriptPropertyInfo>& { return _GetStaticProperties(); };                                       \
            Equinox::ScriptRegistry::Get().RegisterScript(std::move(info));                 \
        }                                                                                   \
    };                                                                                      \
    static inline _ScriptAutoRegister _s_AutoRegister;

// ── Internal property registration helper ────────────────────────────────────
#define _EQN_REGISTER_PROP_IMPL(PropType, PropName, IsPub, IsSerField, ...)                 \
    struct _PropReg_##PropName                                                              \
    {                                                                                       \
        _PropReg_##PropName()                                                               \
        {                                                                                   \
            Equinox::ScriptPropertyInfo info;                                               \
            info.Name = #PropName;                                                          \
            info.DisplayName = Equinox::Detail::FormatDisplayName(#PropName);               \
            info.Type = Equinox::ScriptPropertyTypeTraits<PropType>::Value;                 \
            info.Offset = offsetof(SelfType, PropName);                                     \
            info.IsPublic = IsPub;                                                          \
            info.Attributes.SerializeField = IsSerField;                                    \
            auto apply = [&](auto&&... fn) { (fn(info.Attributes), ...); };                 \
            apply(__VA_ARGS__);                                                             \
            _GetStaticProperties().push_back(std::move(info));                              \
        }                                                                                   \
    };                                                                                      \
    static inline _PropReg_##PropName _s_PropReg_##PropName;

// Public variable: visible in inspector & serialized by default
#define EQN_PROPERTY(PropType, PropName, DefaultVal, ...)                                   \
public:                                                                                     \
    PropType PropName = DefaultVal;                                                         \
private:                                                                                    \
    _EQN_REGISTER_PROP_IMPL(PropType, PropName, true, true, __VA_ARGS__)                    \
public:

// Private variable with [SerializeField]: visible in inspector & serialized
#define EQN_SERIALIZE_FIELD(PropType, PropName, DefaultVal, ...)                            \
private:                                                                                    \
    PropType PropName = DefaultVal;                                                         \
    _EQN_REGISTER_PROP_IMPL(PropType, PropName, false, true, __VA_ARGS__)
