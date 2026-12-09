#include "eqnpch.h"
#include "equinox/scripting/ScriptCompiler.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#endif

#include <chrono>
#include <iostream>
#include <mutex>
#include <sstream>

namespace Equinox
{
    namespace
    {
        std::mutex s_MSBuildCacheMutex;
        std::filesystem::path s_CachedMSBuildPath;
        bool s_MSBuildSearched = false;

        std::string XmlEscape(const std::string& input)
        {
            std::string out;
            out.reserve(input.size());
            for (char c : input)
            {
                switch (c)
                {
                case '&':  out += "&amp;";  break;
                case '<':  out += "&lt;";   break;
                case '>':  out += "&gt;";   break;
                case '"':  out += "&quot;"; break;
                case '\'': out += "&apos;"; break;
                default:   out += c;        break;
                }
            }
            return out;
        }

        std::string TrimString(std::string s)
        {
            while (!s.empty() && (s.back() == '\r' || s.back() == '\n' || s.back() == ' ' || s.back() == '\t'))
                s.pop_back();
            size_t start = 0;
            while (start < s.size() && (s[start] == ' ' || s[start] == '\t' || s[start] == '\r' || s[start] == '\n'))
                ++start;
            return s.substr(start);
        }

#ifdef _WIN32
        // Run a command hidden and capture merged output; optionally mirror chunks to stdout for build logs.
        bool RunProcessCaptureOutput(
            const std::wstring& commandLine,
            const std::filesystem::path& workingDir,
            std::string& outOutput,
            i32& outExitCode,
            bool streamOutput = false)
        {
            SECURITY_ATTRIBUTES sa{};
            sa.nLength = sizeof(SECURITY_ATTRIBUTES);
            sa.bInheritHandle = TRUE;
            sa.lpSecurityDescriptor = nullptr;

            HANDLE readPipe = nullptr;
            HANDLE writePipe = nullptr;
            if (!CreatePipe(&readPipe, &writePipe, &sa, 0))
                return false;

            // Ensure read end of the pipe is NOT inherited by child process
            SetHandleInformation(readPipe, HANDLE_FLAG_INHERIT, 0);

            STARTUPINFOW si{};
            si.cb = sizeof(STARTUPINFOW);
            si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
            si.wShowWindow = SW_HIDE;
            si.hStdOutput = writePipe;
            si.hStdError = writePipe;
            si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);

            PROCESS_INFORMATION pi{};
            std::vector<wchar_t> mutableCmd(commandLine.begin(), commandLine.end());
            mutableCmd.push_back(L'\0');

            const std::wstring cwdW = workingDir.empty() ? std::wstring{} : workingDir.wstring();
            const BOOL created = CreateProcessW(
                nullptr,
                mutableCmd.data(),
                nullptr,
                nullptr,
                TRUE,
                CREATE_NO_WINDOW,
                nullptr,
                cwdW.empty() ? nullptr : cwdW.c_str(),
                &si,
                &pi);

            // Parent must close writePipe immediately so ReadFile hits EOF when child exits
            CloseHandle(writePipe);

            if (!created)
            {
                CloseHandle(readPipe);
                return false;
            }

            outOutput.clear();
            char buffer[4096];
            DWORD bytesRead = 0;
            while (ReadFile(readPipe, buffer, sizeof(buffer), &bytesRead, nullptr) && bytesRead > 0)
            {
                outOutput.append(buffer, bytesRead);
                if (streamOutput)
                {
                    std::cout.write(buffer, static_cast<std::streamsize>(bytesRead));
                    std::cout.flush();
                }
            }

            WaitForSingleObject(pi.hProcess, INFINITE);

            DWORD exitCode = 1;
            GetExitCodeProcess(pi.hProcess, &exitCode);
            outExitCode = static_cast<i32>(exitCode);

