#include "eqnpch.h"
#include "equinox/renderer/resources/Texture.h"
#include "equinox/renderer/backend/vulkan/VulkanTexture.h"
#include "equinox/renderer/Renderer.h"
#include "equinox/renderer/RenderBackend.h"

namespace Equinox
{
    std::shared_ptr<Texture> Texture::Create(const fs::path& path)
    {
        switch (Renderer::GetBackend()->GetAPI()) {
            case RenderBackend::API::Vulkan: return std::make_shared<VKTexture>(path);
            default:
                EQN_CORE_ASSERT(false, "Unknown renderer API!");
                return nullptr;
        }
    }

    std::shared_ptr<Texture> Texture::Create(u32 width, u32 height, TextureFormat format, const void* data)
    {
        if (width == 0 || height == 0) {
            EQN_CORE_ERROR("Texture creation failed: Invalid dimensions {0}x{1}", width, height);
            return nullptr;
        }

        switch (Renderer::GetBackend()->GetAPI()) {
            case RenderBackend::API::Vulkan: return std::make_shared<VKTexture>(width, height, format, data);
            default:
                EQN_CORE_ASSERT(false, "Unknown renderer API!");
                return nullptr;
        }
    }

    std::shared_ptr<Texture> Texture::Create(u32 width, u32 height, TextureFormat format, const void* data, const TextureSettings& settings)
    {
        if (width == 0 || height == 0) {
            EQN_CORE_ERROR("Texture creation failed: Invalid dimensions {0}x{1}", width, height);
            return nullptr;
        }

        switch (Renderer::GetBackend()->GetAPI()) {
            case RenderBackend::API::Vulkan: return std::make_shared<VKTexture>(width, height, format, data, settings);
            default:
                EQN_CORE_ASSERT(false, "Unknown renderer API!");
                return nullptr;
        }
    }
}
