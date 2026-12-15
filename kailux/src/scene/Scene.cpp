#include "Scene.h"

#include <utility>

#include "../components/entt/CameraComponent.h"
#include "../components/entt/MeshComponent.h"
#include "../components/entt/MaterialComponent.h"
#include "../components/entt/TagComponent.h"
#include "../components/entt/BuiltinCamera.h"
#include "../components/gpu/CameraData.h"
#include <nlohmann/json.hpp>

#include "../components/entt/HierarchyComponent.h"
#include "../components/entt/PhysicsComponent.h"
#include "components/entt/LocalTransform.h"
#include "components/entt/PhysicsControlComponent.h"
#include "components/entt/PhysicsInterpolation.h"
#include "components/entt/SceneSettings.h"
#include "components/entt/WorldTransform.h"
#include "profiling/Profiling.h"

namespace kailux
{
    Scene::Scene() = default;

    Scene::Scene(Scene &&other) noexcept : mId(std::exchange(other.mId, kInvalidSceneId)),
                                           mName(std::move(other.mName)),
                                           mSavePath(std::move(other.mSavePath)),
                                           mEntityRegistry(std::move(other.mEntityRegistry)),
                                           mSceneCameraEntity(other.mSceneCameraEntity),
                                           mSun(other.mSun),
                                           mSettingsEntity(other.mSettingsEntity),
                                           mMeshEntityNameCount(other.mMeshEntityNameCount),
                                           mLightEntityNameCount(other.mLightEntityNameCount),
                                           mCameraEntityNameCount(other.mCameraEntityNameCount),
                                           mAudioSourceEntityNameCount(other.mAudioSourceEntityNameCount),
                                           mParticleEmitterEntityNameCount(other.mParticleEmitterEntityNameCount)
    {
        other.mSceneCameraEntity = entt::null;
        other.mSun               = entt::null;
    }

    Scene &Scene::operator=(Scene &&other) noexcept
    {
        if (this != &other)
        {
            mId = std::exchange(other.mId, kInvalidSceneId);
            mName = std::move(other.mName);
            mSavePath = std::move(other.mSavePath);
            mEntityRegistry = std::move(other.mEntityRegistry);
            mSceneCameraEntity = other.mSceneCameraEntity;
            mSun = other.mSun;
            mSettingsEntity = other.mSettingsEntity;
            mMeshEntityNameCount = other.mMeshEntityNameCount;
            mLightEntityNameCount = other.mLightEntityNameCount;
            mCameraEntityNameCount = other.mCameraEntityNameCount;
            mAudioSourceEntityNameCount = other.mAudioSourceEntityNameCount;
            mParticleEmitterEntityNameCount = other.mParticleEmitterEntityNameCount;

            other.mSceneCameraEntity = entt::null;
            other.mSun               = entt::null;
        }
        return *this;
    }

    Scene Scene::create(SceneId id, std::string_view name)
    {
        Scene scene;
        scene.mId = id;
        scene.mName = name;
        scene.mSun = scene.CreateSunEntity({});
        scene.CreateSceneCamera();
        scene.CreateSceneSettings();
        return scene;
    }

    void Scene::Update()
    {
        KAILUX_PROFILE_CPU(CpuSection::SceneRegistry);
        UpdateTransforms();
    }

    Scene::CreateResult Scene::CreateCameraEntity(std::string_view name, const GizmoComponent &component, const glm::vec3 &position, bool isPrimary)
    {
        const auto cameraCount{GetEntityCount<CameraComponent>(entt::exclude<BuiltinCamera>)};
        if (cameraCount >= details::kMaxCameras)
            return std::unexpected{"The maximum number of cameras has been reached"};

        const auto entity{ CreateEntity(name)};
        SetLocalTransform(entity, {position});

        CameraComponent camera;
        camera.isPrimary = isPrimary;
        camera.position  = position;
        AttachCamera(entity, component, camera);

        if (isPrimary)
            SetPrimaryCamera(entity);

        return entity;
    }

    entt::entity Scene::CreateBuiltinCameraEntity(std::string_view name)
    {
        const auto entity{ CreateEntity(name)};
        AttachBuiltinCamera(entity);
        return entity;
    }

