#pragma once

#include <filesystem>
#include <functional>
#include <future>
#include <span>
#include <string_view>
#include <vector>

#include "AssetPipeline.h"
#include "TransferManager.h"
#include "texture/MaterialTextureSystem.h"
#include "utilities/ThreadDispatcher.h"

namespace kailux
{
    class Renderer;
    struct MeshRequest;

    class AssetManager
    {
    public:
        explicit AssetManager(Renderer &renderer);
        AssetManager(const AssetManager&) = delete;
        AssetManager& operator=(const AssetManager&) = delete;
        AssetManager(AssetManager&&) = delete;
        AssetManager& operator=(AssetManager&&) = delete;

        void Initialize();
        void AttachScene(Scene &scene);
        void DetachScene(Scene &scene);
        void Update(Scene &scene);

        struct LoadingState
        {
            bool     meshJobsPending{};
            bool     textureJobsPending{};
            bool     transfersPending{};
            uint32_t pendingUploads{};

            bool IsReady() const;
        };
        LoadingState GetLoadingState(const Scene &scene) const;

        const MeshRegistry    &GetMeshRegistry() const;
        const TextureRegistry &GetTextureRegistry() const;
        TransferManager       &GetTransferManager();

        AssetPipeline::PendingQueue &GetPendingMeshDataQueue();
        void QueueSceneMeshes(const Scene &scene, std::span<const MeshRequest> meshRequests);
        void RequestMesh(const Scene &scene, const MeshRequest &request);
        void HandleMeshDragDrop(const std::filesystem::path &path, std::reference_wrapper<ThreadDispatcher> threadDispatcher);
        void UnregisterMesh(Scene &scene, entt::entity entity);
        void UnregisterMaterial(MaterialHandle handle);

        void        SetMaterialTexture(Scene &scene, entt::entity entity, TextureType type, const std::filesystem::path &path);
        ImTextureID GetMaterialTexturePreview(const Scene &scene, entt::entity entity, TextureType type);
        ImTextureID GetAssetBrowserDirectoryTextureId() const;
        ImTextureID GetAssetBrowserFileTextureId() const;

        void SetThreadDispatcher(ThreadDispatcher &dispatcher);
        using OnLog = AssetPipeline::OnLog;
        void SetOnInfoLog(OnLog &&callback);
        void SetOnWarningLog(OnLog &&callback);
        void SetOnAttachPhysics(AssetPipeline::OnAttachPhysics &&callback);

    private:
        static constexpr std::string_view kDirectoryIconPath = "assets/icons/directory_icon.png";
        static constexpr std::string_view kFileIconPath = "assets/icons/file_icon.png";

        struct MeshJob
        {
            AssetPipeline::PendingMeshData       pending;
            std::future<mesh_loader::LoadResult> result;
        };

        static AssetPipeline::PendingMeshData make_pending_mesh(const Scene &scene, const MeshRequest &request);
        void QueueMesh(AssetPipeline::PendingMeshData pending, ThreadDispatcher *dispatcher);
        void PollMeshJobs();
        void CompleteMesh(AssetPipeline::PendingMeshData pending, mesh_loader::LoadResult result);
        void OnTextureSlotsFreed(std::span<const uint32_t> textureSlots);

        Renderer                      &mRenderer;
        TransferManager                mTransferManager;
        MeshRegistry                   mMeshRegistry;
        TextureRegistry                mTextureRegistry;
        AssetPipeline                  mAssetPipeline;
        MaterialTextureSystem::Eraser  mDeferredResourceEraser;
        MaterialTextureSystem          mMaterialTextureSystem;
        ThreadDispatcher              *pThreadDispatcher{};
        std::vector<MeshJob>           mMeshJobs;
        OnLog                          mOnWarningLog;
    };
}
