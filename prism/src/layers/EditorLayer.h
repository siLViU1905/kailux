#pragma once
#include "Application.h"
#include "FileDialog.h"
#include "layers/Layer.h"
#include "panels/PanelStack.h"
#include "panels/project_panel/ProjectPanel.h"
#include "panels/EntityEditorPanel.h"
#include "panels/HierarchyPanel.h"
#include "panels/MenuPanel.h"
#include "panels/SimulationPanel.h"
#include "panels/ViewportPanel.h"

namespace kailux
{
    class EditorLayer final : public Layer
    {
    public:
        explicit EditorLayer(Application& application);

        void OnAttach() override;
        void OnUpdate(float deltaTime) override;
        void OnImGuiRender(Scene& scene) override;
        bool OnEvent(const Event& event) override;

        template<std::derived_from<Panel> TPanel>
        TPanel& GetPanel() { return mPanels.GetPanel<TPanel>(); }

        template<std::derived_from<Panel> TPanel>
        const TPanel& GetPanel() const { return mPanels.GetPanel<TPanel>(); }

    private:
        static constexpr std::string_view kHierarchyPanelName{"Outliner###EntitiesHierarchy"};
        static constexpr std::string_view kEntityEditorName{"Inspector###EntityEditor"};
        static constexpr std::string_view kMaterialPanelName{"Material"};
        static constexpr std::string_view kProjectPanelName{"Project###ProjectPanel"};
        static constexpr std::string_view kViewportPanelName{"Scene###SceneViewport"};
        static constexpr std::string_view kSimulationPanelName{"Simulation"};


        static void render_dock_space();

        void AddPanels();
        void SetCallbacks();

        void PollDialogs();
        void UpdatePanelState();
        void SyncPanelsFromEngine();
        void SyncEngineFromPanels();

        void SaveScene();
        void SaveScene(const std::filesystem::path& path);
        void OpenSaveSceneDialog();

        decltype(auto) GetActiveScene(this auto&& self)
        {
            return (self.mApplication.GetSceneManager().GetActiveScene());
        }

        Application&       mApplication;
        Window&            mWindow;
        Engine&            mEngine;
        SceneManager&      mSceneManager;
        SceneCommandQueue& mSceneCommands;

        PanelStack        mPanels;
        MenuPanel         mMenuPanel;
        bool              mSimulationWasRunning{};

        ProcessMonitor mProcessMonitor;

        FileDialog<DialogMode::SingleFile>    mLoadSceneDialog;
        FileDialog<DialogMode::SaveFile>      mSaveSceneDialog;
        FileDialog<DialogMode::MultipleFiles> mImportFilesDialog;
        FileDialog<DialogMode::Folder>        mImportFolderDialog;
    };
}
