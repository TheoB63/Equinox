#include "eqnpch.h"
#include "equinox/renderer/shader/Shader.h"
#include "equinox/renderer/Renderer.h"
#include "equinox/renderer/RenderBackend.h"
#include "equinox/renderer/backend/vulkan/VulkanShader.h"

namespace Equinox
{
    std::shared_ptr<Shader> Shader::Create(ShaderStage stage, const std::vector<u32>& spirv, const fs::path& path)
    {
        switch (Renderer::GetBackend()->GetAPI())
        {
        case RenderBackend::API::Vulkan:
            return std::make_shared<VulkanShader>(stage, spirv, path);
        default:
            EQN_CORE_ASSERT(false, "Unknown RenderBackend!");
            return nullptr;
        }
    }
}
