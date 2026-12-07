#include "ViewportPanel.h"

#include "EditorTheme.h"
#include <ImGuizmo.h>
#include <glm/gtc/type_ptr.hpp>

#include "components/entt/WorldTransform.h"

namespace kailux
{
    ViewportPanel::ViewportPanel() : mSceneTextureId(0), mSimulationState(SimulationState::Paused)
    {
    }

    ViewportPanel::ViewportPanel(std::string_view name) : Panel(name, {}), mSceneTextureId(0), mSimulationState(SimulationState::Paused)
    {
    }

    void ViewportPanel::Render(Scene &scene)
    {
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));

        const bool wasOpen{mOpen};
        const bool visible{ImGui::Begin(mName.c_str(), &mOpen)};
        if (wasOpen && !mOpen)
        {
            ImGui::End();
            ImGui::PopStyleVar();
            Close();
            return;
        }

        mFocused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
        mPlatformWindow = static_cast<GLFWwindow*>(ImGui::GetWindowViewport()->PlatformHandle);

        if (visible)
        {
            auto viewportMinRegion = ImGui::GetWindowContentRegionMin();
            auto viewportOffset = ImGui::GetWindowPos();

            ImVec2 minBound = {viewportMinRegion.x + viewportOffset.x, viewportMinRegion.y + viewportOffset.y};
            auto viewportSize = ImGui::GetContentRegionAvail();

            ImGui::Image(mSceneTextureId, viewportSize);

            const bool hovered{ImGui::IsItemHovered()};

            ImGuizmo::SetDrawlist();
            ImGuizmo::SetRect(minBound.x, minBound.y, viewportSize.x, viewportSize.y);

            RenderViewGizmo(scene, minBound, viewportSize);

            const bool viewGizmoActive{
                ImGuizmo::IsViewManipulateHovered()
                || ImGuizmo::IsUsingViewManipulate()
            };

            const bool overSimulationControl{RenderSimulationIndicator(minBound, viewportSize)};
            if (hovered && !viewGizmoActive && !overSimulationControl)
            {
                mMousePos = compute_relative_mouse_pos(minBound, viewportSize, mSceneTextureExtent);
                if (ImGui::IsMouseClicked(ImGuiMouseButton_Left))
                    mOnClick();
                else if (ImGui::IsMouseClicked(ImGuiMouseButton_Right))
                    mToggleMouseLook = true;
            }

            if (!ImGuizmo::IsUsingViewManipulate())
                UpdateEditorCamera(scene, hovered && !overSimulationControl);
        }
        ImGui::End();
        ImGui::PopStyleVar();
    }

    void ViewportPanel::SetSceneTexture(ImTextureID id, glm::ivec2 extent)
    {
        mSceneTextureId = id;
        mSceneTextureExtent = extent;
    }

    void ViewportPanel::SetSelectedEntity(entt::entity entity)
    {
        mSelectedEntity = entity;
    }

    ViewportPanel::MousePosition ViewportPanel::GetScaledMousePos() const
    {
        return mMousePos;
    }

    void ViewportPanel::SetOnClick(OnClick &&callback)
    {
        mOnClick = std::move(callback);
    }

    SimulationState ViewportPanel::GetSimulationState() const
    {
        return mSimulationState;
    }

    void ViewportPanel::RequestSimulationState(SimulationState state)
    {
        if (mSimulationState == state)
            return;

        if (state == SimulationState::Running)
        {
            if (!mOnSimulationStart || !mOnSimulationStart())
                return;
        }
        else if (mOnSimulationPause)
            mOnSimulationPause();

        mSimulationState = state;
    }

    void ViewportPanel::SetOnSimulationStart(OnSimulationStart &&callback)
    {
        mOnSimulationStart = std::move(callback);
    }

    void ViewportPanel::SetOnSimulationPause(OnSimulationPause &&callback)
    {
        mOnSimulationPause = std::move(callback);
    }

    ViewportPanel::MousePosition ViewportPanel::compute_relative_mouse_pos(ImVec2 minBound, ImVec2 viewportSize, glm::ivec2 textureExtent)
    {
        const auto globalPos{ImGui::GetMousePos()};

        const float relX{globalPos.x - minBound.x};
        const float relY{globalPos.y - minBound.y};

        if (viewportSize.x <= 0.f || viewportSize.y <= 0.f)
            return {};

        const float u{std::clamp(relX / viewportSize.x, 0.f, 1.f)};
        const float v{std::clamp(relY / viewportSize.y, 0.f, 1.f)};

        return {
            static_cast<uint32_t>(u * static_cast<float>(textureExtent.x)),
            static_cast<uint32_t>(v * static_cast<float>(textureExtent.y))
        };
    }

    bool ViewportPanel::RenderSimulationIndicator(ImVec2 minBound, ImVec2 viewportSize)
    {
        const bool running{mSimulationState == SimulationState::Running};
        const char* label{running ? "Pause" : "Play"};
        const auto textSize{ImGui::CalcTextSize(label)};
        constexpr float kTopInset{12.f};
        const ImVec2 size{std::max(88.f, textSize.x + 42.f), ImGui::GetFrameHeight() + 8.f};
        if (viewportSize.x < size.x + 2.f * kTopInset || viewportSize.y < size.y + kTopInset)
            return false;

        const ImVec2 pos{minBound.x + (viewportSize.x - size.x) * 0.5f, minBound.y + kTopInset};
        constexpr float kRounding{8.f};

        ImGui::SetCursorScreenPos(pos);
        const bool pressed{ImGui::InvisibleButton("##Simulation", size, ImGuiButtonFlags_EnableNav)};
        const bool hovered{ImGui::IsItemHovered()};
        const auto foreground{ImGui::GetColorU32(running ? editor_theme::kAccent : editor_theme::kCanvas)};
        const auto fill{ImGui::GetColorU32(running
                                             ? (hovered ? editor_theme::kRaised : editor_theme::kPanel)
                                             : editor_theme::rgba(hovered ? 0xB0F3E2 : 0x8DE4CF))};

        auto* draw{ImGui::GetWindowDrawList()};
        const ImVec2 end{pos.x + size.x, pos.y + size.y};
        draw->AddRectFilled({pos.x, pos.y + 2.f}, {end.x, end.y + 3.f}, IM_COL32(0, 0, 0, 75), kRounding);
        draw->AddRectFilled(pos, end, fill, kRounding);
        if (running)
            draw->AddRect(pos, end, ImGui::GetColorU32(editor_theme::kBorder), kRounding);

        const float contentX{pos.x + (size.x - textSize.x - 20.f) * 0.5f};
        const float centerY{pos.y + size.y * 0.5f};
        if (running)
        {
            draw->AddRectFilled({contentX, centerY - 5.f}, {contentX + 3.f, centerY + 5.f}, foreground, 1.f);
            draw->AddRectFilled({contentX + 6.f, centerY - 5.f}, {contentX + 9.f, centerY + 5.f}, foreground, 1.f);
        }
        else
            draw->AddTriangleFilled({contentX, centerY - 5.f}, {contentX, centerY + 5.f},
                                    {contentX + 9.f, centerY}, foreground);
        draw->AddText({contentX + 20.f, centerY - textSize.y * 0.5f}, foreground, label);

        if (hovered)
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

        if (pressed)
            RequestSimulationState(running ? SimulationState::Paused : SimulationState::Running);

        return hovered;
    }

    void ViewportPanel::UpdateEditorCamera(Scene &scene, bool hovered)
    {
        const auto entity{scene.GetSceneCamera()};
        auto& registry{scene.GetEntityRegistry()};
        auto* camera{registry.try_get<CameraComponent>(entity)};
        if (!camera)
            return;

        auto target{camera->position + camera->forward * mOrbitDistance};

        const auto& io{ImGui::GetIO()};
        bool changed{};

        if (mFocused && !io.WantTextInput && ImGui::Shortcut(ImGuiKey_F)
            &&registry.valid(mSelectedEntity))
            if (const auto* transform{registry.try_get<WorldTransform>(mSelectedEntity)})
            {
                target = transform->GetPosition();
                changed = true;
            }

        if (hovered && io.MouseWheel != 0.f)
        {
            mOrbitDistance = std::clamp(
                mOrbitDistance * std::pow(0.88f, io.MouseWheel),
                kMinOrbitDistance,
                kMaxOrbitDistance
            );
            changed = true;
        }

        if ((hovered || mFocused) && ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 0.f))
        {
            const auto delta{io.MouseDelta};
            if (io.KeyShift)
            {
                const auto up{glm::cross(camera->right, camera->forward)};
                const float k{mOrbitDistance * 0.0015f};
                target += (-camera->right * delta.x + up * delta.y) * k;
            }
            else
            {
                camera->yaw += delta.x * 0.3f;
                camera->pitch = std::clamp(
                    camera->pitch - delta.y * 0.3f,
                    -89.9f,
                    89.9f
                );
            }
            changed = true;
        }

        if (!changed)
            return;

        apply_orbit(*camera, target, mOrbitDistance);
        scene.SyncCameraTransform(entity);
    }

    void ViewportPanel::RenderViewGizmo(Scene &scene, ImVec2 minBound, ImVec2 viewportSize) const
    {
        constexpr float kInset{12.f};
        if (viewportSize.x < 330.f || viewportSize.y < kViewGizmoSize + 2.f * kInset)
            return;

        const auto entity{scene.GetSceneCamera()};
        auto *camera{scene.GetEntityRegistry().try_get<CameraComponent>(entity)};
        if (!camera)
            return;

        auto view{glm::lookAt(camera->position, camera->position + camera->forward, camera->up)};
        auto projection{camera::get_projection(
            *camera,
            static_cast<int>(std::max(viewportSize.x, 1.f)),
            static_cast<int>(std::max(viewportSize.y, 1.f))
            )};

        glm::mat4 identity{1.f};

        const ImVec2 pos{minBound.x + viewportSize.x - kViewGizmoSize - kInset, minBound.y + kInset};
        ImGui::GetWindowDrawList()->AddRectFilled(pos, {pos.x + kViewGizmoSize, pos.y + kViewGizmoSize},
                                                 IM_COL32(19, 26, 34, 128), 9.f);
        ImGuizmo::ViewManipulate(
            glm::value_ptr(view),
            glm::value_ptr(projection),
            ImGuizmo::TRANSLATE,
            ImGuizmo::WORLD,
            glm::value_ptr(identity),
            mOrbitDistance,
            pos,
            {kViewGizmoSize, kViewGizmoSize},
            0
        );

        if (!ImGuizmo::IsUsingViewManipulate())
            return;

        const auto inverse{glm::inverse(view)};
        const glm::vec3 position{inverse[3]};
        const auto forward{-glm::normalize(glm::vec3{inverse[2]})};

        camera->pitch = std::clamp(
            glm::degrees(
                std::asin(forward.y)
            ),
            -89.9f,
            89.9f
        );
        camera->yaw = glm::degrees(std::atan2(forward.z, forward.x));

        apply_orbit(*camera, position + forward * mOrbitDistance, mOrbitDistance);
        scene.SyncCameraTransform(entity);
    }

    void ViewportPanel::apply_orbit(CameraComponent &camera, glm::vec3 target, float distance)
    {
        const float yaw{glm::radians(camera.yaw)};
        const float pitch{glm::radians(camera.pitch)};

        camera.forward = glm::normalize(glm::vec3{
            std::cos(yaw) * std::cos(pitch),
            std::sin(pitch),
            std::sin(yaw) * std::cos(pitch)
        });
        camera.right = glm::normalize(glm::cross(camera.forward, camera.up));
        camera.position = target - camera.forward * distance;
    }
}
