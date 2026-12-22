#include "ViewManager.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "Swapchain.h"
#include "imgui_backend/ImGuiBackend.h"

namespace kailux
{
    ViewManager::ViewManager(const Context &context, const Swapchain &swapchain, std::span<FrameData, details::kFramesInFlight> frames)
        : mContext(context), mSwapchain(swapchain), mFrames(frames)
    {
    }

    uint32_t ViewManager::GetSupportedSimulationSamples() const
    {
        const auto device{mContext.GetPhysicalDevice()};
        const auto limits{device.getProperties().limits};
        const auto attachmentSamples{[&](vk::Format format, vk::ImageUsageFlagBits usage)
        {
            vk::ImageFormatProperties properties{};
            const auto result{device.getImageFormatProperties(
                format, vk::ImageType::e2D, vk::ImageTiling::eOptimal,
                usage | vk::ImageUsageFlagBits::eTransientAttachment, {}, &properties
            )};
            return result == vk::Result::eSuccess ? properties.sampleCounts : vk::SampleCountFlags{};
        }};
        const auto supported{limits.framebufferColorSampleCounts & limits.framebufferDepthSampleCounts &
                             attachmentSamples(mSwapchain.GetFormat(), vk::ImageUsageFlagBits::eColorAttachment) &
                             attachmentSamples(mSwapchain.GetDepthFormat(), vk::ImageUsageFlagBits::eDepthStencilAttachment)};
        // At 1x the presented image doubles as the color attachment and is not transient.
        return 1u | (static_cast<uint32_t>(supported) & (2u | 4u | 8u));
    }

    void ViewManager::CreateViews(const EngineSpecification &specification)
    {
        mRenderMode = specification.renderMode;
        mSimulationViewActive = mRenderMode == RenderMode::Runtime;
        mSimulationMsaa.supported = GetSupportedSimulationSamples();
        SetSimulationSamples(specification.simulationSamples);

        const auto initialExtent{GetSwapchainExtent()};
        mSceneViewExtent = mRenderMode == RenderMode::Editor ? initialExtent : glm::ivec2{1, 1};

        const auto sceneInfo{GetSceneViewInfo(mSceneViewExtent)};
        for (auto &view : mSceneViews)
            view = RenderTarget::create(mContext, sceneInfo);

        if (mRenderMode == RenderMode::Runtime)
        {
            const auto simulationInfo{GetSimulationViewInfo(initialExtent)};
            for (auto &view : mSimulationViews)
                view = RenderTarget::create(mContext, simulationInfo);
        }
    }

    void ViewManager::AcquireViewTextureIds()
    {
        for (auto &view : mSceneViews)
            view.SetTextureId(ImGuiBackend::get_texture_id_from_texture(view.GetPresentedTexture()));
    }

    bool ViewManager::Update(uint32_t frameIndex)
    {
        if (mRenderMode == RenderMode::Runtime)
            SetSimulationViewExtent(apply_scale(GetSwapchainExtent(), mRenderScale));

        if (const auto extent{mSceneResize.Poll(mSceneViews[frameIndex].GetExtent())})
            ResizeViews(mSceneViews, GetSceneViewInfo(*extent));

        return UpdateSimulationViews();
    }

    bool ViewManager::UpdateSimulationViews()
    {
        if (!mSimulationViewActive)
        {
            for (auto &view : mSimulationViews)
                if (view.GetColorTexture().GetImage())
                    mRetiredViews.push_back(std::exchange(view, RenderTarget{}));
            return true;
        }

        if (mSimulationExtent.x <= 0 || mSimulationExtent.y <= 0)
            return true;

        const auto &current{mSimulationViews.front().GetInfo()};
        const bool opening{!IsSimulationViewActive()};
        const auto extent{opening ? mSimulationExtent : mSimulationResize.Poll(current.extent).value_or(current.extent)};
        const auto info{GetSimulationViewInfo(extent)};
        if (info.extent == current.extent && info.samples == current.samples)
            return true;
        if (mFailedSimulationInfo && mFailedSimulationInfo->extent == info.extent &&
            mFailedSimulationInfo->samples == info.samples)
            return true;

        try
        {
            ResizeViews(mSimulationViews, info);
            mFailedSimulationInfo.reset();
            return true;
        }
        catch (const vk::OutOfDeviceMemoryError &)
        {
            mFailedSimulationInfo = info;
            if (!opening)
                mSimulationMsaa.samples = static_cast<uint32_t>(current.samples);
            return false;
        }
    }

