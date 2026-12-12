#pragma once

#include "equinox/core/UUID.h"

#include <cstdint>
#include <string>

namespace Equinox::Component
{
    struct MeshRenderer {
        UUID ModelUUID;
        uint32_t MeshIndex = 0;
        UUID MaterialUUID;
        bool isSkinned;

        // Tmp state for ImGui
        std::string modelNamePreview;
        std::string materialNamePreview;
    };
}
