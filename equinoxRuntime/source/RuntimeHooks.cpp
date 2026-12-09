#include "equinox/core/EditorHooks.h"
#include "equinox/core/diagnostics/Log.h"
#include "equinox/renderer/Renderer.h"
#include "equinox/renderer/RenderBackend.h"
#include "equinox/renderer/backend/vulkan/VulkanBackend.h"
#include "equinox/renderer/backend/vulkan/VulkanContext.h"
#include "equinox/renderer/backend/vulkan/VulkanTexture.h"
#include "equinox/renderer/resources/Texture.h"
#include "equinox/scene/Scene.h"
#include "equinox/scene/systems/RenderingSystem.h"
#include "equinox/scene/systems/SystemRegistry.h"
#include "equinox/platform/Window.h"

#include <imgui.h>
#include <backends/imgui_impl_glfw.h>
#include <backends/imgui_impl_vulkan.h>
#include <GLFW/glfw3.h>

#include <algorithm>
#include <cstdio>
#include <memory>

namespace Equinox
{
    namespace
    {
        class RuntimeHooks final : public IEditorHooks
        {
        public:
            void Init(Window* window) override
            {
                m_Window = window;
                IMGUI_CHECKVERSION();
                ImGui::CreateContext();

                ImGuiIO& io = ImGui::GetIO();
                io.IniFilename = nullptr;
                io.ConfigFlags = 0;
                ImGui::StyleColorsDark();
                ImGui::GetStyle().WindowPadding = ImVec2(0.0f, 0.0f);

                ImGui_ImplGlfw_InitForVulkan(static_cast<GLFWwindow*>(window->GetNativeWindow()), false);

                auto& vk = VulkanContext::Get();
                auto* renderer = static_cast<VulkanBackend*>(Renderer::GetBackend());
                VkDescriptorPoolSize poolSize{ VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 64 };
                VkDescriptorPoolCreateInfo poolInfo{ VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
                poolInfo.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
                poolInfo.maxSets = 64;
                poolInfo.poolSizeCount = 1;
                poolInfo.pPoolSizes = &poolSize;
                vkCreateDescriptorPool(vk.GetDevice(), &poolInfo, nullptr, &m_ImGuiPool);

                ImGui_ImplVulkan_InitInfo info{};
                info.Instance = vk.GetInstance();
                info.PhysicalDevice = vk.GetPhysicalDevice();
                info.Device = vk.GetDevice();
                info.QueueFamily = vk.GetGraphicsFamily();
                info.Queue = vk.GetGraphicsQueue();
                info.PipelineCache = VK_NULL_HANDLE;
                info.DescriptorPool = m_ImGuiPool;
                info.MinImageCount = MAX_FRAMES_IN_FLIGHT;
                info.ImageCount = MAX_FRAMES_IN_FLIGHT;
                info.MSAASamples = VK_SAMPLE_COUNT_1_BIT;
                info.Allocator = nullptr;
                info.CheckVkResultFn = nullptr;
                info.UseDynamicRendering = true;

                const VkFormat swapchainFormat = renderer->GetSwapchain().GetImageFormat();
                info.PipelineRenderingCreateInfo = { VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO };
                info.PipelineRenderingCreateInfo.colorAttachmentCount = 1;
                info.PipelineRenderingCreateInfo.pColorAttachmentFormats = &swapchainFormat;
                ImGui_ImplVulkan_Init(&info);
                ImGui_ImplVulkan_CreateFontsTexture();

                if (auto rs = SystemRegistry::GetSystem<RenderingSystem>())
                    rs->SetGridVisible(false);
            }

            void SetActiveScene(std::shared_ptr<Scene> scene) override { m_Scene = std::move(scene); }

            void Shutdown() override
            {
                Renderer::WaitForGPU();
                ReleaseTexture();
                ImGui_ImplVulkan_Shutdown();
                ImGui_ImplGlfw_Shutdown();
                if (m_ImGuiPool != VK_NULL_HANDLE)
                {
                    vkDestroyDescriptorPool(VulkanContext::Get().GetDevice(), m_ImGuiPool, nullptr);
                    m_ImGuiPool = VK_NULL_HANDLE;
                }
                if (ImGui::GetCurrentContext())
                    ImGui::DestroyContext();
                m_Scene.reset();
                m_Window = nullptr;
            }

            void BeginFrame() override
            {
                ImGui_ImplVulkan_NewFrame();
                ImGui_ImplGlfw_NewFrame();
                ImGui::NewFrame();
            }

            void Render() override
            {
                ImGuiViewport* viewport = ImGui::GetMainViewport();
                ImGui::SetNextWindowPos(viewport->Pos);
                ImGui::SetNextWindowSize(viewport->Size);
                ImGui::SetNextWindowViewport(viewport->ID);
                constexpr ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration |
                    ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                    ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNavFocus;
                ImGui::Begin("Equinox Runtime", nullptr, flags);

                if (auto rs = SystemRegistry::GetSystem<RenderingSystem>())
                {
                    const auto& texture = rs->GetSceneColor();
                    if (texture)
                    {
                        BindTexture(texture);
                        const ImVec2 avail = ImGui::GetContentRegionAvail();
                        const float textureAspect = static_cast<float>(texture->GetWidth()) /
                                                    static_cast<float>(std::max(texture->GetHeight(), 1u));
                        const float viewAspect = avail.x / std::max(avail.y, 1.0f);
                        ImVec2 imageSize = avail;
                        if (viewAspect > textureAspect)
                            imageSize.x = avail.y * textureAspect;
                        else
                            imageSize.y = avail.x / textureAspect;
                        const ImVec2 padding((avail.x - imageSize.x) * 0.5f,
                                             (avail.y - imageSize.y) * 0.5f);
                        const ImVec2 cursor = ImGui::GetCursorPos();
                        ImGui::SetCursorPos(ImVec2(cursor.x + padding.x, cursor.y + padding.y));
                        ImGui::Image(reinterpret_cast<ImTextureID>(m_TextureSet), imageSize);
                    }
                    else
                    {
                        ImGui::SetCursorPosY(ImGui::GetWindowHeight() * 0.5f - 8.0f);
                        ImGui::SetCursorPosX(ImGui::GetWindowWidth() * 0.5f - 80.0f);
                        ImGui::TextDisabled("Loading game view...");
                    }
                }
                if (m_ShowFPS)
                {
                    char fpsText[48]{};
                    std::snprintf(fpsText, sizeof(fpsText), "FPS: %.0f", ImGui::GetIO().Framerate);
                    const ImVec2 hudPos(viewport->Pos.x + 12.0f, viewport->Pos.y + 12.0f);
                    const ImVec2 textSize = ImGui::CalcTextSize(fpsText);
                    ImDrawList* drawList = ImGui::GetWindowDrawList();
                    drawList->AddRectFilled(
                        ImVec2(hudPos.x - 6.0f, hudPos.y - 4.0f),
                        ImVec2(hudPos.x + textSize.x + 6.0f, hudPos.y + textSize.y + 4.0f),
                        IM_COL32(12, 16, 22, 190), 4.0f);
                    drawList->AddText(hudPos, IM_COL32(240, 245, 255, 255), fpsText);
                }

                ImGui::End();
            }

            void EndFrame() override { ImGui::Render(); }
            void OnProjectChanged() override {}
            void SaveSettings() override {}
            bool WantCaptureKeyboard() override { return false; }
            bool WantCaptureMouse() override { return false; }
            void GetViewportState(EditorViewportState& out) override
            {
                // App detects m_RuntimeScenePath after TransformSystem and injects
                // the active scene camera into RenderingSystem for this frame.
                out = {};
            }
            PlayState GetPlayState() const override { return PlayState::Playing; }
            bool ConsumeStepRequest() override { return false; }
            void SetRuntimeShowFPS(bool enabled) override { m_ShowFPS = enabled; }
            std::filesystem::path GetProjectCurrentDir() override { return {}; }
            void ShowProjectLauncher() override {}
            bool HasPendingProject() override { return false; }
            std::filesystem::path ConsumePendingProject() override { return {}; }
            void AddRecentProject(const std::string&, const std::filesystem::path&) override {}
            void HideProjectLauncher() override {}
            void SetPendingProject(const std::filesystem::path&) override {}

        private:
            void BindTexture(const std::shared_ptr<Texture>& texture)
            {
                if (texture == m_LastTexture && m_TextureSet != VK_NULL_HANDLE)
                    return;

                if (m_LastTexture)
                    Renderer::WaitForGPU();
                ReleaseTexture();
                auto vkTexture = std::static_pointer_cast<VKTexture>(texture);
                m_TextureSet = ImGui_ImplVulkan_AddTexture(
                    vkTexture->GetSampler(), vkTexture->GetImageView(),
                    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
                m_LastTexture = texture;
            }

            void ReleaseTexture()
            {
                if (m_TextureSet != VK_NULL_HANDLE)
                {
                    ImGui_ImplVulkan_RemoveTexture(m_TextureSet);
                    m_TextureSet = VK_NULL_HANDLE;
                }
                m_LastTexture.reset();
            }

            Window* m_Window = nullptr;
            std::shared_ptr<Scene> m_Scene;
            std::shared_ptr<Texture> m_LastTexture;
            VkDescriptorPool m_ImGuiPool = VK_NULL_HANDLE;
            VkDescriptorSet m_TextureSet = VK_NULL_HANDLE;
            bool m_ShowFPS = false;
        };

        RuntimeHooks s_RuntimeHooks;
    }

    void InstallEquinoxRuntimeHooks()
    {
        EditorHooks::Register(&s_RuntimeHooks);
    }
}
