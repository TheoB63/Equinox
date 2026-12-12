#pragma once

#include "equinox/core/Version.h"

#include <filesystem>
#include <string>

namespace Equinox
{
    /// Represents a .eqnproj file — the entry point for a Equinox project.
    /// The project root is inferred from the directory containing the file.
    struct ProjectFile
    {
        std::string Name    = "Untitled";
        std::string Version = Equinox::GetVersionString();

        // Derived at load time — not serialized
        std::filesystem::path FilePath;      // Absolute path to the .eqnproj file
        std::filesystem::path ProjectRoot;   // Directory containing the .eqnproj
        std::filesystem::path AssetsRoot;    // ProjectRoot / "assets"

        /// Load a .eqnproj file. Returns true on success.
        bool Load(const std::filesystem::path& path);

        /// Save (create or overwrite) a .eqnproj file at the given path.
        bool Save(const std::filesystem::path& path) const;

        /// Search for a .eqnproj file:
        ///  1. If `hint` is a file path ending in .eqnproj, try to load it
        ///  2. If `hint` is a directory, look for *.eqnproj in it
        ///  3. If `hint` is empty, search the current working directory
        /// Returns true if a project was found and loaded.
        bool Discover(const std::filesystem::path& hint = "");

        bool IsValid() const { return !ProjectRoot.empty(); }
    };
}
