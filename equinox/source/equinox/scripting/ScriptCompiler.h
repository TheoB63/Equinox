#pragma once

#include "equinox/core/types/EquinoxTypes.h"

#include <filesystem>
#include <string>
#include <vector>

namespace Equinox
{
    struct ScriptDiagnostic
    {
        std::filesystem::path File;
        u32 Line = 0;
        u32 Column = 0;
        std::string Code;       // e.g. "C2065", "LNK2019"
        std::string Message;
        bool IsError = true;    // true = error/fatal error, false = warning
    };

    struct ScriptCompileResult
    {
        bool Success = false;
        i32 ExitCode = -1;
        f32 DurationSeconds = 0.0f;
        std::filesystem::path BuiltDllPath;
        std::filesystem::path BuiltPdbPath;
        std::string RawOutput;
        std::vector<ScriptDiagnostic> Diagnostics;

        u32 GetErrorCount() const
        {
            u32 count = 0;
            for (const auto& d : Diagnostics)
                if (d.IsError) ++count;
            return count;
        }

        u32 GetWarningCount() const
        {
            u32 count = 0;
            for (const auto& d : Diagnostics)
                if (!d.IsError) ++count;
            return count;
        }
    };

    class ScriptCompiler
    {
    public:
        // Locate MSBuild.exe via vswhere.exe (cached after first lookup).
        static std::filesystem::path FindMSBuildPath();

        // Returns "Debug", "Release", or "Dist" matching the running executable ABI.
        static const char* GetHostBuildConfiguration();

        // Compute deterministic FNV-1a hash over all script files (.h/.hpp/.cpp)
        // in <projectRoot>/assets/scripts so cold-start knows if a rebuild is needed.
        static u64 ComputeScriptsHash(const std::filesystem::path& scriptsDir);

        // Generate ProjectScripts.generated.cpp and ProjectScripts.vcxproj inside
        // <projectRoot>/Library/ScriptBuild/ and invoke MSBuild.exe synchronously
        // (intended to be called from ScriptEngine's background worker thread).
        static ScriptCompileResult BuildProjectScripts(
            const std::filesystem::path& engineRoot,
            const std::filesystem::path& projectRoot,
            u64 buildEpoch,
            bool streamOutput = false);

    private:
        static bool WriteFileIfChanged(const std::filesystem::path& path, const std::string& content);
        static std::string DetectPlatformToolset(const std::filesystem::path& engineRoot);

        static void GenerateRegistryCpp(
            const std::vector<std::filesystem::path>& headerFiles,
            const std::filesystem::path& outputCppPath);

        static bool GenerateVcxproj(
            const std::filesystem::path& engineRoot,
            const std::filesystem::path& vcxprojPath,
            const std::filesystem::path& generatedCppPath,
            const std::vector<std::filesystem::path>& headerFiles,
            const std::vector<std::filesystem::path>& sourceFiles,
            std::string& outError);

        static void ParseDiagnostics(
            const std::string& rawOutput,
            std::vector<ScriptDiagnostic>& outDiagnostics);
    };
}
