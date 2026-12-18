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

    void ViewManager::CreateViews(RenderMode mode)
    {
        mRenderMode = mode;
        mSimulationViewActive = mode == RenderMode::Runtime;
        mSimulationSamples = mContext.GetMaxUsableSampleCount();

        const auto initialExtent{GetSwapchainExtent()};
        mSceneViewExtent = mode == RenderMode::Editor ? initialExtent : glm::ivec2{1, 1};

        const auto sceneInfo{GetSceneViewInfo(mSceneViewExtent)};
        for (auto &view : mSceneViews)
            view = RenderTarget::create(mContext, sceneInfo);

        const auto simulationInfo{GetSimulationViewInfo(initialExtent)};
        for (auto &view : mSimulationViews)
            view = RenderTarget::create(mContext, simulationInfo);
    }

    void ViewManager::AcquireViewTextureIds()
    {
        for (auto &view : mSceneViews)
            view.SetTextureId(ImGuiBackend::get_texture_id_from_texture(view.GetPresentedTexture()));

        for (auto &view : mSimulationViews)
            view.SetTextureId(ImGuiBackend::get_texture_id_from_texture(view.GetPresentedTexture()));
    }

    void ViewManager::Update(uint32_t frameIndex)
    {
        if (mRenderMode == RenderMode::Runtime)
            SetSimulationViewExtent(apply_scale(GetSwapchainExtent(), mRenderScale));

        if (const auto extent{mSceneResize.Poll(mSceneViews[frameIndex].GetExtent())})
            ResizeViews(mSceneViews, GetSceneViewInfo(*extent));

        if (mSimulationViewActive)
            if (const auto extent{mSimulationResize.Poll(mSimulationViews[frameIndex].GetExtent())})
                ResizeViews(mSimulationViews, GetSimulationViewInfo(*extent));
    }

    void ViewManager::ResizeViews(Views &views, const RenderTarget::Info &info)
    {
        if (info.extent.x <= 0 || info.extent.y <= 0)
            return;

        mContext.GetDevice().waitIdle();
        for (auto &view : views)
        {
            if (view.GetTextureId())
                mRetiredViews.push_back(std::move(view));

            view = RenderTarget::create(mContext, info);
            if (mRenderMode == RenderMode::Editor)
                view.SetTextureId(ImGuiBackend::get_texture_id_from_texture(view.GetPresentedTexture()));
        }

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
        mSimulationResize.Request(extent);
    }

    void ViewManager::SetSimulationViewActive(bool active)
    {
        mSimulationViewActive = active;
    }

    bool ViewManager::IsSimulationViewActive() const
    {
        return mSimulationViewActive;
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
        return {mSwapchain.GetFormat(), mSwapchain.GetDepthFormat(), extent, mSimulationSamples, false};
    }
}
