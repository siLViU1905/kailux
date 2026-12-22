#include "AssetManager.h"

#include <algorithm>
#include <chrono>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <unordered_set>
#include <utility>

#include "AssetUtils.h"
#include "command/OneTimeCommand.h"
#include "components/entt/HierarchyComponent.h"
#include "components/entt/MeshSourceComponent.h"
#include "components/entt/PendingUploadComponent.h"
#include "imgui_backend/ImGuiBackend.h"
#include "rendering/Renderer.h"
#include "scene/SceneInstantiator.h"

namespace kailux
{
    AssetManager::AssetManager(Renderer &renderer)
        : mRenderer(renderer),
          mAssetPipeline(renderer.GetContext(), mMeshRegistry, mTextureRegistry, mTransferManager, renderer.GetFrames()),
          mMaterialTextureSystem(renderer.GetContext(), mTextureRegistry, mTransferManager, renderer.GetFrames(), mDeferredResourceEraser),
          mOnWarningLog([](auto) {})
    {
        mAssetPipeline.SetOnWarningLog([this](auto msg)
        {
            mOnWarningLog(msg);
        });
        mMaterialTextureSystem.SetOnWarningLog([this](auto msg)
        {
            mOnWarningLog(msg);
        });
        mMaterialTextureSystem.SetOnTexturesFreed([this](auto slots)
        {
            OnTextureSlotsFreed(slots);
        });
    }

    void AssetManager::Initialize()
    {
        mTransferManager = TransferManager::create();

        const auto &context{mRenderer.GetContext()};
        {
            std::vector<Buffer> stagingBuffers;
            auto otc{OneTimeCommand::create(context)};
            mMeshRegistry = MeshRegistry::create(context, otc.GetCommandBuffer(), stagingBuffers);
            otc.Submit(context);
        }
        mTextureRegistry = TextureRegistry::create(context, kDirectoryIconPath, kFileIconPath);
    }

    const MeshRegistry &AssetManager::GetMeshRegistry() const
    {
        return mMeshRegistry;
    }

    const TextureRegistry &AssetManager::GetTextureRegistry() const
    {
        return mTextureRegistry;
    }

    TransferManager &AssetManager::GetTransferManager()
    {
        return mTransferManager;
    }

    void AssetManager::SetOnInfoLog(OnLog &&callback)
    {
        mAssetPipeline.SetOnInfoLog(std::move(callback));
    }

    void AssetManager::SetOnWarningLog(OnLog &&callback)
    {
        mOnWarningLog = std::move(callback);
    }

    void AssetManager::SetOnAttachPhysics(AssetPipeline::OnAttachPhysics &&callback)
    {
        mAssetPipeline.SetOnAttachPhysics(std::move(callback));
    }

    void AssetManager::AttachScene(Scene &scene)
    {
        mMaterialTextureSystem.AttachScene(scene);
    }

    void AssetManager::DetachScene(Scene &scene)
    {
        mMaterialTextureSystem.DetachScene(scene);
    }

    void AssetManager::Update(Scene &scene)
    {
        PollMeshJobs();
        mAssetPipeline.Poll(scene);
        mTransferManager.Poll(mRenderer.GetContext());
        mAssetPipeline.FlushCompletedUploads(scene);
        mMaterialTextureSystem.Update(scene);
        mDeferredResourceEraser.Tick();

        if (mTrimGeometry && mMeshJobs.empty() && !mTransferManager.HasPending() && mAssetPipeline.IsIdle())
        {
            mMeshRegistry.Trim(mRenderer.GetContext(), mTransferManager);
            mTrimGeometry = false;
        }
    }

    bool AssetManager::LoadingState::IsReady() const
    {
        return !meshJobsPending && !textureJobsPending && !transfersPending && pendingUploads == 0u;
    }

    AssetManager::LoadingState AssetManager::GetLoadingState(const Scene &scene) const
    {
        const bool loadingMesh{std::ranges::any_of(mMeshJobs, [&scene](const MeshJob &job)
        {
            return job.pending.scene == kInvalidSceneId || job.pending.scene == scene.GetId();
        })};
        return {
            loadingMesh || !mAssetPipeline.IsIdle(),
            !mMaterialTextureSystem.IsIdle(),
            mTransferManager.HasPending(),
            scene.GetEntityCount<PendingUploadComponent>()
        };
    }

    AssetPipeline::PendingMeshData AssetManager::make_pending_mesh(const Scene &scene, const MeshRequest &request)
    {
        AssetPipeline::PendingMeshData pending;
        pending.target    = request.target;
        pending.name      = request.name;
        pending.path      = request.record.path;
        pending.type      = request.record.type;
        pending.transform = request.transform;
        pending.material  = request.material;
        pending.physics   = request.physics;
        pending.scene     = scene.GetId();
        return pending;
    }

    void AssetManager::QueueSceneMeshes(const Scene &scene, std::span<const MeshRequest> meshRequests)
    {
        std::unordered_set<std::string> scenePaths;
        for (const auto &request : meshRequests)
            if (request.record.type == MeshType::Loaded)
                scenePaths.insert(request.record.path);

        const auto removed{mAssetPipeline.RetainSceneModels(scenePaths)};
        if (!removed.empty())
        {
            mRenderer.WaitIdle();
            mTransferManager.Poll(mRenderer.GetContext());
            for (const auto &model : removed)
                ReleaseModel(model);
        }
        mTrimGeometry = true;

        for (const auto &request : meshRequests)
        {
            auto pending{make_pending_mesh(scene, request)};
            if (pending.type == MeshType::Loaded
                && !mAssetPipeline.IsCached(pending.path)
                && scenePaths.erase(pending.path) != 0
            )
                if (auto data = mesh_loader::load(pending.path))
                    pending.data = std::move(*data);

            mAssetPipeline.EnqueueMesh(std::move(pending));
        }
    }

