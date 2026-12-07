#include "EditorTheme.h"

#include <filesystem>

namespace kailux::editor_theme
{
    void apply()
    {
        constexpr const char* kFontPath{"assets/fonts/Inter-Regular.ttf"};
        auto& io{ImGui::GetIO()};
        if (std::filesystem::exists(kFontPath))
            if (auto* font{io.Fonts->AddFontFromFileTTF(kFontPath, 20.f)})
                io.FontDefault = font;

        auto& style{ImGui::GetStyle()};
        style.WindowPadding = {12.f, 11.f};
        style.FramePadding = {8.f, 5.f};
        style.ItemSpacing = {8.f, 7.f};
        style.ItemInnerSpacing = {6.f, 5.f};
        style.CellPadding = {6.f, 4.f};
        style.IndentSpacing = 17.f;
        style.ScrollbarSize = 8.f;
        style.GrabMinSize = 12.f;
        style.DisabledAlpha = 0.6f;
        style.WindowRounding = 8.f;
        style.ChildRounding = 6.f;
        style.PopupRounding = 9.f;
        style.FrameRounding = 5.f;
        style.GrabRounding = 4.f;
        style.TabRounding = 4.f;
        style.TabBarBorderSize = 1.f;
        style.TabBarOverlineSize = 2.f;
        style.DockingSeparatorSize = 3.f;
        style.TreeLinesFlags = ImGuiTreeNodeFlags_DrawLinesFull;

        auto* colors{style.Colors};
        colors[ImGuiCol_Text] = kText;
        colors[ImGuiCol_TextDisabled] = kMuted;
        colors[ImGuiCol_TextLink] = kAccent;
        colors[ImGuiCol_TextSelectedBg] = rgba(0x8DE4CF, 0.24f);
        colors[ImGuiCol_WindowBg] = kPanel;
        colors[ImGuiCol_ChildBg] = rgba(0x101419, 0.32f);
        colors[ImGuiCol_PopupBg] = rgba(0x222A33);
        colors[ImGuiCol_Border] = kBorder;
        colors[ImGuiCol_FrameBg] = rgba(0x11171D);
        colors[ImGuiCol_FrameBgHovered] = kRaised;
        colors[ImGuiCol_FrameBgActive] = rgba(0x2F4549);
        colors[ImGuiCol_TitleBg] = kCanvas;
        colors[ImGuiCol_TitleBgActive] = kRaised;
        colors[ImGuiCol_TitleBgCollapsed] = kCanvas;
        colors[ImGuiCol_MenuBarBg] = rgba(0x141A20);
        colors[ImGuiCol_ScrollbarGrab] = rgba(0x70849A, 0.34f);
        colors[ImGuiCol_ScrollbarGrabHovered] = rgba(0x70849A, 0.58f);
        colors[ImGuiCol_ScrollbarGrabActive] = kAccent;
        colors[ImGuiCol_CheckMark] = kAccent;
        colors[ImGuiCol_SliderGrab] = rgba(0x57AC9E);
        colors[ImGuiCol_SliderGrabActive] = kAccent;
        colors[ImGuiCol_Button] = kRaised;
        colors[ImGuiCol_ButtonHovered] = rgba(0x334451);
        colors[ImGuiCol_ButtonActive] = rgba(0x36554F);
        colors[ImGuiCol_Header] = rgba(0x253D3F);
        colors[ImGuiCol_HeaderHovered] = rgba(0x283740);
        colors[ImGuiCol_HeaderActive] = rgba(0x35534F);
        colors[ImGuiCol_Separator] = kBorder;
        colors[ImGuiCol_SeparatorHovered] = rgba(0x8DE4CF, 0.6f);
        colors[ImGuiCol_SeparatorActive] = kAccent;
        colors[ImGuiCol_ResizeGrip] = rgba(0x8DE4CF, 0.18f);
        colors[ImGuiCol_ResizeGripHovered] = rgba(0x8DE4CF, 0.6f);
        colors[ImGuiCol_ResizeGripActive] = kAccent;
        colors[ImGuiCol_InputTextCursor] = kAccent;
        colors[ImGuiCol_Tab] = rgba(0x151B22);
        colors[ImGuiCol_TabHovered] = rgba(0x303C48);
        colors[ImGuiCol_TabSelected] = kPanel;
        colors[ImGuiCol_TabSelectedOverline] = kAccent;
        colors[ImGuiCol_TabDimmed] = rgba(0x151B22);
        colors[ImGuiCol_TabDimmedSelected] = kPanel;
        colors[ImGuiCol_TabDimmedSelectedOverline] = rgba(0x8DE4CF, 0.44f);
        colors[ImGuiCol_DockingEmptyBg] = kCanvas;
        colors[ImGuiCol_DockingPreview] = rgba(0x8DE4CF, 0.35f);
        colors[ImGuiCol_TableHeaderBg] = kRaised;
        colors[ImGuiCol_TableBorderStrong] = kBorder;
        colors[ImGuiCol_TableBorderLight] = rgba(0x323D4A, 0.54f);
        colors[ImGuiCol_TreeLines] = kBorder;
        colors[ImGuiCol_NavCursor] = kAccent;
        colors[ImGuiCol_DragDropTarget] = kAccent;
        colors[ImGuiCol_PlotLines] = kAccent;
        colors[ImGuiCol_PlotHistogram] = kAccent;
    }
}
