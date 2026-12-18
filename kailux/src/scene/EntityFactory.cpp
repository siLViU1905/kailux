#include "EntityFactory.h"

#include <format>
#include <string>
#include <utility>

#include "Scene.h"
#include "SceneInstantiator.h"
#include "assets/AssetManager.h"
#include "assets/AssetUtils.h"
#include "components/entt/GizmoComponent.h"
#include "components/entt/MeshComponent.h"
#include "components/gpu/MeshMaterialData.h"
#include "gizmo/GizmoRegistry.h"
#include "mesh/MeshGeometry.h"
#include "physics/PhysicsSystem.h"

namespace kailux
{
    namespace
    {
        GizmoComponent make_gizmo(GizmoHandle handle)
        {
            return {handle, 0.5f, glm::vec4{1.f}};
        }
    }

    EntityFactory::EntityFactory(AssetManager &assetManager, PhysicsSystem &physicsSystem, const GizmoRegistry &gizmoRegistry)
        : mAssetManager(assetManager),
          mPhysicsSystem(physicsSystem),
          mGizmoRegistry(gizmoRegistry),
          mOnWarningLog([](auto) {})
    {
    }

    void EntityFactory::SetOnWarningLog(OnLog &&callback)
    {
        mOnWarningLog = std::move(callback);
    }

    entt::entity EntityFactory::SpawnPrimitive(Scene &scene, std::string_view name, MeshType type, const Transform &transform)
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

    entt::entity EntityFactory::SpawnMesh(
        Scene &scene,
        const std::filesystem::path &path,
        std::string_view name,
        const Transform &transform,
        std::optional<PhysicsCreationOptions> physics
    )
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

    bool EntityFactory::AddPhysicsToEntity(Scene &scene, entt::entity entity, PhysicsCreationOptions options)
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

    void EntityFactory::AddLightEntity(Scene &scene, LightType type)
    {
        if (type != LightType::Point)
            return;

        const auto gizmo{make_gizmo(mGizmoRegistry.GetBuiltins().pointLight)};
        if (const auto light{scene.CreatePointLightEntity(scene.GetLightEntityName(), gizmo, {})}; !light)
            mOnWarningLog(light.error());
    }

    void EntityFactory::AddCameraEntity(Scene &scene)
    {
        const auto gizmo{make_gizmo(mGizmoRegistry.GetBuiltins().camera)};
        if (const auto camera{scene.CreateCameraEntity(scene.GetCameraEntityName(), gizmo, {}, false)}; !camera)
            mOnWarningLog(camera.error());
    }

    void EntityFactory::AddAudioSourceEntity(Scene &scene)
    {
        const auto gizmo{make_gizmo(mGizmoRegistry.GetBuiltins().audioSource)};
        if (const auto source{scene.CreateAudioSourceEntity(scene.GetAudioSourceEntityName(), gizmo, {})}; !source)
            mOnWarningLog(source.error());
    }

    bool EntityFactory::AddAudioSourceToEntity(Scene &scene, entt::entity entity)
    {
        const auto gizmo{make_gizmo(mGizmoRegistry.GetBuiltins().audioSource)};
        return scene.AttachAudioSource(entity, gizmo, {});
    }

    void EntityFactory::AddParticleEmitterEntity(Scene &scene, const ParticleEmitterSettings &settings)
    {
        const auto gizmo{make_gizmo(mGizmoRegistry.GetBuiltins().particleEmitter)};
        const auto emitter{scene.CreateParticleEmitterEntity(scene.GetParticleEmitterEntityName(), gizmo, {}, settings)};
        if (!emitter)
            mOnWarningLog(emitter.error());
    }

    bool EntityFactory::AddParticleEmitterToEntity(Scene &scene, entt::entity entity, const ParticleEmitterSettings &settings)
    {
        const auto gizmo{make_gizmo(mGizmoRegistry.GetBuiltins().particleEmitter)};
        return scene.AttachParticleEmitter(entity, gizmo, settings);
    }
}
