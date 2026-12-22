#pragma once

#include <array>
#include <functional>
#include <optional>
#include <span>
#include <string_view>

#include "FrameRenderer.h"
#include "ViewManager.h"
#include "Context.h"
#include "Swapchain.h"
#include "components/gpu/CameraData.h"
#include "imgui_backend/ImGuiBackend.h"

namespace kailux
{
    class TransferManager;

    class Renderer
    {
    public:
        Renderer();
        Renderer(const Renderer&) = delete;
        Renderer& operator=(const Renderer&) = delete;
        Renderer(Renderer&&) = delete;
        Renderer& operator=(Renderer&&) = delete;

        void Initialize(
            Window &window,
            EngineSpecification specification,
            const MeshRegistry &meshRegistry,
            const TextureRegistry &textureRegistry,
            const GizmoRegistry &gizmoRegistry,
            ParticleSystem &particleSystem
        );
        void CreateFrameResources(Window &window, const TextureRegistry &textureRegistry, ParticleSystem &particleSystem);
        void Shutdown(TransferManager &transferManager);
        void WaitIdle() const;
        void Render(Scene &scene, const Window &window);

        decltype(auto) GetContext(this auto&& self)
        {
            return (self.mContext);
        }

        std::span<FrameData, details::kFramesInFlight> GetFrames();
        void ResetTextureDescriptors(const TextureRegistry &textureRegistry, std::span<const uint32_t> textureSlots);

        using OnImGuiRender = FrameRenderer::OnImGuiRender;
        using OnLog = std::move_only_function<void(std::string_view)>;
        void SetOnImGuiRender(OnImGuiRender &&callback);
        void SetOnWarningLog(OnLog &&callback);
        bool UsesImGui() const;

        CameraData GetCameraData(Scene &scene) const;
        void SetSceneViewExtent(glm::ivec2 extent);
        void SetSimulationViewExtent(glm::ivec2 extent);
        void SetSimulationViewActive(bool active);
        SimulationMsaa GetSimulationMsaa() const;
        void SetSimulationSamples(uint32_t samples);
        void SetRenderScale(float scale);
        ImTextureID GetSceneTextureId() const;
        glm::ivec2 GetSceneViewExtent() const;
        ImTextureID GetSimulationTextureId() const;

        void SetSceneViewportMousePos(uint32_t x, uint32_t y);
        void SetSelectedEntity(uint32_t entity);
        uint32_t GetPickedEntity() const;
        VramStats GetVramStats() const;

    private:
        bool IsEditor() const;
        void CheckRuntimePresentSupport() const;
        void CreateImGui(Window &window);
        void SeedDefaultTextures(const TextureRegistry &textureRegistry);
        void RecreateSwapchainResources(const Window &window);
        void Submit(const FrameData &frame, vk::Semaphore imageAvailableSemaphore, vk::Semaphore renderFinishedSemaphore) const;

        EngineSpecification mSpecification;
        Context             mContext;
        Swapchain           mSwapchain;
        ImGuiBackend        mImGuiBackend;

        std::array<FrameData, details::kFramesInFlight> mFrames;
        uint32_t mCurrentFrame{};

        ViewManager                  mViewManager;
        std::optional<FrameRenderer> mFrameRenderer;
        OnLog                        mOnWarningLog;
    };
}
