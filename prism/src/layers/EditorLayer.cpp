#include "EditorLayer.h"

#include <imgui_internal.h>

#include "EditorTheme.h"
#include "panels/MaterialPanel.h"

namespace kailux
{
    EditorLayer::EditorLayer(Application &application) : Layer("EditorLayer"),
                                                         mApplication(application),
                                                         mWindow(application.GetWindow()),
                                                         mEngine(application.GetEngine()),
                                                         mSceneManager(application.GetSceneManager()),
                                                         mSceneCommands(application.GetSceneCommandQueue())
    {
    }

    void EditorLayer::OnAttach()
    {
        ImGui::GetIO().IniFilename = "prism.ini";
        editor_theme::apply();
        AddPanels();
        SetCallbacks();
    }

    void EditorLayer::OnUpdate(float deltaTime)
    {
        PollDialogs();
        UpdatePanelState();
        SyncPanelsFromEngine();
        SyncEngineFromPanels();
    }

    void EditorLayer::OnImGuiRender(Scene &scene)
    {
        mMenuPanel.Render(scene);
        render_dock_space();
        mPanels.RenderPanels(scene);
    }

    bool EditorLayer::OnEvent(const Event &event)
    {
        const auto* keyReleased{std::get_if<KeyReleased>(&event)};
        if (!keyReleased)
            return false;
        switch (keyReleased->key)
        {
            case Key::Delete:
                GetPanel<HierarchyPanel>().DeleteSelectedEntity();
                return true;
            case Key::S:
                if (keyReleased->mods == KeyMods::Control)
                {
                    SaveScene();
                    return true;
                }
                return false;
            default:
                return false;
        }
    }

    void EditorLayer::render_dock_space()
    {
        const auto* viewport{ImGui::GetMainViewport()};
        const auto dockspace{ImHashStr("PrismWorkspace")};
        if (!ImGui::DockBuilderGetNode(dockspace))
        {
            ImGui::DockBuilderAddNode(dockspace, ImGuiDockNodeFlags_DockSpace);
            ImGui::DockBuilderSetNodeSize(dockspace, viewport->WorkSize);

            ImGuiID center{dockspace};
            const auto inspector{ImGui::DockBuilderSplitNode(center, ImGuiDir_Right, 0.30f, nullptr, &center)};
            const auto outliner{ImGui::DockBuilderSplitNode(center, ImGuiDir_Left, 0.25f, nullptr, &center)};
            const auto project{ImGui::DockBuilderSplitNode(center, ImGuiDir_Down, 0.29f, nullptr, &center)};
            ImGui::DockBuilderDockWindow(kHierarchyPanelName.data(), outliner);
            ImGui::DockBuilderDockWindow(kEntityEditorName.data(), inspector);
            ImGui::DockBuilderDockWindow(kMaterialPanelName.data(), inspector);
            ImGui::DockBuilderDockWindow(kProjectPanelName.data(), project);
            ImGui::DockBuilderDockWindow(kViewportPanelName.data(), center);
            for (const auto id : {outliner, inspector, project, center})
            {
                auto* node{ImGui::DockBuilderGetNode(id)};
                node->SetLocalFlags(node->LocalFlags | ImGuiDockNodeFlags_NoCloseButton);
            }
            ImGui::DockBuilderFinish(dockspace);
            ImGui::DockBuilderGetNode(inspector)->SelectedTabId = ImHashStr("#TAB", 0, ImHashStr(kEntityEditorName.data()));
        }

        ImGui::PushStyleColor(ImGuiCol_WindowBg, editor_theme::kCanvas);
        ImGui::DockSpaceOverViewport(dockspace, viewport);
        ImGui::PopStyleColor();
    }

