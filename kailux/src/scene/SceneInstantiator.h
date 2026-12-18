#pragma once
#include <expected>
#include <optional>
#include <string>
#include <vector>

#include <entt/entt.hpp>

#include "SceneDocument.h"
#include "gizmo/GizmoRegistry.h"

namespace kailux
{
    class Scene;

    struct SceneLoadContext
    {
        GizmoRegistry::BuiltinGizmos gizmos;
    };

    struct MeshRequest
    {
        entt::entity                   target{entt::null};
        std::string                    name;
        MeshRecord                     record;
        Transform                      transform;
        MeshMaterialData               material;
        std::optional<PhysicsRecord>   physics;
    };

    namespace scene_instantiator
    {
        using Error = std::string;
        std::expected<std::vector<MeshRequest>, Error> apply(
            Scene &scene, const SceneDocument &document, const SceneLoadContext &context
        );

        uint32_t apply_script_params(Scene& scene, const SceneDocument& document);
    }
}
