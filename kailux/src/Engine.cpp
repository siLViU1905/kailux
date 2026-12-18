#include "Engine.h"

#include <utility>
#include <vector>

#include "window/Window.h"
#include "EngineSpecification.h"
#include "Log.h"
#include "command/OneTimeCommand.h"
#include "components/gpu/CameraData.h"
#include "profiling/Profiling.h"

namespace kailux
{
    Engine::Engine() : mAssetManager(mRenderer),
                       mPhysicsSystem(mPhysicsRegistry),
                       mAudioSystem(mAudioRegistry),
                       mEntityFactory(mAssetManager, mPhysicsSystem, mGizmoRegistry),
                       mSimulationSystem(
                           mAssetManager, mPhysicsSystem, mAudioSystem, mScriptSystem, mCameraController, mParticleSystem
                       ),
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

        mEntityFactory.SetOnWarningLog([this](auto msg)
        {
            mOnWarningLog(msg);
        });
        ConfigureAssetManager();
        ConfigureSimulationSystem();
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

    void Engine::ConfigureSimulationSystem()
    {
        const auto onInfoLog{[this](std::string_view message) { mOnInfoLog(message); }};
        const auto onWarningLog{[this](std::string_view message) { mOnWarningLog(message); }};

        mPhysicsSystem.SetOnInfoLog(onInfoLog);
        mPhysicsSystem.SetOnWarningLog(onWarningLog);
        mAudioSystem.SetOnInfoLog(onInfoLog);
        mAudioSystem.SetOnWarningLog(onWarningLog);
        mSimulationSystem.SetOnInfoLog(onInfoLog);
        mSimulationSystem.SetOnWarningLog(onWarningLog);
    }

    void Engine::Render(Scene &scene, const Window &window)
    {
        mRenderer.Render(scene, window);
    }

    void Engine::AttachScene(Scene &scene, std::span<const MeshRequest> meshRequests)
    {
        mSimulationSystem.AttachScene(scene, meshRequests);
    }

    void Engine::DetachScene(Scene &scene)
    {
        mSimulationSystem.DetachScene(scene);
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
        return mSimulationSystem.RequestSimulationState(scene, state);
    }

    bool Engine::IsSceneReady(const Scene &scene) const
    {
        return mSimulationSystem.IsSceneReady(scene);
    }

    entt::entity Engine::SpawnPrimitive(Scene &scene, std::string_view name, MeshType type, const Transform &transform)
    {
        return mEntityFactory.SpawnPrimitive(scene, name, type, transform);
    }

    entt::entity Engine::SpawnMesh(Scene &scene, const std::filesystem::path &path, std::string_view name,
        const Transform &transform, std::optional<PhysicsCreationOptions> physics)
    {
        return mEntityFactory.SpawnMesh(scene, path, name, transform, physics);
    }

    void Engine::Update(Scene &scene, float deltaTime)
    {
        KAILUX_PROFILE_CPU_FRAME();
        KAILUX_PROFILE_CPU(CpuSection::EngineUpdate);

        mAssetManager.Update(scene);
        mSimulationSystem.Update(scene, deltaTime, std::exchange(mScrollDelta, glm::vec2{0.f}));
    }

    bool Engine::AddPhysicsToEntity(Scene& scene, entt::entity entity, PhysicsCreationOptions options)
    {
        return mEntityFactory.AddPhysicsToEntity(scene, entity, options);
    }

    void Engine::AddLightEntity(Scene& scene, LightType type)
    {
        mEntityFactory.AddLightEntity(scene, type);
    }

    void Engine::AddCameraEntity(Scene& scene, int width, int height)
    {
        mEntityFactory.AddCameraEntity(scene);
    }

    void Engine::AddAudioSourceEntity(Scene &scene)
    {
        mEntityFactory.AddAudioSourceEntity(scene);
    }

    bool Engine::AddAudioSourceToEntity(Scene &scene, entt::entity entity)
    {
        return mEntityFactory.AddAudioSourceToEntity(scene, entity);
    }

    void Engine::AddParticleEmitterEntity(Scene &scene, const ParticleEmitterSettings &settings)
    {
        mEntityFactory.AddParticleEmitterEntity(scene, settings);
    }

    bool Engine::AddParticleEmitterToEntity(Scene &scene, entt::entity entity, const ParticleEmitterSettings &settings)
    {
        return mEntityFactory.AddParticleEmitterToEntity(scene, entity, settings);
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
        mSimulationSystem.SetOnLoadSceneRequest(std::move(callback));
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
