#include "Engine.h"

#include <fstream>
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
#include "components/entt/MeshComponent.h"
#include "components/entt/NativeScriptComponent.h"
#include "components/entt/PhysicsComponent.h"
#include "components/entt/PhysicsControlComponent.h"
#include "components/entt/TagComponent.h"
#include "components/gpu/CameraData.h"
#include "profiling/Profiling.h"

namespace kailux
{
    Engine::Engine() : mAssetManager(mRenderer),
                       mPhysicsSystem(mPhysicsRegistry),
                       mAudioSystem(mAudioRegistry),
                       mOnInfoLog([](auto message) { log::file.Info("{}", message); }),
                       mOnWarningLog([](auto message) { log::file.Warning("{}", message); }),
                       mOnErrorLog([](auto message) { log::file.Error("{}", message); })
    {
    }

    Engine::Engine(Window &window, EngineSpecification specification) : Engine()
    {
        mRenderer.SetOnWarningLog([this](auto msg)
        {
            mOnWarningLog(msg);
        });
        mRenderer.Initialize(
            window, specification, mAssetManager.GetMeshRegistry(), mAssetManager.GetTextureRegistry(),
            mGizmoRegistry, mParticleSystem
        );

        mAssetManager.Initialize();
        CreatePhysicsRegistry();
        CreateAudioRegistry(specification.enableHrtf);
        CreateGizmoRegistry();

        mRenderer.CreateFrameResources(window, mAssetManager.GetTextureRegistry(), mParticleSystem);

        ConfigureAssetManager();
        ConfigurePhysicsSystem();
        ConfigureAudioSystem();
        mScriptSystem.MakeServices(*this);
    }

    Engine::~Engine()
    {
        mRenderer.Shutdown(mAssetManager.GetTransferManager());
    }

    Engine Engine::create(Window &window, EngineSpecification specification)
    {
        return Engine{window, specification};
    }

    void Engine::SetOnImGuiRender(OnImGuiRender &&callback)
    {
        mRenderer.SetOnImGuiRender(std::move(callback));
    }

    CameraData Engine::GetCameraData(Scene& scene) const
    {
        return mRenderer.GetCameraData(scene);
    }

    void Engine::SetSceneViewExtent(glm::ivec2 extent)
    {
        mRenderer.SetSceneViewExtent(extent);
    }

    void Engine::SetSimulationViewExtent(glm::ivec2 extent)
    {
        mRenderer.SetSimulationViewExtent(extent);
    }

    void Engine::SetSimulationViewActive(bool active)
    {
        mRenderer.SetSimulationViewActive(active);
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
        mRenderer.WaitIdle();
    }

    AssetPipeline::PendingQueue &Engine::GetPendingMeshDataQueue()
    {
        return mAssetManager.GetPendingMeshDataQueue();
    }

    void Engine::HandleMeshDragDrop(const std::filesystem::path &path, std::reference_wrapper<ThreadDispatcher> threadDispatcher)
    {
        mAssetManager.HandleMeshDragDrop(path, threadDispatcher);
    }

    void Engine::UnregisterMesh(Scene &scene, entt::entity entity)
    {
        mAssetManager.UnregisterMesh(scene, entity);
    }

    void Engine::UnregisterMaterial(MaterialHandle handle)
    {
        mAssetManager.UnregisterMaterial(handle);
    }

    void Engine::SetMaterialTexture(Scene &scene, entt::entity entity, TextureType type,
                                    const std::filesystem::path &path)
    {
        mAssetManager.SetMaterialTexture(scene, entity, type, path);
    }

    ImTextureID Engine::GetMaterialTexturePreview(const Scene &scene, entt::entity entity, TextureType type)
    {
        return mAssetManager.GetMaterialTexturePreview(scene, entity, type);
    }

    ImTextureID Engine::GetAssetBrowserDirectoryTextureId() const
    {
        return mAssetManager.GetAssetBrowserDirectoryTextureId();
    }

    ImTextureID Engine::GetAssetBrowserFileTextureId() const
    {
        return mAssetManager.GetAssetBrowserFileTextureId();
    }

    ImTextureID Engine::GetSceneTextureId() const
    {
        return mRenderer.GetSceneTextureId();
    }

