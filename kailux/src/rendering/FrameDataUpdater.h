#pragma once

#include <cstdint>

namespace kailux
{
    class Scene;
    class FrameData;
    class RenderTarget;
    class CommandRecorder;
    class MeshRegistry;
    class TextureRegistry;
    class ShadowRenderer;

    class FrameDataUpdater
    {
    public:
        FrameDataUpdater(const MeshRegistry &meshRegistry, const TextureRegistry &textureRegistry, const ShadowRenderer &shadowRenderer);

        void Update(
            const Scene &scene,
            FrameData &frame,
            const RenderTarget &sceneView,
            const RenderTarget &simulationView,
            const CommandRecorder &recorder
        ) const;

        void ReadOutputBuffers(const FrameData &frame);
        uint32_t GetPickedEntity() const;

    private:
        void UpdateCameraBuffer(const Scene &scene, FrameData &frame, const RenderTarget &sceneView, const RenderTarget &simulationView) const;
        void UpdateMeshBuffers(const Scene &scene, FrameData &frame) const;
        void UpdateMaterialBuffer(FrameData &frame) const;
        void UpdateSceneBuffer(const Scene &scene, FrameData &frame) const;

        const MeshRegistry &mMeshRegistry;
        const TextureRegistry &mTextureRegistry;
        const ShadowRenderer &mShadowRenderer;
        uint32_t mPickedEntity{~0u};
    };
}
