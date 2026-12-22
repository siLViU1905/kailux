#include "AssetPipeline.h"

#include <utility>
#include <glm/gtx/matrix_decompose.hpp>

#include "scene/Scene.h"
#include "Clock.h"
#include "mesh/MeshGeometry.h"
#include "components/entt/CachedPhysicsData.h"
#include "components/entt/PendingUploadComponent.h"
#include "components/entt/TagComponent.h"
#include "profiling/Profiling.h"

namespace kailux
{
    AssetPipeline::AssetPipeline(Context &context,
                                 MeshRegistry &meshRegistry,
                                 TextureRegistry &textureRegistry,
                                 TransferManager &transferManager,
                                 std::span<FrameData> frames)
        : mContext(context),
          mMeshRegistry(meshRegistry),
          mTextureRegistry(textureRegistry),
          mTransferManager(transferManager),
          mFrames(frames)
    {
    }

    void AssetPipeline::EnqueueMesh(PendingMeshData &&pending)
    {
        mPendingMeshData.Push(std::move(pending));
    }

    void AssetPipeline::SetOnInfoLog(OnLog &&callback)
    {
        mOnInfoLog = std::move(callback);
    }

    void AssetPipeline::SetOnWarningLog(OnLog &&callback)
    {
        mOnWarningLog = std::move(callback);
    }

    void AssetPipeline::SetOnAttachPhysics(OnAttachPhysics &&callback)
    {
        mOnAttachPhysics = std::move(callback);
    }

    entt::entity AssetPipeline::CreateSubmeshEntity(
        Scene &scene,
        entt::entity parentEntity,
        const CachedSubmesh &submesh,
        const MeshMaterialData &material
    )
    {
        const auto &rootName{scene.GetEntityRegistry().get<TagComponent>(parentEntity).name};
        const auto submeshName{std::format("{}_{}", rootName, submesh.name)};

        const auto childEntity{
            scene.CreateMeshEntity(
                submeshName,
                {submesh.meshHandle, submesh.boundingSphere},
                submesh.materialHandle,
                {},
                material,
                parentEntity
            )
        };

        if (!childEntity)
        {
            mOnWarningLog(childEntity.error());
            return entt::null;
        }

        scene.SetLocalTransform(*childEntity, Transform::from_matrix(submesh.localTransform));
        return *childEntity;
    }

    bool AssetPipeline::IsCached(const std::filesystem::path &path) const
    {
        return mMeshCache.contains(path.generic_string());
    }

    DescriptorSetUpdateInfo AssetPipeline::make_texture_write(TextureHandle handle, const Texture &texture)
    {
        return {
            MainPass::kMeshTextureBindStart,
            handle.index,
            DescriptorSetImageInfo(
                texture.GetSampler(),
                texture.GetImageView(),
                vk::ImageLayout::eShaderReadOnlyOptimal,
                1
            )
        };
    }

    std::optional<AssetPipeline::CachedModel> AssetPipeline::Uncache(const std::filesystem::path &path)
    {
        const auto it{mMeshCache.find(path.generic_string())};
        if (it == mMeshCache.end())
            return std::nullopt;

        if (--it->second.refCount > 0u)
            return std::nullopt;

        auto model{std::move(it->second)};
        mMeshCache.erase(it);
        return model;
    }

    std::vector<AssetPipeline::CachedModel> AssetPipeline::RetainSceneModels(const std::unordered_set<std::string> &paths)
    {
        std::vector<CachedModel> removed;
        for (auto it{mMeshCache.begin()}; it != mMeshCache.end();)
        {
            if (paths.contains(it->first))
            {
                it->second.refCount = 0;
                ++it;
            }
            else
            {
                removed.push_back(std::move(it->second));
                it = mMeshCache.erase(it);
            }
        }
        return removed;
    }

    void AssetPipeline::Poll(Scene &scene)
    {
        KAILUX_PROFILE_CPU(CpuSection::AssetPipeline);
        const auto start{clock::now()};
        while (auto data{mPendingMeshData.TryPop()})
        {
            if (data->type == MeshType::Unknown)
                continue;
            if (data->scene != kInvalidSceneId && data->scene != scene.GetId())
                continue;
            if (data->target != entt::null && !scene.GetEntityRegistry().valid(data->target))
                continue;
            if (data->type != MeshType::Loaded)
                ProcessBuiltinMesh(scene, *data);
            else
                ProcessLoadedMesh(scene, *data);

            if (clock::get_elapsed<float, TimeType::Milliseconds>(start)
                >= kPollBudgetMs)
                break;
        }
    }

