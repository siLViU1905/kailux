#include "HierarchyPanel.h"

#include "EditorTheme.h"

#include <imgui_internal.h>
#include "imgui_backend/misc/imgui_stdlib.h"

#include "UIWidgets.h"
#include "components/entt/AudioSourceComponent.h"
#include "components/entt/BuiltinCamera.h"
#include "components/entt/CachedPhysicsData.h"
#include "components/entt/CameraComponent.h"
#include "components/entt/HierarchyComponent.h"
#include "components/entt/MeshComponent.h"
#include "components/entt/MeshSourceComponent.h"
#include "components/entt/NativeScriptComponent.h"
#include "components/entt/ParticleEmitterComponent.h"
#include "components/entt/PhysicsComponent.h"
#include "components/entt/TagComponent.h"
#include "components/entt/WorldTransform.h"
#include "components/gpu/DirectionalLightData.h"
#include "components/gpu/PointLightData.h"
#include "project_panel/ProjectPanel.h"

namespace kailux
{
    namespace
    {
        const char* draw_entity_icon(ImDrawList& draw, ImVec2 center, float radius,
                                     const entt::registry& registry, entt::entity entity)
        {
            const auto point{[center, radius](float x, float y)
            {
                return ImVec2{center.x + x * radius, center.y + y * radius};
            }};
            const float stroke{std::max(1.f, radius * 0.21f)};

            if (registry.all_of<CameraComponent>(entity))
            {
                constexpr ImU32 kColor{IM_COL32(142, 189, 255, 255)};
                draw.AddRect(point(-1.f, -.65f), point(.28f, .65f), kColor, 1.6f, stroke);
                draw.AddQuad(point(.28f, -.26f), point(1.f, -.66f),
                             point(1.f, .66f), point(.28f, .26f), kColor, stroke);
                return "Camera";
            }

            if (registry.any_of<DirectionalLightData, PointLightData>(entity))
            {
                constexpr ImU32 kColor{IM_COL32(252, 206, 132, 255)};
                const bool directional{registry.all_of<DirectionalLightData>(entity)};
                draw.AddCircle(center, radius * .4f, kColor, 0, stroke);
                constexpr ImVec2 kRays[]{{1.f, 0.f}, {0.f, 1.f}, {-1.f, 0.f}, {0.f, -1.f},
                                         {.71f, .71f}, {-.71f, .71f}, {-.71f, -.71f}, {.71f, -.71f}};
                const size_t count{directional ? std::size(kRays) : 4};
                for (size_t i{}; i < count; ++i)
                    draw.AddLine(point(kRays[i].x * .66f, kRays[i].y * .66f),
                                 point(kRays[i].x, kRays[i].y), kColor, stroke);
                return directional ? "Directional light" : "Point light";
            }

            if (registry.any_of<MeshComponent, MeshSourceComponent>(entity))
            {
                constexpr ImU32 kColor{IM_COL32(141, 228, 207, 255)};
                const ImVec2 outline[]{point(0.f, -1.f), point(.88f, -.5f), point(.88f, .5f),
                                       point(0.f, 1.f), point(-.88f, .5f), point(-.88f, -.5f)};
                draw.AddPolyline(outline, static_cast<int>(std::size(outline)), kColor, stroke, ImDrawFlags_Closed);
                draw.AddLine(outline[1], center, kColor, stroke);
                draw.AddLine(outline[5], center, kColor, stroke);
                draw.AddLine(outline[3], center, kColor, stroke);
                return "Mesh";
            }

            if (registry.all_of<AudioSourceComponent>(entity))
            {
                constexpr ImU32 kColor{IM_COL32(218, 172, 245, 255)};
                const ImVec2 speaker[]{point(-.95f, -.35f), point(-.58f, -.35f), point(.04f, -.86f),
                                       point(.04f, .86f), point(-.58f, .35f), point(-.95f, .35f)};
                draw.AddPolyline(speaker, static_cast<int>(std::size(speaker)), kColor, stroke, ImDrawFlags_Closed);
                draw.PathArcTo(center, radius * .84f, -.66f, .66f);
                draw.PathStroke(kColor, stroke);
                return "Audio source";
            }

            if (registry.all_of<ParticleEmitterComponent>(entity))
            {
                constexpr ImU32 kColor{IM_COL32(248, 161, 181, 255)};
                draw.AddQuadFilled(point(-.85f, .15f), point(-.25f, -.55f),
                                   point(.35f, .15f), point(-.25f, .85f), kColor);
                draw.AddCircleFilled(point(.56f, -.55f), radius * .28f, kColor);
                draw.AddCircleFilled(point(.86f, .43f), radius * .16f, kColor);
                return "Particle emitter";
            }

            if (registry.all_of<NativeScriptComponent>(entity))
            {
                constexpr ImU32 kColor{IM_COL32(175, 184, 255, 255)};
                const ImVec2 left[]{point(-.42f, -.49f), point(-.96f, 0.f), point(-.42f, .49f)};
                const ImVec2 right[]{point(.42f, -.49f), point(.96f, 0.f), point(.42f, .49f)};
                draw.AddPolyline(left, static_cast<int>(std::size(left)), kColor, stroke);
                draw.AddPolyline(right, static_cast<int>(std::size(right)), kColor, stroke);
                draw.AddLine(point(.22f, -.78f), point(-.22f, .78f), kColor, stroke);
                return "Script";
            }

            const auto color{ImGui::GetColorU32(editor_theme::kMuted)};
            draw.AddQuad(point(0.f, -.73f), point(.73f, 0.f), point(0.f, .73f), point(-.73f, 0.f), color, stroke);
            return "Entity";
        }
    }

