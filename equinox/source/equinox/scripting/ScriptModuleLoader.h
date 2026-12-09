#pragma once

#include "equinox/core/types/EquinoxTypes.h"

#include <filesystem>

namespace Equinox
{
    class ScriptModuleLoader
    {
    public:
        // Copy sourceDllPath to <assembliesDir>/ProjectScripts_<epoch>.dll (avoiding Win32
        // file locks on MSBuild's output) and load + bind it into the engine.
        static bool LoadVersioned(
            const std::filesystem::path& sourceDllPath,
            const std::filesystem::path& assembliesDir,
            u64 epoch,
            bool shadowCopy = true);

        // Attempt to load an already-built ProjectScripts.dll for the project (cold start / Dist).
        static bool LoadExistingBuild(const std::filesystem::path& projectRoot, u64 epoch, bool shadowCopy = true);

        // Unbind engine context, clear ScriptRegistry, FreeLibrary, and remove temp DLL copy.
        static void Unload();

        // Remove unlocked ProjectScripts_* files from previous sessions.
        static void CleanAssembliesDirectory(const std::filesystem::path& assembliesDir);

        static bool IsLoaded() { return s_Module != nullptr; }
        static const std::filesystem::path& GetLoadedDllPath() { return s_LoadedDllPath; }

    private:
        static inline void* s_Module = nullptr;
        static inline std::filesystem::path s_LoadedDllPath;
    };
}
