#include "Engine.h"

#include <fstream>
#include <unordered_set>
#include <magic_enum/magic_enum.hpp>

#include "window/Window.h"
#include "Clock.h"
#include "EngineSpecification.h"
#include "FileDialog.h"
#include "assets/AssetUtils.h"
#include "mesh/MeshGeometry.h"
#include "Log.h"
#include "command/OneTimeCommand.h"
#include "components/entt/CachedPhysicsData.h"
#include "Camera.h"
#include "components/entt/HierarchyComponent.h"
#include "components/entt/MeshComponent.h"
#include "components/entt/NativeScriptComponent.h"
#include "components/entt/PendingUploadComponent.h"
#include "components/entt/PhysicsComponent.h"
#include "components/entt/PhysicsControlComponent.h"
#include "components/entt/TagComponent.h"
#include "components/gpu/CameraData.h"
#include "texture/TextureAllocator.h"
#include "profiling/Profiling.h"

namespace kailux
{
    Engine::Engine() : mAssetPipeline(mContext, mMeshRegistry, mTextureRegistry, mTransferManager, mFrames),
                       mPhysicsSystem(mPhysicsRegistry),
                       mAudioSystem(mAudioRegistry),
                       mMaterialTextureSystem(mContext, mTextureRegistry, mTransferManager, mFrames, mDeferredResourceEraser),
                       mCurrentFrame(0),
                       mViewManager(mContext, mSwapchain, mFrames),
                       mFrameRenderer(mContext, mSwapchain, mFrames, mViewManager, mImGuiBackend,
                                      mMeshRegistry, mTextureRegistry, mGizmoRegistry, mParticleSystem),
                       mOnInfoLog([](auto message) { log::file.Info("{}", message); }),
                       mOnWarningLog([](auto message) { log::file.Warning("{}", message); }),
                       mOnErrorLog([](auto message) { log::file.Error("{}", message); })
    {
    }

    Engine::Engine(Window &window, EngineSpecification specification) : Engine()
    {
        mSpecification = specification;
        if (mSpecification.renderMode == RenderMode::Editor)
            mSpecification.useImgui = true;

        CreateRenderingContext(window);
        if (!IsEditor())
            CheckRuntimePresentSupport();

        OneTimeCommand::create_command_pools(mContext);
        mFrameRenderer.CreateGraphicsPasses();
        CreateTransferManager();
        CreateMeshRegistry();
        CreateTextureRegistry();
        CreatePhysicsRegistry();
        CreateAudioRegistry();
        CreateGizmoRegistry();
        mFrameRenderer.CreateComputePasses();

        mViewManager.CreateViews(mSpecification.renderMode);
        mFrameRenderer.CreateFrameResources();

        SeedDefaultTextures();

        if (UsesImGui())
            CreateImGui(window);
        if (IsEditor())
            mViewManager.AcquireViewTextureIds();

        ConfigureAssetPipeline();
        ConfigureMaterialTextureSystem();
        ConfigurePhysicsSystem();
        ConfigureAudioSystem();
        CreateParticleSystem();
        mScriptSystem.MakeServices(*this);

        KAILUX_PROFILE_GPU_INIT(mContext);
    }

    Engine::~Engine()
    {
        if (mContext.GetDevice())
        {
            WaitIdle();
            KAILUX_PROFILE_GPU_SHUTDOWN();
            mTransferManager.Clear();
            mFrames = {};
            OneTimeCommand::destroy_command_pools();
        }
    }

    Engine Engine::create(Window &window, EngineSpecification specification)
    {
        return Engine{window, specification};
    }

    void Engine::SetOnImGuiRender(OnImGuiRender &&callback)
    {
        mFrameRenderer.SetOnImGuiRender(std::move(callback));
    }

    CameraData Engine::GetCameraData(Scene& scene) const
    {
        const auto &sceneView{mViewManager.GetSceneView(mCurrentFrame)};
        return camera::build_camera_data(scene, scene.GetSceneCamera(), sceneView.GetExtent());
    }