    void AssetManager::RequestMesh(const Scene &scene, const MeshRequest &request)
    {
        auto pending{make_pending_mesh(scene, request)};
        if (pending.type != MeshType::Loaded || mAssetPipeline.IsCached(pending.path))
        {
            mAssetPipeline.EnqueueMesh(std::move(pending));
            return;
        }

        if (!pThreadDispatcher)
        {
            auto result{mesh_loader::load(pending.path)};
            CompleteMesh(std::move(pending), std::move(result));
            return;
        }

        auto result{pThreadDispatcher->Enqueue([path = pending.path]()
        {
            return mesh_loader::load(path);
        })};
        mMeshJobs.push_back({std::move(pending), std::move(result)});
    }

    void AssetManager::PollMeshJobs()
    {
        for (auto &job : mMeshJobs)
        {
            if (job.result.wait_for(std::chrono::seconds{0}) == std::future_status::ready)
                CompleteMesh(std::move(job.pending), job.result.get());
        }

        std::erase_if(mMeshJobs, [](const MeshJob &job)
        {
            return !job.result.valid();
        });
    }

    void AssetManager::CompleteMesh(AssetPipeline::PendingMeshData pending, mesh_loader::LoadResult result)
    {
        if (!result)
        {
            mOnWarningLog(result.error());
            return;
        }
        pending.data = std::move(*result);
        mAssetPipeline.EnqueueMesh(std::move(pending));
    }

    void AssetManager::SetThreadDispatcher(ThreadDispatcher &dispatcher)
    {
        pThreadDispatcher = std::addressof(dispatcher);
        mMaterialTextureSystem.SetThreadDispatcher(pThreadDispatcher);
    }

    void AssetManager::ImportMesh(const Scene &scene, const std::filesystem::path &path)
    {
        std::optional<std::string> pathStr;
        if (std::filesystem::is_directory(path))
        {
            if (const auto supported{asset_utils::get_supported_mesh_type(path)})
                pathStr = supported->generic_string();
        }
        else if (asset_utils::is_mesh_type_supported(path))
            pathStr = path.generic_string();

        if (!pathStr)
        {
            mOnWarningLog(std::format("No supported mesh found in '{}'", path.string()));
            return;
        }

        MeshRequest request;
        request.record = {std::move(*pathStr), MeshType::Loaded};
        RequestMesh(scene, request);
    }

    void AssetManager::UnregisterMesh(Scene &scene, entt::entity entity)
    {
        auto &registry{scene.GetEntityRegistry()};

        auto root{entity};
        while (const auto *hierarchy{registry.try_get<HierarchyComponent>(root)})
        {
            if (hierarchy->parent == entt::null)
                break;
            root = hierarchy->parent;
        }

        const auto *source{registry.try_get<MeshSourceComponent>(root)};
        if (!source)
            return;

        if (auto model{mAssetPipeline.Uncache(source->path)})
            mDeferredResourceEraser.Enqueue([this, retired = std::move(*model)]()
            {
                if (mTransferManager.HasPending())
                    mTransferManager.Drain(mRenderer.GetContext());
                ReleaseModel(retired);
                mTrimGeometry = true;
            });
    }

    void AssetManager::ReleaseModel(const AssetPipeline::CachedModel &model)
    {
        for (const auto &submesh : model.submeshes)
            mMeshRegistry.Destroy(submesh.meshHandle);

        for (const auto material : model.materials)
            OnTextureSlotsFreed(mTextureRegistry.ReleaseMaterial(material));
    }

    void AssetManager::SetMaterialTexture(Scene &scene, entt::entity entity, TextureType type,
                                          const std::filesystem::path &path)
    {
        if (!path.empty() && !asset_utils::is_image_type_supported(path))
        {
            mOnWarningLog(std::format("'{}' is not a supported texture (png, jpg, jpeg)", path.generic_string()));
            return;
        }

        mMaterialTextureSystem.Request(scene, entity, type, path.generic_string());
    }

    ImTextureID AssetManager::GetMaterialTexturePreview(const Scene &scene, entt::entity entity, TextureType type)
    {
        if (!mRenderer.UsesImGui())
            return {};
        return mMaterialTextureSystem.GetPreview(scene, entity, type);
    }

    ImTextureID AssetManager::GetAssetBrowserDirectoryTextureId() const
    {
        return ImGuiBackend::get_texture_id_from_texture(mTextureRegistry.GetAssetBrowserDirectoryIconTexture());
    }

    ImTextureID AssetManager::GetAssetBrowserFileTextureId() const
    {
        return ImGuiBackend::get_texture_id_from_texture(mTextureRegistry.GetAssetBrowserFileIconTexture());
    }

    void AssetManager::OnTextureSlotsFreed(std::span<const uint32_t> textureSlots)
    {
        mMaterialTextureSystem.DropPreviews(textureSlots);
        mRenderer.ResetTextureDescriptors(mTextureRegistry, textureSlots);
    }
}
