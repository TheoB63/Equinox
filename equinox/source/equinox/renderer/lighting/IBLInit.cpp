#include "eqnpch.h"
#include "equinox/renderer/RenderPipeline.h"
#include "equinox/renderer/backend/vulkan/VulkanContext.h"
#include "equinox/renderer/backend/vulkan/VulkanTexture.h"
#include "equinox/renderer/lighting/IBLPrecompute.h"

namespace Equinox
{
    void RenderPipeline::InitIBLResources(const fs::path& hdrPath)
    {
        VkDevice device = VulkanContext::Get().GetDevice();

        // Run precomputation (equirect -> cubemap -> irradiance -> prefilter -> BRDF LUT)
        IBLResult ibl = IBL::Precompute(hdrPath);

        m_IrradianceMap = ibl.irradianceMap;
        m_PrefilteredMap = ibl.prefilteredMap;
        m_BRDFLut = ibl.brdfLut;
        m_IBLSampler = ibl.iblSampler;
        m_SkyboxVB = ibl.skyboxVB;
        m_SkyboxVertSpv = std::move(ibl.skyboxVertSpv);
        m_SkyboxFragSpv = std::move(ibl.skyboxFragSpv);
        
        // Rewrite IBL bindings (Set 0 1-3) on every cached view so
        // ReloadSkybox picks up the new textures. No-op on first init.
        for (auto& [targets, vr] : m_ViewResources)
            WriteViewGlobalSet(vr);
    }

    void RenderPipeline::ReloadSkybox(const fs::path& hdrPath)
    {
        VkDevice device = VulkanContext::Get().GetDevice();
        vkDeviceWaitIdle(device);

        // Destroy old IBL sampler (textures freed by shared_ptr reset in InitIBLResources)
        if (m_IBLSampler)
        {
            vkDestroySampler(device, m_IBLSampler, nullptr);
            m_IBLSampler = VK_NULL_HANDLE;
        }

        InitIBLResources(hdrPath);

        // Rebuild skybox pipeline (new prefiltered map may have different mip count)
        m_SkyboxPipeline.reset();
        CreatePipelines();

        EQN_CORE_INFO("Skybox reloaded from '{}'", hdrPath.string());
    }
}
