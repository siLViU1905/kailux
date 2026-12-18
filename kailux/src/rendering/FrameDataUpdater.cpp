#include "FrameDataUpdater.h"

#include "Camera.h"
#include "FrameData.h"
#include "ShadowRenderer.h"
#include "components/entt/MaterialComponent.h"
#include "components/entt/MeshComponent.h"
#include "components/entt/PendingUploadComponent.h"
#include "components/entt/WorldTransform.h"
#include "components/gpu/MeshData.h"
#include "scene/Scene.h"
#include "texture/TextureRegistry.h"
#include "utilities/Bounds.h"

namespace kailux
{
    FrameDataUpdater::FrameDataUpdater(const MeshRegistry &meshRegistry, const TextureRegistry &textureRegistry, const ShadowRenderer &shadowRenderer)
        : mMeshRegistry(meshRegistry), mTextureRegistry(textureRegistry), mShadowRenderer(shadowRenderer)
    {
    }

    void FrameDataUpdater::Update(
        const Scene &scene,
        FrameData &frame,
        const RenderTarget &sceneView,
        const RenderTarget &simulationView,
        const CommandRecorder &recorder
    ) const
    {
        UpdateCameraBuffer(scene, frame, sceneView, simulationView);
        UpdateMeshBuffers(scene, frame);
        UpdateMaterialBuffer(frame);
        UpdateSceneBuffer(scene, frame);

        recorder.BufferMemoryBarriers(frame.GetBufferMemoryBarriers());
    }

    void FrameDataUpdater::UpdateCameraBuffer(const Scene &scene, FrameData &frame, const RenderTarget &sceneView, const RenderTarget &simulationView) const
    {
        const auto sceneExtent{sceneView.GetExtent()};

        const auto simulationExtent{
            (simulationView.GetExtent().x > 0 && simulationView.GetExtent().y > 0)
                ? simulationView.GetExtent()
                : sceneExtent
        };

        std::array<CameraData, details::kMaxCameras + details::kMaxCameraViews> cameras{};
        cameras[details::kSceneViewCameraIndex] =
            camera::build_camera_data(scene, scene.GetSceneCamera(), sceneExtent);

        if (const auto primary{scene.GetPrimaryCamera()}; primary != entt::null)
            cameras[details::kSimulationViewCameraIndex] =
                camera::build_camera_data(scene, primary, simulationExtent);

        frame.GetCameraBuffer().Upload(cameras.data(), sizeof(CameraData) * cameras.size());
    }

    void FrameDataUpdater::UpdateMeshBuffers(const Scene &scene, FrameData &frame) const
    {
        const auto meshData{frame.GetModelBuffer().Mapped<MeshData>()};
        auto& uploadState{frame.GetMeshUploadState()};

        auto& batches{uploadState.batches};
        batches.Begin();

        auto shadowCuller{mShadowRenderer.CreateCuller(frame)};

        const auto view{
            scene.GetEntityRegistry().view<
                WorldTransform,
                MeshMaterialData,
                MeshComponent,
                MaterialComponent>
            (entt::exclude<PendingUploadComponent>)
        };

        uint32_t objectIndex{};
        for (const auto entity: view)
        {
            if (objectIndex >= meshData.size())
                break;

            const auto &world{view.get<WorldTransform>(entity)};
            const auto &mesh{view.get<MeshComponent>(entity)};
            auto material{view.get<MeshMaterialData>(entity)};
            material.materialIdx = view.get<MaterialComponent>(entity).handle.index;

            const auto lodInfo{mMeshRegistry.GetLodInfo(mesh.handle)};
            const glm::vec4 errors{
                lodInfo.errors[0],
                lodInfo.errors[1],
                lodInfo.errors[2],
                lodInfo.errors[3]
            };

            meshData[objectIndex] = {
                world.model,
                mesh.boundingSphere,
                errors,
                material,
                static_cast<uint32_t>(entity),
                lodInfo.count,
                batches.Add(mesh.handle)
            };

            if (!shadowCuller.Empty())
                shadowCuller.Submit(
                    objectIndex,
                    bounds::world_sphere(world.model, mesh.boundingSphere),
                    mesh.handle,
                    lodInfo.count
                );

            ++objectIndex;
        }
        uploadState.objectCount = objectIndex;

        if (batches.End(mMeshRegistry.GetGeneration()))
            batches.WriteCommands(
                frame.GetCullerInputCommandsBuffer().Mapped<vk::DrawIndexedIndirectCommand>(),
                mMeshRegistry
            );
    }

    void FrameDataUpdater::UpdateMaterialBuffer(FrameData &frame) const
    {
        auto &uploadState{frame.GetMeshUploadState()};
        if (uploadState.materialGeneration == mTextureRegistry.GetMaterialGeneration())
            return;

        const auto materials = mTextureRegistry.ViewMaterials();
        frame.GetMaterialBuffer().Upload(materials);
        uploadState.materialGeneration = mTextureRegistry.GetMaterialGeneration();
    }

    void FrameDataUpdater::UpdateSceneBuffer(const Scene &scene, FrameData &frame) const
    {
        auto data = scene.GetData();
        mShadowRenderer.WriteSceneData(data);
        frame.GetSceneBuffer().Upload(&data, sizeof(SceneData));
    }

    void FrameDataUpdater::ReadOutputBuffers(const FrameData &frame)
    {
        mPickedEntity = frame.GetPickerBuffer().Read<uint32_t>();
    }

    uint32_t FrameDataUpdater::GetPickedEntity() const
    {
        return mPickedEntity;
    }
}
