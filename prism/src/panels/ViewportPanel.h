#pragma once
#include "Panel.h"
#include "components/gpu/CameraData.h"

namespace kailux
{
    class ViewportPanel : public Panel
    {
    public:
        ViewportPanel();
        ViewportPanel(std::string_view name);

        void Render(Scene &scene) override;

        void SetSceneTexture(ImTextureID id, glm::ivec2 extent);
        void SetSelectedEntity(entt::entity entity);

        struct MousePosition
        {
            uint32_t x{};
            uint32_t y{};
        };
        MousePosition GetScaledMousePos() const;

        using OnClick = std::move_only_function<void()>;
        void SetOnClick(OnClick&& callback);

        SimulationState GetSimulationState() const;

        void RequestSimulationState(SimulationState state);

        using OnSimulationStart = std::move_only_function<bool()>;
        void SetOnSimulationStart(OnSimulationStart&& callback);
        using OnSimulationPause = std::move_only_function<void()>;
        void SetOnSimulationPause(OnSimulationPause&& callback);

    private:
        static MousePosition compute_relative_mouse_pos(ImVec2 minBound, ImVec2 viewportSize, glm::ivec2 textureExtent);

        bool RenderSimulationIndicator(ImVec2 minBound, ImVec2 viewportSize);

        void UpdateEditorCamera(Scene& scene, bool hovered);
        void RenderViewGizmo(Scene& scene, ImVec2 minBound, ImVec2 viewportSize) const;

        static void apply_orbit(CameraComponent& camera, glm::vec3 target, float distance);

        static constexpr float kViewGizmoSize{92.f};
        static constexpr float kMinOrbitDistance{0.05f};
        static constexpr float kMaxOrbitDistance{500.f};

        ImTextureID   mSceneTextureId;
        glm::ivec2    mSceneTextureExtent;
        MousePosition mMousePos;
        OnClick       mOnClick;

        entt::entity mSelectedEntity{entt::null};
        float        mOrbitDistance{5.f};

        SimulationState mSimulationState;
        OnSimulationStart mOnSimulationStart;
        OnSimulationPause mOnSimulationPause;
    };
}
