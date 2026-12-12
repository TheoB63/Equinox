#pragma once

#include "equinox/resources/AssetImporter.h"
#include "equinox/core/types/EquinoxTypes.h"
#include "equinox/renderer/shader/Shader.h" // ShaderStage
#include <vector>

namespace Equinox
{
    // Single-stage shader asset payload. One file on disk = one stage = one artifact.
    struct ShaderAssetData : public AssetData
    {
        ShaderStage      Stage = ShaderStage::Unknown;
        std::vector<u32> SpirV;
        std::string      SourcePath; // Original source path for debug/reload
    };

    class ShaderImporter : public AssetImporter
    {
    public:
        bool Import(const std::filesystem::path& source, const std::filesystem::path& destination) override;
    };
}
