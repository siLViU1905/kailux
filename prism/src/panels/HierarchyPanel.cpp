#include "HierarchyPanel.h"

#include "EditorTheme.h"

#include <imgui_internal.h>
#include "imgui_backend/misc/imgui_stdlib.h"

#include "components/entt/CachedPhysicsData.h"
#include "components/entt/HierarchyComponent.h"
#include "components/entt/MeshComponent.h"
#include "components/entt/PhysicsComponent.h"
#include "components/entt/TagComponent.h"
#include "project_panel/ProjectPanel.h"
#include "../UIWidgets.h"
#include "components/entt/AudioSourceComponent.h"
#include "components/entt/ParticleEmitterComponent.h"
#include "components/entt/BuiltinCamera.h"
#include "components/entt/WorldTransform.h"

namespace kailux
{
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

            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(6.f, 2.f));
            ImGui::PushStyleVar(ImGuiStyleVar_IndentSpacing, 14.f);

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

        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8.f, 5.f));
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

        bool opened = ImGui::TreeNodeEx(reinterpret_cast<void *>(static_cast<uintptr_t>(entity)), flags, "%s",
                                        tag.name.c_str());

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
