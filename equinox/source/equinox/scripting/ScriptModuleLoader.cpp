#include "eqnpch.h"
#include "equinox/scripting/ScriptModuleLoader.h"
#include "equinox/scripting/ScriptCompiler.h"
#include "equinox/scripting/ScriptEngineContext.h"
#include "equinox/scripting/ScriptReflection.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#endif

namespace Equinox
{
    void ScriptModuleLoader::CleanAssembliesDirectory(const std::filesystem::path& assembliesDir)
    {
        std::error_code ec;
        if (!std::filesystem::exists(assembliesDir, ec))
            return;

        for (const auto& entry : std::filesystem::directory_iterator(assembliesDir, ec))
        {
            if (!entry.is_regular_file(ec))
                continue;
            const std::string name = entry.path().filename().string();
            if (name.rfind("ProjectScripts_", 0) == 0)
            {
                // Ignore error_code if a debugger still holds an older .pdb
                std::error_code removeEc;
                std::filesystem::remove(entry.path(), removeEc);
            }
        }
    }

    bool ScriptModuleLoader::LoadVersioned(
        const std::filesystem::path& sourceDllPath,
        const std::filesystem::path& assembliesDir,
        u64 epoch)
    {
#ifndef _WIN32
        return false;
#else
        std::error_code ec;
        if (!std::filesystem::exists(sourceDllPath, ec))
        {
            EQN_CORE_WARN("[ScriptModuleLoader] Source DLL not found: {}", sourceDllPath.string());
            return false;
        }

        std::filesystem::create_directories(assembliesDir, ec);
        const std::filesystem::path versionedDll =
            assembliesDir / ("ProjectScripts_" + std::to_string(epoch) + ".dll");

        if (!std::filesystem::copy_file(
                sourceDllPath,
                versionedDll,
                std::filesystem::copy_options::overwrite_existing,
                ec))
        {
            EQN_CORE_ERROR("[ScriptModuleLoader] Failed to shadow-copy '{}' -> '{}': {}",
                           sourceDllPath.string(), versionedDll.string(), ec.message());
            return false;
        }

        Unload();

        HMODULE handle = LoadLibraryW(versionedDll.c_str());
        if (!handle)
        {
            const DWORD err = GetLastError();
            EQN_CORE_ERROR("[ScriptModuleLoader] LoadLibraryW failed on '{}' (Win32 error {})",
                           versionedDll.string(), err);
            return false;
        }

        s_Module = handle;
        s_LoadedDllPath = versionedDll;

        using BindContextFn = void(*)(const ScriptEngineContext*);
        if (auto bindCtx = reinterpret_cast<BindContextFn>(GetProcAddress(handle, "Equinox_BindEngineContext")))
        {
            ScriptEngineContext ctx{};
            ctx.Registry    = &ScriptRegistry::Get();
            ctx.Logger      = &Log::GetLogger();
            ctx.TimeState   = Time::GetState();
            ctx.InputState  = Input::GetState();
            ctx.EditorHooks = EditorHooks::Get();
            bindCtx(&ctx);
        }
        else
        {
            // Fallback for legacy single-registry export
            using LegacyBindFn = void(*)(ScriptRegistry*);
            auto legacyBind = reinterpret_cast<LegacyBindFn>(GetProcAddress(handle, "Equinox_BindRegistry"));
            if (!legacyBind)
            {
                EQN_CORE_ERROR("[ScriptModuleLoader] Missing Equinox_BindEngineContext export in '{}'",
                               versionedDll.string());
                Unload();
                return false;
            }
            legacyBind(&ScriptRegistry::Get());
        }

        EQN_CORE_INFO("[ScriptModuleLoader] Loaded '{}' ({} scripts registered)",
                      versionedDll.filename().string(),
                      ScriptRegistry::Get().GetAllScriptNames().size());
        return true;
#endif
    }

    bool ScriptModuleLoader::LoadExistingBuild(const std::filesystem::path& projectRoot, u64 epoch)
    {
#ifndef _WIN32
        return false;
#else
        const std::string config = ScriptCompiler::GetHostBuildConfiguration();
        const std::filesystem::path assembliesDir = projectRoot / "Library" / "ScriptAssemblies";

        std::vector<std::filesystem::path> candidates;

        // Layout produced by the Premake script project: the DLL lives in
        // <workspace>/bin/<system>-<arch>/<config>/ProjectScripts/ProjectScripts.dll.
        // The project root can be either the workspace root or a project subfolder,
        // so probe both before falling back to the legacy locations.
        candidates.push_back(projectRoot / "bin" / "windows-x86_64" / config / "ProjectScripts" / "ProjectScripts.dll");
        candidates.push_back(projectRoot.parent_path() / "bin" / "windows-x86_64" / config / "ProjectScripts" / "ProjectScripts.dll");
        candidates.push_back(projectRoot / "bin" / config / "ProjectScripts.dll");

        wchar_t exePath[MAX_PATH]{};
        if (GetModuleFileNameW(nullptr, exePath, MAX_PATH) > 0)
        {
            const std::filesystem::path exeDir = std::filesystem::path(exePath).parent_path();
            candidates.push_back(exeDir / "ProjectScripts.dll");
            candidates.push_back(exeDir.parent_path() / "ProjectScripts" / "ProjectScripts.dll");
        }
        candidates.push_back(projectRoot / "bin" / "ProjectScripts.dll");

        std::error_code ec;
        for (const auto& candidate : candidates)
        {
            if (std::filesystem::exists(candidate, ec))
                return LoadVersioned(candidate, assembliesDir, epoch);
        }

        return false;
#endif
    }

    void ScriptModuleLoader::Unload()
    {
#ifdef _WIN32
        if (s_Module)
        {
            HMODULE handle = static_cast<HMODULE>(s_Module);

            // 1. Clear host registry BEFORE unmapping DLL function pointers
            ScriptRegistry::Get().UnregisterAll();

            // 2. Unbind shared engine pointers inside the DLL before DLL_PROCESS_DETACH
            using UnbindContextFn = void(*)();
            if (auto unbindCtx = reinterpret_cast<UnbindContextFn>(GetProcAddress(handle, "Equinox_UnbindEngineContext")))
            {
                unbindCtx();
            }

            // 3. Unmap the DLL from process address space
            FreeLibrary(handle);
            s_Module = nullptr;

            // 4. Delete the temporary versioned .dll copy now that Windows released its lock
            if (!s_LoadedDllPath.empty())
            {
                std::error_code ec;
                std::filesystem::remove(s_LoadedDllPath, ec);
                s_LoadedDllPath.clear();
            }
        }
#endif
    }
}