    Scene::CreateResult Scene::CreateMeshEntity(
        std::string_view name,
        const MeshComponent &component,
        MaterialHandle materialHandle,
        const Transform &transform,
        const MeshMaterialData &material,
        entt::entity parent
    )
    {
        if (mEntityRegistry.view<MeshComponent>().size() >= details::kMaxMeshes)
            return std::unexpected{"The maximum number of meshes has been reached"};

        const auto entity{ CreateEntity(name)};
        SetLocalTransform(entity, transform);

        if (!AttachMesh(entity, component, materialHandle, material))
        {
            DestroyEntity(entity);
            return std::unexpected{std::format("Cannot attach mesh component to {}", name)};
        }

        if (parent != entt::null)
            SetParent(entity, parent);

        return entity;
    }

    entt::entity Scene::CreateParentEntity(std::string_view name)
    {
        const auto entity{CreateEntity(name)};
        SetLocalTransform(entity, {});
        return entity;
    }

    Scene::CreateResult Scene::CreatePointLightEntity(std::string_view name, const GizmoComponent &component,
                                                      const glm::vec3& position)
    {
        if (mEntityRegistry.view<PointLightData>().size() >= details::kMaxPointLights)
            return std::unexpected{"The maximum number of point lights has been reached"};
        const auto entity{ CreateEntity(name)};

        AttachPointLight(entity, component, {});
        SetLocalTransform(entity, {position});
        mEntityRegistry.emplace<HierarchyComponent>(entity);

        return entity;
    }

    std::array<entt::entity, details::kMaxPointLights> Scene::GetPointLightEntities() const
    {
        std::array<entt::entity, details::kMaxPointLights> entities{};
        entities.fill(entt::null);

        const auto view{mEntityRegistry.view<PointLightData, WorldTransform>()};
        uint32_t index{};
        for (const auto entity : view)
        {
            if (index >= entities.size())
                break;

            entities[index++] = entity;
        }

        return entities;
    }

    Scene::CreateResult Scene::CreateAudioSourceEntity(std::string_view name, const GizmoComponent &component,
        const glm::vec3 &position)
    {
        const auto entity{CreateEntity(name)};

        AttachAudioSource(entity, component, {});
        SetLocalTransform(entity, {position});
        mEntityRegistry.emplace<HierarchyComponent>(entity);

        return entity;
    }

    Scene::CreateResult Scene::CreateParticleEmitterEntity(std::string_view name, const GizmoComponent &component,
        const glm::vec3 &position, const ParticleEmitterSettings &settings)
    {
        const auto entity{CreateEntity(name)};

        AttachParticleEmitter(entity, component, settings);
        SetLocalTransform(entity, {position});
        mEntityRegistry.emplace<HierarchyComponent>(entity);

        return entity;
    }

    entt::registry &Scene::GetEntityRegistry()
    {
        return mEntityRegistry;
    }

    const entt::registry &Scene::GetEntityRegistry() const
    {
        return mEntityRegistry;
    }

    entt::entity Scene::GetSceneCamera() const
    {
        return mSceneCameraEntity;
    }

    void Scene::SetPrimaryCamera(entt::entity entity)
    {
        for (const auto other : mEntityRegistry.view<CameraComponent>(entt::exclude<BuiltinCamera>))
            mEntityRegistry.get<CameraComponent>(other).isPrimary = (other == entity);
    }

    entt::entity Scene::GetPrimaryCamera() const
    {
        const auto view{mEntityRegistry.view<CameraComponent>(entt::exclude<BuiltinCamera>)};
        entt::entity fallback{entt::null};
        for (const auto entity : view)
        {
            if (view.get<CameraComponent>(entity).isPrimary)
                return entity;
            if (fallback == entt::null)
                fallback = entity;
        }
        return fallback;
    }

    entt::entity Scene::GetNextCamera(entt::entity currentCamera) const
    {
        const auto view{mEntityRegistry.view<CameraComponent>(entt::exclude<BuiltinCamera>)};

        entt::entity first{entt::null};
        bool reachedCurrent{};

        for (const auto entity : view)
        {
            if (first == entt::null)
                first = entity;

            if (reachedCurrent)
                return entity;

            if (entity == currentCamera)
                reachedCurrent = true;
        }

        return first == entt::null ? currentCamera : first;
    }

    void Scene::SetMainCamera(entt::entity camera)
    {
        mSceneCameraEntity = camera;
    }

    entt::entity Scene::GetSun() const
    {
        return mSun;
    }

    GraphicsSettings &Scene::GetGraphicsSettings()
    {
        return mEntityRegistry.get<SceneSettings>(mSettingsEntity).graphics;
    }

