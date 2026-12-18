#include "Camera.h"
#include "scene/Scene.h"
#include <glm/gtc/matrix_transform.hpp>

namespace kailux::camera
{
    CameraData build_camera_data(const Scene &scene, entt::entity entity, glm::ivec2 extent)
    {
        const auto& camera{scene.GetEntityRegistry().get<CameraComponent>(entity)};
        return {
            camera::get_projection(camera, extent.x, extent.y),
            camera::get_view(camera),
            {
                camera.position,
                camera.exposure
            }
        };
    }

    void update_movement(CameraComponent& component, InputSource source, float deltaTime)
    {
        if (!component.focused)
            return;
        
        component.right = glm::normalize(glm::cross(component.forward, component.up));

        float velocity = component.speed * deltaTime;
        if (source.IsKeyPressed(Key::W))
            component.position += component.forward * velocity;
        if (source.IsKeyPressed(Key::S))
            component.position -= component.forward * velocity;
        if (source.IsKeyPressed(Key::A))
            component.position -= component.right * velocity;
        if (source.IsKeyPressed(Key::D))
            component.position += component.right * velocity;

        if (source.IsKeyPressed(Key::Space))
            component.position += glm::vec3(0.f, 1.f, 0.f) * velocity;
        if (source.IsKeyPressed(Key::LeftControl))
            component.position -= glm::vec3(0.f, 1.f, 0.f) * velocity;
    }

    void update_look_at(CameraComponent& component, InputSource source, float deltaTime)
    {
        if (!component.focused)
            return;

        const auto mousePos{source.GetMousePos()};

        const auto xOffset{static_cast<float>(mousePos.x - component.lastMousePosX)};
        const auto yOffset{static_cast<float>(component.lastMousePosY - mousePos.y)};
    
        component.lastMousePosX = mousePos.x;
        component.lastMousePosY = mousePos.y;

        component.yaw += xOffset * component.sensitivity * deltaTime;
        component.pitch += yOffset * component.sensitivity * deltaTime;
        component.pitch = details::clamp_pitch(component.pitch);

        details::update_vectors(component);
    }

    void set_orientation(CameraComponent &component, float yaw, float pitch)
    {
        component.yaw = yaw;
        component.pitch = details::clamp_pitch(pitch);
        details::update_vectors(component);
    }

    glm::mat4 get_projection(const CameraComponent& component, int width, int height)
    {
        return glm::perspective(glm::radians(component.fov),
                                static_cast<float>(width) / static_cast<float>(height),
                                component.zNear,
                                component.zFar);
    }

    glm::mat4 get_view(const CameraComponent &component)
    {
        return glm::lookAt(component.position,
                           component.position + component.forward,
                           component.up
        );
    }

    std::array<glm::vec4, 6> get_frustum_planes(const glm::mat4 &proj, const glm::mat4 &view)
    {
        std::array<glm::vec4, 6> planes;
        auto m = glm::transpose(proj * view);

        planes[0] = m[3] + m[0];
        planes[1] = m[3] - m[0];
        planes[2] = m[3] + m[1];
        planes[3] = m[3] - m[1];
        planes[4] = m[2];
        planes[5] = m[3] - m[2];

        for (auto& plane : planes)
        {
            float length = glm::length(glm::vec3(plane));
            plane /= length;
        }

        return planes;
    }

    namespace details
    {
        void update_vectors(CameraComponent &component)
        {
            glm::vec3 front;
            front.x = std::cos(glm::radians(component.yaw)) * std::cos(glm::radians(component.pitch));
            front.y = std::sin(glm::radians(component.pitch));
            front.z = std::sin(glm::radians(component.yaw)) * std::cos(glm::radians(component.pitch));

            component.forward = glm::normalize(front);
            component.right = glm::normalize(glm::cross(component.forward, component.up));
        }

        float clamp_pitch(float pitch)
        {
            return std::clamp(pitch, -89.9f, 89.9f);
        }
    }
}