    glm::ivec2 Engine::GetSceneViewExtent() const
    {
        return mRenderer.GetSceneViewExtent();
    }

    ImTextureID Engine::GetSimulationTextureId() const
    {
        return mRenderer.GetSimulationTextureId();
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

    void Engine::CreatePhysicsRegistry()
    {
        mPhysicsRegistry = PhysicsRegistry::create();
    }

    void Engine::CreateAudioRegistry(bool enableHrtf)
    {
        mAudioRegistry = AudioRegistry::create(enableHrtf);
    }

    void Engine::CreateGizmoRegistry()
    {
        std::vector<Buffer> stagingBuffers;
        auto otc = OneTimeCommand::create(GetContext());
        mGizmoRegistry = GizmoRegistry::create(GetContext(), otc.GetCommandBuffer(), stagingBuffers);
        otc.Submit(GetContext());
    }

    void Engine::ConfigureAssetManager()
    {
        mAssetManager.SetOnInfoLog([this](auto msg)
        {
            mOnInfoLog(msg);
        });
        mAssetManager.SetOnWarningLog([this](auto msg)
        {
            mOnWarningLog(msg);
        });
        mAssetManager.SetOnAttachPhysics([this](auto& scene, auto entity, auto physicsRecord)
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

    void Engine::Render(Scene &scene, const Window &window)
    {
        mRenderer.Render(scene, window);
    }

    void Engine::AttachScene(Scene &scene, std::span<const MeshRequest> meshRequests)
    {
        const bool startSimulation{std::exchange(mStartSimulationOnAttach, false)};

        mPhysicsSystem.AttachToScene(scene);
        mAudioSystem.AttachToScene(scene);
        mAssetManager.AttachScene(scene);
        ScriptSystem::connect(scene);
        mParticleSystem.Reset();

        mAssetManager.QueueSceneMeshes(scene, meshRequests);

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
        mAssetManager.DetachScene(scene);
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
        mRenderer.SetSceneViewportMousePos(x, y);
    }

    void Engine::SetSelectedEntity(uint32_t entity)
    {
        mRenderer.SetSelectedEntity(entity);
    }

    uint32_t Engine::GetPickedEntity() const
    {
        return mRenderer.GetPickedEntity();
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
        if (const auto loading{mAssetManager.GetLoadingState(scene)}; !loading.IsReady())
        {
            if (!mSimulationStartRequestedAt)
            {
                mSimulationStartRequestedAt = clock::now();
                mOnInfoLog(std::format(
                    "Scene '{}' waiting to start simulation (mesh jobs pending={}, texture jobs pending={}, "
                    "transfers pending={}, entities pending upload={})",
                    scene.GetName(), loading.meshJobsPending, loading.textureJobsPending,
                    loading.transfersPending, loading.pendingUploads
                ));
            }
            return true;
        }

        StartSimulation(scene);
        return true;
    }

    bool Engine::IsSceneReady(const Scene &scene) const
    {
        return mAssetManager.GetLoadingState(scene).IsReady();
    }

    entt::entity Engine::SpawnPrimitive(Scene &scene, std::string_view name, MeshType type, const Transform &transform)
    {
        const auto& builtins{mAssetManager.GetMeshRegistry().GetBuiltins()};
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
            mAssetManager.GetTextureRegistry().GetDefaultMaterialHandle(),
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

        MeshRequest request;
        request.target    = entity;
        request.name      = std::string{name};
        request.record    = {path.generic_string(), MeshType::Loaded};
        request.transform = transform;
        if (physics)
            request.physics = {
                physics->bodyType,
                physics->canBecomeDynamic,
                physics->mass,
                physics->isSensor
            };

        mAssetManager.RequestMesh(scene, request);
        return entity;
    }

    void Engine::Update(Scene &scene, float deltaTime)
    {
        KAILUX_PROFILE_CPU_FRAME();
        KAILUX_PROFILE_CPU(CpuSection::EngineUpdate);

        mAssetManager.Update(scene);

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
        mRenderer.SetRenderScale(scale);
    }

    void Engine::SetThreadDispatcher(ThreadDispatcher &dispatcher)
    {
        mAssetManager.SetThreadDispatcher(dispatcher);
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
