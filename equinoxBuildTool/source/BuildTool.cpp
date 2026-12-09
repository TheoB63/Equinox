#include "equinox/scripting/ScriptCompiler.h"

#include <chrono>
#include <filesystem>
#include <iostream>
#include <string>

namespace fs = std::filesystem;

int main(int argc, char** argv)
{
    fs::path engineRoot;
    fs::path projectRoot;

    for (int i = 1; i + 1 < argc; ++i)
    {
        const std::string arg = argv[i];
        if (arg == "--engine-root") engineRoot = fs::u8path(argv[++i]);
        else if (arg == "--project-root") projectRoot = fs::u8path(argv[++i]);
    }

    if (engineRoot.empty() || projectRoot.empty())
    {
        std::cerr << "Usage: EquinoxBuildTool --engine-root <path> --project-root <path>\n";
        return 2;
    }

    const auto epoch = static_cast<Equinox::u64>(
        std::chrono::steady_clock::now().time_since_epoch().count());
    std::cout << "Starting MSBuild for project C++ scripts..." << std::endl;
    const auto result = Equinox::ScriptCompiler::BuildProjectScripts(engineRoot, projectRoot, epoch, true);

    if (!result.Success)
    {
        std::cerr << "Project script build failed (exit " << result.ExitCode << ").\n";
        for (const auto& diagnostic : result.Diagnostics)
        {
            if (!diagnostic.IsError) continue;
            std::cerr << diagnostic.File.string() << ':' << diagnostic.Line << ':'
                      << diagnostic.Column << " " << diagnostic.Code << " "
                      << diagnostic.Message << '\n';
        }
        return 1;
    }

    std::cout << "Scripts built: " << result.BuiltDllPath.string() << '\n';
    return 0;
}
