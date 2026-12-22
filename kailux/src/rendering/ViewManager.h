#pragma once

#include <array>
#include <optional>
#include <span>
#include <vector>

#include "EngineSpecification.h"
#include "FrameData.h"
#include "RenderTarget.h"
#include "ResizeDebouncer.h"

namespace kailux
{
    class Swapchain;

    class ViewManager
    {
    public:
        static constexpr auto kSceneSamples{vk::SampleCountFlagBits::e1};

        ViewManager(const Context &context, const Swapchain &swapchain, std::span<FrameData, details::kFramesInFlight> frames);

        void CreateViews(const EngineSpecification &specification);
        void AcquireViewTextureIds();
        bool Update(uint32_t frameIndex);
        void RetireViews();

        const RenderTarget &GetSceneView(uint32_t frameIndex) const;
        const RenderTarget &GetSimulationView(uint32_t frameIndex) const;

        glm::ivec2 GetSceneViewExtent() const;
        void SetSceneViewExtent(glm::ivec2 extent);
        void SetSimulationViewExtent(glm::ivec2 extent);
        void SetSimulationViewActive(bool active);
        bool IsSimulationViewActive() const;
        SimulationMsaa GetSimulationMsaa() const;
        void SetSimulationSamples(uint32_t samples);
        void SetRenderScale(float scale);

    private:
        using Views = std::array<RenderTarget, details::kFramesInFlight>;
        static constexpr float kMinRenderScale{0.25f};

        static glm::ivec2 apply_scale(glm::ivec2 extent, float scale);

        uint32_t GetSupportedSimulationSamples() const;
        bool UpdateSimulationViews();
        glm::ivec2 GetSwapchainExtent() const;
        RenderTarget::Info GetSceneViewInfo(glm::ivec2 extent) const;
        RenderTarget::Info GetSimulationViewInfo(glm::ivec2 extent) const;
        void ResizeViews(Views &views, const RenderTarget::Info &info);

        const Context &mContext;
        const Swapchain &mSwapchain;
        std::span<FrameData, details::kFramesInFlight> mFrames;

        Views                     mSceneViews;
        Views                     mSimulationViews;
        std::vector<RenderTarget> mRetiredViews;
        ResizeDebouncer<>         mSceneResize;
        ResizeDebouncer<>         mSimulationResize;

        RenderMode     mRenderMode{RenderMode::Editor};
        float          mRenderScale{1.f};
        glm::ivec2     mSceneViewExtent{};
        glm::ivec2     mSimulationExtent{};
        bool           mSimulationViewActive{};
        SimulationMsaa mSimulationMsaa;

        std::optional<RenderTarget::Info> mFailedSimulationInfo;
    };
}