    entt::entity AssetPipeline::CreateParentMeshEntity(Scene &scene, const PendingMeshData &data)
    {
        auto& entityReg = scene.GetEntityRegistry();

        const MeshSourceComponent source{data.path, data.type};

        if (data.target != entt::null)
        {
            scene.AttachMeshSource(data.target, source);
            entityReg.emplace_or_replace<MeshMaterialData>(data.target, data.material);
            return data.target;
        }

        const auto rootName     = data.name.empty() ? scene.GetMeshEntityName() : data.name;
        const auto parentEntity = scene.CreateParentEntity(rootName);

        scene.SetLocalTransform(parentEntity, data.transform);
        scene.AttachMeshSource(parentEntity, source);
        entityReg.emplace_or_replace<MeshMaterialData>(parentEntity, data.material);

        return parentEntity;
    }

    std::vector<MaterialHandle> AssetPipeline::LoadAndRegisterMaterials(
        std::span<const TextureRegistry::MaterialData> materials)
    {
        std::vector<MaterialHandle> handles;
        handles.reserve(materials.size());
        for (const auto &material: materials)
            handles.push_back(UploadMaterialDataToRegistry(material));

        return handles;
    }

    MaterialHandle AssetPipeline::UploadMaterialDataToRegistry(const TextureRegistry::MaterialData &data)
    {
        auto &textureRegistry = mTextureRegistry.get();
        if (!textureRegistry.HasFreeMaterialSlot())
        {
            mOnWarningLog(std::format("Material limit ({}) reached, using the default material",
                                      details::kMaxMaterials));
            return textureRegistry.GetDefaultMaterialHandle();
        }

        auto result = textureRegistry.CreateMaterialFromData(mContext, data);

        std::vector<DescriptorSetUpdateInfo> writes;
        writes.reserve(result.handles.size());
        for (auto handle : result.handles)
            writes.push_back(make_texture_write(handle, textureRegistry.GetTexture(handle)));

        for (const auto &frame: mFrames)
            frame.GetMeshDescriptorSet().UpdateInfo(mContext, writes);

        if (!result.uploads.empty())
            mTransferManager.get().EnqueueImages(
                mContext,
                std::move(result.uploads),
                std::move(result.staging),
                []() {}
            );

        return textureRegistry.RegisterMaterial(result.slot).value_or(textureRegistry.GetDefaultMaterialHandle());
    }

    void AssetPipeline::ProcessBuiltinMesh(Scene &scene, const PendingMeshData &data)
    {
        auto &textureRegistry = mTextureRegistry.get();
        auto &meshRegistry = mMeshRegistry.get();

        auto now = clock::now();
        std::string meshName;
        auto createMeshEntity = [&](auto meshHandle, const auto &boundingSphere)
        {
            const auto materialHandle = textureRegistry.GetDefaultMaterialHandle();
            const MeshComponent component{
                meshHandle,
                boundingSphere
            };
            const MeshSourceComponent source{data.path, data.type};

            entt::entity entity{entt::null};

            if (data.target != entt::null)
            {
                entity = data.target;
                meshName = scene.GetEntityRegistry().get<TagComponent>(entity).name;

                if (!scene.AttachMesh(entity, component, materialHandle, data.material))
                {
                    mOnWarningLog("The maximum number of meshes has been reached");
                    return;
                }
                scene.AttachMeshSource(entity, source);
            } else
            {
                meshName = data.name.empty() ? scene.GetMeshEntityName() : data.name;
                const auto created = scene.CreateMeshEntity(meshName, component, materialHandle, data.transform,
                                                            data.material);
                if (!created)
                {
                    mOnWarningLog(created.error());
                    return;
                }
                scene.AttachMeshSource(*created, source);
                entity = *created;
            }

            if (data.physics)
                mOnAttachPhysics(scene, entity, *data.physics);
        };
        switch (data.type)
        {
            case MeshType::Plane:
                createMeshEntity(
                    meshRegistry.GetBuiltins().plane,
                    mesh_geometry::details::plane_bounds()
                );
                break;
            case MeshType::Cube:
                createMeshEntity(
                    meshRegistry.GetBuiltins().cube,
                    mesh_geometry::details::cube_bounds()
                );
                break;
            case MeshType::Sphere:
                createMeshEntity(
                    meshRegistry.GetBuiltins().sphere,
                    mesh_geometry::details::sphere_bounds()
                );
                break;
            case MeshType::Cone:
                createMeshEntity(
                    meshRegistry.GetBuiltins().cone,
                    mesh_geometry::details::cone_bounds()
                    );
                break;
            case MeshType::Cylinder:
                createMeshEntity(
                    meshRegistry.GetBuiltins().cylinder,
                    mesh_geometry::details::cylinder_bounds()
                    );
                break;
            case MeshType::Torus:
                createMeshEntity(
                    meshRegistry.GetBuiltins().torus,
                    mesh_geometry::details::torus_bounds()
                    );
                break;
            default:
                break;
        }
        mOnInfoLog(std::format("Loaded '{}' successfully in {:.3f}ms.",
                               meshName, clock::get_elapsed<float, TimeType::Milliseconds>(now)));
    }

