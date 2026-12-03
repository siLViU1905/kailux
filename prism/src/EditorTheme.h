#pragma once

#include <imgui.h>

namespace kailux::editor_theme
{
    constexpr ImVec4 rgba(unsigned rgb, float alpha = 1.f)
    {
        return {
            ((rgb >> 16) & 0xFF) / 255.f,
            ((rgb >> 8) & 0xFF) / 255.f,
            (rgb & 0xFF) / 255.f,
            alpha
        };
    }

    inline constexpr auto kCanvas{rgba(0x101419)};
    inline constexpr auto kPanel{rgba(0x191F26)};
    inline constexpr auto kRaised{rgba(0x252E38)};
    inline constexpr auto kBorder{rgba(0x323D4A)};
    inline constexpr auto kText{rgba(0xE8EDF2)};
    inline constexpr auto kMuted{rgba(0xA1AFBF)};
    inline constexpr auto kAccent{rgba(0x8DE4CF)};

    void apply();
}