            CloseHandle(pi.hProcess);
            CloseHandle(pi.hThread);
            CloseHandle(readPipe);
            return true;
        }
#endif
    }

    const char* ScriptCompiler::GetHostBuildConfiguration()
    {
#if defined(DEBUG) || defined(_DEBUG)
        return "Debug";
#elif defined(DIST)
        return "Dist";
#else
        return "Release";
#endif
    }

    std::filesystem::path ScriptCompiler::FindMSBuildPath()
    {
        std::lock_guard<std::mutex> lock(s_MSBuildCacheMutex);
        if (s_MSBuildSearched)
            return s_CachedMSBuildPath;

        s_MSBuildSearched = true;

#ifdef _WIN32
        // 1. Locate vswhere.exe (same mechanism as scripts/build/build_windows.bat)
        std::vector<std::filesystem::path> vswhereCandidates;
        if (const char* pf86 = std::getenv("ProgramFiles(x86)"))
            vswhereCandidates.emplace_back(std::filesystem::path(pf86) / "Microsoft Visual Studio" / "Installer" / "vswhere.exe");
        vswhereCandidates.emplace_back("C:/Program Files (x86)/Microsoft Visual Studio/Installer/vswhere.exe");

        for (const auto& vswhere : vswhereCandidates)
        {
            std::error_code ec;
            if (!std::filesystem::exists(vswhere, ec))
                continue;

            std::wstring cmd = L"\"" + vswhere.wstring() +
                L"\" -latest -products * -requires Microsoft.Component.MSBuild -find MSBuild\\**\\Bin\\MSBuild.exe";

            std::string output;
            i32 exitCode = -1;
            if (RunProcessCaptureOutput(cmd, {}, output, exitCode) && exitCode == 0)
            {
                std::istringstream iss(output);
                std::string line;
                while (std::getline(iss, line))
                {
                    line = TrimString(line);
                    if (!line.empty() && std::filesystem::exists(line, ec))
                    {
                        s_CachedMSBuildPath = line;
                        EQN_CORE_INFO("[ScriptCompiler] Found MSBuild via vswhere: {}", s_CachedMSBuildPath.string());
                        return s_CachedMSBuildPath;
                    }
                }
            }
        }

        // 2. Fallback: check PATH via where.exe
        {
            std::string output;
            i32 exitCode = -1;
            if (RunProcessCaptureOutput(L"where.exe MSBuild.exe", {}, output, exitCode) && exitCode == 0)
            {
                std::istringstream iss(output);
                std::string line;
                while (std::getline(iss, line))
                {
                    line = TrimString(line);
                    std::error_code ec;
                    if (!line.empty() && std::filesystem::exists(line, ec))
                    {
                        s_CachedMSBuildPath = line;
                        EQN_CORE_INFO("[ScriptCompiler] Found MSBuild in PATH: {}", s_CachedMSBuildPath.string());
                        return s_CachedMSBuildPath;
                    }
                }
            }
        }
#endif

        EQN_CORE_WARN("[ScriptCompiler] MSBuild.exe not found! Install Visual Studio with C++ & MSBuild workload.");
        return {};
    }

    u64 ScriptCompiler::ComputeScriptsHash(const std::filesystem::path& scriptsDir)
    {
        u64 hash = 14695981039346656037ULL; // FNV-1a basis
        auto mixBytes = [&hash](const void* data, size_t len)
        {
            const auto* bytes = static_cast<const u8*>(data);
            for (size_t i = 0; i < len; ++i)
            {
                hash ^= bytes[i];
                hash *= 1099511628211ULL;
            }
        };
        auto mixU64 = [&mixBytes](u64 v) { mixBytes(&v, sizeof(u64)); };

        // Include host configuration in hash so switching Debug <-> Release triggers rebuild
        const std::string cfg = GetHostBuildConfiguration();
        mixBytes(cfg.data(), cfg.size());

        std::error_code ec;
        if (!std::filesystem::exists(scriptsDir, ec))
            return hash;

        std::vector<std::filesystem::path> files;
        for (const auto& entry : std::filesystem::recursive_directory_iterator(
                 scriptsDir, std::filesystem::directory_options::skip_permission_denied, ec))
        {
            if (!entry.is_regular_file(ec))
                continue;
            std::string ext = entry.path().extension().string();
            std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return (char)std::tolower(c); });
            if (ext == ".h" || ext == ".hpp" || ext == ".cpp")
                files.push_back(entry.path());
        }

        std::sort(files.begin(), files.end());

        for (const auto& f : files)
        {
            const std::string rel = std::filesystem::relative(f, scriptsDir, ec).generic_string();
            mixBytes(rel.data(), rel.size());

            auto wt = std::filesystem::last_write_time(f, ec);
            if (!ec)
                mixU64(static_cast<u64>(wt.time_since_epoch().count()));

            auto sz = std::filesystem::file_size(f, ec);
            if (!ec)
                mixU64(static_cast<u64>(sz));
        }

        return hash;
    }

    bool ScriptCompiler::WriteFileIfChanged(const std::filesystem::path& path, const std::string& content)
    {
        std::error_code ec;
        std::filesystem::create_directories(path.parent_path(), ec);

        if (std::filesystem::exists(path, ec))
        {
            std::ifstream existingFile(path, std::ios::binary);
            if (existingFile.is_open())
            {
                std::ostringstream ss;
                ss << existingFile.rdbuf();
                if (ss.str() == content)
                    return false; // Identical — preserve mtime for incremental MSBuild!
            }
        }

        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        out.write(content.data(), static_cast<std::streamsize>(content.size()));
        return true;
    }

    std::string ScriptCompiler::DetectPlatformToolset(const std::filesystem::path& engineRoot)
    {
        const std::filesystem::path eqnVcxproj = engineRoot / "Equinox.vcxproj";
        std::error_code ec;
        if (std::filesystem::exists(eqnVcxproj, ec))
        {
            std::ifstream file(eqnVcxproj);
            std::string line;
            const std::string openTag = "<PlatformToolset>";
            const std::string closeTag = "</PlatformToolset>";
            while (std::getline(file, line))
            {
                auto pos = line.find(openTag);
                if (pos != std::string::npos)
                {
                    pos += openTag.size();
                    auto end = line.find(closeTag, pos);
                    if (end != std::string::npos && end > pos)
                        return line.substr(pos, end - pos);
                }
            }
        }
        return "$(DefaultPlatformToolset)";
    }

    void ScriptCompiler::GenerateRegistryCpp(
        const std::vector<std::filesystem::path>& headerFiles,
        const std::filesystem::path& outputCppPath)
    {
        std::ostringstream out;
        out << "// Auto-generated by Equinox ScriptCompiler - DO NOT EDIT\n";
        out << "#include \"equinox/scripting/ScriptEngineContext.h\"\n";
        out << "#include \"equinox/scripting/ScriptReflection.h\"\n\n";

        for (const auto& header : headerFiles)
        {
            out << "#include \"" << header.generic_string() << "\"\n";
        }

        out << "\nextern \"C\" __declspec(dllexport) void Equinox_BindEngineContext(const Equinox::ScriptEngineContext* ctx)\n"
            << "{\n"
            << "    if (!ctx)\n"
            << "        return;\n"
            << "    if (ctx->Logger)\n"
            << "        Equinox::Log::SetLogger(*ctx->Logger);\n"
            << "    if (ctx->TimeState)\n"
            << "        Equinox::Time::BindState(ctx->TimeState);\n"
            << "    if (ctx->InputState)\n"
            << "        Equinox::Input::BindState(ctx->InputState);\n"
            << "    Equinox::EditorHooks::Register(ctx->EditorHooks);\n"
            << "    if (ctx->Registry)\n"
            << "        Equinox::ScriptRegistry::SetInstance(ctx->Registry);\n"
            << "}\n\n"
            << "extern \"C\" __declspec(dllexport) void Equinox_UnbindEngineContext()\n"
            << "{\n"
            << "    Equinox::ScriptRegistry::ResetInstance();\n"
            << "    Equinox::EditorHooks::Register(nullptr);\n"
            << "    Equinox::Input::BindState(nullptr);\n"
            << "    Equinox::Time::BindState(nullptr);\n"
            << "    Equinox::Log::ResetLogger();\n"
            << "}\n";

        WriteFileIfChanged(outputCppPath, out.str());
    }

    bool ScriptCompiler::GenerateVcxproj(
        const std::filesystem::path& engineRoot,
        const std::filesystem::path& vcxprojPath,
        const std::filesystem::path& generatedCppPath,
        const std::vector<std::filesystem::path>& headerFiles,
        const std::vector<std::filesystem::path>& sourceFiles,
        std::string& outError)
    {
        const std::string config = GetHostBuildConfiguration();
        const bool isDebug = (config == "Debug");
        const bool isDist  = (config == "Dist");
        const std::filesystem::path workspaceRoot = engineRoot.parent_path();
        const std::string toolset = DetectPlatformToolset(engineRoot);

        // Locate directory containing prebuilt engine static libs (next to running exe or under workspace/bin)
        std::vector<std::filesystem::path> binSearchRoots;
#ifdef _WIN32
        wchar_t exeBuf[MAX_PATH]{};
        if (GetModuleFileNameW(nullptr, exeBuf, MAX_PATH) > 0)
        {
            // <Workspace>/bin/windows-x86_64/<Config>/EquinoxApp/EquinoxApp.exe -> parent.parent = <Config> root
            const auto exeDir = std::filesystem::path(exeBuf).parent_path();
            if (exeDir.has_parent_path())
                binSearchRoots.push_back(exeDir.parent_path());
        }
#endif
        binSearchRoots.push_back(workspaceRoot / "bin" / "windows-x86_64" / config);
        binSearchRoots.push_back(engineRoot / "extern" / "bin" / "windows-x86_64" / config);

        auto findStaticLib = [&](const char* libFolder, const char* libFile) -> std::filesystem::path
        {
            std::error_code ec;
            for (const auto& root : binSearchRoots)
            {
                auto candidate = root / libFolder / libFile;
                if (std::filesystem::exists(candidate, ec))
                    return std::filesystem::absolute(candidate, ec);
            }
            return {};
        };

        const auto equinoxLib = findStaticLib("Equinox", "Equinox.lib");
        if (equinoxLib.empty())
        {
            outError = "Equinox.lib not found for configuration '" + config +
                       "'. Build the Equinox engine solution once before compiling scripts.";
            return false;
        }

        std::vector<std::filesystem::path> linkLibs = { equinoxLib };
        const std::pair<const char*, const char*> optionalStaticLibs[] = {
            { "Tracy",       "Tracy.lib"       },
            { "glm",         "glm.lib"         },
            { "glfw",        "glfw.lib"        },
            { "glad",        "glad.lib"        },
            { "imgui",       "imgui.lib"       },
            { "imguizmo",    "imguizmo.lib"    },
            { "spirv-cross", "spirv-cross.lib" },
            { "assimp",      "assimp.lib"      },
        };

        for (const auto& [folder, file] : optionalStaticLibs)
        {
            auto found = findStaticLib(folder, file);
            if (!found.empty())
                linkLibs.push_back(found);
        }

        // Include directories matching equinox/premake5.lua
        const std::vector<std::filesystem::path> includeDirs = {
            engineRoot / "source",
            engineRoot / "extern" / "source",
            engineRoot / "extern" / "config-headers",
            engineRoot / "extern" / "source" / "assimp" / "include",
            engineRoot / "extern" / "source" / "glad" / "include",
            engineRoot / "extern" / "source" / "glfw" / "include",
            engineRoot / "extern" / "source" / "glm",
            engineRoot / "extern" / "source" / "imgui",
            engineRoot / "extern" / "source" / "imguizmo",
            engineRoot / "extern" / "source" / "spdlog" / "include",
            engineRoot / "extern" / "source" / "tracy" / "public",
            engineRoot / "extern" / "source" / "vulkan" / "include",
            engineRoot / "extern" / "source" / "spirv-cross",
        };

        std::string includesJoined;
        for (const auto& inc : includeDirs)
            includesJoined += XmlEscape(inc.generic_string()) + ";";
        includesJoined += "%(AdditionalIncludeDirectories)";

        std::string libsJoined;
        for (const auto& lib : linkLibs)
            libsJoined += "\"" + XmlEscape(lib.generic_string()) + "\";";
        libsJoined += "vulkan-1.lib;shaderc_shared.lib;ws2_32.lib;dbghelp.lib;%(AdditionalDependencies)";

        std::string libDirsJoined = XmlEscape((engineRoot / "extern" / "source" / "vulkan" / "lib").generic_string()) + ";";
        if (const char* vkSdk = std::getenv("VULKAN_SDK"))
            libDirsJoined += XmlEscape((std::filesystem::path(vkSdk) / "Lib").generic_string()) + ";";
        libDirsJoined += "%(AdditionalLibraryDirectories)";

        std::string defines = "GLFW_INCLUDE_NONE;FMT_HEADER_ONLY=1;EQUINOX_SPIRV_CROSS_ENABLED=1;SPIRV_CROSS_EXCEPTIONS_TO_ASSERTIONS;";
        if (isDebug)
            defines += "DEBUG;TRACY_ENABLE;TRACY_FIBERS;";
        else if (isDist)
            defines += "DIST;";
        else
            defines += "RELEASE;TRACY_ENABLE;TRACY_FIBERS;";
        defines += "%(PreprocessorDefinitions)";

        std::ostringstream xml;
        xml << "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
            << "<Project DefaultTargets=\"Build\" xmlns=\"http://schemas.microsoft.com/developer/msbuild/2003\">\n"
            << "  <ItemGroup Label=\"ProjectConfigurations\">\n"
            << "    <ProjectConfiguration Include=\"" << config << "|x64\">\n"
            << "      <Configuration>" << config << "</Configuration>\n"
            << "      <Platform>x64</Platform>\n"
            << "    </ProjectConfiguration>\n"
            << "  </ItemGroup>\n"
            << "  <PropertyGroup Label=\"Globals\">\n"
            << "    <ProjectGuid>{D6B12A94-82E5-4B9E-9A41-7C8B5E20A411}</ProjectGuid>\n"
            << "    <Keyword>Win32Proj</Keyword>\n"
            << "    <RootNamespace>ProjectScripts</RootNamespace>\n"
            << "    <WindowsTargetPlatformVersion>10.0</WindowsTargetPlatformVersion>\n"
            << "  </PropertyGroup>\n"
            << "  <Import Project=\"$(VCTargetsPath)\\Microsoft.Cpp.Default.props\" />\n"
            << "  <PropertyGroup Label=\"Configuration\">\n"
            << "    <ConfigurationType>DynamicLibrary</ConfigurationType>\n"
            << "    <UseDebugLibraries>" << (isDebug ? "true" : "false") << "</UseDebugLibraries>\n"
            << "    <CharacterSet>Unicode</CharacterSet>\n"
            << "    <PlatformToolset>" << XmlEscape(toolset) << "</PlatformToolset>\n"
            << "  </PropertyGroup>\n"
            << "  <Import Project=\"$(VCTargetsPath)\\Microsoft.Cpp.props\" />\n"
            << "  <PropertyGroup>\n"
            << "    <LinkIncremental>false</LinkIncremental>\n"
            << "    <OutDir>$(ProjectDir)bin\\" << config << "\\</OutDir>\n"
            << "    <IntDir>$(ProjectDir)obj\\" << config << "\\</IntDir>\n"
            << "    <TargetName>ProjectScripts</TargetName>\n"
            << "    <TargetExt>.dll</TargetExt>\n"
            << "    <PdbOutputFile Condition=\"'$(PdbOutputFile)'==''\">$(OutDir)ProjectScripts.pdb</PdbOutputFile>\n"
            << "  </PropertyGroup>\n"
            << "  <ItemDefinitionGroup>\n"
            << "    <ClCompile>\n"
            << "      <PrecompiledHeader>NotUsing</PrecompiledHeader>\n"
            << "      <WarningLevel>Level3</WarningLevel>\n"
            << "      <PreprocessorDefinitions>" << defines << "</PreprocessorDefinitions>\n"
            << "      <AdditionalIncludeDirectories>" << includesJoined << "</AdditionalIncludeDirectories>\n"
            << "      <DebugInformationFormat>ProgramDatabase</DebugInformationFormat>\n"
            << "      <Optimization>" << (isDebug ? "Disabled" : "Full") << "</Optimization>\n"
            << "      <RuntimeLibrary>" << (isDebug ? "MultiThreadedDebugDLL" : "MultiThreadedDLL") << "</RuntimeLibrary>\n"
            << "      <MultiProcessorCompilation>true</MultiProcessorCompilation>\n"
            << "      <AdditionalOptions>/utf-8 %(AdditionalOptions)</AdditionalOptions>\n"
            << "      <LanguageStandard>stdcpp20</LanguageStandard>\n"
            << "    </ClCompile>\n"
            << "    <Link>\n"
            << "      <SubSystem>Windows</SubSystem>\n"
            << "      <GenerateDebugInformation>true</GenerateDebugInformation>\n"
            << "      <ProgramDatabaseFile>$(PdbOutputFile)</ProgramDatabaseFile>\n"
            << "      <AdditionalLibraryDirectories>" << libDirsJoined << "</AdditionalLibraryDirectories>\n"
            << "      <AdditionalDependencies>" << libsJoined << "</AdditionalDependencies>\n"
            << "    </Link>\n"
            << "  </ItemDefinitionGroup>\n"
            << "  <ItemGroup>\n"
            << "    <ClCompile Include=\"" << XmlEscape(generatedCppPath.generic_string()) << "\" />\n";

        for (const auto& cpp : sourceFiles)
            xml << "    <ClCompile Include=\"" << XmlEscape(cpp.generic_string()) << "\" />\n";

        xml << "  </ItemGroup>\n";

        if (!headerFiles.empty())
        {
            xml << "  <ItemGroup>\n";
            for (const auto& hdr : headerFiles)
                xml << "    <ClInclude Include=\"" << XmlEscape(hdr.generic_string()) << "\" />\n";
            xml << "  </ItemGroup>\n";
        }

        xml << "  <Import Project=\"$(VCTargetsPath)\\Microsoft.Cpp.targets\" />\n"
            << "</Project>\n";

        WriteFileIfChanged(vcxprojPath, xml.str());
        return true;
    }

    void ScriptCompiler::ParseDiagnostics(
        const std::string& rawOutput,
        std::vector<ScriptDiagnostic>& outDiagnostics)
    {
        outDiagnostics.clear();
        std::istringstream stream(rawOutput);
        std::string line;

        while (std::getline(stream, line))
        {
            line = TrimString(line);
            if (line.empty())
                continue;

            // Strip trailing " [C:\...\ProjectScripts.vcxproj]" added by MSBuild
            if (line.back() == ']')
            {
                auto bracketPos = line.rfind(" [");
                if (bracketPos != std::string::npos)
                    line = line.substr(0, bracketPos);
            }

            // Look for ": error ", ": fatal error ", or ": warning "
            size_t kindPos = std::string::npos;
            bool isError = true;
            size_t kindLen = 0;

            if ((kindPos = line.find(": fatal error ")) != std::string::npos)
            {
                isError = true;
                kindLen = std::strlen(": fatal error ");
            }
            else if ((kindPos = line.find(": error ")) != std::string::npos)
            {
                isError = true;
                kindLen = std::strlen(": error ");
            }
            else if ((kindPos = line.find(": warning ")) != std::string::npos)
            {
                isError = false;
                kindLen = std::strlen(": warning ");
            }
            else
            {
                continue;
            }

            ScriptDiagnostic diag;
            diag.IsError = isError;

            // Left side: "filepath(line,col)" or "filepath(line)" or "LINK"
            std::string location = line.substr(0, kindPos);
            if (!location.empty() && location.back() == ')')
            {
                auto openParen = location.rfind('(');
                if (openParen != std::string::npos)
                {
                    diag.File = location.substr(0, openParen);
                    std::string coords = location.substr(openParen + 1, location.size() - openParen - 2);
                    auto comma = coords.find(',');
                    try
                    {
                        if (comma != std::string::npos)
                        {
                            diag.Line = static_cast<u32>(std::stoul(coords.substr(0, comma)));
                            diag.Column = static_cast<u32>(std::stoul(coords.substr(comma + 1)));
                        }
                        else
                        {
                            diag.Line = static_cast<u32>(std::stoul(coords));
                        }
                    }
                    catch (...) {}
                }
                else
                {
                    diag.File = location;
                }
            }
            else
            {
                diag.File = location;
            }

            // Right side: "C2065: 'x': undeclared identifier"
            std::string rest = line.substr(kindPos + kindLen);
            auto colonPos = rest.find(": ");
            if (colonPos != std::string::npos && colonPos < 16)
            {
                diag.Code = TrimString(rest.substr(0, colonPos));
                diag.Message = TrimString(rest.substr(colonPos + 2));
            }
            else
            {
                diag.Message = TrimString(rest);
            }

            // Ignore generic external header warnings (only keep user script warnings or any errors)
            if (!diag.IsError)
            {
                const std::string fileStr = diag.File.generic_string();
                if (fileStr.find("/extern/") != std::string::npos)
                    continue;
            }

            outDiagnostics.push_back(std::move(diag));
        }
    }

    ScriptCompileResult ScriptCompiler::BuildProjectScripts(
        const std::filesystem::path& engineRoot,
        const std::filesystem::path& projectRoot,
        u64 buildEpoch,
        bool streamOutput)
    {
        using Clock = std::chrono::steady_clock;
        const auto startTime = Clock::now();

        ScriptCompileResult result;

#ifndef _WIN32
        (void)streamOutput;
        result.RawOutput = "Runtime C++ MSBuild compilation is only supported on Windows.";
        result.Diagnostics.push_back({ {}, 0, 0, "PLATFORM", result.RawOutput, true });
        return result;
#else
        const std::filesystem::path msbuild = FindMSBuildPath();
        if (msbuild.empty())
        {
            result.RawOutput = "MSBuild.exe could not be located via vswhere.exe or PATH. Make sure Visual Studio (Desktop development with C++) is installed.";
            result.Diagnostics.push_back({ {}, 0, 0, "MSBUILD", result.RawOutput, true });
            return result;
        }

        const std::filesystem::path scriptsDir = projectRoot / "assets" / "scripts";
        const std::filesystem::path buildDir = projectRoot / "Library" / "ScriptBuild";
        const std::filesystem::path assembliesDir = projectRoot / "Library" / "ScriptAssemblies";

        std::error_code ec;
        std::filesystem::create_directories(buildDir, ec);
        std::filesystem::create_directories(assembliesDir, ec);

        std::vector<std::filesystem::path> headerFiles;
        std::vector<std::filesystem::path> sourceFiles;

        if (std::filesystem::exists(scriptsDir, ec))
        {
            for (const auto& entry : std::filesystem::recursive_directory_iterator(
                     scriptsDir, std::filesystem::directory_options::skip_permission_denied, ec))
            {
                if (!entry.is_regular_file(ec))
                    continue;

                std::string ext = entry.path().extension().string();
                std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return (char)std::tolower(c); });

                if (ext == ".h" || ext == ".hpp")
                    headerFiles.push_back(std::filesystem::absolute(entry.path(), ec));
                else if (ext == ".cpp")
                    sourceFiles.push_back(std::filesystem::absolute(entry.path(), ec));
            }
        }

        std::sort(headerFiles.begin(), headerFiles.end());
        std::sort(sourceFiles.begin(), sourceFiles.end());

        const std::filesystem::path generatedCppPath = std::filesystem::absolute(buildDir / "ProjectScripts.generated.cpp", ec);
        const std::filesystem::path vcxprojPath = std::filesystem::absolute(buildDir / "ProjectScripts.vcxproj", ec);

        GenerateRegistryCpp(headerFiles, generatedCppPath);

        std::string genError;
        if (!GenerateVcxproj(engineRoot, vcxprojPath, generatedCppPath, headerFiles, sourceFiles, genError))
        {
            result.RawOutput = genError;
            result.Diagnostics.push_back({ vcxprojPath, 0, 0, "CONFIG", genError, true });
            return result;
        }

        const std::string config = GetHostBuildConfiguration();
        const std::filesystem::path pdbPath = std::filesystem::absolute(
            assembliesDir / ("ProjectScripts_" + std::to_string(buildEpoch) + ".pdb"), ec);

        // Delete existing DLL in build output before invoking MSBuild so link.exe ALWAYS
        // emits a fresh binary embedding the new epoch's PDB path (never locked because
        // LoadLibraryW only ever opens copies in Library/ScriptAssemblies/).
        const std::filesystem::path outDllPath = buildDir / "bin" / config / "ProjectScripts.dll";
        if (std::filesystem::exists(outDllPath, ec))
            std::filesystem::remove(outDllPath, ec);

        const std::wstring verbosity = streamOutput ? L"normal" : L"minimal";
        std::wstring cmd = L"\"" + msbuild.wstring() + L"\" \"" + vcxprojPath.wstring() +
            L"\" /t:Build /p:Configuration=" + std::wstring(config.begin(), config.end()) +
            L" /p:Platform=x64 /p:PdbOutputFile=\"" + pdbPath.wstring() +
            L"\" /m /nologo /v:" + verbosity;

        i32 exitCode = -1;
        std::string rawOutput;
        const bool launched = RunProcessCaptureOutput(cmd, buildDir, rawOutput, exitCode, streamOutput);

        const auto endTime = Clock::now();
        result.DurationSeconds = std::chrono::duration<f32>(endTime - startTime).count();
        result.ExitCode = exitCode;
        result.RawOutput = rawOutput;

        if (!launched)
        {
            result.RawOutput = "Failed to launch MSBuild.exe process.";
            result.Diagnostics.push_back({ msbuild, 0, 0, "PROCESS", result.RawOutput, true });
            return result;
        }

        ParseDiagnostics(rawOutput, result.Diagnostics);

        if (exitCode == 0 && std::filesystem::exists(outDllPath, ec))
        {
            result.Success = true;
            result.BuiltDllPath = outDllPath;
            result.BuiltPdbPath = pdbPath;
        }
        else
        {
            result.Success = false;
            if (result.GetErrorCount() == 0)
            {
                result.Diagnostics.push_back({
                    vcxprojPath, 0, 0, "BUILD",
                    rawOutput.empty() ? "MSBuild failed with exit code " + std::to_string(exitCode) : TrimString(rawOutput),
                    true
                });
            }
        }

        return result;
#endif
    }
}
