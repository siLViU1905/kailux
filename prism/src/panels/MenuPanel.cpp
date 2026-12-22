#include "MenuPanel.h"

#include <format>
#include <fstream>
#include <span>
#include <string>
#include <glm/gtc/type_ptr.hpp>
#include "EditorTheme.h"
#include "components/entt/SceneSettings.h"

namespace kailux
{
    MenuPanel::MenuPanel() : mShowProfiler(false)
    {
    }

    MenuPanel::MenuPanel(std::string_view name, ImVec4 backgroundColor)
        : Panel(name, backgroundColor), mShowProfiler(false)
    {
    }

    void MenuPanel::Render(Scene &scene)
    {
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2{10.f, 10.f});
        const bool visible{ImGui::BeginMainMenuBar()};
        mFocused = visible && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
        if (visible)
        {
            const auto mark{ImGui::GetCursorScreenPos()};
            auto* draw{ImGui::GetWindowDrawList()};
            const float centerY{mark.y + ImGui::GetFrameHeight() * 0.5f};
            const ImVec2 tip{mark.x + 12.f, centerY - 9.f};
            const ImVec2 baseLeft{mark.x + 3.f, centerY + 8.f};
            const ImVec2 baseRight{mark.x + 21.f, centerY + 8.f};
            const ImVec2 split{mark.x + 12.f, centerY + 8.f};
            draw->AddTriangleFilled(tip, baseLeft, split, IM_COL32(141, 228, 207, 255));
            draw->AddTriangleFilled(tip, split, baseRight, IM_COL32(79, 159, 163, 255));
            ImGui::Dummy({23.f, ImGui::GetFrameHeight()});
            ImGui::SameLine(0.f, 5.f);
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted("Prism");
            ImGui::SameLine(0.f, 20.f);

            if (ImGui::BeginMenu("File"))
            {
                if (ImGui::MenuItem("New Scene"))
                {
                }
                if (ImGui::MenuItem("Open..."))
                {
                    mOnSceneOpen();
                }
                const std::string_view saveLabel{scene.GetSavePath().empty() ? "Save*" : "Save"};
                if (ImGui::MenuItem(saveLabel.data(), "Ctrl+S"))
                {
                    mOnSceneSave(scene.GetSavePath());
                }
                ImGui::EndMenu();
            }

            if (ImGui::BeginMenu("View"))
            {
                if (ImGui::MenuItem("Profiler"))
                    mShowProfiler = true;
                if (ImGui::MenuItem("Device"))
                    mShowDevicesInfo = true;
                mOnViewMenu();
                ImGui::EndMenu();
            }

            if (ImGui::BeginMenu("Scene"))
            {
                if (ImGui::BeginMenu("Graphics"))
                {
                    auto &graphics{scene.GetGraphicsSettings()};
                    ImGui::ColorEdit3("Outline color", glm::value_ptr(graphics.outlineColor));
                    int shadowMode{static_cast<int>(graphics.shadowMode)};
                    if (ImGui::Combo("Shadows", &shadowMode, "Disabled\0Directional Only\0Point Only\0All\0"))
                        graphics.shadowMode = static_cast<ShadowMode>(shadowMode);

                    render_shadow_quality(graphics.shadowQuality);
                    render_fog_settings(graphics.fog);
                    render_lod_settings("Scene LOD", graphics.sceneLod);
                    render_lod_settings("Simulation LOD", graphics.simulationLod);
                    ImGui::Separator();
                    if (ImGui::MenuItem("Reset graphics to defaults"))
                        graphics = GraphicsSettings{};
                    ImGui::EndMenu();
                }
                ImGui::EndMenu();
            }

            if (ImGui::BeginMenu("Settings"))
            {
                if (ImGui::BeginMenu("Render Scale"))
                {
                    if (ImGui::Combo("Scale", &mRenderScaleIndex, kScaleLabels.data(), static_cast<int>(kScaleLabels.size())))
                        mOnRenderScaleChange(kScaleValues[mRenderScaleIndex]);
                    ImGui::EndMenu();
                }
                if (ImGui::BeginMenu("Simulation MSAA"))
                {
                    for (const auto count : {1u, 2u, 4u, 8u})
                    {
                        if (!(mSimulationMsaa.supported & count))
                            continue;
                        const auto label{std::format("{}x", count)};
                        if (ImGui::MenuItem(label.c_str(), nullptr, mSimulationMsaa.samples == count))
                            mOnSimulationSamplesChange(count);
                    }
                    ImGui::EndMenu();
                }
                ImGui::EndMenu();
            }

            if (const auto sceneName{scene.GetName()}; !sceneName.empty())
            {
                const float width{ImGui::CalcTextSize(sceneName.data(), sceneName.data() + sceneName.size()).x};
                const float x{ImGui::GetWindowWidth() - width - 16.f};
                if (x > ImGui::GetCursorPosX() + 16.f)
                {
                    ImGui::SameLine(x);
                    ImGui::AlignTextToFramePadding();
                    ImGui::TextColored(editor_theme::kMuted, "%.*s", static_cast<int>(sceneName.size()), sceneName.data());
                }
            }

            ImGui::EndMainMenuBar();
        }
        ImGui::PopStyleVar();

