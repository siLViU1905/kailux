#pragma once

#include <entt/entt.hpp>
#include <glm/glm.hpp>

#include "window/InputSource.h"

namespace kailux
{
    class Scene;

    class CameraController
    {
    public:
        void SetControlledCamera(entt::entity camera, InputSource source);
        void ToggleMouseLook(Scene &scene);
        void OnKeyReleased(Scene &scene, Key key);
        void Update(Scene &scene, float deltaTime);

        void SetBuiltinCameraControl(bool enabled);
        bool GetBuiltinCameraControl() const;

        InputSource GetScriptInput(const Scene &scene) const;

    private:
        void ReleaseMouseLook();

        entt::entity mControlledCamera{entt::null};
        InputSource  mInputSource;
        bool         mMouseLookActive{};
        bool         mBuiltinCameraControl{true};
    };
}
