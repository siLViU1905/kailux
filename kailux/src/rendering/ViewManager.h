#pragma once

#include <array>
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

        void CreateViews(RenderMode mode);
        void AcquireViewTextureIds();
        void Update(uint32_t frameIndex);
        void RetireViews();

        const RenderTarget &GetSceneView(uint32_t frameIndex) const;
        const RenderTarget &GetSimulationView(uint32_t frameIndex) const;

        glm::ivec2 GetSceneViewExtent() const;
        void SetSceneViewExtent(glm::ivec2 extent);
        void SetSimulationViewExtent(glm::ivec2 extent);
        void SetSimulationViewActive(bool active);
        bool IsSimulationViewActive() const;
        void SetRenderScale(float scale);

    private:
        using Views = std::array<RenderTarget, details::kFramesInFlight>;
        static constexpr float kMinRenderScale{0.25f};

        static glm::ivec2 apply_scale(glm::ivec2 extent, float scale);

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

        RenderMode              mRenderMode{RenderMode::Editor};
        bool                    mSimulationViewActive{};
        glm::ivec2              mSceneViewExtent{};
        float                   mRenderScale{1.f};
        vk::SampleCountFlagBits mSimulationSamples{vk::SampleCountFlagBits::e1};
    };
}