    HierarchyPanel::HierarchyPanel() : mSelectedEntity(entt::null)
    {
    }

    HierarchyPanel::HierarchyPanel(std::string_view name, ImVec4 backgroundColor)
        : Panel(name, backgroundColor), mSelectedEntity(entt::null)
    {
    }

    void HierarchyPanel::Render(Scene &scene)
    {
        ValidateSelection(scene);

        if (mSelectedEntity != mLastSelectedEntity)
        {
            mLastSelectedEntity = mSelectedEntity;
            mOnEntitySelected(mSelectedEntity, scene);
        }

        ImGui::PushStyleColor(ImGuiCol_WindowBg, mBackgroundColor);

        const bool visible{ImGui::Begin(mName.c_str(), &mOpen)};
        mFocused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
        if (visible)
        {
            auto &registry = scene.GetEntityRegistry();

            ImGui::BeginDisabled(mLocked);
            if (ImGui::Button("+ Add entity", {-1.f, 0.f}))
                ImGui::OpenPopup("CreateEntity");
            ImGui::EndDisabled();
            if (ImGui::BeginPopup("CreateEntity"))
            {
                RenderCreateMenu();
                ImGui::EndPopup();
            }
            ImGui::Spacing();

            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2{6.f, 4.f});
            ImGui::PushStyleVar(ImGuiStyleVar_IndentSpacing, 18.f);

            auto view = registry.view<TagComponent>();
            for (auto entity: view)
            {
                auto *hierarchy = registry.try_get<HierarchyComponent>(entity);

                if (!hierarchy || hierarchy->parent == entt::null)
                    RenderEntityNode(scene, entity);
            }

            ImGui::PopStyleVar(2);

            if (ImGui::IsMouseDown(ImGuiMouseButton_Left) && ImGui::IsWindowHovered() && !ImGui::IsAnyItemHovered())
            {
                mSelectedEntity = entt::null;
                if (mOnEntitySelected)
                    mOnEntitySelected(mSelectedEntity, scene);
            }

            if (!mLocked && ImGui::BeginPopupContextWindow("##hierarchy_options",
                                               ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems))
            {
                if (ImGui::BeginMenu("Add entity"))
                {
                    RenderCreateMenu();
                    ImGui::EndMenu();
                }
                ImGui::EndPopup();
            }
        }


        if (!mLocked && ImGui::BeginDragDropTargetCustom(
            ImGui::GetCurrentWindow()->InnerRect,
            ImGui::GetID(mName.c_str())
        ))
        {
            if (const auto *payload = ImGui::AcceptDragDropPayload(AssetBrowser::s_DragDropPayloadType.data()))
            {
                std::string path = static_cast<const char *>(payload->Data);
                mOnDragDrop(path);
            }
            ImGui::EndDragDropTarget();
        }

        if (mOpenPhysicsPopup)
        {
            ImGui::OpenPopup("Add Physics##add_physics_popup");
            mOpenPhysicsPopup = false;
        }
        RenderAddPhysicsPopup(scene);

        ImGui::End();
        ImGui::PopStyleColor();

