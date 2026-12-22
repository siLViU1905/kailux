#pragma once
#include <bit>
#include <functional>
#include <unordered_set>

#include "mesh/MeshRegistry.h"
#include "physics/PhysicsRegistry.h"
#include "texture/TextureRegistry.h"
#include "FrameData.h"
#include "components/gpu/MeshMaterialData.h"
#include "mesh/MeshLoader.h"
#include "scene/Scene.h"
#include "scene/SceneDocument.h"
#include "utilities/Queue.h"

namespace kailux
{
    class AssetPipeline
    {
    public:
        struct PendingMeshData
        {
            entt::entity                 target{entt::null};
            std::string                  path;
            mesh_loader::LoadData        data;
            std::string                  name;
            Transform                    transform;
            MeshMaterialData             material;
            MeshType                     type{MeshType::Unknown};
            std::optional<PhysicsRecord> physics{std::nullopt};
            SceneId                      scene{kInvalidSceneId};
        };

        struct CachedSubmesh
        {
            MeshHandle     meshHandle;
            MaterialHandle materialHandle;
            glm::vec4      boundingSphere{};
            glm::mat4      localTransform{1.f};
            std::string    name;
        };

        struct CachedModel
        {
            std::vector<CachedSubmesh>    submeshes;
            std::vector<MaterialHandle>   materials;
            Shared<const PhysicsMeshData> physics;
            uint32_t                      refCount{};
        };

        AssetPipeline(Context &context,
                      MeshRegistry &meshRegistry,
                      TextureRegistry &textureRegistry,
                      TransferManager &transferManager,
                      std::span<FrameData> frames);

        static constexpr float kPollBudgetMs{4.f};

        void Poll(Scene &scene);

        void FlushCompletedUploads(Scene &scene);

        bool IsIdle() const;

        void EnqueueMesh(PendingMeshData &&pending);

        bool IsCached(const std::filesystem::path &path) const;

        std::optional<CachedModel> Uncache(const std::filesystem::path &path);
        std::vector<CachedModel> RetainSceneModels(const std::unordered_set<std::string> &paths);

        using OnLog = std::move_only_function<void(std::string_view)>;
        void SetOnInfoLog(OnLog &&callback);
        void SetOnWarningLog(OnLog &&callback);

        using OnAttachPhysics = std::move_only_function<void(Scene&, entt::entity, PhysicsRecord)>;
        void SetOnAttachPhysics(OnAttachPhysics &&callback);

    private:
        using PendingQueue = Queue<
            PendingMeshData,
            std::bit_ceil(static_cast<size_t>(details::kMaxMeshes))
        >;

        struct CompleteUpload
        {
            SceneId                   scene{kInvalidSceneId};
            std::vector<entt::entity> entities;
        };

        void ProcessBuiltinMesh(Scene &scene, const PendingMeshData &data);

        void ProcessLoadedMesh(Scene &scene, const PendingMeshData &data);

        entt::entity CreateParentMeshEntity(Scene &scene, const PendingMeshData &data);
        entt::entity CreateSubmeshEntity(
            Scene &scene,
            entt::entity parentEntity,
            const CachedSubmesh &submesh,
            const MeshMaterialData &material
        );

        std::vector<MaterialHandle> LoadAndRegisterMaterials(
            std::span<const TextureRegistry::MaterialData> materials);

        MaterialHandle UploadMaterialDataToRegistry(const TextureRegistry::MaterialData &data);

        static DescriptorSetUpdateInfo make_texture_write(TextureHandle handle, const Texture& texture);

        std::reference_wrapper<Context>         mContext;
        std::reference_wrapper<MeshRegistry>    mMeshRegistry;
        std::reference_wrapper<TextureRegistry> mTextureRegistry;
        std::reference_wrapper<TransferManager> mTransferManager;
        std::span<FrameData>                    mFrames;

        PendingQueue                                 mPendingMeshData;

        std::unordered_map<std::string, CachedModel> mMeshCache;
        std::vector<CompleteUpload>                  mCompletedUploads;

        OnLog mOnInfoLog;
        OnLog mOnWarningLog;

        OnAttachPhysics mOnAttachPhysics;
    };
}
