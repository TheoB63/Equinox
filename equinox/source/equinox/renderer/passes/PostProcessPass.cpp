#include "eqnpch.h"
#include "equinox/scene/systems/RenderingSystem.h"
#include "equinox/renderer/RenderPipeline.h"
#include "equinox/core/diagnostics/Profiler.h"
#include "equinox/scene/Scene.h"
#include "equinox/scene/Components.h"
#include "equinox/renderer/Renderer.h"
#include "equinox/renderer/material/MaterialSystem.h"
#include "equinox/renderer/resources/BoneMatrixBuffer.h"
#include "equinox/renderer/backend/vulkan/VulkanBackend.h"
#include "equinox/renderer/backend/vulkan/VulkanContext.h"
#include "equinox/renderer/backend/vulkan/VulkanTexture.h"
#include "equinox/renderer/backend/vulkan/VulkanBuffer.h"
#include "equinox/renderer/material/Material.h"
#include "equinox/renderer/resources/Model.h"
#include "equinox/resources/AssetManager.h"
#include <vma/vk_mem_alloc.h>

namespace Equinox
{
    using namespace Component;

    RG::ResourceHandle RenderPipeline::AddPostProcessPass(
        RG::RenderGraph& rg, RG::ResourceHandle sceneColor, RG::ResourceHandle bloomResult)
    {
        if (!m_PostProcessPipeline || !m_CurrentView->targets->GetLDROutput())
            return sceneColor; // Fallback: pass HDR scene color through

        struct PostProcessPassData
        {
            RG::ResourceHandle output;
            RG::ResourceHandle hdrInput;
            RG::ResourceHandle bloomInput;
        };

        RG::ResourceHandle outputHandle;
        auto ldrVk = std::static_pointer_cast<VKTexture>(m_CurrentView->targets->GetLDROutput());

        rg.AddPass<PostProcessPassData>("PostProcess",
                                        [&](PostProcessPassData& data, RG::RenderPassBuilder& builder)
                                        {
                                            RG::TextureDesc desc;
                                            desc.name = "LDROutput";
                                            desc.width = m_CurrentView->targets->GetLDROutput()->GetWidth();
                                            desc.height = m_CurrentView->targets->GetLDROutput()->GetHeight();
                                            desc.format = RG::TextureFormat::RGBA8_Unorm;

                                            data.output = rg.ImportResource(desc,
                                                                            (void*)ldrVk->GetImage(),
                                                                            (void*)ldrVk->GetImageView(),
                                                                            RG::ResourceState::ShaderResource);
                                            data.output = builder.Write(data.output);

                                            data.hdrInput = builder.Read(sceneColor);
                                            if (bloomResult.IsValid())
                                                data.bloomInput = builder.Read(bloomResult);

                                            outputHandle = data.output;
                                        },
                                        [this](PostProcessPassData& data, RG::RenderPassContext& ctx)
                                        {
                                            m_System.m_FrameDebugger.BeginCapturePass(
                                                ctx.passIndex, "PostProcess", "LDROutput", false,
                                                {
                                                    "postprocess", 0, VK_CULL_MODE_NONE, VK_POLYGON_MODE_FILL, false,
                                                    false, false, false
                                                });

                                            VkCommandBuffer cmd = ctx.commandBuffer;
                                            m_PostProcessPipeline->Bind(cmd);

                                            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
                                                                    m_PostProcessPipeline->GetLayout(), 0, 1,
                                                                    &m_CurrentViewResources->compositeDescSet, 0,
                                                                    nullptr);

                                            u32 w = m_CurrentView->targets->GetLDROutput()->GetWidth();
                                            u32 h = m_CurrentView->targets->GetLDROutput()->GetHeight();

                                            VkViewport vp{};
                                            vp.width = (float)w;
                                            vp.height = (float)h;
                                            vp.maxDepth = 1.0f;
                                            vkCmdSetViewport(cmd, 0, 1, &vp);
                                            VkRect2D sc{};
                                            sc.extent = {w, h};
                                            vkCmdSetScissor(cmd, 0, 1, &sc);

                                            vkCmdDraw(cmd, 3, 1, 0, 0);

                                            ObjectPushConstants dummyPC{};
                                            m_System.m_FrameDebugger.CaptureDrawCall(
                                                "PostProcess", "FullscreenTriangle", "PostProcess", 0, 0, dummyPC,
                                                {
                                                    "postprocess", 0, VK_CULL_MODE_NONE, VK_POLYGON_MODE_FILL, false,
                                                    false, false, false
                                                });
                                            m_System.m_FrameDebugger.EndCapturePass();
                                        }
        );

        return outputHandle;
    }
}
