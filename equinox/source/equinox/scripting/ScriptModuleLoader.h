#pragma once

#include <filesystem>

namespace Equinox
{
    class ScriptModuleLoader
    {
    public:
        static void GenerateScriptRegistryFile(const std::filesystem::path& projectRoot);
        
        static bool Load(const std::filesystem::path& dllPath);
        static void Unload();
    private:
        static inline void* s_Module = nullptr;
    };
}
