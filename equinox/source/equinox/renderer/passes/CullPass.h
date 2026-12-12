#pragma once

#include "equinox/renderer/rendergraph/RenderGraph.h"
#include "equinox/renderer/backend/vulkan/VulkanComputePipeline.h"
#include "equinox/core/types/EquinoxMath.h"

#include <array>
#include <vulkan/vulkan.h>

namespace Equinox
{
    struct FrameDebugger;

    void AddCullComputePass(
        RG::RenderGraph&                rg,
        RG::BufferHandle                objectBuffer,
        RG::BufferHandle                indirectBuffer,
        VKComputePipeline*              pipeline,
        VkDescriptorSet                 descSet,
        const std::array<Vec4, 6>& frustumPlanes,
        u32                             objectCount,
        u32                             destOffset = 0,           // command index offset into indirect buffer
        const char*                     passName   = "FrustumCull",
        FrameDebugger*                  debugger   = nullptr);
}