    void EditorLayer::AddPanels()
    {
        auto &viewportPanel{mPanels.EmplacePanel<ViewportPanel>(kViewportPanelName)};
        auto &hierarchyPanel{mPanels.EmplacePanel<HierarchyPanel>(
            kHierarchyPanelName,
            editor_theme::kPanel)};
        auto &entityEditorPanel{mPanels.EmplacePanel<EntityEditorPanel>(kEntityEditorName,
                                                                  editor_theme::kPanel)};
        auto &materialPanel{mPanels.EmplacePanel<MaterialPanel>(kMaterialPanelName,
                                                        editor_theme::kPanel)};
        auto &projectPanel{mPanels.EmplacePanel<ProjectPanel>(kProjectPanelName,
                                                        editor_theme::kPanel)};
        auto &simulationPanel{mPanels.EmplacePanel<SimulationPanel>(kSimulationPanelName)};
        simulationPanel.Close();

        hierarchyPanel.SetOnEntitySelected([&entityEditorPanel, &materialPanel](entt::entity entity, const Scene &scene)
        {
            entityEditorPanel.SetSelectedEntity(entity, scene);
            materialPanel.SetSelectedEntity(entity);
        });

        projectPanel.GetAssetBrowser().SetDirectoryTextureId(mEngine.GetAssetBrowserDirectoryTextureId());
        projectPanel.GetAssetBrowser().SetFileTextureId(mEngine.GetAssetBrowserFileTextureId());

        mMenuPanel.SetOnViewMenu([&]()
        {
            if (ImGui::MenuItem("Scene", nullptr, viewportPanel.IsOpen()))
                viewportPanel.Toggle();
            if (ImGui::MenuItem("Outliner", nullptr, hierarchyPanel.IsOpen()))
                hierarchyPanel.Toggle();
            if (ImGui::MenuItem("Inspector", nullptr, entityEditorPanel.IsOpen()))
                entityEditorPanel.Toggle();
            if (ImGui::MenuItem("Material", nullptr, materialPanel.IsOpen()))
                materialPanel.Toggle();
            if (ImGui::MenuItem("Project", nullptr, projectPanel.IsOpen()))
                projectPanel.Toggle();
        });
    }

