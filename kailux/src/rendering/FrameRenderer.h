#pragma once

#include <functional>
#include <optional>
#include <span>

#include "ComputeCulling.h"
#include "FrameDataUpdater.h"
#include "ShadowRenderer.h"
#include "EngineSpecification.h"
#include "passes/ComputePicker.h"
#include "passes/GizmoPass.h"
#include "passes/MainPass.h"
#include "passes/OutlinePass.h"
#include "passes/SkyboxPass.h"
#include "utilities/VramStats.h"

namespace kailux
{
    class GizmoRegistry;
    class ImGuiBackend;
    class ParticleSystem;
    class ViewManager;

    class FrameRenderer
    {
    public:
        using OnImGuiRender = std::move_only_function<void(Scene&)>;

        FrameRenderer(
            const Context &context,
            const Swapchain &swapchain,
            std::span<FrameData, details::kFramesInFlight> frames,
            const ViewManager &viewManager,
            ImGuiBackend &imGuiBackend,
            const MeshRegistry &meshRegistry,
            const TextureRegistry &textureRegistry,
            const GizmoRegistry &gizmoRegistry,
            ParticleSystem &particleSystem
        );

        FrameRenderer(const FrameRenderer&) = delete;
        FrameRenderer& operator=(const FrameRenderer&) = delete;
        FrameRenderer(FrameRenderer&&) = delete;
        FrameRenderer& operator=(FrameRenderer&&) = delete;

        void CreateGraphicsPasses();
        void CreateComputePasses();
        void CreateFrameResources();

        bool TryUpdateShadowMaps(GraphicsSettings &graphics);
        void ReadOutputBuffers(const FrameData &frame);
        void Record(Scene &scene, uint32_t frameIndex, uint32_t imageIndex, const EngineSpecification &specification);

        void SetOnImGuiRender(OnImGuiRender &&callback);
        void SetSceneViewportMousePos(uint32_t x, uint32_t y);
        void SetSelectedEntity(uint32_t entity);
        uint32_t GetPickedEntity() const;
        VramStats GetVramStats() const;

    private:
        void RecordMeshData(const FrameData &frame, const CommandRecorder &recorder, uint32_t cameraIndex, bool writeIds) const;
        void RecordSkybox(const FrameData &frame, const CommandRecorder &recorder, uint32_t cameraIndex, bool writeIds) const;
        void RecordGizmos(const Scene &scene, const FrameData &frame, const CommandRecorder &recorder) const;
        void RecordImGuiData(Scene &scene, const FrameData &frame);
        void RecordPicker(const FrameData &frame, const CommandRecorder &recorder) const;
        void RecordOutline(const Scene &scene, const FrameData &frame, const CommandRecorder &recorder);
        void RenderSimulationView(const Scene &scene, uint32_t frameIndex, CommandRecorder &recorder);
        void RecordEditorPasses(Scene &scene, uint32_t frameIndex, CommandRecorder &recorder, const RenderTarget &sceneView, uint32_t imageIndex);
        void RecordRuntimePresent(Scene &scene, uint32_t frameIndex, CommandRecorder &recorder, uint32_t imageIndex, bool overlay);
        void RenderScenePass(uint32_t frameIndex, CommandRecorder &recorder, const RenderTarget &sceneView);
        void RecordImGuiPass(Scene &scene, const FrameData &frame, CommandRecorder &recorder, uint32_t imageIndex);

        const Context &mContext;
        const Swapchain &mSwapchain;
        std::span<FrameData, details::kFramesInFlight> mFrames;
        const ViewManager &mViewManager;
        ImGuiBackend &mImGuiBackend;
        const MeshRegistry &mMeshRegistry;
        const TextureRegistry &mTextureRegistry;
        const GizmoRegistry &mGizmoRegistry;
        ParticleSystem &mParticleSystem;

        MainPass         mMainPass;
        SkyboxPass       mSkyboxPass;
        GizmoPass        mGizmoPass;
        OutlinePass      mOutlinePass;
        ComputePicker    mComputePicker;
        ComputeCulling   mComputeCulling;
        ShadowRenderer   mShadowRenderer;
        FrameDataUpdater mFrameDataUpdater;

        std::optional<vk::SampleCountFlagBits> mSimulationSamples;
        OnImGuiRender                         mOnImGuiRender;
        compute_pass_push_constants::MouseCords mSceneViewportMousePos{};
        graphics_pass_push_constants::Outline  mOutlineInfo{};
    };
}