    const GraphicsSettings &Scene::GetGraphicsSettings() const
    {
        return mEntityRegistry.get<SceneSettings>(mSettingsEntity).graphics;
    }

    entt::entity Scene::GetSettingsEntity() const
    {
        return mSettingsEntity;
    }

    SceneData Scene::GetData() const
    {
        const auto &fog{GetGraphicsSettings().fog};
        const bool applyFog{fog.enabled && fog.endDistance > fog.startDistance};
        return {
            .lights = GetLightData(),
            .fogColorAndStrength = {fog.color, applyFog ? fog.strength : 0.f},
            .fogDistances = {fog.startDistance, fog.endDistance, 0.f, 0.f}
        };
    }

    LightsData Scene::GetLightData() const
    {
        LightsData data;
        data.directional = mEntityRegistry.get<SunData>(mSun);
        auto view = mEntityRegistry.view<PointLightData, WorldTransform>();
        uint32_t index = 0;
        for (auto entity : view)
        {
            auto light = view.get<PointLightData>(entity);
            const auto pos{view.get<WorldTransform>(entity).GetPosition()};
            light.positionAndIntensity = glm::vec4(pos, light.positionAndIntensity.w);
            data.pointLights[index++] = light;
        }
        data.pointLightCount = index;
        return data;
    }

    std::string_view Scene::GetName() const
    {
        return mName;
    }

    SceneId Scene::GetId() const
    {
        return mId;
    }

    std::string Scene::GetMeshEntityName()
    {
        return std::format("Mesh{}", mMeshEntityNameCount++);
    }

    std::string Scene::GetLightEntityName()
    {
        return std::format("Light{}", mLightEntityNameCount++);
    }

    std::string Scene::GetCameraEntityName()
    {
        return std::format("Camera{}", mCameraEntityNameCount++);
    }

    std::string Scene::GetAudioSourceEntityName()
    {
        return std::format("AudioSource{}", mAudioSourceEntityNameCount++);
    }

    std::string Scene::GetParticleEmitterEntityName()
    {
        return std::format("ParticleEmitter{}", mParticleEmitterEntityNameCount++);
    }

    void Scene::SetSavePath(const std::filesystem::path &path)
    {
        mSavePath = path;
    }

    const std::filesystem::path & Scene::GetSavePath() const
    {
        return mSavePath;
    }

    void Scene::SetMeta(const SceneMeta &meta)
    {
        mName                  = meta.name;
        mSavePath              = meta.savePath;
        mMeshEntityNameCount   = meta.meshNameCount;
        mLightEntityNameCount  = meta.lightNameCount;
        mCameraEntityNameCount = meta.cameraNameCount;
        mAudioSourceEntityNameCount     = meta.audioSourceNameCount;
        mParticleEmitterEntityNameCount = meta.particleEmitterNameCount;
    }

    SceneMeta Scene::GetMeta() const
    {
        return {
            mName,
            mSavePath,
            mMeshEntityNameCount,
            mLightEntityNameCount,
            mCameraEntityNameCount,
            mAudioSourceEntityNameCount,
            mParticleEmitterEntityNameCount
        };
    }

    bool Scene::AttachMesh(entt::entity entity, const MeshComponent &component, MaterialHandle materialHandle,
                           const MeshMaterialData &material)
    {
        if (!mEntityRegistry.valid(entity))
            return false;
        if (!mEntityRegistry.all_of<MeshComponent>(entity) &&
            mEntityRegistry.view<MeshComponent>().size() >= details::kMaxMeshes)
            return false;

        mEntityRegistry.emplace_or_replace<MeshComponent>(entity, component);
        mEntityRegistry.emplace_or_replace<MaterialComponent>(entity, materialHandle);
        mEntityRegistry.emplace_or_replace<MeshMaterialData>(entity, material);
        return true;

    }

    bool Scene::AttachMeshSource(entt::entity entity, const MeshSourceComponent &source)
    {
        if (mEntityRegistry.valid(entity))
        {
            mEntityRegistry.emplace_or_replace<MeshSourceComponent>(entity, source);
            return true;
        }
        return false;
    }