    void EditorLayer::SetCallbacks()
    {
        auto& hierarchyPanel{GetPanel<HierarchyPanel>()};
        hierarchyPanel.SetOnDeleteEntity([this](auto entity)
        {
            mSceneCommands.Submit(scene_commands::DeleteEntity{entity});
        });
        hierarchyPanel.SetOnRenameEntity([this](auto entity, auto name)
       {
           mSceneCommands.Submit(scene_commands::RenameEntity{entity, std::string{name}});
       });
        hierarchyPanel.SetOnDragDrop([this](const auto& path)
        {
            mSceneCommands.Submit(scene_commands::ImportMesh{path});
        });
        hierarchyPanel.SetOnNewMesh([this](auto type)
        {
            mSceneCommands.Submit(scene_commands::SpawnPrimitive{type});
        });
        hierarchyPanel.SetOnNewLight([this](auto type)
        {
            mSceneCommands.Submit(scene_commands::SpawnLight{type});
        });
        hierarchyPanel.SetOnNewCamera([this]()
        {
            glm::ivec2 extent{};
            const auto& simulationPanel{GetPanel<SimulationPanel>()};
            if (simulationPanel.IsOpen())
                extent = simulationPanel.GetInputSource().GetFramebufferSize();
            else
                extent = GetPanel<ViewportPanel>().GetInputSource().GetFramebufferSize();
            mSceneCommands.Submit(scene_commands::SpawnCamera{extent});
        });
        hierarchyPanel.SetOnAddPhysics([this](auto entity, auto bodyType, auto canBecomeDynamic, auto mass)
        {
            mSceneCommands.Submit(scene_commands::AddPhysics{entity, {bodyType, canBecomeDynamic, mass}});
        });
        hierarchyPanel.SetOnNewAudioSource([this]()
        {
            mSceneCommands.Submit(scene_commands::SpawnAudioSource{});
        });
        hierarchyPanel.SetOnAddAudioSource([this](auto entity)
        {
            mSceneCommands.Submit(scene_commands::AddAudioSource{entity});
        });
        hierarchyPanel.SetOnNewParticleEmitter([this]()
        {
            mSceneCommands.Submit(scene_commands::SpawnParticleEmitter{});
        });
        hierarchyPanel.SetOnAddParticleEmitter([this](auto entity)
        {
            mSceneCommands.Submit(scene_commands::AddParticleEmitter{entity});
        });

        auto& menuPanel{mMenuPanel};
        menuPanel.SetOnSceneSave([this](const auto& path)
        {
            if (path.empty())
            {
                OpenSaveSceneDialog();
                return;
            }
            SaveScene(path);
        });
        menuPanel.SetOnSceneOpen([this]()
        {
            mLoadSceneDialog.Open("Choose a scene", {"Kailux Scene", "*.klx"});
        });
        menuPanel.SetOnRenderScaleChange([this](float scale)
        {
            mEngine.SetRenderScale(scale);
        });
        menuPanel.SetDeviceInfo(mEngine.GetContext().GetDeviceInfo());
        auto& projectPanel{GetPanel<ProjectPanel>()};
        projectPanel.GetAssetBrowser().SetOnImportFiles([this]()
        {
            mImportFilesDialog.Open("Choose what to copy to the workspace");
        });
        projectPanel.GetAssetBrowser().SetOnImportFolder([this]()
        {
            mImportFolderDialog.Open("Choose what to copy to the workspace");
        });
        mEngine.SetOnInfoLog([&projectPanel](auto message)
        {
            projectPanel.GetConsole().Log<LogSeverity::Info>(message);
        });
        mEngine.SetOnWarningLog([&projectPanel](auto message)
        {
            projectPanel.GetConsole().Log<LogSeverity::Warning>(message);
        });
        mEngine.SetOnErrorLog([&projectPanel](auto message)
        {
            projectPanel.GetConsole().Log<LogSeverity::Error>(message);
        });

        mSceneManager.SetOnInfoLog([&projectPanel](auto message)
        {
            projectPanel.GetConsole().Log<LogSeverity::Info>(message);
        });
        mSceneManager.SetOnErrorLog([&projectPanel](auto message)
        {
            projectPanel.GetConsole().Log<LogSeverity::Error>(message);
        });

        auto& entityEditor{GetPanel<EntityEditorPanel>()};
        entityEditor.SetOnTransformChange([this](auto entity, const auto& transform, auto syncBodyScale)
        {
            mSceneCommands.Submit(scene_commands::SetTransform{entity, transform, syncBodyScale});
        });
        entityEditor.SetOnBodyTypeChange([this](auto entity, auto type)
        {
            mSceneCommands.Submit(scene_commands::SetBodyType{entity, type});
        });
        entityEditor.SetOnBodyMassChange([this](auto entity, auto mass, auto commit)
        {
            mSceneCommands.Submit(scene_commands::SetBodyMass{entity, mass, commit});
        });
        entityEditor.SetOnRemoveAudioSource([this](auto entity)
        {
            mSceneCommands.Submit(scene_commands::RemoveAudioSource{entity});
        });
        entityEditor.SetOnRemoveParticleEmitter([this](auto entity)
        {
            mSceneCommands.Submit(scene_commands::RemoveParticleEmitter{entity});
        });

        auto& materialPanel{GetPanel<MaterialPanel>()};
        materialPanel.SetOnSetTexture([this](auto entity, auto type, const auto& path)
        {
            mSceneCommands.Submit(scene_commands::SetMaterialTexture{entity, type, path});
        });
        materialPanel.SetOnQueryPreview([this](auto entity, auto type)
        {
            return mEngine.GetMaterialTexturePreview(GetActiveScene(), entity, type);
        });

        auto& viewportPanel{GetPanel<ViewportPanel>()};
        viewportPanel.SetSceneTexture(mEngine.GetSceneTextureId(), mEngine.GetSceneViewExtent());
        viewportPanel.SetOnClick([this, &hierarchyPanel, &entityEditor]()
        {
            if (entityEditor.IsGizmoInUse())
                return;
            const auto entity{static_cast<entt::entity>(mEngine.GetPickedEntity())};
            hierarchyPanel.SelectEntity(entity);
        });
        viewportPanel.SetOnSimulationStart([this]()
        {
            return mEngine.RequestSimulationState(GetActiveScene(), SimulationState::Running);
        });
        viewportPanel.SetOnSimulationPause([this]()
        {
            mEngine.RequestSimulationState(GetActiveScene(), SimulationState::Paused);
        });
    }

    void EditorLayer::PollDialogs()
    {
        if (mLoadSceneDialog.Poll())
            if (const auto path{mLoadSceneDialog.TryPopPath()})
                mSceneCommands.Submit(scene_commands::LoadScene{
                    *path,
                    [this]()
                    {
                        GetPanel<ViewportPanel>().RequestSimulationState(SimulationState::Paused);
                    }
                });
        if (mSaveSceneDialog.Poll())
            if (const auto path{mSaveSceneDialog.TryPopPath()})
                SaveScene(*path);
        const auto& assetBrowser{GetPanel<ProjectPanel>().GetAssetBrowser()};
        if (mImportFilesDialog.Poll())
            while (const auto path{mImportFilesDialog.TryPopPath()})
                assetBrowser.Import(*path);
        if (mImportFolderDialog.Poll())
            if (const auto path{mImportFolderDialog.TryPopPath()})
                assetBrowser.Import(*path);
    }

