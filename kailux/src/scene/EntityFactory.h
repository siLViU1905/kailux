#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <string_view>

#include <entt/entt.hpp>

#include "Core.h"
#include "physics/PhysicsTypes.h"

namespace kailux
{
    class AssetManager;
    class GizmoRegistry;
    class PhysicsSystem;
    class Scene;
    struct ParticleEmitterSettings;

    class EntityFactory
    {
    public:
        EntityFactory(AssetManager &assetManager, PhysicsSystem &physicsSystem, const GizmoRegistry &gizmoRegistry);

        using OnLog = std::move_only_function<void(std::string_view)>;
        void SetOnWarningLog(OnLog &&callback);

        entt::entity SpawnPrimitive(Scene &scene, std::string_view name, MeshType type, const Transform &transform);
        entt::entity SpawnMesh(
            Scene &scene,
            const std::filesystem::path &path,
            std::string_view name,
            const Transform &transform,
            std::optional<PhysicsCreationOptions> physics
        );

        bool AddPhysicsToEntity(Scene &scene, entt::entity entity, PhysicsCreationOptions options);

        void AddLightEntity(Scene &scene, LightType type);
        void AddCameraEntity(Scene &scene);

        void AddAudioSourceEntity(Scene &scene);
        bool AddAudioSourceToEntity(Scene &scene, entt::entity entity);

        void AddParticleEmitterEntity(Scene &scene, const ParticleEmitterSettings &settings);
        bool AddParticleEmitterToEntity(Scene &scene, entt::entity entity, const ParticleEmitterSettings &settings);

    private:
        AssetManager        &mAssetManager;
        PhysicsSystem       &mPhysicsSystem;
        const GizmoRegistry &mGizmoRegistry;
        OnLog                mOnWarningLog;
    };
}
