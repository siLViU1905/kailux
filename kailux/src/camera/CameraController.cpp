#include "CameraController.h"

#include "Camera.h"
#include "profiling/Profiling.h"
#include "scene/Scene.h"

namespace kailux
{
    void CameraController::SetControlledCamera(entt::entity camera, InputSource source)
    {
        if (mControlledCamera == camera && mInputSource == source)
            return;

        ReleaseMouseLook();
        mControlledCamera = camera;
        mInputSource = source;
    }

    void CameraController::ToggleMouseLook(Scene &scene)
    {
        if (!mInputSource.Valid() || !mBuiltinCameraControl)
            return;

        mMouseLookActive = !mMouseLookActive;
        mInputSource.SetCursorMode(mMouseLookActive ? CursorMode::Disabled : CursorMode::Normal);

        if (mMouseLookActive)
            if (auto* camera = scene.GetEntityRegistry().try_get<CameraComponent>(mControlledCamera))
            {
                const auto mousePos{mInputSource.GetMousePos()};
                camera->lastMousePosX = mousePos.x;
                camera->lastMousePosY = mousePos.y;
            }
    }

    void CameraController::OnKeyReleased(Scene &scene, Key key)
    {
        if (key == Key::Escape && mMouseLookActive)
            ToggleMouseLook(scene);
        else if (key == Key::Tab)
            scene.SetPrimaryCamera(scene.GetNextCamera(scene.GetPrimaryCamera()));
    }

    void CameraController::Update(Scene &scene, float deltaTime)
    {
        KAILUX_PROFILE_CPU(CpuSection::CameraControl);
        if (!mInputSource.Valid() || !mBuiltinCameraControl)
        {
            scene.UpdateCameras();
            return;
        }

        const auto controlled{
            mControlledCamera == entt::null ?
            scene.GetSceneCamera() :
            mControlledCamera
        };

        auto& registry{scene.GetEntityRegistry()};
        if (registry.valid(controlled))
            if (auto* camera{registry.try_get<CameraComponent>(controlled)})
            {
                camera->focused = mMouseLookActive;
                camera::update_movement(*camera, mInputSource, deltaTime);
                camera::update_look_at(*camera, mInputSource, deltaTime);
                scene.SyncCameraTransform(controlled);
            }

        scene.UpdateCameras(controlled);
    }

    void CameraController::SetBuiltinCameraControl(bool enabled)
    {
        if (!enabled)
            ReleaseMouseLook();

        mBuiltinCameraControl = enabled;
    }

    bool CameraController::GetBuiltinCameraControl() const
    {
        return mBuiltinCameraControl;
    }

    InputSource CameraController::GetScriptInput(const Scene &scene) const
    {
        if (mControlledCamera == entt::null || mControlledCamera == scene.GetSceneCamera() || mMouseLookActive)
            return {};

        return mInputSource;
    }

    void CameraController::ReleaseMouseLook()
    {
        if (mMouseLookActive && mInputSource.Valid())
            mInputSource.SetCursorMode(CursorMode::Normal);

        mMouseLookActive = false;
    }
}
