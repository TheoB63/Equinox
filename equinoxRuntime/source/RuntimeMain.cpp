#include "equinox/core/App.h"
#include "equinox/core/diagnostics/Log.h"

#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0602
#endif
#include <Windows.h>
#include <shellapi.h>

#include <string>
#include <vector>
#include <filesystem>

namespace Equinox
{
    void InstallEquinoxRuntimeHooks();

    App* CreateApp(int argc, char** argv)
    {
        return new App(argc, argv);
    }
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
    // Runtime DLLs that are specific to the game live in <Game>_Data/Binaries.
    // Delay-load lets us register that private directory before shaderc is first used.
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_DEFAULT_DIRS | LOAD_LIBRARY_SEARCH_USER_DIRS);
    std::vector<wchar_t> executablePathBuffer(32768);
    const DWORD pathLength = GetModuleFileNameW(nullptr, executablePathBuffer.data(),
                                                static_cast<DWORD>(executablePathBuffer.size()));
    DLL_DIRECTORY_COOKIE runtimeDllDirectory = nullptr;
    if (pathLength > 0 && pathLength < executablePathBuffer.size())
    {
        const std::filesystem::path executablePath(std::wstring(executablePathBuffer.data(), pathLength));
        const auto executableDir = executablePath.parent_path();
        const auto binaryDir = executableDir / (executablePath.stem().wstring() + L"_Data") / L"Binaries";
        if (std::filesystem::is_directory(binaryDir))
        {
            runtimeDllDirectory = AddDllDirectory(binaryDir.c_str());
            if (!runtimeDllDirectory)
                SetDllDirectoryW(binaryDir.c_str());
        }
    }

    Equinox::Log::Init();
    Equinox::InstallEquinoxRuntimeHooks();

    int argc = 0;
    LPWSTR* wideArgs = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::vector<std::string> utf8Args;
    std::vector<char*> argv;
    utf8Args.reserve(argc);
    argv.reserve(argc);

    for (int i = 0; i < argc; ++i)
    {
        const int bytes = WideCharToMultiByte(CP_UTF8, 0, wideArgs[i], -1, nullptr, 0, nullptr, nullptr);
        std::string arg(bytes > 0 ? bytes : 0, '\0');
        if (bytes > 0)
        {
            WideCharToMultiByte(CP_UTF8, 0, wideArgs[i], -1, arg.data(), bytes, nullptr, nullptr);
            arg.resize(bytes - 1); // omit the terminating NUL
        }
        utf8Args.push_back(std::move(arg));
    }
    if (wideArgs) LocalFree(wideArgs);
    for (auto& arg : utf8Args) argv.push_back(arg.data());

    Equinox::App* app = Equinox::CreateApp(argc, argv.data());
    int exitCode = -1;
    if (app)
    {
        app->Run();
        delete app;
        exitCode = 0;
    }
    if (runtimeDllDirectory)
        RemoveDllDirectory(runtimeDllDirectory);
    return exitCode;
}
