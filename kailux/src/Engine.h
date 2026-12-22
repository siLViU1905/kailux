#pragma once

#include <filesystem>
#include <functional>
#include <span>
#include <string_view>

#include <entt/entt.hpp>
#include <glm/glm.hpp>
#include <imgui.h>

#include "EngineSpecification.h"
#include "assets/AssetManager.h"
#include "audio/AudioRegistry.h"
#include "audio/AudioSystem.h"
#include "camera/CameraController.h"
#include "gizmo/GizmoRegistry.h"
#include "particles/ParticleSystem.h"
#include "physics/PhysicsRegistry.h"
#include "physics/PhysicsSystem.h"
#include "rendering/Renderer.h"
#include "scene/EntityFactory.h"
#include "scene/SceneInstantiator.h"
#include "scripting/ScriptSystem.h"
#include "simulation/SimulationSystem.h"
#include "window/Event.h"

namespace kailux
{
    class Context;
    class Scene;
    class ThreadDispatcher;
    class Window;

    class Engine
    {
    public:
        Engine(const Engine&) = delete;
        Engine& operator=(const Engine&) = delete;
        Engine(Engine&&) = delete;
        Engine& operator=(Engine&&) = delete;
        ~Engine();

        static Engine create(Window &window, EngineSpecification specification);

        void OnEvent(Scene &scene, const Event &event);
        void Update(Scene &scene, float deltaTime);
        void Render(Scene &scene, const Window &window);
        void WaitIdle() const;

        SceneLoadContext GetSceneLoadContext() const;
        void AttachScene(Scene &scene, std::span<const MeshRequest> meshRequests);
        void DetachScene(Scene &scene);
        bool RequestSceneLoad(const std::filesystem::path &path);
        bool RequestSimulationState(Scene &scene, SimulationState state);
        bool IsSceneReady(const Scene &scene) const;

        decltype(auto) GetEntityFactory(this auto&& self)
        {
            return (self.mEntityFactory);
        }

        decltype(auto) GetPhysicsSystem(this auto&& self)
        {
            return (self.mPhysicsSystem);
        }

        decltype(auto) GetAudioSystem(this auto&& self)
        {
            return (self.mAudioSystem);
        }

        void EmitParticles(const glm::vec3 &position, const ParticleBurst &burst);

        void SetThreadDispatcher(ThreadDispatcher &dispatcher);
        void QueuePrimitive(const Scene &scene, MeshType type);
        void ImportMesh(const Scene &scene, const std::filesystem::path &path);
        void UnregisterMesh(Scene &scene, entt::entity entity);
        void SetMaterialTexture(Scene &scene, entt::entity entity, TextureType type, const std::filesystem::path &path);
        ImTextureID GetMaterialTexturePreview(const Scene &scene, entt::entity entity, TextureType type);
        ImTextureID GetAssetBrowserDirectoryTextureId() const;
        ImTextureID GetAssetBrowserFileTextureId() const;

        CameraData GetCameraData(Scene &scene) const;
        void SetControlledCamera(entt::entity camera, InputSource source);
        void SetBuiltinCameraControl(bool enabled);
        void ToggleMouseLook(Scene &scene);

        const Context &GetContext() const;
        void SetRenderScale(float scale);
        void SetSceneViewExtent(glm::ivec2 extent);
        void SetSimulationViewExtent(glm::ivec2 extent);
        void SetSimulationViewActive(bool active);
        SimulationMsaa GetSimulationMsaa() const;
        void SetSimulationSamples(uint32_t samples);
        glm::ivec2  GetSceneViewExtent() const;
        ImTextureID GetSceneTextureId() const;
        ImTextureID GetSimulationTextureId() const;

        void SetSceneViewportMousePos(uint32_t x, uint32_t y);
        void SetSelectedEntity(uint32_t entity);
        uint32_t GetPickedEntity() const;
        VramStats GetVramStats() const;

        using OnImGuiRender = Renderer::OnImGuiRender;
        using OnLoadSceneRequest = SimulationSystem::OnLoadSceneRequest;
        using OnLog = std::move_only_function<void(std::string_view)>;
        void SetOnImGuiRender(OnImGuiRender &&callback);
        void SetOnLoadSceneRequest(OnLoadSceneRequest &&callback);
        void SetOnInfoLog(OnLog &&callback);
        void SetOnWarningLog(OnLog &&callback);

    private:
        Engine();
        Engine(Window &window, EngineSpecification specification);

        void CreateGizmoRegistry();
        void ConfigureLogging();
        void ConfigureAssetManager();

        Renderer     mRenderer;
        AssetManager mAssetManager;

        PhysicsRegistry mPhysicsRegistry;
        AudioRegistry   mAudioRegistry;
        GizmoRegistry   mGizmoRegistry;

        PhysicsSystem    mPhysicsSystem;
        AudioSystem      mAudioSystem;
        ScriptSystem     mScriptSystem;
        EntityFactory    mEntityFactory;
        CameraController mCameraController;
        ParticleSystem   mParticleSystem;
        SimulationSystem mSimulationSystem;

        glm::vec2 mScrollDelta{0.f};
        OnLog     mOnInfoLog;
        OnLog     mOnWarningLog;
    };
}
