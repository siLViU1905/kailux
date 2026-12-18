#pragma once

#include <array>
#include <span>

#include "FrameData.h"
#include "passes/ShadowPass.h"
#include "shadow/ShadowCuller.h"
#include "shadow/ShadowMap.h"

namespace kailux
{
    class Scene;
    class Swapchain;
    struct GraphicsSettings;
    struct SceneData;

    class ShadowRenderer
    {
    public:
        ShadowRenderer(
            const Context &context,
            const Swapchain &swapchain,
            const MeshRegistry &meshRegistry,
            std::span<FrameData, details::kFramesInFlight> frames
        );

        void CreateShadowPass();
        void CreateShadowMaps();
        bool TryUpdateShadowMaps(GraphicsSettings &graphics);

        void UpdateView(const Scene &scene, uint32_t viewIndex, entt::entity camera, glm::ivec2 extent);
        ShadowCuller CreateCuller(FrameData &frame) const;
        void WriteSceneData(SceneData &data) const;
        void Record(const FrameData &frame, CommandRecorder &recorder);

        const ShadowPass &GetShadowPass() const;
        const ShadowMap &GetDirectionalShadowMap() const;
        const ShadowMap &GetPointShadowMap() const;

    private:
        ShadowMap CreateDirectionalShadowMap(uint32_t resolution) const;
        ShadowMap CreatePointShadowMap(uint32_t resolution) const;

        void RecordDirectionalShadows(const FrameData &frame, CommandRecorder &recorder, uint32_t viewIndex);
        void RecordPointShadows(const FrameData &frame, CommandRecorder &recorder, uint32_t viewIndex);

        const Context &mContext;
        const Swapchain &mSwapchain;
        const MeshRegistry &mMeshRegistry;
        std::span<FrameData, details::kFramesInFlight> mFrames;

        ShadowPass mShadowPass;
        ShadowMap  mDirectionalShadowMap;
        ShadowMap  mPointShadowMap;

        std::array<DirectionalShadowSet, details::kMaxCameraViews> mDirectionalShadowSets;
        std::array<PointShadowSet, details::kMaxCameraViews>       mPointShadowSets;
    };
}