        if (can_delete_entity(scene, mPendingDeleteEntity))
            mOnDeleteEntity(mPendingDeleteEntity);
        mPendingDeleteEntity = entt::null;
    }

    void HierarchyPanel::SetOnEntitySelected(OnEntitySelected &&callback)
    {
        mOnEntitySelected = std::move(callback);
    }

    void HierarchyPanel::SetOnDeleteEntity(OnDeleteEntity &&callback)
    {
        mOnDeleteEntity = std::move(callback);
    }

    void HierarchyPanel::SetOnRenameEntity(OnRenameEntity &&callback)
    {
        mOnRenameEntity = std::move(callback);
    }

    void HierarchyPanel::SetOnDragDrop(OnDragDrop &&callback)
    {
        mOnDragDrop = std::move(callback);
    }

    void HierarchyPanel::SetOnNewMesh(OnNewMesh &&callback)
    {
        mOnNewMesh = std::move(callback);
    }

    void HierarchyPanel::SetOnNewLight(OnNewLight &&callback)
    {
        mOnNewLight = std::move(callback);
    }

    void HierarchyPanel::SetOnNewCamera(OnNewCamera &&callback)
    {
        mOnNewCamera = std::move(callback);
    }

    void HierarchyPanel::SetOnAddPhysics(OnAddPhysics &&callback)
    {
        mOnAddPhysics = std::move(callback);
    }

    void HierarchyPanel::SetOnNewAudioSource(OnNewAudioSource &&callback)
    {
        mOnNewAudioSource = std::move(callback);
    }

    void HierarchyPanel::SetOnAddAudioSource(OnAddAudioSource &&callback)
    {
        mOnAddAudioSource = std::move(callback);
    }

    void HierarchyPanel::SetOnNewParticleEmitter(OnNewParticleEmitter &&callback)
    {
        mOnNewParticleEmitter = std::move(callback);
    }

    void HierarchyPanel::SetOnAddParticleEmitter(OnAddParticleEmitter &&callback)
    {
        mOnAddParticleEmitter = std::move(callback);
    }

    void HierarchyPanel::SelectEntity(entt::entity entity)
    {
        mSelectedEntity = entity;
    }

    entt::entity HierarchyPanel::GetSelectedEntity() const
    {
        return mSelectedEntity;
    }

    void HierarchyPanel::DeleteSelectedEntity()
    {
        if (mLocked)
            return;
        mPendingDeleteEntity = mSelectedEntity;
    }

    bool HierarchyPanel::can_delete_entity(const Scene &scene, entt::entity entity)
    {
        return scene.GetEntityRegistry().valid(entity) &&
               entity != scene.GetSun() &&
               entity != scene.GetSceneCamera();
    }

    bool HierarchyPanel::can_attach_physics(const entt::registry &registry, entt::entity entity)
    {
        if (registry.all_of<PhysicsComponent>(entity))
            return false;
        if (!registry.all_of<MeshComponent>(entity) && !registry.all_of<CachedPhysicsData>(entity))
            return false;

        const auto *h = registry.try_get<HierarchyComponent>(entity);
        return !h || h->parent == entt::null;
    }

    bool HierarchyPanel::can_attach_audio(const Scene &scene, entt::entity entity)
    {
        const auto& registry{scene.GetEntityRegistry()};
        return entity != scene.GetSun()
               && registry.all_of<WorldTransform>(entity)
               && !registry.any_of<AudioSourceComponent, BuiltinCamera>(entity);
    }

    bool HierarchyPanel::can_attach_particles(const Scene &scene, entt::entity entity)
    {
        const auto& registry{scene.GetEntityRegistry()};
        return entity != scene.GetSun()
               && registry.all_of<WorldTransform>(entity)
               && !registry.any_of<ParticleEmitterComponent, BuiltinCamera>(entity);
    }

    void HierarchyPanel::ValidateSelection(const Scene &scene)
    {
        if (mSelectedEntity != entt::null && !scene.GetEntityRegistry().valid(mSelectedEntity))
            mSelectedEntity = entt::null;
    }

    void HierarchyPanel::RenderRenamePopup(const entt::registry &registry, entt::entity entity)
    {
        if (ImGui::IsWindowAppearing() || mRenameTarget != entity)
        {
            mRenameTarget     = entity;
            mRenameNameExists = false;
            mRenameBuffer     = registry.get<TagComponent>(entity).name;
        }

        ImGui::Text("Rename Entity");

        if (ImGui::InputText("##rename", &mRenameBuffer, ImGuiInputTextFlags_EnterReturnsTrue))
        {
            bool foundDuplicate = false;
            for (auto otherEntity: registry.view<TagComponent>())
            {
                if (otherEntity != entity &&
                    registry.get<TagComponent>(otherEntity).name == mRenameBuffer)
                {
                    foundDuplicate = true;
                    break;
                }
            }

            if (!mRenameBuffer.empty() && !foundDuplicate)
            {
                mOnRenameEntity(entity, mRenameBuffer);
                mRenameNameExists = false;
                ImGui::CloseCurrentPopup();
            }
            else
                mRenameNameExists = foundDuplicate;
        }

        if (mRenameNameExists)
            ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "Name already exists!");
    }

    void HierarchyPanel::RenderCreateMenu()
    {
        if (ImGui::BeginMenu("Mesh"))
        {
            if (ImGui::MenuItem("Plane"))
                mOnNewMesh(MeshType::Plane);
            if (ImGui::MenuItem("Cube"))
                mOnNewMesh(MeshType::Cube);
            if (ImGui::MenuItem("Sphere"))
                mOnNewMesh(MeshType::Sphere);
            if (ImGui::MenuItem("Cone"))
                mOnNewMesh(MeshType::Cone);
            if (ImGui::MenuItem("Cylinder"))
                mOnNewMesh(MeshType::Cylinder);
            if (ImGui::MenuItem("Torus"))
                mOnNewMesh(MeshType::Torus);

            ImGui::EndMenu();
        }

        if (ImGui::BeginMenu("Light"))
        {
            if (ImGui::MenuItem("Point"))
                mOnNewLight(LightType::Point);
            ImGui::EndMenu();
        }

        if (ImGui::MenuItem("Camera"))
            mOnNewCamera();

        if (ImGui::MenuItem("Audio source"))
            mOnNewAudioSource();

        if (ImGui::MenuItem("Particle emitter"))
            mOnNewParticleEmitter();
    }

    void HierarchyPanel::RenderEntityNode(Scene &scene, entt::entity entity)
    {
        auto &registry = scene.GetEntityRegistry();
        const auto &tag = registry.get<TagComponent>(entity);
        auto *hierarchy = registry.try_get<HierarchyComponent>(entity);

        const bool selected = mSelectedEntity == entity;

        ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth |
                                   ImGuiTreeNodeFlags_FramePadding;
        if (!hierarchy || hierarchy->children.empty())
            flags |= ImGuiTreeNodeFlags_Leaf;

        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2{8.f, 7.f});
        ImGui::PushStyleColor(ImGuiCol_Header, ImVec4(0.f, 0.f, 0.f, 0.f));
        ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ImVec4(0.f, 0.f, 0.f, 0.f));
        ImGui::PushStyleColor(ImGuiCol_HeaderActive, ImVec4(0.f, 0.f, 0.f, 0.f));
        if (selected)
            ImGui::PushStyleColor(ImGuiCol_Text, editor_theme::kAccent);

        auto *dl{ImGui::GetWindowDrawList()};
        const ImVec2 rowMin = ImGui::GetCursorScreenPos();
        const ImVec2 rowMax(rowMin.x + ImGui::GetContentRegionAvail().x, rowMin.y + ImGui::GetFrameHeight());
        const bool rowHovered = ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(rowMin, rowMax);
        constexpr float kRounding = 6.f;

        if (selected)
        {
            dl->AddRectFilled(rowMin, rowMax, widgets::colors::kRowSelected, kRounding);
            dl->AddRectFilled({rowMin.x + 1.f, rowMin.y + 5.f}, {rowMin.x + 3.f, rowMax.y - 5.f},
                              ImGui::GetColorU32(editor_theme::kAccent), 1.f);
        }
        else if (rowHovered)
            dl->AddRectFilled(rowMin, rowMax, widgets::colors::kRowHover, kRounding);

        constexpr const char* kIconSpace{"     "};
        const float iconWidth{ImGui::CalcTextSize(kIconSpace).x};
        const float iconStart{rowMin.x + ImGui::GetTreeNodeToLabelSpacing()};
        const bool opened{ImGui::TreeNodeEx(reinterpret_cast<void*>(static_cast<uintptr_t>(entity)), flags,
                                           "%s%s", kIconSpace, tag.name.c_str())};

        if (ImGui::IsItemVisible())
        {
            const ImVec2 center{iconStart + iconWidth * .4f, (rowMin.y + rowMax.y) * .5f};
            const auto* kind{draw_entity_icon(*dl, center, iconWidth * .33f, registry, entity)};
            if (ImGui::IsMouseHoveringRect({iconStart, rowMin.y}, {iconStart + iconWidth, rowMax.y})
                && ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip))
                ImGui::SetTooltip("%s", kind);
        }

        ImGui::PopStyleColor(selected ? 4 : 3);
        ImGui::PopStyleVar();

        if (ImGui::IsItemClicked())
            mSelectedEntity = entity;

        if (!mLocked && ImGui::BeginPopupContextItem())
        {
            static entt::entity lastEntity = entt::null;

            if (ImGui::IsWindowAppearing() || lastEntity != entity)
                lastEntity = entity;

            RenderRenamePopup(registry, entity);

            ImGui::Separator();

            if (ImGui::MenuItem("Delete", "Del"))
            {
                mPendingDeleteEntity = entity;
                ImGui::CloseCurrentPopup();
            }

            if (can_attach_physics(registry, entity))
            {
                ImGui::Separator();
                if (ImGui::MenuItem("Add physics"))
                {
                    mOpenPhysicsPopup = true;
                    mPhysicsTargetEntity = entity;
                    mPhysicsBodyType = 0;
                    mPhysicsCanBecomeDynamic = true;
                }
            }

            if (can_attach_audio(scene, entity)
                && ImGui::MenuItem("Add audio source"))
                mOnAddAudioSource(entity);

            if (can_attach_particles(scene, entity)
                && ImGui::MenuItem("Add particle emitter"))
                mOnAddParticleEmitter(entity);

            ImGui::EndPopup();
        }

        if (opened)
        {
            if (hierarchy)
                for (auto child: hierarchy->children)
                    if (registry.valid(child))
                        RenderEntityNode(scene, child);

            ImGui::TreePop();
        }
    }

    void HierarchyPanel::RenderAddPhysicsPopup(const Scene &scene)
    {
        ImGui::SetNextWindowSize(ImVec2(300, 0), ImGuiCond_Appearing);
        if (ImGui::BeginPopupModal("Add Physics##add_physics_popup", nullptr,
                                   ImGuiWindowFlags_AlwaysAutoResize))
        {
            const auto &registry = scene.GetEntityRegistry();

            if (mPhysicsTargetEntity == entt::null)
            {
                ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
                return;
            }

            const auto &tag = registry.get<TagComponent>(mPhysicsTargetEntity);
            ImGui::Text("Entity: %s", tag.name.c_str());
            ImGui::Separator();

            ImGui::Combo("Body type", &mPhysicsBodyType, s_BodyTypeOptions.data());

            bool isStatic = (static_cast<PhysicsBodyType>(mPhysicsBodyType) == PhysicsBodyType::Static);
            ImGui::BeginDisabled(!isStatic);
            ImGui::Checkbox("Can become dynamic", &mPhysicsCanBecomeDynamic);
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered() && isStatic)
                ImGui::SetTooltip("If unchecked, a loaded mesh uses a non-convex\n"
                    "collision shape and can't switch to Dynamic later.");

            ImGui::BeginDisabled(isStatic && !mPhysicsCanBecomeDynamic);
            ImGui::DragFloat(
                "Mass",
                &mPhysicsMass,
                0.5f,
                0.f,
                1.0e6f,
                mPhysicsMass > 0.f ? "%.2f kg" : "auto",
                ImGuiSliderFlags_AlwaysClamp
            );
            ImGui::EndDisabled();
            ImGui::SetItemTooltip("0 = auto, computed from volume (1000 kg/m^3).\n"
                "Keep bodies that touch within about 1:10 of each other.");

            ImGui::Separator();

            if (ImGui::Button("Add"))
            {
                auto type = static_cast<PhysicsBodyType>(mPhysicsBodyType);
                bool canDyn = isStatic ? mPhysicsCanBecomeDynamic : true;
                mOnAddPhysics(mPhysicsTargetEntity, type, canDyn, mPhysicsMass);
                mPhysicsTargetEntity = entt::null;
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button("Cancel"))
            {
                mPhysicsTargetEntity = entt::null;
                ImGui::CloseCurrentPopup();
            }

            ImGui::EndPopup();
        }
    }
}