    void Engine::SetSceneViewExtent(glm::ivec2 extent)
    {
        mViewManager.SetSceneViewExtent(extent);
    }

    void Engine::SetSimulationViewExtent(glm::ivec2 extent)
    {
        mViewManager.SetSimulationViewExtent(extent);
    }

    void Engine::SetSimulationViewActive(bool active)
    {
        mViewManager.SetSimulationViewActive(active);
    }

    void Engine::SetControlledCamera(entt::entity camera, InputSource source)
    {
        mCameraController.SetControlledCamera(camera, source);
    }

    void Engine::ToggleMouseLook(Scene &scene)
    {
        mCameraController.ToggleMouseLook(scene);
    }

    void Engine::WaitIdle() const
    {
        mContext.GetDevice().waitIdle();
    }

    AssetPipeline::PendingQueue &Engine::GetPendingMeshDataQueue()
    {
        return mAssetPipeline.GetPendingQueue();
    }

    void Engine::HandleMeshDragDrop(const std::filesystem::path &path, std::reference_wrapper<ThreadDispatcher> threadDispatcher)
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

        if (mAssetPipeline.IsCached(*pathStr))
            mAssetPipeline.GetPendingQueue().Emplace(
                entt::null,
                std::move(*pathStr),
                mesh_loader::LoadData{},
                "",
                Transform{},
                MeshMaterialData{},
                MeshType::Loaded
            );
        else
            threadDispatcher.get().Enqueue([this, p = *pathStr]()
            {
                if (auto data = mesh_loader::load(p))
                    mAssetPipeline.GetPendingQueue().Emplace(
                        entt::null,
                        std::move(p),
                        std::move(*data),
                        "",
                        Transform{},
                        MeshMaterialData{},
                        MeshType::Loaded
                    );
                else
                    mOnWarningLog(data.error());
            });
    }

    void Engine::UnregisterMesh(Scene &scene, entt::entity entity)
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

        const auto model{mAssetPipeline.Uncache(source->path)};
        if (!model)
            return;

        for (const auto &submesh : model->submeshes)
        {
            mMeshRegistry.Destroy(submesh.meshHandle);
            UnregisterMaterial(submesh.materialHandle);
        }
    }

    void Engine::UnregisterMaterial(MaterialHandle handle)
    {
        mDeferredResourceEraser.Enqueue([this, handle]()
        {
            OnTextureSlotsFreed(mTextureRegistry.ReleaseMaterial(handle));
        });
    }

    void Engine::SetMaterialTexture(Scene &scene, entt::entity entity, TextureType type,
                                    const std::filesystem::path &path)
    {
        if (!path.empty() && !asset_utils::is_image_type_supported(path))
        {
            mOnWarningLog(std::format("'{}' is not a supported texture (png, jpg, jpeg)", path.generic_string()));
            return;
        }

        mMaterialTextureSystem.Request(scene, entity, type, path.generic_string());
    }

    ImTextureID Engine::GetMaterialTexturePreview(const Scene &scene, entt::entity entity, TextureType type)
    {
        if (!UsesImGui())
            return {};
        return mMaterialTextureSystem.GetPreview(scene, entity, type);
    }

    ImTextureID Engine::GetAssetBrowserDirectoryTextureId() const
    {
        return ImGuiBackend::get_texture_id_from_texture(mTextureRegistry.GetAssetBrowserDirectoryIconTexture());
    }

    ImTextureID Engine::GetAssetBrowserFileTextureId() const
    {
        return ImGuiBackend::get_texture_id_from_texture(mTextureRegistry.GetAssetBrowserFileIconTexture());
    }

    ImTextureID Engine::GetSceneTextureId() const
    {
        return mViewManager.GetSceneView(mCurrentFrame).GetTextureId();
    }

    glm::ivec2 Engine::GetSceneViewExtent() const
    {
        return mViewManager.GetSceneViewExtent();
    }

    ImTextureID Engine::GetSimulationTextureId() const
    {
        return mViewManager.GetSimulationView(mCurrentFrame).GetTextureId();
    }

    void Engine::OnEvent(Scene &scene, const Event &event, Window &window)
    {
        if (const auto *scrolled{std::get_if<MouseScrolled>(&event)})
            mScrollDelta += glm::vec2{
                static_cast<float>(scrolled->xOffset),
                static_cast<float>(scrolled->yOffset)
            };

        if (const auto* keyReleased{std::get_if<KeyReleased>(&event)})
            mCameraController.OnKeyReleased(scene, keyReleased->key);
    }

    void Engine::StartSimulation(Scene &scene)
    {
        mSimulationStartRequestedAt.reset();
        scene.UpdateCameras();
        mPhysicsSystem.SetSimulationState(scene, SimulationState::Running);
        mAudioSystem.SetSimulationState(scene, SimulationState::Running);
        mScriptSystem.SetFixedStep(1.f / mPhysicsSystem.GetTickRate());
        mScriptSystem.SetSimulationState(scene, SimulationState::Running);
    }

    void Engine::CreateRenderingContext(Window &window)
    {
        mContext = Context::create(window);
        mSwapchain = Swapchain::create(window, mContext, ViewManager::kSceneSamples);
    }

    void Engine::CreateTransferManager()
    {
        mTransferManager = TransferManager::create();
    }

    void Engine::CreateMeshRegistry()
    {
        std::vector<Buffer> stagingBuffers;
        auto otc = OneTimeCommand::create(mContext);
        mMeshRegistry = MeshRegistry::create(mContext, otc.GetCommandBuffer(), stagingBuffers);
        otc.Submit(mContext);
    }

    void Engine::CreateTextureRegistry()
    {
        mTextureRegistry = TextureRegistry::create(
            mContext,
            kDirectoryIconPath,
            kFileIconPath
        );
    }

    void Engine::CreatePhysicsRegistry()
    {
        mPhysicsRegistry = PhysicsRegistry::create();
    }

    void Engine::CreateAudioRegistry()
    {
        mAudioRegistry = AudioRegistry::create(mSpecification.enableHrtf);
    }

    void Engine::CreateGizmoRegistry()
    {
        std::vector<Buffer> stagingBuffers;
        auto otc = OneTimeCommand::create(mContext);
        mGizmoRegistry = GizmoRegistry::create(mContext, otc.GetCommandBuffer(), stagingBuffers);
        otc.Submit(mContext);
    }

    void Engine::ConfigureAssetPipeline()
    {
        mAssetPipeline.SetOnInfoLog([this](auto msg)
        {
            mOnInfoLog(msg);
        });
        mAssetPipeline.SetOnWarningLog([this](auto msg)
        {
            mOnWarningLog(msg);
        });
        mAssetPipeline.SetOnAttachPhysics([this](auto& scene, auto entity, auto physicsRecord)
        {
            AddPhysicsToEntity(
                scene,
                entity,
                {
                    physicsRecord.type,
                    physicsRecord.canBecomeDynamic,
                    physicsRecord.mass,
                    physicsRecord.isSensor
                }
            );
        });
    }

    void Engine::ConfigureMaterialTextureSystem()
    {
        mMaterialTextureSystem.SetOnTexturesFreed([this](auto slots)
        {
            OnTextureSlotsFreed(slots);
        });
        mMaterialTextureSystem.SetOnWarningLog([this](auto msg)
        {
            mOnWarningLog(msg);
        });
    }

    void Engine::ConfigurePhysicsSystem()
    {
        mPhysicsSystem.SetOnInfoLog([this](auto msg)
        {
            mOnInfoLog(msg);
        });
        mPhysicsSystem.SetOnWarningLog([this](auto msg)
        {
            mOnWarningLog(msg);
        });
        mPhysicsSystem.SetOnFixedStep([this](auto& scene, float step)
        {
           mScriptSystem.FixedUpdate(scene, step);
        });
    }

    void Engine::ConfigureAudioSystem()
    {
        mAudioSystem.SetOnInfoLog([this](auto msg)
        {
            mOnInfoLog(msg);
        });
        mAudioSystem.SetOnWarningLog([this](auto msg)
        {
            mOnWarningLog(msg);
        });
    }

    void Engine::CreateParticleSystem()
    {
        mParticleSystem = ParticleSystem::create(mContext, mSwapchain, mFrames);
    }

    void Engine::CreateImGui(Window &window)
    {
        mImGuiBackend = ImGuiBackend::create(window, mContext, mSwapchain, ViewManager::kSceneSamples);
    }

    void Engine::SeedDefaultTextures()
    {
        std::vector<DescriptorSetUpdateInfo> writes;
        auto liveTextures = mTextureRegistry.GetLiveTexures();
        writes.reserve(liveTextures.size());

        for (const auto& live : liveTextures)
        {
            const Texture& tex = live.texture;
            writes.emplace_back(
                MainPass::kMeshTextureBindStart,
                live.slot,
                DescriptorSetImageInfo(
                    tex.GetSampler(),
                    tex.GetImageView(),
                    vk::ImageLayout::eShaderReadOnlyOptimal,
                    1
                )
            );
        }

        for (const auto& frame : mFrames)
            frame.GetMeshDescriptorSet().UpdateInfo(mContext, writes);
    }

    void Engine::ResetTextureDescriptors(std::span<const uint32_t> textureSlots)
    {
        if (textureSlots.empty())
            return;

        const auto& fallback{
            mTextureRegistry.GetTexture(
                mTextureRegistry.GetDefaultTextureHandle(TextureType::Albedo)
                )
        };

        std::vector<DescriptorSetUpdateInfo> writes;
        writes.reserve(textureSlots.size());
        for (const auto slot : textureSlots)
        {
            writes.emplace_back(
                MainPass::kMeshTextureBindStart,
                slot,
                DescriptorSetImageInfo{
                    fallback.GetSampler(),
                    fallback.GetImageView(),
                    vk::ImageLayout::eShaderReadOnlyOptimal,
                    1
                }
            );
        }

        for (const auto& frame : mFrames)
            frame.GetMeshDescriptorSet().UpdateInfo(mContext, writes);
    }

    void Engine::OnTextureSlotsFreed(std::span<const uint32_t> textureSlots)
    {
        mMaterialTextureSystem.DropPreviews(textureSlots);
        ResetTextureDescriptors(textureSlots);
    }

    void Engine::CheckRuntimePresentSupport() const
    {
        constexpr vk::FormatFeatureFlags kRequired{
            vk::FormatFeatureFlagBits::eBlitSrc |
            vk::FormatFeatureFlagBits::eBlitDst |
            vk::FormatFeatureFlagBits::eSampledImageFilterLinear
        };

        const auto features{
            mContext.GetPhysicalDevice().getFormatProperties(mSwapchain.GetFormat()).optimalTilingFeatures
        };
        if ((features & kRequired) != kRequired)
            throw std::runtime_error("Runtime mode: the swapchain format does not support blitting");

        const auto capabilities{
            mContext.GetPhysicalDevice().getSurfaceCapabilitiesKHR(mContext.GetSurface())
        };
        if (!(capabilities.supportedUsageFlags & vk::ImageUsageFlagBits::eTransferDst))
            throw std::runtime_error("Runtime mode: swapchain images cannot be used as a transfer destination");
    }

    bool Engine::IsEditor() const
    {
        return mSpecification.renderMode == RenderMode::Editor;
    }

    bool Engine::UsesImGui() const
    {
        return mSpecification.useImgui;
    }

    void Engine::Submit(const FrameData &frame, vk::Semaphore imageAvailableSemaphore,
                        vk::Semaphore renderFinishedSemaphore) const
    {
        KAILUX_PROFILE_CPU(CpuSection::SubmitPresent);
        vk::SemaphoreSubmitInfo waitInfo{
            imageAvailableSemaphore,
            1,
            vk::PipelineStageFlagBits2::eColorAttachmentOutput
        };

        vk::SemaphoreSubmitInfo signalInfo{
            renderFinishedSemaphore,
            1,
            vk::PipelineStageFlagBits2::eAllCommands
        };

        vk::CommandBufferSubmitInfo cmdInfo{frame.GetCommandBuffer()};

        vk::SubmitInfo2 submitInfo{
            {},
            waitInfo,
            cmdInfo,
            signalInfo
        };

        mContext.GetGraphicsQueue().submit2(submitInfo, frame.GetFenceInFlight());
    }

    void Engine::Render(Scene &scene, const Window &window)
    {
        if (!mFrameRenderer.TryUpdateShadowMaps(scene.GetGraphicsSettings()))
            mOnWarningLog("Insufficient GPU memory for the requested shadow maps. Kept the previous resolutions.");

        auto &frame{mFrames[mCurrentFrame]};
        frame.Reset(mContext);
        if (IsEditor())
            mFrameRenderer.ReadOutputBuffers(frame);

        const auto acquired{mSwapchain.Acquire()};
        if (!acquired)
        {
            RecreateSwapchainResources(window);
            return;
        }

        mViewManager.Update(mCurrentFrame);

        const auto renderFinishedSemaphore{mSwapchain.GetPresentSemaphore(acquired->imageIndex)};
        mFrameRenderer.Record(scene, mCurrentFrame, acquired->imageIndex, mSpecification);

        Submit(frame, acquired->imageAvailableSemaphore, renderFinishedSemaphore);

        if (UsesImGui())
            mImGuiBackend.UpdatePlatform();

        if (!mSwapchain.Present(mContext, acquired->imageIndex, renderFinishedSemaphore))
            RecreateSwapchainResources(window);

        mViewManager.RetireViews();

        mCurrentFrame = (mCurrentFrame + 1) % details::kFramesInFlight;
    }

    void Engine::AttachScene(Scene &scene, std::span<const MeshRequest> meshRequests)
    {
        const bool startSimulation{std::exchange(mStartSimulationOnAttach, false)};

        mPhysicsSystem.AttachToScene(scene);
        mAudioSystem.AttachToScene(scene);
        mMaterialTextureSystem.AttachScene(scene);
        ScriptSystem::connect(scene);
        mParticleSystem.Reset();

        std::unordered_set<std::string> loadedPaths;
        for (const auto &request : meshRequests)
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

            if (pending.type == MeshType::Loaded
                && !mAssetPipeline.IsCached(pending.path)
                && loadedPaths.insert(pending.path).second
            )
                if (auto data = mesh_loader::load(pending.path))
                    pending.data = std::move(*data);

            mAssetPipeline.GetPendingQueue().Push(std::move(pending));
        }

        if (startSimulation)
            RequestSimulationState(scene, SimulationState::Running);
    }

    void Engine::DetachScene(Scene &scene)
    {
        mSimulationStartRequestedAt.reset();
        mCameraController.SetBuiltinCameraControl(true);
        mPhysicsSystem.SetSimulationState(scene, SimulationState::Paused);
        mScriptSystem.SetSimulationState(scene, SimulationState::Paused);
        mPhysicsSystem.DestroyAllBodies();
        mAudioSystem.SetSimulationState(scene, SimulationState::Paused);
        mAudioSystem.DetachScene(scene);
        mMaterialTextureSystem.DetachScene(scene);
        mParticleSystem.Reset();
        mCameraController.SetControlledCamera(entt::null, {});
    }

    SceneLoadContext Engine::GetSceneLoadContext(const Window &window)
    {
        const auto fbSize{window.GetInputSource().GetFramebufferSize()};
        return {mGizmoRegistry, fbSize.x, fbSize.y};
    }

    void Engine::SetOnInfoLog(OnLog &&callback)
    {
        mOnInfoLog = std::move(callback);
    }

    void Engine::SetOnWarningLog(OnLog &&callback)
    {
        mOnWarningLog = std::move(callback);
    }

    void Engine::SetOnErrorLog(OnLog &&callback)
    {
        mOnErrorLog = std::move(callback);
    }

    void Engine::SetSceneViewportMousePos(uint32_t x, uint32_t y)
    {
        mFrameRenderer.SetSceneViewportMousePos(x, y);
    }

    void Engine::SetSelectedEntity(uint32_t entity)
    {
        mFrameRenderer.SetSelectedEntity(entity);
    }

    uint32_t Engine::GetPickedEntity() const
    {
        return mFrameRenderer.GetPickedEntity();
    }

    void Engine::UpdateBodyType(BodyHandle handle, PhysicsBodyType type)
    {
        mPhysicsRegistry.SetBodyType(handle, type);
    }

    void Engine::UpdateBodyScale(BodyHandle handle, const glm::vec3 &scale)
    {
        mPhysicsRegistry.UpdateBodyScale(handle, scale);
    }

    void Engine::UpdateBodyMass(BodyHandle handle, float mass)
    {
        mPhysicsRegistry.SetBodyMass(handle, mass);
    }

    bool Engine::RequestSimulationState(Scene &scene, SimulationState state)
    {
        if (state == SimulationState::Paused)
        {
            mSimulationStartRequestedAt.reset();
            mPhysicsSystem.SetSimulationState(scene, state);
            mAudioSystem.SetSimulationState(scene, state);
            mScriptSystem.SetSimulationState(scene, state);
            return true;
        }

        if (scene.GetPrimaryCamera() == entt::null)
        {
            mOnWarningLog("Cannot start simulation: the scene has no camera");
            return false;
        }
        if (!IsSceneReady(scene))
        {
            if (!mSimulationStartRequestedAt)
            {
                mSimulationStartRequestedAt = clock::now();
                mOnInfoLog(std::format(
                    "Scene '{}' waiting to start simulation (mesh jobs pending={}, texture jobs pending={}, "
                    "transfers pending={}, entities pending upload={})",
                    scene.GetName(), !mAssetPipeline.IsIdle(), !mMaterialTextureSystem.IsIdle(),
                    mTransferManager.HasPending(), scene.GetEntityCount<PendingUploadComponent>()
                ));
            }
            return true;
        }

        StartSimulation(scene);
        return true;
    }

    bool Engine::IsSceneReady(const Scene &scene) const
    {
        return mAssetPipeline.IsIdle()
               && mMaterialTextureSystem.IsIdle()
               && !mTransferManager.HasPending()
               && scene.GetEntityCount<PendingUploadComponent>() == 0u;
    }

    entt::entity Engine::SpawnPrimitive(Scene &scene, std::string_view name, MeshType type, const Transform &transform)
    {
        const auto& builtins{mMeshRegistry.GetBuiltins()};
        MeshComponent component;
        MeshMaterialData material;
        switch (type)
        {
            case MeshType::Plane:
                component = {builtins.plane, mesh_geometry::details::plane_bounds()};
                material  = make_grid_material();
                break;
            case MeshType::Cube:
                component = {builtins.cube, mesh_geometry::details::cube_bounds()};
                break;
            case MeshType::Sphere:
                component = {builtins.sphere, mesh_geometry::details::sphere_bounds()};
                break;
            case MeshType::Cone:
                component = {builtins.cone, mesh_geometry::details::cone_bounds()};
                break;
            case MeshType::Cylinder:
                component = {builtins.cylinder, mesh_geometry::details::cylinder_bounds()};
                break;
            case MeshType::Torus:
                component = {builtins.torus, mesh_geometry::details::torus_bounds()};
                break;
            default:
                mOnWarningLog("SpawnPrimitive only supports built-in primitive meshes");
                return entt::null;
        }
        const auto created{scene.CreateMeshEntity(
            name.empty() ? scene.GetMeshEntityName() : std::string{name},
            component,
            mTextureRegistry.GetDefaultMaterialHandle(),
            transform,
            material
        )};
        if (!created)
        {
            mOnWarningLog(created.error());
            return entt::null;
        }
        scene.AttachMeshSource(*created, {"", type});
        return *created;
    }

    entt::entity Engine::SpawnMesh(Scene &scene, const std::filesystem::path &path, std::string_view name,
        const Transform &transform, std::optional<PhysicsCreationOptions> physics)
    {
        if (!asset_utils::is_mesh_type_supported(path))
        {
            mOnWarningLog(std::format("SpawnMesh: '{}' is not a supported mesh file", path.string()));
            return entt::null;
        }

        const auto entity{scene.CreateEntity(name.empty() ? scene.GetMeshEntityName() : std::string{name})};
        scene.SetLocalTransform(entity, transform);

        AssetPipeline::PendingMeshData pending;
        pending.target    = entity;
        pending.name      = std::string{name};
        pending.path      = path.generic_string();
        pending.type      = MeshType::Loaded;
        pending.transform = transform;
        pending.scene     = scene.GetId();

        if (physics)
            pending.physics = {
                physics->bodyType,
                physics->canBecomeDynamic,
                physics->mass,
                physics->isSensor
            };

        if (mAssetPipeline.IsCached(pending.path) || !pThreadDispatcher)
        {
            if (!mAssetPipeline.IsCached(pending.path))
            {
                auto data{mesh_loader::load(pending.path)};
                if (!data)
                {
                    mOnWarningLog(data.error());
                    return entity;
                }
                pending.data = std::move(*data);
            }
            mAssetPipeline.GetPendingQueue().Push(std::move(pending));
            return entity;
        }

        pThreadDispatcher->Enqueue([this, pending = std::move(pending)]() mutable
        {
            auto data{mesh_loader::load(pending.path)};
            if (!data)
            {
                mOnWarningLog(data.error());
                return;
            }
            pending.data = std::move(*data);
            mAssetPipeline.GetPendingQueue().Push(std::move(pending));
        });
        return entity;
    }

    void Engine::Update(Scene &scene, float deltaTime)
    {
        KAILUX_PROFILE_CPU_FRAME();
        KAILUX_PROFILE_CPU(CpuSection::EngineUpdate);

        mAssetPipeline.Poll(scene);
        mTransferManager.Poll(mContext);
        mAssetPipeline.FlushCompletedUploads(scene);
        mMaterialTextureSystem.Update(scene);
        mDeferredResourceEraser.Tick();

        if (mSimulationStartRequestedAt && IsSceneReady(scene))
        {
            const auto requestedAt{*mSimulationStartRequestedAt};
            StartSimulation(scene);
            mOnInfoLog(std::format("Scene '{}' started simulation after {:.1f} ms",
                                   scene.GetName(), clock::get_elapsed<float, TimeType::Milliseconds>(requestedAt)));
        }

        mScriptSystem.BeginFrame(
            deltaTime,
            mCameraController.GetScriptInput(scene),
            std::exchange(mScrollDelta, glm::vec2{0.f})
        );

        if (mPhysicsSystem.GetSimulationState() == SimulationState::Running)
        {
            mPhysicsSystem.Update(scene, deltaTime);
            mScriptSystem.DispatchContacts(scene, mPhysicsSystem.DrainContactEvents());
        }

        mScriptSystem.Update(scene, deltaTime);

        scene.Update();
        mCameraController.Update(scene, deltaTime);

        mAudioSystem.Update(scene, deltaTime);

        mParticleSystem.Update(
            scene,
            deltaTime,
            mPhysicsSystem.GetSimulationState() == SimulationState::Running
        );
    }

    void Engine::RecreateSwapchainResources(const Window &window)
    {
        mSwapchain.Recreate(window, mContext, ViewManager::kSceneSamples);
    }

    bool Engine::AddPhysicsToEntity(Scene& scene, entt::entity entity, PhysicsCreationOptions options)
    {
        const auto handle{mPhysicsSystem.AddPhysicsToEntity(scene, entity, options)};
        if (!handle)
            return false;

        scene.AttachPhysics(
            entity,
            {
                *handle,
                options.bodyType,
                options.canBecomeDynamic,
                options.mass,
                options.isSensor
            }
        );
        return true;
    }

    void Engine::AddLightEntity(Scene& scene, LightType type)
    {
        switch (type)
        {
            case LightType::Point:
                if (const auto pointLight{
                    scene.CreatePointLightEntity(
                        scene.GetLightEntityName(),
                        {mGizmoRegistry.GetBuiltins().pointLight, 0.5f, {1.f, 1.f, 1.f, 1.f}},
                        {})
                }; !pointLight)
                    mOnWarningLog(pointLight.error());
                break;
            default:
                break;
        }
    }

    void Engine::AddCameraEntity(Scene& scene, int width, int height)
    {
        const auto camera{
            scene.CreateCameraEntity(
                scene.GetCameraEntityName(),
                {mGizmoRegistry.GetBuiltins().camera, 0.5f, {1.f, 1.f, 1.f, 1.f}},
                {},
                false
            )
        };
        if (!camera)
            mOnWarningLog(camera.error());
    }

    void Engine::AddAudioSourceEntity(Scene &scene)
    {
        if (const auto audioSource{
            scene.CreateAudioSourceEntity(
                scene.GetAudioSourceEntityName(),
                {
                    mGizmoRegistry.GetBuiltins().audioSource,
                    0.5f,
                    {1.f, 1.f, 1.f, 1.f}
                },
                {}
            )
        }; !audioSource)
            mOnWarningLog(audioSource.error());
    }

    bool Engine::AddAudioSourceToEntity(Scene &scene, entt::entity entity)
    {
        return scene.AttachAudioSource(
            entity,
            {
                mGizmoRegistry.GetBuiltins().audioSource,
                0.5f,
                {1.f, 1.f, 1.f, 1.f}
            },
            {}
        );
    }

    void Engine::AddParticleEmitterEntity(Scene &scene, const ParticleEmitterSettings &settings)
    {
        if (const auto emitter{
            scene.CreateParticleEmitterEntity(
                scene.GetParticleEmitterEntityName(),
                {
                    mGizmoRegistry.GetBuiltins().particleEmitter,
                    0.5f,
                    {1.f, 1.f, 1.f, 1.f}
                },
                {},
                settings
            )
        }; !emitter)
            mOnWarningLog(emitter.error());
    }

    bool Engine::AddParticleEmitterToEntity(Scene &scene, entt::entity entity, const ParticleEmitterSettings &settings)
    {
        return scene.AttachParticleEmitter(
            entity,
            {
                mGizmoRegistry.GetBuiltins().particleEmitter,
                0.5f,
                {1.f, 1.f, 1.f, 1.f}
            },
            settings
        );
    }

    void Engine::EmitParticles(const glm::vec3 &position, const ParticleBurst &burst)
    {
        mParticleSystem.QueueBurst(position, burst);
    }

    void Engine::SetRenderScale(float scale)
    {
        mViewManager.SetRenderScale(scale);
    }

    void Engine::SetThreadDispatcher(ThreadDispatcher &dispatcher)
    {
        pThreadDispatcher = std::addressof(dispatcher);
        mMaterialTextureSystem.SetThreadDispatcher(pThreadDispatcher);
    }

    void Engine::SetOnLoadSceneRequest(OnLoadSceneRequest &&callback)
    {
        mOnLoadSceneRequest = std::move(callback);
    }

    void Engine::SetBuiltinCameraControl(bool enabled)
    {
        mCameraController.SetBuiltinCameraControl(enabled);
    }

    bool Engine::GetBuiltinCameraControl() const
    {
        return mCameraController.GetBuiltinCameraControl();
    }
}
