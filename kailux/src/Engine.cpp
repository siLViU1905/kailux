#include "Engine.h"

#include <utility>
#include <variant>
#include <vector>

#include "Log.h"
#include "command/OneTimeCommand.h"
#include "profiling/Profiling.h"
#include "window/Window.h"

namespace kailux
{
    Engine::Engine()
        : mAssetManager(mRenderer),
          mPhysicsSystem(mPhysicsRegistry),
          mAudioSystem(mAudioRegistry),
          mEntityFactory(mAssetManager, mPhysicsSystem, mGizmoRegistry),
          mSimulationSystem(mAssetManager, mPhysicsSystem, mAudioSystem, mScriptSystem, mCameraController, mParticleSystem),
          mOnInfoLog([](auto message) { log::file.Info("{}", message); }),
          mOnWarningLog([](auto message) { log::file.Warning("{}", message); })
    {
    }

    Engine::Engine(Window &window, EngineSpecification specification) : Engine()
    {
        ConfigureLogging();
        mRenderer.Initialize(
            window, specification, mAssetManager.GetMeshRegistry(), mAssetManager.GetTextureRegistry(),
            mGizmoRegistry, mParticleSystem
        );

        mAssetManager.Initialize();
        mPhysicsRegistry = PhysicsRegistry::create();
        mAudioRegistry = AudioRegistry::create(specification.enableHrtf);
        CreateGizmoRegistry();

        mRenderer.CreateFrameResources(window, mAssetManager.GetTextureRegistry(), mParticleSystem);

        ConfigureAssetManager();
        mPhysicsSystem.SetTickRate(specification.physicsTickRate);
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

    void Engine::OnEvent(Scene &scene, const Event &event)
    {
        if (const auto *scrolled{std::get_if<MouseScrolled>(&event)})
            mScrollDelta += glm::vec2{
                static_cast<float>(scrolled->xOffset),
                static_cast<float>(scrolled->yOffset)
            };

        if (const auto *keyReleased{std::get_if<KeyReleased>(&event)})
            mCameraController.OnKeyReleased(scene, keyReleased->key);
    }

    void Engine::Update(Scene &scene, float deltaTime)
    {
        KAILUX_PROFILE_CPU_FRAME();
        KAILUX_PROFILE_CPU(CpuSection::EngineUpdate);

        mAssetManager.Update(scene);
        mSimulationSystem.Update(scene, deltaTime, std::exchange(mScrollDelta, glm::vec2{0.f}));
    }

    void Engine::Render(Scene &scene, const Window &window)
    {
        mRenderer.Render(scene, window);
    }

    void Engine::WaitIdle() const
    {
        mRenderer.WaitIdle();
    }

    SceneLoadContext Engine::GetSceneLoadContext() const
    {
        return {mGizmoRegistry.GetBuiltins()};
    }

    void Engine::AttachScene(Scene &scene, std::span<const MeshRequest> meshRequests)
    {
        mSimulationSystem.AttachScene(scene, meshRequests);
    }

    void Engine::DetachScene(Scene &scene)
    {
        mSimulationSystem.DetachScene(scene);
    }

    bool Engine::RequestSceneLoad(const std::filesystem::path &path)
    {
        return mSimulationSystem.RequestSceneLoad(path);
    }

    bool Engine::RequestSimulationState(Scene &scene, SimulationState state)
    {
        return mSimulationSystem.RequestSimulationState(scene, state);
    }

    bool Engine::IsSceneReady(const Scene &scene) const
    {
        return mSimulationSystem.IsSceneReady(scene);
    }

    void Engine::EmitParticles(const glm::vec3 &position, const ParticleBurst &burst)
    {
        mParticleSystem.QueueBurst(position, burst);
    }

    void Engine::SetThreadDispatcher(ThreadDispatcher &dispatcher)
    {
        mAssetManager.SetThreadDispatcher(dispatcher);
    }

    void Engine::QueuePrimitive(const Scene &scene, MeshType type)
    {
        if (type == MeshType::Unknown || type == MeshType::Loaded)
        {
            mOnWarningLog("QueuePrimitive only supports built-in primitive meshes");
            return;
        }

        MeshRequest request;
        request.record.type = type;
        mAssetManager.RequestMesh(scene, request);
    }

    void Engine::ImportMesh(const Scene &scene, const std::filesystem::path &path)
    {
        mAssetManager.ImportMesh(scene, path);
    }

    void Engine::UnregisterMesh(Scene &scene, entt::entity entity)
    {
        mAssetManager.UnregisterMesh(scene, entity);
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

    CameraData Engine::GetCameraData(Scene &scene) const
    {
        return mRenderer.GetCameraData(scene);
    }

    void Engine::SetControlledCamera(entt::entity camera, InputSource source)
    {
        mCameraController.SetControlledCamera(camera, source);
    }

    void Engine::SetBuiltinCameraControl(bool enabled)
    {
        mCameraController.SetBuiltinCameraControl(enabled);
    }

    void Engine::ToggleMouseLook(Scene &scene)
    {
        mCameraController.ToggleMouseLook(scene);
    }

    VramStats Engine::GetVramStats() const
    {
        return mRenderer.GetVramStats();
    }

    const Context &Engine::GetContext() const
    {
        return mRenderer.GetContext();
    }

    void Engine::SetRenderScale(float scale)
    {
        mRenderer.SetRenderScale(scale);
    }

    void Engine::SetSceneViewExtent(glm::ivec2 extent)
    {
        mRenderer.SetSceneViewExtent(extent);
    }

    void Engine::SetSimulationViewExtent(glm::ivec2 extent)
    {
        mRenderer.SetSimulationViewExtent(extent);
    }

    SimulationMsaa Engine::GetSimulationMsaa() const
    {
        return mRenderer.GetSimulationMsaa();
    }

    void Engine::SetSimulationSamples(uint32_t samples)
    {
        mRenderer.SetSimulationSamples(samples);
    }

    void Engine::SetSimulationViewActive(bool active)
    {
        mRenderer.SetSimulationViewActive(active);
    }

    glm::ivec2 Engine::GetSceneViewExtent() const
    {
        return mRenderer.GetSceneViewExtent();
    }

    ImTextureID Engine::GetSceneTextureId() const
    {
        return mRenderer.GetSceneTextureId();
    }

    ImTextureID Engine::GetSimulationTextureId() const
    {
        return mRenderer.GetSimulationTextureId();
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

    void Engine::SetOnImGuiRender(OnImGuiRender &&callback)
    {
        mRenderer.SetOnImGuiRender(std::move(callback));
    }

    void Engine::SetOnLoadSceneRequest(OnLoadSceneRequest &&callback)
    {
        mSimulationSystem.SetOnLoadSceneRequest(std::move(callback));
    }

    void Engine::SetOnInfoLog(OnLog &&callback)
    {
        mOnInfoLog = std::move(callback);
    }

    void Engine::SetOnWarningLog(OnLog &&callback)
    {
        mOnWarningLog = std::move(callback);
    }

    void Engine::CreateGizmoRegistry()
    {
        const auto &context{GetContext()};
        std::vector<Buffer> stagingBuffers;
        auto otc{OneTimeCommand::create(context)};
        mGizmoRegistry = GizmoRegistry::create(context, otc.GetCommandBuffer(), stagingBuffers);
        otc.Submit(context);
    }

    void Engine::ConfigureLogging()
    {
        const auto onInfoLog{[this](std::string_view message) { mOnInfoLog(message); }};
        const auto onWarningLog{[this](std::string_view message) { mOnWarningLog(message); }};

        mRenderer.SetOnWarningLog(onWarningLog);
        mEntityFactory.SetOnWarningLog(onWarningLog);

        mAssetManager.SetOnInfoLog(onInfoLog);
        mAssetManager.SetOnWarningLog(onWarningLog);
        mPhysicsSystem.SetOnInfoLog(onInfoLog);
        mPhysicsSystem.SetOnWarningLog(onWarningLog);
        mAudioSystem.SetOnInfoLog(onInfoLog);
        mAudioSystem.SetOnWarningLog(onWarningLog);
        mSimulationSystem.SetOnInfoLog(onInfoLog);
        mSimulationSystem.SetOnWarningLog(onWarningLog);
    }

    void Engine::ConfigureAssetManager()
    {
        mAssetManager.SetOnAttachPhysics([this](Scene &scene, entt::entity entity, const PhysicsRecord &record)
        {
            mEntityFactory.AddPhysicsToEntity(
                scene,
                entity,
                {record.type, record.canBecomeDynamic, record.mass, record.isSensor}
            );
        });
    }
}
