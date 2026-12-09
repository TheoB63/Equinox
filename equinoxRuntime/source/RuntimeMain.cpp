#include "equinox/core/App.h"
#include "equinox/core/diagnostics/Log.h"

#include <Windows.h>
#include <shellapi.h>

#include <string>
#include <vector>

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
    if (!app)
        return -1;

    app->Run();
    delete app;
    return 0;
}
