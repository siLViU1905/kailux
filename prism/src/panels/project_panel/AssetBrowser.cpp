#include "AssetBrowser.h"

#include <algorithm>

#include "Core.h"
#include "EditorTheme.h"
#include "imgui_backend/misc/imgui_stdlib.h"

namespace kailux
{
    AssetBrowser::AssetBrowser() : mCurrentPath(details::kWorkspaceDefaultPath),
                                   mDirectoryTextureId(0),
                                   mFileTextureId(0),
                                   mItemToRenamePath(""),
                                   mIsRenaming(false)
    {
        if (!std::filesystem::exists(mCurrentPath))
            std::filesystem::create_directory(mCurrentPath);
    }

    void AssetBrowser::Render()
    {
        if (mCurrentPath != details::kWorkspaceDefaultPath)
        {
            if (ImGui::Button("Back"))
                mCurrentPath = mCurrentPath.parent_path();
            ImGui::SameLine();
        }

        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(editor_theme::kMuted, "%s", mCurrentPath.string().c_str());
        ImGui::SameLine();
        if (ImGui::Button("Import files"))
            mOnImportFiles();
        ImGui::Spacing();

        std::vector<Path> entries;
        std::error_code iteratorEc;
        for (const auto& entry : std::filesystem::directory_iterator(mCurrentPath, iteratorEc))
            entries.push_back(entry);
        if (iteratorEc)
        {
            ImGui::TextUnformatted("Could not open this folder.");
            ImGui::TextWrapped("%s", iteratorEc.message().c_str());
            return;
        }

        std::ranges::sort(entries);

        constexpr float kTileWidth{104.f};
        const auto columnCount{std::max(1, static_cast<int>(ImGui::GetContentRegionAvail().x / kTileWidth))};
        if (entries.empty())
            ImGui::TextDisabled("This folder is empty.");
        else if (ImGui::BeginTable("AssetBrowserTable", columnCount))
        {
            for (const auto& entry : entries)
            {
                ImGui::TableNextColumn();

                bool isDirectory = std::filesystem::is_directory(entry);
                auto iconId = isDirectory ? mDirectoryTextureId : mFileTextureId;

                auto name = entry.filename().string();
                ImGui::PushID(name.c_str());

                constexpr ImVec2 kIconSize{36.f, 36.f};
                const float padding{std::max(4.f, (ImGui::GetContentRegionAvail().x - kIconSize.x) * 0.5f)};
                ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2{padding, 10.f});
                ImGui::ImageButton("##icon", iconId, kIconSize, {}, {1.f, 1.f}, {},
                                   isDirectory ? editor_theme::kAccent : editor_theme::kMuted);
                ImGui::PopStyleVar();

                bool iconDoubleClicked = ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);

                if (ImGui::BeginPopupContextItem())
                {
                    if (ImGui::MenuItem("Rename"))
                    {
                        mIsRenaming = true;
                        mItemToRenamePath = entry;
                        mRenameBuffer = name;
                    }
                    if (ImGui::MenuItem("Delete"))
                        std::filesystem::remove_all(entry);

                    ImGui::EndPopup();
                }

                if (ImGui::BeginDragDropSource(s_DragDropSourceFlags))
                {
                    std::string itemPath = entry.generic_string();
                    ImGui::SetDragDropPayload(s_DragDropPayloadType.data(), itemPath.c_str(), itemPath.size() + 1);
                    ImGui::Text("%s", name.c_str());
                    ImGui::EndDragDropSource();
                }

                if (mIsRenaming && mItemToRenamePath == entry)
                {
                    ImGui::SetKeyboardFocusHere();
                    if (ImGui::InputText("##rename", &mRenameBuffer,ImGuiInputTextFlags_EnterReturnsTrue))
                    {
                        if (!mRenameBuffer.empty())
                        {
                            const auto newPath{entry.parent_path() / mRenameBuffer};

                            if (!std::filesystem::exists(newPath))
                            {
                                std::error_code ec;
                                std::filesystem::rename(entry, newPath, ec);
                            }
                        }

                        mIsRenaming = false;
                        mItemToRenamePath.clear();
                    }

                    if (!ImGui::IsItemActive() && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
                        mIsRenaming = false;
                } else
                    ImGui::TextWrapped("%s", name.c_str());

                if (iconDoubleClicked && isDirectory)
                    mCurrentPath /= entry.filename();

                ImGui::PopID();
            }
            ImGui::EndTable();
        }

        if (ImGui::BeginPopupContextWindow("AssetBrowserContextMenu",
                                           ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems))
        {
            if (ImGui::MenuItem("New Folder"))
            {
                Path newFolderPath = mCurrentPath / "New Folder";
                int counter = 1;

                while (std::filesystem::exists(newFolderPath))
                {
                    newFolderPath = mCurrentPath / ("New Folder (" + std::to_string(counter) + ")");
                    counter++;
                }
                std::filesystem::create_directory(newFolderPath);

                ImGui::CloseCurrentPopup();
            }
            if (ImGui::MenuItem("Import files"))
                mOnImportFiles();
            if (ImGui::MenuItem("Import folder"))
                mOnImportFolder();

            ImGui::EndPopup();
        }
    }

    void AssetBrowser::SetDirectoryTextureId(ImTextureID id)
    {
        mDirectoryTextureId = id;
    }

    void AssetBrowser::SetFileTextureId(ImTextureID id)
    {
        mFileTextureId = id;
    }

    void AssetBrowser::SetOnImportFiles(OnImport &&callback)
    {
        mOnImportFiles = std::move(callback);
    }

    void AssetBrowser::SetOnImportFolder(OnImport &&callback)
    {
        mOnImportFolder = std::move(callback);
    }

    void AssetBrowser::Import(const std::filesystem::path &path) const
    {
        namespace fs = std::filesystem;
        if (fs::exists(path))
        {
            auto dest = mCurrentPath;
            if (fs::is_directory(path))
                dest /= Path(path).filename();
            fs::copy(path, dest, fs::copy_options::recursive | fs::copy_options::overwrite_existing);
        }
    }
}
