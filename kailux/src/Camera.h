#pragma once
#include "components/entt/CameraComponent.h"
#include "components/gpu/CameraData.h"
#include "window/InputSource.h"

namespace kailux
{
    class Scene;
}

namespace kailux::camera
{
    CameraData build_camera_data(const Scene &scene, entt::entity entity, glm::ivec2 extent);

    void update_movement(CameraComponent &component, InputSource source, float deltaTime);

    void update_look_at(CameraComponent &component, InputSource source, float deltaTime);

    void set_orientation(CameraComponent &component, float yaw, float pitch);

    glm::mat4 get_projection(const CameraComponent &component, int width, int height);

    glm::mat4 get_view(const CameraComponent &component);

    std::array<glm::vec4, 6> get_frustum_planes(const glm::mat4 &proj, const glm::mat4 &view);

    namespace details
    {
        void update_vectors(CameraComponent &component);

        float clamp_pitch(float pitch);
    }
}