    bool Scene::AttachPointLight(entt::entity entity, const GizmoComponent &component, const PointLightRecord &light)
    {
        if (!mEntityRegistry.valid(entity))
            return false;
        if (!mEntityRegistry.all_of<PointLightData>(entity) &&
            mEntityRegistry.view<PointLightData>().size() >= details::kMaxPointLights)
            return false;

        mEntityRegistry.emplace_or_replace<GizmoComponent>(entity, component);

        auto &data = mEntityRegistry.emplace_or_replace<PointLightData>(entity);
        data.positionAndIntensity.w = light.intensity;
        data.range.x                = light.range;
        data.colorAndEnabled        = light.colorAndEnabled;
        return true;
    }

    void Scene::AttachPhysics(entt::entity entity, PhysicsComponent component)
    {
        if (mEntityRegistry.valid(entity))
        {
            mEntityRegistry.emplace_or_replace<PhysicsComponent>(entity, component);
            mEntityRegistry.emplace_or_replace<PhysicsControlComponent>(entity);

            const auto world{Transform::from_matrix(mEntityRegistry.get<WorldTransform>(entity).model)};
            mEntityRegistry.emplace_or_replace<PhysicsInterpolation>(
                entity,
                world.position,
                world.position,
                world.rotation,
                world.rotation
            );
        }
    }

    void Scene::AttachCamera(entt::entity entity, const GizmoComponent &component, const CameraComponent &camera)
    {
        if (!mEntityRegistry.valid(entity))
            return;

        mEntityRegistry.emplace_or_replace<GizmoComponent>(entity, component);
        mEntityRegistry.emplace_or_replace<CameraComponent>(entity, camera);
    }

    void Scene::AttachBuiltinCamera(entt::entity entity)
    {
        if (!mEntityRegistry.valid(entity))
            return;

        mEntityRegistry.emplace_or_replace<CameraComponent>(entity);
        mEntityRegistry.emplace_or_replace<BuiltinCamera>(entity);
    }

    bool Scene::AttachAudioSource(entt::entity entity, const GizmoComponent &component,
        const AudioSourceComponent &audio)
    {
        if (!mEntityRegistry.valid(entity)
            || mEntityRegistry.any_of<AudioSourceComponent, BuiltinCamera>(entity))
            return false;

        if (!mEntityRegistry.all_of<GizmoComponent>(entity))
            mEntityRegistry.emplace<GizmoComponent>(entity, component);

        mEntityRegistry.emplace<AudioSourceComponent>(entity, audio);
        return true;
    }

    void Scene::DetachAudioSource(entt::entity entity)
    {
        if (!mEntityRegistry.valid(entity))
            return;

        mEntityRegistry.remove<AudioSourceComponent>(entity);
        if (!mEntityRegistry.any_of<PointLightData, CameraComponent, ParticleEmitterComponent>(entity))
            mEntityRegistry.remove<GizmoComponent>(entity);
    }

    bool Scene::AttachParticleEmitter(entt::entity entity, const GizmoComponent &component,
        const ParticleEmitterSettings &settings)
    {
        if (!mEntityRegistry.valid(entity)
            || mEntityRegistry.any_of<ParticleEmitterComponent, BuiltinCamera>(entity))
            return false;

        if (!mEntityRegistry.all_of<GizmoComponent>(entity))
            mEntityRegistry.emplace<GizmoComponent>(entity, component);

        mEntityRegistry.emplace<ParticleEmitterComponent>(entity, settings);
        return true;
    }

    void Scene::DetachParticleEmitter(entt::entity entity)
    {
        if (!mEntityRegistry.valid(entity))
            return;

        mEntityRegistry.remove<ParticleEmitterComponent>(entity);
        if (!mEntityRegistry.any_of<PointLightData, CameraComponent, AudioSourceComponent>(entity))
            mEntityRegistry.remove<GizmoComponent>(entity);
    }

    glm::mat4 Scene::GetParentWorldMatrix(entt::entity entity) const
    {
        const auto *hierarchy{mEntityRegistry.try_get<HierarchyComponent>(entity)};
        if (!hierarchy || hierarchy->parent == entt::null)
            return {1.f};
        const auto *parentWorld{mEntityRegistry.try_get<WorldTransform>(hierarchy->parent)};
        return parentWorld ? parentWorld->model : glm::mat4{1.f};
    }

    void Scene::SetLocalTransform(entt::entity entity, const Transform &transform)
    {
        if (!mEntityRegistry.valid(entity))
            return;
        mEntityRegistry.emplace_or_replace<LocalTransform>(entity, transform);
        mEntityRegistry.emplace_or_replace<WorldTransform>(entity,
                                                           GetParentWorldMatrix(entity) * transform.GetModelMatrix());
    }

