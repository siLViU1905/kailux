#include "SimulationSystem.h"

#include <format>
#include <utility>

#include "Clock.h"
#include "assets/AssetManager.h"
#include "audio/AudioSystem.h"
#include "camera/CameraController.h"
#include "particles/ParticleSystem.h"
#include "physics/PhysicsSystem.h"
#include "scene/Scene.h"
#include "scene/SceneInstantiator.h"
#include "scripting/ScriptSystem.h"

namespace kailux
{
    SimulationSystem::SimulationSystem(
        AssetManager &assetManager,
        PhysicsSystem &physicsSystem,
        AudioSystem &audioSystem,
        ScriptSystem &scriptSystem,
        CameraController &cameraController,
        ParticleSystem &particleSystem
    )
        : mAssetManager(assetManager),
          mPhysicsSystem(physicsSystem),
          mAudioSystem(audioSystem),
          mScriptSystem(scriptSystem),
          mCameraController(cameraController),
          mParticleSystem(particleSystem),
          mOnInfoLog([](auto) {}),
          mOnWarningLog([](auto) {})
    {
        mPhysicsSystem.SetOnFixedStep([&scriptSystem](Scene &scene, float step)
        {
            scriptSystem.FixedUpdate(scene, step);
        });
    }

    bool SimulationSystem::RequestSceneLoad(const std::filesystem::path &path)
    {
        if (!mOnLoadSceneRequest || !mOnLoadSceneRequest(path))
            return false;

        mStartSimulationOnAttach = true;
        return true;
    }

    void SimulationSystem::AttachScene(Scene &scene, std::span<const MeshRequest> meshRequests)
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

    void SimulationSystem::DetachScene(Scene &scene)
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

    bool SimulationSystem::RequestSimulationState(Scene &scene, SimulationState state)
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

    bool SimulationSystem::IsSceneReady(const Scene &scene) const
    {
        return mAssetManager.GetLoadingState(scene).IsReady();
    }

    void SimulationSystem::StartSimulation(Scene &scene)
    {
        mSimulationStartRequestedAt.reset();
        scene.UpdateCameras();
        mPhysicsSystem.SetSimulationState(scene, SimulationState::Running);
        mAudioSystem.SetSimulationState(scene, SimulationState::Running);
        mScriptSystem.SetFixedStep(1.f / mPhysicsSystem.GetTickRate());
        mScriptSystem.SetSimulationState(scene, SimulationState::Running);
    }

    void SimulationSystem::TryStartPendingSimulation(Scene &scene)
    {
        if (!mSimulationStartRequestedAt || !IsSceneReady(scene))
            return;

        const auto requestedAt{*mSimulationStartRequestedAt};
        StartSimulation(scene);
        mOnInfoLog(std::format("Scene '{}' started simulation after {:.1f} ms",
                               scene.GetName(), clock::get_elapsed<float, TimeType::Milliseconds>(requestedAt)));
    }

    void SimulationSystem::Update(Scene &scene, float deltaTime, glm::vec2 scrollDelta)
    {
        TryStartPendingSimulation(scene);
        mScriptSystem.BeginFrame(deltaTime, mCameraController.GetScriptInput(scene), scrollDelta);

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

    void SimulationSystem::SetOnLoadSceneRequest(OnLoadSceneRequest &&callback)
    {
        mOnLoadSceneRequest = std::move(callback);
    }

    void SimulationSystem::SetOnInfoLog(OnLog &&callback)
    {
        mOnInfoLog = std::move(callback);
    }

    void SimulationSystem::SetOnWarningLog(OnLog &&callback)
    {
        mOnWarningLog = std::move(callback);
    }
}