    void AssetPipeline::ProcessLoadedMesh(Scene &scene, const PendingMeshData &data)
    {
        const auto now{clock::now()};

        if (const auto it{mMeshCache.find(data.path)}; it != mMeshCache.end())
        {
            const auto parentEntity{CreateParentMeshEntity(scene, data)};
            auto &model{it->second};
            ++model.refCount;

            for (const auto &submesh: model.submeshes)
                CreateSubmeshEntity(scene, parentEntity, submesh, data.material);

            scene.GetEntityRegistry().emplace<CachedPhysicsData>(
                parentEntity,
                model.physics,
                MeshType::Loaded
                );
            if (data.physics)
                mOnAttachPhysics(scene, parentEntity, *data.physics);

            mOnInfoLog(std::format("Reused '{}' from cache: {} submeshes, refCount {} ({:.3f}ms)",
                                   data.path, model.submeshes.size(), model.refCount,
                                   clock::get_elapsed<float, TimeType::Milliseconds>(now)));
            return;
        }

        const auto &loadData{data.data};

        if (loadData.submeshes.empty())
        {
            mOnWarningLog(std::format("'{}' is not cached and has no submesh data", data.path));
            return;
        }

        const auto remainingMeshes{
            details::kMaxMeshes
            - static_cast<uint32_t>(scene.GetEntityRegistry().view<MeshComponent>().size())
        };
        if (loadData.submeshes.size() > remainingMeshes)
        {
            mOnWarningLog("The maximum number of meshes will be reached, mesh not loaded");
            return;
        }

        std::vector<vk::DeviceSize> vertexSizes;
        std::vector<vk::DeviceSize> indexSizes;
        vertexSizes.reserve(loadData.submeshes.size());
        indexSizes.reserve(loadData.submeshes.size());
        for (const auto &submesh : loadData.submeshes)
        {
            if (submesh.materialIndex >= loadData.materials.size())
                continue;

            const auto &mesh{submesh.meshData};
            if (mesh.vertices.empty() || mesh.indices.empty() || mesh.lods.size() >= details::kMaxGeometryLods)
            {
                mOnWarningLog(std::format("Invalid geometry in '{}', mesh not loaded", data.path));
                return;
            }

            auto indexCount{mesh.indices.size()};
            for (const auto &lod : mesh.lods)
                indexCount += lod.indices.size();

            vertexSizes.push_back(mesh.vertices.size() * sizeof(Vertex));
            indexSizes.push_back(indexCount * sizeof(MeshRegistry::IndexType));
        }

        auto &meshRegistry{mMeshRegistry.get()};
        if (vertexSizes.empty())
        {
            mOnWarningLog(std::format("No submeshes with valid materials in '{}'", data.path));
            return;
        }
        if (!meshRegistry.TryReserve(mContext, mTransferManager, vertexSizes, indexSizes))
        {
            mOnWarningLog(std::format("Cannot reserve geometry buffers for '{}', mesh not loaded", data.path));
            return;
        }

        const auto parentEntity{CreateParentMeshEntity(scene, data)};
        auto &model{mMeshCache[data.path]};
        model.materials = LoadAndRegisterMaterials(loadData.materials);
        model.refCount = 1u;
        model.submeshes.reserve(loadData.submeshes.size());

        auto pendingEntities{create_shared<std::vector<entt::entity> >()};

        mTransferManager.get().EnqueueBuffer(
            mContext,
            [&](auto cmd) -> TransferManager::RecordResult
            {
                TransferManager::RecordResult result;

                for (uint32_t submeshIndex{}; submeshIndex < loadData.submeshes.size(); ++submeshIndex)
                {
                    const auto &submesh{loadData.submeshes[submeshIndex]};

                    if (submesh.materialIndex >= model.materials.size())
                    {
                        mOnWarningLog(std::format("submesh {}: material index {} out of range ({})",
                                                  submeshIndex, submesh.materialIndex,
                                                  model.materials.size()));
                        continue;
                    }

                    const auto meshHandle{
                        meshRegistry.Upload(mContext, cmd, submesh.meshData, result.staging)
                    };
                    const auto regions{meshRegistry.GetRegions(meshHandle)};

                    result.resources.emplace_back(
                        regions.vertexBuffer, regions.vertexOffset, regions.vertexSize,
                        vk::PipelineStageFlagBits2::eVertexInput | vk::PipelineStageFlagBits2::eTransfer,
                        vk::AccessFlagBits2::eVertexAttributeRead | vk::AccessFlagBits2::eTransferRead
                    );
                    result.resources.emplace_back(
                        regions.indexBuffer, regions.indexOffset, regions.indexSize,
                        vk::PipelineStageFlagBits2::eVertexInput | vk::PipelineStageFlagBits2::eTransfer,
                        vk::AccessFlagBits2::eIndexRead | vk::AccessFlagBits2::eTransferRead
                    );

                    const CachedSubmesh entry{
                        meshHandle,
                        model.materials[submesh.materialIndex],
                        submesh.boundingSphere,
                        submesh.localTransform,
                        submesh.name.empty() ? std::to_string(submeshIndex) : submesh.name
                    };

                    if (const auto child{CreateSubmeshEntity(scene, parentEntity, entry, data.material)};
                        child != entt::null)
                    {
                        scene.GetEntityRegistry().emplace<PendingUploadComponent>(child);
                        pendingEntities->push_back(child);
                    }

                    model.submeshes.push_back(entry);
                }

                return result;
            },
            [this, sceneId = scene.GetId(), pendingEntities]()
            {
                mCompletedUploads.emplace_back(sceneId, std::move(*pendingEntities));
            }
        );

        auto physicsMesh{std::make_shared<PhysicsMeshData>()};
        physicsMesh->key = data.path;
        physicsMesh->submeshes.reserve(loadData.submeshes.size());
        for (const auto &submesh: loadData.submeshes)
        {
            auto &out{physicsMesh->submeshes.emplace_back()};
            out.positions.reserve(submesh.meshData.vertices.size());
            for (const auto &vertex: submesh.meshData.vertices)
                out.positions.push_back(vertex.position);
            out.indices        = submesh.meshData.indices;
            out.localTransform = submesh.localTransform;
        }
        model.physics = physicsMesh;

        auto &entityReg = scene.GetEntityRegistry();
        entityReg.emplace<CachedPhysicsData>(parentEntity, std::move(physicsMesh), data.type);

        if (data.physics)
            mOnAttachPhysics(scene, parentEntity, *data.physics);

        mOnInfoLog(std::format("Loaded '{}' with {} submeshes and {} materials in {:.3f}ms",
                               data.path, model.submeshes.size(), loadData.materials.size(),
                               clock::get_elapsed<float, TimeType::Milliseconds>(now)));
    }

    void AssetPipeline::FlushCompletedUploads(Scene &scene)
    {
        KAILUX_PROFILE_CPU(CpuSection::AssetPipeline);
        auto &registry{scene.GetEntityRegistry()};
        for (const auto &upload : mCompletedUploads)
        {
            if (upload.scene != scene.GetId())
                continue;
            for (const auto entity : upload.entities)
                if (registry.valid(entity))
                    registry.remove<PendingUploadComponent>(entity);
        }
        mCompletedUploads.clear();
    }

    bool AssetPipeline::IsIdle() const
    {
        return mPendingMeshData.Empty() && mCompletedUploads.empty();
    }
}