        if (visible)
        {
            if (mShowProfiler)
                RenderProfilerWindow();
            if (mShowDevicesInfo)
                RenderDeviceInfo();
        }
    }

    void MenuPanel::render_shadow_quality(ShadowQualitySettings &quality)
    {
        if (!ImGui::BeginMenu("Shadow Quality"))
            return;

        static constexpr std::array kNames{"Low", "Medium", "High", "Ultra"};
        static_assert(kNames.size() == kShadowQualityPresets.size());
        const auto preset{std::ranges::find(kShadowQualityPresets, quality)};
        const char *preview{preset == kShadowQualityPresets.end()
                                ? "Custom"
                                : kNames[preset - kShadowQualityPresets.begin()]};
        if (ImGui::BeginCombo("Preset", preview))
        {
            for (size_t i{}; i < kNames.size(); ++i)
                if (ImGui::Selectable(kNames[i], quality == kShadowQualityPresets[i]))
                    quality = kShadowQualityPresets[i];
            ImGui::EndCombo();
        }

        ImGui::DragFloat("Distance", &quality.distance, 0.5f, ShadowQualitySettings::kMinDistance,
                         ShadowQualitySettings::kMaxDistance, "%.1f m", ImGuiSliderFlags_AlwaysClamp);

        const auto resolutionCombo = [](const char *label, uint32_t &value, std::span<const uint32_t> resolutions)
        {
            if (!ImGui::BeginCombo(label, std::to_string(value).c_str()))
                return;
            for (const auto resolution : resolutions)
                if (ImGui::Selectable(std::to_string(resolution).c_str(), resolution == value))
                    value = resolution;
            ImGui::EndCombo();
        };
        resolutionCombo("Directional resolution", quality.directionalResolution, ShadowQualitySettings::kDirectionalResolutions);
        resolutionCombo("Point resolution", quality.pointResolution, ShadowQualitySettings::kPointResolutions);

        int radius{static_cast<int>(quality.filterRadius)};
        if (ImGui::Combo("Filtering", &radius, "Single sample\0Standard PCF\0Wide PCF\0"))
            quality.filterRadius = static_cast<uint32_t>(radius);
        ImGui::EndMenu();
    }

    void MenuPanel::render_fog_settings(FogSettings &fog)
    {
        if (!ImGui::BeginMenu("Distance Fog"))
            return;

        ImGui::Checkbox("Enabled", &fog.enabled);
        ImGui::BeginDisabled(!fog.enabled);
        ImGui::DragFloat("Start distance", &fog.startDistance, 0.1f, 0.f, FLT_MAX, "%.2f m", ImGuiSliderFlags_AlwaysClamp);
        ImGui::DragFloat("End distance", &fog.endDistance, 0.1f, 0.f, FLT_MAX, "%.2f m", ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("Strength", &fog.strength, 0.f, 1.f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        ImGui::ColorEdit3("Color", glm::value_ptr(fog.color));
        ImGui::EndDisabled();
        fog.Clamp();
        ImGui::EndMenu();
    }

    void MenuPanel::render_lod_settings(const char *label, LodSettings &lod)
    {
        if (!ImGui::BeginMenu(label))
            return;

        int maxLod{static_cast<int>(lod.maxLod)};
        if (ImGui::SliderInt("Max LOD", &maxLod, 0, LodSettings::kMaxLod, "%d", ImGuiSliderFlags_AlwaysClamp))
            lod.maxLod = static_cast<uint32_t>(maxLod);

        ImGui::Checkbox("Limit pixel error", &lod.limitError);
        ImGui::BeginDisabled(!lod.limitError);
        ImGui::SliderFloat("Pixel error", &lod.errorThreshold, 0.f, LodSettings::kMaxError,
                           "%.2f px", ImGuiSliderFlags_AlwaysClamp);
        ImGui::EndDisabled();
        ImGui::EndMenu();
    }

    void MenuPanel::SetOnSceneOpen(OnSceneOpen &&callback)
    {
        mOnSceneOpen = std::move(callback);
    }

    void MenuPanel::SetOnSceneSave(OnSceneSave &&callback)
    {
        mOnSceneSave = std::move(callback);
    }

    void MenuPanel::SetOnViewMenu(OnViewMenu &&callback)
    {
        mOnViewMenu = std::move(callback);
    }

    void MenuPanel::SetOnRenderScaleChange(OnRenderScaleChange &&callback)
    {
        mOnRenderScaleChange = std::move(callback);
    }

    void MenuPanel::SetOnSimulationSamplesChange(OnSimulationSamplesChange &&callback)
    {
        mOnSimulationSamplesChange = std::move(callback);
    }

    void MenuPanel::SetSimulationMsaa(SimulationMsaa msaa)
    {
        mSimulationMsaa = msaa;
    }

    void MenuPanel::SetPhysicsInfo(float lastUpdate, float tickRate)
    {
        mPhysicsInfo = {lastUpdate, tickRate};
    }

    bool MenuPanel::IsProfilerOpen() const
    {
        return mShowProfiler;
    }

    void MenuPanel::SetProcessStats(const ProcessStats &stats)
    {
        mProcessStats = stats;
    }

    void MenuPanel::SetDeviceInfo(const DeviceInfo &info)
    {
        mDeviceInfo = info;
    }

    void MenuPanel::RenderProfilerWindow()
    {
        static std::array<float, 100> frameTimeHistory{};
        static int offset = 0;

        float currentFrameTime = ImGui::GetIO().DeltaTime * 1000.0f;
        frameTimeHistory[offset] = currentFrameTime;
        offset = (offset + 1) % 100;

        float average = 0.f;
        for (int n = 0; n < 100; n++)
            average += frameTimeHistory[n];
        average /= 100.f;

        auto overlay = std::format("Frametime: {}", average);

        ImGui::SetNextWindowSize({450.f, 620.f}, ImGuiCond_FirstUseEver);
        ImGui::Begin("Profiler", &mShowProfiler);

        ImGui::PlotLines("Frame Time", frameTimeHistory.data(), 100, offset, overlay.c_str(), 0.0f, 50.0f,
                         ImVec2(0, 80.0f));

        ImGui::Text("FPS: %.1f", ImGui::GetIO().Framerate);

        ImGui::Separator();

        ImGui::Text("Physics: %.2f ms  (%.0f Hz)", mPhysicsInfo.lastUpdateMs, mPhysicsInfo.tickRate);

        ImGui::SeparatorText("Process");
        if (mProcessStats.cpuPercent)
            ImGui::Text("CPU: %.1f%%", *mProcessStats.cpuPercent);
        else
            ImGui::TextUnformatted("CPU: N/A");
        constexpr float kBytesPerMiB{1024.f * 1024.f};
        if (mProcessStats.residentBytes)
            ImGui::Text("RAM (RSS): %.1f MiB", *mProcessStats.residentBytes / kBytesPerMiB);
        else
            ImGui::TextUnformatted("RAM (RSS): N/A");
        if (mProcessStats.vramBytes)
        {
            ImGui::Text("VRAM (est.): %.1f MiB   Peak: %.1f MiB",
                        *mProcessStats.vramBytes / kBytesPerMiB, mProcessStats.peakVramBytes / kBytesPerMiB);
            ImGui::SetItemTooltip("Driver estimate sampled every 500 ms while the profiler is open.");
        }
        else
            ImGui::TextUnformatted("VRAM (est.): N/A");

        if (mProcessStats.vram)
            render_vram_stats(*mProcessStats.vram);

        ImGui::End();
    }

    void MenuPanel::render_vram_stats(const VramStats &stats)
    {
        constexpr double kBytesPerMiB{1024.0 * 1024.0};
        constexpr auto kFlags{ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV};

        ImGui::SeparatorText("GPU memory (MiB)");
        if (ImGui::BeginTable("VramUsage", 3, kFlags))
        {
            ImGui::TableSetupColumn("Resource", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("Used", ImGuiTableColumnFlags_WidthFixed, 78.f);
            ImGui::TableSetupColumn("Reserved", ImGuiTableColumnFlags_WidthFixed, 90.f);
            ImGui::TableHeadersRow();

            const auto drawRow{[](const char *name, MemoryUsage usage, const char *hint = nullptr)
            {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(name);
                if (hint)
                    ImGui::SetItemTooltip("%s", hint);
                ImGui::TableNextColumn();
                ImGui::Text("%.2f", usage.usedBytes / kBytesPerMiB);
                ImGui::TableNextColumn();
                ImGui::Text("%.2f", usage.reservedBytes / kBytesPerMiB);
            }};

            MemoryUsage total;
            const auto row{[&](const char *name, MemoryUsage usage, const char *hint = nullptr)
            {
                drawRow(name, usage, hint);
                total.usedBytes += usage.usedBytes;
                total.reservedBytes += usage.reservedBytes;
            }};
            const auto dedicated{[&](const char *name, uint64_t bytes)
            {
                row(name, {bytes, bytes});
            }};

            row("Asset vertices", stats.meshes.vertices.usage);
            row("Asset indices", stats.meshes.indices.usage);
            row("Built-in meshes", stats.meshes.builtins);
            const auto count{stats.textures.blocks.size()};
            const auto textureLabel{std::format("Textures ({} block{})", count, count == 1 ? "" : "s")};
            row(textureLabel.c_str(), stats.textures.usage);
            row("Gizmos", stats.gizmos);
            row("Particles", stats.particles, "Used counts slots assigned to emitters and bursts, including inactive particles.");
            dedicated("Scene targets", stats.sceneTargetBytes);
            dedicated("Simulation targets", stats.simulationTargetBytes);
            dedicated("Directional shadows", stats.directionalShadowBytes);
            dedicated("Point shadows", stats.pointShadowBytes);
            dedicated("Skybox and IBL", stats.environmentBytes);
            dedicated("Swapchain attachments", stats.swapchainAttachmentBytes);
            dedicated("GPU culling", stats.cullingBytes);
            drawRow("Tracked total", total, "Only the resources listed above are included. Presentation images,\n"
                                           "driver overhead and host-side buffers are excluded.");
            ImGui::EndTable();
        }
        ImGui::TextDisabled("Dedicated resources count as fully used.");

        if (!ImGui::CollapsingHeader("Pool fragmentation") || !ImGui::BeginTable("VramPools", 4, kFlags))
            return;

        ImGui::TableSetupColumn("Pool", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Free MiB", ImGuiTableColumnFlags_WidthFixed, 84.f);
        ImGui::TableSetupColumn("Largest MiB", ImGuiTableColumnFlags_WidthFixed, 100.f);
        ImGui::TableSetupColumn("Frag.", ImGuiTableColumnFlags_WidthFixed, 63.f);
        ImGui::TableHeadersRow();
        const auto poolRow{[](const char *name, const MemoryPoolStats &pool)
        {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(name);
            ImGui::TableNextColumn();
            ImGui::Text("%.2f", pool.freeBytes / kBytesPerMiB);
            ImGui::TableNextColumn();
            ImGui::Text("%.2f", pool.largestFreeBlockBytes / kBytesPerMiB);
            ImGui::TableNextColumn();
            ImGui::Text("%.1f%%", pool.GetFragmentationPercent());
        }};
        poolRow("Vertices", stats.meshes.vertices);
        poolRow("Indices", stats.meshes.indices);
        for (const auto &block : stats.textures.blocks)
            poolRow(std::format("Texture #{}", block.id).c_str(), block.pool);
        ImGui::EndTable();
        ImGui::TextWrapped("Fragmentation measures the share of free memory outside the largest free block.");
    }

    void MenuPanel::RenderDeviceInfo()
    {
        ImGui::Begin("Device", &mShowDevicesInfo);

        text_centered(mDeviceInfo.deviceName);
        ImGui::Text("Driver name: %s", mDeviceInfo.driverName.c_str());
        ImGui::Text("Driver info: %s", mDeviceInfo.driverInfo.c_str());
        ImGui::Text("VRAM: %uMB", mDeviceInfo.vramSizeMB);

        ImGui::Separator();

        if (ImGui::CollapsingHeader("Extensions"))
            for (const auto& ext : mDeviceInfo.extensions)
                ImGui::TextUnformatted(ext.c_str());

        ImGui::End();
    }

    void MenuPanel::text_centered(std::string_view text)
    {
        float avail = ImGui::GetContentRegionAvail().x;
        float width = ImGui::CalcTextSize(text.data()).x;
        float off   = (avail - width) * 0.5f;
        if (off > 0.0f)
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + off);
        ImGui::TextUnformatted(text.data());
    }
}