    void EditorLayer::UpdatePanelState()
    {
        GetPanel<ProjectPanel>().UseFullWidth(!GetPanel<EntityEditorPanel>().IsOpen());

        auto& viewport{GetPanel<ViewportPanel>()};
        auto& simulation{GetPanel<SimulationPanel>()};

        const bool isSimulationRunning{viewport.GetSimulationState() != SimulationState::Paused};

        auto& entityEditor{GetPanel<EntityEditorPanel>()};
        entityEditor.SetSimulationState(isSimulationRunning);
        isSimulationRunning ? entityEditor.Lock() : entityEditor.Unlock();

        auto& hierarchyPanel{GetPanel<HierarchyPanel>()};
        isSimulationRunning ? hierarchyPanel.Lock() : hierarchyPanel.Unlock();
        GetPanel<ViewportPanel>().SetSelectedEntity(hierarchyPanel.GetSelectedEntity());

        auto& materialPanel{GetPanel<MaterialPanel>()};
        isSimulationRunning ? materialPanel.Lock() : materialPanel.Unlock();

        if (!isSimulationRunning)
            simulation.Close();
        else if (!mSimulationWasRunning)
            simulation.Open();
        else if (!simulation.IsOpen())
            viewport.RequestSimulationState(SimulationState::Paused);

        mMenuPanel.SetPhysicsInfo(
            mEngine.GetPhysicsSystem().GetLastUpdateMs(),
            mEngine.GetPhysicsSystem().GetTickRate()
        );

        mMenuPanel.SetProcessStats(
            mProcessMonitor.Update(mEngine.GetContext(), mMenuPanel.IsProfilerOpen())
        );

        mSimulationWasRunning = isSimulationRunning;
    }

    void EditorLayer::SyncPanelsFromEngine()
    {
        GetPanel<EntityEditorPanel>().SetCameraData(mEngine.GetCameraData(GetActiveScene()));
        GetPanel<ViewportPanel>().SetSceneTexture(mEngine.GetSceneTextureId(), mEngine.GetSceneViewExtent());
        GetPanel<SimulationPanel>().SetTextureId(mEngine.GetSimulationTextureId());
    }

    void EditorLayer::SyncEngineFromPanels()
    {
        auto& simulation{GetPanel<SimulationPanel>()};
        auto& viewport{GetPanel<ViewportPanel>()};
        if (viewport.GetInputSource().Valid() && viewport.IsOpen())
            mEngine.SetSceneViewExtent(viewport.GetInputSource().GetFramebufferSize());
        mEngine.SetSimulationViewActive(simulation.IsOpen());
        const auto extent{
            simulation.GetInputSource().Valid() && simulation.IsOpen()
                ? simulation.GetInputSource().GetFramebufferSize()
                : glm::ivec2{}
        };
        mEngine.SetSimulationViewExtent(extent);
        const bool simulationHasInput{simulation.IsOpen() && simulation.IsFocused()};
        mEngine.SetControlledCamera(
            simulationHasInput
                ? GetActiveScene().GetPrimaryCamera()
                : GetActiveScene().GetSceneCamera(),
            simulationHasInput
                ? simulation.GetInputSource()
                : viewport.GetInputSource()
        );
        if (simulation.ConsumeToggleMouseLook() || viewport.ConsumeToggleMouseLook())
            mEngine.ToggleMouseLook(GetActiveScene());

        const auto mousePos{viewport.GetScaledMousePos()};
        mEngine.SetSceneViewportMousePos(mousePos.x, mousePos.y);
        mEngine.SetSelectedEntity(static_cast<uint32_t>(GetPanel<HierarchyPanel>().GetSelectedEntity()));
    }

    void EditorLayer::SaveScene()
    {
        const auto& savePath{GetActiveScene().GetSavePath()};
        if (savePath.empty())
            OpenSaveSceneDialog();
        else
            SaveScene(savePath);
    }

    void EditorLayer::SaveScene(const std::filesystem::path &path)
    {
        (void)mSceneManager.SaveActive(path);
    }

    void EditorLayer::OpenSaveSceneDialog()
    {
        mSaveSceneDialog.Open(
            "Choose where to save the scene",
            {},
            std::format("{}.{}", GetActiveScene().GetName(), SceneManager::kSceneFileExtension)
        );
    }
}
