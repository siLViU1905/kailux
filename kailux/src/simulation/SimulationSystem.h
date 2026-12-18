#pragma once

#include <chrono>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string_view>

#include <glm/vec2.hpp>

#include "Core.h"

namespace kailux
{
    class AssetManager;
    class AudioSystem;
    class CameraController;
    class ParticleSystem;
    class PhysicsSystem;
    class Scene;
    class ScriptSystem;
    struct MeshRequest;

    class SimulationSystem
    {
    public:
        SimulationSystem(
            AssetManager &assetManager,
            PhysicsSystem &physicsSystem,
            AudioSystem &audioSystem,
            ScriptSystem &scriptSystem,
            CameraController &cameraController,
            ParticleSystem &particleSystem
        );

        void AttachScene(Scene &scene, std::span<const MeshRequest> meshRequests);
        void DetachScene(Scene &scene);
        bool RequestSceneLoad(const std::filesystem::path &path);

        bool RequestSimulationState(Scene &scene, SimulationState state);
        bool IsSceneReady(const Scene &scene) const;
        void Update(Scene &scene, float deltaTime, glm::vec2 scrollDelta);

        using OnLoadSceneRequest = std::move_only_function<bool(const std::filesystem::path&)>;
        void SetOnLoadSceneRequest(OnLoadSceneRequest &&callback);

        using OnLog = std::move_only_function<void(std::string_view)>;
        void SetOnInfoLog(OnLog &&callback);
        void SetOnWarningLog(OnLog &&callback);

    private:
        void StartSimulation(Scene &scene);
        void TryStartPendingSimulation(Scene &scene);

        AssetManager     &mAssetManager;
        PhysicsSystem    &mPhysicsSystem;
        AudioSystem      &mAudioSystem;
        ScriptSystem     &mScriptSystem;
        CameraController &mCameraController;
        ParticleSystem   &mParticleSystem;

        std::optional<std::chrono::steady_clock::time_point> mSimulationStartRequestedAt;
        bool mStartSimulationOnAttach{};

        OnLoadSceneRequest mOnLoadSceneRequest;
        OnLog              mOnInfoLog;
        OnLog              mOnWarningLog;
    };
}