    void Scene::SetWorldTransform(entt::entity entity, const glm::mat4 &world)
    {
        if (!mEntityRegistry.valid(entity))
            return;
        SetLocalTransform(entity, Transform::from_matrix(
                              glm::inverse(GetParentWorldMatrix(entity))
                              * world
                          )
        );
    }

    void Scene::SetParent(entt::entity child, entt::entity parent)
    {
        if (child == parent || !mEntityRegistry.valid(child))
            return;

        DetachFromParent(child);
        if (parent == entt::null || !mEntityRegistry.valid(parent))
            return;

        mEntityRegistry.get_or_emplace<HierarchyComponent>(child).parent = parent;
        mEntityRegistry.get_or_emplace<HierarchyComponent>(parent).children.push_back(child);
    }
    void Scene::DetachFromParent(entt::entity child)
    {
        auto *hierarchy = mEntityRegistry.try_get<HierarchyComponent>(child);
        if (!hierarchy || hierarchy->parent == entt::null)
            return;

        if (auto *old = mEntityRegistry.try_get<HierarchyComponent>(hierarchy->parent))
            std::erase(old->children, child);

        hierarchy->parent = entt::null;
    }

    void Scene::DestroyEntity(entt::entity entity)
    {
        if (!mEntityRegistry.valid(entity))
            return;

        if (const auto *hierarchy = mEntityRegistry.try_get<HierarchyComponent>(entity))
        {
            auto children = hierarchy->children;
            for (auto child : children)
                DestroyEntity(child);
        }

        DetachFromParent(entity);
        mEntityRegistry.destroy(entity);
    }

    entt::entity Scene::CreateEntity(std::string_view name)
    {
        auto entity = mEntityRegistry.create();
        mEntityRegistry.emplace<TagComponent>(entity, std::string(name));
        return entity;
    }

    entt::entity Scene::FindEntity(std::string_view name)
    {
        for (const auto entity : mEntityRegistry.view<TagComponent>())
            if (mEntityRegistry.get<TagComponent>(entity).name == name)
                return entity;
        return entt::null;
    }

    entt::entity Scene::CreateSunEntity(const SunData &data)
    {
        auto entity = CreateEntity(kSunName);
        mEntityRegistry.emplace<SunData>(
            entity,
            data
        );
        return entity;
    }

    void Scene::CreateSceneCamera()
    {
        mSceneCameraEntity = CreateBuiltinCameraEntity("SceneCamera");
    }

    void Scene::CreateSceneSettings()
    {
        mSettingsEntity = mEntityRegistry.create();
        mEntityRegistry.emplace<SceneSettings>(mSettingsEntity);
    }

    void Scene::UpdateTransforms()
    {
        const auto walk = [this](this auto &&self, entt::entity entity, const glm::mat4 &parentWorld)-> void
        {
            auto world{parentWorld};

            if (const auto *local{mEntityRegistry.try_get<LocalTransform>(entity)})
            {
                world = parentWorld * local->GetModelMatrix();
                mEntityRegistry.get<WorldTransform>(entity).model = world;
            }

            if (const auto *hierarchy = mEntityRegistry.try_get<HierarchyComponent>(entity))
                for (auto child: hierarchy->children)
                    self(child, world);
        };

        for (const auto entity : mEntityRegistry.view<LocalTransform>())
        {
            const auto* hierarchy{mEntityRegistry.try_get<HierarchyComponent>(entity)};
            if (!hierarchy || hierarchy->parent == entt::null)
                walk(entity, {1.f});
        }
    }

    void Scene::UpdateCameras(entt::entity controlled)
    {
        for (auto [entity, camera, world] : mEntityRegistry.view<CameraComponent, WorldTransform>(entt::exclude<BuiltinCamera>).each())
        {
            if (entity == controlled)
                continue;

            camera.position = world.GetPosition();
        }
    }

    void Scene::SyncCameraTransform(entt::entity entity)
    {
        if (!mEntityRegistry.valid(entity))
            return;

        const auto *camera{mEntityRegistry.try_get<CameraComponent>(entity)};
        const auto *local{mEntityRegistry.try_get<LocalTransform>(entity)};
        if (!camera || !local)
            return;

        Transform updated{*local};
        updated.position = glm::vec3{glm::inverse(GetParentWorldMatrix(entity)) * glm::vec4(camera->position, 1.f)};
        SetLocalTransform(entity, updated);
    }
}