    void ViewManager::ResizeViews(Views &views, const RenderTarget::Info &info)
    {
        if (info.extent.x <= 0 || info.extent.y <= 0)
            return;

        Views replacements;
        for (auto &view : replacements)
            view = RenderTarget::create(mContext, info);

        if (views.front().GetColorTexture().GetImage())
            mContext.GetDevice().waitIdle();
        for (auto &view : views)
            if (view.GetTextureId())
                mRetiredViews.push_back(std::move(view));

        views = std::move(replacements);
        if (mRenderMode == RenderMode::Editor)
            for (auto &view : views)
                view.SetTextureId(ImGuiBackend::get_texture_id_from_texture(view.GetPresentedTexture()));

        if (info.withIdTexture)
            for (uint32_t i{}; i < details::kFramesInFlight; ++i)
                mFrames[i].RebindSceneViewTextures(mContext, views[i]);
    }

    void ViewManager::RetireViews()
    {
        if (mRetiredViews.empty())
            return;

        mContext.GetDevice().waitIdle();
        for (auto &view : mRetiredViews)
            if (view.GetTextureId())
                ImGuiBackend::remove_texture(view.GetTextureId());
        mRetiredViews.clear();
    }

    const RenderTarget &ViewManager::GetSceneView(uint32_t frameIndex) const
    {
        return mSceneViews[frameIndex];
    }

    const RenderTarget &ViewManager::GetSimulationView(uint32_t frameIndex) const
    {
        return mSimulationViews[frameIndex];
    }

    glm::ivec2 ViewManager::GetSceneViewExtent() const
    {
        return mSceneViewExtent;
    }

    void ViewManager::SetSceneViewExtent(glm::ivec2 extent)
    {
        mSceneViewExtent = extent;
        mSceneResize.Request(apply_scale(extent, mRenderScale));
    }

    void ViewManager::SetSimulationViewExtent(glm::ivec2 extent)
    {
        mSimulationExtent = extent;
        mSimulationResize.Request(extent);
    }

    void ViewManager::SetSimulationViewActive(bool active)
    {
        if (mRenderMode == RenderMode::Runtime || mSimulationViewActive == active)
            return;

        mSimulationViewActive = active;
        mSimulationResize = {};
        mFailedSimulationInfo.reset();
    }

    bool ViewManager::IsSimulationViewActive() const
    {
        return mSimulationViewActive && mSimulationViews.front().GetColorTexture().GetImage();
    }

    SimulationMsaa ViewManager::GetSimulationMsaa() const
    {
        return mSimulationMsaa;
    }

    void ViewManager::SetSimulationSamples(uint32_t samples)
    {
        mFailedSimulationInfo.reset();
        mSimulationMsaa.samples = 1;
        for (const auto count : {8u, 4u, 2u})
            if (count <= samples && (mSimulationMsaa.supported & count))
            {
                mSimulationMsaa.samples = count;
                break;
            }
    }

    void ViewManager::SetRenderScale(float scale)
    {
        scale = std::clamp(scale, kMinRenderScale, 1.f);
        if (std::abs(scale - mRenderScale) < 1e-4f)
            return;

        mRenderScale = scale;
        mSceneResize.Request(apply_scale(mSceneViewExtent, mRenderScale));
    }

    glm::ivec2 ViewManager::apply_scale(glm::ivec2 extent, float scale)
    {
        return {
            std::max(1, static_cast<int>(std::lround(extent.x * scale))),
            std::max(1, static_cast<int>(std::lround(extent.y * scale)))
        };
    }

    glm::ivec2 ViewManager::GetSwapchainExtent() const
    {
        const auto extent{mSwapchain.GetExtent()};
        return {static_cast<int>(extent.width), static_cast<int>(extent.height)};
    }

    RenderTarget::Info ViewManager::GetSceneViewInfo(glm::ivec2 extent) const
    {
        return {mSwapchain.GetFormat(), mSwapchain.GetDepthFormat(), extent, kSceneSamples, true};
    }

    RenderTarget::Info ViewManager::GetSimulationViewInfo(glm::ivec2 extent) const
    {
        return {mSwapchain.GetFormat(), mSwapchain.GetDepthFormat(), extent,
                static_cast<vk::SampleCountFlagBits>(mSimulationMsaa.samples), false};
    }
}
